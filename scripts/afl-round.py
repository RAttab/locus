#!/usr/bin/env python3
"""Single-command parallel AFL++ round runner (with optional lighting oracle).

Launches a pinned pool of AFL++ persistent-mode workers (plus optional
`scripts/oracle-fuzz.py`) from one parent process, waits for every worker to
finish, cleans up child process groups cleanly on SIGINT/SIGTERM, and prints a
consolidated table of stats plus exact crash/hang/failure replay commands.

Collapsing a multi-worker round into a single blocking command avoids staggered
reactive wakeups during agent-driven fuzz-fix loops and doubles as a standalone
overnight fuzzing runner.

Usage:
    ./scripts/afl-round.py --duration 600 --case engine:render_fuzz:2 --case geom:poly_bool_fuzz
    ./scripts/afl-round.py --duration 1800 --all --resume --oracle
    ./scripts/afl-round.py --duration 600 --mods engine,editor --oracle --dry-run
    ./scripts/afl-round.py --check-only --all
"""

import argparse
import os
import shutil
import signal
import subprocess
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from types import FrameType


# -----------------------------------------------------------------------------
# constants & types
# -----------------------------------------------------------------------------

# Repository root and helper script paths.
ROOT = Path(__file__).resolve().parent.parent
SEEDS_SCRIPT = ROOT / "scripts" / "afl-seeds.sh"
ORACLE_SCRIPT = ROOT / "scripts" / "oracle-fuzz.py"

# Per-case `-t` timeout overrides mirroring Makefile `AFL_TIMEOUT_*`.
CASE_TIMEOUTS: dict[str, str] = {
    "chrome_fuzz": "3000",
    "light_oracle_fuzz": "3000",
    "render_fuzz": "1000+",
    "script_fuzz": "500+",
    "image_fuzz": "500+",
}
DEFAULT_TIMEOUT = "100+"

# Wall-clock grace period after `--duration` before sending SIGINT to slow workers.
DEFAULT_GRACE_SECS = 300

# Fixed AFL++ runtime environment mirroring Makefile `AFL_ENV`.
BASE_AFL_ENV: dict[str, str] = {
    "AFL_NO_UI": "1",
    "AFL_SKIP_CPUFREQ": "1",
    "LIBGL_ALWAYS_SOFTWARE": "1",
    "LP_NUM_THREADS": "1",
    "ASAN_OPTIONS": "abort_on_error=1:symbolize=0:detect_leaks=0",
    "UBSAN_OPTIONS": "abort_on_error=1:halt_on_error=1",
}

# Number of cores kept free for OS/desktop responsiveness when `--cores` is omitted.
DEFAULT_RESERVE_CORES = 4

# Non-finding sentinel filenames written by AFL++ inside crashes/ and hangs/.
IGNORED_FINDINGS: frozenset[str] = frozenset({"README.txt"})


class RoundError(Exception):
    """Expected operational or CLI validation error in scripts/afl-round.py."""


@dataclass(frozen=True, slots=True)
class CaseSpec:
    """One requested fuzz target (`<mod>:<case>[:<workers>]`)."""

    mod: str
    case: str
    workers: int = 1


@dataclass(frozen=True, slots=True)
class WorkerPlan:
    """Concrete pinned `afl-fuzz` worker invocation for one slot in a round."""

    mod: str
    case: str
    role: str        # "single", "default" (-M), or "s1".."sN" (-S)
    core: int
    timeout: str
    binary: Path
    in_dir: Path
    out_dir: Path
    log_path: Path
    argv: tuple[str, ...]


@dataclass(frozen=True, slots=True)
class OraclePlan:
    """Concrete `scripts/oracle-fuzz.py` invocation when `--oracle` is active."""

    binary: Path
    out_dir: Path
    log_path: Path
    threads: int
    argv: tuple[str, ...]


@dataclass(slots=True)
class RunningProc:
    """Active child process tracked by the round supervisor."""

    label: str
    log_path: Path
    proc: subprocess.Popen[bytes]
    log_file: object
    exit_code: int | None = None


