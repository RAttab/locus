#!/usr/bin/env python3
"""Time-boxed multi-seed runner for Locus's zoomed 3D lighting oracle fuzzer.

Repeatedly runs `light_oracle_deep_fuzz` with fresh random 64-bit seeds for a
wall-clock budget (`--duration`), capturing exact reproducer commands, failure
logs, and `[GPU | CPU | 8x heatmap]` diff triptych PNGs without overwriting
prior findings. Designed to run alongside AFL++ campaigns during fuzz-fix loops
whenever lighting-related code or shaders change.

Usage:
    ./scripts/oracle-fuzz.py --duration 600 --threads 4
    ./scripts/oracle-fuzz.py --duration 1800 --batch 32 --threads 4 --san
    ./scripts/oracle-fuzz.py --clear
"""

import argparse
import math
import os
import re
import secrets
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path
from types import FrameType


# -----------------------------------------------------------------------------
# config & patterns
# -----------------------------------------------------------------------------

# Repository root and default output directory for stats and captured failures.
ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUT = ROOT / "build" / "oracle-fuzz"

# Matches test diagnostics (`dump=...`, `repro:`, `failed at iter=...`) and Mesa shader-stat lines.
DUMP_RE = re.compile(r"\bdump=([^\s]+)")
REPRO_RE = re.compile(r"^\s*repro:\s*(.+)$", re.MULTILINE)
ITER_RE = re.compile(r"failed at iter=(\d+)/(\d+)")
SHADER_STAT_RE = re.compile(r"src/engine/engine\.c:\d+: \[gl:shader:other:info\]")


@dataclass(frozen=True, slots=True)
class RunConfig:
    """Validated CLI parameters for one time-boxed oracle-deep fuzz campaign."""

    binary: Path
    out_dir: Path
    duration_s: float
    batch_iters: int
    threads: int
    max_failures: int
    timeout_ms: int
    clear_first: bool


@dataclass(slots=True)
class CampaignStats:
    """Mutable counters persisted to `stats.txt` during and after a campaign."""

    batches_done: int = 0
    scenes_done: int = 0
    failures: int = 0
    elapsed_s: float = 0.0
    stopped_early: bool = False


# -----------------------------------------------------------------------------
# helpers
# -----------------------------------------------------------------------------


def _write_atomic(path: Path, text: str) -> None:
    """Write UTF-8 text atomically via a sibling temporary file + os.replace()."""
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
    tmp_path = Path(tmp_name)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            handle.write(text)
        os.replace(tmp_path, path)
    except BaseException:
        tmp_path.unlink(missing_ok=True)
        raise


def _display_path(path: Path) -> str:
    """Format a path relative to ROOT when inside the repo, else as an absolute path."""
    return str(path.relative_to(ROOT) if path.is_relative_to(ROOT) else path)


def _strip_shader_stats(raw: str) -> str:
    """Drop verbose Mesa shader-stat info lines while keeping all test diagnostics."""
    lines = [
        line for line in raw.splitlines()
        if not SHADER_STAT_RE.search(line)
    ]
    return "\n".join(lines).strip() + "\n"


def _write_stats(cfg: RunConfig, stats: CampaignStats) -> None:
    """Persist AFL++-style key-value campaign metrics to `<out_dir>/stats.txt`."""
    rate = stats.scenes_done / stats.elapsed_s if stats.elapsed_s > 1e-6 else 0.0
    body = (
        f"binary            : {cfg.binary}\n"
        f"threads           : {cfg.threads}\n"
        f"batch_iters       : {cfg.batch_iters}\n"
        f"elapsed_s         : {stats.elapsed_s:.2f}\n"
        f"batches_done      : {stats.batches_done}\n"
        f"scenes_done       : {stats.scenes_done}\n"
        f"scenes_per_sec    : {rate:.2f}\n"
        f"failures          : {stats.failures}\n"
        f"stopped_early     : {int(stats.stopped_early)}\n"
    )
    _write_atomic(cfg.out_dir / "stats.txt", body)


