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
DEFAULT_SUITES: tuple[str, ...] = ("utils", "geom", "map", "io", "assets", "ui", "engine", "editor")

# Suites containing headless EGL GPU cases (kept unpinned so Mesa/llvmpipe threads scale).
GPU_SUITES: frozenset[str] = frozenset({"engine", "editor"})

# Default output directory for persistent baseline JSONs and commit trend history.
BENCH_DIR = Path(".bench")

# Deterministic PRNG seed for 10,000-resample bootstrap confidence intervals.
BOOTSTRAP_SEED = 0x4C4F4355535F4253
BOOTSTRAP_RESAMPLES = 10_000

# Lighting dirty-bit letter table matching engine_perf_light_bits (src/engine/perf.h).
DIRTY_FLAGS: tuple[tuple[int, str], ...] = (
    (1 << 0, "W"),
    (1 << 1, "H"),
    (1 << 2, "M"),
    (1 << 3, "A"),
    (1 << 4, "S"),
    (1 << 5, "D"),
    (1 << 6, "N"),
    (1 << 7, "B"),
)


class BenchError(Exception):
    """Expected operational or validation failure in scripts/bench.py."""


@dataclass(frozen=True, slots=True)
class HostEnv:
    cpu_model: str
    cpu_count: int
    governor: str
    epp: str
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


def maybe_reexec_perf_profile(no_perf_profile: bool, reason: str = "Locus benchmark") -> None:
    """Re-exec under `powerprofilesctl launch -p performance` when daemon is reachable."""
    if no_perf_profile or os.environ.get("LOCUS_BENCH_PERF_PROFILE"):
        return
    ppctl = shutil.which("powerprofilesctl")
    if not ppctl:
        return
    probe = subprocess.run([ppctl, "list"], capture_output=True, text=True, check=False)
    if probe.returncode != 0 or "performance:" not in probe.stdout:
        return
    os.environ["LOCUS_BENCH_PERF_PROFILE"] = "1"
    os.execvp(
        ppctl,
        [ppctl, "launch", "-p", "performance", "-r", reason, "--", sys.executable, *sys.argv],
    )


