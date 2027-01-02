/* path.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------


enum path_ckey : uint64_t
{
    path_ckey_scale = hist_ckey(session_ckey_ns_path, 1),
    path_ckey_tint,
    path_ckey_start_len,
    path_ckey_end_len,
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
    path_field_scale = 0,
    path_field_flip,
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

struct path_end_ui
{
    struct ui_dropdown style, mode;
    struct ui_slider len;
};

struct path_tool
{
    struct ui_layout_tree layout;
    struct map_path defaults;
    struct editor_curve_edit curve;
    asset_id last_asset_sel;

    struct
    {
        bool active;
        map_id_arr ids;
    } inspect;

    struct
    {
        ui_node limit;
        struct { ui_node mode, len; } start, end;
    } nodes;

    struct editor_curve_limit limit;

    struct
    {
        struct chrome_asset_slot asset;
        struct ui_label limit;
        struct ui_dropdown join;
        struct ui_slider scale;
        struct ui_color tint;
        struct ui_button flip;
        struct ui_checkbox closed, catmull;
        struct path_end_ui start, end;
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
    case path_field_scale:       { dst->style.scale = ui_slider_value(&pt->ui.scale); break; }
    case path_field_flip:        { dst->style.flip = ui_button_checked(&pt->ui.flip); break; }
    case path_field_join:        { dst->style.join = (enum path_join) (ui_dropdown_selected(&pt->ui.join) - 1U); break; }
    case path_field_tint:        { dst->style.tint = ui_color_value(&pt->ui.tint); break; }
    case path_field_closed: {
        bool on = ui_checkbox_checked(&pt->ui.closed);
        if (dst->curve.pts.len >= 2) (void) map_curve_set_closed(&dst->curve, on);
        else dst->curve.closed = on;
        break;
    }
    case path_field_catmull: {
        bool on = ui_checkbox_checked(&pt->ui.catmull);
        if (dst->curve.pts.len >= 2) (void) map_curve_set_catmull(&dst->curve, on);
        else dst->curve.catmull_rom = on;
        break;
    }
    case path_field_start_style: { dst->style.ends.start.style = (enum path_end_style) (ui_dropdown_selected(&pt->ui.start.style) - 1U); break; }
    case path_field_start_mode:  { dst->style.ends.start.mode = (enum path_taper_mode) (ui_dropdown_selected(&pt->ui.start.mode) - 1U); break; }
    case path_field_start_len:   { dst->style.ends.start.len = ui_slider_value(&pt->ui.start.len); break; }
    case path_field_end_style:   { dst->style.ends.end.style = (enum path_end_style) (ui_dropdown_selected(&pt->ui.end.style) - 1U); break; }
    case path_field_end_mode:    { dst->style.ends.end.mode = (enum path_taper_mode) (ui_dropdown_selected(&pt->ui.end.mode) - 1U); break; }
    case path_field_end_len:     { dst->style.ends.end.len = ui_slider_value(&pt->ui.end.len); break; }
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
    if (pt->inspect.active) {
        path_tool_commit_ids(pt, pt->inspect.ids.v, pt->inspect.ids.len, field, label, ckey);
        return;
    }
    path_tool_patch_struct(&pt->defaults, field, pt);
    if (pt->curve.mode == editor_curve_draw &&
        (field == path_field_closed || field == path_field_catmull))
    {
        editor_curve_set_draft_flags(
                &pt->curve, pt->defaults.curve.closed, pt->defaults.curve.catmull_rom);
    }
    if (pt->curve.mode == editor_curve_edit && pt->curve.entity_id != map_id_nil)
        path_tool_commit_ids(pt, &pt->curve.entity_id, 1, field, label, ckey);
}


// -----------------------------------------------------------------------------
// sync
// -----------------------------------------------------------------------------

static void path_tool_sync_widgets(struct path_tool *pt, const struct map_path *src)
{
    ui_slider_set(&pt->ui.scale, locus_bound(src->style.scale, 0.1, 8.0));
    ui_button_set_checked(&pt->ui.flip, src->style.flip);
    (void) ui_dropdown_select(&pt->ui.join, (uint64_t) src->style.join + 1U);
    if (!ui_color_is_open(&pt->ui.tint))
        ui_color_set(&pt->ui.tint, src->style.tint);
    ui_checkbox_set_checked(&pt->ui.closed, src->curve.closed);
    ui_checkbox_set_checked(&pt->ui.catmull, src->curve.catmull_rom);

    (void) ui_dropdown_select(&pt->ui.start.style, (uint64_t) src->style.ends.start.style + 1U);
    (void) ui_dropdown_select(&pt->ui.start.mode, (uint64_t) src->style.ends.start.mode + 1U);
    ui_slider_set(&pt->ui.start.len, locus_bound(src->style.ends.start.len, 0.0, 8.0));
    (void) ui_dropdown_select(&pt->ui.end.style, (uint64_t) src->style.ends.end.style + 1U);
    (void) ui_dropdown_select(&pt->ui.end.mode, (uint64_t) src->style.ends.end.mode + 1U);
    ui_slider_set(&pt->ui.end.len, locus_bound(src->style.ends.end.len, 0.0, 8.0));

    bool s_on = (src->style.ends.start.style != path_end_none);
    bool e_on = (src->style.ends.end.style != path_end_none);
    ui_node_visible(&pt->layout, pt->nodes.start.mode, s_on);
    ui_node_visible(&pt->layout, pt->nodes.start.len, s_on && src->style.ends.start.mode == path_taper_len);
    ui_node_visible(&pt->layout, pt->nodes.end.mode, e_on);
    ui_node_visible(&pt->layout, pt->nodes.end.len, e_on && src->style.ends.end.mode == path_taper_len);
    ui_layout_tree_dirty(&pt->layout);
}

static void path_tool_sync(void *ctx, uint32_t dirty)
{
    struct path_tool *pt = ctx;
    const struct map *m = session_map();

    if (pt->curve.mode == editor_curve_edit && !editor_curve_target_get(&pt->curve))
        editor_curve_clear(&pt->curve);

    if (!pt->inspect.active && (dirty & (session_topic_assets | session_topic_selection))) {
        if (editor_poll_tool_asset(
                session_tool_path, asset_kind_path,
                &pt->last_asset_sel, &pt->defaults.style.asset, nullptr) &&
            pt->curve.mode == editor_curve_edit)
        {
            editor_curve_clear(&pt->curve);
        }
    }

    const struct map_path *src = &pt->defaults;
    if (pt->inspect.active && m) {
        for (size_t i = 0; i < pt->inspect.ids.len; ++i) {
            const struct map_path *p = map_path_get_c(m, pt->inspect.ids.v[i]);
            if (p) { src = p; break; }
        }
    }
    else if (pt->curve.mode == editor_curve_edit && pt->curve.entity_id != map_id_nil && m) {
        const struct map_path *p = map_path_get_c(m, pt->curve.entity_id);
        if (p) src = p;
    }

    editor_asset_slot_sync(
            &pt->ui.asset, "Path",
            pt->inspect.active, pt->inspect.ids.v, pt->inspect.ids.len,
            &pt->defaults.style.asset);
    bool locked = pt->inspect.active && !editor_any_unlocked(m, pt->inspect.ids.v, pt->inspect.ids.len);
    bool ends_off = locked || src->curve.closed;
    ui_widget_disabled(&pt->ui.scale, locked);
    ui_widget_disabled(&pt->ui.flip, locked);
    ui_widget_disabled(&pt->ui.join, locked);
    ui_widget_disabled(&pt->ui.tint, locked);
    ui_widget_disabled(&pt->ui.closed, locked);
    ui_widget_disabled(&pt->ui.catmull, locked);
    ui_widget_disabled(&pt->ui.start.style, ends_off);
    ui_widget_disabled(&pt->ui.start.mode, ends_off);
    ui_widget_disabled(&pt->ui.start.len, ends_off);
    ui_widget_disabled(&pt->ui.end.style, ends_off);
    ui_widget_disabled(&pt->ui.end.mode, ends_off);
    ui_widget_disabled(&pt->ui.end.len, ends_off);
    path_tool_sync_widgets(pt, src);
    editor_curve_limit_sync(
            &pt->curve, pt->inspect.active, &pt->layout, pt->nodes.limit, &pt->ui.limit,
            &pt->limit);
}


// -----------------------------------------------------------------------------
// panel & canvas events
// -----------------------------------------------------------------------------

static void path_tool_poll_taper(
        struct path_tool *pt,
        struct path_end_ui *end_ui,
        enum path_patch_field f_style,
        enum path_patch_field f_mode,
        enum path_patch_field f_len,
        uint64_t ckey)
{
    if (ui_dropdown_event(&end_ui->style)) {
        path_tool_apply_field(pt, f_style, str_lit("Edit Path Taper"), 0);
        path_tool_sync(pt, 0);
    }
    if (ui_dropdown_event(&end_ui->mode)) {
        path_tool_apply_field(pt, f_mode, str_lit("Edit Path Taper"), 0);
        path_tool_sync(pt, 0);
    }
    enum ui_slider_ev sev = ui_slider_poll(&end_ui->len);
    if (sev & ui_slider_ev_changed)
        path_tool_apply_field(pt, f_len, str_lit("Edit Path Taper"), ckey);
    if (sev & ui_slider_ev_done) session_coalesce_break();
}

static void path_tool_panel_event(void *ctx)
{
    struct path_tool *pt = ctx;

    editor_asset_slot_event(
            &pt->ui.asset, asset_kind_path,
            pt->inspect.active, pt->inspect.ids.v, pt->inspect.ids.len);

    enum ui_slider_ev sev = ui_slider_poll(&pt->ui.scale);
    if (sev & ui_slider_ev_changed)
        path_tool_apply_field(pt, path_field_scale, str_lit("Edit Path Scale"), path_ckey_scale);
    if (sev & ui_slider_ev_done) session_coalesce_break();

    if (ui_button_event(&pt->ui.flip))
        path_tool_apply_field(pt, path_field_flip, str_lit("Flip Path"), 0);
    if (ui_dropdown_event(&pt->ui.join))
        path_tool_apply_field(pt, path_field_join, str_lit("Edit Path Join"), 0);

    enum ui_color_ev cev = ui_color_poll(&pt->ui.tint);
    if (cev & ui_color_ev_changed)
        path_tool_apply_field(pt, path_field_tint, str_lit("Edit Path Tint"), path_ckey_tint);
    if (cev & ui_color_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&pt->ui.closed)) {
        path_tool_apply_field(pt, path_field_closed, str_lit("Toggle Path Closed"), 0);
        path_tool_sync(pt, 0);
    }
    if (ui_checkbox_event(&pt->ui.catmull))
        path_tool_apply_field(pt, path_field_catmull, str_lit("Toggle Path Auto-Smooth"), 0);

    path_tool_poll_taper(
            pt, &pt->ui.start,
            path_field_start_style, path_field_start_mode, path_field_start_len,
            path_ckey_start_len);
    path_tool_poll_taper(
            pt, &pt->ui.end,
            path_field_end_style, path_field_end_mode, path_field_end_len,
            path_ckey_end_len);
}

static void path_tool_toggle_cb(
        struct path_tool *pt,
        struct ui_checkbox *cb,
        enum path_patch_field field,
        struct str label)
{
    ui_checkbox_set_checked(cb, !ui_checkbox_checked(cb));
    path_tool_apply_field(pt, field, label, 0);
}

static void path_tool_poll_cmds(struct path_tool *pt)
{
    ui_cmd_t cmd = ui_cmd_poll_scope(chrome_scope_editor_path);
    if (!cmd) return;
    path_tool_sync(pt, 0);

    switch (cmd)
    {
    case chrome_cmd_path_flip: {
        ui_button_set_checked(&pt->ui.flip, !ui_button_checked(&pt->ui.flip));
        path_tool_apply_field(pt, path_field_flip, str_lit("Flip Path"), 0);
        break;
    }
    case chrome_cmd_path_closed: {
        path_tool_toggle_cb(pt, &pt->ui.closed, path_field_closed, str_lit("Toggle Path Closed"));
        path_tool_sync(pt, 0);
        break;
    }
    case chrome_cmd_path_auto_smooth: {
        path_tool_toggle_cb(
                pt, &pt->ui.catmull, path_field_catmull, str_lit("Toggle Path Auto-Smooth"));
        break;
    }
    default: { break; }
    }
}

static void path_tool_canvas_event(void *ctx, struct rect area)
{
    struct path_tool *pt = ctx;
    if (pt->inspect.active) return;

    path_tool_poll_cmds(pt);

    enum editor_curve_mode prev_mode = pt->curve.mode;
    struct map_curve finished = {0};
    if (!editor_curve_tool_canvas_event(
                &pt->curve, area,
                pt->defaults.curve.closed, pt->defaults.curve.catmull_rom,
                &finished))
    {
        if (prev_mode == editor_curve_edit && pt->curve.mode != editor_curve_edit)
            path_tool_sync(pt, 0);
        else
            editor_curve_limit_sync(
                    &pt->curve, pt->inspect.active, &pt->layout, pt->nodes.limit, &pt->ui.limit,
                    &pt->limit);
        return;
    }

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
        editor_curve_limit_sync(
                &pt->curve, pt->inspect.active, &pt->layout, pt->nodes.limit, &pt->ui.limit,
                &pt->limit);
    }
}

static void path_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct path_tool *pt = ctx;
    if (pt->inspect.active) return;

    if (pt->curve.mode == editor_curve_draw && pt->curve.draft.pts.len >= 2) {
        struct map_path pv = pt->defaults;
        pv.curve = pt->curve.draft;
        editor_draw_path_preview(base, &pv, true, &pt->curve.flat);
    }
    editor_curve_limit_sync(
            &pt->curve, pt->inspect.active, &pt->layout, pt->nodes.limit, &pt->ui.limit,
            &pt->limit);

    if (pt->curve.mode == editor_curve_draw) {
        editor_curve_render(&pt->curve, base + 1, area);
    }
    else if (pt->curve.mode == editor_curve_edit) {
        editor_curve_render(&pt->curve, base, area);
        editor_curve_tool_render_snap(&pt->curve, base + 2, area);
    }
    else {
        editor_curve_tool_render_snap(&pt->curve, base, area);
    }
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
        .nodes = {
            .limit = ui_node_nil,
            .start = { .mode = ui_node_nil, .len = ui_node_nil },
            .end   = { .mode = ui_node_nil, .len = ui_node_nil },
        },
        .ui = {
            .asset = chrome_asset_slot(.kind = asset_kind_path, .id = "asset", .tooltip = "Select or audition path texture"),
            .limit = ui_label(.str = ui_str_buf_new(48), .icon = icon_warn, .variant = ui_label_warn, .id = "limit"),
            .scale = ui_slider(.value = def.style.scale, .min = 0.1, .max = 8.0, .step = 0.05, .precision = 2, .log = true, .unit = "x", .id = "scale"),
            .join = ui_dropdown(.items = path_join_items, .len = array_len(path_join_items), .selected = def.style.join + 1U, .id = "join"),
            .tint = ui_color(.value = def.style.tint, .alpha = true, .show_hex = true, .palette = ui_color_palette_generic, .id = "tint"),
            .flip = ui_button(
                    .text = "Flip", .icon = icon_flip_h,
                    .toggle = true, .id = "flip",
                    .tooltip = "Flip path texture across centerline",
                    .cmd = chrome_cmd_path_flip),
            .closed = ui_checkbox(
                    .text = "Closed", .id = "closed",
                    .tooltip = "Connect last point back to start",
                    .cmd = chrome_cmd_path_closed),
            .catmull = ui_checkbox(
                    .text = "Auto-Smooth", .id = "auto_smooth",
                    .tooltip = "Automatically smooth curve through all points",
                    .cmd = chrome_cmd_path_auto_smooth),
            .start = {
                .style = ui_dropdown(.items = path_end_style_items, .len = array_len(path_end_style_items), .selected = 1, .id = "start_style"),
                .mode = ui_dropdown(.items = path_taper_mode_items, .len = array_len(path_taper_mode_items), .selected = 1, .id = "start_mode"),
                .len = ui_slider(
                        .value = 0.0, .min = 0.0, .max = 8.0, .step = 0.05,
                        .precision = 2, .unit = " g", .id = "start_len",
                        .tooltip = "0 = auto (half path width)"),
            },
            .end = {
                .style = ui_dropdown(.items = path_end_style_items, .len = array_len(path_end_style_items), .selected = 1, .id = "end_style"),
                .mode = ui_dropdown(.items = path_taper_mode_items, .len = array_len(path_taper_mode_items), .selected = 1, .id = "end_mode"),
                .len = ui_slider(
                        .value = 0.0, .min = 0.0, .max = 8.0, .step = 0.05,
                        .precision = 2, .unit = " g", .id = "end_len",
                        .tooltip = "0 = auto (half path width)"),
            },
        },
    };
    ui_layout_tree_init(&pt->layout, nullptr);
    ui_layout_build_tree(&pt->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_item(&pt->ui.asset, .w = ui_grow(1));
            ui_row(.w = ui_grow(1), .hidden = true, .handle = &pt->nodes.limit) {
                ui_item(&pt->ui.limit, .w = ui_grow(1));
            }
            ui_form(editor_st.panel.lbl_w.path, .gap_y = ui_gap_xs) {
                ui_field("Scale", &pt->ui.scale);
                ui_field("Join",  &pt->ui.join);
                ui_field("Tint",  &pt->ui.tint);
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&pt->ui.flip);
                ui_item(&pt->ui.closed);
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&pt->ui.catmull);
            }

            ui_rule();
            ui_header("Start");
            ui_form(editor_st.panel.lbl_w.path, .gap_y = ui_gap_xs) { ui_field("Style", &pt->ui.start.style); }
            ui_form(editor_st.panel.lbl_w.path, .gap_y = ui_gap_xs, .hidden = true, .handle = &pt->nodes.start.mode) { ui_field("Mode", &pt->ui.start.mode); }
            ui_form(editor_st.panel.lbl_w.path, .gap_y = ui_gap_xs, .hidden = true, .handle = &pt->nodes.start.len) { ui_field("Len", &pt->ui.start.len); }

            ui_rule();
            ui_header("End");
            ui_form(editor_st.panel.lbl_w.path, .gap_y = ui_gap_xs) { ui_field("Style", &pt->ui.end.style); }
            ui_form(editor_st.panel.lbl_w.path, .gap_y = ui_gap_xs, .hidden = true, .handle = &pt->nodes.end.mode) { ui_field("Mode", &pt->ui.end.mode); }
            ui_form(editor_st.panel.lbl_w.path, .gap_y = ui_gap_xs, .hidden = true, .handle = &pt->nodes.end.len) { ui_field("Len", &pt->ui.end.len); }
        }
    }
    return pt;
}

static void path_tool_free(void *ctx)
{
    struct path_tool *pt = ctx;
    if (!pt) return;
    editor_curve_edit_free(&pt->curve);
    map_path_free(&pt->defaults);
    arr_free(&pt->inspect.ids);
    ui_layout_free_widgets(&pt->layout);
    ui_layout_tree_free(&pt->layout);
    mem_free(pt);
}

static struct ui_layout_tree *path_tool_layout(void *ctx)
{
    return &((struct path_tool *) ctx)->layout;
}

static void path_tool_exit(void *ctx)
{
    struct path_tool *pt = ctx;
    editor_curve_clear(&pt->curve);
    path_tool_sync(pt, 0);
}
static void path_tool_cancel_drag(void *ctx) { editor_curve_cancel_drag(&((struct path_tool *) ctx)->curve); }

static bool path_tool_is_dragging(const void *ctx)
{
    const struct path_tool *pt = ctx;
    return pt->curve.drag.active || pt->curve.draw.pulling;
}

static void path_tool_set_cmds(struct path_tool *pt, bool enabled)
{
    ui_widget_set_cmd(&pt->ui.flip,    enabled ? chrome_cmd_path_flip        : chrome_cmd_select_flip_h);
    ui_widget_set_cmd(&pt->ui.closed,  enabled ? chrome_cmd_path_closed      : ui_cmd_nil);
    ui_widget_set_cmd(&pt->ui.catmull, enabled ? chrome_cmd_path_auto_smooth : ui_cmd_nil);
}

static void path_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct path_tool *pt = ctx;
    if (!ids || !len) {
        pt->inspect.active = false;
        path_tool_set_cmds(pt, true);
        arr_clear(&pt->inspect.ids);
        editor_curve_limit_sync(
                &pt->curve, pt->inspect.active, &pt->layout, pt->nodes.limit, &pt->ui.limit,
                &pt->limit);
        return;
    }
    pt->inspect.active = true;
    path_tool_set_cmds(pt, false);
    editor_curve_clear(&pt->curve);
    arr_clear(&pt->inspect.ids);
    arr_append(&pt->inspect.ids, ids, len);
    editor_curve_limit_sync(
            &pt->curve, pt->inspect.active, &pt->layout, pt->nodes.limit, &pt->ui.limit,
            &pt->limit);
}

static void path_tool_debug_dump(const void *raw, struct strbuf *out)
{
    static const char *mode_names[]  = { "idle", "draw", "edit" };
    static const char *join_names[]  = { "miter", "bevel", "round" };
    const struct path_tool *pt = raw;
    const struct map_path *d = &pt->defaults;

    strbuf_fmt(out,
            "draft_path: mode=%s entity=0x%llx inspecting=%d pts=%zu closed=%d auto_smooth=%d "
            "scale=%.3f flip=%d join=%s asset=\"%s\" (%ux%u)\n",
            mode_names[pt->curve.mode <= editor_curve_edit ? pt->curve.mode : 0],
            (unsigned long long) pt->curve.entity_id, (int) pt->inspect.active,
            pt->curve.draft.pts.len, (int) pt->curve.draft.closed,
            (int) pt->curve.draft.catmull_rom, d->style.scale, (int) d->style.flip,
            join_names[d->style.join <= path_join_round ? d->style.join : 0],
            strbuf_cstr(&d->style.asset.uri), d->style.asset.w, d->style.asset.h);
    for (size_t i = 0; i < pt->curve.draft.pts.len; ++i) {
        const struct map_curve_pt *p = &pt->curve.draft.pts.v[i];
        strbuf_fmt(out, "  draft_v[%zu]=(%.4f, %.4f) fillet=%.4f smooth=%d\n",
                i, p->pos.x, p->pos.y, p->fillet, (int) p->smooth);
    }
}

const struct editor_tool_ops editor_path_tool_ops = {
    .topics = session_topic_assets
        | session_topic_selection
        | session_topic_entities
        | session_topic_pick
        | session_topic_levels
        | session_topic_layers,
    .init          = path_tool_init,
    .free          = path_tool_free,
    .exit          = path_tool_exit,
    .layout        = path_tool_layout,
    .sync          = path_tool_sync,
    .panel  = { .event = path_tool_panel_event },
    .canvas = { .event = path_tool_canvas_event, .render = path_tool_canvas_render },
    .cancel_drag   = path_tool_cancel_drag,
    .is_dragging   = path_tool_is_dragging,
    .set_inspect   = path_tool_set_inspect,
    .debug_dump    = path_tool_debug_dump,
};
