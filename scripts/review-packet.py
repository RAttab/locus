#!/usr/bin/env python3
"""review-packet.py — Generate a scoped pre-gate code-review packet for Locus.

Computes exact tracked + untracked file deltas against a git base ref (such as
`master` or `<stage>-draft`), groups files by subsystem with recommended
Track A shard boundaries and adaptive model tiers, and emits a compact symbol
caller + topic-emitter index via scripts/csym.py so reviewers avoid dozens of
redundant `git grep` turns.

Usage:
    python3 scripts/review-packet.py [--base REF] [--slice-loc N] [--out PATH]
"""

import argparse
import difflib
import subprocess
import sys
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path

from clex import GLSL_EXTS, norm_rel, should_skip
from csym import SymIndex, build_index as build_sym_index

# -----------------------------------------------------------------------------
# constants & subsystem routing
# -----------------------------------------------------------------------------

# High-complexity subsystems routed to Gemini Carbon (High) for Track A review.
CARBON_SUBSYSTEMS = frozenset({
    "shaders", "engine/light", "geom", "io",
})

# Mechanical subsystems routed to flash_lite for Track A review.
FLASH_LITE_SUBSYSTEMS = frozenset({
    "bench", "scripts", "tests", "docs", "res", "other",
})

# Topic / light-domain tokens highlighted in the packet's invalidation summary.
TOPIC_PREFIXES = ("session_topic_", "session_light_dom_", "chrome_topic_")

# Default target LOC per Track A shard.
DEFAULT_SLICE_LOC = 600


# -----------------------------------------------------------------------------
# dataclasses
# -----------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class FileDelta:
    """Line-level change statistics for one tracked or untracked file."""

    path: str
    status: str  # 'A', 'M', 'D'
    subsystem: str
    added: int
    deleted: int

    @property
    def churn(self) -> int:
        return self.added + self.deleted


@dataclass(frozen=True, slots=True)
class ReviewShard:
    """Recommended Track A review shard grouping sibling subsystems."""

    name: str
    model: str
    files: tuple[FileDelta, ...]
    churn: int


# -----------------------------------------------------------------------------
# git & diff helpers
# -----------------------------------------------------------------------------


def _git(*args: str) -> subprocess.CompletedProcess[str]:
    """Run a git command in the current repository and return the result."""
    return subprocess.run(["git", *args], capture_output=True, text=True, check=False)


def _git_verify_ref(ref: str) -> None:
    """Raise ValueError if `ref` is not a valid git commit/revision."""
    res = _git("rev-parse", "--verify", "--quiet", f"{ref}^{{commit}}")
    if res.returncode != 0:
        raise ValueError(f"invalid git ref: {ref!r}")


def _git_exists(ref: str, rel: str) -> bool:
    """Return True if `ref:rel` exists in git object storage."""
    res = _git("cat-file", "-e", f"{ref}:{rel}")
    return res.returncode == 0


def _git_show_file(ref: str, rel: str) -> str | None:
    """Return the UTF-8 text contents of `ref:rel`, or None if absent or binary."""
    res = subprocess.run(
        ["git", "show", f"{ref}:{rel}"], capture_output=True, text=False, check=False,
    )
    if res.returncode != 0 or b"\x00" in res.stdout:
        return None
    try:
        return res.stdout.decode("utf-8")
    except UnicodeDecodeError:
        return None


def _classify_subsystem(rel: str) -> str:
    """Map a repository-relative path to a logical review subsystem."""
    parts = rel.split("/")
    if rel.startswith("res/shaders/"):
        return "shaders"
    if rel.startswith("res/"):
        return "res"
    if rel.startswith("test/"):
        return "tests"
    if rel.startswith("bench/"):
        return "bench"
    if rel.startswith("scripts/"):
        return "scripts"
    if rel.startswith(("docs/", "algos/", ".agents/")) or rel.endswith(".md"):
        return "docs"
    if len(parts) >= 3 and parts[0] == "src":
        mod = parts[1]
        fname = parts[2]
        if mod == "engine":
            if fname.startswith("light"):
                return "engine/light"
            if fname.startswith("render"):
                return "engine/render"
            return "engine/core"
        if mod == "editor":
            if fname.startswith(("render", "light_quality")):
                return "editor/render"
            if fname == "tools":
                return "editor/tools"
            return "editor/core"
        return mod
    if len(parts) == 2 and parts[0] == "src":
        return Path(parts[1]).stem
    return "other"