def collect_host_env(pin_core: int | None) -> HostEnv:
    """Collect CPU governor, EPP, boost state, kernel, and git metadata; warn on confounding settings."""
    gov = _read_sysfs(Path("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor"))
    epp = _read_sysfs(Path("/sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference"))
    boost = _read_sysfs(Path("/sys/devices/system/cpu/cpufreq/boost"))
    if boost == "unknown":
        boost = _read_sysfs(Path("/sys/devices/system/cpu/amd_pstate/status"))
    if gov == "powersave" and epp != "performance":
        print(
            f"warning: CPU scaling_governor is 'powersave' (epp={epp}; "
            "noisy baselines; enable power-profiles-daemon or set performance governor)",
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
        epp=epp,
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
    return None if suite in GPU_SUITES else 0


def atomic_write_text(dst: Path, text: str) -> None:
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


def fmt_ns(ns: float) -> str:
    """Format nanosecond durations cleanly in ns, us, or ms."""
    if ns >= 1_000_000.0:
        return f"{ns / 1_000_000.0:8.3f} ms"
    if ns >= 1_000.0:
        return f"{ns / 1_000.0:8.2f} us"
    return f"{ns:8.1f} ns"


def _print_env_header(env: HostEnv, gl_info: dict[str, object] | None, color: bool) -> None:
    """Print host hardware, governor, git commit, and active GL device summary."""
    dirty = "*" if env.git_dirty else ""
    pin = f"core={env.pinned_core}" if env.pinned_core is not None else "unpinned"
    epp_s = f" epp={env.epp}" if env.epp != "unknown" else ""
    lbl_h = style("Host:", "1", color)
    print(
        f"{lbl_h} {env.cpu_model} ({env.cpu_count} CPUs, {pin}) | "
        f"gov={env.governor}{epp_s} boost={env.boost} | kernel={env.kernel} | "
        f"git={env.git_sha}{dirty}"
    )
    if gl_info and gl_info.get("renderer"):
        lbl_g = style("GL:  ", "1", color)
        print(
            f"{lbl_g} {gl_info.get('renderer')} ({gl_info.get('vendor')}) | "
            f"drm={gl_info.get('drm_node') or 'default'} | "
            f"sw={gl_info.get('is_software')}"
        )


def _mean_field(samples: list[dict[str, object]], key: str) -> float:
    """Return the arithmetic mean of numeric field `key` across sample dicts."""
    return statistics.fmean(float(s.get(key, 0.0)) for s in samples)


def use_color() -> bool:
    """Return True when stdout is an interactive TTY and NO_COLOR is unset."""
    return sys.stdout.isatty() and not os.environ.get("NO_COLOR")


def style(text: str, code: str, color: bool) -> str:
    """Wrap `text` in an ANSI SGR sequence when color output is enabled."""
    return f"\033[{code}m{text}\033[0m" if (color and code) else text


def fmt_dirty(mask: int) -> str:
    """Format engine_perf_light_bits bitmask into compact flag letters."""
    chars = [ch for bit, ch in DIRTY_FLAGS if mask & bit]
    return "".join(chars) if chars else "-"


def gpu_ms_color(ms: float) -> str:
    """Pick SGR color for GPU frame duration (<=8.3ms green, <=16.6ms default, <=33ms amber, >33ms red)."""
    if ms <= 8.3:
        return "32"
    if ms <= 16.6:
        return ""
    if ms <= 33.0:
        return "33"
    return "31"


def _fmt_ms(ms: float) -> str:
    """Format milliseconds compactly for GPU summary columns."""
    if ms >= 100.0:
        return f"{ms:.1f}ms"
    return f"{ms:.2f}ms"


def _sparkline(vals: list[float]) -> str:
    """Render a compact Unicode sparkline (oldest -> latest) for up to 12 points."""
    if len(vals) < 2:
        return ""
    pts = vals[-12:]
    lo, hi = min(pts), max(pts)
    bars = "▁▂▃▄▅▆▇█"
    if hi <= lo:
        return "▄" * len(pts)
    span = hi - lo
    return "".join(bars[min(7, int((v - lo) / span * 7.999))] for v in pts)


def _group_order_key(group: str) -> tuple[int, str]:
    """Sort groups cleanly: CPU modules in DEFAULT_SUITES order, then engine_gpu, then editor scenes."""
    order = (
        "utils", "geom", "map", "io", "assets", "ui",
        "engine", "engine_gpu",
        "medium_cows", "large_dungeon", "ui_drawer",
    )
    try:
        return (order.index(group), group)
    except ValueError:
        return (len(order), group)


def _top_stage_summary(rec: CaseRecord) -> tuple[str, list[str]]:
    """Return the dominant stage label and non-trivial stage breakdown strings."""
    samples = rec.samples
    top_name = "-"
    top_ms = 0.0
    parts: list[str] = []
    for idx, name in enumerate(rec.stage_names):
        scpu = statistics.fmean(float(s["stage_cpu_ns"][idx]) for s in samples) / 1e6
        sgpu = statistics.fmean(float(s["stage_gpu_ns"][idx]) for s in samples) / 1e6
        dom = max(scpu, sgpu)
        if dom > top_ms:
            top_ms = dom
            top_name = f"{name} {_fmt_ms(dom)}"
        if scpu >= 0.005 or sgpu >= 0.005:
            parts.append(f"{name}={scpu:.2f}/{sgpu:.2f}ms")
    return top_name, parts


def _ci_width_color(st: CaseStats) -> str:
    """Pick SGR color for relative 95% CI width (>30% red, >15% amber)."""
    if st.median <= 0.0:
        return ""
    rel = (st.ci_hi - st.ci_lo) / st.median
    if rel > 0.30:
        return "31"
    if rel > 0.15:
        return "33"
    return ""


def _print_gpu_verbose(rec: CaseRecord, stage_parts: list[str], color: bool) -> None:
    """Print detailed p95/CI, scene counts, and full stage breakdown for a GPU case."""
    samples = rec.samples
    st = rec.stats
    ci_raw = f"[{fmt_ns(st.ci_lo).strip()}, {fmt_ns(st.ci_hi).strip()}]"
    ci_code = _ci_width_color(st)
    ci_s = style(ci_raw, ci_code or "2", color)
    walls = _mean_field(samples, "walls")
    widx = _mean_field(samples, "wall_idx")
    statics = _mean_field(samples, "statics")
    dyns = _mean_field(samples, "dyns")
    lvram_mb = _mean_field(samples, "lighting_vram_bytes") / (1024.0 * 1024.0)
    head = style(f"    p95={fmt_ns(st.p95).strip()}  95% CI=", "2", color)
    tail = style(
        f"  walls={walls:.0f}({widx:.0f})  lights={statics:.0f}s/{dyns:.0f}d"
        f"  light_vram={lvram_mb:.1f}M",
        "2",
        color,
    )
    print(f"{head}{ci_s}{tail}")
    if stage_parts:
        print(style("    stages(cpu/gpu): " + "  ".join(stage_parts), "2", color))


def _print_cpu_section(group: str, recs: list[CaseRecord], color: bool) -> None:
    """Print a grouped table of CPU micro-benchmarks."""
    n_lbl = f"n={recs[0].stats.n}" if len({r.stats.n for r in recs}) == 1 else "mixed n"
    name_w = max(28, max(len(r.name) for r in recs) + 1)
    print()
    print(style(f"[{group}] ({n_lbl})", "1;36", color))
    hdr = f"  {'Case':<{name_w}} {'Median':>11}  {'±MAD':>11}  {'p95':>11}  {'95% CI':>24}  {'CV%':>6}"
    print(style(hdr, "2", color))
    print(style("  " + "-" * (len(hdr) - 2), "2", color))
    for rec in recs:
        st = rec.stats
        ci_raw = f"[{fmt_ns(st.ci_lo).strip()}, {fmt_ns(st.ci_hi).strip()}]"
        ci_pad = f"{ci_raw:>24}"
        ci_s = style(ci_pad, _ci_width_color(st), color)
        cv_s = f"{st.cv_pct:>5.1f}%"
        flag = style(" !", "33", color) if st.noisy else "  "
        if st.noisy:
            cv_s = style(cv_s, "33", color)
        print(
            f"  {rec.name:<{name_w}} {fmt_ns(st.median):>11}  {fmt_ns(st.mad):>11}  "
            f"{fmt_ns(st.p95):>11}  {ci_s}  {cv_s}{flag}"
        )


def _print_gpu_section(
    group: str, recs: list[CaseRecord], verbose: bool, color: bool
) -> None:
    """Print a grouped table of GPU/editor macro scenarios."""
    n_lbl = f"n={recs[0].stats.n}" if len({r.stats.n for r in recs}) == 1 else "mixed n"
    name_w = max(28, max(len(r.name) for r in recs) + 1)
    print()
    print(style(f"[{group}] ({n_lbl})", "1;36", color))
    hdr = (
        f"  {'Case':<{name_w}} {'Median':>11}  {'p95':>11}  {'CPU':>7}  {'GPU':>7}  "
        f"{'Draws':>5}  {'Dirty':<6}  {'VRAM':>6}  {'Top Stage':<22}  {'CV%':>6}"
    )
    print(style(hdr, "2", color))
    print(style("  " + "-" * (len(hdr) - 2), "2", color))
    for rec in recs:
        st = rec.stats
        samples = rec.samples
        cpu_ms = _mean_field(samples, "cpu_ns") / 1e6
        gpu_ms = _mean_field(samples, "gpu_ns") / 1e6
        vram_mb = _mean_field(samples, "vram_bytes") / (1024.0 * 1024.0)
        draws = _mean_field(samples, "draws")
        dirty_or = 0
        for s in samples:
            dirty_or |= int(s.get("dirty", 0))
        dirty_s = fmt_dirty(dirty_or)
        top_stage, stage_parts = _top_stage_summary(rec)

        med_raw = f"{fmt_ns(st.median).strip():>11}"
        med_s = style(med_raw, gpu_ms_color(st.median / 1e6), color)
        p95_raw = f"{fmt_ns(st.p95).strip():>11}"
        p95_s = style(p95_raw, gpu_ms_color(st.p95 / 1e6), color)

        cv_s = f"{st.cv_pct:>5.1f}%"
        flag = style(" !", "33", color) if st.noisy else "  "
        if st.noisy:
            cv_s = style(cv_s, "33", color)

        print(
            f"  {rec.name:<{name_w}} {med_s}  {p95_s}  {_fmt_ms(cpu_ms):>7}  {_fmt_ms(gpu_ms):>7}  "
            f"{draws:>5.0f}  {dirty_s:<6}  {vram_mb:>5.1f}M  {top_stage:<22}  {cv_s}{flag}"
        )
        if verbose:
            _print_gpu_verbose(rec, stage_parts, color)


def _print_report(
    env: HostEnv, records: list[CaseRecord], verbose: bool = False
) -> None:
    """Print grouped CPU and GPU benchmark tables with optional verbose stage details."""
    color = use_color()
    gl_info = next((r.gl for r in records if r.is_gpu and r.gl.get("renderer")), None)
    _print_env_header(env, gl_info, color)

    groups: list[tuple[str, bool, list[CaseRecord]]] = []
    by_group: dict[str, list[CaseRecord]] = {}
    for rec in records:
        if rec.group not in by_group:
            bucket: list[CaseRecord] = []
            by_group[rec.group] = bucket
            groups.append((rec.group, rec.is_gpu, bucket))
        by_group[rec.group].append(rec)

    any_gpu = False
    for group, is_gpu, recs in groups:
        if is_gpu:
            any_gpu = True
            _print_gpu_section(group, recs, verbose, color)
        else:
            _print_cpu_section(group, recs, color)

    print()
    legend = "Legend: ! = noisy (CV > 10%)  |  CI span: amber > 15%, red > 30%"
    if any_gpu:
        legend += (
            "  |  Dirty: W=walls H=heights M=mips A=ao S=static D=dyn N=denoise B=blur"
            "  |  use -v for full stage breakdown"
        )
    print(style(legend, "2", color))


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
    gpu_tag: str | None = None,
    is_map: bool = False,
    map_path: str | None = None,
) -> None:
    """Persist latest[-<tag>].json and append one commit-keyed row to history[-<tag>].jsonl."""
    if is_map:
        suffix = "-map"
    elif gpu_tag in ("integrated", "software"):
        suffix = f"-{gpu_tag}"
    else:
        suffix = ""

    stats_map = {r.full_name: _case_stats_dict(r) for r in records}
    payload = {
        "timestamp": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "env": {
            "cpu_model": env.cpu_model,
            "cpu_count": env.cpu_count,
            "governor": env.governor,
            "epp": env.epp,
            "boost": env.boost,
            "kernel": env.kernel,
            "git_sha": env.git_sha,
            "git_dirty": env.git_dirty,
            "pinned_core": env.pinned_core,
        },
        "stats": stats_map,
        "suites": raw_suites,
    }
    if map_path:
        payload["map_path"] = map_path
    atomic_write_text(BENCH_DIR / f"latest{suffix}.json", json.dumps(payload, indent=2) + "\n")

    hist_entry: dict[str, object] = {
        "timestamp": payload["timestamp"],
        "git_sha": env.git_sha,
        "git_dirty": env.git_dirty,
        "cases": stats_map,
    }
    if map_path:
        hist_entry["map_path"] = map_path
    BENCH_DIR.mkdir(parents=True, exist_ok=True)
    with (BENCH_DIR / f"history{suffix}.jsonl").open("a", encoding="utf-8") as fh:
        fh.write(json.dumps(hist_entry) + "\n")


