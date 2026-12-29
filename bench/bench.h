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
    bool quick;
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
    uint64_t vram_bytes;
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

void bench_perf_enable(const struct bench_ctx *);
void bench_perf_disable(const struct bench_ctx *);
void bench_record_gl_info(void);


// -----------------------------------------------------------------------------
// runner
// -----------------------------------------------------------------------------

int bench_main(
        const char *suite,
        const struct bench_case *cases, size_t count,
        int argc, char *const argv[]);
