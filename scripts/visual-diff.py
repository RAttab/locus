#!/usr/bin/env python3
"""Run curated Locus headless visual captures, diff against a base ref, and emit a report.

Uses --software (llvmpipe) + --no-msaa + synthetic SVG assets for deterministic
captures. Caches base-ref captures by git commit SHA under build/visual/base-<sha>/
using read-only `git archive` (never mutates .git/worktrees), skips unchanged
screenshots below the pixel-delta threshold, generates amplified diff PNGs, and
writes both manifest.json (for Track D agents) and a self-contained report.html
gallery (for manual human review).
"""

from __future__ import annotations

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
from dataclasses import dataclass, asdict
from pathlib import Path


DEFAULT_HIDPI_SCRIPTS = ("workspace", "curves")
PNG_SIG = b"\x89PNG\r\n\x1a\n"


@dataclass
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


def png_dims(path: Path) -> tuple[int, int]:
    with path.open("rb") as f:
        hdr = f.read(24)
    if len(hdr) < 24 or hdr[:8] != PNG_SIG or hdr[12:16] != b"IHDR":
        return 0, 0
    return struct.unpack(">II", hdr[16:24])


def file_sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def git_rev_parse(repo: Path, ref: str) -> str | None:
    proc = subprocess.run(
        ["git", "-C", str(repo), "rev-parse", "--verify", f"{ref}^{{commit}}"],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        return None
    return proc.stdout.strip()


def git_ref_supports_visual_cli(repo: Path, ref: str) -> bool:
    proc = subprocess.run(
        ["git", "-C", str(repo), "show", f"{ref}:src/locus/main.c"],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        return False
    return "--shot-dir" in proc.stdout and "--assets-dir" in proc.stdout


def parse_script_list(raw: str) -> list[str]:
    if not raw.strip():
        return []
    return [tok.removesuffix(".cfg") for tok in re.split(r"[\s,]+", raw.strip()) if tok]


def discover_scripts(captures_dir: Path, filt: list[str]) -> list[Path]:
    all_cfgs = sorted(captures_dir.glob("*.cfg"))
    if not filt:
        return all_cfgs
    want = set(filt)
    selected = [p for p in all_cfgs if p.stem in want]
    missing = sorted(want - {p.stem for p in selected})
    if missing:
        sys.exit(f"error: unknown capture script(s): {', '.join(missing)}")
    return selected


def run_capture_job(
    locus_bin: Path,
    assets_dir: Path,
    script_path: Path,
    shot_dir: Path,
    size: str,
    scale: float,
) -> tuple[str, str, list[Path]]:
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
    proc = subprocess.run(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        err = (proc.stderr or proc.stdout).strip()
        raise RuntimeError(f"capture failed ({script_path.name} @ {scale_tag}): {err}")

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
    assets_dir: Path,
    scripts: list[Path],
    hidpi_set: set[str],
    out_shots: Path,
    size: str,
    jobs: int,
) -> dict[str, str]:
    """Run all scripts into out_shots and return {rel_key: script_stem}."""
    if out_shots.exists():
        shutil.rmtree(out_shots)
    out_shots.mkdir(parents=True, exist_ok=True)

    tasks: list[tuple[Path, float]] = []
    for sp in scripts:
        tasks.append((sp, 1.0))
        if sp.stem in hidpi_set:
            tasks.append((sp, 2.0))

    key_to_script: dict[str, str] = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, jobs)) as ex:
        futs = [
            ex.submit(run_capture_job, locus_bin, assets_dir, sp, out_shots, size, sc)
            for sp, sc in tasks
        ]
        for fut in concurrent.futures.as_completed(futs):
            stem, _scale_tag, rels = fut.result()
            for r in rels:
                k = r.as_posix()
                if k in key_to_script:
                    raise RuntimeError(
                        f"duplicate screenshot path '{k}' produced by both "
                        f"'{key_to_script[k]}' and '{stem}'"
                    )
                key_to_script[k] = stem

    stage_root = out_shots / ".stage"
    if stage_root.exists():
        shutil.rmtree(stage_root, ignore_errors=True)
    return key_to_script


