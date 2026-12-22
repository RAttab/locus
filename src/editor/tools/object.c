/* object.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit object_tool_lbl_w = 78;

enum object_ckey : uint64_t
{
    object_ckey_scale = hist_ckey(session_ckey_ns_object, 1),
    object_ckey_angle,
    object_ckey_tint,
    object_ckey_custom_color,
};

static const struct ui_dropdown_item object_set_order_items[] = {
    { .id = 1U, .text = "Sequential" },
    { .id = 2U, .text = "Random"     },
};

enum object_patch_field : uint8_t
{
    object_field_scale = 0,
    object_field_angle,
    object_field_flip_h,
    object_field_flip_v,
    object_field_tint,
    object_field_custom_color,
};

struct object_tool
{
    struct ui_layout_tree layout;
    struct map_object defaults;
    asset_id last_asset_sel;
    arr(asset_id) last_set;

    struct
    {
        asset_id id;
        bool valid;
        struct map_bundle bundle;
    } prefab;

    struct
    {
        struct { bool rand; double min, max; } rot, scale;
        struct { bool h, v; } flip;
        bool random_order;
    } var;

    struct
    {
        struct rng rng;
        size_t cycle_ix;
        double angle, scale;
        struct { bool x, y; } flip;
        asset_id asset;
    } next;

    struct
    {
        bool active;
        map_id_arr ids;
    } inspect;

    bool has_hover;
    struct pt hover_pos;

    struct
    {
        bool active, moved;
        struct pos start_px;
        struct pt center_w;
        double angle, scale;
        hist_id hist;
    } drag;

    struct
    {
        ui_node tint, custom_color, creation_only;
        struct { ui_node multi, order; } set;
    } nodes;

    struct
    {
        struct chrome_asset_slot asset;
        struct ui_slider scale, angle;
        struct { struct ui_checkbox h, v; } flip;
        struct ui_color tint, custom_color;

        struct
        {
            struct ui_button edit, clear;
            struct ui_label count;
            struct ui_dropdown order;
        } set;

        struct
        {
            struct ui_section sec;
            struct { struct ui_checkbox rand; struct ui_slider min, max; } rot, scale;
            struct { struct ui_checkbox h, v; } flip;
            struct ui_button reroll;
        } var;
    } ui;
};


// -----------------------------------------------------------------------------
// helpers, variation roll & asset queries
// -----------------------------------------------------------------------------

static double object_rng_unit(struct rng *r)
{
    return (double) (rng_step(r) >> 11) * (1.0 / 9007199254740992.0);
}

static bool object_asset_is_colorable(struct assets_db *db, asset_id aid)
{
    if (!db || !aid) return false;
    struct assets_info info = {0};
    return assets_db_info(db, aid, &info) && (info.flags & asset_flag_colorable);
}

static bool object_ref_is_colorable(struct assets_db *db, const struct map_asset_ref *ref)
{
    if (!db || !ref) return false;
    asset_id aid = ref->asset_id
        ? ref->asset_id
        : (strbuf_empty(&ref->uri) ? asset_id_nil : assets_uri_id(strbuf_str(&ref->uri)));
    return object_asset_is_colorable(db, aid);
}

static void object_clear_prefab(struct object_tool *ot)
{
    map_bundle_free(&ot->prefab.bundle);
    ot->prefab.id = asset_id_nil;
    ot->prefab.valid = false;
}

static void object_tool_roll_next(struct object_tool *ot, bool advance_cycle)
{
    size_t set_len = 0;
    const asset_id *set_ids = session_stamp_set_ids(&set_len);

    if (set_len > 0) {
        if (ot->var.random_order) {
            size_t ix = (size_t) rng_uni(&ot->next.rng, 0, set_len);
            ot->next.asset = set_ids[ix];
        }
        else {
            if (advance_cycle) ot->next.cycle_ix = (ot->next.cycle_ix + 1U) % set_len;
            else if (ot->next.cycle_ix >= set_len) ot->next.cycle_ix %= set_len;
            ot->next.asset = set_ids[ot->next.cycle_ix];
        }
    }
    else {
        ot->next.cycle_ix = 0;
        ot->next.asset = ot->defaults.asset.asset_id;
    }

    if (ot->var.rot.rand) {
        double dmin = locus_min(ot->var.rot.min, ot->var.rot.max);
        double dmax = locus_max(ot->var.rot.min, ot->var.rot.max);
        double deg = dmin + object_rng_unit(&ot->next.rng) * (dmax - dmin);
        ot->next.angle = editor_deg_to_rad(fmod(deg, 360.0));
    }
    else {
        ot->next.angle = ot->defaults.angle;
    }

    if (ot->var.scale.rand) {
        double smin = locus_min(ot->var.scale.min, ot->var.scale.max);
        double smax = locus_max(ot->var.scale.min, ot->var.scale.max);
        double factor = smin + object_rng_unit(&ot->next.rng) * (smax - smin);
        ot->next.scale = locus_bound(ot->defaults.scale * factor, 0.1, 8.0);
    }
    else {
        ot->next.scale = ot->defaults.scale;
    }

    ot->next.flip.x = ot->var.flip.h ? (rng_step(&ot->next.rng) & 1U) != 0 : ot->defaults.flip.x;
    ot->next.flip.y = ot->var.flip.v ? (rng_step(&ot->next.rng) & 1U) != 0 : ot->defaults.flip.y;
}

static bool object_tool_stamp_set_changed(struct object_tool *ot, const asset_id *ids, size_t len)
{
    if (ot->last_set.len == len &&
        (!len || memcmp(ot->last_set.v, ids, len * sizeof(*ids)) == 0))
        return false;

    arr_clear(&ot->last_set);
    if (len) arr_append(&ot->last_set, ids, len);
    return true;
}

static void object_tool_sync_creation_asset(struct object_tool *ot)
{
    struct assets_db *db = session_assets_db();
    size_t set_len = 0;
    const asset_id *set_ids = session_stamp_set_ids(&set_len);

    if (set_len > 0) {
        object_clear_prefab(ot);
        if (object_tool_stamp_set_changed(ot, set_ids, set_len)) {
            ot->next.cycle_ix = 0;
            object_tool_roll_next(ot, false);
        }
        return;
    }

    bool set_cleared = object_tool_stamp_set_changed(ot, nullptr, 0);

    asset_id sel = session_selected_asset();
    if (sel != ot->last_asset_sel && !session_pick_active() &&
        session_tool() == session_tool_object)
    {
        ot->last_asset_sel = sel;
        struct assets_info info = {0};
        if (sel && db && assets_db_info(db, sel, &info)) {
            if (info.kind == asset_kind_object) {
                object_clear_prefab(ot);
                map_asset_ref_set(&ot->defaults.asset, info.uri, info.w, info.h);
                set_cleared = true;
            }
            else if (info.kind == asset_kind_prefab) {
                map_asset_ref_set(&ot->defaults.asset, info.uri, info.w, info.h);
                object_clear_prefab(ot);
                ot->prefab.id = sel;
                ot->prefab.valid = info.disk_path.len &&
                    map_prefab_load(info.disk_path, &ot->prefab.bundle);
                set_cleared = true;
            }
        }
        else if (!sel && ot->prefab.id != asset_id_nil) {
            object_clear_prefab(ot);
            map_asset_ref_clear(&ot->defaults.asset);
            set_cleared = true;
        }
    }

    if (ot->prefab.id != asset_id_nil) {
        struct assets_info info = {0};
        if (!db || !assets_db_info(db, ot->prefab.id, &info) || info.kind != asset_kind_prefab) {
            object_clear_prefab(ot);
            map_asset_ref_clear(&ot->defaults.asset);
            set_cleared = true;
        }
    }

    if (set_cleared) object_tool_roll_next(ot, false);
}


// -----------------------------------------------------------------------------
// patch & commit helpers
// -----------------------------------------------------------------------------

static void object_tool_patch_struct(
        struct map_object *dst, enum object_patch_field field, const struct object_tool *ot)
{
    switch (field)
    {
    case object_field_scale: { dst->scale = ui_slider_value(&ot->ui.scale); break; }
    case object_field_angle: {
        double deg = ui_slider_value(&ot->ui.angle);
        dst->angle = editor_deg_to_rad(deg >= 360.0 ? 0.0 : deg);
        break;
    }
    case object_field_flip_h:       { dst->flip.x = ui_checkbox_checked(&ot->ui.flip.h); break; }
    case object_field_flip_v:       { dst->flip.y = ui_checkbox_checked(&ot->ui.flip.v); break; }
    case object_field_tint:         { dst->tint = ui_color_value(&ot->ui.tint); break; }
    case object_field_custom_color: { dst->custom_color = ui_color_value(&ot->ui.custom_color); break; }
    }
}

static void object_tool_apply_field(
        struct object_tool *ot, enum object_patch_field field, struct str label, uint64_t ckey)
{
    if (!ot->inspect.active) {
        object_tool_patch_struct(&ot->defaults, field, ot);
        if (field == object_field_angle && !ot->var.rot.rand)
            ot->next.angle = ot->defaults.angle;
        if (field == object_field_scale && !ot->var.scale.rand)
            ot->next.scale = ot->defaults.scale;
        if (field == object_field_flip_h && !ot->var.flip.h)
            ot->next.flip.x = ot->defaults.flip.x;
        if (field == object_field_flip_v && !ot->var.flip.v)
            ot->next.flip.y = ot->defaults.flip.y;
        return;
    }

    const struct map *m = session_map();
    if (!m || !ot->inspect.ids.len) return;

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_object_arr vals = {0};
    for (size_t i = 0; i < ot->inspect.ids.len; ++i) {
        if (!editor_entity_unlocked(m, ot->inspect.ids.v[i])) continue;
        const struct map_object *cur = map_object_get_c(m, ot->inspect.ids.v[i]);
        if (!cur) continue;
        struct map_object next = map_object_clone(cur);
        object_tool_patch_struct(&next, field, ot);
        arr_push(&valid, ot->inspect.ids.v[i]);
        arr_push(&vals, next);
    }
    if (valid.len)
        (void) session_set_objects_props(valid.v, valid.len, vals.v, label, ckey);
    for (size_t i = 0; i < vals.len; ++i) map_object_free(&vals.v[i]);
}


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
            bool col = object_ref_is_colorable(db, eff);
            map_asset_ref_free(&pick_ref);
            if (col) return true;
        }
        return false;
    }

    size_t set_len = 0;
    const asset_id *set_ids = session_stamp_set_ids(&set_len);
    if (set_len > 0) {
        for (size_t i = 0; i < set_len; ++i) {
            if (object_asset_is_colorable(db, set_ids[i])) return true;
        }
        return false;
    }

    if (ot->prefab.valid) return false;
    return object_ref_is_colorable(db, &ot->defaults.asset);
}

static void object_tool_sync_creation_slot(struct object_tool *ot)
{
    struct assets_db *db = session_assets_db();
    size_t set_len = 0;
    const asset_id *set_ids = session_stamp_set_ids(&set_len);

    if (set_len > 1) {
        asset_id show_aid = ot->next.asset ? ot->next.asset : set_ids[0];
        char name_buf[48] = {0};
        char sub_buf[48] = {0};
        snprintf(name_buf, sizeof(name_buf), "Stamp Set (%zu)", set_len);
        snprintf(sub_buf, sizeof(sub_buf), "%s cycling",
                ot->var.random_order ? "Random" : "Sequential");
        chrome_asset_slot_set(
                &ot->ui.asset, show_aid,
                make_str_cstr(name_buf), make_str_cstr(sub_buf), chrome_asset_slot_active);
        return;
    }

    if (set_len == 1) {
        struct assets_info info = {0};
        locus_cleanup(map_asset_ref_free) struct map_asset_ref single_ref = {0};
        if (db && assets_db_info(db, set_ids[0], &info))
            map_asset_ref_set(&single_ref, info.uri, info.w, info.h);
        editor_asset_slot_sync(&ot->ui.asset, "Object", false, nullptr, 0, &single_ref);
        return;
    }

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

    if (!ot->inspect.active && (dirty & (session_topic_assets | session_topic_selection | session_topic_tool)))
        object_tool_sync_creation_asset(ot);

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
    ui_checkbox_set_checked(&ot->ui.flip.h, src->flip.x);
    ui_checkbox_set_checked(&ot->ui.flip.v, src->flip.y);
    if (!ui_color_is_open(&ot->ui.tint))
        ui_color_set(&ot->ui.tint, src->tint);
    if (!ui_color_is_open(&ot->ui.custom_color))
        ui_color_set(&ot->ui.custom_color, src->custom_color);

    size_t set_len = 0;
    (void) session_stamp_set_ids(&set_len);
    bool is_prefab = !ot->inspect.active && ot->prefab.valid && set_len == 0;
    bool show_ccol = object_tool_show_custom_color(ot, m);

    ui_node_visible(&ot->layout, ot->nodes.tint, ot->inspect.active || !is_prefab);
    ui_node_visible(&ot->layout, ot->nodes.custom_color, show_ccol);
    ui_node_visible(&ot->layout, ot->nodes.creation_only, !ot->inspect.active);
    ui_node_visible(&ot->layout, ot->nodes.set.multi, !ot->inspect.active && set_len > 1);
    ui_node_visible(&ot->layout, ot->nodes.set.order, !ot->inspect.active && set_len > 1);

    ui_button_set_checked(&ot->ui.set.edit, session_pick_kind() == session_pick_stamp_set);
    if (set_len > 1) {
        strbuf_setf(ui_set(&ot->ui.set.count), "%zu assets", set_len);
        (void) ui_dropdown_select(&ot->ui.set.order, ot->var.random_order ? 2U : 1U);
    }

    ui_checkbox_set_checked(&ot->ui.var.rot.rand, ot->var.rot.rand);
    ui_checkbox_set_checked(&ot->ui.var.scale.rand, ot->var.scale.rand);
    ui_checkbox_set_checked(&ot->ui.var.flip.h, ot->var.flip.h);
    ui_checkbox_set_checked(&ot->ui.var.flip.v, ot->var.flip.v);
    ui_slider_set(&ot->ui.var.rot.min, ot->var.rot.min);
    ui_slider_set(&ot->ui.var.rot.max, ot->var.rot.max);
    ui_slider_set(&ot->ui.var.scale.min, ot->var.scale.min);
    ui_slider_set(&ot->ui.var.scale.max, ot->var.scale.max);
    ui_layout_tree_dirty(&ot->layout);
}


// -----------------------------------------------------------------------------
// panel events
// -----------------------------------------------------------------------------

static void object_tool_panel_var_event(struct object_tool *ot)
{
    bool reroll = false;
    if (ui_checkbox_event(&ot->ui.var.rot.rand)) {
        ot->var.rot.rand = ui_checkbox_checked(&ot->ui.var.rot.rand);
        reroll = true;
    }
    if (ui_checkbox_event(&ot->ui.var.scale.rand)) {
        ot->var.scale.rand = ui_checkbox_checked(&ot->ui.var.scale.rand);
        reroll = true;
    }
    if (ui_checkbox_event(&ot->ui.var.flip.h)) {
        ot->var.flip.h = ui_checkbox_checked(&ot->ui.var.flip.h);
        reroll = true;
    }
    if (ui_checkbox_event(&ot->ui.var.flip.v)) {
        ot->var.flip.v = ui_checkbox_checked(&ot->ui.var.flip.v);
        reroll = true;
    }

    if (ui_slider_poll(&ot->ui.var.rot.min) & ui_slider_ev_changed) {
        ot->var.rot.min = ui_slider_value(&ot->ui.var.rot.min);
        if (ot->var.rot.max < ot->var.rot.min) ot->var.rot.max = ot->var.rot.min;
        reroll = true;
    }
    if (ui_slider_poll(&ot->ui.var.rot.max) & ui_slider_ev_changed) {
        ot->var.rot.max = ui_slider_value(&ot->ui.var.rot.max);
        if (ot->var.rot.min > ot->var.rot.max) ot->var.rot.min = ot->var.rot.max;
        reroll = true;
    }
    if (ui_slider_poll(&ot->ui.var.scale.min) & ui_slider_ev_changed) {
        ot->var.scale.min = ui_slider_value(&ot->ui.var.scale.min);
        if (ot->var.scale.max < ot->var.scale.min) ot->var.scale.max = ot->var.scale.min;
        reroll = true;
    }
    if (ui_slider_poll(&ot->ui.var.scale.max) & ui_slider_ev_changed) {
        ot->var.scale.max = ui_slider_value(&ot->ui.var.scale.max);
        if (ot->var.scale.min > ot->var.scale.max) ot->var.scale.min = ot->var.scale.max;
        reroll = true;
    }
    if (ui_button_event(&ot->ui.var.reroll)) reroll = true;

    if (reroll) {
        object_tool_roll_next(ot, false);
        object_tool_sync(ot, 0);
    }
}

static void object_tool_panel_event(void *ctx)
{
    struct object_tool *ot = ctx;

    editor_asset_slot_event(
            &ot->ui.asset, asset_kind_object,
            ot->inspect.active, ot->inspect.ids.v, ot->inspect.ids.len);

    enum ui_slider_ev sev = ui_slider_poll(&ot->ui.scale);
    if (sev & ui_slider_ev_changed)
        object_tool_apply_field(ot, object_field_scale, str_lit("Edit Object Scale"), object_ckey_scale);
    if (sev & ui_slider_ev_done) session_coalesce_break();

    enum ui_slider_ev aev = ui_slider_poll(&ot->ui.angle);
    if (aev & ui_slider_ev_changed)
        object_tool_apply_field(ot, object_field_angle, str_lit("Edit Object Angle"), object_ckey_angle);
    if (aev & ui_slider_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&ot->ui.flip.h))
        object_tool_apply_field(ot, object_field_flip_h, str_lit("Flip Object Horizontal"), 0);
    if (ui_checkbox_event(&ot->ui.flip.v))
        object_tool_apply_field(ot, object_field_flip_v, str_lit("Flip Object Vertical"), 0);

    enum ui_color_ev tev = ui_color_poll(&ot->ui.tint);
    if (tev & ui_color_ev_changed)
        object_tool_apply_field(ot, object_field_tint, str_lit("Edit Object Tint"), object_ckey_tint);
    if (tev & ui_color_ev_done) session_coalesce_break();

    enum ui_color_ev cev = ui_color_poll(&ot->ui.custom_color);
    if (cev & ui_color_ev_changed)
        object_tool_apply_field(ot, object_field_custom_color, str_lit("Edit Custom Color"), object_ckey_custom_color);
    if (cev & ui_color_ev_done) session_coalesce_break();

    if (ot->inspect.active) return;

    if (ui_button_event(&ot->ui.set.edit)) {
        if (session_pick_kind() == session_pick_stamp_set) session_pick_cancel();
        else (void) chrome_workspace_begin_stamp_set_pick();
    }
    if (ui_button_event(&ot->ui.set.clear)) session_stamp_set_clear();
    if (ui_dropdown_event(&ot->ui.set.order)) {
        ot->var.random_order = (ui_dropdown_selected(&ot->ui.set.order) == 2U);
        object_tool_roll_next(ot, false);
        object_tool_sync(ot, 0);
    }

    object_tool_panel_var_event(ot);
}


// -----------------------------------------------------------------------------
// canvas events & render
// -----------------------------------------------------------------------------

static void object_tool_handle_keys(struct object_tool *ot)
{
    switch (ui_cmd_poll_scope(chrome_scope_editor_object))
    {
    case chrome_cmd_object_flip_h: {
        ot->defaults.flip.x = !ot->defaults.flip.x;
        if (!ot->var.flip.h) ot->next.flip.x = ot->defaults.flip.x;
        ui_checkbox_set_checked(&ot->ui.flip.h, ot->defaults.flip.x);
        break;
    }
    case chrome_cmd_object_flip_v: {
        ot->defaults.flip.y = !ot->defaults.flip.y;
        if (!ot->var.flip.v) ot->next.flip.y = ot->defaults.flip.y;
        ui_checkbox_set_checked(&ot->ui.flip.v, ot->defaults.flip.y);
        break;
    }
    case chrome_cmd_object_reroll: {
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
    ev_foreach_scroll(ev) {
        if (ev_mods_has(ev->mods, ev_mods_ctrl) || ev->dy == 0.0) continue;

        if (ev_mods_has(ev->mods, ev_mods_alt)) {
            ot->defaults.scale = locus_bound(ot->defaults.scale + ev->dy * 0.1, 0.1, 8.0);
            if (!ot->var.scale.rand) ot->next.scale = ot->defaults.scale;
            ui_slider_set(&ot->ui.scale, ot->defaults.scale);
        }
        else {
            double step = ev_mods_has(ev->mods, ev_mods_shift) ? (M_PI / 180.0) : (M_PI / 12.0);
            ot->defaults.angle = fmod(ot->defaults.angle + ev->dy * step, 2.0 * M_PI);
            if (ot->defaults.angle < 0.0) ot->defaults.angle += 2.0 * M_PI;
            if (!ot->var.rot.rand) ot->next.angle = ot->defaults.angle;
            ui_slider_set(&ot->ui.angle, editor_rad_to_deg(ot->defaults.angle, true));
        }
        ev_consume_scroll(ev);
    }
}

static double object_tool_base_radius(const struct object_tool *ot)
{
    size_t set_len = 0;
    (void) session_stamp_set_ids(&set_len);
    if (ot->prefab.valid && set_len == 0)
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

static void object_tool_commit_stamp(struct object_tool *ot, map_id layer_id)
{
    size_t set_len = 0;
    (void) session_stamp_set_ids(&set_len);

    if (ot->prefab.valid && set_len == 0) {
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

    struct map_object obj = map_object_clone(&ot->defaults);
    struct assets_db *db = session_assets_db();
    if (ot->next.asset != asset_id_nil && db) {
        struct assets_info info = {0};
        if (assets_db_info(db, ot->next.asset, &info) && info.kind == asset_kind_object)
            map_asset_ref_set(&obj.asset, info.uri, info.w, info.h);
    }
    obj.pos = ot->drag.center_w;
    obj.angle = ot->drag.angle;
    obj.scale = ot->drag.scale;
    obj.flip.x = ot->next.flip.x;
    obj.flip.y = ot->next.flip.y;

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
    if ((dx * dx + dy * dy) > 16.0) {
        ot->drag.moved = true;
        struct pt d = pt_sub(editor_screen_to_world(mp), ot->drag.center_w);
        double dist = hypot(d.x, d.y);
        if (dist > 1e-6) {
            double ang = atan2(d.y, d.x);
            if (ang < 0.0) ang += 2.0 * M_PI;
            if (ev_mods_has(ev_mods(), ev_mods_shift)) {
                constexpr double snap_rad = M_PI / 12.0;
                ang = round(ang / snap_rad) * snap_rad;
                ang = fmod(ang, 2.0 * M_PI);
                if (ang < 0.0) ang += 2.0 * M_PI;
            }
            ot->drag.angle = ang;
        }
        ot->drag.scale = locus_bound(dist / object_tool_base_radius(ot), 0.1, 8.0);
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

        size_t set_len = 0;
        (void) session_stamp_set_ids(&set_len);
        if (ot->prefab.id != asset_id_nil && !ot->prefab.valid && set_len == 0) {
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

    size_t set_len = 0;
    (void) session_stamp_set_ids(&set_len);

    render_clip_push(area);
    if (ot->prefab.valid && set_len == 0) {
        struct map_bundle_stamp_opts opts = {
            .pos = pos,
            .angle = angle,
            .scale = scale,
            .flip = { ot->next.flip.x, ot->next.flip.y },
        };
        editor_draw_bundle_preview(base, &ot->prefab.bundle, opts);
    }
    else if (ot->prefab.id == asset_id_nil || set_len > 0) {
        struct map_object ghost = map_object_clone(&ot->defaults);
        struct assets_db *db = session_assets_db();
        if (ot->next.asset != asset_id_nil && db) {
            struct assets_info info = {0};
            if (assets_db_info(db, ot->next.asset, &info) && info.kind == asset_kind_object)
                map_asset_ref_set(&ghost.asset, info.uri, info.w, info.h);
        }
        ghost.pos = pos;
        ghost.angle = angle;
        ghost.scale = scale;
        ghost.flip.x = ot->next.flip.x;
        ghost.flip.y = ot->next.flip.y;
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
    ot->ui.flip.h = ui_checkbox(
            .text = "Flip H", .id = "flip_h",
            .tooltip = "Flip object horizontally", .cmd = chrome_cmd_object_flip_h);
    ot->ui.flip.v = ui_checkbox(
            .text = "Flip V", .id = "flip_v",
            .tooltip = "Flip object vertically", .cmd = chrome_cmd_object_flip_v);
    ot->ui.tint = ui_color(
            .value = def.tint, .alpha = true, .show_hex = true, .id = "tint");
    ot->ui.custom_color = ui_color(
            .value = def.custom_color, .alpha = true, .show_hex = true, .id = "custom_color");

    ot->ui.set.edit = ui_button(
            .text = "Edit Set", .icon = icon_plus, .toggle = true,
            .id = "edit_set", .tooltip = "Toggle objects in stamp set");
    ot->ui.set.count = ui_label(
            .str = ui_str_buf_new(24), .variant = ui_label_caption, .id = "set_count");
    ot->ui.set.order = ui_dropdown(
            .items = object_set_order_items, .len = array_len(object_set_order_items),
            .selected = 1U, .id = "set_order");
    ot->ui.set.clear = ui_button(
            .text = "Clear", .variant = ui_btn_ghost, .id = "set_clear",
            .tooltip = "Clear stamp set");

    ot->ui.var.sec = ui_section_w(.text = "Variation", .open = false, .id = "var_sec");
    ot->ui.var.rot.rand = ui_checkbox(.text = "Rand Rot", .id = "var_rot_rand");
    ot->ui.var.scale.rand = ui_checkbox(.text = "Rand Scale", .id = "var_scale_rand");
    ot->ui.var.flip.h = ui_checkbox(.text = "Rand Flip H", .id = "var_flip_h");
    ot->ui.var.flip.v = ui_checkbox(.text = "Rand Flip V", .id = "var_flip_v");
    ot->ui.var.rot.min = ui_slider(
            .value = 0.0, .min = 0.0, .max = 360.0, .step = 15.0,
            .precision = 0, .unit = "\xc2\xb0", .id = "var_rot_min");
    ot->ui.var.rot.max = ui_slider(
            .value = 360.0, .min = 0.0, .max = 360.0, .step = 15.0,
            .precision = 0, .unit = "\xc2\xb0", .id = "var_rot_max");
    ot->ui.var.scale.min = ui_slider(
            .value = 0.8, .min = 0.1, .max = 4.0, .step = 0.05,
            .precision = 2, .log = true, .unit = "x", .id = "var_scale_min");
    ot->ui.var.scale.max = ui_slider(
            .value = 1.2, .min = 0.1, .max = 4.0, .step = 0.05,
            .precision = 2, .log = true, .unit = "x", .id = "var_scale_max");
    ot->ui.var.reroll = ui_button(
            .text = "Reroll", .icon = icon_refresh, .id = "reroll",
            .tooltip = "Reroll placement variation", .cmd = chrome_cmd_object_reroll);
}

static void object_tool_build_layout(struct object_tool *ot)
{
    ui_layout_tree_init(&ot->layout, nullptr);
    ui_layout_build_tree(&ot->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_item(&ot->ui.asset, .w = ui_grow(1));
            ui_form(object_tool_lbl_w, .gap_y = ui_gap_xs) {
                ui_field("Scale", &ot->ui.scale);
                ui_field("Angle", &ot->ui.angle);
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&ot->ui.flip.h);
                ui_item(&ot->ui.flip.v);
            }
            ui_form(object_tool_lbl_w, .gap_y = ui_gap_xs, .handle = &ot->nodes.tint) {
                ui_field("Tint", &ot->ui.tint);
            }
            ui_form(object_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true,
                    .handle = &ot->nodes.custom_color)
            {
                ui_field("Custom Color", &ot->ui.custom_color);
            }
            ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .handle = &ot->nodes.creation_only) {
                ui_rule();
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&ot->ui.set.edit);
                    ui_spacer();
                    ui_row(.gap = ui_gap_xs, .align = ui_align_center, .hidden = true,
                           .handle = &ot->nodes.set.multi)
                    {
                        ui_item(&ot->ui.set.count);
                        ui_item(&ot->ui.set.clear);
                    }
                }
                ui_form(object_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true,
                        .handle = &ot->nodes.set.order)
                {
                    ui_field("Order", &ot->ui.set.order);
                }
                ui_section(&ot->ui.var.sec, .gap = ui_gap_xs, .w = ui_grow(1)) {
                    ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                        ui_item(&ot->ui.var.rot.rand);
                        ui_item(&ot->ui.var.scale.rand);
                    }
                    ui_form(object_tool_lbl_w, .gap_y = ui_gap_xs) {
                        ui_field("Rot Min",   &ot->ui.var.rot.min);
                        ui_field("Rot Max",   &ot->ui.var.rot.max);
                        ui_field("Scale Min", &ot->ui.var.scale.min);
                        ui_field("Scale Max", &ot->ui.var.scale.max);
                    }
                    ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                        ui_item(&ot->ui.var.flip.h);
                        ui_item(&ot->ui.var.flip.v);
                    }
                    ui_item(&ot->ui.var.reroll, .w = ui_grow(1));
                }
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
            .rot = { .min = 0.0, .max = 360.0 },
            .scale = { .min = 0.8, .max = 1.2 },
        },
        .next = {
            .rng = make_rng(0x4F424A5F524E47ULL),
            .scale = def.scale,
            .angle = def.angle,
        },
        .nodes = {
            .tint = ui_node_nil,
            .custom_color = ui_node_nil,
            .creation_only = ui_node_nil,
            .set = { .multi = ui_node_nil, .order = ui_node_nil },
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
    ui_widget_set_cmd(&ot->ui.flip.h,     enabled ? chrome_cmd_object_flip_h : ui_cmd_nil);
    ui_widget_set_cmd(&ot->ui.flip.v,     enabled ? chrome_cmd_object_flip_v : ui_cmd_nil);
    ui_widget_set_cmd(&ot->ui.var.reroll, enabled ? chrome_cmd_object_reroll : ui_cmd_nil);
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
