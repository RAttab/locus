#!/usr/bin/env python3
"""Benchmark runner, statistical analyzer, A/B comparator, and trend tracker for Locus.

Usage:
    python3 scripts/bench.py run [--suite S ...] [--filter SUBSTR] [--iters N]
    python3 scripts/bench.py quick [--suite S ...] [--filter SUBSTR]
    python3 scripts/bench.py map --map PATH [--quick] [--filter SUBSTR]
    python3 scripts/bench.py compare (--a DIR_A --b DIR_B | --a-json A --b-json B)
    python3 scripts/bench.py trend [--filter SUBSTR] [--limit N]
"""

import argparse
import json
import math
import os
import random
import shutil
import statistics
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path


# -----------------------------------------------------------------------------
# constants & types
# -----------------------------------------------------------------------------

# Default benchmark executables run by `run` and `quick` when --suite is omitted.
DEFAULT_SUITES: tuple[str, ...] = ("cpu_geom", "cpu_map_io", "cpu_assets_ui", "gpu_editor")

# Default output directory for persistent baseline JSONs and commit trend history.
BENCH_DIR = Path(".bench")

# Deterministic PRNG seed for 10,000-resample bootstrap confidence intervals.
BOOTSTRAP_SEED = 0x4C4F4355535F4253
BOOTSTRAP_RESAMPLES = 10_000


class BenchError(Exception):
    """Expected operational or validation failure in scripts/bench.py."""


@dataclass(frozen=True, slots=True)
class HostEnv:
    cpu_model: str
    cpu_count: int
    governor: str
    boost: str
    kernel: str
    git_sha: str
    git_dirty: bool
    pinned_core: int | None


@dataclass(frozen=True, slots=True)
class CaseStats:
    n: int
    median: float
    mad: float
    iqr: float
    p5: float
    p50: float
    p95: float
    p99: float
    trimmed_mean: float
    ci_lo: float
    ci_hi: float
    cv_pct: float
    noisy: bool


@dataclass(frozen=True, slots=True)
class CaseRecord:
    suite: str
    group: str
    name: str
    unit: str
    is_gpu: bool
    samples: list[dict[str, object]]
    stats: CaseStats
    stage_names: list[str]
    gl: dict[str, object]

    @property
    def full_name(self) -> str:
        return f"{self.group}/{self.name}"


# -----------------------------------------------------------------------------
# host environment & confounding controls
# -----------------------------------------------------------------------------


def _read_sysfs(path: Path, default: str = "unknown") -> str:
    """Read and strip a single-line sysfs attribute, returning `default` if absent."""
    try:
        return path.read_text(encoding="utf-8").strip() or default
    except OSError:
        return default


def _read_cpu_model() -> str:
    """Extract the CPU model name string from /proc/cpuinfo."""
    try:
        for line in Path("/proc/cpuinfo").read_text(encoding="utf-8").splitlines():
            if line.startswith("model name") and ":" in line:
                return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return "unknown"


def _git_status() -> tuple[str, bool]:
    """Return (short_sha, is_dirty) for the current workspace."""
    sha = "unknown"
    dirty = False
    r1 = subprocess.run(["git", "rev-parse", "--short", "HEAD"], capture_output=True, text=True)
    if r1.returncode == 0 and r1.stdout.strip():
        sha = r1.stdout.strip()
    r2 = subprocess.run(["git", "status", "--porcelain"], capture_output=True, text=True)
    if r2.returncode == 0 and r2.stdout.strip():
        dirty = True
    return sha, dirty


def collect_host_env(pin_core: int | None) -> HostEnv:
    """Collect CPU governor, boost state, kernel, and git metadata; warn on confounding settings."""
    gov = _read_sysfs(Path("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor"))
    boost = _read_sysfs(Path("/sys/devices/system/cpu/cpufreq/boost"))
    if boost == "unknown":
        boost = _read_sysfs(Path("/sys/devices/system/cpu/amd_pstate/status"))
    if gov == "powersave":
        print(
            "warning: CPU scaling_governor is 'powersave' (noisy baselines; "
            "consider 'cpupower frequency-set -g performance')",
            file=sys.stderr,
        )
    sha, dirty = _git_status()
    used_core = (
        pin_core
        if (pin_core is not None and pin_core >= 0 and shutil.which("taskset"))
        else None
    )
    return HostEnv(
        cpu_model=_read_cpu_model(),
        cpu_count=os.cpu_count() or 1,
        governor=gov,
        boost=boost,
        kernel=os.uname().release,
        git_sha=sha,
        git_dirty=dirty,
        pinned_core=used_core,
    )


