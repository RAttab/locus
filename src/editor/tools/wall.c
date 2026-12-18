/* wall.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit wall_tool_lbl_w = 64;
constexpr uint64_t wall_ckey_thickness = 0x57414C01ULL;
constexpr uint64_t wall_ckey_scale     = 0x57414C02ULL;
constexpr uint64_t wall_ckey_tint      = 0x57414C03ULL;
constexpr uint64_t wall_ckey_ltint     = 0x57414C04ULL;
constexpr uint64_t wall_ckey_lopacity  = 0x57414C05ULL;

static const struct ui_dropdown_item wall_height_items[] = {
    { .id = map_wall_height_infinite + 1U, .text = "Infinite" },
    { .id = map_wall_height_layer    + 1U, .text = "Layer"    },
};

static const struct ui_dropdown_item wall_light_items[] = {
    { .id = map_wall_light_opaque      + 1U, .text = "Opaque"      },
    { .id = map_wall_light_translucent + 1U, .text = "Translucent" },
    { .id = map_wall_light_none        + 1U, .text = "None"        },
};

enum wall_patch_field : uint8_t
{
    wall_field_thickness = 0,
    wall_field_tex_scale,
    wall_field_align,
    wall_field_flip,
    wall_field_join,
    wall_field_height,
    wall_field_light,
    wall_field_light_tint,
    wall_field_light_opacity,
    wall_field_end_caps,
    wall_field_closed,
    wall_field_catmull,
    wall_field_tint,
};

struct wall_tool
{
    struct ui_layout_tree *tree;
    struct map_wall defaults;
    struct editor_curve_edit curve;

    bool inspecting;
    map_id_arr inspect_ids;
    asset_id last_asset_sel;

    ui_node node_light_trans;

    struct
    {
        struct chrome_asset_slot asset;
        struct ui_slider thickness, tex_scale, light_opacity;
        struct ui_dropdown align, join, height, light;
        struct ui_checkbox flip, end_caps, closed, catmull;
        struct ui_color tint, light_tint;
    } ui;
};


// -----------------------------------------------------------------------------
// patch & commit helpers
// -----------------------------------------------------------------------------

static void wall_tool_patch_struct(
        struct map_wall *dst, enum wall_patch_field field, const struct wall_tool *wt)
{
    switch (field)
    {
    case wall_field_thickness:     { dst->thickness = ui_slider_value(&wt->ui.thickness); break; }
    case wall_field_tex_scale:     { dst->tex_scale = ui_slider_value(&wt->ui.tex_scale); break; }
    case wall_field_align: {
        dst->align = (enum path_align) (ui_dropdown_selected(&wt->ui.align) - 1U);
        break;
    }
    case wall_field_flip:          { dst->flip = ui_checkbox_checked(&wt->ui.flip); break; }
    case wall_field_join: {
        dst->join = (enum path_join) (ui_dropdown_selected(&wt->ui.join) - 1U);
        break;
    }
    case wall_field_height: {
        dst->height_mode = (enum map_wall_height) (ui_dropdown_selected(&wt->ui.height) - 1U);
        break;
    }
    case wall_field_light: {
        dst->light_mode = (enum map_wall_light) (ui_dropdown_selected(&wt->ui.light) - 1U);
        break;
    }
    case wall_field_light_tint:    { dst->light_tint = ui_color_value(&wt->ui.light_tint); break; }
    case wall_field_light_opacity: { dst->light_opacity = ui_slider_value(&wt->ui.light_opacity); break; }
    case wall_field_end_caps:      { dst->end_caps = ui_checkbox_checked(&wt->ui.end_caps); break; }
    case wall_field_closed: {
        (void) map_curve_set_closed(&dst->curve, ui_checkbox_checked(&wt->ui.closed));
        break;
    }
    case wall_field_catmull: {
        (void) map_curve_set_catmull(&dst->curve, ui_checkbox_checked(&wt->ui.catmull));
        break;
    }
    case wall_field_tint:          { dst->tint = ui_color_value(&wt->ui.tint); break; }
    }
}

static void wall_tool_commit_ids(
        const struct wall_tool *wt,
        const map_id *ids,
        size_t len,
        enum wall_patch_field field,
        struct str label,
        uint64_t ckey)
{
    const struct map *m = session_map();
    if (!m || !ids || !len) return;

    if (field == wall_field_closed || field == wall_field_catmull) {
        bool on = (field == wall_field_closed)
            ? ui_checkbox_checked(&wt->ui.closed)
            : ui_checkbox_checked(&wt->ui.catmull);
        locus_cleanup(arr_cleanup) map_id_arr valid = {0};
        for (size_t i = 0; i < len; ++i) {
            if (editor_entity_unlocked(m, ids[i])) arr_push(&valid, ids[i]);
        }
        if (valid.len) {
            (void) session_set_walls_curve_flags(
                    valid.v, valid.len,
                    field == wall_field_closed, on,
                    field == wall_field_catmull, on, label);
        }
        return;
    }

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_wall_arr vals = {0};
    for (size_t i = 0; i < len; ++i) {
        if (!editor_entity_unlocked(m, ids[i])) continue;
        const struct map_wall *cur = map_wall_get_c(m, ids[i]);
        if (!cur) continue;
        struct map_wall next = map_wall_clone(cur);
        wall_tool_patch_struct(&next, field, wt);
        arr_push(&valid, ids[i]);
        arr_push(&vals, next);
    }
    if (valid.len)
        (void) session_set_walls_props(valid.v, valid.len, vals.v, label, ckey);
    for (size_t i = 0; i < vals.len; ++i) map_wall_free(&vals.v[i]);
}

static void wall_tool_apply_field(
        struct wall_tool *wt, enum wall_patch_field field, struct str label, uint64_t ckey)
{
    if (wt->inspecting) {
        wall_tool_commit_ids(wt, wt->inspect_ids.v, wt->inspect_ids.len, field, label, ckey);
        return;
    }

    wall_tool_patch_struct(&wt->defaults, field, wt);
    if (wt->curve.mode == editor_curve_edit && wt->curve.entity_id != map_id_nil)
        wall_tool_commit_ids(wt, &wt->curve.entity_id, 1, field, label, ckey);
}


// -----------------------------------------------------------------------------
// sync
// -----------------------------------------------------------------------------

static void wall_tool_sync_widgets(struct wall_tool *wt, const struct map_wall *src)
{
    ui_slider_set(&wt->ui.thickness, locus_bound(src->thickness, 0.05, 4.0));
    ui_slider_set(&wt->ui.tex_scale, locus_bound(src->tex_scale, 0.1, 8.0));
    (void) ui_dropdown_select(&wt->ui.align, (uint64_t) src->align + 1U);
    ui_checkbox_set_checked(&wt->ui.flip, src->flip);
    (void) ui_dropdown_select(&wt->ui.join, (uint64_t) src->join + 1U);
    (void) ui_dropdown_select(&wt->ui.height, (uint64_t) src->height_mode + 1U);
    (void) ui_dropdown_select(&wt->ui.light, (uint64_t) src->light_mode + 1U);

    if (!ui_color_is_open(&wt->ui.light_tint))
        ui_color_set(&wt->ui.light_tint, src->light_tint);
    ui_slider_set(&wt->ui.light_opacity, locus_bound(src->light_opacity, 0.0, 1.0));
    ui_checkbox_set_checked(&wt->ui.end_caps, src->end_caps);
    ui_checkbox_set_checked(&wt->ui.closed, src->curve.closed);
    ui_checkbox_set_checked(&wt->ui.catmull, src->curve.catmull_rom);
    if (!ui_color_is_open(&wt->ui.tint))
        ui_color_set(&wt->ui.tint, src->tint);

    if (wt->tree) {
        ui_node_visible(
                wt->tree, wt->node_light_trans,
                src->light_mode == map_wall_light_translucent);
        ui_layout_tree_dirty(wt->tree);
    }
}

static void wall_tool_sync(void *ctx, uint32_t dirty)
{
    struct wall_tool *wt = ctx;
    const struct map *m = session_map();

    if (!wt->inspecting && (dirty & (session_topic_assets | session_topic_selection))) {
        editor_poll_tool_asset(
                session_tool_wall, asset_kind_wall,
                &wt->last_asset_sel, &wt->defaults.asset, &wt->defaults.end_cap);
    }

    const struct map_wall *src = &wt->defaults;
    if (wt->inspecting && m) {
        for (size_t i = 0; i < wt->inspect_ids.len; ++i) {
            const struct map_wall *w = map_wall_get_c(m, wt->inspect_ids.v[i]);
            if (w) { src = w; break; }
        }
    }
    else if (wt->curve.mode == editor_curve_edit && wt->curve.entity_id != map_id_nil && m) {
        const struct map_wall *w = map_wall_get_c(m, wt->curve.entity_id);
        if (w) src = w;
    }

    editor_asset_slot_sync(
            &wt->ui.asset, "Wall",
            wt->inspecting, wt->inspect_ids.v, wt->inspect_ids.len,
            &wt->defaults.asset);
    bool locked = wt->inspecting && !editor_any_unlocked(m, wt->inspect_ids.v, wt->inspect_ids.len);
    ui_widget_disabled(&wt->ui.thickness, locked);
    ui_widget_disabled(&wt->ui.tex_scale, locked);
    ui_widget_disabled(&wt->ui.align, locked);
    ui_widget_disabled(&wt->ui.flip, locked);
    ui_widget_disabled(&wt->ui.join, locked);
    ui_widget_disabled(&wt->ui.height, locked);
    ui_widget_disabled(&wt->ui.light, locked);
    ui_widget_disabled(&wt->ui.light_tint, locked);
    ui_widget_disabled(&wt->ui.light_opacity, locked);
    ui_widget_disabled(&wt->ui.end_caps, locked);
    ui_widget_disabled(&wt->ui.closed, locked);
    ui_widget_disabled(&wt->ui.catmull, locked);
    ui_widget_disabled(&wt->ui.tint, locked);
    wall_tool_sync_widgets(wt, src);
}


// -----------------------------------------------------------------------------
// panel & canvas events
// -----------------------------------------------------------------------------

static void wall_tool_panel_event(void *ctx)
{
    struct wall_tool *wt = ctx;

    editor_asset_slot_event(
            &wt->ui.asset, asset_kind_wall,
            wt->inspecting, wt->inspect_ids.v, wt->inspect_ids.len);

    enum ui_slider_ev tev = ui_slider_poll(&wt->ui.thickness);
    if (tev & ui_slider_ev_changed)
        wall_tool_apply_field(wt, wall_field_thickness, str_lit("Edit Wall Thickness"), wall_ckey_thickness);
    if (tev & ui_slider_ev_done) session_coalesce_break();

    enum ui_slider_ev sev = ui_slider_poll(&wt->ui.tex_scale);
    if (sev & ui_slider_ev_changed)
        wall_tool_apply_field(wt, wall_field_tex_scale, str_lit("Edit Wall Scale"), wall_ckey_scale);
    if (sev & ui_slider_ev_done) session_coalesce_break();

    if (ui_dropdown_event(&wt->ui.align))
        wall_tool_apply_field(wt, wall_field_align, str_lit("Edit Wall Align"), 0);
    if (ui_checkbox_event(&wt->ui.flip))
        wall_tool_apply_field(wt, wall_field_flip, str_lit("Flip Wall"), 0);
    if (ui_dropdown_event(&wt->ui.join))
        wall_tool_apply_field(wt, wall_field_join, str_lit("Edit Wall Join"), 0);
    if (ui_dropdown_event(&wt->ui.height))
        wall_tool_apply_field(wt, wall_field_height, str_lit("Edit Wall Height"), 0);

    if (ui_dropdown_event(&wt->ui.light)) {
        wall_tool_apply_field(wt, wall_field_light, str_lit("Edit Wall Light"), 0);
        wall_tool_sync(wt, 0);
    }

    enum ui_color_ev lcev = ui_color_poll(&wt->ui.light_tint);
    if (lcev & ui_color_ev_changed)
        wall_tool_apply_field(wt, wall_field_light_tint, str_lit("Edit Wall Light Tint"), wall_ckey_ltint);
    if (lcev & ui_color_ev_done) session_coalesce_break();

    enum ui_slider_ev loev = ui_slider_poll(&wt->ui.light_opacity);
    if (loev & ui_slider_ev_changed)
        wall_tool_apply_field(wt, wall_field_light_opacity, str_lit("Edit Wall Opacity"), wall_ckey_lopacity);
    if (loev & ui_slider_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&wt->ui.end_caps))
        wall_tool_apply_field(wt, wall_field_end_caps, str_lit("Toggle End Caps"), 0);
    if (ui_checkbox_event(&wt->ui.closed))
        wall_tool_apply_field(wt, wall_field_closed, str_lit("Toggle Wall Closed"), 0);
    if (ui_checkbox_event(&wt->ui.catmull))
        wall_tool_apply_field(wt, wall_field_catmull, str_lit("Toggle Wall Catmull-Rom"), 0);

    enum ui_color_ev cev = ui_color_poll(&wt->ui.tint);
    if (cev & ui_color_ev_changed)
        wall_tool_apply_field(wt, wall_field_tint, str_lit("Edit Wall Tint"), wall_ckey_tint);
    if (cev & ui_color_ev_done) session_coalesce_break();
}

static void wall_tool_canvas_event(void *ctx, struct rect area)
{
    struct wall_tool *wt = ctx;
    if (wt->inspecting) return;

    struct map_curve finished = {0};
    if (!editor_curve_tool_canvas_event(&wt->curve, area, &finished))
        return;

    struct map *m = session_map();
    const struct map_layer *lyr = m ? map_active_layer(m) : nullptr;
    if (!lyr || lyr->locked) {
        chrome_log(st_warn, "Active layer is locked");
        map_curve_free(&finished);
        return;
    }

    struct map_wall next = map_wall_clone(&wt->defaults);
    map_curve_free(&next.curve);
    next.curve = finished;
    map_id id = session_add_wall(lyr->id, &next);
    map_wall_free(&next);

    if (id != map_id_nil) {
        session_select_set(&id, 1);
        (void) editor_curve_bind_entity(&wt->curve, id);
    }
}

static void wall_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct wall_tool *wt = ctx;
    if (wt->inspecting) return;

    if (wt->curve.mode == editor_curve_draw) {
        if (wt->curve.draft.pts.len >= 2) {
            struct map_wall pv = wt->defaults;
            pv.curve = wt->curve.draft;
            editor_draw_wall_preview(base, &pv, nullptr, 0);
        }
        editor_curve_render(&wt->curve, base + 1, area);
        return;
    }
    if (wt->curve.mode == editor_curve_edit) {
        editor_curve_render(&wt->curve, base, area);
        return;
    }
    editor_curve_tool_render_snap(&wt->curve, base, area);
}


// -----------------------------------------------------------------------------
// lifecycle, build & vtable
// -----------------------------------------------------------------------------

static void *wall_tool_init(enum session_tool)
{
    struct wall_tool *wt = mem_alloc_t(wt);
    wt->defaults = map_wall_default();
    wt->node_light_trans = ui_node_nil;

    wt->ui.asset = chrome_asset_slot(
            .kind = asset_kind_wall, .id = "asset",
            .tooltip = "Select or audition wall texture");
    wt->ui.thickness = ui_slider(
            .value = wt->defaults.thickness, .min = 0.05, .max = 4.0,
            .step = 0.05, .precision = 2, .unit = " g", .id = "thickness");
    wt->ui.tex_scale = ui_slider(
            .value = wt->defaults.tex_scale, .min = 0.1, .max = 8.0,
            .step = 0.05, .precision = 2, .unit = "x", .id = "tex_scale");
    wt->ui.align = ui_dropdown(
            .items = path_align_items, .len = array_len(path_align_items),
            .selected = wt->defaults.align + 1U, .id = "align");
    wt->ui.flip = ui_checkbox(.text = "Flip", .id = "flip");
    wt->ui.join = ui_dropdown(
            .items = path_join_items, .len = array_len(path_join_items),
            .selected = wt->defaults.join + 1U, .id = "join");
    wt->ui.height = ui_dropdown(
            .items = wall_height_items, .len = array_len(wall_height_items),
            .selected = wt->defaults.height_mode + 1U, .id = "height");
    wt->ui.light = ui_dropdown(
            .items = wall_light_items, .len = array_len(wall_light_items),
            .selected = wt->defaults.light_mode + 1U, .id = "light");
    wt->ui.light_tint = ui_color(
            .value = wt->defaults.light_tint, .alpha = true, .show_hex = true, .id = "light_tint");
    wt->ui.light_opacity = ui_slider(
            .value = wt->defaults.light_opacity, .min = 0.0, .max = 1.0,
            .step = 0.05, .precision = 2, .id = "light_opacity");
    wt->ui.end_caps = ui_checkbox(.text = "End Caps", .checked = wt->defaults.end_caps, .id = "end_caps");
    wt->ui.closed = ui_checkbox(.text = "Closed", .id = "closed");
    wt->ui.catmull = ui_checkbox(.text = "Catmull-Rom", .id = "catmull_rom");
    wt->ui.tint = ui_color(
            .value = wt->defaults.tint, .alpha = true, .show_hex = true, .id = "tint");
    return wt;
}

static void wall_tool_free(void *ctx)
{
    struct wall_tool *wt = ctx;
    if (!wt) return;
    editor_curve_edit_free(&wt->curve);
    map_wall_free(&wt->defaults);
    arr_free(&wt->inspect_ids);
    chrome_asset_slot_free(&wt->ui.asset);
    ui_slider_free(&wt->ui.thickness);
    ui_slider_free(&wt->ui.tex_scale);
    ui_dropdown_free(&wt->ui.align);
    ui_checkbox_free(&wt->ui.flip);
    ui_dropdown_free(&wt->ui.join);
    ui_dropdown_free(&wt->ui.height);
    ui_dropdown_free(&wt->ui.light);
    ui_color_free(&wt->ui.light_tint);
    ui_slider_free(&wt->ui.light_opacity);
    ui_checkbox_free(&wt->ui.end_caps);
    ui_checkbox_free(&wt->ui.closed);
    ui_checkbox_free(&wt->ui.catmull);
    ui_color_free(&wt->ui.tint);
    mem_free(wt);
}

static void wall_tool_exit(void *ctx)
{
    struct wall_tool *wt = ctx;
    editor_curve_clear(&wt->curve);
}

static void wall_tool_cancel_drag(void *ctx)
{
    editor_curve_cancel_drag(&((struct wall_tool *) ctx)->curve);
}

static void wall_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct wall_tool *wt = ctx;
    if (!ids || !len) {
        wt->inspecting = false;
        arr_clear(&wt->inspect_ids);
        return;
    }

    wt->inspecting = true;
    editor_curve_clear(&wt->curve);
    arr_clear(&wt->inspect_ids);
    for (size_t i = 0; i < len; ++i)
        arr_push(&wt->inspect_ids, ids[i]);
}

static void wall_tool_build(void *ctx, struct ui_layout_tree *tree, struct ui_panel *)
{
    struct wall_tool *wt = ctx;
    wt->tree = tree;

    ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
        ui_item(&wt->ui.asset, .w = ui_grow(1));
        ui_form(wall_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Thick", &wt->ui.thickness);
            ui_field("Scale", &wt->ui.tex_scale);
            ui_field("Align", &wt->ui.align);
        }
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
            ui_item(&wt->ui.flip);
            ui_item(&wt->ui.end_caps);
        }
        ui_form(wall_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Join",   &wt->ui.join);
            ui_field("Height", &wt->ui.height);
            ui_field("Light",  &wt->ui.light);
        }
        ui_form(wall_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &wt->node_light_trans) {
            ui_field("L.Tint",  &wt->ui.light_tint);
            ui_field("Opacity", &wt->ui.light_opacity);
        }
        ui_form(wall_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Tint", &wt->ui.tint);
        }
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
            ui_item(&wt->ui.closed);
            ui_item(&wt->ui.catmull);
        }
    }
}

const struct editor_tool_ops editor_wall_tool_ops = {
    .topics = session_topic_assets
        | session_topic_selection
        | session_topic_entities
        | session_topic_pick
        | session_topic_layers,
    .init          = wall_tool_init,
    .free          = wall_tool_free,
    .exit          = wall_tool_exit,
    .build         = wall_tool_build,
    .sync          = wall_tool_sync,
    .panel_event   = wall_tool_panel_event,
    .canvas_event  = wall_tool_canvas_event,
    .canvas_render = wall_tool_canvas_render,
    .cancel_drag   = wall_tool_cancel_drag,
    .set_inspect   = wall_tool_set_inspect,
};