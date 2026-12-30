/* debug_dump.c
   Rémi Attab (remi.attab@gmail.com), 20 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// F12 workspace debug dump
// -----------------------------------------------------------------------------

static void chrome_debug_dump_header(struct strbuf *out, const char *ts)
{
    struct rect eng = engine_area();
    struct rect canvas_r = session_canvas_rect();
    struct pt cam = session_cam_center();
    bool in_c = false;
    struct pt cur = session_cursor_world(&in_c);
    struct pos mouse = ev_mouse_pos();
    struct map_cell cell = session_cursor_cell(nullptr);
    const struct chrome_tool_ui_info *tinfo = chrome_tool_ui_info(session_tool());
    struct engine_scale dpi = engine_scale();
    struct rgba hi_tint = session_highlight_tint();

    strbuf_fmt(out, "timestamp: %s\n", ts);
    strbuf_fmt(out,
            "window: %dx%d dpi=%.2fx%.2f canvas=(%d,%d,%dx%d) zoom=%.4f (%.2f dip/cell) cam=(%.4f, %.4f)\n",
            (int) eng.w, (int) eng.h, (double) dpi.x, (double) dpi.y,
            (int) canvas_r.x, (int) canvas_r.y, (int) canvas_r.w, (int) canvas_r.h,
            session_zoom(), session_zoom() * session_base_px_per_cell, cam.x, cam.y);
    strbuf_fmt(out,
            "tool: %s cursor_in=%d screen=(%d,%d) world=(%.4f, %.4f) cell=(%d, %d)\n",
            tinfo ? tinfo->title : "?", (int) in_c, (int) mouse.x, (int) mouse.y,
            cur.x, cur.y, cell.col, cell.row);

    locus_cleanup(strbuf_free) struct strbuf hi_hex = {0};
    rgba_fmt_hex(hi_tint, &hi_hex);
    struct str qual_s = map_light_quality_str(session_light_quality());
    struct str draft_s = map_draft_mode_str(session_draft_mode());
    const struct engine_perf_frame *pf = engine_perf_latest_ready();
    float eff_scale = pf ? pf->counts.light.scale : 0.0f;
    struct assets_db *db = session_assets_db();
    struct assets_gpu_stats gst = db ? assets_db_gpu_stats(db) : (struct assets_gpu_stats) {0};
    size_t bud_mb = db ? (gst.canvas.budget >> 20) : session_gpu_cache_mb();
    locus_cleanup(strbuf_free) struct strbuf cache_s = {0};
    if ((db && gst.auto_budget) || session_gpu_cache_mb() == map_prefs_gpu_cache_auto_mb)
        strbuf_setf(&cache_s, "auto(%zuMiB)", bud_mb);
    else
        strbuf_setf(&cache_s, "%zuMiB", bud_mb);
    strbuf_fmt(out,
            "toggles: snap=%d grid=%d light=%d ruler=%d coords=%d hi=%d hi_tint=%s "
            "gpu_cache=%s lru_used=%zu max_px=%u over_budget=%d "
            "quality=%.*s draft=%.*s eff_scale=%.2f\n",
            (int) session_snap(), (int) session_grid(), (int) session_lighting(),
            (int) session_ruler(), (int) session_coords_on_cursor(),
            (int) session_highlight_active(),
            strbuf_cstr(&hi_hex), strbuf_cstr(&cache_s),
            gst.canvas.used, gst.canvas_max_px, (int) gst.over_budget,
            str_fmt(qual_s), str_fmt(draft_s), (double) eff_scale);

    const struct ui_panel *fp = ui_focus_panel();
    const struct ui_widget *fw = ui_focus_element();
    struct str fp_title = fp ? ui_str_str(&fp->title) : str_lit("none");
    if (fp && !fp_title.len) fp_title = str_lit("<panel>");
    strbuf_fmt(out, "slots: back=%s left=%s right=%s focus_panel=%.*s focus_widget=%s\n",
            chrome_view_str(chrome_slot(chrome_slot_back)),
            chrome_view_str(chrome_slot(chrome_slot_left)),
            chrome_view_str(chrome_slot(chrome_slot_right)),
            str_fmt(fp_title),
            (fw && fw->id) ? fw->id : "none");

    if (ui_overlay_active()) {
        strbuf_fmt(out, "overlays: count=%zu modal=%d views=",
                ui_overlay_count(), (int) ui_overlay_has_modal());
        bool any_modal = false;
        for (enum chrome_view vid = 1; vid < chrome_view_len; ++vid) {
            const struct chrome_view_state *v = &chrome.views[vid];
            if (v->view == vid && v->modal && ui_modal_is_open(v->modal)) {
                strbuf_fmt(out, "%s%s", any_modal ? "," : "", chrome_view_str(vid));
                any_modal = true;
            }
        }
        if (!any_modal) strbuf_append(out, str_lit("none"));
        strbuf_push(out, '\n');
    }

    if (session_pick_active()) {
        struct session_pick_preview pp = {0};
        (void) session_pick_preview(&pp);
        struct str pick_lbl = session_pick_target_label();
        strbuf_fmt(out, "pick: active=1 target=\"%.*s\" asset=0x%llx\n",
                str_fmt(pick_lbl), (unsigned long long) pp.asset_id);
    }

    struct str ckind_s = map_kind_str(session_select_common_kind());
    strbuf_fmt(out, "selection (%zu, kind=%.*s):",
            session_select_count(), str_fmt(ckind_s));
    for (size_t i = 0; i < session_select_count(); ++i)
        strbuf_fmt(out, " 0x%llx", (unsigned long long) session_select_ids()[i]);
    strbuf_append(out, str_lit("\n"));

    chrome_perf_hud_dump(out);
}

static void chrome_debug_dump_views(struct strbuf *out)
{
    static const enum chrome_slot dbg_slots[] = {
        chrome_slot_back, chrome_slot_left, chrome_slot_right,
    };
    for (size_t si = 0; si < array_len(dbg_slots); ++si) {
        enum chrome_view vid = chrome_slot(dbg_slots[si]);
        if (!vid || vid >= chrome_view_len) continue;
        struct chrome_view_state *v = &chrome.views[vid];
        if (v->view == vid && v->fn.debug_dump)
            v->fn.debug_dump(v->state, out);
    }
    for (enum chrome_view vid = 1; vid < chrome_view_len; ++vid) {
        struct chrome_view_state *v = &chrome.views[vid];
        if (v->view == vid && v->modal && ui_modal_is_open(v->modal) && v->fn.debug_dump)
            v->fn.debug_dump(v->state, out);
    }
}

static void chrome_workspace_debug_dump(void)
{
    if (!engine_has_gl() || engine_is_headless()) return;

    if (!dir_create_all(str_lit("debug"))) {
        chrome_log(st_error, "Failed to create debug/ directory");
        return;
    }

    time_t now = time(nullptr);
    struct tm lt = {0};
    (void) localtime_r(&now, &lt);

    char ts[32] = {0};
    (void) strftime(ts, sizeof(ts), "%Y-%m-%d_%H-%M-%S", &lt);

    locus_cleanup(strbuf_free) struct strbuf base = {0};
    locus_cleanup(strbuf_free) struct strbuf png_path = {0};
    locus_cleanup(strbuf_free) struct strbuf txt_path = {0};
    for (unsigned seq = 0; seq < 100; ++seq) {
        strbuf_clear(&base);
        if (seq == 0) strbuf_setf(&base, "debug/debug_%s", ts);
        else strbuf_setf(&base, "debug/debug_%s_%u", ts, seq);
        strbuf_clear(&png_path);
        strbuf_clear(&txt_path);
        strbuf_setf(&png_path, "%s.png", strbuf_cstr(&base));
        strbuf_setf(&txt_path, "%s.txt", strbuf_cstr(&base));
        if (!file_exists(strbuf_str(&png_path)) && !file_exists(strbuf_str(&txt_path)))
            break;
    }

    bool wrote_png = false;
    locus_cleanup(image_free) struct image img = engine_capture();
    if (!image_is_nil(img)) {
        locus_cleanup(image_buf_free) struct image_buf enc = image_encode(
                &img, (struct image_opts) { .format = image_format_png, .lossless = true });
        if (enc.data && enc.len)
            wrote_png = file_write_atomic(strbuf_str(&png_path), enc.data, enc.len, false);
    }

    locus_cleanup(strbuf_free) struct strbuf out = {0};
    chrome_debug_dump_header(&out, ts);

    const struct map *m = session_map();
    if (m) {
        locus_cleanup(strbuf_free) struct strbuf map_dump = {0};
        if (io_locus_save_mem(
                m, (struct io_locus_save_opts) { .portable = false }, &map_dump, nullptr))
        {
            strbuf_append(&out, strbuf_str(&map_dump));
            if (map_dump.len && map_dump.str[map_dump.len - 1] != '\n')
                strbuf_push(&out, '\n');
        }
    }

    chrome_debug_dump_views(&out);

    bool wrote_txt = file_write_atomic(
            strbuf_str(&txt_path), strbuf_cstr(&out), out.len, false);
    if (wrote_png && wrote_txt)
        chrome_log(st_info, "Saved debug dump: %s (+ .txt)", strbuf_cstr(&png_path));
    else if (wrote_txt)
        chrome_log(st_info, "Saved debug info: %s", strbuf_cstr(&txt_path));
    else
        chrome_log(st_error, "Failed to write debug dump to debug/");
}
