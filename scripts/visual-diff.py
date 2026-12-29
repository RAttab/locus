#!/usr/bin/env python3
"""Run curated Locus headless visual captures, diff against a base ref, and emit a report.

Uses --software (llvmpipe) + --no-msaa + synthetic SVG assets for deterministic
captures. Caches base-ref captures by git commit SHA under build/visual/base-<sha>/
using read-only `git archive` (never mutates .git/worktrees), skips unchanged
screenshots below the pixel-delta threshold, generates amplified diff PNGs, and
writes both manifest.json (for Track D agents) and a self-contained report.html
gallery (for manual human review).

Usage:
    python3 scripts/visual-diff.py [--locus PATH] [--assets DIR] [--out DIR]
                                   [--base REF] [--scripts LIST] [--hidpi-scripts LIST]
                                   [--size WxH] [--fuzz PCT] [--min-diff-pct N] [--jobs N]
"""

import argparse
import concurrent.futures
import hashlib
import html
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from dataclasses import asdict, dataclass
from pathlib import Path


# -----------------------------------------------------------------------------
# config & types
# -----------------------------------------------------------------------------

# Capture script stems also rendered at 2x HiDPI by default (--hidpi-scripts).
DEFAULT_HIDPI_SCRIPTS = ("workspace", "curves", "objects_stress", "perf_hud")
# Canonical status categories emitted in manifest.json, report.html, and stdout.
SHOT_STATUSES = ("new", "changed", "deleted", "unchanged")
# 8-byte PNG file header signature checked by png_dims().
PNG_SIG = b"\x89PNG\r\n\x1a\n"
# Delimiter pattern for --scripts and --hidpi-scripts CLI lists (parse_script_list).
SCRIPT_SPLIT_RE = re.compile(r"[\s,]+")


class VisualError(Exception):
    """Expected operational error during headless capture or diffing."""


@dataclass(frozen=True, slots=True)
class ShotResult:
    key: str            # e.g. "1x/workspace_01_startup.png"
    script: str         # e.g. "workspace"
    scale: str          # "1x" or "2x"
    status: str         # "new" | "changed" | "unchanged" | "deleted"
    cur_path: str       # relative to out_dir ("" if deleted)
    base_path: str      # relative to out_dir ("" if new)
    diff_path: str      # relative to out_dir ("" unless changed)
    width: int
    height: int
    diff_pixels: int
    diff_pct: float
    note: str = ""


@dataclass(frozen=True, slots=True)
class RunConfig:
    repo: Path
    locus_bin: Path
    assets_dir: Path
    captures_dir: Path
    out_dir: Path
    base_ref: str
    script_filter: tuple[str, ...]
    hidpi_set: frozenset[str]
    size: str
    fuzz: str
    min_diff_pct: float
    jobs: int


# -----------------------------------------------------------------------------
# file & git helpers
# -----------------------------------------------------------------------------


def _atomic_write_text(dst: Path, text: str) -> None:
    """Write UTF-8 `text` to `dst` atomically via a sibling temp file and os.replace()."""
    tmp = dst.with_name(f".{dst.name}.tmp")
    tmp.write_text(text, encoding="utf-8")
    os.replace(tmp, dst)


def png_dims(path: Path) -> tuple[int, int]:
    """Read (width, height) from a PNG IHDR header without decoding pixel data."""
    with path.open("rb") as f:
        hdr = f.read(24)
    if len(hdr) < 24 or hdr[:8] != PNG_SIG or hdr[12:16] != b"IHDR":
        return 0, 0
    return struct.unpack(">II", hdr[16:24])


def file_sha256(path: Path) -> str:
    """Return the hex SHA-256 digest of a file for fast byte-identical diff short-circuiting."""
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def git_rev_parse(repo: Path, ref: str) -> str | None:
    """Resolve `ref` to a full commit SHA, or return None if it does not exist."""
    proc = subprocess.run(
        ["git", "-C", str(repo), "rev-parse", "--verify", f"{ref}^{{commit}}"],
        capture_output=True,
        text=True,
        check=False,
    )
    return proc.stdout.strip() if proc.returncode == 0 else None


