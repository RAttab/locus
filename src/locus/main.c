/* main.c
   Rémi Attab (remi.attab@gmail.com), 04 Nov 2020
   FreeBSD-style copyright and disclaimer apply
*/

#include "locus.h"
#include "engine.h"
#include "chrome.h"

#include <getopt.h>


// -----------------------------------------------------------------------------
// args
// -----------------------------------------------------------------------------

enum cli_opt : int
{
    cli_opt_no_msaa = 256,
    cli_opt_dpi,
    cli_opt_software,
    cli_opt_assets_dir,
    cli_opt_shot_dir,
    cli_opt_perf_ctl,
    cli_opt_perf_out,
};

struct args
{
    bool headless;
    bool no_msaa;
    bool software;
    bool verbose;
    struct dim size;
    float scale;
    uint32_t dpi;
    const char *script;
    const char *eval;
    const char *assets_dir;
    const char *map_file;
    struct { const char *path, *dir; } shot;
    struct { struct str ctl, ack; const char *out; } perf;
};


// -----------------------------------------------------------------------------
// usage
// -----------------------------------------------------------------------------

[[noreturn]] static void usage(int code, const char *msg)
{
    FILE *out = code ? stderr : stdout;
    if (msg) fprintf(out, "%s\n\n", msg);

    static const char str[] =
        "locus [options] [map_file]\n"
        "\n"
        "Options:\n"
        "  -h, --help          Print this message and exit\n"
        "  -v, --verbose       Enable informational and OpenGL debug logs\n"
        "  -H, --headless      Run in windowless EGL mode\n"
        "  -S, --size <WxH>    Logical DIP viewport size (default: 1280x800)\n"
        "  -x, --scale <S>     DPI content scale in (0, 16] (default: 1.0)\n"
        "      --no-msaa       Disable 4x MSAA on the headless root framebuffer\n"
        "  -s, --script <path> Run S-expression automation script ('-' for stdin)\n"
        "  -e, --eval <expr>   Run inline S-expression script\n"
        "  -o, --shot <path>   Step and save screenshot to <path>\n"
        "      --shot-dir <d>  Resolve relative (shot ...) paths under <d>\n"
        "      --assets-dir <d> Use isolated assets directory <d> (skips ~/.locus assets)\n"
        "      --dpi <N>       Default print DPI in [0, 65535] (default: 0)\n"
        "      --software      Force software rendering (LIBGL_ALWAYS_SOFTWARE=1)\n"
        "      --perf-ctl <c>:<a...> Connect Linux perf --control=fifo:<c>,<a>\n"
        "      --perf-out <p>  Default output path for live perf telemetry JSON\n";
    fputs(str, out);
    exit(code);
}


// -----------------------------------------------------------------------------
// parsing
// -----------------------------------------------------------------------------

static bool parse_size(const char *arg, struct dim *out)
{
    if (!arg || !arg[0]) return false;

    struct str s = make_str_cstr_n(arg, 64);
    if (s.len == 64 && arg[64] != '\0') return false;

    struct str_split cut = str_cut_char(s, 'x');
    if (!cut.ok) cut = str_cut_char(s, 'X');
    if (!cut.ok) return false;

    uint64_t w = 0, h = 0;
    if (!str_parse_u64(cut.head, &w) || !str_parse_u64(cut.tail, &h)) return false;
    if (!w || w > image_dim_max || !h || h > image_dim_max) return false;

    *out = make_dim((unit) w, (unit) h);
    return true;
}

static bool parse_scale(const char *arg, float *out)
{
    if (!arg || !arg[0]) return false;

    struct str s = make_str_cstr_n(arg, 64);
    if (s.len == 64 && arg[64] != '\0') return false;

    double val = 0.0;
    if (!str_parse_f64(s, &val) || val <= 0.0 || val > 16.0) return false;

    *out = (float) val;
    return true;
}

static bool parse_dpi(const char *arg, uint32_t *out)
{
    if (!arg || !arg[0]) return false;

    struct str s = make_str_cstr_n(arg, 16);
    if (s.len == 16 && arg[16] != '\0') return false;

    uint64_t val = 0;
    if (!str_parse_u64(s, &val) || val > UINT16_MAX) return false;

    *out = (uint32_t) val;
    return true;
}

