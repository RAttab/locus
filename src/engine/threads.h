/* threads.h
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// worker
// -----------------------------------------------------------------------------

struct worker;
typedef void (*worker_fn)(struct worker *w, void *ctx);

size_t worker_cpu_count(void);

// Signals cancellation (`worker_cancel(w)`) before joining and freeing `w`
// (no-op on `nullptr`).
void worker_free(struct worker *);
// Joins the thread (waiting for normal completion) and frees `w`
// (no-op on `nullptr`).
void worker_join(struct worker *);

locus_alloc(worker_free) [[gnu::malloc(worker_join, 1)]]
struct worker *worker_spawn(worker_fn fn, void *ctx);

bool worker_done(const struct worker *);
void worker_cancel(struct worker *);
bool worker_cancelled(const struct worker *);


// -----------------------------------------------------------------------------
// worker_pool
// -----------------------------------------------------------------------------

enum worker_prio : uint8_t
{
    worker_prio_normal = 0,
    worker_prio_high,
    worker_prio_len,
};

struct worker_pool;

// Runs a dequeued job on a worker thread and optionally returns a completion
// payload delivered via worker_pool_poll() (nullptr -> no result queued).
typedef void *(*worker_pool_fn)(void *job, void *ctx);

// Releases an unstarted job or unpolled result during filter, stop, or free.
typedef void (*worker_pool_drop_fn)(void *item, void *ctx);

// Predicate for worker_pool_filter(); returns true to keep `job` queued.
typedef bool (*worker_pool_keep_fn)(void *job, void *ctx);

struct worker_pool_opts
{
    size_t threads;                  // 0 -> default (2)
    worker_pool_fn run;              // Required
    worker_pool_drop_fn drop_job;    // Optional: frees discarded queued jobs
    worker_pool_drop_fn drop_result; // Optional: frees unpolled results on stop/free
    void *ctx;                       // Opaque pool context passed to run/drop_*
    bool lazy;                       // True -> spawn threads on first push
};

void worker_pool_free(struct worker_pool *);
locus_alloc(worker_pool_free)
struct worker_pool *worker_pool_alloc(struct worker_pool_opts);

void worker_pool_push(struct worker_pool *, enum worker_prio prio, void *job);
void worker_pool_filter(
        struct worker_pool *, enum worker_prio prio,
        worker_pool_keep_fn keep, void *keep_ctx);
size_t worker_pool_poll(struct worker_pool *, void **out, size_t cap);
size_t worker_pool_pending(struct worker_pool *);
void worker_pool_stop(struct worker_pool *);
