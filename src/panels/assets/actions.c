/* actions.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// asset actions, context menu, & tags modal
// -----------------------------------------------------------------------------

constexpr unit panels_assets_tags_w = 360;
constexpr unit panels_assets_tags_h = 154;
constexpr unit panels_assets_tags_min_w = 280;
constexpr unit panels_assets_tags_min_h = 136;

static void panels_assets_run_query(struct panels_assets *);
static void panels_assets_pick_restore_sel(struct panels_assets *);

static asset_id panels_assets_selected(const struct panels_assets *ax)
{
    if (!session_assets_db()) return asset_id_nil;
    asset_id id = ui_tile_grid_selected(&ax->ui.grid);
    if (!id || assets_db_result_pos(&ax->res, id) == SIZE_MAX) return asset_id_nil;
    return id;
}

static void panels_assets_toggle_favorite(struct panels_assets *ax, asset_id id)
{
    if (!id) return;
    struct assets_db *db = session_assets_db();
    (void) assets_db_toggle_favorite(db, id);
    ax->last_gen = assets_db_gen(db);
    ax->dirty.query = true;
}

static void panels_assets_close_popups(struct panels_assets *ax)
{
    if (ui_menu_is_open(ax) || ui_menu_is_open(&ax->ui.libs.kind_dd))
        ui_menu_close_popup();
    ui_modal_close(&ax->ui.tags.modal);
    if (ax->ui.del_prefab.dlg) ui_dialog_close(ax->ui.del_prefab.dlg);
    panels_assets_libs_close(ax);
    panels_assets_preview_reset(ax);
}

static void panels_assets_drop_blocking_tags(struct panels_assets *ax, asset_id target)
{
    if (!ax->filter.tags.active.len) return;
    struct assets_db *db = session_assets_db();
    for (size_t i = 0; i < ax->filter.tags.active.len; ++i) {
        if (assets_db_has_tag(db, target, strbuf_str(&ax->filter.tags.active.v[i])))
            return;
    }
    panels_assets_filter_clear_active(ax, &ax->filter.tags, &ax->ui.filter.tags, false);
}

static void panels_assets_jump_to(struct panels_assets *ax, asset_id target)
{
    if (!target) return;
    if (ui_tile_grid_select(&ax->ui.grid, target)) return;

    struct assets_info info = {0};
    if (!assets_db_info(session_assets_db(), target, &info)) return;
    if (ax->query_opts.kind_mask && !(ax->query_opts.kind_mask & asset_kind_bit(info.kind)))
        return;

    if (!strbuf_empty(&ax->ui.search.input.buf)) {
        ui_input_clear(&ax->ui.search.input);
        ax->dirty.ui_cfg = true;
    }
    if (ax->query_opts.kind != asset_kind_nil && ax->query_opts.kind != info.kind) {
        ax->query_opts.kind = panels_assets_kind_allowed(ax->query_opts.kind_mask, asset_kind_nil)
            ? asset_kind_nil
            : info.kind;
        ax->dirty.ui_cfg = true;
    }
    if (ax->filter.packs.active.len
     && panels_assets_filter_find_active(&ax->filter.packs, info.pack.id) == SIZE_MAX)
        panels_assets_filter_clear_active(ax, &ax->filter.packs, &ax->ui.filter.packs, false);
    if (ax->filter.tags.active.len)
        panels_assets_drop_blocking_tags(ax, target);
    if (ax->query_opts.favorites_only && !info.favorite) {
        ax->query_opts.favorites_only = false;
        ax->dirty.ui_cfg = true;
    }
    if (ax->query_opts.colorable_only && !(info.flags & asset_flag_colorable)) {
        ax->query_opts.colorable_only = false;
        ax->dirty.ui_cfg = true;
    }

    panels_assets_sync_filter_widgets(ax);
    panels_assets_run_query(ax);
    (void) ui_tile_grid_select(&ax->ui.grid, target);
}

static void panels_assets_open_tags_modal(struct panels_assets *ax, asset_id target)
{
    struct assets_db *db = session_assets_db();
    struct assets_info info = {0};
    if (!target || !assets_db_info(db, target, &info)) return;

    ax->tags.target = target;
    strbuf_setf(ui_set(&ax->ui.tags.asset_lbl), "Asset: %.*s", str_fmt(info.name));

    locus_cleanup(strbuf_free) struct strbuf joined = {0};
    size_t n = assets_db_user_tags(db, target, nullptr, 0);
    if (n) {
        locus_cleanup(arr_cleanup) str_arr tags = {0};
        arr_resize(&tags, n);
        size_t got = assets_db_user_tags(db, target, tags.v, n);
        for (size_t i = 0; i < locus_min(got, n); ++i) {
            if (!strbuf_empty(&joined)) strbuf_append(&joined, str_lit(", "));
            strbuf_append(&joined, tags.v[i]);
        }
    }
    ui_input_set_str(&ax->ui.tags.input, strbuf_str(&joined));

    panels_assets_preview_reset(ax);
    if (ui_modal_open(&ax->ui.tags.modal))
        ui_input_focus(&ax->ui.tags.input);
}

static void panels_assets_save_tags(struct panels_assets *ax)
{
    locus_cleanup(arr_cleanup) str_arr parsed = {0};
    struct str it = strbuf_str(&ax->ui.tags.input.buf);
    struct str raw = {0};
    while (str_next_token(&it, ',', &raw))
        arr_push(&parsed, raw);

    struct assets_db *db = session_assets_db();
    (void) assets_db_set_user_tags(db, ax->tags.target, parsed.v, parsed.len);
    ax->last_gen = assets_db_gen(db);
    ax->dirty.query = true;
    ax->dirty.packs = true;
    ui_modal_close(&ax->ui.tags.modal);
}

static void panels_assets_tags_modal_event(struct ui_modal *m)
{
    struct panels_assets *ax = chrome_state(chrome_view_assets);
    assert(&ax->ui.tags.modal == m);

    (void) panels_assets_poll_db(ax);
    if (ui_button_event(&ax->ui.tags.cancel)) {
        ui_modal_close(m);
        return;
    }

    bool submit = ui_input_event(&ax->ui.tags.input);
    if (submit || ui_button_event(&ax->ui.tags.save))
        panels_assets_save_tags(ax);
}

static const struct ui_modal_ops panels_assets_tags_modal_ops = {
    .event = panels_assets_tags_modal_event,
};

static void panels_assets_tags_init(struct panels_assets *ax)
{
    ax->ui.tags.modal = ui_modal(
            .title = "Edit Custom Tags",
            .id = "tags_modal",
            .size = make_dim(panels_assets_tags_w, panels_assets_tags_h),
            .min_size = make_dim(panels_assets_tags_min_w, panels_assets_tags_min_h),
            .closable = true,
            .ops = &panels_assets_tags_modal_ops);
    ax->ui.tags.asset_lbl = ui_label(
            .str = ui_str_buf_new(64), .variant = ui_label_small, .id = "tags_asset");
    ax->ui.tags.input = ui_input(
            .placeholder = "comma, separated, tags", .id = "tags_input");
    ax->ui.tags.cancel = ui_button(.text = "Cancel", .id = "tags_cancel");
    ax->ui.tags.save = ui_button(.text = "Save", .variant = ui_btn_primary, .id = "tags_ok");

    ui_layout_build(ui_modal_panel(&ax->ui.tags.modal)) {
        ui_col(.gap = ui_gap_md, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_item(&ax->ui.tags.asset_lbl, .w = ui_grow(1));
            ui_item(&ax->ui.tags.input, .w = ui_grow(1));
            ui_spacer();
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_spacer();
                ui_item(&ax->ui.tags.cancel);
                ui_item(&ax->ui.tags.save);
            }
        }
    }
}

static void panels_assets_open_menu(struct panels_assets *ax, asset_id id)
{
    struct assets_db *db = session_assets_db();
    struct assets_info info = {0};
    if (!id || !assets_db_info(db, id, &info)) return;

    ax->menu.asset = id;
    ax->menu.links.len = 0;

    ui_menu_begin(ax->ui.panel, ax, ev_mouse_pos());
    ui_menu_cmd(chrome_cmd_assets_favorite, .checked = info.favorite);
    ui_menu_item(panels_assets_menu_tags, .text = "Edit Custom Tags...", .icon = icon_tag);

    struct assets_link links[panels_assets_link_cap] = {0};
    size_t n_links = assets_db_links(db, id, links, array_len(links));
    size_t show_links = locus_min(n_links, array_len(links));
    if (show_links > 0) {
        locus_cleanup(strbuf_free) struct strbuf lbl = {0};
        bool sep_added = false;
        for (size_t i = 0; i < show_links; ++i) {
            struct assets_info tinfo = {0};
            if (!assets_db_info(db, links[i].target, &tinfo)) continue;
            if (!ax->query_opts.include_wall_ends && (tinfo.flags & asset_flag_wall_end))
                continue;
            if (ax->query_opts.kind_mask && !(ax->query_opts.kind_mask & asset_kind_bit(tinfo.kind)))
                continue;

            if (!sep_added) { ui_menu_sep(); sep_added = true; }
            strbuf_setf(&lbl, "Jump to %.*s", str_fmt(tinfo.name));
            ax->menu.links.v[ax->menu.links.len] = links[i].target;
            ui_menu_item(panels_assets_menu_link_base + ax->menu.links.len,
                    .str = strbuf_str(&lbl), .icon = icon_link);
            ax->menu.links.len++;
        }
    }

    if (info.kind == asset_kind_prefab) {
        ui_menu_sep();
        ui_menu_item(panels_assets_menu_delete_prefab,
                .text = "Delete Prefab...", .icon = icon_trash, .danger = true);
    }

    ui_menu_open();
}

static void panels_assets_del_prefab_init(struct panels_assets *ax)
{
    ax->ui.del_prefab.dlg = ui_dialog_alloc_danger(
            "Delete Prefab", "Permanently delete this prefab from disk?", "Delete");
}

static void panels_assets_open_del_prefab(struct panels_assets *ax, asset_id target)
{
    struct assets_db *db = session_assets_db();
    struct assets_info info = {0};
    if (!target || !db || !assets_db_info(db, target, &info) || info.kind != asset_kind_prefab)
        return;

    ax->del_prefab.target = target;
    strbuf_setf(ui_set(&ax->ui.del_prefab.dlg->msg),
            "Permanently delete \"%.*s\" from disk?", str_fmt(info.name));
    panels_assets_preview_reset(ax);
    ui_dialog_open(ax->ui.del_prefab.dlg);
}

static void panels_assets_poll_del_prefab(struct panels_assets *ax)
{
    if (!ax->ui.del_prefab.dlg) return;
    enum ui_dialog_res res = ui_dialog_event(ax->ui.del_prefab.dlg);
    if (res == ui_dialog_none) return;

    if (res == ui_dialog_ok && ax->del_prefab.target) {
        struct assets_db *db = session_assets_db();
        struct assets_info info = {0};
        locus_cleanup(strbuf_free) struct strbuf name = {0};
        if (db && assets_db_info(db, ax->del_prefab.target, &info))
            strbuf_set(&name, info.name);
        if (db && assets_db_delete_prefab(db, ax->del_prefab.target)) {
            ax->last_gen = assets_db_gen(db);
            ax->dirty.query = true;
            ax->dirty.packs = true;
            if (session_selected_asset() == ax->del_prefab.target)
                session_set_selected_asset(asset_id_nil);
            if (!strbuf_empty(&name))
                chrome_log(st_info, "Deleted prefab %.*s", str_fmt(strbuf_str(&name)));
            else
                chrome_log(st_info, "Deleted prefab");
        }
        else {
            if (!strbuf_empty(&name))
                chrome_log(st_error, "Failed to delete prefab %.*s", str_fmt(strbuf_str(&name)));
            else
                chrome_log(st_error, "Failed to delete prefab");
        }
    }
    ax->del_prefab.target = asset_id_nil;
}

static void panels_assets_poll_menu(struct panels_assets *ax)
{
    uint64_t picked = ui_menu_poll(ax);
    if (!picked) return;

    asset_id target = ax->menu.asset;
    if (picked == chrome_cmd_assets_favorite) {
        panels_assets_toggle_favorite(ax, target);
    }
    else if (picked == panels_assets_menu_tags) {
        panels_assets_open_tags_modal(ax, target);
    }
    else if (picked == panels_assets_menu_delete_prefab) {
        panels_assets_open_del_prefab(ax, target);
    }
    else if (picked >= panels_assets_menu_link_base &&
             picked < panels_assets_menu_link_base + ax->menu.links.len) {
        panels_assets_jump_to(ax, ax->menu.links.v[picked - panels_assets_menu_link_base]);
    }
}

static void panels_assets_toggle_object_stamp_set(asset_id id)
{
    struct assets_db *db = session_assets_db();
    struct assets_info info = {0};
    if (!db || !id || !assets_db_info(db, id, &info)) return;

    if (info.kind != asset_kind_object) {
        session_stamp_set_clear();
        session_set_selected_asset(id);
        return;
    }

    size_t set_len = 0;
    (void) session_stamp_set_ids(&set_len);
    if (set_len == 0) {
        asset_id cur = session_selected_asset();
        struct assets_info cur_info = {0};
        if (cur && cur != id &&
            assets_db_info(db, cur, &cur_info) &&
            cur_info.kind == asset_kind_object)
        {
            (void) session_stamp_set_toggle(cur);
        }
    }
    (void) session_stamp_set_toggle(id);
}

static void panels_assets_handle_grid_click(
        struct panels_assets *ax, asset_id id, bool clicked, bool activated)
{
    enum session_pick_kind pkind = session_pick_kind();
    bool multi_pick = ax->pick.active &&
        (pkind == session_pick_scatter_palette || pkind == session_pick_stamp_set);

    if (activated) {
        if (!id) return;
        if (multi_pick) {
            (void) session_pick_toggle_asset(id);
        }
        else if (ax->pick.active) {
            if (session_pick_preview_asset(id))
                (void) session_pick_apply();
            else
                panels_assets_pick_restore_sel(ax);
        }
        else if (session_tool() == session_tool_object &&
                 ev_mods_has(ev_mods(), ev_mods_ctrl))
        {
            panels_assets_toggle_object_stamp_set(id);
        }
        else {
            if (session_tool() == session_tool_object) session_stamp_set_clear();
            session_set_selected_asset(id);
        }
        return;
    }

    if (ax->pick.active) {
        if (multi_pick) {
            if (clicked) (void) session_pick_toggle_asset(id);
        }
        else if (!session_pick_preview_asset(id)) {
            panels_assets_pick_restore_sel(ax);
        }
        return;
    }

    if (session_tool() == session_tool_object && id) {
        if (clicked && ev_mods_has(ev_mods(), ev_mods_ctrl))
            panels_assets_toggle_object_stamp_set(id);
        else {
            session_stamp_set_clear();
            session_set_selected_asset(id);
        }
        return;
    }

    session_set_selected_asset(id);
}