# -----------------------------------------------------------------------------
# subcommands
# -----------------------------------------------------------------------------


def cmd_run(args: argparse.Namespace) -> int:
    """Execute selected benchmark suites and print + save statistical summaries."""
    maybe_reexec_perf_profile(getattr(args, "no_perf_profile", False))
    req_core = _resolve_requested_core(args.core)
    suites = tuple(args.suite) if args.suite else DEFAULT_SUITES
    env_core = (
        (None if req_core == -1 else req_core)
        if req_core is not None
        else (None if all(s in GPU_SUITES for s in suites) else 0)
    )
    env = collect_host_env(env_core)
    bin_dir = Path(args.bin_dir)

    raw_suites: list[dict[str, object]] = []
    all_records: list[CaseRecord] = []
    gpu_pref = getattr(args, "gpu", None)
    allow_sw = getattr(args, "software", False) or (gpu_pref == "software")

    for suite in suites:
        suite_core = _effective_suite_core(suite, req_core)
        data, recs = _run_binary(bin_dir / suite, args, suite_core, allow_sw)
        raw_suites.append(data)
        all_records.extend(recs)

    if not all_records:
        raise BenchError("no benchmark cases matched")

    _print_report(env, all_records, verbose=getattr(args, "verbose", False))
    map_path = getattr(args, "map", None)
    is_map = bool(map_path)
    is_filtered = bool(getattr(args, "filter", None))
    if not args.no_save and (is_map or not is_filtered):
        _save_run(env, raw_suites, all_records, gpu_pref, is_map=is_map, map_path=map_path)
    return 0


