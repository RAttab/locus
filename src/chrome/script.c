/* script.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// context & frame sync
// -----------------------------------------------------------------------------

struct chrome_script_ctx
{
    bool rendered;
    bool frame_dirty;
    bool events_dirty;
    bool disable_io;
    size_t queued_events;
    uint32_t default_dpi;
    struct str shot_dir;
};

static void chrome_script_step(struct chrome_script_ctx *ctx)
{
    engine_step();
    ctx->rendered = true;
    ctx->frame_dirty = false;
    ctx->events_dirty = false;
    ctx->queued_events = 0;
}

static void chrome_script_ensure_frame0(struct chrome_script_ctx *ctx)
{
    if (!ctx->rendered) chrome_script_step(ctx);
}

static void chrome_script_queue_event(struct chrome_script_ctx *ctx)
{
    chrome_script_ensure_frame0(ctx);
    if (ctx->queued_events >= ev_queue_len) chrome_script_step(ctx);
    ctx->queued_events++;
}

static void chrome_script_flush(struct chrome_script_ctx *ctx)
{
    if (!ctx->rendered || ctx->frame_dirty) chrome_script_step(ctx);
}

static void chrome_script_flush_events(struct chrome_script_ctx *ctx)
{
    if (ctx->events_dirty) chrome_script_step(ctx);
}


// -----------------------------------------------------------------------------
// argument parsers
// -----------------------------------------------------------------------------

static bool chrome_script_resolve_view(struct reader *in, struct str sym, enum chrome_view *out)
{
    enum chrome_view view = chrome_view_parse(sym);
    if (!view) {
        reader_errf(in, "unknown chrome view '%.*s'", str_fmt_n(sym, 64));
        return false;
    }

    if (chrome.views[view].view != view) {
        reader_errf(in, "chrome view '%.*s' is not registered", str_fmt_n(sym, 64));
        return false;
    }

    *out = view;
    return true;
}

static bool chrome_script_read_view(struct reader *in, enum chrome_view *out)
{
    struct str sym = {0};
    return reader_sym(in, &sym) && chrome_script_resolve_view(in, sym, out);
}

static bool chrome_script_read_slot(struct reader *in, enum chrome_slot *out)
{
    struct str sym = {0};
    if (!reader_sym(in, &sym)) return false;

    enum chrome_slot slot = chrome_slot_parse(sym);
    if (!slot) {
        reader_errf(in, "unknown chrome slot '%.*s'", str_fmt_n(sym, 64));
        return false;
    }

    *out = slot;
    return true;
}

static bool chrome_script_read_pair_i64(struct reader *in, unit *x, unit *y)
{
    return reader_open(in) && reader_i64(in, x) && reader_i64(in, y) && reader_close(in);
}

static bool chrome_script_read_pair_f64(struct reader *in, double *dx, double *dy)
{
    return reader_open(in) && reader_f64(in, dx) && reader_f64(in, dy) && reader_close(in);
}

static bool chrome_script_read_pos(struct chrome_script_ctx *ctx, struct reader *in, struct pos *out)
{
    if (!reader_open(in)) return false;

    if (reader_peek(in) != token_symbol) {
        unit x = 0, y = 0;
        if (!reader_i64(in, &x) || !reader_i64(in, &y) || !reader_close(in))
            return false;

        *out = make_pos(x, y);
        return true;
    }

    if (!reader_expect(in, "pos")) return false;

    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str target = {0};
    if (!reader_sym_or_str(in, &scratch, &target)) return false;

    struct str_split split = str_cut_char(target, '.');
    struct str view_str = split.ok ? split.head : target;
    struct str elem = split.ok ? split.tail : str_lit("panel");
    if (split.ok && !elem.len) {
        reader_errf(in, "empty chrome element in '%.*s'", str_fmt_n(target, 64));
        return false;
    }

    enum chrome_view view = chrome_view_nil;
    if (!chrome_script_resolve_view(in, view_str, &view)) return false;

    unit dx = 0, dy = 0;
    if (reader_peek(in) == token_open) {
        if (!chrome_script_read_pair_i64(in, &dx, &dy)) return false;
    }

    if (!reader_close(in)) return false;

    chrome_script_flush(ctx);

    struct pos p = {0};
    if (!chrome_elem_pos(view, elem, &p)) {
        reader_errf(in, "unknown or hidden chrome element '%s.%.*s'",
                chrome_view_str(view), str_fmt_n(elem, 64));
        return false;
    }

    if (ckd_add(&out->x, p.x, dx) || ckd_add(&out->y, p.y, dy)) {
        reader_err(in, "position offset overflow");
        return false;
    }
    return true;
}

static bool chrome_script_read_button(struct reader *in, enum ev_button_code *out)
{
    static const struct reader_table tbl[] = {
        { str_lit("left"),   ev_button_left },
        { str_lit("right"),  ev_button_right },
        { str_lit("middle"), ev_button_middle },
    };
    uint64_t val = 0;
    if (!reader_table(in, tbl, array_len(tbl), &val)) return false;
    *out = (enum ev_button_code) val;
    return true;
}

static bool chrome_script_read_mods(struct reader *in, enum ev_mods *out)
{
    static const struct reader_table tbl[] = {
        { str_lit("alt"),   ev_mods_alt },
        { str_lit("ctrl"),  ev_mods_ctrl },
        { str_lit("shift"), ev_mods_shift },
    };
    enum ev_mods mods = ev_mods_nil;
    while (reader_more(in)) {
        uint64_t mod = 0;
        if (!reader_table(in, tbl, array_len(tbl), &mod)) return false;
        mods |= (enum ev_mods) mod;
    }
    *out = mods;
    return reader_ok(in);
}

static bool chrome_script_read_key(struct reader *in, uint16_t *out)
{
    if (reader_peek(in) == token_string) {
        locus_cleanup(strbuf_free) struct strbuf scratch = {0};
        struct str s = {0};
        if (!reader_str_view(in, &scratch, &s)) return false;

        unsigned char c = s.len == 1 ? (unsigned char) s.str[0] : 0;
        if (s.len != 1 || c < 32 || c > 126) {
            reader_errf(in, "invalid key string '%.*s'", str_fmt_n(s, 64));
            return false;
        }

        *out = c;
        return true;
    }

    struct str sym = {0};
    if (!reader_sym(in, &sym)) return false;
    if (ui_shortcut_parse_key(sym, out)) return true;

    reader_errf(in, "unknown key '%.*s'", str_fmt_n(sym, 64));
    return false;
}


// -----------------------------------------------------------------------------
// command handlers
// -----------------------------------------------------------------------------

static bool chrome_script_cmd_mouse_impl(struct chrome_script_ctx *ctx, struct reader *in, bool in_area)
{
    struct pos pos = {0};
    if (!chrome_script_read_pos(ctx, in, &pos) || !reader_close(in))
        return false;

    chrome_script_ensure_frame0(ctx);
    ev_inject_mouse(pos, in_area);
    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool chrome_script_cmd_mouse(struct chrome_script_ctx *ctx, struct reader *in)
{
    return chrome_script_cmd_mouse_impl(ctx, in, true);
}

static bool chrome_script_cmd_mouse_leave(struct chrome_script_ctx *ctx, struct reader *in)
{
    return chrome_script_cmd_mouse_impl(ctx, in, false);
}

static bool chrome_script_cmd_button(struct chrome_script_ctx *ctx, struct reader *in)
{
    static const struct reader_table state_tbl[] = {
        { str_lit("down"), ev_state_down },
        { str_lit("up"),   ev_state_up },
    };
    uint64_t state_val = 0;
    if (!reader_table(in, state_tbl, array_len(state_tbl), &state_val))
        return false;

    enum ev_button_code btn = ev_button_left;
    enum ev_mods mods = ev_mods_nil;
    if (!chrome_script_read_button(in, &btn) || !chrome_script_read_mods(in, &mods) || !reader_close(in))
        return false;

    chrome_script_queue_event(ctx);
    ev_inject_button(btn, (enum ev_state) state_val, mods);
    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool chrome_script_cmd_key(struct chrome_script_ctx *ctx, struct reader *in)
{
    static const struct reader_table state_tbl[] = {
        { str_lit("down"),   ev_state_down },
        { str_lit("up"),     ev_state_up },
        { str_lit("repeat"), ev_state_repeat },
    };
    uint64_t state_val = 0;
    if (!reader_table(in, state_tbl, array_len(state_tbl), &state_val))
        return false;

    uint16_t key = 0;
    enum ev_mods mods = ev_mods_nil;
    if (!chrome_script_read_key(in, &key) || !chrome_script_read_mods(in, &mods) || !reader_close(in))
        return false;

    chrome_script_queue_event(ctx);
    ev_inject_key(key, (enum ev_state) state_val, mods);
    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool chrome_script_cmd_text(struct chrome_script_ctx *ctx, struct reader *in)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str text = {0};
    if (!reader_str_view(in, &scratch, &text) || !reader_close(in))
        return false;

    chrome_script_ensure_frame0(ctx);
    const char *it = text.str;
    const char *end = text.str + text.len;
    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        chrome_script_queue_event(ctx);
        ev_inject_text(cp);
    }

    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool chrome_script_cmd_scroll(struct chrome_script_ctx *ctx, struct reader *in)
{
    double dx = 0.0, dy = 0.0;
    if (!chrome_script_read_pair_f64(in, &dx, &dy) || !reader_close(in))
        return false;

    chrome_script_queue_event(ctx);
    ev_inject_scroll(dx, dy);
    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool chrome_script_cmd_chrome_reset(struct chrome_script_ctx *ctx, struct reader *in)
{
    if (!reader_close(in)) return false;
    chrome_script_flush_events(ctx);
    chrome_reset();
    ctx->frame_dirty = true;
    return true;
}

static bool chrome_script_cmd_chrome_show(struct chrome_script_ctx *ctx, struct reader *in)
{
    enum chrome_view view = chrome_view_nil;
    if (!chrome_script_read_view(in, &view)) return false;

    enum chrome_slot slot = chrome_slot_nil;
    if (reader_more(in) && !chrome_script_read_slot(in, &slot)) return false;
    if (!reader_close(in)) return false;

    if (slot && (chrome.views[view].slots & slot) != slot) {
        reader_errf(in, "chrome view '%s' does not support slot '%s'",
                chrome_view_str(view), chrome_slot_str(slot));
        return false;
    }

    chrome_script_flush_events(ctx);
    if (slot) chrome_show_slot(view, slot);
    else chrome_show(view);

    ctx->frame_dirty = true;
    return true;
}

static bool chrome_script_cmd_chrome_hide(struct chrome_script_ctx *ctx, struct reader *in)
{
    enum chrome_view view = chrome_view_nil;
    if (!chrome_script_read_view(in, &view) || !reader_close(in)) return false;

    chrome_script_flush_events(ctx);
    chrome_hide(view);
    ctx->frame_dirty = true;
    return true;
}

static bool chrome_script_cmd_chrome_toggle(struct chrome_script_ctx *ctx, struct reader *in)
{
    enum chrome_view view = chrome_view_nil;
    if (!chrome_script_read_view(in, &view) || !reader_close(in)) return false;

    chrome_script_flush_events(ctx);
    chrome_toggle(view);
    ctx->frame_dirty = true;
    return true;
}

static bool chrome_script_cmd_frame(struct chrome_script_ctx *ctx, struct reader *in)
{
    int64_t n = 1;
    if (reader_more(in) && !reader_i64(in, &n)) return false;
    if (!reader_close(in)) return false;

    if (n < 1 || n > 10000) {
        reader_errf(in, "frame count %ld out of range [1, 10000]", n);
        return false;
    }

    for (int64_t i = 0; i < n; ++i)
        chrome_script_step(ctx);
    return true;
}

static bool chrome_script_click_n(
        struct chrome_script_ctx *ctx, struct reader *in, uint8_t clicks)
{
    enum ev_button_code btn = ev_button_left;
    struct pos pos = {0};
    enum ev_mods mods = ev_mods_nil;
    if (!chrome_script_read_button(in, &btn) || !chrome_script_read_pos(ctx, in, &pos) ||
        !chrome_script_read_mods(in, &mods) || !reader_close(in))
        return false;

    chrome_script_flush(ctx);

    ev_inject_mouse(pos, true);
    ev_inject_button_clicks(btn, ev_state_down, mods, clicks);
    chrome_script_step(ctx);

    ev_inject_button_clicks(btn, ev_state_up, mods, clicks);
    chrome_script_step(ctx);
    return true;
}

static bool chrome_script_cmd_click(struct chrome_script_ctx *ctx, struct reader *in)
{
    return chrome_script_click_n(ctx, in, 0);
}

static bool chrome_script_cmd_dblclick(struct chrome_script_ctx *ctx, struct reader *in)
{
    return chrome_script_click_n(ctx, in, 2);
}

static bool chrome_script_cmd_press(struct chrome_script_ctx *ctx, struct reader *in)
{
    uint16_t key = 0;
    enum ev_mods mods = ev_mods_nil;
    if (!chrome_script_read_key(in, &key) || !chrome_script_read_mods(in, &mods) || !reader_close(in))
        return false;

    chrome_script_flush(ctx);

    ev_inject_key(key, ev_state_down, mods);
    chrome_script_step(ctx);

    ev_inject_key(key, ev_state_up, mods);
    chrome_script_step(ctx);
    return true;
}

static bool chrome_script_cmd_drag(struct chrome_script_ctx *ctx, struct reader *in)
{
    enum ev_button_code btn = ev_button_left;
    struct pos pos0 = {0}, pos1 = {0};
    if (!chrome_script_read_button(in, &btn) || !chrome_script_read_pos(ctx, in, &pos0) ||
        !chrome_script_read_pos(ctx, in, &pos1))
        return false;

    int64_t steps = 1;
    if (reader_more(in) && !reader_i64(in, &steps)) return false;
    if (!reader_close(in)) return false;

    if (steps < 1 || steps > 1000) {
        reader_errf(in, "drag steps %ld out of range [1, 1000]", steps);
        return false;
    }

    chrome_script_flush(ctx);

    ev_inject_mouse(pos0, true);
    ev_inject_button(btn, ev_state_down, ev_mods_nil);
    chrome_script_step(ctx);

    const double max_unit = nextafter((double) INT64_MAX, 0.0);
    for (int64_t i = 0; i < steps; ++i) {
        double t = (double) (i + 1) / (double) (steps + 1);
        double vx = (double) pos0.x + ((double) pos1.x - (double) pos0.x) * t;
        double vy = (double) pos0.y + ((double) pos1.y - (double) pos0.y) * t;
        unit x = (unit) lround(locus_bound(vx, (double) INT64_MIN, max_unit));
        unit y = (unit) lround(locus_bound(vy, (double) INT64_MIN, max_unit));
        ev_inject_mouse(make_pos(x, y), true);
        chrome_script_step(ctx);
    }

    ev_inject_mouse(pos1, true);
    ev_inject_button(btn, ev_state_up, ev_mods_nil);
    chrome_script_step(ctx);
    return true;
}

void chrome_drain_assets(void)
{
    bool need_step = false;
    struct assets_db *db = session_assets_db();
    if (db && assets_db_pending(db)) {
        constexpr sys_ts timeout = 10 * sys_sec;
        sys_ts deadline = sys_now() + timeout;
        while (assets_db_pending(db) && sys_now() < deadline) {
            sys_sleep_until(sys_now() + 2 * sys_msec);
            engine_step();
        }
        need_step = true;
    }

    // Settle interactive Draft quality so scripted captures match steady-state output.
    if (chrome.draft_settler.fn && chrome.draft_settler.fn(chrome.draft_settler.ctx))
        need_step = true;

    if (need_step) engine_step();
}

static bool chrome_script_resolve_shot_path(
        const struct chrome_script_ctx *ctx, struct str raw, struct strbuf *out)
{
    if (str_empty(ctx->shot_dir) || path_is_abs(raw)) {
        strbuf_set(out, raw);
        return true;
    }

    // Reject parent-directory traversal when resolving relative to --shot-dir.
    struct str rest = raw;
    while (rest.len) {
        struct str_split cut = str_cut_char(rest, '/');
        struct str seg = cut.ok ? cut.head : rest;
        if (str_eq(seg, str_lit(".."))) return false;
        rest = cut.ok ? cut.tail : str_nil();
    }

    path_join(out, ctx->shot_dir, raw);
    struct str parent = path_parent(strbuf_str(out));
    return str_empty(parent) || dir_create_all(parent);
}

static bool chrome_script_cmd_shot(struct chrome_script_ctx *ctx, struct reader *in)
{
    locus_cleanup(strbuf_free) struct strbuf path = {0};
    if (!reader_str(in, &path)) return false;

    int64_t dpi = 0;
    bool has_dpi = reader_more(in);
    if (has_dpi && !reader_i64(in, &dpi)) return false;
    if (!reader_close(in)) return false;

    if (!path_is_valid(strbuf_str(&path))) {
        reader_err(in, "invalid screenshot path");
        return false;
    }

    if (has_dpi && (dpi < 1 || dpi > UINT16_MAX)) {
        reader_errf(in, "screenshot dpi %ld out of range [1, %u]", dpi, UINT16_MAX);
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!chrome_script_resolve_shot_path(ctx, strbuf_str(&path), &resolved)) {
        reader_errf(in, "invalid screenshot path '%s'", strbuf_cstr(&path));
        return false;
    }

    chrome_script_flush(ctx);

    if (!engine_is_headless()) {
        reader_err(in, "shot requires headless engine");
        return false;
    }

    chrome_drain_assets();

    locus_cleanup(image_free) struct image img = engine_capture();
    if (image_is_nil(img)) {
        reader_err(in, "headless capture returned empty image");
        return false;
    }

    uint32_t use_dpi = has_dpi ? (uint32_t) dpi : ctx->default_dpi;
    if (!image_save_opts(&img, strbuf_str(&resolved), (struct image_opts) { .dpi = use_dpi })) {
        reader_errf(in, "failed to save screenshot '%s'", strbuf_cstr(&resolved));
        return false;
    }

    return true;
}

static bool chrome_script_cmd_load(struct chrome_script_ctx *ctx, struct reader *in)
{
    if (ctx->disable_io) {
        reader_err(in, "script file I/O is disabled");
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf path = {0};
    if (!reader_path_compat(in, &path) || !reader_close(in))
        return false;

    if (!path_is_valid(strbuf_str(&path))) {
        reader_err(in, "invalid map path");
        return false;
    }

    chrome_script_flush_events(ctx);

    enum io_format fmt = io_detect_ext(strbuf_str(&path));
    if (fmt != io_format_locus && fmt != io_format_dd_map) {
        reader_err(in, "unsupported map format");
        return false;
    }

    locus_cleanup(io_report_free) struct io_report rep = {0};
    bool ok = (fmt == io_format_dd_map)
        ? session_import_dd(strbuf_str(&path), &rep)
        : session_load_locus(strbuf_str(&path), &rep);
    if (!ok) {
        reader_errf(in, "%s", rep.err.len ? strbuf_cstr(&rep.err) : "failed to load map");
        return false;
    }

    ctx->frame_dirty = true;
    return true;
}

static bool chrome_script_cmd_save(struct chrome_script_ctx *ctx, struct reader *in)
{
    if (ctx->disable_io) {
        reader_err(in, "script file I/O is disabled");
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf path = {0};
    if (!reader_path_compat(in, &path) || !reader_close(in))
        return false;

    if (!path_is_valid(strbuf_str(&path))) {
        reader_err(in, "invalid map path");
        return false;
    }

    chrome_script_flush(ctx);

    locus_cleanup(io_report_free) struct io_report rep = {0};
    if (!session_save_locus(strbuf_str(&path), session_is_portable(), nullptr, 0, &rep)) {
        reader_errf(in, "%s", rep.err.len ? strbuf_cstr(&rep.err) : "failed to save map");
        return false;
    }

    return true;
}


// -----------------------------------------------------------------------------
// runner
// -----------------------------------------------------------------------------

typedef bool (*chrome_script_cmd_fn)(struct chrome_script_ctx *, struct reader *);

static bool chrome_script_exec(struct chrome_script_ctx *ctx, struct reader *in, struct str cmd)
{
    static const struct { struct str name; chrome_script_cmd_fn fn; } cmds[] = {
        { str_lit("mouse"),       chrome_script_cmd_mouse },
        { str_lit("mouse.leave"), chrome_script_cmd_mouse_leave },
        { str_lit("button"),      chrome_script_cmd_button },
        { str_lit("key"),         chrome_script_cmd_key },
        { str_lit("text"),        chrome_script_cmd_text },
        { str_lit("scroll"),      chrome_script_cmd_scroll },
        { str_lit("chrome.reset"),    chrome_script_cmd_chrome_reset },
        { str_lit("chrome.show"),     chrome_script_cmd_chrome_show },
        { str_lit("chrome.hide"),     chrome_script_cmd_chrome_hide },
        { str_lit("chrome.toggle"),   chrome_script_cmd_chrome_toggle },
        { str_lit("frame"),       chrome_script_cmd_frame },
        { str_lit("click"),       chrome_script_cmd_click },
        { str_lit("dblclick"),    chrome_script_cmd_dblclick },
        { str_lit("press"),       chrome_script_cmd_press },
        { str_lit("drag"),        chrome_script_cmd_drag },
        { str_lit("shot"),        chrome_script_cmd_shot },
        { str_lit("load"),        chrome_script_cmd_load },
        { str_lit("save"),        chrome_script_cmd_save },
    };

    for (size_t i = 0; i < array_len(cmds); ++i) {
        if (str_eq(cmd, cmds[i].name))
            return cmds[i].fn(ctx, in);
    }

    reader_errf(in, "unknown script command '%.*s'", str_fmt_n(cmd, 64));
    return false;
}

static bool chrome_script_run_reader(struct reader *in, struct chrome_script_opts opts)
{
    struct chrome_script_ctx ctx = {
        .default_dpi = opts.default_dpi,
        .shot_dir = opts.shot_dir,
        .disable_io = opts.disable_io,
    };
    struct str cmd = {0};
    while (reader_next_form(in, &cmd)) {
        if (!chrome_script_exec(&ctx, in, cmd)) return false;
    }
    return reader_ok(in);
}

bool chrome_script_run_mem_opts(
        const char *name, const char *src, size_t len, struct chrome_script_opts opts)
{
    assert(engine_initialized() && chrome.init);
    if (!len) return true;
    assert(src);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, name, src, len);
    if (!in) return false;

    return chrome_script_run_reader(in, opts);
}

bool chrome_script_run_file_opts(const char *path, struct chrome_script_opts opts)
{
    assert(engine_initialized() && chrome.init);
    if (!path || !path[0]) {
        err("invalid script path");
        return false;
    }

    constexpr size_t script_max_bytes = 1U << 20;
    struct str path_str = make_str_cstr(path);
    bool is_stdin = str_eq(path_str, str_lit("-"));
    const char *label = is_stdin ? "<stdin>" : path;

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    bool ok = is_stdin
        ? file_read_fd(STDIN_FILENO, script_max_bytes, &buf)
        : file_read_all(path_str, script_max_bytes, &buf);
    if (!ok) {
        if (errno == EFBIG) errf("script '%s' exceeds %zu bytes", label, script_max_bytes);
        else errf_errno("unable to read script '%s'", label);
        return false;
    }

    return chrome_script_run_mem_opts(label, strbuf_cstr(&buf), buf.len, opts);
}

bool chrome_script_run_mem(const char *name, const char *src, size_t len, uint32_t default_dpi)
{
    return chrome_script_run_mem_opts(name, src, len, (struct chrome_script_opts) {
        .default_dpi = default_dpi,
    });
}

bool chrome_script_run_file(const char *path, uint32_t default_dpi)
{
    return chrome_script_run_file_opts(path, (struct chrome_script_opts) {
        .default_dpi = default_dpi,
    });
}