def _resolve_requested_core(core: int | None) -> int | None:
    """Validate --core (must be >= -1) and return it."""
    if core is not None and core < -1:
        raise BenchError(f"invalid --core {core} (expected >= -1)")
    return core


def _effective_suite_core(suite: str, requested_core: int | None) -> int | None:
    """Resolve taskset core for `suite` (CPU suites default to 0, GPU suites unpinned)."""
    if requested_core is not None:
        return None if requested_core == -1 else requested_core
    return None if suite.startswith("gpu_") else 0


def _atomic_write_text(dst: Path, text: str) -> None:
    """Atomically write UTF-8 `text` to `dst` via sibling temp file and os.replace()."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(f".{dst.name}.tmp.{os.getpid()}")
    tmp.write_text(text, encoding="utf-8")
    os.replace(tmp, dst)


# -----------------------------------------------------------------------------
# statistics & hypothesis testing
# -----------------------------------------------------------------------------


def _percentile(sorted_vals: list[float], q: float) -> float:
    """Linear-interpolated percentile at q in [0, 1] on a pre-sorted non-empty list."""
    n = len(sorted_vals)
    if n == 1:
        return sorted_vals[0]
    pos = q * (n - 1)
    lo = int(math.floor(pos))
    hi = min(lo + 1, n - 1)
    frac = pos - lo
    return sorted_vals[lo] * (1.0 - frac) + sorted_vals[hi] * frac


def _trimmed_mean(sorted_vals: list[float], frac: float = 0.10) -> float:
    """Compute symmetric trimmed mean dropping `frac` from each tail (when n >= 5)."""
    n = len(sorted_vals)
    k = int(math.floor(n * frac))
    if k == 0 or 2 * k >= n:
        return statistics.fmean(sorted_vals)
    return statistics.fmean(sorted_vals[k : n - k])


def _bootstrap_median_ci(vals: list[float]) -> tuple[float, float]:
    """Compute deterministic 10,000-resample bootstrap 95% CI of the median."""
    n = len(vals)
    if n <= 1:
        return vals[0], vals[0]
    rng = random.Random(BOOTSTRAP_SEED)
    meds: list[float] = []
    for _ in range(BOOTSTRAP_RESAMPLES):
        draw = [vals[rng.randrange(n)] for _ in range(n)]
        draw.sort()
        meds.append(_percentile(draw, 0.5))
    meds.sort()
    return _percentile(meds, 0.025), _percentile(meds, 0.975)


def compute_stats(vals: list[float]) -> CaseStats:
    """Compute robust location, spread, tail percentiles, bootstrap CI, and CV%."""
    if not vals:
        raise BenchError("cannot compute statistics for empty sample list")
    s = sorted(vals)
    n = len(s)
    med = _percentile(s, 0.5)
    devs = sorted(abs(v - med) for v in s)
    mad = _percentile(devs, 0.5)
    q25 = _percentile(s, 0.25)
    q75 = _percentile(s, 0.75)
    mean = statistics.fmean(s)
    stdev = statistics.stdev(s) if n >= 2 else 0.0
    cv_pct = (stdev / mean * 100.0) if mean > 0.0 else 0.0
    ci_lo, ci_hi = _bootstrap_median_ci(s)
    return CaseStats(
        n=n,
        median=med,
        mad=mad,
        iqr=q75 - q25,
        p5=_percentile(s, 0.05),
        p50=med,
        p95=_percentile(s, 0.95),
        p99=_percentile(s, 0.99),
        trimmed_mean=_trimmed_mean(s, 0.10),
        ci_lo=ci_lo,
        ci_hi=ci_hi,
        cv_pct=cv_pct,
        noisy=cv_pct > 10.0,
    )


def _mann_whitney_u_pvalue(a: list[float], b: list[float]) -> float:
    """Compute two-sided Mann-Whitney U p-value using tie-corrected normal approximation."""
    n1, n2 = len(a), len(b)
    if n1 == 0 or n2 == 0:
        return 1.0
    tagged = [(v, 0) for v in a] + [(v, 1) for v in b]
    tagged.sort(key=lambda x: x[0])

    ranks_a = 0.0
    tie_corr = 0.0
    i = 0
    n = n1 + n2
    while i < n:
        j = i + 1
        while j < n and tagged[j][0] == tagged[i][0]:
            j += 1
        t = j - i
        avg_rank = 0.5 * (i + 1 + j)
        for k in range(i, j):
            if tagged[k][1] == 0:
                ranks_a += avg_rank
        if t > 1:
            tie_corr += t * (t * t - 1)
        i = j

    u1 = ranks_a - 0.5 * n1 * (n1 + 1)
    mean_u = 0.5 * n1 * n2
    var_term = ((n + 1.0) - tie_corr / (n * (n - 1))) if n > 1 else 0.0
    sigma = math.sqrt(max(0.0, n1 * n2 * var_term / 12.0))
    if sigma <= 0.0:
        return 1.0
    z = (abs(u1 - mean_u) - 0.5) / sigma
    if z <= 0.0:
        return 1.0
    return min(1.0, math.erfc(z / math.sqrt(2.0)))


def _bootstrap_ratio_ci(a: list[float], b: list[float]) -> tuple[float, float]:
    """Bootstrap 95% CI of median(b) / median(a)."""
    if not a or not b:
        return 1.0, 1.0
    rng = random.Random(BOOTSTRAP_SEED ^ 0xA5A5)
    ratios: list[float] = []
    na, nb = len(a), len(b)
    for _ in range(BOOTSTRAP_RESAMPLES):
        da = sorted(a[rng.randrange(na)] for _ in range(na))
        db = sorted(b[rng.randrange(nb)] for _ in range(nb))
        ma = _percentile(da, 0.5)
        mb = _percentile(db, 0.5)
        ratios.append(mb / ma if ma > 0.0 else 1.0)
    ratios.sort()
    return _percentile(ratios, 0.025), _percentile(ratios, 0.975)


# -----------------------------------------------------------------------------
# execution & parsing
# -----------------------------------------------------------------------------


def _build_bench_cmd(bin_path: Path, args: argparse.Namespace, core: int | None) -> list[str]:
    """Construct the argv list for invoking a compiled benchmark binary."""
    cmd: list[str] = []
    if core is not None and core >= 0 and shutil.which("taskset"):
        cmd.extend(["taskset", "-c", str(core)])
    cmd.append(str(bin_path))
    cmd.append("--json")
    if getattr(args, "filter", None):
        cmd.extend(["--filter", args.filter])
    if getattr(args, "iters", None) is not None:
        cmd.extend(["--iters", str(args.iters)])
    if getattr(args, "warmup", None) is not None:
        cmd.extend(["--warmup", str(args.warmup)])
    if getattr(args, "quick", False):
        cmd.append("--quick")
    if getattr(args, "seed", None) is not None:
        cmd.extend(["--seed", str(args.seed)])
    if getattr(args, "gpu", None):
        cmd.extend(["--gpu", args.gpu])
    if getattr(args, "drm_node", None):
        cmd.extend(["--drm-node", args.drm_node])
    if getattr(args, "map", None):
        cmd.extend(["--map", args.map])
    if getattr(args, "assets_dir", None):
        cmd.extend(["--assets-dir", args.assets_dir])
    return cmd


def _parse_suite_json(raw: dict[str, object]) -> list[CaseRecord]:
    """Parse one benchmark executable's JSON output into typed CaseRecord entries."""
    if not isinstance(raw, dict) or raw.get("schema") != 1:
        raise BenchError("unexpected benchmark JSON schema")
    suite = str(raw.get("suite", "unknown"))
    stage_names = [str(x) for x in (raw.get("stage_names") or [])]
    gl = raw.get("gl") if isinstance(raw.get("gl"), dict) else {}
    cases_raw = raw.get("cases")
    if not isinstance(cases_raw, list):
        raise BenchError(f"invalid cases array in suite '{suite}'")

    records: list[CaseRecord] = []
    for item in cases_raw:
        if not isinstance(item, dict):
            continue
        samples = [s for s in (item.get("samples") or []) if isinstance(s, dict)]
        if not samples:
            continue
        vals = [float(s["value_ns"]) for s in samples]
        records.append(CaseRecord(
            suite=suite,
            group=str(item.get("group", "")),
            name=str(item.get("name", "")),
            unit=str(item.get("unit", "ns")),
            is_gpu=bool(item.get("is_gpu", False)),
            samples=samples,
            stats=compute_stats(vals),
            stage_names=stage_names,
            gl=gl,
        ))
    return records


