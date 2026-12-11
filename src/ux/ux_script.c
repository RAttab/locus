/* ux_script.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// context & frame sync
// -----------------------------------------------------------------------------

struct ux_script_ctx
{
    bool rendered;
    bool frame_dirty;
    bool events_dirty;
    size_t queued_events;
    uint32_t default_dpi;
};

static void ux_script_step(struct ux_script_ctx *ctx)
{
    engine_step();
    ctx->rendered = true;
    ctx->frame_dirty = false;
    ctx->events_dirty = false;
    ctx->queued_events = 0;
}

static void ux_script_ensure_frame0(struct ux_script_ctx *ctx)
{
    if (!ctx->rendered) ux_script_step(ctx);
}

static void ux_script_queue_event(struct ux_script_ctx *ctx)
{
    ux_script_ensure_frame0(ctx);
    if (ctx->queued_events >= ev_queue_len) ux_script_step(ctx);
    ctx->queued_events++;
}

static void ux_script_flush(struct ux_script_ctx *ctx)
{
    if (!ctx->rendered || ctx->frame_dirty) ux_script_step(ctx);
}

static void ux_script_flush_events(struct ux_script_ctx *ctx)
{
    if (ctx->events_dirty) ux_script_step(ctx);
}


// -----------------------------------------------------------------------------
// argument parsers
// -----------------------------------------------------------------------------

static bool ux_script_resolve_view(struct reader *in, struct str sym, enum ux_view *out)
{
    enum ux_view view = ux_view_parse(sym);
    if (!view) {
        reader_errf(in, "unknown ux view '%.*s'", str_fmt_n(sym, 64));
        return false;
    }

    if (ux.views[view].view != view) {
        reader_errf(in, "ux view '%.*s' is not registered", str_fmt_n(sym, 64));
        return false;
    }

    *out = view;
    return true;
}

static bool ux_script_read_view(struct reader *in, enum ux_view *out)
{
    struct str sym = {0};
    return reader_sym(in, &sym) && ux_script_resolve_view(in, sym, out);
}

static bool ux_script_read_slot(struct reader *in, enum ux_slot *out)
{
    struct str sym = {0};
    if (!reader_sym(in, &sym)) return false;

    enum ux_slot slot = ux_slot_parse(sym);
    if (!slot) {
        reader_errf(in, "unknown ux slot '%.*s'", str_fmt_n(sym, 64));
        return false;
    }

    *out = slot;
    return true;
}

static bool ux_script_read_pair_i64(struct reader *in, unit *x, unit *y)
{
    return reader_open(in) && reader_i64(in, x) && reader_i64(in, y) && reader_close(in);
}

static bool ux_script_read_pair_f64(struct reader *in, double *dx, double *dy)
{
    return reader_open(in) && reader_f64(in, dx) && reader_f64(in, dy) && reader_close(in);
}

static bool ux_script_read_pos(struct ux_script_ctx *ctx, struct reader *in, struct pos *out)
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
    if (!reader_sym_or_str(in, &target, &scratch)) return false;

    struct str_split split = str_cut_char(target, '.');
    struct str view_str = split.ok ? split.head : target;
    struct str elem = split.ok ? split.tail : str_lit("panel");
    if (split.ok && !elem.len) {
        reader_errf(in, "empty ux element in '%.*s'", str_fmt_n(target, 64));
        return false;
    }

    enum ux_view view = ux_view_nil;
    if (!ux_script_resolve_view(in, view_str, &view)) return false;

    unit dx = 0, dy = 0;
    if (reader_peek(in) == token_open) {
        if (!ux_script_read_pair_i64(in, &dx, &dy)) return false;
    }

    if (!reader_close(in)) return false;

    ux_script_flush(ctx);

    struct pos p = {0};
    if (!ux_elem_pos(view, elem, &p)) {
        reader_errf(in, "unknown or hidden ux element '%s.%.*s'",
                ux_view_str(view), str_fmt_n(elem, 64));
        return false;
    }

    if (ckd_add(&out->x, p.x, dx) || ckd_add(&out->y, p.y, dy)) {
        reader_err(in, "position offset overflow");
        return false;
    }
    return true;
}

static bool ux_script_read_button(struct reader *in, enum ev_button_code *out)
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

static bool ux_script_read_mods(struct reader *in, enum ev_mods *out)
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

static bool ux_script_read_key(struct reader *in, uint16_t *out)
{
    if (reader_peek(in) == token_string) {
        locus_cleanup(strbuf_free) struct strbuf scratch = {0};
        struct str s = {0};
        if (!reader_str_view(in, &s, &scratch)) return false;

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

    if (sym.len == 1) {
        unsigned char c = (unsigned char) sym.str[0];
        if (c >= 33 && c <= 126) {
            *out = c;
            return true;
        }
    }

    static const struct reader_table tbl[] = {
        { str_lit("space"),     ev_key_space },
        { str_lit("escape"),    ev_key_escape },
        { str_lit("return"),    ev_key_return },
        { str_lit("tab"),       ev_key_tab },
        { str_lit("backspace"), ev_key_backspace },
        { str_lit("insert"),    ev_key_insert },
        { str_lit("delete"),    ev_key_delete },
        { str_lit("right"),     ev_key_right },
        { str_lit("left"),      ev_key_left },
        { str_lit("down"),      ev_key_down },
        { str_lit("up"),        ev_key_up },
        { str_lit("page_up"),   ev_key_page_up },
        { str_lit("page_down"), ev_key_page_down },
        { str_lit("home"),      ev_key_home },
        { str_lit("end"),       ev_key_end },
        { str_lit("f1"),        ev_key_f1 },
        { str_lit("f2"),        ev_key_f2 },
        { str_lit("f3"),        ev_key_f3 },
        { str_lit("f4"),        ev_key_f4 },
        { str_lit("f5"),        ev_key_f5 },
        { str_lit("f6"),        ev_key_f6 },
        { str_lit("f7"),        ev_key_f7 },
        { str_lit("f8"),        ev_key_f8 },
        { str_lit("f9"),        ev_key_f9 },
        { str_lit("f10"),       ev_key_f10 },
        { str_lit("f11"),       ev_key_f11 },
        { str_lit("f12"),       ev_key_f12 },
    };

    uint64_t val = 0;
    if (reader_table_find(sym, tbl, array_len(tbl), &val)) {
        *out = (uint16_t) val;
        return true;
    }

    reader_errf(in, "unknown key '%.*s'", str_fmt_n(sym, 64));
    return false;
}


// -----------------------------------------------------------------------------
// command handlers
// -----------------------------------------------------------------------------

static bool ux_script_cmd_mouse_impl(struct ux_script_ctx *ctx, struct reader *in, bool in_area)
{
    struct pos pos = {0};
    if (!ux_script_read_pos(ctx, in, &pos) || !reader_close(in))
        return false;

    ux_script_ensure_frame0(ctx);
    ev_inject_mouse(pos, in_area);
    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool ux_script_cmd_mouse(struct ux_script_ctx *ctx, struct reader *in)
{
    return ux_script_cmd_mouse_impl(ctx, in, true);
}

static bool ux_script_cmd_mouse_leave(struct ux_script_ctx *ctx, struct reader *in)
{
    return ux_script_cmd_mouse_impl(ctx, in, false);
}

static bool ux_script_cmd_button(struct ux_script_ctx *ctx, struct reader *in)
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
    if (!ux_script_read_button(in, &btn) || !ux_script_read_mods(in, &mods) || !reader_close(in))
        return false;

    ux_script_queue_event(ctx);
    ev_inject_button(btn, (enum ev_state) state_val, mods);
    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool ux_script_cmd_key(struct ux_script_ctx *ctx, struct reader *in)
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
    if (!ux_script_read_key(in, &key) || !ux_script_read_mods(in, &mods) || !reader_close(in))
        return false;

    ux_script_queue_event(ctx);
    ev_inject_key(key, (enum ev_state) state_val, mods);
    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool ux_script_cmd_text(struct ux_script_ctx *ctx, struct reader *in)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str text = {0};
    if (!reader_str_view(in, &text, &scratch) || !reader_close(in))
        return false;

    ux_script_ensure_frame0(ctx);
    const char *it = text.str;
    const char *end = text.str + text.len;
    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        ux_script_queue_event(ctx);
        ev_inject_text(cp);
    }

    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool ux_script_cmd_scroll(struct ux_script_ctx *ctx, struct reader *in)
{
    double dx = 0.0, dy = 0.0;
    if (!ux_script_read_pair_f64(in, &dx, &dy) || !reader_close(in))
        return false;

    ux_script_queue_event(ctx);
    ev_inject_scroll(dx, dy);
    ctx->frame_dirty = true;
    ctx->events_dirty = true;
    return true;
}

static bool ux_script_cmd_ux_reset(struct ux_script_ctx *ctx, struct reader *in)
{
    if (!reader_close(in)) return false;
    ux_script_flush_events(ctx);
    ux_reset();
    ctx->frame_dirty = true;
    return true;
}

static bool ux_script_cmd_ux_show(struct ux_script_ctx *ctx, struct reader *in)
{
    enum ux_view view = ux_view_nil;
    if (!ux_script_read_view(in, &view)) return false;

    enum ux_slot slot = ux_slot_nil;
    if (reader_more(in) && !ux_script_read_slot(in, &slot)) return false;
    if (!reader_close(in)) return false;

    if (slot && (ux.views[view].slots & slot) != slot) {
        reader_errf(in, "ux view '%s' does not support slot '%s'",
                ux_view_str(view), ux_slot_str(slot));
        return false;
    }

    ux_script_flush_events(ctx);
    if (slot) ux_show_slot(view, slot);
    else ux_show(view);

    ctx->frame_dirty = true;
    return true;
}

static bool ux_script_cmd_ux_hide(struct ux_script_ctx *ctx, struct reader *in)
{
    enum ux_view view = ux_view_nil;
    if (!ux_script_read_view(in, &view) || !reader_close(in)) return false;

    ux_script_flush_events(ctx);
    ux_hide(view);
    ctx->frame_dirty = true;
    return true;
}

static bool ux_script_cmd_ux_toggle(struct ux_script_ctx *ctx, struct reader *in)
{
    enum ux_view view = ux_view_nil;
    if (!ux_script_read_view(in, &view) || !reader_close(in)) return false;

    ux_script_flush_events(ctx);
    ux_toggle(view);
    ctx->frame_dirty = true;
    return true;
}

static bool ux_script_cmd_frame(struct ux_script_ctx *ctx, struct reader *in)
{
    int64_t n = 1;
    if (reader_more(in) && !reader_i64(in, &n)) return false;
    if (!reader_close(in)) return false;

    if (n < 1 || n > 10000) {
        reader_errf(in, "frame count %ld out of range [1, 10000]", n);
        return false;
    }

    for (int64_t i = 0; i < n; ++i)
        ux_script_step(ctx);
    return true;
}

static bool ux_script_cmd_click(struct ux_script_ctx *ctx, struct reader *in)
{
    enum ev_button_code btn = ev_button_left;
    struct pos pos = {0};
    enum ev_mods mods = ev_mods_nil;
    if (!ux_script_read_button(in, &btn) || !ux_script_read_pos(ctx, in, &pos) ||
        !ux_script_read_mods(in, &mods) || !reader_close(in))
        return false;

    ux_script_flush(ctx);

    ev_inject_mouse(pos, true);
    ev_inject_button(btn, ev_state_down, mods);
    ux_script_step(ctx);

    ev_inject_button(btn, ev_state_up, mods);
    ux_script_step(ctx);
    return true;
}

static bool ux_script_cmd_press(struct ux_script_ctx *ctx, struct reader *in)
{
    uint16_t key = 0;
    enum ev_mods mods = ev_mods_nil;
    if (!ux_script_read_key(in, &key) || !ux_script_read_mods(in, &mods) || !reader_close(in))
        return false;

    ux_script_flush(ctx);

    ev_inject_key(key, ev_state_down, mods);
    ux_script_step(ctx);

    ev_inject_key(key, ev_state_up, mods);
    ux_script_step(ctx);
    return true;
}

static bool ux_script_cmd_drag(struct ux_script_ctx *ctx, struct reader *in)
{
    enum ev_button_code btn = ev_button_left;
    struct pos pos0 = {0}, pos1 = {0};
    if (!ux_script_read_button(in, &btn) || !ux_script_read_pos(ctx, in, &pos0) ||
        !ux_script_read_pos(ctx, in, &pos1))
        return false;

    int64_t steps = 1;
    if (reader_more(in) && !reader_i64(in, &steps)) return false;
    if (!reader_close(in)) return false;

    if (steps < 1 || steps > 1000) {
        reader_errf(in, "drag steps %ld out of range [1, 1000]", steps);
        return false;
    }

    ux_script_flush(ctx);

    ev_inject_mouse(pos0, true);
    ev_inject_button(btn, ev_state_down, ev_mods_nil);
    ux_script_step(ctx);

    const double max_unit = nextafter((double) INT64_MAX, 0.0);
    for (int64_t i = 0; i < steps; ++i) {
        double t = (double) (i + 1) / (double) (steps + 1);
        double vx = (double) pos0.x + ((double) pos1.x - (double) pos0.x) * t;
        double vy = (double) pos0.y + ((double) pos1.y - (double) pos0.y) * t;
        unit x = (unit) lround(locus_bound(vx, (double) INT64_MIN, max_unit));
        unit y = (unit) lround(locus_bound(vy, (double) INT64_MIN, max_unit));
        ev_inject_mouse(make_pos(x, y), true);
        ux_script_step(ctx);
    }

    ev_inject_mouse(pos1, true);
    ev_inject_button(btn, ev_state_up, ev_mods_nil);
    ux_script_step(ctx);
    return true;
}

static bool ux_script_cmd_shot(struct ux_script_ctx *ctx, struct reader *in)
{
    locus_cleanup(strbuf_free) struct strbuf path = {0};
    if (!reader_str(in, &path)) return false;

    int64_t dpi = 0;
    bool has_dpi = reader_more(in);
    if (has_dpi && !reader_i64(in, &dpi)) return false;
    if (!reader_close(in)) return false;

    if (!path.len || str_has_char(strbuf_str(&path), '\0')) {
        reader_err(in, "invalid screenshot path");
        return false;
    }

    if (has_dpi && (dpi < 1 || dpi > UINT16_MAX)) {
        reader_errf(in, "screenshot dpi %ld out of range [1, %u]", dpi, UINT16_MAX);
        return false;
    }

    ux_script_flush(ctx);

    if (!engine_is_headless()) {
        reader_err(in, "shot requires headless engine");
        return false;
    }

    locus_cleanup(image_free) struct image img = engine_capture();
    if (image_is_nil(img)) {
        reader_err(in, "headless capture returned empty image");
        return false;
    }

    uint32_t use_dpi = has_dpi ? (uint32_t) dpi : ctx->default_dpi;
    if (!image_save_opts(&img, strbuf_cstr(&path), (struct image_opts) { .dpi = use_dpi })) {
        reader_errf(in, "failed to save screenshot '%s'", strbuf_cstr(&path));
        return false;
    }

    return true;
}

static bool ux_script_cmd_load(struct ux_script_ctx *, struct reader *in)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str path = {0};
    if (!reader_str_view(in, &path, &scratch) || !reader_close(in))
        return false;

    reader_err(in, "map loading is not implemented yet");
    return false;
}


// -----------------------------------------------------------------------------
// runner
// -----------------------------------------------------------------------------

typedef bool (*ux_script_cmd_fn)(struct ux_script_ctx *, struct reader *);

static bool ux_script_exec(struct ux_script_ctx *ctx, struct reader *in, struct str cmd)
{
    static const struct { struct str name; ux_script_cmd_fn fn; } cmds[] = {
        { str_lit("mouse"),       ux_script_cmd_mouse },
        { str_lit("mouse.leave"), ux_script_cmd_mouse_leave },
        { str_lit("button"),      ux_script_cmd_button },
        { str_lit("key"),         ux_script_cmd_key },
        { str_lit("text"),        ux_script_cmd_text },
        { str_lit("scroll"),      ux_script_cmd_scroll },
        { str_lit("ux.reset"),    ux_script_cmd_ux_reset },
        { str_lit("ux.show"),     ux_script_cmd_ux_show },
        { str_lit("ux.hide"),     ux_script_cmd_ux_hide },
        { str_lit("ux.toggle"),   ux_script_cmd_ux_toggle },
        { str_lit("frame"),       ux_script_cmd_frame },
        { str_lit("click"),       ux_script_cmd_click },
        { str_lit("press"),       ux_script_cmd_press },
        { str_lit("drag"),        ux_script_cmd_drag },
        { str_lit("shot"),        ux_script_cmd_shot },
        { str_lit("load"),        ux_script_cmd_load },
    };

    for (size_t i = 0; i < array_len(cmds); ++i) {
        if (str_eq(cmd, cmds[i].name))
            return cmds[i].fn(ctx, in);
    }

    reader_errf(in, "unknown script command '%.*s'", str_fmt_n(cmd, 64));
    return false;
}

static bool ux_script_run_reader(struct reader *in, uint32_t default_dpi)
{
    struct ux_script_ctx ctx = { .default_dpi = default_dpi };
    struct str cmd = {0};
    while (reader_next_form(in, &cmd)) {
        if (!ux_script_exec(&ctx, in, cmd)) return false;
    }
    return reader_ok(in);
}

bool ux_script_run_mem(const char *name, const char *src, size_t len, uint32_t default_dpi)
{
    assert(engine_initialized() && ux.init);
    if (!len) return true;
    assert(src);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, name, src, len);
    if (!in) return false;

    return ux_script_run_reader(in, default_dpi);
}

static bool ux_script_read_fd(int fd, const char *label, size_t max_bytes, struct strbuf *out)
{
    char tmp[4096];
    for (;;) {
        ssize_t n = read(fd, tmp, sizeof(tmp));
        if (n < 0) {
            if (errno == EINTR) continue;
            errf_errno("unable to read script '%s'", label);
            return false;
        }
        if (n == 0) return true;
        if ((size_t) n > max_bytes - out->len) {
            errf("script '%s' exceeds %zu bytes", label, max_bytes);
            return false;
        }
        strbuf_append(out, make_str(tmp, (size_t) n));
    }
}

bool ux_script_run_file(const char *path, uint32_t default_dpi)
{
    assert(engine_initialized() && ux.init);
    if (!path || !path[0]) {
        err("invalid script path");
        return false;
    }

    constexpr size_t script_max_bytes = 1U << 20;
    if (str_eq(make_str_cstr(path), str_lit("-"))) {
        locus_cleanup(strbuf_free) struct strbuf buf = {0};
        if (!ux_script_read_fd(STDIN_FILENO, "<stdin>", script_max_bytes, &buf))
            return false;
        return ux_script_run_mem("<stdin>", strbuf_cstr(&buf), buf.len, default_dpi);
    }

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, path);
    if (!in) return false;

    if (in->file.len > script_max_bytes) {
        errf("script '%s' exceeds %zu bytes", path, script_max_bytes);
        return false;
    }

    return ux_script_run_reader(in, default_dpi);
}