def _diff_line_counts(old_text: str | None, new_text: str | None) -> tuple[int, int]:
    """Count inserted and deleted lines between `old_text` and `new_text`."""
    old_lines = old_text.splitlines() if old_text is not None else []
    new_lines = new_text.splitlines() if new_text is not None else []
    if old_lines == new_lines:
        return (0, 0)
    ins = 0
    dels = 0
    for ln in difflib.unified_diff(old_lines, new_lines, n=0):
        if ln.startswith("+++") or ln.startswith("---"):
            continue
        if ln.startswith("+"):
            ins += 1
        elif ln.startswith("-"):
            dels += 1
    return (ins, dels)


def collect_deltas(base: str) -> list[FileDelta]:
    """Collect exact tracked + untracked file deltas comparing working tree vs `base`."""
    _git_verify_ref(base)
    tracked_res = _git("ls-files")
    if tracked_res.returncode != 0:
        raise RuntimeError(tracked_res.stderr.strip() or "git ls-files failed")
    tracked_set = {norm_rel(ln) for ln in tracked_res.stdout.splitlines() if ln.strip()}

    untracked_res = _git("ls-files", "--others", "--exclude-standard")
    if untracked_res.returncode != 0:
        raise RuntimeError(untracked_res.stderr.strip() or "git ls-files --others failed")
    untracked = [norm_rel(ln) for ln in untracked_res.stdout.splitlines() if ln.strip()]

    # Tracked files that differ vs `base` (--no-renames keeps exact paths).
    diff_res = _git("-c", "core.quotePath=false", "diff", "--no-renames", "--numstat", base)
    if diff_res.returncode != 0:
        raise RuntimeError(diff_res.stderr.strip() or "git diff --numstat failed")

    deltas: dict[str, FileDelta] = {}
    for ln in diff_res.stdout.splitlines():
        cols = ln.split("\t")
        if len(cols) < 3:
            continue
        rel = norm_rel(cols[2])
        if should_skip(rel):
            continue
        # Skip files that are untracked in the working tree here; handle them below
        # against `base:rel` so they don't appear spuriously deleted.
        if rel not in tracked_set and Path(rel).is_file():
            continue
        added = int(cols[0]) if cols[0].isdigit() else 0
        deleted = int(cols[1]) if cols[1].isdigit() else 0
        p = Path(rel)
        if not p.exists():
            status = "D"
        elif not _git_exists(base, rel):
            status = "A"
        else:
            status = "M"
        deltas[rel] = FileDelta(rel, status, _classify_subsystem(rel), added, deleted)

    # Untracked working-tree files (compare against `base:rel` if present, e.g. `perf-draft`).
    for rel in untracked:
        if should_skip(rel):
            continue
        p = Path(rel)
        if not p.is_file():
            continue
        try:
            new_text = p.read_text(encoding="utf-8")
        except UnicodeDecodeError:
            continue
        old_text = _git_show_file(base, rel)
        ins, dels = _diff_line_counts(old_text, new_text)
        if ins == 0 and dels == 0:
            continue
        status = "A" if old_text is None else "M"
        deltas[rel] = FileDelta(rel, status, _classify_subsystem(rel), ins, dels)

    return sorted(deltas.values(), key=lambda d: (d.subsystem, d.path))


# -----------------------------------------------------------------------------
# sharding & symbol summary
# -----------------------------------------------------------------------------


def _model_for_subsystem(sub: str) -> str:
    """Return the recommended adaptive Track A model tier for `sub`."""
    if sub in CARBON_SUBSYSTEMS:
        return "Gemini Carbon (High)"
    if sub in FLASH_LITE_SUBSYSTEMS:
        return "flash_lite"
    return "flash"


def _emit_split_subsystem(
    sub: str, flist: list[FileDelta], model: str, slice_loc: int, shards: list[ReviewShard],
) -> None:
    """Split a single oversized subsystem across file boundaries into <= slice_loc shards."""
    part = 1
    chunk: list[FileDelta] = []
    chunk_churn = 0
    for fd in flist:
        if chunk and chunk_churn + fd.churn > slice_loc:
            shards.append(ReviewShard(f"{sub} (part {part})", model, tuple(chunk), chunk_churn))
            part += 1
            chunk = []
            chunk_churn = 0
        chunk.append(fd)
        chunk_churn += fd.churn
    if chunk:
        label = f"{sub} (part {part})" if part > 1 else sub
        shards.append(ReviewShard(label, model, tuple(chunk), chunk_churn))


