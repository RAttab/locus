/* levels.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// levels sync
// -----------------------------------------------------------------------------

static struct str ux_scene_uri_basename(struct str uri)
{
    for (size_t i = uri.len; i > 0; --i) {
        if (uri.str[i - 1] == '/' || uri.str[i - 1] == '\\')
            return str_drop_head(uri, i);
    }
    return uri;
}

static void ux_scene_sync_level_bg(struct ux_scene *sc, const struct map_level *active, size_t lvl_ix)
{
    struct ux_level_bg_preview prev = {0};
    bool picking = ux_editor_level_bg_preview(active->id, &prev);

    bool has_floor = false;
    asset_id aid = asset_id_nil;
    double scale = active->bg.scale;
    struct rgba tint = active->bg.tint;
    enum ux_asset_slot_mode mode = ux_asset_slot_idle;
    struct str name = str_lit("Transparent");
    struct str sub = str_lit("Click to pick floor");

    if (picking) {
        has_floor = prev.has_asset;
        aid = prev.asset_id;
        scale = prev.scale;
        tint = prev.tint;
        mode = ux_asset_slot_picking;
        if (prev.has_asset) {
            name = prev.name.len ? prev.name : ux_scene_uri_basename(prev.uri);
            sub = str_lit("Previewing\xe2\x80\xa6");
        }
        else {
            sub = str_lit("Select a floor\xe2\x80\xa6");
        }
    }
    else if (!strbuf_empty(&active->bg.asset.uri)) {
        has_floor = true;
        struct str uri = strbuf_str(&active->bg.asset.uri);
        aid = active->bg.asset.asset_id ? active->bg.asset.asset_id : assets_uri_id(uri);
        struct assets_db *db = ux_assets_db();
        struct assets_info info = {0};
        if (db && aid && assets_db_info(db, aid, &info) && info.name.len)
            name = info.name;
        else
            name = ux_scene_uri_basename(uri);
        sub = str_lit("Floor \xc2\xb7 Click to change");
    }

    auto ui = &sc->ui.lvl;
    ux_asset_slot_set(&ui->bg_pick, aid, name, sub, mode);
    ui_widget_disabled(&ui->bg_clear, !has_floor);
    ui_slider_set(&ui->bg_scale, scale);
    if (!ui_color_is_open(&ui->bg_tint))
        ui_color_set(&ui->bg_tint, tint);
    ui_checkbox_set_checked(&ui->blur_below, active->bg.blur_below);
    ui_widget_disabled(&ui->blur_below, lvl_ix == 0);

    ui_node_visible(&sc->ui.panel->layout, sc->node_bg_tex, has_floor);
    ui_node_visible(&sc->ui.panel->layout, sc->node_bg_trans, !has_floor);
}

static void ux_scene_sync_levels(struct ux_scene *sc, bool force_inputs)
{
    const struct map *m = ux_editor_map();
    if (!m) return;

    auto ui = &sc->ui.lvl;
    unit prev_off = ui->list.scroll.y.off;
    ui_list_clear(&ui->list);
    for (size_t vis = 0; vis < m->levels.len; ++vis) {
        size_t doc_ix = m->levels.len - 1U - vis;
        const struct map_level *lvl = &m->levels.v[doc_ix];
        bool textured = !strbuf_empty(&lvl->bg.asset.uri);
        struct strbuf *sb = ui_list_add_opts(&ui->list, lvl->id, (struct ui_list_add_opts) {
            .icon = textured ? icon_rect : icon_nil,
            .icon_right = (!textured && lvl->bg.blur_below) ? icon_layers : icon_nil,
        });
        strbuf_fmt(sb, "L%zu: %.*s", doc_ix + 1U, str_fmt(strbuf_str(&lvl->name)));
    }
    const struct map_level *active = map_active_level_c(m);
    bool lvl_changed = (!active || active->id != sc->last_lvl_id);
    if (lvl_changed && ui_focus_element() == &ui->name.w) {
        ui_focus_clear(&ui->name);
        sc->foc_lvl_id = map_id_nil;
    }

    if (lvl_changed) ui_scroll_to(&ui->list.scroll, 0, prev_off);
    if (m->active_level) (void) ui_list_select(&ui->list, m->active_level);
    if (!lvl_changed) ui_scroll_to(&ui->list.scroll, 0, prev_off);

    size_t lvl_ix = active ? map_level_index(m, active->id) : SIZE_MAX;

    ui_widget_disabled(&ui->add, m->levels.len >= map_max_levels);
    ui_widget_disabled(&ui->del, m->levels.len <= 1U);
    ui_widget_disabled(&ui->up, !active || lvl_ix + 1U >= m->levels.len);
    ui_widget_disabled(&ui->down, !active || lvl_ix == 0);

    if (!active) { sc->last_lvl_id = map_id_nil; return; }

    if (force_inputs || lvl_changed || ui_focus_element() != &ui->name.w)
        ui_input_set_end_str(&ui->name, strbuf_str(&active->name));

    ux_scene_sync_level_bg(sc, active, lvl_ix);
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

    struct str trimmed = ui_input_str(&sc->ui.lvl.name);
    if (ux_editor_rename_level(lvl->id, trimmed)) sc->self_commit = true;

    lvl = map_active_level_c(ux_editor_map());
    if (lvl) ui_input_set_end_str(&sc->ui.lvl.name, strbuf_str(&lvl->name));
}

static void ux_scene_event_levels_actions(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    const struct map_level *active = m ? map_active_level_c(m) : nullptr;
    if (!active) return;
    map_id lvl_id = active->id;
    auto ui = &sc->ui.lvl;

    if (ui_button_event(&ui->add)) {
        size_t ix = map_level_index(m, lvl_id);
        size_t at_ix = (ix == SIZE_MAX) ? m->levels.len : (ix + 1U);
        char buf[32] = {0};
        snprintf(buf, sizeof(buf), "Level %zu", m->levels.len + 1U);
        if (ux_editor_add_level(make_str_cstr(buf), at_ix)) sc->self_commit = true;
    }
    if (ui_button_event(&ui->up)) {
        m = ux_editor_map();
        size_t ix = m ? map_level_index(m, lvl_id) : SIZE_MAX;
        if (ix != SIZE_MAX && ix + 1U < m->levels.len && ux_editor_move_level(lvl_id, ix + 1U))
            sc->self_commit = true;
    }
    if (ui_button_event(&ui->down)) {
        m = ux_editor_map();
        size_t ix = m ? map_level_index(m, lvl_id) : SIZE_MAX;
        if (ix != SIZE_MAX && ix > 0 && ux_editor_move_level(lvl_id, ix - 1U))
            sc->self_commit = true;
    }
    if (ui_button_event(&ui->del) && ux_editor_del_level(lvl_id))
        sc->self_commit = true;

    uint64_t sel_lvl = ui_list_event(&ui->list);
    if (sel_lvl && ux_editor_set_active_level((map_id) sel_lvl))
        sc->self_commit = true;
}

static void ux_scene_event_levels(struct ux_scene *sc)
{
    const struct map *m = ux_editor_map();
    map_id cur_lvl = m ? m->active_level : map_id_nil;
    auto ui = &sc->ui.lvl;

    bool sub_name = ui_input_event(&ui->name);
    bool foc_name = (ui_focus_element() == &ui->name.w);
    if (sub_name || (sc->foc_lvl_id && !foc_name))
        ux_scene_commit_lvl_name(sc, sc->foc_lvl_id ? sc->foc_lvl_id : cur_lvl);
    sc->foc_lvl_id = foc_name ? cur_lvl : map_id_nil;

    ux_scene_event_levels_actions(sc);

    m = ux_editor_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;
    map_id lvl_id = lvl->id;

    if (ux_asset_slot_event(&ui->bg_pick)) {
        if (ux_editor_picking_level_bg() == lvl_id)
            ux_editor_cancel_level_bg_pick();
        else
            ux_editor_begin_level_bg_pick(lvl_id);
    }

    lvl = map_level_c(ux_editor_map(), lvl_id);
    if (lvl && ui_button_event(&ui->bg_clear)) {
        if (ux_editor_picking_level_bg() == lvl_id)
            ux_editor_cancel_level_bg_pick();
        lvl = map_level_c(ux_editor_map(), lvl_id);
        if (lvl && ux_editor_set_level_bg(lvl_id, str_nil(), 0, 0, 1.0, rgba_white(), lvl->bg.blur_below, 0))
            sc->self_commit = true;
    }

    lvl = map_level_c(ux_editor_map(), lvl_id);
    if (lvl && ui_slider_event(&ui->bg_scale)) {
        struct ux_level_bg_preview prev = {0};
        if (ux_editor_level_bg_preview(lvl_id, &prev)) {
            ux_editor_set_level_bg_preview_props(ui_slider_value(&ui->bg_scale), prev.tint);
        }
        else if (ux_editor_set_level_bg(
                lvl_id, strbuf_str(&lvl->bg.asset.uri),
                lvl->bg.asset.w, lvl->bg.asset.h,
                ui_slider_value(&ui->bg_scale), lvl->bg.tint,
                lvl->bg.blur_below, ux_scene_ckey_bg_scale))
        {
            sc->self_commit = true;
            if (ui_capture_any()) sc->was_capturing = true;
            else if (!ui->bg_scale.editing) ux_editor_coalesce_break();
        }
    }

    lvl = map_level_c(ux_editor_map(), lvl_id);
    if (lvl && ui_color_event(&ui->bg_tint)) {
        struct ux_level_bg_preview prev = {0};
        if (ux_editor_level_bg_preview(lvl_id, &prev)) {
            ux_editor_set_level_bg_preview_props(prev.scale, ui_color_value(&ui->bg_tint));
        }
        else if (ux_editor_set_level_bg(
                lvl_id, strbuf_str(&lvl->bg.asset.uri),
                lvl->bg.asset.w, lvl->bg.asset.h,
                lvl->bg.scale, ui_color_value(&ui->bg_tint),
                lvl->bg.blur_below, ux_scene_ckey_bg_tint))
        {
            sc->self_commit = true;
            if (ui_capture_any() || ui_color_is_open(&ui->bg_tint))
                sc->was_capturing = true;
            else
                ux_editor_coalesce_break();
        }
    }

    lvl = map_level_c(ux_editor_map(), lvl_id);
    if (lvl && ui_checkbox_event(&ui->blur_below) &&
        ux_editor_set_level_bg(
                lvl_id, strbuf_str(&lvl->bg.asset.uri),
                lvl->bg.asset.w, lvl->bg.asset.h,
                lvl->bg.scale, lvl->bg.tint,
                ui_checkbox_checked(&ui->blur_below), 0))
    {
        sc->self_commit = true;
    }
}