def build_base_captures(
    repo: Path,
    base_ref: str,
    assets_dir: Path,
    out_dir: Path,
    hidpi_set: set[str],
    script_filter: list[str],
    size: str,
    jobs: int,
) -> tuple[str | None, Path | None, str]:
    """Return (short_sha, base_shots_dir, status_note)."""
    sha = git_rev_parse(repo, base_ref)
    if not sha:
        return None, None, f"base ref '{base_ref}' not found; treating all shots as NEW"

    short_sha = sha[:10]
    if not git_ref_supports_visual_cli(repo, sha):
        return short_sha, None, (
            f"base '{base_ref}' ({short_sha}) predates --shot-dir/--assets-dir; "
            f"treating all shots as NEW"
        )

    cache_key_src = json.dumps(
        {
            "sha": sha,
            "size": size,
            "hidpi": sorted(hidpi_set),
            "filter": sorted(script_filter),
            "assets_stamp": (assets_dir / ".stamp").read_text(encoding="utf-8").strip()
            if (assets_dir / ".stamp").is_file()
            else "",
        },
        sort_keys=True,
    )
    cache_hash = hashlib.sha256(cache_key_src.encode("utf-8")).hexdigest()[:12]
    base_dir = out_dir / f"base-{short_sha}"
    stamp_file = base_dir / ".cache_key"
    if base_dir.is_dir() and stamp_file.is_file() and stamp_file.read_text(encoding="utf-8").strip() == cache_hash:
        return short_sha, base_dir, f"reused cached baseline {base_ref} ({short_sha})"

    print(f"[visual] building cached baseline for {base_ref} ({short_sha})...", flush=True)
    tmp_root = Path(tempfile.mkdtemp(prefix="locus_visual_base_", dir=str(out_dir)))
    try:
        arch = subprocess.Popen(
            ["git", "-C", str(repo), "archive", sha],
            stdout=subprocess.PIPE,
        )
        untar = subprocess.run(
            ["tar", "-x", "-C", str(tmp_root)],
            stdin=arch.stdout,
            stderr=subprocess.PIPE,
            check=False,
        )
        assert arch.stdout is not None
        arch.stdout.close()
        arch_rc = arch.wait()
        if arch_rc != 0 or untar.returncode != 0:
            raise RuntimeError(f"failed to export base '{base_ref}' via git archive")

        build_jobs = str(max(1, min(16, os.cpu_count() or 4)))
        mk = subprocess.run(
            ["make", f"-j{build_jobs}", "locus"],
            cwd=str(tmp_root),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
        if mk.returncode != 0:
            raise RuntimeError(f"failed to build base '{base_ref}':\n{mk.stderr[-2000:]}")

        base_captures = tmp_root / "test/chrome/captures"
        if not base_captures.is_dir():
            return short_sha, None, f"base '{base_ref}' has no test/chrome/captures/"

        base_scripts = sorted(base_captures.glob("*.cfg"))
        if script_filter:
            want = set(script_filter)
            base_scripts = [p for p in base_scripts if p.stem in want]

        run_suite(
            tmp_root / "build/locus",
            assets_dir,
            base_scripts,
            hidpi_set,
            base_dir,
            size,
            jobs,
        )
        stamp_file.write_text(cache_hash + "\n", encoding="utf-8")
        return short_sha, base_dir, f"built baseline {base_ref} ({short_sha})"
    finally:
        shutil.rmtree(tmp_root, ignore_errors=True)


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
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        check=False,
    )
    # ImageMagick compare exits 0 on identical, 1 on diff, 2 on error.
    if proc.returncode not in (0, 1):
        diff_png.unlink(missing_ok=True)
        return True, total_px, 100.0, f"compare error: {proc.stderr.strip()}"

    metric_str = (proc.stderr or proc.stdout).strip().split()[0] if (proc.stderr or proc.stdout).strip() else "0"
    try:
        diff_px = int(round(float(metric_str)))
    except ValueError:
        diff_px = total_px

    diff_pct = (100.0 * diff_px) / total_px
    if diff_px == 0 or diff_pct < min_diff_pct:
        diff_png.unlink(missing_ok=True)
        return False, diff_px, diff_pct, ""

    return True, diff_px, diff_pct, ""


def write_html_report(
    out_dir: Path,
    base_label: str,
    base_note: str,
    results: list[ShotResult],
) -> Path:
    counts = {s: sum(1 for r in results if r.status == s) for s in ("new", "changed", "deleted", "unchanged")}
    actionable = [r for r in results if r.status in ("new", "changed", "deleted")]
    unchanged = [r for r in results if r.status == "unchanged"]

    def img_block(label: str, rel: str) -> str:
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

    cards: list[str] = []
    for r in actionable:
        badge = f'<span class="badge {r.status}">{r.status.upper()}</span>'
        meta = f"{r.width}×{r.height} · {r.script}.cfg · {r.scale}"
        if r.status == "changed":
            meta += f" · {r.diff_pixels:,} px ({r.diff_pct:.3f}%)"
        if r.note:
            meta += f" · {r.note}"
        if r.status == "changed":
            panes = (
                img_block("Before (" + base_label + ")", r.base_path)
                + img_block("After (current)", r.cur_path)
                + img_block("Diff", r.diff_path)
            )
            grid_cls = "grid3"
        elif r.status == "new":
            panes = img_block("Current", r.cur_path)
            grid_cls = "grid1"
        else:
            panes = img_block("Deleted (was in " + base_label + ")", r.base_path)
            grid_cls = "grid1"

        cards.append(
            f'<section class="card">'
            f'<div class="card-hdr"><strong>{html.escape(r.key)}</strong> {badge}'
            f'<span class="meta">{html.escape(meta)}</span></div>'
            f'<div class="{grid_cls}">{panes}</div>'
            f'</section>'
        )

    unchanged_rows = "".join(
        f'<li><code>{html.escape(r.key)}</code> '
        f'<span class="meta">({r.width}×{r.height}, {r.script}.cfg)</span> '
        f'<a href="{html.escape(r.cur_path)}" target="_blank">open</a></li>'
        for r in unchanged
    )

    body_cards = (
        "\n".join(cards)
        if cards
        else '<div class="clean">All captured screenshots match baseline — nothing to review.</div>'
    )

    page = f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<title>Locus Visual Review Report</title>