def _run_binary(
    bin_path: Path,
    args: argparse.Namespace,
    core: int | None,
    allow_software: bool,
) -> tuple[dict[str, object], list[CaseRecord]]:
    """Run one benchmark binary, validate GPU renderer policy, and parse its JSON."""
    if not bin_path.is_file():
        raise BenchError(f"benchmark binary not found: {bin_path} (run `make bench-build`)")
    cmd = _build_bench_cmd(bin_path, args, core)
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        msg = proc.stderr.strip() or proc.stdout.strip() or f"exit code {proc.returncode}"
        raise BenchError(f"{bin_path.name} failed: {msg}")

    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        raise BenchError(f"invalid JSON from {bin_path.name}: {exc}") from exc

    records = _parse_suite_json(data)
    gl = data.get("gl") if isinstance(data.get("gl"), dict) else {}
    if any(r.is_gpu for r in records) and gl.get("is_software") and not allow_software:
        ren = gl.get("renderer", "software")
        raise BenchError(f"refusing software GL renderer '{ren}' without --software")
    return data, records


# -----------------------------------------------------------------------------
# formatting & reporting
# -----------------------------------------------------------------------------


def _fmt_ns(ns: float) -> str:
    """Format nanosecond durations cleanly in ns, us, or ms."""
    if ns >= 1_000_000.0:
        return f"{ns / 1_000_000.0:8.3f} ms"
    if ns >= 1_000.0:
        return f"{ns / 1_000.0:8.2f} us"
    return f"{ns:8.1f} ns"