def _archive_failure(
    cfg: RunConfig,
    fail_idx: int,
    seed_hex: str,
    returncode: int,
    output: str,
) -> Path:
    """Save cleaned failure log + any emitted `build/oracle/*.png` triptychs."""
    fail_dir = cfg.out_dir / "failures"
    fail_dir.mkdir(parents=True, exist_ok=True)
    stem = f"fail_{fail_idx:03d}_seed_{seed_hex}"
    log_path = fail_dir / f"{stem}.log"

    cleaned = _strip_shader_stats(output)
    repro_match = REPRO_RE.search(cleaned)
    repro_cmd = (
        repro_match.group(1).strip()
        if repro_match
        else f"{cfg.binary} -x light_oracle_deep_fuzz --seed {seed_hex} --iters {cfg.batch_iters}"
    )

    oracle_dir = (ROOT / "build" / "oracle").resolve()
    saved_pngs: list[str] = []
    for idx, dump_rel in enumerate(sorted(set(DUMP_RE.findall(cleaned))), 1):
        src_png = (ROOT / dump_rel).resolve()
        if not src_png.is_relative_to(oracle_dir) or not src_png.is_file():
            continue
        suffix = "" if idx == 1 else f"_{idx}"
        dst_png = fail_dir / f"{stem}{suffix}.png"
        shutil.copy2(src_png, dst_png)
        src_png.unlink(missing_ok=True)
        saved_pngs.append(_display_path(dst_png))

    header = (
        f"seed      : {seed_hex}\n"
        f"exit_code : {returncode}\n"
        f"repro     : {repro_cmd}\n"
        f"triptychs : {', '.join(saved_pngs) if saved_pngs else '(none)'}\n"
        f"---\n"
    )
    _write_atomic(log_path, header + cleaned)
    return log_path


# -----------------------------------------------------------------------------
# campaign loop
# -----------------------------------------------------------------------------


def run_campaign(cfg: RunConfig) -> int:
    """Execute time-boxed multi-seed batches of `light_oracle_deep_fuzz`."""
    if not cfg.binary.is_file():
        print(f"oracle-fuzz: binary not found: {cfg.binary} (build it first)", file=sys.stderr)
        return 2

    if cfg.clear_first and cfg.out_dir.exists():
        shutil.rmtree(cfg.out_dir)
    cfg.out_dir.mkdir(parents=True, exist_ok=True)

    stop_signal: int | None = None
    active_proc: subprocess.Popen[str] | None = None

    def _signal_proc(proc: subprocess.Popen[str], sig: int) -> None:
        try:
            os.killpg(proc.pid, sig)
        except OSError:
            try:
                proc.send_signal(sig)
            except OSError:
                pass

    def _on_signal(signum: int, _frame: FrameType | None) -> None:
        nonlocal stop_signal
        already_stopping = stop_signal is not None
        if not already_stopping:
            stop_signal = signum
        proc = active_proc
        if proc is not None and proc.poll() is None:
            _signal_proc(proc, signal.SIGKILL if already_stopping else signal.SIGTERM)

    prev_int = signal.signal(signal.SIGINT, _on_signal)
    prev_term = signal.signal(signal.SIGTERM, _on_signal)

    stats = CampaignStats()
    env = os.environ.copy()
    env["LOCUS_ORACLE_THREADS"] = str(cfg.threads)

    t_start = time.monotonic()
    deadline = t_start + cfg.duration_s

    try:
        while stop_signal is None:
            now = time.monotonic()
            if stats.batches_done > 0 and now >= deadline:
                break

            seed = secrets.randbits(64)
            seed_hex = f"0x{seed:016x}"
            argv = [
                str(cfg.binary),
                "-x", "light_oracle_deep_fuzz",
                "--fuzz",
                "--seed", seed_hex,
                "--iters", str(cfg.batch_iters),
                "--timeout", str(cfg.timeout_ms),
            ]
            proc = subprocess.Popen(
                argv,
                cwd=ROOT,
                env=env,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                start_new_session=True,
            )
            active_proc = proc
            try:
                if stop_signal is not None and proc.poll() is None:
                    _signal_proc(proc, signal.SIGTERM)
                stdout, _ = proc.communicate()
            finally:
                if proc.poll() is None:
                    _signal_proc(proc, signal.SIGTERM)
                    try:
                        proc.wait(timeout=5.0)
                    except subprocess.TimeoutExpired:
                        _signal_proc(proc, signal.SIGKILL)
                        proc.wait()
                active_proc = None

            if stop_signal is not None:
                stats.stopped_early = True
                break

            stats.batches_done += 1
            if proc.returncode == 0:
                stats.scenes_done += cfg.batch_iters
            else:
                iter_match = ITER_RE.search(stdout)
                done_in_batch = int(iter_match.group(1)) + 1 if iter_match else 1
                stats.scenes_done += done_in_batch
                stats.failures += 1
                log_path = _archive_failure(
                    cfg, stats.failures, seed_hex, proc.returncode, stdout
                )
                print(
                    f"[oracle-fuzz] FAIL #{stats.failures} seed={seed_hex} "
                    f"rc={proc.returncode} -> {_display_path(log_path)}",
                    file=sys.stderr,
                    flush=True,
                )
                if stats.failures >= cfg.max_failures:
                    stats.stopped_early = True
                    break

            stats.elapsed_s = time.monotonic() - t_start
            _write_stats(cfg, stats)
    finally:
        signal.signal(signal.SIGINT, prev_int)
        signal.signal(signal.SIGTERM, prev_term)

    stats.elapsed_s = time.monotonic() - t_start
    _write_stats(cfg, stats)

    rate = stats.scenes_done / stats.elapsed_s if stats.elapsed_s > 1e-6 else 0.0
    print(
        f"[oracle-fuzz] done: {stats.scenes_done} scenes "
        f"({stats.batches_done} seeds, {rate:.1f}/s) in {stats.elapsed_s:.1f}s "
        f"| failures={stats.failures} | stats={_display_path(cfg.out_dir)}/stats.txt"
    )
    if stop_signal == signal.SIGINT:
        return 130
    return 1 if stats.failures > 0 else 0


