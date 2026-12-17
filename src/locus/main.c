/* main.c
   Rémi Attab (remi.attab@gmail.com), 04 Nov 2020
   FreeBSD-style copyright and disclaimer apply
*/

#include "map.h"
#include "engine.h"
#include "ux.h"

#include <getopt.h>


// -----------------------------------------------------------------------------
// args
// -----------------------------------------------------------------------------

enum cli_opt : int
{
    cli_opt_no_msaa = 256,
    cli_opt_dpi,
    cli_opt_software,
};

struct args
{
    bool headless;
    bool no_msaa;
    bool software;
    struct dim size;
    float scale;
    uint32_t dpi;
    const char *script;
    const char *eval;
    const char *shot;
};


// -----------------------------------------------------------------------------
// usage
// -----------------------------------------------------------------------------

[[noreturn]] static void usage(int code, const char *msg)
{
    FILE *out = code ? stderr : stdout;
    if (msg) fprintf(out, "%s\n\n", msg);

    static const char str[] =
        "locus [options]\n"
        "\n"
        "Options:\n"
        "  -h, --help          Print this message and exit\n"
        "  -H, --headless      Run in windowless EGL mode\n"
        "  -S, --size <WxH>    Logical DIP viewport size (default: 1280x800)\n"
        "  -x, --scale <S>     DPI content scale in (0, 16] (default: 1.0)\n"
        "      --no-msaa       Disable 4x MSAA on the headless root framebuffer\n"
        "  -s, --script <path> Run S-expression automation script ('-' for stdin)\n"
        "  -e, --eval <expr>   Run inline S-expression script\n"
        "  -o, --shot <path>   Step and save screenshot to <path>\n"
        "      --dpi <N>       Default print DPI in [0, 65535] (default: 0)\n"
        "      --software      Force software rendering (LIBGL_ALWAYS_SOFTWARE=1)\n";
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

    const char *optstring = "+hHS:x:s:e:o:";
    struct option longopts[] = {
        { .val = 'h',              .name = "help",     .has_arg = no_argument },
        { .val = 'H',              .name = "headless", .has_arg = no_argument },
        { .val = 'S',              .name = "size",     .has_arg = required_argument },
        { .val = 'x',              .name = "scale",    .has_arg = required_argument },
        { .val = cli_opt_no_msaa,  .name = "no-msaa",  .has_arg = no_argument },
        { .val = 's',              .name = "script",   .has_arg = required_argument },
        { .val = 'e',              .name = "eval",     .has_arg = required_argument },
        { .val = 'o',              .name = "shot",     .has_arg = required_argument },
        { .val = cli_opt_dpi,      .name = "dpi",      .has_arg = required_argument },
        { .val = cli_opt_software, .name = "software", .has_arg = no_argument },
        {0},
    };

    bool done = false;
    while (!done) {
        switch (getopt_long(argc, argv, optstring, longopts, nullptr))
        {
        case -1: { done = true; break; }
        case 'h': { usage(0, nullptr); }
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
            args.shot = optarg;
            args.headless = true;
            break;
        }
        case cli_opt_dpi: {
            if (!parse_dpi(optarg, &args.dpi))
                usage(1, "invalid --dpi (expected integer in 0..65535)");
            args.headless = true;
            break;
        }
        case cli_opt_software: { args.software = true; args.headless = true; break; }
        case '?':
        default: { usage(1, nullptr); }
        }
    }

    if (optind != argc) usage(1, "unexpected arguments");
    return args;
}


// -----------------------------------------------------------------------------
// run
// -----------------------------------------------------------------------------

static void locus_host_event(void *)
{
    ux_event();
}

static void locus_host_render(void *)
{
    ux_render();
}

static struct engine_host locus_host(void)
{
    return (struct engine_host) {
        .event = locus_host_event,
        .render = locus_host_render,
    };
}

static int run_headless(const struct args *args)
{
    if (args->software) setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);

    if (!engine_init_headless((struct engine_headless_opts) {
            .size = args->size,
            .scale = { args->scale, args->scale },
            .no_msaa = args->no_msaa,
        }))
        return 1;

    ux_init();
    engine_set_host(locus_host());

    constexpr size_t eval_max = 1024 * 1024;
    bool ok = true;
    if (args->script) ok = ux_script_run_file(args->script, args->dpi);
    if (ok && args->eval) {
        size_t eval_len = strnlen(args->eval, eval_max + 1);
        if (eval_len > eval_max) {
            errf("--eval script exceeds max length (%zu)", eval_max);
            ok = false;
        }
        else ok = ux_script_run_mem("<eval>", args->eval, eval_len, args->dpi);
    }

    if (ok && args->shot) {
        engine_step();
        locus_cleanup(image_free) struct image img = engine_capture();
        ok = !image_is_nil(img) && image_save_opts(
                &img, make_str_cstr(args->shot), (struct image_opts) { .dpi = args->dpi });
    }

    engine_set_host((struct engine_host) {0});
    ux_close();
    engine_close();
    return ok ? 0 : 1;
}

static int run_windowed(void)
{
    engine_populate();
    engine_init();
    ux_init();
    engine_set_host(locus_host());
    engine_loop();
    engine_set_host((struct engine_host) {0});
    ux_close();
    engine_close();
    return 0;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char *const argv[])
{
    struct args args = parse_args(argc, argv);
    return args.headless ? run_headless(&args) : run_windowed();
}
