/* portal.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit portal_tool_lbl_w        = 64;
constexpr uint64_t portal_ckey_width    = 0x50525401ULL;
constexpr uint64_t portal_ckey_wtint    = 0x50525402ULL;
constexpr uint64_t portal_ckey_wopacity = 0x50525403ULL;

static const struct ui_dropdown_item portal_light_items[] = {
    { .id = map_portal_closed + 1U, .text = "Closed" },
    { .id = map_portal_open   + 1U, .text = "Open"   },
    { .id = map_portal_window + 1U, .text = "Window" },
};

enum portal_patch_field : uint8_t
{
    portal_field_width = 0,
    portal_field_flipped,
    portal_field_light,
    portal_field_window_tint,
    portal_field_window_opacity,
};

struct portal_tool
{
    struct ui_layout_tree *tree;
    struct map_portal defaults;
    bool snap_to_walls;

    bool inspecting;
    map_id_arr inspect_ids;
    asset_id last_asset_sel;

    bool has_hover;
    struct map_portal preview;
    bool dragging;
    struct pos drag_start_px;
    double drag_arc_s;
    hist_id drag_hist;
    struct map_curve_flat drag_flat;

    ui_node node_window, node_snap;

    struct
    {
        struct chrome_asset_slot asset;
        struct ui_slider width, window_opacity;
        struct ui_checkbox flipped, snap_to_walls;
        struct ui_dropdown light;
        struct ui_color window_tint;
    } ui;
};


// -----------------------------------------------------------------------------
// patch & commit helpers
// -----------------------------------------------------------------------------

static void portal_tool_patch_struct(
        struct map_portal *dst, enum portal_patch_field field, const struct portal_tool *ptl)
{
    switch (field)
    {
    case portal_field_width:          { dst->width = ui_slider_value(&ptl->ui.width); break; }
    case portal_field_flipped:        { dst->flipped = ui_checkbox_checked(&ptl->ui.flipped); break; }
    case portal_field_light:          { dst->light_state = (enum map_portal_light) (ui_dropdown_selected(&ptl->ui.light) - 1U); break; }
    case portal_field_window_tint:    { dst->window_tint = ui_color_value(&ptl->ui.window_tint); break; }
    case portal_field_window_opacity: { dst->window_opacity = ui_slider_value(&ptl->ui.window_opacity); break; }
    }
}

static void portal_tool_apply_field(
        struct portal_tool *ptl, enum portal_patch_field field, struct str label, uint64_t ckey)
{
    if (!ptl->inspecting) {
        portal_tool_patch_struct(&ptl->defaults, field, ptl);
        return;
    }

    const struct map *m = session_map();
    if (!m || !ptl->inspect_ids.len) return;

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_portal_arr vals = {0};
    for (size_t i = 0; i < ptl->inspect_ids.len; ++i) {
        if (!editor_entity_unlocked(m, ptl->inspect_ids.v[i])) continue;
        const struct map_portal *cur = map_portal_get_c(m, ptl->inspect_ids.v[i]);
        if (!cur) continue;
        struct map_portal next = map_portal_clone(cur);
        portal_tool_patch_struct(&next, field, ptl);
        arr_push(&valid, ptl->inspect_ids.v[i]);
        arr_push(&vals, next);
    }
    if (valid.len)
        (void) session_set_portals_props(valid.v, valid.len, vals.v, label, ckey);
    for (size_t i = 0; i < vals.len; ++i) map_portal_free(&vals.v[i]);
}


// -----------------------------------------------------------------------------
// sync
// -----------------------------------------------------------------------------

static void portal_tool_sync(void *ctx, uint32_t dirty)
{
    struct portal_tool *ptl = ctx;
    const struct map *m = session_map();

    if (!ptl->inspecting && (dirty & (session_topic_assets | session_topic_selection))) {
        editor_poll_tool_asset(
                session_tool_portal, asset_kind_portal,
                &ptl->last_asset_sel, &ptl->defaults.asset, nullptr);
    }

    const struct map_portal *src = &ptl->defaults;
    if (ptl->inspecting && m) {
        for (size_t i = 0; i < ptl->inspect_ids.len; ++i) {
            const struct map_portal *p = map_portal_get_c(m, ptl->inspect_ids.v[i]);
            if (p) { src = p; break; }
        }
    }

    editor_asset_slot_sync(
            &ptl->ui.asset, "Portal",
            ptl->inspecting, ptl->inspect_ids.v, ptl->inspect_ids.len,
            &ptl->defaults.asset);
    bool locked = ptl->inspecting && !editor_any_unlocked(m, ptl->inspect_ids.v, ptl->inspect_ids.len);
    ui_widget_disabled(&ptl->ui.width, locked);
    ui_widget_disabled(&ptl->ui.flipped, locked);
    ui_widget_disabled(&ptl->ui.light, locked);
    ui_widget_disabled(&ptl->ui.window_tint, locked);
    ui_widget_disabled(&ptl->ui.window_opacity, locked);

    ui_slider_set(&ptl->ui.width, locus_bound(src->width, 0.2, 8.0));
    ui_checkbox_set_checked(&ptl->ui.flipped, src->flipped);
    (void) ui_dropdown_select(&ptl->ui.light, (uint64_t) src->light_state + 1U);
    if (!ui_color_is_open(&ptl->ui.window_tint))
        ui_color_set(&ptl->ui.window_tint, src->window_tint);
    ui_slider_set(&ptl->ui.window_opacity, locus_bound(src->window_opacity, 0.0, 1.0));
    ui_checkbox_set_checked(&ptl->ui.snap_to_walls, ptl->snap_to_walls);

    if (ptl->tree) {
        ui_node_visible(ptl->tree, ptl->node_window, src->light_state == map_portal_window);
        ui_node_visible(ptl->tree, ptl->node_snap, !ptl->inspecting);
        ui_layout_tree_dirty(ptl->tree);
    }
}


// -----------------------------------------------------------------------------
// panel & canvas events
// -----------------------------------------------------------------------------

static void portal_tool_panel_event(void *ctx)
{
    struct portal_tool *ptl = ctx;

    editor_asset_slot_event(
            &ptl->ui.asset, asset_kind_portal,
            ptl->inspecting, ptl->inspect_ids.v, ptl->inspect_ids.len);

    enum ui_slider_ev wev = ui_slider_poll(&ptl->ui.width);
    if (wev & ui_slider_ev_changed)
        portal_tool_apply_field(ptl, portal_field_width, str_lit("Edit Portal Width"), portal_ckey_width);
    if (wev & ui_slider_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&ptl->ui.flipped))
        portal_tool_apply_field(ptl, portal_field_flipped, str_lit("Flip Portal"), 0);

    if (ui_dropdown_event(&ptl->ui.light)) {
        portal_tool_apply_field(ptl, portal_field_light, str_lit("Edit Portal Light"), 0);
        portal_tool_sync(ptl, 0);
    }

    enum ui_color_ev wcev = ui_color_poll(&ptl->ui.window_tint);
    if (wcev & ui_color_ev_changed)
        portal_tool_apply_field(ptl, portal_field_window_tint, str_lit("Edit Window Tint"), portal_ckey_wtint);
    if (wcev & ui_color_ev_done) session_coalesce_break();

    enum ui_slider_ev woev = ui_slider_poll(&ptl->ui.window_opacity);
    if (woev & ui_slider_ev_changed)
        portal_tool_apply_field(ptl, portal_field_window_opacity, str_lit("Edit Window Opacity"), portal_ckey_wopacity);
    if (woev & ui_slider_ev_done) session_coalesce_break();

    if (!ptl->inspecting && ui_checkbox_event(&ptl->ui.snap_to_walls))
        ptl->snap_to_walls = ui_checkbox_checked(&ptl->ui.snap_to_walls);
}

static void portal_tool_handle_keys(struct portal_tool *ptl)
{
    if (ui_focus_is_text_input() || ui_overlay_active()) return;
    ev_foreach_key(ev) {
        if (ev->state != ev_state_down || (ev->mods & ui_shortcut_mod_mask)) continue;
        if (ev->c == 'f' || ev->c == 'F') {
            ev_consume_key(ev);
            ptl->defaults.flipped = !ptl->defaults.flipped;
            ptl->preview.flipped = ptl->defaults.flipped;
            ui_checkbox_set_checked(&ptl->ui.flipped, ptl->defaults.flipped);
        }
        else if (ev->c == ev_key_escape && ptl->dragging) {
            ev_consume_key(ev);
            ptl->dragging = false;
            map_curve_flat_free(&ptl->drag_flat);
        }
    }
}

static void portal_tool_handle_wheel(struct portal_tool *ptl, bool snapped)
{
    ev_foreach_scroll(ev) {
        if (ev_mods_has(ev->mods, ev_mods_ctrl) || ev->dy == 0.0) continue;

        if (ev_mods_has(ev->mods, ev_mods_alt)) {
            ptl->defaults.width = locus_bound(ptl->defaults.width + ev->dy * 0.1, 0.2, 8.0);
            ptl->preview.width = ptl->defaults.width;
            ui_slider_set(&ptl->ui.width, ptl->defaults.width);
        }
        else if (!snapped) {
            double step = ev_mods_has(ev->mods, ev_mods_shift) ? (M_PI / 180.0) : (M_PI / 12.0);
            ptl->defaults.angle = fmod(ptl->defaults.angle + ev->dy * step, 2.0 * M_PI);
            ptl->preview.angle = ptl->defaults.angle;
        }
        else {
            ptl->defaults.flipped = !ptl->defaults.flipped;
            ptl->preview.flipped = ptl->defaults.flipped;
            ui_checkbox_set_checked(&ptl->ui.flipped, ptl->defaults.flipped);
        }
        ev_consume_scroll(ev);
    }
}

static void portal_tool_drag_update(
        struct portal_tool *ptl, const struct map *m, struct pos mp)
{
    hist_id cur_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    const struct map_wall *host = map_wall_get_c(m, ptl->preview.host_id);
    if (cur_hist != ptl->drag_hist || !host ||
        !editor_layer_unlocked_visible(m, host->layer_id, true))
    {
        ptl->dragging = false;
        map_curve_flat_free(&ptl->drag_flat);
        return;
    }

    double dx = (double) mp.x - (double) ptl->drag_start_px.x;
    double dy = (double) mp.y - (double) ptl->drag_start_px.y;
    if ((dx * dx + dy * dy) > 16.0) {
        struct map_curve_sample smp = {0};
        if (map_curve_closest(&ptl->drag_flat, editor_screen_to_world(mp), &smp, nullptr)) {
            double dist = fabs(smp.arc_s - ptl->drag_arc_s);
            if (ptl->drag_flat.closed && ptl->drag_flat.total_len > 0.0)
                dist = locus_min(dist, ptl->drag_flat.total_len - dist);
            ptl->preview.width = locus_bound(2.0 * dist, 0.2, 8.0);
        }
    }
    else {
        ptl->preview.width = ptl->defaults.width;
    }
    ptl->preview.flipped = ptl->defaults.flipped;

    if (editor_left_released()) {
        map_id id = session_add_portal(host->layer_id, &ptl->preview);
        if (id != map_id_nil) session_select_set(&id, 1);
        ptl->dragging = false;
        map_curve_flat_free(&ptl->drag_flat);
    }
}

static void portal_tool_canvas_event(void *ctx, struct rect area)
{
    struct portal_tool *ptl = ctx;
    const struct map *m = session_map();
    if (ptl->inspecting || !m) return;

    portal_tool_handle_keys(ptl);

    struct pos mp = ev_mouse_pos();
    bool in_area = rect_contains(area, mp) && !chrome_point_occluded(mp) && !ui_capture_any();
    double ppc = editor_px_per_cell();

    if (ptl->dragging) { portal_tool_drag_update(ptl, m, mp); return; }
    if (!in_area) { ptl->has_hover = false; return; }

    struct pt wp = editor_screen_to_world(mp);
    bool try_wall = ptl->snap_to_walls && !ev_mods_has(ev_mods(), ev_mods_alt);
    double r = (ppc > 0.0) ? locus_max(18.0 / ppc, 0.5) : 0.5;

    map_id wall_id = map_id_nil;
    uint32_t seg_ix = 0;
    double seg_t = 0.0;
    bool snapped = try_wall && editor_find_wall_snap(m, wp, r, &wall_id, &seg_ix, &seg_t, nullptr);

    map_portal_free(&ptl->preview);
    ptl->preview = map_portal_clone(&ptl->defaults);
    ptl->has_hover = true;
    if (snapped) {
        ptl->preview.host_id = wall_id;
        ptl->preview.seg_ix = seg_ix;
        ptl->preview.seg_t = seg_t;
    }
    else {
        ptl->preview.pos = editor_effective_snap() ? map_grid_snap(&m->grid, wp) : wp;
    }

    portal_tool_handle_wheel(ptl, snapped);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        if (snapped) {
            const struct map_wall *host = map_wall_get_c(m, wall_id);
            if (!host) return;
            ptl->dragging = true;
            ptl->drag_start_px = mp;
            ptl->drag_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
            map_curve_flat_free(&ptl->drag_flat);
            (void) map_curve_flatten(&host->curve, editor_curve_tol(ppc), &ptl->drag_flat);
            (void) map_curve_seg_to_arc(&ptl->drag_flat, seg_ix, seg_t, &ptl->drag_arc_s);
            return;
        }

        const struct map_layer *lyr = map_active_layer((struct map *) m);
        if (!lyr || lyr->locked) { chrome_log(st_warn, "Active layer is locked"); return; }
        map_id id = session_add_portal(lyr->id, &ptl->preview);
        if (id != map_id_nil) session_select_set(&id, 1);
        return;
    }
}

static void portal_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct portal_tool *ptl = ctx;
    const struct map *m = session_map();
    if (ptl->inspecting || !ptl->has_hover || !m) return;

    render_clip_push(area);
    if (ptl->preview.host_id != map_id_nil) {
        const struct map_wall *host = map_wall_get_c(m, ptl->preview.host_id);
        if (host) {
            locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
            map_wall_portals_collect(m, host->id, &anchored);
            arr_push(&anchored, &ptl->preview);
            editor_draw_wall_preview(base, host, anchored.v, anchored.len);
            editor_draw_portal_preview(base + 1, &ptl->preview, host);
        }
    }
    else {
        editor_draw_portal_preview(base, &ptl->preview, nullptr);
    }
    render_clip_pop();
}


// -----------------------------------------------------------------------------
// lifecycle, build & vtable
// -----------------------------------------------------------------------------

static void *portal_tool_init(enum session_tool)
{
    struct portal_tool *ptl = mem_alloc_t(ptl);
    struct map_portal def = map_portal_default();
    *ptl = (struct portal_tool) {
        .defaults = def,
        .snap_to_walls = true,
        .node_window = ui_node_nil,
        .node_snap = ui_node_nil,
        .ui = {
            .asset = chrome_asset_slot(.kind = asset_kind_portal, .id = "asset", .tooltip = "Select or audition portal asset"),
            .width = ui_slider(.value = def.width, .min = 0.2, .max = 8.0, .step = 0.05, .precision = 2, .unit = " g", .id = "width"),
            .flipped = ui_checkbox(.text = "Flip", .id = "flipped"),
            .light = ui_dropdown(.items = portal_light_items, .len = array_len(portal_light_items), .selected = def.light_state + 1U, .id = "light"),
            .window_tint = ui_color(.value = def.window_tint, .alpha = true, .show_hex = true, .id = "window_tint"),
            .window_opacity = ui_slider(.value = def.window_opacity, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "window_opacity"),
            .snap_to_walls = ui_checkbox(.text = "Snap to Walls", .checked = true, .id = "snap_to_walls"),
        },
    };
    return ptl;
}

static void portal_tool_free(void *ctx)
{
    struct portal_tool *ptl = ctx;
    if (!ptl) return;
    map_portal_free(&ptl->defaults);
    map_portal_free(&ptl->preview);
    map_curve_flat_free(&ptl->drag_flat);
    arr_free(&ptl->inspect_ids);
    chrome_asset_slot_free(&ptl->ui.asset);
    ui_slider_free(&ptl->ui.width);
    ui_checkbox_free(&ptl->ui.flipped);
    ui_dropdown_free(&ptl->ui.light);
    ui_color_free(&ptl->ui.window_tint);
    ui_slider_free(&ptl->ui.window_opacity);
    ui_checkbox_free(&ptl->ui.snap_to_walls);
    mem_free(ptl);
}

static void portal_tool_cancel_drag(void *ctx)
{
    struct portal_tool *ptl = ctx;
    ptl->dragging = false;
    map_curve_flat_free(&ptl->drag_flat);
}

static void portal_tool_exit(void *ctx)
{
    struct portal_tool *ptl = ctx;
    ptl->has_hover = false;
    portal_tool_cancel_drag(ptl);
}

static void portal_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct portal_tool *ptl = ctx;
    if (!ids || !len) { ptl->inspecting = false; arr_clear(&ptl->inspect_ids); return; }
    ptl->inspecting = true;
    ptl->has_hover = false;
    ptl->dragging = false;
    map_curve_flat_free(&ptl->drag_flat);
    arr_clear(&ptl->inspect_ids);
    for (size_t i = 0; i < len; ++i) arr_push(&ptl->inspect_ids, ids[i]);
}

static void portal_tool_build(void *ctx, struct ui_layout_tree *tree, struct ui_panel *)
{
    struct portal_tool *ptl = ctx;
    ptl->tree = tree;

    ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
        ui_item(&ptl->ui.asset, .w = ui_grow(1));
        ui_form(portal_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Width", &ptl->ui.width);
            ui_field("Light", &ptl->ui.light);
        }
        ui_form(portal_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &ptl->node_window) {
            ui_field("W.Tint",  &ptl->ui.window_tint);
            ui_field("Opacity", &ptl->ui.window_opacity);
        }
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) { ui_item(&ptl->ui.flipped); }
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center, .handle = &ptl->node_snap) { ui_item(&ptl->ui.snap_to_walls); }
    }
}

const struct editor_tool_ops editor_portal_tool_ops = {
    .topics = session_topic_assets
        | session_topic_selection
        | session_topic_entities
        | session_topic_pick
        | session_topic_layers,
    .init          = portal_tool_init,
    .free          = portal_tool_free,
    .exit          = portal_tool_exit,
    .build         = portal_tool_build,
    .sync          = portal_tool_sync,
    .panel_event   = portal_tool_panel_event,
    .canvas_event  = portal_tool_canvas_event,
    .canvas_render = portal_tool_canvas_render,
    .cancel_drag   = portal_tool_cancel_drag,
    .set_inspect   = portal_tool_set_inspect,
};