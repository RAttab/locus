/* plan.c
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