def cmd_map(args: argparse.Namespace) -> int:
    """Run editor GPU benchmarks against a specific .locus map or F12 debug dump."""
    map_path = Path(args.map)
    if not map_path.is_file():
        raise BenchError(f"map file not found: {map_path}")

    args.suite = ["editor"]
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
    maybe_reexec_perf_profile(getattr(args, "no_perf_profile", False))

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


def _rec_dirty_str(rec: CaseRecord) -> str:
    """Summarize unioned light dirty flags across all samples of a GPU case."""
    dirty_or = 0
    for s in rec.samples:
        dirty_or |= int(s.get("dirty", 0))
    return fmt_dirty(dirty_or)


def _print_compare_md(
    title_s: str,
    by_group: dict[str, list[str]],
    rec_a: dict[str, CaseRecord],
    rec_b: dict[str, CaseRecord],
) -> None:
    """Emit a paste-ready GFM comparison table for docs/perf_log.md."""
    any_gpu = any(rec_a[k].is_gpu or rec_b[k].is_gpu for ks in by_group.values() for k in ks)
    print(f"<!-- Compare: {title_s} -->")
    if any_gpu:
        print(
            "| Case | Base | New | Delta | 95% Ratio CI | p-val | Dirty (A->B) | Top Stage (A->B) |"
        )
        print("| :--- | ---: | ---: | ---: | :---: | ---: | :---: | :--- |")
    else:
        print("| Case | Base | New | Delta | 95% Ratio CI | p-val |")
        print("| :--- | ---: | ---: | ---: | :---: | ---: |")

    for group in sorted(by_group, key=_group_order_key):
        for k in sorted(by_group[group]):
            ra, rb = rec_a[k], rec_b[k]
            va = [float(s["value_ns"]) for s in ra.samples]
            vb = [float(s["value_ns"]) for s in rb.samples]
            ma, mb = ra.stats.median, rb.stats.median
            delta_pct = ((mb - ma) / ma * 100.0) if ma > 0.0 else 0.0
            r_lo, r_hi = _bootstrap_ratio_ci(va, vb)
            pval = _mann_whitney_u_pvalue(va, vb)
            sig = "**" if pval < 0.01 else ("*" if pval < 0.05 else "")
            if any_gpu:
                if ra.is_gpu or rb.is_gpu:
                    da, db = _rec_dirty_str(ra), _rec_dirty_str(rb)
                    ta, _ = _top_stage_summary(ra)
                    tb, _ = _top_stage_summary(rb)
                    dirty_col = f"`{da}` -> `{db}`" if da != db else f"`{db}`"
                    stage_col = f"{ta or '—'} -> {tb or '—'}"
                else:
                    dirty_col = "—"
                    stage_col = "—"
                print(
                    f"| `{ra.full_name}` | {fmt_ns(ma).strip()} | {fmt_ns(mb).strip()} | "
                    f"{delta_pct:+.1f}% | [{r_lo:.3f}, {r_hi:.3f}] | {pval:.4f}{sig} | "
                    f"{dirty_col} | {stage_col} |"
                )
            else:
                print(
                    f"| `{ra.full_name}` | {fmt_ns(ma).strip()} | {fmt_ns(mb).strip()} | "
                    f"{delta_pct:+.1f}% | [{r_lo:.3f}, {r_hi:.3f}] | {pval:.4f}{sig} |"
                )


