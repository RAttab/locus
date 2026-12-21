/* libs.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void panels_assets_libs_modal_event(struct ui_modal *);


// -----------------------------------------------------------------------------
// tables & constants
// -----------------------------------------------------------------------------

constexpr unit panels_assets_libs_w = 680;
constexpr unit panels_assets_libs_h = 560;
constexpr unit panels_assets_libs_min_w = 480;
constexpr unit panels_assets_libs_min_h = 400;
constexpr unit panels_assets_libs_kind_w = 96;
constexpr unit panels_assets_libs_filter_w = 200;
constexpr unit panels_assets_libs_prog_w = 130;

static const struct ui_dropdown_item panels_assets_libs_kinds[] = {
    { .id = asset_kind_nil + 1U,    .text = "Pack" },
    { .id = asset_kind_object + 1U, .text = "Object" },
    { .id = asset_kind_floor + 1U,  .text = "Floor" },
    { .id = asset_kind_path + 1U,   .text = "Path" },
    { .id = asset_kind_wall + 1U,   .text = "Wall" },
    { .id = asset_kind_portal + 1U, .text = "Portal" },
    { .id = asset_kind_light + 1U,  .text = "Light" },
};

static uint64_t panels_assets_libs_kind_dd_id(enum asset_kind kind)
{
    return (uint64_t) kind + 1U;
}

static enum asset_kind panels_assets_libs_kind_from_dd(uint64_t id)
{
    return (id > 0 && id <= asset_kind_len)
        ? (enum asset_kind) (id - 1U)
        : asset_kind_nil;
}

static struct str panels_assets_libs_kind_label(enum asset_kind kind)
{
    return kind == asset_kind_nil ? str_lit("Pack") : asset_kind_label(kind);
}

static const struct ui_table_col panels_assets_root_cols[] = {
    { .title = "ID",   .w = { .kind = ui_len_px,   .px = 110 },   .align = ui_table_left,  .sortable = true },
    { .title = "Path", .w = { .kind = ui_len_grow, .val = 1.5f }, .align = ui_table_left,  .sortable = true, .mono = true },
    { .title = "Kind", .w = { .kind = ui_len_px,   .px = 76 },    .align = ui_table_right, .sortable = true },
};

static const struct ui_table_col panels_assets_pack_cols[] = {
    { .title = "",       .w = { .kind = ui_len_px,   .px = 30 },   .sortable = true, .checkbox = true,
      .tooltip = "Enable or disable pack" },
    { .title = "Pack",   .w = { .kind = ui_len_grow, .val = 1.4f }, .align = ui_table_left,  .sortable = true },
    { .title = "Author", .w = { .kind = ui_len_px,   .px = 120 },   .align = ui_table_left,  .sortable = true },
    { .title = "Assets", .w = { .kind = ui_len_px,   .px = 64 },    .align = ui_table_right, .sortable = true, .mono = true },
};

static const struct ui_modal_ops panels_assets_libs_modal_ops = {
    .event = panels_assets_libs_modal_event,
};


// -----------------------------------------------------------------------------
// refresh & sync
// -----------------------------------------------------------------------------

static void panels_assets_libs_sync_root_ctrls(struct panels_assets *ax)
{
    const struct assets_cfg *cfg = assets_db_cfg(session_assets_db());
    uint64_t sel = ui_table_selected(&ax->ui.libs.roots);
    size_t ix = sel ? (size_t) (sel - 1U) : SIZE_MAX;

    if (ix >= cfg->roots.len) {
        strbuf_clear(&ax->libs.selected_root_id);
        ui_widget_disable(&ax->ui.libs.remove);
        return;
    }

    const struct assets_root_cfg *r = &cfg->roots.v[ix];
    strbuf_set(&ax->libs.selected_root_id, strbuf_str(&r->id));
    ui_widget_disabled(&ax->ui.libs.remove, r->implicit);

    (void) ui_dropdown_select(&ax->ui.libs.kind_dd, panels_assets_libs_kind_dd_id(r->default_kind));
}

static void panels_assets_libs_sync_pack_ctrls(struct panels_assets *ax)
{
    struct assets_db *db = session_assets_db();
    uint64_t sel = ui_table_selected(&ax->ui.libs.packs);
    size_t ix = sel ? (size_t) (sel - 1U) : SIZE_MAX;
    struct assets_pack_info p = {0};

    if (ix >= assets_db_pack_count(db) || !assets_db_pack_at(db, ix, &p)) {
        strbuf_clear(&ax->libs.selected_pack_id);
        return;
    }

    strbuf_set(&ax->libs.selected_pack_id, p.pack_id);
}

struct panels_assets_libs_root_sort
{
    const struct assets_cfg *cfg;
    size_t col;
    enum ui_table_sort_dir dir;
};

static int panels_assets_libs_root_cmp(const void *a_raw, const void *b_raw, void *ctx_raw)
{
    const struct panels_assets_libs_root_sort *ctx = ctx_raw;
    size_t ia = *(const size_t *) a_raw;
    size_t ib = *(const size_t *) b_raw;
    const struct assets_root_cfg *ra = &ctx->cfg->roots.v[ia];
    const struct assets_root_cfg *rb = &ctx->cfg->roots.v[ib];

    int cmp = 0;
    if (ctx->col == 1U) {
        cmp = str_cmp_ci_tie(strbuf_str(&ra->path), strbuf_str(&rb->path));
    }
    else if (ctx->col == 2U) {
        cmp = str_cmp_ci_tie(
                panels_assets_libs_kind_label(ra->default_kind),
                panels_assets_libs_kind_label(rb->default_kind));
    }

    if (cmp == 0) cmp = str_cmp_ci_tie(strbuf_str(&ra->id), strbuf_str(&rb->id));
    if (cmp == 0) cmp = (ia > ib) - (ia < ib);
    return (ctx->dir == ui_table_sort_desc) ? -cmp : cmp;
}

static void panels_assets_libs_refresh_roots(struct panels_assets *ax)
{
    const struct assets_cfg *cfg = assets_db_cfg(session_assets_db());
    ui_table_clear(&ax->ui.libs.roots);

    locus_cleanup(arr_cleanup) arr(size_t) order = {0};
    arr_reserve(&order, cfg->roots.len);
    for (size_t i = 0; i < cfg->roots.len; ++i) arr_push(&order, i);

    enum ui_table_sort_dir dir = ui_table_sort_dir(&ax->ui.libs.roots);
    if (dir != ui_table_sort_none) {
        struct panels_assets_libs_root_sort ctx = {
            .cfg = cfg,
            .col = ui_table_sort_col(&ax->ui.libs.roots),
            .dir = dir,
        };
        arr_sort_r(&order, panels_assets_libs_root_cmp, &ctx);
    }

    uint64_t match = 0;
    for (size_t i = 0; i < order.len; ++i) {
        size_t orig_ix = order.v[i];
        const struct assets_root_cfg *r = &cfg->roots.v[orig_ix];
        uint64_t user = (uint64_t) (orig_ix + 1U);
        size_t row = ui_table_add_opts(&ax->ui.libs.roots, user, (struct ui_table_row_opts) {
            .icon = r->implicit ? icon_lock : icon_folder,
        });
        strbuf_set(ui_table_cell(&ax->ui.libs.roots, row, 0), strbuf_str(&r->id));
        strbuf_set(ui_table_cell(&ax->ui.libs.roots, row, 1), strbuf_str(&r->path));
        strbuf_set(ui_table_cell(&ax->ui.libs.roots, row, 2),
                panels_assets_libs_kind_label(r->default_kind));

        if (!strbuf_empty(&ax->libs.selected_root_id) &&
            str_eq(strbuf_str(&r->id), strbuf_str(&ax->libs.selected_root_id))) {
            match = user;
        }
    }

    if (!match && order.len) match = (uint64_t) (order.v[0] + 1U);
    if (match) (void) ui_table_select(&ax->ui.libs.roots, match);
    else ui_table_deselect(&ax->ui.libs.roots);
    panels_assets_libs_sync_root_ctrls(ax);
}

struct panels_assets_libs_pack_row
{
    size_t orig_ix;
    struct assets_pack_info info;
};

struct panels_assets_libs_pack_sort
{
    size_t col;
    enum ui_table_sort_dir dir;
};

static struct str panels_assets_libs_pack_display(const struct assets_pack_info *p)
{
    return p->name.len ? p->name : p->pack_id;
}

static int panels_assets_libs_pack_cmp(const void *a_raw, const void *b_raw, void *ctx_raw)
{
    const struct panels_assets_libs_pack_sort *ctx = ctx_raw;
    const struct assets_pack_info *pa = &((const struct panels_assets_libs_pack_row *) a_raw)->info;
    const struct assets_pack_info *pb = &((const struct panels_assets_libs_pack_row *) b_raw)->info;
    struct str na = panels_assets_libs_pack_display(pa);
    struct str nb = panels_assets_libs_pack_display(pb);

    int cmp = 0;
    if (ctx->col == 0U) {
        cmp = (int) pa->disabled - (int) pb->disabled;
    }
    else if (ctx->col == 2U) {
        cmp = str_cmp_ci_tie(pa->author, pb->author);
    }
    else if (ctx->col == 3U) {
        cmp = (pa->entry_count > pb->entry_count) - (pa->entry_count < pb->entry_count);
    }

    if (cmp == 0) cmp = str_cmp_ci_tie(na, nb);
    if (cmp == 0) cmp = str_cmp_ci_tie(pa->pack_id, pb->pack_id);
    return (ctx->dir == ui_table_sort_desc) ? -cmp : cmp;
}

static bool panels_assets_libs_pack_matches(const struct assets_pack_info *p, struct str q)
{
    if (!q.len) return true;
    struct str disp = panels_assets_libs_pack_display(p);
    return str_contains_ci(disp, q)
        || str_contains_ci(p->pack_id, q)
        || str_contains_ci(p->author, q);
}

static void panels_assets_libs_refresh_packs(struct panels_assets *ax)
{
    struct assets_db *db = session_assets_db();
    size_t n_packs = assets_db_pack_count(db);
    struct str filter = str_trim(strbuf_str(&ax->ui.libs.pack_filter.buf));
    ui_table_clear(&ax->ui.libs.packs);

    locus_cleanup(arr_cleanup) arr(struct panels_assets_libs_pack_row) rows = {0};
    arr_reserve(&rows, n_packs);
    for (size_t i = 0; i < n_packs; ++i) {
        struct assets_pack_info p = {0};
        if (!assets_db_pack_at(db, i, &p)) continue;
        if (!panels_assets_libs_pack_matches(&p, filter)) continue;
        arr_push(&rows, (struct panels_assets_libs_pack_row) { .orig_ix = i, .info = p });
    }

    enum ui_table_sort_dir dir = ui_table_sort_dir(&ax->ui.libs.packs);
    if (dir != ui_table_sort_none) {
        struct panels_assets_libs_pack_sort ctx = {
            .col = ui_table_sort_col(&ax->ui.libs.packs),
            .dir = dir,
        };
        arr_sort_r(&rows, panels_assets_libs_pack_cmp, &ctx);
    }

    uint64_t match = 0;
    for (size_t i = 0; i < rows.len; ++i) {
        const struct assets_pack_info *p = &rows.v[i].info;
        uint64_t user = (uint64_t) (rows.v[i].orig_ix + 1U);
        size_t row = ui_table_add_opts(&ax->ui.libs.packs, user, (struct ui_table_row_opts) {
            .checked = !p->disabled,
        });
        strbuf_set(ui_table_cell(&ax->ui.libs.packs, row, 1), panels_assets_libs_pack_display(p));
        strbuf_set(ui_table_cell(&ax->ui.libs.packs, row, 2),
                p->author.len ? p->author : str_lit("\xe2\x80\x94"));
        strbuf_setf(ui_table_cell(&ax->ui.libs.packs, row, 3), "%u", p->entry_count);

        if (!strbuf_empty(&ax->libs.selected_pack_id) &&
            str_eq(p->pack_id, strbuf_str(&ax->libs.selected_pack_id))) {
            match = user;
        }
    }

    if (!match && rows.len) match = (uint64_t) (rows.v[0].orig_ix + 1U);
    if (match) (void) ui_table_select(&ax->ui.libs.packs, match);
    else ui_table_deselect(&ax->ui.libs.packs);
    panels_assets_libs_sync_pack_ctrls(ax);
}

static void panels_assets_libs_update_progress(struct panels_assets *ax)
{
    struct assets_db *db = session_assets_db();
    struct assets_progress p = assets_db_progress(db);
    struct strbuf *dst = ui_set(&ax->ui.libs.status);

    ui_widget_visible(&ax->ui.libs.prog, p.state == assets_scan_running);

    if (p.state == assets_scan_running) {
        if (p.sources_total > 0) {
            ui_progress_set_indeterminate(&ax->ui.libs.prog, false);
            ui_progress_set(&ax->ui.libs.prog, (float) p.sources_done / (float) p.sources_total);
            strbuf_setf(dst, "Scanning %u/%u (%u assets)\xe2\x80\xa6",
                    p.sources_done, p.sources_total, p.assets_done);
        }
        else {
            ui_progress_set_indeterminate(&ax->ui.libs.prog, true);
            strbuf_setf(dst, "Scanning (%u assets)\xe2\x80\xa6", p.assets_done);
        }
        return;
    }

    ui_progress_set_indeterminate(&ax->ui.libs.prog, false);
    if (p.state == assets_scan_error) {
        ui_progress_set(&ax->ui.libs.prog, 0.0f);
        strbuf_setf(dst, "Scan error (%u pack%s)", p.packs_error, p.packs_error == 1 ? "" : "s");
        return;
    }

    size_t n_roots = assets_db_cfg(db)->roots.len;
    size_t n_packs = assets_db_pack_count(db);
    ui_progress_set(&ax->ui.libs.prog, n_packs ? 1.0f : 0.0f);
    strbuf_setf(dst, "%zu root%s \xc2\xb7 %zu pack%s",
            n_roots, n_roots == 1 ? "" : "s",
            n_packs, n_packs == 1 ? "" : "s");
    if (p.packs_error > 0)
        strbuf_fmt(dst, " \xc2\xb7 %u err", p.packs_error);
}

static void panels_assets_libs_refresh_cache(struct panels_assets *ax)
{
    struct assets_db *db = session_assets_db();
    struct assets_cache_stats st = assets_db_thumb_cache_stats(db);
    struct strbuf *dst = ui_set(&ax->ui.libs.cache_info);
    strbuf_clear(dst);
    (void) file_fmt_size(dst, st.bytes);
    strbuf_fmt(dst, " \xc2\xb7 %zu file%s", st.files, st.files == 1 ? "" : "s");
    ui_widget_disabled(&ax->ui.libs.cache_clear, st.files == 0 && st.bytes == 0);
    ax->libs.last_thumbs_gen = assets_db_progress(db).thumbs_gen;
}

static void panels_assets_libs_refresh(struct panels_assets *ax)
{
    ax->libs.last_gen = assets_db_gen(session_assets_db());
    panels_assets_libs_refresh_roots(ax);
    panels_assets_libs_refresh_packs(ax);
    panels_assets_libs_refresh_cache(ax);
    panels_assets_libs_update_progress(ax);
}

static void panels_assets_libs_on_roots_changed(struct panels_assets *ax)
{
    panels_assets_rescan();
    panels_assets_libs_refresh(ax);
    ax->query_dirty = true;
    ax->packs_dirty = true;
}

static void panels_assets_libs_toggle_pack(struct panels_assets *ax, uint64_t user)
{
    struct assets_db *db = session_assets_db();
    size_t ix = user ? (size_t) (user - 1U) : SIZE_MAX;
    struct assets_pack_info p = {0};
    if (ix >= assets_db_pack_count(db) || !assets_db_pack_at(db, ix, &p)) return;

    strbuf_set(&ax->libs.selected_pack_id, p.pack_id);
    (void) assets_db_set_pack_disabled(db, p.pack_id, !p.disabled);
    ax->last_gen = assets_db_gen(db);
    ax->query_dirty = true;
    ax->packs_dirty = true;
    panels_assets_libs_refresh(ax);
}


// -----------------------------------------------------------------------------
// modal events
// -----------------------------------------------------------------------------

static void panels_assets_libs_poll_folder(struct panels_assets *ax)
{
    enum ui_dialog_res res = ui_file_dialog_event(ax->ui.libs.folder_dlg);
    if (res != ui_dialog_ok) return;

    struct assets_db *db = session_assets_db();
    struct str path = ui_file_dialog_path(ax->ui.libs.folder_dlg);
    enum asset_kind kind = panels_assets_libs_kind_from_dd(ui_dropdown_selected(&ax->ui.libs.kind_dd));
    if (assets_db_add_root(db, path, kind)) {
        struct str root_id = assets_db_find_root_by_path(db, path);
        if (root_id.len) strbuf_set(&ax->libs.selected_root_id, root_id);
        panels_assets_libs_on_roots_changed(ax);
    }
}

static void panels_assets_libs_event_roots(struct panels_assets *ax)
{
    struct assets_db *db = session_assets_db();
    if (ui_button_event(&ax->ui.libs.add))
        ui_file_dialog_open(ax->ui.libs.folder_dlg, nullptr, nullptr);

    if (ui_button_event(&ax->ui.libs.remove) && !strbuf_empty(&ax->libs.selected_root_id)) {
        if (assets_db_remove_root(db, strbuf_str(&ax->libs.selected_root_id))) {
            strbuf_clear(&ax->libs.selected_root_id);
            panels_assets_libs_on_roots_changed(ax);
        }
    }

    if (ui_dropdown_event(&ax->ui.libs.kind_dd) && !strbuf_empty(&ax->libs.selected_root_id)) {
        enum asset_kind kind = panels_assets_libs_kind_from_dd(
                ui_dropdown_selected(&ax->ui.libs.kind_dd));
        if (assets_db_set_root_kind(db, strbuf_str(&ax->libs.selected_root_id), kind))
            panels_assets_libs_on_roots_changed(ax);
    }

    if (ui_table_event(&ax->ui.libs.roots)) panels_assets_libs_sync_root_ctrls(ax);
    if (ui_table_sort_changed(&ax->ui.libs.roots)) panels_assets_libs_refresh_roots(ax);
}

static void panels_assets_libs_event_packs(struct panels_assets *ax)
{
    (void) ui_input_poll(&ax->ui.libs.pack_filter);
    struct str cur_filter = strbuf_str(&ax->ui.libs.pack_filter.buf);
    if (!str_eq(cur_filter, strbuf_str(&ax->libs.pack_filter_last))) {
        strbuf_set(&ax->libs.pack_filter_last, cur_filter);
        panels_assets_libs_refresh_packs(ax);
    }

    uint64_t ev_user = ui_table_event(&ax->ui.libs.packs);
    if (ev_user) {
        panels_assets_libs_sync_pack_ctrls(ax);
        if (ui_table_toggled(&ax->ui.libs.packs) || ui_table_activated(&ax->ui.libs.packs))
            panels_assets_libs_toggle_pack(ax, ev_user);
    }
    if (ui_table_sort_changed(&ax->ui.libs.packs)) panels_assets_libs_refresh_packs(ax);
}

static void panels_assets_libs_modal_event(struct ui_modal *m)
{
    struct panels_assets *ax = chrome_state(chrome_view_assets);
    assert(&ax->ui.libs.modal == m);

    struct assets_db *db = session_assets_db();
    if (panels_assets_poll_db(ax) || assets_db_gen(db) != ax->libs.last_gen)
        panels_assets_libs_refresh(ax);
    if (assets_db_progress(db).thumbs_gen != ax->libs.last_thumbs_gen)
        panels_assets_libs_refresh_cache(ax);

    panels_assets_libs_poll_folder(ax);

    if (ui_button_event(&ax->ui.libs.close)) {
        ui_modal_close(m);
        return;
    }
    if (ui_button_event(&ax->ui.libs.rescan)) panels_assets_rescan();
    if (ui_button_event(&ax->ui.libs.cache_clear)) {
        bool ok = assets_db_thumb_cache_clear(db);
        panels_assets_bump_vgen(ax);
        panels_assets_libs_refresh_cache(ax);
        chrome_log(ok ? st_info : st_warn,
                ok ? "thumbnail cache cleared" : "failed to clear thumbnail cache");
        engine_redraw();
    }

    panels_assets_libs_event_roots(ax);
    panels_assets_libs_event_packs(ax);
    panels_assets_libs_update_progress(ax);
}


// -----------------------------------------------------------------------------
// init / free / open / close / elem
// -----------------------------------------------------------------------------

static void panels_assets_libs_init_widgets(struct panels_assets *ax)
{
    ax->ui.libs.modal = ui_modal(
            .title = "Libraries & Packs",
            .id = "libs_modal",
            .size = make_dim(panels_assets_libs_w, panels_assets_libs_h),
            .min_size = make_dim(panels_assets_libs_min_w, panels_assets_libs_min_h),
            .closable = true,
            .resizable = true,
            .ops = &panels_assets_libs_modal_ops);
    ax->ui.libs.folder_dlg = ui_file_dialog_alloc(
            .mode = ui_file_folder,
            .title = "Add Library Folder");
    ax->ui.libs.kind_dd = ui_dropdown(
            .items = panels_assets_libs_kinds,
            .len = array_len(panels_assets_libs_kinds),
            .selected = asset_kind_nil + 1U,
            .id = "libs_kind",
            .tooltip = "Pack (multi-kind packs/folders) or default kind for raw images");
    ax->ui.libs.add = ui_button(
            .text = "Add Folder...", .icon = icon_folder_open, .id = "libs_add");
    ax->ui.libs.remove = ui_button(
            .text = "Remove", .icon = icon_trash, .variant = ui_btn_danger, .id = "libs_remove");
    ax->ui.libs.roots = ui_table(
            .cols = panels_assets_root_cols,
            .cols_len = array_len(panels_assets_root_cols),
            .sort_col = 0,
            .sort_dir = ui_table_sort_asc,
            .id = "libs_roots");
    ax->ui.libs.pack_filter = ui_input(
            .placeholder = "Filter packs...",
            .id = "libs_pack_filter",
            .tooltip = "Filter discovered packs by name or author");
    ax->ui.libs.packs = ui_table(
            .cols = panels_assets_pack_cols,
            .cols_len = array_len(panels_assets_pack_cols),
            .sort_col = 1,
            .sort_dir = ui_table_sort_asc,
            .id = "libs_packs");
    ax->ui.libs.cache_info = ui_label(
            .str = ui_str_buf_new(64), .variant = ui_label_muted, .id = "libs_cache_info");
    ax->ui.libs.cache_clear = ui_button(
            .text = "Clear Cache",
            .icon = icon_trash,
            .variant = ui_btn_danger,
            .id = "libs_cache_clear",
            .tooltip = "Delete cached WebP thumbnails from disk and GPU memory");
    ax->ui.libs.prog = ui_progress(.id = "libs_prog");
    ax->ui.libs.status = ui_label(
            .str = ui_str_buf_new(64), .variant = ui_label_muted, .id = "libs_status");
    ax->ui.libs.rescan = ui_button(.text = "Rescan", .icon = icon_refresh, .id = "libs_rescan");
    ax->ui.libs.close = ui_button(.text = "Close", .variant = ui_btn_primary, .id = "libs_close");
}

static void panels_assets_libs_build_layout(struct panels_assets *ax)
{
    ui_layout_build(ui_modal_panel(&ax->ui.libs.modal)) {
        ui_col(.gap = ui_gap_md, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_header("Library Roots");
                ui_spacer();
                ui_item(&ax->ui.libs.kind_dd, .w = ui_px(panels_assets_libs_kind_w));
                ui_item(&ax->ui.libs.add);
                ui_item(&ax->ui.libs.remove);
            }
            ui_item(&ax->ui.libs.roots, .w = ui_grow(1), .h = ui_grow(1));
            ui_rule();
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_header("Discovered Packs");
                ui_spacer();
                ui_item(&ax->ui.libs.pack_filter, .w = ui_px(panels_assets_libs_filter_w));
            }
            ui_item(&ax->ui.libs.packs, .w = ui_grow(1), .h = ui_grow(2));
            ui_rule();
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_header("Thumbnail Cache");
                ui_item(&ax->ui.libs.cache_info, .w = ui_grow(1));
                ui_item(&ax->ui.libs.cache_clear);
            }
            ui_rule();
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&ax->ui.libs.prog, .w = ui_px(panels_assets_libs_prog_w));
                ui_item(&ax->ui.libs.status, .w = ui_grow(1));
                ui_item(&ax->ui.libs.rescan);
                ui_item(&ax->ui.libs.close);
            }
        }
    }
}

static void panels_assets_libs_init(struct panels_assets *ax)
{
    panels_assets_libs_init_widgets(ax);
    panels_assets_libs_build_layout(ax);
}

static void panels_assets_libs_free(struct panels_assets *ax)
{
    ui_file_dialog_free(ax->ui.libs.folder_dlg);
    ax->ui.libs.folder_dlg = nullptr;
    ui_modal_free(&ax->ui.libs.modal);
    strbuf_free(&ax->libs.selected_root_id);
    strbuf_free(&ax->libs.selected_pack_id);
    strbuf_free(&ax->libs.pack_filter_last);
}

static void panels_assets_libs_open(struct panels_assets *ax)
{
    if (ui_modal_is_open(&ax->ui.libs.modal)) return;
    ui_menu_close_popup();
    panels_assets_preview_reset(ax);
    panels_assets_libs_refresh(ax);
    (void) ui_modal_open(&ax->ui.libs.modal);
}

static void panels_assets_libs_close(struct panels_assets *ax)
{
    ui_file_dialog_close(ax->ui.libs.folder_dlg);
    ui_modal_close(&ax->ui.libs.modal);
}

static bool panels_assets_libs_is_open(const struct panels_assets *ax)
{
    return ui_modal_is_open(&ax->ui.libs.modal);
}

static struct rect panels_assets_libs_elem(const struct panels_assets *ax, struct str elem)
{
    struct rect fd_r = ui_file_dialog_elem_prefixed(ax->ui.libs.folder_dlg, elem);
    if (!rect_is_nil(fd_r)) return fd_r;
    return ui_modal_elem(&ax->ui.libs.modal, elem);
}

static void panels_assets_libs_elem_list(struct panels_assets *ax, ui_id_arr *out)
{
    ui_modal_list_ids(&ax->ui.libs.modal, out);
    ui_file_dialog_list_ids(ax->ui.libs.folder_dlg, out);
}
