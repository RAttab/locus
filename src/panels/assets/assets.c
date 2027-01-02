/* assets.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void panels_assets_free(void *);
static void panels_assets_show(void *);
static void panels_assets_hide(void *);
static void panels_assets_sync(void *, uint32_t dirty);
static void panels_assets_event(void *);
static void panels_assets_layout(void *, struct rect area);
static void panels_assets_render(void *, struct rect area);
static struct rect panels_assets_elem(void *, struct str elem);
static void panels_assets_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// grid provider & query sync
// -----------------------------------------------------------------------------

static bool panels_assets_has_visible_link(
        const struct panels_assets *ax, const struct assets_db *db, asset_id id)
{
    struct assets_link links[panels_assets_link_cap] = {0};
    size_t n = assets_db_links(db, id, links, array_len(links));
    if (!n) return false;

    size_t check_n = locus_min(n, array_len(links));
    for (size_t i = 0; i < check_n; ++i) {
        struct assets_info tinfo = {0};
        if (!assets_db_info(db, links[i].target, &tinfo)) continue;
        if (!ax->query_opts.include_wall_ends && (tinfo.flags & asset_flag_wall_end)) continue;
        if (ax->query_opts.kind_mask && !(ax->query_opts.kind_mask & asset_kind_bit(tinfo.kind)))
            continue;
        return true;
    }
    return false;
}

static bool panels_assets_tile_at(void *ctx, size_t index, struct ui_tile *out)
{
    struct panels_assets *ax = ctx;
    struct assets_db *db = session_assets_db();
    asset_id id = assets_db_result_id(&ax->res, index);
    if (!id || !db) return false;

    struct assets_info info = {0};
    if (!assets_db_info(db, id, &info)) return false;

    enum session_pick_kind pkind = session_pick_kind();
    bool in_pick_set = (pkind == session_pick_scatter_palette ||
                        pkind == session_pick_stamp_set)
        && session_pick_has_asset(id);
    bool in_stamp_set = !ax->pick.active
        && session_tool() == session_tool_object
        && session_stamp_set_has(id);
    bool in_set = in_pick_set || in_stamp_set;

    struct assets_tex tex = assets_db_thumb_get(db, id, ax->viewport_gen);
    *out = (struct ui_tile) {
        .id = id,
        .label = info.name,
        .tag = in_set
            ? str_lit("In Set")
            : ((ax->pick.active && ax->pick.initial_asset && id == ax->pick.initial_asset)
                ? str_lit("Current") : str_nil()),
        .tex = tex.tex,
        .uv = tex.uv,
        .src_w = info.w,
        .src_h = info.h,
        .checker = true,
        .picked = in_set,
        .placeholder = chrome_asset_kind_icon(info.kind),
    };

    size_t b = 0;
    if (in_set)
        out->badges[b++] = (struct ui_tile_badge) { icon_check, icon_style_outline, ui_st.pick.fg };
    if (b < ui_tile_badge_cap && info.favorite)
        out->badges[b++] = (struct ui_tile_badge) { icon_star, icon_style_filled, ui_st.primary.bg };
    if (b < ui_tile_badge_cap && (info.flags & asset_flag_colorable))
        out->badges[b++] = (struct ui_tile_badge) { icon_palette, icon_style_outline, ui_st.accent.fg };
    if (b < ui_tile_badge_cap && panels_assets_has_visible_link(ax, db, id))
        out->badges[b++] = (struct ui_tile_badge) { icon_link, icon_style_outline, ui_st.fg.strong };

    return true;
}

static bool panels_assets_tile_render_preview(
        void *ctx, render_layer layer_bg, render_layer layer_fg,
        struct rect box, const struct ui_tile *tile)
{
    struct panels_assets *ax = ctx;
    struct assets_db *db = session_assets_db();
    if (!db || !tile->id) return false;

    struct assets_info info = {0};
    struct panels_assets_wall_cap cap = {0};
    if (!assets_db_info(db, (asset_id) tile->id, &info) ||
        !panels_assets_resolve_wall_cap(db, &info, &cap))
        return false;

    struct assets_tex cap_tex = assets_db_thumb_get(db, cap.id, ax->viewport_gen);
    if (!tile->tex) return false;

    struct assets_tex body_tex = {
        .tex = tile->tex, .uv = tile->uv, .w = tile->src_w, .h = tile->src_h,
    };
    struct panels_assets_wall_art wall = {0};
    if (!panels_assets_wall_art_calc(info.w, info.h, body_tex, cap.w, cap.h, cap_tex, &wall))
        return false;

    panels_assets_render_wall_art(layer_bg, layer_fg, box, &wall, tile->checker);
    return true;
}

static size_t panels_assets_index_of(void *ctx, uint64_t id)
{
    const struct panels_assets *ax = ctx;
    return assets_db_result_pos(&ax->res, (asset_id) id);
}

static const struct ui_tile_grid_ops panels_assets_grid_ops = {
    .tile_at = panels_assets_tile_at,
    .index_of = panels_assets_index_of,
    .render_preview = panels_assets_tile_render_preview,
};

static void panels_assets_run_query(struct panels_assets *ax)
{
    locus_cleanup(arr_cleanup) str_arr pack_views = {0};
    locus_cleanup(arr_cleanup) str_arr tag_views = {0};
    panels_assets_str_views(&ax->filter.packs.active, &pack_views);
    panels_assets_str_views(&ax->filter.tags.active, &tag_views);

    struct assets_query_opts opts = panels_assets_base_query_opts(ax);
    opts.packs = pack_views.v;
    opts.packs_len = pack_views.len;
    opts.tags = tag_views.v;
    opts.tags_len = tag_views.len;
    assets_query(session_assets_db(), opts, &ax->res);
    strbuf_set(&ax->search_last, opts.text);
    ui_widget_disabled(&ax->ui.search.clear, strbuf_empty(&ax->ui.search.input.buf));

    size_t shown = assets_db_result_count(&ax->res);
    ui_tile_grid_set_count(&ax->ui.grid, shown);
    if (ax->preview.hover.id && assets_db_result_pos(&ax->res, ax->preview.hover.id) == SIZE_MAX)
        panels_assets_preview_reset(ax);
    strbuf_setf(ui_set(&ax->ui.summary), "%zu / %u assets", shown, ax->res.total_active);

    panels_assets_refresh_relevant(ax);

    ax->dirty.query = false;
    panels_assets_bump_vgen(ax);
}

static void panels_assets_update_progress(struct panels_assets *ax)
{
    struct assets_progress p = assets_db_progress(session_assets_db());
    bool scanning = (p.state == assets_scan_running);

    ui_node_visible(&ax->ui.panel->layout, ax->node.scan_row, scanning);

    if (scanning) {
        if (p.sources.total > 0) {
            ui_progress_set_indeterminate(&ax->ui.scan.prog, false);
            ui_progress_set(&ax->ui.scan.prog, (float) p.sources.done / (float) p.sources.total);
            strbuf_setf(ui_set(&ax->ui.scan.lbl), "Scanning %u/%u\xe2\x80\xa6",
                    p.sources.done, p.sources.total);
        }
        else {
            ui_progress_set_indeterminate(&ax->ui.scan.prog, true);
            strbuf_setf(ui_set(&ax->ui.scan.lbl), "Scanning %u\xe2\x80\xa6", p.assets_done);
        }
    }

    float thumb_frac = (p.thumbs.total > 0)
        ? (float) p.thumbs.done / (float) p.thumbs.total
        : -1.0f;
    ui_tile_grid_set_progress(&ax->ui.grid, thumb_frac);
}

static void panels_assets_sync_tile_size(struct panels_assets *ax)
{
    unit cfg_sz = assets_db_cfg(session_assets_db())->tile_size;
    unit sz = (cfg_sz >= panels_st.assets.tile.min && cfg_sz <= panels_st.assets.tile.max)
        ? cfg_sz
        : panels_st.assets.tile.base;
    ui_slider_set(&ax->ui.tile_sz, (double) sz);
    ui_tile_grid_set_tile_size(&ax->ui.grid, sz);
}

static void panels_assets_restore_ui_cfg(struct panels_assets *ax)
{
    struct assets_db *db = session_assets_db();
    const struct assets_ui_cfg *ui = assets_cfg_ui_for(
            assets_db_cfg(db), session_assets_ctx_name(ax->loaded.ctx));
    struct assets_ui_cfg fallback = {
        .kind = ax->loaded.default_kind,
        .wide_tiles = panels_assets_default_wide(ax->loaded.default_kind),
        .fuzzy_threshold = assets_fuzzy_default,
    };
    if (!ui) ui = &fallback;

    float fuzzy = (isfinite(ui->fuzzy_threshold)
                && ui->fuzzy_threshold >= assets_fuzzy_min
                && ui->fuzzy_threshold <= 1.0f)
        ? ui->fuzzy_threshold
        : assets_fuzzy_default;
    ax->query_opts = (struct assets_query_opts) {
        .kind = (ui->kind < asset_kind_len) ? ui->kind : asset_kind_nil,
        .favorites_only = ui->favorites_only,
        .colorable_only = ui->colorable_only,
        .fuzzy_threshold = fuzzy,
    };
    (void) panels_assets_sync_allowed_kinds(ax);
    ax->wide_tiles = ui->wide_tiles;
    ui_tile_grid_set_wide(&ax->ui.grid, ax->wide_tiles);
    ui_slider_set(&ax->ui.fuzzy, round((double) fuzzy * 100.0));
    ui_input_set_end_str(&ax->ui.search.input, strbuf_str(&ui->search));
    strbuf_set(&ax->search_last, strbuf_str(&ax->ui.search.input.buf));
    ui_widget_disabled(&ax->ui.search.clear, strbuf_empty(&ax->ui.search.input.buf));
    panels_assets_filter_restore(ax, &ax->filter.tags, &ax->ui.filter.tags, &ui->tags);
    panels_assets_filter_restore(ax, &ax->filter.packs, &ax->ui.filter.packs, &ui->packs);
    panels_assets_update_title(ax);
    ax->dirty.ui_cfg = false;
}

static void panels_assets_flush_ui_cfg(struct panels_assets *ax, bool force)
{
    struct assets_db *db = session_assets_db();
    if (!db || !ax->dirty.ui_cfg || (!force && ui_capture_any())) return;

    locus_cleanup(assets_ui_cfg_free) struct assets_ui_cfg cfg = {
        .kind = ax->query_opts.kind,
        .favorites_only = ax->query_opts.favorites_only,
        .colorable_only = ax->query_opts.colorable_only,
        .wide_tiles = ax->wide_tiles,
        .fuzzy_threshold = ax->query_opts.fuzzy_threshold,
        .search = strbuf_clone(&ax->ui.search.input.buf),
    };
    panels_assets_filter_capture(&ax->filter.tags, &ax->ui.filter.tags, &cfg.tags);
    panels_assets_filter_capture(&ax->filter.packs, &ax->ui.filter.packs, &cfg.packs);

    assets_db_set_ui_profile(db, session_assets_ctx_name(ax->loaded.ctx), &cfg);
    ax->last_gen = assets_db_gen(db);
    ax->dirty.ui_cfg = false;
}

static void panels_assets_refresh(struct panels_assets *ax)
{
    ax->last_gen = assets_db_gen(session_assets_db());
    panels_assets_sync_filter_widgets(ax);
    panels_assets_sync_packs(ax);
    panels_assets_sync_tags(ax);
    ax->dirty.packs = false;
    panels_assets_run_query(ax);
    panels_assets_update_progress(ax);
}

static void panels_assets_refresh_allowed_kinds(struct panels_assets *ax)
{
    if (!panels_assets_sync_allowed_kinds(ax)) return;
    panels_assets_update_title(ax);
    if (session_assets_db()) {
        panels_assets_refresh(ax);
    }
    else {
        panels_assets_sync_filter_widgets(ax);
        ax->dirty.query = true;
    }
}

static void panels_assets_pick_reset(struct panels_assets *ax)
{
    ax->pick.active = false;
    ax->pick.kind = session_pick_nil;
    ax->pick.gen = 0;
    ax->pick.initial_asset = asset_id_nil;
    if (ax->ui.panel) {
        ax->ui.panel->s = &ui_st.panel.docked;
        ui_node_visible(&ax->ui.panel->layout, ax->node.pick_banner, false);
    }
    ax->ui.grid.s = &ui_st.tile_grid.base;
    panels_assets_refresh_allowed_kinds(ax);
}

static bool panels_assets_sync_ctx(struct panels_assets *ax)
{
    enum session_assets_ctx target_ctx = session_assets_ctx();
    enum asset_kind target_kind = session_assets_default_kind();
    if (ax->loaded.ctx == target_ctx &&
        ax->loaded.default_kind == target_kind)
    {
        return false;
    }

    struct assets_db *db = session_assets_db();
    if (db) panels_assets_flush_ui_cfg(ax, true);

    ax->loaded.ctx = target_ctx;
    ax->loaded.default_kind = target_kind;
    ui_tile_grid_deselect(&ax->ui.grid);
    ui_scroll_to(&ax->ui.grid.scroll, 0, 0);
    ax->last_scroll_y = 0;

    if (db) {
        panels_assets_restore_ui_cfg(ax);
        panels_assets_refresh(ax);
    }
    else {
        ax->query_opts.kind = ax->loaded.default_kind;
        (void) panels_assets_sync_allowed_kinds(ax);
        panels_assets_update_title(ax);
        ax->wide_tiles = panels_assets_default_wide(ax->loaded.default_kind);
        ui_tile_grid_set_wide(&ax->ui.grid, ax->wide_tiles);
        panels_assets_sync_filter_widgets(ax);
        ax->dirty.query = true;
    }
    return true;
}

static void panels_assets_sync_pick(struct panels_assets *ax)
{
    if (!session_pick_active()) {
        if (ax->pick.active) panels_assets_pick_reset(ax);
        else panels_assets_refresh_allowed_kinds(ax);
        return;
    }

    panels_assets_refresh_allowed_kinds(ax);

    enum session_pick_kind kind = session_pick_kind();
    struct session_pick_preview prev = {0};
    (void) session_pick_preview(&prev);
    uint64_t gen = session_pick_gen();

    bool multi_pick = (kind == session_pick_scatter_palette || kind == session_pick_stamp_set);
    bool switched_mode = false;
    if (!ax->pick.active || ax->pick.gen != gen || ax->pick.kind != kind) {
        switched_mode = !ax->pick.active || ax->pick.kind != kind;
        ax->pick.active = true;
        ax->pick.kind = kind;
        ax->pick.gen = gen;
        ax->pick.initial_asset = multi_pick ? asset_id_nil : prev.initial_asset;

        strbuf_set(ui_set(&ax->ui.pick.target), session_pick_target_label());
        const char *sub_txt = "Click to preview \xc2\xb7 Esc cancels";
        if (kind == session_pick_scatter_palette)
            sub_txt = "Click to toggle in palette \xc2\xb7 Enter applies \xc2\xb7 Esc cancels";
        else if (kind == session_pick_stamp_set)
            sub_txt = "Click to toggle in stamp set \xc2\xb7 Enter applies \xc2\xb7 Esc cancels";
        strbuf_set_cstr(ui_set(&ax->ui.pick.sub), sub_txt);
        if (switched_mode) {
            ax->ui.panel->s = &ui_st.panel.docked_pick;
            ax->ui.grid.s = &ui_st.tile_grid.pick;
            ui_node_visible(&ax->ui.panel->layout, ax->node.pick_banner, true);
            panels_assets_preview_reset(ax);
        }
    }

    ui_widget_disabled(&ax->ui.pick.apply, !session_pick_can_apply());
    if (multi_pick) {
        if (switched_mode) ui_tile_grid_deselect(&ax->ui.grid);
    }
    else if (prev.has_asset && prev.asset_id)
        (void) ui_tile_grid_select(&ax->ui.grid, prev.asset_id);
    else
        ui_tile_grid_deselect(&ax->ui.grid);
}

static void panels_assets_sync_db_swap(struct panels_assets *ax)
{
    struct assets_db *db = session_assets_db();
    panels_assets_close_popups(ax);
    panels_assets_pick_reset(ax);

    assets_query_res_free(&ax->res);
    ax->last_db = db;
    ax->loaded.ctx = session_assets_ctx();
    ax->loaded.default_kind = session_assets_default_kind();

    ui_input_clear(&ax->ui.search.input);
    panels_assets_restore_ui_cfg(ax);
    ui_tile_grid_deselect(&ax->ui.grid);
    ui_scroll_to(&ax->ui.grid.scroll, 0, 0);
    ax->last_scroll_y = 0;

    panels_assets_sync_tile_size(ax);
    panels_assets_refresh(ax);
}


// -----------------------------------------------------------------------------
// init / free / show / hide / sync
// -----------------------------------------------------------------------------

static void panels_assets_init(struct chrome_view_state *state)
{
    struct ui_panel *panel = chrome_drawer_alloc(
            "Assets", ui_panel_edge_left,
            panels_st.assets.drawer.w, panels_st.assets.drawer.min_w, panels_st.assets.drawer.max_w);

    struct panels_assets *ax = mem_alloc_t(ax);
    ax->last_db = session_assets_db();
    ax->viewport_gen = 1U;
    ax->node.scan_row = ui_node_nil;
    ax->node.pick_banner = ui_node_nil;
    ax->loaded.ctx = session_assets_ctx();
    ax->loaded.default_kind = session_assets_default_kind();

    panels_assets_init_widgets(ax, panel);
    ax->ui.grid.ops = &panels_assets_grid_ops;
    ax->ui.grid.ctx = ax;
    panels_assets_libs_init(ax);
    panels_assets_tags_init(ax);
    panels_assets_del_prefab_init(ax);
    panels_assets_build_layout(ax);
    panels_assets_restore_ui_cfg(ax);
    panels_assets_sync_tile_size(ax);
    panels_assets_refresh(ax);

    *state = (struct chrome_view_state) {
        .state = ax,
        .view = chrome_view_assets,
        .slots = chrome_slot_right,
        .topics = session_topic_assets
            | session_topic_catalog
            | session_topic_pick
            | session_topic_selection,
        .panel = panel,
        .fn = {
            .free = panels_assets_free,
            .show = panels_assets_show,
            .hide = panels_assets_hide,
            .sync = panels_assets_sync,
            .event = panels_assets_event,
            .layout = panels_assets_layout,
            .render = panels_assets_render,
            .elem = panels_assets_elem,
            .elem_list = panels_assets_elem_list,
        },
    };
}

static void panels_assets_free(void *state)
{
    struct panels_assets *ax = state;
    panels_assets_flush_ui_cfg(ax, true);
    if (session_assets_db()) assets_db_flush_cfg(session_assets_db());
    panels_assets_preview_reset(ax);
    panels_assets_libs_free(ax);
    ui_modal_free(&ax->ui.tags.modal);
    ui_dialog_free(ax->ui.del_prefab.dlg);
    assets_query_res_free(&ax->res);
    strbuf_free(&ax->search_last);
    strbuf_free(&ax->pick.hover_tip);
    panels_assets_filter_free(&ax->filter.packs);
    panels_assets_filter_free(&ax->filter.tags);
    ui_panel_free(ax->ui.panel);
    mem_free(ax);
}

static void panels_assets_show(void *state)
{
    struct panels_assets *ax = state;
    if (ax->last_db != session_assets_db()) {
        panels_assets_sync_db_swap(ax);
    }
    else {
        (void) panels_assets_sync_ctx(ax);
        if (panels_assets_sync_allowed_kinds(ax))
            panels_assets_update_title(ax);
        (void) panels_assets_poll_db(ax);
        panels_assets_preview_reset(ax);
        panels_assets_refresh(ax);
    }
    panels_assets_sync_pick(ax);
}

static void panels_assets_hide(void *state)
{
    struct panels_assets *ax = state;
    panels_assets_flush_ui_cfg(ax, true);
    if (session_assets_db()) assets_db_flush_cfg(session_assets_db());
    panels_assets_close_popups(ax);
    panels_assets_pick_reset(ax);
    ui_tooltip_unset();
}

static void panels_assets_sync(void *state, uint32_t dirty)
{
    struct panels_assets *ax = state;

    if (ax->last_db != session_assets_db()) {
        panels_assets_sync_db_swap(ax);
        panels_assets_sync_pick(ax);
        return;
    }

    if (dirty & (session_topic_assets | session_topic_catalog)) {
        bool switched = panels_assets_sync_ctx(ax);
        bool polled = panels_assets_poll_db(ax);
        if (!switched && polled)
            panels_assets_refresh(ax);
    }

    if (dirty & session_topic_pick)
        panels_assets_sync_pick(ax);

    if ((dirty & session_topic_selection) && !ax->pick.active) {
        asset_id want = session_selected_asset();
        if (want) (void) ui_tile_grid_select(&ax->ui.grid, want);
        else ui_tile_grid_deselect(&ax->ui.grid);
    }
}


// -----------------------------------------------------------------------------
// event, render, & elem
// -----------------------------------------------------------------------------

static void panels_assets_event_filters(struct panels_assets *ax)
{
    enum ui_input_ev search_ev = ui_input_poll(&ax->ui.search.input);
    if (!str_eq(strbuf_str(&ax->ui.search.input.buf), strbuf_str(&ax->search_last))) {
        ui_widget_disabled(&ax->ui.search.clear, strbuf_empty(&ax->ui.search.input.buf));
        ax->dirty.query = true;
        ax->dirty.ui_cfg = true;
    }
    if (search_ev & (ui_input_ev_blurred | ui_input_ev_submitted)) {
        panels_assets_flush_ui_cfg(ax, true);
        if (session_assets_db()) assets_db_flush_cfg(session_assets_db());
    }

    if (ui_button_event(&ax->ui.search.clear)) {
        ui_input_clear(&ax->ui.search.input);
        ui_widget_disabled(&ax->ui.search.clear, true);
        ax->dirty.query = true;
        ax->dirty.ui_cfg = true;
    }

    if (ui_button_event(&ax->ui.rescan)) panels_assets_rescan();
    if (ui_button_event(&ax->ui.libs.btn)) panels_assets_libs_open(ax);

    for (size_t i = 0; i < array_len(ax->ui.kinds); ++i) {
        if (!ui_button_event(&ax->ui.kinds[i])) continue;
        enum asset_kind next_kind = panels_assets_kind_btns[i].kind;
        if (!panels_assets_kind_allowed(ax->query_opts.kind_mask, next_kind)) continue;
        if (ax->query_opts.kind != next_kind) {
            ax->query_opts.kind = next_kind;
            ax->dirty.ui_cfg = true;
        }
        panels_assets_sync_filter_widgets(ax);
        ax->dirty.query = true;
    }

    if (ui_button_event(&ax->ui.fav_only)) {
        ax->query_opts.favorites_only = ui_button_checked(&ax->ui.fav_only);
        ax->dirty.query = true;
        ax->dirty.ui_cfg = true;
    }
    if (ui_button_event(&ax->ui.color_only)) {
        ax->query_opts.colorable_only = ui_button_checked(&ax->ui.color_only);
        ax->dirty.query = true;
        ax->dirty.ui_cfg = true;
    }

    if (ui_slider_event(&ax->ui.fuzzy)) {
        float thr = ui_slider_f32(&ax->ui.fuzzy) / 100.0f;
        ax->query_opts.fuzzy_threshold = locus_bound(thr, assets_fuzzy_min, 1.0f);
        ax->dirty.query = true;
        ax->dirty.ui_cfg = true;
    }

    if (ui_slider_event(&ax->ui.tile_sz)) {
        struct assets_db *db = session_assets_db();
        unit sz = (unit) ui_slider_i32(&ax->ui.tile_sz);
        ui_tile_grid_set_tile_size(&ax->ui.grid, sz);
        assets_db_set_tile_size(db, sz);
        ax->last_gen = assets_db_gen(db);
        panels_assets_bump_vgen(ax);
    }
    if (ui_button_event(&ax->ui.wide_tiles)) {
        ax->wide_tiles = ui_button_checked(&ax->ui.wide_tiles);
        ui_tile_grid_set_wide(&ax->ui.grid, ax->wide_tiles);
        ax->dirty.ui_cfg = true;
        panels_assets_bump_vgen(ax);
    }

    panels_assets_event_filter_sections(ax);
}

static void panels_assets_poll_cmds(struct panels_assets *ax)
{
    ui_cmd_t cmd = ui_cmd_poll_scope(chrome_scope_assets);
    switch (cmd)
    {
    case chrome_cmd_assets_search: {
        ui_input_focus(&ax->ui.search.input);
        ui_input_select_all(&ax->ui.search.input);
        break;
    }
    case chrome_cmd_assets_libraries: { panels_assets_libs_open(ax); break; }
    case chrome_cmd_assets_rescan:    { panels_assets_rescan(); break; }
    case chrome_cmd_assets_favorite:  {
        panels_assets_toggle_favorite(ax, panels_assets_selected(ax));
        break;
    }
    default: { break; }
    }
}

static void panels_assets_pick_restore_sel(struct panels_assets *ax)
{
    struct session_pick_preview prev = {0};
    if (session_pick_preview(&prev) && prev.has_asset && prev.asset_id)
        (void) ui_tile_grid_select(&ax->ui.grid, prev.asset_id);
    else
        ui_tile_grid_deselect(&ax->ui.grid);
}

static void panels_assets_event(void *state)
{
    struct panels_assets *ax = state;

    (void) panels_assets_poll_db(ax);
    panels_assets_poll_del_prefab(ax);
    panels_assets_poll_menu(ax);
    if (ax->pick.active) {
        if (ui_button_event(&ax->ui.pick.cancel)) session_pick_cancel();
        else if (ui_button_event(&ax->ui.pick.apply)) (void) session_pick_apply();
    }

    panels_assets_event_filters(ax);

    enum session_pick_kind pkind = session_pick_kind();
    bool multi_pick = ax->pick.active &&
        (pkind == session_pick_scatter_palette || pkind == session_pick_stamp_set);
    if (multi_pick && !ui_overlay_blocks_panel(ax->ui.panel) &&
        ui_focus_element() == &ax->ui.grid.w &&
        ev_key_press(ev_key_return, ev_mods_nil))
    {
        (void) session_pick_apply();
    }

    uint64_t grid_ev = ui_tile_grid_event(&ax->ui.grid);
    bool clicked = ui_tile_grid_clicked(&ax->ui.grid);
    bool activated = ui_tile_grid_activated(&ax->ui.grid);
    asset_id ctx_id = ui_tile_grid_context_id(&ax->ui.grid);
    if (activated || (grid_ev && !ctx_id)) {
        asset_id target = (activated || ax->pick.active)
            ? (asset_id) (activated ? ui_tile_grid_selected(&ax->ui.grid) : grid_ev)
            : panels_assets_selected(ax);
        panels_assets_handle_grid_click(ax, target, clicked, activated);
    }

    if (!ax->pick.active &&
        clicked &&
        chrome_slot(chrome_slot_back) == chrome_view_editor &&
        session_tool() != session_tool_select)
    {
        ui_focus_panel_release(ax->ui.panel);
    }

    if (ax->ui.grid.scroll.y.off != ax->last_scroll_y) {
        ax->last_scroll_y = ax->ui.grid.scroll.y.off;
        panels_assets_bump_vgen(ax);
    }

    if (ctx_id) panels_assets_open_menu(ax, ctx_id);

    panels_assets_poll_cmds(ax);

    if (ax->dirty.packs) {
        panels_assets_sync_packs(ax);
        panels_assets_sync_tags(ax);
        ax->dirty.packs = false;
    }
    if (ax->dirty.query) panels_assets_run_query(ax);
    panels_assets_flush_ui_cfg(ax, false);
    panels_assets_update_progress(ax);
    panels_assets_preview_update(ax);
}

static void panels_assets_layout(void *state, struct rect area)
{
    struct panels_assets *ax = state;
    panels_assets_apply_filter_splits(ax, ui_panel_content_rect(ax->ui.panel, area).h, false);
}

static void panels_assets_render(void *state, struct rect)
{
    panels_assets_preview_render((struct panels_assets *) state);
}

static struct rect panels_assets_elem(void *state, struct str elem)
{
    const struct panels_assets *ax = state;

    if (str_eq(elem, str_lit("tile_0")))
        return ui_tile_grid_tile_rect(&ax->ui.grid, 0);

    if (str_eq(elem, str_lit("preview_popover")))
        return panels_assets_preview_rect(ax);

    struct rect r = ui_modal_elem(&ax->ui.tags.modal, elem);
    if (!rect_is_nil(r)) return r;

    if (ax->ui.del_prefab.dlg && ui_dialog_is_open(ax->ui.del_prefab.dlg)) {
        r = ui_modal_elem(&ax->ui.del_prefab.dlg->modal, elem);
        if (!rect_is_nil(r)) return r;
    }

    if (panels_assets_libs_is_open(ax)) {
        r = panels_assets_libs_elem(ax, elem);
        if (!rect_is_nil(r)) return r;
    }

    return rect_nil();
}

static void panels_assets_elem_list(void *state, ui_id_arr *out)
{
    struct panels_assets *ax = state;
    struct rect t0 = ui_tile_grid_tile_rect(&ax->ui.grid, 0);
    if (!rect_is_nil(t0)) arr_push(out, "tile_0");
    struct rect pr = panels_assets_preview_rect(ax);
    if (pr.w > 0 && pr.h > 0) arr_push(out, "preview_popover");
    ui_modal_list_ids(&ax->ui.tags.modal, out);
    if (ax->ui.del_prefab.dlg && ui_dialog_is_open(ax->ui.del_prefab.dlg))
        ui_modal_list_ids(&ax->ui.del_prefab.dlg->modal, out);
    panels_assets_libs_elem_list(ax, out);
}
