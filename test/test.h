/* test.h
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

#include "common.h"
#include <limits.h>


// -----------------------------------------------------------------------------
// location & scope
// -----------------------------------------------------------------------------

struct test_loc
{
    const char *file;
    uint32_t line;
    const char *func;
};

constexpr size_t test_scope_cap = 8;
constexpr size_t test_scope_msg_cap = 256;

struct test_scope_frame
{
    struct test_loc loc;
    char msg[test_scope_msg_cap];
};

struct test_scope_state
{
    size_t len;
    struct test_scope_frame frames[test_scope_cap];
};

#define test_loc_here() ((struct test_loc) { __FILE__, __LINE__, __func__ })

[[gnu::format(printf, 2, 3)]]
void test_scope_push(struct test_loc loc, const char *fmt, ...);
void test_scope_pop(void);

#define test_scope_impl(once, fmt, ...)                                 \
    for (bool once = (test_scope_push(test_loc_here(), fmt __VA_OPT__(,) __VA_ARGS__), true); \
         once;                                                          \
         once = false, test_scope_pop())

#define test_scope(fmt, ...) \
    test_scope_impl(locus_unique(scope), fmt __VA_OPT__(,) __VA_ARGS__)


// -----------------------------------------------------------------------------
// harness headers
// -----------------------------------------------------------------------------

#include "fuzz.h"
#include "assert.h"
#include "stderr.h"
#include "fs.h"
#include "runner.h"


// -----------------------------------------------------------------------------
// watchdog
// -----------------------------------------------------------------------------

constexpr uint64_t test_default_timeout_ms = 5000;

struct test_watchdog
{
    bool started;
    bool stop;
    pthread_t thread;
    pthread_mutex_t mu;
    pthread_cond_t cv;

    bool active;
    bool in_fuzz;
    uint64_t timeout_ms;
    uint64_t armed_ns;
    size_t iter;

    const char *case_name;
    const char *prog;
    enum test_fuzz_mode mode;
    uint64_t root_seed;
    uint64_t case_seed;
    size_t iters;
    const char *input_path;
    size_t input_len;
    int out_fd;
};