def _print_env_header(env: HostEnv, gl_info: dict[str, object] | None) -> None:
    """Print host hardware, governor, git commit, and active GL device summary."""
    dirty = "*" if env.git_dirty else ""
    pin = f"core={env.pinned_core}" if env.pinned_core is not None else "unpinned"
    print(
        f"Host: {env.cpu_model} ({env.cpu_count} CPUs, {pin}) | "
        f"gov={env.governor} boost={env.boost} | kernel={env.kernel} | "
        f"git={env.git_sha}{dirty}"
    )
    if gl_info and gl_info.get("renderer"):
        print(
            f"GL:   {gl_info.get('renderer')} ({gl_info.get('vendor')}) | "
            f"drm={gl_info.get('drm_node') or 'default'} | "
            f"sw={gl_info.get('is_software')}"
        )


def _mean_field(samples: list[dict[str, object]], key: str) -> float:
    """Return the arithmetic mean of numeric field `key` across sample dicts."""
    return statistics.fmean(float(s.get(key, 0.0)) for s in samples)


def _print_gpu_details(rec: CaseRecord) -> None:
    """Print GPU/CPU frame averages, light dirty flags, VRAM, and stage breakdown."""
    samples = rec.samples
    cpu_ms = _mean_field(samples, "cpu_ns") / 1e6
    gpu_ms = _mean_field(samples, "gpu_ns") / 1e6
    vram_mb = _mean_field(samples, "vram_bytes") / (1024.0 * 1024.0)
    draws = _mean_field(samples, "draws")
    walls = _mean_field(samples, "walls")
    widx = _mean_field(samples, "wall_idx")
    statics = _mean_field(samples, "statics")
    dyns = _mean_field(samples, "dyns")
    dirty_or = 0
    for s in samples:
        dirty_or |= int(s.get("dirty", 0))
    print(
        f"    cpu={cpu_ms:.3f}ms gpu={gpu_ms:.3f}ms vram={vram_mb:.1f}MB "
        f"draws={draws:.1f} walls={walls:.0f} widx={widx:.0f} "
        f"statics={statics:.0f} dyns={dyns:.0f} dirty=0x{dirty_or:02x}"
    )

    n_st = len(rec.stage_names)
    parts: list[str] = []
    for idx in range(n_st):
        scpu = statistics.fmean(float(s["stage_cpu_ns"][idx]) for s in samples) / 1e6
        sgpu = statistics.fmean(float(s["stage_gpu_ns"][idx]) for s in samples) / 1e6
        if scpu >= 0.005 or sgpu >= 0.005:
            parts.append(f"{rec.stage_names[idx]}={scpu:.2f}/{sgpu:.2f}ms")
    if parts:
        print("    stages(cpu/gpu): " + "  ".join(parts))