def git_ref_supports_visual_cli(repo: Path, ref: str) -> bool:
    """Return True if commit `ref` supports --shot-dir and --assets-dir headless flags."""
    proc = subprocess.run(
        ["git", "-C", str(repo), "show", f"{ref}:src/locus/main.c"],
        capture_output=True,
        text=True,
        check=False,
    )
    return proc.returncode == 0 and "--shot-dir" in proc.stdout and "--assets-dir" in proc.stdout


def parse_script_list(raw: str) -> tuple[str, ...]:
    """Split a space/comma-separated script list into normalized stems (stripping '.cfg')."""
    if not raw.strip():
        return ()
    return tuple(tok.removesuffix(".cfg") for tok in SCRIPT_SPLIT_RE.split(raw.strip()) if tok)


def discover_scripts(captures_dir: Path, filt: tuple[str, ...]) -> list[Path]:
    """Discover capture .cfg scripts under `captures_dir`, validating any explicit filter."""
    all_cfgs = sorted(captures_dir.glob("*.cfg"))
    if not filt:
        return all_cfgs
    want = set(filt)
    selected = [p for p in all_cfgs if p.stem in want]
    missing = sorted(want - {p.stem for p in selected})
    if missing:
        raise VisualError(f"unknown capture script(s): {', '.join(missing)}")
    return selected


# -----------------------------------------------------------------------------
# capture runner
# -----------------------------------------------------------------------------


def run_capture_job(
    locus_bin: Path,
    assets_dir: Path,
    script_path: Path,
    shot_dir: Path,
    size: str,
    scale: float,
) -> tuple[str, str, list[Path]]:
    """Run one headless capture script at `scale` into a staged dir and move PNGs into `shot_dir`."""
    scale_tag = f"{int(scale)}x" if scale == int(scale) else f"{scale:g}x"
    # Stage into a per-script temp dir so we know exact ownership of each shot file.
    stage_dir = shot_dir / ".stage" / f"{script_path.stem}_{scale_tag}"
    if stage_dir.exists():
        shutil.rmtree(stage_dir)
    stage_dir.mkdir(parents=True, exist_ok=True)

    cmd = [
        str(locus_bin),
        "-H",
        "--software",
        "--no-msaa",
        "--size", size,
        "--scale", f"{scale:g}",
        "--assets-dir", str(assets_dir),
        "--shot-dir", str(stage_dir),
        "-s", str(script_path),
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        err = (proc.stderr or proc.stdout).strip()
        raise VisualError(f"capture failed ({script_path.name} @ {scale_tag}): {err}")

    produced: list[Path] = []
    dst_scale = shot_dir / scale_tag
    dst_scale.mkdir(parents=True, exist_ok=True)
    for src in sorted(stage_dir.rglob("*.png")):
        rel = src.relative_to(stage_dir)
        dst = dst_scale / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.move(str(src), str(dst))
        produced.append(Path(scale_tag) / rel)

    shutil.rmtree(stage_dir, ignore_errors=True)
    return script_path.stem, scale_tag, produced


def run_suite(
    locus_bin: Path,
    scripts: list[Path],
    out_shots: Path,
    cfg: RunConfig,
) -> dict[str, str]:
    """Run all scripts into out_shots and return {rel_key: script_stem}."""
    if out_shots.exists():
        shutil.rmtree(out_shots)
    out_shots.mkdir(parents=True, exist_ok=True)

    tasks: list[tuple[Path, float]] = []
    for sp in scripts:
        tasks.append((sp, 1.0))
        if sp.stem in cfg.hidpi_set:
            tasks.append((sp, 2.0))

    key_to_script: dict[str, str] = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, cfg.jobs)) as ex:
        futs = [
            ex.submit(run_capture_job, locus_bin, cfg.assets_dir, sp, out_shots, cfg.size, sc)
            for sp, sc in tasks
        ]
        for fut in concurrent.futures.as_completed(futs):
            stem, _scale_tag, rels = fut.result()
            for r in rels:
                k = r.as_posix()
                if k in key_to_script:
                    raise VisualError(
                        f"duplicate screenshot path '{k}' produced by both "
                        f"'{key_to_script[k]}' and '{stem}'"
                    )
                key_to_script[k] = stem

    stage_root = out_shots / ".stage"
    if stage_root.exists():
        shutil.rmtree(stage_root, ignore_errors=True)
    return key_to_script


