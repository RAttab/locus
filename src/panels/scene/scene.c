/* scene.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void panels_scene_free(void *);
static void panels_scene_show(void *);
static void panels_scene_hide(void *);
static void panels_scene_sync(void *, uint32_t dirty);
static void panels_scene_event(void *);


// -----------------------------------------------------------------------------
// missing assets banner sync
// -----------------------------------------------------------------------------

static void panels_scene_sync_missing(struct panels_scene *sc)
{
    session_collect_missing_assets(&sc->missing.items);
    bool any = sc->missing.items.len > 0;
    ui_node_visible(&sc->ui.panel->layout, sc->missing.wrap, any);
    if (!any) {
        ui_list_clear(&sc->ui.missing.list);
        ui_list_deselect(&sc->ui.missing.list);
        ui_scroll_to(&sc->ui.missing.list.scroll, 0, 0);
        return;
    }

    uint32_t total_refs = 0;
    for (size_t i = 0; i < sc->missing.items.len; ++i)
        total_refs += sc->missing.items.v[i].count;

    strbuf_setf(ui_set(&sc->ui.missing.summary),
            "%zu missing %s (%u %s)",
            sc->missing.items.len, sc->missing.items.len == 1U ? "asset" : "assets",
            total_refs, total_refs == 1U ? "ref" : "refs");

    ui_list_rebuild(&sc->ui.missing.list, 0, true) {
        for (size_t i = 0; i < sc->missing.items.len; ++i) {
            struct str uri = strbuf_str(&sc->missing.items.v[i].uri);
            struct str base = path_base(uri);
            if (str_empty(base)) base = uri;
            struct strbuf *sb = ui_list_add_opts(
                    &sc->ui.missing.list, (uint64_t) (i + 1U),
                    (struct ui_list_add_opts) { .icon = icon_warn });
            strbuf_setf(sb, "%.*s (%u) \xc2\xb7 %.*s",
                    str_fmt(base), sc->missing.items.v[i].count, str_fmt(uri));
        }
    }

    size_t rows = locus_min(sc->missing.items.len, (size_t) 4);
    unit list_h = (unit) rows * ui_row_h + ui_pad_well.h * 2;
    ui_node_set_h(&sc->ui.panel->layout, sc->missing.list_node, ui_px(list_h));
}


// -----------------------------------------------------------------------------
// layers sync
// -----------------------------------------------------------------------------

static void panels_scene_fmt_layer_row(struct strbuf *sb, const struct map_layer *l)
{
    if (l->slot > 0)
        strbuf_fmt(sb, "[%u] ", l->slot == 10 ? 0U : l->slot);
    strbuf_append(sb, strbuf_str(&l->name));
}

static const char *panels_scene_fmt_layer_height(
        char buf[static 16], const struct map_layer *l)
{
    if (isinf(l->shadow_h)) return "\xe2\x88\x9e";
    if (l->shadow_h <= 1e-6) return nullptr;

    double rounded = round(l->shadow_h * 10.0) / 10.0;
    if (fabs(l->shadow_h - rounded) < 1e-4)
        snprintf(buf, 16, "%.1f", l->shadow_h);
    else
        snprintf(buf, 16, "%.3g", l->shadow_h);
    return buf;
}

static void panels_scene_sync_layers(struct panels_scene *sc)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    auto ui = &sc->ui.lyr;
    struct str filter = str_trim(strbuf_str(&ui->filter.buf));
    bool lyr_changed = (lvl->active_layer != sc->last.lyr);
    if (lyr_changed && (ui_focus_element() == &ui->name.w || ui->name.was_focused)) {
        map_id target = sc->foc.lyr ? sc->foc.lyr : sc->last.lyr;
        if (target && map_layer_c(m, target, nullptr))
            (void) session_rename_layer(target, ui_input_str(&ui->name));
        ui_widget_deactivate(&ui->name.w);
        sc->foc.lyr = map_id_nil;
        lvl = map_active_level_c(session_map());
        if (!lvl) return;
    }

    ui_tree_rebuild(&ui->tree, lvl->active_layer, !lyr_changed) {
        for (size_t vis = 0; vis < lvl->layers.len; ++vis) {
            size_t doc_ix = lvl->layers.len - 1U - vis;
            const struct map_layer *l = &lvl->layers.v[doc_ix];
            if (filter.len && !str_contains_ci(strbuf_str(&l->name), filter)) continue;

            enum icon_id right = l->locked
                ? icon_lock
                : (!l->printable ? icon_printer_off : icon_nil);
            char h_buf[16];
            struct strbuf *sb = ui_tree_add_opts(&ui->tree, ui_tree_node_nil, l->id,
                    (struct ui_tree_add_opts) {
                        .icon = l->visible ? icon_eye : icon_eye_off,
                        .icon_right = right,
                        .icon_clickable = true,
                        .icon_muted = !l->visible,
                        .meta = panels_scene_fmt_layer_height(h_buf, l),
                    });
            panels_scene_fmt_layer_row(sb, l);
        }
    }

    const struct map_layer *active = map_layer_c(m, lvl->active_layer, nullptr);
    size_t lyr_ix = active ? map_layer_index(lvl, active->id) : SIZE_MAX;

    ui_widget_disabled(&ui->add, lvl->layers.len >= map_max_layers);
    ui_widget_disabled(&ui->del, lvl->layers.len <= 1U);
    ui_widget_disabled(&ui->up, !active || lyr_ix + 1U >= lvl->layers.len);
    ui_widget_disabled(&ui->down, !active || lyr_ix == 0);

    if (!active) { sc->last.lyr = map_id_nil; return; }

    (void) ui_input_sync(&ui->name, strbuf_str(&active->name));

    bool inf = isinf(active->shadow_h);
    ui_button_set_checked(&ui->inf, inf);
    ui_widget_disabled(&ui->h, inf);
    if (!inf) ui_slider_set(&ui->h, locus_bound(active->shadow_h, 0.0, 10.0));

    (void) ui_dropdown_select(&ui->slot, (uint64_t) active->slot + 1U);
    ui_checkbox_set_checked(&ui->vis, active->visible);
    ui_checkbox_set_checked(&ui->lock, active->locked);
    ui_checkbox_set_checked(&ui->print, active->printable);
    strbuf_set(&sc->filter_last, strbuf_str(&ui->filter.buf));
    sc->last.lyr = lvl->active_layer;
}


// -----------------------------------------------------------------------------
// layers events
// -----------------------------------------------------------------------------

static void panels_scene_poll_layer_name(struct panels_scene *sc)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    const struct map_layer *l = lvl ? map_layer_c(m, lvl->active_layer, nullptr) : nullptr;
    if (!l) return;

    struct ui_input *in = &sc->ui.lyr.name;
    if (ui_focus_element() == &in->w && !sc->foc.lyr)
        sc->foc.lyr = l->id;

    enum ui_input_ev ev = ui_input_poll(in);
    if (ev & (ui_input_ev_submitted | ui_input_ev_blurred)) {
        map_id target = sc->foc.lyr ? sc->foc.lyr : l->id;
        if (map_layer_c(m, target, nullptr))
            (void) session_rename_layer(target, ui_input_str(in));
        lvl = map_active_level_c(session_map());
        l = lvl ? map_layer_c(session_map(), lvl->active_layer, nullptr) : nullptr;
        sc->foc.lyr = (l && ui_focus_element() == &in->w) ? l->id : map_id_nil;
        if (l) ui_input_set_end_str(in, strbuf_str(&l->name));
    }
    else if (ev & ui_input_ev_cancelled) {
        sc->foc.lyr = map_id_nil;
        ui_input_set_end_str(in, strbuf_str(&l->name));
    }
    else if (ui_focus_element() != &in->w) {
        sc->foc.lyr = map_id_nil;
    }
}

static void panels_scene_event_layers_actions(struct panels_scene *sc)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    map_id lvl_id = lvl->id;
    map_id lyr_id = lvl->active_layer;
    auto ui = &sc->ui.lyr;

    bool add_click   = ui_button_event(&ui->add);
    bool up_click    = ui_button_event(&ui->up);
    bool down_click  = ui_button_event(&ui->down);
    bool del_click   = ui_button_event(&ui->del);
    bool prefs_click = ui_button_event(&ui->prefs);

    (void) ui_input_poll(&ui->filter);
    if (!str_eq(strbuf_str(&ui->filter.buf), strbuf_str(&sc->filter_last)))
        panels_scene_sync_layers(sc);

    uint64_t sel_tree = ui_tree_event(&ui->tree);
    struct ui_tree_drop drop = {0};
    bool has_drop = ui_tree_dropped(&ui->tree, &drop);
    uint64_t vis_id = ui_tree_icon_id(&ui->tree);

    panels_scene_poll_layer_name(sc);

    if (add_click) {
        size_t lyr_ix = map_layer_index(lvl, lyr_id);
        size_t at_ix = (lyr_ix == SIZE_MAX) ? lvl->layers.len : (lyr_ix + 1U);
        struct map_layer_def def = {
            .name = strbuf_from(str_lit("New Layer")),
            .shadow_h = 0.0,
            .visible = true,
            .printable = true,
        };
        (void) session_add_layer(lvl_id, &def, at_ix);
        map_layer_def_free(&def);
    }
    if (up_click) {
        lvl = map_level_c(session_map(), lvl_id);
        size_t lyr_ix = lvl ? map_layer_index(lvl, lyr_id) : SIZE_MAX;
        if (lvl && lyr_ix != SIZE_MAX && lyr_ix + 1U < lvl->layers.len)
            (void) session_move_layer(lyr_id, lyr_ix + 1U);
    }
    if (down_click) {
        lvl = map_level_c(session_map(), lvl_id);
        size_t lyr_ix = lvl ? map_layer_index(lvl, lyr_id) : SIZE_MAX;
        if (lvl && lyr_ix != SIZE_MAX && lyr_ix > 0)
            (void) session_move_layer(lyr_id, lyr_ix - 1U);
    }
    if (del_click)   (void) session_del_layer(lyr_id);
    if (prefs_click) chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_layers);

    if (has_drop && drop.pos != ui_tree_drop_into) {
        lvl = map_level_c(session_map(), lvl_id);
        size_t src_ix = lvl ? map_layer_index(lvl, (map_id) drop.src_user) : SIZE_MAX;
        size_t dst_ix = lvl ? map_layer_index(lvl, (map_id) drop.dst_user) : SIZE_MAX;
        if (lvl && src_ix != SIZE_MAX && dst_ix != SIZE_MAX && src_ix != dst_ix) {
            size_t ins = (drop.pos == ui_tree_drop_before) ? (dst_ix + 1U) : dst_ix;
            size_t to_ix = (src_ix < ins) ? (ins - 1U) : ins;
            if (to_ix != src_ix)
                (void) session_move_layer((map_id) drop.src_user, to_ix);
        }
    }
    if (vis_id) {
        const struct map *cur_m = session_map();
        const struct map_layer *l = cur_m ? map_layer_c(cur_m, (map_id) vis_id, nullptr) : nullptr;
        if (l) (void) session_set_layer_visible(l->id, !l->visible);
    }
    if (sel_tree) (void) session_set_active_layer((map_id) sel_tree);
}

static void panels_scene_event_layer_props(struct panels_scene *sc)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    const struct map_layer *l = lvl ? map_layer_c(m, lvl->active_layer, nullptr) : nullptr;
    if (!l) return;
    map_id lyr_id = l->id;
    auto ui = &sc->ui.lyr;

    if (ui_button_event(&ui->inf)) {
        bool inf = ui_button_checked(&ui->inf);
        (void) session_set_layer_height(lyr_id, inf ? INFINITY : ui_slider_value(&ui->h), 0);
    }

    enum ui_slider_ev hev = ui_slider_poll(&ui->h);
    if (hev & ui_slider_ev_changed)
        (void) session_set_layer_height(lyr_id, ui_slider_value(&ui->h), panels_scene_ckey_layer_h);
    if (hev & ui_slider_ev_done) session_coalesce_break();

    if (ui_dropdown_event(&ui->slot)) {
        uint64_t sid = ui_dropdown_selected(&ui->slot);
        uint8_t slot = (sid > 0 && sid <= map_layer_slots + 1U) ? (uint8_t) (sid - 1U) : 0;
        (void) session_set_layer_slot(lyr_id, slot);
    }
    if (ui_checkbox_event(&ui->vis))
        (void) session_set_layer_visible(lyr_id, ui_checkbox_checked(&ui->vis));
    if (ui_checkbox_event(&ui->lock))
        (void) session_set_layer_locked(lyr_id, ui_checkbox_checked(&ui->lock));
    if (ui_checkbox_event(&ui->print))
        (void) session_set_layer_printable(lyr_id, ui_checkbox_checked(&ui->print));
}


// -----------------------------------------------------------------------------
// lifecycle & dispatch
// -----------------------------------------------------------------------------

static void panels_scene_init(struct chrome_view_state *state)
{
    struct ui_panel *panel = chrome_drawer_alloc(
            "Scene", ui_panel_edge_right,
            panels_st.scene.drawer.w, panels_st.scene.drawer.min_w, panels_st.scene.drawer.max_w);

    struct panels_scene *sc = mem_alloc_t(sc);
    sc->last_map = session_map();
    sc->ui.panel = panel;
    sc->missing.wrap = ui_node_nil;
    sc->missing.list_node = ui_node_nil;
    sc->bg_node.tex = ui_node_nil;
    sc->bg_node.trans = ui_node_nil;

    panels_scene_init_missing_widgets(sc);
    panels_scene_init_level_widgets(sc);
    panels_scene_init_layer_widgets(sc);
    panels_scene_build_layout(sc);
    panels_scene_sync_missing(sc);
    panels_scene_sync_levels(sc);
    panels_scene_sync_layers(sc);

    *state = (struct chrome_view_state) {
        .state = sc,
        .view = chrome_view_scene,
        .slots = chrome_slot_left,
        .topics = session_topic_map_meta
            | session_topic_levels
            | session_topic_layers
            | session_topic_entities
            | session_topic_pick
            | session_topic_assets
            | session_topic_catalog,
        .panel = panel,
        .fn = {
            .free = panels_scene_free,
            .show = panels_scene_show,
            .hide = panels_scene_hide,
            .sync = panels_scene_sync,
            .event = panels_scene_event,
        },
    };
}

static void panels_scene_free(void *state)
{
    struct panels_scene *sc = state;
    session_missing_asset_arr_free(&sc->missing.items);
    strbuf_free(&sc->filter_last);
    ui_panel_free(sc->ui.panel);
    mem_free(sc);
}

static void panels_scene_show(void *state)
{
    struct panels_scene *sc = state;
    panels_scene_sync_missing(sc);
    panels_scene_sync_levels(sc);
    panels_scene_sync_layers(sc);
}

static void panels_scene_hide(void *state)
{
    struct panels_scene *sc = state;
    const struct map *m = session_map();

    if (ui_focus_element() == &sc->ui.lvl.name.w || sc->ui.lvl.name.was_focused) {
        map_id target = sc->foc.lvl ? sc->foc.lvl : sc->last.lvl;
        if (m && target && map_level_c(m, target))
            (void) session_rename_level(target, ui_input_str(&sc->ui.lvl.name));
        ui_widget_deactivate(&sc->ui.lvl.name.w);
        sc->foc.lvl = map_id_nil;
    }
    if (ui_focus_element() == &sc->ui.lyr.name.w || sc->ui.lyr.name.was_focused) {
        map_id target = sc->foc.lyr ? sc->foc.lyr : sc->last.lyr;
        if (m && target && map_layer_c(m, target, nullptr))
            (void) session_rename_layer(target, ui_input_str(&sc->ui.lyr.name));
        ui_widget_deactivate(&sc->ui.lyr.name.w);
        sc->foc.lyr = map_id_nil;
    }

    session_coalesce_break();
}

static void panels_scene_sync(void *state, uint32_t dirty)
{
    struct panels_scene *sc = state;
    const struct map *cur = session_map();
    if (cur != sc->last_map) {
        sc->last_map = cur;
        ui_widget_deactivate(&sc->ui.lvl.name.w);
        ui_widget_deactivate(&sc->ui.lyr.name.w);
        sc->foc = (typeof(sc->foc)) {0};
        sc->last = (typeof(sc->last)) {0};
        dirty |= session_topic_levels | session_topic_layers | session_topic_entities;
    }
    if (dirty & (session_topic_levels | session_topic_entities | session_topic_assets | session_topic_catalog))
        panels_scene_sync_missing(sc);
    if (dirty & (session_topic_levels | session_topic_pick | session_topic_assets))
        panels_scene_sync_levels(sc);
    if (dirty & (session_topic_levels | session_topic_layers))
        panels_scene_sync_layers(sc);
}

static void panels_scene_event(void *state)
{
    struct panels_scene *sc = state;

    if (ui_cmd_poll(chrome_cmd_scene_search)) {
        ui_input_focus(&sc->ui.lyr.filter);
        ui_input_select_all(&sc->ui.lyr.filter);
    }

    uint64_t sel_miss = ui_list_event(&sc->ui.missing.list);
    if (sel_miss > 0 && sel_miss <= sc->missing.items.len) {
        const struct session_missing_asset *ma = &sc->missing.items.v[sel_miss - 1U];
        if (ma->entities.len > 0) {
            session_select_set(ma->entities.v, ma->entities.len);
            session_set_tool(session_tool_select);
        }
    }

    panels_scene_poll_layer_name(sc);
    panels_scene_event_levels(sc);
    panels_scene_event_layers_actions(sc);
    panels_scene_event_layer_props(sc);
}