def _print_report(env: HostEnv, records: list[CaseRecord]) -> None:
    """Print summary table with median, MAD, IQR, p5/p95/p99, CI, CV%, and GPU details."""
    gl_info = next((r.gl for r in records if r.is_gpu and r.gl.get("renderer")), None)
    _print_env_header(env, gl_info)
    print(
        f"{'Case':<40} {'n':>3}  {'Median':>11}  {'MAD':>11}  {'p95':>11}  "
        f"{'95% CI':>21}  {'CV%':>6}"
    )
    print("-" * 112)
    for rec in records:
        st = rec.stats
        flag = " !" if st.noisy else "  "
        ci_str = f"[{_fmt_ns(st.ci_lo).strip()}, {_fmt_ns(st.ci_hi).strip()}]"
        print(
            f"{rec.full_name:<40} {st.n:>3}  {_fmt_ns(st.median)}  {_fmt_ns(st.mad)}  "
            f"{_fmt_ns(st.p95)}  {ci_str:>21}  {st.cv_pct:>5.1f}%{flag}"
        )
        if rec.is_gpu:
            _print_gpu_details(rec)


def _case_stats_dict(r: CaseRecord) -> dict[str, object]:
    """Serialize full CaseStats and GPU summary fields for persistence."""
    return {
        "n": r.stats.n,
        "median_ns": r.stats.median,
        "mad_ns": r.stats.mad,
        "iqr_ns": r.stats.iqr,
        "p5_ns": r.stats.p5,
        "p50_ns": r.stats.p50,
        "p95_ns": r.stats.p95,
        "p99_ns": r.stats.p99,
        "trimmed_mean_ns": r.stats.trimmed_mean,
        "ci_lo_ns": r.stats.ci_lo,
        "ci_hi_ns": r.stats.ci_hi,
        "cv_pct": r.stats.cv_pct,
        "noisy": r.stats.noisy,
        "is_gpu": r.is_gpu,
        "gpu_ns": _mean_field(r.samples, "gpu_ns") if r.is_gpu else 0.0,
    }


def _save_run(
    env: HostEnv,
    raw_suites: list[dict[str, object]],
    records: list[CaseRecord],
) -> None:
    """Persist latest.json and append one commit-keyed summary row to .bench/history.jsonl."""
    stats_map = {r.full_name: _case_stats_dict(r) for r in records}
    payload = {
        "timestamp": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "env": {
            "cpu_model": env.cpu_model,
            "cpu_count": env.cpu_count,
            "governor": env.governor,
            "boost": env.boost,
            "kernel": env.kernel,
            "git_sha": env.git_sha,
            "git_dirty": env.git_dirty,
            "pinned_core": env.pinned_core,
        },
        "stats": stats_map,
        "suites": raw_suites,
    }
    _atomic_write_text(BENCH_DIR / "latest.json", json.dumps(payload, indent=2) + "\n")

    hist_entry = {
        "timestamp": payload["timestamp"],
        "git_sha": env.git_sha,
        "git_dirty": env.git_dirty,
        "cases": stats_map,
    }
    BENCH_DIR.mkdir(parents=True, exist_ok=True)
    with (BENCH_DIR / "history.jsonl").open("a", encoding="utf-8") as fh:
        fh.write(json.dumps(hist_entry) + "\n")


