/* threads.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2023
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// worker
// -----------------------------------------------------------------------------

struct worker
{
    pthread_t th;
    worker_fn fn;
    void *ctx;
    atomic_bool done;
    atomic_bool cancel;
};

size_t worker_cpu_count(void)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (size_t) n : 1;
}

static void *worker_entry(void *arg)
{
    struct worker *w = arg;
    w->fn(w, w->ctx);
    atomic_store_explicit(&w->done, true, memory_order_release);
    engine_redraw();
    return nullptr;
}

struct worker *worker_spawn(worker_fn fn, void *ctx)
{
    assert(fn);

    struct worker *w = mem_alloc_t(w);
    w->fn = fn;
    w->ctx = ctx;

    int err = pthread_create(&w->th, nullptr, &worker_entry, w);
    if (err) {
        mem_free(w);
        fail_posix(err, "unable to create worker thread");
    }

    return w;
}

bool worker_done(const struct worker *w)
{
    assert(w);
    return atomic_load_explicit(&w->done, memory_order_acquire);
}

void worker_cancel(struct worker *w)
{
    assert(w);
    atomic_store_explicit(&w->cancel, true, memory_order_release);
}

bool worker_cancelled(const struct worker *w)
{
    assert(w);
    return atomic_load_explicit(&w->cancel, memory_order_acquire);
}

void worker_join(struct worker *w)
{
    if (!w) return;

    int err = pthread_join(w->th, nullptr);
    if (err) err_posix(err, "unable to join worker thread");
    mem_free(w);
}

void worker_free(struct worker *w)
{
    if (!w) return;

    worker_cancel(w);
    worker_join(w);
}


// -----------------------------------------------------------------------------
// mutex guard
// -----------------------------------------------------------------------------

static inline pthread_mutex_t *mutex_guard_lock(pthread_mutex_t *mu)
{
    int err = pthread_mutex_lock(mu);
    if (err) fail_posix(err, "unable to lock mutex");
    return mu;
}

static inline void mutex_guard_unlock(pthread_mutex_t **mu)
{
    if (!mu || !*mu) return;
    int err = pthread_mutex_unlock(*mu);
    if (err) err_posix(err, "unable to unlock mutex");
}

#define mutex_guard(lock) \
    locus_cleanup(mutex_guard_unlock) pthread_mutex_t *locus_unique(mu) = mutex_guard_lock(lock)


// -----------------------------------------------------------------------------
// worker_pool
// -----------------------------------------------------------------------------

constexpr size_t worker_pool_default_threads = 2;

struct worker_pool_q
{
    arr(void *) items;
    size_t head;
};

struct worker_pool
{
    worker_pool_fn run;
    struct { worker_pool_drop_fn job, result; } drop;
    void *ctx;

    struct
    {
        pthread_t *v;
        size_t count, started;
    } threads;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    bool stop;

    struct worker_pool_q jobs[worker_prio_len];
    struct worker_pool_q done;
};

static size_t worker_pool_q_len(const struct worker_pool_q *q)
{
    return q->items.len - q->head;
}

static bool worker_pool_q_empty(const struct worker_pool_q *q)
{
    return q->head >= q->items.len;
}

static bool worker_pool_q_pop(struct worker_pool_q *q, void **out)
{
    if (q->head >= q->items.len) return false;
    *out = q->items.v[q->head++];
    if (q->head == q->items.len) {
        q->items.len = 0;
        q->head = 0;
        return true;
    }
    if (q->head >= 32U && q->head * 2U >= q->items.len) {
        size_t rem = q->items.len - q->head;
        memmove(q->items.v, q->items.v + q->head, rem * sizeof(*q->items.v));
        q->items.len = rem;
        q->head = 0;
    }
    return true;
}

static void worker_pool_q_drain(
        struct worker_pool_q *q, worker_pool_drop_fn drop, void *ctx)
{
    if (drop) {
        for (size_t i = q->head; i < q->items.len; ++i)
            drop(q->items.v[i], ctx);
    }
    arr_clear(&q->items);
    q->head = 0;
}

static bool worker_pool_has_job_locked(const struct worker_pool *p)
{
    for (size_t i = 0; i < worker_prio_len; ++i) {
        if (!worker_pool_q_empty(&p->jobs[i])) return true;
    }
    return false;
}

static bool worker_pool_pop_job_locked(struct worker_pool *p, void **job_out)
{
    for (size_t i = worker_prio_len; i-- > 0;) {
        if (worker_pool_q_pop(&p->jobs[i], job_out)) return true;
    }
    return false;
}

static void *worker_pool_entry(void *arg)
{
    struct worker_pool *p = arg;

    for (;;) {
        void *job = nullptr;
        {
            mutex_guard(&p->mu);
            while (!p->stop && !worker_pool_has_job_locked(p))
                pthread_cond_wait(&p->cv, &p->mu);
            if (p->stop) break;
            if (!worker_pool_pop_job_locked(p, &job)) continue;
        }

        void *res = p->run(job, p->ctx);
        if (!res) continue;

        bool stopped = false;
        {
            mutex_guard(&p->mu);
            if (p->stop) stopped = true;
            else arr_push(&p->done.items, res);
        }
        if (stopped) {
            if (p->drop.result) p->drop.result(res, p->ctx);
            break;
        }
        engine_redraw();
    }

    return nullptr;
}

static void worker_pool_start_locked(struct worker_pool *p)
{
    if (p->threads.started) return;
    for (size_t i = 0; i < p->threads.count; ++i) {
        int err = pthread_create(&p->threads.v[i], nullptr, &worker_pool_entry, p);
        if (err) fail_posix(err, "unable to spawn worker pool thread");
        p->threads.started++;
    }
}

struct worker_pool *worker_pool_alloc(struct worker_pool_opts opts)
{
    assert(opts.run);

    struct worker_pool *p = mem_alloc_t(p);
    p->run = opts.run;
    p->drop.job = opts.drop_job;
    p->drop.result = opts.drop_result;
    p->ctx = opts.ctx;
    p->threads.count = opts.threads ? opts.threads : worker_pool_default_threads;
    p->threads.v = mem_array_alloc_t(*p->threads.v, p->threads.count);

    int err = pthread_mutex_init(&p->mu, nullptr);
    if (err) fail_posix(err, "unable to init worker pool mutex");
    err = pthread_cond_init(&p->cv, nullptr);
    if (err) fail_posix(err, "unable to init worker pool condvar");

    if (!opts.lazy) {
        mutex_guard(&p->mu);
        worker_pool_start_locked(p);
    }

    return p;
}

void worker_pool_push(struct worker_pool *p, enum worker_prio prio, void *job)
{
    assert(p && prio < worker_prio_len);

    {
        mutex_guard(&p->mu);
        worker_pool_start_locked(p);
        arr_push(&p->jobs[prio].items, job);
        pthread_cond_signal(&p->cv);
    }
}

void worker_pool_filter(
        struct worker_pool *p, enum worker_prio prio,
        worker_pool_keep_fn keep, void *keep_ctx)
{
    assert(p && prio < worker_prio_len && keep);

    locus_cleanup(arr_cleanup) arr(void *) dropped = {0};

    {
        mutex_guard(&p->mu);
        struct worker_pool_q *q = &p->jobs[prio];
        size_t write = 0;
        for (size_t i = q->head; i < q->items.len; ++i) {
            void *job = q->items.v[i];
            if (!keep(job, keep_ctx)) {
                arr_push(&dropped, job);
                continue;
            }
            if (write != i) q->items.v[write] = job;
            write++;
        }
        q->items.len = write;
        q->head = 0;
    }

    if (p->drop.job) {
        for (size_t i = 0; i < dropped.len; ++i)
            p->drop.job(dropped.v[i], p->ctx);
    }
}

size_t worker_pool_poll(struct worker_pool *p, void **out, size_t cap)
{
    assert(p);
    if (!cap) return 0;
    assert(out);

    size_t n = 0;
    {
        mutex_guard(&p->mu);
        while (n < cap && worker_pool_q_pop(&p->done, &out[n]))
            n++;
    }
    return n;
}

size_t worker_pool_pending(struct worker_pool *p)
{
    assert(p);
    size_t n = 0;
    {
        mutex_guard(&p->mu);
        n = worker_pool_q_len(&p->done);
    }
    return n;
}

void worker_pool_stop(struct worker_pool *p)
{
    if (!p) return;

    if (p->threads.started) {
        {
            mutex_guard(&p->mu);
            p->stop = true;
            pthread_cond_broadcast(&p->cv);
        }

        for (size_t i = 0; i < p->threads.started; ++i) {
            int err = pthread_join(p->threads.v[i], nullptr);
            if (err) err_posix(err, "unable to join worker pool thread");
        }
        p->threads.started = 0;
        p->stop = false;
    }

    for (size_t i = 0; i < worker_prio_len; ++i)
        worker_pool_q_drain(&p->jobs[i], p->drop.job, p->ctx);
    worker_pool_q_drain(&p->done, p->drop.result, p->ctx);
}

void worker_pool_free(struct worker_pool *p)
{
    if (!p) return;

    worker_pool_stop(p);
    for (size_t i = 0; i < worker_prio_len; ++i)
        arr_free(&p->jobs[i].items);
    arr_free(&p->done.items);

    pthread_cond_destroy(&p->cv);
    pthread_mutex_destroy(&p->mu);
    mem_free(p->threads.v);
    mem_free(p);
}