<style>
  :root {{
    color-scheme: dark;
    --bg: #111317; --well: #121419; --panel: #191c22; --hdr: #1e222a;
    --border: #2e3440; --fg: #e2e6ee; --muted: #8e97a8;
    --new: #38bdf8; --chg: #e5a028; --del: #eb6b6b; --ok: #4ade80;
  }}
  * {{ box-sizing: border-box; }}
  body {{ margin: 0; padding: 16px 20px 48px; background: var(--bg); color: var(--fg);
          font: 13px/1.45 "IBM Plex Sans", system-ui, sans-serif; }}
  h1 {{ margin: 0 0 6px; font-size: 16px; }}
  .summary {{ display: flex; flex-wrap: wrap; gap: 8px; align-items: center;
              padding: 10px 12px; background: var(--panel); border: 1px solid var(--border);
              border-radius: 3px; margin-bottom: 16px; }}
  .pill {{ padding: 2px 8px; border-radius: 3px; font: 12px "IBM Plex Mono", monospace;
           border: 1px solid var(--border); background: var(--hdr); }}
  .pill.new {{ border-color: var(--new); color: var(--new); }}
  .pill.changed {{ border-color: var(--chg); color: var(--chg); }}
  .pill.deleted {{ border-color: var(--del); color: var(--del); }}
  .pill.unchanged {{ border-color: var(--ok); color: var(--ok); }}
  .note {{ color: var(--muted); font-size: 12px; margin-left: auto; }}
  .card {{ background: var(--panel); border: 1px solid var(--border); border-radius: 3px;
           margin-bottom: 14px; overflow: hidden; }}
  .card-hdr {{ display: flex; flex-wrap: wrap; gap: 8px; align-items: center;
               padding: 6px 10px; background: var(--hdr); border-bottom: 1px solid var(--border); }}
  .badge {{ padding: 1px 6px; border-radius: 2px; font: 11px "IBM Plex Mono", monospace; }}
  .badge.new {{ background: #1b3446; color: var(--new); border: 1px solid #2c7ca8; }}
  .badge.changed {{ background: #332512; color: var(--chg); border: 1px solid #80581d; }}
  .badge.deleted {{ background: #3a1d22; color: var(--del); border: 1px solid #8c343a; }}
  .meta {{ color: var(--muted); font: 11px "IBM Plex Mono", monospace; }}
  .grid3 {{ display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 8px; padding: 8px; }}
  .grid1 {{ display: grid; grid-template-columns: minmax(0, 1fr); gap: 8px; padding: 8px; }}
  .pane {{ background: var(--well); border: 1px solid var(--border); border-radius: 3px; padding: 6px; }}
  .pane-hdr {{ display: flex; justify-content: space-between; margin-bottom: 4px;
               color: var(--muted); font-size: 11px; }}
  .pane img {{ display: block; width: 100%; height: auto; border-radius: 2px; background: #000; }}
  a {{ color: var(--new); text-decoration: none; }}
  a:hover {{ text-decoration: underline; }}
  .clean {{ padding: 20px; background: var(--panel); border: 1px solid var(--border);
            border-radius: 3px; color: var(--ok); }}
  details {{ margin-top: 16px; background: var(--panel); border: 1px solid var(--border);
             border-radius: 3px; padding: 8px 12px; }}
  summary {{ cursor: pointer; color: var(--muted); font-weight: 600; }}
  ul {{ margin: 8px 0 0; padding-left: 18px; }}
  li {{ margin: 2px 0; }}
</style>
</head>
<body>
  <h1>Locus Visual Review Report</h1>
  <div class="summary">
    <span class="pill new">NEW {counts["new"]}</span>
    <span class="pill changed">CHANGED {counts["changed"]}</span>
    <span class="pill deleted">DELETED {counts["deleted"]}</span>
    <span class="pill unchanged">UNCHANGED {counts["unchanged"]}</span>
    <span class="note">{html.escape(base_note)}</span>
  </div>
  {body_cards}
  <details>
    <summary>Unchanged screenshots skipped ({counts["unchanged"]})</summary>
    <ul>{unchanged_rows}</ul>
  </details>
</body>
</html>
"""
    report_path = out_dir / "report.html"
    report_path.write_text(page, encoding="utf-8")
    return report_path


def main() -> int:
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
    locus_bin = (repo / args.locus).resolve()
    assets_dir = (repo / args.assets).resolve()
    captures_dir = (repo / args.captures).resolve()
    out_dir = (repo / args.out).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    if not locus_bin.is_file():
        sys.exit(f"error: locus binary not found at {locus_bin} (run `make locus` first)")
    if not assets_dir.is_dir():
        sys.exit(f"error: test assets dir not found at {assets_dir} (run `make visual-assets` first)")

    script_filter = parse_script_list(args.scripts)
    hidpi_set = set(parse_script_list(args.hidpi_scripts))
    scripts = discover_scripts(captures_dir, script_filter)
    if not scripts:
        sys.exit(f"error: no capture scripts found in {captures_dir}")

    cur_dir = out_dir / "cur"
    diff_dir = out_dir / "diff"
    if diff_dir.exists():
        shutil.rmtree(diff_dir)

    print(
        f"[visual] capturing {len(scripts)} script(s) "
        f"(2x HiDPI: {', '.join(sorted(hidpi_set & {s.stem for s in scripts})) or 'none'})...",
        flush=True,
    )
    cur_map = run_suite(locus_bin, assets_dir, scripts, hidpi_set, cur_dir, args.size, args.jobs)

    base_sha: str | None = None
    base_dir: Path | None = None
    if args.base.lower() == "none":
        base_note = "baseline comparison disabled (VISUAL_BASE=none)"
    else:
        base_sha, base_dir, base_note = build_base_captures(
            repo, args.base, assets_dir, out_dir, hidpi_set, script_filter, args.size, args.jobs
        )

    base_keys: set[str] = set()
    if base_dir and base_dir.is_dir():
        for p in sorted(base_dir.rglob("*.png")):
            base_keys.add(p.relative_to(base_dir).as_posix())

    has_magick = shutil.which("magick") is not None
    all_keys = sorted(set(cur_map.keys()) | base_keys)
    results: list[ShotResult] = []

    for key in all_keys:
        scale_tag = key.split("/", 1)[0] if "/" in key else "1x"
        in_cur = key in cur_map
        in_base = key in base_keys
        script_stem = cur_map.get(key, Path(key).stem.split("_", 1)[0])

        if in_cur and not in_base:
            cur_p = cur_dir / key
            w, h = png_dims(cur_p)
            results.append(ShotResult(
                key=key, script=script_stem, scale=scale_tag, status="new",
                cur_path=cur_p.relative_to(out_dir).as_posix(),
                base_path="", diff_path="", width=w, height=h,
                diff_pixels=0, diff_pct=0.0,
            ))
        elif in_base and not in_cur:
            assert base_dir is not None
            base_p = base_dir / key
            w, h = png_dims(base_p)
            results.append(ShotResult(
                key=key, script=script_stem, scale=scale_tag, status="deleted",
                cur_path="", base_path=base_p.relative_to(out_dir).as_posix(),
                diff_path="", width=w, height=h, diff_pixels=0, diff_pct=0.0,
            ))
        else:
            assert base_dir is not None
            cur_p = cur_dir / key
            base_p = base_dir / key
            diff_p = diff_dir / key
            changed, dpx, dpct, note = compare_pngs(
                base_p, cur_p, diff_p, args.fuzz, args.min_diff_pct, has_magick
            )
            w, h = png_dims(cur_p)
            results.append(ShotResult(
                key=key, script=script_stem, scale=scale_tag,
                status="changed" if changed else "unchanged",
                cur_path=cur_p.relative_to(out_dir).as_posix(),
                base_path=base_p.relative_to(out_dir).as_posix(),
                diff_path=diff_p.relative_to(out_dir).as_posix() if (changed and diff_p.is_file()) else "",
                width=w, height=h, diff_pixels=dpx, diff_pct=round(dpct, 4), note=note,
            ))

    manifest = {
        "base_ref": args.base,
        "base_sha": base_sha,
        "base_note": base_note,
        "out_dir": str(out_dir),
        "counts": {
            s: sum(1 for r in results if r.status == s)
            for s in ("new", "changed", "deleted", "unchanged")
        },
        "shots": [asdict(r) for r in results],
    }
    manifest_path = out_dir / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    report_path = write_html_report(out_dir, args.base, base_note, results)

    counts = manifest["counts"]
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
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
