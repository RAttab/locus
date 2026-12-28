/* editor_test.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "utils.h"
#include "engine.h"
#include "map.h"
#include "ui.h"
#include "assets.h"
#include "session.h"
#include "chrome.h"
#include "panels.h"
#include "editor.h"
#include "editor/text_edit.h"
#include "editor/curve.h"
#include "editor/palette_ui.h"
#include "editor/render.h"
#include "editor/internal.h"


// Defined by GLAD in src/engine.c (liblocus.a); declared directly to keep
// test/editor_test.c free of GL headers.
extern unsigned int (*glad_glGetError)(void);
constexpr unsigned int editor_gl_no_error = 0U;


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void editor_test_host_event(void *)
{
    chrome_event();
}

static void editor_test_host_render(void *)
{
    chrome_render();
}

static struct engine_host editor_test_host(void)
{
    return (struct engine_host) {
        .event = editor_test_host_event,
        .render = editor_test_host_render,
    };
}

static void editor_test_begin(void)
{
    engine_test_init(make_rect(0, 0, 1280, 800));
    ev_inject_reset();
    chrome_init((struct chrome_opts) {0});
    editor_register();
    chrome_reset();
    engine_set_host(editor_test_host());
}

static void editor_test_end(void)
{
    engine_set_host((struct engine_host) {0});
    chrome_close();
    ev_inject_reset();
    engine_test_close();
}

static void editor_test_headless_begin(struct engine_headless_opts opts)
{
    require(expect(engine_init_headless(opts)));
    chrome_init((struct chrome_opts) {0});
    editor_register();
    chrome_reset();
    engine_set_host(editor_test_host());
}

static void editor_test_headless_end(void)
{
    engine_set_host((struct engine_host) {0});
    chrome_close();
    engine_close();
}

static void editor_test_press_key(uint16_t key, enum ev_mods mods)
{
    ev_inject_key(key, ev_state_down, mods);
    engine_step();
    ev_inject_key(key, ev_state_up, mods);
    engine_step();
}

static void editor_scroll_at(struct pos p, double dy, enum ev_mods mods)
{
    ev_inject_mouse(p, true);
    ev_inject_mods(mods);
    ev_inject_scroll(0.0, dy);
    engine_step();
    ev_inject_mods(ev_mods_nil);
}

static void editor_drag_at(
        enum ev_button_code btn, struct pos a, struct pos b, enum ev_mods mods)
{
    ev_inject_mouse(a, true);
    ev_inject_button(btn, ev_state_down, mods);
    engine_step();
    ev_inject_mouse(b, true);
    engine_step();
    ev_inject_button(btn, ev_state_up, mods);
    engine_step();
}

static bool editor_rects_differ(const struct image *a, const struct image *b, struct rect r)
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

static void editor_test_check_stderr(struct test_loc loc)
{
    size_t cap = test_stderr_read(nullptr, 0);
    if (!cap) return;

    test_scope_push(loc, "stderr");
    char *err_buf = mem_array_alloc_t(char, cap + 1);
    size_t err_len = test_stderr_read(err_buf, cap + 1);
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
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// camera pan, zoom, ruler & status toggles
// -----------------------------------------------------------------------------

struct editor_wheel_tool
{
    uint32_t wheel_calls;
    double wheel_sum;
};

static struct editor_wheel_tool *editor_wheel_spy = nullptr;

static void *editor_wheel_tool_init(enum session_tool)
{
    struct editor_wheel_tool *t = mem_alloc_t(t);
    editor_wheel_spy = t;
    return t;
}

static void editor_wheel_tool_free(void *ctx)
{
    if (editor_wheel_spy == ctx) editor_wheel_spy = nullptr;
    mem_free(ctx);
}

static void editor_wheel_tool_canvas_event(void *ctx, struct rect area)
{
    struct editor_wheel_tool *t = ctx;
    struct pos mp = ev_mouse_pos();
    if (ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area, mp))
        return;

    ev_foreach_scroll(ev) {
        if (!ev_mods_eq(ev->mods, ev_mods_nil)) continue;
        t->wheel_calls++;
        t->wheel_sum += ev->dy;
        ev_consume_scroll(ev);
    }
}

static const struct editor_tool_ops editor_wheel_tool_ops = {
    .init = editor_wheel_tool_init,
    .free = editor_wheel_tool_free,
    .canvas = { .event = editor_wheel_tool_canvas_event },
};

static void t_editor_camera_pan_and_zoom(void)
{
    editor_test_begin();
    engine_step();

    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(canvas.x + canvas.w / 2, canvas.y + canvas.h / 2);
    double z0 = session_zoom();
    expect_near(z0, 0.75, 1e-9);

    ev_inject_mouse(mid, true);
    engine_step();
    bool in_canvas = false;
    struct pt w0 = session_cursor_world(&in_canvas);
    expect(in_canvas);

    // Short right-click (<= 4px drag) does NOT pan.
    editor_drag_at(ev_button_right, mid, make_pos(mid.x + 4, mid.y), ev_mods_nil);
    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w_short = session_cursor_world(&in_canvas);
    expect_near(w_short.x, w0.x, 1e-9);
    expect_near(w_short.y, w0.y, 1e-9);

    // Middle-click / middle-drag does NOT pan.
    editor_drag_at(ev_button_middle, mid, make_pos(mid.x + 80, mid.y + 40), ev_mods_nil);
    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w_mid = session_cursor_world(&in_canvas);
    expect_near(w_mid.x, w0.x, 1e-9);
    expect_near(w_mid.y, w0.y, 1e-9);

    // Right-drag > 4px pans camera by (-dx/s, -dy/s).
    editor_drag_at(ev_button_right, mid, make_pos(mid.x + 48, mid.y + 24), ev_mods_nil);
    ev_inject_mouse(mid, true);
    engine_step();
    double s = z0 * 64.0;
    struct pt w_rpan = session_cursor_world(&in_canvas);
    expect_near(w_rpan.x, w0.x - 48.0 / s, 1e-9);
    expect_near(w_rpan.y, w0.y - 24.0 / s, 1e-9);

    // Space + Left-drag pans camera.
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    engine_step();
    editor_drag_at(ev_button_left, mid, make_pos(mid.x - 48, mid.y - 24), ev_mods_nil);
    ev_inject_key(ev_key_space, ev_state_up, ev_mods_nil);
    engine_step();
    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w_span = session_cursor_world(&in_canvas);
    expect_near(w_span.x, w0.x, 1e-9);
    expect_near(w_span.y, w0.y, 1e-9);

    // Unconsumed bare wheel zooms on canvas across tools; a tool consuming bare wheel
    // handles it directly without zooming while Ctrl+Wheel still zooms to cursor.
    struct pos pivot = make_pos(mid.x + 120, mid.y - 60);
    chrome_workspace_set_tool(session_tool_select, false);
    session_set_zoom(1.0);
    editor_scroll_at(pivot, 1.0, ev_mods_nil);
    expect_gt(session_zoom(), 1.0);

    editor_wheel_spy = nullptr;
    editor_set_tool_ops(session_tool_brush, &editor_wheel_tool_ops);
    chrome_workspace_set_tool(session_tool_brush, false);
    require_not_null(editor_wheel_spy);

    session_set_zoom(1.0);
    editor_scroll_at(pivot, 1.5, ev_mods_nil);
    expect_near(session_zoom(), 1.0, 1e-9);
    expect_eq(editor_wheel_spy->wheel_calls, 1U);
    expect_near(editor_wheel_spy->wheel_sum, 1.5, 1e-9);

    ev_inject_mouse(pivot, true);
    engine_step();
    struct pt pivot_world_before = session_cursor_world(nullptr);
    editor_scroll_at(pivot, 2.0, ev_mods_ctrl);
    expect_gt(session_zoom(), 1.0);
    expect_eq(editor_wheel_spy->wheel_calls, 1U);
    struct pt pivot_world_after = session_cursor_world(nullptr);
    expect_near(pivot_world_after.x, pivot_world_before.x, 1e-6);
    expect_near(pivot_world_after.y, pivot_world_before.y, 1e-6);

    editor_set_tool_ops(session_tool_brush, nullptr);

    // Keyboard shortcuts: '=', '-', Ctrl+0 (fit), Ctrl+1 (100%).
    chrome_workspace_set_tool(session_tool_select, false);
    session_set_zoom(1.0);
    editor_test_press_key('=', ev_mods_nil);
    double z_in = session_zoom();
    expect_gt(z_in, 1.0);
    editor_test_press_key('-', ev_mods_nil);
    expect_near(session_zoom(), 1.0, 1e-9);

    editor_test_press_key('0', ev_mods_ctrl);
    double z_fit = session_zoom();
    expect_lt(z_fit, 1.0);

    editor_test_press_key('1', ev_mods_ctrl);
    expect_near(session_zoom(), 1.0, 1e-9);

    // Cursor cell and center_on helpers.
    session_center_on(make_pt(4.5, 6.5));
    ev_inject_mouse(mid, true);
    engine_step();
    struct map_cell cell = session_cursor_cell(&in_canvas);
    expect(in_canvas);
    expect_eq(cell.col, 4);
    expect_eq(cell.row, 6);

    editor_test_end();
}

static void t_editor_ruler_toggles_and_slots(void)
{
    editor_test_begin();
    engine_step();

    expect(session_snap());
    editor_test_press_key(';', ev_mods_nil);
    expect(!session_snap());
    editor_test_press_key(';', ev_mods_nil);
    expect(session_snap());

    expect(session_grid());
    editor_test_press_key('g', ev_mods_nil);
    expect(!session_grid());
    editor_test_press_key('g', ev_mods_nil);
    expect(session_grid());

    expect(!session_lighting());
    editor_test_press_key('l', ev_mods_shift);
    expect(session_lighting());
    editor_test_press_key('l', ev_mods_shift);
    expect(!session_lighting());

    expect(!session_coords_on_cursor());
    editor_test_press_key('c', ev_mods_shift);
    expect(session_coords_on_cursor());
    editor_test_press_key('c', ev_mods_shift);
    expect(!session_coords_on_cursor());

    expect(!session_highlight_active());
    editor_test_press_key('h', ev_mods_shift);
    expect(session_highlight_active());
    editor_test_press_key('h', ev_mods_shift);
    expect(!session_highlight_active());

    // Ruler toggle pushes editor.ruler scope; drag consumes left button; Esc exits Ruler.
    expect(!session_ruler());
    expect(!ui_scope_is_active(chrome_scope_editor_ruler));
    editor_test_press_key('u', ev_mods_nil);
    expect(session_ruler());
    expect(ui_scope_is_active(chrome_scope_editor_ruler));

    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos p0 = make_pos(canvas.x + 120, canvas.y + 120);
    struct pos p1 = make_pos(canvas.x + 260, canvas.y + 200);
    ev_inject_mouse(p0, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_shift);
    engine_step();
    expect_null(ev_next_button(nullptr));
    ev_inject_mouse(p1, true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_shift);
    engine_step();
    expect_null(ev_next_button(nullptr));

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!session_ruler());
    expect(!ui_scope_is_active(chrome_scope_editor_ruler));

    // Alt+1..4 activate matching layer slots on active level.
    const struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    require_not_null(lvl);
    for (uint8_t s = 1; s <= 4; ++s) {
        map_id owner = map_id_nil;
        for (size_t i = 0; i < lvl->layers.len; ++i) {
            if (lvl->layers.v[i].slot == s) { owner = lvl->layers.v[i].id; break; }
        }
        if (!owner) continue;
        editor_test_press_key((uint16_t) ('0' + s), ev_mods_alt);
        expect_eq(lvl->active_layer, owner);
    }

    // PgUp / PgDn step active level up and down (clamped at bounds).
    map_id lvl0 = m->active_level;
    map_id lvl1 = session_add_level(str_lit("Floor 2"), 1);
    map_id lvl2 = session_add_level(str_lit("Roof"), 2);
    require(expect_ne(lvl1, map_id_nil));
    require(expect_ne(lvl2, map_id_nil));
    expect(session_set_active_level(lvl0));

    editor_test_press_key(ev_key_page_down, ev_mods_nil);
    expect_eq(m->active_level, lvl0);
    editor_test_press_key(ev_key_page_up, ev_mods_nil);
    expect_eq(m->active_level, lvl1);
    editor_test_press_key(ev_key_page_up, ev_mods_nil);
    expect_eq(m->active_level, lvl2);
    editor_test_press_key(ev_key_page_up, ev_mods_nil);
    expect_eq(m->active_level, lvl2);
    editor_test_press_key(ev_key_page_down, ev_mods_nil);
    expect_eq(m->active_level, lvl1);
    editor_test_press_key(ev_key_page_down, ev_mods_nil);
    expect_eq(m->active_level, lvl0);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// headless GL render smoke test
// -----------------------------------------------------------------------------

static void t_editor_headless_render_smoke(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_editor_smoke_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    char sub[PATH_MAX] = {0}, png_path[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    test_join_path(sub, sizeof(sub), root, "textures/terrain");
    test_join_path(png_path, sizeof(png_path), sub, "cobble_floor.png");
    require(dir_create_all(make_str_cstr(sub)));

    locus_cleanup(image_free) struct image tile = image_new(32, 32);
    for (size_t i = 0; i < 32U * 32U; ++i)
        tile.px[i] = make_rgba(120, 140, 110, 255);
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &tile, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);
    test_write_file(test_loc_here(), png_path, png.data, png.len);

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    asset_id id_floor = assets_uri_id(str_lit("fs:default/textures/terrain/cobble_floor.png"));
    for (int i = 0; i < 200; ++i) {
        (void) assets_db_poll(db);
        (void) assets_db_thumb_get(db, id_floor, 1U);
        engine_step();
        if (assets_db_progress(db).thumbs.total == 0 &&
            assets_db_thumb_get(db, id_floor, 1U).tex != 0U)
        {
            break;
        }
        sys_sleep_until(sys_now() + 2U * sys_msec);
    }
    require(expect_ne(assets_db_thumb_get(db, id_floor, 1U).tex, 0U));

    struct map *m = session_map();
    require_not_null(m);
    map_id lvl1 = m->levels.v[0].id;
    expect(session_set_level_bg(
            lvl1, str_lit("fs:default/textures/terrain/cobble_floor.png"),
            128, 128, 1.0, rgba_white(), false, 0));
    session_zoom_fit();
    engine_step();

    locus_cleanup(image_free) struct image img_sq_bg = engine_capture();
    require(!image_is_nil(img_sq_bg));
    expect_eq(glad_glGetError(), editor_gl_no_error);

    static const enum map_grid_kind kinds[] = {
        map_grid_square, map_grid_hex_pointy, map_grid_hex_flat,
    };
    static const enum map_grid_line lines[] = {
        map_grid_line_solid, map_grid_line_dashed,
        map_grid_line_crosshair, map_grid_line_dots,
    };
    for (size_t ki = 0; ki < array_len(kinds); ++ki) {
        for (size_t li = 0; li < array_len(lines); ++li) {
            struct map_grid g = m->grid;
            g.kind = kinds[ki];
            g.line = lines[li];
            expect(session_set_grid_props(&g, 0));
            engine_step();
            expect_eq(glad_glGetError(), editor_gl_no_error);
        }
    }

    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect(session_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), false, 0));
    engine_step();
    locus_cleanup(image_free) struct image img_no_blur = engine_capture();

    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    session_set_grid(false);
    engine_step();
    locus_cleanup(image_free) struct image img_no_grid = engine_capture();
    session_set_grid(true);

    unit fit_h = (canvas.h * 9) / 10;
    unit fit_w = (fit_h * 2) / 3;
    struct rect fit_r = make_rect(
            canvas.x + (canvas.w - fit_w) / 2,
            canvas.y + (canvas.h - fit_h) / 2,
            fit_w, fit_h);
    struct rect bot_strip = make_rect(
            fit_r.x + fit_r.w / 4, fit_r.y + fit_r.h - 24,
            fit_r.w / 2, 16);
    struct rect right_strip = make_rect(
            fit_r.x + fit_r.w - 24, fit_r.y + fit_r.h / 4,
            16, fit_r.h / 2);

    struct map_grid g_hex = m->grid;
    g_hex.kind = map_grid_hex_pointy;
    g_hex.line = map_grid_line_solid;
    expect(session_set_grid_props(&g_hex, 0));
    engine_step();
    locus_cleanup(image_free) struct image img_hex_p = engine_capture();
    expect(editor_rects_differ(&img_no_grid, &img_hex_p, bot_strip));

    g_hex.kind = map_grid_hex_flat;
    expect(session_set_grid_props(&g_hex, 0));
    engine_step();
    locus_cleanup(image_free) struct image img_hex_f = engine_capture();
    expect(editor_rects_differ(&img_no_grid, &img_hex_f, right_strip));

    expect(session_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));
    engine_step();
    locus_cleanup(image_free) struct image img_blur = engine_capture();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    expect(editor_rects_differ(&img_no_blur, &img_blur, canvas));

    session_set_coords_on_cursor(true);
    session_set_highlight_active(true);
    session_set_ruler(true);
    ev_inject_mouse(make_pos(canvas.x + 420, canvas.y + 300), true);
    engine_step();
    locus_cleanup(image_free) struct image img_ruler_clean = engine_capture();

    editor_drag_at(
            ev_button_left,
            make_pos(canvas.x + 200, canvas.y + 180),
            make_pos(canvas.x + 420, canvas.y + 300),
            ev_mods_shift);
    locus_cleanup(image_free) struct image img_overlays = engine_capture();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    expect(editor_rects_differ(&img_blur, &img_overlays, canvas));
    expect(editor_rects_differ(&img_ruler_clean, &img_overlays, canvas));

    // Turning ruler off clears ruler_drag.has_measure so re-enabling does not redraw old measure.
    session_set_ruler(false);
    engine_step();
    session_set_ruler(true);
    engine_step();
    locus_cleanup(image_free) struct image img_ruler_cleared = engine_capture();
    expect(!editor_rects_differ(&img_ruler_clean, &img_ruler_cleared, canvas));

    session_set_coords_on_cursor(false);
    session_set_zoom(1.0);
    engine_step();
    unit cx = canvas.x + canvas.w / 2, cy = canvas.y + canvas.h / 2;
    editor_drag_at(
            ev_button_left,
            make_pos(cx + 1, cy + 1),
            make_pos(cx + 121, cy + 81),
            ev_mods_shift);
    locus_cleanup(image_free) struct image img_snap1 = engine_capture();
    editor_drag_at(
            ev_button_left,
            make_pos(cx + 2, cy + 2),
            make_pos(cx + 122, cy + 82),
            ev_mods_shift);
    locus_cleanup(image_free) struct image img_snap2 = engine_capture();
    expect(!editor_rects_differ(&img_snap1, &img_snap2, canvas));

    editor_drag_at(
            ev_button_left,
            make_pos(cx + 6, cy + 6),
            make_pos(cx + 126, cy + 86),
            ev_mods_nil);
    locus_cleanup(image_free) struct image img_free = engine_capture();
    expect(editor_rects_differ(&img_snap1, &img_free, canvas));

    struct map_grid extreme_g = m->grid;
    expect(session_set_level_bg(
            lvl1, str_lit("fs:default/textures/terrain/cobble_floor.png"),
            128, 128, 1e308, rgba_white(), false, 0));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    expect(session_set_level_bg(
            lvl1, str_lit("fs:default/textures/terrain/cobble_floor.png"),
            128, 128, 1.0, rgba_white(), false, 0));

    extreme_g.cell.in = 1e-308;
    expect(session_set_grid_props(&extreme_g, 0));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    expect(session_set_level_bg(
            lvl1, str_lit("fs:default/textures/terrain/cobble_floor.png"),
            128, 128, 1e308, rgba_white(), false, 0));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}


// -----------------------------------------------------------------------------
// tool_ops vtable, tool_panel subtree toggling & Ctrl+B bookmark hook
// -----------------------------------------------------------------------------

struct editor_test_tool_spy
{
    enum session_tool tool;
    uint32_t init_cnt;
    uint32_t free_cnt;
    uint32_t enter_cnt;
    uint32_t exit_cnt;
    uint32_t build_cnt;
    uint32_t sync_cnt;
    uint32_t clear_inspect_cnt;
    uint32_t sync_dirty_last;
    uint32_t panel_event_cnt;
    uint32_t canvas_event_cnt;
    uint32_t canvas_render_cnt;
    uint32_t btn_clicks;
    bool set_cursor;
    enum engine_cursor cursor;
    struct ui_layout_tree layout;
    struct ui_button btn;
    struct ui_label custom_lbl;
    struct ui_color tint;
};

static struct editor_test_tool_spy *editor_spy_wall = nullptr;
static struct editor_test_tool_spy *editor_spy_area = nullptr;

static void *editor_spy_init(enum session_tool tool)
{
    struct editor_test_tool_spy *s = mem_alloc_t(s);
    s->tool = tool;
    s->init_cnt = 1;
    s->btn = ui_button(.text = "Spy Action", .id = "spy_btn");
    s->custom_lbl = ui_label(.str = ui_str_c("Custom"), .id = "custom_lbl");
    s->tint = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .id = "tint");
    ui_layout_tree_init(&s->layout, nullptr);
    ui_layout_build_tree(&s->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_item(&s->btn);
            ui_item(&s->custom_lbl);
            ui_item(&s->tint);
        }
    }
    if (tool == session_tool_wall) editor_spy_wall = s;
    else if (tool == session_tool_area) editor_spy_area = s;
    return s;
}

static void editor_spy_free(void *state)
{
    struct editor_test_tool_spy *s = state;
    if (!s) return;
    s->free_cnt++;
    ui_layout_free_widgets(&s->layout);
    ui_layout_tree_free(&s->layout);
    if (editor_spy_wall == s) editor_spy_wall = nullptr;
    if (editor_spy_area == s) editor_spy_area = nullptr;
    mem_free(s);
}

static void editor_spy_enter(void *state)
{
    ((struct editor_test_tool_spy *) state)->enter_cnt++;
}

static void editor_spy_exit(void *state)
{
    ((struct editor_test_tool_spy *) state)->exit_cnt++;
}

static struct ui_layout_tree *editor_spy_layout(void *state)
{
    struct editor_test_tool_spy *s = state;
    s->build_cnt++;
    return &s->layout;
}

static void editor_spy_sync(void *state, uint32_t dirty)
{
    struct editor_test_tool_spy *s = state;
    s->sync_cnt++;
    s->sync_dirty_last = dirty;
}

static void editor_spy_panel_event(void *state)
{
    struct editor_test_tool_spy *s = state;
    s->panel_event_cnt++;
    if (ui_button_event(&s->btn)) s->btn_clicks++;
    (void) ui_color_event(&s->tint);
}

static struct rect editor_spy_panel_elem(void *state, struct str elem)
{
    struct editor_test_tool_spy *s = state;
    if (str_eq(elem, str_lit("virtual_gizmo")))
        return make_rect(10, 20, 30, 40);
    (void) s;
    return rect_nil();
}

static void editor_spy_panel_elem_list(void *, ui_id_arr *out)
{
    arr_push(out, "virtual_gizmo");
}

static void editor_spy_canvas_event(void *state, struct rect area)
{
    struct editor_test_tool_spy *s = state;
    s->canvas_event_cnt++;
    if (s->set_cursor && rect_contains(area, ev_mouse_pos()) &&
        !chrome_point_occluded(ev_mouse_pos()))
    {
        engine_set_cursor(s->cursor);
    }
}

static void editor_spy_canvas_render(void *state, render_layer base, struct rect area)
{
    ((struct editor_test_tool_spy *) state)->canvas_render_cnt++;
    if (area.w > 20 && area.h > 20)
        render_rect(base, make_rect(area.x + 8, area.y + 8, 8, 8),
                (struct render_rect_opts) { .fill = rgba_white() });
}

static void editor_spy_set_inspect(void *state, const map_id *, size_t len)
{
    struct editor_test_tool_spy *s = state;
    if (len == 0) s->clear_inspect_cnt++;
}

static const struct editor_tool_ops editor_spy_wall_ops = {
    .topics = session_topic_layers,
    .init = editor_spy_init,
    .free = editor_spy_free,
    .enter = editor_spy_enter,
    .exit = editor_spy_exit,
    .layout = editor_spy_layout,
    .sync = editor_spy_sync,
    .panel = {
        .event = editor_spy_panel_event,
        .elem = editor_spy_panel_elem,
        .elem_list = editor_spy_panel_elem_list,
    },
    .canvas = {
        .event = editor_spy_canvas_event,
        .render = editor_spy_canvas_render,
    },
    .set_inspect = editor_spy_set_inspect,
};

static const struct editor_tool_ops editor_spy_area_ops = {
    .topics = session_topic_levels,
    .init = editor_spy_init,
    .free = editor_spy_free,
    .enter = editor_spy_enter,
    .exit = editor_spy_exit,
    .layout = editor_spy_layout,
    .sync = editor_spy_sync,
    .panel = { .event = editor_spy_panel_event },
};

struct editor_mock_history
{
    uint32_t show_count;
    uint64_t last_arg;
    struct ui_modal modal;
    struct ui_input input;
};

static void editor_mock_hist_free(void *state)
{
    struct editor_mock_history *h = state;
    ui_modal_free(&h->modal);
    mem_free(h);
}

static void editor_mock_hist_show_arg(void *state, uint64_t arg)
{
    struct editor_mock_history *h = state;
    h->show_count++;
    h->last_arg = arg;
    ui_input_focus(&h->input);
}

static const struct ui_modal_ops editor_mock_hist_modal_ops = {0};

static void t_editor_tool_ops_and_tool_panel(void)
{
    editor_spy_wall = nullptr;
    editor_spy_area = nullptr;

    engine_test_init(make_rect(0, 0, 1280, 800));
    ev_inject_reset();
    chrome_init((struct chrome_opts) {0});

    // Register custom wall tool ops before editor_register() AND replace area tool ops afterward.
    editor_set_tool_ops(session_tool_wall, &editor_spy_wall_ops);
    editor_register();

    struct editor_mock_history *mh = mem_alloc_t(mh);
    mh->modal = ui_modal(
            .title = "Mock Hist", .id = "modal", .size = make_dim(240, 140),
            .closable = true, .ops = &editor_mock_hist_modal_ops);
    mh->input = ui_input(.id = "bm_in");
    ui_layout_build(ui_modal_panel(&mh->modal)) { ui_item(&mh->input); }
    chrome_register(&(struct chrome_view_state) {
        .state = mh,
        .view = chrome_view_history,
        .modal = &mh->modal,
        .fn = { .free = editor_mock_hist_free, .show_arg = editor_mock_hist_show_arg },
    });

    chrome_reset();
    engine_set_host(editor_test_host());
    engine_step();

    require_not_null(editor_spy_wall);
    expect_eq(editor_spy_wall->init_cnt, 1U);
    expect_eq(editor_spy_wall->build_cnt, 1U);
    expect_eq(editor_spy_wall->enter_cnt, 0U);
    expect_eq(editor_spy_wall->exit_cnt, 0U);

    // Swap Area ops live after editor_register() -> builds Area's slot cleanly.
    editor_set_tool_ops(session_tool_area, &editor_spy_area_ops);
    require_not_null(editor_spy_area);
    expect_eq(editor_spy_area->init_cnt, 1U);
    expect_eq(editor_spy_area->build_cnt, 1U);

    // Default tool Select opens tool drawer with Select widgets; Wall subtree is hidden.
    chrome_show_slot(chrome_view_tool, chrome_slot_left);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select_tree"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.spy_btn"))));

    // Clicking Wall rail button enters wall tool, switches active tool subtree, and keeps build_cnt == 1.
    chrome_workspace_set_tool(session_tool_wall, true);
    engine_step();
    expect_eq(session_tool(), session_tool_wall);
    expect_eq(editor_spy_wall->enter_cnt, 1U);
    expect_eq(editor_spy_wall->build_cnt, 1U);
    expect_gt(editor_spy_wall->canvas_event_cnt, 0U);
    expect_gt(editor_spy_wall->canvas_render_cnt, 0U);
    expect_gt(editor_spy_wall->panel_event_cnt, 0U);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.select_tree"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("spy_btn"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.spy_btn"))));
    expect(rect_eq(
            chrome_elem_rect(chrome_view_tool, str_lit("tint.swatch")),
            chrome_elem_rect(chrome_view_tool, str_lit("wall.tint.swatch"))));

    // Unprefixed .swatch / .popover lookup works on tool color pickers.
    struct pos sw_pos = {0};
    require(chrome_elem_pos(chrome_view_tool, str_lit("tint.swatch"), &sw_pos));
    ev_inject_mouse(sw_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(ui_color_is_open(&editor_spy_wall->tint));
    expect(rect_eq(
            chrome_elem_rect(chrome_view_tool, str_lit("tint.popover")),
            ui_color_popover_rect()));
    expect(rect_eq(
            chrome_elem_rect(chrome_view_tool, str_lit("wall.tint.popover")),
            ui_color_popover_rect()));
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_color_is_open(nullptr));

    // Tool-provided custom cursor in canvas_event is preserved on unoccluded canvas.
    struct rect ed_canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos ed_mid = make_pos(ed_canvas.x + ed_canvas.w / 2, ed_canvas.y + ed_canvas.h / 2);
    editor_spy_wall->set_cursor = true;
    editor_spy_wall->cursor = engine_cursor_ibeam;
    ev_inject_mouse(ed_mid, true);
    engine_step();
    expect_eq(engine_test_cursor(), engine_cursor_ibeam);
    editor_spy_wall->set_cursor = false;
    engine_step();
    expect_eq(engine_test_cursor(), engine_cursor_arrow);

    // Tool-provided virtual panel_elem and panel_elem_list dispatch ONLY for active tool.
    struct rect vg = chrome_elem_rect(chrome_view_tool, str_lit("virtual_gizmo"));
    expect_eq(vg.x, 10);
    expect_eq(vg.w, 30);
    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    chrome_elem_list(chrome_view_tool, &ids);
    bool found_vg = false;
    for (size_t i = 0; i < ids.len; ++i) {
        if (strcmp(ids.v[i], "virtual_gizmo") == 0) found_vg = true;
    }
    expect(found_vg);

    // Click spy_btn inside chrome_view_tool -> active tool handles panel_event.
    struct pos btn_pos = {0};
    require(chrome_elem_pos(chrome_view_tool, str_lit("spy_btn"), &btn_pos));
    ev_inject_mouse(btn_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(editor_spy_wall->btn_clicks, 1U);

    // Topic filtering: emitting session_topic_levels does NOT sync wall (topics = layers),
    // whereas emitting session_topic_layers DOES sync wall!
    uint32_t wall_sync0 = editor_spy_wall->sync_cnt;
    session_emit(session_topic_levels);
    engine_step();
    expect_eq(editor_spy_wall->sync_cnt, wall_sync0);

    session_emit(session_topic_layers);
    engine_step();
    expect_eq(editor_spy_wall->sync_cnt, wall_sync0 + 1U);
    expect(editor_spy_wall->sync_dirty_last & session_topic_layers);

    // Switching tool to Area exits Wall, enters Area, toggles subtrees without rebuild,
    // and respects Area's topics = session_topic_levels.
    chrome_workspace_set_tool(session_tool_area, false);
    engine_step();
    expect_eq(editor_spy_wall->exit_cnt, 1U);
    expect_eq(editor_spy_area->enter_cnt, 1U);
    expect_eq(editor_spy_area->build_cnt, 1U);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.spy_btn"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("wall.spy_btn"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("virtual_gizmo"))));

    uint32_t area_sync0 = editor_spy_area->sync_cnt;
    session_emit(session_topic_layers);
    engine_step();
    expect_eq(editor_spy_area->sync_cnt, area_sync0);
    session_emit(session_topic_levels);
    engine_step();
    expect_eq(editor_spy_area->sync_cnt, area_sync0 + 1U);

    // Ctrl+B on canvas emits chrome_show_arg(chrome_view_history, 1) without coupling editor -> panels!
    editor_test_press_key('b', ev_mods_ctrl);
    engine_step();
    expect_eq(mh->show_count, 1U);
    expect_eq(mh->last_arg, 1);
    expect(ui_focus_is_text_input());
    editor_test_press_key(ev_key_escape, ev_mods_nil);

    // Hiding chrome_view_editor calls exit() on active tool; showing calls enter().
    chrome_hide(chrome_view_editor);
    expect_eq(editor_spy_area->exit_cnt, 1U);
    chrome_show(chrome_view_editor);
    expect_eq(editor_spy_area->enter_cnt, 2U);

    // Hiding chrome_view_tool + switching tools clears inspection via editor_sync_active_tool().
    chrome_workspace_set_tool(session_tool_wall, false);
    engine_step();
    chrome_hide(chrome_view_tool);
    engine_step();
    uint32_t clr_before = editor_spy_wall->clear_inspect_cnt;
    chrome_workspace_set_tool(session_tool_select, false);
    chrome_sync_view(chrome_view_editor);
    expect_eq(editor_spy_wall->clear_inspect_cnt, clr_before + 1U);
    chrome_workspace_set_tool(session_tool_wall, false);
    chrome_sync_view(chrome_view_editor);
    expect_eq(editor_spy_wall->clear_inspect_cnt, clr_before + 2U);
    chrome_workspace_set_tool(session_tool_area, true);
    engine_step();

    // Clearing area ops back to nullptr restores built-in stub cleanly without leaks.
    editor_set_tool_ops(session_tool_area, nullptr);
    engine_step();
    expect_null(editor_spy_area);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("tool_name"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("area.tool_shortcut"))));

    editor_test_end();
    expect_null(editor_spy_wall);
    expect_null(editor_spy_area);
}

static void t_editor_focus_and_space_pan(void)
{
    editor_test_begin();

    // Register a tiny mock modal so we can verify Space+Drag release during modal doesn't stick.
    struct ui_modal m = ui_modal(.title = "Stub", .id = "modal", .size = make_dim(180, 120),
            .closable = true, .ops = &editor_mock_hist_modal_ops);
    chrome_register(&(struct chrome_view_state) {
        .state = nullptr, .view = chrome_view_new_map, .modal = &m,
    });

    engine_step();
    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(canvas.x + canvas.w / 2, canvas.y + canvas.h / 2);

    // Space + Left-drag pans while chrome_view_tool is open & unfocused.
    chrome_workspace_set_tool(session_tool_wall, true);
    engine_step();
    expect_null(ui_focus_panel());

    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w0 = session_cursor_world(nullptr);
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    engine_step();
    editor_drag_at(ev_button_left, mid, make_pos(mid.x + 48, mid.y), ev_mods_nil);
    ev_inject_key(ev_key_space, ev_state_up, ev_mods_nil);
    engine_step();
    ev_inject_mouse(mid, true);
    engine_step();
    expect_lt(session_cursor_world(nullptr).x, w0.x - 0.1);

    // Right-click on unoccluded canvas clears focus on another panel and starts right-drag.
    struct pos tp = {0};
    require(chrome_elem_pos(chrome_view_tool, str_lit("panel"), &tp));
    ev_inject_mouse(tp, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_not_null(ui_focus_panel());

    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w1 = session_cursor_world(nullptr);
    editor_drag_at(ev_button_right, mid, make_pos(mid.x + 48, mid.y), ev_mods_nil);
    expect_null(ui_focus_panel());
    ev_inject_mouse(mid, true);
    engine_step();
    expect_lt(session_cursor_world(nullptr).x, w1.x - 0.1);

    // Releasing Space while modal is open does NOT leave space-pan stuck.
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    engine_step();
    chrome_show(chrome_view_new_map);
    expect(ui_overlay_has_modal());
    ev_inject_key(ev_key_space, ev_state_up, ev_mods_nil);
    engine_step();
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_overlay_has_modal());

    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w2 = session_cursor_world(nullptr);
    editor_drag_at(ev_button_left, mid, make_pos(mid.x + 64, mid.y + 32), ev_mods_nil);
    ev_inject_mouse(mid, true);
    engine_step();
    expect_near(session_cursor_world(nullptr).x, w2.x, 1e-9);
    expect_near(session_cursor_world(nullptr).y, w2.y, 1e-9);

    ui_modal_free(&m);
    editor_test_end();
}


#include "editor/curve_render_test.c"
#include "editor/tools_test.c"
#include "editor/area_render_test.c"
#include "editor/area_tools_test.c"
#include "editor/object_tool_test.c"
#include "editor/select_objects_test.c"
#include "editor/text_tool_test.c"
#include "editor/light_test.c"
#include "editor/brush_tool_test.c"
#include "editor/render_export_test.c"


// -----------------------------------------------------------------------------
// suite & main
// -----------------------------------------------------------------------------

static const struct test_case editor_tests[] = {
    test_case(editor_camera_pan_and_zoom),
    test_case(editor_ruler_toggles_and_slots),
    test_case(editor_headless_render_smoke),
    test_case(editor_tool_ops_and_tool_panel),
    test_case(editor_focus_and_space_pan),
    test_case(editor_snap_and_shift_invert),
    test_case(editor_curve_draw_workflow),
    test_case(editor_curve_direct_handles),
    test_case(editor_render_entities_and_highlight),
    test_case(editor_path_tool_workflow),
    test_case(editor_wall_tool_workflow),
    test_case(editor_portal_tool_workflow),
    test_case(editor_portal_object_asset),
    test_case(editor_curve_edit_level_switch),
    test_case(editor_select_filters_tree_and_inspector),
    test_case(editor_select_canvas_interactions),
    test_case(editor_drawer_hide_reset_and_hidden_asset_sync),
    test_case(editor_select_curve_edit_cmds_and_locked),
    test_case(editor_mid_drag_undo_cancels_drags),
    test_case(editor_tool_toggle_shortcuts),
    test_case(editor_area_curve_edit_and_wall_snap),
    test_case(editor_area_headless_render),
    test_case(editor_area_shapes_booleans_and_layers),
    test_case(editor_area_ops_border_pick_bake_and_scatter),
    test_case(editor_area_select_integration),
    test_case(editor_area_edge_cases),
    test_case(editor_area_circle_brush),
    test_case(editor_object_tool_workflow),
    test_case(editor_area_scatter_color_and_bake),
    test_case(editor_objects_and_text_headless_render),
    test_case(editor_missing_asset_placeholders),
    test_case(editor_select_filters_groups_tree_and_isolation),
    test_case(editor_select_obb_gizmo_and_zorder),
    test_case(editor_select_tree_drag_drop),
    test_case(editor_tab_cycle_smoke),
    test_case(editor_clipboard_and_save_prefab),
    test_case(editor_text_tool_inline_editing),
    test_case(editor_text_inspector_and_select_edit),
    test_case(editor_text_regressions),
    test_case(editor_light_tool_tabs_and_ambiance),
    test_case(editor_light_canvas_gizmo_and_zoom_preservation),
    test_case(editor_light_select_integration_and_clipboard),
    test_case(editor_light_headless_render),
    test_case(editor_light_interaction_regressions),
    test_case(editor_light_headless_regressions),
    test_case(editor_light_roof_zoom_invariant),
    test_case(editor_brush_tool_workflow),
    test_case(editor_brush_select_integration),
    test_case(editor_brush_headless_render),
    test_case(editor_render_export_tile_and_thumb),
    test_case(editor_render_export_regressions),
    test_case(editor_render_export_parity),
};

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(editor),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