def build_shards(deltas: list[FileDelta], slice_loc: int) -> list[ReviewShard]:
    """Pack changed subsystems into balanced Track A shards by model tier."""
    by_tier: dict[str, dict[str, list[FileDelta]]] = defaultdict(lambda: defaultdict(list))
    for d in deltas:
        if d.subsystem == "docs":
            continue
        by_tier[_model_for_subsystem(d.subsystem)][d.subsystem].append(d)

    shards: list[ReviewShard] = []
    for model in ("Gemini Carbon (High)", "flash", "flash_lite"):
        subs = by_tier.get(model)
        if not subs:
            continue
        cur_files: list[FileDelta] = []
        cur_names: list[str] = []
        cur_churn = 0
        for sub, flist in sorted(subs.items()):
            sub_churn = sum(f.churn for f in flist)
            if sub_churn > slice_loc and len(flist) > 1:
                if cur_files:
                    shards.append(ReviewShard(
                        " + ".join(cur_names), model, tuple(cur_files), cur_churn,
                    ))
                    cur_files, cur_names, cur_churn = [], [], 0
                _emit_split_subsystem(sub, flist, model, slice_loc, shards)
                continue
            if cur_files and cur_churn + sub_churn > slice_loc:
                shards.append(ReviewShard(
                    " + ".join(cur_names), model, tuple(cur_files), cur_churn,
                ))
                cur_files, cur_names, cur_churn = [], [], 0
            cur_files.extend(flist)
            cur_names.append(sub)
            cur_churn += sub_churn
        if cur_files:
            shards.append(ReviewShard(
                " + ".join(cur_names), model, tuple(cur_files), cur_churn,
            ))
    return shards


def _render_packet(
    base: str,
    deltas: list[FileDelta],
    shards: list[ReviewShard],
    idx: SymIndex,
) -> str:
    """Render the review packet as compact Markdown."""
    total_ins = sum(d.added for d in deltas)
    total_del = sum(d.deleted for d in deltas)
    changed_paths = {d.path for d in deltas if d.status != "D"}

    lines: list[str] = [
        f"# Code Review Packet (working tree vs `{base}`)",
        "",
        f"- **Files changed**: {len(deltas)} (`+{total_ins} / -{total_del}` LOC)",
        f"- **Recommended Track A shards**: {len(shards)}",
        "",
        "## 1. Subsystem Breakdown & Recommended Track A Shards",
        "",
    ]

    for i, sh in enumerate(shards, 1):
        lines.append(f"### Shard A{i} — `{sh.name}` (`{sh.model}`, ~{sh.churn} LOC)")
        for fd in sh.files:
            lines.append(f"- `[{fd.status}]` `{fd.path}` (`+{fd.added}/-{fd.deleted}`)")
        lines.append("")

    doc_files = [d for d in deltas if d.subsystem == "docs"]
    if doc_files:
        lines.append(f"### Docs & Skills (`{len(doc_files)}` files — Track B)")
        for fd in doc_files:
            lines.append(f"- `[{fd.status}]` `{fd.path}` (`+{fd.added}/-{fd.deleted}`)")
        lines.append("")

    # Section 2: Public / non-static functions defined in changed src/ files + their callers.
    lines.append("## 2. Touched Non-Static Functions & Callers")
    lines.append("")
    touched_funcs: list[tuple[str, str, int, list[str]]] = []
    for name, dlist in sorted(idx.decls.items()):
        defs = [
            d for d in dlist
            if d.kind == "func_def" and not d.is_static and d.file in changed_paths
            and d.file.startswith("src/")
        ]
        if not defs:
            continue
        d0 = defs[0]
        refs = idx.callers(name)
        ref_locs = sorted({f"{r.file}:{r.line}" for r in refs})
        touched_funcs.append((name, d0.file, d0.line, ref_locs))

    if not touched_funcs:
        lines.append("_None._")
    else:
        for name, fpath, lno, ref_locs in touched_funcs:
            sample = ", ".join(ref_locs[:6])
            more = f" (+{len(ref_locs) - 6} more)" if len(ref_locs) > 6 else ""
            lines.append(f"- `{name}()` (`{fpath}:{lno}`) — **{len(ref_locs)} ref(s)**: {sample}{more}")
    lines.append("")

    # Section 3: Topic / light-domain invalidation references in changed src/ files.
    lines.append("## 3. Session Topics & Light-Domain Emitters in Changed Files")
    lines.append("")
    topic_hits: list[str] = []
    for name, refs in sorted(idx.ident_refs.items()):
        if not name.startswith(TOPIC_PREFIXES):
            continue
        locs = sorted({f"{r.file}:{r.line}" for r in refs if r.file in changed_paths})
        if locs:
            sample = ", ".join(locs[:6])
            more = f" (+{len(locs) - 6} more)" if len(locs) > 6 else ""
            topic_hits.append(f"- `{name}`: {sample}{more}")
    lines.extend(topic_hits if topic_hits else ["_None._"])
    lines.append("")

    # Section 4: Touched shaders & GPU ABI structs (engine & shaders only).
    shader_files = [d for d in deltas if d.path.endswith(GLSL_EXTS)]
    gpu_structs = [
        (sname, sd.file, sd.line)
        for sname, sdefs in sorted(idx.structs.items())
        if sname.startswith("gpu_")
        for sd in sdefs
        if sd.file in changed_paths and sd.file.startswith(("src/engine/", "res/shaders/"))
    ]
    if shader_files or gpu_structs:
        lines.append("## 4. Touched Shaders & GPU ABI Structs")
        lines.append("")
        for fd in shader_files:
            lines.append(f"- shader `[{fd.status}]` `{fd.path}` (`+{fd.added}/-{fd.deleted}`)")
        for sname, fpath, lno in gpu_structs:
            has_sa = sname in idx.sizeof_asserts
            lines.append(f"- `struct {sname}` (`{fpath}:{lno}`, static_assert={has_sa})")
        lines.append("")

    return "\n".join(lines)


