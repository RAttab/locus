/* session_test.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "utils.h"
#include "geom.h"
#include "map.h"
#include "engine.h"
#include "assets/types.h"
#include "assets/cfg.h"
#include "assets/index.h"
#include "assets/assets.h"
#include "session.h"

#include <unistd.h>


// -----------------------------------------------------------------------------
// test helpers
// -----------------------------------------------------------------------------

struct session_test_log
{
    uint32_t topics;
    uint32_t calls;
};

static void session_test_on_change(uint32_t topics, void *ctx)
{
    struct session_test_log *log = ctx;
    log->topics |= topics;
    log->calls++;
}

static void session_test_log_reset(struct session_test_log *log)
{
    log->topics = 0;
    log->calls = 0;
}

static void session_test_begin(struct session_test_log *log, struct str cfg_path)
{
    *log = (struct session_test_log) {0};
    session_init((struct session_opts) {
        .user_cfg = false,
        .cfg_path = cfg_path,
        .assets = { .no_default_root = true },
        .scan_async = false,
        .on_change = session_test_on_change,
        .ctx = log,
    });
}

static void session_test_end(struct session_test_log *)
{
    session_close();
}

static void session_test_write_png(
        struct test_loc loc, struct str root, const char *rel, struct rgba fill)
{
    locus_cleanup(strbuf_free) struct strbuf full = {0};
    path_join(&full, root, make_str_cstr(rel));

    size_t slash = 0;
    for (size_t i = full.len; i > 0; --i) {
        if (full.str[i - 1] == '/') { slash = i - 1; break; }
    }
    if (slash > 0) require_f(dir_create_all(make_str(full.str, slash)), "dir=%.*s", (int) slash, full.str);

    struct image img = image_new(32, 32);
    for (uint32_t y = 0; y < img.h; ++y)
        for (uint32_t x = 0; x < img.w; ++x)
            *image_at(&img, x, y) = fill;

    locus_cleanup(image_buf_free) struct image_buf buf =
        image_encode(&img, (struct image_opts) { .format = image_format_png });
    image_free(&img);
    require(buf.data != nullptr && buf.len > 0);
    test_write_file(loc, strbuf_cstr(&full), buf.data, buf.len);
}


// -----------------------------------------------------------------------------
// lifecycle, tools & topics
// -----------------------------------------------------------------------------

static void t_session_lifecycle_and_tools(void)
{
    expect(!session_initialized());
    session_close(); // Safe no-op when uninitialized

    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    expect(session_initialized());
    expect_not_null(session_map());
    expect_not_null(session_hist());
    expect_not_null(session_assets_db());
    expect(session_dirty());
    hist_mark_saved(session_hist());
    expect(!session_dirty());
    expect_eq(log.calls, 0U);

    expect_eq(session_tool(), session_tool_select);
    expect(session_snap());
    expect(session_grid());
    expect(!session_lighting());
    expect(!session_ruler());
    expect(!session_coords_on_cursor());
    expect(!session_highlight_active());
    expect_near(session_zoom(), session_default_zoom, 1e-9);

    for (enum session_tool t = 0; t < session_tool_len; ++t) {
        const struct session_tool_info *info = session_tool_info(t);
        expect_not_null(info);
        bool backed = (t != session_tool_select && t != session_tool_area && t != session_tool_text);
        bool auto_open = backed && (t != session_tool_light);
        expect_eq(session_tool_is_asset_backed(t), backed);
        expect_eq((bool) (info->assets_kind != asset_kind_nil), backed);
        expect_eq(info->auto_open_assets, auto_open);
    }

    // Setting same tool without ruler/pick emits nothing; changing emits tool.
    session_set_tool(session_tool_select);
    expect_eq(log.calls, 0U);

    session_set_ruler(true);
    expect(session_ruler());
    expect_eq(log.topics, session_topic_viewport);

    session_test_log_reset(&log);
    session_set_tool(session_tool_brush);
    expect_eq(session_tool(), session_tool_brush);
    expect(!session_ruler());
    expect_eq(log.topics, session_topic_tool | session_topic_viewport);

    // Custom reset_map + self-aliasing guard.
    session_test_log_reset(&log);
    struct map *custom = map_alloc((struct map_opts) { .name = str_lit("Custom") });
    session_reset_map(custom);
    expect_eq(session_map(), custom);
    expect_eq(log.calls, 1U);
    expect_eq(log.topics,
            session_topic_map_meta | session_topic_levels | session_topic_layers
            | session_topic_entities | session_topic_history | session_topic_viewport);

    session_test_log_reset(&log);
    session_reset_map(custom);
    expect_eq(session_map(), custom);
    expect_eq(log.calls, 0U);
    expect_eq(session_assets_db(), session_assets_db());
    session_set_assets_db(session_assets_db());
    expect_not_null(session_assets_db());
    expect_eq(log.calls, 0U);

    session_test_end(&log);
    expect(!session_initialized());
}


// -----------------------------------------------------------------------------
// map, grid, resize, levels, layers & history
// -----------------------------------------------------------------------------

static void t_session_map_and_levels(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    // Map rename & validation
    expect(!session_set_map_name(str_nil()));
    expect_eq(log.calls, 0U);

    hist_mark_saved(session_hist());
    expect(!session_dirty());
    expect(session_set_map_name(str_lit("Dungeon")));
    expect_str_eq(strbuf_str(&session_map()->name).str, "Dungeon");
    expect(session_dirty());
    expect_eq(log.topics, session_topic_map_meta | session_topic_history);

    // Same name is a no-op
    session_test_log_reset(&log);
    expect(session_set_map_name(str_lit("Dungeon")));
    expect_eq(log.calls, 0U);

    // Grid props coalescing vs break
    struct map_grid g = session_map()->grid;
    g.ppi = 140;
    size_t h_before = hist_count(session_hist());
    expect(session_set_grid_props(&g, 42));
    expect_eq(log.topics, session_topic_map_meta | session_topic_history);
    g.ppi = 150;
    expect(session_set_grid_props(&g, 42));
    expect_eq(hist_count(session_hist()), h_before + 1U);
    session_coalesce_break();
    g.ppi = 200;
    expect(session_set_grid_props(&g, 42));
    expect_eq(hist_count(session_hist()), h_before + 2U);

    // Resize map emits map_meta | entities | history
    session_test_log_reset(&log);
    uint32_t old_w = session_map()->grid.w;
    uint32_t old_h = session_map()->grid.h;
    expect(session_resize_map(2, 1, 3, 4));
    expect_eq(session_map()->grid.w, old_w + 5U);
    expect_eq(session_map()->grid.h, old_h + 5U);
    expect_eq(log.topics, session_topic_map_meta | session_topic_entities | session_topic_history);

    // Levels CRUD & active level
    map_id lvl0 = session_map()->active_level;
    session_test_log_reset(&log);
    map_id lvl1 = session_add_level(str_lit("Upper"), 1);
    expect_ne(lvl1, map_id_nil);
    expect_eq(session_map()->active_level, lvl1);
    expect_eq(log.topics, session_topic_levels | session_topic_layers | session_topic_history);

    session_test_log_reset(&log);
    expect(session_rename_level(lvl1, str_lit("Roof")));
    expect_eq(log.topics, session_topic_levels | session_topic_history);
    expect_str_eq(strbuf_str(&map_level_c(session_map(), lvl1)->name).str, "Roof");

    session_test_log_reset(&log);
    expect(session_move_level(lvl1, 0));
    expect_eq(map_level_index(session_map(), lvl1), 0U);
    expect_eq(log.topics, session_topic_levels | session_topic_history);

    session_test_log_reset(&log);
    expect(session_set_active_level(lvl0));
    expect_eq(session_map()->active_level, lvl0);
    expect_eq(log.topics, session_topic_levels | session_topic_layers);

    session_test_log_reset(&log);
    expect(session_del_level(lvl1));
    expect_null(map_level_c(session_map(), lvl1));
    expect(!session_del_level(lvl0)); // Cannot delete last level
    expect_eq(log.topics, session_topic_levels | session_topic_layers | session_topic_history);

    // Undo / redo & bookmarks & branching
    hist_id branch_pt = hist_current(session_hist());
    session_add_bookmark_at(branch_pt, str_lit("before_undo"));
    expect_eq(hist_bookmark_count(session_hist()), 1U);

    session_test_log_reset(&log);
    session_undo();
    expect_not_null(map_level_c(session_map(), lvl1));
    expect_eq(log.topics,
            session_topic_map_meta | session_topic_levels | session_topic_layers
            | session_topic_entities | session_topic_lights | session_topic_history);

    // Branch off from undone state and jump back via bookmark
    expect(session_set_map_name(str_lit("Branched")));
    expect(hist_can_undo(session_hist()));
    session_jump_hist(branch_pt);
    expect_null(map_level_c(session_map(), lvl1));
    expect_str_eq(strbuf_str(&session_map()->name).str, "Dungeon");

    session_test_log_reset(&log);
    session_del_bookmark(str_lit("before_undo"));
    expect_eq(hist_bookmark_count(session_hist()), 0U);
    expect_eq(log.topics, session_topic_history);

    session_test_end(&log);
}

static void t_session_layers_and_props(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    map_id lvl_id = session_map()->active_level;
    const struct map_level *lvl = map_level_c(session_map(), lvl_id);
    require_not_null(lvl);
    map_id orig_lyr = lvl->active_layer;

    struct map_layer_def def = {
        .name = strbuf_from(str_lit("Props")),
        .shadow_h = 2.5,
        .slot = 0,
        .visible = true,
        .printable = true,
    };
    session_test_log_reset(&log);
    map_id new_lyr = session_add_layer(lvl_id, &def, lvl->layers.len);
    map_layer_def_free(&def);
    expect_ne(new_lyr, map_id_nil);
    expect_eq(log.topics, session_topic_layers | session_topic_history);

    // Slot reassignment & undo restoring displaced owner
    uint8_t orig_slot = map_layer_c(session_map(), orig_lyr, nullptr)->slot;
    if (orig_slot == 0) {
        expect(session_set_layer_slot(orig_lyr, 4));
        orig_slot = 4;
    }
    expect(session_set_layer_slot(new_lyr, orig_slot));
    expect_eq(map_layer_c(session_map(), new_lyr, nullptr)->slot, orig_slot);
    expect_eq(map_layer_c(session_map(), orig_lyr, nullptr)->slot, 0U);
    session_undo();
    expect_eq(map_layer_c(session_map(), orig_lyr, nullptr)->slot, orig_slot);
    expect_eq(map_layer_c(session_map(), new_lyr, nullptr)->slot, 0U);

    // Height (including INFINITY & invalid), rename, move, visible, locked, printable
    expect(!session_set_layer_height(new_lyr, -1.0, 0));
    expect(!session_set_layer_height(new_lyr, NAN, 0));
    expect(session_set_layer_height(new_lyr, 3.0, 77));
    expect(session_set_layer_height(new_lyr, INFINITY, 77));
    expect(isinf(map_layer_c(session_map(), new_lyr, nullptr)->shadow_h));

    expect(session_rename_layer(new_lyr, str_lit("Objects")));
    expect_str_eq(strbuf_str(&map_layer_c(session_map(), new_lyr, nullptr)->name).str, "Objects");

    expect(session_move_layer(new_lyr, 0));
    expect_eq(map_layer_index(map_level_c(session_map(), lvl_id), new_lyr), 0U);

    expect(session_set_layer_visible(new_lyr, false));
    expect(!map_layer_c(session_map(), new_lyr, nullptr)->visible);
    expect(session_set_layer_locked(new_lyr, true));
    expect(map_layer_c(session_map(), new_lyr, nullptr)->locked);
    expect(session_set_layer_printable(new_lyr, false));
    expect(!map_layer_c(session_map(), new_lyr, nullptr)->printable);

    session_test_log_reset(&log);
    expect(session_set_active_layer(orig_lyr));
    expect_eq(map_level_c(session_map(), lvl_id)->active_layer, orig_lyr);
    expect_eq(log.topics, session_topic_layers);

    expect(session_del_layer(new_lyr));
    expect_null(map_layer_c(session_map(), new_lyr, nullptr));

    // session_add_layer() slot-displacement undo/redo & session_del_layer() undo/redo.
    expect(session_set_layer_slot(orig_lyr, 6U));
    struct map_layer_def slot_def = {
        .name = strbuf_from(str_lit("SlotOverride")),
        .shadow_h = 1.5,
        .slot = 6U,
        .visible = true,
        .printable = true,
    };
    map_id disp_lyr = session_add_layer(lvl_id, &slot_def, 0);
    map_layer_def_free(&slot_def);
    require(disp_lyr != map_id_nil);
    expect_eq(map_layer_c(session_map(), disp_lyr, nullptr)->slot, 6U);
    expect_eq(map_layer_c(session_map(), orig_lyr, nullptr)->slot, 0U);

    session_undo();
    expect_null(map_layer_c(session_map(), disp_lyr, nullptr));
    expect_eq(map_layer_c(session_map(), orig_lyr, nullptr)->slot, 6U);

    session_redo();
    expect_not_null(map_layer_c(session_map(), disp_lyr, nullptr));
    expect_eq(map_layer_c(session_map(), disp_lyr, nullptr)->slot, 6U);
    expect_eq(map_layer_c(session_map(), orig_lyr, nullptr)->slot, 0U);

    expect(session_del_layer(disp_lyr));
    expect_null(map_layer_c(session_map(), disp_lyr, nullptr));
    session_undo();
    expect_not_null(map_layer_c(session_map(), disp_lyr, nullptr));
    expect_eq(map_layer_c(session_map(), disp_lyr, nullptr)->slot, 6U);
    session_redo();
    expect_null(map_layer_c(session_map(), disp_lyr, nullptr));

    // session_set_level_bg() coalescing: same-level coalesces, cross-level does not, undo/redo.
    map_id lvl_b = session_add_level(str_lit("Level B"), 1);
    require(lvl_b != map_id_nil);
    size_t bg_h0 = hist_count(session_hist());
    expect(session_set_level_bg(
            lvl_id, str_lit("fs:default/a.png"), 64, 64, 1.0, rgba_white(), false, 888));
    expect_eq(hist_count(session_hist()), bg_h0 + 1U);
    expect(session_set_level_bg(
            lvl_id, str_lit("fs:default/a.png"), 64, 64, 2.5, rgba_white(), false, 888));
    expect_eq(hist_count(session_hist()), bg_h0 + 1U);
    expect_near(map_level_c(session_map(), lvl_id)->bg.scale, 2.5, 1e-9);

    expect(session_set_level_bg(
            lvl_b, str_lit("fs:default/b.png"), 64, 64, 1.5, rgba_white(), true, 888));
    expect_eq(hist_count(session_hist()), bg_h0 + 2U);

    session_undo();
    expect(strbuf_empty(&map_level_c(session_map(), lvl_b)->bg.asset.uri));
    expect_near(map_level_c(session_map(), lvl_id)->bg.scale, 2.5, 1e-9);
    session_undo();
    expect(strbuf_empty(&map_level_c(session_map(), lvl_id)->bg.asset.uri));
    session_redo();
    expect_near(map_level_c(session_map(), lvl_id)->bg.scale, 2.5, 1e-9);
    session_redo();
    expect_str_eq(strbuf_cstr(&map_level_c(session_map(), lvl_b)->bg.asset.uri), "fs:default/b.png");
    expect(map_level_c(session_map(), lvl_b)->bg.blur_below);

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// presets & default layers persistence
// -----------------------------------------------------------------------------

static void t_session_presets_and_cfg_persistence(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_session_cfg_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&cfg_path, make_str_cstr(tmp.path), str_lit("locus.cfg"));

    struct session_test_log log = {0};
    session_test_begin(&log, strbuf_str(&cfg_path));

    // Upsert a user preset
    locus_cleanup(map_preset_def_free) struct map_preset_def up =
        map_preset_def_from_builtin(map_preset_vtt_medium, map_units_metric);
    strbuf_set_cstr(&up.name, "My Metric Grid");
    up.builtin = false;

    session_test_log_reset(&log);
    expect(session_upsert_preset(&up));
    expect_eq(log.topics, session_topic_presets);
    expect_not_null(map_preset_cfg_find_user_c(session_presets(), str_lit("My Metric Grid")));

    // Apply prefs: metric units + custom default layers
    locus_cleanup(map_preset_cfg_free) struct map_preset_cfg next_presets = {0};
    map_preset_cfg_copy(&next_presets, session_presets());
    next_presets.units = map_units_metric;
    strbuf_set_cstr(&next_presets.default_name, "My Metric Grid");

    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr next_layers = {0};
    arr_push(&next_layers, ((struct map_layer_def) {
        .name = strbuf_from(str_lit("Base Terrain")),
        .shadow_h = 0.0,
        .slot = 1,
        .visible = true,
        .printable = true,
    }));
    arr_push(&next_layers, ((struct map_layer_def) {
        .name = strbuf_from(str_lit("Roofs")),
        .shadow_h = INFINITY,
        .slot = 2,
        .visible = true,
        .printable = false,
    }));

    session_test_log_reset(&log);
    struct map_prefs_cfg next_prefs = *session_prefs();
    next_prefs.highlight_tint = make_rgba(0xFF, 0x80, 0x20, 0x90);
    next_prefs.gpu_cache_mb = 256;
    expect(session_apply_prefs((struct session_prefs_update) {
        .presets = &next_presets, .default_layers = &next_layers, .prefs = &next_prefs,
    }));
    expect_eq(log.topics, session_topic_presets | session_topic_viewport);
    expect_eq(session_unit_system(), map_units_metric);
    expect_eq(session_default_layers()->len, 2U);
    expect_eq(session_map()->default_layers.len, 2U);
    expect(rgba_eq(session_highlight_tint(), next_prefs.highlight_tint));
    expect_eq(session_gpu_cache_mb(), 256U);

    // Reload in a fresh session from the temp config file
    session_test_end(&log);
    session_test_begin(&log, strbuf_str(&cfg_path));

    expect_eq(session_unit_system(), map_units_metric);
    expect_not_null(map_preset_cfg_find_user_c(session_presets(), str_lit("My Metric Grid")));
    expect_eq(session_default_layers()->len, 2U);
    expect_str_eq(strbuf_str(&session_default_layers()->v[0].name).str, "Base Terrain");
    expect_eq(session_map()->levels.v[0].layers.len, 2U);
    expect(!session_map()->levels.v[0].layers.v[1].printable);
    expect(rgba_eq(session_highlight_tint(), next_prefs.highlight_tint));
    expect_eq(session_gpu_cache_mb(), 256U);

    // Set cfg_path dynamically to a fresh nonexistent file resets defaults
    locus_cleanup(strbuf_free) struct strbuf fresh_cfg = {0};
    path_join(&fresh_cfg, make_str_cstr(tmp.path), str_lit("fresh.cfg"));
    session_test_log_reset(&log);
    session_set_cfg_path(strbuf_str(&fresh_cfg));
    expect_eq(log.topics, session_topic_presets | session_topic_viewport);
    expect_eq(session_unit_system(), map_units_imperial);
    expect_null(map_preset_cfg_find_user_c(session_presets(), str_lit("My Metric Grid")));
    expect(rgba_eq(session_highlight_tint(), map_default_highlight_tint));
    expect_eq(session_gpu_cache_mb(), map_prefs_gpu_cache_auto_mb);

    // Invalid session_apply_prefs() inputs must not mutate in-memory state or emit topics.
    enum map_unit_system saved_units = session_unit_system();
    size_t saved_layers = session_default_layers()->len;
    size_t saved_map_layers = session_map()->default_layers.len;

    // Null parameters keep current in-memory values cleanly.
    session_test_log_reset(&log);
    expect(session_apply_prefs((struct session_prefs_update) {0}));
    expect_eq(log.topics, session_topic_presets | session_topic_viewport);
    expect_eq(session_unit_system(), saved_units);
    expect_eq(session_default_layers()->len, saved_layers);

    // Empty default_layers
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr bad_layers = {0};
    test_stderr_clear();
    expect(!session_apply_prefs((struct session_prefs_update) {
        .presets = &next_presets, .default_layers = &bad_layers,
    }));
    test_stderr_clear();
    expect_eq(log.calls, 1U);
    expect_eq(session_unit_system(), saved_units);
    expect_eq(session_default_layers()->len, saved_layers);
    expect_eq(session_map()->default_layers.len, saved_map_layers);

    // Duplicate non-zero slot & invalid height
    map_layer_def_arr_copy(&bad_layers, &next_layers);
    bad_layers.v[1].slot = bad_layers.v[0].slot;
    session_test_log_reset(&log);
    test_stderr_clear();
    expect(!session_apply_prefs((struct session_prefs_update) {
        .presets = &next_presets, .default_layers = &bad_layers,
    }));
    test_stderr_clear();
    expect_eq(log.calls, 0U);

    bad_layers.v[1].slot = 2;
    bad_layers.v[1].shadow_h = NAN;
    test_stderr_clear();
    expect(!session_apply_prefs((struct session_prefs_update) {
        .presets = &next_presets, .default_layers = &bad_layers,
    }));
    test_stderr_clear();
    bad_layers.v[1].shadow_h = -1.0;
    test_stderr_clear();
    expect(!session_apply_prefs((struct session_prefs_update) {
        .presets = &next_presets, .default_layers = &bad_layers,
    }));
    test_stderr_clear();
    bad_layers.v[1].shadow_h = -INFINITY;
    test_stderr_clear();
    expect(!session_apply_prefs((struct session_prefs_update) {
        .presets = &next_presets, .default_layers = &bad_layers,
    }));
    test_stderr_clear();
    bad_layers.v[1].shadow_h = 1.0;
    bad_layers.v[1].slot = map_layer_slots + 1U;
    test_stderr_clear();
    expect(!session_apply_prefs((struct session_prefs_update) {
        .presets = &next_presets, .default_layers = &bad_layers,
    }));
    test_stderr_clear();
    bad_layers.v[1].slot = 2;
    strbuf_clear(&bad_layers.v[1].name);
    test_stderr_clear();
    expect(!session_apply_prefs((struct session_prefs_update) {
        .presets = &next_presets, .default_layers = &bad_layers,
    }));
    test_stderr_clear();
    expect_eq(log.calls, 0U);
    expect_eq(session_unit_system(), saved_units);

    // Invalid presets (duplicate user preset name) paired with valid layers must fail cleanly.
    locus_cleanup(map_preset_cfg_free) struct map_preset_cfg bad_presets = {0};
    map_preset_cfg_copy(&bad_presets, &next_presets);
    arr_push(&bad_presets.user, map_preset_def_clone(&bad_presets.user.v[0]));
    test_stderr_clear();
    expect(!session_apply_prefs((struct session_prefs_update) {
        .presets = &bad_presets, .default_layers = &next_layers,
    }));
    test_stderr_clear();
    expect_eq(log.calls, 0U);
    expect_eq(session_unit_system(), saved_units);
    expect_eq(session_default_layers()->len, saved_layers);

    // Unwritable cfg_path fails disk save without mutating sess.* or emitting topics.
    locus_cleanup(strbuf_free) struct strbuf blocker_file = {0};
    path_join(&blocker_file, make_str_cstr(tmp.path), str_lit("blocker"));
    test_write_file(test_loc_here(), strbuf_cstr(&blocker_file), "x", 1);
    locus_cleanup(strbuf_free) struct strbuf bad_cfg = {0};
    path_join(&bad_cfg, strbuf_str(&blocker_file), str_lit("locus.cfg"));
    session_set_cfg_path(strbuf_str(&bad_cfg));
    session_test_log_reset(&log);
    test_stderr_clear();
    expect(!session_apply_prefs((struct session_prefs_update) {
        .presets = &next_presets, .default_layers = &next_layers, .prefs = &next_prefs,
    }));
    test_stderr_clear();
    expect_eq(log.calls, 0U);
    expect_eq(session_unit_system(), map_units_imperial);
    expect_eq(session_default_layers()->len, saved_layers);
    expect_eq(session_map()->default_layers.len, saved_map_layers);
    expect(rgba_eq(session_highlight_tint(), map_default_highlight_tint));
    expect_eq(session_gpu_cache_mb(), map_prefs_gpu_cache_auto_mb);

    // session_upsert_preset() also leaves sess.presets unchanged on save failure.
    test_stderr_clear();
    expect(!session_upsert_preset(&up));
    test_stderr_clear();
    expect_eq(log.calls, 0U);
    expect_eq(session_presets()->user.len, 0U);
    expect_null(map_preset_cfg_find_user_c(session_presets(), str_lit("My Metric Grid")));

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// camera, screen<->world, toggles & cursor
// -----------------------------------------------------------------------------

static void t_session_camera_toggles_and_cursor(void)
{
    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    struct rect area = make_rect(40, 0, 1000, 800);
    session_set_canvas_rect(area);
    expect(rect_eq(session_canvas_rect(), area));
    expect_eq(log.topics, session_topic_viewport);

    // Round-trip screen <-> world
    session_set_cam_center(make_pt(10.0, 20.0));
    session_set_zoom(2.0); // 128 px/cell
    struct pos center_px = make_pos(540, 400);
    struct pt wc = session_screen_to_world(center_px);
    expect_near(wc.x, 10.0, 1e-9);
    expect_near(wc.y, 20.0, 1e-9);

    struct pt probe = make_pt(12.5, 18.25);
    struct pos sp = session_world_to_screen(probe);
    struct pt rt = session_screen_to_world(sp);
    expect_near(rt.x, probe.x, 1.0 / 128.0);
    expect_near(rt.y, probe.y, 1.0 / 128.0);

    // NaN/Inf clamping in world_to_screen
    struct pos clamped_nan = session_world_to_screen(make_pt(NAN, INFINITY));
    expect_eq(clamped_nan.x, 0);
    expect_gt(clamped_nan.y, 0);

    // Zoom clamping & zoom_step pivot preservation
    session_set_zoom(1000.0);
    expect_near(session_zoom(), session_max_zoom, 1e-9);
    session_set_zoom(0.001);
    expect_near(session_zoom(), session_min_zoom, 1e-9);
    session_set_zoom(1.0);

    struct pos pivot = make_pos(720, 260);
    struct pt before = session_screen_to_world(pivot);
    session_zoom_step(1.5, pivot);
    struct pt after = session_screen_to_world(pivot);
    expect_near(after.x, before.x, 1e-9);
    expect_near(after.y, before.y, 1e-9);

    // zoom_fit & center_on
    session_zoom_fit();
    expect_near(session_cam_center().x, 0.5 * (double) session_map()->grid.w, 1e-9);
    expect_near(session_cam_center().y, 0.5 * (double) session_map()->grid.h, 1e-9);
    session_center_on(make_pt(3.5, 4.5));
    expect_near(session_cam_center().x, 3.5, 1e-9);
    expect_near(session_cam_center().y, 4.5, 1e-9);

    // Toggles
    session_test_log_reset(&log);
    session_set_snap(false);
    session_set_grid(false);
    session_set_lighting(true);
    session_set_ruler(true);
    session_set_coords_on_cursor(true);
    session_set_highlight_active(true);
    expect_eq(log.calls, 6U);
    expect_eq(log.topics, session_topic_viewport);
    expect(!session_snap() && !session_grid() && session_lighting());
    expect(session_ruler() && session_coords_on_cursor() && session_highlight_active());

    // Redundant toggle does not emit
    session_test_log_reset(&log);
    session_set_lighting(true);
    expect_eq(log.calls, 0U);

    // Cursor updates
    session_test_log_reset(&log);
    session_set_cursor(make_pt(2.4, 3.7), true);
    expect_eq(log.topics, session_topic_cursor);
    bool in_c = false;
    struct pt cw = session_cursor_world(&in_c);
    expect(in_c);
    expect_near(cw.x, 2.4, 1e-9);
    expect_near(cw.y, 3.7, 1e-9);
    struct map_cell cell = session_cursor_cell(&in_c);
    expect(in_c);
    expect_eq(cell.col, 2);
    expect_eq(cell.row, 3);

    session_test_log_reset(&log);
    session_set_cursor(make_pt(2.4, 3.7), true);
    expect_eq(log.calls, 0U);

    // Extreme float inputs & degenerate canvas rects on camera APIs.
    static const double bad_f64[] = { NAN, INFINITY, -INFINITY, 0.0, -0.0, -1.0, 1e308, 1e-320 };
    for (size_t i = 0; i < array_len(bad_f64); ++i) {
        double v = bad_f64[i];
        session_set_cam_center(make_pt(v, v));
        expect(pt_finite(session_cam_center()));
        session_center_on(make_pt(v, -v));
        expect(pt_finite(session_cam_center()));
        session_set_zoom(v);
        expect(isfinite(session_zoom()));
        expect_ge(session_zoom(), session_min_zoom);
        expect_le(session_zoom(), session_max_zoom);
        session_zoom_step(v, make_pos(100, 100));
        expect(isfinite(session_zoom()));
        expect_ge(session_zoom(), session_min_zoom);
        expect_le(session_zoom(), session_max_zoom);
        expect(pt_finite(session_cam_center()));
        session_set_cursor(make_pt(v, v), true);
        expect(pt_finite(session_cursor_world(nullptr)));
    }

    static const struct rect bad_rects[] = {
        { 0, 0, 0, 0 },
        { 0, 0, -100, -50 },
    };
    for (size_t i = 0; i < array_len(bad_rects); ++i) {
        session_set_canvas_rect(bad_rects[i]);
        session_zoom_fit();
        expect(isfinite(session_zoom()));
        expect_ge(session_zoom(), session_min_zoom);
        expect_le(session_zoom(), session_max_zoom);
        expect(pt_finite(session_cam_center()));

        struct pt w0 = session_screen_to_world(make_pos(0, 0));
        expect(pt_finite(w0));
        struct pt s0 = session_world_to_screen_pt(w0);
        expect(pt_finite(s0));
        struct pos sp0 = session_world_to_screen(make_pt(1e308, -1e308));
        expect_gt(sp0.x, 0);
        expect_lt(sp0.y, 0);
    }

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// assets db, tick, context, selection & live-audition pick
// -----------------------------------------------------------------------------

static void t_session_assets_and_pick(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_session_assets_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_p = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_p = {0};
    locus_cleanup(strbuf_free) struct strbuf root_p = {0};
    path_join(&cfg_p, make_str_cstr(tmp.path), str_lit("assets.cfg"));
    path_join(&cache_p, make_str_cstr(tmp.path), str_lit("cache"));
    path_join(&root_p, make_str_cstr(tmp.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&cache_p)));
    require(dir_create_all(strbuf_str(&root_p)));

    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/terrain/stone_floor.png", make_rgba(120, 120, 130, 255));
    session_test_write_png(test_loc_here(), strbuf_str(&root_p),
            "textures/terrain/wood_floor.png", make_rgba(150, 100, 70, 255));

    asset_id id_stone = assets_uri_id(str_lit("fs:default/textures/terrain/stone_floor.png"));
    asset_id id_wood = assets_uri_id(str_lit("fs:default/textures/terrain/wood_floor.png"));

    struct session_test_log log = {0};
    session_test_begin(&log, str_nil());

    // Swap DB and pump async scan via session_tick()
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_p),
        .cache_dir = strbuf_str(&cache_p),
        .default_root = strbuf_str(&root_p),
    });
    require_not_null(db);

    session_test_log_reset(&log);
    session_set_assets_db(db);
    expect_eq(session_assets_db(), db);
    expect_eq(log.topics,
            session_topic_assets | session_topic_catalog
            | session_topic_pick | session_topic_selection);

    session_test_log_reset(&log);
    assets_db_scan_async(db);
    bool got_catalog = false;
    for (int i = 0; i < 500; ++i) {
        session_tick();
        if (log.topics & session_topic_catalog) {
            got_catalog = true;
            break;
        }
        sys_sleep_until(sys_now() + 2 * sys_msec);
    }
    expect(got_catalog);
    expect(log.topics & session_topic_assets);

    // Context & selection
    session_test_log_reset(&log);
    session_set_tool(session_tool_brush);
    session_set_assets_ctx(session_assets_ctx_brush, asset_kind_floor);
    expect_eq(session_assets_ctx(), session_assets_ctx_brush);
    expect_str_eq(session_assets_ctx_name(session_assets_ctx()).str, "brush");
    expect_eq(session_assets_ctx_name(session_assets_ctx_nil).len, 0U);
    expect_eq(session_assets_default_kind(), asset_kind_floor);
    expect_eq(log.topics, session_topic_tool | session_topic_assets);

    session_test_log_reset(&log);
    session_set_selected_asset(id_stone);
    expect_eq(session_selected_asset(), id_stone);
    expect_eq(log.topics, session_topic_selection);

    session_test_log_reset(&log);
    session_set_assets_ctx(session_assets_ctx_wall, asset_kind_wall);
    expect_eq(session_selected_asset(), asset_id_nil);
    expect_eq(log.topics, session_topic_assets | session_topic_selection);

    // Restore brush context before pick test
    session_set_assets_ctx(session_assets_ctx_brush, asset_kind_floor);

    // Live-audition pick: begin -> preview -> props -> cancel (0 undo entries!)
    map_id lvl_id = session_map()->active_level;
    size_t h0 = hist_count(session_hist());
    expect(!session_pick_begin_level_bg(map_id_nil));

    session_test_log_reset(&log);
    expect(session_pick_begin_level_bg(lvl_id));
    expect(session_pick_active());
    expect_eq(session_picking_level_bg(), lvl_id);
    expect(!session_pick_can_apply());
    expect_gt(session_pick_target_label().len, 0U);
    expect_eq(session_assets_ctx(), session_assets_ctx_level_bg);
    expect_str_eq(session_assets_ctx_name(session_assets_ctx()).str, "level_bg");
    expect_eq(log.topics, session_topic_pick | session_topic_assets);
    expect(!session_pick_apply()); // Cannot apply before previewing an asset

    session_test_log_reset(&log);
    expect(session_pick_preview_asset(id_stone));
    expect(session_pick_can_apply());
    expect_eq(log.topics, session_topic_pick);

    struct rgba tint = make_rgba(200, 180, 160, 255);
    session_pick_set_level_bg_props(2.5, tint);
    struct session_pick_preview prev = {0};
    expect(session_pick_level_bg_preview(lvl_id, &prev));
    expect(prev.has_asset);
    expect_eq(prev.asset_id, id_stone);
    expect_near(prev.scale, 2.5, 1e-9);
    expect(rgba_eq(prev.tint, tint));
    expect_eq(hist_count(session_hist()), h0);
    expect(strbuf_empty(&map_level_c(session_map(), lvl_id)->bg.asset.uri));

    session_test_log_reset(&log);
    session_pick_cancel();
    expect(!session_pick_active());
    expect_eq(session_assets_ctx(), session_assets_ctx_brush);
    expect_eq(log.topics, session_topic_pick | session_topic_assets);
    expect_eq(hist_count(session_hist()), h0);

    // Live-audition pick: begin -> preview -> props -> apply = single undo step!
    expect(session_pick_begin_level_bg(lvl_id));
    expect(session_pick_preview_asset(id_wood));
    session_pick_set_level_bg_props(1.75, tint);

    session_test_log_reset(&log);
    expect(session_pick_apply());
    expect(!session_pick_active());
    expect_eq(session_assets_ctx(), session_assets_ctx_brush);
    expect_eq(log.topics,
            session_topic_pick | session_topic_assets
            | session_topic_levels | session_topic_history);
    expect_eq(hist_count(session_hist()), h0 + 1U);

    const struct map_level *lvl = map_level_c(session_map(), lvl_id);
    expect_eq(assets_uri_id(strbuf_str(&lvl->bg.asset.uri)), id_wood);
    expect_near(lvl->bg.scale, 1.75, 1e-9);
    expect(rgba_eq(lvl->bg.tint, tint));

    session_undo();
    lvl = map_level_c(session_map(), lvl_id);
    expect(strbuf_empty(&lvl->bg.asset.uri));
    expect_near(lvl->bg.scale, 1.0, 1e-9);

    session_redo();
    lvl = map_level_c(session_map(), lvl_id);
    expect_eq(assets_uri_id(strbuf_str(&lvl->bg.asset.uri)), id_wood);
    expect_near(lvl->bg.scale, 1.75, 1e-9);

    // Active level change cancels an active pick
    expect(session_pick_begin_level_bg(lvl_id));
    expect(session_pick_active());
    map_id lvl2 = session_add_level(str_lit("Basement"), 0);
    expect_ne(lvl2, map_id_nil);
    expect(!session_pick_active());

    session_test_end(&log);
}


// -----------------------------------------------------------------------------
// suite & main
// -----------------------------------------------------------------------------

#include "session/areas_test.c"
#include "session/brushes_test.c"
#include "session/entities_test.c"
#include "session/objects_test.c"
#include "session/lights_test.c"
#include "session/io_test.c"

static const struct test_case session_tests[] = {
    test_case(session_lifecycle_and_tools),
    test_case(session_map_and_levels),
    test_case(session_layers_and_props),
    test_case(session_presets_and_cfg_persistence),
    test_case(session_camera_toggles_and_cursor),
    test_case(session_assets_and_pick),
    test_case(session_selection_and_prune),
    test_case(session_prefs_and_budget),
    test_case(session_entity_undo_and_cascade),
    test_case(session_entity_pick),
    test_case(session_curve_coalesce_portal_remap),
    test_case(session_portal_object_and_kind_mask),
    test_case(session_areas_crud_and_booleans),
    test_case(session_areas_ops_detach_and_layers),
    test_case(session_areas_pick_modes),
    test_case(session_areas_regressions),
    test_case(session_areas_bool_curves),
    test_case(session_objects_and_text_props),
    test_case(session_transform_and_zorder),
    test_case(session_move_entities_to_layer_pos),
    test_case(session_groups_prefab_delete_and_layers),
    test_case(session_clipboard_all_kinds),
    test_case(session_scatter_bake_and_object_pick),
    test_case(session_lights_and_level_env),
    test_case(session_light_cookie_pick_and_presets),
    test_case(session_light_edit_domains),
    test_case(session_brushes_add_and_props),
    test_case(session_brushes_live_strokes),
    test_case(session_brushes_cascades_and_zorder),
    test_case(session_brushes_asset_pick),
    test_case(session_brushes_stroke_interruptions),
    test_case(session_load_save_and_sticky_portable),
    test_case(session_resolver_and_collect_missing),
    test_case(session_export_presets_cfg),
};

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(session),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
