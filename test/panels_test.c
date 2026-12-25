/* panels_test.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "utils.h"
#include "engine.h"
#include "map.h"
#include "io.h"
#include "ui.h"
#include "assets.h"
#include "session.h"
#include "chrome.h"
#include "panels.h"
#include "panels/grid_form.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// minimal mock editor view (keeps panels_test decoupled from editor module)
// -----------------------------------------------------------------------------

struct panels_mock_editor
{
    struct rect area;
};

static void panels_mock_editor_free(void *state)
{
    mem_free(state);
}

static void panels_mock_editor_sync(void *, uint32_t)
{
}

static void panels_mock_editor_event(void *state)
{
    struct panels_mock_editor *ed = state;

    if (ui_cmd_poll(chrome_cmd_edit_undo)) { session_undo(); return; }
    if (ui_cmd_poll(chrome_cmd_edit_redo) || ui_cmd_poll(chrome_cmd_edit_redo_alt)) {
        session_redo();
        return;
    }

    ui_cmd_t pick_cmd = ui_cmd_poll_scope(chrome_scope_editor_pick);
    if (pick_cmd == chrome_cmd_pick_cancel) { session_pick_cancel(); return; }
    if (pick_cmd == chrome_cmd_pick_apply)  { (void) session_pick_apply(); return; }

    ui_cmd_t cmd = ui_cmd_poll_scope(chrome_scope_editor);
    if (cmd >= chrome_cmd_tool_select && cmd <= chrome_cmd_tool_light) {
        chrome_workspace_set_tool((enum session_tool) (cmd - chrome_cmd_tool_select), false);
        return;
    }
    if (cmd >= chrome_cmd_layer_slot_1 && cmd <= chrome_cmd_layer_slot_0) {
        uint8_t slot = (uint8_t) (cmd - chrome_cmd_layer_slot_1 + 1U);
        const struct map_level *lvl = map_active_level_c(session_map());
        if (lvl) {
            for (size_t i = 0; i < lvl->layers.len; ++i) {
                if (lvl->layers.v[i].slot == slot) {
                    (void) session_set_active_layer(lvl->layers.v[i].id);
                    break;
                }
            }
        }
        return;
    }
    switch (cmd)
    {
    case chrome_cmd_view_map:         { chrome_workspace_toggle_left(chrome_view_map); return; }
    case chrome_cmd_view_scene:       { chrome_workspace_toggle_left(chrome_view_scene); return; }
    case chrome_cmd_view_history:     { chrome_workspace_toggle_left(chrome_view_history); return; }
    case chrome_cmd_history_bookmark: { chrome_show_arg(chrome_view_history, 1); return; }
    default:                      { break; }
    }

    if (ui_overlay_active()) return;
    struct pos mp = ev_mouse_pos();
    if (chrome_point_occluded(mp) || !rect_contains(ed->area, mp)) return;
    ev_foreach_button(ev) {
        if (ev->state == ev_state_down &&
            (ev->button == ev_button_left || ev->button == ev_button_right))
        {
            ui_focus_reset();
            ev_consume_button(ev);
        }
    }
}

static void panels_mock_editor_render(void *state, struct rect area)
{
    struct panels_mock_editor *ed = state;
    ed->area = area;
    session_set_canvas_rect(area);
    if (area.w <= 0 || area.h <= 0) return;
    render_layer l = render_layer_push(1);
    render_rect(l, area, (struct render_rect_opts) { .fill = ui_st.bg.well });
    render_layer_pop();
}

static struct rect panels_mock_editor_elem(void *state, struct str elem)
{
    struct panels_mock_editor *ed = state;
    if (str_empty(elem) || str_eq(elem, str_lit("panel")) || str_eq(elem, str_lit("canvas")))
        return ed->area;
    return rect_nil();
}

static void panels_mock_editor_elem_list(void *, ui_id_arr *out)
{
    arr_push(out, "canvas");
}

static void panels_mock_tool_free(void *state)
{
    ui_panel_free((struct ui_panel *) state);
}

static void panels_test_register_mock_editor(void)
{
    struct panels_mock_editor *ed = mem_alloc_t(ed);
    chrome_register(&(struct chrome_view_state) {
        .state = ed,
        .view = chrome_view_editor,
        .slots = chrome_slot_back,
        .default_back = true,
        .topics = session_topic_tool | session_topic_pick,
        .fn = {
            .free = panels_mock_editor_free,
            .sync = panels_mock_editor_sync,
            .event = panels_mock_editor_event,
            .render = panels_mock_editor_render,
            .elem = panels_mock_editor_elem,
            .elem_list = panels_mock_editor_elem_list,
        },
    });

    struct ui_panel *tool_p = chrome_drawer_alloc("Tool", ui_panel_edge_right, 240, 200, 320);
    chrome_register(&(struct chrome_view_state) {
        .state = tool_p,
        .view = chrome_view_tool,
        .slots = chrome_slot_left,
        .panel = tool_p,
        .fn = { .free = panels_mock_tool_free },
    });
}


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void panels_test_host_event(void *)
{
    chrome_event();
}

static void panels_test_host_render(void *)
{
    chrome_render();
}

static struct engine_host panels_test_host(void)
{
    return (struct engine_host) {
        .event = panels_test_host_event,
        .render = panels_test_host_render,
    };
}

static void panels_test_init_chrome(void)
{
    chrome_init((struct chrome_opts) {0});
    panels_test_register_mock_editor();
    panels_register();
    chrome_reset();
    engine_set_host(panels_test_host());
}

static void panels_test_begin_rect(struct rect area)
{
    engine_test_init(area);
    ev_inject_reset();
    panels_test_init_chrome();
}

static void panels_test_begin(void)
{
    panels_test_begin_rect(make_rect(0, 0, 1280, 800));
}

static void panels_test_end(void)
{
    engine_set_host((struct engine_host) {0});
    chrome_close();
    ev_inject_reset();
    engine_test_close();
}

static void panels_test_headless_begin(struct engine_headless_opts opts)
{
    require(expect(engine_init_headless(opts)));
    panels_test_init_chrome();
}

static void panels_test_headless_end(void)
{
    engine_set_host((struct engine_host) {0});
    chrome_close();
    engine_close();
}

static void panels_test_check_stderr(struct test_loc loc, bool ok)
{
    size_t cap = test_stderr_read(nullptr, 0);

    test_scope_push(loc, "stderr ok=%d", ok);
    if (!ok) {
        expect_gt(cap, 0U);
        test_scope_pop();
        return;
    }

    if (cap) {
        char *err_buf = mem_array_alloc_t(char, cap + 1);
        size_t err_len = test_stderr_read(err_buf, cap + 1);
        if (err_len > cap) {
            mem_free(err_buf);
            cap = err_len;
            err_buf = mem_array_alloc_t(char, cap + 1);
            err_len = test_stderr_read(err_buf, cap + 1);
        }

        struct str it = make_str(err_buf, locus_min(err_len, cap));
        struct str line = {0};
        while (str_next_line(&it, &line)) {
            expect_f((str_contains(line, str_lit("[gl:")) &&
                            str_contains(line, str_lit(":info]"))) ||
                            str_starts_with(line, str_lit("<inf> ")) ||
                            str_starts_with(line, str_lit("<wrn> ")),
                    "unexpected stderr: %.*s", (int) line.len, line.str);
        }
        mem_free(err_buf);
    }
    test_scope_pop();
}

static void panels_test_check_view_elems(enum chrome_view view, ui_id_arr *ids)
{
    arr_clear(ids);
    chrome_elem_list(view, ids);
    for (size_t i = 0; i < ids->len; ++i) {
        struct str id = make_str_cstr(ids->v[i]);
        struct rect r = chrome_elem_rect(view, id);
        expect_gt(r.w, 0);
        expect_gt(r.h, 0);
        struct pos p = {0};
        expect(chrome_elem_pos(view, id, &p));
        expect_eq(p.x, r.x + r.w / 2);
        expect_eq(p.y, r.y + r.h / 2);
    }
    expect(rect_is_nil(chrome_elem_rect(view, str_lit("__bogus_fuzz_id__"))));
}

static void panels_test_click_elem(struct test_loc loc, enum chrome_view view, const char *elem)
{
    test_scope_push(loc, "click=%s.%s", chrome_view_str(view), elem);
    struct pos p = {0};
    require(chrome_elem_pos(view, make_str_cstr(elem), &p));
    ev_inject_mouse(p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    test_scope_pop();
}

static void panels_test_press_key(uint16_t key, enum ev_mods mods)
{
    ev_inject_key(key, ev_state_down, mods);
    engine_step();
    ev_inject_key(key, ev_state_up, mods);
    engine_step();
}

static bool panels_test_rects_differ(const struct image *a, const struct image *b, struct rect r)
{
    uint32_t x0 = (uint32_t) locus_max(r.x, (unit) 0);
    uint32_t y0 = (uint32_t) locus_max(r.y, (unit) 0);
    uint32_t x1 = (uint32_t) locus_min(r.x + r.w, (unit) a->w);
    uint32_t y1 = (uint32_t) locus_min(r.y + r.h, (unit) a->h);

    for (uint32_t y = y0; y < y1; ++y) {
        for (uint32_t x = x0; x < x1; ++x) {
            struct rgba pa = *image_at((struct image *) a, x, y);
            struct rgba pb = *image_at((struct image *) b, x, y);
            if (pa.r != pb.r || pa.g != pb.g || pa.b != pb.b || pa.a != pb.a)
                return true;
        }
    }
    return false;
}

static void panels_test_check_state(struct test_loc loc)
{
    test_scope_push(loc, "panels_state");

    enum chrome_view right = chrome_slot(chrome_slot_right);
    enum chrome_view left = chrome_slot(chrome_slot_left);
    enum chrome_view back = chrome_slot(chrome_slot_back);
    expect(right == chrome_view_nil || right == chrome_view_assets);
    expect(left == chrome_view_nil || left == chrome_view_tool || left == chrome_view_map ||
           left == chrome_view_scene || left == chrome_view_history || left == chrome_view_showcase);
    expect(back == chrome_view_nil || back == chrome_view_editor || back == chrome_view_light);

    static constexpr enum chrome_view views[] = {
        chrome_view_rail, chrome_view_status, chrome_view_map,
        chrome_view_scene, chrome_view_history, chrome_view_showcase,
        chrome_view_assets, chrome_view_light, chrome_view_shortcuts,
        chrome_view_new_map, chrome_view_prefs, chrome_view_export,
    };
    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    for (size_t vi = 0; vi < array_len(views); ++vi)
        panels_test_check_view_elems(views[vi], &ids);

    if (ui_overlay_has_modal()) expect(ui_overlay_active());

    const struct ui_panel *fp = ui_focus_panel();
    if (fp) {
        expect(ui_widget_valid(&fp->w));
        expect(fp->visible);
    }

    const struct ui_widget *fe = ui_focus_element();
    if (fe) {
        expect(ui_widget_valid(fe));
        expect(ui_widget_active(fe));
        if (fe->panel) expect(fe->panel->visible);
        if (fp && fe->panel) expect_eq(fe->panel, fp);
    }

    const struct ui_widget *cap = ui_capture_widget();
    expect_eq(ui_capture_any(), (bool) (cap != nullptr));
    if (cap) {
        expect(ui_widget_valid(cap));
        expect(ui_widget_active(cap));
        if (cap->panel) {
            expect(cap->panel->visible);
            expect(!ui_overlay_blocks_panel(cap->panel));
        }
    }

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

// Defined by GLAD in src/engine.c (liblocus.a); declared directly to keep
// test/panels/ free of GL headers.
extern unsigned int (*glad_glGetError)(void);
constexpr unsigned int panels_gl_no_error = 0U;

#include "panels/assets_test.c"
#include "panels/drawers_test.c"
#include "panels/modals_test.c"
#include "panels/showcase_light_test.c"
#include "panels/prefab_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(assets),
        test_suite(prefab),
        test_suite(drawers),
        test_suite(modals),
        test_suite(showcase_light),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
