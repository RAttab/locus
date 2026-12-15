/* levels.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// levels sync
// -----------------------------------------------------------------------------

static void ux_scene_sync_levels(struct ux_scene *sc, bool force_inputs)
{
    const struct map *m = ux_editor_map();
    if (!m) return;

    unit prev_off = sc->ui.levels.scroll.y.off;
    ui_list_clear(&sc->ui.levels);
    for (size_t vis = 0; vis < m->levels.len; ++vis) {
        size_t doc_ix = m->levels.len - 1U - vis;
        const struct map_level *lvl = &m->levels.v[doc_ix];
        bool textured = !strbuf_empty(&lvl->bg.asset.uri);
        struct strbuf *sb = ui_list_add_opts(&sc->ui.levels, lvl->id, (struct ui_list_add_opts) {
            .icon = textured ? icon_rect : icon_nil,
            .icon_right = (!textured && lvl->bg.blur_below) ? icon_layers : icon_nil,
        });
        strbuf_fmt(sb, "L%zu: %.*s", doc_ix + 1U, str_fmt(strbuf_str(&lvl->name)));
    }
    const struct map_level *active = map_active_level_c(m);
    bool lvl_changed = (!active || active->id != sc->last_lvl_id);
    if (lvl_changed && ui_focus_element() == &sc->ui.lvl_name.w) {
        ui_focus_clear(&sc->ui.lvl_name);
        sc->foc_lvl_id = map_id_nil;
    }

    if (lvl_changed) ui_scroll_to(&sc->ui.levels.scroll, 0, prev_off);
    if (m->active_level) (void) ui_list_select(&sc->ui.levels, m->active_level);
    if (!lvl_changed) ui_scroll_to(&sc->ui.levels.scroll, 0, prev_off);

    size_t lvl_ix = active ? map_level_index(m, active->id) : SIZE_MAX;

    ui_widget_disabled(&sc->ui.lvl_add, m->levels.len >= map_max_levels);
    ui_widget_disabled(&sc->ui.lvl_del, m->levels.len <= 1U);
    ui_widget_disabled(&sc->ui.lvl_up, !active || lvl_ix + 1U >= m->levels.len);
    ui_widget_disabled(&sc->ui.lvl_down, !active || lvl_ix == 0);

    if (!active) { sc->last_lvl_id = map_id_nil; return; }

    if (force_inputs || lvl_changed || ui_focus_element() != &sc->ui.lvl_name.w)
        ui_input_set_end_str(&sc->ui.lvl_name, strbuf_str(&active->name));

    bool textured = !strbuf_empty(&active->bg.asset.uri);
    ui_button_set_checked(&sc->ui.lvl_bg_pick, ux_editor_picking_level_bg() == active->id);
    ui_widget_disabled(&sc->ui.lvl_bg_clear, !textured);
    ui_slider_set(&sc->ui.lvl_bg_scale, active->bg.scale);
    if (!ui_color_is_open(&sc->ui.lvl_bg_tint))
        ui_color_set(&sc->ui.lvl_bg_tint, active->bg.tint);
    ui_checkbox_set_checked(&sc->ui.lvl_blur_below, active->bg.blur_below);
    ui_widget_disabled(&sc->ui.lvl_blur_below, lvl_ix == 0);

    ui_node_visible(&sc->ui.panel->layout, sc->node_bg_tex, textured);
    ui_node_visible(&sc->ui.panel->layout, sc->node_bg_trans, !textured);
    sc->last_lvl_id = active->id;
}


// -----------------------------------------------------------------------------
// levels events
// -----------------------------------------------------------------------------

static void ux_scene_commit_lvl_name(struct ux_scene *sc, map_id level_id)
{
    const struct map *m = ux_editor_map();
    const struct map_level *lvl = (m && level_id) ? map_level_c(m, level_id) : nullptr;
    if (!lvl) return;

    struct str trimmed = ui_input_str(&sc->ui.lvl_name);
    if (ux_editor_rename_level(lvl->id, trimmed)) sc->self_commit = true;

    lvl = map_active_level_c(ux_editor_map());
    if (lvl) ui_input_set_end_str(&sc->ui.lvl_name, strbuf_str(&lvl->name));
}

static void ux_scene_event_levels_actions(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    const struct map_level *active = m ? map_active_level_c(m) : nullptr;
    if (!active) return;
    map_id lvl_id = active->id;

    if (ui_button_event(&sc->ui.lvl_add)) {
        size_t ix = map_level_index(m, lvl_id);
        size_t at_ix = (ix == SIZE_MAX) ? m->levels.len : (ix + 1U);
        char buf[32] = {0};
        snprintf(buf, sizeof(buf), "Level %zu", m->levels.len + 1U);
        if (ux_editor_add_level(make_str_cstr(buf), at_ix)) sc->self_commit = true;
    }
    if (ui_button_event(&sc->ui.lvl_up)) {
        m = ux_editor_map();
        size_t ix = m ? map_level_index(m, lvl_id) : SIZE_MAX;
        if (ix != SIZE_MAX && ix + 1U < m->levels.len && ux_editor_move_level(lvl_id, ix + 1U))
            sc->self_commit = true;
    }
    if (ui_button_event(&sc->ui.lvl_down)) {
        m = ux_editor_map();
        size_t ix = m ? map_level_index(m, lvl_id) : SIZE_MAX;
        if (ix != SIZE_MAX && ix > 0 && ux_editor_move_level(lvl_id, ix - 1U))
            sc->self_commit = true;
    }
    if (ui_button_event(&sc->ui.lvl_del) && ux_editor_del_level(lvl_id))
        sc->self_commit = true;

    uint64_t sel_lvl = ui_list_event(&sc->ui.levels);
    if (sel_lvl && ux_editor_set_active_level((map_id) sel_lvl))
        sc->self_commit = true;
}

static void ux_scene_event_levels(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    map_id cur_lvl = m ? m->active_level : map_id_nil;

    bool sub_name = ui_input_event(&sc->ui.lvl_name);
    bool foc_name = (ui_focus_element() == &sc->ui.lvl_name.w);
    if (sub_name || (sc->foc_lvl_id && !foc_name))
        ux_scene_commit_lvl_name(sc, sc->foc_lvl_id ? sc->foc_lvl_id : cur_lvl);
    sc->foc_lvl_id = foc_name ? cur_lvl : map_id_nil;

    ux_scene_event_levels_actions(sc);

    m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;
    map_id lvl_id = lvl->id;

    if (ui_button_event(&sc->ui.lvl_bg_pick)) {
        if (ux_editor_picking_level_bg() == lvl_id || !ui_button_checked(&sc->ui.lvl_bg_pick))
            ux_editor_cancel_level_bg_pick();
        else
            ux_editor_begin_level_bg_pick(lvl_id);
    }

    lvl = map_level_c(ux_editor_map(), lvl_id);
    if (lvl && ui_button_event(&sc->ui.lvl_bg_clear) &&
        ux_editor_set_level_bg(lvl_id, str_nil(), 0, 0, 1.0, rgba_white(), lvl->bg.blur_below, 0))
    {
        sc->self_commit = true;
    }

    lvl = map_level_c(ux_editor_map(), lvl_id);
    if (lvl && ui_slider_event(&sc->ui.lvl_bg_scale) &&
        ux_editor_set_level_bg(
                lvl_id, strbuf_str(&lvl->bg.asset.uri),
                lvl->bg.asset.w, lvl->bg.asset.h,
                ui_slider_value(&sc->ui.lvl_bg_scale), lvl->bg.tint,
                lvl->bg.blur_below, ux_scene_ckey_bg_scale))
    {
        sc->self_commit = true;
        if (ui_capture_any()) sc->was_capturing = true;
        else if (!sc->ui.lvl_bg_scale.editing) ux_editor_coalesce_break();
    }

    lvl = map_level_c(ux_editor_map(), lvl_id);
    if (lvl && ui_color_event(&sc->ui.lvl_bg_tint) &&
        ux_editor_set_level_bg(
                lvl_id, strbuf_str(&lvl->bg.asset.uri),
                lvl->bg.asset.w, lvl->bg.asset.h,
                lvl->bg.scale, ui_color_value(&sc->ui.lvl_bg_tint),
                lvl->bg.blur_below, ux_scene_ckey_bg_tint))
    {
        sc->self_commit = true;
        if (ui_capture_any() || ui_color_is_open(&sc->ui.lvl_bg_tint))
            sc->was_capturing = true;
    }

    lvl = map_level_c(ux_editor_map(), lvl_id);
    if (lvl && ui_checkbox_event(&sc->ui.lvl_blur_below) &&
        ux_editor_set_level_bg(
                lvl_id, strbuf_str(&lvl->bg.asset.uri),
                lvl->bg.asset.w, lvl->bg.asset.h,
                lvl->bg.scale, lvl->bg.tint,
                ui_checkbox_checked(&sc->ui.lvl_blur_below), 0))
    {
        sc->self_commit = true;
    }
}
