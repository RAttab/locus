/* ux_test.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "utils.h"
#include "engine.h"
#include "editor.h"
#include "ui.h"
#include "ux.h"

#include <fcntl.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void ux_test_begin(void)
{
    engine_test_init(make_rect(0, 0, 1280, 800));
    ev_inject_reset();
    ux_init();
}

static void ux_test_end(void)
{
    ux_close();
    ev_inject_reset();
    engine_test_close();
}

static void ux_join_path(
        char *dst, size_t cap, const char *dir, const char *name)
{
    size_t len = path_concat(dst, cap, dir, name);
    expect_eq(len, strlen(dst) + 1);
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "ux/ux_test.c"
#include "ux/script_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(ux),
        test_suite(script),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
