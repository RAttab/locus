/* bench.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"

#include <getopt.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// state & perf fifo
// -----------------------------------------------------------------------------

static struct
{
    struct
    {
        bool recorded;
        struct strbuf renderer;
        struct strbuf vendor;
        struct strbuf version;
        struct strbuf drm_node;
        bool is_software;
    } gl;
} bench_state = {0};

static void bench_gl_reset(void)
{
    strbuf_free(&bench_state.gl.renderer);
    strbuf_free(&bench_state.gl.vendor);
    strbuf_free(&bench_state.gl.version);
    strbuf_free(&bench_state.gl.drm_node);
    bench_state.gl.recorded = false;
    bench_state.gl.is_software = false;
}

void bench_record_gl_info(void)
{
    struct engine_gl_info info = engine_gl_info();
    strbuf_set(&bench_state.gl.renderer, info.renderer);
    strbuf_set(&bench_state.gl.vendor, info.vendor);
    strbuf_set(&bench_state.gl.version, info.version);
    strbuf_set(&bench_state.gl.drm_node, info.drm_node);
    bench_state.gl.is_software = info.is_software;
    bench_state.gl.recorded = true;
}

static void bench_perf_close(void)
{
    engine_perf_ctl_close();
}

static void bench_perf_enable(void)
{
    if (!engine_perf_ctl_set(true))
        fail("failed enabling perf ctl fifo");
}

static void bench_perf_disable(void)
{
    if (!engine_perf_ctl_set(false))
        fail("failed disabling perf ctl fifo");
}


// -----------------------------------------------------------------------------
// sampling loop
// -----------------------------------------------------------------------------

static uint64_t bench_gpu_latest_seq(void)
{
    const struct engine_perf_frame *f = engine_perf_latest_ready();
    return f ? f->seq : 0ULL;
}

static void bench_gpu_record_frames(
        uint64_t prev_seq, double wall_ns, bench_sample_arr *out)
{
    const struct engine_perf_frame *frames[engine_perf_hist_cap] = {0};
    size_t n = engine_perf_history(frames, engine_perf_hist_cap, true);

    struct engine_vram_stats vram = engine_vram_snapshot(false);
    struct bench_sample s = {
        .value_ns = wall_ns,
        .vram = {
            .total_bytes = vram.total_bytes,
            .light_bytes = vram.bytes[engine_vram_lighting_rts],
        },
    };

    for (size_t i = 0; i < n; ++i) {
        const struct engine_perf_frame *f = frames[i];
        if (f->seq <= prev_seq) continue;

        s.cpu_ns += (double) f->total.cpu_ns;
        s.gpu_ns += (double) f->total.gpu_ns;
        s.counts.render.draws += f->counts.render.draws;
        s.counts.render.quads += f->counts.render.quads;
        s.counts.render.tris += f->counts.render.tris;
        s.counts.cache.mesh_hits += f->counts.cache.mesh_hits;
        s.counts.cache.mesh_misses += f->counts.cache.mesh_misses;
        s.counts.cache.brush_uploads += f->counts.cache.brush_uploads;
        s.counts.light.walls = locus_max(s.counts.light.walls, f->counts.light.walls);
        s.counts.light.wall_idx = locus_max(s.counts.light.wall_idx, f->counts.light.wall_idx);
        s.counts.light.statics = locus_max(s.counts.light.statics, f->counts.light.statics);
        s.counts.light.dyns = locus_max(s.counts.light.dyns, f->counts.light.dyns);
        s.counts.light.dirty |= f->counts.light.dirty;
        for (size_t st = 0; st < engine_perf_stage_len; ++st) {
            s.stage.cpu_ns[st] += f->stage.cpu_ns[st];
            s.stage.gpu_ns[st] += f->stage.gpu_ns[st];
        }
    }
    arr_push(out, s);
}

static void bench_loop_record(struct bench_loop *lp, sys_ts t1, bool disable_perf)
{
    if (lp->is_gpu) {
        engine_perf_flush();
        t1 = bench_now();
    }
    double dt = (double) (t1 - lp->t0);
    lp->timing = false;
    if (disable_perf) bench_perf_disable();

    constexpr size_t bench_min_time_sample_cap = 4096;
    if (lp->ctx->min_time_ns > 0 && lp->out->len >= bench_min_time_sample_cap)
        return;

    if (lp->is_gpu)
        bench_gpu_record_frames(lp->prev_seq, dt, lp->out);
    else
        arr_push(lp->out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
}

struct bench_loop bench_loop_begin(
        const struct bench_ctx *ctx, bench_sample_arr *out)
{
    assert(ctx && out);
    return (struct bench_loop) {
        .ctx = ctx,
        .out = out,
        .is_gpu = ctx->is_gpu,
    };
}

void bench_loop_pause_at(struct bench_loop *lp, sys_ts t1)
{
    assert(lp && lp->started && !lp->paused);
    lp->paused = true;

    if (lp->timing)
        bench_loop_record(lp, t1, true);
    else if (lp->is_gpu)
        engine_perf_flush();
}

void bench_loop_end(struct bench_loop *lp)
{
    if (!lp || !lp->ctx) return;
    lp->timing = false;
    bench_perf_disable();
}

bool bench_loop_advance(struct bench_loop *lp, sys_ts t1)
{
    assert(lp && lp->ctx && lp->out);

    if (lp->started) {
        if (lp->timing)
            bench_loop_record(lp, t1, false);
        else if (lp->is_gpu)
            engine_perf_flush();
        lp->step++;
    }
    else {
        if (lp->is_gpu) engine_perf_flush();
        lp->started = true;
        lp->step = 0;
    }

    uint64_t total = (uint64_t) lp->ctx->warmup + (uint64_t) lp->ctx->iters;
    if ((uint64_t) lp->step >= total) {
        if (lp->ctx->min_time_ns == 0 || !lp->timed_t0) {
            bench_loop_end(lp);
            return false;
        }
        sys_ts now = bench_now();
        if (now >= lp->timed_t0 && (now - lp->timed_t0) >= lp->ctx->min_time_ns) {
            bench_loop_end(lp);
            return false;
        }
    }

    lp->paused = false;
    if (lp->step < lp->ctx->warmup) {
        lp->timing = false;
        return true;
    }

    if (!lp->timed_t0) lp->timed_t0 = bench_now();
    if (lp->is_gpu)
        lp->prev_seq = bench_gpu_latest_seq();
    bench_perf_enable();
    lp->timing = true;
    return true;
}


// -----------------------------------------------------------------------------
// cli parsing
// -----------------------------------------------------------------------------

enum bench_cli_opt : int
{
    bench_opt_list = 256,
    bench_opt_filter,
    bench_opt_iters,
    bench_opt_warmup,
    bench_opt_min_time,
    bench_opt_quick,
    bench_opt_seed,
    bench_opt_gpu,
    bench_opt_drm_node,
    bench_opt_map,
    bench_opt_assets_dir,
    bench_opt_perf_ctl,
    bench_opt_json,
};

struct bench_cli_args
{
    struct bench_ctx ctx;
    struct str filter;
    bool list;
    bool has_iters;
    bool has_warmup;
};

[[noreturn]] static void bench_usage(int code, const char *msg)
{
    FILE *out = code ? stderr : stdout;
    if (msg) fprintf(out, "%s\n\n", msg);

    static const char text[] =
        "locus-bench [options]\n"
        "\n"
        "Options:\n"
        "  -h, --help                 Print this message and exit\n"
        "      --list                 List available benchmark cases\n"
        "      --filter <substr>      Case-insensitive filter on <group>/<name> or <name>\n"
        "      --iters <N>            Timed iterations per case\n"
        "      --warmup <N>           Warmup iterations per case\n"
        "      --min-time <secs>      Minimum timed wall duration per case (for profiling)\n"
        "      --quick                Use shorter quick iteration counts\n"
        "      --seed <u64>           Deterministic PRNG seed\n"
        "      --gpu <pref>           auto|discrete|integrated|software\n"
        "      --drm-node <path>      Explicit EGL DRM render node\n"
        "      --map <path>           Load .locus map or F12 debug dump\n"
        "      --assets-dir <dir>     Isolated asset packs directory\n"
        "      --perf-ctl <ctl>:<ack> perf --control FIFO pair\n"
        "      --json                 Emit JSON results to stdout (default)\n";
    fputs(text, out);
    exit(code);
}

static bool bench_parse_gpu(const char *arg, enum engine_gpu_pref *out)
{
    struct str s = make_str_cstr(arg);
    if (str_eq_ci(s, str_lit("auto")))            { *out = engine_gpu_auto; return true; }
    if (str_eq_ci(s, str_lit("discrete")))        { *out = engine_gpu_discrete; return true; }
    if (str_eq_ci(s, str_lit("integrated")))      { *out = engine_gpu_integrated; return true; }
    if (str_eq_ci(s, str_lit("software")))        { *out = engine_gpu_software; return true; }
    return false;
}

static struct bench_cli_args bench_parse_args(int argc, char *const argv[])
{
    struct bench_cli_args args = {
        .ctx = {
            .seed = 0x4C4F4355535F31ULL,
            .warmup = 3,
            .iters = 25,
            .gpu = engine_gpu_discrete,
        },
    };

    struct option longopts[] = {
        { .val = 'h',                .name = "help",       .has_arg = no_argument },
        { .val = bench_opt_list,     .name = "list",       .has_arg = no_argument },
        { .val = bench_opt_filter,   .name = "filter",     .has_arg = required_argument },
        { .val = bench_opt_iters,    .name = "iters",      .has_arg = required_argument },
        { .val = bench_opt_warmup,   .name = "warmup",     .has_arg = required_argument },
        { .val = bench_opt_min_time, .name = "min-time",   .has_arg = required_argument },
        { .val = bench_opt_quick,    .name = "quick",      .has_arg = no_argument },
        { .val = bench_opt_seed,     .name = "seed",       .has_arg = required_argument },
        { .val = bench_opt_gpu,      .name = "gpu",        .has_arg = required_argument },
        { .val = bench_opt_drm_node, .name = "drm-node",   .has_arg = required_argument },
        { .val = bench_opt_map,      .name = "map",        .has_arg = required_argument },
        { .val = bench_opt_assets_dir,.name = "assets-dir",.has_arg = required_argument },
        { .val = bench_opt_perf_ctl, .name = "perf-ctl",   .has_arg = required_argument },
        { .val = bench_opt_json,     .name = "json",       .has_arg = no_argument },
        {0},
    };

    bool done = false;
    while (!done) {
        switch (getopt_long(argc, argv, "+h", longopts, nullptr))
        {
        case -1:                 { done = true; break; }
        case 'h':                { bench_usage(0, nullptr); }
        case bench_opt_list:     { args.list = true; break; }
        case bench_opt_filter:   { args.filter = make_str_cstr(optarg); break; }
        case bench_opt_quick:    { args.ctx.quick = true; break; }
        case bench_opt_json:     { break; }
        case bench_opt_drm_node: { args.ctx.drm_node = make_str_cstr(optarg); break; }
        case bench_opt_map:      { args.ctx.map_path = make_str_cstr(optarg); break; }
        case bench_opt_assets_dir: { args.ctx.assets_dir = make_str_cstr(optarg); break; }
        case bench_opt_iters: {
            uint64_t v = 0;
            if (!str_parse_u64(make_str_cstr(optarg), &v) || v == 0 || v > 100000)
                bench_usage(2, "invalid --iters");
            args.ctx.iters = (uint32_t) v;
            args.has_iters = true;
            break;
        }
        case bench_opt_warmup: {
            uint64_t v = 0;
            if (!str_parse_u64(make_str_cstr(optarg), &v) || v > 100000)
                bench_usage(2, "invalid --warmup");
            args.ctx.warmup = (uint32_t) v;
            args.has_warmup = true;
            break;
        }
        case bench_opt_min_time: {
            double secs = 0.0;
            if (!str_parse_f64(make_str_cstr(optarg), &secs) || secs < 0.0 || secs > 3600.0)
                bench_usage(2, "invalid --min-time (expected seconds in [0, 3600])");
            args.ctx.min_time_ns = (uint64_t) (secs * 1e9);
            break;
        }
        case bench_opt_seed: {
            uint64_t v = 0;
            if (!str_parse_u64(make_str_cstr(optarg), &v))
                bench_usage(2, "invalid --seed");
            args.ctx.seed = v;
            break;
        }
        case bench_opt_gpu: {
            if (!bench_parse_gpu(optarg, &args.ctx.gpu))
                bench_usage(2, "invalid --gpu (expected auto|discrete|integrated|software)");
            break;
        }
        case bench_opt_perf_ctl: {
            struct str raw = make_str_cstr(optarg);
            struct str_split cut = str_rcut_char(raw, ':');
            if (!cut.ok || str_empty(cut.head) || str_empty(cut.tail))
                bench_usage(2, "invalid --perf-ctl (expected <ctl_fifo>:<ack_fifo>)");
            args.ctx.perf.ctl = cut.head;
            args.ctx.perf.ack = cut.tail;
            break;
        }
        case '?':
        default: { bench_usage(2, nullptr); }
        }
    }

    if (optind < argc) bench_usage(2, "unexpected positional arguments");
    if (args.ctx.quick) {
        if (!args.has_warmup) args.ctx.warmup = 1;
        if (!args.has_iters) args.ctx.iters = 5;
    }
    return args;
}

static bool bench_case_matches(
        const struct bench_case *c, struct str filter, bool has_map)
{
    if (has_map != c->needs_map) return false;

    if (str_empty(filter)) return true;

    struct str name = make_str_cstr(c->name);
    if (str_contains_ci(name, filter)) return true;

    locus_cleanup(strbuf_free) struct strbuf full = {0};
    strbuf_setf(&full, "%s/%s", c->group, c->name);
    return str_contains_ci(strbuf_str(&full), filter);
}


// -----------------------------------------------------------------------------
// json emission
// -----------------------------------------------------------------------------

struct bench_case_result
{
    const struct bench_case *spec;
    bench_sample_arr samples;
};
typedef arr(struct bench_case_result) bench_case_result_arr;

static void bench_emit_sample(struct json_writer *jw, const struct bench_sample *s)
{
    json_w_obj_open(jw);
    json_w_field_f64(jw, "value_ns", s->value_ns);
    json_w_field_f64(jw, "cpu_ns", s->cpu_ns);
    json_w_field_f64(jw, "gpu_ns", s->gpu_ns);
    json_w_field_u64(jw, "vram_bytes", s->vram.total_bytes);
    json_w_field_u64(jw, "lighting_vram_bytes", s->vram.light_bytes);
    json_w_field_u64(jw, "draws", s->counts.render.draws);
    json_w_field_u64(jw, "quads", s->counts.render.quads);
    json_w_field_u64(jw, "tris", s->counts.render.tris);
    json_w_field_u64(jw, "walls", s->counts.light.walls);
    json_w_field_u64(jw, "wall_idx", s->counts.light.wall_idx);
    json_w_field_u64(jw, "statics", s->counts.light.statics);
    json_w_field_u64(jw, "dyns", s->counts.light.dyns);
    json_w_field_u64(jw, "dirty", s->counts.light.dirty);
    json_w_field_u64(jw, "mesh_hits", s->counts.cache.mesh_hits);
    json_w_field_u64(jw, "mesh_misses", s->counts.cache.mesh_misses);
    json_w_field_u64(jw, "brush_uploads", s->counts.cache.brush_uploads);

    json_w_field_arr_open(jw, "stage_cpu_ns");
    for (size_t i = 0; i < engine_perf_stage_len; ++i)
        json_w_u64(jw, s->stage.cpu_ns[i]);
    json_w_arr_close(jw);

    json_w_field_arr_open(jw, "stage_gpu_ns");
    for (size_t i = 0; i < engine_perf_stage_len; ++i)
        json_w_u64(jw, s->stage.gpu_ns[i]);
    json_w_arr_close(jw);
    json_w_obj_close(jw);
}

static void bench_emit_json(
        const char *suite,
        const struct bench_ctx *ctx,
        const bench_case_result_arr *results)
{
    uint64_t cpu_count = (uint64_t) worker_cpu_count();

    locus_cleanup(strbuf_free) struct strbuf out = {0};
    struct json_writer jw = {0};
    json_writer_init(&jw, &out, false);

    json_w_obj_open(&jw);
    json_w_field_u64(&jw, "schema", 1);
    json_w_field_cstr(&jw, "suite", suite);
    json_w_field_u64(&jw, "seed", ctx->seed);
    json_w_field_u64(&jw, "cpu_count", cpu_count);

    json_w_field_arr_open(&jw, "stage_names");
    for (enum engine_perf_stage st = 0; st < engine_perf_stage_len; ++st)
        json_w_str(&jw, engine_perf_stage_name(st));
    json_w_arr_close(&jw);

    json_w_field_obj_open(&jw, "gl");
    json_w_field_str(&jw, "renderer", strbuf_str(&bench_state.gl.renderer));
    json_w_field_str(&jw, "vendor", strbuf_str(&bench_state.gl.vendor));
    json_w_field_str(&jw, "version", strbuf_str(&bench_state.gl.version));
    json_w_field_str(&jw, "drm_node", strbuf_str(&bench_state.gl.drm_node));
    json_w_field_bool(&jw, "is_software", bench_state.gl.is_software);
    json_w_obj_close(&jw);

    json_w_field_arr_open(&jw, "cases");
    for (size_t i = 0; i < results->len; ++i) {
        const struct bench_case_result *r = &results->v[i];
        json_w_obj_open(&jw);
        json_w_field_cstr(&jw, "name", r->spec->name);
        json_w_field_cstr(&jw, "group", r->spec->group);
        json_w_field_cstr(&jw, "unit", r->spec->unit);
        json_w_field_bool(&jw, "is_gpu", r->spec->is_gpu);

        json_w_field_arr_open(&jw, "samples");
        for (size_t j = 0; j < r->samples.len; ++j)
            bench_emit_sample(&jw, &r->samples.v[j]);
        json_w_arr_close(&jw);
        json_w_obj_close(&jw);
    }
    json_w_arr_close(&jw);
    json_w_obj_close(&jw);

    strbuf_push(&out, '\n');
    fwrite(out.str, 1, out.len, stdout);
    fflush(stdout);
}


// -----------------------------------------------------------------------------
// entry
// -----------------------------------------------------------------------------

int bench_main(
        const char *suite,
        const struct bench_case *cases, size_t count,
        int argc, char *const argv[])
{
    assert(suite && cases);
    struct bench_cli_args args = bench_parse_args(argc, argv);
    bool has_map = !str_empty(args.ctx.map_path);

    if (args.list) {
        for (size_t i = 0; i < count; ++i) {
            const struct bench_case *c = &cases[i];
            if (!bench_case_matches(c, args.filter, has_map)) continue;
            printf("%s/%s\t%s\t%s\n",
                    c->group, c->name, c->is_gpu ? "gpu" : "cpu", c->unit);
        }
        return 0;
    }

    if (!engine_perf_ctl_open(args.ctx.perf.ctl, args.ctx.perf.ack)) return 1;

    bench_gl_reset();
    bench_case_result_arr results = {0};
    bool ok = true;

    for (size_t i = 0; i < count; ++i) {
        const struct bench_case *c = &cases[i];
        if (!bench_case_matches(c, args.filter, has_map)) continue;

        struct bench_ctx case_ctx = args.ctx;
        case_ctx.is_gpu = c->is_gpu;
        case_ctx.case_arg = c->arg;
        struct bench_case_result res = { .spec = c };
        if (!c->run(&case_ctx, &res.samples)) {
            arr_free(&res.samples);
            ok = false;
            break;
        }
        arr_push(&results, res);
    }

    bench_perf_close();
    if (ok) bench_emit_json(suite, &args.ctx, &results);

    for (size_t i = 0; i < results.len; ++i)
        arr_free(&results.v[i].samples);
    arr_free(&results);
    bench_gl_reset();
    return ok ? 0 : 1;
}