# -----------------------------------------------------------------------------
# subcommands
# -----------------------------------------------------------------------------


def cmd_run(args: argparse.Namespace) -> int:
    """Execute selected benchmark suites and print + save statistical summaries."""
    req_core = _resolve_requested_core(args.core)
    suites = tuple(args.suite) if args.suite else DEFAULT_SUITES
    env_core = (
        (None if req_core == -1 else req_core)
        if req_core is not None
        else (None if all(s.startswith("gpu_") for s in suites) else 0)
    )
    env = collect_host_env(env_core)
    bin_dir = Path(args.bin_dir)

    raw_suites: list[dict[str, object]] = []
    all_records: list[CaseRecord] = []
    allow_sw = getattr(args, "software", False) or (getattr(args, "gpu", None) == "software")

    for suite in suites:
        suite_core = _effective_suite_core(suite, req_core)
        data, recs = _run_binary(bin_dir / suite, args, suite_core, allow_sw)
        raw_suites.append(data)
        all_records.extend(recs)

    if not all_records:
        raise BenchError("no benchmark cases matched")

    _print_report(env, all_records)
    if not args.no_save:
        _save_run(env, raw_suites, all_records)
    return 0


def cmd_map(args: argparse.Namespace) -> int:
    """Run gpu_editor benchmarks against a specific .locus map or F12 debug dump."""
    map_path = Path(args.map)
    if not map_path.is_file():
        raise BenchError(f"map file not found: {map_path}")

    args.suite = ["gpu_editor"]
    return cmd_run(args)


