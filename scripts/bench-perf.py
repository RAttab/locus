#!/usr/bin/env python3
"""Perf stat, Inferno flamegraph, diff, and annotate driver for Locus benchmarks.

Uses `perf -D -1 --control=fifo:<ctl>,<ack>` paired with `--perf-ctl <ctl>:<ack>`
so setup, warmup, and teardown are excluded from hardware counter and sampling runs.

Usage:
    python3 scripts/bench-perf.py stat --case <case> [--suite <suite>]
    python3 scripts/bench-perf.py flame --case <case> [--suite <suite>]
    python3 scripts/bench-perf.py flame-live [--locus build/locus] [--all | --pid <pid>] [--] [locus_args...]
    python3 scripts/bench-perf.py stat-live [--locus build/locus] [--all | --pid <pid>] [--] [locus_args...]
    python3 scripts/bench-perf.py report <telemetry.json>
    python3 scripts/bench-perf.py flame-diff --a <a.folded> --b <b.folded>
    python3 scripts/bench-perf.py annotate [--data <perf.data>] [--sym <func>]
    python3 scripts/bench-perf.py clean [--all]
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

from bench import (
    DEFAULT_SUITES,
    atomic_write_text,
    fmt_dirty,
    gpu_ms_color,
    maybe_reexec_perf_profile,
    style,
    use_color,
)


# -----------------------------------------------------------------------------
# constants & types
# -----------------------------------------------------------------------------

# Output roots under git-ignored .bench/.
BENCH_DIR = Path(".bench")
PERF_DIR = BENCH_DIR / "perf"
FLAME_DIR = BENCH_DIR / "flames"
LIVE_DIR = BENCH_DIR / "live"

# Rolling retention caps for ephemeral profiling artifacts.
KEEP_FLAMES = 20
KEEP_PERF_DATA = 3
KEEP_STAT_FILES = 20
KEEP_LIVE_FILES = 20

# Two un-multiplexed user-space HW counter groups tuned for Zen 4 PMU width.
STAT_PASS_A = "cycles:u,instructions:u,branches:u,branch-misses:u"
STAT_PASS_B = (
    "cache-references:u,cache-misses:u,L1-dcache-loads:u,"
    "L1-dcache-load-misses:u,dTLB-load-misses:u,task-clock,page-faults,context-switches"
)

# Sanitizer for output directory/file stem names.
SAFE_STEM_RE = re.compile(r"[^A-Za-z0-9._-]+")


class PerfToolError(Exception):
    """Expected operational error in scripts/bench-perf.py."""


@dataclass(frozen=True, slots=True)
class StatCounter:
    event: str
    value: float
    unit: str
    pct_running: float


# -----------------------------------------------------------------------------
# helpers
# -----------------------------------------------------------------------------


def _require_tool(name: str, hint: str = "") -> None:
    """Verify external binary `name` exists on PATH or raise PerfToolError."""
    if shutil.which(name):
        return
    msg = f"required tool '{name}' not found in PATH"
    if hint:
        msg += f" ({hint})"
    raise PerfToolError(msg)


def _atomic_write_bytes(dst: Path, data: bytes) -> None:
    """Atomically write raw `data` bytes to `dst` via sibling temp file and os.replace()."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(f".{dst.name}.tmp.{os.getpid()}")
    tmp.write_bytes(data)
    os.replace(tmp, dst)


def _safe_stem(name: str) -> str:
    """Sanitize a benchmark case or path fragment into a safe filename stem."""
    return SAFE_STEM_RE.sub("_", name).strip("_") or "case"


def _dir_size_bytes(path: Path) -> int:
    """Return total byte size of a file or directory tree (ignoring missing paths)."""
    if not path.exists() and not path.is_symlink():
        return 0
    if path.is_symlink() or path.is_file():
        try:
            return path.stat(follow_symlinks=False).st_size
        except OSError:
            return 0
    total = 0
    for root, _, files in os.walk(path):
        for fn in files:
            try:
                total += (Path(root) / fn).stat(follow_symlinks=False).st_size
            except OSError:
                pass
    return total


def _is_empty_flame_dir(d: Path) -> bool:
    """Return True if a flame dir contains no useful SVG, folded stacks, or telemetry."""
    try:
        entries = list(d.iterdir())
    except OSError:
        return False
    for p in entries:
        if p.name in ("flamegraph.svg", "diff.svg", "stacks.folded", "telemetry.json"):
            try:
                if p.stat().st_size > 0:
                    return False
            except OSError:
                pass
    return True


def _update_latest_symlink(target_dir: Path | None) -> None:
    """Atomically update `.bench/flames/latest` to point to `target_dir` (or remove it)."""
    link = FLAME_DIR / "latest"
    if target_dir is None:
        if link.is_symlink() or link.exists():
            try:
                link.unlink()
            except OSError:
                pass
        return
    tmp = FLAME_DIR / f".latest.tmp.{os.getpid()}"
    try:
        if tmp.is_symlink() or tmp.exists():
            tmp.unlink()
        os.symlink(target_dir.name, tmp)
        os.replace(tmp, link)
    except OSError:
        if tmp.is_symlink():
            try:
                tmp.unlink()
            except OSError:
                pass


