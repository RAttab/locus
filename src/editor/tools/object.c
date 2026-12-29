/* object.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// panel events
// -----------------------------------------------------------------------------

static void object_poll_slider(
        struct object_tool *ot, struct ui_slider *sl,
        enum object_patch_field field, struct str label, uint64_t ckey)
{
    enum ui_slider_ev ev = ui_slider_poll(sl);
    if (ev & ui_slider_ev_changed)
        object_tool_apply_field(ot, field, label, ckey);
    if (ev & ui_slider_ev_done) session_coalesce_break();
}

static void object_poll_color(
        struct object_tool *ot, struct ui_color *col,
        enum object_patch_field field, struct str label, uint64_t ckey)
{
    enum ui_color_ev ev = ui_color_poll(col);
    if (ev & ui_color_ev_changed)
        object_tool_apply_field(ot, field, label, ckey);
    if (ev & ui_color_ev_done) session_coalesce_break();
}

static void object_tool_enter_single_mode(struct object_tool *ot)
{
    if (!ot->var.active) {
        ui_button_set_checked(&ot->ui.mode.single, true);
        ui_button_set_checked(&ot->ui.mode.variation, false);
        return;
    }
    if (session_pick_kind() == session_pick_stamp_set) session_pick_cancel();

    size_t set_len = 0;
    const asset_id *set_ids = session_stamp_set_ids(&set_len);
    asset_id keep_aid = (set_len > 0) ? set_ids[0] : asset_id_nil;

    ot->var.active = false;
    ot->var.keep_empty = false;
    session_stamp_set_clear();

    struct assets_db *db = session_assets_db();
    struct assets_info info = {0};
    if (keep_aid && db && assets_db_info(db, keep_aid, &info) && info.kind == asset_kind_object) {
        map_asset_ref_set(&ot->defaults.asset, info.uri, info.w, info.h);
        session_set_selected_asset(keep_aid);
        ot->last_asset_sel = keep_aid;
    }

    object_tool_roll_next(ot, false);
    object_tool_sync(ot, 0);
}

static void object_tool_enter_variation_mode(struct object_tool *ot)
{
    if (ot->var.active || ot->prefab.id != asset_id_nil) {
        ui_button_set_checked(&ot->ui.mode.single, !ot->var.active);
        ui_button_set_checked(&ot->ui.mode.variation, ot->var.active);
        return;
    }
    ot->var.active = true;
    ot->var.keep_empty = false;

    size_t set_len = 0;
    (void) session_stamp_set_ids(&set_len);
    struct assets_db *db = session_assets_db();
    asset_id aid = ot->defaults.asset.asset_id;
    struct assets_info info = {0};
    if (set_len == 0 && aid != asset_id_nil &&
        db && assets_db_info(db, aid, &info) && info.kind == asset_kind_object)
    {
        session_stamp_set_set(&aid, 1);
    }

    object_tool_sync_creation_asset(ot);
    object_tool_roll_next(ot, false);
    object_tool_sync(ot, 0);
}

static bool object_tool_panel_palette_event(struct object_tool *ot)
{
    struct editor_palette_ev pev = editor_palette_ui_event(&ot->pal_ui);
    if (pev.weight.changed && pev.weight.ix < ot->palette.len) {
        ot->palette.v[pev.weight.ix].weight = pev.weight.val;
        object_tool_roll_next(ot, false);
        object_tool_sync(ot, 0);
    }
    if (pev.remove_ix < ot->palette.len) {
        asset_id aid = ot->palette.v[pev.remove_ix].asset.asset_id;
        if (ot->palette.len <= 1) ot->var.keep_empty = true;
        if (aid) (void) session_stamp_set_toggle(aid);
        size_t rem_len = 0;
        const asset_id *rem_ids = session_stamp_set_ids(&rem_len);
        if (rem_len == 1 && rem_ids[0])
            session_set_selected_asset(rem_ids[0]);
        else if (rem_len == 0)
            session_set_selected_asset(asset_id_nil);
        return true;
    }
    return false;
}

static void object_tool_panel_var_event(struct object_tool *ot)
{
    if (object_tool_panel_palette_event(ot)) return;

    if (ui_button_event(&ot->ui.set.edit)) {
        if (session_pick_kind() == session_pick_stamp_set) session_pick_cancel();
        else (void) chrome_workspace_begin_stamp_set_pick();
        return;
    }
    if (ui_button_event(&ot->ui.set.clear)) {
        object_tool_enter_single_mode(ot);
        return;
    }
    if (ui_dropdown_event(&ot->ui.set.order)) {
        ot->var.random_order = (ui_dropdown_selected(&ot->ui.set.order) == 2U);
        object_tool_roll_next(ot, false);
        object_tool_sync(ot, 0);
        return;
    }

    struct editor_scatter_ev sev = editor_scatter_ui_event(&ot->ui.var, &ot->var.vals);
    bool reroll = sev.changed;
    if (sev.changed) {
        ot->defaults.tint = ot->var.vals.tint;
        ot->defaults.custom_color = ot->var.vals.custom_color;
    }
    if (ui_button_event(&ot->ui.reroll)) reroll = true;
    if (reroll) {
        object_tool_roll_next(ot, false);
        object_tool_sync(ot, 0);
    }
}

static void object_tool_panel_event(void *ctx)
{
    struct object_tool *ot = ctx;

    if (!ot->inspect.active) {
        if (ui_button_event(&ot->ui.mode.single)) {
            object_tool_enter_single_mode(ot);
            return;
        }
        if (ui_button_event(&ot->ui.mode.variation)) {
            object_tool_enter_variation_mode(ot);
            return;
        }
        if (ot->var.active) {
            object_tool_panel_var_event(ot);
            return;
        }
    }

    editor_asset_slot_event(
            &ot->ui.asset, asset_kind_object,
            ot->inspect.active, ot->inspect.ids.v, ot->inspect.ids.len);

    object_poll_slider(ot, &ot->ui.scale, object_field_scale, str_lit("Edit Object Scale"), object_ckey_scale);
    object_poll_slider(ot, &ot->ui.angle, object_field_angle, str_lit("Edit Object Angle"), object_ckey_angle);

    if (ui_button_event(&ot->ui.flip.h))
        object_tool_apply_field(ot, object_field_flip_h, str_lit("Flip Object Horizontal"), 0);
    if (ui_button_event(&ot->ui.flip.v))
        object_tool_apply_field(ot, object_field_flip_v, str_lit("Flip Object Vertical"), 0);

    object_poll_color(ot, &ot->ui.tint, object_field_tint, str_lit("Edit Object Tint"), object_ckey_tint);
    object_poll_color(ot, &ot->ui.custom_color, object_field_custom_color, str_lit("Edit Custom Color"), object_ckey_custom_color);
}


// -----------------------------------------------------------------------------
// canvas events & render
// -----------------------------------------------------------------------------

static void object_tool_handle_keys(struct object_tool *ot)
{
    switch (ui_cmd_poll_scope(chrome_scope_editor_object))
    {
    case chrome_cmd_object_flip_h: {
        if (ot->var.active) break;
        ot->defaults.flip.x = !ot->defaults.flip.x;
        ot->next.flip.x = ot->defaults.flip.x;
        ui_button_set_checked(&ot->ui.flip.h, ot->defaults.flip.x);
        break;
    }
    case chrome_cmd_object_flip_v: {
        if (ot->var.active) break;
        ot->defaults.flip.y = !ot->defaults.flip.y;
        ot->next.flip.y = ot->defaults.flip.y;
        ui_button_set_checked(&ot->ui.flip.v, ot->defaults.flip.y);
        break;
    }
    case chrome_cmd_object_reroll: {
        if (!ot->var.active) break;
        object_tool_roll_next(ot, false);
        object_tool_sync(ot, 0);
        break;
    }
    default: { break; }
    }

    if (ui_focus_is_text_input() || ui_overlay_active()) return;
    ev_foreach_key(ev) {
        if (ev->state != ev_state_down || (ev->mods & ui_shortcut_mod_mask)) continue;
        if (ev->c == ev_key_escape) {
            ev_consume_key(ev);
            if (ot->drag.active) ot->drag.active = false;
            else chrome_workspace_set_tool(session_tool_select, false);
        }
    }
}

static void object_tool_handle_wheel(struct object_tool *ot)
{
    if (ot->var.active) return;

    ev_foreach_scroll(ev) {
        if (ev_mods_has(ev->mods, ev_mods_ctrl) || ev->dy == 0.0) continue;

        if (ev_mods_has(ev->mods, ev_mods_alt)) {
            ot->defaults.scale = locus_bound(ot->defaults.scale + ev->dy * 0.1, 0.1, 8.0);
            ot->next.scale = ot->defaults.scale;
            ui_slider_set(&ot->ui.scale, ot->defaults.scale);
        }
        else {
            double step = ev_mods_has(ev->mods, ev_mods_shift)
                ? (M_PI / 180.0) : editor_rot_snap_rad;
            ot->defaults.angle = fmod(ot->defaults.angle + ev->dy * step, 2.0 * M_PI);
            if (ot->defaults.angle < 0.0) ot->defaults.angle += 2.0 * M_PI;
            ot->next.angle = ot->defaults.angle;
            ui_slider_set(&ot->ui.angle, editor_rad_to_deg(ot->defaults.angle, true));
        }
        ev_consume_scroll(ev);
    }
}

static double object_tool_base_radius(const struct object_tool *ot)
{
    if (ot->prefab.valid && !ot->var.active)
        return 0.5 * fmax(fmax(ot->prefab.bundle.dim.w, ot->prefab.bundle.dim.h), 1.0);

    struct assets_db *db = session_assets_db();
    uint32_t w_px = ot->defaults.asset.w;
    uint32_t h_px = ot->defaults.asset.h;
    if (ot->next.asset != asset_id_nil && db) {
        struct assets_info info = {0};
        if (assets_db_info(db, ot->next.asset, &info)) {
            w_px = info.w;
            h_px = info.h;
        }
    }
    double nw = map_asset_natural_dim(w_px, map_object_fallback_dim);
    double nh = map_asset_natural_dim(h_px, map_object_fallback_dim);
    return 0.5 * fmax(fmax(nw, nh), 1.0);
}

static struct map_object object_tool_build_stamp_obj(
        const struct object_tool *ot, struct pt pos, double angle, double scale)
{
    struct map_object obj = map_object_clone(&ot->defaults);
    struct assets_db *db = session_assets_db();
    if (ot->next.asset != asset_id_nil && db) {
        struct assets_info info = {0};
        if (assets_db_info(db, ot->next.asset, &info) && info.kind == asset_kind_object)
            map_asset_ref_set(&obj.asset, info.uri, info.w, info.h);
    }
    obj.pos = pos;
    obj.angle = angle;
    obj.scale = scale;
    obj.flip.x = ot->next.flip.x;
    obj.flip.y = ot->next.flip.y;
    return obj;
}

static void object_tool_commit_stamp(struct object_tool *ot, map_id layer_id)
{
    if (ot->prefab.valid && !ot->var.active) {
        struct map_bundle_stamp_opts opts = {
            .pos = ot->drag.center_w,
            .angle = ot->drag.angle,
            .scale = ot->drag.scale,
            .flip = { ot->next.flip.x, ot->next.flip.y },
            .wrap_as_group = true,
            .fallback_layer_id = layer_id,
        };
        (void) session_stamp_prefab(&ot->prefab.bundle, opts);
        object_tool_roll_next(ot, true);
        return;
    }

    struct map_object obj = object_tool_build_stamp_obj(
            ot, ot->drag.center_w, ot->drag.angle, ot->drag.scale);
    map_id id = session_add_object(layer_id, &obj);
    map_object_free(&obj);
    if (id != map_id_nil) session_select_set(&id, 1);

    object_tool_roll_next(ot, true);
    object_tool_sync(ot, 0);
}

static void object_tool_drag_update(
        struct object_tool *ot, const struct map *m, struct pos mp)
{
    hist_id cur_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    const struct map_layer *lyr = map_active_layer((struct map *) m);
    if (cur_hist != ot->drag.hist || !lyr || lyr->locked || !lyr->visible) {
        ot->drag.active = false;
        return;
    }

    double dx = (double) mp.x - (double) ot->drag.start_px.x;
    double dy = (double) mp.y - (double) ot->drag.start_px.y;
    if ((dx * dx + dy * dy) > 100.0) {
        ot->drag.moved = true;
        struct pt d = pt_sub(editor_screen_to_world(mp), ot->drag.center_w);
        double dist = hypot(d.x, d.y);
        if (dist > 1e-6) {
            double ang = atan2(d.y, d.x);
            if (ang < 0.0) ang += 2.0 * M_PI;
            if (editor_effective_snap()) {
                ang = round(ang / editor_rot_snap_rad) * editor_rot_snap_rad;
                ang = fmod(ang, 2.0 * M_PI);
                if (ang < 0.0) ang += 2.0 * M_PI;
            }
            ot->drag.angle = ang;
        }
        double smin = ot->var.active
            ? locus_min(ot->var.vals.scale.min, ot->var.vals.scale.max) : 0.1;
        double smax = ot->var.active
            ? locus_max(ot->var.vals.scale.min, ot->var.vals.scale.max) : 8.0;
        ot->drag.scale = locus_bound(dist / object_tool_base_radius(ot), smin, smax);
    }
    else {
        ot->drag.moved = false;
        ot->drag.angle = ot->next.angle;
        ot->drag.scale = ot->next.scale;
    }

    if (editor_left_released()) {
        object_tool_commit_stamp(ot, lyr->id);
        ot->drag.active = false;
    }
}

static void object_tool_canvas_event(void *ctx, struct rect area)
{
    struct object_tool *ot = ctx;
    const struct map *m = session_map();
    if (ot->inspect.active || !m) return;

    object_tool_handle_keys(ot);

    struct pos mp = ev_mouse_pos();
    if (ot->drag.active) { object_tool_drag_update(ot, m, mp); return; }

    bool in_area = rect_contains(area, mp) && !chrome_point_occluded(mp) && !ui_capture_any();
    if (!in_area) { ot->has_hover = false; return; }

    struct pt wp = editor_screen_to_world(mp);
    ot->hover_pos = editor_effective_snap() ? map_grid_snap(&m->grid, wp) : wp;
    ot->has_hover = true;

    object_tool_handle_wheel(ot);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        const struct map_layer *lyr = map_active_layer((struct map *) m);
        if (!lyr || lyr->locked) { chrome_log(st_warn, "Active layer is locked"); return; }
        if (!lyr->visible) { chrome_log(st_warn, "Active layer is hidden"); return; }

        if (ot->var.active) {
            size_t set_len = 0;
            (void) session_stamp_set_ids(&set_len);
            if (!set_len) {
                chrome_log(st_warn, "Add an object to the palette first");
                return;
            }
        }
        else if (ot->prefab.id != asset_id_nil && !ot->prefab.valid) {
            chrome_log(st_warn, "Failed to load selected prefab");
            return;
        }

        ot->drag.active = true;
        ot->drag.moved = false;
        ot->drag.start_px = mp;
        ot->drag.center_w = ot->hover_pos;
        ot->drag.angle = ot->next.angle;
        ot->drag.scale = ot->next.scale;
        ot->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
        return;
    }
}

static void object_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct object_tool *ot = ctx;
    const struct map *m = session_map();
    if (ot->inspect.active || (!ot->has_hover && !ot->drag.active) || !m) return;

    struct pt pos = ot->drag.active ? ot->drag.center_w : ot->hover_pos;
    double angle = ot->drag.active ? ot->drag.angle : ot->next.angle;
    double scale = ot->drag.active ? ot->drag.scale : ot->next.scale;

    render_clip_push(area);
    if (ot->prefab.valid && !ot->var.active) {
        struct map_bundle_stamp_opts opts = {
            .pos = pos,
            .angle = angle,
            .scale = scale,
            .flip = { ot->next.flip.x, ot->next.flip.y },
        };
        editor_draw_bundle_preview(base, &ot->prefab.bundle, opts);
    }
    else if (ot->var.active ? (ot->next.asset != asset_id_nil) : (ot->prefab.id == asset_id_nil)) {
        struct map_object ghost = object_tool_build_stamp_obj(ot, pos, angle, scale);
        editor_draw_object_preview(base, &ghost);
        map_object_free(&ghost);
    }
    render_clip_pop();
}


// -----------------------------------------------------------------------------
// lifecycle, build & vtable
// -----------------------------------------------------------------------------

static void object_tool_init_widgets(struct object_tool *ot, struct map_object def)
{
    ot->ui.mode.single = ui_button(
            .text = "Single", .variant = ui_btn_toolbar, .toggle = true, .checked = true,
            .id = "mode_single", .tooltip = "Place a single object with exact properties");
    ot->ui.mode.variation = ui_button(
            .text = "Variation", .variant = ui_btn_toolbar, .toggle = true,
            .id = "mode_variation", .tooltip = "Place objects with scatter-style variation");

    ot->ui.asset = chrome_asset_slot(
            .kind = asset_kind_object, .id = "asset",
            .tooltip = "Select object or prefab asset");
    ot->ui.scale = ui_slider(
            .value = def.scale, .min = 0.1, .max = 8.0, .step = 0.05,
            .precision = 2, .log = true, .unit = "x", .id = "scale");
    ot->ui.angle = ui_slider(
            .value = editor_rad_to_deg(def.angle, true), .min = 0.0, .max = 360.0,
            .step = 15.0, .precision = 0, .unit = "\xc2\xb0", .id = "angle",
            .tooltip = "Object rotation (scroll wheel while placing)");
    ot->ui.flip.h = ui_button(
            .icon = icon_flip_h, .variant = ui_btn_toolbar,
            .toggle = true, .id = "flip_h",
            .tooltip = "Flip object horizontally", .cmd = chrome_cmd_object_flip_h);
    ot->ui.flip.v = ui_button(
            .icon = icon_flip_v, .variant = ui_btn_toolbar,
            .toggle = true, .id = "flip_v",
            .tooltip = "Flip object vertically", .cmd = chrome_cmd_object_flip_v);
    ot->ui.tint = ui_color(
            .value = def.tint, .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = "tint");
    ot->ui.custom_color = ui_color(
            .value = def.custom_color, .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = "custom_color");

    editor_palette_ui_init(&ot->pal_ui, "No objects — click Edit Set.", "set_pal_");
    ot->ui.set.edit = ui_button(
            .text = "Edit Set", .icon = icon_plus, .toggle = true,
            .id = "edit_set", .tooltip = "Toggle objects in variation palette");
    ot->ui.set.count = ui_label(
            .str = ui_str_buf_new(24), .variant = ui_label_caption, .id = "set_count");
    ot->ui.set.order = ui_dropdown(
            .items = object_set_order_items, .len = array_len(object_set_order_items),
            .selected = 1U, .id = "set_order");
    ot->ui.set.clear = ui_button(
            .text = "Clear", .variant = ui_btn_ghost, .id = "set_clear",
            .tooltip = "Clear stamp set and return to Single mode");

    editor_scatter_ui_init(&ot->ui.var, "var_");
    ot->ui.reroll = ui_button(
            .text = "Reroll", .icon = icon_refresh, .id = "reroll",
            .tooltip = "Reroll next placement variation", .cmd = chrome_cmd_object_reroll);
}

static void object_tool_build_layout(struct object_tool *ot)
{
    ui_layout_tree_init(&ot->layout, nullptr);
    ui_layout_build_tree(&ot->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_row(.w = ui_grow(1), .gap = 2, .pad = make_dim(2, 2), .align = ui_align_center,
                   .bg = ui_st.bg.well, .border = ui_st.border.base,
                   .radius = ui_radius_ctrl, .handle = &ot->nodes.mode_bar)
            {
                ui_item(&ot->ui.mode.single, .w = ui_grow(1));
                ui_item(&ot->ui.mode.variation, .w = ui_grow(1));
            }

            ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .handle = &ot->nodes.single) {
                ui_item(&ot->ui.asset, .w = ui_grow(1));
                ui_form(editor_st.panel.lbl_w.object, .gap_y = ui_gap_xs) {
                    ui_field("Scale", &ot->ui.scale);
                    ui_field("Angle", &ot->ui.angle);
                }
                editor_build_flip_row(&ot->ui.flip.h, &ot->ui.flip.v);
                ui_form(editor_st.panel.lbl_w.object, .gap_y = ui_gap_xs, .handle = &ot->nodes.tint) {
                    ui_field("Tint", &ot->ui.tint);
                }
                ui_form(editor_st.panel.lbl_w.object, .gap_y = ui_gap_xs, .hidden = true,
                        .handle = &ot->nodes.custom_color)
                {
                    ui_field("Custom Color", &ot->ui.custom_color);
                }
            }

            ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .hidden = true,
                   .handle = &ot->nodes.variation)
            {
                editor_palette_ui_build_well(&ot->pal_ui, false, &ot->nodes.set.palette);
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&ot->ui.set.edit);
                    ui_spacer();
                    ui_row(.gap = ui_gap_xs, .align = ui_align_center, .hidden = true,
                           .handle = &ot->nodes.set.count_clear)
                    {
                        ui_item(&ot->ui.set.count);
                        ot->nodes.set.clear = ui_item(&ot->ui.set.clear);
                    }
                }
                ui_form(editor_st.panel.lbl_w.object, .gap_y = ui_gap_xs, .hidden = true,
                        .handle = &ot->nodes.set.order)
                {
                    ui_field("Order", &ot->ui.set.order);
                }
                editor_scatter_ui_build(&ot->ui.var, editor_st.panel.lbl_w.object);
                ui_item(&ot->ui.reroll, .w = ui_grow(1));
            }
        }
    }
}

static void *object_tool_init(enum session_tool)
{
    struct object_tool *ot = mem_alloc_t(ot);
    struct map_object def = map_object_default();
    def.custom_color = editor_st.untex.custom_color;

    *ot = (struct object_tool) {
        .defaults = def,
        .var = {
            .vals = {
                .scale = { .min = 0.85, .max = 1.15 },
                .rot = { .min = -M_PI, .max = M_PI },
                .tint = def.tint,
                .custom_color = def.custom_color,
            },
        },
        .next = {
            .rng = make_rng(0x4F424A5F524E47ULL),
            .scale = def.scale,
            .angle = def.angle,
        },
        .nodes = {
            .mode_bar = ui_node_nil,
            .single = ui_node_nil,
            .variation = ui_node_nil,
            .tint = ui_node_nil,
            .custom_color = ui_node_nil,
            .set = {
                .palette = ui_node_nil,
                .count_clear = ui_node_nil,
                .clear = ui_node_nil,
                .order = ui_node_nil,
            },
        },
    };
    object_tool_init_widgets(ot, def);
    object_tool_build_layout(ot);
    object_tool_roll_next(ot, false);
    return ot;
}

static void object_tool_free(void *ctx)
{
    struct object_tool *ot = ctx;
    if (!ot) return;
    map_object_free(&ot->defaults);
    object_clear_prefab(ot);
    editor_palette_ui_free(&ot->pal_ui, &ot->layout, ot->nodes.set.palette);
    object_free_palette(&ot->palette);
    arr_free(&ot->last_set);
    arr_free(&ot->inspect.ids);
    ui_layout_free_widgets(&ot->layout);
    ui_layout_tree_free(&ot->layout);
    mem_free(ot);
}

static struct ui_layout_tree *object_tool_layout(void *ctx)
{
    return &((struct object_tool *) ctx)->layout;
}

static void object_tool_cancel_drag(void *ctx)
{
    ((struct object_tool *) ctx)->drag.active = false;
}

static void object_tool_exit(void *ctx)
{
    struct object_tool *ot = ctx;
    ot->has_hover = false;
    ot->drag.active = false;
}

static void object_tool_set_cmds(struct object_tool *ot, bool enabled)
{
    ui_widget_set_cmd(&ot->ui.flip.h, enabled ? chrome_cmd_object_flip_h : chrome_cmd_select_flip_h);
    ui_widget_set_cmd(&ot->ui.flip.v, enabled ? chrome_cmd_object_flip_v : chrome_cmd_select_flip_v);
    ui_widget_set_cmd(&ot->ui.reroll, enabled ? chrome_cmd_object_reroll : ui_cmd_nil);
}

static void object_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct object_tool *ot = ctx;
    if (!ids || !len) {
        ot->inspect.active = false;
        object_tool_set_cmds(ot, true);
        arr_clear(&ot->inspect.ids);
        return;
    }
    ot->inspect.active = true;
    object_tool_set_cmds(ot, false);
    ot->has_hover = false;
    ot->drag.active = false;
    arr_clear(&ot->inspect.ids);
    arr_append(&ot->inspect.ids, ids, len);
}

const struct editor_tool_ops editor_object_tool_ops = {
    .topics = session_topic_assets
        | session_topic_selection
        | session_topic_entities
        | session_topic_pick
        | session_topic_layers,
    .init          = object_tool_init,
    .free          = object_tool_free,
    .exit          = object_tool_exit,
    .layout        = object_tool_layout,
    .sync          = object_tool_sync,
    .panel  = { .event = object_tool_panel_event },
    .canvas = { .event = object_tool_canvas_event, .render = object_tool_canvas_render },
    .cancel_drag   = object_tool_cancel_drag,
    .set_inspect   = object_tool_set_inspect,
};

