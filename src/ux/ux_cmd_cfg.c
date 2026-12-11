/* ux_cmd_cfg.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// pending overrides
// -----------------------------------------------------------------------------

struct ux_cmd_pending
{
    char *name;
    bool bound;
    struct ui_shortcut sc;
};

static arr(struct ux_cmd_pending) ux_cmd_pending_list = {0};

static size_t ux_cmd_cfg_find_pending(struct str name)
{
    for (size_t i = 0; i < ux_cmd_pending_list.len; ++i) {
        struct str entry = make_str_cstr_n(ux_cmd_pending_list.v[i].name, ux_cmd_str_max);
        if (str_eq(name, entry)) return i;
    }
    return ux_cmd_pending_list.len;
}

static void ux_cmd_cfg_set_pending(struct str name, bool bound, struct ui_shortcut sc)
{
    sc = bound ? ui_shortcut_norm(sc) : ui_shortcut_nil();
    size_t ix = ux_cmd_cfg_find_pending(name);
    if (ix < ux_cmd_pending_list.len) {
        ux_cmd_pending_list.v[ix].bound = bound;
        ux_cmd_pending_list.v[ix].sc = sc;
        return;
    }

    struct strbuf copy = strbuf_from(name);
    struct ux_cmd_pending *slot = arr_add(&ux_cmd_pending_list);
    slot->name = ux_cmd_dup_str(strbuf_cstr(&copy));
    slot->bound = bound;
    slot->sc = sc;
    strbuf_free(&copy);
}

static void ux_cmd_cfg_clear_pending(void)
{
    for (size_t i = 0; i < ux_cmd_pending_list.len; ++i)
        mem_free(ux_cmd_pending_list.v[i].name);
    arr_free(&ux_cmd_pending_list);
}

static void ux_cmd_cfg_apply_pending(struct ux_cmd_entry *e)
{
    if (!e || !ux_cmd_pending_list.len) return;

    struct str name = make_str_cstr_n(e->info.name, ux_cmd_str_max);
    size_t ix = ux_cmd_cfg_find_pending(name);
    if (ix >= ux_cmd_pending_list.len) return;

    bool bound = ux_cmd_pending_list.v[ix].bound;
    struct ui_shortcut sc = ux_cmd_pending_list.v[ix].sc;
    mem_free(ux_cmd_pending_list.v[ix].name);
    arr_erase(&ux_cmd_pending_list, ix);

    if (!ux_cmd_is_mutable(e)) {
        ux_log(st_warn, "cannot %s fixed or hint command '%s'",
                bound ? "bind" : "unbind", e->info.name);
        return;
    }

    (void) ux_cmd_set_shortcut(e, bound ? ui_shortcut_norm(sc) : ui_shortcut_nil());
}


// -----------------------------------------------------------------------------
// key codec
// -----------------------------------------------------------------------------

static struct str ux_cmd_cfg_key_str(uint16_t key, char buf[8])
{
    static const struct { uint16_t key; struct str name; } specials[] = {
        { ev_key_space,     str_lit("space") },
        { ev_key_escape,    str_lit("escape") },
        { ev_key_return,    str_lit("return") },
        { ev_key_tab,       str_lit("tab") },
        { ev_key_backspace, str_lit("backspace") },
        { ev_key_insert,    str_lit("insert") },
        { ev_key_delete,    str_lit("delete") },
        { ev_key_right,     str_lit("right") },
        { ev_key_left,      str_lit("left") },
        { ev_key_down,      str_lit("down") },
        { ev_key_up,        str_lit("up") },
        { ev_key_page_up,   str_lit("page_up") },
        { ev_key_page_down, str_lit("page_down") },
        { ev_key_home,      str_lit("home") },
        { ev_key_end,       str_lit("end") },
    };

    for (size_t i = 0; i < array_len(specials); ++i) {
        if (specials[i].key == key) return specials[i].name;
    }

    if (key >= ev_key_f1 && key <= ev_key_f12) {
        int n = snprintf(buf, 8, "f%u", (unsigned) (key - ev_key_f1 + 1));
        return n > 0 ? make_str(buf, (size_t) n) : str_nil();
    }

    if (key >= 33 && key <= 126) {
        buf[0] = (char) key;
        buf[1] = '\0';
        return make_str(buf, 1);
    }

    return str_nil();
}

static bool ux_cmd_cfg_parse_key(struct str tok, uint16_t *out)
{
    if (tok.len == 1) {
        unsigned char c = (unsigned char) tok.str[0];
        if (c < 32 || c > 126) return false;
        *out = c;
        return true;
    }

    if ((tok.str[0] == 'f' || tok.str[0] == 'F') && (tok.len == 2 || tok.len == 3)) {
        if (tok.len == 2 && tok.str[1] >= '1' && tok.str[1] <= '9') {
            *out = (uint16_t) (ev_key_f1 + (tok.str[1] - '1'));
            return true;
        }
        if (tok.len == 3 && tok.str[1] == '1' && tok.str[2] >= '0' && tok.str[2] <= '2') {
            *out = (uint16_t) (ev_key_f10 + (tok.str[2] - '0'));
            return true;
        }
    }

    static const struct { struct str name; uint16_t key; } names[] = {
        { str_lit("space"),     ev_key_space },
        { str_lit("esc"),       ev_key_escape },
        { str_lit("escape"),    ev_key_escape },
        { str_lit("enter"),     ev_key_return },
        { str_lit("return"),    ev_key_return },
        { str_lit("tab"),       ev_key_tab },
        { str_lit("bksp"),      ev_key_backspace },
        { str_lit("backspace"), ev_key_backspace },
        { str_lit("ins"),       ev_key_insert },
        { str_lit("insert"),    ev_key_insert },
        { str_lit("del"),       ev_key_delete },
        { str_lit("delete"),    ev_key_delete },
        { str_lit("right"),     ev_key_right },
        { str_lit("left"),      ev_key_left },
        { str_lit("down"),      ev_key_down },
        { str_lit("up"),        ev_key_up },
        { str_lit("pgup"),      ev_key_page_up },
        { str_lit("pageup"),    ev_key_page_up },
        { str_lit("page_up"),   ev_key_page_up },
        { str_lit("pgdn"),      ev_key_page_down },
        { str_lit("pagedown"),  ev_key_page_down },
        { str_lit("page_down"), ev_key_page_down },
        { str_lit("home"),      ev_key_home },
        { str_lit("end"),       ev_key_end },
    };

    for (size_t i = 0; i < array_len(names); ++i) {
        if (str_eq_ci(tok, names[i].name)) {
            *out = names[i].key;
            return true;
        }
    }
    return false;
}

static enum ev_mods ux_cmd_cfg_mod_bit(struct str tok)
{
    if (str_eq_ci(tok, str_lit("ctrl")))  return ev_mods_ctrl;
    if (str_eq_ci(tok, str_lit("alt")))   return ev_mods_alt;
    if (str_eq_ci(tok, str_lit("shift"))) return ev_mods_shift;
    return ev_mods_nil;
}

static void ux_cmd_cfg_write_entry(
        struct writer *w, struct str name, bool bound, struct ui_shortcut sc)
{
    writer_open_nl(w);
    if (!bound) {
        writer_sym_cstr(w, "unbind");
        writer_str(w, name);
        writer_close(w);
        return;
    }

    writer_sym_cstr(w, "bind");
    writer_str(w, name);
    if (sc.mods & ev_mods_ctrl)  writer_sym_cstr(w, "ctrl");
    if (sc.mods & ev_mods_alt)   writer_sym_cstr(w, "alt");
    if (sc.mods & ev_mods_shift) writer_sym_cstr(w, "shift");

    char key_buf[8] = {0};
    struct str key_str = ux_cmd_cfg_key_str(sc.key, key_buf);
    assert(key_str.len);
    if (token_is_symbol(key_str)) writer_sym(w, key_str);
    else writer_str(w, key_str);
    writer_close(w);
}


// -----------------------------------------------------------------------------
// load
// -----------------------------------------------------------------------------

struct ux_cmd_cfg_entry
{
    struct strbuf name;
    bool bound;
    struct ui_shortcut sc;
};

typedef arr(struct ux_cmd_cfg_entry) ux_cmd_cfg_entry_arr;

static void ux_cmd_cfg_entries_free(ux_cmd_cfg_entry_arr *entries)
{
    for (size_t i = 0; i < entries->len; ++i)
        strbuf_free(&entries->v[i].name);
    arr_free(entries);
}

static bool ux_cmd_cfg_parse_chord(
        struct reader *in, struct str name, struct ui_shortcut *out, bool *valid_out)
{
    *out = ui_shortcut_nil();
    *valid_out = false;

    enum ev_mods mods = ev_mods_nil;
    uint16_t key = 0;
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};

    while (reader_more(in)) {
        struct str tok = {0};
        if (!reader_sym_or_str(in, &tok, &scratch)) return false;

        if (key != 0) {
            ux_log(st_warn, "extra token '%.*s' in bind for '%.*s'",
                    str_fmt_n(tok, 32), str_fmt_n(name, 64));
            return reader_skip_rest(in) && reader_close(in);
        }

        if (str_eq_ci(tok, str_lit("super")) || str_eq_ci(tok, str_lit("meta"))) {
            ux_log(st_warn, "unsupported modifier '%.*s' for '%.*s'",
                    str_fmt_n(tok, 32), str_fmt_n(name, 64));
            return reader_skip_rest(in) && reader_close(in);
        }

        enum ev_mods bit = ux_cmd_cfg_mod_bit(tok);
        if (bit != ev_mods_nil) {
            if (mods & bit) {
                ux_log(st_warn, "duplicate modifier '%.*s' for '%.*s'",
                        str_fmt_n(tok, 32), str_fmt_n(name, 64));
                return reader_skip_rest(in) && reader_close(in);
            }
            mods |= bit;
            continue;
        }

        if (!ux_cmd_cfg_parse_key(tok, &key)) {
            ux_log(st_warn, "invalid key '%.*s' for '%.*s'",
                    str_fmt_n(tok, 32), str_fmt_n(name, 64));
            return reader_skip_rest(in) && reader_close(in);
        }
    }

    if (!reader_close(in)) return false;
    if (!key) {
        ux_log(st_warn, "missing key in bind for '%.*s'", str_fmt_n(name, 64));
        return true;
    }

    *out = ui_shortcut_norm(make_ui_shortcut(key, mods));
    if (ui_shortcut_is_nil(*out)) {
        ux_log(st_warn, "empty shortcut in bind for '%.*s'", str_fmt_n(name, 64));
        return true;
    }

    *valid_out = true;
    return true;
}

static bool ux_cmd_cfg_read_bind(struct reader *in, ux_cmd_cfg_entry_arr *out)
{
    if (!reader_more(in)) {
        ux_log(st_warn, "empty (bind) entry in keybindings");
        return reader_close(in);
    }

    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str name_view = {0};
    if (!reader_sym_or_str(in, &name_view, &scratch)) return false;

    locus_cleanup(strbuf_free) struct strbuf name = strbuf_from(name_view);
    if (!name.len) {
        ux_log(st_warn, "empty command name in (bind)");
        return reader_skip_rest(in) && reader_close(in);
    }

    struct ui_shortcut sc = {0};
    bool valid = false;
    if (!ux_cmd_cfg_parse_chord(in, strbuf_str(&name), &sc, &valid))
        return false;

    if (valid) {
        struct ux_cmd_cfg_entry *slot = arr_add(out);
        slot->name = name;
        name = (struct strbuf) {0};
        slot->bound = true;
        slot->sc = sc;
    }
    return true;
}

static bool ux_cmd_cfg_read_unbind(struct reader *in, ux_cmd_cfg_entry_arr *out)
{
    if (!reader_more(in)) {
        ux_log(st_warn, "empty (unbind) entry in keybindings");
        return reader_close(in);
    }

    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str name_view = {0};
    if (!reader_sym_or_str(in, &name_view, &scratch)) return false;

    if (!name_view.len) {
        ux_log(st_warn, "empty command name in (unbind)");
        return reader_skip_rest(in) && reader_close(in);
    }

    if (reader_more(in)) {
        ux_log(st_warn, "unexpected arguments in (unbind '%.*s')", str_fmt_n(name_view, 64));
        return reader_skip_rest(in) && reader_close(in);
    }

    if (!reader_close(in)) return false;

    struct ux_cmd_cfg_entry *slot = arr_add(out);
    slot->name = strbuf_from(name_view);
    slot->bound = false;
    return true;
}

static bool ux_cmd_cfg_read_keybindings(struct reader *in, ux_cmd_cfg_entry_arr *out)
{
    struct str op = {0};
    while (reader_next_form(in, &op)) {
        if (str_eq(op, str_lit("bind"))) {
            if (!ux_cmd_cfg_read_bind(in, out)) return false;
        }
        else if (str_eq(op, str_lit("unbind"))) {
            if (!ux_cmd_cfg_read_unbind(in, out)) return false;
        }
        else {
            ux_log(st_warn, "unknown keybindings entry '%.*s'", str_fmt_n(op, 64));
            if (!reader_skip_rest(in) || !reader_close(in)) return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static void ux_cmd_cfg_apply_entries(const ux_cmd_cfg_entry_arr *entries)
{
    for (size_t i = 0; i < entries->len; ++i) {
        const struct ux_cmd_cfg_entry *e = &entries->v[i];
        struct str name = strbuf_str(&e->name);

        ux_cmd_t id = ux_cmd_find(name);
        if (!id) {
            ux_cmd_cfg_set_pending(name, e->bound, e->sc);
            continue;
        }

        const struct ux_cmd_info *info = ux_cmd_info(id);
        assert(info);
        if ((info->flags & ux_cmd_flag_fixed) || info->kind == ux_cmd_hint) {
            ux_log(st_warn, "cannot %s fixed or hint command '%s'",
                    e->bound ? "bind" : "unbind", info->name);
            continue;
        }

        if (e->bound) (void) ux_cmd_bind(id, e->sc);
        else (void) ux_cmd_unbind(id);
    }

    locus_cleanup(arr_cleanup) ux_cmd_conflict_arr conflicts = {0};
    ux_cmd_list_conflicts(&conflicts, false);
    for (size_t i = 0; i < conflicts.len; ++i) {
        const struct ux_cmd_info *a = ux_cmd_info(conflicts.v[i].a);
        const struct ux_cmd_info *b = ux_cmd_info(conflicts.v[i].b);
        assert(a && b);
        struct ui_shortcut_str sc_str = ui_shortcut_fmt(a->shortcut);
        ux_log(st_warn, "shortcut conflict (%s): '%s' and '%s'",
                sc_str.data, a->name, b->name);
    }
}

static bool ux_cmd_cfg_load_reader(struct reader *in)
{
    locus_cleanup(ux_cmd_cfg_entries_free) ux_cmd_cfg_entry_arr entries = {0};
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("keybindings"))) {
            if (!ux_cmd_cfg_read_keybindings(in, &entries)) return false;
        }
        else {
            if (!token_goto_close(&in->tok, nullptr)) {
                reader_err(in, "unexpected eof");
                return false;
            }
            in->depth--;
        }
    }
    if (!reader_ok(in)) return false;

    ux_cmd_cfg_apply_entries(&entries);
    return true;
}

bool ux_cmd_config_path(struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);

    struct str home = path_home();
    if (str_empty(home)) return false;

    path_join(out, home, str_lit(".locus/config"));
    return true;
}

bool ux_cmd_config_load_mem(const char *name, const char *src, size_t len)
{
    assert(ux_cmd.init);
    if (!len) return true;
    assert(src);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, name, src, len);
    if (!in) return false;

    return ux_cmd_cfg_load_reader(in);
}

bool ux_cmd_config_load(const char *path)
{
    assert(ux_cmd.init);

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!path) {
        if (!ux_cmd_config_path(&resolved)) return false;
        path = strbuf_cstr(&resolved);
    }
    if (!path[0]) {
        err("invalid config path");
        return false;
    }

    struct str path_str = make_str_cstr(path);
    if (!path_is_file(path_str)) {
        if (path_is_dir(path_str)) {
            errf("config path is a directory: '%s'", path);
            return false;
        }
        return true;
    }

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, path);
    if (!in) return false;

    return ux_cmd_cfg_load_reader(in);
}


// -----------------------------------------------------------------------------
// save (span-preserving atomic rewrite)
// -----------------------------------------------------------------------------

struct ux_cmd_cfg_span
{
    size_t start;
    size_t end;
};

typedef arr(struct ux_cmd_cfg_span) ux_cmd_cfg_span_arr;

static bool ux_cmd_cfg_has_overrides(void)
{
    if (ux_cmd_pending_list.len > 0) return true;
    for (size_t i = 1; i < ux_cmd.cmds.len; ++i) {
        const struct ux_cmd_info *info = &ux_cmd.cmds.v[i].info;
        if (info->custom && ux_cmd_is_mutable(&ux_cmd.cmds.v[i]))
            return true;
    }
    return false;
}

bool ux_cmd_config_save_mem(struct strbuf *out)
{
    assert(ux_cmd.init && out);
    strbuf_clear(out);

    if (!ux_cmd_cfg_has_overrides()) return true;

    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = config_write_mem(&cfg, out);
    if (!w) return false;

    writer_open_form(w, "keybindings");
    for (size_t i = 1; i < ux_cmd.cmds.len; ++i) {
        const struct ux_cmd_info *info = &ux_cmd.cmds.v[i].info;
        if (!info->custom || !ux_cmd_is_mutable(&ux_cmd.cmds.v[i])) continue;

        bool bound = !ui_shortcut_is_nil(info->shortcut);
        ux_cmd_cfg_write_entry(
                w, make_str_cstr_n(info->name, ux_cmd_str_max), bound, info->shortcut);
    }

    for (size_t i = 0; i < ux_cmd_pending_list.len; ++i) {
        const struct ux_cmd_pending *p = &ux_cmd_pending_list.v[i];
        ux_cmd_cfg_write_entry(
                w, make_str_cstr_n(p->name, ux_cmd_str_max), p->bound, p->sc);
    }

    writer_close(w);
    return config_commit(&cfg);
}

static bool ux_cmd_cfg_close_top_form(struct tokenizer *tok, bool *is_kb_out)
{
    *is_kb_out = false;

    struct token head = {0};
    token_next(tok, &head);
    if (!token_ok(tok)) return false;

    if (head.type == token_close) return true;
    if (head.type == token_nil) {
        token_err(tok, "unexpected eof");
        return false;
    }

    if (head.type == token_open) {
        if (!token_goto_close(tok, nullptr) || !token_goto_close(tok, nullptr)) {
            token_err(tok, "unexpected eof");
            return false;
        }
        return true;
    }

    *is_kb_out = (head.type == token_symbol && str_eq(head.value.s, str_lit("keybindings")));
    if (!token_goto_close(tok, &head)) {
        token_err(tok, "unexpected eof");
        return false;
    }
    return true;
}

static bool ux_cmd_cfg_scan_spans(
        const char *name, const char *src, size_t len, ux_cmd_cfg_span_arr *spans)
{
    if (!len) return true;

    struct tokenizer tok = {0};
    token_init(&tok, name, src, len);

    for (;;) {
        struct token t = {0};
        token_next(&tok, &t);
        if (!token_ok(&tok)) return false;
        if (t.type == token_nil) return true;
        if (t.type == token_close) {
            token_err(&tok, "unexpected ')'");
            return false;
        }
        if (t.type != token_open) continue;

        bool is_kb = false;
        if (!ux_cmd_cfg_close_top_form(&tok, &is_kb)) return false;
        if (is_kb) {
            arr_push(spans, (struct ux_cmd_cfg_span) {
                .start = (size_t) t.pos,
                .end = (size_t) (tok.it - tok.base),
            });
        }
    }
}

static void ux_cmd_cfg_adjust_removed_span(
        const char *src, size_t len, size_t cursor,
        size_t *start_io, size_t *end_io, size_t limit)
{
    size_t ls = *start_io;
    while (ls > cursor && (src[ls - 1] == ' ' || src[ls - 1] == '\t'))
        ls--;
    bool bol = (ls == 0 || src[ls - 1] == '\n');

    size_t le = *end_io;
    while (le < limit && (src[le] == ' ' || src[le] == '\t'))
        le++;
    bool crlf = (le + 1 < limit && src[le] == '\r' && src[le + 1] == '\n');
    bool lf = (le < limit && src[le] == '\n');
    bool eol = crlf || lf || (le == len);

    if (bol && eol) {
        if (crlf) le += 2;
        else if (lf) le += 1;
        if (ls >= 2 && src[ls - 1] == '\n' && src[ls - 2] == '\n' &&
            le < limit && src[le] == '\n')
            le += 1;
        *start_io = ls;
        *end_io = le;
        return;
    }

    if (!bol && eol) *start_io = ls;
    else if (le > *end_io) *end_io = le;
}

static void ux_cmd_cfg_splice(
        const char *src,
        size_t len,
        const struct ux_cmd_cfg_span *spans,
        size_t n_spans,
        struct str kb_no_nl,
        struct strbuf *out)
{
    strbuf_clear(out);

    if (!n_spans) {
        if (len) strbuf_append(out, make_str(src, len));
        if (kb_no_nl.len) {
            if (out->len && out->str[out->len - 1] != '\n')
                strbuf_push(out, '\n');
            strbuf_append(out, kb_no_nl);
            strbuf_push(out, '\n');
        }
        return;
    }

    size_t cursor = 0;
    for (size_t i = 0; i < n_spans; ++i) {
        size_t s = spans[i].start;
        size_t e = spans[i].end;
        if (i == 0 && kb_no_nl.len) {
            if (s > cursor) strbuf_append(out, make_str(src + cursor, s - cursor));
            strbuf_append(out, kb_no_nl);
            cursor = e;
            continue;
        }

        size_t limit = (i + 1 < n_spans) ? spans[i + 1].start : len;
        ux_cmd_cfg_adjust_removed_span(src, len, cursor, &s, &e, limit);
        if (s > cursor) strbuf_append(out, make_str(src + cursor, s - cursor));
        cursor = e;
    }

    if (len > cursor) strbuf_append(out, make_str(src + cursor, len - cursor));
    if (kb_no_nl.len && out->len && out->str[out->len - 1] != '\n')
        strbuf_push(out, '\n');
}

static bool ux_cmd_cfg_write_all(int fd, const char *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            err_errno("unable to write config tmp file");
            return false;
        }
        off += (size_t) n;
    }
    return true;
}

static bool ux_cmd_cfg_ensure_parent(struct str path_str)
{
    struct str parent = path_parent(path_str);
    if (str_empty(parent) || str_eq(parent, str_lit(".")) ||
        str_eq(parent, str_lit("/")) || path_is_dir(parent))
        return true;

    if (!dir_create(parent)) {
        errf_errno("unable to create config directory '%.*s'", str_fmt(parent));
        return false;
    }
    return true;
}

static bool ux_cmd_cfg_commit_buf(const char *path, struct str path_str, const struct strbuf *buf)
{
    int fd = file_create_tmp(path_str, buf->len);
    if (fd < 0) return false;

    bool ok = ux_cmd_cfg_write_all(fd, buf->str, buf->len);
    if (close(fd) == -1 && ok) {
        errf_errno("unable to close config tmp file for '%s'", path);
        ok = false;
    }
    if (!ok || !file_tmp_commit(path_str)) {
        file_tmp_unlink(path_str);
        return false;
    }
    return true;
}

bool ux_cmd_config_save(const char *path)
{
    assert(ux_cmd.init);

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!path) {
        if (!ux_cmd_config_path(&resolved)) return false;
        path = strbuf_cstr(&resolved);
    }
    if (!path[0]) {
        err("invalid config path");
        return false;
    }

    struct str path_str = make_str_cstr(path);
    if (!ux_cmd_cfg_ensure_parent(path_str)) return false;

    locus_cleanup(strbuf_free) struct strbuf kb_buf = {0};
    if (!ux_cmd_config_save_mem(&kb_buf)) return false;

    struct str kb_no_nl = strbuf_str(&kb_buf);
    if (kb_no_nl.len && kb_no_nl.str[kb_no_nl.len - 1] == '\n')
        kb_no_nl = str_drop_tail(kb_no_nl, 1);

    locus_cleanup(strbuf_free) struct strbuf final_buf = {0};
    struct file_info finfo = {0};
    if (!file_stat(path_str, &finfo))
        return ux_cmd_cfg_commit_buf(path, path_str, &kb_buf);

    if (!finfo.is_file) {
        errf("config path is not a regular file: '%s'", path);
        return false;
    }

    struct mfile mf = {0};
    if (!mfile_open_opt(path_str, true, &mf)) return false;

    locus_cleanup(arr_cleanup) ux_cmd_cfg_span_arr spans = {0};
    bool scan_ok = ux_cmd_cfg_scan_spans(path, mf.ptr, mf.len, &spans);
    if (scan_ok)
        ux_cmd_cfg_splice(mf.ptr, mf.len, spans.v, spans.len, kb_no_nl, &final_buf);
    mfile_close(&mf);
    if (!scan_ok) return false;

    return ux_cmd_cfg_commit_buf(path, path_str, &final_buf);
}