def _prune_flames(
    keep_runs: int = KEEP_FLAMES,
    keep_data: int = KEEP_PERF_DATA,
    preserve_data: Path | None = None,
) -> None:
    """Prune empty/old flame dirs, strip old `perf.data` blobs, and refresh `latest` link."""
    if not FLAME_DIR.is_dir():
        return

    dirs: list[tuple[float, str, Path]] = []
    for p in FLAME_DIR.iterdir():
        if p.is_symlink() or not p.is_dir():
            continue
        if _is_empty_flame_dir(p):
            shutil.rmtree(p, ignore_errors=True)
            continue
        try:
            mtime = p.stat().st_mtime
        except OSError:
            continue
        dirs.append((mtime, p.name, p))

    dirs.sort(key=lambda item: (item[0], item[1]), reverse=True)
    kept: list[Path] = []
    data_kept = 0
    for idx, (_, _, d) in enumerate(dirs):
        if idx >= keep_runs:
            shutil.rmtree(d, ignore_errors=True)
            continue
        kept.append(d)
        pdata = d / "perf.data"
        if pdata.is_file():
            if d == preserve_data or data_kept < keep_data:
                data_kept += 1
            else:
                try:
                    pdata.unlink()
                except OSError:
                    pass

    _update_latest_symlink(kept[0] if kept else None)


def _prune_files(directory: Path, keep: int) -> None:
    """Keep only the newest `keep` regular files in `directory`."""
    if not directory.is_dir():
        return
    files: list[tuple[float, str, Path]] = []
    for p in directory.iterdir():
        if p.is_symlink() or not p.is_file():
            continue
        try:
            files.append((p.stat().st_mtime, p.name, p))
        except OSError:
            continue
    files.sort(key=lambda item: (item[0], item[1]), reverse=True)
    for _, _, p in files[keep:]:
        try:
            p.unlink()
        except OSError:
            pass


def _resolve_case_binary(
    bin_dir: Path,
    case: str,
    suite: str | None,
    map_path: str | None = None,
) -> Path:
    """Locate the unique benchmark binary and case owning `case` via `--list`."""
    candidates = [suite] if suite else list(DEFAULT_SUITES)
    needle = case.lower()
    matches: list[tuple[Path, str]] = []

    for s in candidates:
        bp = bin_dir / s
        if not bp.is_file():
            continue
        list_cmd = [str(bp), "--list"]
        if map_path:
            list_cmd.extend(["--map", map_path])
        proc = subprocess.run(list_cmd, capture_output=True, text=True, check=False)
        if proc.returncode != 0:
            continue
        for line in proc.stdout.splitlines():
            full = line.split("\t", 1)[0].strip()
            short = full.split("/", 1)[-1]
            if needle == full.lower() or needle == short.lower() or needle in full.lower():
                matches.append((bp, full))

    if not matches:
        raise PerfToolError(f"no benchmark case matching '{case}' in {bin_dir}")
    if len(matches) > 1:
        opts = ", ".join(f"{bp.name}:{full}" for bp, full in matches)
        raise PerfToolError(
            f"case '{case}' matched multiple cases ({opts}); pass an exact <group>/<name>"
        )
    return matches[0][0]


def _clamp_freq(req_freq: int) -> int:
    """Clamp requested perf sampling frequency to kernel perf_event_max_sample_rate."""
    try:
        raw = Path("/proc/sys/kernel/perf_event_max_sample_rate").read_text(encoding="utf-8")
        cap = int(raw.strip())
        if cap > 0:
            return min(req_freq, cap)
    except (OSError, ValueError):
        pass
    return req_freq


def _bench_extra_args(args: argparse.Namespace) -> list[str]:
    """Build trailing benchmark flags forwarded past `--` to the bench binary."""
    out: list[str] = ["--filter", args.case]
    if getattr(args, "iters", None) is not None:
        out.extend(["--iters", str(args.iters)])
    if getattr(args, "warmup", None) is not None:
        out.extend(["--warmup", str(args.warmup)])
    min_time = getattr(args, "min_time", None)
    if min_time is not None and min_time > 0.0:
        out.extend(["--min-time", f"{min_time:.3f}"])
    if getattr(args, "quick", False):
        out.append("--quick")
    if getattr(args, "map", None):
        out.extend(["--map", args.map])
    if getattr(args, "gpu", None):
        out.extend(["--gpu", args.gpu])
    if getattr(args, "assets_dir", None):
        out.extend(["--assets-dir", args.assets_dir])
    return out


def _parse_perf_stat_json(stderr_text: str) -> dict[str, StatCounter]:
    """Parse `perf stat -j` JSON lines from stderr into event -> StatCounter."""
    counters: dict[str, StatCounter] = {}
    for line in stderr_text.splitlines():
        s = line.strip()
        if not s.startswith("{"):
            continue
        try:
            obj = json.loads(s)
        except json.JSONDecodeError:
            continue
        if not isinstance(obj, dict) or "event" not in obj:
            continue
        raw_val = obj.get("counter-value", "0")
        try:
            val = float(raw_val)
        except (TypeError, ValueError):
            continue
        ev = str(obj["event"])
        counters[ev] = StatCounter(
            event=ev,
            value=val,
            unit=str(obj.get("unit", "")),
            pct_running=float(obj.get("pcnt-running", 100.0)),
        )
    return counters


