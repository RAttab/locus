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
    bool lyr_changed = (lvl->active_layer != sc->last_lyr_id);
    if (lyr_changed && (ui_focus_element() == &ui->name.w || ui->name.was_focused)) {
        map_id target = sc->foc_lyr_id ? sc->foc_lyr_id : sc->last_lyr_id;
        if (target && map_layer_c(m, target, nullptr))
            (void) session_rename_layer(target, ui_input_str(&ui->name));
        ui_widget_deactivate(&ui->name.w);
        sc->foc_lyr_id = map_id_nil;
        lvl = map_active_level_c(session_map());
        if (!lvl) return;
    }

    ui_tree_rebuild(&ui->tree, lvl->active_layer, !lyr_changed) {
        struct strbuf *areas_sb = ui_tree_add_opts(
                &ui->tree, ui_tree_node_nil, panels_scene_areas_id,
                (struct ui_tree_add_opts) { .icon = icon_polygon });
        strbuf_set_cstr(areas_sb, "Areas (0)");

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

    if (!active) { sc->last_lyr_id = map_id_nil; return; }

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
    sc->last_lyr_id = lvl->active_layer;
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
    if (ui_focus_element() == &in->w && !sc->foc_lyr_id)
        sc->foc_lyr_id = l->id;

    enum ui_input_ev ev = ui_input_poll(in);
    if (ev & (ui_input_ev_submitted | ui_input_ev_blurred)) {
        map_id target = sc->foc_lyr_id ? sc->foc_lyr_id : l->id;
        if (map_layer_c(m, target, nullptr))
            (void) session_rename_layer(target, ui_input_str(in));
        lvl = map_active_level_c(session_map());
        l = lvl ? map_layer_c(session_map(), lvl->active_layer, nullptr) : nullptr;
        sc->foc_lyr_id = (l && ui_focus_element() == &in->w) ? l->id : map_id_nil;
        if (l) ui_input_set_end_str(in, strbuf_str(&l->name));
    }
    else if (ev & ui_input_ev_cancelled) {
        sc->foc_lyr_id = map_id_nil;
        ui_input_set_end_str(in, strbuf_str(&l->name));
    }
    else if (ui_focus_element() != &in->w) {
        sc->foc_lyr_id = map_id_nil;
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

    if (vis_id) {
        const struct map *cur_m = session_map();
        const struct map_layer *l = cur_m ? map_layer_c(cur_m, (map_id) vis_id, nullptr) : nullptr;
        if (l) (void) session_set_layer_visible(l->id, !l->visible);
    }
    if (sel_tree == panels_scene_areas_id) {
        const struct map_level *cur = map_active_level_c(session_map());
        if (cur) (void) ui_tree_select(&ui->tree, cur->active_layer);
    }
    else if (sel_tree) {
        (void) session_set_active_layer((map_id) sel_tree);
    }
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
            panels_scene_default_w, panels_scene_min_w, panels_scene_max_w);

    struct panels_scene *sc = mem_alloc_t(sc);
    sc->last_map = session_map();
    sc->ui.panel = panel;
    sc->node_bg_tex = ui_node_nil;
    sc->node_bg_trans = ui_node_nil;

    panels_scene_init_level_widgets(sc);
    panels_scene_init_layer_widgets(sc);
    panels_scene_build_layout(sc);
    panels_scene_sync_levels(sc);
    panels_scene_sync_layers(sc);

    *state = (struct chrome_view_state) {
        .state = sc,
        .view = chrome_view_scene,
        .slots = chrome_slot_left,
        .topics = session_topic_map_meta
            | session_topic_levels
            | session_topic_layers
            | session_topic_pick
            | session_topic_assets,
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
    strbuf_free(&sc->filter_last);
    ui_panel_free(sc->ui.panel);
    mem_free(sc);
}

static void panels_scene_show(void *state)
{
    struct panels_scene *sc = state;
    panels_scene_sync_levels(sc);
    panels_scene_sync_layers(sc);
}

static void panels_scene_hide(void *state)
{
    struct panels_scene *sc = state;
    const struct map *m = session_map();

    if (ui_focus_element() == &sc->ui.lvl.name.w || sc->ui.lvl.name.was_focused) {
        map_id target = sc->foc_lvl_id ? sc->foc_lvl_id : sc->last_lvl_id;
        if (m && target && map_level_c(m, target))
            (void) session_rename_level(target, ui_input_str(&sc->ui.lvl.name));
        ui_widget_deactivate(&sc->ui.lvl.name.w);
        sc->foc_lvl_id = map_id_nil;
    }
    if (ui_focus_element() == &sc->ui.lyr.name.w || sc->ui.lyr.name.was_focused) {
        map_id target = sc->foc_lyr_id ? sc->foc_lyr_id : sc->last_lyr_id;
        if (m && target && map_layer_c(m, target, nullptr))
            (void) session_rename_layer(target, ui_input_str(&sc->ui.lyr.name));
        ui_widget_deactivate(&sc->ui.lyr.name.w);
        sc->foc_lyr_id = map_id_nil;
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
        sc->foc_lvl_id = map_id_nil;
        sc->last_lvl_id = map_id_nil;
        sc->foc_lyr_id = map_id_nil;
        sc->last_lyr_id = map_id_nil;
        dirty |= session_topic_levels | session_topic_layers;
    }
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

    panels_scene_poll_layer_name(sc);
    panels_scene_event_levels(sc);
    panels_scene_event_layers_actions(sc);
    panels_scene_event_layer_props(sc);
}
