/* window_cfg.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & lifecycle
// -----------------------------------------------------------------------------

constexpr unit window_cfg_default_w = 1280;
constexpr unit window_cfg_default_h = 800;
constexpr unit window_cfg_min_w = 320;
constexpr unit window_cfg_min_h = 240;
constexpr unit window_cfg_max_dim = 32768;

void engine_window_cfg_free(struct engine_window_cfg *cfg)
{
    if (!cfg) return;
    strbuf_free(&cfg->monitor);
    *cfg = (struct engine_window_cfg) {0};
}

bool engine_config_path(struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);

    struct str home = path_home();
    if (str_empty(home)) return false;

    path_join(out, home, str_lit(".locus/locus.cfg"));
    return true;
}

static bool window_cfg_resolve_path(struct str *path_io, struct strbuf *resolved)
{
    if (str_is_nil(*path_io)) {
        if (!engine_config_path(resolved)) return false;
        *path_io = strbuf_str(resolved);
    }
    if (!path_is_valid(*path_io)) {
        err("invalid config path");
        return false;
    }
    return true;
}


// -----------------------------------------------------------------------------
// codec
// -----------------------------------------------------------------------------

static bool window_cfg_read_dim(struct reader *in, const char *axis, unit *out)
{
    int64_t val = 0;
    if (!reader_i64(in, &val) || !reader_close(in)) return false;
    if (val <= 0 || val > window_cfg_max_dim) {
        reader_errf(in, "window %s out of range: %ld", axis, val);
        return false;
    }
    *out = val;
    return true;
}

static bool window_cfg_read_form(struct reader *in, struct engine_window_cfg *out)
{
    engine_window_cfg_free(out);
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    bool got_x = false, got_y = false, got_w = false, got_h = false;

    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("monitor"))) {
            struct str mon = {0};
            if (!reader_sym_or_str(in, &mon, &scratch) || !reader_close(in)) return false;
            strbuf_set(&out->monitor, mon);
        }
        else if (str_eq(key, str_lit("x"))) {
            int64_t val = 0;
            if (!reader_i64(in, &val) || !reader_close(in)) return false;
            out->rect.x = val;
            got_x = true;
        }
        else if (str_eq(key, str_lit("y"))) {
            int64_t val = 0;
            if (!reader_i64(in, &val) || !reader_close(in)) return false;
            out->rect.y = val;
            got_y = true;
        }
        else if (str_eq(key, str_lit("w"))) {
            if (!window_cfg_read_dim(in, "width", &out->rect.w)) return false;
            got_w = true;
        }
        else if (str_eq(key, str_lit("h"))) {
            if (!window_cfg_read_dim(in, "height", &out->rect.h)) return false;
            got_h = true;
        }
        else if (str_eq(key, str_lit("maximized"))) {
            if (!reader_bool(in, &out->maximized) || !reader_close(in)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->has_pos = got_x && got_y;
    if (!out->has_pos) {
        out->rect.x = 0;
        out->rect.y = 0;
    }
    out->has_size = got_w && got_h;
    if (!out->has_size) {
        out->rect.w = 0;
        out->rect.h = 0;
    }
    return true;
}

static bool window_cfg_load_reader(struct reader *in, struct engine_window_cfg *out)
{
    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg parsed = {0};
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("window"))) {
            if (!window_cfg_read_form(in, &parsed)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    engine_window_cfg_free(out);
    *out = parsed;
    parsed = (struct engine_window_cfg) {0};
    return true;
}

bool engine_window_cfg_load_mem(
        struct engine_window_cfg *out, struct str name, struct str src)
{
    assert(out);
    engine_window_cfg_free(out);
    if (!src.len) return true;
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    if (!in) return false;

    return window_cfg_load_reader(in, out);
}

bool engine_window_cfg_load(struct engine_window_cfg *out, struct str path)
{
    assert(out);
    engine_window_cfg_free(out);

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!window_cfg_resolve_path(&path, &resolved)) return false;

    bool exists = false;
    if (!file_stat_regular(path, &exists)) return false;
    if (!exists) return true;

    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, strbuf_cstr(&cpath));
    if (!in) return false;

    return window_cfg_load_reader(in, out);
}

bool engine_window_cfg_save_mem(const struct engine_window_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    strbuf_clear(out);

    locus_cleanup(config_close) struct config wcfg = {0};
    struct writer *w = config_write_mem(&wcfg, out);
    if (!w) return false;

    writer_open_form(w, "window");
    if (cfg->monitor.len)
        writer_field_str(w, "monitor", strbuf_str(&cfg->monitor));
    if (cfg->has_pos) {
        writer_field_i64(w, "x", cfg->rect.x);
        writer_field_i64(w, "y", cfg->rect.y);
    }
    if (cfg->has_size) {
        writer_field_i64(w, "w", cfg->rect.w);
        writer_field_i64(w, "h", cfg->rect.h);
    }
    writer_field_bool(w, "maximized", cfg->maximized);
    writer_close(w);
    return config_commit(&wcfg);
}

bool engine_window_cfg_save(const struct engine_window_cfg *cfg, struct str path)
{
    assert(cfg);

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!window_cfg_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!engine_window_cfg_save_mem(cfg, &form_buf)) return false;

    return config_splice_form(path, str_lit("window"), strbuf_str(&form_buf));
}


// -----------------------------------------------------------------------------
// placement & capture
// -----------------------------------------------------------------------------

static const struct engine_monitor_info *window_cfg_find_primary(
        const struct engine_monitor_info *monitors, size_t len)
{
    if (!monitors || !len) return nullptr;
    for (size_t i = 0; i < len; ++i) {
        if (monitors[i].primary) return &monitors[i];
    }
    return &monitors[0];
}

static uint64_t window_cfg_overlap_area(struct rect a, struct rect b)
{
    if (a.w <= 0 || a.h <= 0 || b.w <= 0 || b.h <= 0) return 0;

    int64_t a_x1 = 0, a_y1 = 0, b_x1 = 0, b_y1 = 0;
    if (ckd_add(&a_x1, a.x, a.w)) a_x1 = INT64_MAX;
    if (ckd_add(&a_y1, a.y, a.h)) a_y1 = INT64_MAX;
    if (ckd_add(&b_x1, b.x, b.w)) b_x1 = INT64_MAX;
    if (ckd_add(&b_y1, b.y, b.h)) b_y1 = INT64_MAX;

    int64_t x0 = locus_max(a.x, b.x);
    int64_t y0 = locus_max(a.y, b.y);
    int64_t x1 = locus_min(a_x1, b_x1);
    int64_t y1 = locus_min(a_y1, b_y1);
    if (x1 <= x0 || y1 <= y0) return 0;

    uint64_t w = (uint64_t) x1 - (uint64_t) x0;
    uint64_t h = (uint64_t) y1 - (uint64_t) y0;
    uint64_t area = 0;
    return ckd_mul(&area, w, h) ? UINT64_MAX : area;
}

static const struct engine_monitor_info *window_cfg_pick_monitor(
        struct rect r, const struct engine_monitor_info *monitors, size_t len)
{
    if (!monitors || !len) return nullptr;

    const struct engine_monitor_info *best = nullptr;
    uint64_t best_area = 0;
    if (r.w > 0 && r.h > 0) {
        for (size_t i = 0; i < len; ++i) {
            uint64_t area = window_cfg_overlap_area(r, monitors[i].workarea);
            if (area > best_area) {
                best_area = area;
                best = &monitors[i];
            }
        }
    }
    return best ? best : window_cfg_find_primary(monitors, len);
}

struct engine_window_placement engine_window_resolve_placement(
        const struct engine_window_cfg *cfg,
        const struct engine_monitor_info *monitors, size_t len,
        bool supports_pos)
{
    const struct engine_monitor_info *primary = window_cfg_find_primary(monitors, len);
    const struct engine_monitor_info *matched = nullptr;
    struct str want_mon = (cfg && cfg->monitor.len) ? strbuf_str(&cfg->monitor) : str_nil();

    for (size_t i = 0; monitors && i < len; ++i) {
        if (want_mon.len && str_eq(monitors[i].name, want_mon)) {
            matched = &monitors[i];
            break;
        }
    }

    bool matched_non_primary = matched && matched != primary;
    const struct engine_monitor_info *target = matched ? matched : primary;
    struct rect wa = make_rect(0, 0, window_cfg_default_w, window_cfg_default_h);
    if (target && target->workarea.w > 0 && target->workarea.h > 0)
        wa = target->workarea;

    unit min_w = locus_min(window_cfg_min_w, wa.w);
    unit min_h = locus_min(window_cfg_min_h, wa.h);
    unit w = (cfg && cfg->has_size) ? cfg->rect.w : window_cfg_default_w;
    unit h = (cfg && cfg->has_size) ? cfg->rect.h : window_cfg_default_h;
    w = locus_bound(w, min_w, wa.w);
    h = locus_bound(h, min_h, wa.h);

    struct engine_window_placement pl = {
        .rect = make_rect(wa.x, wa.y, w, h),
        .set_pos = false,
        .maximized = cfg ? cfg->maximized : false,
    };

    if (supports_pos && cfg && cfg->has_pos) {
        unit max_x = locus_max(wa.w - w, (unit) 0);
        unit max_y = locus_max(wa.h - h, (unit) 0);
        pl.rect.x = wa.x + locus_bound(cfg->rect.x, (unit) 0, max_x);
        pl.rect.y = wa.y + locus_bound(cfg->rect.y, (unit) 0, max_y);
        pl.set_pos = true;
    }
    else if (supports_pos && matched_non_primary) {
        pl.rect.x = wa.x + locus_max((wa.w - w) / 2, (unit) 0);
        pl.rect.y = wa.y + locus_max((wa.h - h) / 2, (unit) 0);
        pl.set_pos = true;
    }

    return pl;
}

void engine_window_capture_cfg(
        struct rect restore_rect, bool has_restore_pos,
        struct rect current_rect, bool has_current_pos,
        bool maximized,
        const struct engine_monitor_info *monitors, size_t len,
        struct engine_window_cfg *out)
{
    assert(out);
    engine_window_cfg_free(out);

    const struct engine_monitor_info *active_mon = nullptr;
    if (has_current_pos) active_mon = window_cfg_pick_monitor(current_rect, monitors, len);
    else if (has_restore_pos) active_mon = window_cfg_pick_monitor(restore_rect, monitors, len);
    else active_mon = window_cfg_find_primary(monitors, len);

    if (active_mon && active_mon->name.len)
        strbuf_set(&out->monitor, active_mon->name);

    if (restore_rect.w > 0 && restore_rect.h > 0) {
        out->rect.w = locus_min(restore_rect.w, window_cfg_max_dim);
        out->rect.h = locus_min(restore_rect.h, window_cfg_max_dim);
        out->has_size = true;
    }
    out->maximized = maximized;

    if (!has_restore_pos) return;

    if (!active_mon) {
        out->rect.x = restore_rect.x;
        out->rect.y = restore_rect.y;
        out->has_pos = true;
        return;
    }

    const struct engine_monitor_info *restore_mon =
            window_cfg_pick_monitor(restore_rect, monitors, len);
    if (!restore_mon || restore_mon == active_mon) {
        out->rect.x = restore_rect.x - active_mon->workarea.x;
        out->rect.y = restore_rect.y - active_mon->workarea.y;
    }
    else {
        unit rel_x = restore_rect.x - restore_mon->workarea.x;
        unit rel_y = restore_rect.y - restore_mon->workarea.y;
        unit max_x = locus_max(active_mon->workarea.w - out->rect.w, (unit) 0);
        unit max_y = locus_max(active_mon->workarea.h - out->rect.h, (unit) 0);
        out->rect.x = locus_bound(rel_x, (unit) 0, max_x);
        out->rect.y = locus_bound(rel_y, (unit) 0, max_y);
    }
    out->has_pos = true;
}