@dataclass(slots=True)
class CaseSummary:
    """Aggregated stats and on-disk findings for one AFL++ case."""

    mod: str
    case: str
    execs_done: int = 0
    execs_per_sec: float = 0.0
    corpus_count: int = 0
    bitmap_cvg: float = 0.0
    cycles_done: int = 0
    crashes: list[Path] = field(default_factory=list)
    hangs: list[Path] = field(default_factory=list)


@dataclass(slots=True)
class OracleSummary:
    """Aggregated stats and on-disk failures for `scripts/oracle-fuzz.py`."""

    scenes_done: int = 0
    scenes_per_sec: float = 0.0
    batches_done: int = 0
    elapsed_s: float = 0.0
    failures: list[Path] = field(default_factory=list)


# -----------------------------------------------------------------------------
# discovery & planning
# -----------------------------------------------------------------------------


def _display_path(path: Path) -> str:
    """Format `path` relative to ROOT when inside the workspace."""
    return str(path.relative_to(ROOT) if path.is_relative_to(ROOT) else path)


def _parse_case_spec(raw: str) -> CaseSpec:
    """Parse `<mod>:<case>[:<workers>]` into a validated `CaseSpec`."""
    parts = raw.split(":")
    if len(parts) not in (2, 3) or not parts[0] or not parts[1]:
        raise RoundError(f"invalid --case '{raw}' (expected <mod>:<case>[:<workers>])")
    workers = 1
    if len(parts) == 3:
        try:
            workers = int(parts[2])
        except ValueError as exc:
            raise RoundError(f"invalid worker count in --case '{raw}'") from exc
        if workers < 1:
            raise RoundError(f"worker count must be >= 1 in --case '{raw}'")
    return CaseSpec(mod=parts[0], case=parts[1], workers=workers)


def _list_module_cases(binary: Path) -> list[str]:
    """Query one built test binary for its registered `--fuzz` case names."""
    res = subprocess.run(
        [str(binary), "-l", "--fuzz"],
        capture_output=True,
        text=True,
        check=False,
    )
    if res.returncode != 0:
        raise RoundError(f"failed listing fuzz cases from {_display_path(binary)}: {res.stderr.strip()}")
    return [line.strip() for line in res.stdout.splitlines() if line.strip()]


def _discover_cases(prefix: Path, mods_filter: set[str] | None) -> list[CaseSpec]:
    """Discover all fuzz cases from built `<prefix>/afl/test/*` binaries."""
    test_dir = prefix / "afl" / "test"
    if not test_dir.is_dir():
        raise RoundError(f"missing {_display_path(test_dir)} (run 'make afl-build' first)")

    specs: list[CaseSpec] = []
    for binary in sorted(test_dir.iterdir()):
        if not binary.is_file() or not os.access(binary, os.X_OK):
            continue
        mod = binary.name
        if mods_filter is not None and mod not in mods_filter:
            continue
        for case in _list_module_cases(binary):
            specs.append(CaseSpec(mod=mod, case=case, workers=1))
    return specs


def _resolve_specs(args: argparse.Namespace, prefix: Path) -> list[CaseSpec]:
    """Combine `--case`, `--all`, and `--mods` flags into an ordered deduplicated spec list."""
    specs: list[CaseSpec] = []
    seen: set[tuple[str, str]] = set()

    if args.all or args.mods:
        mods_filter = (
            {m.strip() for m in args.mods.split(",") if m.strip()}
            if args.mods
            else None
        )
        for spec in _discover_cases(prefix, mods_filter):
            key = (spec.mod, spec.case)
            if key not in seen:
                seen.add(key)
                specs.append(spec)

    for raw in args.case or []:
        spec = _parse_case_spec(raw)
        key = (spec.mod, spec.case)
        if key in seen:
            specs = [s for s in specs if (s.mod, s.case) != key]
        seen.add(key)
        specs.append(spec)

    if not specs:
        raise RoundError("no fuzz cases selected (pass --case <mod>:<case>, --mods <list>, or --all)")
    return specs


