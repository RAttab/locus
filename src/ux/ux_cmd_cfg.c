/* ux_cmd_cfg.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// pending overrides
// -----------------------------------------------------------------------------

struct ux_cmd_pending
{
    struct strbuf name;
    bool bound;
    struct ui_shortcut sc;
};

static arr(struct ux_cmd_pending) ux_cmd_pending_list = {0};

static size_t ux_cmd_cfg_find_pending(struct str name)
{
    for (size_t i = 0; i < ux_cmd_pending_list.len; ++i) {
        if (str_eq(name, strbuf_str(&ux_cmd_pending_list.v[i].name)))
            return i;
    }
    return ux_cmd_pending_list.len;
}

static void ux_cmd_cfg_set_pending(struct str name, bool bound, struct ui_shortcut sc)
{
    assert(name.len && name.len < ux_cmd_str_max && !str_has_char(name, '\0'));

    sc = bound ? ui_shortcut_norm(sc) : ui_shortcut_nil();
    size_t ix = ux_cmd_cfg_find_pending(name);
    if (ix < ux_cmd_pending_list.len) {
        ux_cmd_pending_list.v[ix].bound = bound;
        ux_cmd_pending_list.v[ix].sc = sc;
        return;
    }

    struct ux_cmd_pending *slot = arr_add(&ux_cmd_pending_list);
    slot->name = strbuf_from(name);
    slot->bound = bound;
    slot->sc = sc;
}

static void ux_cmd_cfg_clear_pending(void)
{
    for (size_t i = 0; i < ux_cmd_pending_list.len; ++i)
        strbuf_free(&ux_cmd_pending_list.v[i].name);
    arr_free(&ux_cmd_pending_list);
}

static void ux_cmd_cfg_apply_pending(struct ux_cmd_info *info)
{
    if (!info || !ux_cmd_pending_list.len) return;

    struct str name = make_str_cstr_n(info->name, ux_cmd_str_max);
    size_t ix = ux_cmd_cfg_find_pending(name);
    if (ix >= ux_cmd_pending_list.len) return;

    bool bound = ux_cmd_pending_list.v[ix].bound;
    struct ui_shortcut sc = ux_cmd_pending_list.v[ix].sc;
    strbuf_free(&ux_cmd_pending_list.v[ix].name);
    arr_erase(&ux_cmd_pending_list, ix);

    if (!ux_cmd_is_mutable(info)) {
        ux_log(st_warn, "cannot %s fixed or hint command '%s'",
                bound ? "bind" : "unbind", info->name);
        return;
    }

    (void) ux_cmd_set_shortcut(info, bound ? ui_shortcut_norm(sc) : ui_shortcut_nil());
}


// -----------------------------------------------------------------------------
// entry codec
// -----------------------------------------------------------------------------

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

    struct str key_str = ui_shortcut_key_str(sc.key);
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

        enum ev_mods bit = ui_shortcut_mod_bit(tok);
        if (bit != ev_mods_nil) {
            if (mods & bit) {
                ux_log(st_warn, "duplicate modifier '%.*s' for '%.*s'",
                        str_fmt_n(tok, 32), str_fmt_n(name, 64));
                return reader_skip_rest(in) && reader_close(in);
            }
            mods |= bit;
            continue;
        }

        if (str_eq(tok, str_lit(" "))) {
            key = ev_key_space;
        }
        else if (!ui_shortcut_parse_key(tok, &key)) {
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

static bool ux_cmd_cfg_read_name(
        struct reader *in, const char *op, struct strbuf *name_out, bool *valid_out)
{
    *valid_out = false;
    strbuf_clear(name_out);

    if (!reader_more(in)) {
        ux_log(st_warn, "empty (%s) entry in keybindings", op);
        return reader_close(in);
    }

    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str name = {0};
    if (!reader_sym_or_str(in, &name, &scratch)) return false;

    if (!name.len || name.len >= ux_cmd_str_max || str_has_char(name, '\0')) {
        ux_log(st_warn, "invalid command name in (%s)", op);
        return reader_skip_rest(in) && reader_close(in);
    }

    strbuf_set(name_out, name);
    *valid_out = true;
    return true;
}

static bool ux_cmd_cfg_read_bind(struct reader *in, ux_cmd_cfg_entry_arr *out)
{
    locus_cleanup(strbuf_free) struct strbuf name = {0};
    bool has_name = false;
    if (!ux_cmd_cfg_read_name(in, "bind", &name, &has_name)) return false;
    if (!has_name) return true;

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
    locus_cleanup(strbuf_free) struct strbuf name = {0};
    bool has_name = false;
    if (!ux_cmd_cfg_read_name(in, "unbind", &name, &has_name)) return false;
    if (!has_name) return true;

    if (reader_more(in)) {
        struct str name_str = strbuf_str(&name);
        ux_log(st_warn, "unexpected arguments in (unbind '%.*s')", str_fmt_n(name_str, 64));
        return reader_skip_rest(in) && reader_close(in);
    }

    if (!reader_close(in)) return false;

    struct ux_cmd_cfg_entry *slot = arr_add(out);
    slot->name = name;
    name = (struct strbuf) {0};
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

static void ux_cmd_cfg_apply_one(const struct ux_cmd_cfg_entry *e)
{
    struct str name = strbuf_str(&e->name);
    ux_cmd_t id = ux_cmd_find(name);
    if (!id) {
        ux_cmd_cfg_set_pending(name, e->bound, e->sc);
        return;
    }

    const struct ux_cmd_info *info = ux_cmd_info(id);
    assert(info);
    if (!ux_cmd_is_mutable(info)) {
        ux_log(st_warn, "cannot %s fixed or hint command '%s'",
                e->bound ? "bind" : "unbind", info->name);
        return;
    }

    if (e->bound) (void) ux_cmd_bind(id, e->sc);
    else (void) ux_cmd_unbind(id);
}

static void ux_cmd_cfg_apply_entries(const ux_cmd_cfg_entry_arr *entries)
{
    for (size_t i = 0; i < entries->len; ++i)
        ux_cmd_cfg_apply_one(&entries->v[i]);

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

static bool ux_cmd_cfg_resolve_path(const char **path_io, struct strbuf *resolved)
{
    if (!*path_io) {
        if (!ux_cmd_config_path(resolved)) return false;
        *path_io = strbuf_cstr(resolved);
    }
    if (!(*path_io)[0]) {
        err("invalid config path");
        return false;
    }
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
    if (!ux_cmd_cfg_resolve_path(&path, &resolved)) return false;

    struct str path_str = make_str_cstr(path);
    struct file_info finfo = {0};
    if (!file_stat(path_str, &finfo)) {
        if (errno == ENOENT) return true;
        errf_errno("unable to stat config file '%s'", path);
        return false;
    }
    if (!finfo.is_file) {
        errf("config path is not a regular file: '%s'", path);
        return false;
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

static struct writer *ux_cmd_cfg_ensure_writer(
        struct config *cfg, struct writer **w_io, struct strbuf *out)
{
    if (!*w_io) {
        *w_io = config_write_mem(cfg, out);
        if (*w_io) writer_open_form(*w_io, "keybindings");
    }
    return *w_io;
}

bool ux_cmd_config_save_mem(struct strbuf *out)
{
    assert(ux_cmd.init && out);
    strbuf_clear(out);

    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = nullptr;

    for (size_t i = 1; i < ux_cmd.cmds.len; ++i) {
        const struct ux_cmd_info *info = &ux_cmd.cmds.v[i];
        if (!info->custom || !ux_cmd_is_mutable(info)) continue;
        if (!ux_cmd_cfg_ensure_writer(&cfg, &w, out)) return false;

        bool bound = !ui_shortcut_is_nil(info->shortcut);
        ux_cmd_cfg_write_entry(
                w, make_str_cstr_n(info->name, ux_cmd_str_max), bound, info->shortcut);
    }

    for (size_t i = 0; i < ux_cmd_pending_list.len; ++i) {
        if (!ux_cmd_cfg_ensure_writer(&cfg, &w, out)) return false;

        const struct ux_cmd_pending *p = &ux_cmd_pending_list.v[i];
        ux_cmd_cfg_write_entry(w, strbuf_str(&p->name), p->bound, p->sc);
    }

    if (!w) return true;
    writer_close(w);
    return config_commit(&cfg);
}

static bool ux_cmd_cfg_close_top_form(struct tokenizer *tok, bool *is_kb_out)
{
    *is_kb_out = false;

    struct token head = {0};
    token_next(tok, &head);
    if (!token_ok(tok)) return false;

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
        const char *src, size_t len, size_t cursor, const struct strbuf *out,
        size_t *start_io, size_t *end_io, size_t limit)
{
    size_t ls = *start_io;
    while (ls > cursor && (src[ls - 1] == ' ' || src[ls - 1] == '\t'))
        ls--;
    bool bol = (ls == 0 || src[ls - 1] == '\n' ||
            (ls == cursor && (!out->len || out->str[out->len - 1] == '\n')));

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
        ux_cmd_cfg_adjust_removed_span(src, len, cursor, out, &s, &e, limit);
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
    if (!ux_cmd_cfg_resolve_path(&path, &resolved)) return false;

    struct str path_str = make_str_cstr(path);
    if (!ux_cmd_cfg_ensure_parent(path_str)) return false;

    locus_cleanup(strbuf_free) struct strbuf kb_buf = {0};
    if (!ux_cmd_config_save_mem(&kb_buf)) return false;

    struct str kb_no_nl = strbuf_str(&kb_buf);
    if (kb_no_nl.len && kb_no_nl.str[kb_no_nl.len - 1] == '\n')
        kb_no_nl = str_drop_tail(kb_no_nl, 1);

    locus_cleanup(strbuf_free) struct strbuf final_buf = {0};
    struct file_info finfo = {0};
    if (!file_stat(path_str, &finfo)) {
        if (errno == ENOENT) return ux_cmd_cfg_commit_buf(path, path_str, &kb_buf);
        errf_errno("unable to stat config file '%s'", path);
        return false;
    }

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