def cmd_compare(args: argparse.Namespace) -> int:
    """Compare two benchmark runs (saved JSONs or live interleaved A/B directories)."""
    req_core = _resolve_requested_core(args.core)
    if args.a_json and args.b_json:
        rec_a = _load_saved_records(Path(args.a_json))
        rec_b = _load_saved_records(Path(args.b_json))
        title_s = f"{Path(args.a_json).name} vs {Path(args.b_json).name}"
    elif args.a and args.b:
        rec_a, rec_b = _collect_ab_dirs(args, req_core)
        title_s = f"{args.a} vs {args.b} ({args.rounds} interleaved rounds)"
    else:
        raise BenchError("specify either (--a DIR_A --b DIR_B) or (--a-json A --b-json B)")

    filt = (args.filter or "").lower()
    common = [k for k in rec_a if k in rec_b and (not filt or filt in k.lower())]
    if not common:
        raise BenchError("no matching cases between A and B")

    by_group: dict[str, list[str]] = {}
    for k in common:
        by_group.setdefault(rec_a[k].group, []).append(k)

    if getattr(args, "markdown", False):
        _print_compare_md(title_s, by_group, rec_a, rec_b)
        return 0

    color = use_color()
    print(f"{style('Compare:', '1', color)} {title_s}")

    n_faster = 0
    n_slower = 0
    n_same = 0

    for group in sorted(by_group, key=_group_order_key):
        keys = sorted(by_group[group])
        name_w = max(28, max(len(rec_a[k].name) for k in keys) + 1)
        print()
        print(style(f"[{group}]", "1;36", color))
        hdr = (
            f"  {'Case':<{name_w}} {'A median':>11}  {'B median':>11}  "
            f"{'Delta%':>9}  {'Ratio 95% CI':>17}  {'p-val':>9}"
        )
        print(style(hdr, "2", color))
        print(style("  " + "-" * (len(hdr) - 2), "2", color))

        for k in keys:
            ra, rb = rec_a[k], rec_b[k]
            va = [float(s["value_ns"]) for s in ra.samples]
            vb = [float(s["value_ns"]) for s in rb.samples]
            ma, mb = ra.stats.median, rb.stats.median
            delta_pct = ((mb - ma) / ma * 100.0) if ma > 0.0 else 0.0
            r_lo, r_hi = _bootstrap_ratio_ci(va, vb)
            pval = _mann_whitney_u_pvalue(va, vb)
            sig = "**" if pval < 0.01 else ("*" if pval < 0.05 else " ")

            if pval < 0.05 and delta_pct < 0.0:
                n_faster += 1
                d_code = "1;32" if pval < 0.01 else "32"
            elif pval < 0.05 and delta_pct > 0.0:
                n_slower += 1
                d_code = "1;31" if pval < 0.01 else "31"
            else:
                n_same += 1
                d_code = "2"

            delta_s = style(f"{delta_pct:>+8.2f}%", d_code, color)
            pval_s = style(f"{pval:>7.4f}{sig:<2}", d_code, color)
            ci_s = f"[{r_lo:.3f}, {r_hi:.3f}]"
            print(
                f"  {ra.name:<{name_w}} {fmt_ns(ma):>11}  {fmt_ns(mb):>11}  "
                f"{delta_s}  {ci_s:>17}  {pval_s}"
            )

    print()
    summary = (
        f"Summary (p < 0.05): "
        f"{style(f'{n_faster} faster', '32' if n_faster else '2', color)}, "
        f"{style(f'{n_slower} slower', '31' if n_slower else '2', color)}, "
        f"{style(f'{n_same} unchanged', '2', color)}"
    )
    print(summary)
    print(style("Legend: * p < 0.05, ** p < 0.01 (Mann-Whitney U)  |  ratio = B / A", "2", color))
    return 0