def _load_saved_records(json_path: Path) -> dict[str, CaseRecord]:
    """Load CaseRecord map from either a saved bench.py latest.json or raw binary JSON."""
    if not json_path.is_file():
        raise BenchError(f"JSON file not found: {json_path}")
    try:
        data = json.loads(json_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise BenchError(f"failed reading {json_path}: {exc}") from exc
    if not isinstance(data, dict):
        raise BenchError(f"invalid JSON object in {json_path}")
    suites = data.get("suites") if isinstance(data.get("suites"), list) else [data]
    out: dict[str, CaseRecord] = {}
    for s in suites:
        if isinstance(s, dict):
            for rec in _parse_suite_json(s):
                out[rec.full_name] = rec
    return out


def _collect_ab_dirs(
    args: argparse.Namespace, req_core: int | None
) -> tuple[dict[str, CaseRecord], dict[str, CaseRecord]]:
    """Run interleaved randomized A/B rounds across two benchmark build directories."""
    if args.rounds < 1:
        raise BenchError("--rounds must be >= 1")
    dir_a, dir_b = Path(args.a), Path(args.b)
    if not dir_a.is_dir() or not dir_b.is_dir():
        raise BenchError("both --a and --b must be existing benchmark binary directories")

    rng = random.Random(BOOTSTRAP_SEED)
    suites = tuple(args.suite) if args.suite else DEFAULT_SUITES
    allow_sw = getattr(args, "software", False) or (getattr(args, "gpu", None) == "software")

    samples_a: dict[str, list[dict[str, object]]] = {}
    samples_b: dict[str, list[dict[str, object]]] = {}
    meta: dict[str, CaseRecord] = {}

    for rnd in range(args.rounds):
        order = [("a", dir_a, samples_a), ("b", dir_b, samples_b)]
        if rng.random() < 0.5:
            order.reverse()
        for _, bdir, bucket in order:
            for suite in suites:
                suite_core = _effective_suite_core(suite, req_core)
                _, recs = _run_binary(bdir / suite, args, suite_core, allow_sw)
                for rec in recs:
                    bucket.setdefault(rec.full_name, []).extend(rec.samples)
                    meta[rec.full_name] = rec
        print(f"compare round {rnd + 1}/{args.rounds} complete", file=sys.stderr)

    def finalize(bucket: dict[str, list[dict[str, object]]]) -> dict[str, CaseRecord]:
        res: dict[str, CaseRecord] = {}
        for k, samps in bucket.items():
            m = meta[k]
            res[k] = CaseRecord(
                suite=m.suite, group=m.group, name=m.name, unit=m.unit, is_gpu=m.is_gpu,
                samples=samps, stats=compute_stats([float(s["value_ns"]) for s in samps]),
                stage_names=m.stage_names, gl=m.gl,
            )
        return res

    return finalize(samples_a), finalize(samples_b)


def cmd_compare(args: argparse.Namespace) -> int:
    """Compare two benchmark runs (saved JSONs or live interleaved A/B directories)."""
    req_core = _resolve_requested_core(args.core)
    if args.a_json and args.b_json:
        rec_a = _load_saved_records(Path(args.a_json))
        rec_b = _load_saved_records(Path(args.b_json))
    elif args.a and args.b:
        rec_a, rec_b = _collect_ab_dirs(args, req_core)
    else:
        raise BenchError("specify either (--a DIR_A --b DIR_B) or (--a-json A --b-json B)")

    filt = (args.filter or "").lower()
    common = sorted(k for k in rec_a if k in rec_b and (not filt or filt in k.lower()))
    if not common:
        raise BenchError("no matching cases between A and B")

    print(
        f"{'Case':<40} {'A median':>11}  {'B median':>11}  {'Delta%':>8}  "
        f"{'Ratio 95% CI':>17}  {'p-val':>9}"
    )
    print("-" * 106)
    for name in common:
        ra, rb = rec_a[name], rec_b[name]
        va = [float(s["value_ns"]) for s in ra.samples]
        vb = [float(s["value_ns"]) for s in rb.samples]
        ma, mb = ra.stats.median, rb.stats.median
        delta_pct = ((mb - ma) / ma * 100.0) if ma > 0.0 else 0.0
        r_lo, r_hi = _bootstrap_ratio_ci(va, vb)
        pval = _mann_whitney_u_pvalue(va, vb)
        sig = "**" if pval < 0.01 else ("*" if pval < 0.05 else " ")
        ci_s = f"[{r_lo:.3f}, {r_hi:.3f}]"
        print(
            f"{name:<40} {_fmt_ns(ma)}  {_fmt_ns(mb)}  {delta_pct:>+7.2f}%  "
            f"{ci_s:>17}  {pval:>7.4f}{sig}"
        )
    return 0


def cmd_trend(args: argparse.Namespace) -> int:
    """Print longitudinal commit-keyed deltas from .bench/history.jsonl."""
    if args.limit < 1:
        raise BenchError("--limit must be >= 1")
    hist_path = BENCH_DIR / "history.jsonl"
    if not hist_path.is_file():
        raise BenchError(f"no history found at {hist_path}")

    try:
        raw_text = hist_path.read_text(encoding="utf-8")
    except OSError as exc:
        raise BenchError(f"failed reading {hist_path}: {exc}") from exc

    entries: list[dict[str, object]] = []
    for lineno, line in enumerate(raw_text.splitlines(), 1):
        if not line.strip():
            continue
        try:
            obj = json.loads(line)
        except json.JSONDecodeError as exc:
            raise BenchError(f"invalid JSON in {hist_path}:{lineno}: {exc}") from exc
        if not isinstance(obj, dict):
            raise BenchError(f"invalid history entry object in {hist_path}:{lineno}")
        entries.append(obj)
    if not entries:
        raise BenchError("history.jsonl is empty")

    entries = entries[-args.limit :]
    latest = entries[-1]
    latest_cases = latest.get("cases")
    if not isinstance(latest_cases, dict):
        raise BenchError("invalid history entry format")

    filt = (args.filter or "").lower()
    keys = sorted(
        k for k, v in latest_cases.items()
        if isinstance(v, dict) and (not filt or filt in k.lower())
    )
    if not keys:
        raise BenchError("no matching cases in history")

    prev = entries[-2] if len(entries) >= 2 else None
    prev_raw = prev.get("cases") if prev else None
    prev_cases = prev_raw if isinstance(prev_raw, dict) else {}
    print(f"Trend ({len(entries)} runs, latest={latest.get('git_sha')}):")
    for k in keys:
        cur_med = float(latest_cases[k]["median_ns"])
        delta_s = ""
        if k in prev_cases and isinstance(prev_cases[k], dict):
            p_med = float(prev_cases[k]["median_ns"])
            pct = ((cur_med - p_med) / p_med * 100.0) if p_med > 0.0 else 0.0
            delta_s = f" (vs prev {pct:+.2f}%)"
        print(f"  {k:<40} {_fmt_ns(cur_med)}{delta_s}")
    return 0


# -----------------------------------------------------------------------------
# cli
# -----------------------------------------------------------------------------


def _add_common_exec_args(ap: argparse.ArgumentParser) -> None:
    """Attach shared execution flags to run/quick/map/compare subparsers."""
    ap.add_argument("--bin-dir", default="build/bench", help="Directory containing bench binaries")
    ap.add_argument("--suite", action="append", help="Benchmark suite binary (repeatable)")
    ap.add_argument("--filter", help="Substring filter passed to benchmark binaries")
    ap.add_argument("--iters", type=int, help="Timed iterations per case")
    ap.add_argument("--warmup", type=int, help="Warmup iterations per case")
    ap.add_argument("--seed", type=int, help="Deterministic PRNG seed")
    ap.add_argument("--gpu", choices=("auto", "discrete", "integrated", "software"))
    ap.add_argument("--drm-node", help="Explicit EGL DRM render node")
    ap.add_argument("--assets-dir", help="Isolated asset packs directory")
    ap.add_argument("--software", action="store_true", help="Allow llvmpipe/software GL")
    ap.add_argument(
        "--core",
        type=int,
        default=None,
        help="Pin CPU process to core via taskset (-1 to unpin; GPU suites default unpinned)",
    )
    ap.add_argument("--no-save", action="store_true", help="Do not write .bench/latest.json")


def main() -> int:
    """Parse CLI arguments and dispatch benchmark subcommands."""
    ap = argparse.ArgumentParser(description="Locus benchmark driver and statistical analyzer.")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_run = sub.add_parser("run", help="Run benchmark suites")
    _add_common_exec_args(p_run)
    p_run.set_defaults(quick=False)

    p_quick = sub.add_parser("quick", help="Run quick benchmark pass")
    _add_common_exec_args(p_quick)
    p_quick.set_defaults(quick=True)

    p_map = sub.add_parser("map", help="Run gpu_editor on a .locus map or F12 dump")
    _add_common_exec_args(p_map)
    p_map.add_argument("--map", required=True, help=".locus map or F12 debug dump path")
    p_map.add_argument("--quick", action="store_true", help="Use shorter quick iterations")

    p_cmp = sub.add_parser("compare", help="Compare two benchmark runs (A/B or JSONs)")
    _add_common_exec_args(p_cmp)
    p_cmp.add_argument("--a", help="Directory A of benchmark binaries")
    p_cmp.add_argument("--b", help="Directory B of benchmark binaries")
    p_cmp.add_argument("--a-json", help="Saved JSON A")
    p_cmp.add_argument("--b-json", help="Saved JSON B")
    p_cmp.add_argument("--rounds", type=int, default=5, help="Interleaved A/B rounds")
    p_cmp.add_argument("--quick", action="store_true", help="Use quick iterations in A/B")

    p_tr = sub.add_parser("trend", help="Show commit-keyed performance trends")
    p_tr.add_argument("--filter", help="Case substring filter")
    p_tr.add_argument("--limit", type=int, default=20, help="Recent entries to inspect")

    args = ap.parse_args()
    try:
        if args.cmd in ("run", "quick"):
            return cmd_run(args)
        if args.cmd == "map":
            return cmd_map(args)
        if args.cmd == "compare":
            return cmd_compare(args)
        if args.cmd == "trend":
            return cmd_trend(args)
        return 2
    except BenchError as exc:
        print(f"bench.py: error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
