/* jobs.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// file dialog, print job execution & portable export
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
    bool ok = false;
    {
        assets_export_scope(session_assets_db());
        ok = io_print_export_sheet(
                m, it->level_id, &ex->job.opts, sh, strbuf_str(&out_path),
                render_fn, render_ctx, &rep);
    }
    if (!ok)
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

