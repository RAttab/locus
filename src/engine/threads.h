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
