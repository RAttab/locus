/* watchdog.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

constexpr uint64_t ns_per_ms = 1000000ULL;
constexpr uint64_t ns_per_sec = 1000000000ULL;

static bool test_watchdog_enabled(void)
{
    return test_ctx.fuzz.mode != test_fuzz_mode_afl &&
           test_ctx.fuzz.timeout_ms > 0;
}

static uint64_t test_monotonic_ns(void)
{
    struct timespec ts = {0};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * ns_per_sec + (uint64_t) ts.tv_nsec;
}

static struct timespec test_watchdog_deadline(struct timespec now, uint64_t wait_ms)
{
    uint64_t ns = (uint64_t) now.tv_nsec + wait_ms * ns_per_ms;
    return (struct timespec) {
        .tv_sec = now.tv_sec + (time_t) (ns / ns_per_sec),
        .tv_nsec = (long) (ns % ns_per_sec),
    };
}

static void test_fuzz_fmt_repro(
        char *buf,
        size_t cap,
        const char *prog,
        const char *name,
        const char *reason,
        size_t iter,
        size_t iters,
        uint64_t root_seed,
        uint64_t case_seed)
{
    snprintf(buf, cap,
            "[FUZZ] %s %s at iter=%zu/%zu (seed=0x%016" PRIx64 " case=0x%016" PRIx64 ")\n"
            "  repro: %s -x %s --seed 0x%016" PRIx64 " --iters %zu\n",
            name, reason, iter, iters, root_seed, case_seed,
            prog, name, root_seed, iter + 1);
}

static void test_watchdog_unlock(struct test_watchdog **wd)
{
    if (*wd) pthread_mutex_unlock(&(*wd)->mu);
}

static struct test_watchdog *test_watchdog_lock(void)
{
    if (!test_watchdog_enabled()) return nullptr;
    struct test_watchdog *wd = &test_ctx.watchdog;
    pthread_mutex_lock(&wd->mu);
    return wd;
}


// -----------------------------------------------------------------------------
// thread
// -----------------------------------------------------------------------------

[[noreturn]] static void test_watchdog_abort(
        const struct test_watchdog *wd,
        uint64_t timeout_ms)
{
    const char *name = wd->case_name ? wd->case_name : "<unknown>";
    const char *prog = wd->prog ? wd->prog : "test";
    int fd = wd->out_fd >= 0 ? wd->out_fd : STDERR_FILENO;

    // Use dprintf() directly so aborting never blocks on a locked FILE * stream.
    if (!wd->in_fuzz) {
        dprintf(fd,
                "[TEST] %s timed out after %" PRIu64 " ms\n"
                "  repro: %s -x %s\n",
                name, timeout_ms,
                prog, name);
    }
    else if (wd->mode == test_fuzz_mode_input) {
        const char *input = wd->input_path ? wd->input_path : "<mem>";
        dprintf(fd,
                "[FUZZ] %s timed out after %" PRIu64 " ms (input=%s len=%zu)\n"
                "  repro: %s -x %s --input %s\n",
                name, timeout_ms, input, wd->input_len,
                prog, name, input);
    }
    else {
        char reason[64] = {0};
        snprintf(reason, sizeof(reason), "timed out after %" PRIu64 " ms", timeout_ms);
        char buf[1024] = {0};
        test_fuzz_fmt_repro(
                buf, sizeof(buf), prog, name, reason,
                wd->iter, wd->iters, wd->root_seed, wd->case_seed);
        dprintf(fd, "%s", buf);
    }

    abort();
}

static void *test_watchdog_main(void *arg)
{
    struct test_watchdog *wd = arg;
    pthread_mutex_lock(&wd->mu);

    uint64_t timeout_ms = wd->timeout_ms;
    uint64_t timeout_ns = 0;
    if (ckd_mul(&timeout_ns, timeout_ms, ns_per_ms))
        timeout_ns = UINT64_MAX;
    uint64_t poll_ms = locus_bound(timeout_ms / 4, 1ULL, 50ULL);

    while (!wd->stop) {
        struct timespec now = {0};
        clock_gettime(CLOCK_MONOTONIC, &now);
        struct timespec deadline = test_watchdog_deadline(now, poll_ms);

        int rc = pthread_cond_timedwait(&wd->cv, &wd->mu, &deadline);
        if (wd->stop) break;
        if (rc != 0 && rc != ETIMEDOUT) continue;
        if (!wd->active) continue;

        uint64_t now_ns = test_monotonic_ns();
        if (now_ns <= wd->armed_ns || (now_ns - wd->armed_ns) < timeout_ns)
            continue;

        test_watchdog_abort(wd, timeout_ms);
    }

    pthread_mutex_unlock(&wd->mu);
    return nullptr;
}

static void test_watchdog_ensure_started(struct test_watchdog *wd)
{
    if (wd->started) return;

    if (pthread_mutex_init(&wd->mu, nullptr) != 0) {
        fprintf(test_out(), "error: failed to init test watchdog mutex\n");
        abort();
    }

    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr) != 0) {
        fprintf(test_out(), "error: failed to init test watchdog condattr\n");
        abort();
    }
    if (pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) != 0 ||
        pthread_cond_init(&wd->cv, &attr) != 0)
    {
        pthread_condattr_destroy(&attr);
        fprintf(test_out(), "error: failed to init test watchdog cond\n");
        abort();
    }
    pthread_condattr_destroy(&attr);

    pthread_mutex_lock(&wd->mu);
    wd->stop = false;
    wd->active = false;
    wd->in_fuzz = false;
    wd->timeout_ms = test_ctx.fuzz.timeout_ms;
    if (pthread_create(&wd->thread, nullptr, test_watchdog_main, wd) != 0) {
        pthread_mutex_unlock(&wd->mu);
        fprintf(test_out(), "error: failed to spawn test watchdog thread\n");
        abort();
    }
    wd->started = true;
    pthread_mutex_unlock(&wd->mu);
}


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

static void test_watchdog_begin_case(const char *case_name)
{
    if (!test_watchdog_enabled()) return;
    test_watchdog_ensure_started(&test_ctx.watchdog);

    locus_cleanup(test_watchdog_unlock) struct test_watchdog *wd = test_watchdog_lock();
    if (!wd) return;

    wd->case_name = case_name;
    wd->prog = test_ctx.runner.prog;
    wd->out_fd = test_ctx.err.out ? fileno(test_ctx.err.out) : STDERR_FILENO;
    wd->in_fuzz = false;
    wd->iter = 0;
    wd->mode = test_ctx.fuzz.mode;
    wd->root_seed = test_ctx.fuzz.root_seed;
    wd->case_seed = 0;
    wd->iters = 0;
    wd->input_path = test_ctx.fuzz.input.path;
    wd->input_len = 0;
    wd->armed_ns = test_monotonic_ns();
    wd->active = true;
}

static void test_watchdog_bind_fuzz(const struct test_fuzz *fz)
{
    locus_cleanup(test_watchdog_unlock) struct test_watchdog *wd = test_watchdog_lock();
    if (!wd) return;

    wd->mode = fz->mode;
    wd->root_seed = fz->root_seed;
    wd->case_seed = fz->case_seed;
    wd->iters = fz->iters;
    wd->input_path = test_ctx.fuzz.input.path;
    wd->input_len = fz->input.len;
}

static void test_watchdog_arm_fuzz(size_t iter)
{
    locus_cleanup(test_watchdog_unlock) struct test_watchdog *wd = test_watchdog_lock();
    if (!wd) return;

    wd->in_fuzz = true;
    wd->iter = iter;
    wd->armed_ns = test_monotonic_ns();
    wd->active = true;
}

static void test_watchdog_leave_fuzz(void)
{
    locus_cleanup(test_watchdog_unlock) struct test_watchdog *wd = test_watchdog_lock();
    if (!wd) return;

    wd->in_fuzz = false;
    wd->armed_ns = test_monotonic_ns();
}

static void test_watchdog_end_case(void)
{
    locus_cleanup(test_watchdog_unlock) struct test_watchdog *wd = test_watchdog_lock();
    if (!wd) return;

    wd->active = false;
    wd->in_fuzz = false;
    wd->case_name = nullptr;
}

static void test_watchdog_shutdown(void)
{
    struct test_watchdog *wd = &test_ctx.watchdog;
    if (!wd->started) return;

    pthread_mutex_lock(&wd->mu);
    wd->active = false;
    wd->in_fuzz = false;
    wd->stop = true;
    pthread_cond_signal(&wd->cv);
    pthread_mutex_unlock(&wd->mu);

    pthread_join(wd->thread, nullptr);
    pthread_cond_destroy(&wd->cv);
    pthread_mutex_destroy(&wd->mu);
    *wd = (struct test_watchdog) {0};
}
