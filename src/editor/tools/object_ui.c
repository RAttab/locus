/* object_ui.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------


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
    map_scatter_entry_arr palette;
    struct editor_palette_ui pal_ui;

    struct
    {
        asset_id id;
        bool valid;
        struct map_bundle bundle;
    } prefab;

    struct
    {
        bool active;
        bool keep_empty;
        bool random_order;
        struct editor_scatter_vals vals;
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
        ui_node mode_bar, single, variation, tint, custom_color;
        struct { ui_node palette, count_clear, clear, order; } set;
    } nodes;

    struct
    {
        struct { struct ui_button single, variation; } mode;
        struct chrome_asset_slot asset;
        struct ui_slider scale, angle;
        struct { struct ui_button h, v; } flip;
        struct ui_color tint, custom_color;

        struct
        {
            struct ui_button edit, clear;
            struct ui_label count;
            struct ui_dropdown order;
        } set;

        struct editor_scatter_ui var;
        struct ui_button reroll;
    } ui;
};


// -----------------------------------------------------------------------------
// helpers, variation roll & asset queries
// -----------------------------------------------------------------------------

static void object_clear_prefab(struct object_tool *ot)
{
    map_bundle_free(&ot->prefab.bundle);
    ot->prefab.id = asset_id_nil;
    ot->prefab.valid = false;
}

static void object_free_palette(map_scatter_entry_arr *pal)
{
    for (size_t i = 0; i < pal->len; ++i)
        map_asset_ref_free(&pal->v[i].asset);
    arr_free(pal);
}

static double object_palette_find_weight(const map_scatter_entry_arr *pal, asset_id aid)
{
    for (size_t i = 0; i < pal->len; ++i) {
        if (pal->v[i].asset.asset_id == aid) return pal->v[i].weight;
    }
    return 1.0;
}

static void object_tool_sync_palette_list(
        struct object_tool *ot, const asset_id *ids, size_t len)
{
    map_scatter_entry_arr next = {0};
    if (len) {
        struct assets_db *db = session_assets_db();
        arr_reserve(&next, len);
        for (size_t i = 0; i < len; ++i) {
            asset_id aid = ids[i];
            struct map_scatter_entry e = {
                .weight = object_palette_find_weight(&ot->palette, aid),
            };
            struct assets_info info = {0};
            if (db && assets_db_info(db, aid, &info))
                map_asset_ref_set(&e.asset, info.uri, info.w, info.h);
            else
                e.asset.asset_id = aid;
            arr_push(&next, e);
        }
    }
    object_free_palette(&ot->palette);
    ot->palette = next;
}

static asset_id object_tool_roll_multi_asset(
        struct object_tool *ot, const asset_id *set_ids, size_t set_len, bool advance_cycle)
{
    if (ot->var.random_order) {
        double total_w = 0.0;
        for (size_t i = 0; i < ot->palette.len; ++i) {
            double w = ot->palette.v[i].weight;
            if (w > 0.0) total_w += w;
        }
        size_t ix = 0;
        if (total_w > 0.0) {
            double target = rng_f64(&ot->next.rng) * total_w;
            double acc = 0.0;
            for (size_t i = 0; i < ot->palette.len; ++i) {
                double w = ot->palette.v[i].weight;
                if (!(w > 0.0)) continue;
                ix = i;
                acc += w;
                if (acc >= target) break;
            }
        }
        else {
            ix = (size_t) rng_uni(&ot->next.rng, 0, set_len);
        }
        return set_ids[ix];
    }

    if (advance_cycle) ot->next.cycle_ix = (ot->next.cycle_ix + 1U) % set_len;
    else if (ot->next.cycle_ix >= set_len) ot->next.cycle_ix %= set_len;
    return set_ids[ot->next.cycle_ix];
}

static void object_tool_roll_next(struct object_tool *ot, bool advance_cycle)
{
    size_t set_len = 0;
    const asset_id *set_ids = session_stamp_set_ids(&set_len);
    bool var_on = !ot->inspect.active && ot->var.active;

    if (var_on) {
        if (set_len > 1 && ot->palette.len == set_len) {
            ot->next.asset = object_tool_roll_multi_asset(ot, set_ids, set_len, advance_cycle);
        }
        else if (set_len > 0) {
            ot->next.cycle_ix = 0;
            ot->next.asset = set_ids[0];
        }
        else {
            ot->next.cycle_ix = 0;
            ot->next.asset = asset_id_nil;
        }

        double rmin = locus_min(ot->var.vals.rot.min, ot->var.vals.rot.max);
        double rmax = locus_max(ot->var.vals.rot.min, ot->var.vals.rot.max);
        double ang = fmod(rmin + rng_f64(&ot->next.rng) * (rmax - rmin), 2.0 * M_PI);
        if (ang < 0.0) ang += 2.0 * M_PI;
        ot->next.angle = ang;

        double smin = locus_min(ot->var.vals.scale.min, ot->var.vals.scale.max);
        double smax = locus_max(ot->var.vals.scale.min, ot->var.vals.scale.max);
        ot->next.scale = locus_bound(
                smin + rng_f64(&ot->next.rng) * (smax - smin), 0.1, 8.0);
        ot->next.flip.x = ot->var.vals.flip.h ? (rng_step(&ot->next.rng) & 1U) != 0 : false;
        ot->next.flip.y = ot->var.vals.flip.v ? (rng_step(&ot->next.rng) & 1U) != 0 : false;
        return;
    }

    ot->next.cycle_ix = 0;
    ot->next.asset = ot->defaults.asset.asset_id;
    ot->next.angle = ot->defaults.angle;
    ot->next.scale = ot->defaults.scale;
    ot->next.flip.x = ot->defaults.flip.x;
    ot->next.flip.y = ot->defaults.flip.y;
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
        ot->last_asset_sel = asset_id_nil;
        ot->var.keep_empty = false;
        bool entered_var = !ot->var.active;
        if (entered_var) ot->var.active = true;
        if (entered_var || object_tool_stamp_set_changed(ot, set_ids, set_len) ||
            ot->palette.len != set_len)
        {
            object_tool_sync_palette_list(ot, set_ids, set_len);
            ot->next.cycle_ix = 0;
            object_tool_roll_next(ot, false);
        }
        return;
    }

    bool set_cleared = object_tool_stamp_set_changed(ot, nullptr, 0);
    bool kept_empty = false;
    if (set_cleared) {
        object_tool_sync_palette_list(ot, nullptr, 0);
        if (ot->var.keep_empty) {
            ot->var.keep_empty = false;
            kept_empty = true;
            ot->last_asset_sel = session_selected_asset();
        }
        else {
            ot->var.active = false;
        }
    }

    asset_id sel = session_selected_asset();
    if (!kept_empty && sel != ot->last_asset_sel && !session_pick_active() &&
        session_tool() == session_tool_object)
    {
        ot->last_asset_sel = sel;
        struct assets_info info = {0};
        if (sel && db && assets_db_info(db, sel, &info)) {
            if (info.kind == asset_kind_object) {
                object_clear_prefab(ot);
                map_asset_ref_set(&ot->defaults.asset, info.uri, info.w, info.h);
                ot->var.active = false;
                set_cleared = true;
            }
            else if (info.kind == asset_kind_prefab) {
                map_asset_ref_set(&ot->defaults.asset, info.uri, info.w, info.h);
                object_clear_prefab(ot);
                ot->prefab.id = sel;
                ot->prefab.valid = info.disk_path.len &&
                    io_prefab_load(info.disk_path, &ot->prefab.bundle);
                ot->var.active = false;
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
            ot->last_asset_sel = asset_id_nil;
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
    case object_field_flip_h:       { dst->flip.x = ui_button_checked(&ot->ui.flip.h); break; }
    case object_field_flip_v:       { dst->flip.y = ui_button_checked(&ot->ui.flip.v); break; }
    case object_field_tint:         { dst->tint = ui_color_value(&ot->ui.tint); break; }
    case object_field_custom_color: { dst->custom_color = ui_color_value(&ot->ui.custom_color); break; }
    }
}

static void object_tool_apply_field(
        struct object_tool *ot, enum object_patch_field field, struct str label, uint64_t ckey)
{
    if (!ot->inspect.active) {
        object_tool_patch_struct(&ot->defaults, field, ot);
        if (field == object_field_tint) ot->var.vals.tint = ot->defaults.tint;
        if (field == object_field_custom_color) ot->var.vals.custom_color = ot->defaults.custom_color;
        if (!ot->var.active) {
            if (field == object_field_angle)  ot->next.angle = ot->defaults.angle;
            if (field == object_field_scale)  ot->next.scale = ot->defaults.scale;
            if (field == object_field_flip_h) ot->next.flip.x = ot->defaults.flip.x;
            if (field == object_field_flip_v) ot->next.flip.y = ot->defaults.flip.y;
        }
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