# -----------------------------------------------------------------------------
# subcommands
# -----------------------------------------------------------------------------


def _run_stat_pass(bin_path: Path, events: str, bench_args: list[str]) -> dict[str, StatCounter]:
    """Execute one FIFO-gated `perf stat -j` pass and return parsed counters."""
    with tempfile.TemporaryDirectory(prefix="locus_perf_") as tmpdir:
        ctl = Path(tmpdir) / "ctl.fifo"
        ack = Path(tmpdir) / "ack.fifo"
        os.mkfifo(ctl)
        os.mkfifo(ack)

        cmd = [
            "perf", "stat", "-j", "-D", "-1",
            "--control", f"fifo:{ctl},{ack}",
            "-e", events,
            "--", str(bin_path), "--perf-ctl", f"{ctl}:{ack}",
            *bench_args,
        ]
        proc = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            check=False,
            env={**os.environ, "LC_ALL": "C"},
        )
        if proc.returncode != 0:
            raise PerfToolError(f"perf stat failed: {proc.stderr.strip() or proc.stdout.strip()}")
        return _parse_perf_stat_json(proc.stderr)


def _print_stat_report(
    title: str,
    merged: dict[str, StatCounter],
    out_path: Path,
    meta: dict[str, object],
) -> None:
    """Print HW counter table + derived ratios and save JSON report to `out_path`."""
    if not merged:
        raise PerfToolError("perf stat produced no readable counters")

    color = use_color()
    muxed = [c.event for c in merged.values() if c.pct_running < 99.9]
    if muxed:
        print(f"warning: multiplexed counters detected: {', '.join(muxed)}", file=sys.stderr)

    cyc = merged.get("cycles:u")
    ins = merged.get("instructions:u")
    br = merged.get("branches:u")
    brm = merged.get("branch-misses:u")
    l1l = merged.get("L1-dcache-loads:u")
    l1m = merged.get("L1-dcache-load-misses:u")
    llcr = merged.get("cache-references:u")
    llcm = merged.get("cache-misses:u")

    ipc = (ins.value / cyc.value) if (ins and cyc and cyc.value > 0.0) else 0.0
    br_pct = (brm.value / br.value * 100.0) if (brm and br and br.value > 0.0) else 0.0
    l1_pct = (l1m.value / l1l.value * 100.0) if (l1m and l1l and l1l.value > 0.0) else 0.0
    llc_pct = (llcm.value / llcr.value * 100.0) if (llcm and llcr and llcr.value > 0.0) else 0.0

    print(f"\n{style(f'[perf stat: {title}]', '1;36', color)}")
    hdr = f"  {'Event':<28} {'Value':>16}  {'Unit':<6}  {'Running':>8}"
    print(style(hdr, "2", color))
    print(style("  " + "-" * (len(hdr) - 2), "2", color))
    for ev, c in merged.items():
        run_raw = f"{c.pct_running:>7.1f}%"
        run_s = style(run_raw, "33", color) if c.pct_running < 99.9 else style(run_raw, "2", color)
        print(f"  {ev:<28} {c.value:>16,.1f}  {c.unit:<6}  {run_s}")

    parts = [
        f"IPC={style(f'{ipc:.3f}', '32' if ipc >= 2.0 else ('33' if ipc < 1.0 else ''), color)}",
        f"branch-miss={style(f'{br_pct:.2f}%', '31' if br_pct >= 5.0 else ('33' if br_pct >= 2.0 else '32'), color)}",
    ]
    if l1l and l1l.value > 0.0:
        parts.append(
            f"L1D-miss={style(f'{l1_pct:.2f}%', '31' if l1_pct >= 10.0 else ('33' if l1_pct >= 5.0 else '32'), color)}"
        )
    if llcr and llcr.value > 0.0:
        parts.append(
            f"LLC-miss={style(f'{llc_pct:.2f}%', '31' if llc_pct >= 25.0 else ('33' if llc_pct >= 10.0 else '32'), color)}"
        )
    print(f"\n  {style('Derived:', '1', color)} " + "  ".join(parts))

    doc = {
        **meta,
        "derived": {
            "ipc": ipc,
            "branch_miss_pct": br_pct,
            "l1d_miss_pct": l1_pct,
            "llc_miss_pct": llc_pct,
        },
        "counters": {
            k: {"value": v.value, "unit": v.unit, "pct_running": v.pct_running}
            for k, v in merged.items()
        },
    }
    atomic_write_text(out_path, json.dumps(doc, indent=2) + "\n")
    _prune_files(PERF_DIR, KEEP_STAT_FILES)
    print(style(f"  Saved:   {out_path}", "2", color))


