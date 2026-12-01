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