static struct args parse_args(int argc, char *const argv[])
{
    struct args args = {
        .size = make_dim(1280, 800),
        .scale = 1.0f,
    };

    const char *optstring = "+hvHS:x:s:e:o:";
    struct option longopts[] = {
        { .val = 'h',              .name = "help",     .has_arg = no_argument },
        { .val = 'v',              .name = "verbose",  .has_arg = no_argument },
        { .val = 'H',              .name = "headless", .has_arg = no_argument },
        { .val = 'S',              .name = "size",     .has_arg = required_argument },
        { .val = 'x',              .name = "scale",    .has_arg = required_argument },
        { .val = cli_opt_no_msaa,  .name = "no-msaa",  .has_arg = no_argument },
        { .val = 's',              .name = "script",   .has_arg = required_argument },
        { .val = 'e',              .name = "eval",     .has_arg = required_argument },
        { .val = 'o',                .name = "shot",       .has_arg = required_argument },
        { .val = cli_opt_shot_dir,   .name = "shot-dir",   .has_arg = required_argument },
        { .val = cli_opt_assets_dir, .name = "assets-dir", .has_arg = required_argument },
        { .val = cli_opt_dpi,        .name = "dpi",        .has_arg = required_argument },
        { .val = cli_opt_software,   .name = "software",   .has_arg = no_argument },
        { .val = cli_opt_perf_ctl,   .name = "perf-ctl",   .has_arg = required_argument },
        { .val = cli_opt_perf_out,   .name = "perf-out",   .has_arg = required_argument },
        {0},
    };

    bool done = false;
    while (!done) {
        switch (getopt_long(argc, argv, optstring, longopts, nullptr))
        {
        case -1: { done = true; break; }
        case 'h': { usage(0, nullptr); }
        case 'v': { args.verbose = true; break; }
        case 'H': { args.headless = true; break; }
        case 'S': {
            if (!parse_size(optarg, &args.size))
                usage(1, "invalid --size (expected <W>x<H> in 1..32768)");
            args.headless = true;
            break;
        }
        case 'x': {
            if (!parse_scale(optarg, &args.scale))
                usage(1, "invalid --scale (expected finite float in (0, 16])");
            args.headless = true;
            break;
        }
        case cli_opt_no_msaa: { args.no_msaa = true; args.headless = true; break; }
        case 's': {
            if (!optarg || !optarg[0]) usage(1, "empty --script path");
            args.script = optarg;
            args.headless = true;
            break;
        }
        case 'e': {
            args.eval = optarg;
            args.headless = true;
            break;
        }
        case 'o': {
            if (!optarg || !optarg[0]) usage(1, "empty --shot path");
            args.shot.path = optarg;
            args.headless = true;
            break;
        }
        case cli_opt_shot_dir: {
            if (!optarg || !optarg[0]) usage(1, "empty --shot-dir path");
            args.shot.dir = optarg;
            args.headless = true;
            break;
        }
        case cli_opt_assets_dir: {
            if (!optarg || !optarg[0]) usage(1, "empty --assets-dir path");
            args.assets_dir = optarg;
            break;
        }
        case cli_opt_dpi: {
            if (!parse_dpi(optarg, &args.dpi))
                usage(1, "invalid --dpi (expected integer in 0..65535)");
            args.headless = true;
            break;
        }
        case cli_opt_software: { args.software = true; args.headless = true; break; }
        case cli_opt_perf_ctl: {
            if (!optarg || !optarg[0]) usage(1, "empty --perf-ctl");
            struct str_split cut = str_cut_char(make_str_cstr(optarg), ':');
            if (!cut.ok || str_empty(cut.head) || str_empty(cut.tail))
                usage(1, "invalid --perf-ctl (expected <ctl_fifo>:<ack_fifo>)");
            args.perf.ctl = cut.head;
            args.perf.ack = cut.tail;
            break;
        }
        case cli_opt_perf_out: {
            if (!optarg || !optarg[0]) usage(1, "empty --perf-out path");
            args.perf.out = optarg;
            break;
        }
        case '?':
        default: { usage(1, nullptr); }
        }
    }