def _print_live_telemetry(path: Path) -> None:
    """Print a compact summary of a live telemetry JSON written by `engine_perf_rec_stop`."""
    if not path.is_file():
        return
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        print(f"warning: unable to read telemetry {path}: {exc}", file=sys.stderr)
        return

    color = use_color()
    frames = int(doc.get("frames_count", 0))
    dropped = int(doc.get("dropped_frames", 0))
    dur_ms = float(doc.get("duration_ms", 0.0))
    gl = doc.get("gl") or {}
    ren = gl.get("renderer") or "N/A"
    summary = doc.get("summary") or {}
    vram = doc.get("vram") or {}

    drop_s = style(f" (dropped={dropped})", "33", color) if dropped else ""
    print(f"\n{style(f'[live telemetry: {path}]', '1;36', color)}")
    print(f"  {style('GL:', '1', color)}      {ren} (sw={bool(gl.get('software', False))})")
    print(f"  {style('Capture:', '1', color)} {frames} frames{drop_s} over {dur_ms / 1000.0:.2f} s")
    if frames <= 0:
        return

    vram_mb = float(vram.get("total_bytes", 0)) / (1024.0 * 1024.0)
    peak_mb = float(vram.get("peak_bytes", 0)) / (1024.0 * 1024.0)
    dirty_s = fmt_dirty(int(summary.get("light_dirty_mask", 0)))
    print(
        f"  {style('Render:', '1', color)}  "
        f"draws={float(summary.get('draws_avg', 0.0)):.1f}  "
        f"quads={float(summary.get('quads_avg', 0.0)):.0f}  "
        f"tris={float(summary.get('tris_avg', 0.0)):.0f}  "
        f"dirty={dirty_s}  VRAM={vram_mb:.1f}M (peak {peak_mb:.1f}M)"
    )

    print()
    fhdr = f"  {'Metric':<12} {'Median':>10}  {'p95':>10}  {'Max':>10}"
    print(style(fhdr, "2", color))
    print(style("  " + "-" * (len(fhdr) - 2), "2", color))
    for label, key, is_gpu in (("CPU", "cpu_ms", False), ("GPU", "gpu_ms", True), ("Swap", "swap_ms", False)):
        st = summary.get(key) or {}
        med = float(st.get("median", 0.0))
        p95 = float(st.get("p95", 0.0))
        mx = float(st.get("max", 0.0))
        med_s = style(f"{med:>7.2f} ms", gpu_ms_color(med) if is_gpu else "", color)
        p95_s = style(f"{p95:>7.2f} ms", gpu_ms_color(p95) if is_gpu else "", color)
        mx_s = style(f"{mx:>7.2f} ms", gpu_ms_color(mx) if is_gpu else "", color)
        print(f"  {label:<12} {med_s}  {p95_s}  {mx_s}")

    stages = summary.get("stages") or {}
    rows: list[tuple[float, str, dict[str, object]]] = []
    for name, st in stages.items():
        if not isinstance(st, dict):
            continue
        score = max(float(st.get("gpu_p95_ms", 0.0)), float(st.get("cpu_p95_ms", 0.0)))
        if score >= 0.01:
            rows.append((score, name, st))
    rows.sort(key=lambda item: item[0], reverse=True)
    if rows:
        print()
        shdr = (
            f"  {'Stage':<16} {'CPU med':>9}  {'CPU p95':>9}  "
            f"{'GPU med':>9}  {'GPU p95':>9}  {'GPU max':>9}"
        )
        print(style(shdr, "2", color))
        print(style("  " + "-" * (len(shdr) - 2), "2", color))
        for _, name, st in rows:
            c_med = float(st.get("cpu_med_ms", 0.0))
            c_p95 = float(st.get("cpu_p95_ms", 0.0))
            g_med = float(st.get("gpu_med_ms", 0.0))
            g_p95 = float(st.get("gpu_p95_ms", 0.0))
            g_max = float(st.get("gpu_max_ms", 0.0))
            gp95_s = style(f"{g_p95:>6.2f} ms", gpu_ms_color(g_p95) if g_p95 > 4.0 else "", color)
            print(
                f"  {name:<16} {c_med:>6.2f} ms  {c_p95:>6.2f} ms  "
                f"{g_med:>6.2f} ms  {gp95_s}  {g_max:>6.2f} ms"
            )


def cmd_stat(args: argparse.Namespace) -> int:
    """Run two un-multiplexed FIFO-gated `perf stat` passes and print derived ratios."""
    _require_tool("perf")
    bin_path = _resolve_case_binary(Path(args.bin_dir), args.case, args.suite, args.map)
    extra = _bench_extra_args(args)

    pass_a = _run_stat_pass(bin_path, STAT_PASS_A, extra)
    pass_b = _run_stat_pass(bin_path, STAT_PASS_B, extra)
    merged = {**pass_a, **pass_b}

    ts = time.strftime("%Y%m%d_%H%M%S", time.gmtime())
    out_path = PERF_DIR / f"{ts}_{_safe_stem(args.case)}.json"
    _print_stat_report(
        f"{bin_path.name} / {args.case}",
        merged,
        out_path,
        {"case": args.case, "suite": bin_path.name},
    )
    return 0


def _perf_env(use_debuginfod: bool = False) -> dict[str, str]:
    """Build subprocess environment for `perf` (disables remote debuginfod by default)."""
    env = {**os.environ, "LC_ALL": "C"}
    if not use_debuginfod:
        env["DEBUGINFOD_URLS"] = ""
    return env


