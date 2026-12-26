/* autosave.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & constants
// -----------------------------------------------------------------------------

constexpr sys_ts chrome_autosave_idle_delay = 30 * sys_sec;
constexpr sys_ts chrome_autosave_max_period = 120 * sys_sec;
constexpr sys_ts chrome_autosave_retry_delay = 30 * sys_sec;

struct chrome_autosave_meta
{
    struct strbuf source;
    bool portable;
    int64_t saved_at;
};

static struct
{
    struct strbuf dir;
    hist_id last_hist_id;
    hist_id last_saved_hist_id;
    sys_ts last_edit_ts;
    sys_ts last_save_ts;
    sys_ts retry_at;
    struct ui_dialog *dlg;
    struct strbuf msg;
    bool awaiting;
} chrome_as = {0};


// -----------------------------------------------------------------------------
// path & meta helpers
// -----------------------------------------------------------------------------

static void chrome_autosave_meta_free(struct chrome_autosave_meta *m)
{
    if (!m) return;
    strbuf_free(&m->source);
    *m = (struct chrome_autosave_meta) {0};
}

static bool chrome_autosave_enabled(void)
{
    return !strbuf_empty(&chrome_as.dir) || (chrome_is_user_cfg() && !engine_is_headless());
}

static bool chrome_autosave_resolve_dir(struct strbuf *out)
{
    strbuf_clear(out);
    if (!strbuf_empty(&chrome_as.dir)) {
        strbuf_set(out, strbuf_str(&chrome_as.dir));
        return true;
    }
    if (!chrome_is_user_cfg() || engine_is_headless()) return false;

    struct str home = path_home();
    if (str_empty(home)) return false;
    path_join(out, home, str_lit(".locus/autosave"));
    return true;
}

static bool chrome_autosave_paths(struct strbuf *locus_out, struct strbuf *meta_out)
{
    locus_cleanup(strbuf_free) struct strbuf dir = {0};
    if (!chrome_autosave_resolve_dir(&dir)) return false;

    if (locus_out) path_join(locus_out, strbuf_str(&dir), str_lit("recovery.locus"));
    if (meta_out)  path_join(meta_out,  strbuf_str(&dir), str_lit("recovery.meta"));
    return true;
}

static void chrome_autosave_remove_files(struct str locus_path, struct str meta_path)
{
    if (file_exists(locus_path)) (void) file_remove(locus_path);
    if (file_exists(meta_path))  (void) file_remove(meta_path);
}

static bool chrome_autosave_read_meta_inner(
        struct reader *in, struct chrome_autosave_meta *out)
{
    struct str form = {0};
    if (!reader_next_form(in, &form) || !str_eq(form, str_lit("autosave")))
        return false;

    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("source"))) {
            if (!reader_path_compat(in, &out->source) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("portable"))) {
            if (!reader_bool(in, &out->portable) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("saved-at"))) {
            if (!reader_i64(in, &out->saved_at) || !reader_close(in)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool chrome_autosave_read_meta(struct str path, struct chrome_autosave_meta *out)
{
    chrome_autosave_meta_free(out);
    if (!file_exists(path)) return false;

    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, strbuf_cstr(&cpath));
    if (!in || !chrome_autosave_read_meta_inner(in, out)) {
        chrome_autosave_meta_free(out);
        return false;
    }
    return true;
}

static bool chrome_autosave_write_meta(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = config_write_mem(&cfg, &buf);
    if (!w) return false;

    writer_open_form(w, "autosave");
    writer_field_path(w, "source", session_file_path());
    writer_field_bool(w, "portable", session_is_portable());
    writer_field_i64(w, "saved-at", (int64_t) time(nullptr));
    writer_close(w);
    if (!config_commit(&cfg)) return false;

    return file_write_atomic(path, buf.str, buf.len, false);
}


// -----------------------------------------------------------------------------
// lifecycle & recovery ops
// -----------------------------------------------------------------------------

static void chrome_autosave_reset_ui(void)
{
    if (chrome_as.dlg) ui_dialog_close(chrome_as.dlg);
    chrome_as.awaiting = false;
}

static void chrome_autosave_close(void)
{
    ui_dialog_free(chrome_as.dlg);
    strbuf_free(&chrome_as.dir);
    strbuf_free(&chrome_as.msg);
    chrome_as = (typeof(chrome_as)) {0};
}

static void chrome_autosave_sync_baseline(void)
{
    const struct hist_tree *h = session_hist();
    chrome_as.last_hist_id = h ? hist_current(h) : hist_id_nil;
    chrome_as.last_saved_hist_id = chrome_as.last_hist_id;
    chrome_as.last_edit_ts = 0;
    chrome_as.last_save_ts = 0;
    chrome_as.retry_at = 0;
}

void chrome_autosave_set_dir(struct str dir)
{
    strbuf_set(&chrome_as.dir, dir);
    chrome_as.last_hist_id = hist_id_nil;
    chrome_as.last_saved_hist_id = hist_id_nil;
    chrome_as.last_edit_ts = 0;
    chrome_as.last_save_ts = 0;
    chrome_as.retry_at = 0;
}

bool chrome_autosave_write_now(void)
{
    if (!chrome_autosave_enabled() || !session_map()) return false;

    locus_cleanup(strbuf_free) struct strbuf dir = {0};
    locus_cleanup(strbuf_free) struct strbuf locus_path = {0};
    locus_cleanup(strbuf_free) struct strbuf meta_path = {0};
    if (!chrome_autosave_resolve_dir(&dir) ||
        !chrome_autosave_paths(&locus_path, &meta_path))
        return false;

    if (!dir_create_all(strbuf_str(&dir))) return false;

    struct io_asset_resolver res = session_asset_resolver();
    bool portable = session_is_portable();
    struct io_locus_save_opts opts = {
        .portable = portable,
        .res = portable ? &res : nullptr,
        .fallback = portable ? session_embeds() : nullptr,
    };
    if (!io_locus_save(strbuf_str(&locus_path), session_map(), opts, nullptr))
        return false;

    if (!chrome_autosave_write_meta(strbuf_str(&meta_path))) {
        chrome_autosave_remove_files(strbuf_str(&locus_path), strbuf_str(&meta_path));
        return false;
    }

    if (session_hist()) {
        chrome_as.last_hist_id = hist_current(session_hist());
        chrome_as.last_saved_hist_id = chrome_as.last_hist_id;
    }
    return true;
}

void chrome_autosave_tick_at(sys_ts now)
{
    if (!chrome_autosave_enabled()) return;

    const struct hist_tree *h = session_hist();
    if (!h || !session_map()) return;

    hist_id cur_id = hist_current(h);
    if (!session_dirty()) {
        chrome_as.last_hist_id = cur_id;
        chrome_as.last_edit_ts = 0;
        chrome_as.last_save_ts = 0;
        chrome_as.retry_at = 0;
        return;
    }

    if (cur_id != chrome_as.last_hist_id) {
        chrome_as.last_hist_id = cur_id;
        chrome_as.last_edit_ts = now;
        if (!chrome_as.last_save_ts) chrome_as.last_save_ts = now;
    }
    if (chrome_as.last_saved_hist_id == cur_id) return;

    if (!chrome_as.last_edit_ts) chrome_as.last_edit_ts = now;
    if (!chrome_as.last_save_ts) chrome_as.last_save_ts = now;

    sys_ts idle_due = u64_saturate_add(chrome_as.last_edit_ts, chrome_autosave_idle_delay);
    sys_ts cap_due  = u64_saturate_add(chrome_as.last_save_ts, chrome_autosave_max_period);
    sys_ts due = locus_min(idle_due, cap_due);
    if (chrome_as.retry_at > due) due = chrome_as.retry_at;

    if (now >= due) {
        if (chrome_autosave_write_now()) {
            chrome_as.last_save_ts = now;
            chrome_as.retry_at = 0;
        }
        else {
            chrome_as.retry_at = u64_saturate_add(now, chrome_autosave_retry_delay);
            engine_wake_at(chrome_as.retry_at);
        }
    }
    else {
        engine_wake_at(due);
    }
}

void chrome_autosave_tick(void)
{
    chrome_autosave_tick_at(sys_now());
}

void chrome_autosave_clear(void)
{
    chrome_as.last_saved_hist_id = hist_id_nil;
    chrome_as.last_edit_ts = 0;
    chrome_as.last_save_ts = 0;
    chrome_as.retry_at = 0;

    locus_cleanup(strbuf_free) struct strbuf locus_path = {0};
    locus_cleanup(strbuf_free) struct strbuf meta_path = {0};
    if (!chrome_autosave_paths(&locus_path, &meta_path)) return;

    chrome_autosave_remove_files(strbuf_str(&locus_path), strbuf_str(&meta_path));
}

bool chrome_autosave_has_recovery(void)
{
    if (!chrome_autosave_enabled()) return false;

    locus_cleanup(strbuf_free) struct strbuf locus_path = {0};
    if (!chrome_autosave_paths(&locus_path, nullptr)) return false;
    return file_exists(strbuf_str(&locus_path));
}

bool chrome_autosave_recover(void)
{
    locus_cleanup(strbuf_free) struct strbuf locus_path = {0};
    locus_cleanup(strbuf_free) struct strbuf meta_path = {0};
    if (!chrome_autosave_paths(&locus_path, &meta_path)) return false;
    if (!file_exists(strbuf_str(&locus_path))) return false;

    locus_cleanup(chrome_autosave_meta_free) struct chrome_autosave_meta meta = {0};
    (void) chrome_autosave_read_meta(strbuf_str(&meta_path), &meta);

    locus_cleanup(io_report_free) struct io_report rep = {0};
    if (!session_load_locus(strbuf_str(&locus_path), &rep)) {
        chrome_log(st_error, "Failed to recover autosave: %s",
                rep.err.len ? strbuf_cstr(&rep.err) : "read error");
        return false;
    }

    session_set_file_path(strbuf_str(&meta.source));
    session_set_portable(meta.portable);
    if (session_hist()) {
        hist_clear_saved(session_hist());
        session_emit(session_topic_map_meta | session_topic_history);
    }

    chrome_autosave_sync_baseline();
    if (chrome_slot(chrome_slot_back) != chrome_view_editor &&
        chrome_view_exists(chrome_view_editor))
    {
        chrome_show(chrome_view_editor);
    }

    chrome_log(st_info, "Recovered unsaved map");
    return true;
}

void chrome_autosave_discard(void)
{
    chrome_autosave_clear();
    if (session_hist())
        chrome_as.last_hist_id = hist_current(session_hist());
}

void chrome_autosave_prompt_recovery(void)
{
    if (!chrome_autosave_has_recovery()) return;

    locus_cleanup(strbuf_free) struct strbuf locus_path = {0};
    locus_cleanup(strbuf_free) struct strbuf meta_path = {0};
    if (!chrome_autosave_paths(&locus_path, &meta_path)) return;

    locus_cleanup(io_locus_meta_free) struct io_locus_meta lmeta = {0};
    (void) io_locus_probe(strbuf_str(&locus_path), &lmeta, nullptr);

    locus_cleanup(chrome_autosave_meta_free) struct chrome_autosave_meta meta = {0};
    (void) chrome_autosave_read_meta(strbuf_str(&meta_path), &meta);

    struct str name = strbuf_empty(&lmeta.name) ? str_lit("Untitled") : strbuf_str(&lmeta.name);
    char ts_buf[32] = {0};
    if (meta.saved_at > 0) {
        time_t t = (time_t) meta.saved_at;
        struct tm tm = {0};
        if (localtime_r(&t, &tm))
            (void) strftime(ts_buf, sizeof(ts_buf), "%Y-%m-%d %H:%M", &tm);
    }

    if (ts_buf[0]) {
        strbuf_setf(&chrome_as.msg,
                "Unsaved changes to \"%.*s\" (%s) were found.\nRecover them?",
                str_fmt(name), ts_buf);
    }
    else {
        strbuf_setf(&chrome_as.msg,
                "Unsaved changes to \"%.*s\" were found.\nRecover them?",
                str_fmt(name));
    }

    ui_dialog_free(chrome_as.dlg);
    chrome_as.dlg = ui_dialog_alloc_opts((struct ui_dialog_opts) {
        .title = "Recover Unsaved Work?",
        .message = strbuf_cstr(&chrome_as.msg),
        .size = ui_st.dialog.confirm_size,
        .closable = false,
        .id = "recovery_dialog",
        .btns = {
            { .text = "Discard", .id = "discard", .variant = ui_btn_danger, .res = ui_dialog_cancel },
            { .text = "Recover", .id = "ok", .variant = ui_btn_primary, .res = ui_dialog_ok, .submit = true },
        },
    });
    ui_dialog_open(chrome_as.dlg);
    chrome_as.awaiting = ui_dialog_is_open(chrome_as.dlg);
}

static void chrome_autosave_poll(void)
{
    if (!chrome_as.awaiting || !chrome_as.dlg) return;

    enum ui_dialog_res res = ui_dialog_event(chrome_as.dlg);
    if (res == ui_dialog_none) return;

    chrome_as.awaiting = false;
    if (res == ui_dialog_ok) (void) chrome_autosave_recover();
    else chrome_autosave_discard();
}
