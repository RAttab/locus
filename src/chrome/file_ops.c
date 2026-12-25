/* file_ops.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & filters
// -----------------------------------------------------------------------------

enum chrome_file_pending : uint8_t
{
    chrome_file_pending_none = 0,
    chrome_file_pending_new,
    chrome_file_pending_open,
    chrome_file_pending_open_recent,
    chrome_file_pending_quit,
};

static const struct ui_file_filter chrome_open_filters[] = {
    { "All Maps (*.locus, *.dungeondraft_map)", ".locus;.dungeondraft_map" },
    { "Locus Maps (*.locus)",                   ".locus" },
    { "Dungeondraft Maps (*.dungeondraft_map)", ".dungeondraft_map" },
};

static const struct ui_file_filter chrome_save_filters[] = {
    { "Locus Maps (*.locus)", ".locus" },
};

static struct
{
    struct ui_file_dialog *open_dlg;
    struct ui_file_dialog *save_dlg;
    struct { struct ui_dialog *dlg; struct strbuf msg; bool awaiting; } dirty;
    enum chrome_file_pending pending;
    struct strbuf pending_path;
    struct strbuf default_dir;
    bool quit_confirmed;
} chrome_file = {0};


// -----------------------------------------------------------------------------
// preview callback & thumbnail
// -----------------------------------------------------------------------------

static struct str chrome_file_grid_kind_str(enum map_grid_kind kind)
{
    switch (kind)
    {
    case map_grid_square:     { return str_lit("Square"); }
    case map_grid_hex_pointy: { return str_lit("Hex (Pointy)"); }
    case map_grid_hex_flat:   { return str_lit("Hex (Flat)"); }
    default:                  { return str_lit("Square"); }
    }
}

static bool chrome_file_preview_locus(struct str path, struct ui_file_preview *out)
{
    locus_cleanup(io_locus_meta_free) struct io_locus_meta meta = {0};
    locus_cleanup(arr_cleanup) u8_arr thumb = {0};
    if (!io_locus_probe(path, &meta, &thumb)) return false;

    if (thumb.len > 0) {
        struct image img = image_decode(thumb.v, thumb.len);
        if (!image_is_nil(img) &&
            (img.w > ui_file_preview_max_px || img.h > ui_file_preview_max_px))
        {
            struct image scaled = image_downscale(
                    &img, ui_file_preview_max_px, ui_file_preview_max_px);
            image_free(&img);
            img = scaled;
        }
        out->img = img;
    }

    struct str title = strbuf_empty(&meta.name) ? path_base(path) : strbuf_str(&meta.name);
    struct str kind_s = chrome_file_grid_kind_str(meta.grid.kind);
    strbuf_set(&out->title, title);
    strbuf_setf(&out->subtitle, "%ux%u %.*s \xc2\xb7 %u PPI \xc2\xb7 %u level%s",
            meta.grid.w, meta.grid.h, str_fmt(kind_s), meta.grid.ppi,
            meta.level_count, meta.level_count == 1 ? "" : "s");
    strbuf_set_cstr(&out->badge, meta.portable ? "Portable" : "Locus");
    return true;
}

static bool chrome_file_preview_dd(struct str path, struct ui_file_preview *out)
{
    constexpr size_t dd_preview_max_bytes = 16ULL << 20;
    struct file_info fi = {0};
    if (!file_stat(path, &fi) || !fi.is_file) return false;

    struct str stem = path_stem(path);
    strbuf_set(&out->title, stem.len ? stem : path_base(path));
    strbuf_set_cstr(&out->badge, "Dungeondraft");

    if (fi.size == 0 || fi.size > dd_preview_max_bytes) {
        (void) file_fmt_size(&out->subtitle, fi.size);
        return true;
    }

    locus_cleanup(strbuf_free) struct strbuf src = {0};
    locus_cleanup(json_free) struct json_doc doc = {0};
    if (!file_read_all(path, dd_preview_max_bytes, &src) ||
        !json_parse_opts(path, strbuf_str(&src), (struct json_opts) { .quiet = true }, &doc))
    {
        (void) file_fmt_size(&out->subtitle, fi.size);
        return true;
    }

    json_node_t root = json_root(&doc);
    json_node_t world = json_obj_get(&doc, root, str_lit("world"));
    int64_t w = 0, h = 0;
    if (!json_get_i64(&doc, world, str_lit("width"), &w) ||
        !json_get_i64(&doc, world, str_lit("height"), &h))
    {
        json_node_t hdr = json_obj_get(&doc, root, str_lit("header"));
        (void) json_get_i64(&doc, hdr, str_lit("width"), &w);
        (void) json_get_i64(&doc, hdr, str_lit("height"), &h);
    }

    json_node_t levels = json_obj_get(&doc, world, str_lit("levels"));
    size_t n_levels = (levels != json_node_nil) ? json_len(&doc, levels) : 0;
    if (w > 0 && h > 0) {
        strbuf_setf(&out->subtitle, "%ldx%ld \xc2\xb7 %zu level%s",
                w, h, n_levels, n_levels == 1 ? "" : "s");
    }
    else {
        (void) file_fmt_size(&out->subtitle, fi.size);
    }
    return true;
}

bool chrome_file_preview_load(void *, struct str path, struct ui_file_preview *out)
{
    if (!out || str_empty(path)) return false;

    switch (io_detect_ext(path))
    {
    case io_format_locus:  { return chrome_file_preview_locus(path, out); }
    case io_format_dd_map: { return chrome_file_preview_dd(path, out); }
    default:               { return false; }
    }
}

static bool chrome_file_render_thumb(u8_arr *out_webp)
{
    arr_clear(out_webp);
    if (!engine_has_gl()) return false;

    void *ctx = nullptr;
    io_tile_render_fn render_fn = chrome_tile_renderer(&ctx);
    const struct map *m = session_map();
    if (!render_fn || !m) return false;

    struct bbox bounds = map_grid_bounds(&m->grid);
    double bw = bounds.x1 - bounds.x0;
    double bh = bounds.y1 - bounds.y0;
    if (bbox_empty(bounds) || !f64_is_pos(bw) || !f64_is_pos(bh))
        return false;

    uint32_t src_w = (uint32_t) locus_bound(
            llround(bw * 1024.0), 1LL, (int64_t) (UINT32_MAX / 4096U));
    uint32_t src_h = (uint32_t) locus_bound(
            llround(bh * 1024.0), 1LL, (int64_t) (UINT32_MAX / 4096U));
    uint32_t dst_w = 0, dst_h = 0;
    image_fit_size(src_w, src_h, io_locus_thumb_px, io_locus_thumb_px, &dst_w, &dst_h);
    if (!dst_w || !dst_h) return false;

    map_id lvl_id = m->active_level;
    if (lvl_id == map_id_nil && m->levels.len > 0) lvl_id = m->levels.v[0].id;
    if (lvl_id == map_id_nil) return false;

    locus_cleanup(image_free) struct image img = {0};
    if (!render_fn(ctx, m, lvl_id, bounds, make_dim((unit) dst_w, (unit) dst_h),
                   m->grid.visible && session_grid(), session_lighting(), false, &img))
    {
        return false;
    }

    locus_cleanup(image_buf_free) struct image_buf webp = image_encode(
            &img, (struct image_opts) { .format = image_format_webp, .quality = 85 });
    if (!webp.data || !webp.len) return false;

    arr_append(out_webp, webp.data, webp.len);
    return true;
}


// -----------------------------------------------------------------------------
// dialogs, open & save
// -----------------------------------------------------------------------------

static void chrome_file_log_warns(const struct io_report *rep)
{
    if (!rep) return;
    if (rep->missing_assets > 0) {
        chrome_log(st_warn, "Loaded with %u missing asset%s (see Scene)",
                rep->missing_assets, rep->missing_assets == 1 ? "" : "s");
        return;
    }
    if (rep->warns.len > 0) {
        uint32_t n = io_report_warn_count(rep);
        chrome_log(st_warn, "Loaded with %u warning%s: %s",
                n, n == 1 ? "" : "s", strbuf_cstr(&rep->warns.v[0].msg));
    }
}

static void chrome_file_persist_session_cfg(void)
{
    if (!chrome_is_user_cfg()) return;
    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg cfg = {0};
    chrome_session_cfg_capture(&cfg);
    (void) chrome_session_cfg_save(&cfg, str_nil());
}

static void chrome_file_dialog_dir(struct strbuf *out)
{
    strbuf_clear(out);
    struct str cur = session_file_path();
    if (!str_empty(cur)) {
        struct str parent = path_parent(cur);
        if (path_is_dir(parent)) {
            strbuf_set(out, parent);
            return;
        }
    }
    if (!strbuf_empty(&chrome_file.default_dir) && path_is_dir(strbuf_str(&chrome_file.default_dir)))
        strbuf_set(out, strbuf_str(&chrome_file.default_dir));
}

static void chrome_file_default_save_name(struct strbuf *out)
{
    strbuf_clear(out);
    struct str cur = session_file_path();
    if (!str_empty(cur)) {
        struct str base = path_base(cur);
        if (!str_empty(base)) {
            strbuf_set(out, base);
            return;
        }
    }

    const struct map *m = session_map();
    struct str name = (m && !strbuf_empty(&m->name)) ? strbuf_str(&m->name) : str_lit("Untitled");
    for (size_t i = 0; i < name.len; ++i) {
        unsigned char c = (unsigned char) name.str[i];
        strbuf_push(out, (c < 0x20 || c == '/') ? '_' : (char) c);
    }
    if (strbuf_empty(out) || str_eq(strbuf_str(out), str_lit(".")) ||
        str_eq(strbuf_str(out), str_lit("..")))
    {
        strbuf_set_cstr(out, "Untitled");
    }
    if (str_empty(path_ext(strbuf_str(out))))
        strbuf_append(out, str_lit(".locus"));
}

static void chrome_file_open_open_dialog(void)
{
    if (!chrome_file.open_dlg) {
        chrome_file.open_dlg = ui_file_dialog_alloc(
                .mode = ui_file_open,
                .title = "Open Map",
                .filters = chrome_open_filters,
                .filters_len = array_len(chrome_open_filters),
                .show_preview = true,
                .preview = { .load = chrome_file_preview_load });
    }

    locus_cleanup(strbuf_free) struct strbuf dir = {0};
    chrome_file_dialog_dir(&dir);
    ui_file_dialog_open(chrome_file.open_dlg, strbuf_empty(&dir) ? nullptr : strbuf_cstr(&dir), nullptr);
}

static void chrome_file_open_save_dialog(void)
{
    if (!chrome_file.save_dlg) {
        chrome_file.save_dlg = ui_file_dialog_alloc(
                .mode = ui_file_save,
                .title = "Save Map As",
                .filters = chrome_save_filters,
                .filters_len = array_len(chrome_save_filters),
                .show_preview = true,
                .preview = { .load = chrome_file_preview_load });
    }

    locus_cleanup(strbuf_free) struct strbuf dir = {0};
    locus_cleanup(strbuf_free) struct strbuf name = {0};
    chrome_file_dialog_dir(&dir);
    chrome_file_default_save_name(&name);
    ui_file_dialog_open(
            chrome_file.save_dlg,
            strbuf_empty(&dir) ? nullptr : strbuf_cstr(&dir),
            strbuf_cstr(&name));
}

bool chrome_file_open_path(struct str path)
{
    if (!path_is_valid(path)) {
        chrome_log(st_error, "Invalid map path");
        return false;
    }

    enum io_format fmt = io_detect_ext(path);
    locus_cleanup(io_report_free) struct io_report rep = {0};
    bool ok = false;
    if (fmt == io_format_locus) {
        ok = session_load_locus(path, &rep);
    }
    else if (fmt == io_format_dd_map) {
        ok = session_import_dd(path, &rep);
    }
    else {
        chrome_log(st_error, "Unsupported map format: %.*s", str_fmt(path_base(path)));
        return false;
    }

    if (!ok) {
        chrome_log(st_error, "Failed to open map: %s",
                rep.err.len ? strbuf_cstr(&rep.err) : "read error");
        return false;
    }

    chrome_recent_push(path);
    chrome_file_persist_session_cfg();
    chrome_autosave_clear();
    chrome_file.quit_confirmed = false;

    if (chrome_slot(chrome_slot_back) != chrome_view_editor &&
        chrome_view_exists(chrome_view_editor))
    {
        chrome_show(chrome_view_editor);
    }

    if (rep.warns.len > 0 || rep.missing_assets > 0) {
        chrome_file_log_warns(&rep);
    }
    else {
        chrome_log(st_info, "%s %.*s",
                fmt == io_format_dd_map ? "Imported" : "Opened",
                str_fmt(path_base(path)));
    }
    return true;
}

static bool chrome_file_save_path(struct str path)
{
    if (!path_is_valid(path)) {
        chrome_log(st_error, "Invalid save path");
        return false;
    }

    locus_cleanup(arr_cleanup) u8_arr thumb = {0};
    (void) chrome_file_render_thumb(&thumb);

    locus_cleanup(io_report_free) struct io_report rep = {0};
    bool ok = session_save_locus(
            path, session_is_portable(),
            thumb.len ? thumb.v : nullptr, thumb.len, &rep);
    if (!ok) {
        chrome_log(st_error, "Failed to save map: %s",
                rep.err.len ? strbuf_cstr(&rep.err) : "write error");
        return false;
    }

    chrome_recent_push(path);
    chrome_file_persist_session_cfg();
    chrome_autosave_clear();
    chrome_log(st_info, "Saved %.*s", str_fmt(path_base(path)));
    return true;
}


// -----------------------------------------------------------------------------
// dirty guard & pending actions
// -----------------------------------------------------------------------------

static void chrome_file_clear_pending(void)
{
    chrome_file.pending = chrome_file_pending_none;
    strbuf_clear(&chrome_file.pending_path);
}

static void chrome_file_run_pending(void)
{
    enum chrome_file_pending act = chrome_file.pending;
    locus_cleanup(strbuf_free) struct strbuf target = {0};
    strbuf_set(&target, strbuf_str(&chrome_file.pending_path));
    chrome_file_clear_pending();

    switch (act)
    {
    case chrome_file_pending_none:        { break; }
    case chrome_file_pending_new:         { chrome_show(chrome_view_new_map); break; }
    case chrome_file_pending_open:        { chrome_file_open_open_dialog(); break; }
    case chrome_file_pending_open_recent: { (void) chrome_file_open_path(strbuf_str(&target)); break; }
    case chrome_file_pending_quit: {
        chrome_file.quit_confirmed = true;
        engine_quit();
        break;
    }
    default: { assert(false); }
    }
}

static void chrome_file_prompt_dirty(enum chrome_file_pending pending, struct str recent_path)
{
    chrome_file.pending = pending;
    strbuf_set(&chrome_file.pending_path, recent_path);

    const struct map *m = session_map();
    struct str name = (m && !strbuf_empty(&m->name)) ? strbuf_str(&m->name) : str_lit("Untitled");
    strbuf_setf(&chrome_file.dirty.msg,
            "Save changes to \"%.*s\" before continuing?", str_fmt(name));

    ui_dialog_free(chrome_file.dirty.dlg);
    chrome_file.dirty.dlg = ui_dialog_alloc_opts((struct ui_dialog_opts) {
        .title = "Unsaved Changes",
        .message = strbuf_cstr(&chrome_file.dirty.msg),
        .size = ui_st.dialog.confirm_size,
        .closable = true,
        .id = "dirty_dialog",
        .btns = {
            { .text = "Cancel",  .id = "cancel",  .res = ui_dialog_cancel },
            { .text = "Discard", .id = "discard", .variant = ui_btn_danger, .res = ui_dialog_alt },
            { .text = "Save",    .id = "ok",      .variant = ui_btn_primary, .res = ui_dialog_ok, .submit = true },
        },
    });
    ui_dialog_open(chrome_file.dirty.dlg);
    chrome_file.dirty.awaiting = ui_dialog_is_open(chrome_file.dirty.dlg);
}

bool chrome_file_save_interactive(bool force_save_as)
{
    struct str cur_path = session_file_path();
    if (!force_save_as && !str_empty(cur_path)) {
        bool ok = chrome_file_save_path(cur_path);
        if (ok) chrome_file_run_pending();
        else chrome_file_clear_pending();
        return ok;
    }

    chrome_file_open_save_dialog();
    return true;
}

void chrome_file_request_new(void)
{
    if (session_dirty()) chrome_file_prompt_dirty(chrome_file_pending_new, str_nil());
    else chrome_show(chrome_view_new_map);
}

void chrome_file_request_open(void)
{
    if (session_dirty()) chrome_file_prompt_dirty(chrome_file_pending_open, str_nil());
    else chrome_file_open_open_dialog();
}

void chrome_file_request_open_recent(struct str path)
{
    if (session_dirty()) chrome_file_prompt_dirty(chrome_file_pending_open_recent, path);
    else (void) chrome_file_open_path(path);
}

void chrome_file_request_quit(void)
{
    if (session_dirty() && !chrome_file.quit_confirmed)
        chrome_file_prompt_dirty(chrome_file_pending_quit, str_nil());
    else
        engine_quit();
}

bool chrome_file_can_close_now(void)
{
    if (!session_dirty() || chrome_file.quit_confirmed) return true;
    if (chrome_file.dirty.awaiting && chrome_file.dirty.dlg &&
        ui_dialog_is_open(chrome_file.dirty.dlg))
    {
        return false;
    }
    if (chrome_file.save_dlg && ui_file_dialog_is_open(chrome_file.save_dlg) &&
        chrome_file.pending == chrome_file_pending_quit)
    {
        return false;
    }
    chrome_file_request_quit();
    return false;
}

static void chrome_file_ops_poll(void)
{
    if (chrome_file.dirty.awaiting && chrome_file.dirty.dlg) {
        enum ui_dialog_res res = ui_dialog_event(chrome_file.dirty.dlg);
        if (res == ui_dialog_ok) {
            chrome_file.dirty.awaiting = false;
            (void) chrome_file_save_interactive(false);
        }
        else if (res == ui_dialog_alt) {
            chrome_file.dirty.awaiting = false;
            if (session_hist()) hist_mark_saved(session_hist());
            chrome_autosave_clear();
            chrome_file_run_pending();
        }
        else if (res == ui_dialog_cancel) {
            chrome_file.dirty.awaiting = false;
            chrome_file_clear_pending();
        }
    }

    if (chrome_file.open_dlg) {
        enum ui_dialog_res res = ui_file_dialog_event(chrome_file.open_dlg);
        if (res == ui_dialog_ok) {
            struct str p = ui_file_dialog_path(chrome_file.open_dlg);
            if (!str_empty(p)) (void) chrome_file_open_path(p);
        }
    }

    if (chrome_file.save_dlg) {
        enum ui_dialog_res res = ui_file_dialog_event(chrome_file.save_dlg);
        if (res == ui_dialog_ok) {
            locus_cleanup(strbuf_free) struct strbuf p = {0};
            strbuf_set(&p, ui_file_dialog_path(chrome_file.save_dlg));
            if (!strbuf_empty(&p) && str_empty(path_ext(strbuf_str(&p))))
                strbuf_append(&p, str_lit(".locus"));
            if (!strbuf_empty(&p) && chrome_file_save_path(strbuf_str(&p)))
                chrome_file_run_pending();
            else
                chrome_file_clear_pending();
        }
        else if (res == ui_dialog_cancel) {
            chrome_file_clear_pending();
        }
    }
}

void chrome_file_set_default_dir(struct str dir)
{
    strbuf_set(&chrome_file.default_dir, dir);
}

static void chrome_file_ops_reset(void)
{
    if (chrome_file.open_dlg) ui_file_dialog_close(chrome_file.open_dlg);
    if (chrome_file.save_dlg) ui_file_dialog_close(chrome_file.save_dlg);
    if (chrome_file.dirty.dlg) ui_dialog_close(chrome_file.dirty.dlg);
    chrome_file.dirty.awaiting = false;
    chrome_file.quit_confirmed = false;
    chrome_file_clear_pending();
}

static void chrome_file_ops_close(void)
{
    ui_file_dialog_free(chrome_file.open_dlg);
    ui_file_dialog_free(chrome_file.save_dlg);
    ui_dialog_free(chrome_file.dirty.dlg);
    strbuf_free(&chrome_file.dirty.msg);
    strbuf_free(&chrome_file.pending_path);
    strbuf_free(&chrome_file.default_dir);
    chrome_file = (typeof(chrome_file)) {0};
}

struct rect chrome_file_modal_rect(void)
{
    if (chrome_file.open_dlg && ui_file_dialog_is_open(chrome_file.open_dlg))
        return ui_file_dialog_rect(chrome_file.open_dlg);
    if (chrome_file.save_dlg && ui_file_dialog_is_open(chrome_file.save_dlg))
        return ui_file_dialog_rect(chrome_file.save_dlg);
    if (chrome_file.dirty.dlg && ui_dialog_is_open(chrome_file.dirty.dlg))
        return ui_dialog_rect(chrome_file.dirty.dlg);
    if (chrome_as.dlg && ui_dialog_is_open(chrome_as.dlg))
        return ui_dialog_rect(chrome_as.dlg);
    return rect_nil();
}

bool chrome_file_menu_is_open(void)
{
    return (chrome_file.open_dlg && ui_menu_is_open(&chrome_file.open_dlg->filter.dd)) ||
           (chrome_file.save_dlg && ui_menu_is_open(&chrome_file.save_dlg->filter.dd));
}

struct rect chrome_file_elem(struct str elem)
{
    if (chrome_file.open_dlg && ui_file_dialog_is_open(chrome_file.open_dlg))
        return ui_file_dialog_elem_prefixed(chrome_file.open_dlg, elem);
    if (chrome_file.save_dlg && ui_file_dialog_is_open(chrome_file.save_dlg))
        return ui_file_dialog_elem_prefixed(chrome_file.save_dlg, elem);

    struct ui_dialog *dlg = nullptr;
    if (chrome_file.dirty.dlg && ui_dialog_is_open(chrome_file.dirty.dlg))
        dlg = chrome_file.dirty.dlg;
    else if (chrome_as.dlg && ui_dialog_is_open(chrome_as.dlg))
        dlg = chrome_as.dlg;
    if (!dlg) return rect_nil();

    if (str_eq(elem, str_lit("modal"))) return ui_dialog_rect(dlg);
    return ui_modal_elem(&dlg->modal, elem);
}