def _check_preflight(specs: list[CaseSpec], prefix: Path, use_oracle: bool) -> None:
    """Validate host `core_pattern`, `afl-fuzz` binary, and required compiled test binaries."""
    core_pattern = Path("/proc/sys/kernel/core_pattern").read_text(encoding="utf-8").strip()
    if not core_pattern.startswith("core"):
        raise RoundError(
            f"kernel.core_pattern is '{core_pattern}' (must start with 'core'; run 'make afl-setup')"
        )
    if shutil.which("afl-fuzz") is None:
        raise RoundError("afl-fuzz not found on PATH (install afl++)")

    checked_mods: dict[str, set[str]] = {}
    for spec in specs:
        binary = prefix / "afl" / "test" / spec.mod
        if not binary.is_file():
            raise RoundError(
                f"missing {_display_path(binary)} (run 'make TEST={spec.mod} afl-build')"
            )
        if spec.mod not in checked_mods:
            checked_mods[spec.mod] = set(_list_module_cases(binary))
        if spec.case not in checked_mods[spec.mod]:
            raise RoundError(f"fuzz case '{spec.case}' not found in module '{spec.mod}'")

    if use_oracle:
        oracle_bin = prefix / "test" / "engine"
        if not oracle_bin.is_file():
            raise RoundError(
                f"missing {_display_path(oracle_bin)} for --oracle (run 'make build/test/engine')"
            )


def _build_worker_plans(
    specs: list[CaseSpec],
    prefix: Path,
    duration_s: int,
    start_core: int,
    max_cores: int,
    oracle_threads: int,
    extra_afl_args: list[str],
) -> list[WorkerPlan]:
    """Assign distinct CPU cores and concrete `afl-fuzz` argvs to every worker."""
    total_workers = sum(s.workers for s in specs)
    avail_afl_cores = max_cores - oracle_threads
    if avail_afl_cores < 1:
        raise RoundError(
            f"no cores left for AFL++ workers (cores={max_cores}, oracle_threads={oracle_threads})"
        )
    if total_workers > avail_afl_cores:
        raise RoundError(
            f"requested {total_workers} AFL++ workers but only {avail_afl_cores} cores available "
            f"(cores={max_cores}, oracle_threads={oracle_threads}; raise --cores or narrow cases)"
        )

    cpu_count = os.cpu_count() or 1
    if start_core < 0 or start_core + total_workers > cpu_count:
        raise RoundError(
            f"core range [{start_core}, {start_core + total_workers - 1}] exceeds host CPU count ({cpu_count})"
        )

    plans: list[WorkerPlan] = []
    next_core = start_core
    logs_dir = prefix / "afl" / "logs"

    for spec in specs:
        binary = prefix / "afl" / "test" / spec.mod
        in_dir = prefix / "afl" / "in" / spec.case
        out_dir = prefix / "afl" / "out" / spec.case
        timeout = CASE_TIMEOUTS.get(spec.case, DEFAULT_TIMEOUT)

        for idx in range(spec.workers):
            if spec.workers == 1:
                role = "single"
                role_flags: list[str] = []
            elif idx == 0:
                role = "default"
                role_flags = ["-M", "default"]
            else:
                role = f"s{idx}"
                role_flags = ["-S", role]

            argv = [
                "afl-fuzz",
                "-i", str(in_dir),
                "-o", str(out_dir),
                "-t", timeout,
                "-V", str(duration_s),
                "-b", str(next_core),
                *role_flags,
                *extra_afl_args,
                "--",
                str(binary),
                "--afl",
                "-x", spec.case,
            ]
            plans.append(WorkerPlan(
                mod=spec.mod,
                case=spec.case,
                role=role,
                core=next_core,
                timeout=timeout,
                binary=binary,
                in_dir=in_dir,
                out_dir=out_dir,
                log_path=logs_dir / f"{spec.case}_{role}.log",
                argv=tuple(argv),
            ))
            next_core += 1

    return plans


def _build_oracle_plan(
    prefix: Path,
    duration_s: int,
    threads: int,
    clear_first: bool,
) -> OraclePlan:
    """Build the `scripts/oracle-fuzz.py` plan when `--oracle` is enabled."""
    out_dir = prefix / "oracle-fuzz"
    binary = prefix / "test" / "engine"
    argv = [
        sys.executable,
        str(ORACLE_SCRIPT),
        "--binary", str(binary),
        "--out", str(out_dir),
        "--duration", str(duration_s),
        "--threads", str(threads),
    ]
    if clear_first:
        argv.append("--clear")
    return OraclePlan(
        binary=binary,
        out_dir=out_dir,
        log_path=prefix / "afl" / "logs" / "oracle_deep.log",
        threads=threads,
        argv=tuple(argv),
    )