    if (optind + 1 < argc) usage(1, "unexpected arguments");
    if (optind < argc) {
        if (!argv[optind] || !argv[optind][0]) usage(1, "empty map file path");
        args.map_file = argv[optind];
    }
    return args;
}


// -----------------------------------------------------------------------------
// run
// -----------------------------------------------------------------------------

static int run_headless(const struct args *args)
{
    if (args->software) setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);

    struct str assets_dir = args->assets_dir ? make_str_cstr(args->assets_dir) : str_nil();
    if (assets_dir.len && !path_is_dir(assets_dir)) {
        errf("--assets-dir '%s' is not a directory", args->assets_dir);
        return 1;
    }

    if (!engine_init_headless((struct engine_headless_opts) {
            .size = args->size,
            .scale = { args->scale, args->scale },
            .no_msaa = args->no_msaa,
            .gpu = args->software ? engine_gpu_software : engine_gpu_auto,
        }))
        return 1;

    locus_chrome_init((struct chrome_opts) {
        .user_cfg = false,
        .assets_dir = assets_dir,
    });

    bool ok = true;
    if (args->map_file) {
        struct str mpath = make_str_cstr(args->map_file);
        enum io_format fmt = io_detect_ext(mpath);
        if (fmt != io_format_locus && fmt != io_format_dd_map) {
            errf("unsupported map format '%s'", args->map_file);
            ok = false;
        }
        else {
            locus_cleanup(io_report_free) struct io_report rep = {0};
            bool loaded = (fmt == io_format_dd_map)
                ? session_import_dd(mpath, &rep)
                : session_load_locus(mpath, &rep);
            if (!loaded) {
                errf("unable to load map '%s': %s", args->map_file,
                        rep.err.len ? strbuf_cstr(&rep.err) : "read error");
                ok = false;
            }
        }
    }

    struct chrome_script_opts script_opts = {
        .default_dpi = args->dpi,
        .shot_dir = args->shot.dir ? make_str_cstr(args->shot.dir) : str_nil(),
    };

    constexpr size_t eval_max = 1024 * 1024;
    if (ok && args->script) ok = chrome_script_run_file_opts(args->script, script_opts);
    if (ok && args->eval) {
        size_t eval_len = strnlen(args->eval, eval_max + 1);
        if (eval_len > eval_max) {
            errf("--eval script exceeds max length (%zu)", eval_max);
            ok = false;
        }
        else ok = chrome_script_run_mem_opts("<eval>", args->eval, eval_len, script_opts);
    }

    if (ok && args->shot.path) {
        engine_step();
        chrome_drain_assets();
        locus_cleanup(image_free) struct image img = engine_capture();
        ok = !image_is_nil(img) && image_save_opts(
                &img, make_str_cstr(args->shot.path), (struct image_opts) { .dpi = args->dpi });
    }

    locus_chrome_close();
    engine_close();
    return ok ? 0 : 1;
}

static int run_windowed(const struct args *args)
{
    struct str assets_dir = args->assets_dir ? make_str_cstr(args->assets_dir) : str_nil();
    if (assets_dir.len && !path_is_dir(assets_dir)) {
        errf("--assets-dir '%s' is not a directory", args->assets_dir);
        return 1;
    }

    engine_populate();
    engine_init();
    locus_chrome_init((struct chrome_opts) {
        .user_cfg = true,
        .assets_dir = assets_dir,
    });
    chrome_workspace_startup(args->map_file ? make_str_cstr(args->map_file) : str_nil());
    engine_loop();
    chrome_workspace_shutdown();
    locus_chrome_close();
    engine_close();
    return 0;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char *const argv[])
{
    struct args args = parse_args(argc, argv);
    locus_set_verbose(args.verbose);

    if (args.perf.out)
        engine_perf_rec_set_out(make_str_cstr(args.perf.out));
    if (!str_empty(args.perf.ctl) &&
        !engine_perf_ctl_open(args.perf.ctl, args.perf.ack))
    {
        engine_perf_rec_set_out(str_nil());
        return 1;
    }

    int rc = args.headless ? run_headless(&args) : run_windowed(&args);
    engine_perf_ctl_close();
    engine_perf_rec_set_out(str_nil());
    return rc;
}