def _build_flame_svg(
    perf_data: Path, out_dir: Path, title: str, use_debuginfod: bool = False
) -> tuple[Path, int, int]:
    """Run `perf script | inferno-collapse-perf | inferno-flamegraph` in `out_dir`.

    Returns `(svg_path, sample_count, unique_stacks)`.
    """
    _require_tool("inferno-collapse-perf", "install with: sudo pacman -S inferno")
    _require_tool("inferno-flamegraph", "install with: sudo pacman -S inferno")

    print("Building flamegraph...", file=sys.stderr, flush=True)
    script_proc = subprocess.run(
        ["perf", "script", "-i", str(perf_data)],
        capture_output=True, check=False, env=_perf_env(use_debuginfod),
    )
    if script_proc.returncode != 0:
        raise PerfToolError(f"perf script failed: {script_proc.stderr.decode('utf-8', 'replace')}")

    # Count raw perf sample headers (non-indented, non-empty lines in `perf script`).
    sample_count = sum(
        1 for ln in script_proc.stdout.splitlines()
        if ln and ln[0] not in (ord(" "), ord("\t"), ord("#"))
    )

    col_proc = subprocess.run(
        ["inferno-collapse-perf"],
        input=script_proc.stdout, capture_output=True, check=False,
    )
    if col_proc.returncode != 0:
        raise PerfToolError(
            f"inferno-collapse-perf failed: {col_proc.stderr.decode('utf-8', 'replace')}"
        )
    if not col_proc.stdout.strip():
        raise PerfToolError("no stack samples captured (increase --min-time, --iters, or --freq)")

    unique_stacks = sum(1 for ln in col_proc.stdout.splitlines() if ln.strip())
    folded_path = out_dir / "stacks.folded"
    _atomic_write_bytes(folded_path, col_proc.stdout)

    svg_proc = subprocess.run(
        ["inferno-flamegraph", "--title", title],
        input=col_proc.stdout, capture_output=True, check=False,
    )
    if svg_proc.returncode != 0:
        raise PerfToolError(
            f"inferno-flamegraph failed: {svg_proc.stderr.decode('utf-8', 'replace')}"
        )

    svg_path = out_dir / "flamegraph.svg"
    _atomic_write_bytes(svg_path, svg_proc.stdout)
    return svg_path, sample_count, unique_stacks


def _print_flame_summary(
    svg: Path, samples: int, stacks: int, freq: int, allow_min_time: bool = True
) -> None:
    """Print flamegraph path + sample density summary and warn on sparse captures."""
    color = use_color()
    print(f"Flamegraph: {svg} ({samples:,} samples, {stacks:,} stacks @ {freq} Hz)")
    if samples < 500:
        hint = "increase --min-time or --freq" if allow_min_time else "record longer or increase --freq"
        msg = f"warning: sparse capture ({samples} samples < 500); {hint} for a sharper flamegraph"
        print(style(msg, "33", color), file=sys.stderr)


def cmd_flame(args: argparse.Namespace) -> int:
    """Record FIFO-gated `perf record` samples and render an Inferno SVG flamegraph."""
    if args.freq <= 0:
        raise PerfToolError("--freq must be > 0")
    _require_tool("perf")
    bin_path = _resolve_case_binary(Path(args.bin_dir), args.case, args.suite, args.map)

    if args.min_time is None and args.iters is None and not args.quick:
        args.min_time = 3.0
    extra = _bench_extra_args(args)
    freq = _clamp_freq(args.freq)

    ts = time.strftime("%Y%m%d_%H%M%S", time.gmtime())
    out_dir = FLAME_DIR / f"{ts}_{_safe_stem(args.case)}"
    out_dir.mkdir(parents=True, exist_ok=True)
    perf_data = out_dir / "perf.data"

    try:
        with tempfile.TemporaryDirectory(prefix="locus_flame_") as tmpdir:
            ctl = Path(tmpdir) / "ctl.fifo"
            ack = Path(tmpdir) / "ack.fifo"
            os.mkfifo(ctl)
            os.mkfifo(ack)

            cmd = [
                "perf", "record", "-e", "cycles:u", "-F", str(freq),
                "--user-callchains", "--call-graph", "dwarf,16384",
                "-D", "-1", "--control", f"fifo:{ctl},{ack}",
                "-o", str(perf_data),
                "--", str(bin_path), "--perf-ctl", f"{ctl}:{ack}",
                *extra,
            ]
            print(
                f"Recording {args.case} ({freq} Hz"
                + (f", min {args.min_time:.1f}s" if args.min_time else "")
                + ")...",
                file=sys.stderr,
                flush=True,
            )
            proc = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                check=False,
                env=_perf_env(args.debuginfod),
            )
            if proc.returncode != 0:
                raise PerfToolError(f"perf record failed: {proc.stderr.strip()}")

        svg, samples, stacks = _build_flame_svg(
            perf_data, out_dir, f"Locus: {args.case}", use_debuginfod=args.debuginfod
        )
    except Exception:
        if _is_empty_flame_dir(out_dir):
            shutil.rmtree(out_dir, ignore_errors=True)
        raise

    _prune_flames(preserve_data=out_dir if args.keep_data else None)
    _print_flame_summary(svg, samples, stacks, freq, allow_min_time=True)
    return 0


def _strip_leading_sep(raw: list[str]) -> list[str]:
    """Strip an optional leading `--` separator from REMAINDER args."""
    return raw[1:] if (raw and raw[0] == "--") else list(raw)


