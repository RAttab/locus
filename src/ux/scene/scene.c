/* scene.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_scene_free(void *);
static void ux_scene_show(void *);
static void ux_scene_hide(void *);
static void ux_scene_event(void *);
static void ux_scene_layout(void *, struct rect area);
static struct rect ux_scene_elem(void *, struct str elem);
static void ux_scene_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// layers sync
// -----------------------------------------------------------------------------

static void ux_scene_fmt_layer_row(struct strbuf *sb, const struct map_layer *l)
{
    if (l->slot > 0)
        strbuf_fmt(sb, "[%u] ", l->slot == 10 ? 0U : l->slot);
    strbuf_append(sb, strbuf_str(&l->name));
}

static const char *ux_scene_fmt_layer_height(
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

static void ux_scene_sync_layers(struct ux_scene *sc, bool force_inputs)
{
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    auto ui = &sc->ui.lyr;
    struct str filter = str_trim(strbuf_str(&ui->filter.buf));
    unit prev_off = ui->tree.scroll.y.off;
    ui_tree_clear(&ui->tree);

    struct strbuf *areas_sb = ui_tree_add_opts(&ui->tree, ui_tree_node_nil, ux_scene_areas_id,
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
                    .meta = ux_scene_fmt_layer_height(h_buf, l),
                });
        ux_scene_fmt_layer_row(sb, l);
    }

    bool lyr_changed = (lvl->active_layer != sc->last_lyr_id);
    if (lyr_changed && ui_focus_element() == &ui->name.w) {
        ui_focus_clear(&ui->name);
        sc->foc_lyr_id = map_id_nil;
    }

    if (lyr_changed) ui_scroll_to(&ui->tree.scroll, 0, prev_off);
    if (ui_tree_select(&ui->tree, lvl->active_layer) == ui_tree_node_nil)
        ui_tree_deselect(&ui->tree);
    if (!lyr_changed) ui_scroll_to(&ui->tree.scroll, 0, prev_off);

    const struct map_layer *active = map_layer_c(m, lvl->active_layer, nullptr);
    size_t lyr_ix = active ? map_layer_index(lvl, active->id) : SIZE_MAX;

    ui_widget_disabled(&ui->add, lvl->layers.len >= map_max_layers);
    ui_widget_disabled(&ui->del, lvl->layers.len <= 1U);
    ui_widget_disabled(&ui->up, !active || lyr_ix + 1U >= lvl->layers.len);
    ui_widget_disabled(&ui->down, !active || lyr_ix == 0);

    if (!active) { sc->last_lyr_id = map_id_nil; return; }

    if (force_inputs || lyr_changed || ui_focus_element() != &ui->name.w)
        ui_input_set_end_str(&ui->name, strbuf_str(&active->name));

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

static void ux_scene_sync(struct ux_scene *sc, bool force_inputs)
{
    ux_scene_sync_levels(sc, force_inputs);
    ux_scene_sync_layers(sc, force_inputs);
    sc->last_map_gen = ux_editor_map_gen();
    sc->last_view_gen = ux_editor_view_gen();
}


// -----------------------------------------------------------------------------
// layers events
// -----------------------------------------------------------------------------

static void ux_scene_commit_lyr_name(struct ux_scene *sc, map_id layer_id)
{
    const struct map *m = ux_editor_map();
    const struct map_layer *l = (m && layer_id) ? map_layer_c(m, layer_id, nullptr) : nullptr;
    if (!l) return;

    struct str trimmed = ui_input_str(&sc->ui.lyr.name);
    if (ux_editor_rename_layer(l->id, trimmed)) sc->self_commit = true;

    const struct map_level *lvl = map_active_level_c(ux_editor_map());
    l = lvl ? map_layer_c(ux_editor_map(), lvl->active_layer, nullptr) : nullptr;
    if (l) ui_input_set_end_str(&sc->ui.lyr.name, strbuf_str(&l->name));
}

static void ux_scene_event_lyr_name(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    map_id cur_lyr = lvl ? lvl->active_layer : map_id_nil;

    bool sub_name = ui_input_event(&sc->ui.lyr.name);
    bool foc_name = (ui_focus_element() == &sc->ui.lyr.name.w);
    if (sub_name || (sc->foc_lyr_id && !foc_name))
        ux_scene_commit_lyr_name(sc, sc->foc_lyr_id ? sc->foc_lyr_id : cur_lyr);
    sc->foc_lyr_id = foc_name ? cur_lyr : map_id_nil;
}

static void ux_scene_event_layers_actions(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    map_id lvl_id = lvl->id;
    map_id lyr_id = lvl->active_layer;
    auto ui = &sc->ui.lyr;

    if (ui_button_event(&ui->add)) {
        size_t lyr_ix = map_layer_index(lvl, lyr_id);
        size_t at_ix = (lyr_ix == SIZE_MAX) ? lvl->layers.len : (lyr_ix + 1U);
        struct map_layer_def def = {
            .name = strbuf_from(str_lit("New Layer")),
            .shadow_h = 0.0,
            .visible = true,
            .printable = true,
        };
        if (ux_editor_add_layer(lvl_id, &def, at_ix)) sc->self_commit = true;
        map_layer_def_free(&def);
    }
    if (ui_button_event(&ui->up)) {
        lvl = map_level_c(ux_editor_map(), lvl_id);
        size_t lyr_ix = lvl ? map_layer_index(lvl, lyr_id) : SIZE_MAX;
        if (lvl && lyr_ix != SIZE_MAX && lyr_ix + 1U < lvl->layers.len &&
            ux_editor_move_layer(lyr_id, lyr_ix + 1U))
        {
            sc->self_commit = true;
        }
    }
    if (ui_button_event(&ui->down)) {
        lvl = map_level_c(ux_editor_map(), lvl_id);
        size_t lyr_ix = lvl ? map_layer_index(lvl, lyr_id) : SIZE_MAX;
        if (lvl && lyr_ix != SIZE_MAX && lyr_ix > 0 &&
            ux_editor_move_layer(lyr_id, lyr_ix - 1U))
        {
            sc->self_commit = true;
        }
    }
    if (ui_button_event(&ui->del) && ux_editor_del_layer(lyr_id))
        sc->self_commit = true;
    if (ui_button_event(&ui->prefs))
        ux_editor_open_prefs_layers();

    (void) ui_input_event(&ui->filter);
    if (!str_eq(strbuf_str(&ui->filter.buf), strbuf_str(&sc->filter_last)))
        ux_scene_sync_layers(sc, false);

    uint64_t sel_tree = ui_tree_event(&ui->tree);
    uint64_t vis_id = ui_tree_icon_id(&ui->tree);
    if (vis_id) {
        const struct map *cur_m = ux_editor_map();
        const struct map_layer *l = cur_m ? map_layer_c(cur_m, (map_id) vis_id, nullptr) : nullptr;
        if (l && ux_editor_set_layer_visible(l->id, !l->visible))
            sc->self_commit = true;
    }
    if (sel_tree == ux_scene_areas_id) {
        const struct map_level *cur = map_active_level_c(ux_editor_map());
        if (cur) (void) ui_tree_select(&ui->tree, cur->active_layer);
    }
    else if (sel_tree && ux_editor_set_active_layer((map_id) sel_tree)) {
        sc->self_commit = true;
    }
}

static void ux_scene_event_layer_props(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    const struct map_layer *l = lvl ? map_layer_c(m, lvl->active_layer, nullptr) : nullptr;
    if (!l) return;
    map_id lyr_id = l->id;
    auto ui = &sc->ui.lyr;

    if (ui_button_event(&ui->inf)) {
        bool inf = ui_button_checked(&ui->inf);
        double h = inf ? INFINITY : ui_slider_value(&ui->h);
        if (ux_editor_set_layer_height(lyr_id, h, 0)) sc->self_commit = true;
    }
    if (ui_slider_event(&ui->h) &&
        ux_editor_set_layer_height(lyr_id, ui_slider_value(&ui->h), ux_scene_ckey_lyr_h))
    {
        sc->self_commit = true;
        if (ui_capture_any()) sc->was_capturing = true;
        else if (!ui->h.editing) ux_editor_coalesce_break();
    }

    if (ui_dropdown_event(&ui->slot)) {
        uint64_t sid = ui_dropdown_selected(&ui->slot);
        uint8_t slot = (sid > 0 && sid <= map_layer_slots + 1U) ? (uint8_t) (sid - 1U) : 0;
        if (ux_editor_set_layer_slot(lyr_id, slot)) sc->self_commit = true;
    }
    if (ui_checkbox_event(&ui->vis) &&
        ux_editor_set_layer_visible(lyr_id, ui_checkbox_checked(&ui->vis)))
    {
        sc->self_commit = true;
    }
    if (ui_checkbox_event(&ui->lock) &&
        ux_editor_set_layer_locked(lyr_id, ui_checkbox_checked(&ui->lock)))
    {
        sc->self_commit = true;
    }
    if (ui_checkbox_event(&ui->print) &&
        ux_editor_set_layer_printable(lyr_id, ui_checkbox_checked(&ui->print)))
    {
        sc->self_commit = true;
    }
}


// -----------------------------------------------------------------------------
// lifecycle & elem
// -----------------------------------------------------------------------------

void ux_scene_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(ux_scene_default_w, 0), "Scene");
    ui_panel_set_resizable(panel, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_right,
        .min = make_dim(ux_scene_min_w, 0),
        .max = make_dim(ux_scene_max_w, 0),
    });

    struct ux_scene *sc = mem_alloc_t(sc);
    sc->ui.panel = panel;
    sc->node_bg_tex = ui_node_nil;
    sc->node_bg_trans = ui_node_nil;

    ux_scene_init_level_widgets(sc);
    ux_scene_init_layer_widgets(sc);
    ux_scene_build_layout(sc);
    ux_scene_sync(sc, true);

    *state = (struct ux_view_state) {
        .state = sc,
        .view = ux_view_scene,
        .slots = ux_slot_left,
        .panel = panel,
        .fn = {
            .free = ux_scene_free,
            .show = ux_scene_show,
            .hide = ux_scene_hide,
            .event = ux_scene_event,
            .layout = ux_scene_layout,
            .elem = ux_scene_elem,
            .elem_list = ux_scene_elem_list,
        },
    };
}

static void ux_scene_free(void *state)
{
    struct ux_scene *sc = state;
    if (ui_menu_is_open(&sc->ui.lyr.slot)) ui_menu_close_popup();
    if (ui_color_is_open(&sc->ui.lvl.bg_tint)) ui_color_close_popup();
    strbuf_free(&sc->filter_last);
    ui_panel_free(sc->ui.panel);
    mem_free(sc);
}

static void ux_scene_show(void *state)
{
    struct ux_scene *sc = state;
    ux_scene_sync(sc, true);
}

static void ux_scene_hide(void *state)
{
    struct ux_scene *sc = state;
    if (ui_menu_is_open(&sc->ui.lyr.slot)) ui_menu_close_popup();
    if (ui_color_is_open(&sc->ui.lvl.bg_tint)) ui_color_close_popup();
    if (sc->was_capturing) {
        ux_editor_coalesce_break();
        sc->was_capturing = false;
    }
    sc->foc_lvl_id = map_id_nil;
    sc->foc_lyr_id = map_id_nil;
}

static void ux_scene_event(void *state)
{
    struct ux_scene *sc = state;
    sc->self_commit = false;

    if (sc->last_map_gen != ux_editor_map_gen() || sc->last_view_gen != ux_editor_view_gen())
        ux_scene_sync(sc, true);

    if (ui_cmd_poll(ux_cmd_scene_search)) {
        ui_input_focus(&sc->ui.lyr.filter);
        ui_input_select_all(&sc->ui.lyr.filter);
    }

    ux_scene_event_lyr_name(sc);
    ux_scene_event_levels(sc);
    ux_scene_event_layers_actions(sc);
    ux_scene_event_layer_props(sc);

    if (sc->was_capturing && !ui_capture_any() && !ui_color_is_open(&sc->ui.lvl.bg_tint)) {
        ux_editor_coalesce_break();
        sc->was_capturing = false;
    }

    if (sc->last_map_gen != ux_editor_map_gen() || sc->last_view_gen != ux_editor_view_gen())
        ux_scene_sync(sc, !sc->self_commit);
}

static void ux_scene_layout(void *state, struct rect)
{
    struct ux_scene *sc = state;
    if (sc->last_map_gen != ux_editor_map_gen() || sc->last_view_gen != ux_editor_view_gen())
        ux_scene_sync(sc, !sc->self_commit);
}

static struct rect ux_scene_elem(void *state, struct str elem)
{
    const struct ux_scene *sc = state;
    if (str_eq(elem, str_lit("color_swatch"))) {
        const struct ui_color *c = &sc->ui.lvl.bg_tint;
        return rect_intersect(ui_color_swatch_rect(c), ui_widget_visible_rect(&c->w));
    }
    if (str_eq(elem, str_lit("color_popover")))
        return ui_color_is_open(&sc->ui.lvl.bg_tint) ? ui_color_popover_rect() : rect_nil();
    if (str_eq(elem, str_lit("menu")))
        return ui_menu_is_open(&sc->ui.lyr.slot) ? ui_menu_rect(0) : rect_nil();
    return rect_nil();
}

static void ux_scene_elem_list(void *state, ui_id_arr *out)
{
    static const char *const extras[] = { "color_swatch", "color_popover", "menu" };
    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = ux_scene_elem(state, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
}