def _export_and_build_base(repo: Path, sha: str, base_ref: str, tmp_root: Path) -> None:
    """Export commit `sha` via read-only `git archive` into `tmp_root` and build `locus`."""
    arch = subprocess.Popen(["git", "-C", str(repo), "archive", sha], stdout=subprocess.PIPE)
    untar = subprocess.run(
        ["tar", "-x", "-C", str(tmp_root)],
        stdin=arch.stdout,
        stderr=subprocess.PIPE,
        check=False,
    )
    assert arch.stdout is not None
    arch.stdout.close()
    if arch.wait() != 0 or untar.returncode != 0:
        raise VisualError(f"failed to export base '{base_ref}' via git archive")

    build_jobs = str(max(1, min(16, os.cpu_count() or 4)))
    mk = subprocess.run(
        ["make", f"-j{build_jobs}", "locus"],
        cwd=str(tmp_root),
        capture_output=True,
        text=True,
        check=False,
    )
    if mk.returncode != 0:
        raise VisualError(f"failed to build base '{base_ref}':\n{mk.stderr[-2000:]}")


def build_base_captures(cfg: RunConfig) -> tuple[str | None, Path | None, str]:
    """Return (short_sha, base_shots_dir, status_note)."""
    sha = git_rev_parse(cfg.repo, cfg.base_ref)
    if not sha:
        return None, None, f"base ref '{cfg.base_ref}' not found; treating all shots as NEW"

    short_sha = sha[:10]
    if not git_ref_supports_visual_cli(cfg.repo, sha):
        return short_sha, None, (
            f"base '{cfg.base_ref}' ({short_sha}) predates --shot-dir/--assets-dir; "
            f"treating all shots as NEW"
        )

    assets_stamp = cfg.assets_dir / ".stamp"
    cache_key_src = json.dumps(
        {
            "sha": sha,
            "size": cfg.size,
            "hidpi": sorted(cfg.hidpi_set),
            "filter": sorted(cfg.script_filter),
            "assets_stamp": assets_stamp.read_text(encoding="utf-8").strip()
            if assets_stamp.is_file()
            else "",
        },
        sort_keys=True,
    )
    cache_hash = hashlib.sha256(cache_key_src.encode("utf-8")).hexdigest()[:12]
    base_dir = cfg.out_dir / f"base-{short_sha}"
    stamp_file = base_dir / ".cache_key"
    if (
        base_dir.is_dir()
        and stamp_file.is_file()
        and stamp_file.read_text(encoding="utf-8").strip() == cache_hash
    ):
        return short_sha, base_dir, f"reused cached baseline {cfg.base_ref} ({short_sha})"

    print(f"[visual] building cached baseline for {cfg.base_ref} ({short_sha})...", flush=True)
    tmp_root = Path(tempfile.mkdtemp(prefix="locus_visual_base_", dir=str(cfg.out_dir)))
    try:
        _export_and_build_base(cfg.repo, sha, cfg.base_ref, tmp_root)
        base_captures = tmp_root / "test/chrome/captures"
        if not base_captures.is_dir():
            return short_sha, None, f"base '{cfg.base_ref}' has no test/chrome/captures/"

        base_scripts = sorted(base_captures.glob("*.cfg"))
        if cfg.script_filter:
            want = set(cfg.script_filter)
            base_scripts = [p for p in base_scripts if p.stem in want]

        run_suite(tmp_root / "build/locus", base_scripts, base_dir, cfg)
        _atomic_write_text(stamp_file, cache_hash + "\n")
        return short_sha, base_dir, f"built baseline {cfg.base_ref} ({short_sha})"
    finally:
        shutil.rmtree(tmp_root, ignore_errors=True)


# -----------------------------------------------------------------------------
# image diffing
# -----------------------------------------------------------------------------


