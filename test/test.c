/* test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// state & scope
// -----------------------------------------------------------------------------

struct test_state
{
    struct test_runner_state runner;
    struct test_stderr_state err;
    struct test_assert_state asserts;
    struct test_scope_state scope;
    struct test_fuzz_state fuzz;
    struct test_watchdog watchdog;
};

static struct test_state test_ctx = {
    .err.fd = -1,
    .fuzz = {
        .root_seed = test_fuzz_default_seed,
        .timeout_ms = test_default_timeout_ms,
    },
};

static FILE *test_out(void)
{
    return test_ctx.err.out ? test_ctx.err.out : stderr;
}

void test_scope_push(struct test_loc loc, const char *fmt, ...)
{
    if (test_ctx.scope.len < test_scope_cap) {
        struct test_scope_frame *frame = &test_ctx.scope.frames[test_ctx.scope.len];
        frame->loc = loc;

        va_list args;
        va_start(args, fmt);
        vsnprintf(frame->msg, sizeof(frame->msg), fmt, args);
        va_end(args);
    }
    test_ctx.scope.len++;
}

void test_scope_pop(void)
{
    if (test_ctx.scope.len > 0) test_ctx.scope.len--;
}


// -----------------------------------------------------------------------------
// harness units
// -----------------------------------------------------------------------------

#include "fuzz.c"
#include "assert.c"
#include "stderr.c"
#include "fs.c"
#include "runner.c"
