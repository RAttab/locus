/* perf_hud.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void chrome_perf_hud_free(void *);
static void chrome_perf_hud_show(void *);
static void chrome_perf_hud_hide(void *);
static void chrome_perf_hud_event(void *);
static void chrome_perf_hud_render(void *, struct rect area);
static struct rect chrome_perf_hud_elem(void *, struct str elem);
static void chrome_perf_hud_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// state & geometry
// -----------------------------------------------------------------------------

enum chrome_perf_hud_btn : uint8_t
{
    perf_hud_btn_nil = 0,
    perf_hud_btn_record,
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
    struct { struct rect record, pause, reset, expand; } btn;
    struct { struct rect well, meta, bars; } hist;
    struct rect vram_bar;
};

struct chrome_perf_hud
{
    bool expanded;
    bool paused;
    struct { enum chrome_perf_hud_btn pressed, hover; } btn;
    struct ui_widget capture_w;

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

static unit perf_hud_want_height(const struct chrome_perf_hud *hud, bool has_vram_other)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit bars_h = hud->expanded ? st->hist.expanded_h : st->hist.compact_h;
    unit well_h = st->hist.meta_h + bars_h + st->hist.pad * 2;
    unit vram_sec_h = st->row_h + ui_gap_xs + st->vram.h;
    unit h = st->hdr.h + st->pad + well_h + st->pad + vram_sec_h + st->pad;
    if (!hud->expanded) return h;

    unit stages_h = (unit) (1U + engine_perf_stage_len) * st->row_h;
    unit counts_h = 4 * st->row_h;
    unit vram_rows = (unit) (has_vram_other ? engine_vram_len : (engine_vram_len - 1U));
    unit vram_tbl_h = (3 + vram_rows) * st->row_h;
    return h + st->pad + stages_h + st->pad + counts_h + st->pad + vram_tbl_h;
}

static void perf_hud_compute_hdr_btns(struct rect hdr, struct chrome_perf_hud_geom *out)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    unit btn_sz = locus_min(st->btn_sz, locus_max(hdr.h - 4, (unit) 0));
    if (btn_sz <= 0) return;

    unit by = hdr.y + (hdr.h - btn_sz) / 2;
    unit bx = hdr.x + hdr.w - st->pad;
    struct rect *slots[4] = {
        &out->btn.expand, &out->btn.reset, &out->btn.pause, &out->btn.record,
    };
    for (size_t i = 0; i < array_len(slots); ++i) {
        if (bx - btn_sz < hdr.x + st->pad) break;
        *slots[i] = make_rect(bx - btn_sz, by, btn_sz, btn_sz);
        bx -= btn_sz + ui_gap_xs;
    }
}

static void perf_hud_compute_geom(
        struct chrome_perf_hud *hud, struct rect area, bool has_vram_other)
{
    const typeof(chrome_st.perf_hud) *st = &chrome_st.perf_hud;
    struct chrome_perf_hud_geom g = {0};

    unit avail_w = locus_max(area.w, (unit) 0);
    unit avail_h = locus_max(area.h - st->margin * 2, (unit) 0);

    unit want_w = hud->expanded ? st->w.expanded : st->w.compact;
    unit max_w = locus_max(avail_w - st->margin * 2, (unit) 0);
    unit w = (max_w > 0) ? locus_min(want_w, max_w) : 0;
    unit want_h = perf_hud_want_height(hud, has_vram_other);
    unit h = (avail_h > 0) ? locus_min(want_h, avail_h) : 0;

    if (w <= 0 || h <= 0) {
        hud->geom = g;
        return;
    }

    unit x = area.x + area.w - st->margin - w;
    if (x < area.x + st->margin)
        x = area.x + locus_max((avail_w - w) / 2, (unit) 0);
    unit y = area.y + st->margin;

    g.panel = make_rect(x, y, w, h);
    unit hdr_h = locus_min(st->hdr.h, h);
    g.hdr = make_rect(x, y, w, hdr_h);
    g.body = make_rect(x, y + hdr_h, w, locus_max(h - hdr_h, (unit) 0));
    perf_hud_compute_hdr_btns(g.hdr, &g);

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
    struct rect hud_area = make_rect(
            canvas_r.x, canvas_r.y,
            locus_max(canvas_r.w - right_w, (unit) 0), canvas_r.h);
    struct engine_vram_stats vram = engine_vram_snapshot(false);
    perf_hud_compute_geom(hud, hud_area, vram.bytes[engine_vram_other] > 0);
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
    const struct engine_perf_frame *latest = engine_perf_latest_ready();
    if (latest && latest->seq > hud->last_seen_seq)
        hud->last_seen_seq = latest->seq;
}

static void perf_hud_fmt_dirty(
        enum engine_perf_light_bits dirty, char *buf, size_t cap)
{
    static const struct { enum engine_perf_light_bits bit; char ch; } flags[] = {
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


// -----------------------------------------------------------------------------
// interaction & view lifecycle
// -----------------------------------------------------------------------------

static void perf_hud_reset_interaction(struct chrome_perf_hud *hud)
{
    hud->btn.hover = perf_hud_btn_nil;
    hud->btn.pressed = perf_hud_btn_nil;
    ui_capture_release(&hud->capture_w);
}

static enum chrome_perf_hud_btn perf_hud_hit_btn(
        const struct chrome_perf_hud *hud, struct pos mp)
{
    const struct chrome_perf_hud_geom *g = &hud->geom;
    if (g->btn.record.w > 0 && rect_contains(g->btn.record, mp)) return perf_hud_btn_record;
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
    case perf_hud_btn_record: {
        const char *tip = engine_perf_rec_active()
            ? "Stop Recording (Ctrl+Shift+F3)"
            : (engine_perf_ctl_connected()
                    ? "Record Profile + perf (Ctrl+Shift+F3)"
                    : "Record Telemetry (Ctrl+Shift+F3)");
        ui_tooltip_set(g->btn.record, ui_str_c(tip));
        break;
    }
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
    if (!ui_capture_is(&hud->capture_w))
        hud->btn.pressed = perf_hud_btn_nil;

    bool in_panel = rect_contains(hud->geom.panel, mp);
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) {
            if (in_panel) ev_consume_button(ev);
            continue;
        }
        if (ev->state == ev_state_down && in_panel) {
            hud->btn.pressed = hover;
            ui_capture_set(&hud->capture_w, ev_button_left);
            ev_consume_button(ev);
            engine_redraw();
        }
        else if (ev->state == ev_state_up &&
                 (hud->btn.pressed != perf_hud_btn_nil || ui_capture_is(&hud->capture_w)))
        {
            enum chrome_perf_hud_btn pressed = hud->btn.pressed;
            hud->btn.pressed = perf_hud_btn_nil;
            ui_capture_release(&hud->capture_w);
            ev_consume_button(ev);
            if (pressed == hover) {
                if (pressed == perf_hud_btn_record) chrome_perf_hud_toggle_record();
                else if (pressed == perf_hud_btn_pause) perf_hud_toggle_pause(hud);
                else if (pressed == perf_hud_btn_reset) perf_hud_reset_peaks(hud);
                else if (pressed == perf_hud_btn_expand) {
                    hud->expanded = !hud->expanded;
                    perf_hud_refresh_geom(hud);
                }
            }
            engine_redraw();
        }
    }

    if (in_panel || ui_capture_is(&hud->capture_w))
        ev_consume_all_scroll();
}

static void chrome_perf_hud_event(void *state)
{
    if (!chrome_view_visible(chrome_view_perf_hud)) return;
    struct chrome_perf_hud *hud = state;
    if (!hud) return;

    perf_hud_refresh_geom(hud);
    if (rect_is_nil(hud->geom.panel)) {
        perf_hud_reset_interaction(hud);
        return;
    }

    if (ui_overlay_active() ||
        (ui_capture_any() && !ui_capture_is(&hud->capture_w)))
    {
        perf_hud_reset_interaction(hud);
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

static void chrome_perf_hud_free(void *state)
{
    struct chrome_perf_hud *hud = state;
    if (hud) ui_capture_release(&hud->capture_w);
    engine_perf_set_detailed(engine_perf_src_hud, false);
    mem_free(hud);
}

static void chrome_perf_hud_show(void *state)
{
    struct chrome_perf_hud *hud = state;
    hud->paused = false;
    hud->freeze.count = 0;
    hud->selected_idx = SIZE_MAX;
    perf_hud_reset_interaction(hud);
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
    perf_hud_reset_interaction(hud);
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
    if (str_eq(elem, str_lit("record")))    return g->btn.record;
    if (str_eq(elem, str_lit("pause")))     return g->btn.pause;
    if (str_eq(elem, str_lit("reset")))     return g->btn.reset;
    if (str_eq(elem, str_lit("expand")))    return g->btn.expand;
    if (str_eq(elem, str_lit("histogram"))) return g->hist.well;
    return rect_nil();
}

static void chrome_perf_hud_elem_list(void *state, ui_id_arr *out)
{
    static const char *const ids[] = {
        "panel", "record", "pause", "reset", "expand", "histogram",
    };
    for (size_t i = 0; i < array_len(ids); ++i) {
        struct rect r = chrome_perf_hud_elem(state, make_str_cstr(ids[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, ids[i]);
    }
}

static void chrome_perf_hud_toggle_pause(void)
{
    if (!chrome_view_exists(chrome_view_perf_hud)) return;
    struct chrome_perf_hud *hud = chrome.views[chrome_view_perf_hud].state;
    if (!hud) return;

    if (!chrome_view_visible(chrome_view_perf_hud))
        chrome_show(chrome_view_perf_hud);
    perf_hud_toggle_pause(hud);
    engine_redraw();
}

static void chrome_perf_hud_toggle_record(void)
{
    if (engine_perf_rec_active()) {
        struct engine_perf_rec_summary sum = {0};
        locus_cleanup(strbuf_free) struct strbuf written = {0};
        bool ok = engine_perf_rec_stop(str_nil(), &sum, &written);
        if (ok && written.len > 0) {
            chrome_log(st_info,
                    "Perf saved: %s (%zu frames, GPU med %.1f / p95 %.1f ms)",
                    strbuf_cstr(&written), sum.frames,
                    sum.gpu.med_ms, sum.gpu.p95_ms);
        }
        else {
            chrome_log(st_error, "Failed to save perf telemetry");
        }
    }
    else {
        if (engine_perf_rec_start()) {
            chrome_log(st_info, engine_perf_ctl_connected()
                    ? "Perf recording started (+ Linux perf) — Ctrl+Shift+F3 to stop"
                    : "Perf recording started — Ctrl+Shift+F3 to stop");
        }
        else {
            chrome_log(st_error, "Failed to start perf recording");
        }
    }
    engine_redraw();
}

static void chrome_perf_hud_init(struct chrome_view_state *state)
{
    struct chrome_perf_hud *hud = mem_alloc_t(hud);
    ui_widget_init(&hud->capture_w, dim_nil());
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
            .event = chrome_perf_hud_event,
            .render = chrome_perf_hud_render,
            .elem = chrome_perf_hud_elem,
            .elem_list = chrome_perf_hud_elem_list,
        },
    };
}

void chrome_perf_hud_dump(struct strbuf *out)
{
    if (!out) return;
    engine_perf_flush();

    struct engine_gl_info gl = engine_gl_info();
    const struct engine_perf_frame *f = engine_perf_latest_ready();
    struct engine_vram_stats vram = engine_vram_snapshot(true);

    struct str ren = gl.renderer.len ? gl.renderer : str_lit("N/A");
    struct str qual_s = map_light_quality_str(session_light_quality());
    struct str draft_s = map_draft_mode_str(session_draft_mode());
    float eff_scale = f ? f->counts.light.scale : 0.0f;
    bool in_draft = f && f->counts.light.draft;
    strbuf_fmt(out,
            "perf: renderer=\"%.*s\" software=%d detailed=%d "
            "quality=%.*s draft=%.*s eff_scale=%.2f in_draft=%d\n",
            str_fmt(ren),
            (int) gl.is_software,
            (int) (f ? f->detailed : engine_perf_detailed()),
            str_fmt(qual_s),
            str_fmt(draft_s),
            (double) eff_scale,
            (int) in_draft);

    if (f) {
        char dirty_buf[24] = {0};
        perf_hud_fmt_dirty(f->counts.light.dirty, dirty_buf, sizeof(dirty_buf));
        strbuf_fmt(out,
                "perf: frame=%llu cpu_ms=%.3f gpu_ms=%.3f swap_ms=%.3f "
                "draws=%u quads=%u tris=%u lights=%u/%u walls=%u(%u) dirty=%s "
                "eff_scale=%.2f draft=%d\n",
                (unsigned long long) f->seq,
                (double) f->total.cpu_ns / 1e6,
                (double) f->total.gpu_ns / 1e6,
                (double) f->total.swap_ns / 1e6,
                f->counts.render.draws, f->counts.render.quads, f->counts.render.tris,
                f->counts.light.statics, f->counts.light.dyns,
                f->counts.light.walls, f->counts.light.wall_idx, dirty_buf,
                (double) f->counts.light.scale, (int) f->counts.light.draft);

        if (f->detailed) {
            strbuf_append(out, str_lit("perf: stages_ms:"));
            for (size_t s = 0; s < engine_perf_stage_len; ++s) {
                struct str st_name = engine_perf_stage_name((enum engine_perf_stage) s);
                strbuf_fmt(out, " %.*s=%.3f/%.3f",
                        str_fmt(st_name),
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

    if (vram.driver.source != engine_vram_driver_nil) {
        locus_cleanup(strbuf_free) struct strbuf sz_free = {0};
        locus_cleanup(strbuf_free) struct strbuf sz_tot = {0};
        (void) file_fmt_size(&sz_free, vram.driver.free_bytes);
        (void) file_fmt_size(&sz_tot, vram.driver.total_bytes);
        struct str drv_s = engine_vram_driver_str(vram.driver.source);
        strbuf_fmt(out, " driver_src=%.*s driver_free=%s driver_total=%s",
                str_fmt(drv_s), strbuf_cstr(&sz_free), strbuf_cstr(&sz_tot));
    }
    strbuf_push(out, '\n');

    strbuf_append(out, str_lit("perf: vram_cats:"));
    locus_cleanup(strbuf_free) struct strbuf sz_cat = {0};
    for (size_t c = 0; c < engine_vram_len; ++c) {
        strbuf_clear(&sz_cat);
        (void) file_fmt_size(&sz_cat, vram.bytes[c]);
        struct str cname = engine_vram_cat_name((enum engine_vram_cat) c);
        strbuf_fmt(out, " %.*s=%s", str_fmt(cname), strbuf_cstr(&sz_cat));
    }
    strbuf_push(out, '\n');

    struct assets_db *db = session_assets_db();
    if (db) {
        struct assets_gpu_stats gst = assets_db_gpu_stats(db);
        size_t bud_mb = gst.canvas.budget >> 20;
        locus_cleanup(strbuf_free) struct strbuf sz_lru = {0};
        locus_cleanup(strbuf_free) struct strbuf sz_ws = {0};
        (void) file_fmt_size(&sz_lru, gst.canvas.used);
        (void) file_fmt_size(&sz_ws, gst.canvas.working_set);
        if (gst.auto_budget) {
            strbuf_fmt(out,
                    "perf: gpu_cache=auto(%zuMiB) lru_used=%s working_set=%s "
                    "max_px=%u over_budget=%d\n",
                    bud_mb, strbuf_cstr(&sz_lru), strbuf_cstr(&sz_ws),
                    gst.canvas_max_px, (int) gst.over_budget);
        }
        else {
            strbuf_fmt(out,
                    "perf: gpu_cache=%zuMiB lru_used=%s working_set=%s "
                    "max_px=%u over_budget=%d\n",
                    bud_mb, strbuf_cstr(&sz_lru), strbuf_cstr(&sz_ws),
                    gst.canvas_max_px, (int) gst.over_budget);
        }
    }
}