# -----------------------------------------------------------------------------
# execution & process supervision
# -----------------------------------------------------------------------------


def _prepare_dirs_and_seeds(
    plans: list[WorkerPlan], fresh: bool,
) -> None:
    """Create input/output/log directories and populate seed corpora once per unique case."""
    seen_cases: set[str] = set()
    for plan in plans:
        plan.log_path.parent.mkdir(parents=True, exist_ok=True)
        if plan.case in seen_cases:
            continue
        seen_cases.add(plan.case)
        if fresh and plan.out_dir.exists():
            shutil.rmtree(plan.out_dir)
        plan.out_dir.mkdir(parents=True, exist_ok=True)
        res = subprocess.run(
            [str(SEEDS_SCRIPT), plan.case, str(plan.in_dir)],
            cwd=ROOT,
            capture_output=True,
            text=True,
            check=False,
        )
        if res.returncode != 0:
            raise RoundError(f"seed prep failed for {plan.case}: {res.stderr.strip()}")


def _spawn_round(
    plans: list[WorkerPlan],
    oracle: OraclePlan | None,
    resume: bool,
) -> list[RunningProc]:
    """Launch all AFL++ workers and optional oracle in isolated process groups."""
    env = os.environ.copy()
    env.update(BASE_AFL_ENV)
    if resume:
        env["AFL_AUTORESUME"] = "1"
    else:
        env.pop("AFL_AUTORESUME", None)

    running: list[RunningProc] = []
    try:
        for plan in plans:
            handle = plan.log_path.open("wb")
            try:
                proc = subprocess.Popen(
                    plan.argv,
                    cwd=ROOT,
                    env=env,
                    stdin=subprocess.DEVNULL,
                    stdout=handle,
                    stderr=subprocess.STDOUT,
                    start_new_session=True,
                )
            except BaseException:
                handle.close()
                raise
            running.append(RunningProc(
                label=f"{plan.mod}:{plan.case}[{plan.role}]@cpu{plan.core}",
                log_path=plan.log_path,
                proc=proc,
                log_file=handle,
            ))

        if oracle is not None:
            oracle.log_path.parent.mkdir(parents=True, exist_ok=True)
            handle = oracle.log_path.open("wb")
            try:
                proc = subprocess.Popen(
                    oracle.argv,
                    cwd=ROOT,
                    stdin=subprocess.DEVNULL,
                    stdout=handle,
                    stderr=subprocess.STDOUT,
                    start_new_session=True,
                )
            except BaseException:
                handle.close()
                raise
            running.append(RunningProc(
                label=f"oracle_deep({oracle.threads}t)",
                log_path=oracle.log_path,
                proc=proc,
                log_file=handle,
            ))
    except BaseException:
        _terminate_all(running)
        raise

    return running


