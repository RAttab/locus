/* assets.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_assets_free(void *);
static void ux_assets_show(void *);
static void ux_assets_hide(void *);
static void ux_assets_event(void *);
static void ux_assets_layout(void *, struct rect area);
static void ux_assets_render(void *, struct rect area);
static struct rect ux_assets_elem(void *, struct str elem);
static void ux_assets_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// grid provider & query sync
// -----------------------------------------------------------------------------

static bool ux_assets_tile_at(void *ctx, size_t index, struct ui_tile *out)
{
    struct ux_assets *ax = ctx;
    struct assets_db *db = session_assets_db();
    asset_id id = assets_db_result_id(&ax->res, index);
    if (!id || !db) return false;

    struct assets_info info = {0};
    if (!assets_db_info(db, id, &info)) return false;

    struct assets_tex tex = assets_db_thumb_get(db, id, ax->viewport_gen);
    *out = (struct ui_tile) {
        .id = id,
        .label = info.name,
        .tag = (ax->pick.active && ax->pick.initial_asset && id == ax->pick.initial_asset)
            ? str_lit("Current") : str_nil(),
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
    if (assets_db_links(db, id, nullptr, 0) > 0)
        out->badges[b++] = (struct ui_tile_badge) { icon_link, icon_style_outline, ui_st.fg.strong };

    return true;
}

static size_t ux_assets_index_of(void *ctx, uint64_t id)
{
    const struct ux_assets *ax = ctx;
    return assets_db_result_pos(&ax->res, (asset_id) id);
}

static const struct ui_tile_grid_ops ux_assets_grid_ops = {
    .tile_at = ux_assets_tile_at,
    .index_of = ux_assets_index_of,
};

static void ux_assets_run_query(struct ux_assets *ax)
{
    locus_cleanup(arr_cleanup) str_arr pack_views = {0};
    locus_cleanup(arr_cleanup) str_arr tag_views = {0};
    ux_assets_str_views(&ax->packs.active, &pack_views);
    ux_assets_str_views(&ax->tags_f.active, &tag_views);

    struct assets_query_opts opts = ux_assets_base_query_opts(ax);
    opts.packs = pack_views.v;
    opts.packs_len = pack_views.len;
    opts.tags = tag_views.v;
    opts.tags_len = tag_views.len;
    assets_query(session_assets_db(), opts, &ax->res);
    strbuf_set(&ax->search_last, opts.text);

    size_t shown = assets_db_result_count(&ax->res);
    ui_tile_grid_set_count(&ax->ui.grid, shown);
    if (ax->preview.hover_id && assets_db_result_pos(&ax->res, ax->preview.hover_id) == SIZE_MAX)
        ux_assets_preview_reset(ax);
    strbuf_setf(ui_set(&ax->ui.summary), "%zu / %u assets", shown, ax->res.total_active);

    ux_assets_refresh_relevant(ax);

    ax->query_dirty = false;
    ux_assets_bump_vgen(ax);
}

static void ux_assets_update_progress(struct ux_assets *ax)
{
    struct assets_progress p = assets_db_progress(session_assets_db());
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
    unit cfg_sz = assets_db_cfg(session_assets_db())->tile_size;
    unit sz = (cfg_sz >= ux_assets_tile_min && cfg_sz <= ux_assets_tile_max)
        ? cfg_sz
        : ux_assets_tile_default;
    ui_slider_set(&ax->ui.tile_sz, (double) sz);
    ui_tile_grid_set_tile_size(&ax->ui.grid, sz);
}

static void ux_assets_restore_ui_cfg(struct ux_assets *ax)
{
    struct assets_db *db = session_assets_db();
    const struct assets_ui_cfg *ui = assets_cfg_ui_for(
            assets_db_cfg(db), strbuf_str(&ax->loaded_ctx));
    struct assets_ui_cfg fallback = {
        .kind = ax->loaded_default_kind,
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
    ui_slider_set(&ax->ui.fuzzy, round((double) fuzzy * 100.0));
    ui_input_set_end_str(&ax->ui.search, strbuf_str(&ui->search));
    strbuf_set(&ax->search_last, strbuf_str(&ax->ui.search.buf));
    ux_assets_filter_restore(ax, &ax->tags_f, &ax->ui.tags_f, &ui->tags);
    ux_assets_filter_restore(ax, &ax->packs, &ax->ui.packs, &ui->packs);
    ux_assets_update_title(ax);
    ax->ui_cfg_dirty = false;
}

static void ux_assets_flush_ui_cfg(struct ux_assets *ax, bool force)
{
    struct assets_db *db = session_assets_db();
    if (!db || !ax->ui_cfg_dirty || (!force && ui_capture_any())) return;

    locus_cleanup(assets_ui_cfg_free) struct assets_ui_cfg cfg = {
        .kind = ax->query_opts.kind,
        .favorites_only = ax->query_opts.favorites_only,
        .colorable_only = ax->query_opts.colorable_only,
        .fuzzy_threshold = ax->query_opts.fuzzy_threshold,
        .search = strbuf_clone(&ax->ui.search.buf),
    };
    ux_assets_filter_capture(&ax->tags_f, &ax->ui.tags_f, &cfg.tags);
    ux_assets_filter_capture(&ax->packs, &ax->ui.packs, &cfg.packs);

    assets_db_set_ui_profile(db, strbuf_str(&ax->loaded_ctx), &cfg);
    ax->last_gen = assets_db_gen(db);
    ax->ui_cfg_dirty = false;
}

static void ux_assets_refresh(struct ux_assets *ax)
{
    ax->last_gen = assets_db_gen(session_assets_db());
    ux_assets_sync_filter_widgets(ax);
    ux_assets_sync_packs(ax);
    ux_assets_sync_tags(ax);
    ax->packs_dirty = false;
    ux_assets_run_query(ax);
    ux_assets_update_progress(ax);
}

static void ux_assets_sync_ctx(struct ux_assets *ax)
{
    struct str target_ctx = session_assets_ctx();
    enum asset_kind target_kind = session_assets_default_kind();
    if (str_eq(strbuf_str(&ax->loaded_ctx), target_ctx) &&
        ax->loaded_default_kind == target_kind)
    {
        return;
    }

    struct assets_db *db = session_assets_db();
    if (db) ux_assets_flush_ui_cfg(ax, true);

    strbuf_set(&ax->loaded_ctx, target_ctx);
    ax->loaded_default_kind = target_kind;
    ax->activated_asset = asset_id_nil;
    ui_tile_grid_deselect(&ax->ui.grid);
    ui_scroll_to(&ax->ui.grid.scroll, 0, 0);
    ax->last_scroll_y = 0;

    if (db) {
        ux_assets_restore_ui_cfg(ax);
        ux_assets_refresh(ax);
    }
    else {
        ax->query_opts.kind = ax->loaded_default_kind;
        ux_assets_update_title(ax);
        ax->query_dirty = true;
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
    ax->pick_banner = ui_node_nil;
    strbuf_set(&ax->loaded_ctx, session_assets_ctx());
    ax->loaded_default_kind = session_assets_default_kind();

    ux_assets_init_widgets(ax, panel);
    ax->ui.grid.ops = &ux_assets_grid_ops;
    ax->ui.grid.ctx = ax;
    ux_assets_libs_init(ax);
    ux_assets_tags_init(ax);
    ux_assets_build_layout(ax);
    ux_assets_restore_ui_cfg(ax);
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
            .layout = ux_assets_layout,
            .render = ux_assets_render,
            .elem = ux_assets_elem,
            .elem_list = ux_assets_elem_list,
        },
    };
}

static void ux_assets_free(void *state)
{
    struct ux_assets *ax = state;
    ux_assets_flush_ui_cfg(ax, true);
    ux_assets_preview_reset(ax);
    ux_assets_libs_free(ax);
    ui_modal_free(&ax->ui.tags.modal);
    assets_query_res_free(&ax->res);
    strbuf_free(&ax->loaded_ctx);
    strbuf_free(&ax->search_last);
    strbuf_free(&ax->pick.hover_tip);
    ux_assets_filter_free(&ax->packs);
    ux_assets_filter_free(&ax->tags_f);
    ui_panel_free(ax->ui.panel);
    mem_free(ax);
}

static void ux_assets_show(void *state)
{
    struct ux_assets *ax = state;
    ux_assets_sync_ctx(ax);
    (void) ux_assets_poll_db(ax);
    ux_assets_preview_reset(ax);
    ux_assets_refresh(ax);
}

static void ux_assets_pick_reset(struct ux_assets *ax)
{
    ax->pick.active = false;
    ax->pick.initial_asset = asset_id_nil;
    ax->pick.preview_asset = asset_id_nil;
    ax->pick.ev = ux_assets_pick_ev_none;
    if (ax->ui.panel) {
        ax->ui.panel->s = &ui_st.panel.docked;
        ui_node_visible(&ax->ui.panel->layout, ax->pick_banner, false);
    }
    ax->ui.grid.s = &ui_st.tile_grid;
}

static void ux_assets_hide(void *state)
{
    struct ux_assets *ax = state;
    ux_assets_flush_ui_cfg(ax, true);
    ux_assets_close_popups(ax);
    ux_assets_pick_reset(ax);
    ax->activated_asset = asset_id_nil;
    ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// event, render, elem, & db accessors
// -----------------------------------------------------------------------------

static void ux_assets_event_filters(struct ux_assets *ax)
{
    (void) ui_input_event(&ax->ui.search);
    if (!str_eq(strbuf_str(&ax->ui.search.buf), strbuf_str(&ax->search_last))) {
        ax->query_dirty = true;
        ax->ui_cfg_dirty = true;
    }

    if (ui_button_event(&ax->ui.rescan)) ux_assets_rescan(ax);
    if (ui_button_event(&ax->ui.libs_btn)) ux_assets_libs_open(ax);

    for (size_t i = 0; i < array_len(ax->ui.kinds); ++i) {
        if (!ui_button_event(&ax->ui.kinds[i])) continue;
        if (ax->query_opts.kind != ux_assets_kind_btns[i].kind) {
            ax->query_opts.kind = ux_assets_kind_btns[i].kind;
            ax->ui_cfg_dirty = true;
        }
        ux_assets_sync_filter_widgets(ax);
        ax->query_dirty = true;
    }

    if (ui_button_event(&ax->ui.fav_only)) {
        ax->query_opts.favorites_only = ui_button_checked(&ax->ui.fav_only);
        ax->query_dirty = true;
        ax->ui_cfg_dirty = true;
    }
    if (ui_button_event(&ax->ui.color_only)) {
        ax->query_opts.colorable_only = ui_button_checked(&ax->ui.color_only);
        ax->query_dirty = true;
        ax->ui_cfg_dirty = true;
    }

    if (ui_slider_event(&ax->ui.fuzzy)) {
        float thr = (float) (ui_slider_value(&ax->ui.fuzzy) / 100.0);
        ax->query_opts.fuzzy_threshold = locus_bound(thr, assets_fuzzy_min, 1.0f);
        ax->query_dirty = true;
        ax->ui_cfg_dirty = true;
    }

    if (ui_slider_event(&ax->ui.tile_sz)) {
        struct assets_db *db = session_assets_db();
        unit sz = (unit) llround(ui_slider_value(&ax->ui.tile_sz));
        ui_tile_grid_set_tile_size(&ax->ui.grid, sz);
        assets_db_set_tile_size(db, sz);
        ax->last_gen = assets_db_gen(db);
        ux_assets_bump_vgen(ax);
    }

    ux_assets_event_filter_sections(ax);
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
        ux_assets_toggle_favorite(ax, ux_assets_selected());
        break;
    }
    default: { break; }
    }
}

static void ux_assets_event(void *state)
{
    struct ux_assets *ax = state;

    ux_assets_sync_ctx(ax);
    (void) ux_assets_poll_db(ax);
    ux_assets_poll_menu(ax);
    if (ax->pick.active) {
        if (ui_button_event(&ax->ui.pick_cancel))
            ax->pick.ev = ux_assets_pick_ev_cancel;
        else if (ui_button_event(&ax->ui.pick_apply))
            ax->pick.ev = ux_assets_pick_ev_apply;
    }

    ux_assets_event_filters(ax);

    uint64_t grid_ev = ui_tile_grid_event(&ax->ui.grid);
    if (ui_tile_grid_activated(&ax->ui.grid)) {
        asset_id sel = ui_tile_grid_selected(&ax->ui.grid);
        if (sel) {
            if (ax->pick.active) {
                ax->pick.preview_asset = sel;
                ax->pick.ev = ux_assets_pick_ev_apply;
            }
            else {
                ax->activated_asset = sel;
                session_set_selected_asset(sel);
            }
        }
    }
    else if (ax->pick.active && grid_ev && !ui_tile_grid_context_id(&ax->ui.grid)) {
        ax->pick.preview_asset = (asset_id) grid_ev;
        if (ax->pick.ev == ux_assets_pick_ev_none)
            ax->pick.ev = ux_assets_pick_ev_preview;
    }
    else if (!ax->pick.active && grid_ev) {
        session_set_selected_asset(ux_assets_selected());
    }
    if (ax->ui.grid.scroll.y.off != ax->last_scroll_y) {
        ax->last_scroll_y = ax->ui.grid.scroll.y.off;
        ux_assets_bump_vgen(ax);
    }

    asset_id ctx_id = ui_tile_grid_context_id(&ax->ui.grid);
    if (ctx_id) ux_assets_open_menu(ax, ctx_id);

    ux_assets_poll_cmds(ax);

    if (ax->packs_dirty) {
        ux_assets_sync_packs(ax);
        ux_assets_sync_tags(ax);
        ax->packs_dirty = false;
    }
    if (ax->query_dirty) ux_assets_run_query(ax);
    ux_assets_flush_ui_cfg(ax, false);
    ux_assets_update_progress(ax);
    ux_assets_preview_update(ax);
}

static void ux_assets_layout(void *state, struct rect area)
{
    struct ux_assets *ax = state;
    ux_assets_apply_filter_splits(ax, ui_panel_content_rect(ax->ui.panel, area).h, false);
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
    if (str_eq(elem, str_lit("menu")))
        return ux_assets_owns_menu(ax) ? ui_menu_rect(0) : rect_nil();

    struct rect r = ui_modal_elem(&ax->ui.tags.modal, elem);
    if (!rect_is_nil(r)) return r;

    if (ux_assets_libs_is_open(ax)) {
        r = ux_assets_libs_elem(ax, elem);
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
    ui_modal_list_ids(&ax->ui.tags.modal, out);
    ux_assets_libs_elem_list(ax, out);
}

struct assets_db *ux_assets_db(void)
{
    return session_assets_db();
}

void ux_assets_set_db(struct assets_db *owned)
{
    struct ux_assets *ax = ux_state(ux_view_assets);

    ux_assets_close_popups(ax);
    ux_assets_pick_reset(ax);

    assets_query_res_free(&ax->res);
    session_set_assets_db(owned);

    strbuf_clear(&ax->loaded_ctx);
    ax->loaded_default_kind = asset_kind_nil;
    ax->activated_asset = asset_id_nil;
    ui_input_clear(&ax->ui.search);
    ux_assets_restore_ui_cfg(ax);
    ui_tile_grid_deselect(&ax->ui.grid);
    ui_scroll_to(&ax->ui.grid.scroll, 0, 0);
    ax->last_scroll_y = 0;

    ux_assets_sync_tile_size(ax);
    ux_assets_refresh(ax);
}

void ux_assets_set_context(struct str context, enum asset_kind default_kind)
{
    struct ux_assets *ax = ux_state(ux_view_assets);
    session_set_assets_ctx(context, default_kind);
    ux_assets_sync_ctx(ax);
}

struct str ux_assets_context(void)
{
    return session_assets_ctx();
}

asset_id ux_assets_selected(void)
{
    const struct ux_assets *ax = ux_state(ux_view_assets);
    if (!session_assets_db()) return asset_id_nil;
    asset_id id = ui_tile_grid_selected(&ax->ui.grid);
    if (!id || assets_db_result_pos(&ax->res, id) == SIZE_MAX) return asset_id_nil;
    return id;
}

bool ux_assets_selected_info(struct assets_info *out)
{
    assert(out);
    *out = (struct assets_info) {0};
    struct assets_db *db = session_assets_db();
    asset_id id = ux_assets_selected();
    return db && id && assets_db_info(db, id, out);
}

asset_id ux_assets_poll_activated(void)
{
    struct ux_assets *ax = ux_state(ux_view_assets);
    asset_id id = ax->activated_asset;
    ax->activated_asset = asset_id_nil;
    return id;
}

void ux_assets_begin_pick(struct ux_assets_pick_opts opts)
{
    struct ux_assets *ax = ux_state(ux_view_assets);

    ux_assets_set_context(opts.context, opts.default_kind);
    if (ax->query_dirty) ux_assets_run_query(ax);

    ax->pick.active = true;
    ax->pick.initial_asset = opts.initial_asset;
    ax->pick.preview_asset = opts.initial_asset;
    ax->pick.ev = ux_assets_pick_ev_none;
    ax->activated_asset = asset_id_nil;

    strbuf_set(ui_set(&ax->ui.pick_target), opts.target_label);
    ui_widget_disabled(&ax->ui.pick_apply, opts.initial_asset == asset_id_nil);

    ax->ui.panel->s = &ui_st.panel.docked_pick;
    ax->ui.grid.s = &ui_st.tile_grid_pick;
    ui_node_visible(&ax->ui.panel->layout, ax->pick_banner, true);
    ux_assets_preview_reset(ax);

    if (opts.initial_asset) (void) ui_tile_grid_select(&ax->ui.grid, opts.initial_asset);
    else ui_tile_grid_deselect(&ax->ui.grid);
}

void ux_assets_end_pick(void)
{
    struct ux_assets *ax = ux_state(ux_view_assets);
    if (!ax->pick.active) return;
    ux_assets_pick_reset(ax);
}

bool ux_assets_is_picking(void)
{
    const struct ux_assets *ax = ux_state(ux_view_assets);
    return ax->pick.active;
}

void ux_assets_set_pick_can_apply(bool can_apply)
{
    struct ux_assets *ax = ux_state(ux_view_assets);
    if (!ax->pick.active) return;
    ui_widget_disabled(&ax->ui.pick_apply, !can_apply);
}

enum ux_assets_pick_ev ux_assets_poll_pick(asset_id *asset_out)
{
    if (asset_out) *asset_out = asset_id_nil;
    struct ux_assets *ax = ux_state(ux_view_assets);
    if (!ax->pick.active) return ux_assets_pick_ev_none;

    enum ux_assets_pick_ev ev = ax->pick.ev;
    ax->pick.ev = ux_assets_pick_ev_none;
    if (ev != ux_assets_pick_ev_none && asset_out)
        *asset_out = ax->pick.preview_asset;
    return ev;
}
