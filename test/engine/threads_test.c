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

static void t_threads_cpu_count_valid(void)
{
    expect_ge(worker_cpu_count(), 1);
}

static void t_threads_spawn_join_and_redraw(void)
{
    engine_test_begin();

    expect(!test_take_redraw());

    struct threads_job_ctx ctx = { .id = 5 };
    struct worker *w = worker_spawn(&threads_simple_job, &ctx);
    require_not_null(w);

    worker_join(w);
    expect_eq(atomic_load_explicit(&ctx.value, memory_order_acquire), 38);
    expect(test_take_redraw());

    engine_test_end();
}

static void t_threads_done_and_null_safety(void)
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

static void t_threads_cancel_and_free(void)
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
    expect(test_take_redraw());

    engine_test_end();
}

static void t_threads_cancel_and_join(void)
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
    expect(test_take_redraw());

    engine_test_end();
}

static void t_threads_multiple_concurrent(void)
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

    expect(test_take_redraw());
    engine_test_end();
}


struct threads_pool_job
{
    int id;
    bool gate;
};

struct threads_pool_res
{
    int id;
    int val;
};

struct threads_pool_ctx
{
    atomic_bool gate_started;
    atomic_bool gate_release;
    atomic_int dropped_jobs;
    atomic_int dropped_results;
    atomic_int ran;
};

static void *threads_pool_run(void *raw, void *ctx_raw)
{
    struct threads_pool_job *job = raw;
    struct threads_pool_ctx *ctx = ctx_raw;

    if (job->gate) {
        atomic_store_explicit(&ctx->gate_started, true, memory_order_release);
        while (!atomic_load_explicit(&ctx->gate_release, memory_order_acquire))
            sched_yield();
    }

    atomic_fetch_add_explicit(&ctx->ran, 1, memory_order_relaxed);
    if (job->id < 0) {
        mem_free(job);
        return nullptr;
    }

    struct threads_pool_res *res = mem_alloc_t(res);
    res->id = job->id;
    res->val = job->id * 10;
    mem_free(job);
    return res;
}

static void threads_pool_drop_job(void *raw, void *ctx_raw)
{
    struct threads_pool_ctx *ctx = ctx_raw;
    atomic_fetch_add_explicit(&ctx->dropped_jobs, 1, memory_order_relaxed);
    mem_free(raw);
}

static void threads_pool_drop_res(void *raw, void *ctx_raw)
{
    struct threads_pool_ctx *ctx = ctx_raw;
    atomic_fetch_add_explicit(&ctx->dropped_results, 1, memory_order_relaxed);
    mem_free(raw);
}

static bool threads_pool_keep_even(void *raw, void *)
{
    const struct threads_pool_job *job = raw;
    return (job->id % 2) == 0;
}

static struct threads_pool_job *threads_pool_make_job(int id, bool gate)
{
    struct threads_pool_job *j = mem_alloc_t(j);
    j->id = id;
    j->gate = gate;
    return j;
}

static void t_threads_pool_priority_filter_and_stop(void)
{
    engine_test_begin();
    worker_pool_free(nullptr);
    worker_pool_stop(nullptr);

    struct threads_pool_ctx ctx = {0};
    struct worker_pool *pool = worker_pool_alloc((struct worker_pool_opts) {
        .threads = 1,
        .run = threads_pool_run,
        .drop_job = threads_pool_drop_job,
        .drop_result = threads_pool_drop_res,
        .ctx = &ctx,
        .lazy = true,
    });
    require_not_null(pool);
    expect_eq(worker_pool_pending(pool), 0U);

    // 1. Block the single worker with a gated job so we can queue & filter deterministically.
    worker_pool_push(pool, worker_prio_normal, threads_pool_make_job(1, true));
    while (!atomic_load_explicit(&ctx.gate_started, memory_order_acquire))
        sched_yield();

    // Queue normal jobs (2, 3, 4, 5) + a nullptr-result job (-1) + high-priority job (99).
    worker_pool_push(pool, worker_prio_normal, threads_pool_make_job(2, false));
    worker_pool_push(pool, worker_prio_normal, threads_pool_make_job(3, false));
    worker_pool_push(pool, worker_prio_normal, threads_pool_make_job(4, false));
    worker_pool_push(pool, worker_prio_normal, threads_pool_make_job(5, false));
    worker_pool_push(pool, worker_prio_normal, threads_pool_make_job(-1, false));
    worker_pool_push(pool, worker_prio_high, threads_pool_make_job(99, false));

    // Filter normal queue to keep only even IDs -> drops 3, 5, -1 (3 dropped jobs).
    worker_pool_filter(pool, worker_prio_normal, threads_pool_keep_even, nullptr);
    expect_eq(atomic_load_explicit(&ctx.dropped_jobs, memory_order_acquire), 3);

    // Release gate: order of remaining completions must be 1 (in-flight), 99 (high), 2, 4.
    atomic_store_explicit(&ctx.gate_release, true, memory_order_release);
    while (worker_pool_pending(pool) < 4U)
        sched_yield();

    void *batch[8] = {0};
    size_t n = worker_pool_poll(pool, batch, 2);
    expect_eq(n, 2U);
    expect_eq(worker_pool_pending(pool), 2U);
    n += worker_pool_poll(pool, batch + 2, 6);
    require(expect_eq(n, 4U));

    expect_eq(((struct threads_pool_res *) batch[0])->id, 1);
    expect_eq(((struct threads_pool_res *) batch[1])->id, 99);
    expect_eq(((struct threads_pool_res *) batch[2])->id, 2);
    expect_eq(((struct threads_pool_res *) batch[3])->id, 4);
    expect_eq(((struct threads_pool_res *) batch[3])->val, 40);
    for (size_t i = 0; i < n; ++i) mem_free(batch[i]);
    expect(test_take_redraw());

    // 2. Push unpolled work, stop pool -> drops unpolled result cleanly; resume works afterward.
    worker_pool_push(pool, worker_prio_normal, threads_pool_make_job(7, false));
    while (worker_pool_pending(pool) < 1U)
        sched_yield();
    worker_pool_stop(pool);
    expect_eq(worker_pool_pending(pool), 0U);
    expect_eq(atomic_load_explicit(&ctx.dropped_results, memory_order_acquire), 1);

    // Resume after stop: threads respawn automatically and process new work.
    worker_pool_push(pool, worker_prio_high, threads_pool_make_job(8, false));
    while (worker_pool_pending(pool) < 1U)
        sched_yield();
    n = worker_pool_poll(pool, batch, 4);
    require(expect_eq(n, 1U));
    expect_eq(((struct threads_pool_res *) batch[0])->id, 8);
    mem_free(batch[0]);

    worker_pool_free(pool);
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
    test_case(threads_pool_priority_filter_and_stop),
};
