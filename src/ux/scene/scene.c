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

    if (isinf(l->shadow_h)) {
        strbuf_append(sb, str_lit("  h:\xe2\x88\x9e"));
        return;
    }

    double rounded = round(l->shadow_h * 10.0) / 10.0;
    if (fabs(l->shadow_h - rounded) < 1e-4) strbuf_fmt(sb, "  h:%.1f", l->shadow_h);
    else strbuf_fmt(sb, "  h:%.2g", l->shadow_h);
}

static void ux_scene_sync_layers(struct ux_scene *sc, bool force_inputs)
{
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    struct str filter = str_trim(strbuf_str(&sc->ui.filter.buf));
    unit prev_off = sc->ui.tree.scroll.y.off;
    ui_tree_clear(&sc->ui.tree);

    struct strbuf *areas_sb = ui_tree_add_opts(&sc->ui.tree, ui_tree_node_nil, ux_scene_areas_id,
            (struct ui_tree_add_opts) { .icon = icon_polygon });
    strbuf_set_cstr(areas_sb, "Areas (0)");

    for (size_t vis = 0; vis < lvl->layers.len; ++vis) {
        size_t doc_ix = lvl->layers.len - 1U - vis;
        const struct map_layer *l = &lvl->layers.v[doc_ix];
        if (filter.len && !str_contains_ci(strbuf_str(&l->name), filter)) continue;

        enum icon_id right = l->locked
            ? icon_lock
            : (!l->printable ? icon_printer_off : icon_nil);
        struct strbuf *sb = ui_tree_add_opts(&sc->ui.tree, ui_tree_node_nil, l->id,
                (struct ui_tree_add_opts) {
                    .icon = l->visible ? icon_eye : icon_eye_off,
                    .icon_right = right,
                });
        ux_scene_fmt_layer_row(sb, l);
    }

    if (ui_tree_select(&sc->ui.tree, lvl->active_layer) == ui_tree_node_nil)
        ui_tree_deselect(&sc->ui.tree);
    ui_scroll_to(&sc->ui.tree.scroll, 0, prev_off);

    const struct map_layer *active = map_layer_c(m, lvl->active_layer, nullptr);
    size_t lyr_ix = active ? map_layer_index(lvl, active->id) : SIZE_MAX;

    ui_widget_disabled(&sc->ui.lyr_add, lvl->layers.len >= map_max_layers);
    ui_widget_disabled(&sc->ui.lyr_del, lvl->layers.len <= 1U);
    ui_widget_disabled(&sc->ui.lyr_up, !active || lyr_ix + 1U >= lvl->layers.len);
    ui_widget_disabled(&sc->ui.lyr_down, !active || lyr_ix == 0);

    if (!active) return;

    if (force_inputs || ui_focus_element() != &sc->ui.lyr_name.w)
        ui_input_set_end_str(&sc->ui.lyr_name, strbuf_str(&active->name));

    bool inf = isinf(active->shadow_h);
    ui_button_set_checked(&sc->ui.lyr_inf, inf);
    ui_widget_disabled(&sc->ui.lyr_h, inf);
    if (!inf) ui_slider_set(&sc->ui.lyr_h, locus_bound(active->shadow_h, 0.0, 10.0));

    (void) ui_dropdown_select(&sc->ui.lyr_slot, (uint64_t) active->slot + 1U);
    ui_checkbox_set_checked(&sc->ui.lyr_vis, active->visible);
    ui_checkbox_set_checked(&sc->ui.lyr_lock, active->locked);
    ui_checkbox_set_checked(&sc->ui.lyr_print, active->printable);
    strbuf_set(&sc->filter_last, strbuf_str(&sc->ui.filter.buf));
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

static void ux_scene_commit_lyr_name(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    const struct map_layer *l = lvl ? map_layer_c(m, lvl->active_layer, nullptr) : nullptr;
    if (!l) return;

    const char *cs = nullptr;
    size_t len = ui_input_get_str(&sc->ui.lyr_name, &cs);
    struct str trimmed = str_trim(make_str(cs, len));
    if (ux_editor_rename_layer(l->id, trimmed)) sc->self_commit = true;

    l = map_layer_c(ux_editor_map(), l->id, nullptr);
    if (l) ui_input_set_end_str(&sc->ui.lyr_name, strbuf_str(&l->name));
}

static void ux_scene_event_layers_actions(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    const struct map_layer *l = map_layer_c(m, lvl->active_layer, nullptr);
    size_t lyr_ix = l ? map_layer_index(lvl, l->id) : SIZE_MAX;

    if (ui_button_event(&sc->ui.lyr_add)) {
        size_t at_ix = (lyr_ix == SIZE_MAX) ? lvl->layers.len : (lyr_ix + 1U);
        struct map_layer_def def = {
            .name = strbuf_from(str_lit("New Layer")),
            .shadow_h = 0.0,
            .visible = true,
            .printable = true,
        };
        if (ux_editor_add_layer(lvl->id, &def, at_ix)) sc->self_commit = true;
        map_layer_def_free(&def);
    }
    if (ui_button_event(&sc->ui.lyr_up) && l && lyr_ix + 1U < lvl->layers.len) {
        if (ux_editor_move_layer(l->id, lyr_ix + 1U)) sc->self_commit = true;
    }
    if (ui_button_event(&sc->ui.lyr_down) && l && lyr_ix > 0) {
        if (ux_editor_move_layer(l->id, lyr_ix - 1U)) sc->self_commit = true;
    }
    if (ui_button_event(&sc->ui.lyr_del) && l) {
        if (ux_editor_del_layer(l->id)) sc->self_commit = true;
    }
    if (ui_button_event(&sc->ui.prefs))
        ux_editor_open_prefs();

    (void) ui_input_event(&sc->ui.filter);
    if (!str_eq(strbuf_str(&sc->ui.filter.buf), strbuf_str(&sc->filter_last)))
        ux_scene_sync_layers(sc, false);

    uint64_t sel_tree = ui_tree_event(&sc->ui.tree);
    if (sel_tree && sel_tree != ux_scene_areas_id) {
        if (ux_editor_set_active_layer((map_id) sel_tree)) sc->self_commit = true;
    }
}

static void ux_scene_event_layer_props(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    const struct map_layer *l = lvl ? map_layer_c(m, lvl->active_layer, nullptr) : nullptr;
    if (!l) return;

    bool sub_name = ui_input_event(&sc->ui.lyr_name);
    bool foc_name = (ui_focus_element() == &sc->ui.lyr_name.w);
    if (sub_name || (sc->prev_foc_lyr_name && !foc_name))
        ux_scene_commit_lyr_name(sc);
    sc->prev_foc_lyr_name = foc_name;

    if (ui_button_event(&sc->ui.lyr_inf)) {
        bool inf = ui_button_checked(&sc->ui.lyr_inf);
        double h = inf ? INFINITY : ui_slider_value(&sc->ui.lyr_h);
        if (ux_editor_set_layer_height(l->id, h, 0)) sc->self_commit = true;
    }
    if (ui_slider_event(&sc->ui.lyr_h)) {
        if (ux_editor_set_layer_height(l->id, ui_slider_value(&sc->ui.lyr_h), ux_scene_ckey_lyr_h)) {
            sc->self_commit = true;
            if (ui_capture_any()) sc->cap_lyr_h = true;
            else if (!sc->ui.lyr_h.editing) ux_editor_coalesce_break();
        }
    }
    if (sc->cap_lyr_h && !ui_capture_any()) {
        ux_editor_coalesce_break();
        sc->cap_lyr_h = false;
    }

    if (ui_dropdown_event(&sc->ui.lyr_slot)) {
        uint64_t sid = ui_dropdown_selected(&sc->ui.lyr_slot);
        uint8_t slot = (sid > 0 && sid <= map_layer_slots + 1U) ? (uint8_t) (sid - 1U) : 0;
        if (ux_editor_set_layer_slot(l->id, slot)) sc->self_commit = true;
    }
    if (ui_checkbox_event(&sc->ui.lyr_vis)) {
        if (ux_editor_set_layer_visible(l->id, ui_checkbox_checked(&sc->ui.lyr_vis)))
            sc->self_commit = true;
    }
    if (ui_checkbox_event(&sc->ui.lyr_lock)) {
        if (ux_editor_set_layer_locked(l->id, ui_checkbox_checked(&sc->ui.lyr_lock)))
            sc->self_commit = true;
    }
    if (ui_checkbox_event(&sc->ui.lyr_print)) {
        if (ux_editor_set_layer_printable(l->id, ui_checkbox_checked(&sc->ui.lyr_print)))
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
    if (ui_menu_is_open(&sc->ui.lyr_slot)) ui_menu_close_popup();
    if (ui_color_is_open(&sc->ui.lvl_bg_tint)) ui_color_close_popup();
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
    if (ui_menu_is_open(&sc->ui.lyr_slot)) ui_menu_close_popup();
    if (ui_color_is_open(&sc->ui.lvl_bg_tint)) ui_color_close_popup();
    if (sc->cap_bg_scale || sc->cap_bg_tint || sc->cap_lyr_h) {
        ux_editor_coalesce_break();
        sc->cap_bg_scale = sc->cap_bg_tint = sc->cap_lyr_h = false;
    }
    sc->prev_foc_lvl_name = sc->prev_foc_lyr_name = false;
}

static void ux_scene_event(void *state)
{
    struct ux_scene *sc = state;
    sc->self_commit = false;

    if (sc->last_map_gen != ux_editor_map_gen() || sc->last_view_gen != ux_editor_view_gen())
        ux_scene_sync(sc, true);

    if (ui_cmd_poll(ux_cmd_scene_search)) {
        ui_input_focus(&sc->ui.filter);
        ui_input_select_all(&sc->ui.filter);
    }

    ux_scene_event_levels(sc);
    ux_scene_event_layers_actions(sc);
    ux_scene_event_layer_props(sc);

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
        const struct ui_color *c = &sc->ui.lvl_bg_tint;
        struct rect r = ui_color_swatch_rect(c);
        if (rect_is_nil(r)) return rect_nil();
        return (c->w.node != ui_node_nil)
            ? ui_node_clip_rect(&sc->ui.panel->layout, c->w.node, r)
            : r;
    }
    if (str_eq(elem, str_lit("color_popover")))
        return ui_color_is_open(&sc->ui.lvl_bg_tint) ? ui_color_popover_rect() : rect_nil();
    if (str_eq(elem, str_lit("menu")))
        return ui_menu_is_open(&sc->ui.lyr_slot) ? ui_menu_rect(0) : rect_nil();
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