def cmd_flame_live(args: argparse.Namespace) -> int:
    """Profile a live `build/locus` session (hotkey-gated, full-run, or PID attach)."""
    if args.freq <= 0:
        raise PerfToolError("--freq must be > 0")
    if args.duration <= 0.0:
        raise PerfToolError("--duration must be > 0")
    _require_tool("perf")

    ts = time.strftime("%Y%m%d_%H%M%S", time.gmtime())
    suffix = f"pid{args.pid}" if args.pid else "live"
    out_dir = FLAME_DIR / f"{ts}_{suffix}"
    out_dir.mkdir(parents=True, exist_ok=True)
    perf_data = out_dir / "perf.data"
    telemetry_path = out_dir / "telemetry.json"

    freq = _clamp_freq(args.freq)
    base_cmd = [
        "perf", "record", "-e", "cycles:u", "-F", str(freq),
        "--user-callchains", "--call-graph", "dwarf,16384",
        "-o", str(perf_data),
    ]

    if args.pid:
        print(f"Attaching perf to PID {args.pid} for {args.duration:.1f}s...")
        cmd = [*base_cmd, "-p", str(args.pid), "--", "sleep", f"{args.duration:.3f}"]
        proc = subprocess.run(cmd, check=False)
        if proc.returncode != 0 and not perf_data.is_file():
            raise PerfToolError(f"perf record attach failed (exit {proc.returncode})")
    else:
        locus_bin = Path(args.locus)
        if not locus_bin.is_file():
            raise PerfToolError(f"locus binary not found: {locus_bin}")
        locus_args = _strip_leading_sep(args.locus_args)

        if args.all:
            cmd = [
                *base_cmd, "--", str(locus_bin),
                "--perf-out", str(telemetry_path), *locus_args,
            ]
            proc = subprocess.run(cmd, check=False)
        else:
            with tempfile.TemporaryDirectory(prefix="locus_flame_live_") as tmpdir:
                ctl = Path(tmpdir) / "ctl.fifo"
                ack = Path(tmpdir) / "ack.fifo"
                os.mkfifo(ctl)
                os.mkfifo(ack)
                print(
                    "Perf paused — press Ctrl+Shift+F3 (or Perf HUD Record button) "
                    "in Locus to start/stop profiling."
                )
                cmd = [
                    *base_cmd, "-D", "-1", "--control", f"fifo:{ctl},{ack}",
                    "--", str(locus_bin),
                    "--perf-ctl", f"{ctl}:{ack}",
                    "--perf-out", str(telemetry_path),
                    *locus_args,
                ]
                proc = subprocess.run(cmd, check=False)

        if proc.returncode != 0 and not perf_data.is_file():
            raise PerfToolError(f"perf record exited with code {proc.returncode}")

    try:
        svg, samples, stacks = _build_flame_svg(
            perf_data, out_dir, f"Locus: {suffix}", use_debuginfod=args.debuginfod
        )
        _print_flame_summary(svg, samples, stacks, freq, allow_min_time=False)
    except PerfToolError as exc:
        if not args.all and not args.pid and "no stack samples" in str(exc):
            print(
                "Note: no perf samples captured (did you press Ctrl+Shift+F3 to record?).",
                file=sys.stderr,
            )
        else:
            if _is_empty_flame_dir(out_dir):
                shutil.rmtree(out_dir, ignore_errors=True)
            raise

    _print_live_telemetry(telemetry_path)
    _prune_flames(preserve_data=out_dir if args.keep_data else None)
    _prune_files(LIVE_DIR, KEEP_LIVE_FILES)
    return 0


def cmd_stat_live(args: argparse.Namespace) -> int:
    """Collect HW counters from a live `build/locus` session (hotkey-gated, --all, or --pid)."""
    if args.duration <= 0.0:
        raise PerfToolError("--duration must be > 0")
    _require_tool("perf")

    if args.group == "core":
        events = f"{STAT_PASS_A},task-clock,page-faults,context-switches"
    elif args.group == "cache":
        events = STAT_PASS_B
    else:
        events = f"{STAT_PASS_A},{STAT_PASS_B}"

    ts = time.strftime("%Y%m%d_%H%M%S", time.gmtime())
    suffix = f"pid{args.pid}" if args.pid else "live"
    out_path = PERF_DIR / f"{ts}_{suffix}.json"
    telemetry_path = PERF_DIR / f"{ts}_{suffix}_telemetry.json"
    env = {**os.environ, "LC_ALL": "C"}

    if args.pid:
        print(f"Attaching perf stat to PID {args.pid} for {args.duration:.1f}s...")
        cmd = [
            "perf", "stat", "-j", "-e", events,
            "-p", str(args.pid), "--", "sleep", f"{args.duration:.3f}",
        ]
        proc = subprocess.run(cmd, capture_output=True, text=True, check=False, env=env)
    else:
        locus_bin = Path(args.locus)
        if not locus_bin.is_file():
            raise PerfToolError(f"locus binary not found: {locus_bin}")
        locus_args = _strip_leading_sep(args.locus_args)

        if args.all:
            cmd = [
                "perf", "stat", "-j", "-e", events,
                "--", str(locus_bin),
                "--perf-out", str(telemetry_path), *locus_args,
            ]
            proc = subprocess.run(cmd, capture_output=True, text=True, check=False, env=env)
        else:
            with tempfile.TemporaryDirectory(prefix="locus_stat_live_") as tmpdir:
                ctl = Path(tmpdir) / "ctl.fifo"
                ack = Path(tmpdir) / "ack.fifo"
                os.mkfifo(ctl)
                os.mkfifo(ack)
                print(
                    "Perf stat paused — press Ctrl+Shift+F3 (or Perf HUD Record button) "
                    "in Locus to start/stop counting."
                )
                cmd = [
                    "perf", "stat", "-j", "-D", "-1",
                    "--control", f"fifo:{ctl},{ack}",
                    "-e", events,
                    "--", str(locus_bin),
                    "--perf-ctl", f"{ctl}:{ack}",
                    "--perf-out", str(telemetry_path),
                    *locus_args,
                ]
                proc = subprocess.run(cmd, capture_output=True, text=True, check=False, env=env)

    if proc.returncode != 0:
        raise PerfToolError(f"perf stat failed: {proc.stderr.strip() or proc.stdout.strip()}")

    merged = _parse_perf_stat_json(proc.stderr)
    _print_stat_report(
        f"live ({suffix}, group={args.group})",
        merged,
        out_path,
        {"mode": suffix, "group": args.group, "gated": not (args.all or args.pid)},
    )
    _print_live_telemetry(telemetry_path)
    return 0


