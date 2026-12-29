#!/usr/bin/env python3
"""Perf stat, Inferno flamegraph, diff, and annotate driver for Locus benchmarks.

Uses `perf -D -1 --control=fifo:<ctl>,<ack>` paired with `--perf-ctl <ctl>:<ack>`
so setup, warmup, and teardown are excluded from hardware counter and sampling runs.

Usage:
    python3 scripts/bench-perf.py stat --case <case> [--suite <suite>]
    python3 scripts/bench-perf.py flame --case <case> [--suite <suite>]
    python3 scripts/bench-perf.py flame-live [--locus build/locus] [--] [locus_args...]
    python3 scripts/bench-perf.py flame-diff --a <a.folded> --b <b.folded>
    python3 scripts/bench-perf.py annotate --data <perf.data> [--sym <func>]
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


# -----------------------------------------------------------------------------
# constants & types
# -----------------------------------------------------------------------------

# Default benchmark binaries searched when --suite is omitted.
DEFAULT_SUITES: tuple[str, ...] = ("cpu_geom", "cpu_map_io", "cpu_assets_ui", "gpu_editor")

# Output roots under git-ignored .bench/.
PERF_DIR = Path(".bench/perf")
FLAME_DIR = Path(".bench/flames")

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


def _atomic_write_text(dst: Path, text: str) -> None:
    """Atomically write UTF-8 `text` to `dst` via sibling temp file and os.replace()."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(f".{dst.name}.tmp.{os.getpid()}")
    tmp.write_text(text, encoding="utf-8")
    os.replace(tmp, dst)


