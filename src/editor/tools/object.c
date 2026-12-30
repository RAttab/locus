/* object.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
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
// lifecycle & vtable
// -----------------------------------------------------------------------------

static void object_tool_init_widgets(struct object_tool *, struct map_object def);
static void object_tool_build_layout(struct object_tool *);
static void object_tool_sync(void *ctx, uint32_t dirty);
static void object_tool_panel_event(void *ctx);
static void object_tool_canvas_event(void *ctx, struct rect area);
static void object_tool_canvas_render(void *ctx, render_layer base, struct rect area);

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

static bool object_tool_is_dragging(const void *ctx)
{
    return ((const struct object_tool *) ctx)->drag.active;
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
    .is_dragging   = object_tool_is_dragging,
    .set_inspect   = object_tool_set_inspect,
};

