/* perf_hud_render.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// rendering primitives & row helpers
// -----------------------------------------------------------------------------

static struct rgba perf_hud_ms_color(double ms)
{
    if (ms <= 8.3)  return ui_st.status.ok;
    if (ms <= 16.6) return ui_st.fg.base;
    if (ms <= 33.0) return ui_st.status.warn;
    return ui_st.status.error;
}

static void perf_hud_render_right(
        render_layer layer, struct font_spec font, unit right_x, struct rect row,
        struct str s, struct rgba fg)
{
    if (!s.len || row.h <= 0) return;
    struct dim d = font_measure(font, s);
    unit ty = row.y + (row.h - font_metrics(font).line_h) / 2;
    render_text(layer, font, make_pos(right_x - d.w, ty), s,
            (struct render_text_opts) { .fg = fg });
}

static void perf_hud_render_ms(
        render_layer layer, unit right_x, struct rect row, double ms, struct rgba fg)
{
    char buf[16] = {0};
    snprintf(buf, sizeof(buf), "%.1f", ms);
    perf_hud_render_right(layer, ui_st.font.mono_sm, right_x, row, make_str_cstr(buf), fg);
}

static void perf_hud_render_pct(
        render_layer layer, unit right_x, struct rect row, double pct, struct rgba fg)
{
    char buf[16] = {0};
    snprintf(buf, sizeof(buf), "%.0f%%", pct);
    perf_hud_render_right(layer, ui_st.font.mono_sm, right_x, row, make_str_cstr(buf), fg);
}

static void perf_hud_render_rule(render_layer l, unit x, unit w, unit y)
{
    render_rect(l, make_rect(x, y, w, 1),
            (struct render_rect_opts) { .fill = ui_st.border.subtle });
}

static void perf_hud_render_pair_row(
        render_layer l, struct rect row,
        struct str left_s, struct rgba left_fg,
        struct str right_s, struct rgba right_fg)
{
    unit half = row.w / 2;
    unit right_x = row.x + half + ui_gap_sm;
    unit right_w = locus_max(row.w - half - ui_gap_sm, (unit) 0);
    ui_widget_render_text_clipped(l, ui_st.font.mono_sm,
            make_rect(row.x, row.y, half, row.h), left_s, left_fg);
    ui_widget_render_text_clipped(l, ui_st.font.mono_sm,
            make_rect(right_x, row.y, right_w, row.h), right_s, right_fg);
}

static void perf_hud_render_swatch_label(
        render_layer l, struct rect row, struct rgba col, struct str label)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit sw_y = row.y + (row.h - st->swatch.sz) / 2;
    render_rect(l, make_rect(row.x, sw_y, st->swatch.sz, st->swatch.sz),
            (struct render_rect_opts) {
                .fill = col,
                .radius = st->swatch.radius,
            });
    unit name_x = row.x + st->swatch.sz + ui_gap_sm;
    unit name_w = locus_max((row.x + row.w) - name_x, (unit) 0);
    if (name_w > 0) {
        ui_widget_render_text_clipped(
                l, ui_st.font.caption, make_rect(name_x, row.y, name_w, row.h),
                label, ui_st.fg.base);
    }
}

struct perf_hud_btn_draw
{
    struct { render_layer bg, fg; } l;
    struct rect r;
    bool active, hover, pressed;
};

static void perf_hud_render_btn(struct perf_hud_btn_draw d, enum icon_id icon)
{
    if (d.r.w <= 0 || d.r.h <= 0) return;

    struct rgba bg = rgba_nil(), border = rgba_nil(), fg = ui_st.fg.muted;
    if (d.active) {
        bg = d.hover ? ui_st.select.hover : ui_st.accent.bg;
        border = d.hover ? ui_st.accent.fg : ui_st.accent.border;
        fg = ui_st.fg.strong;
    }
    else if (d.pressed) {
        bg = ui_st.bg.ctrl.pressed;
        border = ui_st.border.base;
        fg = ui_st.fg.base;
    }
    else if (d.hover) {
        bg = ui_st.bg.ctrl.hover;
        border = ui_st.border.strong;
        fg = ui_st.fg.strong;
    }

    if (!rgba_is_nil(bg) || !rgba_is_nil(border)) {
        render_rect(d.l.bg, d.r, (struct render_rect_opts) {
            .fill = bg, .stroke = border, .stroke_width = 1.0f, .radius = ui_radius_row,
        });
    }

    unit icon_px = locus_min(ui_icon_sm, locus_max(d.r.w - 4, (unit) 0));
    if (icon_px > 0) {
        ui_widget_render_icon(d.l.fg, icon, icon_style_outline, d.r,
                d.r.x + (d.r.w - icon_px) / 2, icon_px, fg);
    }
}

static void perf_hud_render_rec_btn(struct perf_hud_btn_draw d)
{
    if (!d.active) {
        perf_hud_render_btn(d, icon_circle);
        return;
    }
    if (d.r.w <= 0 || d.r.h <= 0) return;

    struct rgba bg = rgba_alpha(ui_st.status.error, d.hover ? 80 : 52);
    render_rect(d.l.bg, d.r, (struct render_rect_opts) {
        .fill = bg, .stroke = ui_st.status.error,
        .stroke_width = 1.0f, .radius = ui_radius_row,
    });
    unit dot = locus_min((unit) 8, locus_max(d.r.w - 8, (unit) 4));
    struct rect dr = make_rect(
            d.r.x + (d.r.w - dot) / 2, d.r.y + (d.r.h - dot) / 2, dot, dot);
    render_rect(d.l.fg, dr, (struct render_rect_opts) {
        .fill = ui_st.status.error, .radius = (float) dot * 0.5f,
    });
}


// -----------------------------------------------------------------------------
// header, histogram & vram bar
// -----------------------------------------------------------------------------

static void perf_hud_render_header(
        const struct chrome_perf_hud *hud, render_layer l,
        const struct engine_perf_frame *disp_f)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    const struct chrome_perf_hud_geom *g = &hud->geom;

    render_rect(l, g->hdr, (struct render_rect_opts) {
        .fill = st->hdr.bg, .radius = ui_radius_panel,
    });
    if (g->hdr.h > (unit) ui_radius_panel) {
        unit cap_h = locus_min((unit) ceilf(ui_radius_panel), g->hdr.h);
        render_rect(l, make_rect(g->hdr.x, g->hdr.y + g->hdr.h - cap_h, g->hdr.w, cap_h),
                (struct render_rect_opts) { .fill = st->hdr.bg });
    }
    render_rect(l + 1, make_rect(g->hdr.x, g->hdr.y + g->hdr.h - 1, g->hdr.w, 1),
            (struct render_rect_opts) { .fill = ui_st.border.base });

    bool rec = engine_perf_rec_active();
    char title_buf[64] = {0};
    struct rgba title_fg = ui_st.fg.muted;
    if (rec) {
        size_t rec_n = engine_perf_rec_len();
        if (engine_perf_ctl_connected())
            snprintf(title_buf, sizeof(title_buf), "Rec(perf) \xc2\xb7 %zuf", rec_n);
        else
            snprintf(title_buf, sizeof(title_buf), "Rec \xc2\xb7 %zuf", rec_n);
        title_fg = ui_st.status.error;
    }
    else if (hud->paused) {
        if (disp_f) {
            snprintf(title_buf, sizeof(title_buf),
                    "Paused \xc2\xb7 %.1f ms", perf_hud_frame_ms(disp_f));
            title_fg = ui_st.accent.fg;
        }
        else {
            snprintf(title_buf, sizeof(title_buf), "Paused \xc2\xb7 --");
        }
    }
    else if (disp_f) {
        double cpu_ms = (double) disp_f->total.cpu_ns / 1e6;
        double gpu_ms = (double) disp_f->total.gpu_ns / 1e6;
        snprintf(title_buf, sizeof(title_buf), "CPU %.1f \xc2\xb7 GPU %.1f ms", cpu_ms, gpu_ms);
        title_fg = perf_hud_ms_color(locus_max(cpu_ms, gpu_ms));
    }
    else {
        snprintf(title_buf, sizeof(title_buf), "CPU -- \xc2\xb7 GPU -- ms");
    }

    unit right_limit = (g->btn.record.w > 0) ? (g->btn.record.x - ui_gap_sm)
                     : (g->btn.pause.w > 0)  ? (g->btn.pause.x - ui_gap_sm)
                                             : (g->hdr.x + g->hdr.w - st->pad);
    unit title_w = locus_max(right_limit - (g->hdr.x + st->pad), (unit) 0);
    if (title_w > 0) {
        ui_widget_render_text_clipped(
                l + 2, ui_st.font.mono_sm,
                make_rect(g->hdr.x + st->pad, g->hdr.y, title_w, g->hdr.h),
                make_str_cstr(title_buf), title_fg);
    }

    bool captured = ui_capture_is(&hud->capture_w);
    perf_hud_render_rec_btn((struct perf_hud_btn_draw) {
        .l = { l + 1, l + 2 }, .r = g->btn.record, .active = rec,
        .hover = hud->btn.hover == perf_hud_btn_record,
        .pressed = captured && hud->btn.pressed == perf_hud_btn_record,
    });
    perf_hud_render_btn((struct perf_hud_btn_draw) {
        .l = { l + 1, l + 2 }, .r = g->btn.pause, .active = hud->paused,
        .hover = hud->btn.hover == perf_hud_btn_pause,
        .pressed = captured && hud->btn.pressed == perf_hud_btn_pause,
    }, hud->paused ? icon_play : icon_pause);
    perf_hud_render_btn((struct perf_hud_btn_draw) {
        .l = { l + 1, l + 2 }, .r = g->btn.reset, .active = false,
        .hover = hud->btn.hover == perf_hud_btn_reset,
        .pressed = captured && hud->btn.pressed == perf_hud_btn_reset,
    }, icon_refresh);
    perf_hud_render_btn((struct perf_hud_btn_draw) {
        .l = { l + 1, l + 2 }, .r = g->btn.expand, .active = hud->expanded,
        .hover = hud->btn.hover == perf_hud_btn_expand,
        .pressed = captured && hud->btn.pressed == perf_hud_btn_expand,
    }, hud->expanded ? icon_chevron_up : icon_chevron_down);
}

struct perf_hud_bar_draw
{
    double scale_ms;
    double total_ms;
    uint64_t stage_sum_ns;
    struct rect col_r;
    unit total_px;
    render_layer l;
    bool dim;
};

static void perf_hud_render_hist_bar_stacked(
        const struct engine_perf_frame *f, struct perf_hud_bar_draw d)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit bot = d.col_r.y + d.col_r.h;
    unit cur_y = bot;
    uint64_t denom_ns = (f->total.gpu_ns > d.stage_sum_ns) ? f->total.gpu_ns : d.stage_sum_ns;

    for (size_t s = 0; s < engine_perf_stage_len; ++s) {
        uint64_t sns = f->stage.gpu_ns[s];
        if (!sns) continue;
        double seg_ms = ((double) sns / (double) denom_ns) * d.total_ms;
        unit seg_h = (unit) llround((seg_ms / d.scale_ms) * (double) d.col_r.h);
        if (seg_h <= 0) continue;
        unit top_y = locus_max(cur_y - seg_h, d.col_r.y);
        unit draw_h = cur_y - top_y;
        if (draw_h <= 0) continue;

        struct rgba col = st->stage.col[s];
        if (d.dim) col = rgba_alpha(col, st->bar_dim.a);
        render_rect(d.l, make_rect(d.col_r.x, top_y, d.col_r.w, draw_h),
                (struct render_rect_opts) { .fill = col });
        cur_y = top_y;
    }

    unit top_target = locus_max(bot - d.total_px, d.col_r.y);
    if (cur_y > top_target) {
        struct rgba rem = ui_st.fg.disabled;
        if (d.dim) rem = rgba_alpha(rem, st->bar_dim.a);
        render_rect(d.l, make_rect(d.col_r.x, top_target, d.col_r.w, cur_y - top_target),
                (struct render_rect_opts) { .fill = rem });
    }
}

static void perf_hud_render_hist_bar(
        const struct chrome_perf_hud *hud, const struct perf_hud_frame_set *fs,
        render_layer l, size_t idx)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    struct rect bars = hud->geom.hist.bars;
    const struct engine_perf_frame *f = fs->frames[idx];
    size_t slot = (engine_perf_hist_cap - fs->count) + idx;
    unit x0 = bars.x + (unit) llround(((double) slot * (double) bars.w) / (double) engine_perf_hist_cap);
    unit x1 = bars.x + (unit) llround(((double) (slot + 1U) * (double) bars.w) / (double) engine_perf_hist_cap);
    unit bw = locus_max(x1 - x0, (unit) 1);

    bool dimming = hud->paused && hud->selected_idx < fs->count;
    bool selected = dimming && (idx == hud->selected_idx);

    double total_ms = perf_hud_frame_ms(f);
    unit total_px = (unit) llround(locus_min(total_ms / fs->scale_ms, 1.0) * (double) bars.h);
    if (total_ms > 0.0 && total_px == 0) total_px = 1;
    unit bot = bars.y + bars.h;

    uint64_t stage_sum_ns = 0;
    if (f->detailed) {
        for (size_t s = 0; s < engine_perf_stage_len; ++s)
            stage_sum_ns += f->stage.gpu_ns[s];
    }

    if (f->detailed && stage_sum_ns > 0) {
        perf_hud_render_hist_bar_stacked(f, (struct perf_hud_bar_draw) {
            .scale_ms = fs->scale_ms,
            .total_ms = total_ms,
            .stage_sum_ns = stage_sum_ns,
            .col_r = make_rect(x0, bars.y, bw, bars.h),
            .total_px = total_px,
            .l = l,
            .dim = dimming && !selected,
        });
    }
    else if (total_px > 0) {
        struct rgba col = perf_hud_ms_color(total_ms);
        if (total_ms <= 16.6 && total_ms > 8.3) col = ui_st.accent.fg;
        if (dimming && !selected) col = rgba_alpha(col, st->bar_dim.a);
        render_rect(l, make_rect(x0, bot - total_px, bw, total_px),
                (struct render_rect_opts) { .fill = col });
    }

    if (selected) {
        unit sel_h = locus_max(total_px, (unit) 3);
        unit sel_y = locus_max(bot - sel_h, bars.y);
        unit sel_w = locus_max(bw, (unit) 2);
        render_rect(l + 1, make_rect(x0, sel_y, sel_w, sel_h), (struct render_rect_opts) {
            .stroke = ui_st.accent.fg,
            .stroke_width = 1.0f,
        });
    }
}

static unit perf_hud_guide_y(struct rect bars, double target_ms, double scale_ms)
{
    unit bot = bars.y + bars.h;
    return bot - (unit) llround((target_ms / scale_ms) * (double) bars.h);
}

static void perf_hud_render_guide(
        render_layer l, struct rect bars, double target_ms, double scale_ms, struct rgba col)
{
    if (target_ms > scale_ms) return;
    unit bot = bars.y + bars.h;
    unit y = perf_hud_guide_y(bars, target_ms, scale_ms);
    if (y < bars.y || bot - y < 4) return;

    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit step = st->guide.dash + st->guide.gap;
    if (step <= 0 || st->guide.dash <= 0) return;

    for (unit gx = bars.x; gx < bars.x + bars.w; gx += step) {
        unit dw = locus_min(st->guide.dash, (bars.x + bars.w) - gx);
        render_rect(l, make_rect(gx, y, dw, 1),
                (struct render_rect_opts) { .fill = col });
    }
}

static void perf_hud_render_histogram(
        const struct chrome_perf_hud *hud, render_layer l,
        const struct perf_hud_frame_set *fs, const struct engine_perf_frame *disp_f)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    const struct chrome_perf_hud_geom *g = &hud->geom;

    render_rect(l, g->hist.well, (struct render_rect_opts) {
        .fill = st->well_bg, .stroke = ui_st.border.subtle,
        .stroke_width = 1.0f, .radius = ui_radius_ctrl,
    });

    char left_buf[48] = {0}, right_buf[48] = {0};
    if (hud->paused) {
        if (hud->selected_idx < fs->count) {
            snprintf(left_buf, sizeof(left_buf),
                    hud->expanded ? "Paused \xc2\xb7 frame -%zu" : "Paused \xc2\xb7 -%zu",
                    fs->count - 1U - hud->selected_idx);
        }
        else {
            snprintf(left_buf, sizeof(left_buf), "Paused \xc2\xb7 hover bar");
        }
    }
    else if (fs->count > 0) {
        snprintf(left_buf, sizeof(left_buf),
                hud->expanded ? "%zuf \xc2\xb7 p95 %.1f ms" : "%zuf \xc2\xb7 p95 %.1fms",
                fs->count, fs->p95_ms);
    }
    else {
        snprintf(left_buf, sizeof(left_buf), "0f \xc2\xb7 p95 --");
    }

    snprintf(right_buf, sizeof(right_buf),
            hud->expanded ? "scale %.0f ms \xc2\xb7 8.3/16.6" : "%.0fms \xc2\xb7 8/16",
            fs->scale_ms);

    struct str right_s = make_str_cstr(right_buf);
    unit right_w = font_measure(ui_st.font.mono_sm, right_s).w;
    unit left_w = locus_max(g->hist.meta.w - right_w - ui_gap_sm, (unit) 0);
    if (left_w > 0) {
        struct str left_s = make_str_cstr(left_buf);
        unit ltxt_w = font_measure(ui_st.font.mono_sm, left_s).w;
        ui_widget_render_text_clipped(
                l + 1, ui_st.font.mono_sm,
                make_rect(g->hist.meta.x, g->hist.meta.y,
                        locus_min(ltxt_w, left_w), g->hist.meta.h),
                left_s, hud->paused ? ui_st.accent.fg : ui_st.fg.muted);
        if (disp_f && disp_f->counts.light.draft && ltxt_w < left_w) {
            ui_widget_render_text_clipped(
                    l + 1, ui_st.font.mono_sm,
                    make_rect(g->hist.meta.x + ltxt_w, g->hist.meta.y,
                            left_w - ltxt_w, g->hist.meta.h),
                    str_lit(" \xc2\xb7 DRAFT"), ui_st.status.warn);
        }
    }
    if (g->hist.meta.w >= right_w) {
        perf_hud_render_right(
                l + 1, ui_st.font.mono_sm, g->hist.meta.x + g->hist.meta.w,
                g->hist.meta, right_s, ui_st.fg.muted);
    }

    if (g->hist.bars.w <= 0 || g->hist.bars.h <= 0) return;

    for (size_t i = 0; i < fs->count; ++i)
        perf_hud_render_hist_bar(hud, fs, l + 1, i);

    unit y_8 = perf_hud_guide_y(g->hist.bars, 8.3, fs->scale_ms);
    unit y_16 = perf_hud_guide_y(g->hist.bars, 16.6, fs->scale_ms);
    if (16.6 > fs->scale_ms || (y_8 - y_16) >= 5)
        perf_hud_render_guide(l + 2, g->hist.bars, 8.3, fs->scale_ms, st->guide.ms8);
    perf_hud_render_guide(l + 2, g->hist.bars, 16.6, fs->scale_ms, st->guide.ms16);
}

static void perf_hud_render_vram_bar(
        const struct chrome_perf_hud *hud, render_layer l,
        const struct engine_vram_stats *vram)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    const struct chrome_perf_hud_geom *g = &hud->geom;
    unit lbl_y = g->vram_bar.y - ui_gap_xs - st->row_h;
    struct rect lbl_r = make_rect(g->vram_bar.x, lbl_y, g->vram_bar.w, st->row_h);

    locus_cleanup(strbuf_free) struct strbuf sz_tracked = {0};
    locus_cleanup(strbuf_free) struct strbuf sz_total = {0};
    locus_cleanup(strbuf_free) struct strbuf sz_peak = {0};
    locus_cleanup(strbuf_free) struct strbuf left_s = {0};
    locus_cleanup(strbuf_free) struct strbuf right_s = {0};

    (void) file_fmt_size(&sz_tracked, vram->total_bytes);
    if (vram->driver.total_bytes > 0) {
        (void) file_fmt_size(&sz_total, vram->driver.total_bytes);
        strbuf_setf(&left_s, "VRAM %s / %s",
                strbuf_cstr(&sz_tracked), strbuf_cstr(&sz_total));
    }
    else {
        strbuf_setf(&left_s, "VRAM %s", strbuf_cstr(&sz_tracked));
    }

    (void) file_fmt_size(&sz_peak, vram->peak_bytes);
    strbuf_setf(&right_s, "Peak %s", strbuf_cstr(&sz_peak));

    unit rw = font_measure(ui_st.font.mono_sm, strbuf_str(&right_s)).w;
    unit lw = locus_max(lbl_r.w - rw - ui_gap_sm, (unit) 0);
    if (lw > 0) {
        ui_widget_render_text_clipped(
                l + 1, ui_st.font.mono_sm, make_rect(lbl_r.x, lbl_r.y, lw, lbl_r.h),
                strbuf_str(&left_s), ui_st.fg.base);
    }
    if (lbl_r.w >= rw) {
        perf_hud_render_right(
                l + 1, ui_st.font.mono_sm, lbl_r.x + lbl_r.w, lbl_r,
                strbuf_str(&right_s), ui_st.fg.muted);
    }

    render_rect(l, g->vram_bar, (struct render_rect_opts) {
        .fill = st->well_bg, .stroke = ui_st.border.subtle,
        .stroke_width = 1.0f, .radius = ui_radius_row,
    });

    struct rect inner = ui_rect_inset(g->vram_bar, make_dim(1, 1));
    if (inner.w <= 0 || inner.h <= 0 || vram->total_bytes == 0) return;

    static const enum engine_vram_cat order[engine_vram_len] = {
        engine_vram_assets_lru, engine_vram_lighting_rts, engine_vram_brush_atlas,
        engine_vram_offscreen_fbos, engine_vram_fonts_icons, engine_vram_gpu_buffers,
        engine_vram_other,
    };

    uint64_t acc = 0;
    unit prev_x = inner.x;
    unit end_x = inner.x + inner.w;
    for (size_t i = 0; i < array_len(order); ++i) {
        enum engine_vram_cat c = order[i];
        if (vram->bytes[c] == 0 || prev_x >= end_x) continue;
        acc += vram->bytes[c];
        unit next_x = inner.x + (unit) llround(
                ((double) acc / (double) vram->total_bytes) * (double) inner.w);
        next_x = locus_bound(next_x, prev_x + 1, end_x);
        render_rect(l + 1, make_rect(prev_x, inner.y, next_x - prev_x, inner.h),
                (struct render_rect_opts) { .fill = st->vram.col[c] });
        prev_x = next_x;
    }
}


// -----------------------------------------------------------------------------
// expanded breakdown tables
// -----------------------------------------------------------------------------

static void perf_hud_render_stages(
        const struct chrome_perf_hud *hud, render_layer l,
        const struct perf_hud_frame_set *fs, const struct engine_perf_frame *disp_f,
        unit *y_io)
{
    static const char *const labels[engine_perf_stage_len] = {
        [engine_perf_stage_events_ui]     = "Events & UI",
        [engine_perf_stage_mesh_cache]    = "Mesh Cache",
        [engine_perf_stage_brush_upload]  = "Brush Upload",
        [engine_perf_stage_albedo]        = "Albedo",
        [engine_perf_stage_light_heights] = "Light: Heights",
        [engine_perf_stage_light_ao]      = "Light: AO",
        [engine_perf_stage_light_accum]   = "Light: Accum",
        [engine_perf_stage_light_denoise] = "Light: Denoise",
        [engine_perf_stage_blur_below]    = "Blur Below",
        [engine_perf_stage_canvas_flush]  = "Canvas & UI",
    };

    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit x = hud->geom.vram_bar.x;
    unit w = hud->geom.vram_bar.w;
    unit y = *y_io;

    perf_hud_render_rule(l, x, w, y + st->pad / 2);
    y += st->pad;

    unit col_w = st->stage.col_w;
    unit col3 = x + w;
    unit col2 = col3 - col_w;
    unit col1 = col2 - col_w;
    unit col0 = col1 - col_w;
    unit label_w = locus_max((hud->paused ? col1 : col0) - x - ui_gap_sm, (unit) 0);

    struct rect hdr_r = make_rect(x, y, w, st->row_h);
    ui_widget_render_text_clipped(l + 1, ui_st.font.caption,
            make_rect(x, y, locus_max(w - (hud->paused ? 3 : 4) * col_w, (unit) 0), st->row_h),
            str_lit("Stage"), ui_st.fg.muted);
    if (hud->paused) {
        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col1, hdr_r, str_lit("CPU"), ui_st.fg.muted);
        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col2, hdr_r, str_lit("GPU"), ui_st.fg.muted);
        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col3, hdr_r, str_lit("Share"), ui_st.fg.muted);
    }
    else {
        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col0, hdr_r, str_lit("CPU"), ui_st.fg.muted);
        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col1, hdr_r, str_lit("GPU"), ui_st.fg.muted);
        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col2, hdr_r, str_lit("p95"), ui_st.fg.muted);
        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col3, hdr_r, str_lit("Peak"), ui_st.fg.muted);
    }
    y += st->row_h;

    uint64_t total_ns = disp_f ? ((disp_f->total.gpu_ns > 0) ? disp_f->total.gpu_ns : disp_f->total.cpu_ns) : 0;
    for (size_t s = 0; s < engine_perf_stage_len; ++s, y += st->row_h) {
        struct rect row_r = make_rect(x, y, w, st->row_h);
        perf_hud_render_swatch_label(l + 1, make_rect(x, y, label_w, st->row_h),
                st->stage.col[s], make_str_cstr(labels[s]));

        double cpu_ms = disp_f ? ((double) disp_f->stage.cpu_ns[s] / 1e6) : 0.0;
        double gpu_ms = disp_f ? ((double) disp_f->stage.gpu_ns[s] / 1e6) : 0.0;

        if (hud->paused) {
            uint64_t share_ns = (disp_f && disp_f->total.gpu_ns > 0)
                ? disp_f->stage.gpu_ns[s] : (disp_f ? disp_f->stage.cpu_ns[s] : 0);
            double pct = total_ns ? (100.0 * (double) share_ns / (double) total_ns) : 0.0;
            perf_hud_render_ms(l + 1, col1, row_r, cpu_ms, ui_st.fg.base);
            perf_hud_render_ms(l + 1, col2, row_r, gpu_ms, ui_st.fg.base);
            perf_hud_render_pct(l + 1, col3, row_r, pct, ui_st.fg.muted);
        }
        else {
            uint64_t p95_buf[engine_perf_hist_cap] = {0};
            for (size_t i = 0; i < fs->count; ++i) {
                p95_buf[i] = (fs->frames[i]->stage.gpu_ns[s] > 0)
                    ? fs->frames[i]->stage.gpu_ns[s]
                    : fs->frames[i]->stage.cpu_ns[s];
            }
            double p95_ms = fs->count ? ((double) perf_hud_calc_p95(p95_buf, fs->count) / 1e6) : 0.0;
            double peak_ms = (double) hud->stage_peaks_ns[s] / 1e6;
            perf_hud_render_ms(l + 1, col0, row_r, cpu_ms, ui_st.fg.base);
            perf_hud_render_ms(l + 1, col1, row_r, gpu_ms, ui_st.fg.base);
            perf_hud_render_ms(l + 1, col2, row_r, p95_ms, ui_st.fg.muted);
            perf_hud_render_ms(l + 1, col3, row_r, peak_ms, ui_st.fg.muted);
        }
    }
    *y_io = y;
}

static void perf_hud_render_counts(
        const struct chrome_perf_hud *hud, render_layer l,
        const struct engine_perf_frame *disp_f, unit *y_io)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit x = hud->geom.vram_bar.x;
    unit w = hud->geom.vram_bar.w;
    unit y = *y_io;

    perf_hud_render_rule(l, x, w, y + st->pad / 2);
    y += st->pad;

    char b0[40] = {0}, b1[40] = {0}, b2[40] = {0}, b3[40] = {0};
    char dirty_buf[24] = {0};
    if (disp_f) {
        const struct engine_perf_counters *c = &disp_f->counts;
        snprintf(b0, sizeof(b0), "Draws %u (%u)", c->render.draws, c->render.quads);
        snprintf(b1, sizeof(b1), "Lights %u/%u", c->light.statics, c->light.dyns);
        snprintf(b2, sizeof(b2), "Walls %u (%u)", c->light.walls, c->light.wall_idx);
        perf_hud_fmt_dirty(c->light.dirty, dirty_buf, sizeof(dirty_buf));
        snprintf(b3, sizeof(b3), "Dirty %s", dirty_buf);
    }
    else {
        snprintf(b0, sizeof(b0), "Draws --");
        snprintf(b1, sizeof(b1), "Lights --");
        snprintf(b2, sizeof(b2), "Walls --");
        snprintf(b3, sizeof(b3), "Dirty -");
    }

    perf_hud_render_pair_row(l + 1, make_rect(x, y, w, st->row_h),
            make_str_cstr(b0), ui_st.fg.base, make_str_cstr(b1), ui_st.fg.base);
    y += st->row_h;
    perf_hud_render_pair_row(l + 1, make_rect(x, y, w, st->row_h),
            make_str_cstr(b2), ui_st.fg.base, make_str_cstr(b3), ui_st.fg.muted);
    y += st->row_h;

    char b4[48] = {0}, b5[24] = {0};
    enum map_light_quality cfg_q = session_light_quality();
    enum map_draft_mode cfg_d = session_draft_mode();
    float scale = disp_f ? disp_f->counts.light.scale : 0.0f;
    const char *scale_s = (scale <= 0.0f) ? "--"
        : (scale < 0.375f) ? "0.25x" : ((scale < 0.75f) ? "0.5x" : "1.0x");

    if (cfg_q == map_light_quality_auto) {
        enum engine_gpu_tier prof_t = engine_gpu_profile().tier;
        enum engine_gpu_tier res_t = (prof_t == engine_gpu_tier_high || prof_t == engine_gpu_tier_low)
            ? prof_t : engine_gpu_tier_medium;
        struct str ts = engine_gpu_tier_str(res_t);
        snprintf(b4, sizeof(b4), "Qual Auto(%.*s) %s", str_fmt(ts), scale_s);
    }
    else {
        enum engine_gpu_tier res_t = (cfg_q == map_light_quality_high) ? engine_gpu_tier_high
            : (cfg_q == map_light_quality_medium) ? engine_gpu_tier_medium : engine_gpu_tier_low;
        struct str ts = engine_gpu_tier_str(res_t);
        snprintf(b4, sizeof(b4), "Qual %.*s %s", str_fmt(ts), scale_s);
    }

    bool in_draft = disp_f && disp_f->counts.light.draft;
    if (in_draft) {
        snprintf(b5, sizeof(b5), "DRAFT");
    }
    else {
        struct str ds = map_draft_mode_label(cfg_d);
        snprintf(b5, sizeof(b5), "Draft %.*s", str_fmt(ds));
    }

    perf_hud_render_pair_row(l + 1, make_rect(x, y, w, st->row_h),
            make_str_cstr(b4), ui_st.fg.base,
            make_str_cstr(b5), in_draft ? ui_st.status.warn : ui_st.fg.muted);
    y += st->row_h;

    char b6[32] = {0}, b7[48] = {0};
    struct assets_db *db = session_assets_db();
    struct assets_gpu_stats gst = db ? assets_db_gpu_stats(db) : (struct assets_gpu_stats) {0};
    if (db && gst.canvas_max_px > 0)
        snprintf(b6, sizeof(b6), "MaxTex %upx", gst.canvas_max_px);
    else
        snprintf(b6, sizeof(b6), "MaxTex --");

    if (db) {
        unsigned long long used_m = (unsigned long long) ((gst.canvas.used + (1ULL << 19)) >> 20);
        unsigned long long bud_m = (unsigned long long) (gst.canvas.budget >> 20);
        if (gst.auto_budget)
            snprintf(b7, sizeof(b7), "LRU %lluM / Auto(%lluM)", used_m, bud_m);
        else
            snprintf(b7, sizeof(b7), "LRU %lluM / %lluM", used_m, bud_m);
    }
    else {
        snprintf(b7, sizeof(b7), "LRU --");
    }

    perf_hud_render_pair_row(l + 1, make_rect(x, y, w, st->row_h),
            make_str_cstr(b6), ui_st.fg.muted,
            make_str_cstr(b7), gst.over_budget ? ui_st.status.warn : ui_st.fg.muted);
    y += st->row_h;
    *y_io = y;
}

static void perf_hud_render_vram_table(
        const struct chrome_perf_hud *hud, render_layer l,
        const struct engine_vram_stats *vram, const struct engine_gl_info *gl, unit *y_io)
{
    static const struct { enum engine_vram_cat cat; const char *label; } rows[] = {
        { engine_vram_assets_lru,     "Assets LRU"     },
        { engine_vram_lighting_rts,   "Lighting RTs"   },
        { engine_vram_brush_atlas,    "Brush Atlas"    },
        { engine_vram_offscreen_fbos, "Offscreen FBOs" },
        { engine_vram_fonts_icons,    "Fonts & Icons"  },
        { engine_vram_gpu_buffers,    "GPU Buffers"    },
        { engine_vram_other,          "Other"          },
    };

    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit x = hud->geom.vram_bar.x;
    unit w = hud->geom.vram_bar.w;
    unit y = *y_io;

    perf_hud_render_rule(l, x, w, y + st->pad / 2);
    y += st->pad;

    unit col_pct = x + w;
    unit col_sz = col_pct - st->vram.pct_w;
    unit label_w = locus_max(col_sz - st->vram.sz_w - x, (unit) 0);

    struct rect hdr_r = make_rect(x, y, w, st->row_h);
    ui_widget_render_text_clipped(l + 1, ui_st.font.caption, hdr_r, str_lit("VRAM"), ui_st.fg.muted);
    perf_hud_render_right(l + 1, ui_st.font.mono_sm, col_sz, hdr_r, str_lit("Size"), ui_st.fg.muted);
    perf_hud_render_right(l + 1, ui_st.font.mono_sm, col_pct, hdr_r, str_lit("%"), ui_st.fg.muted);
    y += st->row_h;

    locus_cleanup(strbuf_free) struct strbuf sz_buf = {0};
    for (size_t i = 0; i < array_len(rows); ++i) {
        enum engine_vram_cat cat = rows[i].cat;
        if (cat == engine_vram_other && vram->bytes[cat] == 0) continue;

        struct rect row_r = make_rect(x, y, w, st->row_h);
        perf_hud_render_swatch_label(l + 1, make_rect(x, y, label_w, st->row_h),
                st->vram.col[cat], make_str_cstr(rows[i].label));

        strbuf_clear(&sz_buf);
        (void) file_fmt_size(&sz_buf, vram->bytes[cat]);
        double pct = vram->total_bytes
            ? (100.0 * (double) vram->bytes[cat] / (double) vram->total_bytes) : 0.0;

        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col_sz, row_r, strbuf_str(&sz_buf), ui_st.fg.base);
        perf_hud_render_pct(l + 1, col_pct, row_r, pct, ui_st.fg.muted);
        y += st->row_h;
    }

    struct rect drv_r = make_rect(x, y, w, st->row_h);
    bool has_drv_mem = vram->driver.source != engine_vram_driver_nil &&
        (vram->driver.free_bytes > 0 || vram->driver.total_bytes > 0);
    const char *drv_lbl = "Driver Free";
    if (has_drv_mem) {
        if (vram->driver.source == engine_vram_driver_nvx) drv_lbl = "Driver Free (NVX)";
        else if (vram->driver.source == engine_vram_driver_ati) drv_lbl = "Driver Free (ATI)";
    }
    ui_widget_render_text_clipped(l + 1, ui_st.font.caption, drv_r, make_str_cstr(drv_lbl), ui_st.fg.muted);
    strbuf_clear(&sz_buf);
    if (has_drv_mem) (void) file_fmt_size(&sz_buf, vram->driver.free_bytes);
    else strbuf_set(&sz_buf, str_lit("N/A"));
    perf_hud_render_right(l + 1, ui_st.font.mono_sm, col_pct, drv_r, strbuf_str(&sz_buf), ui_st.fg.base);
    y += st->row_h;

    locus_cleanup(strbuf_free) struct strbuf gpu_s = {0};
    struct str ren = gl->renderer.len ? gl->renderer : str_lit("N/A");
    strbuf_setf(&gpu_s, "GPU: %.*s", str_fmt(ren));
    ui_widget_render_text_clipped(
            l + 1, ui_st.font.mono_sm, make_rect(x, y, w, st->row_h),
            strbuf_str(&gpu_s), ui_st.fg.muted);
    y += st->row_h;
    *y_io = y;
}


// -----------------------------------------------------------------------------
// view render entry
// -----------------------------------------------------------------------------

static void chrome_perf_hud_render(void *state, struct rect area)
{
    if (!chrome_view_visible(chrome_view_perf_hud)) return;
    struct chrome_perf_hud *hud = state;
    if (!hud) return;

    struct engine_vram_stats vram = engine_vram_snapshot(true);
    perf_hud_compute_geom(hud, area, vram.bytes[engine_vram_other] > 0);
    if (hud->geom.panel.w <= 0 || hud->geom.panel.h <= 0) return;

    struct perf_hud_frame_set fs = {0};
    perf_hud_collect_frames(hud, &fs);

    const struct engine_perf_frame *disp_f = nullptr;
    if (hud->paused) {
        if (hud->selected_idx < fs.count) disp_f = fs.frames[hud->selected_idx];
    }
    else if (fs.count > 0) {
        disp_f = fs.frames[fs.count - 1U];
    }

    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    const struct chrome_perf_hud_geom *g = &hud->geom;
    render_layer l = render_layer_push(4);

    render_rect(l, g->panel, (struct render_rect_opts) {
        .fill = st->bg, .radius = ui_radius_panel,
    });

    render_clip_push(g->panel);
    perf_hud_render_header(hud, l + 1, disp_f);

    if (g->body.h > 0 && g->body.w > 0) {
        render_clip_push(g->body);
        perf_hud_render_histogram(hud, l + 1, &fs, disp_f);
        perf_hud_render_vram_bar(hud, l + 1, &vram);

        if (hud->expanded) {
            struct engine_gl_info gl = engine_gl_info();
            unit y = g->vram_bar.y + g->vram_bar.h;
            perf_hud_render_stages(hud, l + 1, &fs, disp_f, &y);
            perf_hud_render_counts(hud, l + 1, disp_f, &y);
            perf_hud_render_vram_table(hud, l + 1, &vram, &gl, &y);
        }
        render_clip_pop();
    }

    render_clip_pop();
    render_rect(l + 3, g->panel, (struct render_rect_opts) {
        .stroke = st->border, .stroke_width = 1.0f, .radius = ui_radius_panel,
    });
    render_layer_pop();
}
