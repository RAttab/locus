/* ui_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include <unistd.h>

#include "utils.h"
#include "engine.h"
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

static struct pos ui_test_rect_mid(struct rect r)
{
    return make_pos(r.x + r.w / 2, r.y + r.h / 2);
}

static void ui_test_overlay_click(struct rect r)
{
    ev_inject_mouse(ui_test_rect_mid(r), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
}

static void ui_test_overlay_dblclick(struct rect r)
{
    ev_inject_mouse(ui_test_rect_mid(r), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    ui_overlay_event();
    ev_inject_reset();
}

static void ui_test_overlay_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    ui_overlay_event();
}

static void ui_test_check_stderr_empty(struct test_loc loc)
{
    char err[256] = {0};
    size_t len = test_stderr_read(err, sizeof(err));
    if (len) {
        test_scope_push(loc, "unexpected stderr");
        expect_eq_f(len, 0U, "stderr: %s", err);
        test_scope_pop();
        test_stderr_clear();
    }
}

static void ui_test_check_render_flush(struct test_loc loc)
{
    test_scope_push(loc, "render_flush");
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_draw();
    render_clear();
    ui_test_check_stderr_empty(loc);
    test_scope_pop();
}

static void ui_test_check_globals(struct test_loc loc)
{
    test_scope_push(loc, "ui_globals");

    const struct ui_widget *cap = ui_capture_widget();
    if (cap) {
        expect(ui_widget_active(cap));
        expect(!ui_overlay_blocks_panel(cap->panel));
    }

    const struct ui_widget *foc = ui_focus_element();
    if (foc) {
        expect(ui_widget_active(foc));
        if (foc->panel)
            expect_eq(ui_focus_panel(), foc->panel);
    }

    const struct ui_panel *fp = ui_focus_panel();
    if (fp) {
        expect(ui_widget_valid(&fp->w));
        expect(fp->visible);
    }

    ui_test_check_stderr_empty(loc);
    test_scope_pop();
}

static void ui_test_check_teardown(struct test_loc loc)
{
    test_scope_push(loc, "ui_teardown");
    expect(!ui_capture_any());
    expect(!ui_overlay_active());
    expect(!ui_tooltip_active());
    expect_null(ui_focus_element());
    expect_null(ui_focus_panel());
    expect_eq(ui_clipboard_get().len, 0U);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    ui_test_check_stderr_empty(loc);
    test_scope_pop();
}

static void ui_test_check_measure(struct test_loc loc, const struct ui_widget *w)
{
    if (!w || !w->ops || !w->ops->measure) return;
    test_scope_push(loc, "measure");
    struct dim d0 = w->ops->measure(w, dim_nil());
    expect_ge(d0.w, 0);
    expect_ge(d0.h, 0);
    struct dim d1 = w->ops->measure(w, make_dim(320, 240));
    expect_ge(d1.w, 0);
    expect_ge(d1.h, 0);
    test_scope_pop();
}

static void ui_test_check_scroll(const struct ui_scroll *sc)
{
    expect_ge(sc->x.off, 0);
    expect_ge(sc->y.off, 0);
    expect_le(sc->x.off, ui_scroll_max_x(sc));
    expect_le(sc->y.off, ui_scroll_max_y(sc));
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "ui/button_test.c"
#include "ui/checkbox_test.c"
#include "ui/clipboard_test.c"
#include "ui/cmd_test.c"
#include "ui/color_test.c"
#include "ui/dialog_test.c"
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
#include "ui/table_test.c"
#include "ui/tabs_test.c"
#include "ui/tile_grid_test.c"
#include "ui/tooltip_test.c"
#include "ui/tree_test.c"
#include "ui/widget_test.c"
#include "ui/widgets_fuzz_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(button),
        test_suite(checkbox),
        test_suite(clipboard),
        test_suite(cmd),
        test_suite(color),
        test_suite(dialog),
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
        test_suite(table),
        test_suite(tabs),
        test_suite(tile_grid),
        test_suite(tooltip),
        test_suite(tree),
        test_suite(widget),
        test_suite(widgets_fuzz),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
