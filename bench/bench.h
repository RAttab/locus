/* bench.h
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

#include "common.h"
#include "utils.h"
#include "engine.h"


// -----------------------------------------------------------------------------
// context & samples
// -----------------------------------------------------------------------------

struct bench_ctx
{
    uint64_t seed;
    uint32_t warmup;
    uint32_t iters;
    uint64_t min_time_ns;
    bool quick;
    bool is_gpu;
    enum engine_gpu_pref gpu;
    struct str drm_node;
    struct str map_path;
    struct str assets_dir;
    struct { struct str ctl, ack; } perf;
    uint64_t case_arg;
};

struct bench_sample
{
    double value_ns;
    double cpu_ns;
    double gpu_ns;
    struct
    {
        uint64_t total_bytes;
        uint64_t light_bytes;
    } vram;
    struct engine_perf_counters counts;
    struct
    {
        uint64_t cpu_ns[engine_perf_stage_len];
        uint64_t gpu_ns[engine_perf_stage_len];
    } stage;
};
typedef arr(struct bench_sample) bench_sample_arr;

typedef bool (*bench_fn)(const struct bench_ctx *, bench_sample_arr *out);

struct bench_case
{
    const char *name;
    const char *group;
    const char *unit;
    bool is_gpu;
    bool needs_map;
    bench_fn run;
    uint64_t arg;
};


// -----------------------------------------------------------------------------
// compiler sinks & perf fifo control
// -----------------------------------------------------------------------------

static inline void bench_sink_u64(uint64_t v)
{
    asm volatile("" : "+g"(v) : : "memory");
}

static inline void bench_sink_f64(double v)
{
    uint64_t bits = 0;
    memcpy(&bits, &v, sizeof(bits));
    asm volatile("" : "+g"(bits) : : "memory");
}

static inline void bench_sink_ptr(const void *v)
{
    asm volatile("" : "+g"(v) : : "memory");
}

static inline sys_ts bench_now(void)
{
    asm volatile("" : : : "memory");
    sys_ts t = sys_now();
    asm volatile("" : : : "memory");
    return t;
}

void bench_record_gl_info(void);


// -----------------------------------------------------------------------------
// sampling loop
// -----------------------------------------------------------------------------

struct bench_loop
{
    const struct bench_ctx *ctx;
    bench_sample_arr *out;
    uint32_t step;
    bool is_gpu;
    bool started;
    bool timing;
    bool paused;
    sys_ts t0;
    sys_ts timed_t0;
    uint64_t prev_seq;
};

struct bench_loop bench_loop_begin(
        const struct bench_ctx *ctx, bench_sample_arr *out);
bool bench_loop_advance(struct bench_loop *lp, sys_ts t1);
void bench_loop_pause_at(struct bench_loop *lp, sys_ts t1);
void bench_loop_end(struct bench_loop *lp);

static inline bool bench_loop_next(struct bench_loop *lp)
{
    sys_ts t1 = (lp->timing && !lp->is_gpu) ? bench_now() : 0;
    if (!bench_loop_advance(lp, t1)) return false;
    if (lp->timing) lp->t0 = bench_now();
    return true;
}

static inline void bench_loop_pause(struct bench_loop *lp)
{
    sys_ts t1 = (lp->timing && !lp->is_gpu) ? bench_now() : 0;
    bench_loop_pause_at(lp, t1);
}


// -----------------------------------------------------------------------------
// runner
// -----------------------------------------------------------------------------

int bench_main(
        const char *suite,
        const struct bench_case *cases, size_t count,
        int argc, char *const argv[]);
