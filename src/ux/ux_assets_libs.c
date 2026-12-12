/* ux_assets_libs.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_assets_libs_modal_event(struct ui_modal *);


// -----------------------------------------------------------------------------
// tables & constants
// -----------------------------------------------------------------------------

constexpr unit ux_assets_libs_w = 680;
constexpr unit ux_assets_libs_h = 520;
constexpr unit ux_assets_libs_min_w = 480;
constexpr unit ux_assets_libs_min_h = 360;

static const struct ui_dropdown_item ux_assets_libs_kinds[] = {
    { asset_kind_object, "Object", icon_nil, false },
    { asset_kind_floor,  "Floor",  icon_nil, false },
    { asset_kind_path,   "Path",   icon_nil, false },
    { asset_kind_wall,   "Wall",   icon_nil, false },
    { asset_kind_portal, "Portal", icon_nil, false },
    { asset_kind_light,  "Light",  icon_nil, false },
};

static const struct ui_table_col ux_assets_root_cols[] = {
    { .title = "ID",   .w = { .kind = ui_len_px,   .px = 110 },  .align = ui_table_left },
    { .title = "Path", .w = { .kind = ui_len_grow, .val = 1.5f }, .align = ui_table_left, .mono = true },
    { .title = "Kind", .w = { .kind = ui_len_px,   .px = 76 },   .align = ui_table_right },
};

static const struct ui_table_col ux_assets_pack_cols[] = {
    { .title = "Pack",   .w = { .kind = ui_len_grow, .val = 1.4f }, .align = ui_table_left },
    { .title = "Author", .w = { .kind = ui_len_px,   .px = 120 },   .align = ui_table_left },
    { .title = "Assets", .w = { .kind = ui_len_px,   .px = 64 },    .align = ui_table_right, .mono = true },
    { .title = "State",  .w = { .kind = ui_len_px,   .px = 76 },    .align = ui_table_right },
};

static const struct ui_modal_ops ux_assets_libs_modal_ops = {
    .event = ux_assets_libs_modal_event,
};


// -----------------------------------------------------------------------------
// refresh & sync
// -----------------------------------------------------------------------------

static void ux_assets_libs_sync_root_ctrls(struct ux_assets *ax)
{
    const struct assets_cfg *cfg = assets_db_cfg(ax->db);
    uint64_t sel = ui_table_selected(&ax->libs.roots);
    size_t ix = sel ? (size_t) (sel - 1U) : SIZE_MAX;

    if (ix >= cfg->roots.len) {
        strbuf_clear(&ax->libs.selected_root_id);
        ui_widget_disable(&ax->libs.remove);
        return;
    }

    const struct assets_root_cfg *r = &cfg->roots.v[ix];
    strbuf_set(&ax->libs.selected_root_id, strbuf_str(&r->id));
    ui_widget_disabled(&ax->libs.remove, r->implicit);

    enum asset_kind kind = r->default_kind ? r->default_kind : asset_kind_object;
    (void) ui_dropdown_select(&ax->libs.kind_dd, (uint64_t) kind);
}

static void ux_assets_libs_sync_pack_ctrls(struct ux_assets *ax)
{
    uint64_t sel = ui_table_selected(&ax->libs.packs);
    size_t ix = sel ? (size_t) (sel - 1U) : SIZE_MAX;
    struct assets_pack_info p = {0};

    if (ix >= assets_db_pack_count(ax->db) || !assets_db_pack_at(ax->db, ix, &p)) {
        strbuf_clear(&ax->libs.selected_pack_id);
        ui_checkbox_set_checked(&ax->libs.pack_enabled, false);
        ui_widget_disable(&ax->libs.pack_enabled);
        return;
    }

    strbuf_set(&ax->libs.selected_pack_id, p.pack_id);
    ui_widget_enable(&ax->libs.pack_enabled);
    ui_checkbox_set_checked(&ax->libs.pack_enabled, !p.disabled);
}

static void ux_assets_libs_refresh_roots(struct ux_assets *ax)
{
    const struct assets_cfg *cfg = assets_db_cfg(ax->db);
    ui_table_clear(&ax->libs.roots);

    uint64_t match = 0;
    for (size_t i = 0; i < cfg->roots.len; ++i) {
        const struct assets_root_cfg *r = &cfg->roots.v[i];
        uint64_t user = (uint64_t) (i + 1U);
        size_t row = ui_table_add_opts(&ax->libs.roots, user, (struct ui_table_row_opts) {
            .icon = r->implicit ? icon_lock : icon_folder,
        });
        strbuf_set(ui_table_cell(&ax->libs.roots, row, 0), strbuf_str(&r->id));
        strbuf_set(ui_table_cell(&ax->libs.roots, row, 1), strbuf_str(&r->path));
        strbuf_set_cstr(ui_table_cell(&ax->libs.roots, row, 2),
                asset_kind_label(r->default_kind));

        if (!strbuf_empty(&ax->libs.selected_root_id) &&
            str_eq(strbuf_str(&r->id), strbuf_str(&ax->libs.selected_root_id))) {
            match = user;
        }
    }

    if (!match && cfg->roots.len) match = 1U;
    if (match) (void) ui_table_select(&ax->libs.roots, match);
    else ui_table_deselect(&ax->libs.roots);
    ux_assets_libs_sync_root_ctrls(ax);
}

static void ux_assets_libs_refresh_packs(struct ux_assets *ax)
{
    size_t n_packs = assets_db_pack_count(ax->db);
    ui_table_clear(&ax->libs.packs);

    uint64_t match = 0;
    for (size_t i = 0; i < n_packs; ++i) {
        struct assets_pack_info p = {0};
        if (!assets_db_pack_at(ax->db, i, &p)) continue;

        uint64_t user = (uint64_t) (i + 1U);
        size_t row = ui_table_add_opts(&ax->libs.packs, user, (struct ui_table_row_opts) {
            .icon = p.disabled ? icon_eye_off : icon_check,
        });
        strbuf_set(ui_table_cell(&ax->libs.packs, row, 0), p.name.len ? p.name : p.pack_id);
        strbuf_set(ui_table_cell(&ax->libs.packs, row, 1),
                p.author.len ? p.author : str_lit("\xe2\x80\x94"));
        strbuf_setf(ui_table_cell(&ax->libs.packs, row, 2), "%u", p.entry_count);
        strbuf_set_cstr(ui_table_cell(&ax->libs.packs, row, 3),
                p.disabled ? "Disabled" : "Enabled");

        if (!strbuf_empty(&ax->libs.selected_pack_id) &&
            str_eq(p.pack_id, strbuf_str(&ax->libs.selected_pack_id))) {
            match = user;
        }
    }

    if (!match && n_packs) match = 1U;
    if (match) (void) ui_table_select(&ax->libs.packs, match);
    else ui_table_deselect(&ax->libs.packs);
    ux_assets_libs_sync_pack_ctrls(ax);
}

static void ux_assets_libs_update_progress(struct ux_assets *ax)
{
    struct assets_progress p = assets_db_progress(ax->db);
    struct strbuf *dst = ui_set(&ax->libs.status);

    if (p.state == assets_scan_running) {
        if (p.sources_total > 0) {
            ui_progress_set_indeterminate(&ax->libs.prog, false);
            ui_progress_set(&ax->libs.prog, (float) p.sources_done / (float) p.sources_total);
            strbuf_setf(dst, "Scanning %u/%u (%u assets)\xe2\x80\xa6",
                    p.sources_done, p.sources_total, p.assets_done);
        }
        else {
            ui_progress_set_indeterminate(&ax->libs.prog, true);
            strbuf_setf(dst, "Scanning (%u assets)\xe2\x80\xa6", p.assets_done);
        }
        return;
    }

    ui_progress_set_indeterminate(&ax->libs.prog, false);
    if (p.state == assets_scan_error) {
        ui_progress_set(&ax->libs.prog, 0.0f);
        strbuf_setf(dst, "Scan error (%u pack%s)", p.packs_error, p.packs_error == 1 ? "" : "s");
        return;
    }

    size_t n_roots = assets_db_cfg(ax->db)->roots.len;
    size_t n_packs = assets_db_pack_count(ax->db);
    ui_progress_set(&ax->libs.prog, n_packs ? 1.0f : 0.0f);
    strbuf_setf(dst, "%zu root%s \xc2\xb7 %zu pack%s",
            n_roots, n_roots == 1 ? "" : "s",
            n_packs, n_packs == 1 ? "" : "s");
    if (p.packs_error > 0)
        strbuf_fmt(dst, " \xc2\xb7 %u err", p.packs_error);
}

static void ux_assets_libs_refresh(struct ux_assets *ax)
{
    ax->libs.last_gen = assets_db_gen(ax->db);
    ux_assets_libs_refresh_roots(ax);
    ux_assets_libs_refresh_packs(ax);
    ux_assets_libs_update_progress(ax);
}

static void ux_assets_libs_set_selected_pack_disabled(struct ux_assets *ax, bool disabled)
{
    if (strbuf_empty(&ax->libs.selected_pack_id)) return;
    (void) assets_db_set_pack_disabled(ax->db, strbuf_str(&ax->libs.selected_pack_id), disabled);
    ax->last_gen = assets_db_gen(ax->db);
    ax->query_dirty = true;
    ax->packs_dirty = true;
    ux_assets_libs_refresh(ax);
}


// -----------------------------------------------------------------------------
// modal events
// -----------------------------------------------------------------------------

static void ux_assets_libs_poll_folder(struct ux_assets *ax)
{
    enum ui_dialog_res res = ui_file_dialog_event(ax->libs.folder_dlg);
    if (res != ui_dialog_ok) return;

    struct str path = ui_file_dialog_path(ax->libs.folder_dlg);
    enum asset_kind kind = (enum asset_kind) ui_dropdown_selected(&ax->libs.kind_dd);
    if (assets_db_add_root(ax->db, path, kind)) {
        const struct assets_cfg *cfg = assets_db_cfg(ax->db);
        if (cfg->roots.len)
            strbuf_set(&ax->libs.selected_root_id, strbuf_str(&cfg->roots.v[cfg->roots.len - 1U].id));
        ux_assets_rescan(ax);
        ux_assets_libs_refresh(ax);
        ax->query_dirty = true;
        ax->packs_dirty = true;
    }
}

static void ux_assets_libs_event_roots(struct ux_assets *ax)
{
    if (ui_button_event(&ax->libs.add))
        ui_file_dialog_open(ax->libs.folder_dlg, nullptr, nullptr);

    if (ui_button_event(&ax->libs.remove) && !strbuf_empty(&ax->libs.selected_root_id)) {
        if (assets_db_remove_root(ax->db, strbuf_str(&ax->libs.selected_root_id))) {
            strbuf_clear(&ax->libs.selected_root_id);
            ux_assets_rescan(ax);
            ux_assets_libs_refresh(ax);
            ax->query_dirty = true;
            ax->packs_dirty = true;
        }
    }

    if (ui_dropdown_event(&ax->libs.kind_dd) && !strbuf_empty(&ax->libs.selected_root_id)) {
        enum asset_kind kind = (enum asset_kind) ui_dropdown_selected(&ax->libs.kind_dd);
        if (assets_db_set_root_kind(ax->db, strbuf_str(&ax->libs.selected_root_id), kind))
            ux_assets_libs_refresh(ax);
    }

    if (ui_table_event(&ax->libs.roots)) ux_assets_libs_sync_root_ctrls(ax);
}

static void ux_assets_libs_event_packs(struct ux_assets *ax)
{
    if (ui_table_event(&ax->libs.packs)) {
        ux_assets_libs_sync_pack_ctrls(ax);
        if (ui_table_activated(&ax->libs.packs))
            ux_assets_libs_set_selected_pack_disabled(ax, ui_checkbox_checked(&ax->libs.pack_enabled));
    }

    if (ui_checkbox_event(&ax->libs.pack_enabled))
        ux_assets_libs_set_selected_pack_disabled(ax, !ui_checkbox_checked(&ax->libs.pack_enabled));
}

static void ux_assets_libs_modal_event(struct ui_modal *m)
{
    struct ux_assets *ax = ux_state(ux_view_assets);
    assert(ax && &ax->libs.modal == m);

    if (ux_assets_poll_db(ax) || assets_db_gen(ax->db) != ax->libs.last_gen)
        ux_assets_libs_refresh(ax);

    ux_assets_libs_poll_folder(ax);

    if (ui_button_event(&ax->libs.close)) {
        ui_modal_close(m);
        return;
    }
    if (ui_button_event(&ax->libs.rescan)) ux_assets_rescan(ax);

    ux_assets_libs_event_roots(ax);
    ux_assets_libs_event_packs(ax);
    ux_assets_libs_update_progress(ax);
}


// -----------------------------------------------------------------------------
// init / free / open / close / elem
// -----------------------------------------------------------------------------

static void ux_assets_libs_init_widgets(struct ux_assets *ax)
{
    ax->libs.modal = ui_modal(
            .title = "Libraries & Packs",
            .id = "libs_modal",
            .size = make_dim(ux_assets_libs_w, ux_assets_libs_h),
            .min_size = make_dim(ux_assets_libs_min_w, ux_assets_libs_min_h),
            .closable = true,
            .resizable = true,
            .ops = &ux_assets_libs_modal_ops);
    ax->libs.folder_dlg = ui_file_dialog_alloc(
            .mode = ui_file_folder,
            .title = "Add Library Folder");
    ax->libs.hdr_roots = ui_label(.text = "Library Roots", .variant = ui_label_header);
    ax->libs.kind_dd = ui_dropdown(
            .items = ux_assets_libs_kinds,
            .len = array_len(ux_assets_libs_kinds),
            .selected = asset_kind_object,
            .id = "libs_kind",
            .tooltip = "Default kind for selected or added root");
    ax->libs.add = ui_button(
            .text = "Add Folder...", .icon = icon_folder_open, .id = "libs_add");
    ax->libs.remove = ui_button(
            .text = "Remove", .icon = icon_trash, .variant = ui_btn_danger, .id = "libs_remove");
    ax->libs.roots = ui_table(
            .cols = ux_assets_root_cols,
            .cols_len = array_len(ux_assets_root_cols),
            .id = "libs_roots");
    ax->libs.sep = ui_sep();
    ax->libs.hdr_packs = ui_label(.text = "Discovered Packs", .variant = ui_label_header);
    ax->libs.pack_enabled = ui_checkbox(
            .text = "Enabled", .id = "libs_pack_enabled", .tooltip = "Enable or disable selected pack");
    ax->libs.packs = ui_table(
            .cols = ux_assets_pack_cols,
            .cols_len = array_len(ux_assets_pack_cols),
            .id = "libs_packs");
    ax->libs.prog = ui_progress(.id = "libs_prog");
    ax->libs.status = ui_label(
            .str = ui_str_buf_new(64), .variant = ui_label_muted, .id = "libs_status");
    ax->libs.rescan = ui_button(.text = "Rescan", .icon = icon_refresh, .id = "libs_rescan");
    ax->libs.close = ui_button(.text = "Close", .variant = ui_btn_primary, .id = "libs_close");
}

static void ux_assets_libs_build_layout(struct ux_assets *ax)
{
    ui_layout_build(ui_modal_panel(&ax->libs.modal)) {
        ui_col(.gap = ui_gap_md, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&ax->libs.hdr_roots);
                ui_spacer();
                ui_item(&ax->libs.kind_dd, .w = ui_px(96));
                ui_item(&ax->libs.add);
                ui_item(&ax->libs.remove);
            }
            ui_item(&ax->libs.roots, .w = ui_grow(1), .h = ui_grow(1));
            ui_item(&ax->libs.sep);
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&ax->libs.hdr_packs);
                ui_spacer();
                ui_item(&ax->libs.pack_enabled);
            }
            ui_item(&ax->libs.packs, .w = ui_grow(1), .h = ui_grow(2));
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&ax->libs.prog, .w = ui_px(130));
                ui_item(&ax->libs.status, .w = ui_grow(1));
                ui_item(&ax->libs.rescan);
                ui_item(&ax->libs.close);
            }
        }
    }
}

static void ux_assets_libs_init(struct ux_assets *ax)
{
    ux_assets_libs_init_widgets(ax);
    ux_assets_libs_build_layout(ax);
}

static void ux_assets_libs_free(struct ux_assets *ax)
{
    ui_file_dialog_free(ax->libs.folder_dlg);
    ax->libs.folder_dlg = nullptr;
    ui_modal_free(&ax->libs.modal);
    strbuf_free(&ax->libs.selected_root_id);
    strbuf_free(&ax->libs.selected_pack_id);
}

static void ux_assets_libs_open(struct ux_assets *ax)
{
    if (ui_modal_is_open(&ax->libs.modal)) return;
    ui_menu_close_popup();
    ux_assets_preview_reset(ax);
    ux_assets_libs_refresh(ax);
    (void) ui_modal_open(&ax->libs.modal);
}

static void ux_assets_libs_close(struct ux_assets *ax)
{
    ui_file_dialog_close(ax->libs.folder_dlg);
    ui_modal_close(&ax->libs.modal);
}

static bool ux_assets_libs_is_open(const struct ux_assets *ax)
{
    return ui_modal_is_open(&ax->libs.modal);
}

static struct rect ux_assets_libs_elem(const struct ux_assets *ax, struct str elem)
{
    const struct ui_file_dialog *fd = ax->libs.folder_dlg;
    if (fd && ui_file_dialog_is_open(fd)) {
        if (str_eq(elem, str_lit("file_dialog"))) return ui_file_dialog_rect(fd);
        if (str_starts_with(elem, str_lit("file_dialog."))) {
            return ui_file_dialog_elem(
                    fd, str_strip_prefix(elem, str_lit("file_dialog.")));
        }
    }

    if (!ui_modal_is_open(&ax->libs.modal)) return rect_nil();
    if (str_eq(elem, str_lit("libs_modal"))) return ui_modal_rect(&ax->libs.modal);
    return ui_modal_elem(&ax->libs.modal, elem);
}

static void ux_assets_libs_elem_list(struct ux_assets *ax, ui_id_arr *out)
{
    if (ui_modal_is_open(&ax->libs.modal)) {
        struct rect r = ui_modal_rect(&ax->libs.modal);
        if (r.w > 0 && r.h > 0) arr_push(out, "libs_modal");
        ui_layout_list_ids(ui_modal_layout(&ax->libs.modal), out);
    }

    static const char *const fd_ids[] = {
        "file_dialog", "file_dialog.ok", "file_dialog.cancel",
        "file_dialog.up", "file_dialog.hidden",
    };
    for (size_t i = 0; i < array_len(fd_ids); ++i) {
        struct rect r = ux_assets_libs_elem(ax, make_str_cstr(fd_ids[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, fd_ids[i]);
    }
}