def _fmt_trend_delta(pct: float | None, color: bool, new_lbl: str = "new") -> str:
    """Format a percentage delta for trend tables with semantic coloring."""
    if pct is None:
        return style(f"{new_lbl:>9}", "2", color)
    raw = f"{pct:>+8.1f}%"
    if pct <= -3.0:
        return style(raw, "32", color)
    if pct >= 5.0:
        return style(raw, "31", color)
    if pct >= 2.0:
        return style(raw, "33", color)
    return style(raw, "2", color)


def cmd_trend(args: argparse.Namespace) -> int:
    """Print longitudinal commit-keyed deltas from .bench/history[-<gpu>].jsonl."""
    if args.limit < 1:
        raise BenchError("--limit must be >= 1")
    gpu_tag = getattr(args, "gpu", None)
    tier = gpu_tag if gpu_tag in ("integrated", "software") else "discrete"
    suffix = f"-{gpu_tag}" if gpu_tag in ("integrated", "software") else ""
    hist_path = BENCH_DIR / f"history{suffix}.jsonl"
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
        raise BenchError(f"{hist_path.name} is empty")

    entries = entries[-args.limit :]
    latest = entries[-1]
    latest_cases = latest.get("cases")
    if not isinstance(latest_cases, dict):
        raise BenchError("invalid history entry format")

    filt = (args.filter or "").lower()
    keys = [
        k for k, v in latest_cases.items()
        if isinstance(v, dict) and (not filt or filt in k.lower())
    ]
    if not keys:
        raise BenchError("no matching cases in history")

    by_group: dict[str, list[tuple[str, str]]] = {}
    for k in keys:
        if "/" in k:
            grp, short = k.split("/", 1)
        else:
            grp, short = "misc", k
        by_group.setdefault(grp, []).append((k, short))

    color = use_color()
    dirty = "*" if latest.get("git_dirty") else ""
    ts_s = str(latest.get("timestamp", "")).replace("T", " ").replace("Z", " UTC")
    print(
        f"{style('Trend:', '1', color)} {len(entries)} runs ({tier}) | "
        f"latest={latest.get('git_sha')}{dirty}"
        + (f" | {ts_s}" if ts_s else "")
    )

    for group in sorted(by_group, key=_group_order_key):
        items = sorted(by_group[group], key=lambda pair: pair[1])
        name_w = max(28, max(len(short) for _, short in items) + 1)
        print()
        print(style(f"[{group}]", "1;36", color))
        hdr = (
            f"  {'Case':<{name_w}} {'Latest':>11}  {'Prev':>11}  {'vs Prev':>9}  "
            f"{'Best':>11}  {'vs Best':>9}  {'History':<12}"
        )
        print(style(hdr, "2", color))
        print(style("  " + "-" * (len(hdr) - 2), "2", color))

        for full_k, short in items:
            cur_obj = latest_cases[full_k]
            cur_med = float(cur_obj["median_ns"])
            is_gpu = bool(cur_obj.get("is_gpu", False))

            series: list[float] = []
            for ent in entries:
                ec = ent.get("cases")
                if isinstance(ec, dict) and full_k in ec and isinstance(ec[full_k], dict):
                    series.append(float(ec[full_k]["median_ns"]))

            prev_med = series[-2] if len(series) >= 2 else None
            best_med = min(series) if len(series) >= 2 else None

            prev_pct = (
                ((cur_med - prev_med) / prev_med * 100.0)
                if (prev_med is not None and prev_med > 0.0)
                else None
            )
            best_pct = (
                ((cur_med - best_med) / best_med * 100.0)
                if (best_med is not None and best_med > 0.0)
                else None
            )

            cur_raw = f"{fmt_ns(cur_med).strip():>11}"
            cur_s = style(cur_raw, gpu_ms_color(cur_med / 1e6), color) if is_gpu else cur_raw
            prev_s = (
                f"{fmt_ns(prev_med).strip():>11}"
                if prev_med is not None
                else style(f"{'—':>11}", "2", color)
            )
            best_s = (
                f"{fmt_ns(best_med).strip():>11}"
                if best_med is not None
                else style(f"{'—':>11}", "2", color)
            )

            prev_delta_s = _fmt_trend_delta(prev_pct, color, new_lbl="new")
            if best_pct is None:
                best_delta_s = style(f"{'—':>9}", "2", color)
            elif best_pct <= 0.05:
                best_delta_s = style(f"{'best':>9}", "32", color)
            else:
                best_delta_s = _fmt_trend_delta(best_pct, color)

            spark = _sparkline(series)
            spark_s = style(f"{spark:<12}", "36" if spark else "2", color)

            print(
                f"  {short:<{name_w}} {cur_s}  {prev_s}  {prev_delta_s}  "
                f"{best_s}  {best_delta_s}  {spark_s}"
            )

    print()
    print(
        style(
            "Legend: green <= -3% (faster), amber +2..5%, red >= +5% (slower)  |  "
            "History: oldest -> latest (up to 12 runs)",
            "2",
            color,
        )
    )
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
    ap.add_argument(
        "--no-perf-profile",
        action="store_true",
        help="Do not auto-launch under powerprofilesctl performance profile",
    )
    ap.add_argument(
        "-v", "--verbose", action="store_true", help="Show full per-stage GPU breakdown and p95/CI"
    )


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

    p_map = sub.add_parser("map", help="Run editor suite on a .locus map or F12 dump")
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
    p_cmp.add_argument("--md", "--markdown", dest="markdown", action="store_true",
                       help="Emit paste-ready GFM comparison table")

    p_tr = sub.add_parser("trend", help="Show commit-keyed performance trends")
    p_tr.add_argument("--filter", help="Case substring filter")
    p_tr.add_argument("--limit", type=int, default=20, help="Recent entries to inspect")
    p_tr.add_argument("--gpu", choices=("discrete", "integrated", "software"), help="History tier")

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
