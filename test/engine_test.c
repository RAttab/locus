/* engine_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

// White-box unity include strictly limited to engine so tests can inspect
// static renderer/event/loop state without polluting production headers.
#include "engine.c"

#include <float.h>
#include <math.h>
#include <sched.h>


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void engine_test_begin(void)
{
    engine_test_init(make_rect(0, 0, 1280, 800));
    ev_inject_reset();
}

static void engine_test_end(void)
{
    ev_inject_reset();
    engine_test_close();
}

static void test_set_window(
        struct dim win_dim, struct dim viewport, struct engine_scale scale)
{
    assert(engine.init && !engine.window);
    engine_apply_metrics(win_dim, viewport, scale);
}

static bool test_take_redraw(void)
{
    return atomic_exchange_explicit(&engine.wake.redraw, false, memory_order_acq_rel);
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "engine/events_test.c"
#include "engine/fonts_test.c"
#include "engine/headless_test.c"
#include "engine/light_test.c"
#include "engine/render_test.c"
#include "engine/textures_test.c"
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
        test_suite(headless),
        test_suite(light),
        test_suite(render),
        test_suite(textures),
        test_suite(threads),
        test_suite(types),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
