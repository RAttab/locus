/* object_ui.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// sync
// -----------------------------------------------------------------------------

static bool object_tool_show_custom_color(const struct object_tool *ot, const struct map *m)
{
    struct assets_db *db = session_assets_db();
    if (!db) return false;

    if (ot->inspect.active && m) {
        for (size_t i = 0; i < ot->inspect.ids.len; ++i) {
            const struct map_object *obj = map_object_get_c(m, ot->inspect.ids.v[i]);
            if (!obj) continue;
            struct map_asset_ref pick_ref = {0};
            const struct map_asset_ref *eff = session_pick_entity_asset(obj->id, &pick_ref)
                ? &pick_ref : &obj->asset;
            bool col = editor_ref_is_colorable(db, eff, nullptr);
            map_asset_ref_free(&pick_ref);
            if (col) return true;
        }
        return false;
    }

    if (ot->var.active) {
        size_t set_len = 0;
        const asset_id *set_ids = session_stamp_set_ids(&set_len);
        for (size_t i = 0; i < set_len; ++i) {
            if (editor_asset_is_colorable(db, set_ids[i], nullptr)) return true;
        }
        return false;
    }

    if (ot->prefab.valid) return false;
    return editor_ref_is_colorable(db, &ot->defaults.asset, nullptr);
}

static void object_tool_sync_creation_slot(struct object_tool *ot)
{
    struct assets_db *db = session_assets_db();
    if (ot->prefab.valid) {
        struct str pname = editor_resolve_asset_label(db, &ot->defaults.asset, nullptr);
        chrome_asset_slot_set(
                &ot->ui.asset, ot->prefab.id, pname,
                str_lit("Prefab \xc2\xb7 Active tool"), chrome_asset_slot_active);
        return;
    }

    editor_asset_slot_sync(
            &ot->ui.asset, "Object", false, nullptr, 0, &ot->defaults.asset);
}

static void object_tool_sync(void *ctx, uint32_t dirty)
{
    struct object_tool *ot = ctx;
    const struct map *m = session_map();

    if (!ot->inspect.active &&
        (dirty & (session_topic_assets | session_topic_selection | session_topic_tool)))
    {
        object_tool_sync_creation_asset(ot);
    }

    const struct map_object *src = &ot->defaults;
    if (ot->inspect.active && m) {
        for (size_t i = 0; i < ot->inspect.ids.len; ++i) {
            const struct map_object *o = map_object_get_c(m, ot->inspect.ids.v[i]);
            if (o) { src = o; break; }
        }
    }

    if (ot->inspect.active) {
        editor_asset_slot_sync(
                &ot->ui.asset, "Object",
                true, ot->inspect.ids.v, ot->inspect.ids.len, &ot->defaults.asset);
    }
    else {
        object_tool_sync_creation_slot(ot);
    }

    bool locked = ot->inspect.active && !editor_any_unlocked(m, ot->inspect.ids.v, ot->inspect.ids.len);
    ui_widget_disabled(&ot->ui.scale, locked);
    ui_widget_disabled(&ot->ui.angle, locked);
    ui_widget_disabled(&ot->ui.flip.h, locked);
    ui_widget_disabled(&ot->ui.flip.v, locked);
    ui_widget_disabled(&ot->ui.tint, locked);
    ui_widget_disabled(&ot->ui.custom_color, locked);

    ui_slider_set(&ot->ui.scale, locus_bound(src->scale, 0.1, 8.0));
    if (!ui_capture_is(&ot->ui.angle.w))
        ui_slider_set(&ot->ui.angle, editor_rad_to_deg(src->angle, true));
    ui_button_set_checked(&ot->ui.flip.h, src->flip.x);
    ui_button_set_checked(&ot->ui.flip.v, src->flip.y);
    if (!ui_color_is_open(&ot->ui.tint))
        ui_color_set(&ot->ui.tint, src->tint);
    if (!ui_color_is_open(&ot->ui.custom_color))
        ui_color_set(&ot->ui.custom_color, src->custom_color);

    bool var_on = !ot->inspect.active && ot->var.active;
    bool is_prefab = !ot->inspect.active && ot->prefab.id != asset_id_nil;
    bool show_ccol = object_tool_show_custom_color(ot, m);
    bool show_color = ot->inspect.active || !is_prefab;

    ui_button_set_checked(&ot->ui.mode.single, !var_on);
    ui_button_set_checked(&ot->ui.mode.variation, var_on);
    ui_widget_disabled(&ot->ui.mode.variation, is_prefab);

    ui_node_visible(&ot->layout, ot->nodes.mode_bar, !ot->inspect.active);
    ui_node_visible(&ot->layout, ot->nodes.single, ot->inspect.active || !var_on);
    ui_node_visible(&ot->layout, ot->nodes.variation, var_on);
    ui_node_visible(&ot->layout, ot->nodes.tint, show_color);
    ui_node_visible(&ot->layout, ot->nodes.custom_color, show_color && show_ccol);

    if (var_on) {
        size_t set_len = 0;
        (void) session_stamp_set_ids(&set_len);
        bool multi = set_len > 1;
        editor_palette_ui_sync(
                &ot->pal_ui, &ot->layout, ot->nodes.set.palette,
                ot->palette.v, ot->palette.len,
                (struct editor_palette_sync_opts) {
                    .owner_id = 1ULL,
                    .enabled = true,
                    .picking = (session_pick_kind() == session_pick_stamp_set),
                    .show_weights = multi && ot->var.random_order,
                    .show_empty = true,
                });
        ui_button_set_checked(&ot->ui.set.edit, session_pick_kind() == session_pick_stamp_set);
        ui_node_visible(&ot->layout, ot->nodes.set.count_clear, set_len > 0);
        ui_node_visible(&ot->layout, ot->nodes.set.clear, multi);
        ui_node_visible(&ot->layout, ot->nodes.set.order, multi);
        if (set_len > 0) {
            strbuf_setf(ui_set(&ot->ui.set.count), "%zu %s",
                    set_len, set_len == 1 ? "asset" : "assets");
        }
        if (multi)
            (void) ui_dropdown_select(&ot->ui.set.order, ot->var.random_order ? 2U : 1U);

        editor_scatter_ui_sync(
                &ot->ui.var, &ot->layout, ot->var.vals, true, show_ccol);
    }
    else {
        editor_palette_ui_clear(&ot->pal_ui, &ot->layout, ot->nodes.set.palette);
    }

    ui_layout_tree_dirty(&ot->layout);
}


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
// widget initialization & layout build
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

