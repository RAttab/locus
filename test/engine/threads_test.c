/* threads_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct threads_job_ctx
{
    atomic_bool started;
    atomic_bool release;
    atomic_bool observed_cancel;
    atomic_int value;
    int id;
};

static void threads_simple_job(struct worker *, void *raw)
{
    struct threads_job_ctx *ctx = raw;
    atomic_store_explicit(&ctx->value, ctx->id * 7 + 3, memory_order_release);
}

static void threads_gated_job(struct worker *, void *raw)
{
    struct threads_job_ctx *ctx = raw;
    atomic_store_explicit(&ctx->started, true, memory_order_release);
    while (!atomic_load_explicit(&ctx->release, memory_order_acquire))
        sched_yield();
    atomic_store_explicit(&ctx->value, 42, memory_order_release);
}

static void threads_cancellable_job(struct worker *w, void *raw)
{
    struct threads_job_ctx *ctx = raw;
    atomic_store_explicit(&ctx->started, true, memory_order_release);
    while (!worker_cancelled(w))
        sched_yield();
    atomic_store_explicit(&ctx->observed_cancel, true, memory_order_release);
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void threads_cpu_count_valid(void)
{
    expect_ge(worker_cpu_count(), 1);
}

static void threads_spawn_join_and_redraw(void)
{
    engine_test_begin();

    expect(!engine_test_take_redraw());

    struct threads_job_ctx ctx = { .id = 5 };
    struct worker *w = worker_spawn(&threads_simple_job, &ctx);
    require_not_null(w);

    worker_join(w);
    expect_eq(atomic_load_explicit(&ctx.value, memory_order_acquire), 38);
    expect(engine_test_take_redraw());

    engine_test_end();
}

static void threads_done_and_null_safety(void)
{
    engine_test_begin();

    worker_join(nullptr);
    worker_free(nullptr);

    struct threads_job_ctx ctx = {0};
    struct worker *w = worker_spawn(&threads_gated_job, &ctx);
    require_not_null(w);

    while (!atomic_load_explicit(&ctx.started, memory_order_acquire))
        sched_yield();

    expect(!worker_done(w));
    expect(!worker_cancelled(w));

    atomic_store_explicit(&ctx.release, true, memory_order_release);
    while (!worker_done(w))
        sched_yield();

    expect(worker_done(w));
    expect_eq(atomic_load_explicit(&ctx.value, memory_order_acquire), 42);
    worker_join(w);

    engine_test_end();
}

static void threads_cancel_and_free(void)
{
    engine_test_begin();

    struct threads_job_ctx ctx = {0};
    struct worker *w = worker_spawn(&threads_cancellable_job, &ctx);
    require_not_null(w);

    while (!atomic_load_explicit(&ctx.started, memory_order_acquire))
        sched_yield();

    expect(!worker_cancelled(w));
    worker_free(w);
    expect(atomic_load_explicit(&ctx.observed_cancel, memory_order_acquire));
    expect(engine_test_take_redraw());

    engine_test_end();
}

static void threads_cancel_and_join(void)
{
    engine_test_begin();

    struct threads_job_ctx ctx = {0};
    struct worker *w = worker_spawn(&threads_cancellable_job, &ctx);
    require_not_null(w);

    while (!atomic_load_explicit(&ctx.started, memory_order_acquire))
        sched_yield();

    expect(!worker_done(w));
    expect(!worker_cancelled(w));

    worker_cancel(w);
    expect(worker_cancelled(w));

    while (!worker_done(w))
        sched_yield();

    expect(worker_done(w));
    expect(atomic_load_explicit(&ctx.observed_cancel, memory_order_acquire));

    worker_join(w);
    expect(engine_test_take_redraw());

    engine_test_end();
}

static void threads_multiple_concurrent(void)
{
    engine_test_begin();

    constexpr size_t n = 8;
    struct threads_job_ctx ctx[n] = {0};
    struct worker *workers[n] = {0};

    for (size_t i = 0; i < n; ++i) {
        ctx[i].id = (int) (i + 1);
        workers[i] = (i % 2 == 0)
            ? worker_spawn(&threads_simple_job, &ctx[i])
            : worker_spawn(&threads_cancellable_job, &ctx[i]);
        require_not_null(workers[i]);
    }

    for (size_t i = 0; i < n; ++i) {
        if (i % 2 == 0) {
            worker_join(workers[i]);
            expect_eq(
                    atomic_load_explicit(&ctx[i].value, memory_order_acquire),
                    ctx[i].id * 7 + 3);
        }
        else {
            worker_free(workers[i]);
            expect(atomic_load_explicit(&ctx[i].observed_cancel, memory_order_acquire));
        }
    }

    expect(engine_test_take_redraw());
    engine_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case threads_tests[] = {
    test_case(threads_cpu_count_valid),
    test_case(threads_spawn_join_and_redraw),
    test_case(threads_done_and_null_safety),
    test_case(threads_cancel_and_free),
    test_case(threads_cancel_and_join),
    test_case(threads_multiple_concurrent),
};
