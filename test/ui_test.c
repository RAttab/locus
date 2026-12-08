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
    engine_test_init(make_rect(0, 0, 1920, 1080));
    ev_inject_reset();
    ui_init();
}

static void ui_test_end(void)
{
    ui_close();
    ev_inject_reset();
    engine_test_close();
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "ui/button_test.c"
#include "ui/checkbox_test.c"
#include "ui/clipboard_test.c"
#include "ui/color_test.c"
#include "ui/dropdown_test.c"
#include "ui/file_dialog_test.c"
#include "ui/focus_test.c"
#include "ui/input_test.c"
#include "ui/label_test.c"
#include "ui/layout_test.c"
#include "ui/link_test.c"
#include "ui/list_test.c"
#include "ui/menu_test.c"
#include "ui/modal_test.c"
#include "ui/overlay_test.c"
#include "ui/panel_test.c"
#include "ui/progress_test.c"
#include "ui/scroll_test.c"
#include "ui/sep_section_test.c"
#include "ui/slider_test.c"
#include "ui/splitter_test.c"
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
        test_suite(checkbox),
        test_suite(clipboard),
        test_suite(color),
        test_suite(dropdown),
        test_suite(file_dialog),
        test_suite(focus),
        test_suite(input),
        test_suite(label),
        test_suite(layout),
        test_suite(link),
        test_suite(list),
        test_suite(menu),
        test_suite(modal),
        test_suite(overlay),
        test_suite(panel),
        test_suite(progress),
        test_suite(scroll),
        test_suite(sep_section),
        test_suite(slider),
        test_suite(splitter),
        test_suite(str),
        test_suite(style),
        test_suite(tabs),
        test_suite(tooltip),
        test_suite(tree),
        test_suite(widget),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