def compare_pngs(
    base_png: Path,
    cur_png: Path,
    diff_png: Path,
    fuzz: str,
    min_diff_pct: float,
    has_magick: bool,
) -> tuple[bool, int, float, str]:
    """Compare two PNGs. Returns (changed, diff_pixels, diff_pct, note)."""
    bw, bh = png_dims(base_png)
    cw, ch = png_dims(cur_png)
    if (bw, bh) != (cw, ch):
        return True, max(bw * bh, cw * ch), 100.0, f"dimensions changed ({bw}x{bh} -> {cw}x{ch})"

    if file_sha256(base_png) == file_sha256(cur_png):
        return False, 0, 0.0, ""

    total_px = max(1, cw * ch)
    if not has_magick:
        return True, total_px, 100.0, "bytes differ (magick unavailable)"

    diff_png.parent.mkdir(parents=True, exist_ok=True)
    proc = subprocess.run(
        [
            "magick",
            "compare",
            "-metric", "AE",
            "-fuzz", fuzz,
            "-highlight-color", "#ff3b5c",
            "-lowlight-color", "rgba(17,19,23,0.72)",
            str(base_png),
            str(cur_png),
            str(diff_png),
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    # ImageMagick compare exits 0 on identical, 1 on diff, 2 on error.
    if proc.returncode not in (0, 1):
        diff_png.unlink(missing_ok=True)
        return True, total_px, 100.0, f"compare error: {proc.stderr.strip()}"

    metric_out = (proc.stderr or proc.stdout).strip()
    metric_str = metric_out.split()[0] if metric_out else "0"
    try:
        diff_px = int(round(float(metric_str)))
    except ValueError:
        diff_px = total_px

    diff_pct = (100.0 * diff_px) / total_px
    if diff_px == 0 or diff_pct < min_diff_pct:
        diff_png.unlink(missing_ok=True)
        return False, diff_px, diff_pct, ""

    return True, diff_px, diff_pct, ""


def _diff_suites(
    cur_dir: Path,
    base_dir: Path | None,
    diff_dir: Path,
    cur_map: dict[str, str],
    cfg: RunConfig,
) -> list[ShotResult]:
    """Compare current captures against cached baseline shots and classify each as new/changed/deleted/unchanged."""
    base_keys: set[str] = set()
    if base_dir and base_dir.is_dir():
        base_keys = {p.relative_to(base_dir).as_posix() for p in sorted(base_dir.rglob("*.png"))}

    has_magick = shutil.which("magick") is not None
    results: list[ShotResult] = []
    for key in sorted(set(cur_map) | base_keys):
        scale_tag = key.split("/", 1)[0] if "/" in key else "1x"
        script_stem = cur_map.get(key, Path(key).stem.split("_", 1)[0])
        in_cur = key in cur_map
        in_base = key in base_keys

        if in_cur and not in_base:
            cur_p = cur_dir / key
            w, h = png_dims(cur_p)
            results.append(ShotResult(
                key=key, script=script_stem, scale=scale_tag, status="new",
                cur_path=cur_p.relative_to(cfg.out_dir).as_posix(),
                base_path="", diff_path="", width=w, height=h,
                diff_pixels=0, diff_pct=0.0,
            ))
            continue

        assert base_dir is not None
        base_p = base_dir / key
        if in_base and not in_cur:
            w, h = png_dims(base_p)
            results.append(ShotResult(
                key=key, script=script_stem, scale=scale_tag, status="deleted",
                cur_path="", base_path=base_p.relative_to(cfg.out_dir).as_posix(),
                diff_path="", width=w, height=h, diff_pixels=0, diff_pct=0.0,
            ))
            continue

        cur_p = cur_dir / key
        diff_p = diff_dir / key
        changed, dpx, dpct, note = compare_pngs(
            base_p, cur_p, diff_p, cfg.fuzz, cfg.min_diff_pct, has_magick
        )
        w, h = png_dims(cur_p)
        results.append(ShotResult(
            key=key, script=script_stem, scale=scale_tag,
            status="changed" if changed else "unchanged",
            cur_path=cur_p.relative_to(cfg.out_dir).as_posix(),
            base_path=base_p.relative_to(cfg.out_dir).as_posix(),
            diff_path=diff_p.relative_to(cfg.out_dir).as_posix() if (changed and diff_p.is_file()) else "",
            width=w, height=h, diff_pixels=dpx, diff_pct=round(dpct, 4), note=note,
        ))
    return results


def _count_statuses(results: list[ShotResult]) -> dict[str, int]:
    """Tally ShotResult counts keyed by each canonical status in SHOT_STATUSES."""
    return {s: sum(1 for r in results if r.status == s) for s in SHOT_STATUSES}


# -----------------------------------------------------------------------------
# html report
# -----------------------------------------------------------------------------

# Inline stylesheet embedded into the self-contained report.html gallery.
REPORT_CSS = """\
  :root {
    color-scheme: dark;
    --bg: #111317; --well: #121419; --panel: #191c22; --hdr: #1e222a;
    --border: #2e3440; --fg: #e2e6ee; --muted: #8e97a8;
    --new: #38bdf8; --chg: #e5a028; --del: #eb6b6b; --ok: #4ade80;
  }
  * { box-sizing: border-box; }
  body { margin: 0; padding: 16px 20px 48px; background: var(--bg); color: var(--fg);
         font: 13px/1.45 "IBM Plex Sans", system-ui, sans-serif; }
  h1 { margin: 0 0 6px; font-size: 16px; }
  .summary { display: flex; flex-wrap: wrap; gap: 8px; align-items: center;
             padding: 10px 12px; background: var(--panel); border: 1px solid var(--border);
             border-radius: 3px; margin-bottom: 16px; }
  .pill { padding: 2px 8px; border-radius: 3px; font: 12px "IBM Plex Mono", monospace;
          border: 1px solid var(--border); background: var(--hdr); }
  .pill.new { border-color: var(--new); color: var(--new); }
  .pill.changed { border-color: var(--chg); color: var(--chg); }
  .pill.deleted { border-color: var(--del); color: var(--del); }
  .pill.unchanged { border-color: var(--ok); color: var(--ok); }
  .note { color: var(--muted); font-size: 12px; margin-left: auto; }
  .card { background: var(--panel); border: 1px solid var(--border); border-radius: 3px;
          margin-bottom: 14px; overflow: hidden; }
  .card-hdr { display: flex; flex-wrap: wrap; gap: 8px; align-items: center;
              padding: 6px 10px; background: var(--hdr); border-bottom: 1px solid var(--border); }
  .badge { padding: 1px 6px; border-radius: 2px; font: 11px "IBM Plex Mono", monospace; }
  .badge.new { background: #1b3446; color: var(--new); border: 1px solid #2c7ca8; }
  .badge.changed { background: #332512; color: var(--chg); border: 1px solid #80581d; }
  .badge.deleted { background: #3a1d22; color: var(--del); border: 1px solid #8c343a; }
  .meta { color: var(--muted); font: 11px "IBM Plex Mono", monospace; }
  .grid3 { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 8px; padding: 8px; }
  .grid1 { display: grid; grid-template-columns: minmax(0, 1fr); gap: 8px; padding: 8px; }
  .pane { background: var(--well); border: 1px solid var(--border); border-radius: 3px; padding: 6px; }
  .pane-hdr { display: flex; justify-content: space-between; margin-bottom: 4px;
              color: var(--muted); font-size: 11px; }
  .pane img { display: block; width: 100%; height: auto; border-radius: 2px; background: #000; }
  a { color: var(--new); text-decoration: none; }
  a:hover { text-decoration: underline; }
  .clean { padding: 20px; background: var(--panel); border: 1px solid var(--border);
           border-radius: 3px; color: var(--ok); }
  details { margin-top: 16px; background: var(--panel); border: 1px solid var(--border);
            border-radius: 3px; padding: 8px 12px; }
  summary { cursor: pointer; color: var(--muted); font-weight: 600; }
  ul { margin: 8px 0 0; padding-left: 18px; }
  li { margin: 2px 0; }"""


def _img_block(label: str, rel: str) -> str:
    """Render one labeled image pane (or empty placeholder) for report.html."""
    if not rel:
        return f'<div class="pane empty"><div class="pane-hdr">{html.escape(label)}</div><div class="none">—</div></div>'
    esc = html.escape(rel)
    return (
        f'<div class="pane">'
        f'<div class="pane-hdr">{html.escape(label)} '
        f'<a href="{esc}" target="_blank">open</a></div>'
        f'<a href="{esc}" target="_blank"><img src="{esc}" loading="lazy"/></a>'
        f'</div>'
    )


def _render_card(r: ShotResult, base_label: str) -> str:
    """Render an HTML gallery card for a single new, changed, or deleted screenshot."""
    badge = f'<span class="badge {r.status}">{r.status.upper()}</span>'
    meta = f"{r.width}×{r.height} · {r.script}.cfg · {r.scale}"
    if r.status == "changed":
        meta += f" · {r.diff_pixels:,} px ({r.diff_pct:.3f}%)"
    if r.note:
        meta += f" · {r.note}"

    if r.status == "changed":
        panes = (
            _img_block(f"Before ({base_label})", r.base_path)
            + _img_block("After (current)", r.cur_path)
            + _img_block("Diff", r.diff_path)
        )
        grid_cls = "grid3"
    elif r.status == "new":
        panes = _img_block("Current", r.cur_path)
        grid_cls = "grid1"
    else:
        panes = _img_block(f"Deleted (was in {base_label})", r.base_path)
        grid_cls = "grid1"

    return (
        f'<section class="card">'
        f'<div class="card-hdr"><strong>{html.escape(r.key)}</strong> {badge}'
        f'<span class="meta">{html.escape(meta)}</span></div>'
        f'<div class="{grid_cls}">{panes}</div>'
        f'</section>'
    )


def write_html_report(
    out_dir: Path,
    base_label: str,
    base_note: str,
    results: list[ShotResult],
) -> Path:
    """Write the offline visual-review HTML gallery (`report.html`) into `out_dir`."""
    counts = _count_statuses(results)
    cards = [_render_card(r, base_label) for r in results if r.status != "unchanged"]
    unchanged_rows = "".join(
        f'<li><code>{html.escape(r.key)}</code> '
        f'<span class="meta">({r.width}×{r.height}, {r.script}.cfg)</span> '
        f'<a href="{html.escape(r.cur_path)}" target="_blank">open</a></li>'
        for r in results
        if r.status == "unchanged"
    )
    body_cards = (
        "\n".join(cards)
        if cards
        else '<div class="clean">All captured screenshots match baseline — nothing to review.</div>'
    )

    page = (
        "<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\"/>\n"
        "<title>Locus Visual Review Report</title>\n"
        f"<style>\n{REPORT_CSS}\n</style>\n</head>\n<body>\n"
        "  <h1>Locus Visual Review Report</h1>\n"
        "  <div class=\"summary\">\n"
        f"    <span class=\"pill new\">NEW {counts['new']}</span>\n"
        f"    <span class=\"pill changed\">CHANGED {counts['changed']}</span>\n"
        f"    <span class=\"pill deleted\">DELETED {counts['deleted']}</span>\n"
        f"    <span class=\"pill unchanged\">UNCHANGED {counts['unchanged']}</span>\n"
        f"    <span class=\"note\">{html.escape(base_note)}</span>\n"
        "  </div>\n"
        f"  {body_cards}\n"
        "  <details>\n"
        f"    <summary>Unchanged screenshots skipped ({counts['unchanged']})</summary>\n"
        f"    <ul>{unchanged_rows}</ul>\n"
        "  </details>\n</body>\n</html>\n"
    )
    report_path = out_dir / "report.html"
    _atomic_write_text(report_path, page)
    return report_path


# -----------------------------------------------------------------------------
# cli
# -----------------------------------------------------------------------------


def _parse_args() -> RunConfig:
    """Parse CLI options into an immutable RunConfig with resolved repository paths."""
    ap = argparse.ArgumentParser(description="Capture & delta-check Locus visual review screenshots.")
    ap.add_argument("--locus", default="build/locus", help="Path to built locus binary")
    ap.add_argument("--assets", default="build/visual/assets", help="Path to synthetic assets dir")
    ap.add_argument("--captures", default="test/chrome/captures", help="Path to capture .cfg directory")
    ap.add_argument("--out", default="build/visual", help="Output directory")
    ap.add_argument("--base", default="master", help="Git ref for baseline comparison (or 'none')")
    ap.add_argument("--scripts", default="", help="Optional space/comma-separated script stems to run")
    ap.add_argument(
        "--hidpi-scripts",
        default=" ".join(DEFAULT_HIDPI_SCRIPTS),
        help="Scripts also captured at 2x HiDPI",
    )
    ap.add_argument("--size", default="1280x800", help="Logical DIP viewport size (WxH)")
    ap.add_argument("--fuzz", default="0.4%", help="ImageMagick per-channel fuzz tolerance")
    ap.add_argument("--min-diff-pct", type=float, default=0.01, help="Min changed pixel %% to flag CHANGED")
    ap.add_argument("--jobs", type=int, default=min(6, os.cpu_count() or 2), help="Parallel capture jobs")
    args = ap.parse_args()

    repo = Path(__file__).resolve().parent.parent
    return RunConfig(
        repo=repo,
        locus_bin=(repo / args.locus).resolve(),
        assets_dir=(repo / args.assets).resolve(),
        captures_dir=(repo / args.captures).resolve(),
        out_dir=(repo / args.out).resolve(),
        base_ref=args.base,
        script_filter=parse_script_list(args.scripts),
        hidpi_set=frozenset(parse_script_list(args.hidpi_scripts)),
        size=args.size,
        fuzz=args.fuzz,
        min_diff_pct=args.min_diff_pct,
        jobs=args.jobs,
    )


def _print_summary(
    base_note: str,
    counts: dict[str, int],
    results: list[ShotResult],
    manifest_path: Path,
    report_path: Path,
) -> None:
    """Print capture summary counts, actionable screenshot deltas, and output paths."""
    print(f"[visual] {base_note}")
    print(
        f"[visual] summary: {counts['new']} new, {counts['changed']} changed, "
        f"{counts['deleted']} deleted, {counts['unchanged']} unchanged (skipped)"
    )
    for r in results:
        if r.status == "unchanged":
            continue
        extra = f" ({r.diff_pixels:,} px / {r.diff_pct:.3f}%)" if r.status == "changed" else ""
        print(f"  [{r.status.upper():7s}] {r.key}{extra}")
    print(f"[visual] manifest: {manifest_path}")
    print(f"[visual] gallery : file://{report_path}")


def _run(cfg: RunConfig) -> None:
    """Execute current captures, baseline build/diff, manifest emission, and HTML report."""
    cfg.out_dir.mkdir(parents=True, exist_ok=True)
    if not cfg.locus_bin.is_file():
        raise VisualError(f"locus binary not found at {cfg.locus_bin} (run `make locus` first)")
    if not cfg.assets_dir.is_dir():
        raise VisualError(f"test assets dir not found at {cfg.assets_dir} (run `make visual-assets` first)")

    scripts = discover_scripts(cfg.captures_dir, cfg.script_filter)
    if not scripts:
        raise VisualError(f"no capture scripts found in {cfg.captures_dir}")

    cur_dir = cfg.out_dir / "cur"
    diff_dir = cfg.out_dir / "diff"
    if diff_dir.exists():
        shutil.rmtree(diff_dir)

    hidpi_active = sorted(cfg.hidpi_set & {s.stem for s in scripts})
    print(
        f"[visual] capturing {len(scripts)} script(s) "
        f"(2x HiDPI: {', '.join(hidpi_active) or 'none'})...",
        flush=True,
    )
    cur_map = run_suite(cfg.locus_bin, scripts, cur_dir, cfg)

    if cfg.base_ref.lower() == "none":
        base_sha, base_dir, base_note = None, None, "baseline comparison disabled (VISUAL_BASE=none)"
    else:
        base_sha, base_dir, base_note = build_base_captures(cfg)

    results = _diff_suites(cur_dir, base_dir, diff_dir, cur_map, cfg)
    counts = _count_statuses(results)
    manifest = {
        "base_ref": cfg.base_ref,
        "base_sha": base_sha,
        "base_note": base_note,
        "out_dir": str(cfg.out_dir),
        "counts": counts,
        "shots": [asdict(r) for r in results],
    }
    manifest_path = cfg.out_dir / "manifest.json"
    _atomic_write_text(manifest_path, json.dumps(manifest, indent=2) + "\n")
    report_path = write_html_report(cfg.out_dir, cfg.base_ref, base_note, results)
    _print_summary(base_note, counts, results, manifest_path, report_path)


def main() -> int:
    """CLI entrypoint wrapping _run() to format VisualError cleanly on stderr."""
    cfg = _parse_args()
    try:
        _run(cfg)
    except VisualError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
