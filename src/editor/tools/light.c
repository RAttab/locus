/* light.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// sources target & patch helpers
// -----------------------------------------------------------------------------

enum light_src_field : uint8_t
{
    light_field_kind_point = 0,
    light_field_kind_cone,
    light_field_enabled,
    light_field_z,
    light_field_radius,
    light_field_core,
    light_field_falloff,
    light_field_bands,
    light_field_intensity,
    light_field_softness,
    light_field_color,
    light_field_edge_on,
    light_field_edge,
    light_field_angle,
    light_field_spread,
    light_field_cone_soft,
};

static uint64_t light_tool_next_ckey(struct light_tool *lt)
{
    return light_ckey_create_base + (uint64_t) lt->coal_seq++;
}

static void light_tool_collect_targets(
        const struct light_tool *lt, const struct map *m, map_id_arr *out)
{
    arr_clear(out);
    if (!m) return;

    const map_id *src = lt->inspect.active ? lt->inspect.ids.v : session_select_ids();
    size_t len = lt->inspect.active ? lt->inspect.ids.len : session_select_count();
    for (size_t i = 0; i < len; ++i) {
        if (map_id_kind(src[i]) != map_kind_light) continue;
        const struct map_light *l = map_light_get_c(m, src[i]);
        if (l && map_entity_level_id(m, src[i]) == m->active_level)
            arr_push(out, src[i]);
    }
}

static void light_src_patch(
        struct map_light *dst, enum light_src_field field, const struct light_tool *lt)
{
    const typeof(lt->ui.src) *s = &lt->ui.src;
    switch (field)
    {
    case light_field_kind_point: { dst->kind = map_light_point; break; }
    case light_field_kind_cone:  { dst->kind = map_light_cone; break; }
    case light_field_enabled:    { dst->enabled = ui_checkbox_checked(&s->enabled); break; }
    case light_field_z:          { dst->z = ui_slider_f32(&s->z); break; }
    case light_field_radius: {
        dst->radius.outer = (float) locus_bound(
                ui_slider_value(&s->radius),
                (double) map_light_min_radius, (double) map_light_max_radius);
        light_clamp_core(dst);
        break;
    }
    case light_field_core: {
        float max_c = light_max_core(dst->radius.outer);
        dst->radius.core = (float) locus_bound(ui_slider_value(&s->core), 0.0, (double) max_c);
        break;
    }
    case light_field_falloff: {
        uint64_t sel = ui_dropdown_selected(&s->falloff);
        if (sel >= 1U && sel <= (uint64_t) map_light_falloff_len)
            dst->falloff = (enum map_light_falloff) (sel - 1U);
        break;
    }
    case light_field_bands: {
        uint64_t sel = ui_dropdown_selected(&s->bands);
        if (sel >= 1U && sel <= (uint64_t) map_light_max_bands + 1U)
            dst->style_bands = (uint8_t) (sel - 1U);
        break;
    }
    case light_field_intensity:  { dst->intensity = ui_slider_f32(&s->intensity); break; }
    case light_field_softness:   { dst->radius.source = ui_slider_f32(&s->softness); break; }
    case light_field_color:      { dst->color.center = ui_color_value(&s->color); break; }
    case light_field_edge_on: {
        bool on = ui_checkbox_checked(&s->edge.on);
        if (on && dst->color.edge.a == 0) {
            dst->color.edge = dst->color.center;
            dst->color.edge.a = 255;
        }
        else if (!on) {
            dst->color.edge = rgba_nil();
        }
        break;
    }
    case light_field_edge: {
        dst->color.edge = ui_color_value(&s->edge.col);
        dst->color.edge.a = 255;
        break;
    }
    case light_field_angle: {
        double deg = ui_slider_value(&s->angle);
        dst->angle = (float) editor_deg_to_rad(deg >= 360.0 ? 0.0 : deg);
        break;
    }
    case light_field_spread: {
        dst->cone.spread = (float) locus_bound(
                editor_deg_to_rad(ui_slider_value(&s->spread)),
                light_gizmo_min_cone, light_gizmo_max_cone);
        if (dst->cone.soft > dst->cone.spread)
            dst->cone.soft = dst->cone.spread;
        break;
    }
    case light_field_cone_soft: {
        dst->cone.soft = (float) locus_bound(
                editor_deg_to_rad(ui_slider_value(&s->cone_soft)),
                0.0, (double) dst->cone.spread);
        break;
    }
    }
}

static void light_src_apply(
        struct light_tool *lt, enum light_src_field field, struct str label, uint64_t ckey)
{
    const struct map *m = session_map();
    locus_cleanup(arr_cleanup) map_id_arr targets = {0};
    light_tool_collect_targets(lt, m, &targets);

    if (!targets.len) {
        light_src_patch(&lt->defaults, field, lt);
        light_tool_sync(lt, 0);
        return;
    }

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_light_arr vals = {0};
    for (size_t i = 0; i < targets.len; ++i) {
        const struct map_light *cur = map_light_get_c(m, targets.v[i]);
        if (!cur) continue;
        struct map_light next = map_light_clone(cur);
        light_src_patch(&next, field, lt);
        arr_push(&valid, targets.v[i]);
        arr_push(&vals, next);
    }
    if (valid.len)
        (void) session_set_lights_props(valid.v, valid.len, vals.v, label, ckey);
    for (size_t i = 0; i < vals.len; ++i) map_light_free(&vals.v[i]);
}

static void light_src_clear_cookie(struct light_tool *lt)
{
    const struct map *m = session_map();
    locus_cleanup(arr_cleanup) map_id_arr targets = {0};
    light_tool_collect_targets(lt, m, &targets);

    if (session_pick_active() && session_pick_kind() == session_pick_entity)
        session_pick_cancel();

    if (!targets.len) {
        map_asset_ref_clear(&lt->defaults.cookie);
        lt->last_asset_sel = session_selected_asset();
        light_tool_sync(lt, 0);
        return;
    }

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_light_arr vals = {0};
    for (size_t i = 0; i < targets.len; ++i) {
        const struct map_light *cur = map_light_get_c(m, targets.v[i]);
        if (!cur || strbuf_empty(&cur->cookie.uri)) continue;
        struct map_light next = map_light_clone(cur);
        map_asset_ref_clear(&next.cookie);
        arr_push(&valid, targets.v[i]);
        arr_push(&vals, next);
    }
    if (valid.len)
        (void) session_set_lights_props(valid.v, valid.len, vals.v, str_lit("Clear Light Cookie"), 0);
    for (size_t i = 0; i < vals.len; ++i) map_light_free(&vals.v[i]);
}


// -----------------------------------------------------------------------------
// sync & tabs
// -----------------------------------------------------------------------------

static void light_sync_active_tab(struct light_tool *lt)
{
    bool show_tabs = !lt->inspect.active;
    uint64_t tab = show_tabs ? ui_tabs_selected(&lt->ui.tabs) : light_tab_sources;

    ui_node_visible(&lt->layout, lt->nodes.tabs_bar, show_tabs);
    ui_node_visible(&lt->layout, lt->nodes.sources,  tab == light_tab_sources);
    ui_node_visible(&lt->layout, lt->nodes.ambiance, show_tabs && tab == light_tab_ambiance);
    ui_node_visible(&lt->layout, lt->nodes.heights.tab, show_tabs && tab == light_tab_heights);
    ui_layout_tree_dirty(&lt->layout);
}

static void light_tool_sync(void *ctx, uint32_t dirty)
{
    struct light_tool *lt = ctx;
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;

    locus_cleanup(arr_cleanup) map_id_arr targets = {0};
    light_tool_collect_targets(lt, m, &targets);

    map_id dyn = editor_dyn_light();
    if (dyn != map_id_nil && (targets.len != 1 || targets.v[0] != dyn))
        editor_set_dyn_light(map_id_nil);

    if (!targets.len && (dirty & (session_topic_assets | session_topic_selection))) {
        (void) editor_poll_tool_asset(
                session_tool_light, asset_kind_light,
                &lt->last_asset_sel, &lt->defaults.cookie, nullptr);
    }

    light_sync_active_tab(lt);
    light_src_sync(lt, m, &targets);
    if (!lt->inspect.active) {
        light_amb_sync(lt, lvl);
        light_heights_sync(lt, lvl);
    }
    ui_layout_tree_dirty(&lt->layout);
}


// -----------------------------------------------------------------------------
// panel events
// -----------------------------------------------------------------------------

static void light_src_poll_slider(
        struct light_tool *lt, struct ui_slider *sl,
        enum light_src_field field, struct str label, uint64_t ckey,
        const map_id_arr *targets)
{
    enum ui_slider_ev ev = ui_slider_poll(sl);
    if (ev & ui_slider_ev_changed) {
        if (targets->len == 1) editor_set_dyn_light(targets->v[0]);
        light_src_apply(lt, field, label, ckey);
    }
    if (ev & ui_slider_ev_done) {
        session_coalesce_break();
        editor_set_dyn_light(map_id_nil);
    }
}

static void light_src_poll_color(
        struct light_tool *lt, struct ui_color *col,
        enum light_src_field field, struct str label, uint64_t ckey,
        const map_id_arr *targets)
{
    enum ui_color_ev ev = ui_color_poll(col);
    if (ev & ui_color_ev_changed) {
        if (targets->len == 1) editor_set_dyn_light(targets->v[0]);
        light_src_apply(lt, field, label, ckey);
    }
    if (ev & ui_color_ev_done) {
        session_coalesce_break();
        editor_set_dyn_light(map_id_nil);
    }
}

static void light_src_event(struct light_tool *lt)
{
    const struct map *m = session_map();
    locus_cleanup(arr_cleanup) map_id_arr targets = {0};
    light_tool_collect_targets(lt, m, &targets);

    auto s = &lt->ui.src;
    if (ui_button_event(&s->kind.point))
        light_src_apply(lt, light_field_kind_point, str_lit("Set Point Light"), 0);
    if (ui_button_event(&s->kind.cone))
        light_src_apply(lt, light_field_kind_cone, str_lit("Set Cone Light"), 0);
    if (ui_checkbox_event(&s->enabled))
        light_src_apply(lt, light_field_enabled, str_lit("Toggle Light"), 0);

    light_src_poll_slider(lt, &s->z, light_field_z, str_lit("Light Height"), light_ckey_z, &targets);
    light_src_poll_slider(lt, &s->radius, light_field_radius, str_lit("Light Radius"), light_ckey_radius, &targets);
    light_src_poll_slider(lt, &s->core, light_field_core, str_lit("Light Core"), light_ckey_core, &targets);
    if (ui_dropdown_event(&s->falloff))
        light_src_apply(lt, light_field_falloff, str_lit("Light Falloff"), 0);
    if (ui_dropdown_event(&s->bands))
        light_src_apply(lt, light_field_bands, str_lit("Light Style Bands"), 0);
    light_src_poll_slider(lt, &s->intensity, light_field_intensity, str_lit("Light Intensity"), light_ckey_intensity, &targets);
    light_src_poll_slider(lt, &s->softness, light_field_softness, str_lit("Emitter Softness"), light_ckey_softness, &targets);

    light_src_poll_color(lt, &s->color, light_field_color, str_lit("Light Color"), light_ckey_color, &targets);
    if (ui_checkbox_event(&s->edge.on))
        light_src_apply(lt, light_field_edge_on, str_lit("Toggle Rim Color"), 0);
    light_src_poll_color(lt, &s->edge.col, light_field_edge, str_lit("Light Rim Color"), light_ckey_edge, &targets);

    light_src_poll_slider(lt, &s->angle, light_field_angle, str_lit("Light Angle"), light_ckey_angle, &targets);
    light_src_poll_slider(lt, &s->spread, light_field_spread, str_lit("Cone Spread"), light_ckey_spread, &targets);
    light_src_poll_slider(lt, &s->cone_soft, light_field_cone_soft, str_lit("Cone Edge Soft"), light_ckey_cone_soft, &targets);

    editor_asset_slot_event(
            &s->cookie.slot, asset_kind_light,
            targets.len > 0, targets.v, targets.len);
    if (ui_button_event(&s->cookie.clear))
        light_src_clear_cookie(lt);
}

static void light_tool_panel_event(void *ctx)
{
    struct light_tool *lt = ctx;
    if (!lt->inspect.active && ui_tabs_event(&lt->ui.tabs) == ui_tabs_ev_select) {
        editor_set_dyn_light(map_id_nil);
        if (chrome_view_exists(chrome_view_tool)) {
            struct ui_panel *p = ((struct editor_tool_panel *) chrome_state(chrome_view_tool))->panel;
            ui_color_close_for_panel(p);
        }
        light_tool_sync(lt, 0);
    }

    uint64_t tab = lt->inspect.active ? light_tab_sources : ui_tabs_selected(&lt->ui.tabs);
    if (tab == light_tab_sources)       light_src_event(lt);
    else if (tab == light_tab_ambiance) light_amb_event(lt);
    else if (tab == light_tab_heights)  light_heights_event(lt);
}

static struct rect light_tool_panel_elem(void *ctx, struct str elem)
{
    struct light_tool *lt = ctx;
    if (str_eq(elem, str_lit("tab_sources")) || str_eq(elem, str_lit("light.tab_sources")))
        return ui_tabs_tab_rect(&lt->ui.tabs, light_tab_sources);
    if (str_eq(elem, str_lit("tab_ambiance")) || str_eq(elem, str_lit("light.tab_ambiance")))
        return ui_tabs_tab_rect(&lt->ui.tabs, light_tab_ambiance);
    if (str_eq(elem, str_lit("tab_heights")) || str_eq(elem, str_lit("light.tab_heights")))
        return ui_tabs_tab_rect(&lt->ui.tabs, light_tab_heights);
    return rect_nil();
}

static void light_tool_panel_elem_list(void *ctx, ui_id_arr *out)
{
    struct light_tool *lt = ctx;
    if (lt->inspect.active) return;
    if (!rect_is_nil(ui_tabs_tab_rect(&lt->ui.tabs, light_tab_sources)))
        arr_push(out, "light.tab_sources");
    if (!rect_is_nil(ui_tabs_tab_rect(&lt->ui.tabs, light_tab_ambiance)))
        arr_push(out, "light.tab_ambiance");
    if (!rect_is_nil(ui_tabs_tab_rect(&lt->ui.tabs, light_tab_heights)))
        arr_push(out, "light.tab_heights");
}


// -----------------------------------------------------------------------------
// canvas events & render
// -----------------------------------------------------------------------------

static void light_tool_handle_keys(struct light_tool *lt)
{
    if (ui_focus_is_text_input() || ui_overlay_active()) return;
    const struct map *m = session_map();

    ev_foreach_key(ev) {
        if (ev->state != ev_state_down || (ev->mods & ui_shortcut_mod_mask)) continue;
        if (ev->c == ev_key_escape) {
            ev_consume_key(ev);
            if (lt->create_drag.active) {
                session_coalesce_break();
                editor_set_dyn_light(map_id_nil);
                lt->create_drag.active = false;
            }
            else if (light_gizmo.drag_part != light_gizmo_none) {
                editor_light_gizmo_cancel();
            }
            else if (session_select_count() > 0) {
                session_select_clear();
            }
            else {
                chrome_workspace_set_tool(session_tool_select, false);
            }
            return;
        }
        if ((ev->c == ev_key_delete || ev->c == ev_key_backspace) && m && session_select_count() > 0) {
            ev_consume_key(ev);
            locus_cleanup(arr_cleanup) map_id_arr del = {0};
            const map_id *ids = session_select_ids();
            for (size_t i = 0; i < session_select_count(); ++i) {
                if (map_id_kind(ids[i]) == map_kind_light && editor_entity_unlocked(m, ids[i]))
                    arr_push(&del, ids[i]);
            }
            if (del.len) (void) session_del_entities(del.v, del.len);
            return;
        }
    }
}

static void light_tool_update_create_drag(
        struct light_tool *lt, const struct map *m, struct pos mp)
{
    hist_id cur_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    const struct map_light *cur = map_light_get_c(m, lt->create_drag.id);
    if (cur_hist != lt->create_drag.hist || !cur) {
        session_coalesce_break();
        editor_set_dyn_light(map_id_nil);
        lt->create_drag.active = false;
        return;
    }

    double dx = (double) mp.x - (double) lt->create_drag.start.px.x;
    double dy = (double) mp.y - (double) lt->create_drag.start.px.y;
    if ((dx * dx + dy * dy) > 16.0) {
        if (!lt->create_drag.moved) {
            lt->create_drag.moved = true;
            editor_set_dyn_light(lt->create_drag.id);
        }
        struct pt d = pt_sub(editor_screen_to_world(mp), lt->create_drag.start.w);
        struct map_light next = map_light_clone(cur);
        light_apply_outer_and_aim(&next, d, next.kind == map_light_cone);
        if (session_set_lights_props(
                &lt->create_drag.id, 1, &next, str_lit("Size New Light"), lt->create_drag.ckey))
        {
            lt->create_drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
        }
        map_light_free(&next);
    }

    if (editor_left_released()) {
        session_coalesce_break();
        editor_set_dyn_light(map_id_nil);
        lt->create_drag.active = false;
    }
}

static void light_tool_canvas_event(void *ctx, struct rect area)
{
    struct light_tool *lt = ctx;
    const struct map *m = session_map();
    if (lt->inspect.active || !m) return;

    light_tool_handle_keys(lt);

    struct pos mp = ev_mouse_pos();
    if (lt->create_drag.active) {
        light_tool_update_create_drag(lt, m, mp);
        return;
    }

    if (light_gizmo_event_ex(area, false)) {
        editor_light_handle_wheel(area);
        return;
    }

    editor_light_handle_wheel(area);

    if (ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area, mp))
        return;

    double ppc = editor_px_per_cell();
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        struct pt wp = editor_screen_to_world(mp);
        map_id hit = light_pick_marker_at(m, wp, ppc);
        if (hit != map_id_nil) {
            if (!session_is_selected(hit) || session_select_count() != 1)
                session_select_set(&hit, 1);
            light_gizmo_start_xy(hit, mp);
            return;
        }

        if (ev->clicks != 2) {
            if (session_select_count() > 0) session_select_clear();
            return;
        }

        const struct map_level *lvl = map_active_level_c(m);
        if (!lvl) return;

        struct map_light src = map_light_clone(&lt->defaults);
        struct pt start_w = editor_effective_snap() ? map_grid_snap(&m->grid, wp) : wp;
        src.pos = start_w;
        map_id id = session_add_light(lvl->id, &src);
        map_light_free(&src);
        if (id == map_id_nil) return;

        session_select_set(&id, 1);
        lt->create_drag = (typeof(lt->create_drag)) {
            .active = true,
            .id = id,
            .start = { .px = mp, .w = start_w },
            .ckey = light_tool_next_ckey(lt),
            .hist = session_hist() ? hist_current(session_hist()) : hist_id_nil,
        };
        return;
    }
}

static void light_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct light_tool *lt = ctx;
    if (lt->inspect.active) return;
    editor_light_render_markers(base, area);
    editor_light_gizmo_render(base, area);
}


// -----------------------------------------------------------------------------
// lifecycle & vtable
// -----------------------------------------------------------------------------

static void *light_tool_init(enum session_tool)
{
    struct light_tool *lt = mem_alloc_t(lt);
    *lt = (struct light_tool) {
        .defaults = map_light_default(map_light_point),
        .nodes = {
            .tabs_bar = ui_node_nil,
            .sources = ui_node_nil,
            .ambiance = ui_node_nil,
            .heights = { .tab = ui_node_nil, .list = ui_node_nil },
            .edge_row = ui_node_nil,
            .angle_row = ui_node_nil,
            .cone_rows = ui_node_nil,
        },
        .ui = {
            .tabs = ui_tabs(.style = &editor_st.light.tabs, .id = "tabs"),
            .heights = { .scroll = ui_scroll_new(ui_scroll_vert) },
        },
    };
    strbuf_set_cstr(ui_tabs_add(&lt->ui.tabs, light_tab_sources), "Sources");
    strbuf_set_cstr(ui_tabs_add(&lt->ui.tabs, light_tab_ambiance), "Ambiance");
    strbuf_set_cstr(ui_tabs_add(&lt->ui.tabs, light_tab_heights), "Layer Heights");
    ui_tabs_select(&lt->ui.tabs, light_tab_sources);

    light_src_init_widgets(lt, &lt->defaults);
    light_amb_init_widgets(lt);
    light_tool_build_layout(lt);
    return lt;
}

static void light_tool_free(void *ctx)
{
    struct light_tool *lt = ctx;
    if (!lt) return;
    light_heights_clear(lt);
    strbuf_free(&lt->ui.heights.sig);
    map_light_free(&lt->defaults);
    arr_free(&lt->inspect.ids);
    ui_layout_free_widgets(&lt->layout);
    ui_layout_tree_free(&lt->layout);
    mem_free(lt);
}

static struct ui_layout_tree *light_tool_layout(void *ctx)
{
    return &((struct light_tool *) ctx)->layout;
}

static void light_tool_enter(void *)
{
    if (!session_lighting()) session_set_lighting(true);
}

static void light_tool_cancel_drag(void *ctx)
{
    struct light_tool *lt = ctx;
    if (lt->create_drag.active) {
        session_coalesce_break();
        lt->create_drag.active = false;
    }
    editor_set_dyn_light(map_id_nil);
    editor_light_gizmo_cancel();
}

static bool light_tool_is_dragging(const void *ctx)
{
    return ((const struct light_tool *) ctx)->create_drag.active;
}

static void light_tool_exit(void *ctx)
{
    light_tool_cancel_drag(ctx);
}

static void light_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct light_tool *lt = ctx;
    if (!ids || !len) {
        if (lt->inspect.active)
            editor_set_dyn_light(map_id_nil);
        lt->inspect.active = false;
        arr_clear(&lt->inspect.ids);
        return;
    }
    map_id dyn = editor_dyn_light();
    if (dyn != map_id_nil && (len != 1 || ids[0] != dyn))
        editor_set_dyn_light(map_id_nil);
    lt->inspect.active = true;
    lt->create_drag.active = false;
    arr_clear(&lt->inspect.ids);
    arr_append(&lt->inspect.ids, ids, len);
}

const struct editor_tool_ops editor_light_tool_ops = {
    .topics = session_topic_lights
        | session_topic_layers
        | session_topic_levels
        | session_topic_presets
        | session_topic_selection
        | session_topic_assets
        | session_topic_pick,
    .init        = light_tool_init,
    .free        = light_tool_free,
    .enter       = light_tool_enter,
    .exit        = light_tool_exit,
    .layout      = light_tool_layout,
    .sync        = light_tool_sync,
    .panel = {
        .event     = light_tool_panel_event,
        .elem      = light_tool_panel_elem,
        .elem_list = light_tool_panel_elem_list,
    },
    .canvas = {
        .event  = light_tool_canvas_event,
        .render = light_tool_canvas_render,
    },
    .cancel_drag = light_tool_cancel_drag,
    .is_dragging = light_tool_is_dragging,
    .set_inspect = light_tool_set_inspect,
};