def _atomic_write_bytes(dst: Path, data: bytes) -> None:
    """Atomically write raw `data` bytes to `dst` via sibling temp file and os.replace()."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(f".{dst.name}.tmp.{os.getpid()}")
    tmp.write_bytes(data)
    os.replace(tmp, dst)


def _safe_stem(name: str) -> str:
    """Sanitize a benchmark case or path fragment into a safe filename stem."""
    return SAFE_STEM_RE.sub("_", name).strip("_") or "case"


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


def _bench_extra_args(args: argparse.Namespace) -> list[str]:
    """Build trailing benchmark flags forwarded past `--` to the bench binary."""
    out: list[str] = ["--filter", args.case]
    if getattr(args, "iters", None) is not None:
        out.extend(["--iters", str(args.iters)])
    if getattr(args, "warmup", None) is not None:
        out.extend(["--warmup", str(args.warmup)])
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
        proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
        if proc.returncode != 0:
            raise PerfToolError(f"perf stat failed: {proc.stderr.strip() or proc.stdout.strip()}")
        return _parse_perf_stat_json(proc.stderr)


def cmd_stat(args: argparse.Namespace) -> int:
    """Run two un-multiplexed FIFO-gated `perf stat` passes and print derived ratios."""
    _require_tool("perf")
    bin_path = _resolve_case_binary(Path(args.bin_dir), args.case, args.suite, args.map)
    extra = _bench_extra_args(args)

    pass_a = _run_stat_pass(bin_path, STAT_PASS_A, extra)
    pass_b = _run_stat_pass(bin_path, STAT_PASS_B, extra)
    merged = {**pass_a, **pass_b}
    if not merged:
        raise PerfToolError("perf stat produced no readable counters")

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

    print(f"Perf stat ({bin_path.name} / {args.case}):")
    for ev, c in merged.items():
        print(f"  {ev:<28} {c.value:>16,.1f} {c.unit:<6} (running={c.pct_running:.1f}%)")
    print(f"Derived: IPC={ipc:.3f}  branch-miss={br_pct:.2f}%  L1D-miss={l1_pct:.2f}%  LLC-miss={llc_pct:.2f}%")

    ts = time.strftime("%Y%m%d_%H%M%S", time.gmtime())
    out_path = PERF_DIR / f"{ts}_{_safe_stem(args.case)}.json"
    doc = {
        "case": args.case,
        "suite": bin_path.name,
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
    _atomic_write_text(out_path, json.dumps(doc, indent=2) + "\n")
    print(f"Saved: {out_path}")
    return 0


def _build_flame_svg(perf_data: Path, out_dir: Path, title: str) -> Path:
    """Run `perf script | inferno-collapse-perf | inferno-flamegraph` in `out_dir`."""
    _require_tool("inferno-collapse-perf", "install with: sudo pacman -S inferno")
    _require_tool("inferno-flamegraph", "install with: sudo pacman -S inferno")

    script_proc = subprocess.run(
        ["perf", "script", "-i", str(perf_data)],
        capture_output=True, check=False,
    )
    if script_proc.returncode != 0:
        raise PerfToolError(f"perf script failed: {script_proc.stderr.decode('utf-8', 'replace')}")

    col_proc = subprocess.run(
        ["inferno-collapse-perf"],
        input=script_proc.stdout, capture_output=True, check=False,
    )
    if col_proc.returncode != 0:
        raise PerfToolError(
            f"inferno-collapse-perf failed: {col_proc.stderr.decode('utf-8', 'replace')}"
        )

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
    return svg_path


def cmd_flame(args: argparse.Namespace) -> int:
    """Record FIFO-gated `perf record` samples and render an Inferno SVG flamegraph."""
    if args.freq <= 0:
        raise PerfToolError("--freq must be > 0")
    _require_tool("perf")
    bin_path = _resolve_case_binary(Path(args.bin_dir), args.case, args.suite, args.map)
    extra = _bench_extra_args(args)

    ts = time.strftime("%Y%m%d_%H%M%S", time.gmtime())
    out_dir = FLAME_DIR / f"{ts}_{_safe_stem(args.case)}"
    out_dir.mkdir(parents=True, exist_ok=True)
    perf_data = out_dir / "perf.data"

    with tempfile.TemporaryDirectory(prefix="locus_flame_") as tmpdir:
        ctl = Path(tmpdir) / "ctl.fifo"
        ack = Path(tmpdir) / "ack.fifo"
        os.mkfifo(ctl)
        os.mkfifo(ack)

        cmd = [
            "perf", "record", "-e", "cycles:u", "-F", str(args.freq),
            "--user-callchains", "--call-graph", "dwarf,16384",
            "-D", "-1", "--control", f"fifo:{ctl},{ack}",
            "-o", str(perf_data),
            "--", str(bin_path), "--perf-ctl", f"{ctl}:{ack}",
            *extra,
        ]
        proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
        if proc.returncode != 0:
            raise PerfToolError(f"perf record failed: {proc.stderr.strip()}")

    svg = _build_flame_svg(perf_data, out_dir, f"Locus: {args.case}")
    print(f"Flamegraph: {svg}")
    return 0


def cmd_flame_live(args: argparse.Namespace) -> int:
    """Profile a live `build/locus` invocation directly and emit an Inferno SVG flamegraph."""
    if args.freq <= 0:
        raise PerfToolError("--freq must be > 0")
    _require_tool("perf")
    locus_bin = Path(args.locus)
    if not locus_bin.is_file():
        raise PerfToolError(f"locus binary not found: {locus_bin}")

    locus_args = list(args.locus_args)
    if locus_args and locus_args[0] == "--":
        locus_args = locus_args[1:]

    ts = time.strftime("%Y%m%d_%H%M%S", time.gmtime())
    out_dir = FLAME_DIR / f"{ts}_live"
    out_dir.mkdir(parents=True, exist_ok=True)
    perf_data = out_dir / "perf.data"

    cmd = [
        "perf", "record", "-e", "cycles:u", "-F", str(args.freq),
        "--user-callchains", "--call-graph", "dwarf,16384",
        "-o", str(perf_data),
        "--", str(locus_bin), *locus_args,
    ]
    proc = subprocess.run(cmd, check=False)
    if proc.returncode != 0 and not perf_data.is_file():
        raise PerfToolError(f"perf record exited with code {proc.returncode}")

    svg = _build_flame_svg(perf_data, out_dir, "Locus: live")
    print(f"Flamegraph: {svg}")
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

    svg_proc = subprocess.run(
        ["inferno-flamegraph", "--title", f"Diff: {fa.parent.name} vs {fb.parent.name}"],
        input=diff_proc.stdout, capture_output=True, check=False,
    )
    if svg_proc.returncode != 0:
        raise PerfToolError(
            f"inferno-flamegraph failed: {svg_proc.stderr.decode('utf-8', 'replace')}"
        )

    _atomic_write_bytes(out_svg, svg_proc.stdout)
    print(f"Differential flamegraph: {out_svg}")
    return 0


def cmd_annotate(args: argparse.Namespace) -> int:
    """Run `perf annotate --stdio` on a recorded `perf.data` (optional --sym)."""
    _require_tool("perf")
    data_path = Path(args.data)
    if data_path.is_dir():
        data_path = data_path / "perf.data"
    if not data_path.is_file():
        raise PerfToolError(f"perf.data not found: {data_path}")

    cmd = ["perf", "annotate", "--stdio", "-i", str(data_path)]
    if args.sym:
        cmd.extend(["-s", args.sym])
    proc = subprocess.run(cmd, check=False)
    return proc.returncode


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
    ap.add_argument("--map", help="Map or F12 dump path for gpu_editor")
    ap.add_argument("--gpu", choices=("auto", "discrete", "integrated", "software"))
    ap.add_argument("--assets-dir", help="Isolated asset packs directory")


def main() -> int:
    """Parse CLI arguments and dispatch perf/inferno subcommands."""
    ap = argparse.ArgumentParser(description="Locus FIFO-gated perf & Inferno flamegraph driver.")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_stat = sub.add_parser("stat", help="Run FIFO-gated two-pass HW counter perf stat")
    _add_case_args(p_stat)

    p_flame = sub.add_parser("flame", help="Record FIFO-gated cycles and build Inferno flamegraph")
    _add_case_args(p_flame)
    p_flame.add_argument("--freq", type=int, default=999, help="Sampling frequency (Hz)")

    p_live = sub.add_parser("flame-live", help="Record live build/locus and build flamegraph")
    p_live.add_argument("--locus", default="build/locus")
    p_live.add_argument("--freq", type=int, default=999)
    p_live.add_argument("locus_args", nargs=argparse.REMAINDER)

    p_diff = sub.add_parser("flame-diff", help="Diff two folded stack files via Inferno")
    p_diff.add_argument("--a", required=True, help="Baseline stacks.folded or flame dir")
    p_diff.add_argument("--b", required=True, help="Target stacks.folded or flame dir")
    p_diff.add_argument("-o", "--out", help="Output SVG path")

    p_ann = sub.add_parser("annotate", help="Annotate assembly/source from perf.data")
    p_ann.add_argument("--data", required=True, help="perf.data file or flame dir")
    p_ann.add_argument("--sym", help="Optional symbol name filter")

    args = ap.parse_args()
    try:
        if args.cmd == "stat":
            return cmd_stat(args)
        if args.cmd == "flame":
            return cmd_flame(args)
        if args.cmd == "flame-live":
            return cmd_flame_live(args)
        if args.cmd == "flame-diff":
            return cmd_flame_diff(args)
        if args.cmd == "annotate":
            return cmd_annotate(args)
        return 2
    except PerfToolError as exc:
        print(f"bench-perf.py: error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