def cmd_report(args: argparse.Namespace) -> int:
    """Print a human-readable summary of a live telemetry JSON capture."""
    p = Path(args.file)
    if not p.is_file():
        raise PerfToolError(f"telemetry file not found: {p}")
    _print_live_telemetry(p)
    return 0


def _resolve_folded(raw: str) -> Path:
    """Resolve a stacks.folded file path or parent flame directory."""
    p = Path(raw)
    if p.is_dir():
        p = p / "stacks.folded"
    if not p.is_file():
        raise PerfToolError(f"folded stacks file not found: {p}")
    return p


def cmd_flame_diff(args: argparse.Namespace) -> int:
    """Generate a differential Inferno SVG comparing two `stacks.folded` profiles."""
    _require_tool("inferno-diff-folded", "install with: sudo pacman -S inferno")
    _require_tool("inferno-flamegraph", "install with: sudo pacman -S inferno")

    ts = time.strftime("%Y%m%d_%H%M%S", time.gmtime())
    out_svg = Path(args.out) if args.out else (FLAME_DIR / f"{ts}_diff" / "diff.svg")
    if out_svg.is_dir():
        raise PerfToolError(f"output path is a directory: {out_svg}")

    fa = _resolve_folded(args.a)
    fb = _resolve_folded(args.b)
    diff_proc = subprocess.run(
        ["inferno-diff-folded", str(fa), str(fb)],
        capture_output=True, check=False,
    )
    if diff_proc.returncode != 0:
        raise PerfToolError(
            f"inferno-diff-folded failed: {diff_proc.stderr.decode('utf-8', 'replace')}"
        )
    if not diff_proc.stdout.strip():
        raise PerfToolError("differential profile is empty (identical or empty inputs)")

    svg_proc = subprocess.run(
        ["inferno-flamegraph", "--title", f"Diff: {fa.parent.name} vs {fb.parent.name}"],
        input=diff_proc.stdout, capture_output=True, check=False,
    )
    if svg_proc.returncode != 0:
        raise PerfToolError(
            f"inferno-flamegraph failed: {svg_proc.stderr.decode('utf-8', 'replace')}"
        )

    _atomic_write_bytes(out_svg, svg_proc.stdout)
    _prune_flames()
    print(f"Differential flamegraph: {out_svg}")
    return 0


def cmd_annotate(args: argparse.Namespace) -> int:
    """Run `perf annotate --stdio` on a recorded `perf.data` (optional --sym)."""
    _require_tool("perf")
    raw_data = args.data if args.data else str(FLAME_DIR / "latest")
    data_path = Path(raw_data)
    if data_path.is_dir():
        data_path = data_path / "perf.data"
    if not data_path.is_file():
        raise PerfToolError(f"perf.data not found: {data_path}")

    cmd = ["perf", "annotate", "--stdio", "-i", str(data_path)]
    if args.sym:
        cmd.extend(["-s", args.sym])
    proc = subprocess.run(cmd, check=False, env=_perf_env(args.debuginfod))
    return proc.returncode


def cmd_clean(args: argparse.Namespace) -> int:
    """Clean ephemeral `.bench/` profiling captures (or all of `.bench/` with `--all`)."""
    targets = [BENCH_DIR] if args.all else [FLAME_DIR, PERF_DIR, LIVE_DIR]
    freed = 0
    removed: list[str] = []
    for t in targets:
        if t.exists() or t.is_symlink():
            freed += _dir_size_bytes(t)
            if t.is_dir() and not t.is_symlink():
                shutil.rmtree(t)
            else:
                t.unlink()
            removed.append(str(t))

    if removed:
        mb = freed / (1024.0 * 1024.0)
        scope = "all benchmark data" if args.all else "ephemeral captures (kept history & latest baselines)"
        print(f"Cleaned {scope}: {', '.join(removed)} (freed {mb:.1f} MB)")
    else:
        print("Nothing to clean in .bench/")
    return 0


# -----------------------------------------------------------------------------
# cli
# -----------------------------------------------------------------------------


