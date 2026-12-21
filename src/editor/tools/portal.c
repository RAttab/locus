/* portal.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit portal_tool_lbl_w        = 64;
constexpr uint64_t portal_ckey_scale    = 0x50525401ULL;
constexpr uint64_t portal_ckey_wtint    = 0x50525402ULL;
constexpr uint64_t portal_ckey_wopacity = 0x50525403ULL;
constexpr uint64_t portal_ckey_cut_w    = 0x50525404ULL;
constexpr uint64_t portal_ckey_wall_off = 0x50525405ULL;
constexpr uint64_t portal_ckey_angle    = 0x50525406ULL;

static const struct ui_dropdown_item portal_light_items[] = {
    { .id = map_portal_closed + 1U, .text = "Closed" },
    { .id = map_portal_open   + 1U, .text = "Open"   },
    { .id = map_portal_window + 1U, .text = "Window" },
};

enum portal_patch_field : uint8_t
{
    portal_field_scale = 0,
    portal_field_angle,
    portal_field_flipped,
    portal_field_cut_wall,
    portal_field_cut_scale,
    portal_field_wall_offset,
    portal_field_light,
    portal_field_window_tint,
    portal_field_window_opacity,
};

struct portal_tool
{
    struct ui_layout_tree layout;
    struct map_portal defaults;
    bool snap_to_walls;
    asset_id last_asset_sel;

    struct
    {
        bool active;
        map_id_arr ids;
    } inspect;

    bool has_hover;
    struct map_portal preview;

    struct
    {
        bool active;
        struct pos start_px;
        double arc_s;
        hist_id hist;
        struct map_curve_flat flat;
    } drag;

    struct
    {
        ui_node window, snap, cut_scale;
    } nodes;

    struct
    {
        struct chrome_asset_slot asset;
        struct ui_slider scale, angle, wall_offset;
        struct ui_checkbox flipped, snap_to_walls;
        struct ui_dropdown light;

        struct
        {
            struct ui_checkbox wall;
            struct ui_slider scale;
        } cut;

        struct
        {
            struct ui_color tint;
            struct ui_slider opacity;
        } window;
    } ui;
};


// -----------------------------------------------------------------------------
// patch & commit helpers
// -----------------------------------------------------------------------------

static double portal_rad_to_deg(double rad)
{
    double deg = fmod(rad * (180.0 / M_PI), 360.0);
    if (deg < 0.0) deg += 360.0;
    if (deg >= 360.0) deg = 0.0;
    return deg;
}

static void portal_tool_patch_struct(
        struct map_portal *dst, enum portal_patch_field field, const struct portal_tool *ptl)
{
    switch (field)
    {
    case portal_field_scale: { dst->scale = ui_slider_value(&ptl->ui.scale); break; }
    case portal_field_angle: {
        double deg = ui_slider_value(&ptl->ui.angle);
        dst->angle = (deg >= 360.0 ? 0.0 : deg) * (M_PI / 180.0);
        break;
    }
    case portal_field_flipped:        { dst->flipped = ui_checkbox_checked(&ptl->ui.flipped); break; }
    case portal_field_cut_wall:       { dst->cut.enabled = ui_checkbox_checked(&ptl->ui.cut.wall); break; }
    case portal_field_cut_scale:      { dst->cut.scale = ui_slider_value(&ptl->ui.cut.scale); break; }
    case portal_field_wall_offset:    { dst->host.offset = ui_slider_value(&ptl->ui.wall_offset); break; }
    case portal_field_light:          { dst->light.state = (enum map_portal_light) (ui_dropdown_selected(&ptl->ui.light) - 1U); break; }
    case portal_field_window_tint:    { dst->light.tint = ui_color_value(&ptl->ui.window.tint); break; }
    case portal_field_window_opacity: { dst->light.opacity = ui_slider_value(&ptl->ui.window.opacity); break; }
    }
}

static void portal_tool_apply_field(
        struct portal_tool *ptl, enum portal_patch_field field, struct str label, uint64_t ckey)
{
    if (!ptl->inspect.active) {
        portal_tool_patch_struct(&ptl->defaults, field, ptl);
        return;
    }

    const struct map *m = session_map();
    if (!m || !ptl->inspect.ids.len) return;

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_portal_arr vals = {0};
    for (size_t i = 0; i < ptl->inspect.ids.len; ++i) {
        if (!editor_entity_unlocked(m, ptl->inspect.ids.v[i])) continue;
        const struct map_portal *cur = map_portal_get_c(m, ptl->inspect.ids.v[i]);
        if (!cur) continue;
        if (field == portal_field_angle && cur->host.id != map_id_nil) continue;
        struct map_portal next = map_portal_clone(cur);
        portal_tool_patch_struct(&next, field, ptl);
        arr_push(&valid, ptl->inspect.ids.v[i]);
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

    if (!ptl->inspect.active && (dirty & (session_topic_assets | session_topic_selection))) {
        editor_poll_tool_asset(
                session_tool_portal, asset_kind_portal,
                &ptl->last_asset_sel, &ptl->defaults.asset, nullptr);
    }

    const struct map_portal *src = &ptl->defaults;
    bool any_free = false;
    if (ptl->inspect.active && m) {
        for (size_t i = 0; i < ptl->inspect.ids.len; ++i) {
            const struct map_portal *p = map_portal_get_c(m, ptl->inspect.ids.v[i]);
            if (!p) continue;
            if (src == &ptl->defaults) src = p;
            if (p->host.id == map_id_nil && editor_entity_unlocked(m, p->id)) any_free = true;
        }
    }

    editor_asset_slot_sync(
            &ptl->ui.asset, "Portal",
            ptl->inspect.active, ptl->inspect.ids.v, ptl->inspect.ids.len,
            &ptl->defaults.asset);
    bool locked = ptl->inspect.active && !editor_any_unlocked(m, ptl->inspect.ids.v, ptl->inspect.ids.len);
    ui_widget_disabled(&ptl->ui.scale, locked);
    ui_widget_disabled(&ptl->ui.angle, locked || (ptl->inspect.active && !any_free));
    ui_widget_disabled(&ptl->ui.flipped, locked);
    ui_widget_disabled(&ptl->ui.cut.wall, locked);
    ui_widget_disabled(&ptl->ui.cut.scale, locked);
    ui_widget_disabled(&ptl->ui.wall_offset, locked);
    ui_widget_disabled(&ptl->ui.light, locked);
    ui_widget_disabled(&ptl->ui.window.tint, locked);
    ui_widget_disabled(&ptl->ui.window.opacity, locked);

    double disp_angle = src->angle;
    if (src->host.id != map_id_nil && m) {
        struct map_wall host_tmp = {0};
        const struct map_wall *host = nullptr;
        struct map_portal_pose pose = {0};
        if (editor_resolve_portal_host(m, src, &host_tmp, &host) &&
            map_portal_pose_eval(src, host, nullptr, &pose))
        {
            disp_angle = pose.angle;
        }
    }

    ui_slider_set(&ptl->ui.scale, locus_bound(src->scale, 0.1, 8.0));
    if (!ui_capture_is(&ptl->ui.angle.w))
        ui_slider_set(&ptl->ui.angle, portal_rad_to_deg(disp_angle));
    ui_checkbox_set_checked(&ptl->ui.flipped, src->flipped);
    ui_checkbox_set_checked(&ptl->ui.cut.wall, src->cut.enabled);
    ui_slider_set(&ptl->ui.cut.scale, locus_bound(src->cut.scale, 0.2, 2.0));
    ui_slider_set(&ptl->ui.wall_offset, locus_bound(src->host.offset, -2.0, 2.0));
    (void) ui_dropdown_select(&ptl->ui.light, (uint64_t) src->light.state + 1U);
    if (!ui_color_is_open(&ptl->ui.window.tint))
        ui_color_set(&ptl->ui.window.tint, src->light.tint);
    ui_slider_set(&ptl->ui.window.opacity, locus_bound(src->light.opacity, 0.0, 1.0));
    ui_checkbox_set_checked(&ptl->ui.snap_to_walls, ptl->snap_to_walls);

    ui_node_visible(&ptl->layout, ptl->nodes.cut_scale, src->cut.enabled);
    ui_node_visible(&ptl->layout, ptl->nodes.window, src->light.state == map_portal_window);
    ui_node_visible(&ptl->layout, ptl->nodes.snap, !ptl->inspect.active);
    ui_layout_tree_dirty(&ptl->layout);
}


// -----------------------------------------------------------------------------
// panel & canvas events
// -----------------------------------------------------------------------------

static void portal_tool_panel_event(void *ctx)
{
    struct portal_tool *ptl = ctx;

    editor_asset_slot_event(
            &ptl->ui.asset, asset_kind_portal,
            ptl->inspect.active, ptl->inspect.ids.v, ptl->inspect.ids.len);

    enum ui_slider_ev sev = ui_slider_poll(&ptl->ui.scale);
    if (sev & ui_slider_ev_changed)
        portal_tool_apply_field(ptl, portal_field_scale, str_lit("Edit Portal Scale"), portal_ckey_scale);
    if (sev & ui_slider_ev_done) session_coalesce_break();

    enum ui_slider_ev aev = ui_slider_poll(&ptl->ui.angle);
    if (aev & ui_slider_ev_changed)
        portal_tool_apply_field(ptl, portal_field_angle, str_lit("Edit Portal Angle"), portal_ckey_angle);
    if (aev & ui_slider_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&ptl->ui.flipped))
        portal_tool_apply_field(ptl, portal_field_flipped, str_lit("Flip Portal"), 0);

    if (ui_checkbox_event(&ptl->ui.cut.wall)) {
        portal_tool_apply_field(ptl, portal_field_cut_wall, str_lit("Toggle Portal Cut Wall"), 0);
        portal_tool_sync(ptl, 0);
    }

    enum ui_slider_ev csev = ui_slider_poll(&ptl->ui.cut.scale);
    if (csev & ui_slider_ev_changed)
        portal_tool_apply_field(ptl, portal_field_cut_scale, str_lit("Edit Portal Cut Width"), portal_ckey_cut_w);
    if (csev & ui_slider_ev_done) session_coalesce_break();

    enum ui_slider_ev woev_off = ui_slider_poll(&ptl->ui.wall_offset);
    if (woev_off & ui_slider_ev_changed)
        portal_tool_apply_field(ptl, portal_field_wall_offset, str_lit("Edit Portal Offset"), portal_ckey_wall_off);
    if (woev_off & ui_slider_ev_done) session_coalesce_break();

    if (ui_dropdown_event(&ptl->ui.light)) {
        portal_tool_apply_field(ptl, portal_field_light, str_lit("Edit Portal Light"), 0);
        portal_tool_sync(ptl, 0);
    }

    enum ui_color_ev wcev = ui_color_poll(&ptl->ui.window.tint);
    if (wcev & ui_color_ev_changed)
        portal_tool_apply_field(ptl, portal_field_window_tint, str_lit("Edit Window Tint"), portal_ckey_wtint);
    if (wcev & ui_color_ev_done) session_coalesce_break();

    enum ui_slider_ev woev = ui_slider_poll(&ptl->ui.window.opacity);
    if (woev & ui_slider_ev_changed)
        portal_tool_apply_field(ptl, portal_field_window_opacity, str_lit("Edit Window Opacity"), portal_ckey_wopacity);
    if (woev & ui_slider_ev_done) session_coalesce_break();

    if (!ptl->inspect.active && ui_checkbox_event(&ptl->ui.snap_to_walls))
        ptl->snap_to_walls = ui_checkbox_checked(&ptl->ui.snap_to_walls);
}

static void portal_tool_handle_keys(struct portal_tool *ptl)
{
    switch (ui_cmd_poll_scope(chrome_scope_editor_portal))
    {
    case chrome_cmd_portal_flip: {
        ptl->defaults.flipped = !ptl->defaults.flipped;
        ptl->preview.flipped = ptl->defaults.flipped;
        ui_checkbox_set_checked(&ptl->ui.flipped, ptl->defaults.flipped);
        break;
    }
    case chrome_cmd_portal_cut_wall: {
        ptl->defaults.cut.enabled = !ptl->defaults.cut.enabled;
        ptl->preview.cut.enabled = ptl->defaults.cut.enabled;
        ui_checkbox_set_checked(&ptl->ui.cut.wall, ptl->defaults.cut.enabled);
        portal_tool_sync(ptl, 0);
        break;
    }
    case chrome_cmd_portal_snap_walls: {
        ptl->snap_to_walls = !ptl->snap_to_walls;
        ui_checkbox_set_checked(&ptl->ui.snap_to_walls, ptl->snap_to_walls);
        break;
    }
    default: { break; }
    }

    if (ui_focus_is_text_input() || ui_overlay_active()) return;
    ev_foreach_key(ev) {
        if (ev->state != ev_state_down || (ev->mods & ui_shortcut_mod_mask)) continue;
        if (ev->c == ev_key_escape) {
            ev_consume_key(ev);
            if (ptl->drag.active) {
                ptl->drag.active = false;
                map_curve_flat_free(&ptl->drag.flat);
                editor_set_portal_preview_wall(map_id_nil);
            }
            else {
                chrome_workspace_set_tool(session_tool_select, false);
            }
        }
    }
}

static void portal_tool_handle_wheel(struct portal_tool *ptl, bool snapped)
{
    ev_foreach_scroll(ev) {
        if (ev_mods_has(ev->mods, ev_mods_ctrl) || ev->dy == 0.0) continue;

        if (ev_mods_has(ev->mods, ev_mods_alt)) {
            ptl->defaults.scale = locus_bound(ptl->defaults.scale + ev->dy * 0.1, 0.1, 8.0);
            ptl->preview.scale = ptl->defaults.scale;
            ui_slider_set(&ptl->ui.scale, ptl->defaults.scale);
        }
        else if (!snapped) {
            double step = ev_mods_has(ev->mods, ev_mods_shift) ? (M_PI / 180.0) : (M_PI / 12.0);
            ptl->defaults.angle = fmod(ptl->defaults.angle + ev->dy * step, 2.0 * M_PI);
            if (ptl->defaults.angle < 0.0) ptl->defaults.angle += 2.0 * M_PI;
            ptl->preview.angle = ptl->defaults.angle;
            ui_slider_set(&ptl->ui.angle, portal_rad_to_deg(ptl->defaults.angle));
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
    struct map_wall host_tmp = {0};
    const struct map_wall *host = nullptr;
    if (cur_hist != ptl->drag.hist ||
        !editor_resolve_portal_host(m, &ptl->preview, &host_tmp, &host) ||
        !editor_layer_unlocked_visible(m, host->layer_id, true))
    {
        ptl->drag.active = false;
        map_curve_flat_free(&ptl->drag.flat);
        editor_set_portal_preview_wall(map_id_nil);
        return;
    }
    editor_set_portal_preview_wall(ptl->preview.cut.enabled ? host->id : map_id_nil);

    double dx = (double) mp.x - (double) ptl->drag.start_px.x;
    double dy = (double) mp.y - (double) ptl->drag.start_px.y;
    if ((dx * dx + dy * dy) > 16.0) {
        struct map_curve_sample smp = {0};
        if (map_curve_closest(&ptl->drag.flat, editor_screen_to_world(mp), &smp, nullptr)) {
            double dist = fabs(smp.arc_s - ptl->drag.arc_s);
            if (ptl->drag.flat.closed && ptl->drag.flat.total_len > 0.0)
                dist = locus_min(dist, ptl->drag.flat.total_len - dist);
            double nat_w = map_asset_natural_dim(ptl->preview.asset.w, map_portal_fallback_width);
            ptl->preview.scale = locus_bound((2.0 * dist) / nat_w, 0.1, 8.0);
        }
    }
    else {
        ptl->preview.scale = ptl->defaults.scale;
    }
    ptl->preview.flipped = ptl->defaults.flipped;

    if (editor_left_released()) {
        map_id id = session_add_portal(host->layer_id, &ptl->preview);
        if (id != map_id_nil) session_select_set(&id, 1);
        ptl->drag.active = false;
        map_curve_flat_free(&ptl->drag.flat);
        editor_set_portal_preview_wall(map_id_nil);
    }
}

static void portal_tool_canvas_event(void *ctx, struct rect area)
{
    struct portal_tool *ptl = ctx;
    const struct map *m = session_map();
    if (ptl->inspect.active || !m) return;

    portal_tool_handle_keys(ptl);

    struct pos mp = ev_mouse_pos();
    bool in_area = rect_contains(area, mp) && !chrome_point_occluded(mp) && !ui_capture_any();
    double ppc = editor_px_per_cell();

    if (ptl->drag.active) { portal_tool_drag_update(ptl, m, mp); return; }
    if (!in_area) {
        ptl->has_hover = false;
        editor_set_portal_preview_wall(map_id_nil);
        return;
    }

    struct pt wp = editor_screen_to_world(mp);
    bool try_wall = ptl->snap_to_walls && !ev_mods_has(ev_mods(), ev_mods_alt);
    double r = (ppc > 0.0) ? locus_max(18.0 / ppc, 0.5) : 0.5;

    map_id wall_id = map_id_nil;
    uint32_t ring_id = 0;
    struct map_curve_sample smp = {0};
    bool snapped = try_wall && editor_find_wall_snap(m, wp, r, &wall_id, &ring_id, &smp);

    map_portal_free(&ptl->preview);
    ptl->preview = map_portal_clone(&ptl->defaults);
    ptl->has_hover = true;
    if (snapped) {
        ptl->preview.host.id = wall_id;
        ptl->preview.host.ring = ring_id;
        ptl->preview.host.seg_ix = smp.seg_ix;
        ptl->preview.host.seg_t = smp.seg_t;
    }
    else {
        ptl->preview.pos = editor_effective_snap() ? map_grid_snap(&m->grid, wp) : wp;
    }
    editor_set_portal_preview_wall(
            (snapped && ptl->preview.cut.enabled) ? wall_id : map_id_nil);

    portal_tool_handle_wheel(ptl, snapped);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        if (snapped) {
            struct map_wall host_tmp = {0};
            const struct map_wall *host = nullptr;
            if (!editor_resolve_portal_host(m, &ptl->preview, &host_tmp, &host)) return;
            map_curve_flat_free(&ptl->drag.flat);
            if (!map_curve_flatten(&host->curve, editor_curve_tol(ppc), &ptl->drag.flat) ||
                !map_curve_seg_to_arc(&ptl->drag.flat, smp.seg_ix, smp.seg_t, &ptl->drag.arc_s))
            {
                map_curve_flat_free(&ptl->drag.flat);
                return;
            }
            ptl->drag.active = true;
            ptl->drag.start_px = mp;
            ptl->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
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
    if (ptl->inspect.active || !ptl->has_hover || !m) return;

    render_clip_push(area);
    if (ptl->preview.host.id != map_id_nil) {
        if (map_id_kind(ptl->preview.host.id) == map_kind_area_op) {
            const struct map_area *area_e = nullptr;
            const struct map_area_op *op = map_area_op_get_c(m, ptl->preview.host.id, &area_e);
            if (op && area_e && op->kind == map_area_op_wall) {
                locus_cleanup(arr_cleanup) map_portal_ref_arr ring_ptls = {0};
                struct map_wall host_snapped = {0};
                for (size_t i = 0; i < area_e->rings.len; ++i) {
                    const struct map_area_ring *ring = &area_e->rings.v[i];
                    if (!map_area_op_targets_ring(op, ring->id)) continue;
                    map_host_portals_collect(m, op->id, ring->id, &ring_ptls);
                    struct map_wall hw = {
                        .id = op->id,
                        .layer_id = op->layer_id,
                        .curve = ring->curve,
                        .style = op->wall,
                    };
                    if (ring->id == ptl->preview.host.ring) {
                        arr_push(&ring_ptls, &ptl->preview);
                        host_snapped = hw;
                    }
                    editor_draw_wall_preview(base, &hw, ring_ptls.v, ring_ptls.len, nullptr);
                }
                if (host_snapped.id != map_id_nil)
                    editor_draw_portal_preview(base + 1, &ptl->preview, &host_snapped);
            }
        }
        else {
            const struct map_wall *host = map_wall_get_c(m, ptl->preview.host.id);
            if (host) {
                locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
                map_wall_portals_collect(m, host->id, &anchored);
                arr_push(&anchored, &ptl->preview);
                editor_draw_wall_preview(base, host, anchored.v, anchored.len, nullptr);
                editor_draw_portal_preview(base + 1, &ptl->preview, host);
            }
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
        .nodes = {
            .window = ui_node_nil,
            .snap = ui_node_nil,
            .cut_scale = ui_node_nil,
        },
        .ui = {
            .asset = chrome_asset_slot(.kind = asset_kind_portal, .id = "asset", .tooltip = "Select or audition portal asset"),
            .scale = ui_slider(.value = def.scale, .min = 0.1, .max = 8.0, .step = 0.05, .precision = 2, .unit = "x", .id = "scale"),
            .angle = ui_slider(
                    .value = portal_rad_to_deg(def.angle), .min = 0.0, .max = 360.0,
                    .step = 15.0, .precision = 0, .unit = "\xc2\xb0", .id = "angle",
                    .tooltip = "Freestanding portal rotation (scroll wheel while placing)"),
            .wall_offset = ui_slider(.value = def.host.offset, .min = -2.0, .max = 2.0, .step = 0.05, .precision = 2, .unit = " g", .id = "wall_offset"),
            .flipped = ui_checkbox(
                    .text = "Flip", .id = "flipped",
                    .tooltip = "Flip portal orientation",
                    .cmd = chrome_cmd_portal_flip),
            .light = ui_dropdown(.items = portal_light_items, .len = array_len(portal_light_items), .selected = def.light.state + 1U, .id = "light"),
            .cut = {
                .wall = ui_checkbox(
                        .text = "Cut Wall", .checked = def.cut.enabled, .id = "cut_wall",
                        .tooltip = "Punch visual opening in host wall (off overlays perspective walls)",
                        .cmd = chrome_cmd_portal_cut_wall),
                .scale = ui_slider(.value = def.cut.scale, .min = 0.2, .max = 2.0, .step = 0.05, .precision = 2, .unit = "x", .id = "cut_scale"),
            },
            .window = {
                .tint = ui_color(.value = def.light.tint, .alpha = true, .show_hex = true, .id = "window_tint"),
                .opacity = ui_slider(.value = def.light.opacity, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "window_opacity"),
            },
            .snap_to_walls = ui_checkbox(
                    .text = "Snap to Walls", .checked = true, .id = "snap_to_walls",
                    .tooltip = "Snap and anchor portal to nearby walls",
                    .cmd = chrome_cmd_portal_snap_walls),
        },
    };
    ui_layout_tree_init(&ptl->layout, nullptr);
    ui_layout_build_tree(&ptl->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_item(&ptl->ui.asset, .w = ui_grow(1));
            ui_form(portal_tool_lbl_w, .gap_y = ui_gap_xs) {
                ui_field("Scale",  &ptl->ui.scale);
                ui_field("Angle",  &ptl->ui.angle);
                ui_field("Offset", &ptl->ui.wall_offset);
                ui_field("Light",  &ptl->ui.light);
            }
            ui_form(portal_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &ptl->nodes.window) {
                ui_field("W.Tint",  &ptl->ui.window.tint);
                ui_field("Opacity", &ptl->ui.window.opacity);
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&ptl->ui.flipped);
                ui_item(&ptl->ui.cut.wall);
            }
            ui_form(portal_tool_lbl_w, .gap_y = ui_gap_xs, .handle = &ptl->nodes.cut_scale) {
                ui_field("Cut W", &ptl->ui.cut.scale);
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center, .handle = &ptl->nodes.snap) {
                ui_item(&ptl->ui.snap_to_walls);
            }
        }
    }
    return ptl;
}

static void portal_tool_free(void *ctx)
{
    struct portal_tool *ptl = ctx;
    if (!ptl) return;
    map_portal_free(&ptl->defaults);
    map_portal_free(&ptl->preview);
    map_curve_flat_free(&ptl->drag.flat);
    arr_free(&ptl->inspect.ids);
    ui_layout_free_widgets(&ptl->layout);
    ui_layout_tree_free(&ptl->layout);
    mem_free(ptl);
}

static struct ui_layout_tree *portal_tool_layout(void *ctx)
{
    return &((struct portal_tool *) ctx)->layout;
}

static void portal_tool_cancel_drag(void *ctx)
{
    struct portal_tool *ptl = ctx;
    ptl->drag.active = false;
    map_curve_flat_free(&ptl->drag.flat);
    editor_set_portal_preview_wall(map_id_nil);
}

static void portal_tool_exit(void *ctx)
{
    struct portal_tool *ptl = ctx;
    ptl->has_hover = false;
    portal_tool_cancel_drag(ptl);
}

static void portal_tool_set_cmds(struct portal_tool *ptl, bool enabled)
{
    ui_widget_set_cmd(&ptl->ui.flipped,       enabled ? chrome_cmd_portal_flip       : ui_cmd_nil);
    ui_widget_set_cmd(&ptl->ui.cut.wall,      enabled ? chrome_cmd_portal_cut_wall   : ui_cmd_nil);
    ui_widget_set_cmd(&ptl->ui.snap_to_walls, enabled ? chrome_cmd_portal_snap_walls : ui_cmd_nil);
}

static void portal_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct portal_tool *ptl = ctx;
    if (!ids || !len) {
        ptl->inspect.active = false;
        portal_tool_set_cmds(ptl, true);
        arr_clear(&ptl->inspect.ids);
        return;
    }
    ptl->inspect.active = true;
    portal_tool_set_cmds(ptl, false);
    ptl->has_hover = false;
    ptl->drag.active = false;
    map_curve_flat_free(&ptl->drag.flat);
    editor_set_portal_preview_wall(map_id_nil);
    arr_clear(&ptl->inspect.ids);
    arr_append(&ptl->inspect.ids, ids, len);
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
    .layout        = portal_tool_layout,
    .sync          = portal_tool_sync,
    .panel_event   = portal_tool_panel_event,
    .canvas_event  = portal_tool_canvas_event,
    .canvas_render = portal_tool_canvas_render,
    .cancel_drag   = portal_tool_cancel_drag,
    .set_inspect   = portal_tool_set_inspect,
};
