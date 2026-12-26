/* levels.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// levels sync
// -----------------------------------------------------------------------------

static struct str panels_scene_uri_basename(struct str uri)
{
    for (size_t i = uri.len; i > 0; --i) {
        if (uri.str[i - 1] == '/' || uri.str[i - 1] == '\\')
            return str_drop_head(uri, i);
    }
    return uri;
}

static void panels_scene_sync_level_bg(
        struct panels_scene *sc, const struct map_level *active, size_t lvl_ix)
{
    struct session_pick_preview prev = {0};
    bool picking = session_pick_level_bg_preview(active->id, &prev);

    bool has_floor = false;
    asset_id aid = asset_id_nil;
    double scale = active->bg.scale;
    struct rgba tint = active->bg.tint;
    enum chrome_asset_slot_mode mode = chrome_asset_slot_idle;
    struct str name = str_lit("Transparent");
    struct str sub = str_lit("Click to pick floor");

    if (picking) {
        has_floor = prev.has_asset;
        aid = prev.asset_id;
        scale = prev.scale;
        tint = prev.tint;
        mode = chrome_asset_slot_picking;
        if (prev.has_asset) {
            name = prev.name.len ? prev.name : panels_scene_uri_basename(prev.uri);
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
        struct assets_db *db = session_assets_db();
        struct assets_info info = {0};
        if (db && aid && assets_db_info(db, aid, &info) && info.name.len)
            name = info.name;
        else
            name = panels_scene_uri_basename(uri);
        sub = str_lit("Floor \xc2\xb7 Click to change");
    }

    auto ui = &sc->ui.lvl;
    chrome_asset_slot_set(&ui->bg.pick, aid, name, sub, mode);
    ui_widget_disabled(&ui->bg.clear, !has_floor);
    ui_slider_set(&ui->bg.scale, scale);
    if (!ui_color_is_open(&ui->bg.tint))
        ui_color_set(&ui->bg.tint, tint);
    ui_checkbox_set_checked(&ui->bg.blur_below, active->bg.blur_below);
    ui_widget_disabled(&ui->bg.blur_below, lvl_ix == 0);

    ui_node_visible(&sc->ui.panel->layout, sc->bg_node.tex, has_floor);
    ui_node_visible(&sc->ui.panel->layout, sc->bg_node.trans, !has_floor);
}

static void panels_scene_sync_levels(struct panels_scene *sc)
{
    const struct map *m = session_map();
    if (!m) return;

    auto ui = &sc->ui.lvl;
    const struct map_level *active = map_active_level_c(m);
    bool lvl_changed = (!active || active->id != sc->last.lvl);
    if (lvl_changed && (ui_focus_element() == &ui->name.w || ui->name.was_focused)) {
        map_id target = sc->foc.lvl ? sc->foc.lvl : sc->last.lvl;
        if (target && map_level_c(m, target))
            (void) session_rename_level(target, ui_input_str(&ui->name));
        ui_widget_deactivate(&ui->name.w);
        sc->foc.lvl = map_id_nil;
        active = map_active_level_c(session_map());
    }

    ui_list_rebuild(&ui->list, m->active_level, !lvl_changed) {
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
    }

    size_t lvl_ix = active ? map_level_index(m, active->id) : SIZE_MAX;

    ui_widget_disabled(&ui->add, m->levels.len >= map_max_levels);
    ui_widget_disabled(&ui->del, m->levels.len <= 1U);
    ui_widget_disabled(&ui->up, !active || lvl_ix + 1U >= m->levels.len);
    ui_widget_disabled(&ui->down, !active || lvl_ix == 0);

    if (!active) { sc->last.lvl = map_id_nil; return; }

    (void) ui_input_sync(&ui->name, strbuf_str(&active->name));
    panels_scene_sync_level_bg(sc, active, lvl_ix);
    sc->last.lvl = active->id;
}


// -----------------------------------------------------------------------------
// levels events
// -----------------------------------------------------------------------------

static void panels_scene_poll_level_name(struct panels_scene *sc)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    struct ui_input *in = &sc->ui.lvl.name;
    if (ui_focus_element() == &in->w && !sc->foc.lvl)
        sc->foc.lvl = lvl->id;

    enum ui_input_ev ev = ui_input_poll(in);
    if (ev & (ui_input_ev_submitted | ui_input_ev_blurred)) {
        map_id target = sc->foc.lvl ? sc->foc.lvl : lvl->id;
        if (map_level_c(m, target))
            (void) session_rename_level(target, ui_input_str(in));
        sc->foc.lvl = (ui_focus_element() == &in->w) ? lvl->id : map_id_nil;
        lvl = map_active_level_c(session_map());
        if (lvl) ui_input_set_end_str(in, strbuf_str(&lvl->name));
    }
    else if (ev & ui_input_ev_cancelled) {
        sc->foc.lvl = map_id_nil;
        ui_input_set_end_str(in, strbuf_str(&lvl->name));
    }
    else if (ui_focus_element() != &in->w) {
        sc->foc.lvl = map_id_nil;
    }
}

static void panels_scene_event_levels_actions(struct panels_scene *sc)
{
    const struct map *m = session_map();
    const struct map_level *active = m ? map_active_level_c(m) : nullptr;
    if (!active) return;
    map_id lvl_id = active->id;
    auto ui = &sc->ui.lvl;

    bool add_click  = ui_button_event(&ui->add);
    bool up_click   = ui_button_event(&ui->up);
    bool down_click = ui_button_event(&ui->down);
    bool del_click  = ui_button_event(&ui->del);
    uint64_t sel_lvl = ui_list_event(&ui->list);
    struct ui_list_drop drop = {0};
    bool has_drop = ui_list_dropped(&ui->list, &drop);

    // Commit any pending blur on the current level name before changing active level.
    panels_scene_poll_level_name(sc);

    if (add_click) {
        size_t ix = map_level_index(m, lvl_id);
        size_t at_ix = (ix == SIZE_MAX) ? m->levels.len : (ix + 1U);
        char buf[32] = {0};
        snprintf(buf, sizeof(buf), "Level %zu", m->levels.len + 1U);
        (void) session_add_level(make_str_cstr(buf), at_ix);
    }
    if (up_click) {
        m = session_map();
        size_t ix = m ? map_level_index(m, lvl_id) : SIZE_MAX;
        if (ix != SIZE_MAX && ix + 1U < m->levels.len)
            (void) session_move_level(lvl_id, ix + 1U);
    }
    if (down_click) {
        m = session_map();
        size_t ix = m ? map_level_index(m, lvl_id) : SIZE_MAX;
        if (ix != SIZE_MAX && ix > 0)
            (void) session_move_level(lvl_id, ix - 1U);
    }
    if (del_click) (void) session_del_level(lvl_id);
    if (has_drop) {
        m = session_map();
        size_t src_ix = m ? map_level_index(m, (map_id) drop.src_user) : SIZE_MAX;
        size_t dst_ix = m ? map_level_index(m, (map_id) drop.dst_user) : SIZE_MAX;
        if (m && src_ix != SIZE_MAX && dst_ix != SIZE_MAX && src_ix != dst_ix) {
            size_t ins = (drop.pos == ui_list_drop_before) ? (dst_ix + 1U) : dst_ix;
            size_t to_ix = (src_ix < ins) ? (ins - 1U) : ins;
            if (to_ix != src_ix)
                (void) session_move_level((map_id) drop.src_user, to_ix);
        }
    }
    if (sel_lvl)   (void) session_set_active_level((map_id) sel_lvl);
}

static void panels_scene_event_levels(struct panels_scene *sc)
{
    panels_scene_poll_level_name(sc);
    panels_scene_event_levels_actions(sc);

    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;
    map_id lvl_id = lvl->id;
    auto ui = &sc->ui.lvl;

    if (chrome_asset_slot_event(&ui->bg.pick)) {
        if (session_picking_level_bg() == lvl_id) session_pick_cancel();
        else chrome_workspace_begin_level_bg_pick(lvl_id);
    }

    lvl = map_level_c(session_map(), lvl_id);
    if (lvl && ui_button_event(&ui->bg.clear)) {
        if (session_picking_level_bg() == lvl_id) session_pick_cancel();
        lvl = map_level_c(session_map(), lvl_id);
        if (lvl) {
            (void) session_set_level_bg(
                    lvl_id, str_nil(), 0, 0, 1.0, rgba_white(), lvl->bg.blur_below, 0);
        }
    }

    lvl = map_level_c(session_map(), lvl_id);
    enum ui_slider_ev sev = lvl ? ui_slider_poll(&ui->bg.scale) : ui_slider_ev_none;
    if (lvl && (sev & ui_slider_ev_changed)) {
        struct session_pick_preview prev = {0};
        if (session_pick_level_bg_preview(lvl_id, &prev)) {
            session_pick_set_level_bg_props(ui_slider_value(&ui->bg.scale), prev.tint);
        }
        else {
            (void) session_set_level_bg(
                    lvl_id, strbuf_str(&lvl->bg.asset.uri),
                    lvl->bg.asset.w, lvl->bg.asset.h,
                    ui_slider_value(&ui->bg.scale), lvl->bg.tint,
                    lvl->bg.blur_below, panels_scene_ckey_bg_scale);
        }
    }
    if (sev & ui_slider_ev_done) session_coalesce_break();

    lvl = map_level_c(session_map(), lvl_id);
    enum ui_color_ev cev = lvl ? ui_color_poll(&ui->bg.tint) : ui_color_ev_none;
    if (lvl && (cev & ui_color_ev_changed)) {
        struct session_pick_preview prev = {0};
        if (session_pick_level_bg_preview(lvl_id, &prev)) {
            session_pick_set_level_bg_props(prev.scale, ui_color_value(&ui->bg.tint));
        }
        else {
            (void) session_set_level_bg(
                    lvl_id, strbuf_str(&lvl->bg.asset.uri),
                    lvl->bg.asset.w, lvl->bg.asset.h,
                    lvl->bg.scale, ui_color_value(&ui->bg.tint),
                    lvl->bg.blur_below, panels_scene_ckey_bg_tint);
        }
    }
    if (cev & ui_color_ev_done) session_coalesce_break();

    lvl = map_level_c(session_map(), lvl_id);
    if (lvl && ui_checkbox_event(&ui->bg.blur_below)) {
        (void) session_set_level_bg(
                lvl_id, strbuf_str(&lvl->bg.asset.uri),
                lvl->bg.asset.w, lvl->bg.asset.h,
                lvl->bg.scale, lvl->bg.tint,
                ui_checkbox_checked(&ui->bg.blur_below), 0);
    }
}
