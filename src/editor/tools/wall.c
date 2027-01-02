/* wall.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------


enum wall_ckey : uint64_t
{
    wall_ckey_scale = hist_ckey(session_ckey_ns_wall, 1),
    wall_ckey_tint,
    wall_ckey_ltint,
    wall_ckey_lopacity,
};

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
    wall_field_scale = 0,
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
    struct ui_layout_tree layout;
    struct map_wall defaults;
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
        ui_node light_trans;
    } nodes;

    struct editor_curve_limit limit;

    struct
    {
        struct chrome_asset_slot asset;
        struct ui_label limit;
        struct ui_slider scale;
        struct ui_dropdown join;
        struct ui_button flip;
        struct ui_checkbox end_caps, closed, catmull;
        struct ui_color tint;

        struct
        {
            struct ui_dropdown mode, height;
            struct ui_color tint;
            struct ui_slider opacity;
        } light;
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
    case wall_field_scale:         { dst->style.scale = ui_slider_value(&wt->ui.scale); break; }
    case wall_field_flip:          { dst->style.flip = ui_button_checked(&wt->ui.flip); break; }
    case wall_field_join: {
        dst->style.join = (enum path_join) (ui_dropdown_selected(&wt->ui.join) - 1U);
        break;
    }
    case wall_field_height: {
        dst->style.light.height = (enum map_wall_height) (ui_dropdown_selected(&wt->ui.light.height) - 1U);
        break;
    }
    case wall_field_light: {
        dst->style.light.mode = (enum map_wall_light) (ui_dropdown_selected(&wt->ui.light.mode) - 1U);
        break;
    }
    case wall_field_light_tint:    { dst->style.light.tint = ui_color_value(&wt->ui.light.tint); break; }
    case wall_field_light_opacity: { dst->style.light.opacity = ui_slider_value(&wt->ui.light.opacity); break; }
    case wall_field_end_caps:      { dst->style.end_cap.enabled = ui_checkbox_checked(&wt->ui.end_caps); break; }
    case wall_field_closed: {
        bool on = ui_checkbox_checked(&wt->ui.closed);
        if (dst->curve.pts.len >= 2) (void) map_curve_set_closed(&dst->curve, on);
        else dst->curve.closed = on;
        break;
    }
    case wall_field_catmull: {
        bool on = ui_checkbox_checked(&wt->ui.catmull);
        if (dst->curve.pts.len >= 2) (void) map_curve_set_catmull(&dst->curve, on);
        else dst->curve.catmull_rom = on;
        break;
    }
    case wall_field_tint:          { dst->style.tint = ui_color_value(&wt->ui.tint); break; }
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
    if (wt->inspect.active) {
        wall_tool_commit_ids(wt, wt->inspect.ids.v, wt->inspect.ids.len, field, label, ckey);
        return;
    }

    wall_tool_patch_struct(&wt->defaults, field, wt);
    if (wt->curve.mode == editor_curve_draw &&
        (field == wall_field_closed || field == wall_field_catmull))
    {
        editor_curve_set_draft_flags(
                &wt->curve, wt->defaults.curve.closed, wt->defaults.curve.catmull_rom);
    }
    if (wt->curve.mode == editor_curve_edit && wt->curve.entity_id != map_id_nil)
        wall_tool_commit_ids(wt, &wt->curve.entity_id, 1, field, label, ckey);
}


// -----------------------------------------------------------------------------
// sync
// -----------------------------------------------------------------------------

static void wall_tool_sync_widgets(struct wall_tool *wt, const struct map_wall *src)
{
    ui_slider_set(&wt->ui.scale, locus_bound(src->style.scale, 0.1, 8.0));
    ui_button_set_checked(&wt->ui.flip, src->style.flip);
    (void) ui_dropdown_select(&wt->ui.join, (uint64_t) src->style.join + 1U);
    (void) ui_dropdown_select(&wt->ui.light.height, (uint64_t) src->style.light.height + 1U);
    (void) ui_dropdown_select(&wt->ui.light.mode, (uint64_t) src->style.light.mode + 1U);

    if (!ui_color_is_open(&wt->ui.light.tint))
        ui_color_set(&wt->ui.light.tint, src->style.light.tint);
    ui_slider_set(&wt->ui.light.opacity, locus_bound(src->style.light.opacity, 0.0, 1.0));
    ui_checkbox_set_checked(&wt->ui.end_caps, src->style.end_cap.enabled);
    ui_checkbox_set_checked(&wt->ui.closed, src->curve.closed);
    ui_checkbox_set_checked(&wt->ui.catmull, src->curve.catmull_rom);
    if (!ui_color_is_open(&wt->ui.tint))
        ui_color_set(&wt->ui.tint, src->style.tint);

    ui_node_visible(
            &wt->layout, wt->nodes.light_trans,
            src->style.light.mode == map_wall_light_translucent);
    ui_layout_tree_dirty(&wt->layout);
}

static void wall_tool_sync(void *ctx, uint32_t dirty)
{
    struct wall_tool *wt = ctx;
    const struct map *m = session_map();

    if (wt->curve.mode == editor_curve_edit && !editor_curve_target_get(&wt->curve))
        editor_curve_clear(&wt->curve);

    if (!wt->inspect.active && (dirty & (session_topic_assets | session_topic_selection))) {
        if (editor_poll_tool_asset(
                session_tool_wall, asset_kind_wall,
                &wt->last_asset_sel, &wt->defaults.style.asset, &wt->defaults.style.end_cap.asset) &&
            wt->curve.mode == editor_curve_edit)
        {
            editor_curve_clear(&wt->curve);
        }
    }

    const struct map_wall *src = &wt->defaults;
    if (wt->inspect.active && m) {
        for (size_t i = 0; i < wt->inspect.ids.len; ++i) {
            const struct map_wall *w = map_wall_get_c(m, wt->inspect.ids.v[i]);
            if (w) { src = w; break; }
        }
    }
    else if (wt->curve.mode == editor_curve_edit && wt->curve.entity_id != map_id_nil && m) {
        const struct map_wall *w = map_wall_get_c(m, wt->curve.entity_id);
        if (w) src = w;
    }

    editor_asset_slot_sync(
            &wt->ui.asset, "Wall",
            wt->inspect.active, wt->inspect.ids.v, wt->inspect.ids.len,
            &wt->defaults.style.asset);
    bool locked = wt->inspect.active && !editor_any_unlocked(m, wt->inspect.ids.v, wt->inspect.ids.len);
    ui_widget_disabled(&wt->ui.scale, locked);
    ui_widget_disabled(&wt->ui.flip, locked);
    ui_widget_disabled(&wt->ui.join, locked);
    ui_widget_disabled(&wt->ui.light.height, locked);
    ui_widget_disabled(&wt->ui.light.mode, locked);
    ui_widget_disabled(&wt->ui.light.tint, locked);
    ui_widget_disabled(&wt->ui.light.opacity, locked);
    ui_widget_disabled(&wt->ui.end_caps, locked);
    ui_widget_disabled(&wt->ui.closed, locked);
    ui_widget_disabled(&wt->ui.catmull, locked);
    ui_widget_disabled(&wt->ui.tint, locked);
    wall_tool_sync_widgets(wt, src);
    editor_curve_limit_sync(
            &wt->curve, wt->inspect.active, &wt->layout, wt->nodes.limit, &wt->ui.limit,
            &wt->limit);
}


// -----------------------------------------------------------------------------
// panel & canvas events
// -----------------------------------------------------------------------------

static void wall_tool_panel_event(void *ctx)
{
    struct wall_tool *wt = ctx;

    editor_asset_slot_event(
            &wt->ui.asset, asset_kind_wall,
            wt->inspect.active, wt->inspect.ids.v, wt->inspect.ids.len);

    enum ui_slider_ev sev = ui_slider_poll(&wt->ui.scale);
    if (sev & ui_slider_ev_changed)
        wall_tool_apply_field(wt, wall_field_scale, str_lit("Edit Wall Scale"), wall_ckey_scale);
    if (sev & ui_slider_ev_done) session_coalesce_break();

    if (ui_button_event(&wt->ui.flip))
        wall_tool_apply_field(wt, wall_field_flip, str_lit("Flip Wall"), 0);
    if (ui_dropdown_event(&wt->ui.join))
        wall_tool_apply_field(wt, wall_field_join, str_lit("Edit Wall Join"), 0);
    if (ui_dropdown_event(&wt->ui.light.height))
        wall_tool_apply_field(wt, wall_field_height, str_lit("Edit Wall Height"), 0);

    if (ui_dropdown_event(&wt->ui.light.mode)) {
        wall_tool_apply_field(wt, wall_field_light, str_lit("Edit Wall Light"), 0);
        wall_tool_sync(wt, 0);
    }

    enum ui_color_ev lcev = ui_color_poll(&wt->ui.light.tint);
    if (lcev & ui_color_ev_changed)
        wall_tool_apply_field(wt, wall_field_light_tint, str_lit("Edit Wall Light Tint"), wall_ckey_ltint);
    if (lcev & ui_color_ev_done) session_coalesce_break();

    enum ui_slider_ev loev = ui_slider_poll(&wt->ui.light.opacity);
    if (loev & ui_slider_ev_changed)
        wall_tool_apply_field(wt, wall_field_light_opacity, str_lit("Edit Wall Opacity"), wall_ckey_lopacity);
    if (loev & ui_slider_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&wt->ui.end_caps))
        wall_tool_apply_field(wt, wall_field_end_caps, str_lit("Toggle End Caps"), 0);
    if (ui_checkbox_event(&wt->ui.closed))
        wall_tool_apply_field(wt, wall_field_closed, str_lit("Toggle Wall Closed"), 0);
    if (ui_checkbox_event(&wt->ui.catmull))
        wall_tool_apply_field(wt, wall_field_catmull, str_lit("Toggle Wall Auto-Smooth"), 0);

    enum ui_color_ev cev = ui_color_poll(&wt->ui.tint);
    if (cev & ui_color_ev_changed)
        wall_tool_apply_field(wt, wall_field_tint, str_lit("Edit Wall Tint"), wall_ckey_tint);
    if (cev & ui_color_ev_done) session_coalesce_break();
}

static void wall_tool_toggle_cb(
        struct wall_tool *wt,
        struct ui_checkbox *cb,
        enum wall_patch_field field,
        struct str label)
{
    ui_checkbox_set_checked(cb, !ui_checkbox_checked(cb));
    wall_tool_apply_field(wt, field, label, 0);
}

static void wall_tool_poll_cmds(struct wall_tool *wt)
{
    ui_cmd_t cmd = ui_cmd_poll_scope(chrome_scope_editor_wall);
    if (!cmd) return;
    wall_tool_sync(wt, 0);

    switch (cmd)
    {
    case chrome_cmd_wall_flip: {
        ui_button_set_checked(&wt->ui.flip, !ui_button_checked(&wt->ui.flip));
        wall_tool_apply_field(wt, wall_field_flip, str_lit("Flip Wall"), 0);
        break;
    }
    case chrome_cmd_wall_end_caps: {
        wall_tool_toggle_cb(wt, &wt->ui.end_caps, wall_field_end_caps, str_lit("Toggle End Caps"));
        break;
    }
    case chrome_cmd_wall_closed: {
        wall_tool_toggle_cb(wt, &wt->ui.closed, wall_field_closed, str_lit("Toggle Wall Closed"));
        break;
    }
    case chrome_cmd_wall_auto_smooth: {
        wall_tool_toggle_cb(
                wt, &wt->ui.catmull, wall_field_catmull, str_lit("Toggle Wall Auto-Smooth"));
        break;
    }
    default: { break; }
    }
}

static void wall_tool_canvas_event(void *ctx, struct rect area)
{
    struct wall_tool *wt = ctx;
    if (wt->inspect.active) return;

    wall_tool_poll_cmds(wt);

    enum editor_curve_mode prev_mode = wt->curve.mode;
    struct map_curve finished = {0};
    if (!editor_curve_tool_canvas_event(
                &wt->curve, area,
                wt->defaults.curve.closed, wt->defaults.curve.catmull_rom,
                &finished))
    {
        if (prev_mode == editor_curve_edit && wt->curve.mode != editor_curve_edit)
            wall_tool_sync(wt, 0);
        else
            editor_curve_limit_sync(
                    &wt->curve, wt->inspect.active, &wt->layout, wt->nodes.limit, &wt->ui.limit,
                    &wt->limit);
        return;
    }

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
        editor_curve_limit_sync(
                &wt->curve, wt->inspect.active, &wt->layout, wt->nodes.limit, &wt->ui.limit,
                &wt->limit);
    }
}

static void wall_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct wall_tool *wt = ctx;
    if (wt->inspect.active) return;

    if (wt->curve.mode == editor_curve_draw && wt->curve.draft.pts.len >= 2) {
        struct map_wall pv = wt->defaults;
        pv.curve = wt->curve.draft;
        editor_draw_wall_preview(base, &pv, nullptr, 0, &wt->curve.flat);
    }
    editor_curve_limit_sync(
            &wt->curve, wt->inspect.active, &wt->layout, wt->nodes.limit, &wt->ui.limit,
            &wt->limit);

    if (wt->curve.mode == editor_curve_draw) {
        editor_curve_render(&wt->curve, base + 1, area);
    }
    else if (wt->curve.mode == editor_curve_edit) {
        editor_curve_render(&wt->curve, base, area);
        editor_curve_tool_render_snap(&wt->curve, base + 2, area);
    }
    else {
        editor_curve_tool_render_snap(&wt->curve, base, area);
    }
}


// -----------------------------------------------------------------------------
// lifecycle, build & vtable
// -----------------------------------------------------------------------------

static void *wall_tool_init(enum session_tool)
{
    struct wall_tool *wt = mem_alloc_t(wt);
    wt->defaults = map_wall_default();
    wt->nodes.limit = ui_node_nil;
    wt->nodes.light_trans = ui_node_nil;

    wt->ui.asset = chrome_asset_slot(
            .kind = asset_kind_wall, .id = "asset",
            .tooltip = "Select or audition wall texture");
    wt->ui.limit = ui_label(
            .str = ui_str_buf_new(48), .icon = icon_warn,
            .variant = ui_label_warn, .id = "limit");
    wt->ui.scale = ui_slider(
            .value = wt->defaults.style.scale, .min = 0.1, .max = 8.0,
            .step = 0.05, .precision = 2, .log = true, .unit = "x", .id = "scale");
    wt->ui.flip = ui_button(
            .text = "Flip", .icon = icon_flip_h,
            .toggle = true, .id = "flip",
            .tooltip = "Flip wall texture across centerline",
            .cmd = chrome_cmd_wall_flip);
    wt->ui.join = ui_dropdown(
            .items = path_join_items, .len = array_len(path_join_items),
            .selected = wt->defaults.style.join + 1U, .id = "join");
    wt->ui.light.height = ui_dropdown(
            .items = wall_height_items, .len = array_len(wall_height_items),
            .selected = wt->defaults.style.light.height + 1U, .id = "height");
    wt->ui.light.mode = ui_dropdown(
            .items = wall_light_items, .len = array_len(wall_light_items),
            .selected = wt->defaults.style.light.mode + 1U, .id = "light");
    wt->ui.light.tint = ui_color(
            .value = wt->defaults.style.light.tint, .alpha = false, .show_hex = true,
            .palette = ui_color_palette_light, .id = "light_tint");
    wt->ui.light.opacity = ui_slider(
            .value = wt->defaults.style.light.opacity, .min = 0.0, .max = 1.0,
            .step = 0.05, .precision = 2, .id = "light_opacity");
    wt->ui.end_caps = ui_checkbox(
            .text = "End Caps", .checked = wt->defaults.style.end_cap.enabled, .id = "end_caps",
            .tooltip = "Draw end caps on open wall ends",
            .cmd = chrome_cmd_wall_end_caps);
    wt->ui.closed = ui_checkbox(
            .text = "Closed", .id = "closed",
            .tooltip = "Connect last point back to start",
            .cmd = chrome_cmd_wall_closed);
    wt->ui.catmull = ui_checkbox(
            .text = "Auto-Smooth", .id = "auto_smooth",
            .tooltip = "Automatically smooth curve through all points",
            .cmd = chrome_cmd_wall_auto_smooth);
    wt->ui.tint = ui_color(
            .value = wt->defaults.style.tint, .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = "tint");

    ui_layout_tree_init(&wt->layout, nullptr);
    ui_layout_build_tree(&wt->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_item(&wt->ui.asset, .w = ui_grow(1));
            ui_row(.w = ui_grow(1), .hidden = true, .handle = &wt->nodes.limit) {
                ui_item(&wt->ui.limit, .w = ui_grow(1));
            }
            ui_form(editor_st.panel.lbl_w.wall, .gap_y = ui_gap_xs) {
                ui_field("Scale", &wt->ui.scale);
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&wt->ui.flip);
                ui_item(&wt->ui.end_caps);
            }
            ui_form(editor_st.panel.lbl_w.wall, .gap_y = ui_gap_xs) {
                ui_field("Join",   &wt->ui.join);
                ui_field("Height", &wt->ui.light.height);
                ui_field("Light",  &wt->ui.light.mode);
            }
            ui_form(editor_st.panel.lbl_w.wall, .gap_y = ui_gap_xs, .hidden = true, .handle = &wt->nodes.light_trans) {
                ui_field("L.Tint",  &wt->ui.light.tint);
                ui_field("Opacity", &wt->ui.light.opacity);
            }
            ui_form(editor_st.panel.lbl_w.wall, .gap_y = ui_gap_xs) {
                ui_field("Tint", &wt->ui.tint);
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&wt->ui.closed);
                ui_item(&wt->ui.catmull);
            }
        }
    }
    return wt;
}

static void wall_tool_free(void *ctx)
{
    struct wall_tool *wt = ctx;
    if (!wt) return;
    editor_curve_edit_free(&wt->curve);
    map_wall_free(&wt->defaults);
    arr_free(&wt->inspect.ids);
    ui_layout_free_widgets(&wt->layout);
    ui_layout_tree_free(&wt->layout);
    mem_free(wt);
}

static struct ui_layout_tree *wall_tool_layout(void *ctx)
{
    return &((struct wall_tool *) ctx)->layout;
}

static void wall_tool_exit(void *ctx)
{
    struct wall_tool *wt = ctx;
    editor_curve_clear(&wt->curve);
    wall_tool_sync(wt, 0);
}

static void wall_tool_cancel_drag(void *ctx)
{
    editor_curve_cancel_drag(&((struct wall_tool *) ctx)->curve);
}

static bool wall_tool_is_dragging(const void *ctx)
{
    const struct wall_tool *wt = ctx;
    return wt->curve.drag.active || wt->curve.draw.pulling;
}

static void wall_tool_set_cmds(struct wall_tool *wt, bool enabled)
{
    ui_widget_set_cmd(&wt->ui.flip,     enabled ? chrome_cmd_wall_flip        : chrome_cmd_select_flip_h);
    ui_widget_set_cmd(&wt->ui.end_caps, enabled ? chrome_cmd_wall_end_caps    : ui_cmd_nil);
    ui_widget_set_cmd(&wt->ui.closed,   enabled ? chrome_cmd_wall_closed      : ui_cmd_nil);
    ui_widget_set_cmd(&wt->ui.catmull,  enabled ? chrome_cmd_wall_auto_smooth : ui_cmd_nil);
}

static void wall_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct wall_tool *wt = ctx;
    if (!ids || !len) {
        wt->inspect.active = false;
        wall_tool_set_cmds(wt, true);
        arr_clear(&wt->inspect.ids);
        editor_curve_limit_sync(
                &wt->curve, wt->inspect.active, &wt->layout, wt->nodes.limit, &wt->ui.limit,
                &wt->limit);
        return;
    }

    wt->inspect.active = true;
    wall_tool_set_cmds(wt, false);
    editor_curve_clear(&wt->curve);
    arr_clear(&wt->inspect.ids);
    arr_append(&wt->inspect.ids, ids, len);
    editor_curve_limit_sync(
            &wt->curve, wt->inspect.active, &wt->layout, wt->nodes.limit, &wt->ui.limit,
            &wt->limit);
}

static void wall_tool_debug_dump(const void *raw, struct strbuf *out)
{
    static const char *mode_names[]  = { "idle", "draw", "edit" };
    static const char *join_names[]  = { "miter", "bevel", "round" };
    const struct wall_tool *wt = raw;
    const struct map_wall *d = &wt->defaults;

    strbuf_fmt(out,
            "draft_wall: mode=%s entity=0x%llx inspecting=%d pts=%zu closed=%d auto_smooth=%d "
            "scale=%.3f flip=%d caps=%d join=%s asset=\"%s\" (%ux%u)\n",
            mode_names[wt->curve.mode <= editor_curve_edit ? wt->curve.mode : 0],
            (unsigned long long) wt->curve.entity_id, (int) wt->inspect.active,
            wt->curve.draft.pts.len, (int) wt->curve.draft.closed,
            (int) wt->curve.draft.catmull_rom, d->style.scale,
            (int) d->style.flip, (int) d->style.end_cap.enabled,
            join_names[d->style.join <= path_join_round ? d->style.join : 0],
            strbuf_cstr(&d->style.asset.uri), d->style.asset.w, d->style.asset.h);
    for (size_t i = 0; i < wt->curve.draft.pts.len; ++i) {
        const struct map_curve_pt *p = &wt->curve.draft.pts.v[i];
        strbuf_fmt(out, "  draft_v[%zu]=(%.4f, %.4f) fillet=%.4f smooth=%d\n",
                i, p->pos.x, p->pos.y, p->fillet, (int) p->smooth);
    }
}

const struct editor_tool_ops editor_wall_tool_ops = {
    .topics = session_topic_assets
        | session_topic_selection
        | session_topic_entities
        | session_topic_pick
        | session_topic_levels
        | session_topic_layers,
    .init          = wall_tool_init,
    .free          = wall_tool_free,
    .exit          = wall_tool_exit,
    .layout        = wall_tool_layout,
    .sync          = wall_tool_sync,
    .panel  = { .event = wall_tool_panel_event },
    .canvas = { .event = wall_tool_canvas_event, .render = wall_tool_canvas_render },
    .cancel_drag   = wall_tool_cancel_drag,
    .is_dragging   = wall_tool_is_dragging,
    .set_inspect   = wall_tool_set_inspect,
    .debug_dump    = wall_tool_debug_dump,
};
