/* editor_test.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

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

static void editor_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    engine_step();
}

static struct ui_label *editor_tool_label_widget(const char *id)
{
    struct ui_panel *p = ui_focus_panel();
    if (!p) return nullptr;
    return (struct ui_label *) ui_layout_find_id(&p->layout, make_str_cstr(id));
}


// -----------------------------------------------------------------------------
// history-backed map, level & layer mutations
// -----------------------------------------------------------------------------

static void t_editor_hist_map_and_grid(void)
{
    ux_test_begin();

    struct map *m = ux_editor_map();
    struct hist_tree *h = ux_editor_hist();
    require_not_null(m);
    require_not_null(h);
    expect(map_validate(m));
    expect(ux_editor_dirty()); // Unsaved new map until marked saved
    hist_mark_saved(h);
    expect(!ux_editor_dirty());
    expect_str_eq(strbuf_cstr(&m->name), "Untitled");

    // Map rename: invalid names rejected, unchanged is no-op, valid pushes history.
    uint32_t mg0 = ux_editor_map_gen();
    expect(!ux_editor_set_map_name(str_nil()));
    expect(!ux_editor_set_map_name(make_str("bad\0name", 8)));
    char too_long[map_name_max + 4];
    memset(too_long, 'a', sizeof(too_long));
    expect(!ux_editor_set_map_name(make_str(too_long, map_name_max + 1)));
    expect(ux_editor_set_map_name(str_lit("Untitled")));
    expect_eq(ux_editor_map_gen(), mg0);
    expect(!ux_editor_dirty());

    expect(ux_editor_set_map_name(str_lit("Moonstone Keep")));
    expect(ux_editor_dirty());
    expect_gt(ux_editor_map_gen(), mg0);
    expect_str_eq(strbuf_cstr(&m->name), "Moonstone Keep");

    // Grid props + coalescing + coalesce_break.
    struct map_grid g1 = m->grid;
    g1.cell_scale = 10.0;
    expect(ux_editor_set_grid_props(&g1, 42));
    size_t cnt_after_g1 = hist_count(h);

    struct map_grid g2 = g1;
    g2.cell_scale = 15.0;
    g2.line = map_grid_line_dashed;
    expect(ux_editor_set_grid_props(&g2, 42));
    expect_eq(hist_count(h), cnt_after_g1);
    expect_near(m->grid.cell_scale, 15.0, 1e-9);
    expect_eq(m->grid.line, map_grid_line_dashed);

    // Mismatched w/h rejected by set_grid_props.
    struct map_grid bad_dim = g2;
    bad_dim.w += 2;
    expect(!ux_editor_set_grid_props(&bad_dim, 42));

    ux_editor_coalesce_break();
    struct map_grid g3 = g2;
    g3.kind = map_grid_hex_pointy;
    expect(ux_editor_set_grid_props(&g3, 42));
    expect_eq(hist_count(h), cnt_after_g1 + 1U);

    // Undo reverts g3 -> g2/g1 coalesced node -> "Moonstone Keep" -> "Untitled".
    ux_editor_undo();
    expect_eq(m->grid.kind, map_grid_square);
    expect_eq(m->grid.line, map_grid_line_dashed);
    ux_editor_undo();
    expect_near(m->grid.cell_scale, map_grid_default_cell_scale, 1e-9);
    expect_eq(m->grid.line, map_grid_line_solid);
    ux_editor_undo();
    expect_str_eq(strbuf_cstr(&m->name), "Untitled");
    expect(!ux_editor_dirty());

    // 4-edge resize + undo/redo.
    expect(ux_editor_resize_map(0, 0, 0, 0));
    uint32_t w0 = m->grid.w, h0 = m->grid.h;
    expect(ux_editor_resize_map(2, 1, 3, 4));
    expect_eq(m->grid.w, w0 + 5U);
    expect_eq(m->grid.h, h0 + 5U);
    expect(map_validate(m));
    ux_editor_undo();
    expect_eq(m->grid.w, w0);
    expect_eq(m->grid.h, h0);
    ux_editor_redo();
    expect_eq(m->grid.w, w0 + 5U);
    expect_eq(m->grid.h, h0 + 5U);

    ux_test_end();
}

static void t_editor_hist_levels_and_branching(void)
{
    ux_test_begin();

    struct map *m = ux_editor_map();
    struct hist_tree *h = ux_editor_hist();
    require_not_null(m);
    require_not_null(h);
    map_id lvl1 = m->levels.v[0].id;

    // Cannot delete the only remaining level.
    expect(!ux_editor_del_level(lvl1));

    // Add level 2, move, rename, set bg with coalescing.
    map_id lvl2 = ux_editor_add_level(str_lit("Upper Floor"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect_eq(m->levels.len, 2U);
    expect_eq(m->active_level, lvl2);
    expect(map_validate(m));

    expect(ux_editor_move_level(lvl2, 0));
    expect_eq(m->levels.v[0].id, lvl2);
    expect_eq(m->levels.v[1].id, lvl1);

    expect(ux_editor_rename_level(lvl2, str_lit("Roof")));
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Roof");

    expect(ux_editor_set_level_bg(
            lvl2, str_lit("fs:default/a.png"), 128, 128, 1.0, rgba_white(), false, 77));
    size_t cnt_bg = hist_count(h);
    expect(ux_editor_set_level_bg(
            lvl2, str_lit("fs:default/b.png"), 256, 256, 2.0, rgba_white(), true, 77));
    expect_eq(hist_count(h), cnt_bg);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->bg.asset.uri), "fs:default/b.png");
    expect(map_level_c(m, lvl2)->bg.blur_below);

    // Bookmark + delete level + undo preserves exact map_id and index, and clears bg pick.
    ux_editor_begin_level_bg_pick(lvl2);
    expect_eq(ux_editor_picking_level_bg(), lvl2);
    expect(ux_editor_del_level(lvl2));
    expect_eq(ux_editor_picking_level_bg(), map_id_nil);
    expect_eq(m->levels.len, 1U);
    expect_eq(m->levels.v[0].id, lvl1);

    ux_editor_undo();
    expect_eq(m->levels.len, 2U);
    expect_eq(m->levels.v[0].id, lvl2);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Roof");
    expect(map_validate(m));

    // Branching + hist_jump + bookmarks.
    hist_id branch_a = hist_current(h);
    ux_editor_add_bookmark(str_lit("roof_done"));
    expect_eq(hist_bookmark_count(h), 1U);

    ux_editor_undo(); // back to before bg
    ux_editor_undo(); // back to before rename ("Upper Floor")
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Upper Floor");
    expect(ux_editor_rename_level(lvl2, str_lit("Attic")));
    hist_id branch_b = hist_current(h);
    expect_ne(branch_a, branch_b);

    ux_editor_jump_hist(branch_a);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Roof");
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->bg.asset.uri), "fs:default/b.png");
    ux_editor_jump_hist(branch_b);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl2)->name), "Attic");
    expect(strbuf_empty(&map_level_c(m, lvl2)->bg.asset.uri));

    ux_editor_del_bookmark(str_lit("roof_done"));
    expect_eq(hist_bookmark_count(h), 0U);
    expect(map_validate(m));

    ux_test_end();
}

static void t_editor_hist_layers_and_slots(void)
{
    ux_test_begin();

    struct map *m = ux_editor_map();
    struct hist_tree *h = ux_editor_hist();
    require_not_null(m);
    require_not_null(h);
    const struct map_level *lvl = map_active_level_c(m);
    require_not_null(lvl);
    require(expect_ge(lvl->layers.len, 2U));

    // Find an existing layer with a non-zero slot (e.g. slot 1).
    map_id slot1_owner = map_id_nil;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].slot == 1) { slot1_owner = lvl->layers.v[i].id; break; }
    }
    require(expect_ne(slot1_owner, map_id_nil));

    // Adding a layer claiming slot 1 displaces the previous owner; undoing restores it!
    struct map_layer_def def = {
        .name = strbuf_from(str_lit("Custom Decor")),
        .shadow_h = 2.5,
        .slot = 1,
        .visible = true,
        .locked = false,
        .printable = true,
    };
    map_id added = ux_editor_add_layer(lvl->id, &def, 0);
    map_layer_def_free(&def);
    require(expect_ne(added, map_id_nil));
    expect_eq(map_layer_c(m, added, nullptr)->slot, 1U);
    expect_eq(map_layer_c(m, slot1_owner, nullptr)->slot, 0U);
    expect_eq(lvl->active_layer, added);

    ux_editor_undo();
    expect_null(map_layer_c(m, added, nullptr));
    expect_eq(map_layer_c(m, slot1_owner, nullptr)->slot, 1U);
    ux_editor_redo();
    expect_eq(map_layer_c(m, added, nullptr)->id, added);
    expect_eq(map_layer_c(m, added, nullptr)->slot, 1U);
    expect_eq(map_layer_c(m, slot1_owner, nullptr)->slot, 0U);

    // Set layer slot onto another owner's slot -> undo restores displaced sibling slot.
    map_id slot2_owner = map_id_nil;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].slot == 2) { slot2_owner = lvl->layers.v[i].id; break; }
    }
    require(expect_ne(slot2_owner, map_id_nil));

    expect(ux_editor_set_layer_slot(added, 2));
    expect_eq(map_layer_c(m, added, nullptr)->slot, 2U);
    expect_eq(map_layer_c(m, slot2_owner, nullptr)->slot, 0U);
    ux_editor_undo();
    expect_eq(map_layer_c(m, added, nullptr)->slot, 1U);
    expect_eq(map_layer_c(m, slot2_owner, nullptr)->slot, 2U);

    // Move, rename, height (coalesced), visible, locked, printable, delete + undo.
    size_t last_ix = lvl->layers.len - 1U;
    expect(ux_editor_move_layer(added, last_ix));
    expect_eq(map_layer_index(lvl, added), last_ix);

    expect(ux_editor_rename_layer(added, str_lit("Props Top")));
    expect_str_eq(strbuf_cstr(&map_layer_c(m, added, nullptr)->name), "Props Top");

    expect(ux_editor_set_layer_height(added, 3.0, 99));
    size_t h_cnt = hist_count(h);
    expect(ux_editor_set_layer_height(added, 6.0, 99));
    expect_eq(hist_count(h), h_cnt);
    expect_near(map_layer_c(m, added, nullptr)->shadow_h, 6.0, 1e-9);

    expect(ux_editor_set_layer_visible(added, false));
    expect(!map_layer_c(m, added, nullptr)->visible);
    expect(ux_editor_set_layer_locked(added, true));
    expect(map_layer_c(m, added, nullptr)->locked);
    expect(ux_editor_set_layer_printable(added, false));
    expect(!map_layer_c(m, added, nullptr)->printable);

    expect(ux_editor_del_layer(added));
    expect_null(map_layer_c(m, added, nullptr));
    ux_editor_undo();
    const struct map_layer *restored = map_layer_c(m, added, nullptr);
    require_not_null(restored);
    expect_eq(restored->id, added);
    expect(!restored->visible);
    expect(restored->locked);
    expect(!restored->printable);

    // Cannot delete last remaining layer; invalid height/slot/name rejected.
    while (lvl->layers.len > 1)
        expect(ux_editor_del_layer(lvl->layers.v[0].id));
    expect(!ux_editor_del_layer(lvl->layers.v[0].id));
    expect(!ux_editor_set_layer_slot(lvl->layers.v[0].id, map_layer_slots + 1));
    expect(!ux_editor_set_layer_height(lvl->layers.v[0].id, -1.0, 0));
    expect(!ux_editor_set_layer_height(lvl->layers.v[0].id, NAN, 0));
    expect(!ux_editor_rename_layer(lvl->layers.v[0].id, str_nil()));
    expect(map_validate(m));

    ux_test_end();
}


// -----------------------------------------------------------------------------
// camera pan, zoom, ruler & status toggles
// -----------------------------------------------------------------------------

static void t_editor_camera_pan_and_zoom(void)
{
    ux_test_begin();
    engine_step();

    struct rect canvas = ux_elem_rect(ux_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(canvas.x + canvas.w / 2, canvas.y + canvas.h / 2);
    double z0 = ux_editor_zoom();
    expect_near(z0, 0.75, 1e-9);

    // Move mouse to center and record baseline world coords.
    ev_inject_mouse(mid, true);
    engine_step();
    bool in_canvas = false;
    struct pt w0 = ux_editor_cursor_world(&in_canvas);
    expect(in_canvas);

    // Short right-click (<= 4px drag) does NOT pan.
    editor_drag_at(ev_button_right, mid, make_pos(mid.x + 4, mid.y), ev_mods_nil);
    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w_short = ux_editor_cursor_world(&in_canvas);
    expect_near(w_short.x, w0.x, 1e-9);
    expect_near(w_short.y, w0.y, 1e-9);

    // Middle-click / middle-drag does NOT pan.
    editor_drag_at(ev_button_middle, mid, make_pos(mid.x + 80, mid.y + 40), ev_mods_nil);
    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w_mid = ux_editor_cursor_world(&in_canvas);
    expect_near(w_mid.x, w0.x, 1e-9);
    expect_near(w_mid.y, w0.y, 1e-9);

    // Right-drag > 4px pans camera by (-dx/s, -dy/s).
    editor_drag_at(ev_button_right, mid, make_pos(mid.x + 48, mid.y + 24), ev_mods_nil);
    ev_inject_mouse(mid, true);
    engine_step();
    double s = z0 * 64.0;
    struct pt w_rpan = ux_editor_cursor_world(&in_canvas);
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
    struct pt w_span = ux_editor_cursor_world(&in_canvas);
    expect_near(w_span.x, w0.x, 1e-9);
    expect_near(w_span.y, w0.y, 1e-9);

    // Bare wheel zooms in Select/Area/Path/Wall/Text, and does NOT zoom in Brush/Portal/Object/Light.
    static const enum ux_tool bare_zoom_tools[] = {
        ux_tool_select, ux_tool_area, ux_tool_path, ux_tool_wall, ux_tool_text,
    };
    static const enum ux_tool bare_nozoom_tools[] = {
        ux_tool_brush, ux_tool_portal, ux_tool_object, ux_tool_light,
    };

    struct pos pivot = make_pos(mid.x + 120, mid.y - 60);
    for (size_t i = 0; i < array_len(bare_zoom_tools); ++i) {
        ux_editor_set_tool(bare_zoom_tools[i], false);
        ux_editor_set_zoom(1.0);
        editor_scroll_at(pivot, 1.0, ev_mods_nil);
        expect_gt(ux_editor_zoom(), 1.0);
    }
    for (size_t i = 0; i < array_len(bare_nozoom_tools); ++i) {
        ux_editor_set_tool(bare_nozoom_tools[i], false);
        ux_editor_set_zoom(1.0);
        editor_scroll_at(pivot, 1.0, ev_mods_nil);
        expect_near(ux_editor_zoom(), 1.0, 1e-9);

        // Ctrl+Wheel zooms-to-cursor in ALL tools while keeping pivot world coords fixed.
        ev_inject_mouse(pivot, true);
        engine_step();
        struct pt pivot_world_before = ux_editor_cursor_world(nullptr);
        editor_scroll_at(pivot, 2.0, ev_mods_ctrl);
        expect_gt(ux_editor_zoom(), 1.0);
        struct pt pivot_world_after = ux_editor_cursor_world(nullptr);
        expect_near(pivot_world_after.x, pivot_world_before.x, 1e-6);
        expect_near(pivot_world_after.y, pivot_world_before.y, 1e-6);
    }

    // Keyboard shortcuts: '=', '-', Ctrl+0 (fit), Ctrl+1 (100%).
    ux_editor_set_tool(ux_tool_select, false);
    ux_editor_set_zoom(1.0);
    ux_test_press_key('=', ev_mods_nil);
    double z_in = ux_editor_zoom();
    expect_gt(z_in, 1.0);
    ux_test_press_key('-', ev_mods_nil);
    expect_near(ux_editor_zoom(), 1.0, 1e-9);

    ux_test_press_key('0', ev_mods_ctrl);
    double z_fit = ux_editor_zoom();
    expect_lt(z_fit, 1.0);

    ux_test_press_key('1', ev_mods_ctrl);
    expect_near(ux_editor_zoom(), 1.0, 1e-9);

    // Cursor cell and center_on helpers.
    ux_editor_center_on(make_pt(4.5, 6.5));
    ev_inject_mouse(mid, true);
    engine_step();
    struct map_cell cell = ux_editor_cursor_cell(&in_canvas);
    expect(in_canvas);
    expect_eq(cell.col, 4);
    expect_eq(cell.row, 6);

    ux_test_end();
}

static void t_editor_ruler_toggles_and_slots(void)
{
    ux_test_begin();
    engine_step();

    // Status toggles via keyboard shortcuts (';', 'G', 'U') and setters.
    expect(ux_editor_snap());
    ux_test_press_key(';', ev_mods_nil);
    expect(!ux_editor_snap());
    ux_test_press_key(';', ev_mods_nil);
    expect(ux_editor_snap());

    expect(ux_editor_grid());
    ux_test_press_key('g', ev_mods_nil);
    expect(!ux_editor_grid());
    ux_test_press_key('g', ev_mods_nil);
    expect(ux_editor_grid());

    expect(!ux_editor_lighting());
    ux_editor_set_lighting(true);
    expect(ux_editor_lighting());
    expect(!ux_editor_coords_on_cursor());
    ux_editor_set_coords_on_cursor(true);
    expect(ux_editor_coords_on_cursor());
    expect(!ux_editor_highlight_active());
    ux_editor_set_highlight_active(true);
    expect(ux_editor_highlight_active());

    // Ruler toggle pushes editor.ruler scope; drag consumes left button; Esc exits Ruler.
    expect(!ux_editor_ruler());
    expect(!ui_scope_is_active(ux_scope_editor_ruler));
    ux_test_press_key('u', ev_mods_nil);
    expect(ux_editor_ruler());
    expect(ui_scope_is_active(ux_scope_editor_ruler));

    struct rect canvas = ux_elem_rect(ux_view_editor, str_lit("canvas"));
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

    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ux_editor_ruler());
    expect(!ui_scope_is_active(ux_scope_editor_ruler));

    // Alt+1..4 activate matching layer slots on active level.
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = map_active_level_c(m);
    require_not_null(lvl);
    for (uint8_t s = 1; s <= 4; ++s) {
        map_id owner = map_id_nil;
        for (size_t i = 0; i < lvl->layers.len; ++i) {
            if (lvl->layers.v[i].slot == s) { owner = lvl->layers.v[i].id; break; }
        }
        if (!owner) continue;
        ux_test_press_key((uint16_t) ('0' + s), ev_mods_alt);
        expect_eq(lvl->active_layer, owner);
    }

    ux_test_end();
}


// -----------------------------------------------------------------------------
// tool switching, drawer pin state machine & assets context isolation
// -----------------------------------------------------------------------------

static void t_editor_tools_drawers_and_assets_context(void)
{
    ux_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);
    assets_test_inject_fixture(&f, nullptr);
    engine_step();

    // Initial state: Select tool, left/right drawers closed, assets_pin_auto.
    expect_eq(ux_editor_tool(), ux_tool_select);
    expect_eq(ux_editor_assets_pin(), ux_assets_pin_auto);
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);

    // Rail click opens ux_view_tool and syncs label/shortcut; clicking active tool toggles closed.
    ux_editor_set_tool(ux_tool_wall, true);
    engine_step();
    expect_eq(ux_editor_tool(), ux_tool_wall);
    expect_eq(ux_slot(ux_slot_left), ux_view_tool);
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);
    expect_str_eq(ux_assets_context().str, "wall");

    // Focus ux_view_tool panel to inspect its synced label widgets; then grab assets grid.
    ux_test_click_elem(test_loc_here(), ux_view_tool, "panel");
    struct ui_label *t_name = editor_tool_label_widget("tool_name");
    struct ui_label *t_sc = editor_tool_label_widget("tool_shortcut");
    require_not_null(t_name);
    require_not_null(t_sc);
    expect_str_eq(ui_str_str(&t_name->str).str, "Wall");
    expect_str_eq(ui_str_str(&t_sc->str).str, "W");

    // Clicking active tool again hides ux_view_tool; clicking again re-opens it.
    ux_editor_set_tool(ux_tool_wall, true);
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    ux_editor_set_tool(ux_tool_wall, true);
    engine_step();
    expect_eq(ux_slot(ux_slot_left), ux_view_tool);

    // Switching tool via keyboard keeps ux_view_tool open and syncs its labels.
    ux_test_press_key('a', ev_mods_nil);
    engine_step();
    expect_eq(ux_editor_tool(), ux_tool_area);
    expect_str_eq(ux_assets_context().str, "area");
    expect_str_eq(ui_str_str(&t_name->str).str, "Area");
    expect_str_eq(ui_str_str(&t_sc->str).str, "A");

    // Per-tool filter profile isolation & persistence + resized width preservation.
    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_search");
    editor_type_str("cobble");
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    expect_eq(grid->count, 1U);

    // Resize Assets panel by dragging its left edge wider by 60px.
    struct rect ap_before = ux_elem_rect(ux_view_assets, str_lit("panel"));
    editor_drag_at(
            ev_button_left,
            make_pos(ap_before.x, ap_before.y + ap_before.h / 2),
            make_pos(ap_before.x - 60, ap_before.y + ap_before.h / 2),
            ev_mods_nil);
    struct rect ap_resized = ux_elem_rect(ux_view_assets, str_lit("panel"));
    expect_eq(ap_resized.w, ap_before.w + 60);

    // Switch to Wall -> "wall" profile starts without "cobble" filter, keeping resized width.
    // Also scrub fuzzy slider while still captured (ui_capture_any() == true) and switch tool
    // immediately so ux_assets_set_context() must force-flush before changing context.
    struct rect fz_r = ux_elem_rect(ux_view_assets, str_lit("assets_fuzzy"));
    require(expect_gt(fz_r.w, 0));
    ev_inject_mouse(make_pos(fz_r.x + 8, fz_r.y + fz_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(fz_r.x + fz_r.w - 8, fz_r.y + fz_r.h / 2), true);
    engine_step();
    expect(ui_capture_any());
    struct ui_slider *fz_sl = (struct ui_slider *)
        ui_layout_find_id(&ap->layout, str_lit("assets_fuzzy"));
    require_not_null(fz_sl);
    double area_fuzzy = ui_slider_value(fz_sl);
    expect_gt(area_fuzzy, 80.0);
    ux_editor_set_tool(ux_tool_wall, false);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect_str_eq(ux_assets_context().str, "wall");
    expect_eq(grid->count, 2U); // stone_wall & stone_wall_end
    expect_eq(ux_elem_rect(ux_view_assets, str_lit("panel")).w, ap_resized.w);

    // Switch to Select (non-asset-backed) -> Assets auto-hides; back to Area ->
    // Assets re-opens with resized width AND restores "cobble" + fuzzy filter!
    ux_test_press_key('v', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    expect_eq(ux_editor_assets_pin(), ux_assets_pin_auto);

    ux_test_press_key('a', ev_mods_nil);
    engine_step();
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);
    expect_eq(ux_elem_rect(ux_view_assets, str_lit("panel")).w, ap_resized.w);
    expect_eq(grid->count, 1U);
    expect_near(ui_slider_value(fz_sl), area_fuzzy, 1.0);

    // Pin closed ('x' while in asset-backed tool): stays closed across asset-backed tools.
    ux_test_press_key('x', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    expect_eq(ux_editor_assets_pin(), ux_assets_pin_closed);
    ux_test_press_key('b', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);

    // Clicking rail.drawer_assets re-opens -> returns to auto; switch to Select, then pin open with 'x'.
    ux_test_click_elem(test_loc_here(), ux_view_rail, "drawer_assets");
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);
    expect_eq(ux_editor_assets_pin(), ux_assets_pin_auto);

    ux_test_press_key('v', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    ux_test_press_key('x', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);
    expect_eq(ux_editor_assets_pin(), ux_assets_pin_open);

    // Stays open across non-asset-backed tools when pinned open.
    ux_test_press_key('t', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);

    // Toggling another left drawer (showcase) replaces tool drawer and restores it on close.
    ux_editor_toggle_left_drawer(ux_view_showcase);
    expect_eq(ux_slot(ux_slot_left), ux_view_showcase);
    ux_editor_toggle_left_drawer(ux_view_showcase);
    expect_eq(ux_slot(ux_slot_left), ux_view_tool);

    // Level background pick opens Assets in "level_bg" context and commits bg on activation.
    const struct map *m = ux_editor_map();
    map_id lvl1 = m->levels.v[0].id;
    ux_editor_begin_level_bg_pick(lvl1);
    engine_step();
    expect_eq(ux_editor_picking_level_bg(), lvl1);
    expect_str_eq(ux_assets_context().str, "level_bg");
    expect_eq(grid->count, 1U); // cobble_floor (asset_kind_floor)

    struct rect tile0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect_gt(tile0.w, 0));
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 2);
    engine_step();
    expect_eq(ux_editor_picking_level_bg(), map_id_nil);
    expect_str_eq(strbuf_cstr(&map_level_c(m, lvl1)->bg.asset.uri),
            "fs:default/textures/terrain/cobble_floor.png");

    ux_test_end();
}


// -----------------------------------------------------------------------------
// headless GL render smoke test
// -----------------------------------------------------------------------------

static void t_editor_headless_render_smoke(void)
{
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    })));
    test_stderr_clear();

    struct assets_db *db = nullptr;
    assets_test_inject_fixture(&f, &db);
    for (int i = 0; i < 200; ++i) {
        (void) assets_db_poll(db);
        (void) assets_db_thumb_get(db, f.id_floor, 1U);
        engine_step();
        if (assets_db_progress(db).thumbs_total == 0 &&
            assets_db_thumb_get(db, f.id_floor, 1U).tex != 0U)
        {
            break;
        }
        assets_test_sleep_ms(2U);
    }
    require(expect_ne(assets_db_thumb_get(db, f.id_floor, 1U).tex, 0U));

    struct map *m = ux_editor_map();
    require_not_null(m);
    map_id lvl1 = m->levels.v[0].id;
    expect(ux_editor_set_level_bg(
            lvl1, str_lit("fs:default/textures/terrain/cobble_floor.png"),
            128, 128, 1.0, rgba_white(), false, 0));
    ux_editor_zoom_fit();
    engine_step();

    locus_cleanup(image_free) struct image img_sq_bg = engine_capture();
    require(!image_is_nil(img_sq_bg));
    expect_eq(glad_glGetError(), ux_gl_no_error);

    // Exercise all square and hex grid line styles cleanly without GL errors.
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
            expect(ux_editor_set_grid_props(&g, 0));
            engine_step();
            expect_eq(glad_glGetError(), ux_gl_no_error);
        }
    }

    // Level 2 transparent background with blur_below = true composites blurred level 1.
    map_id lvl2 = ux_editor_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect(ux_editor_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), false, 0));
    engine_step();
    locus_cleanup(image_free) struct image img_no_blur = engine_capture();

    // Hex grids must cover the full map frame (no sqrt(3)/2 bottom/right gap).
    struct rect canvas = ux_elem_rect(ux_view_editor, str_lit("canvas"));
    ux_editor_set_grid(false);
    engine_step();
    locus_cleanup(image_free) struct image img_no_grid = engine_capture();
    ux_editor_set_grid(true);

    // Map is fitted centered in canvas (24x36 aspect = 2:3); sample bottom & right interior strips.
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
    expect(ux_editor_set_grid_props(&g_hex, 0));
    engine_step();
    locus_cleanup(image_free) struct image img_hex_p = engine_capture();
    expect(ux_test_rects_differ(&img_no_grid, &img_hex_p, bot_strip));

    g_hex.kind = map_grid_hex_flat;
    expect(ux_editor_set_grid_props(&g_hex, 0));
    engine_step();
    locus_cleanup(image_free) struct image img_hex_f = engine_capture();
    expect(ux_test_rects_differ(&img_no_grid, &img_hex_f, right_strip));

    expect(ux_editor_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));
    engine_step();
    locus_cleanup(image_free) struct image img_blur = engine_capture();
    expect_eq(glad_glGetError(), ux_gl_no_error);
    expect(ux_test_rects_differ(&img_no_blur, &img_blur, canvas));

    // Ruler + coords_on_cursor + highlight_active overlays render cleanly and visibly.
    ux_editor_set_coords_on_cursor(true);
    ux_editor_set_highlight_active(true);
    ux_editor_set_ruler(true);
    editor_drag_at(
            ev_button_left,
            make_pos(canvas.x + 200, canvas.y + 180),
            make_pos(canvas.x + 420, canvas.y + 300),
            ev_mods_shift);
    locus_cleanup(image_free) struct image img_overlays = engine_capture();
    expect_eq(glad_glGetError(), ux_gl_no_error);
    expect(ux_test_rects_differ(&img_blur, &img_overlays, canvas));

    // Shift snaps endpoints to grid: a tiny 1px shift within the same snap cell keeps
    // the ruler overlay identical, whereas unsnapped drag changes the rendered line.
    ux_editor_set_coords_on_cursor(false);
    ux_editor_set_zoom(1.0);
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
    expect(!ux_test_rects_differ(&img_snap1, &img_snap2, canvas));

    editor_drag_at(
            ev_button_left,
            make_pos(cx + 6, cy + 6),
            make_pos(cx + 126, cy + 86),
            ev_mods_nil);
    locus_cleanup(image_free) struct image img_free = engine_capture();
    expect(ux_test_rects_differ(&img_snap1, &img_free, canvas));

    // Extreme bg.scale = 1e308 and cell_in = 1e-308 render without NaN or GL errors.
    struct map_grid extreme_g = m->grid;
    expect(ux_editor_set_level_bg(
            lvl1, str_lit("fs:default/textures/terrain/cobble_floor.png"),
            128, 128, 1e308, rgba_white(), false, 0));
    engine_step();
    expect_eq(glad_glGetError(), ux_gl_no_error);
    expect(ux_editor_set_level_bg(
            lvl1, str_lit("fs:default/textures/terrain/cobble_floor.png"),
            128, 128, 1.0, rgba_white(), false, 0));

    extreme_g.cell_in = 1e-308;
    expect(ux_editor_set_grid_props(&extreme_g, 0));
    engine_step();
    expect_eq(glad_glGetError(), ux_gl_no_error);
    expect(ux_editor_set_level_bg(
            lvl1, str_lit("fs:default/textures/terrain/cobble_floor.png"),
            128, 128, 1e308, rgba_white(), false, 0));
    engine_step();
    expect_eq(glad_glGetError(), ux_gl_no_error);

    ux_test_check_stderr(test_loc_here(), true);
    engine_close();
}

static void t_editor_focus_space_pan_log_and_fav(void)
{
    ux_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);
    assets_test_inject_fixture(&f, nullptr);
    engine_step();

    struct rect canvas = ux_elem_rect(ux_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(canvas.x + canvas.w / 2, canvas.y + canvas.h / 2);

    // 1. Pressing 'w', 'm', 'x', or clicking rail tool does NOT steal panel focus,
    //    so Space+Left-drag pans immediately.
    ux_test_press_key('w', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);
    expect_null(ui_focus_panel());

    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w0 = ux_editor_cursor_world(nullptr);
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    engine_step();
    editor_drag_at(ev_button_left, mid, make_pos(mid.x + 48, mid.y), ev_mods_nil);
    ev_inject_key(ev_key_space, ev_state_up, ev_mods_nil);
    engine_step();
    ev_inject_mouse(mid, true);
    engine_step();
    expect_lt(ux_editor_cursor_world(nullptr).x, w0.x - 0.1);

    ux_test_press_key('m', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_left), ux_view_map);
    expect_null(ui_focus_panel());
    struct pt w1 = ux_editor_cursor_world(nullptr);
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    engine_step();
    editor_drag_at(ev_button_left, mid, make_pos(mid.x - 48, mid.y), ev_mods_nil);
    ev_inject_key(ev_key_space, ev_state_up, ev_mods_nil);
    engine_step();
    ev_inject_mouse(mid, true);
    engine_step();
    expect_gt(ux_editor_cursor_world(nullptr).x, w1.x + 0.1);

    ux_test_press_key('x', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    expect_null(ui_focus_panel());
    struct pt w2 = ux_editor_cursor_world(nullptr);
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    engine_step();
    editor_drag_at(ev_button_left, mid, make_pos(mid.x + 48, mid.y), ev_mods_nil);
    ev_inject_key(ev_key_space, ev_state_up, ev_mods_nil);
    engine_step();
    ev_inject_mouse(mid, true);
    engine_step();
    expect_lt(ux_editor_cursor_world(nullptr).x, w2.x - 0.1);

    // Right-click on unoccluded canvas clears panel/input focus and starts right-drag.
    ux_test_click_elem(test_loc_here(), ux_view_map, "map_name");
    expect_not_null(ui_focus_panel());
    expect_not_null(ui_focus_element());
    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w3 = ux_editor_cursor_world(nullptr);
    editor_drag_at(ev_button_right, mid, make_pos(mid.x + 48, mid.y), ev_mods_nil);
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());
    ev_inject_mouse(mid, true);
    engine_step();
    expect_lt(ux_editor_cursor_world(nullptr).x, w3.x - 0.1);
    ux_test_press_key('m', ev_mods_nil);
    ux_test_press_key('x', ev_mods_nil); // restore assets_pin_auto

    // 2. Releasing Space while Ctrl+N modal is open does NOT leave space-pan stuck.
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    engine_step();
    ux_test_press_key('n', ev_mods_ctrl);
    require(expect(!rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("new_map")))));
    ev_inject_key(ev_key_space, ev_state_up, ev_mods_nil);
    engine_step();
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("new_map"))));

    ev_inject_mouse(mid, true);
    engine_step();
    struct pt w_before = ux_editor_cursor_world(nullptr);
    editor_drag_at(ev_button_left, mid, make_pos(mid.x + 64, mid.y + 32), ev_mods_nil);
    ev_inject_mouse(mid, true);
    engine_step();
    expect_near(ux_editor_cursor_world(nullptr).x, w_before.x, 1e-9);
    expect_near(ux_editor_cursor_world(nullptr).y, w_before.y, 1e-9);

    // 3. ux_log_msg handles non-NUL slices and nullptr safely.
    test_stderr_clear();
    static const char slice_buf[6] = { 'a', 'b', 'c', 'X', 'Y', 'Z' };
    ux_log_msg(st_info, slice_buf, 3);
    char log_buf[128] = {0};
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "<inf> abc\n"));
    expect_null(strstr(log_buf, "XYZ"));
    expect(ux_status_log_active());

    test_stderr_clear();
    ux_log_msg(st_warn, nullptr, 0);
    memset(log_buf, 0, sizeof(log_buf));
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "<wrn> "));

    // 4. Switching tools resets Assets selection & scroll, and 'F' never mutates an off-context asset.
    ux_editor_set_tool(ux_tool_wall, false);
    engine_step();
    expect_str_eq(ux_assets_context().str, "wall");

    ux_test_click_elem(test_loc_here(), ux_view_assets, "panel");
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    require(expect(ui_tile_grid_select(grid, f.id_wall)));
    expect_eq(ux_assets_selected(), f.id_wall);

    // Shrink window so grid is scrollable, scroll down, then switch to Area.
    engine_test_resize(make_rect(0, 0, 1280, 260));
    engine_step();
    ui_tile_grid_set_tile_size(grid, 160);
    engine_step();
    struct rect gr = ux_elem_rect(ux_view_assets, str_lit("assets_grid"));
    ev_inject_mouse(make_pos(gr.x + gr.w / 2, gr.y + gr.h / 2), true);
    ev_inject_scroll(0.0, -4.0);
    engine_step();
    expect_gt(grid->scroll.y.off, 0);

    ux_test_press_key('a', ev_mods_nil);
    engine_step();
    expect_str_eq(ux_assets_context().str, "area");
    expect_eq(ux_assets_selected(), asset_id_nil);
    expect_eq(ui_tile_grid_selected(grid), 0U);
    expect_eq(grid->scroll.y.off, 0);

    ux_test_click_elem(test_loc_here(), ux_view_assets, "panel");
    ux_test_press_key('f', ev_mods_nil);
    struct assets_db *db = ux_assets_db();
    struct assets_info info = {0};
    require(assets_db_info(db, f.id_wall, &info));
    expect(!info.favorite);
    require(assets_db_info(db, f.id_floor, &info));
    expect(!info.favorite);

    ux_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case editor_tests[] = {
    test_case(editor_hist_map_and_grid),
    test_case(editor_hist_levels_and_branching),
    test_case(editor_hist_layers_and_slots),
    test_case(editor_camera_pan_and_zoom),
    test_case(editor_ruler_toggles_and_slots),
    test_case(editor_tools_drawers_and_assets_context),
    test_case(editor_headless_render_smoke),
    test_case(editor_focus_space_pan_log_and_fav),
};
