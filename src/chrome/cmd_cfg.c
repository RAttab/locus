/* cmd_cfg.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// pending overrides
// -----------------------------------------------------------------------------

struct chrome_cmd_cfg_entry
{
    struct strbuf name;
    bool bound;
    struct ui_shortcut sc;
};

typedef arr(struct chrome_cmd_cfg_entry) chrome_cmd_cfg_entry_arr;

static struct
{
    bool ready;
    uint32_t epoch;
    chrome_cmd_cfg_entry_arr pending;
} chrome_cmd_cfg = {0};

static void chrome_cmd_cfg_entries_free(chrome_cmd_cfg_entry_arr *entries)
{
    for (size_t i = 0; i < entries->len; ++i)
        strbuf_free(&entries->v[i].name);
    arr_free(entries);
}

static void chrome_cmd_cfg_sync_epoch(void)
{
    if (chrome_cmd_cfg.ready && chrome_cmd_cfg.epoch != ui_cmd_epoch())
        chrome_cmd_close();
}

static size_t chrome_cmd_cfg_find_pending(struct str name)
{
    for (size_t i = 0; i < chrome_cmd_cfg.pending.len; ++i) {
        if (str_eq(name, strbuf_str(&chrome_cmd_cfg.pending.v[i].name)))
            return i;
    }
    return chrome_cmd_cfg.pending.len;
}

static void chrome_cmd_cfg_set_pending(struct str name, bool bound, struct ui_shortcut sc)
{
    assert(name.len && name.len < ui_cmd_str_max && !str_has_char(name, '\0'));

    sc = bound ? ui_shortcut_norm(sc) : ui_shortcut_nil();
    size_t ix = chrome_cmd_cfg_find_pending(name);
    if (ix < chrome_cmd_cfg.pending.len) {
        chrome_cmd_cfg.pending.v[ix].bound = bound;
        chrome_cmd_cfg.pending.v[ix].sc = sc;
        return;
    }

    struct chrome_cmd_cfg_entry *slot = arr_add(&chrome_cmd_cfg.pending);
    slot->name = strbuf_from(name);
    slot->bound = bound;
    slot->sc = sc;
}

static void chrome_cmd_cfg_log_conflict(const struct ui_cmd_info *a, const struct ui_cmd_info *b)
{
    assert(a && b);
    struct ui_shortcut_str sc_str = ui_shortcut_fmt(a->shortcut);
    chrome_log(st_warn, "shortcut conflict (%s): '%s' and '%s'",
            sc_str.data, strbuf_cstr(&a->name), strbuf_cstr(&b->name));
}

static void chrome_cmd_cfg_apply_binding(
        ui_cmd_t id, bool bound, struct ui_shortcut sc, bool log_conflict)
{
    const struct ui_cmd_info *info = ui_cmd_info(id);
    assert(info);

    if (!ui_cmd_is_mutable(info)) {
        chrome_log(st_warn, "cannot %s fixed or hint command '%s'",
                bound ? "bind" : "unbind", strbuf_cstr(&info->name));
        return;
    }

    if (!bound) {
        (void) ui_cmd_unbind(id);
        return;
    }

    if (ui_cmd_bind(id, sc) && log_conflict) {
        ui_cmd_t other = ui_cmd_nil;
        if (ui_cmd_check_conflict(id, info->shortcut, &other) == ui_cmd_conflict_same)
            chrome_cmd_cfg_log_conflict(info, ui_cmd_info(other));
    }
}

static void chrome_cmd_cfg_apply_pending(ui_cmd_t id)
{
    const struct ui_cmd_info *info = ui_cmd_info(id);
    if (!info || !chrome_cmd_cfg.pending.len) return;

    size_t ix = chrome_cmd_cfg_find_pending(strbuf_str(&info->name));
    if (ix >= chrome_cmd_cfg.pending.len) return;

    bool bound = chrome_cmd_cfg.pending.v[ix].bound;
    struct ui_shortcut sc = chrome_cmd_cfg.pending.v[ix].sc;
    strbuf_free(&chrome_cmd_cfg.pending.v[ix].name);
    arr_erase(&chrome_cmd_cfg.pending, ix);

    chrome_cmd_cfg_apply_binding(id, bound, sc, true);
}

void chrome_cmd_init(void)
{
    chrome_cmd_close();
    if (ui_cmd_gen() != 1 || ui_cmd_count() != 0 || ui_scope_count() != 1) {
        ui_scope_init();
        ui_cmd_init();
    }
    else {
        ui_cmd_reset_scopes();
    }

    chrome_cmd_cfg.ready = true;
    chrome_cmd_cfg.epoch = ui_cmd_epoch();

    for (size_t i = 2; i < chrome_scope_builtin_len; ++i) {
        ui_scope_t id = ui_scope_add(chrome_builtin_scopes[i]);
        assert(id == (ui_scope_t) i);
    }

    for (size_t i = 1; i < chrome_cmd_builtin_len; ++i) {
        ui_cmd_t id = ui_cmd_add(chrome_builtin_cmds[i]);
        assert(id == (ui_cmd_t) i);
    }
}

void chrome_cmd_close(void)
{
    chrome_cmd_cfg_entries_free(&chrome_cmd_cfg.pending);
    chrome_cmd_cfg = (typeof(chrome_cmd_cfg)) {0};
}

ui_cmd_t chrome_cmd_add(struct ui_cmd_spec spec)
{
    chrome_cmd_cfg_sync_epoch();
    assert(chrome_cmd_cfg.ready);

    ui_cmd_t id = ui_cmd_add(spec);
    chrome_cmd_cfg_apply_pending(id);
    return id;
}


// -----------------------------------------------------------------------------
// entry codec
// -----------------------------------------------------------------------------

static void chrome_cmd_cfg_write_entry(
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

static bool chrome_cmd_cfg_chord_tok(
        struct str tok, struct str name, enum ev_mods *mods, uint16_t *key)
{
    if (*key != 0) {
        chrome_log(st_warn, "extra token '%.*s' in bind for '%.*s'",
                str_fmt_n(tok, 32), str_fmt_n(name, 64));
        return false;
    }

    if (str_eq_ci(tok, str_lit("super")) || str_eq_ci(tok, str_lit("meta"))) {
        chrome_log(st_warn, "unsupported modifier '%.*s' for '%.*s'",
                str_fmt_n(tok, 32), str_fmt_n(name, 64));
        return false;
    }

    enum ev_mods bit = ui_shortcut_mod_bit(tok);
    if (bit != ev_mods_nil) {
        if (*mods & bit) {
            chrome_log(st_warn, "duplicate modifier '%.*s' for '%.*s'",
                    str_fmt_n(tok, 32), str_fmt_n(name, 64));
            return false;
        }
        *mods |= bit;
        return true;
    }

    if (str_eq(tok, str_lit(" "))) {
        *key = ev_key_space;
        return true;
    }

    if (!ui_shortcut_parse_key(tok, key)) {
        chrome_log(st_warn, "invalid key '%.*s' for '%.*s'",
                str_fmt_n(tok, 32), str_fmt_n(name, 64));
        return false;
    }
    return true;
}

static bool chrome_cmd_cfg_parse_chord(
        struct reader *in, struct str name, struct ui_shortcut *out, bool *out_valid)
{
    *out = ui_shortcut_nil();
    *out_valid = false;

    enum ev_mods mods = ev_mods_nil;
    uint16_t key = 0;
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};

    while (reader_more(in)) {
        struct str tok = {0};
        if (!reader_sym_or_str(in, &scratch, &tok)) return false;
        if (!chrome_cmd_cfg_chord_tok(tok, name, &mods, &key))
            return reader_skip_rest(in) && reader_close(in);
    }

    if (!reader_close(in)) return false;
    if (!key) {
        chrome_log(st_warn, "missing key in bind for '%.*s'", str_fmt_n(name, 64));
        return true;
    }

    *out = ui_shortcut_norm(make_ui_shortcut(key, mods));
    if (ui_shortcut_is_nil(*out)) {
        chrome_log(st_warn, "empty shortcut in bind for '%.*s'", str_fmt_n(name, 64));
        return true;
    }

    *out_valid = true;
    return true;
}

static bool chrome_cmd_cfg_read_name(
        struct reader *in, const char *op, struct strbuf *name_out, bool *valid_out)
{
    *valid_out = false;
    strbuf_clear(name_out);

    if (!reader_more(in)) {
        chrome_log(st_warn, "empty (%s) entry in keybindings", op);
        return reader_close(in);
    }

    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str name = {0};
    if (!reader_sym_or_str(in, &scratch, &name)) return false;

    if (!name.len || name.len >= ui_cmd_str_max || str_has_char(name, '\0')) {
        chrome_log(st_warn, "invalid command name in (%s)", op);
        return reader_skip_rest(in) && reader_close(in);
    }

    strbuf_set(name_out, name);
    *valid_out = true;
    return true;
}

static void chrome_cmd_cfg_push_entry(
        chrome_cmd_cfg_entry_arr *out, struct strbuf *name, bool bound, struct ui_shortcut sc)
{
    struct chrome_cmd_cfg_entry *slot = arr_add(out);
    slot->name = *name;
    *name = (struct strbuf) {0};
    slot->bound = bound;
    slot->sc = sc;
}

static bool chrome_cmd_cfg_read_bind(struct reader *in, chrome_cmd_cfg_entry_arr *out)
{
    locus_cleanup(strbuf_free) struct strbuf name = {0};
    bool has_name = false;
    if (!chrome_cmd_cfg_read_name(in, "bind", &name, &has_name)) return false;
    if (!has_name) return true;

    struct ui_shortcut sc = {0};
    bool valid = false;
    if (!chrome_cmd_cfg_parse_chord(in, strbuf_str(&name), &sc, &valid))
        return false;

    if (valid) chrome_cmd_cfg_push_entry(out, &name, true, sc);
    return true;
}

static bool chrome_cmd_cfg_read_unbind(struct reader *in, chrome_cmd_cfg_entry_arr *out)
{
    locus_cleanup(strbuf_free) struct strbuf name = {0};
    bool has_name = false;
    if (!chrome_cmd_cfg_read_name(in, "unbind", &name, &has_name)) return false;
    if (!has_name) return true;

    if (reader_more(in)) {
        struct str name_str = strbuf_str(&name);
        chrome_log(st_warn, "unexpected arguments in (unbind '%.*s')", str_fmt_n(name_str, 64));
        return reader_skip_rest(in) && reader_close(in);
    }

    if (!reader_close(in)) return false;

    chrome_cmd_cfg_push_entry(out, &name, false, ui_shortcut_nil());
    return true;
}

static bool chrome_cmd_cfg_read_keybindings(struct reader *in, chrome_cmd_cfg_entry_arr *out)
{
    struct str op = {0};
    while (reader_next_form(in, &op)) {
        if (str_eq(op, str_lit("bind"))) {
            if (!chrome_cmd_cfg_read_bind(in, out)) return false;
        }
        else if (str_eq(op, str_lit("unbind"))) {
            if (!chrome_cmd_cfg_read_unbind(in, out)) return false;
        }
        else {
            chrome_log(st_warn, "unknown keybindings entry '%.*s'", str_fmt_n(op, 64));
            if (!reader_skip_rest(in) || !reader_close(in)) return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static void chrome_cmd_cfg_apply_entries(const chrome_cmd_cfg_entry_arr *entries)
{
    for (size_t i = 0; i < entries->len; ++i) {
        const struct chrome_cmd_cfg_entry *e = &entries->v[i];
        struct str name = strbuf_str(&e->name);
        ui_cmd_t id = ui_cmd_find(name);
        if (!id) chrome_cmd_cfg_set_pending(name, e->bound, e->sc);
        else chrome_cmd_cfg_apply_binding(id, e->bound, e->sc, false);
    }

    locus_cleanup(arr_cleanup) ui_cmd_conflict_arr conflicts = {0};
    ui_cmd_list_conflicts(&conflicts, false);
    for (size_t i = 0; i < conflicts.len; ++i)
        chrome_cmd_cfg_log_conflict(ui_cmd_info(conflicts.v[i].a), ui_cmd_info(conflicts.v[i].b));
}

static bool chrome_cmd_cfg_load_reader(struct reader *in)
{
    locus_cleanup(chrome_cmd_cfg_entries_free) chrome_cmd_cfg_entry_arr entries = {0};
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("keybindings"))) {
            if (!chrome_cmd_cfg_read_keybindings(in, &entries)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    chrome_cmd_cfg_apply_entries(&entries);
    return true;
}

static bool chrome_cmd_cfg_resolve_path(const char **path_io, struct strbuf *resolved)
{
    struct str path = *path_io ? make_str_cstr(*path_io) : str_nil();
    if (!config_resolve_path(&path, resolved)) return false;
    if (!*path_io) *path_io = strbuf_cstr(resolved);
    return true;
}

bool chrome_cmd_config_path(struct strbuf *out)
{
    return config_locus_path(out);
}

bool chrome_cmd_config_load_mem(const char *name, const char *src, size_t len)
{
    chrome_cmd_cfg_sync_epoch();
    assert(chrome_cmd_cfg.ready);
    if (!len) return true;
    assert(src);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(&cfg, name, src, len);
    if (!in) return false;

    return chrome_cmd_cfg_load_reader(in);
}

bool chrome_cmd_config_load(const char *path)
{
    chrome_cmd_cfg_sync_epoch();
    assert(chrome_cmd_cfg.ready);

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!chrome_cmd_cfg_resolve_path(&path, &resolved)) return false;

    bool exists = false;
    if (!file_stat_regular(make_str_cstr(path), &exists)) return false;
    if (!exists) return true;

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, path);
    if (!in) return false;

    return chrome_cmd_cfg_load_reader(in);
}


// -----------------------------------------------------------------------------
// save (span-preserving atomic rewrite)
// -----------------------------------------------------------------------------

static struct writer *chrome_cmd_cfg_ensure_writer(
        struct config *cfg, struct writer **w_io, struct strbuf *out)
{
    if (!*w_io) {
        *w_io = config_write_mem(cfg, out);
        if (*w_io) writer_open_form(*w_io, "keybindings");
    }
    return *w_io;
}

bool chrome_cmd_config_save_mem(struct strbuf *out)
{
    chrome_cmd_cfg_sync_epoch();
    assert(chrome_cmd_cfg.ready && out);
    strbuf_clear(out);

    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = nullptr;

    size_t n = ui_cmd_count();
    for (size_t i = 0; i < n; ++i) {
        const struct ui_cmd_info *info = ui_cmd_info(ui_cmd_at(i));
        if (!info || !info->custom || !ui_cmd_is_mutable(info)) continue;
        if (!chrome_cmd_cfg_ensure_writer(&cfg, &w, out)) return false;

        bool bound = !ui_shortcut_is_nil(info->shortcut);
        chrome_cmd_cfg_write_entry(w, strbuf_str(&info->name), bound, info->shortcut);
    }

    for (size_t i = 0; i < chrome_cmd_cfg.pending.len; ++i) {
        if (!chrome_cmd_cfg_ensure_writer(&cfg, &w, out)) return false;

        const struct chrome_cmd_cfg_entry *p = &chrome_cmd_cfg.pending.v[i];
        chrome_cmd_cfg_write_entry(w, strbuf_str(&p->name), p->bound, p->sc);
    }

    if (!w) return true;
    writer_close(w);
    return config_commit(&cfg);
}

bool chrome_cmd_config_save(const char *path)
{
    chrome_cmd_cfg_sync_epoch();
    assert(chrome_cmd_cfg.ready);

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!chrome_cmd_cfg_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf kb_buf = {0};
    if (!chrome_cmd_config_save_mem(&kb_buf)) return false;

    return config_splice_form(make_str_cstr(path), str_lit("keybindings"), strbuf_str(&kb_buf));
}
