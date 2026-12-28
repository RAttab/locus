/* chrome_test.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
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

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void chrome_test_host_event(void *)
{
    chrome_event();
}

static void chrome_test_host_render(void *)
{
    chrome_render();
}

static struct engine_host chrome_test_host(void)
{
    return (struct engine_host) {
        .event = chrome_test_host_event,
        .render = chrome_test_host_render,
    };
}

static void chrome_test_begin_rect(struct rect area)
{
    engine_test_init(area);
    ev_inject_reset();
    chrome_init((struct chrome_opts) {0});
    chrome_reset();
    engine_set_host(chrome_test_host());
}

static void chrome_test_begin(void)
{
    chrome_test_begin_rect(make_rect(0, 0, 1280, 800));
}

static void chrome_test_end(void)
{
    engine_set_host((struct engine_host) {0});
    chrome_close();
    ev_inject_reset();
    engine_test_close();
}

static void chrome_ws_test_begin_rect(struct rect area)
{
    engine_test_init(area);
    ev_inject_reset();
    chrome_init((struct chrome_opts) {0});
    panels_register();
    editor_register();
    chrome_set_level_renderer(editor_render_level_image, nullptr);
    chrome_reset();
    engine_set_host(chrome_test_host());
}

static void chrome_ws_test_begin(void)
{
    chrome_ws_test_begin_rect(make_rect(0, 0, 1280, 800));
}

static void chrome_ws_test_headless_begin(struct engine_headless_opts opts)
{
    require(expect(engine_init_headless(opts)));
    chrome_init((struct chrome_opts) {0});
    panels_register();
    editor_register();
    chrome_set_level_renderer(editor_render_level_image, nullptr);
    chrome_reset();
    engine_set_host(chrome_test_host());
}

static void chrome_ws_test_headless_end(void)
{
    engine_set_host((struct engine_host) {0});
    chrome_close();
    engine_close();
}

static void chrome_test_check_stderr(struct test_loc loc, bool ok)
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

static void chrome_test_check_reset(struct test_loc loc)
{
    test_scope_push(loc, "post_reset");
    expect(!ui_overlay_active());
    expect(!ui_overlay_has_modal());
    expect(!ui_tooltip_active());
    expect(!ui_capture_any());
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_editor);
    expect_null(chrome_cursor_panel());
    expect(!ev_button_down(ev_button_left));
    expect(!ev_button_down(ev_button_right));
    expect(!ev_button_down(ev_button_middle));
    test_scope_pop();
}

static void chrome_test_check_view_elems(enum chrome_view view, ui_id_arr *ids)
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

static void chrome_test_click_elem(struct test_loc loc, enum chrome_view view, const char *elem)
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

static void chrome_test_press_key(uint16_t key, enum ev_mods mods)
{
    ev_inject_key(key, ev_state_down, mods);
    engine_step();
    ev_inject_key(key, ev_state_up, mods);
    engine_step();
}

static bool chrome_test_rects_differ(const struct image *a, const struct image *b, struct rect r)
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

static void chrome_test_check_state(struct test_loc loc)
{
    test_scope_push(loc, "chrome_state");

    enum chrome_view right = chrome_slot(chrome_slot_right);
    enum chrome_view left = chrome_slot(chrome_slot_left);
    enum chrome_view back = chrome_slot(chrome_slot_back);
    expect(right == chrome_view_nil || right == chrome_view_assets);
    expect(left == chrome_view_nil || left == chrome_view_tool || left == chrome_view_map ||
           left == chrome_view_scene || left == chrome_view_history || left == chrome_view_showcase);
    expect(back == chrome_view_nil || back == chrome_view_editor || back == chrome_view_light);

    static constexpr enum chrome_view views[] = {
        chrome_view_rail, chrome_view_status, chrome_view_tool, chrome_view_map,
        chrome_view_scene, chrome_view_history, chrome_view_showcase,
        chrome_view_assets, chrome_view_light, chrome_view_shortcuts,
        chrome_view_new_map, chrome_view_prefs,
    };
    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    for (size_t vi = 0; vi < array_len(views); ++vi)
        chrome_test_check_view_elems(views[vi], &ids);

    struct pos p = {0};
    expect(rect_is_nil(chrome_elem_rect(chrome_view_nil, str_lit("panel"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_len, str_lit("panel"))));
    expect(!chrome_elem_pos(chrome_view_nil, str_lit("panel"), &p));
    expect(!chrome_elem_pos(chrome_view_len, str_lit("panel"), &p));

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

struct chrome_ws_asset_fixture
{
    struct test_tmp_dir dir;
    struct strbuf cfg_path;
    struct strbuf cache_dir;
    struct strbuf root_dir;
    struct strbuf idx_path;
    struct strbuf idx_seed;
    int64_t idx_mtime;
    asset_id id_floor;
    asset_id id_wall;
    asset_id id_light;
};

static void chrome_ws_asset_fixture_close(struct chrome_ws_asset_fixture *f)
{
    strbuf_free(&f->cfg_path);
    strbuf_free(&f->cache_dir);
    strbuf_free(&f->root_dir);
    strbuf_free(&f->idx_path);
    strbuf_free(&f->idx_seed);
    test_tmp_dir_close(&f->dir);
    *f = (struct chrome_ws_asset_fixture) {0};
}

static void chrome_ws_asset_fixture_write_png(
        struct test_loc loc, struct str base, const char *rel, struct rgba col)
{
    locus_cleanup(image_free) struct image img = image_new(24, 24);
    for (size_t i = 0; i < 24U * 24U; ++i) img.px[i] = col;
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);

    locus_cleanup(strbuf_free) struct strbuf p = {0};
    path_join(&p, base, make_str_cstr(rel));
    require(dir_create_all(path_parent(strbuf_str(&p))));
    test_write_file(loc, strbuf_cstr(&p), png.data, png.len);
}

static void chrome_ws_asset_fixture_reset(struct chrome_ws_asset_fixture *f, bool need_scan)
{
    session_set_assets_db(nullptr);
    chrome_sync_view(chrome_view_assets);

    if (!f->dir.ok) {
        f->dir = test_tmp_dir_open("/tmp/locus_chrome_ws_assets_XXXXXX");
        require(f->dir.ok);
        struct str d = make_str_cstr(f->dir.path);
        path_join(&f->cfg_path, d, str_lit("assets.cfg"));
        path_join(&f->cache_dir, d, str_lit("cache"));
        path_join(&f->root_dir, d, str_lit("root"));
        path_join(&f->idx_path, strbuf_str(&f->cache_dir), str_lit("assets.idx"));

        chrome_ws_asset_fixture_write_png(test_loc_here(), strbuf_str(&f->root_dir),
                "textures/terrain/cobble_floor.png", make_rgba(120, 120, 130, 255));
        chrome_ws_asset_fixture_write_png(test_loc_here(), strbuf_str(&f->root_dir),
                "textures/walls/stone_wall.png", make_rgba(150, 145, 140, 255));
        chrome_ws_asset_fixture_write_png(test_loc_here(), strbuf_str(&f->root_dir),
                "textures/walls/stone_wall_end.png", make_rgba(160, 155, 150, 255));
        chrome_ws_asset_fixture_write_png(test_loc_here(), strbuf_str(&f->root_dir),
                "textures/lights/lantern_glow.png", make_rgba(255, 210, 120, 255));

        f->id_floor = assets_uri_id(str_lit("fs:default/textures/terrain/cobble_floor.png"));
        f->id_wall = assets_uri_id(str_lit("fs:default/textures/walls/stone_wall.png"));
        f->id_light = assets_uri_id(str_lit("fs:default/textures/lights/lantern_glow.png"));

        struct assets_db *seed = assets_db_alloc((struct assets_db_opts) {
            .cfg_path = strbuf_str(&f->cfg_path),
            .cache_dir = strbuf_str(&f->cache_dir),
            .default_root = strbuf_str(&f->root_dir),
        });
        require_not_null(seed);
        require(assets_db_scan_sync(seed));
        assets_db_free(seed);

        require(file_read_all(strbuf_str(&f->idx_path), 1U << 20, &f->idx_seed));
        struct file_info fi = {0};
        require(file_stat(strbuf_str(&f->idx_path), &fi) && fi.is_file);
        f->idx_mtime = fi.mtime;
    }

    if (file_exists(strbuf_str(&f->cfg_path)))
        (void) file_remove(strbuf_str(&f->cfg_path));

    struct file_info fi = {0};
    if (!file_stat(strbuf_str(&f->idx_path), &fi) || !fi.is_file ||
        fi.size != f->idx_seed.len || fi.mtime != f->idx_mtime)
    {
        require(file_write_atomic(
                strbuf_str(&f->idx_path), f->idx_seed.str, f->idx_seed.len, false));
        require(file_stat(strbuf_str(&f->idx_path), &fi) && fi.is_file);
        f->idx_mtime = fi.mtime;
    }

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&f->cfg_path),
        .cache_dir = strbuf_str(&f->cache_dir),
        .default_root = strbuf_str(&f->root_dir),
    });
    require_not_null(db);
    if (need_scan) require(assets_db_scan_sync(db));
    session_set_assets_db(db);
    chrome_sync_view(chrome_view_assets);
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

// Defined by GLAD in src/engine.c (liblocus.a); declared directly to keep
// test/chrome/ free of GL headers.
extern unsigned int (*glad_glGetError)(void);
constexpr unsigned int chrome_gl_no_error = 0U;

#include "chrome/workspace_test.c"
#include "chrome/file_ops_test.c"
#include "chrome/cmd_cfg_test.c"
#include "chrome/script_test.c"
#include "chrome/shortcuts_test.c"
#include "chrome/chrome_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(workspace),
        test_suite(file_ops),
        test_suite(cmd_cfg),
        test_suite(script),
        test_suite(shortcuts),
        test_suite(chrome),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
