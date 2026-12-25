/* runner.c
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cli & filtering
// -----------------------------------------------------------------------------

constexpr size_t test_filter_cap = 64;

enum test_cli_opt : int
{
    test_opt_no_fuzz = 256,
    test_opt_seed,
    test_opt_iters,
    test_opt_timeout,
    test_opt_afl,
    test_opt_input,
};

struct test_filter
{
    bool exact;
    const char *pat;
};

struct test_filters
{
    struct test_filter items[test_filter_cap];
    size_t len;
};

struct test_cli
{
    const char *prog;
    struct test_filters filters;
    struct test_filters suites;
    bool list_only;
    struct
    {
        bool only;
        bool skip;
        bool afl;
        uint64_t seed;
        size_t iters;
        uint64_t timeout_ms;
        const char *input_path;
    } fuzz;
};

bool test_failed(void)
{
    return test_ctx.asserts.case_failures > 0;
}

static bool test_case_matches(
        const char *name,
        const struct test_filters *filters)
{
    if (filters->len == 0) return true;

    for (size_t i = 0; i < filters->len; ++i) {
        if (filters->items[i].exact) {
            if (strcmp(name, filters->items[i].pat) == 0) return true;
        }
        else {
            if (strstr(name, filters->items[i].pat) != nullptr) return true;
        }
    }
    return false;
}

static bool test_suite_selected(
        const struct test_suite *suite,
        const struct test_cli *cli)
{
    if (suite->opt_in && cli->suites.len == 0 && cli->filters.len == 0)
        return false;
    return test_case_matches(suite->name, &cli->suites);
}

static bool test_case_selected(
        const struct test_case *tc,
        const struct test_cli *cli)
{
    if (cli->fuzz.only && !tc->fuzz) return false;
    if (cli->fuzz.skip && tc->fuzz) return false;
    return test_case_matches(tc->name, &cli->filters);
}

static void test_print_usage(const char *prog)
{
    printf("Usage: %s [options] [pattern...]\n"
           "  -l, --list             List test cases and exit\n"
           "  -s, --suite <name>     Run cases in suite matching <name> exactly\n"
           "  -k <pattern>           Run cases whose name contains <pattern>\n"
           "  -x, --exact <name>     Run cases matching <name> exactly\n"
           "  -F, --fuzz             Run only fuzz test cases\n"
           "      --no-fuzz          Run only non-fuzz test cases\n"
           "      --seed <u64|random> Set fuzz PRNG root seed (decimal, 0x..., or random)\n"
           "      --iters <n>        Override fuzz iteration count (>= 1)\n"
           "      --timeout <ms>     Per-case / fuzz-iteration timeout in ms (0 disables, default %" PRIu64 ")\n"
           "      --afl              Run single matched case in AFL++ persistent mode\n"
           "      --input <path>     Run fuzz case once with raw input bytes from <path>\n"
           "  -h, --help             Show this help message\n",
           prog ? prog : "test",
           test_default_timeout_ms);
}

static bool test_filter_push(
        struct test_filters *filters,
        bool exact,
        const char *pat)
{
    if (filters->len >= test_filter_cap) {
        fprintf(stderr, "error: too many filters (max %zu)\n", test_filter_cap);
        return false;
    }

    filters->items[filters->len++] = (struct test_filter) {
        .exact = exact,
        .pat = pat,
    };
    return true;
}

// Returns -1 to continue, or a process exit code (0 for --help, 2 on error).
static int test_cli_parse(int argc, char **argv, struct test_cli *cli)
{
    *cli = (struct test_cli) {
        .prog = (argc > 0 && argv && argv[0]) ? argv[0] : "test",
        .fuzz = {
            .seed = test_fuzz_default_seed,
            .timeout_ms = test_default_timeout_ms,
        },
    };

    static const struct option longopts[] = {
        { .val = 'h', .name = "help",    .has_arg = no_argument },
        { .val = 'l', .name = "list",    .has_arg = no_argument },
        { .val = 'F', .name = "fuzz",    .has_arg = no_argument },
        { .val = 's', .name = "suite",   .has_arg = required_argument },
        { .val = 'x', .name = "exact",   .has_arg = required_argument },
        { .val = test_opt_no_fuzz, .name = "no-fuzz", .has_arg = no_argument },
        { .val = test_opt_seed,    .name = "seed",    .has_arg = required_argument },
        { .val = test_opt_iters,   .name = "iters",   .has_arg = required_argument },
        { .val = test_opt_timeout, .name = "timeout", .has_arg = required_argument },
        { .val = test_opt_afl,     .name = "afl",     .has_arg = no_argument },
        { .val = test_opt_input,   .name = "input",   .has_arg = required_argument },
        {0},
    };

    optind = 1;
    int opt = 0;
    while ((opt = getopt_long(argc, argv, "hlFk:s:x:", longopts, nullptr)) != -1) {
        switch (opt)
        {
        case 'h': { test_print_usage(cli->prog); return 0; }
        case 'l': { cli->list_only = true; break; }
        case 'F': { cli->fuzz.only = true; break; }
        case 'k': {
            if (!test_filter_push(&cli->filters, false, optarg))
                return 2;
            break;
        }
        case 's': {
            if (!test_filter_push(&cli->suites, true, optarg))
                return 2;
            break;
        }
        case 'x': {
            if (!test_filter_push(&cli->filters, true, optarg))
                return 2;
            break;
        }
        case test_opt_no_fuzz: { cli->fuzz.skip = true; break; }
        case test_opt_seed: {
            if (!test_parse_seed(optarg, &cli->fuzz.seed)) {
                fprintf(stderr, "error: invalid --seed '%s'\n", optarg);
                return 2;
            }
            break;
        }
        case test_opt_iters: {
            if (!test_parse_iters(optarg, &cli->fuzz.iters)) {
                fprintf(stderr, "error: invalid --iters '%s'\n", optarg);
                return 2;
            }
            break;
        }
        case test_opt_timeout: {
            if (!test_parse_timeout(optarg, &cli->fuzz.timeout_ms)) {
                fprintf(stderr, "error: invalid --timeout '%s'\n", optarg);
                return 2;
            }
            break;
        }
        case test_opt_afl: { cli->fuzz.afl = true; break; }
        case test_opt_input: { cli->fuzz.input_path = optarg; break; }
        case '?':
        default: { return 2; }
        }
    }

    for (int i = optind; i < argc; ++i) {
        if (!test_filter_push(&cli->filters, false, argv[i]))
            return 2;
    }

    if (cli->fuzz.only && cli->fuzz.skip) {
        fprintf(stderr, "error: --fuzz and --no-fuzz are mutually exclusive\n");
        return 2;
    }

    if (cli->fuzz.afl) {
        if (!test_afl_supported()) {
            fprintf(stderr, "error: --afl requires compiling with AFL++ (make afl-build)\n");
            return 2;
        }
        if (cli->fuzz.input_path || cli->list_only || cli->fuzz.skip) {
            fprintf(stderr, "error: --afl cannot be combined with --input, --list, or --no-fuzz\n");
            return 2;
        }
    }

    return -1;
}


// -----------------------------------------------------------------------------
// execution
// -----------------------------------------------------------------------------

static int test_validate_selection(
        const struct test_suite *suites,
        size_t len,
        const struct test_cli *cli)
{
    size_t matched = 0;
    const struct test_case *matched_tc = nullptr;

    for (size_t s = 0; s < len; ++s) {
        if (!test_suite_selected(&suites[s], cli)) continue;

        for (size_t i = 0; i < suites[s].len; ++i) {
            if (test_case_selected(&suites[s].cases[i], cli)) {
                matched_tc = &suites[s].cases[i];
                matched++;
            }
        }
    }

    if (cli->fuzz.afl && (matched != 1 || !matched_tc || !matched_tc->fuzz)) {
        if (matched != 1) {
            fprintf(stderr, "error: --afl requires exactly 1 matched fuzz case (matched %zu)\n",
                    matched);
        }
        else {
            fprintf(stderr, "error: --afl target '%s' is not registered with test_fuzz_case\n",
                    matched_tc->name);
        }
        return 2;
    }

    if (cli->fuzz.input_path && matched == 0) {
        fprintf(stderr, "error: --input requires at least 1 matched test case\n");
        return 2;
    }

    bool has_filter = cli->filters.len > 0 || cli->suites.len > 0;
    if (matched == 0 && (has_filter || !cli->list_only)) {
        if (has_filter) {
            fprintf(stderr, "error: no test cases matched filter\n");
            return 2;
        }
        return 0;
    }

    return -1;
}

static void test_list_cases(
        const struct test_suite *suites,
        size_t len,
        const struct test_cli *cli)
{
    for (size_t s = 0; s < len; ++s) {
        if (!test_suite_selected(&suites[s], cli)) continue;

        for (size_t i = 0; i < suites[s].len; ++i) {
            if (test_case_selected(&suites[s].cases[i], cli))
                printf("%s\n", suites[s].cases[i].name);
        }
    }
}

static bool test_run_case(
        const struct test_case *tc,
        struct test_stderr_cap *cap,
        bool use_afl)
{
    test_ctx.runner.case_name = tc->name;
    test_ctx.asserts.case_failures = 0;
    test_ctx.scope.len = 0;
    test_fuzz_case_reset();

    test_stderr_begin(cap);
    test_watchdog_begin_case(tc->name);
    tc->fn();
    test_watchdog_end_case();
    test_stderr_end(cap, !use_afl && test_ctx.asserts.case_failures > 0);

    test_ctx.scope.len = 0;
    test_ctx.runner.case_name = nullptr;
    return test_ctx.asserts.case_failures == 0;
}

static int test_run_suites(
        const struct test_suite *suites,
        size_t len,
        const struct test_cli *cli)
{
    test_ctx = (struct test_state) {
        .runner.prog = cli->prog,
        .err.fd = -1,
        .fuzz = {
            .root_seed = test_fuzz_default_seed,
            .timeout_ms = test_default_timeout_ms,
        },
    };

    if (!test_fuzz_init(
                cli->fuzz.seed,
                cli->fuzz.iters,
                cli->fuzz.timeout_ms,
                cli->fuzz.input_path,
                cli->fuzz.afl))
    {
        return 2;
    }

    locus_cleanup(test_stderr_free) struct test_stderr_cap cap =
            test_stderr_init(cli->fuzz.afl);

    size_t cases_run = 0;
    size_t cases_failed = 0;

    for (size_t s = 0; s < len; ++s) {
        if (!test_suite_selected(&suites[s], cli)) continue;

        for (size_t i = 0; i < suites[s].len; ++i) {
            const struct test_case *tc = &suites[s].cases[i];
            if (!test_case_selected(tc, cli)) continue;

            cases_run++;
            if (!test_run_case(tc, &cap, cli->fuzz.afl))
                cases_failed++;
        }
    }

    size_t failures = test_ctx.asserts.failures;
    if (failures > 0) {
        fprintf(test_out(),
                "[SUMMARY] %zu/%zu cases failed (%zu/%zu assertions failed)\n",
                cases_failed, cases_run, test_ctx.asserts.failures, test_ctx.asserts.assertions);
    }

    test_fuzz_shutdown();
    return failures > 0 ? 1 : 0;
}

int test_main(
        int argc,
        char **argv,
        const struct test_suite *suites,
        size_t len)
{
    struct test_cli cli = {0};
    int rc = test_cli_parse(argc, argv, &cli);
    if (rc >= 0) return rc;

    rc = test_validate_selection(suites, len, &cli);
    if (rc >= 0) return rc;

    if (cli.list_only) {
        test_list_cases(suites, len, &cli);
        return 0;
    }

    return test_run_suites(suites, len, &cli);
}
