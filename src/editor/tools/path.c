/* path.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit path_tool_lbl_w         = 56;
constexpr uint64_t path_ckey_width     = 0x50415401ULL;
constexpr uint64_t path_ckey_scale     = 0x50415402ULL;
constexpr uint64_t path_ckey_tint      = 0x50415403ULL;
constexpr uint64_t path_ckey_start_len = 0x50415404ULL;
constexpr uint64_t path_ckey_end_len   = 0x50415405ULL;

static const struct ui_dropdown_item path_align_items[] = {
    { .id = path_align_center + 1U, .text = "Center" },
    { .id = path_align_left   + 1U, .text = "Left"   },
    { .id = path_align_right  + 1U, .text = "Right"  },
};

static const struct ui_dropdown_item path_join_items[] = {
    { .id = path_join_miter + 1U, .text = "Miter" },
    { .id = path_join_bevel + 1U, .text = "Bevel" },
    { .id = path_join_round + 1U, .text = "Round" },
};

static const struct ui_dropdown_item path_end_style_items[] = {
    { .id = path_end_none     + 1U, .text = "None"     },
    { .id = path_end_fade     + 1U, .text = "Fade"     },
    { .id = path_end_triangle + 1U, .text = "Triangle" },
};

static const struct ui_dropdown_item path_taper_mode_items[] = {
    { .id = path_taper_len      + 1U, .text = "Length"       },
    { .id = path_taper_last_seg + 1U, .text = "Last Segment" },
};

enum path_patch_field : uint8_t
{
    path_field_width = 0,
    path_field_tex_scale,
    path_field_align,
    path_field_join,
    path_field_tint,
    path_field_closed,
    path_field_catmull,
    path_field_start_style,
    path_field_start_mode,
    path_field_start_len,
    path_field_end_style,
    path_field_end_mode,
    path_field_end_len,
};

struct path_tool
{
    struct ui_layout_tree *tree;
    struct map_path defaults;
    struct editor_curve_edit curve;

    bool inspecting;
    map_id_arr inspect_ids;
    asset_id last_asset_sel;

    ui_node node_start_mode, node_start_len;
    ui_node node_end_mode, node_end_len;

    struct
    {
        struct chrome_asset_slot asset;
        struct ui_slider width, tex_scale;
        struct ui_dropdown align, join;
        struct ui_color tint;
        struct ui_checkbox closed, catmull;
        struct ui_dropdown start_style, start_mode, end_style, end_mode;
        struct ui_slider start_len, end_len;
    } ui;
};


// -----------------------------------------------------------------------------
// patch & commit helpers
// -----------------------------------------------------------------------------

static void path_tool_patch_struct(
        struct map_path *dst, enum path_patch_field field, const struct path_tool *pt)
{
    switch (field)
    {
    case path_field_width:       { dst->width = ui_slider_value(&pt->ui.width); break; }
    case path_field_tex_scale:   { dst->tex_scale = ui_slider_value(&pt->ui.tex_scale); break; }
    case path_field_align:       { dst->align = (enum path_align) (ui_dropdown_selected(&pt->ui.align) - 1U); break; }
    case path_field_join:        { dst->join = (enum path_join) (ui_dropdown_selected(&pt->ui.join) - 1U); break; }
    case path_field_tint:        { dst->tint = ui_color_value(&pt->ui.tint); break; }
    case path_field_closed:      { (void) map_curve_set_closed(&dst->curve, ui_checkbox_checked(&pt->ui.closed)); break; }
    case path_field_catmull:     { (void) map_curve_set_catmull(&dst->curve, ui_checkbox_checked(&pt->ui.catmull)); break; }
    case path_field_start_style: { dst->start_end.style = (enum path_end_style) (ui_dropdown_selected(&pt->ui.start_style) - 1U); break; }
    case path_field_start_mode:  { dst->start_end.mode = (enum path_taper_mode) (ui_dropdown_selected(&pt->ui.start_mode) - 1U); break; }
    case path_field_start_len:   { dst->start_end.len = ui_slider_value(&pt->ui.start_len); break; }
    case path_field_end_style:   { dst->finish_end.style = (enum path_end_style) (ui_dropdown_selected(&pt->ui.end_style) - 1U); break; }
    case path_field_end_mode:    { dst->finish_end.mode = (enum path_taper_mode) (ui_dropdown_selected(&pt->ui.end_mode) - 1U); break; }
    case path_field_end_len:     { dst->finish_end.len = ui_slider_value(&pt->ui.end_len); break; }
    }
}

static void path_tool_commit_ids(
        const struct path_tool *pt,
        const map_id *ids,
        size_t len,
        enum path_patch_field field,
        struct str label,
        uint64_t ckey)
{
    const struct map *m = session_map();
    if (!m || !ids || !len) return;

    if (len == 1 && (field == path_field_closed || field == path_field_catmull)) {
        if (!editor_entity_unlocked(m, ids[0])) return;
        const struct map_path *cur = map_path_get_c(m, ids[0]);
        if (!cur) return;
        struct map_curve next = map_curve_clone(&cur->curve);
        bool ok = (field == path_field_closed)
            ? map_curve_set_closed(&next, ui_checkbox_checked(&pt->ui.closed))
            : map_curve_set_catmull(&next, ui_checkbox_checked(&pt->ui.catmull));
        if (ok) (void) session_set_entity_curve(ids[0], &next, label, ckey);
        map_curve_free(&next);
        return;
    }

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_path_arr vals = {0};
    for (size_t i = 0; i < len; ++i) {
        if (!editor_entity_unlocked(m, ids[i])) continue;
        const struct map_path *cur = map_path_get_c(m, ids[i]);
        if (!cur) continue;
        struct map_path next = map_path_clone(cur);
        path_tool_patch_struct(&next, field, pt);
        arr_push(&valid, ids[i]);
        arr_push(&vals, next);
    }
    if (valid.len)
        (void) session_set_paths_props(valid.v, valid.len, vals.v, label, ckey);
    for (size_t i = 0; i < vals.len; ++i) map_path_free(&vals.v[i]);
}

static void path_tool_apply_field(
        struct path_tool *pt, enum path_patch_field field, struct str label, uint64_t ckey)
{
    if (pt->inspecting) {
        path_tool_commit_ids(pt, pt->inspect_ids.v, pt->inspect_ids.len, field, label, ckey);
        return;
    }
    path_tool_patch_struct(&pt->defaults, field, pt);
    if (pt->curve.mode == editor_curve_edit && pt->curve.entity_id != map_id_nil)
        path_tool_commit_ids(pt, &pt->curve.entity_id, 1, field, label, ckey);
}


// -----------------------------------------------------------------------------
// sync
// -----------------------------------------------------------------------------

static void path_tool_sync_widgets(struct path_tool *pt, const struct map_path *src)
{
    ui_slider_set(&pt->ui.width, locus_bound(src->width, 0.05, 8.0));
    ui_slider_set(&pt->ui.tex_scale, locus_bound(src->tex_scale, 0.1, 8.0));
    (void) ui_dropdown_select(&pt->ui.align, (uint64_t) src->align + 1U);
    (void) ui_dropdown_select(&pt->ui.join, (uint64_t) src->join + 1U);
    if (!ui_color_is_open(&pt->ui.tint))
        ui_color_set(&pt->ui.tint, src->tint);
    ui_checkbox_set_checked(&pt->ui.closed, src->curve.closed);
    ui_checkbox_set_checked(&pt->ui.catmull, src->curve.catmull_rom);

    (void) ui_dropdown_select(&pt->ui.start_style, (uint64_t) src->start_end.style + 1U);
    (void) ui_dropdown_select(&pt->ui.start_mode, (uint64_t) src->start_end.mode + 1U);
    ui_slider_set(&pt->ui.start_len, locus_bound(src->start_end.len, 0.0, 8.0));
    (void) ui_dropdown_select(&pt->ui.end_style, (uint64_t) src->finish_end.style + 1U);
    (void) ui_dropdown_select(&pt->ui.end_mode, (uint64_t) src->finish_end.mode + 1U);
    ui_slider_set(&pt->ui.end_len, locus_bound(src->finish_end.len, 0.0, 8.0));

    if (!pt->tree) return;
    bool s_on = (src->start_end.style != path_end_none);
    bool e_on = (src->finish_end.style != path_end_none);
    ui_node_visible(pt->tree, pt->node_start_mode, s_on);
    ui_node_visible(pt->tree, pt->node_start_len, s_on && src->start_end.mode == path_taper_len);
    ui_node_visible(pt->tree, pt->node_end_mode, e_on);
    ui_node_visible(pt->tree, pt->node_end_len, e_on && src->finish_end.mode == path_taper_len);
    ui_layout_tree_dirty(pt->tree);
}

static void path_tool_sync(void *ctx, uint32_t dirty)
{
    struct path_tool *pt = ctx;
    const struct map *m = session_map();

    if (!pt->inspecting && (dirty & (session_topic_assets | session_topic_selection))) {
        editor_poll_tool_asset(
                session_tool_path, asset_kind_path,
                &pt->last_asset_sel, &pt->defaults.asset, nullptr);
    }

    const struct map_path *src = &pt->defaults;
    if (pt->inspecting && m) {
        for (size_t i = 0; i < pt->inspect_ids.len; ++i) {
            const struct map_path *p = map_path_get_c(m, pt->inspect_ids.v[i]);
            if (p) { src = p; break; }
        }
    }
    else if (pt->curve.mode == editor_curve_edit && pt->curve.entity_id != map_id_nil && m) {
        const struct map_path *p = map_path_get_c(m, pt->curve.entity_id);
        if (p) src = p;
    }

    editor_asset_slot_sync(
            &pt->ui.asset, "Path",
            pt->inspecting, pt->inspect_ids.v, pt->inspect_ids.len,
            &pt->defaults.asset);
    bool locked = pt->inspecting && !editor_any_unlocked(m, pt->inspect_ids.v, pt->inspect_ids.len);
    ui_widget_disabled(&pt->ui.width, locked);
    ui_widget_disabled(&pt->ui.tex_scale, locked);
    ui_widget_disabled(&pt->ui.align, locked);
    ui_widget_disabled(&pt->ui.join, locked);
    ui_widget_disabled(&pt->ui.tint, locked);
    ui_widget_disabled(&pt->ui.closed, locked);
    ui_widget_disabled(&pt->ui.catmull, locked);
    ui_widget_disabled(&pt->ui.start_style, locked);
    ui_widget_disabled(&pt->ui.start_mode, locked);
    ui_widget_disabled(&pt->ui.start_len, locked);
    ui_widget_disabled(&pt->ui.end_style, locked);
    ui_widget_disabled(&pt->ui.end_mode, locked);
    ui_widget_disabled(&pt->ui.end_len, locked);
    path_tool_sync_widgets(pt, src);
}


// -----------------------------------------------------------------------------
// panel & canvas events
// -----------------------------------------------------------------------------

static void path_tool_poll_taper(
        struct path_tool *pt,
        struct ui_dropdown *dd_style,
        struct ui_dropdown *dd_mode,
        struct ui_slider *sl_len,
        enum path_patch_field f_style,
        enum path_patch_field f_mode,
        enum path_patch_field f_len,
        uint64_t ckey)
{
    if (ui_dropdown_event(dd_style)) {
        path_tool_apply_field(pt, f_style, str_lit("Edit Path Taper"), 0);
        path_tool_sync(pt, 0);
    }
    if (ui_dropdown_event(dd_mode)) {
        path_tool_apply_field(pt, f_mode, str_lit("Edit Path Taper"), 0);
        path_tool_sync(pt, 0);
    }
    enum ui_slider_ev sev = ui_slider_poll(sl_len);
    if (sev & ui_slider_ev_changed)
        path_tool_apply_field(pt, f_len, str_lit("Edit Path Taper"), ckey);
    if (sev & ui_slider_ev_done) session_coalesce_break();
}

static void path_tool_panel_event(void *ctx)
{
    struct path_tool *pt = ctx;

    editor_asset_slot_event(
            &pt->ui.asset, asset_kind_path,
            pt->inspecting, pt->inspect_ids.v, pt->inspect_ids.len);

    enum ui_slider_ev wev = ui_slider_poll(&pt->ui.width);
    if (wev & ui_slider_ev_changed)
        path_tool_apply_field(pt, path_field_width, str_lit("Edit Path Width"), path_ckey_width);
    if (wev & ui_slider_ev_done) session_coalesce_break();

    enum ui_slider_ev sev = ui_slider_poll(&pt->ui.tex_scale);
    if (sev & ui_slider_ev_changed)
        path_tool_apply_field(pt, path_field_tex_scale, str_lit("Edit Path Scale"), path_ckey_scale);
    if (sev & ui_slider_ev_done) session_coalesce_break();

    if (ui_dropdown_event(&pt->ui.align))
        path_tool_apply_field(pt, path_field_align, str_lit("Edit Path Align"), 0);
    if (ui_dropdown_event(&pt->ui.join))
        path_tool_apply_field(pt, path_field_join, str_lit("Edit Path Join"), 0);

    enum ui_color_ev cev = ui_color_poll(&pt->ui.tint);
    if (cev & ui_color_ev_changed)
        path_tool_apply_field(pt, path_field_tint, str_lit("Edit Path Tint"), path_ckey_tint);
    if (cev & ui_color_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&pt->ui.closed))
        path_tool_apply_field(pt, path_field_closed, str_lit("Toggle Path Closed"), 0);
    if (ui_checkbox_event(&pt->ui.catmull))
        path_tool_apply_field(pt, path_field_catmull, str_lit("Toggle Path Catmull-Rom"), 0);

    path_tool_poll_taper(
            pt, &pt->ui.start_style, &pt->ui.start_mode, &pt->ui.start_len,
            path_field_start_style, path_field_start_mode, path_field_start_len,
            path_ckey_start_len);
    path_tool_poll_taper(
            pt, &pt->ui.end_style, &pt->ui.end_mode, &pt->ui.end_len,
            path_field_end_style, path_field_end_mode, path_field_end_len,
            path_ckey_end_len);
}

static void path_tool_canvas_event(void *ctx, struct rect area)
{
    struct path_tool *pt = ctx;
    if (pt->inspecting) return;

    struct map_curve finished = {0};
    if (!editor_curve_tool_canvas_event(&pt->curve, area, &finished))
        return;

    struct map *m = session_map();
    const struct map_layer *lyr = m ? map_active_layer(m) : nullptr;
    if (!lyr || lyr->locked) {
        chrome_log(st_warn, "Active layer is locked");
        map_curve_free(&finished);
        return;
    }

    struct map_path next = map_path_clone(&pt->defaults);
    map_curve_free(&next.curve);
    next.curve = finished;
    map_id id = session_add_path(lyr->id, &next);
    map_path_free(&next);

    if (id != map_id_nil) {
        session_select_set(&id, 1);
        (void) editor_curve_bind_entity(&pt->curve, id);
    }
}

static void path_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct path_tool *pt = ctx;
    if (pt->inspecting) return;

    if (pt->curve.mode == editor_curve_draw) {
        if (pt->curve.draft.pts.len >= 2) {
            struct map_path pv = pt->defaults;
            pv.curve = pt->curve.draft;
            editor_draw_path_preview(base, &pv, true);
        }
        editor_curve_render(&pt->curve, base + 1, area);
        return;
    }
    if (pt->curve.mode == editor_curve_edit) {
        editor_curve_render(&pt->curve, base, area);
        return;
    }
    editor_curve_tool_render_snap(&pt->curve, base, area);
}


// -----------------------------------------------------------------------------
// lifecycle, build & vtable
// -----------------------------------------------------------------------------

static void *path_tool_init(enum session_tool)
{
    struct path_tool *pt = mem_alloc_t(pt);
    struct map_path def = map_path_default();
    *pt = (struct path_tool) {
        .defaults = def,
        .node_start_mode = ui_node_nil,
        .node_start_len = ui_node_nil,
        .node_end_mode = ui_node_nil,
        .node_end_len = ui_node_nil,
        .ui = {
            .asset = chrome_asset_slot(.kind = asset_kind_path, .id = "asset", .tooltip = "Select or audition path texture"),
            .width = ui_slider(.value = def.width, .min = 0.05, .max = 8.0, .step = 0.05, .precision = 2, .unit = " g", .id = "width"),
            .tex_scale = ui_slider(.value = def.tex_scale, .min = 0.1, .max = 8.0, .step = 0.05, .precision = 2, .unit = "x", .id = "tex_scale"),
            .align = ui_dropdown(.items = path_align_items, .len = array_len(path_align_items), .selected = def.align + 1U, .id = "align"),
            .join = ui_dropdown(.items = path_join_items, .len = array_len(path_join_items), .selected = def.join + 1U, .id = "join"),
            .tint = ui_color(.value = def.tint, .alpha = true, .show_hex = true, .id = "tint"),
            .closed = ui_checkbox(.text = "Closed", .id = "closed"),
            .catmull = ui_checkbox(.text = "Catmull-Rom", .id = "catmull_rom"),
            .start_style = ui_dropdown(.items = path_end_style_items, .len = array_len(path_end_style_items), .selected = 1, .id = "start_style"),
            .start_mode = ui_dropdown(.items = path_taper_mode_items, .len = array_len(path_taper_mode_items), .selected = 1, .id = "start_mode"),
            .start_len = ui_slider(.value = 0.0, .min = 0.0, .max = 8.0, .step = 0.05, .precision = 2, .unit = " g", .id = "start_len"),
            .end_style = ui_dropdown(.items = path_end_style_items, .len = array_len(path_end_style_items), .selected = 1, .id = "end_style"),
            .end_mode = ui_dropdown(.items = path_taper_mode_items, .len = array_len(path_taper_mode_items), .selected = 1, .id = "end_mode"),
            .end_len = ui_slider(.value = 0.0, .min = 0.0, .max = 8.0, .step = 0.05, .precision = 2, .unit = " g", .id = "end_len"),
        },
    };
    return pt;
}

static void path_tool_free(void *ctx)
{
    struct path_tool *pt = ctx;
    if (!pt) return;
    editor_curve_edit_free(&pt->curve);
    map_path_free(&pt->defaults);
    arr_free(&pt->inspect_ids);
    chrome_asset_slot_free(&pt->ui.asset);
    ui_slider_free(&pt->ui.width);
    ui_slider_free(&pt->ui.tex_scale);
    ui_dropdown_free(&pt->ui.align);
    ui_dropdown_free(&pt->ui.join);
    ui_color_free(&pt->ui.tint);
    ui_checkbox_free(&pt->ui.closed);
    ui_checkbox_free(&pt->ui.catmull);
    ui_dropdown_free(&pt->ui.start_style);
    ui_dropdown_free(&pt->ui.start_mode);
    ui_slider_free(&pt->ui.start_len);
    ui_dropdown_free(&pt->ui.end_style);
    ui_dropdown_free(&pt->ui.end_mode);
    ui_slider_free(&pt->ui.end_len);
    mem_free(pt);
}

static void path_tool_exit(void *ctx) { editor_curve_clear(&((struct path_tool *) ctx)->curve); }
static void path_tool_cancel_drag(void *ctx) { editor_curve_cancel_drag(&((struct path_tool *) ctx)->curve); }

static void path_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct path_tool *pt = ctx;
    if (!ids || !len) { pt->inspecting = false; arr_clear(&pt->inspect_ids); return; }
    pt->inspecting = true;
    editor_curve_clear(&pt->curve);
    arr_clear(&pt->inspect_ids);
    for (size_t i = 0; i < len; ++i) arr_push(&pt->inspect_ids, ids[i]);
}

static void path_tool_build(void *ctx, struct ui_layout_tree *tree, struct ui_panel *)
{
    struct path_tool *pt = ctx;
    pt->tree = tree;

    ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
        ui_item(&pt->ui.asset, .w = ui_grow(1));
        ui_form(path_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Width", &pt->ui.width);
            ui_field("Scale", &pt->ui.tex_scale);
            ui_field("Align", &pt->ui.align);
            ui_field("Join",  &pt->ui.join);
            ui_field("Tint",  &pt->ui.tint);
        }
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
            ui_item(&pt->ui.closed);
            ui_item(&pt->ui.catmull);
        }

        ui_rule();
        ui_header("Start");
        ui_form(path_tool_lbl_w, .gap_y = ui_gap_xs) { ui_field("Style", &pt->ui.start_style); }
        ui_form(path_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &pt->node_start_mode) { ui_field("Mode", &pt->ui.start_mode); }
        ui_form(path_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &pt->node_start_len) { ui_field("Len", &pt->ui.start_len); }

        ui_rule();
        ui_header("End");
        ui_form(path_tool_lbl_w, .gap_y = ui_gap_xs) { ui_field("Style", &pt->ui.end_style); }
        ui_form(path_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &pt->node_end_mode) { ui_field("Mode", &pt->ui.end_mode); }
        ui_form(path_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &pt->node_end_len) { ui_field("Len", &pt->ui.end_len); }
    }
}

const struct editor_tool_ops editor_path_tool_ops = {
    .topics = session_topic_assets
        | session_topic_selection
        | session_topic_entities
        | session_topic_pick
        | session_topic_layers,
    .init          = path_tool_init,
    .free          = path_tool_free,
    .exit          = path_tool_exit,
    .build         = path_tool_build,
    .sync          = path_tool_sync,
    .panel_event   = path_tool_panel_event,
    .canvas_event  = path_tool_canvas_event,
    .canvas_render = path_tool_canvas_render,
    .cancel_drag   = path_tool_cancel_drag,
    .set_inspect   = path_tool_set_inspect,
};