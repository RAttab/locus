/* ui_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "utils.h"
#include "engine.h"
#include "editor.h"
#include "ui.h"


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void ui_test_begin(void)
{
    engine_test_init(make_dim(8, 16), make_rect(0, 0, 1920, 1080));
    ev_test_reset();
    ui_style_init();
    ui_clipboard_init();
    ui_tooltip_init();
    ui_focus_init();
}

static void ui_test_end(void)
{
    ui_focus_close();
    ui_tooltip_close();
    ui_clipboard_close();
    ev_test_reset();
    engine_test_close();
}

static struct ui_layout ui_test_layout(void)
{
    struct rect area = engine_area();
    return make_ui_layout(rect_pos(area), rect_dim(area));
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "ui/button_test.c"
#include "ui/clipboard_test.c"
#include "ui/focus_test.c"
#include "ui/input_test.c"
#include "ui/label_test.c"
#include "ui/layout_test.c"
#include "ui/link_test.c"
#include "ui/list_test.c"
#include "ui/panel_test.c"
#include "ui/scroll_test.c"
#include "ui/str_test.c"
#include "ui/style_test.c"
#include "ui/tabs_test.c"
#include "ui/tooltip_test.c"
#include "ui/tree_test.c"
#include "ui/widget_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(button),
        test_suite(clipboard),
        test_suite(focus),
        test_suite(input),
        test_suite(label),
        test_suite(layout),
        test_suite(link),
        test_suite(list),
        test_suite(panel),
        test_suite(scroll),
        test_suite(str),
        test_suite(style),
        test_suite(tabs),
        test_suite(tooltip),
        test_suite(tree),
        test_suite(widget),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
