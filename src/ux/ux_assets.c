/* ux_assets.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_assets_free(void *);
static void ux_assets_show(void *);
static void ux_assets_hide(void *);
static void ux_assets_event(void *);
static void ux_assets_render(void *, struct rect area);
static struct rect ux_assets_elem(void *, struct str elem);
static void ux_assets_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// helpers & grid provider
// -----------------------------------------------------------------------------

static enum icon_id ux_assets_kind_icon(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_object: { return icon_stamp; }
    case asset_kind_floor:  { return icon_rect; }
    case asset_kind_path:   { return icon_curve; }
    case asset_kind_wall:   { return icon_wall; }
    case asset_kind_portal: { return icon_door; }
    case asset_kind_light:  { return icon_light; }
    default:                { return icon_assets; }
    }
}

static bool ux_assets_tile_at(void *ctx, size_t index, struct ui_tile *out)
{
    struct ux_assets *ax = ctx;
    asset_id id = assets_db_result_id(&ax->res, index);
    if (!id) return false;

    struct assets_info info = {0};
    if (!assets_db_info(ax->db, id, &info)) return false;

    struct assets_tex tex = assets_db_thumb_get(ax->db, id, ax->viewport_gen);
    *out = (struct ui_tile) {
        .id = id,
        .label = info.name,
        .tex = tex.tex,
        .uv = tex.uv,
        .src_w = info.w,
        .src_h = info.h,
        .checker = true,
        .placeholder = ux_assets_kind_icon(info.kind),
    };

    size_t b = 0;
    if (info.favorite)
        out->badges[b++] = (struct ui_tile_badge) { icon_star, icon_style_filled, ui_st.primary.bg };
    if (info.flags & asset_flag_colorable)
        out->badges[b++] = (struct ui_tile_badge) { icon_palette, icon_style_outline, ui_st.accent.fg };
    if (assets_db_links(ax->db, id, nullptr, 0) > 0)
        out->badges[b++] = (struct ui_tile_badge) { icon_link, icon_style_outline, ui_st.fg.strong };

    return true;
}

static size_t ux_assets_index_of(void *ctx, uint64_t id)
{
    const struct ux_assets *ax = ctx;
    return assets_db_result_pos(&ax->res, (asset_id) id);
}

static void ux_assets_bump_vgen(struct ux_assets *ax)
{
    ax->viewport_gen++;
    if (!ax->viewport_gen) ax->viewport_gen = 1U;
}

static void ux_assets_rescan(struct ux_assets *ax)
{
    assets_db_scan_async(ax->db);
    ux_log(st_info, "assets rescan started");
}

static bool ux_assets_poll_db(struct ux_assets *ax)
{
    bool swapped = assets_db_poll(ax->db);
    uint32_t gen = assets_db_gen(ax->db);
    if (swapped || gen != ax->last_gen) {
        ax->last_gen = gen;
        ax->query_dirty = true;
        ax->packs_dirty = true;
        return true;
    }
    return false;
}

static void ux_assets_sync_filter_widgets(struct ux_assets *ax)
{
    for (size_t i = 0; i < array_len(ax->ui.kinds); ++i) {
        ui_button_set_checked(
                &ax->ui.kinds[i], ux_assets_kind_btns[i].kind == ax->query_opts.kind);
    }
    ui_button_set_checked(&ax->ui.fav_only, ax->query_opts.favorites_only);
    ui_button_set_checked(&ax->ui.color_only, ax->query_opts.colorable_only);
}

static void ux_assets_sync_packs(struct ux_assets *ax)
{
    ui_dropdown_clear(&ax->ui.pack_dd);
    for (size_t i = 0; i < ax->pack_ids.len; ++i) strbuf_free(&ax->pack_ids.v[i]);
    arr_clear(&ax->pack_ids);

    ui_dropdown_add(&ax->ui.pack_dd, (struct ui_dropdown_item) {
        .id = 1,
        .text = "All Packs",
    });

    uint64_t sel_id = 1;
    size_t n_packs = assets_db_pack_count(ax->db);
    for (size_t i = 0; i < n_packs; ++i) {
        struct assets_pack_info p = {0};
        if (!assets_db_pack_at(ax->db, i, &p) || p.disabled) continue;

        arr_push(&ax->pack_ids, strbuf_from(p.pack_id));
        uint64_t item_id = (uint64_t) (ax->pack_ids.len + 1U);
        struct str label = p.name.len ? p.name : p.pack_id;

        char buf[128] = {0};
        snprintf(buf, sizeof(buf), "%.*s", str_fmt_n(label, sizeof(buf) - 1));
        ui_dropdown_add(&ax->ui.pack_dd, (struct ui_dropdown_item) {
            .id = item_id,
            .text = buf,
        });

        if (str_eq(p.pack_id, strbuf_str(&ax->pack_filter))) sel_id = item_id;
    }

    if (sel_id == 1 && !strbuf_empty(&ax->pack_filter)) {
        strbuf_clear(&ax->pack_filter);
        ax->query_opts.pack_id = str_nil();
        ax->query_dirty = true;
    }
    (void) ui_dropdown_select(&ax->ui.pack_dd, sel_id);
    ax->packs_dirty = false;
}

static void ux_assets_run_query(struct ux_assets *ax)
{
    ax->query_opts.text = strbuf_str(&ax->ui.search.buf);
    ax->query_opts.pack_id = strbuf_str(&ax->pack_filter);
    assets_query(ax->db, ax->query_opts, &ax->res);
    strbuf_set(&ax->search_last, ax->query_opts.text);

    size_t shown = assets_db_result_count(&ax->res);
    ui_tile_grid_set_count(&ax->ui.grid, shown);
    strbuf_setf(ui_set(&ax->ui.summary), "%zu / %u assets", shown, ax->res.total_active);

    ax->query_dirty = false;
    ux_assets_bump_vgen(ax);
}

static void ux_assets_update_progress(struct ux_assets *ax)
{
    struct assets_progress p = assets_db_progress(ax->db);
    bool scanning = (p.state == assets_scan_running);

    ui_node_visible(&ax->ui.panel->layout, ax->scan_row, scanning);

    if (scanning) {
        if (p.sources_total > 0) {
            ui_progress_set_indeterminate(&ax->ui.scan_prog, false);
            ui_progress_set(&ax->ui.scan_prog, (float) p.sources_done / (float) p.sources_total);
            strbuf_setf(ui_set(&ax->ui.scan_lbl), "Scanning %u/%u\xe2\x80\xa6",
                    p.sources_done, p.sources_total);
        }
        else {
            ui_progress_set_indeterminate(&ax->ui.scan_prog, true);
            strbuf_setf(ui_set(&ax->ui.scan_lbl), "Scanning %u\xe2\x80\xa6", p.assets_done);
        }
    }

    float thumb_frac = (p.thumbs_total > 0)
        ? (float) p.thumbs_done / (float) p.thumbs_total
        : -1.0f;
    ui_tile_grid_set_progress(&ax->ui.grid, thumb_frac);
}

static void ux_assets_sync_tile_size(struct ux_assets *ax)
{
    unit cfg_sz = assets_db_cfg(ax->db)->tile_size;
    unit sz = (cfg_sz >= ux_assets_tile_min && cfg_sz <= ux_assets_tile_max)
        ? cfg_sz
        : ux_assets_tile_default;
    ui_slider_set(&ax->ui.tile_sz, (double) sz);
    ui_tile_grid_set_tile_size(&ax->ui.grid, sz);
}

static void ux_assets_refresh(struct ux_assets *ax)
{
    ax->last_gen = assets_db_gen(ax->db);
    ux_assets_sync_filter_widgets(ax);
    ux_assets_sync_packs(ax);
    ux_assets_run_query(ax);
    ux_assets_update_progress(ax);
}


// -----------------------------------------------------------------------------
// actions, context menu, & tags modal
// -----------------------------------------------------------------------------

static void ux_assets_toggle_favorite(struct ux_assets *ax, asset_id id)
{
    if (!id) return;
    (void) assets_db_toggle_favorite(ax->db, id);
    ax->last_gen = assets_db_gen(ax->db);
    ax->query_dirty = true;
}

static void ux_assets_copy_uri(struct ux_assets *ax, asset_id id)
{
    if (!id) return;
    struct assets_info info = {0};
    if (!assets_db_info(ax->db, id, &info) || !info.uri.len) return;
    ui_clipboard_copy(info.uri.str, info.uri.len);
    ux_log(st_info, "assets copied %.*s", str_fmt(info.uri));
}

static void ux_assets_jump_to(struct ux_assets *ax, asset_id target)
{
    if (!target) return;
    if (ui_tile_grid_select(&ax->ui.grid, target)) return;

    struct assets_info info = {0};
    if (!assets_db_info(ax->db, target, &info)) return;

    if (!strbuf_empty(&ax->ui.search.buf)) ui_input_clear(&ax->ui.search);
    if (ax->query_opts.kind != asset_kind_nil && ax->query_opts.kind != info.kind)
        ax->query_opts.kind = asset_kind_nil;
    if (!strbuf_empty(&ax->pack_filter) && !str_eq(strbuf_str(&ax->pack_filter), info.pack_id)) {
        strbuf_clear(&ax->pack_filter);
        (void) ui_dropdown_select(&ax->ui.pack_dd, 1);
    }
    if (ax->query_opts.favorites_only && !info.favorite)
        ax->query_opts.favorites_only = false;
    if (ax->query_opts.colorable_only && !(info.flags & asset_flag_colorable))
        ax->query_opts.colorable_only = false;

    ux_assets_sync_filter_widgets(ax);
    ux_assets_run_query(ax);
    (void) ui_tile_grid_select(&ax->ui.grid, target);
}

static void ux_assets_open_tags_modal(struct ux_assets *ax, asset_id target)
{
    struct assets_info info = {0};
    if (!target || !assets_db_info(ax->db, target, &info)) return;

    ax->tags.target = target;
    strbuf_setf(ui_set(&ax->tags.asset_lbl), "Asset: %.*s", str_fmt(info.name));

    struct str tags[ux_assets_tag_cap] = {0};
    bool user_flags[ux_assets_tag_cap] = {0};
    size_t n = assets_db_asset_tags(ax->db, target, tags, array_len(tags), user_flags);
    size_t cap = locus_min(n, array_len(tags));

    locus_cleanup(strbuf_free) struct strbuf joined = {0};
    for (size_t i = 0; i < cap; ++i) {
        if (!user_flags[i]) continue;
        if (!strbuf_empty(&joined)) strbuf_append(&joined, str_lit(", "));
        strbuf_append(&joined, tags[i]);
    }
    ui_input_set(&ax->tags.input, strbuf_cstr(&joined));

    ux_assets_preview_reset(ax);
    if (ui_modal_open(&ax->tags.modal))
        ui_input_focus(&ax->tags.input);
}

static void ux_assets_save_tags(struct ux_assets *ax)
{
    struct str parsed[ux_assets_tag_cap] = {0};
    size_t count = 0;
    struct str it = strbuf_str(&ax->tags.input.buf);
    struct str raw = {0};

    while (count < array_len(parsed) && str_next_token(&it, ',', &raw)) {
        struct str tok = str_trim(raw);
        if (!tok.len) continue;

        bool dup = false;
        for (size_t i = 0; i < count; ++i) {
            if (str_eq_ci(parsed[i], tok)) { dup = true; break; }
        }
        if (!dup) parsed[count++] = tok;
    }

    (void) assets_db_set_user_tags(ax->db, ax->tags.target, parsed, count);
    ax->last_gen = assets_db_gen(ax->db);
    ax->query_dirty = true;
    ui_modal_close(&ax->tags.modal);
}

static void ux_assets_tags_modal_event(struct ui_modal *m)
{
    struct ux_assets *ax = ux_state(ux_view_assets);
    assert(ax && &ax->tags.modal == m);

    (void) ux_assets_poll_db(ax);
    if (ui_button_event(&ax->tags.cancel)) {
        ui_modal_close(m);
        return;
    }

    bool submit = ui_input_event(&ax->tags.input);
    if (submit || ui_button_event(&ax->tags.save))
        ux_assets_save_tags(ax);
}

static void ux_assets_open_menu(struct ux_assets *ax, asset_id id)
{
    struct assets_info info = {0};
    if (!id || !assets_db_info(ax->db, id, &info)) return;

    ax->menu_asset = id;
    ax->menu_links_len = 0;

    ui_menu_begin(ax, ev_mouse_pos());
    ui_menu_cmd(ux_cmd_assets_favorite, .checked = info.favorite);
    ui_menu_item(ux_assets_menu_tags, .text = "Edit Custom Tags...", .icon = icon_tag);

    struct assets_link links[ux_assets_link_cap] = {0};
    size_t n_links = assets_db_links(ax->db, id, links, array_len(links));
    size_t show_links = locus_min(n_links, array_len(links));
    if (show_links > 0) {
        ui_menu_sep();
        for (size_t i = 0; i < show_links; ++i) {
            struct assets_info tinfo = {0};
            if (!assets_db_info(ax->db, links[i].target, &tinfo)) continue;

            char lbl[96] = {0};
            snprintf(lbl, sizeof(lbl), "Jump to %.*s", str_fmt_n(tinfo.name, 72));
            ax->menu_links[ax->menu_links_len] = links[i].target;
            ui_menu_item(ux_assets_menu_link_base + ax->menu_links_len,
                    .text = lbl, .icon = icon_link);
            ax->menu_links_len++;
        }
    }

    ui_menu_sep();
    ui_menu_cmd(ux_cmd_assets_copy_uri);
    ui_menu_open();
}

static void ux_assets_poll_menu(struct ux_assets *ax)
{
    uint64_t picked = ui_menu_poll(ax);
    if (!picked) return;

    asset_id target = ax->menu_asset;
    if (picked == ux_cmd_assets_favorite) {
        ux_assets_toggle_favorite(ax, target);
    }
    else if (picked == ux_assets_menu_tags) {
        ux_assets_open_tags_modal(ax, target);
    }
    else if (picked == ux_cmd_assets_copy_uri) {
        ux_assets_copy_uri(ax, target);
    }
    else if (picked >= ux_assets_menu_link_base &&
             picked < ux_assets_menu_link_base + ax->menu_links_len) {
        ux_assets_jump_to(ax, ax->menu_links[picked - ux_assets_menu_link_base]);
    }
}


// -----------------------------------------------------------------------------
// init / free / show / hide
// -----------------------------------------------------------------------------

void ux_assets_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(ux_assets_width, 0), "Assets");
    ui_panel_set_resizable(panel, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_left,
        .min = make_dim(ux_assets_min_width, 0),
        .max = make_dim(ux_assets_max_width, 0),
    });

    struct ux_assets *ax = mem_alloc_t(ax);
    ax->viewport_gen = 1U;
    ax->scan_row = ui_node_nil;

    if (!engine_is_headless() && engine_has_gl()) {
        ax->db = assets_db_alloc((struct assets_db_opts) {0});
        assets_db_scan_async(ax->db);
    }
    else {
        ax->db = assets_db_alloc((struct assets_db_opts) { .no_default_root = true });
    }

    ux_assets_init_widgets(ax, panel);
    ux_assets_libs_init(ax);
    ux_assets_build_layout(ax);
    ux_assets_sync_tile_size(ax);
    ux_assets_refresh(ax);

    *state = (struct ux_view_state) {
        .state = ax,
        .view = ux_view_assets,
        .slots = ux_slot_right,
        .panel = panel,
        .fn = {
            .free = ux_assets_free,
            .show = ux_assets_show,
            .hide = ux_assets_hide,
            .event = ux_assets_event,
            .render = ux_assets_render,
            .elem = ux_assets_elem,
            .elem_list = ux_assets_elem_list,
        },
    };
}

static void ux_assets_free(void *state)
{
    struct ux_assets *ax = state;
    ux_assets_preview_reset(ax);
    ux_assets_libs_free(ax);
    ui_modal_free(&ax->tags.modal);
    assets_query_res_free(&ax->res);
    assets_db_free(ax->db);
    strbuf_free(&ax->search_last);
    strbuf_free(&ax->pack_filter);
    for (size_t i = 0; i < ax->pack_ids.len; ++i) strbuf_free(&ax->pack_ids.v[i]);
    arr_free(&ax->pack_ids);
    ui_panel_free(ax->ui.panel);
    mem_free(ax);
}

static void ux_assets_show(void *state)
{
    struct ux_assets *ax = state;
    (void) ux_assets_poll_db(ax);
    ux_assets_preview_reset(ax);
    ux_assets_refresh(ax);
}

static void ux_assets_hide(void *state)
{
    struct ux_assets *ax = state;
    if (ui_menu_is_open(ax) || ui_menu_is_open(&ax->ui.pack_dd))
        ui_menu_close_popup();
    ui_modal_close(&ax->tags.modal);
    ux_assets_libs_close(ax);
    ux_assets_preview_reset(ax);
    ui_panel_resize(ax->ui.panel, make_dim(ux_assets_width, 0));
    ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// event, render, elem, & db accessors
// -----------------------------------------------------------------------------

static void ux_assets_event_filters(struct ux_assets *ax)
{
    (void) ui_input_event(&ax->ui.search);
    if (!str_eq(strbuf_str(&ax->ui.search.buf), strbuf_str(&ax->search_last)))
        ax->query_dirty = true;

    if (ui_button_event(&ax->ui.rescan)) ux_assets_rescan(ax);
    if (ui_button_event(&ax->ui.libs)) ux_assets_libs_open(ax);

    for (size_t i = 0; i < array_len(ax->ui.kinds); ++i) {
        if (!ui_button_event(&ax->ui.kinds[i])) continue;
        ax->query_opts.kind = ux_assets_kind_btns[i].kind;
        ux_assets_sync_filter_widgets(ax);
        ax->query_dirty = true;
    }

    if (ui_button_event(&ax->ui.fav_only)) {
        ax->query_opts.favorites_only = ui_button_checked(&ax->ui.fav_only);
        ax->query_dirty = true;
    }
    if (ui_button_event(&ax->ui.color_only)) {
        ax->query_opts.colorable_only = ui_button_checked(&ax->ui.color_only);
        ax->query_dirty = true;
    }

    if (ui_dropdown_event(&ax->ui.pack_dd)) {
        uint64_t sel = ui_dropdown_selected(&ax->ui.pack_dd);
        if (sel >= 2U && (size_t) (sel - 2U) < ax->pack_ids.len)
            strbuf_set(&ax->pack_filter, strbuf_str(&ax->pack_ids.v[sel - 2U]));
        else
            strbuf_clear(&ax->pack_filter);
        ax->query_dirty = true;
    }

    if (ui_slider_event(&ax->ui.tile_sz)) {
        unit sz = (unit) llround(ui_slider_value(&ax->ui.tile_sz));
        ui_tile_grid_set_tile_size(&ax->ui.grid, sz);
        assets_db_set_tile_size(ax->db, sz);
        ax->last_gen = assets_db_gen(ax->db);
        ux_assets_bump_vgen(ax);
    }
}

static void ux_assets_poll_cmds(struct ux_assets *ax)
{
    ui_cmd_t cmd = ui_cmd_poll_scope(ux_scope_assets);
    switch (cmd)
    {
    case ux_cmd_assets_search: {
        ui_input_focus(&ax->ui.search);
        ui_input_select_all(&ax->ui.search);
        break;
    }
    case ux_cmd_assets_libraries: { ux_assets_libs_open(ax); break; }
    case ux_cmd_assets_rescan:    { ux_assets_rescan(ax); break; }
    case ux_cmd_assets_favorite:  {
        ux_assets_toggle_favorite(ax, ui_tile_grid_selected(&ax->ui.grid));
        break;
    }
    case ux_cmd_assets_copy_uri:  {
        ux_assets_copy_uri(ax, ui_tile_grid_selected(&ax->ui.grid));
        break;
    }
    default: { break; }
    }
}

static void ux_assets_event(void *state)
{
    struct ux_assets *ax = state;

    (void) ux_assets_poll_db(ax);
    ux_assets_poll_menu(ax);
    ux_assets_event_filters(ax);

    (void) ui_tile_grid_event(&ax->ui.grid);
    if (ax->ui.grid.scroll.y.off != ax->last_scroll_y) {
        ax->last_scroll_y = ax->ui.grid.scroll.y.off;
        ux_assets_bump_vgen(ax);
    }

    asset_id ctx_id = ui_tile_grid_context_id(&ax->ui.grid);
    if (ctx_id) ux_assets_open_menu(ax, ctx_id);

    ux_assets_poll_cmds(ax);

    if (ax->packs_dirty) ux_assets_sync_packs(ax);
    if (ax->query_dirty) ux_assets_run_query(ax);
    ux_assets_update_progress(ax);
    ux_assets_preview_update(ax);
}

static void ux_assets_render(void *state, struct rect)
{
    ux_assets_preview_render((struct ux_assets *) state);
}

static struct rect ux_assets_elem(void *state, struct str elem)
{
    const struct ux_assets *ax = state;

    if (str_eq(elem, str_lit("preview_popover")))
        return ux_assets_preview_rect(ax);
    if (str_eq(elem, str_lit("menu"))) {
        bool own = ui_menu_is_open(ax) || ui_menu_is_open(&ax->ui.pack_dd);
        return own ? ui_menu_rect(0) : rect_nil();
    }

    if (ui_modal_is_open(&ax->tags.modal)) {
        if (str_eq(elem, str_lit("tags_modal"))) return ui_modal_rect(&ax->tags.modal);
        struct rect r = ui_modal_elem(&ax->tags.modal, elem);
        if (!rect_is_nil(r)) return r;
    }

    if (ux_assets_libs_is_open(ax)) {
        struct rect r = ux_assets_libs_elem(ax, elem);
        if (!rect_is_nil(r)) return r;
    }

    return rect_nil();
}

static void ux_assets_elem_list(void *state, ui_id_arr *out)
{
    struct ux_assets *ax = state;
    static const char *const extras[] = { "preview_popover", "menu" };

    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = ux_assets_elem(ax, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
    if (ui_modal_is_open(&ax->tags.modal)) {
        struct rect r = ui_modal_rect(&ax->tags.modal);
        if (r.w > 0 && r.h > 0) arr_push(out, "tags_modal");
        ui_layout_list_ids(ui_modal_layout(&ax->tags.modal), out);
    }
    ux_assets_libs_elem_list(ax, out);
}

struct assets_db *ux_assets_db(void)
{
    struct ux_assets *ax = ux_state(ux_view_assets);
    return ax ? ax->db : nullptr;
}

void ux_assets_set_db(struct assets_db *owned)
{
    struct ux_assets *ax = ux_state(ux_view_assets);
    assert(ax);

    ux_assets_preview_reset(ax);
    if (ui_menu_is_open(ax)) ui_menu_close_popup();
    ui_modal_close(&ax->tags.modal);
    ux_assets_libs_close(ax);

    assets_query_res_free(&ax->res);
    assets_db_free(ax->db);
    ax->db = owned ? owned : assets_db_alloc((struct assets_db_opts) { .no_default_root = true });

    strbuf_clear(&ax->pack_filter);
    ui_input_clear(&ax->ui.search);
    ax->query_opts = (struct assets_query_opts) {0};
    ui_tile_grid_deselect(&ax->ui.grid);
    ui_scroll_to(&ax->ui.grid.scroll, 0, 0);
    ax->last_scroll_y = 0;

    ux_assets_sync_tile_size(ax);
    ux_assets_refresh(ax);
}