def _render_diff(base: str, paths: list[str]) -> str:
    """Emit true unified diffs of working-tree `paths` vs `base` (handles untracked files)."""
    _git_verify_ref(base)
    chunks: list[str] = []
    for raw in paths:
        rel = norm_rel(raw)
        old_text = _git_show_file(base, rel)
        p = Path(rel)
        new_text: str | None = None
        if p.is_file():
            try:
                new_text = p.read_text(encoding="utf-8")
            except UnicodeDecodeError:
                continue
        if old_text is None and new_text is None:
            continue
        old_lines = old_text.splitlines(keepends=True) if old_text is not None else []
        new_lines = new_text.splitlines(keepends=True) if new_text is not None else []
        if old_lines == new_lines:
            continue
        from_lbl = f"{base}/{rel}" if old_text is not None else "/dev/null"
        to_lbl = f"work/{rel}" if new_text is not None else "/dev/null"
        chunks.extend(difflib.unified_diff(old_lines, new_lines, fromfile=from_lbl, tofile=to_lbl))
    return "".join(chunks)


# -----------------------------------------------------------------------------
# CLI entrypoint
# -----------------------------------------------------------------------------


def main(argv: list[str] | None = None) -> int:
    """Parse CLI arguments and emit a Markdown code-review packet."""
    ap = argparse.ArgumentParser(description="Generate a scoped Locus code-review packet.")
    ap.add_argument("--base", default="master", help="Git base ref to diff against (default: master)")
    ap.add_argument(
        "--slice-loc", type=int, default=DEFAULT_SLICE_LOC,
        help=f"Target churn LOC per Track A shard (default: {DEFAULT_SLICE_LOC})",
    )
    ap.add_argument(
        "--diff", nargs="+", metavar="PATH", default=None,
        help="Emit true unified diffs of PATH(s) vs --base (handles untracked working-tree files)",
    )
    ap.add_argument("--out", type=Path, default=None, help="Optional output file path (default: stdout)")
    args = ap.parse_args(argv)

    try:
        if args.slice_loc < 100:
            raise ValueError("--slice-loc must be >= 100")
        if args.out is not None and args.out.is_dir():
            raise ValueError(f"--out path is a directory: {args.out}")
        if args.diff is not None:
            text = _render_diff(args.base, args.diff)
        else:
            deltas = collect_deltas(args.base)
            shards = build_shards(deltas, args.slice_loc)
            idx = build_sym_index()
            text = _render_packet(args.base, deltas, shards, idx)
    except (OSError, ValueError, RuntimeError) as exc:
        print(f"review-packet.py: {exc}", file=sys.stderr)
        return 2

    if args.out is not None:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text, encoding="utf-8")
    else:
        print(text, end="" if args.diff is not None else "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
