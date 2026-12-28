/* brush.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tool state
// -----------------------------------------------------------------------------

constexpr double brush_radius_min = 0.15;
constexpr double brush_radius_max = 12.0;

enum brush_ckey : uint64_t
{
    brush_ckey_scale = hist_ckey(session_ckey_ns_brush, 1),
    brush_ckey_angle,
    brush_ckey_tint,
};

enum brush_patch_field : uint8_t
{
    brush_field_scale = 0,
    brush_field_angle,
    brush_field_tint,
};

struct brush_mask_row
{
    map_id brush_id;
    ui_node row;
    struct { char sel[24], up[24], down[24], del[24]; } id;
    struct ui_button select, up, down, del;
};
typedef arr(struct brush_mask_row *) brush_mask_row_arr;

struct brush_tool
{
    struct ui_layout_tree layout;
    enum map_brush_mode mode;
    bool erase_all;
    struct map_brush_dab dab;
    struct map_brush defaults;
    asset_id last_asset_sel;
    map_id target_id;

    struct
    {
        bool active;
        map_id_arr ids;
    } inspect;

    struct
    {
        bool active;
        enum map_brush_mode mode;
        map_id brush_id;
        map_id prev_target_id;
        struct pt last_w;
        double acc_dist;
        hist_id hist;
    } stroke;

    struct { brush_mask_row_arr rows; struct strbuf sig; } masks;

    struct
    {
        ui_node create;
        struct { ui_node list; } masks;
    } nodes;

    struct
    {
        struct ui_button mode[map_brush_mode_len];
        struct { struct ui_button active, all; } erase;
        struct ui_slider radius, softness, strength, noise;
        struct
        {
            struct ui_button add;
            struct ui_label empty;
            struct ui_scroll scroll;
        } masks;
        struct chrome_asset_slot asset;
        struct ui_slider scale, angle;
        struct ui_color tint;
    } ui;
};

static void brush_tool_sync(void *ctx, uint32_t dirty);
static void brush_clear_mask_rows(struct brush_tool *);
static void brush_sync_masks_list(
        struct brush_tool *, const struct map *, const struct map_layer *);
static void brush_tool_build_layout(struct brush_tool *);
static void brush_tool_canvas_event(void *ctx, struct rect area);
static void brush_tool_canvas_render(void *ctx, render_layer base, struct rect area);


// -----------------------------------------------------------------------------
// patch & commit helpers
// -----------------------------------------------------------------------------

static void brush_tool_copy_material(
        struct map_brush *dst, const struct map_brush *src)
{
    map_asset_ref_copy(&dst->asset, &src->asset);
    dst->scale = src->scale;
    dst->angle = src->angle;
    dst->tint = src->tint;
}

static map_id brush_tool_find_matching_mask(
        const struct map *m, const struct map_layer *lyr,
        const struct map_asset_ref *ref)
{
    if (!m || !lyr || !ref || strbuf_empty(&ref->uri)) return map_id_nil;
    asset_id want_aid = editor_ref_aid(ref);
    struct str want_uri = strbuf_str(&ref->uri);

    for (size_t ii = lyr->items.len; ii > 0; --ii) {
        map_id id = lyr->items.v[ii - 1U];
        if (map_id_kind(id) != map_kind_brush) continue;
        const struct map_brush *br = map_brush_get_c(m, id);
        if (!br) continue;
        if (editor_ref_aid(&br->asset) == want_aid &&
            str_eq(strbuf_str(&br->asset.uri), want_uri))
        {
            return id;
        }
    }
    return map_id_nil;
}

static void brush_tool_commit_props(
        const struct brush_tool *bt,
        const map_id *ids,
        size_t len,
        enum brush_patch_field field,
        struct str label,
        uint64_t ckey)
{
    const struct map *m = session_map();
    if (!m || !ids || !len) return;

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    for (size_t i = 0; i < len; ++i) {
        if (editor_entity_unlocked(m, ids[i])) arr_push(&valid, ids[i]);
    }
    if (!valid.len) return;

    uint32_t mask = 0;
    struct session_brush_props props = {0};
    switch (field)
    {
    case brush_field_scale: {
        mask = session_brush_prop_scale;
        props.scale = ui_slider_value(&bt->ui.scale);
        break;
    }
    case brush_field_angle: {
        mask = session_brush_prop_angle;
        double deg = ui_slider_value(&bt->ui.angle);
        props.angle = editor_deg_to_rad(deg >= 360.0 ? 0.0 : deg);
        break;
    }
    case brush_field_tint: {
        mask = session_brush_prop_tint;
        props.tint = ui_color_value(&bt->ui.tint);
        break;
    }
    }

    (void) session_set_brushes_props(valid.v, valid.len, mask, &props, ckey, label);
}

static void brush_tool_apply_material(
        struct brush_tool *bt, enum brush_patch_field field,
        struct str label, uint64_t ckey)
{
    if (bt->inspect.active) {
        brush_tool_commit_props(
                bt, bt->inspect.ids.v, bt->inspect.ids.len, field, label, ckey);
        return;
    }

    switch (field)
    {
    case brush_field_scale: { bt->defaults.scale = ui_slider_value(&bt->ui.scale); break; }
    case brush_field_angle: {
        double deg = ui_slider_value(&bt->ui.angle);
        bt->defaults.angle = editor_deg_to_rad(deg >= 360.0 ? 0.0 : deg);
        break;
    }
    case brush_field_tint:  { bt->defaults.tint = ui_color_value(&bt->ui.tint); break; }
    }

    if (bt->target_id != map_id_nil)
        brush_tool_commit_props(bt, &bt->target_id, 1, field, label, ckey);
}


// -----------------------------------------------------------------------------
// sync & panel events
// -----------------------------------------------------------------------------

static void brush_tool_sync_material(
        struct brush_tool *bt, const struct map *m, const struct map_brush *src,
        bool locked)
{
    ui_widget_disabled(&bt->ui.scale, locked);
    ui_widget_disabled(&bt->ui.angle, locked);
    ui_widget_disabled(&bt->ui.tint, locked);

    ui_slider_set(&bt->ui.scale, locus_bound(src->scale, 0.1, 8.0));
    ui_slider_set(&bt->ui.angle, editor_rad_to_deg(src->angle, true));
    if (!ui_color_is_open(&bt->ui.tint))
        ui_color_set(&bt->ui.tint, src->tint);

    editor_asset_slot_sync(
            &bt->ui.asset, "Floor",
            bt->inspect.active, bt->inspect.ids.v, bt->inspect.ids.len,
            &src->asset);
    (void) m;
}

static void brush_tool_sync(void *ctx, uint32_t dirty)
{
    struct brush_tool *bt = ctx;
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    const struct map_layer *lyr = (m && lvl)
        ? map_layer_c(m, lvl->active_layer, nullptr) : nullptr;

    ui_node_visible(&bt->layout, bt->nodes.create, !bt->inspect.active);

    if (!bt->inspect.active) {
        if (bt->target_id != map_id_nil) {
            const struct map_brush *tb = m ? map_brush_get_c(m, bt->target_id) : nullptr;
            if (!tb || !lyr || tb->layer_id != lyr->id)
                bt->target_id = map_id_nil;
        }

        if ((dirty & (session_topic_assets | session_topic_selection)) &&
            editor_poll_tool_asset(
                    session_tool_brush, asset_kind_floor,
                    &bt->last_asset_sel, &bt->defaults.asset, nullptr))
        {
            bt->target_id = brush_tool_find_matching_mask(m, lyr, &bt->defaults.asset);
        }

        for (size_t i = 0; i < map_brush_mode_len; ++i)
            ui_button_set_checked(&bt->ui.mode[i], bt->mode == i);
        ui_button_set_checked(&bt->ui.erase.active, !bt->erase_all);
        ui_button_set_checked(&bt->ui.erase.all, bt->erase_all);

        ui_slider_set(&bt->ui.radius, bt->dab.radius);
        ui_slider_set(&bt->ui.softness, bt->dab.softness * 100.0);
        ui_slider_set(&bt->ui.strength, bt->dab.strength * 100.0);
        ui_slider_set(&bt->ui.noise, bt->dab.noise * 100.0);
        ui_widget_disabled(&bt->ui.masks.add, !lyr || lyr->locked);

        brush_sync_masks_list(bt, m, lyr);

        const struct map_brush *tb = (bt->target_id != map_id_nil && m)
            ? map_brush_get_c(m, bt->target_id) : nullptr;
        const struct map_brush *src = tb ? tb : &bt->defaults;
        bool mat_locked = tb ? !editor_entity_unlocked(m, tb->id) : false;
        brush_tool_sync_material(bt, m, src, mat_locked);
    }
    else {
        const struct map_brush *src = &bt->defaults;
        for (size_t i = 0; m && i < bt->inspect.ids.len; ++i) {
            const struct map_brush *br = map_brush_get_c(m, bt->inspect.ids.v[i]);
            if (br) { src = br; break; }
        }
        bool locked = !editor_any_unlocked(m, bt->inspect.ids.v, bt->inspect.ids.len);
        brush_tool_sync_material(bt, m, src, locked);
    }

    ui_layout_tree_dirty(&bt->layout);
}

static void brush_tool_mask_rows_event(struct brush_tool *bt, const struct map *m)
{
    if (ui_button_event(&bt->ui.masks.add)) {
        const struct map_layer *lyr = m ? map_active_layer((struct map *) m) : nullptr;
        if (!lyr || lyr->locked) { chrome_log(st_warn, "Active layer is locked"); return; }

        struct map_brush src = map_brush_clone(&bt->defaults);
        map_id id = session_add_brush(lyr->id, &src);
        map_brush_free(&src);
        if (id != map_id_nil) {
            bt->target_id = id;
            brush_tool_sync(bt, 0);
        }
        return;
    }

    for (size_t i = 0; i < bt->masks.rows.len; ++i) {
        struct brush_mask_row *r = bt->masks.rows.v[i];
        if (ui_button_event(&r->select)) {
            bt->target_id = r->brush_id;
            const struct map_brush *br = m ? map_brush_get_c(m, r->brush_id) : nullptr;
            if (br) brush_tool_copy_material(&bt->defaults, br);
            brush_tool_sync(bt, 0);
            return;
        }
        if (ui_button_event(&r->up)) {
            (void) session_reorder_entities(&r->brush_id, 1, map_zorder_forward);
            return;
        }
        if (ui_button_event(&r->down)) {
            (void) session_reorder_entities(&r->brush_id, 1, map_zorder_backward);
            return;
        }
        if (ui_button_event(&r->del)) {
            map_id bid = r->brush_id;
            if (session_del_entities(&bid, 1) && bt->target_id == bid) {
                bt->target_id = map_id_nil;
                brush_tool_sync(bt, 0);
            }
            return;
        }
    }
}

static void brush_tool_panel_event(void *ctx)
{
    struct brush_tool *bt = ctx;
    const struct map *m = session_map();

    editor_asset_slot_event(
            &bt->ui.asset, asset_kind_floor,
            bt->inspect.active, bt->inspect.ids.v, bt->inspect.ids.len);

    enum ui_slider_ev s_ev = ui_slider_poll(&bt->ui.scale);
    if (s_ev & ui_slider_ev_changed)
        brush_tool_apply_material(bt, brush_field_scale, str_lit("Edit Brush Scale"), brush_ckey_scale);
    if (s_ev & ui_slider_ev_done) session_coalesce_break();

    enum ui_slider_ev a_ev = ui_slider_poll(&bt->ui.angle);
    if (a_ev & ui_slider_ev_changed)
        brush_tool_apply_material(bt, brush_field_angle, str_lit("Edit Brush Angle"), brush_ckey_angle);
    if (a_ev & ui_slider_ev_done) session_coalesce_break();

    enum ui_color_ev c_ev = ui_color_poll(&bt->ui.tint);
    if (c_ev & ui_color_ev_changed)
        brush_tool_apply_material(bt, brush_field_tint, str_lit("Edit Brush Tint"), brush_ckey_tint);
    if (c_ev & ui_color_ev_done) session_coalesce_break();

    if (bt->inspect.active) return;

    for (size_t i = 0; i < map_brush_mode_len; ++i) {
        if (!ui_button_event(&bt->ui.mode[i])) continue;
        bt->mode = (enum map_brush_mode) i;
        brush_tool_sync(bt, 0);
        return;
    }
    if (ui_button_event(&bt->ui.erase.active)) {
        bt->erase_all = false;
        brush_tool_sync(bt, 0);
        return;
    }
    if (ui_button_event(&bt->ui.erase.all)) {
        bt->erase_all = true;
        brush_tool_sync(bt, 0);
        return;
    }

    if (ui_slider_poll(&bt->ui.radius) & ui_slider_ev_changed)
        bt->dab.radius = ui_slider_value(&bt->ui.radius);
    if (ui_slider_poll(&bt->ui.softness) & ui_slider_ev_changed)
        bt->dab.softness = ui_slider_value(&bt->ui.softness) / 100.0;
    if (ui_slider_poll(&bt->ui.strength) & ui_slider_ev_changed)
        bt->dab.strength = ui_slider_value(&bt->ui.strength) / 100.0;
    if (ui_slider_poll(&bt->ui.noise) & ui_slider_ev_changed)
        bt->dab.noise = ui_slider_value(&bt->ui.noise) / 100.0;

    brush_tool_mask_rows_event(bt, m);
}


// -----------------------------------------------------------------------------
// lifecycle & vtable
// -----------------------------------------------------------------------------

static void *brush_tool_init(enum session_tool)
{
    struct brush_tool *bt = mem_alloc_t(bt);
    *bt = (struct brush_tool) {
        .mode = map_brush_paint,
        .dab = {
            .mode = map_brush_paint,
            .radius = 1.5,
            .softness = 0.5,
            .strength = 0.65,
            .noise = 0.0,
        },
        .defaults = map_brush_default(),
        .nodes = {
            .create = ui_node_nil,
            .masks = { .list = ui_node_nil },
        },
    };
    brush_tool_build_layout(bt);
    return bt;
}

static void brush_tool_cancel_drag(void *ctx)
{
    struct brush_tool *bt = ctx;
    if (!bt || !bt->stroke.active) return;

    map_id prev_target = bt->stroke.prev_target_id;
    bt->stroke = (typeof(bt->stroke)) {0};
    session_brush_stroke_cancel();

    const struct map *m = session_map();
    bt->target_id = (m && prev_target != map_id_nil && map_brush_get_c(m, prev_target))
        ? prev_target : map_id_nil;
    brush_tool_sync(bt, 0);
}

static void brush_tool_exit(void *ctx)
{
    brush_tool_cancel_drag(ctx);
}

static void brush_tool_free(void *ctx)
{
    struct brush_tool *bt = ctx;
    if (!bt) return;
    brush_tool_cancel_drag(bt);
    brush_clear_mask_rows(bt);
    strbuf_free(&bt->masks.sig);
    map_brush_free(&bt->defaults);
    arr_free(&bt->inspect.ids);
    ui_layout_free_widgets(&bt->layout);
    ui_layout_tree_free(&bt->layout);
    mem_free(bt);
}

static struct ui_layout_tree *brush_tool_layout(void *ctx)
{
    return &((struct brush_tool *) ctx)->layout;
}

static void brush_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct brush_tool *bt = ctx;
    if (!ids || !len) {
        bt->inspect.active = false;
        arr_clear(&bt->inspect.ids);
        return;
    }
    brush_tool_cancel_drag(bt);
    bt->inspect.active = true;
    arr_clear(&bt->inspect.ids);
    arr_append(&bt->inspect.ids, ids, len);
}

const struct editor_tool_ops editor_brush_tool_ops = {
    .topics = session_topic_assets
        | session_topic_selection
        | session_topic_entities
        | session_topic_pick
        | session_topic_levels
        | session_topic_layers,
    .init        = brush_tool_init,
    .free        = brush_tool_free,
    .exit        = brush_tool_exit,
    .layout      = brush_tool_layout,
    .sync        = brush_tool_sync,
    .panel       = { .event = brush_tool_panel_event },
    .canvas      = { .event = brush_tool_canvas_event, .render = brush_tool_canvas_render },
    .cancel_drag = brush_tool_cancel_drag,
    .set_inspect = brush_tool_set_inspect,
};
