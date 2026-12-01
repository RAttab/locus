/* engine_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "utils.h"
#include "engine.h"

#include <math.h>
#include <sched.h>
#include <stdatomic.h>


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void engine_test_begin(void)
{
    engine_test_init(make_rect(0, 0, 1280, 800));
    ev_test_reset();
}

static void engine_test_end(void)
{
    ev_test_reset();
    engine_test_close();
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "engine/events_test.c"
#include "engine/fonts_test.c"
#include "engine/render_test.c"
#include "engine/threads_test.c"
#include "engine/types_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(events),
        test_suite(fonts),
        test_suite(render),
        test_suite(threads),
        test_suite(types),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