def _terminate_all(running: list[RunningProc]) -> None:
    """Send SIGTERM (then SIGKILL fallback) to every live child process group."""
    for item in running:
        if item.proc.poll() is not None:
            continue
        try:
            os.killpg(item.proc.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass

    deadline = time.monotonic() + 5.0
    for item in running:
        if item.proc.poll() is not None:
            continue
        rem = max(0.0, deadline - time.monotonic())
        try:
            item.proc.wait(timeout=rem)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(item.proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            item.proc.wait()

    for item in running:
        item.log_file.close()


def _stop_overrun_workers(running: list[RunningProc]) -> None:
    """Send SIGINT to workers still alive past the grace deadline (escalate to SIGKILL)."""
    alive = [item for item in running if item.proc.poll() is None]
    if not alive:
        return
    names = ", ".join(item.label for item in alive)
    print(f"[afl-round] grace deadline reached; stopping overrun worker(s): {names}")
    sys.stdout.flush()
    for item in alive:
        try:
            os.killpg(item.proc.pid, signal.SIGINT)
        except ProcessLookupError:
            pass

    kill_at = time.monotonic() + 10.0
    for item in alive:
        rem = max(0.0, kill_at - time.monotonic())
        try:
            item.exit_code = item.proc.wait(timeout=rem)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(item.proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            item.exit_code = item.proc.wait()


def _wait_for_round(running: list[RunningProc], deadline: float | None = None) -> bool:
    """Wait until every worker exits (or hits `deadline`); return True on SIGINT/SIGTERM."""
    interrupted = False

    def _on_signal(_signum: int, _frame: FrameType | None) -> None:
        nonlocal interrupted
        interrupted = True
        _terminate_all(running)

    prev_int = signal.signal(signal.SIGINT, _on_signal)
    prev_term = signal.signal(signal.SIGTERM, _on_signal)
    try:
        while not interrupted:
            pending = False
            for item in running:
                rc = item.proc.poll()
                if rc is None:
                    pending = True
                else:
                    item.exit_code = rc
            if not pending:
                break
            if deadline is not None and time.monotonic() >= deadline:
                _stop_overrun_workers(running)
                break
            time.sleep(0.25)
    finally:
        signal.signal(signal.SIGINT, prev_int)
        signal.signal(signal.SIGTERM, prev_term)
        for item in running:
            item.log_file.close()

    return interrupted


# -----------------------------------------------------------------------------
# stats collection & reporting
# -----------------------------------------------------------------------------


def _parse_kv_file(path: Path) -> dict[str, str]:
    """Parse an AFL++-style `key : value` stats file into a flat string dict."""
    if not path.is_file():
        return {}
    out: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        if ":" not in line:
            continue
        key, val = line.split(":", 1)
        out[key.strip()] = val.strip()
    return out


def _list_findings(directory: Path) -> list[Path]:
    """List actual crash/hang files inside `directory`, ignoring README sentinels."""
    if not directory.is_dir():
        return []
    return sorted(
        p for p in directory.iterdir()
        if p.is_file() and p.name not in IGNORED_FINDINGS
    )


def _collect_case_summary(spec: CaseSpec, prefix: Path) -> CaseSummary:
    """Aggregate `fuzzer_stats` and on-disk findings across all worker subdirs of one case."""
    summary = CaseSummary(mod=spec.mod, case=spec.case)
    out_dir = prefix / "afl" / "out" / spec.case
    if not out_dir.is_dir():
        return summary

    for sub in sorted(out_dir.iterdir()):
        if not sub.is_dir():
            continue
        kv = _parse_kv_file(sub / "fuzzer_stats")
        if kv:
            summary.execs_done += int(kv.get("execs_done", "0"))
            summary.execs_per_sec += float(kv.get("execs_per_sec", "0.0"))
            summary.corpus_count = max(summary.corpus_count, int(kv.get("corpus_count", "0")))
            cvg_str = kv.get("bitmap_cvg", "0").rstrip("%")
            summary.bitmap_cvg = max(summary.bitmap_cvg, float(cvg_str or "0.0"))
            summary.cycles_done = max(summary.cycles_done, int(kv.get("cycles_done", "0")))
        summary.crashes.extend(_list_findings(sub / "crashes"))
        summary.hangs.extend(_list_findings(sub / "hangs"))

    return summary


def _collect_oracle_summary(prefix: Path) -> OracleSummary:
    """Read `oracle-fuzz/stats.txt` and enumerate captured failure logs."""
    out_dir = prefix / "oracle-fuzz"
    kv = _parse_kv_file(out_dir / "stats.txt")
    fail_dir = out_dir / "failures"
    failures = sorted(fail_dir.glob("fail_*.log")) if fail_dir.is_dir() else []
    return OracleSummary(
        scenes_done=int(kv.get("scenes_done", "0")),
        scenes_per_sec=float(kv.get("scenes_per_sec", "0.0")),
        batches_done=int(kv.get("batches_done", "0")),
        elapsed_s=float(kv.get("elapsed_s", "0.0")),
        failures=failures,
    )


def _print_tail(path: Path, lines: int = 12) -> None:
    """Print the last `lines` of a worker log file for quick failure diagnosis."""
    if not path.is_file():
        return
    tail = path.read_text(encoding="utf-8", errors="replace").splitlines()[-lines:]
    for line in tail:
        print(f"    | {line}")


def _print_summary(
    summaries: list[CaseSummary],
    oracle: OracleSummary | None,
    running: list[RunningProc],
    elapsed_s: float,
    interrupted: bool,
) -> bool:
    """Print consolidated stats table and replay commands; return True if any findings/errors exist."""
    status = "interrupted" if interrupted else "done"
    print(f"\n[afl-round] {status} in {elapsed_s:.1f}s")
    name_w = max(24, max((len(s.case) for s in summaries), default=24) + 1)
    hdr = (
        f"  {'Case':<{name_w}} {'Mod':<8} {'Execs':>10} {'Exec/s':>8} "
        f"{'Corpus':>7} {'Cvg%':>6} {'Cyc':>4} {'Crash':>6} {'Hang':>5}"
    )
    print(hdr)
    print("  " + "-" * (len(hdr) - 2))

    has_findings = False
    for s in summaries:
        if s.crashes or s.hangs:
            has_findings = True
        print(
            f"  {s.case:<{name_w}} {s.mod:<8} {s.execs_done:>10} {s.execs_per_sec:>8.1f} "
            f"{s.corpus_count:>7} {s.bitmap_cvg:>5.1f}% {s.cycles_done:>4} "
            f"{len(s.crashes):>6} {len(s.hangs):>5}"
        )

    if oracle is not None:
        if oracle.failures:
            has_findings = True
        print(
            f"\n  [oracle-deep] scenes={oracle.scenes_done} "
            f"rate={oracle.scenes_per_sec:.2f}/s batches={oracle.batches_done} "
            f"failures={len(oracle.failures)}"
        )

    # Surface abnormal worker exits with log tails.
    worker_err = False
    for item in running:
        if item.exit_code not in (0, None) and not interrupted:
            # oracle-fuzz exits 1 on captured failures; flag non-zero AFL exits explicitly.
            if item.label.startswith("oracle_deep") and item.exit_code == 1:
                continue
            worker_err = True
            print(f"\n  [warn] {item.label} exited with code {item.exit_code} ({_display_path(item.log_path)}):")
            _print_tail(item.log_path)

    # Emit exact replay commands for any findings on disk.
    if has_findings:
        print("\nFindings & replay commands:")
        for s in summaries:
            for kind, paths in (("crash", s.crashes), ("hang", s.hangs)):
                for path in paths:
                    rel = _display_path(path)
                    print(f"  [{kind}] {rel}")
                    print(f"    make TEST_ARGS=\"-x {s.case} --input {rel}\" san-{s.mod}")
        if oracle is not None:
            for log in oracle.failures:
                print(f"  [oracle] {_display_path(log)}")

    return has_findings or worker_err


# -----------------------------------------------------------------------------
# cli
# -----------------------------------------------------------------------------


def _build_parser() -> argparse.ArgumentParser:
    """Construct the CLI argument parser."""
    p = argparse.ArgumentParser(
        description="Run a single pinned parallel AFL++ round (and optional lighting oracle)."
    )
    p.add_argument(
        "--duration", type=int, default=600,
        help="Wall-clock duration in seconds for every worker (default: 600)",
    )
    p.add_argument(
        "--case", action="append", default=[],
        help="Target spec <mod>:<case>[:<workers>] (repeatable)",
    )
    p.add_argument(
        "--all", action="store_true",
        help="Include all fuzz cases discovered from built <prefix>/afl/test/* binaries",
    )
    p.add_argument(
        "--mods", default="",
        help="Comma-separated module filter for discovery (e.g. engine,geom,utils)",
    )
    p.add_argument(
        "--cores", type=int, default=0,
        help="Max CPU cores for AFL++ workers + oracle threads (default: nproc - 4)",
    )
    p.add_argument(
        "--start-core", type=int, default=0,
        help="First CPU core ID for AFL++ -b pinning (default: 0)",
    )
    mode = p.add_mutually_exclusive_group()
    mode.add_argument(
        "--resume", action="store_true",
        help="Set AFL_AUTORESUME=1 to carry over existing corpus/sessions",
    )
    mode.add_argument(
        "--fresh", action="store_true",
        help="Remove existing <prefix>/afl/out/<case> dirs before launching",
    )
    p.add_argument(
        "--oracle", action="store_true",
        help="Also run scripts/oracle-fuzz.py in parallel for the same duration",
    )
    p.add_argument(
        "--oracle-threads", type=int, default=4,
        help="Worker thread count for --oracle (default: 4)",
    )
    p.add_argument(
        "--oracle-clear", action="store_true",
        help="Pass --clear to scripts/oracle-fuzz.py before starting",
    )
    p.add_argument(
        "--grace", type=int, default=DEFAULT_GRACE_SECS,
        help=f"Seconds past --duration before SIGINT stops overrun workers (0 = wait forever, default: {DEFAULT_GRACE_SECS})",
    )
    p.add_argument(
        "--afl-arg", action="append", default=[],
        help="Extra argument forwarded verbatim to every afl-fuzz worker (repeatable)",
    )
    p.add_argument(
        "--prefix", default="build",
        help="Build prefix directory (default: build)",
    )
    p.add_argument(
        "--dry-run", action="store_true",
        help="Print planned core assignments and commands without launching",
    )
    p.add_argument(
        "--check-only", action="store_true",
        help="Do not launch; collect and print stats/findings for selected cases",
    )
    return p


def _print_dry_run(plans: list[WorkerPlan], oracle: OraclePlan | None, resume: bool) -> None:
    """Display planned core assignments and exact commands for `--dry-run`."""
    print(f"[afl-round] dry-run: {len(plans)} AFL++ worker(s), resume={resume}")
    for plan in plans:
        print(f"  cpu {plan.core:>2} | {plan.mod}:{plan.case} [{plan.role}] | {' '.join(plan.argv)}")
    if oracle is not None:
        print(f"  oracle ({oracle.threads}t) | {' '.join(oracle.argv)}")


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint for `scripts/afl-round.py`."""
    args = _build_parser().parse_args(argv)
    if args.duration < 1:
        print("error: --duration must be >= 1", file=sys.stderr)
        return 2
    if args.grace < 0:
        print("error: --grace must be >= 0 (0 = wait forever)", file=sys.stderr)
        return 2
    if args.oracle_threads < 1:
        print("error: --oracle-threads must be >= 1", file=sys.stderr)
        return 2
    if args.cores < 0:
        print("error: --cores must be >= 0 (0 = auto)", file=sys.stderr)
        return 2

    prefix = Path(args.prefix)
    if not prefix.is_absolute():
        prefix = ROOT / prefix

    try:
        specs = _resolve_specs(args, prefix)
        if args.check_only:
            summaries = [_collect_case_summary(s, prefix) for s in specs]
            oracle_sum = _collect_oracle_summary(prefix) if args.oracle else None
            bad = _print_summary(summaries, oracle_sum, [], 0.0, False)
            return 1 if bad else 0

        if not args.dry_run:
            _check_preflight(specs, prefix, args.oracle)

        cpu_count = os.cpu_count() or 1
        max_cores = args.cores if args.cores > 0 else max(1, cpu_count - DEFAULT_RESERVE_CORES)
        oracle_threads = args.oracle_threads if args.oracle else 0

        plans = _build_worker_plans(
            specs=specs,
            prefix=prefix,
            duration_s=args.duration,
            start_core=args.start_core,
            max_cores=max_cores,
            oracle_threads=oracle_threads,
            extra_afl_args=args.afl_arg,
        )
        oracle_plan = (
            _build_oracle_plan(prefix, args.duration, args.oracle_threads, args.oracle_clear)
            if args.oracle
            else None
        )

        if args.dry_run:
            _print_dry_run(plans, oracle_plan, args.resume)
            return 0

        _prepare_dirs_and_seeds(plans, fresh=args.fresh)
        t0 = time.monotonic()
        print(
            f"[afl-round] launching {len(plans)} AFL++ worker(s)"
            f"{f' + oracle ({oracle_plan.threads}t)' if oracle_plan else ''} "
            f"for {args.duration}s (resume={args.resume})..."
        )
        sys.stdout.flush()
        running = _spawn_round(plans, oracle_plan, resume=args.resume)
        deadline = (t0 + args.duration + args.grace) if args.grace > 0 else None
        interrupted = _wait_for_round(running, deadline=deadline)
        elapsed_s = time.monotonic() - t0

        summaries = [_collect_case_summary(s, prefix) for s in specs]
        oracle_sum = _collect_oracle_summary(prefix) if args.oracle else None
        bad = _print_summary(summaries, oracle_sum, running, elapsed_s, interrupted)
        return 1 if (bad or interrupted) else 0
    except RoundError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
