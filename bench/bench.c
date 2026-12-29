/* bench.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"

#include <fcntl.h>
#include <getopt.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// state & perf fifo
// -----------------------------------------------------------------------------

static struct
{
    int ctl_fd;
    int ack_fd;
    bool open;
    bool enabled;
    struct
    {
        bool recorded;
        struct strbuf renderer;
        struct strbuf vendor;
        struct strbuf version;
        struct strbuf drm_node;
        bool is_software;
    } gl;
} bench_state = { .ctl_fd = -1, .ack_fd = -1 };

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
    strbuf_set_cstr(&bench_state.gl.renderer, info.renderer ? info.renderer : "");
    strbuf_set_cstr(&bench_state.gl.vendor, info.vendor ? info.vendor : "");
    strbuf_set_cstr(&bench_state.gl.version, info.version ? info.version : "");
    strbuf_set_cstr(&bench_state.gl.drm_node, info.drm_node ? info.drm_node : "");
    bench_state.gl.is_software = info.is_software;
    bench_state.gl.recorded = true;
}

static bool bench_write_all(int fd, const char *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        off += (size_t) n;
    }
    return true;
}

static bool bench_read_ack(int fd)
{
    char buf[64] = {0};
    size_t len = 0;
    while (len + 1U < sizeof(buf)) {
        char ch = 0;
        ssize_t n = read(fd, &ch, 1);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) break;
        // Linux perf's evlist__ctlfd_ack writes sizeof("ack\n") including NUL.
        if (ch == '\0') continue;
        buf[len++] = ch;
        if (ch == '\n') break;
    }
    return len >= 3 && strncmp(buf, "ack", 3) == 0;
}

static bool bench_perf_open(const struct bench_ctx *ctx)
{
    if (str_empty(ctx->perf_ctl) || str_empty(ctx->perf_ack)) return true;

    locus_cleanup(strbuf_free) struct strbuf ctl_p = {0};
    locus_cleanup(strbuf_free) struct strbuf ack_p = {0};
    strbuf_set(&ctl_p, ctx->perf_ctl);
    strbuf_set(&ack_p, ctx->perf_ack);

    int ctl_fd = open(strbuf_cstr(&ctl_p), O_WRONLY);
    if (ctl_fd < 0) {
        errf_errno("unable to open perf ctl fifo '%s'", strbuf_cstr(&ctl_p));
        return false;
    }
    int ack_fd = open(strbuf_cstr(&ack_p), O_RDONLY);
    if (ack_fd < 0) {
        errf_errno("unable to open perf ack fifo '%s'", strbuf_cstr(&ack_p));
        close(ctl_fd);
        return false;
    }

    bench_state.ctl_fd = ctl_fd;
    bench_state.ack_fd = ack_fd;
    bench_state.open = true;
    return true;
}

static void bench_perf_close(void)
{
    if (bench_state.enabled) {
        (void) bench_write_all(bench_state.ctl_fd, "disable\n", 8);
        (void) bench_read_ack(bench_state.ack_fd);
        bench_state.enabled = false;
    }
    if (bench_state.ctl_fd >= 0) {
        close(bench_state.ctl_fd);
        bench_state.ctl_fd = -1;
    }
    if (bench_state.ack_fd >= 0) {
        close(bench_state.ack_fd);
        bench_state.ack_fd = -1;
    }
    bench_state.open = false;
}

void bench_perf_enable(const struct bench_ctx *ctx)
{
    if (!ctx || !bench_state.open || bench_state.enabled) return;
    if (!bench_write_all(bench_state.ctl_fd, "enable\n", 7))
        fail_errno("failed writing enable to perf ctl fifo");
    if (!bench_read_ack(bench_state.ack_fd))
        fail("failed reading ack from perf ack fifo");
    bench_state.enabled = true;
}

void bench_perf_disable(const struct bench_ctx *ctx)
{
    if (!ctx || !bench_state.open || !bench_state.enabled) return;
    if (!bench_write_all(bench_state.ctl_fd, "disable\n", 8))
        fail_errno("failed writing disable to perf ctl fifo");
    if (!bench_read_ack(bench_state.ack_fd))
        fail("failed reading ack from perf ack fifo");
    bench_state.enabled = false;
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
    bool json;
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
        .json = true,
    };

    struct option longopts[] = {
        { .val = 'h',                .name = "help",       .has_arg = no_argument },
        { .val = bench_opt_list,     .name = "list",       .has_arg = no_argument },
        { .val = bench_opt_filter,   .name = "filter",     .has_arg = required_argument },
        { .val = bench_opt_iters,    .name = "iters",      .has_arg = required_argument },
        { .val = bench_opt_warmup,   .name = "warmup",     .has_arg = required_argument },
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
        case bench_opt_json:     { args.json = true; break; }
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
            args.ctx.perf_ctl = cut.head;
            args.ctx.perf_ack = cut.tail;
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
    bool is_map_group = str_eq(make_str_cstr(c->group), str_lit("map"));
    if (has_map && !is_map_group) return false;
    if (!has_map && is_map_group) return false;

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
    json_w_field_u64(jw, "vram_bytes", s->vram_bytes);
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
        json_w_u64(jw, s->stage_cpu_ns[i]);
    json_w_arr_close(jw);

    json_w_field_arr_open(jw, "stage_gpu_ns");
    for (size_t i = 0; i < engine_perf_stage_len; ++i)
        json_w_u64(jw, s->stage_gpu_ns[i]);
    json_w_arr_close(jw);
    json_w_obj_close(jw);
}

static void bench_emit_json(
        const char *suite,
        const struct bench_ctx *ctx,
        const bench_case_result_arr *results)
{
    long nproc = sysconf(_SC_NPROCESSORS_ONLN);
    uint64_t cpu_count = nproc > 0 ? (uint64_t) nproc : 1ULL;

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
        json_w_str(&jw, make_str_cstr(engine_perf_stage_name(st)));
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

    if (!bench_perf_open(&args.ctx)) return 1;

    bench_gl_reset();
    bench_case_result_arr results = {0};
    bool ok = true;

    for (size_t i = 0; i < count; ++i) {
        const struct bench_case *c = &cases[i];
        if (!bench_case_matches(c, args.filter, has_map)) continue;

        struct bench_case_result res = { .spec = c };
        if (!c->run(&args.ctx, &res.samples)) {
            arr_free(&res.samples);
            ok = false;
            break;
        }
        arr_push(&results, res);
    }

    bench_perf_close();
    if (ok && args.json)
        bench_emit_json(suite, &args.ctx, &results);

    for (size_t i = 0; i < results.len; ++i)
        arr_free(&results.v[i].samples);
    arr_free(&results);
    bench_gl_reset();
    return ok ? 0 : 1;
}