# -----------------------------------------------------------------------------
# cli
# -----------------------------------------------------------------------------


def _parse_args(argv: list[str] | None) -> RunConfig | None:
    """Parse CLI arguments and return a validated RunConfig (or None for --clear-only)."""
    parser = argparse.ArgumentParser(
        description="Time-boxed multi-seed runner for Locus's light_oracle_deep_fuzz."
    )
    parser.add_argument(
        "-V", "--duration", type=float, default=600.0,
        help="Wall-clock budget in seconds (default: 600)",
    )
    parser.add_argument(
        "--batch", type=int, default=32,
        help="Fuzz iterations per random 64-bit seed (default: 32)",
    )
    parser.add_argument(
        "--threads", type=int, default=4,
        help="CPU worker thread cap via LOCUS_ORACLE_THREADS (default: 4)",
    )
    parser.add_argument(
        "--max-failures", type=int, default=10,
        help="Stop early after this many failed seeds (default: 10)",
    )
    parser.add_argument(
        "--timeout", type=int, default=60000,
        help="Per-iteration timeout in ms forwarded to test binary (default: 60000)",
    )
    parser.add_argument(
        "--san", action="store_true",
        help="Run ASan+UBSan binary (build/san/test/engine) instead of build/test/engine",
    )
    parser.add_argument(
        "--binary", type=Path, default=None,
        help="Explicit path to test/engine binary (overrides --san)",
    )
    parser.add_argument(
        "--out", type=Path, default=DEFAULT_OUT,
        help="Output directory for stats.txt and failures/ (default: build/oracle-fuzz)",
    )
    parser.add_argument(
        "--clear", action="store_true",
        help="Remove existing output directory before starting (or alone with --duration 0)",
    )

    args = parser.parse_args(argv)
    if not math.isfinite(args.duration) or args.duration < 0.0:
        parser.error("--duration must be a finite number >= 0")
    if args.batch < 1:
        parser.error("--batch must be >= 1")
    if args.threads < 1:
        parser.error("--threads must be >= 1")
    if args.max_failures < 1:
        parser.error("--max-failures must be >= 1")
    if args.timeout < 0:
        parser.error("--timeout must be >= 0")

    if args.clear and args.duration == 0.0:
        if args.out.exists():
            shutil.rmtree(args.out)
        return None

    default_bin = (
        ROOT / "build" / "san" / "test" / "engine"
        if args.san
        else ROOT / "build" / "test" / "engine"
    )
    binary = (args.binary or default_bin).resolve()
    return RunConfig(
        binary=binary,
        out_dir=args.out.resolve(),
        duration_s=args.duration,
        batch_iters=args.batch,
        threads=args.threads,
        max_failures=args.max_failures,
        timeout_ms=args.timeout,
        clear_first=args.clear,
    )


def main(argv: list[str] | None = None) -> int:
    """Entry point for CLI execution."""
    cfg = _parse_args(argv)
    if cfg is None:
        return 0
    return run_campaign(cfg)


if __name__ == "__main__":
    raise SystemExit(main())
