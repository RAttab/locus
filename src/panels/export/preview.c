/* preview.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// miniature sheet-tile preview widget
// -----------------------------------------------------------------------------

static struct dim panels_export_preview_measure(const struct ui_widget *, struct dim)
{
    return make_dim(panels_st.export.preview.w, panels_st.export.preview.min_h);
}

static struct rect panels_export_scale_subrect(
        struct rect outer, uint32_t full_w, uint32_t full_h,
        uint32_t sx, uint32_t sy, uint32_t sw, uint32_t sh)
{
    if (!full_w || !full_h || !sw || !sh || outer.w <= 0 || outer.h <= 0)
        return rect_nil();

    unit x0 = outer.x + (unit) llround(((double) sx / (double) full_w) * (double) outer.w);
    unit y0 = outer.y + (unit) llround(((double) sy / (double) full_h) * (double) outer.h);
    unit x1 = outer.x + (unit) llround((((double) sx + (double) sw) / (double) full_w) * (double) outer.w);
    unit y1 = outer.y + (unit) llround((((double) sy + (double) sh) / (double) full_h) * (double) outer.h);

    x0 = locus_bound(x0, outer.x, outer.x + outer.w - 1);
    y0 = locus_bound(y0, outer.y, outer.y + outer.h - 1);
    x1 = locus_bound(x1, x0, outer.x + outer.w);
    y1 = locus_bound(y1, y0, outer.y + outer.h);
    return make_rect(x0, y0, locus_max(x1 - x0, (unit) 1), locus_max(y1 - y0, (unit) 1));
}

static void panels_export_render_single_preview(
        render_layer l_bg, render_layer l_fg,
        struct rect box, const struct io_print_plan *plan)
{
    render_rect(l_bg, box, (struct render_rect_opts) {
        .fill = ui_st.bg.ctrl.base,
        .stroke = ui_st.accent.border,
        .stroke_width = 1.0f,
    });

    if (box.w >= 10 && box.h >= 10) {
        struct rect frame = ui_rect_inset(box, make_dim(2, 2));
        render_rect(l_fg, frame, (struct render_rect_opts) {
            .stroke = ui_st.border.strong,
            .stroke_width = 1.0f,
        });
    }

    char lbl[32];
    snprintf(lbl, sizeof(lbl), "%u\xc3\x97%u", plan->map_px.w, plan->map_px.h);
    struct str s = make_str_cstr(lbl);
    struct dim td = font_measure(ui_st.font.caption, s);
    if (box.w >= td.w + 8 && box.h >= td.h + 4) {
        ui_widget_render_icon_text(l_fg, (struct ui_icon_text_opts) {
            .box = box,
            .align = ui_align_center,
            .font = ui_st.font.caption,
            .text = s,
            .fg = ui_st.fg.muted,
        });
    }
}

static void panels_export_render_sheet_tile(
        render_layer l_bg, render_layer l_fg,
        struct rect sheet_r, const struct io_print_sheet *sh)
{
    // Dark drafting-table sheet margin with crisp border
    render_rect(l_bg, sheet_r, (struct render_rect_opts) {
        .fill = ui_st.bg.header,
        .stroke = ui_st.border.strong,
        .stroke_width = 1.0f,
    });

    struct rect art_r = panels_export_scale_subrect(
            sheet_r, sh->px.w, sh->px.h,
            sh->art_px.x, sh->art_px.y, sh->art_px.w, sh->art_px.h);
    struct rect trim_r = panels_export_scale_subrect(
            sheet_r, sh->px.w, sh->px.h,
            sh->trim_px.x, sh->trim_px.y, sh->trim_px.w, sh->trim_px.h);

    // Subtle accent bleed/overlap strips extending past trim_r
    if (!rect_is_nil(art_r)) {
        render_rect(l_bg + 1, art_r, (struct render_rect_opts) {
            .fill = ui_st.accent.wash,
        });
    }

    // Trimmed map area with subtle elevation & crisp accent border
    if (!rect_is_nil(trim_r)) {
        render_rect(l_bg + 2, trim_r, (struct render_rect_opts) {
            .fill = ui_st.bg.ctrl.base,
            .stroke = ui_st.accent.border,
            .stroke_width = 1.0f,
        });

        char lbl[16];
        snprintf(lbl, sizeof(lbl), "R%uC%u", sh->row, sh->col);
        struct str s = make_str_cstr(lbl);
        struct dim td = font_measure(ui_st.font.caption, s);
        if (trim_r.w >= td.w + 6 && trim_r.h >= td.h + 4) {
            ui_widget_render_icon_text(l_fg, (struct ui_icon_text_opts) {
                .box = trim_r,
                .align = ui_align_center,
                .font = ui_st.font.caption,
                .text = s,
                .fg = ui_st.fg.base,
            });
        }
    }
}

static void panels_export_preview_render(struct ui_widget *w)
{
    const struct panels_export_preview *pv = (const struct panels_export_preview *) w;
    const struct panels_export *ex = pv->ex;
    if (!ex || w->w <= 0 || w->h <= 0) return;

    render_layer l = render_layer_push(5);

    render_rect(l, w->r, (struct render_rect_opts) {
        .fill = ui_st.bg.well,
        .stroke = ui_st.border.base,
        .stroke_width = 1.0f,
        .radius = ui_radius_ctrl,
    });

    struct rect inner = ui_rect_inset(w->r, make_dim(ui_gap_lg, ui_gap_lg));
    if (inner.w < 16 || inner.h < 16) {
        render_layer_pop();
        return;
    }

    if (!ex->plan.ok || !ex->plan.v.sheets.len) {
        const char *msg = ex->form.err ? ex->form.err : "Invalid print settings";
        ui_widget_render_icon_text(l + 1, (struct ui_icon_text_opts) {
            .box = inner,
            .align = ui_align_center,
            .font = ui_st.label.muted.font,
            .text = make_str_cstr(msg),
            .fg = ui_st.fg.muted,
        });
        render_layer_pop();
        return;
    }

    const struct io_print_plan *plan = &ex->plan.v;
    uint32_t rows = locus_max(plan->grid.rows, 1U);
    uint32_t cols = locus_max(plan->grid.cols, 1U);
    uint32_t spx_w = plan->sheets.v[0].px.w;
    uint32_t spx_h = plan->sheets.v[0].px.h;
    if (!spx_w || !spx_h) {
        render_layer_pop();
        return;
    }

    unit gap = (rows > 1 || cols > 1) ? ((rows > 8 || cols > 8) ? ui_gap_xs : ui_gap_sm) : 0;
    while (gap > 0 &&
           (inner.w - (unit) (cols - 1U) * gap < (unit) cols * 2 ||
            inner.h - (unit) (rows - 1U) * gap < (unit) rows * 2))
    {
        gap--;
    }

    // Reserve 1px stroke headroom inside the clip rect so edge strokes never clip.
    struct rect fit = ui_rect_inset(inner, make_dim(1, 1));
    unit avail_w = locus_max(fit.w - (unit) (cols - 1U) * gap, (unit) 1);
    unit avail_h = locus_max(fit.h - (unit) (rows - 1U) * gap, (unit) 1);
    double total_w = (double) cols * (double) spx_w;
    double total_h = (double) rows * (double) spx_h;
    double scale = fmin((double) avail_w / total_w, (double) avail_h / total_h);

    unit max_sw = locus_max(avail_w / (unit) cols, (unit) 2);
    unit max_sh = locus_max(avail_h / (unit) rows, (unit) 2);
    unit sw = locus_bound((unit) floor((double) spx_w * scale), (unit) 2, max_sw);
    unit sh = locus_bound((unit) floor((double) spx_h * scale), (unit) 2, max_sh);
    unit grid_w = (unit) cols * sw + (unit) (cols - 1U) * gap;
    unit grid_h = (unit) rows * sh + (unit) (rows - 1U) * gap;
    unit ox = fit.x + locus_max((fit.w - grid_w) / 2, (unit) 0);
    unit oy = fit.y + locus_max((fit.h - grid_h) / 2, (unit) 0);

    render_clip_push(inner);
    if (!ex->opts.tile.enabled) {
        panels_export_render_single_preview(l + 1, l + 4, make_rect(ox, oy, sw, sh), plan);
    }
    else {
        for (size_t i = 0; i < plan->sheets.len; ++i) {
            const struct io_print_sheet *s = &plan->sheets.v[i];
            unit sx = ox + (unit) (s->col - 1U) * (sw + gap);
            unit sy = oy + (unit) (s->row - 1U) * (sh + gap);
            panels_export_render_sheet_tile(l + 1, l + 4, make_rect(sx, sy, sw, sh), s);
        }
    }
    render_clip_pop();

    render_layer_pop();
}

static const struct ui_widget_ops panels_export_preview_ops = {
    .measure = panels_export_preview_measure,
    .render = panels_export_preview_render,
};