def _add_case_args(ap: argparse.ArgumentParser) -> None:
    """Attach shared case-selection and benchmark override flags to perf subcommands."""
    ap.add_argument("--bin-dir", default="build/bench", help="Directory containing bench binaries")
    ap.add_argument("--suite", help="Override suite binary name")
    ap.add_argument("--case", required=True, help="Benchmark case name or <group>/<name>")
    ap.add_argument("--iters", type=int)
    ap.add_argument("--warmup", type=int)
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--map", help="Map or F12 dump path for editor suite")
    ap.add_argument("--gpu", choices=("auto", "discrete", "integrated", "software"))
    ap.add_argument("--assets-dir", help="Isolated asset packs directory")
    ap.add_argument(
        "--no-perf-profile",
        action="store_true",
        help="Do not auto-launch under powerprofilesctl performance profile",
    )


def main() -> int:
    """Parse CLI arguments and dispatch perf/inferno subcommands."""
    ap = argparse.ArgumentParser(description="Locus FIFO-gated perf & Inferno flamegraph driver.")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_stat = sub.add_parser("stat", help="Run FIFO-gated two-pass HW counter perf stat")
    _add_case_args(p_stat)

    p_flame = sub.add_parser("flame", help="Record FIFO-gated cycles and build Inferno flamegraph")
    _add_case_args(p_flame)
    p_flame.add_argument("--freq", type=int, default=4000, help="Sampling frequency (Hz, auto-clamped)")
    p_flame.add_argument(
        "--min-time", type=float, default=None,
        help="Minimum timed wall seconds (default 3.0 when --iters/--quick are omitted)",
    )
    p_flame.add_argument("--keep-data", action="store_true", help="Keep perf.data even beyond retention cap")
    p_flame.add_argument("--debuginfod", action="store_true", help="Allow remote debuginfod downloads for system libs")

    p_live = sub.add_parser("flame-live", help="Profile live build/locus (hotkey-gated by default)")
    p_live.add_argument("--locus", default="build/locus")
    p_live.add_argument("--freq", type=int, default=4000, help="Sampling frequency (Hz, auto-clamped)")
    p_live.add_argument("--all", action="store_true", help="Record full process lifetime without Ctrl+Shift+F3 gating")
    p_live.add_argument("--pid", type=int, help="Attach to an already-running locus PID")
    p_live.add_argument("--duration", type=float, default=10.0, help="Attach duration in seconds (with --pid)")
    p_live.add_argument("--keep-data", action="store_true", help="Keep perf.data even beyond retention cap")
    p_live.add_argument("--debuginfod", action="store_true", help="Allow remote debuginfod downloads for system libs")
    p_live.add_argument("locus_args", nargs=argparse.REMAINDER)

    p_slive = sub.add_parser("stat-live", help="Collect HW perf stat from live build/locus (hotkey-gated by default)")
    p_slive.add_argument("--locus", default="build/locus")
    p_slive.add_argument("--group", choices=("core", "cache", "all"), default="core")
    p_slive.add_argument("--all", action="store_true", help="Count full process lifetime without Ctrl+Shift+F3 gating")
    p_slive.add_argument("--pid", type=int, help="Attach to an already-running locus PID")
    p_slive.add_argument("--duration", type=float, default=10.0, help="Attach duration in seconds (with --pid)")
    p_slive.add_argument("locus_args", nargs=argparse.REMAINDER)

    p_rep = sub.add_parser("report", help="Summarize a live telemetry JSON file")
    p_rep.add_argument("file", help="Path to telemetry JSON (.bench/live/*.json)")

    p_diff = sub.add_parser("flame-diff", help="Diff two folded stack files via Inferno")
    p_diff.add_argument("--a", required=True, help="Baseline stacks.folded or flame dir")
    p_diff.add_argument("--b", required=True, help="Target stacks.folded or flame dir")
    p_diff.add_argument("-o", "--out", help="Output SVG path")

    p_ann = sub.add_parser("annotate", help="Annotate assembly/source from perf.data")
    p_ann.add_argument("--data", help="perf.data file or flame dir (default: .bench/flames/latest)")
    p_ann.add_argument("--sym", help="Optional symbol name filter")
    p_ann.add_argument("--debuginfod", action="store_true", help="Allow remote debuginfod downloads for system libs")

    p_clean = sub.add_parser("clean", help="Clean ephemeral .bench captures (or --all for full reset)")
    p_clean.add_argument("--all", action="store_true", help="Also delete history*.jsonl and latest*.json")

    args = ap.parse_args()
    try:
        if args.cmd == "stat":
            maybe_reexec_perf_profile(args.no_perf_profile, "Locus perf")
            return cmd_stat(args)
        if args.cmd == "flame":
            maybe_reexec_perf_profile(args.no_perf_profile, "Locus perf")
            return cmd_flame(args)
        if args.cmd == "flame-live":
            return cmd_flame_live(args)
        if args.cmd == "stat-live":
            return cmd_stat_live(args)
        if args.cmd == "report":
            return cmd_report(args)
        if args.cmd == "flame-diff":
            return cmd_flame_diff(args)
        if args.cmd == "annotate":
            return cmd_annotate(args)
        if args.cmd == "clean":
            return cmd_clean(args)
        return 2
    except PerfToolError as exc:
        print(f"bench-perf.py: error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
