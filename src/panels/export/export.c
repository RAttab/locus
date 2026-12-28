/* export.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


constexpr uint64_t panels_export_user_base = 1000U;
constexpr uint64_t panels_export_custom_id = 999U;

static void panels_export_free(void *);
static void panels_export_show(void *);
static void panels_export_hide(void *);
static void panels_export_sync(void *, uint32_t dirty);
static struct rect panels_export_elem(void *, struct str elem);
static void panels_export_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// presets, plan & summary sync
// -----------------------------------------------------------------------------

static void panels_export_job_clear(struct panels_export *ex)
{
    for (size_t i = 0; i < ex->job.items.len; ++i)
        strbuf_free(&ex->job.items.v[i].level_name);
    arr_clear(&ex->job.items);
    io_print_plan_free(&ex->job.plan);
    strbuf_clear(&ex->job.base_path);
    ex->job.active = false;
    ex->job.cursor = 0;
    ex->job.ok_count = 0;
    ex->job.warn_count = 0;
    ui_progress_set(&ex->ui.print.progress.bar, 0.0f);
}

static void panels_export_set_save_as_open(struct panels_export *ex, bool open)
{
    ex->save_as.open = open;
    ex->save_as.err = nullptr;
    ui_node_visible(ui_modal_layout(&ex->modal), ex->save_as.node, open);
    if (open) {
        ui_input_set_end(&ex->ui.print.preset.save.name, "");
        ui_input_focus(&ex->ui.print.preset.save.name);
    }
}

static void panels_export_rebuild_presets(
        struct panels_export *ex, struct str select_name, bool select_custom)
{
    struct ui_dropdown *dd = &ex->ui.print.preset.dd;
    ui_dropdown_clear(dd);

    uint64_t sel_id = 0;
    const struct io_export_preset_cfg *cfg = session_export_presets();
    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct io_export_preset_def *u = &cfg->user.v[i];
        uint64_t id = panels_export_user_base + (uint64_t) i;
        ui_dropdown_add(dd, (struct ui_dropdown_item) {
            .id = id, .str = strbuf_str(&u->name),
        });
        if (!select_custom && select_name.len && str_eq_ci(strbuf_str(&u->name), select_name))
            sel_id = id;
    }

    const struct io_export_preset *def_b = (!select_custom && !sel_id && select_name.len)
        ? io_export_preset_find_any(select_name) : nullptr;
    size_t n_builtin = io_export_preset_count();
    for (size_t i = 0; i < n_builtin; ++i) {
        const struct io_export_preset *p = io_export_preset_at(i);
        ui_dropdown_add(dd, (struct ui_dropdown_item) {
            .id = (uint64_t) p->id, .str = p->label,
        });
        if (!select_custom && !sel_id && def_b == p) sel_id = (uint64_t) p->id;
    }

    ui_dropdown_add(dd, (struct ui_dropdown_item) {
        .id = panels_export_custom_id, .text = "Custom",
    });

    if (select_custom) sel_id = panels_export_custom_id;
    else if (!sel_id) sel_id = (uint64_t) io_export_preset_default_id;
    (void) ui_dropdown_select(dd, sel_id);

    if (sel_id == panels_export_custom_id) {
        strbuf_clear(&ex->sel_preset_name);
    }
    else if (sel_id >= panels_export_user_base) {
        size_t ix = (size_t) (sel_id - panels_export_user_base);
        if (ix < cfg->user.len) strbuf_set(&ex->sel_preset_name, strbuf_str(&cfg->user.v[ix].name));
        else strbuf_clear(&ex->sel_preset_name);
    }
    else {
        const struct io_export_preset *b = io_export_preset_get((enum io_export_preset_id) sel_id);
        if (b) strbuf_set(&ex->sel_preset_name, b->key);
        else strbuf_clear(&ex->sel_preset_name);
    }
}

static bool panels_export_selected_preset(
        const struct panels_export *ex, struct str *out_name, struct io_print_opts *out)
{
    uint64_t sel = ui_dropdown_selected(&ex->ui.print.preset.dd);
    if (sel == panels_export_custom_id) return false;
    if (sel >= panels_export_user_base) {
        size_t ix = (size_t) (sel - panels_export_user_base);
        const struct io_export_preset_cfg *cfg = session_export_presets();
        if (ix >= cfg->user.len) return false;
        if (out_name) *out_name = strbuf_str(&cfg->user.v[ix].name);
        if (out) *out = cfg->user.v[ix].opts;
        return true;
    }
    const struct io_export_preset *b = io_export_preset_get((enum io_export_preset_id) sel);
    if (!b) return false;
    if (out_name) *out_name = b->key;
    if (out) *out = b->opts;
    return true;
}

static void panels_export_sync_preset_match(struct panels_export *ex)
{
    struct io_print_opts sel_opts = {0};
    if (panels_export_selected_preset(ex, nullptr, &sel_opts) &&
        io_print_opts_eq(&sel_opts, &ex->opts))
    {
        return;
    }
    strbuf_clear(&ex->sel_preset_name);
    (void) ui_dropdown_select(&ex->ui.print.preset.dd, panels_export_custom_id);
}

struct panels_export_probe_ctx
{
    struct
    {
        io_level_render_fn fn;
        void *ctx;
    } render;
    const struct map *m;
    map_id lvl_id;
    const struct panels_export *ex;
    struct bbox wb;
    double px_per_cell;
};

static bool panels_export_render_probe_crop(
        const struct panels_export_probe_ctx *ctx,
        double cx, double cy, uint32_t sw, uint32_t sh,
        struct image *out)
{
    double cw = (double) sw / ctx->px_per_cell;
    double ch = (double) sh / ctx->px_per_cell;
    double x0 = locus_bound(
            cx - 0.5 * cw, ctx->wb.x0, locus_max(ctx->wb.x0, ctx->wb.x1 - cw));
    double y0 = locus_bound(
            cy - 0.5 * ch, ctx->wb.y0, locus_max(ctx->wb.y0, ctx->wb.y1 - ch));
    struct bbox crop = make_bbox(x0, y0, x0 + cw, y0 + ch);
    return ctx->render.fn(ctx->render.ctx, ctx->m, ctx->lvl_id, crop,
            make_dim((unit) sw, (unit) sh),
            ctx->ex->opts.show.grid, ctx->ex->opts.show.lighting,
            ctx->ex->opts.show.non_print, out)
        && !image_is_nil(*out) && out->w == sw && out->h == sh;
}

static bool panels_export_render_probe_mosaic(
        const struct panels_export_probe_ctx *ctx, struct image *out)
{
    constexpr uint32_t tile_px = 256;
    constexpr uint32_t mosaic_px = tile_px * 2U;
    double wb_w = ctx->wb.x1 - ctx->wb.x0;
    double wb_h = ctx->wb.y1 - ctx->wb.y0;

    if (ctx->ex->plan.v.map_px.w < mosaic_px || ctx->ex->plan.v.map_px.h < mosaic_px) {
        uint32_t sw = locus_min(ctx->ex->plan.v.map_px.w, mosaic_px);
        uint32_t sh = locus_min(ctx->ex->plan.v.map_px.h, mosaic_px);
        return panels_export_render_probe_crop(
                ctx, ctx->wb.x0 + 0.5 * wb_w, ctx->wb.y0 + 0.5 * wb_h, sw, sh, out);
    }

    locus_cleanup(image_free) struct image sample = image_new(mosaic_px, mosaic_px);
    if (image_is_nil(sample)) return false;

    static const double fracs[2] = { 0.25, 0.75 };
    for (uint32_t qy = 0; qy < 2U; ++qy) {
        for (uint32_t qx = 0; qx < 2U; ++qx) {
            double cx = ctx->wb.x0 + fracs[qx] * wb_w;
            double cy = ctx->wb.y0 + fracs[qy] * wb_h;

            locus_cleanup(image_free) struct image tile = {0};
            if (!panels_export_render_probe_crop(ctx, cx, cy, tile_px, tile_px, &tile))
                return false;
            for (uint32_t row = 0; row < tile_px; ++row) {
                memcpy(image_at(&sample, qx * tile_px, qy * tile_px + row),
                        tile.px + (size_t) row * tile.w,
                        (size_t) tile_px * sizeof(struct rgba));
            }
        }
    }

    *out = sample;
    sample = (struct image) {0};
    return true;
}

static void panels_export_probe_bpp(struct panels_export *ex, const struct map *m)
{
    if (!ex->plan.ok || !ex->plan.v.sheets.len || !engine_has_gl()) return;
    void *render_ctx = nullptr;
    io_level_render_fn render_fn = chrome_level_renderer(&render_ctx);
    if (!render_fn) return;

    const struct map_level *lvl = map_active_level_c(m);
    if (!lvl && m->levels.len > 0) lvl = &m->levels.v[0];
    if (!lvl) return;

    uint8_t q = ex->opts.quality ? ex->opts.quality : io_print_def_quality;
    struct hist_tree *hist = session_hist();
    hash_val key = hash_init();
    key = hash_value(key, (uintptr_t) m);
    key = hash_value(key, lvl->id);
    key = hash_value(key, hist ? hist_current(hist) : (hist_id) 0);
    key = hash_value(key, ex->plan.v.ppi);
    key = hash_value(key, ex->plan.v.cell_in);
    key = hash_value(key, (uint32_t) ex->opts.format);
    key = hash_value(key, (uint32_t) q);
    key = hash_value(key, (uint32_t) ex->opts.lossless);
    key = hash_value(key, (uint32_t) ex->opts.show.grid);
    key = hash_value(key, (uint32_t) ex->opts.show.lighting);
    key = hash_value(key, (uint32_t) ex->opts.show.non_print);

    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_tex_gen(db) : 0U;
    bool pending = db && assets_db_pending(db);
    if (ex->probe.valid && ex->probe.key == key &&
        !(ex->probe.had_pending && (tex_gen != ex->probe.tex_gen || !pending)))
    {
        io_print_plan_set_bpp_scale(&ex->plan.v, &ex->opts, ex->probe.bpp_scale);
        return;
    }

    double px_per_cell = (double) ex->plan.v.ppi * ex->plan.v.cell_in;
    if (!f64_is_pos(px_per_cell) || ex->plan.v.map_px.w < 16U || ex->plan.v.map_px.h < 16U)
        return;

    struct bbox wb = map_grid_bounds(&m->grid);
    if (!f64_is_pos(wb.x1 - wb.x0) || !f64_is_pos(wb.y1 - wb.y0))
        return;

    struct panels_export_probe_ctx pctx = {
        .render = { .fn = render_fn, .ctx = render_ctx },
        .m = m,
        .lvl_id = lvl->id,
        .ex = ex,
        .wb = wb,
        .px_per_cell = px_per_cell,
    };
    locus_cleanup(image_free) struct image sample = {0};
    if (!panels_export_render_probe_mosaic(&pctx, &sample))
        return;

    locus_cleanup(image_buf_free) struct image_buf enc = image_encode(&sample, (struct image_opts) {
        .format = ex->opts.format,
        .dpi = ex->plan.v.ppi,
        .quality = q,
        .lossless = ex->opts.lossless,
    });
    if (!enc.data || !enc.len) return;

    double static_bpp = io_print_estimate_bpp(
            ex->opts.format, q, ex->opts.lossless, ex->plan.v.ppi);
    double measured_bpp = (double) enc.len / ((double) sample.w * (double) sample.h);
    double scale = (static_bpp > 0.0) ? (measured_bpp / static_bpp) : 1.0;

    ex->probe.key = key;
    ex->probe.bpp_scale = scale;
    ex->probe.tex_gen = db ? assets_db_tex_gen(db) : 0U;
    ex->probe.had_pending = db && assets_db_pending(db);
    ex->probe.valid = true;
    io_print_plan_set_bpp_scale(&ex->plan.v, &ex->opts, scale);
}

static void panels_export_recompute(struct panels_export *ex)
{
    ex->form.err = nullptr;
    ex->plan.ok = false;
    io_print_plan_free(&ex->plan.v);
    ex->rec = (struct io_print_rec) {0};

    const struct map *m = session_map();
    if (!m) {
        ex->form.err = "No active map";
        return;
    }

    if (!panels_print_form_read(&ex->form.ui,
            (struct panels_print_form_out) { .opts = &ex->opts, .err = &ex->form.err }))
    {
        return;
    }

    if (!io_print_plan_build(&m->grid, &ex->opts, &ex->plan.v) || !ex->plan.v.sheets.len) {
        ex->form.err = "Export dimensions or sheet count out of bounds";
        if (ex->opts.format == image_format_webp) {
            struct io_print_opts probe = ex->opts;
            probe.format = image_format_png;
            locus_cleanup(io_print_plan_free) struct io_print_plan p = {0};
            if (io_print_plan_build(&m->grid, &probe, &p) && p.sheets.len > 0) {
                ex->form.err =
                    "WebP max size is 16383 px (lower PPI, enable Tiled, or use PNG/JPEG)";
            }
        }
        io_print_plan_free(&ex->plan.v);
        return;
    }

    ex->plan.ok = true;
    panels_export_probe_bpp(ex, m);
    ex->rec = io_print_recommend(&ex->plan.v, &ex->opts);
}

static void panels_export_sync_summary(struct panels_export *ex)
{
    if (ex->plan.ok && ex->plan.v.sheets.len > 0) {
        const struct map *m = session_map();
        locus_cleanup(strbuf_free) struct strbuf sz = {0};
        file_fmt_size(&sz, ex->plan.v.est_bytes_per_sheet);
        const struct io_print_sheet *s0 = &ex->plan.v.sheets.v[0];
        if (ex->opts.tile.enabled) {
            strbuf_setf(ui_set(&ex->ui.print.summary),
                    "%u\xc3\x97%u sheets \xc2\xb7 %u\xc3\x97%u px \xc2\xb7 Est. %.*s/sheet",
                    ex->plan.v.grid.rows, ex->plan.v.grid.cols,
                    s0->px.w, s0->px.h, str_fmt(strbuf_str(&sz)));
        }
        else {
            strbuf_setf(ui_set(&ex->ui.print.summary),
                    "1 image \xc2\xb7 %u\xc3\x97%u px \xc2\xb7 Est. %.*s",
                    s0->px.w, s0->px.h, str_fmt(strbuf_str(&sz)));
        }
        if (ex->opts.scope == io_print_all_levels && m && m->levels.len > 1U)
            strbuf_fmt(ui_set(&ex->ui.print.summary), " \xc2\xb7 %zu levels", m->levels.len);
        ex->ui.print.summary.s = &ui_st.label.mono_sm;
    }
    else {
        strbuf_set_cstr(ui_set(&ex->ui.print.summary),
                ex->form.err ? ex->form.err : "Invalid print settings");
        ex->ui.print.summary.s = &ui_st.label.error;
    }
}

static void panels_export_sync_rec(struct panels_export *ex, uint64_t tab)
{
    struct ui_layout_tree *tree = ui_modal_layout(&ex->modal);
    bool exporting = ex->job.active;
    bool show_rec = (tab == panels_export_tab_print) && ex->plan.ok && ex->rec.over_cap;
    ui_node_visible(tree, ex->node.rec.box, show_rec);
    if (!show_rec) return;

    locus_cleanup(strbuf_free) struct strbuf est_s = {0};
    locus_cleanup(strbuf_free) struct strbuf cap_s = {0};
    locus_cleanup(strbuf_free) struct strbuf rec_s = {0};
    file_fmt_size(&est_s, ex->plan.v.est_bytes_per_sheet);
    file_fmt_size(&cap_s, ex->opts.size_cap_bytes);
    file_fmt_size(&rec_s, ex->rec.est_bytes);

    strbuf_setf(ui_set(&ex->ui.print.rec.cap),
            "Est. %.*s exceeds %.*s cap",
            str_fmt(strbuf_str(&est_s)), str_fmt(strbuf_str(&cap_s)));
    uint8_t cur_q = ex->opts.quality ? ex->opts.quality : io_print_def_quality;
    bool is_lossy = io_print_format_is_lossy(ex->opts.format, ex->opts.lossless);
    bool same_fmt_ppi = ex->rec.format == ex->opts.format
        && ex->rec.ppi == ex->plan.v.ppi;
    bool auto_tune = is_lossy && same_fmt_ppi
        && ex->rec.est_bytes <= ex->opts.size_cap_bytes;
    bool no_change = same_fmt_ppi && ex->rec.quality == cur_q && !ex->opts.lossless;
    ui_node_visible(tree, ex->node.rec.apply, !auto_tune && !no_change);
    if (auto_tune) {
        strbuf_setf(ui_set(&ex->ui.print.rec.msg),
                "Quality will auto-tune on export (~q%u, ~%.*s)",
                ex->rec.quality, str_fmt(strbuf_str(&rec_s)));
    }
    else if (no_change) {
        strbuf_setf(ui_set(&ex->ui.print.rec.msg),
                "Even %s q%u @ %u PPI exceeds cap (~%.*s)",
                panels_print_format_str(ex->rec.format),
                ex->rec.quality, ex->rec.ppi, str_fmt(strbuf_str(&rec_s)));
    }
    else {
        strbuf_setf(ui_set(&ex->ui.print.rec.msg),
                "Try %s q%u @ %u PPI (~%.*s)",
                panels_print_format_str(ex->rec.format),
                ex->rec.quality, ex->rec.ppi, str_fmt(strbuf_str(&rec_s)));
        ui_widget_disabled(&ex->ui.print.rec.apply, exporting);
    }
}

static void panels_export_sync_ui(struct panels_export *ex)
{
    struct ui_layout_tree *tree = ui_modal_layout(&ex->modal);
    uint64_t tab = ui_tabs_selected(&ex->ui.tabs);
    bool exporting = ex->job.active;

    ui_node_visible(tree, ex->node.print, tab == panels_export_tab_print);
    ui_node_visible(tree, ex->node.files, tab == panels_export_tab_files);
    ui_node_visible(tree, ex->node.go,    tab == panels_export_tab_print);

    ui_widget_disabled(&ex->ui.tabs,  exporting);
    ui_widget_disabled(&ex->ui.close, exporting);
    ui_modal_panel(&ex->modal)->closable = !exporting;
    ui_widget_disabled(&ex->ui.print.preset.dd,     exporting);
    ui_widget_disabled(&ex->ui.print.preset.open,   exporting || !ex->plan.ok);
    ui_widget_disabled(&ex->ui.print.preset.manage, exporting);
    panels_print_form_set_disabled(&ex->form.ui, exporting);

    if (ex->save_as.open) {
        struct str pnm = ui_input_str(&ex->ui.print.preset.save.name);
        bool ok = !exporting && ex->plan.ok && map_valid_name(pnm) &&
            !io_export_preset_is_builtin_name(pnm);
        ui_widget_disabled(&ex->ui.print.preset.save.name, exporting);
        ui_widget_disabled(&ex->ui.print.preset.save.cancel, exporting);
        ui_widget_disabled(&ex->ui.print.preset.save.ok, !ok);
    }

    panels_export_sync_summary(ex);
    panels_export_sync_rec(ex, tab);
    ui_node_visible(tree, ex->node.progress, exporting);

    ui_widget_disabled(&ex->ui.go,          exporting || !ex->plan.ok);
    ui_widget_disabled(&ex->ui.portable.go, exporting || !session_map());
    ui_widget_disabled(&ex->ui.dd.go,       exporting || !session_map());

    const char *err = ex->save_as.err ? ex->save_as.err
                    : (tab == panels_export_tab_print ? ex->form.err : nullptr);
    strbuf_set_cstr(ui_set(&ex->ui.error), err ? err : "");
}

static void panels_export_sync_portable_info(struct panels_export *ex)
{
    const struct map *m = session_map();
    if (!m) {
        strbuf_set_cstr(ui_set(&ex->ui.portable.summary), "No active map");
        ui_node_visible(ui_modal_layout(&ex->modal), ex->node.missing, false);
        return;
    }

    strbuf_setf(ui_set(&ex->ui.portable.summary),
            "%.*s \xc2\xb7 %u\xc3\x97%u cells @ %u PPI \xc2\xb7 %zu level%s",
            str_fmt_n(strbuf_str(&m->name), 48),
            m->grid.w, m->grid.h, m->grid.ppi,
            m->levels.len, m->levels.len == 1U ? "" : "s");

    locus_cleanup(session_missing_asset_arr_free) session_missing_asset_arr missing = {0};
    session_collect_missing_assets(&missing);
    bool has_missing = missing.len > 0;
    ui_node_visible(ui_modal_layout(&ex->modal), ex->node.missing, has_missing);
    if (has_missing) {
        strbuf_setf(ui_set(&ex->ui.portable.missing),
                "%zu missing asset%s on active level (cannot be embedded)",
                missing.len, missing.len == 1U ? "" : "s");
    }
}


// -----------------------------------------------------------------------------
// file dialog, print job execution & portable export
// -----------------------------------------------------------------------------

static void panels_export_default_filename(
        const struct map *m, const char *suffix, const char *ext, struct strbuf *out)
{
    chrome_file_sanitize_name(m ? strbuf_str(&m->name) : str_nil(), out);
    if (suffix) strbuf_append_cstr(out, suffix);
    strbuf_append_cstr(out, ext);
}

static void panels_export_open_file_dialog(
        struct panels_export *ex, enum panels_export_dlg_mode mode)
{
    const struct map *m = session_map();
    if (!m) return;

    struct ui_file_filter filt = {0};
    const char *title = nullptr;
    const char *suffix = nullptr;
    const char *ext = nullptr;
    const char *def_ext = nullptr;

    if (mode == panels_export_dlg_portable) {
        title = "Export Portable .locus";
        filt = (struct ui_file_filter) { "Locus Maps (*.locus)", ".locus" };
        suffix = "_portable";
        ext = ".locus";
        def_ext = ".locus";
    }
    else if (mode == panels_export_dlg_dd) {
        title = "Export Dungeondraft Map";
        filt = (struct ui_file_filter) { "Dungeondraft Maps (*.dungeondraft_map)", ".dungeondraft_map" };
        ext = ".dungeondraft_map";
        def_ext = ".dungeondraft_map";
    }
    else {
        title = "Export Image";
        switch (ex->opts.format)
        {
        case image_format_webp: {
            filt = (struct ui_file_filter) { "WebP Images (*.webp)", ".webp" };
            ext = ".webp";
            break;
        }
        case image_format_jpeg: {
            filt = (struct ui_file_filter) { "JPEG Images (*.jpg)", ".jpg;.jpeg" };
            ext = ".jpg";
            break;
        }
        default: {
            filt = (struct ui_file_filter) { "PNG Images (*.png)", ".png" };
            ext = ".png";
            break;
        }
        }
        bool single_sheet = !ex->opts.tile.enabled &&
            (ex->opts.scope != io_print_all_levels || m->levels.len <= 1U);
        if (single_sheet) def_ext = ext;
    }

    ui_file_dialog_free(ex->fd.dlg);
    ex->fd.dlg = ui_file_dialog_alloc(
            .mode = ui_file_save,
            .title = title,
            .default_ext = def_ext,
            .filters = &filt,
            .filters_len = 1);
    ex->fd.mode = mode;

    locus_cleanup(strbuf_free) struct strbuf fname = {0};
    panels_export_default_filename(m, suffix, ext, &fname);

    const char *dir = nullptr;
    if (!strbuf_empty(&ex->fd.dir) && path_is_dir(strbuf_str(&ex->fd.dir))) {
        dir = strbuf_cstr(&ex->fd.dir);
    }
    else {
        chrome_file_dialog_dir(&ex->fd.dir);
        if (!strbuf_empty(&ex->fd.dir)) dir = strbuf_cstr(&ex->fd.dir);
    }

    ui_file_dialog_open(ex->fd.dlg, dir, strbuf_cstr(&fname));
}

static void panels_export_run_portable(struct str raw_path)
{
    const struct map *m = session_map();
    if (!m || !path_is_valid(raw_path)) return;

    locus_cleanup(strbuf_free) struct strbuf path = strbuf_from(raw_path);
    if (!path_has_ext(strbuf_str(&path), str_lit(".locus")))
        strbuf_append(&path, str_lit(".locus"));

    locus_cleanup(arr_cleanup) u8_arr thumb = {0};
    (void) chrome_render_map_thumb(io_locus_thumb_px, &thumb);

    struct io_asset_resolver res = session_asset_resolver();
    struct io_print_opts exp_opts = {0};
    struct str exp_preset = str_nil();
    bool has_exp = session_map_export_opts(&exp_opts, &exp_preset);
    if (!has_exp) {
        struct str linked = session_map_export_preset();
        if (linked.len) {
            has_exp = io_export_preset_cfg_find_any(
                    session_export_presets(), linked, &exp_preset, &exp_opts);
        }
    }
    struct io_locus_save_opts opts = {
        .portable = true,
        .no_backup = !session_backup_on_save(),
        .thumb_webp = thumb.len ? thumb.v : nullptr,
        .thumb_len = thumb.len,
        .res = &res,
        .fallback = session_embeds(),
        .export_cfg = {
            .opts = has_exp ? &exp_opts : nullptr,
            .preset = has_exp ? exp_preset : str_nil(),
        },
    };

    locus_cleanup(io_report_free) struct io_report rep = {0};
    if (!io_locus_save(strbuf_str(&path), m, opts, &rep)) {
        chrome_log(st_error, "Portable export failed: %s",
                rep.err.len ? strbuf_cstr(&rep.err) : "write error");
        return;
    }

    if (rep.missing_assets > 0) {
        chrome_log(st_warn, "Exported portable %.*s (%u missing asset%s not embedded)",
                str_fmt(path_base(strbuf_str(&path))),
                rep.missing_assets, rep.missing_assets == 1U ? "" : "s");
    }
    else {
        chrome_log(st_info, "Exported portable %.*s",
                str_fmt(path_base(strbuf_str(&path))));
    }
}

static void panels_export_run_dd(struct str raw_path)
{
    if (!session_map() || !path_is_valid(raw_path)) return;

    locus_cleanup(strbuf_free) struct strbuf path = strbuf_from(raw_path);
    if (!path_has_ext(strbuf_str(&path), str_lit(".dungeondraft_map")))
        strbuf_append(&path, str_lit(".dungeondraft_map"));

    locus_cleanup(io_report_free) struct io_report rep = {0};
    if (!session_export_dd(strbuf_str(&path), &rep)) {
        chrome_log(st_error, "Dungeondraft export failed: %s",
                rep.err.len ? strbuf_cstr(&rep.err) : "write error");
        return;
    }

    if (rep.warns.len > 0) {
        uint32_t nw = io_report_warn_count(&rep);
        chrome_log(st_warn, "Exported %.*s (%u warning%s: %s)",
                str_fmt(path_base(strbuf_str(&path))),
                nw, nw == 1U ? "" : "s",
                strbuf_cstr(&rep.warns.v[0].msg));
    }
    else {
        chrome_log(st_info, "Exported %.*s", str_fmt(path_base(strbuf_str(&path))));
    }
}

static void panels_export_update_progress_label(struct panels_export *ex)
{
    if (!ex->job.active || ex->job.cursor >= ex->job.items.len) return;
    const struct panels_export_job_item *it = &ex->job.items.v[ex->job.cursor];
    const struct io_print_sheet *sh = &ex->job.plan.sheets.v[it->sheet_ix];
    if (ex->job.items.len <= 1U) {
        ui_progress_set_indeterminate(&ex->ui.print.progress.bar, true);
        strbuf_setf(ui_set(&ex->ui.print.progress.lbl),
                "Exporting %.*s\xe2\x80\xa6",
                str_fmt_n(strbuf_str(&it->level_name), 28));
        return;
    }
    float frac = (float) ex->job.cursor / (float) ex->job.items.len;
    ui_progress_set(&ex->ui.print.progress.bar, frac);
    strbuf_setf(ui_set(&ex->ui.print.progress.lbl),
            "Sheet %zu / %zu \xc2\xb7 %.*s R%uC%u",
            ex->job.cursor + 1U, ex->job.items.len,
            str_fmt_n(strbuf_str(&it->level_name), 24),
            sh->row, sh->col);
}

static bool panels_export_check_renderer(void)
{
    void *ctx = nullptr;
    if (chrome_level_renderer(&ctx) && engine_has_gl()) return true;
    chrome_log(st_error, "Image export requires an active OpenGL renderer");
    return false;
}

static void panels_export_push_level_sheets(
        struct panels_export *ex, const struct map_level *lvl, size_t n_sheets)
{
    for (size_t si = 0; si < n_sheets; ++si) {
        struct panels_export_job_item *it = arr_add(&ex->job.items);
        it->level_id = lvl->id;
        it->level_name = strbuf_clone(&lvl->name);
        it->sheet_ix = si;
    }
}

static void panels_export_start_job(struct panels_export *ex, struct str base_path)
{
    panels_export_job_clear(ex);
    if (!panels_export_check_renderer()) return;

    const struct map *m = session_map();
    if (!m || !ex->plan.ok || !ex->plan.v.sheets.len || !path_is_valid(base_path))
        return;

    struct io_print_plan plan = {0};
    if (!io_print_plan_build(&m->grid, &ex->opts, &plan) || !plan.sheets.len) {
        io_print_plan_free(&plan);
        chrome_log(st_error, "Export failed: invalid print plan");
        return;
    }

    ex->job.opts = ex->opts;
    ex->job.plan = plan;
    session_set_map_export_opts(&ex->opts, strbuf_str(&ex->sel_preset_name));
    strbuf_set(&ex->job.base_path, base_path);
    ex->job.multi.sheet = (plan.sheets.len > 1U);

    if (ex->opts.scope == io_print_all_levels && m->levels.len > 0) {
        ex->job.multi.level = (m->levels.len > 1U);
        for (size_t li = 0; li < m->levels.len; ++li)
            panels_export_push_level_sheets(ex, &m->levels.v[li], plan.sheets.len);
    }
    else {
        const struct map_level *lvl = map_active_level_c(m);
        if (!lvl && m->levels.len > 0) lvl = &m->levels.v[0];
        ex->job.multi.level = false;
        if (lvl) panels_export_push_level_sheets(ex, lvl, plan.sheets.len);
    }

    if (!ex->job.items.len) {
        panels_export_job_clear(ex);
        chrome_log(st_error, "Export failed: no levels to export");
        return;
    }

    ex->job.active = true;
    panels_export_set_save_as_open(ex, false);
    panels_export_update_progress_label(ex);
    panels_export_sync_ui(ex);
    engine_redraw();
}

static void panels_export_step_job(struct panels_export *ex)
{
    if (!ex->job.active) return;

    if (ui_button_event(&ex->ui.print.progress.cancel)) {
        size_t done = ex->job.ok_count;
        size_t total = ex->job.items.len;
        panels_export_job_clear(ex);
        chrome_log(st_warn, "Export cancelled (%zu/%zu written)", done, total);
        panels_export_sync_ui(ex);
        return;
    }

    void *render_ctx = nullptr;
    io_level_render_fn render_fn = chrome_level_renderer(&render_ctx);
    const struct map *m = session_map();
    if (!render_fn || !engine_has_gl() || !m) {
        panels_export_job_clear(ex);
        chrome_log(st_error, "Image export aborted: renderer or map unavailable");
        panels_export_sync_ui(ex);
        return;
    }

    const struct panels_export_job_item *it = &ex->job.items.v[ex->job.cursor];
    const struct io_print_sheet *sh = &ex->job.plan.sheets.v[it->sheet_ix];
    locus_cleanup(strbuf_free) struct strbuf out_path = {0};
    if (!io_print_sheet_path(
            strbuf_str(&ex->job.base_path), strbuf_str(&it->level_name),
            ex->job.multi.level, sh, ex->job.multi.sheet,
            ex->job.opts.format, &out_path))
    {
        panels_export_job_clear(ex);
        chrome_log(st_error, "Export failed: invalid output path");
        panels_export_sync_ui(ex);
        return;
    }

    locus_cleanup(io_report_free) struct io_report rep = {0};
    if (!io_print_export_sheet(
            m, it->level_id, &ex->job.opts, sh, strbuf_str(&out_path),
            render_fn, render_ctx, &rep))
    {
        chrome_log(st_error, "Export failed: %s",
                rep.err.len ? strbuf_cstr(&rep.err) : "write error");
        panels_export_job_clear(ex);
        panels_export_sync_ui(ex);
        return;
    }

    ex->job.ok_count++;
    if (rep.warns.len > 0) ex->job.warn_count += io_report_warn_count(&rep);
    ex->job.cursor++;

    if (ex->job.cursor >= ex->job.items.len) {
        size_t written = ex->job.ok_count;
        size_t warns = ex->job.warn_count;
        ui_progress_set(&ex->ui.print.progress.bar, 1.0f);
        panels_export_job_clear(ex);
        if (warns > 0) {
            chrome_log(st_warn, "Exported %zu file%s (%zu warning%s)",
                    written, written == 1U ? "" : "s",
                    warns, warns == 1U ? "" : "s");
        }
        else {
            chrome_log(st_info, "Exported %zu file%s",
                    written, written == 1U ? "" : "s");
        }
        panels_export_sync_ui(ex);
        return;
    }

    panels_export_update_progress_label(ex);
    engine_redraw();
}


// -----------------------------------------------------------------------------
// modal events & preset actions
// -----------------------------------------------------------------------------

static void panels_export_apply_selected_preset(struct panels_export *ex)
{
    struct str name = str_nil();
    struct io_print_opts opts = {0};
    if (!panels_export_selected_preset(ex, &name, &opts)) return;
    strbuf_set(&ex->sel_preset_name, name);
    panels_print_form_load(&ex->form.ui, &opts);
    panels_export_recompute(ex);
    if (!ex->form.err)
        session_set_map_export_opts(&ex->opts, strbuf_str(&ex->sel_preset_name));
}

static void panels_export_save_user_preset(struct panels_export *ex, struct str name)
{
    ex->save_as.err = nullptr;
    struct str trimmed = str_trim(name);
    if (!map_valid_name(trimmed)) {
        ex->save_as.err = "Preset name required (1..128)";
        return;
    }
    if (io_export_preset_is_builtin_name(trimmed)) {
        ex->save_as.err = "Cannot overwrite built-in preset";
        return;
    }

    struct io_print_opts cur = io_print_opts_default();
    const char *err = nullptr;
    if (!panels_print_form_read(&ex->form.ui,
            (struct panels_print_form_out) { .opts = &cur, .err = &err }))
    {
        ex->save_as.err = err ? err : "Invalid export settings";
        return;
    }

    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def def = {
        .name = strbuf_from(trimmed),
        .opts = cur,
    };
    bool existed = io_export_preset_cfg_find_user_c(session_export_presets(), trimmed) != nullptr;
    if (!session_upsert_export_preset(&def)) {
        ex->save_as.err = "Unable to save preset (limit reached)";
        return;
    }

    panels_export_rebuild_presets(ex, trimmed, false);
    panels_export_set_save_as_open(ex, false);
    session_set_map_export_opts(&cur, trimmed);
    chrome_log(st_info, "%s export preset '%.*s'",
            existed ? "Updated" : "Saved", str_fmt_n(trimmed, 48));
}

static void panels_export_apply_recommended(struct panels_export *ex)
{
    if (!ex->plan.ok || !ex->rec.over_cap) return;
    ex->opts.format = ex->rec.format;
    ex->opts.quality = ex->rec.quality ? ex->rec.quality : io_print_def_quality;
    ex->opts.lossless = false;
    ex->opts.ppi = ex->rec.ppi;

    panels_print_form_load(&ex->form.ui, &ex->opts);
    panels_export_sync_preset_match(ex);
    panels_export_recompute(ex);
    if (!ex->form.err)
        session_set_map_export_opts(&ex->opts, strbuf_str(&ex->sel_preset_name));
}

static void panels_export_poll_file_dialog(struct panels_export *ex)
{
    if (!ex->fd.dlg || ex->fd.mode == panels_export_dlg_nil) return;
    enum ui_dialog_res res = ui_file_dialog_event(ex->fd.dlg);
    if (res == ui_dialog_none) return;

    enum panels_export_dlg_mode mode = ex->fd.mode;
    ex->fd.mode = panels_export_dlg_nil;
    if (res != ui_dialog_ok) return;

    struct str path = ui_file_dialog_path(ex->fd.dlg);
    if (!path_is_valid(path)) return;

    struct str parent = path_parent(path);
    if (path_is_dir(parent)) strbuf_set(&ex->fd.dir, parent);

    if (mode == panels_export_dlg_print)
        panels_export_start_job(ex, path);
    else if (mode == panels_export_dlg_portable)
        panels_export_run_portable(path);
    else if (mode == panels_export_dlg_dd)
        panels_export_run_dd(path);
}

static void panels_export_event_print(struct panels_export *ex)
{
    if (ui_dropdown_event(&ex->ui.print.preset.dd)) {
        panels_export_apply_selected_preset(ex);
        panels_export_set_save_as_open(ex, false);
    }

    if (ui_button_event(&ex->ui.print.preset.manage)) {
        chrome_hide(chrome_view_export);
        chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_export);
        return;
    }

    if (ui_button_event(&ex->ui.print.preset.open))
        panels_export_set_save_as_open(ex, !ex->save_as.open);

    if (ex->save_as.open) {
        enum ui_input_ev pev = ui_input_poll(&ex->ui.print.preset.save.name);
        if (pev & ui_input_ev_changed) ex->save_as.err = nullptr;
        bool cancel_p = ui_button_event(&ex->ui.print.preset.save.cancel);
        bool save_p = ui_button_event(&ex->ui.print.preset.save.ok);
        bool esc_p = ev_key_press(ev_key_escape, ev_mods_nil);
        if (cancel_p || esc_p || (pev & ui_input_ev_cancelled))
            panels_export_set_save_as_open(ex, false);
        else if (save_p || (pev & ui_input_ev_submitted))
            panels_export_save_user_preset(ex, ui_input_str(&ex->ui.print.preset.save.name));
    }

    if (ui_button_event(&ex->ui.print.rec.apply))
        panels_export_apply_recommended(ex);

    uint32_t fev = panels_print_form_event(&ex->form.ui);
    if (fev & panels_print_ev_changed) {
        ex->save_as.err = nullptr;
        panels_export_recompute(ex);
        panels_export_sync_preset_match(ex);
        if (!ex->form.err)
            session_set_map_export_opts(&ex->opts, strbuf_str(&ex->sel_preset_name));
    }

    if ((ui_button_event(&ex->ui.go) || (fev & panels_print_ev_submitted)) && ex->plan.ok) {
        if (panels_export_check_renderer())
            panels_export_open_file_dialog(ex, panels_export_dlg_print);
    }
}

static void panels_export_modal_event(struct ui_modal *m)
{
    struct panels_export *ex = chrome_state(chrome_view_export);
    assert(ex && &ex->modal == m);

    bool was_active = ex->job.active;
    panels_export_poll_file_dialog(ex);
    if (ex->job.active) {
        if (was_active) panels_export_step_job(ex);
        return;
    }

    if (ui_button_event(&ex->ui.close)) {
        chrome_hide(chrome_view_export);
        return;
    }

    if (ui_tabs_event(&ex->ui.tabs) == ui_tabs_ev_select) {
        ex->save_as.err = nullptr;
        if (ui_tabs_selected(&ex->ui.tabs) == panels_export_tab_files)
            panels_export_sync_portable_info(ex);
    }

    uint64_t tab = ui_tabs_selected(&ex->ui.tabs);
    if (tab == panels_export_tab_print) {
        panels_export_event_print(ex);
    }
    else if (tab == panels_export_tab_files) {
        if (ui_button_event(&ex->ui.portable.go))
            panels_export_open_file_dialog(ex, panels_export_dlg_portable);
        else if (ui_button_event(&ex->ui.dd.go))
            panels_export_open_file_dialog(ex, panels_export_dlg_dd);
    }

    panels_export_sync_ui(ex);
}

static void panels_export_modal_dismiss(struct ui_modal *m)
{
    struct panels_export *ex = chrome_state(chrome_view_export);
    if (!ex || &ex->modal != m) return;
    if (ex->job.active) {
        chrome_log(st_warn, "Export cancelled (%zu/%zu written)",
                ex->job.ok_count, ex->job.items.len);
    }
    panels_export_job_clear(ex);
    if (ex->fd.dlg) ui_file_dialog_close(ex->fd.dlg);
    ex->fd.mode = panels_export_dlg_nil;
}

static const struct ui_modal_ops panels_export_modal_ops = {
    .event = panels_export_modal_event,
    .dismiss = panels_export_modal_dismiss,
};


// -----------------------------------------------------------------------------
// lifecycle, sync & elem
// -----------------------------------------------------------------------------

static void panels_export_init(struct chrome_view_state *state)
{
    struct panels_export *ex = mem_alloc_t(ex);
    *ex = (struct panels_export) {
        .save_as = { .node = ui_node_nil },
        .node = {
            .print = ui_node_nil,
            .files = ui_node_nil,
            .go = ui_node_nil,
            .rec = { .box = ui_node_nil, .apply = ui_node_nil },
            .progress = ui_node_nil,
            .missing = ui_node_nil,
        },
        .modal = ui_modal(
                .title = "Export",
                .id = "export",
                .size = panels_st.export.modal.size,
                .min_size = panels_st.export.modal.min,
                .closable = true,
                .resizable = true,
                .ops = &panels_export_modal_ops),
        .ui = {
            .tabs = ui_tabs(.id = "tabs"),
            .print = {
                .scroll = ui_scroll_new(ui_scroll_vert),
                .preset = {
                    .dd     = ui_dropdown(.id = "preset"),
                    .open   = ui_button(.text = "Save", .icon = icon_file_save, .id = "preset_save", .tooltip = "Save current settings as a preset"),
                    .manage = ui_button(.text = "Manage\xe2\x80\xa6", .icon = icon_settings, .id = "preset_manage", .tooltip = "Manage export presets"),
                    .save   = {
                        .name   = ui_input(.placeholder = "Preset name...", .max_len = map_name_max, .id = "preset_name"),
                        .ok     = ui_button(.text = "OK", .variant = ui_btn_primary, .id = "preset_save_ok"),
                        .cancel = ui_button(.icon = icon_close, .variant = ui_btn_ghost, .id = "preset_save_cancel", .tooltip = "Cancel"),
                    },
                },
                .preview = {
                    .w = make_ui_widget(
                            make_dim(panels_st.export.preview.w, panels_st.export.preview.min_h)),
                    .ex = ex,
                },
                .summary  = ui_label(.str = ui_str_buf_new(96), .variant = ui_label_mono_sm, .id = "summary"),
                .rec      = {
                    .cap   = ui_label(.str = ui_str_buf_new(64), .icon = icon_warn, .variant = ui_label_warn, .id = "rec_cap"),
                    .msg   = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_small, .id = "rec_try"),
                    .apply = ui_button(.text = "Apply Recommended", .id = "apply_rec"),
                },
                .progress = {
                    .bar    = ui_progress(.value = 0.0f, .id = "progress"),
                    .lbl    = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_mono_sm, .id = "progress_lbl"),
                    .cancel = ui_button(.text = "Cancel", .id = "progress_cancel"),
                },
            },
            .portable = {
                .summary = ui_label(.str = ui_str_buf_new(96), .variant = ui_label_mono_sm, .id = "portable_summary"),
                .missing = ui_label(.str = ui_str_buf_new(96), .icon = icon_warn, .variant = ui_label_warn, .id = "portable_missing"),
                .go      = ui_button(.text = "Export Portable .locus\xe2\x80\xa6", .variant = ui_btn_primary, .id = "portable_go"),
            },
            .dd = {
                .go = ui_button(.text = "Export .dungeondraft_map\xe2\x80\xa6", .variant = ui_btn_primary, .id = "dd_go"),
            },
            .error = ui_label(.str = ui_str_buf_new(80), .variant = ui_label_error, .id = "error"),
            .close = ui_button(.text = "Close", .id = "close"),
            .go    = ui_button(.text = "Export\xe2\x80\xa6", .variant = ui_btn_primary, .id = "go"),
        },
    };

    ex->ui.print.preview.w.ops = &panels_export_preview_ops;
    ex->ui.print.preview.w.id = "preview";
    panels_print_form_init(&ex->form.ui, session_unit_system());

    strbuf_set_cstr(ui_tabs_add(&ex->ui.tabs, panels_export_tab_print), "Print / Image");
    strbuf_set_cstr(ui_tabs_add(&ex->ui.tabs, panels_export_tab_files), "Map File");
    ui_tabs_select(&ex->ui.tabs, panels_export_tab_print);

    panels_export_build_layout(ex);

    *state = (struct chrome_view_state) {
        .state = ex,
        .view = chrome_view_export,
        .modal = &ex->modal,
        .topics = session_topic_map_meta | session_topic_levels | session_topic_presets,
        .fn = {
            .free = panels_export_free,
            .show = panels_export_show,
            .hide = panels_export_hide,
            .sync = panels_export_sync,
            .elem = panels_export_elem,
            .elem_list = panels_export_elem_list,
        },
    };
}

static void panels_export_free(void *state)
{
    struct panels_export *ex = state;
    panels_export_job_clear(ex);
    arr_free(&ex->job.items);
    io_print_plan_free(&ex->plan.v);
    ui_file_dialog_free(ex->fd.dlg);
    strbuf_free(&ex->fd.dir);
    strbuf_free(&ex->job.base_path);
    strbuf_free(&ex->sel_preset_name);
    ui_modal_free(&ex->modal);
    mem_free(ex);
}

static void panels_export_resolve_initial_preset(
        struct strbuf *out_name, struct io_print_opts *out_opts)
{
    struct str key = str_nil();
    if (io_export_preset_cfg_find_any(
            session_export_presets(), session_map_export_preset(), &key, out_opts))
    {
        strbuf_set(out_name, key);
        return;
    }

    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def def =
        io_export_preset_cfg_resolve_default(session_export_presets());
    strbuf_set(out_name, strbuf_str(&def.name));
    *out_opts = def.opts;
}

static bool panels_export_preset_matches(
        struct str name, const struct io_print_opts *opts)
{
    struct io_print_opts found = {0};
    return io_export_preset_cfg_find_any(session_export_presets(), name, nullptr, &found)
        && io_print_opts_eq(&found, opts);
}

static void panels_export_show(void *state)
{
    struct panels_export *ex = state;
    panels_export_job_clear(ex);
    ex->probe.valid = false;
    ex->save_as.err = nullptr;
    ui_scroll_to(&ex->ui.print.scroll, 0, 0);
    panels_print_form_set_units(&ex->form.ui, session_unit_system());
    const struct map *m = session_map();
    panels_print_form_set_map_scale(&ex->form.ui,
            m ? m->grid.ppi : 0U, m ? m->grid.cell.in : 0.0);

    locus_cleanup(strbuf_free) struct strbuf init_name = {0};
    struct io_print_opts init_opts = io_print_opts_default();
    struct str saved_preset = str_nil();
    bool select_custom = false;
    if (session_map_export_opts(&init_opts, &saved_preset)) {
        if (panels_export_preset_matches(saved_preset, &init_opts))
            strbuf_set(&init_name, saved_preset);
        else
            select_custom = true;
    }
    else {
        panels_export_resolve_initial_preset(&init_name, &init_opts);
    }
    panels_export_rebuild_presets(ex, strbuf_str(&init_name), select_custom);
    panels_print_form_load(&ex->form.ui, &init_opts);
    panels_export_set_save_as_open(ex, false);
    panels_export_recompute(ex);
    panels_export_sync_portable_info(ex);
    panels_export_sync_ui(ex);
    ui_modal_recenter(&ex->modal);
}

static void panels_export_hide(void *state)
{
    struct panels_export *ex = state;
    panels_export_job_clear(ex);
    ex->probe.valid = false;
    if (ex->fd.dlg) ui_file_dialog_close(ex->fd.dlg);
    ex->fd.mode = panels_export_dlg_nil;
    panels_export_set_save_as_open(ex, false);
    ui_scroll_to(&ex->ui.print.scroll, 0, 0);
}

static void panels_export_sync(void *state, uint32_t dirty)
{
    struct panels_export *ex = state;
    if (!ui_modal_is_open(&ex->modal)) return;

    if (dirty & (session_topic_map_meta | session_topic_levels)) {
        if (ex->job.active) {
            panels_export_job_clear(ex);
            chrome_log(st_warn, "Export cancelled: map or levels changed");
        }
        ex->probe.valid = false;
        const struct map *m = session_map();
        panels_print_form_set_map_scale(&ex->form.ui,
                m ? m->grid.ppi : 0U, m ? m->grid.cell.in : 0.0);
    }
    if (dirty & session_topic_presets) {
        panels_print_form_set_units(&ex->form.ui, session_unit_system());
        bool is_custom = strbuf_empty(&ex->sel_preset_name);
        locus_cleanup(strbuf_free) struct strbuf keep = strbuf_clone(&ex->sel_preset_name);
        panels_export_rebuild_presets(ex, strbuf_str(&keep), is_custom);
    }
    if (dirty & (session_topic_map_meta | session_topic_levels | session_topic_presets)) {
        panels_export_recompute(ex);
        if (dirty & session_topic_presets) panels_export_sync_preset_match(ex);
        panels_export_sync_portable_info(ex);
        panels_export_sync_ui(ex);
    }
}

static struct rect panels_export_elem(void *state, struct str elem)
{
    const struct panels_export *ex = state;
    if (str_eq(elem, str_lit("export_tab_print")))
        return ui_tabs_tab_rect(&ex->ui.tabs, panels_export_tab_print);
    if (str_eq(elem, str_lit("export_tab_files")))
        return ui_tabs_tab_rect(&ex->ui.tabs, panels_export_tab_files);
    if (str_eq(elem, str_lit("export_preview")))
        return ui_widget_visible_rect(&ex->ui.print.preview.w);
    if (ex->fd.dlg && ui_file_dialog_is_open(ex->fd.dlg)) {
        struct rect r = ui_file_dialog_elem_prefixed(ex->fd.dlg, elem);
        if (!rect_is_nil(r)) return r;
    }
    return rect_nil();
}

static void panels_export_elem_list(void *state, ui_id_arr *out)
{
    const struct panels_export *ex = state;
    static const struct
    {
        const char *id;
        enum panels_export_tab tab;
    } tabs[] = {
        { "export_tab_print", panels_export_tab_print },
        { "export_tab_files", panels_export_tab_files },
    };
    for (size_t i = 0; i < array_len(tabs); ++i) {
        struct rect r = ui_tabs_tab_rect(&ex->ui.tabs, tabs[i].tab);
        if (r.w > 0 && r.h > 0) arr_push(out, tabs[i].id);
    }
    if (ex->fd.dlg && ui_file_dialog_is_open(ex->fd.dlg))
        ui_file_dialog_list_ids(ex->fd.dlg, out);
}
