/* perf_hud.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void chrome_perf_hud_free(void *);
static void chrome_perf_hud_show(void *);
static void chrome_perf_hud_hide(void *);
static struct rect chrome_perf_hud_elem(void *, struct str elem);
static void chrome_perf_hud_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// state & geometry
// -----------------------------------------------------------------------------

enum chrome_perf_hud_btn : uint8_t
{
    perf_hud_btn_nil = 0,
    perf_hud_btn_pause,
    perf_hud_btn_reset,
    perf_hud_btn_expand,
    perf_hud_btn_panel,
};

struct chrome_perf_hud_geom
{
    struct rect panel;
    struct rect hdr;
    struct rect body;
    struct { struct rect pause, reset, expand; } btn;
    struct { struct rect well, meta, bars; } hist;
    struct rect vram_bar;
};

struct chrome_perf_hud
{
    bool expanded;
    bool paused;
    struct { enum chrome_perf_hud_btn pressed, hover; } btn;

    size_t selected_idx;
    struct
    {
        struct engine_perf_frame frames[engine_perf_hist_cap];
        size_t count;
    } freeze;

    uint64_t last_seen_seq;
    uint64_t stage_peaks_ns[engine_perf_stage_len];
    struct chrome_perf_hud_geom geom;
};

struct perf_hud_frame_set
{
    const struct engine_perf_frame *frames[engine_perf_hist_cap];
    size_t count;
    double scale_ms;
    double p95_ms;
};

static struct chrome_perf_hud *perf_hud_state(void)
{
    if (!chrome_view_exists(chrome_view_perf_hud)) return nullptr;
    return chrome_state(chrome_view_perf_hud);
}

static unit perf_hud_want_height(const struct chrome_perf_hud *hud, bool has_vram_other)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit bars_h = hud->expanded ? st->hist.expanded_h : st->hist.compact_h;
    unit well_h = st->hist.meta_h + bars_h + st->hist.pad * 2;
    unit vram_sec_h = st->row_h + ui_gap_xs + st->vram.h;
    unit h = st->hdr.h + st->pad + well_h + st->pad + vram_sec_h + st->pad;
    if (!hud->expanded) return h;

    unit stages_h = (unit) (1U + engine_perf_stage_len) * st->row_h;
    unit counts_h = 2 * st->row_h;
    unit vram_rows = (unit) (has_vram_other ? engine_vram_len : (engine_vram_len - 1U));
    unit vram_tbl_h = (3 + vram_rows) * st->row_h;
    return h + st->pad + stages_h + st->pad + counts_h + st->pad + vram_tbl_h;
}

static void perf_hud_compute_hdr_btns(
        const struct chrome_perf_hud *hud, struct rect hdr, struct chrome_perf_hud_geom *out)
{
    (void) hud;
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit btn_sz = locus_min(st->btn_sz, locus_max(hdr.h - 4, (unit) 0));
    if (btn_sz <= 0) return;

    unit by = hdr.y + (hdr.h - btn_sz) / 2;
    unit bx = hdr.x + hdr.w - st->pad;
    struct rect *slots[3] = { &out->btn.expand, &out->btn.reset, &out->btn.pause };
    for (size_t i = 0; i < array_len(slots); ++i) {
        if (bx - btn_sz < hdr.x + st->pad) break;
        *slots[i] = make_rect(bx - btn_sz, by, btn_sz, btn_sz);
        bx -= btn_sz + ui_gap_xs;
    }
}

static void perf_hud_compute_geom(
        struct chrome_perf_hud *hud, struct rect canvas_r, unit right_w,
        bool has_vram_other)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    struct chrome_perf_hud_geom g = {0};

    struct rect win = engine_area();
    unit right_edge = locus_min(canvas_r.x + canvas_r.w, win.x + win.w - right_w);
    unit avail_w = locus_max(right_edge - canvas_r.x, (unit) 0);
    unit avail_h = locus_max(canvas_r.h - st->margin * 2, (unit) 0);

    unit want_w = hud->expanded ? st->w.expanded : st->w.compact;
    unit max_w = locus_max(avail_w - st->margin * 2, (unit) 0);
    unit w = (max_w > 0) ? locus_min(want_w, max_w) : 0;
    unit want_h = perf_hud_want_height(hud, has_vram_other);
    unit h = (avail_h > 0) ? locus_min(want_h, avail_h) : 0;

    if (w <= 0 || h <= 0) {
        hud->geom = g;
        return;
    }

    unit x = right_edge - st->margin - w;
    if (x < canvas_r.x + st->margin)
        x = canvas_r.x + locus_max((avail_w - w) / 2, (unit) 0);
    unit y = canvas_r.y + st->margin;

    g.panel = make_rect(x, y, w, h);
    unit hdr_h = locus_min(st->hdr.h, h);
    g.hdr = make_rect(x, y, w, hdr_h);
    g.body = make_rect(x, y + hdr_h, w, locus_max(h - hdr_h, (unit) 0));
    perf_hud_compute_hdr_btns(hud, g.hdr, &g);

    unit inner_x = x + st->pad;
    unit inner_w = locus_max(w - st->pad * 2, (unit) 0);
    unit cy = g.body.y + st->pad;

    unit bars_h = hud->expanded ? st->hist.expanded_h : st->hist.compact_h;
    unit well_h = st->hist.meta_h + bars_h + st->hist.pad * 2;
    g.hist.well = make_rect(inner_x, cy, inner_w, well_h);
    unit h_in_x = inner_x + st->hist.pad;
    unit h_in_w = locus_max(inner_w - st->hist.pad * 2, (unit) 0);
    g.hist.meta = make_rect(h_in_x, cy + st->hist.pad, h_in_w, st->hist.meta_h);
    g.hist.bars = make_rect(
            h_in_x, cy + st->hist.pad + st->hist.meta_h, h_in_w, bars_h);

    cy += well_h + st->pad + st->row_h + ui_gap_xs;
    g.vram_bar = make_rect(inner_x, cy, inner_w, st->vram.h);

    hud->geom = g;
}

static void perf_hud_refresh_geom(struct chrome_perf_hud *hud)
{
    struct rect canvas_r = rect_nil();
    unit right_w = 0;
    chrome_canvas_and_right(&canvas_r, &right_w);
    struct engine_vram_stats vram = engine_vram_snapshot(false);
    perf_hud_compute_geom(hud, canvas_r, right_w, vram.bytes[engine_vram_other] > 0);
}


// -----------------------------------------------------------------------------
// sampling, stats & pause helpers
// -----------------------------------------------------------------------------

static double perf_hud_frame_ms(const struct engine_perf_frame *f)
{
    if (!f) return 0.0;
    uint64_t ns = (f->total.gpu_ns > 0) ? f->total.gpu_ns : f->total.cpu_ns;
    return (double) ns / 1e6;
}

static uint64_t perf_hud_calc_p95(uint64_t *vals, size_t n)
{
    if (!n) return 0;
    for (size_t i = 1; i < n; ++i) {
        uint64_t key = vals[i];
        size_t j = i;
        while (j > 0 && vals[j - 1U] > key) {
            vals[j] = vals[j - 1U];
            j--;
        }
        vals[j] = key;
    }
    return vals[(95ULL * (n - 1ULL)) / 100ULL];
}

static double perf_hud_pick_scale_ms(double max_ms)
{
    double scale = 24.0;
    while (scale < max_ms && scale < 2048.0)
        scale = (scale == 24.0) ? 32.0 : (scale * 2.0);
    return scale;
}

static void perf_hud_collect_frames(
        struct chrome_perf_hud *hud, struct perf_hud_frame_set *out)
{
    *out = (struct perf_hud_frame_set) { .scale_ms = 24.0 };
    if (hud->paused) {
        out->count = hud->freeze.count;
        for (size_t i = 0; i < out->count; ++i)
            out->frames[i] = &hud->freeze.frames[i];
    }
    else {
        out->count = engine_perf_history(out->frames, engine_perf_hist_cap, true);
        for (size_t i = 0; i < out->count; ++i) {
            const struct engine_perf_frame *f = out->frames[i];
            if (f->seq <= hud->last_seen_seq) continue;
            hud->last_seen_seq = f->seq;
            for (size_t s = 0; s < engine_perf_stage_len; ++s) {
                uint64_t ns = locus_max(f->stage.gpu_ns[s], f->stage.cpu_ns[s]);
                if (ns > hud->stage_peaks_ns[s])
                    hud->stage_peaks_ns[s] = ns;
            }
        }
    }

    if (!out->count) return;

    double max_ms = 0.0;
    uint64_t ns_buf[engine_perf_hist_cap] = {0};
    for (size_t i = 0; i < out->count; ++i) {
        double ms = perf_hud_frame_ms(out->frames[i]);
        if (ms > max_ms) max_ms = ms;
        uint64_t ns = (out->frames[i]->total.gpu_ns > 0)
            ? out->frames[i]->total.gpu_ns : out->frames[i]->total.cpu_ns;
        ns_buf[i] = ns;
    }

    out->scale_ms = perf_hud_pick_scale_ms(max_ms);
    out->p95_ms = (double) perf_hud_calc_p95(ns_buf, out->count) / 1e6;
}

static size_t perf_hud_hit_bar(const struct chrome_perf_hud *hud, struct pos mp)
{
    if (!hud->paused || !hud->freeze.count) return SIZE_MAX;
    struct rect bars = rect_intersect(hud->geom.hist.bars, hud->geom.body);
    if (bars.w <= 0 || bars.h <= 0 || !rect_contains(bars, mp)) return SIZE_MAX;

    size_t slot = (size_t) (((mp.x - bars.x) * (unit) engine_perf_hist_cap) / bars.w);
    if (slot >= engine_perf_hist_cap) slot = engine_perf_hist_cap - 1U;
    size_t offset = engine_perf_hist_cap - hud->freeze.count;
    if (slot < offset) return SIZE_MAX;
    return slot - offset;
}

static void perf_hud_toggle_pause(struct chrome_perf_hud *hud)
{
    if (hud->paused) {
        hud->paused = false;
        hud->freeze.count = 0;
        hud->selected_idx = SIZE_MAX;
        return;
    }

    engine_perf_flush();
    const struct engine_perf_frame *ptrs[engine_perf_hist_cap] = {0};
    size_t n = engine_perf_history(ptrs, engine_perf_hist_cap, true);
    hud->freeze.count = n;
    for (size_t i = 0; i < n; ++i)
        hud->freeze.frames[i] = *ptrs[i];
    hud->paused = true;
    hud->selected_idx = (n > 0) ? (n - 1U) : SIZE_MAX;
}

static void perf_hud_reset_peaks(struct chrome_perf_hud *hud)
{
    engine_perf_reset_peaks();
    memset(hud->stage_peaks_ns, 0, sizeof(hud->stage_peaks_ns));
}


// -----------------------------------------------------------------------------
// rendering helpers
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

static void perf_hud_render_btn(
        render_layer l_bg, render_layer l_fg, struct rect r,
        enum icon_id icon, bool active, bool hover, bool pressed)
{
    if (r.w <= 0 || r.h <= 0) return;

    struct rgba bg = rgba_nil(), border = rgba_nil(), fg = ui_st.fg.muted;
    if (active) {
        bg = hover ? ui_st.select.hover : ui_st.accent.bg;
        border = hover ? ui_st.accent.fg : ui_st.accent.border;
        fg = ui_st.fg.strong;
    }
    else if (pressed) {
        bg = ui_st.bg.ctrl.pressed;
        border = ui_st.border.base;
        fg = ui_st.fg.base;
    }
    else if (hover) {
        bg = ui_st.bg.ctrl.hover;
        border = ui_st.border.strong;
        fg = ui_st.fg.strong;
    }

    if (!rgba_is_nil(bg) || !rgba_is_nil(border)) {
        render_rect(l_bg, r, (struct render_rect_opts) {
            .fill = bg,
            .stroke = border,
            .stroke_width = 1.0f,
            .radius = ui_radius_row,
        });
    }

    unit icon_px = locus_min(ui_icon_sm, locus_max(r.w - 4, (unit) 0));
    if (icon_px > 0) {
        ui_widget_render_icon(
                l_fg, icon, icon_style_outline, r,
                r.x + (r.w - icon_px) / 2, icon_px, fg);
    }
}

static void perf_hud_render_header(
        const struct chrome_perf_hud *hud, render_layer l,
        const struct engine_perf_frame *disp_f)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    const struct chrome_perf_hud_geom *g = &hud->geom;

    render_rect(l, g->hdr, (struct render_rect_opts) {
        .fill = st->hdr.bg,
        .radius = ui_radius_panel,
    });
    if (g->hdr.h > (unit) ui_radius_panel) {
        unit cap_h = locus_min((unit) ceilf(ui_radius_panel), g->hdr.h);
        render_rect(l, make_rect(g->hdr.x, g->hdr.y + g->hdr.h - cap_h, g->hdr.w, cap_h),
                (struct render_rect_opts) { .fill = st->hdr.bg });
    }
    render_line(l + 1,
            (struct line) {
                make_pos(g->hdr.x, g->hdr.y + g->hdr.h - 1),
                make_pos(g->hdr.x + g->hdr.w, g->hdr.y + g->hdr.h - 1),
            },
            (struct render_line_opts) { .a_fg = ui_st.border.subtle, .width = 1.0f });

    char title_buf[64] = {0};
    struct rgba title_fg = ui_st.fg.muted;
    if (hud->paused) {
        if (disp_f) {
            double ms = perf_hud_frame_ms(disp_f);
            snprintf(title_buf, sizeof(title_buf), "Paused \xc2\xb7 %.1f ms", ms);
            title_fg = ui_st.accent.fg;
        }
        else {
            snprintf(title_buf, sizeof(title_buf), "Paused \xc2\xb7 --");
        }
    }
    else if (disp_f) {
        double cpu_ms = (double) disp_f->total.cpu_ns / 1e6;
        double gpu_ms = (double) disp_f->total.gpu_ns / 1e6;
        snprintf(title_buf, sizeof(title_buf),
                "CPU %.1f \xc2\xb7 GPU %.1f ms", cpu_ms, gpu_ms);
        title_fg = perf_hud_ms_color(locus_max(cpu_ms, gpu_ms));
    }
    else {
        snprintf(title_buf, sizeof(title_buf), "CPU -- \xc2\xb7 GPU -- ms");
    }

    unit right_limit = (g->btn.pause.w > 0) ? (g->btn.pause.x - ui_gap_sm)
                                            : (g->hdr.x + g->hdr.w - st->pad);
    unit title_w = locus_max(right_limit - (g->hdr.x + st->pad), (unit) 0);
    if (title_w > 0) {
        ui_widget_render_text_clipped(
                l + 2, ui_st.font.mono_sm,
                make_rect(g->hdr.x + st->pad, g->hdr.y, title_w, g->hdr.h),
                make_str_cstr(title_buf), title_fg);
    }

    perf_hud_render_btn(l + 1, l + 2, g->btn.pause,
            hud->paused ? icon_play : icon_pause, hud->paused,
            hud->btn.hover == perf_hud_btn_pause,
            hud->btn.pressed == perf_hud_btn_pause);
    perf_hud_render_btn(l + 1, l + 2, g->btn.reset,
            icon_refresh, false,
            hud->btn.hover == perf_hud_btn_reset,
            hud->btn.pressed == perf_hud_btn_reset);
    perf_hud_render_btn(l + 1, l + 2, g->btn.expand,
            hud->expanded ? icon_chevron_up : icon_chevron_down, hud->expanded,
            hud->btn.hover == perf_hud_btn_expand,
            hud->btn.pressed == perf_hud_btn_expand);
}

static void perf_hud_render_hist_bar(
        const struct chrome_perf_hud *hud, render_layer l, render_layer l_fg,
        struct rect bars, const struct engine_perf_frame *f,
        size_t idx, size_t count, double scale_ms)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    size_t slot = (engine_perf_hist_cap - count) + idx;
    unit x0 = bars.x + (unit) llround(((double) slot * (double) bars.w) / (double) engine_perf_hist_cap);
    unit x1 = bars.x + (unit) llround(((double) (slot + 1U) * (double) bars.w) / (double) engine_perf_hist_cap);
    unit bw = locus_max(x1 - x0, (unit) 1);

    bool dimming = hud->paused && hud->selected_idx < count;
    bool selected = dimming && (idx == hud->selected_idx);

    double total_ms = perf_hud_frame_ms(f);
    unit total_px = (unit) llround(locus_min(total_ms / scale_ms, 1.0) * (double) bars.h);
    if (total_ms > 0.0 && total_px == 0) total_px = 1;
    unit bot = bars.y + bars.h;

    uint64_t stage_sum_ns = 0;
    if (f->detailed) {
        for (size_t s = 0; s < engine_perf_stage_len; ++s)
            stage_sum_ns += f->stage.gpu_ns[s];
    }

    if (f->detailed && stage_sum_ns > 0) {
        unit cur_y = bot;
        uint64_t denom_ns = (f->total.gpu_ns > stage_sum_ns) ? f->total.gpu_ns : stage_sum_ns;
        for (size_t s = 0; s < engine_perf_stage_len; ++s) {
            uint64_t sns = f->stage.gpu_ns[s];
            if (!sns) continue;
            double seg_ms = ((double) sns / (double) denom_ns) * total_ms;
            unit seg_h = (unit) llround((seg_ms / scale_ms) * (double) bars.h);
            if (seg_h <= 0) continue;
            unit top_y = locus_max(cur_y - seg_h, bars.y);
            unit draw_h = cur_y - top_y;
            if (draw_h > 0) {
                struct rgba col = st->stage_col[s];
                if (dimming && !selected) col = rgba_alpha(col, st->bar_dim.a);
                render_rect(l, make_rect(x0, top_y, bw, draw_h),
                        (struct render_rect_opts) { .fill = col });
            }
            cur_y = top_y;
        }
        unit top_target = locus_max(bot - total_px, bars.y);
        if (cur_y > top_target) {
            struct rgba rem = ui_st.fg.disabled;
            if (dimming && !selected) rem = rgba_alpha(rem, st->bar_dim.a);
            render_rect(l, make_rect(x0, top_target, bw, cur_y - top_target),
                    (struct render_rect_opts) { .fill = rem });
        }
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
        render_rect(l_fg, make_rect(x0, sel_y, sel_w, sel_h), (struct render_rect_opts) {
            .stroke = ui_st.accent.fg,
            .stroke_width = 1.0f,
        });
    }
}

static void perf_hud_render_guide(
        render_layer l, struct rect bars, double target_ms, double scale_ms, struct rgba col)
{
    if (target_ms > scale_ms) return;
    unit y = bars.y + bars.h - (unit) llround((target_ms / scale_ms) * (double) bars.h);
    if (y < bars.y || y >= bars.y + bars.h) return;

    render_line(l,
            (struct line) { make_pos(bars.x, y), make_pos(bars.x + bars.w, y) },
            (struct render_line_opts) {
                .a_fg = col,
                .width = 1.0f,
                .dash = { .len = 3.0f, .gap = 3.0f },
            });
}

static void perf_hud_render_histogram(
        const struct chrome_perf_hud *hud, render_layer l,
        const struct perf_hud_frame_set *fs)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    const struct chrome_perf_hud_geom *g = &hud->geom;

    render_rect(l, g->hist.well, (struct render_rect_opts) {
        .fill = st->well_bg,
        .stroke = ui_st.border.subtle,
        .stroke_width = 1.0f,
        .radius = ui_radius_ctrl,
    });

    char left_buf[48] = {0};
    char right_buf[48] = {0};
    if (hud->paused) {
        if (hud->selected_idx < fs->count) {
            size_t age = fs->count - 1U - hud->selected_idx;
            snprintf(left_buf, sizeof(left_buf),
                    hud->expanded ? "Paused \xc2\xb7 frame -%zu" : "Paused \xc2\xb7 -%zu", age);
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
        ui_widget_render_text_clipped(
                l + 1, ui_st.font.mono_sm,
                make_rect(g->hist.meta.x, g->hist.meta.y, left_w, g->hist.meta.h),
                make_str_cstr(left_buf),
                hud->paused ? ui_st.accent.fg : ui_st.fg.muted);
    }
    if (g->hist.meta.w >= right_w) {
        perf_hud_render_right(
                l + 1, ui_st.font.mono_sm, g->hist.meta.x + g->hist.meta.w,
                g->hist.meta, right_s, ui_st.fg.muted);
    }

    if (g->hist.bars.w <= 0 || g->hist.bars.h <= 0) return;

    perf_hud_render_guide(l + 1, g->hist.bars, 8.3, fs->scale_ms, st->guide.ms8);
    perf_hud_render_guide(l + 1, g->hist.bars, 16.6, fs->scale_ms, st->guide.ms16);

    for (size_t i = 0; i < fs->count; ++i)
        perf_hud_render_hist_bar(hud, l + 1, l + 2, g->hist.bars, fs->frames[i],
                i, fs->count, fs->scale_ms);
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
        .fill = st->well_bg,
        .stroke = ui_st.border.subtle,
        .stroke_width = 1.0f,
        .radius = ui_radius_row,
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

static void perf_hud_render_rule(render_layer l, unit x, unit w, unit y)
{
    render_line(l,
            (struct line) { make_pos(x, y), make_pos(x + w, y) },
            (struct render_line_opts) { .a_fg = ui_st.border.subtle, .width = 1.0f });
}

static void perf_hud_render_stages(
        const struct chrome_perf_hud *hud, render_layer l,
        const struct perf_hud_frame_set *fs, const struct engine_perf_frame *disp_f,
        unit *y_io)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit x = hud->geom.vram_bar.x;
    unit w = hud->geom.vram_bar.w;
    unit y = *y_io;

    perf_hud_render_rule(l, x, w, y + st->pad / 2);
    y += st->pad;

    unit col_w = 50;
    unit col3 = x + w;
    unit col2 = col3 - col_w;
    unit col1 = col2 - col_w;
    unit col0 = col1 - col_w;
    unit name_x = x + st->swatch_sz + ui_gap_sm;
    unit name_w = locus_max((hud->paused ? col1 : col0) - name_x - ui_gap_sm, (unit) 0);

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
        unit sw_y = y + (st->row_h - st->swatch_sz) / 2;
        render_rect(l + 1, make_rect(x, sw_y, st->swatch_sz, st->swatch_sz), (struct render_rect_opts) {
            .fill = st->stage_col[s],
            .radius = 1.5f,
        });
        ui_widget_render_text_clipped(l + 1, ui_st.font.caption,
                make_rect(name_x, y, name_w, st->row_h),
                make_str_cstr(engine_perf_stage_name((enum engine_perf_stage) s)), ui_st.fg.base);

        double cpu_ms = disp_f ? ((double) disp_f->stage.cpu_ns[s] / 1e6) : 0.0;
        double gpu_ms = disp_f ? ((double) disp_f->stage.gpu_ns[s] / 1e6) : 0.0;
        char c_buf[16] = {0}, g_buf[16] = {0};
        snprintf(c_buf, sizeof(c_buf), "%.1f", cpu_ms);
        snprintf(g_buf, sizeof(g_buf), "%.1f", gpu_ms);

        if (hud->paused) {
            uint64_t share_ns = (disp_f && disp_f->total.gpu_ns > 0)
                ? disp_f->stage.gpu_ns[s] : (disp_f ? disp_f->stage.cpu_ns[s] : 0);
            double pct = total_ns ? (100.0 * (double) share_ns / (double) total_ns) : 0.0;
            char sh_buf[16] = {0};
            snprintf(sh_buf, sizeof(sh_buf), "%.0f%%", pct);
            perf_hud_render_right(l + 1, ui_st.font.mono_sm, col1, row_r, make_str_cstr(c_buf), ui_st.fg.base);
            perf_hud_render_right(l + 1, ui_st.font.mono_sm, col2, row_r, make_str_cstr(g_buf), ui_st.fg.base);
            perf_hud_render_right(l + 1, ui_st.font.mono_sm, col3, row_r, make_str_cstr(sh_buf), ui_st.fg.muted);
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
            char p_buf[16] = {0}, pk_buf[16] = {0};
            snprintf(p_buf, sizeof(p_buf), "%.1f", p95_ms);
            snprintf(pk_buf, sizeof(pk_buf), "%.1f", peak_ms);
            perf_hud_render_right(l + 1, ui_st.font.mono_sm, col0, row_r, make_str_cstr(c_buf), ui_st.fg.base);
            perf_hud_render_right(l + 1, ui_st.font.mono_sm, col1, row_r, make_str_cstr(g_buf), ui_st.fg.base);
            perf_hud_render_right(l + 1, ui_st.font.mono_sm, col2, row_r, make_str_cstr(p_buf), ui_st.fg.muted);
            perf_hud_render_right(l + 1, ui_st.font.mono_sm, col3, row_r, make_str_cstr(pk_buf), ui_st.fg.muted);
        }
    }
    *y_io = y;
}

static void perf_hud_fmt_dirty(uint8_t dirty, char *buf, size_t cap)
{
    static const struct { uint8_t bit; char ch; } flags[] = {
        { engine_perf_light_walls,   'W' },
        { engine_perf_light_heights, 'H' },
        { engine_perf_light_mips,    'M' },
        { engine_perf_light_ao,      'A' },
        { engine_perf_light_static,  'S' },
        { engine_perf_light_dyn,     'D' },
        { engine_perf_light_denoise, 'N' },
        { engine_perf_light_blur,    'B' },
    };
    size_t n = 0;
    for (size_t i = 0; i < array_len(flags) && n + 2 < cap; ++i) {
        if (!(dirty & flags[i].bit)) continue;
        if (n > 0) buf[n++] = ' ';
        buf[n++] = flags[i].ch;
    }
    if (n == 0 && cap > 1) buf[n++] = '-';
    buf[n] = '\0';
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

    unit half = w / 2;
    unit right_x = x + half + ui_gap_sm;
    unit right_w = locus_max(w - half - ui_gap_sm, (unit) 0);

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

    ui_widget_render_text_clipped(l + 1, ui_st.font.mono_sm,
            make_rect(x, y, half, st->row_h), make_str_cstr(b0), ui_st.fg.base);
    ui_widget_render_text_clipped(l + 1, ui_st.font.mono_sm,
            make_rect(right_x, y, right_w, st->row_h), make_str_cstr(b1), ui_st.fg.base);
    y += st->row_h;

    ui_widget_render_text_clipped(l + 1, ui_st.font.mono_sm,
            make_rect(x, y, half, st->row_h), make_str_cstr(b2), ui_st.fg.base);
    ui_widget_render_text_clipped(l + 1, ui_st.font.mono_sm,
            make_rect(right_x, y, right_w, st->row_h), make_str_cstr(b3), ui_st.fg.muted);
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
    unit col_sz = col_pct - 44;
    unit name_x = x + st->swatch_sz + ui_gap_sm;
    unit name_w = locus_max(col_sz - 64 - name_x, (unit) 0);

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
        unit sw_y = y + (st->row_h - st->swatch_sz) / 2;
        render_rect(l + 1, make_rect(x, sw_y, st->swatch_sz, st->swatch_sz), (struct render_rect_opts) {
            .fill = st->vram.col[cat],
            .radius = 1.5f,
        });
        ui_widget_render_text_clipped(l + 1, ui_st.font.caption,
                make_rect(name_x, y, name_w, st->row_h),
                make_str_cstr(rows[i].label), ui_st.fg.base);

        strbuf_clear(&sz_buf);
        (void) file_fmt_size(&sz_buf, vram->bytes[cat]);
        double pct = vram->total_bytes
            ? (100.0 * (double) vram->bytes[cat] / (double) vram->total_bytes) : 0.0;
        char pct_buf[16] = {0};
        snprintf(pct_buf, sizeof(pct_buf), "%.0f%%", pct);

        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col_sz, row_r, strbuf_str(&sz_buf), ui_st.fg.base);
        perf_hud_render_right(l + 1, ui_st.font.mono_sm, col_pct, row_r, make_str_cstr(pct_buf), ui_st.fg.muted);
        y += st->row_h;
    }

    struct rect drv_r = make_rect(x, y, w, st->row_h);
    bool has_drv_mem = vram->driver.available &&
        (vram->driver.free_bytes > 0 || vram->driver.total_bytes > 0);
    const char *drv_lbl = "Driver Free";
    if (has_drv_mem && vram->driver.source) {
        if (str_contains_ci(make_str_cstr(vram->driver.source), str_lit("NVX")))
            drv_lbl = "Driver Free (NVX)";
        else if (str_contains_ci(make_str_cstr(vram->driver.source), str_lit("ATI")))
            drv_lbl = "Driver Free (ATI)";
    }
    ui_widget_render_text_clipped(l + 1, ui_st.font.caption, drv_r, make_str_cstr(drv_lbl), ui_st.fg.muted);
    strbuf_clear(&sz_buf);
    if (has_drv_mem) (void) file_fmt_size(&sz_buf, vram->driver.free_bytes);
    else strbuf_set(&sz_buf, str_lit("N/A"));
    perf_hud_render_right(l + 1, ui_st.font.mono_sm, col_pct, drv_r, strbuf_str(&sz_buf), ui_st.fg.base);
    y += st->row_h;

    locus_cleanup(strbuf_free) struct strbuf gpu_s = {0};
    strbuf_setf(&gpu_s, "GPU: %s", (gl->renderer && gl->renderer[0]) ? gl->renderer : "N/A");
    ui_widget_render_text_clipped(
            l + 1, ui_st.font.mono_sm, make_rect(x, y, w, st->row_h),
            strbuf_str(&gpu_s), ui_st.fg.muted);
    y += st->row_h;
    *y_io = y;
}


// -----------------------------------------------------------------------------
// view callbacks & module hooks
// -----------------------------------------------------------------------------

static void chrome_perf_hud_free(void *state)
{
    engine_perf_set_detailed(engine_perf_src_hud, false);
    mem_free(state);
}

static void chrome_perf_hud_show(void *state)
{
    struct chrome_perf_hud *hud = state;
    hud->paused = false;
    hud->freeze.count = 0;
    hud->selected_idx = SIZE_MAX;
    hud->btn.hover = perf_hud_btn_nil;
    hud->btn.pressed = perf_hud_btn_nil;
    engine_perf_set_detailed(engine_perf_src_hud, true);
    perf_hud_refresh_geom(hud);
    engine_redraw();
}

static void chrome_perf_hud_hide(void *state)
{
    struct chrome_perf_hud *hud = state;
    hud->paused = false;
    hud->freeze.count = 0;
    hud->selected_idx = SIZE_MAX;
    hud->btn.hover = perf_hud_btn_nil;
    hud->btn.pressed = perf_hud_btn_nil;
    hud->geom = (struct chrome_perf_hud_geom) {0};
    engine_perf_set_detailed(engine_perf_src_hud, false);
    engine_redraw();
}

static struct rect chrome_perf_hud_elem(void *state, struct str elem)
{
    struct chrome_perf_hud *hud = state;
    if (hud->geom.panel.w <= 0 || hud->geom.panel.h <= 0)
        perf_hud_refresh_geom(hud);

    const struct chrome_perf_hud_geom *g = &hud->geom;
    if (str_empty(elem) || str_eq(elem, str_lit("panel"))) return g->panel;
    if (str_eq(elem, str_lit("pause")))     return g->btn.pause;
    if (str_eq(elem, str_lit("reset")))     return g->btn.reset;
    if (str_eq(elem, str_lit("expand")))    return g->btn.expand;
    if (str_eq(elem, str_lit("histogram"))) return g->hist.well;
    return rect_nil();
}

static void chrome_perf_hud_elem_list(void *state, ui_id_arr *out)
{
    static const char *const ids[] = { "panel", "pause", "reset", "expand", "histogram" };
    for (size_t i = 0; i < array_len(ids); ++i) {
        struct rect r = chrome_perf_hud_elem(state, make_str_cstr(ids[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, ids[i]);
    }
}

void chrome_perf_hud_init(struct chrome_view_state *state)
{
    struct chrome_perf_hud *hud = mem_alloc_t(hud);
    hud->selected_idx = SIZE_MAX;

    *state = (struct chrome_view_state) {
        .state = hud,
        .view = chrome_view_perf_hud,
        .slots = chrome_slot_nil,
        .no_auto_show = true,
        .fn = {
            .free = chrome_perf_hud_free,
            .show = chrome_perf_hud_show,
            .hide = chrome_perf_hud_hide,
            .elem = chrome_perf_hud_elem,
            .elem_list = chrome_perf_hud_elem_list,
        },
    };
}

static enum chrome_perf_hud_btn perf_hud_hit_btn(
        const struct chrome_perf_hud *hud, struct pos mp)
{
    const struct chrome_perf_hud_geom *g = &hud->geom;
    if (g->btn.pause.w > 0 && rect_contains(g->btn.pause, mp))   return perf_hud_btn_pause;
    if (g->btn.reset.w > 0 && rect_contains(g->btn.reset, mp))   return perf_hud_btn_reset;
    if (g->btn.expand.w > 0 && rect_contains(g->btn.expand, mp)) return perf_hud_btn_expand;
    if (rect_contains(g->panel, mp))                             return perf_hud_btn_panel;
    return perf_hud_btn_nil;
}

static void perf_hud_set_hover_tooltip(const struct chrome_perf_hud *hud)
{
    const struct chrome_perf_hud_geom *g = &hud->geom;
    switch (hud->btn.hover)
    {
    case perf_hud_btn_pause: {
        ui_tooltip_set(g->btn.pause,
                ui_str_c(hud->paused ? "Resume Sampling" : "Pause & Inspect"));
        break;
    }
    case perf_hud_btn_reset: {
        ui_tooltip_set(g->btn.reset, ui_str_c("Reset Peaks"));
        break;
    }
    case perf_hud_btn_expand: {
        ui_tooltip_set(g->btn.expand,
                ui_str_c(hud->expanded ? "Collapse Details" : "Expand Details"));
        break;
    }
    default: { break; }
    }
}

static void perf_hud_handle_buttons(
        struct chrome_perf_hud *hud, struct pos mp, enum chrome_perf_hud_btn hover)
{
    bool in_panel = rect_contains(hud->geom.panel, mp);
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) {
            if (in_panel) ev_consume_button(ev);
            continue;
        }
        if (ev->state == ev_state_down && in_panel) {
            hud->btn.pressed = hover;
            ev_consume_button(ev);
            engine_redraw();
        }
        else if (ev->state == ev_state_up && hud->btn.pressed != perf_hud_btn_nil) {
            enum chrome_perf_hud_btn pressed = hud->btn.pressed;
            hud->btn.pressed = perf_hud_btn_nil;
            ev_consume_button(ev);
            if (pressed == hover) {
                if (pressed == perf_hud_btn_pause) perf_hud_toggle_pause(hud);
                else if (pressed == perf_hud_btn_reset) perf_hud_reset_peaks(hud);
                else if (pressed == perf_hud_btn_expand) {
                    hud->expanded = !hud->expanded;
                    perf_hud_refresh_geom(hud);
                }
            }
            engine_redraw();
        }
    }

    if (in_panel) ev_consume_all_scroll();
}

void chrome_perf_hud_event(void)
{
    if (!chrome_view_visible(chrome_view_perf_hud)) return;
    struct chrome_perf_hud *hud = perf_hud_state();
    if (!hud) return;

    perf_hud_refresh_geom(hud);
    if (rect_is_nil(hud->geom.panel)) {
        hud->btn.hover = perf_hud_btn_nil;
        hud->btn.pressed = perf_hud_btn_nil;
        return;
    }

    if (ui_overlay_active() ||
        (ui_capture_any() && hud->btn.pressed == perf_hud_btn_nil))
    {
        hud->btn.hover = perf_hud_btn_nil;
        hud->btn.pressed = perf_hud_btn_nil;
        return;
    }

    struct pos mp = ev_mouse_pos();
    enum chrome_perf_hud_btn prev_hover = hud->btn.hover;
    enum chrome_perf_hud_btn hover = perf_hud_hit_btn(hud, mp);
    hud->btn.hover = hover;
    if (hover != prev_hover) engine_redraw();

    perf_hud_set_hover_tooltip(hud);
    perf_hud_handle_buttons(hud, mp, hover);

    if (hud->paused) {
        size_t hit = perf_hud_hit_bar(hud, mp);
        if (hit != SIZE_MAX && hit != hud->selected_idx) {
            hud->selected_idx = hit;
            engine_redraw();
        }
    }
}

void chrome_perf_hud_render(struct rect canvas_r, unit right_w)
{
    if (!chrome_view_visible(chrome_view_perf_hud)) return;
    struct chrome_perf_hud *hud = perf_hud_state();
    if (!hud) return;

    struct engine_vram_stats vram = engine_vram_snapshot(true);
    perf_hud_compute_geom(hud, canvas_r, right_w, vram.bytes[engine_vram_other] > 0);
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
        .fill = st->bg,
        .radius = ui_radius_panel,
    });

    render_clip_push(g->panel);
    perf_hud_render_header(hud, l + 1, disp_f);

    if (g->body.h > 0 && g->body.w > 0) {
        render_clip_push(g->body);
        perf_hud_render_histogram(hud, l + 1, &fs);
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
        .stroke = st->border,
        .stroke_width = 1.0f,
        .radius = ui_radius_panel,
    });
    render_layer_pop();
}

bool chrome_perf_hud_hits_point(struct pos p)
{
    if (!chrome_view_visible(chrome_view_perf_hud)) return false;
    struct chrome_perf_hud *hud = perf_hud_state();
    if (!hud) return false;
    if (hud->geom.panel.w <= 0 || hud->geom.panel.h <= 0)
        perf_hud_refresh_geom(hud);
    return rect_contains(hud->geom.panel, p);
}

void chrome_perf_hud_dump(struct strbuf *out)
{
    if (!out) return;
    engine_perf_flush();

    struct engine_gl_info gl = engine_gl_info();
    const struct engine_perf_frame *f = engine_perf_latest_ready();
    struct engine_vram_stats vram = engine_vram_snapshot(true);

    strbuf_fmt(out, "perf: renderer=\"%s\" software=%d detailed=%d\n",
            gl.renderer ? gl.renderer : "N/A",
            (int) gl.is_software,
            (int) (f ? f->detailed : engine_perf_detailed()));

    if (f) {
        char dirty_buf[24] = {0};
        perf_hud_fmt_dirty(f->counts.light.dirty, dirty_buf, sizeof(dirty_buf));
        strbuf_fmt(out,
                "perf: frame=%llu cpu_ms=%.3f gpu_ms=%.3f swap_ms=%.3f "
                "draws=%u quads=%u tris=%u lights=%u/%u walls=%u(%u) dirty=%s\n",
                (unsigned long long) f->seq,
                (double) f->total.cpu_ns / 1e6,
                (double) f->total.gpu_ns / 1e6,
                (double) f->total.swap_ns / 1e6,
                f->counts.render.draws, f->counts.render.quads, f->counts.render.tris,
                f->counts.light.statics, f->counts.light.dyns,
                f->counts.light.walls, f->counts.light.wall_idx, dirty_buf);

        if (f->detailed) {
            strbuf_append(out, str_lit("perf: stages_ms:"));
            for (size_t s = 0; s < engine_perf_stage_len; ++s) {
                strbuf_fmt(out, " %s=%.3f/%.3f",
                        engine_perf_stage_name((enum engine_perf_stage) s),
                        (double) f->stage.cpu_ns[s] / 1e6,
                        (double) f->stage.gpu_ns[s] / 1e6);
            }
            strbuf_push(out, '\n');
        }
    }

    locus_cleanup(strbuf_free) struct strbuf sz_tracked = {0};
    locus_cleanup(strbuf_free) struct strbuf sz_peak = {0};
    (void) file_fmt_size(&sz_tracked, vram.total_bytes);
    (void) file_fmt_size(&sz_peak, vram.peak_bytes);
    strbuf_fmt(out, "perf: vram tracked=%s peak=%s",
            strbuf_cstr(&sz_tracked), strbuf_cstr(&sz_peak));

    if (vram.driver.available) {
        locus_cleanup(strbuf_free) struct strbuf sz_free = {0};
        locus_cleanup(strbuf_free) struct strbuf sz_tot = {0};
        (void) file_fmt_size(&sz_free, vram.driver.free_bytes);
        (void) file_fmt_size(&sz_tot, vram.driver.total_bytes);
        strbuf_fmt(out, " driver_src=%s driver_free=%s driver_total=%s",
                vram.driver.source ? vram.driver.source : "?",
                strbuf_cstr(&sz_free), strbuf_cstr(&sz_tot));
    }
    strbuf_push(out, '\n');

    strbuf_append(out, str_lit("perf: vram_cats:"));
    locus_cleanup(strbuf_free) struct strbuf sz_cat = {0};
    for (size_t c = 0; c < engine_vram_len; ++c) {
        strbuf_clear(&sz_cat);
        (void) file_fmt_size(&sz_cat, vram.bytes[c]);
        strbuf_fmt(out, " %s=%s", engine_vram_cat_name((enum engine_vram_cat) c), strbuf_cstr(&sz_cat));
    }
    strbuf_push(out, '\n');
}
