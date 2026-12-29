/* config.c
   Rémi Attab (remi.attab@gmail.com), 02 Jan 2022
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// reader
// -----------------------------------------------------------------------------

extern inline bool reader_ok(const struct reader *);

enum token_type reader_peek(struct reader *in)
{
    if (!reader_ok(in)) return token_nil;

    struct token token = {0};
    struct tokenizer copy = in->tok;
    token_next(&copy, &token);
    if (!copy.ok) in->tok.ok = false;
    return token.type;
}

bool reader_peek_close(struct reader *in)
{
    return reader_peek(in) == token_close;
}

bool reader_peek_eof(struct reader *in)
{
    return reader_peek(in) == token_nil && reader_ok(in);
}

bool reader_open(struct reader *in)
{
    if (!reader_ok(in)) return false;

    struct token token = {0};
    if (!token_expect(&in->tok, &token, token_open)) return false;

    in->depth++;
    return true;
}

bool reader_close(struct reader *in)
{
    if (!reader_ok(in)) return false;
    assert(in->depth > 0);

    struct token token = {0};
    if (!token_expect(&in->tok, &token, token_close)) return false;

    in->depth--;
    return true;
}

bool reader_try_open(struct reader *in)
{
    if (!reader_ok(in)) return false;
    if (reader_peek(in) != token_open) return false;
    return reader_open(in);
}

bool reader_try_close(struct reader *in)
{
    if (!reader_ok(in)) return false;
    if (!in->depth || reader_peek(in) != token_close) return false;
    return reader_close(in);
}

bool reader_more(struct reader *in)
{
    if (!reader_ok(in)) return false;

    enum token_type type = reader_peek(in);
    if (!reader_ok(in)) return false;

    if (in->depth > 0) {
        if (type == token_close) return false;
        if (type == token_nil) {
            reader_err(in, "unexpected eof");
            return false;
        }
        return true;
    }

    if (type == token_nil) return false;
    if (type == token_close) {
        reader_err(in, "unexpected ')'");
        return false;
    }
    return true;
}

bool reader_next_form(struct reader *in, struct str *key)
{
    return reader_more(in) && reader_open(in) && reader_sym(in, key);
}

static bool config_skip_form(struct tokenizer *tok, size_t depth)
{
    while (depth > 0) {
        struct token t = {0};
        token_next(tok, &t);
        if (!token_ok(tok)) return false;
        if (t.type == token_nil) {
            token_err(tok, "unexpected eof");
            return false;
        }
        if (t.type == token_open) depth++;
        else if (t.type == token_close) depth--;
    }
    return true;
}

bool reader_skip(struct reader *in)
{
    if (!reader_ok(in)) return false;

    struct token t = {0};
    token_next(&in->tok, &t);
    if (!reader_ok(in)) return false;

    if (t.type == token_nil) {
        reader_err(in, "unexpected eof");
        return false;
    }
    if (t.type == token_close) {
        reader_err(in, "unexpected ')'");
        return false;
    }
    if (t.type != token_open) return true;
    return config_skip_form(&in->tok, 1);
}

bool reader_skip_rest(struct reader *in)
{
    while (reader_more(in)) {
        if (!reader_skip(in)) return false;
    }
    return reader_ok(in);
}

bool reader_i64(struct reader *in, int64_t *out)
{
    if (!reader_ok(in)) return false;

    struct token t = {0};
    if (!token_expect(&in->tok, &t, token_number)) return false;

    if (!(t.flags & token_flag_neg) && t.value.u > (uint64_t) INT64_MAX) {
        reader_err(in, "signed 64-bit integer overflow");
        return false;
    }

    *out = (t.flags & token_flag_neg) ? t.value.i : (int64_t) t.value.u;
    return true;
}

bool reader_u64(struct reader *in, uint64_t *out)
{
    if (!reader_ok(in)) return false;

    struct token t = {0};
    if (!token_expect(&in->tok, &t, token_number)) return false;

    if (t.flags & token_flag_neg) {
        reader_err(in, "expected unsigned integer");
        return false;
    }

    *out = t.value.u;
    return true;
}

bool reader_f64(struct reader *in, double *out)
{
    if (!reader_ok(in)) return false;

    struct token t = {0};
    token_next(&in->tok, &t);
    if (!reader_ok(in)) return false;

    if (t.type == token_float) {
        *out = t.value.f;
        return true;
    }
    if (t.type == token_number) {
        *out = (t.flags & token_flag_neg) ? (double) t.value.i : (double) t.value.u;
        return true;
    }

    token_errf(&in->tok, "unexpected token: %s != float", token_type_str(t.type));
    return false;
}

bool reader_bool(struct reader *in, bool *out)
{
    if (!reader_ok(in)) return false;

    struct str sym = {0};
    if (!reader_sym(in, &sym)) return false;

    if (str_eq(sym, str_lit("true")))  { *out = true;  return true; }
    if (str_eq(sym, str_lit("false"))) { *out = false; return true; }

    reader_errf(in, "expected bool, got '%.*s'", str_fmt_n(sym, 64));
    return false;
}

bool reader_sym(struct reader *in, struct str *out)
{
    if (!reader_ok(in)) return false;

    struct token t = {0};
    if (!token_expect(&in->tok, &t, token_symbol)) return false;

    *out = t.value.s;
    return true;
}

bool reader_str(struct reader *in, struct strbuf *out)
{
    strbuf_clear(out);
    if (!reader_ok(in)) return false;

    struct token t = {0};
    if (!token_expect(&in->tok, &t, token_string)) return false;

    token_str(&t, out);
    return true;
}

static bool reader_str_token_view(
        struct reader *in, enum token_type exp, struct strbuf *scratch, struct str *out)
{
    if (!reader_ok(in)) return false;

    struct token t = {0};
    if (!token_expect(&in->tok, &t, exp)) return false;

    if (!(t.flags & token_flag_escaped)) {
        *out = t.value.s;
        return true;
    }

    token_unescape(t.value.s, scratch);
    *out = strbuf_str(scratch);
    return true;
}

bool reader_str_view(struct reader *in, struct strbuf *scratch, struct str *out)
{
    return reader_str_token_view(in, token_string, scratch, out);
}

bool reader_sym_or_str(struct reader *in, struct strbuf *scratch, struct str *out)
{
    if (!reader_ok(in)) return false;
    if (reader_peek(in) == token_string)
        return reader_str_view(in, scratch, out);
    return reader_sym(in, out);
}

bool reader_rgba(struct reader *in, struct rgba *out)
{
    assert(out);
    if (!reader_ok(in)) return false;

    struct token t = {0};
    if (!token_expect(&in->tok, &t, token_color)) return false;

    *out = t.value.rgba;
    return true;
}

bool reader_rgba_compat(struct reader *in, struct rgba *out)
{
    assert(out);
    if (!reader_ok(in)) return false;

    struct token t = {0};
    token_next(&in->tok, &t);
    if (!reader_ok(in)) return false;

    if (t.type == token_color) {
        *out = t.value.rgba;
        return true;
    }
    if (t.type == token_string) {
        if ((t.flags & token_flag_escaped) || !rgba_parse_hex(t.value.s, out)) {
            reader_err(in, "invalid color string");
            return false;
        }
        return true;
    }

    token_errf(&in->tok, "unexpected token: %s != color", token_type_str(t.type));
    return false;
}

bool reader_bytes(struct reader *in, u8_arr *out)
{
    assert(out);
    arr_clear(out);
    if (!reader_ok(in)) return false;

    struct token t = {0};
    if (!token_expect(&in->tok, &t, token_bytes)) return false;

    if (!b64_decode(t.value.s, out)) {
        reader_err(in, "invalid base64 bytes literal");
        return false;
    }
    return true;
}

bool reader_bytes_compat(struct reader *in, u8_arr *out)
{
    assert(out);
    arr_clear(out);
    if (!reader_ok(in)) return false;

    struct token t = {0};
    token_next(&in->tok, &t);
    if (!reader_ok(in)) return false;

    if (t.type == token_bytes) {
        if (!b64_decode(t.value.s, out)) {
            reader_err(in, "invalid base64 bytes literal");
            return false;
        }
        return true;
    }
    if (t.type == token_string) {
        bool ok = false;
        if (!(t.flags & token_flag_escaped)) {
            ok = b64_decode(t.value.s, out);
        }
        else {
            locus_cleanup(strbuf_free) struct strbuf tmp = {0};
            token_unescape(t.value.s, &tmp);
            ok = b64_decode(strbuf_str(&tmp), out);
        }
        if (!ok) {
            reader_err(in, "invalid base64 string");
            return false;
        }
        return true;
    }

    token_errf(&in->tok, "unexpected token: %s != bytes", token_type_str(t.type));
    return false;
}

bool reader_path(struct reader *in, struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);
    if (!reader_ok(in)) return false;

    struct token t = {0};
    if (!token_expect(&in->tok, &t, token_path)) return false;

    token_str(&t, out);
    return true;
}

bool reader_path_view(struct reader *in, struct strbuf *scratch, struct str *out)
{
    assert(scratch && out);
    return reader_str_token_view(in, token_path, scratch, out);
}

bool reader_path_compat(struct reader *in, struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);
    if (!reader_ok(in)) return false;

    struct token t = {0};
    token_next(&in->tok, &t);
    if (!reader_ok(in)) return false;

    if (t.type == token_path) {
        token_str(&t, out);
        return true;
    }
    if (t.type == token_string) {
        token_str(&t, out);
        for (size_t i = 0; i < out->len; ++i) {
            if (unlikely((unsigned char) out->str[i] < 0x20)) {
                strbuf_clear(out);
                reader_err(in, "invalid control char in path");
                return false;
            }
        }
        return true;
    }

    token_errf(&in->tok, "unexpected token: %s != path", token_type_str(t.type));
    return false;
}

bool reader_expect_str(struct reader *in, struct str key)
{
    if (!reader_ok(in)) return false;

    struct str sym = {0};
    if (!reader_sym(in, &sym)) return false;
    if (likely(str_eq(sym, key))) return true;

    reader_errf(in, "unexpected field key '%.*s' (expected '%.*s')",
            str_fmt_n(sym, 64), str_fmt_n(key, 64));
    return false;
}

bool reader_expect(struct reader *in, const char *key)
{
    return reader_expect_str(in, make_str_cstr(key));
}

bool reader_table_find(
        struct str key, const struct reader_table *table, size_t len, uint64_t *out)
{
    for (size_t i = 0; i < len; ++i) {
        if (str_eq(key, table[i].key)) {
            *out = table[i].value;
            return true;
        }
    }
    return false;
}

bool reader_table(
        struct reader *in, const struct reader_table *table, size_t len, uint64_t *out)
{
    if (!reader_ok(in)) return false;

    struct str sym = {0};
    if (!reader_sym(in, &sym)) return false;
    if (reader_table_find(sym, table, len, out)) return true;

    reader_errf(in, "symbol '%.*s' not in table", str_fmt_n(sym, 64));
    return false;
}

void reader_err(struct reader *in, const char *msg)
{
    token_err(&in->tok, msg);
}

void reader_errf(struct reader *in, const char *fmt, ...)
{
    in->tok.ok = false;
    if (!in->tok.err.fn) return;

    char msg[256] = {0};
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    in->tok.err.fn(in->tok.err.ctx, &in->tok, msg);
}


// -----------------------------------------------------------------------------
// writer
// -----------------------------------------------------------------------------

extern inline bool writer_ok(const struct writer *);

static bool writer_ensure(struct writer *out, size_t len)
{
    if (!out->ok) return false;

    size_t avail = (size_t) (out->end - out->it);
    if (likely(len <= avail)) return true;

    const size_t len_old = (size_t) (out->it - out->base);
    size_t len_new = 0;
    if (ckd_add(&len_new, len_old, len)) {
        errf("config writer size overflow: '%zu' + '%zu'", len_old, len);
        out->ok = false;
        return false;
    }

    assert(out->mem);
    out->mem->len = len_old;
    (void) strbuf_grow_tail(out->mem, len);
    out->base = out->mem->str;
    out->it = out->base + len_old;
    out->end = out->base + out->mem->cap - 1;
    return true;
}

static void writer_write(struct writer *out, const char *src, size_t len)
{
    if (!len) return;
    if (!writer_ensure(out, len)) return;
    memcpy(out->it, src, len);
    out->it += len;
}

static void writer_fill(struct writer *out, char val, size_t len)
{
    if (!len) return;
    if (!writer_ensure(out, len)) return;
    memset(out->it, (unsigned char) val, len);
    out->it += len;
}

static void writer_out(struct writer *out, char val)
{
    writer_fill(out, val, 1);
}

static char writer_prev(const struct writer *out)
{
    return out->it == out->base ? 0 : *(out->it - 1);
}

static void writer_space(struct writer *out)
{
    switch (writer_prev(out))
    {
    case '\0': case '\n': case ' ': case '(': { break; }
    default: { writer_out(out, ' '); break; }
    }
}

void writer_line(struct writer *out)
{
    writer_out(out, '\n');
    writer_fill(out, ' ', out->depth * 2);
}

void writer_open(struct writer *out)
{
    writer_space(out);
    writer_out(out, '(');
    out->depth++;
}

void writer_open_nl(struct writer *out)
{
    writer_line(out);
    writer_open(out);
}

void writer_open_form(struct writer *out, const char *key)
{
    if (out->it != out->base) writer_line(out);
    writer_open(out);
    writer_sym_cstr(out, key);
}

void writer_close(struct writer *out)
{
    assert(out->depth > 0);
    writer_out(out, ')');
    out->depth--;
}

void writer_close_nl(struct writer *out)
{
    assert(out->depth > 0);
    out->depth--;
    writer_line(out);
    writer_out(out, ')');
}

void writer_i64(struct writer *out, int64_t val)
{
    char buf[32] = {0};
    int n = snprintf(buf, sizeof(buf), "%ld", val);
    assert(n > 0 && (size_t) n < sizeof(buf));

    writer_space(out);
    writer_write(out, buf, (size_t) n);
}

void writer_u64(struct writer *out, uint64_t val)
{
    char buf[32] = {0};
    int n = snprintf(buf, sizeof(buf), "%lu", val);
    assert(n > 0 && (size_t) n < sizeof(buf));

    writer_space(out);
    writer_write(out, buf, (size_t) n);
}

void writer_hex(struct writer *out, uint64_t val)
{
    char buf[32] = {0};
    int n = snprintf(buf, sizeof(buf), "0x%lx", val);
    assert(n > 0 && (size_t) n < sizeof(buf));

    writer_space(out);
    writer_write(out, buf, (size_t) n);
}

void writer_f64(struct writer *out, double val)
{
    assert(isfinite(val));
    if (val == 0.0) val = 0.0;

    char buf[str_f64_cap] = {0};
    size_t len = str_fmt_f64(val, buf, sizeof(buf));
    assert(len > 0 && len < sizeof(buf));

    // Ensure a decimal point so values always round-trip as token_float.
    if (!memchr(buf, '.', len)) {
        char *exp = memchr(buf, 'e', len);
        if (!exp) exp = memchr(buf, 'E', len);
        if (exp) {
            size_t tail = len - (size_t) (exp - buf);
            assert(len + 2 < sizeof(buf));
            memmove(exp + 2, exp, tail + 1);
            exp[0] = '.';
            exp[1] = '0';
            len += 2;
        }
        else {
            assert(len + 2 < sizeof(buf));
            buf[len++] = '.';
            buf[len++] = '0';
            buf[len] = '\0';
        }
    }

    writer_space(out);
    writer_write(out, buf, len);
}

void writer_bool(struct writer *out, bool val)
{
    writer_space(out);
    if (val) writer_write(out, "true", 4);
    else writer_write(out, "false", 5);
}

void writer_sym(struct writer *out, struct str val)
{
    assert(token_is_symbol(val));
    writer_space(out);
    writer_write(out, val.str, val.len);
}

void writer_sym_cstr(struct writer *out, const char *key)
{
    writer_sym(out, make_str_cstr(key));
}

void writer_str(struct writer *out, struct str val)
{
    writer_space(out);
    writer_out(out, '"');

    for (size_t i = 0; i < val.len; ++i) {
        char c = val.str[i];
        switch (c)
        {
        case '"':  { writer_write(out, "\\\"", 2); break; }
        case '\\': { writer_write(out, "\\\\", 2); break; }
        case '\n': { writer_write(out, "\\n", 2); break; }
        case '\t': { writer_write(out, "\\t", 2); break; }
        case '\r': { writer_write(out, "\\r", 2); break; }
        default:   { writer_out(out, c); break; }
        }
    }

    writer_out(out, '"');
}

void writer_rgba(struct writer *out, struct rgba val)
{
    locus_cleanup(strbuf_free) struct strbuf hex = {0};
    rgba_fmt_hex(val, &hex);
    writer_space(out);
    writer_write(out, hex.str, hex.len);
}

void writer_bytes(struct writer *out, const uint8_t *data, size_t len)
{
    assert(data || !len);
    writer_space(out);
    writer_write(out, "%\"", 2);
    if (len) {
        locus_cleanup(strbuf_free) struct strbuf b64 = {0};
        b64_encode(data, len, &b64);
        writer_write(out, b64.str, b64.len);
    }
    writer_out(out, '"');
}

void writer_path(struct writer *out, struct str val)
{
    assert(val.str || !val.len);
    writer_space(out);
    writer_write(out, "$\"", 2);

    for (size_t i = 0; i < val.len; ++i) {
        char c = val.str[i];
        assert((unsigned char) c >= 0x20);
        switch (c)
        {
        case '"':  { writer_write(out, "\\\"", 2); break; }
        case '\\': { writer_write(out, "\\\\", 2); break; }
        default:   { writer_out(out, c); break; }
        }
    }

    writer_out(out, '"');
}

void writer_field_i64(struct writer *out, const char *key, int64_t val)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_i64(out, val);
    writer_close(out);
}

void writer_field_u64(struct writer *out, const char *key, uint64_t val)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_u64(out, val);
    writer_close(out);
}

void writer_field_hex(struct writer *out, const char *key, uint64_t val)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_hex(out, val);
    writer_close(out);
}

void writer_field_f64(struct writer *out, const char *key, double val)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_f64(out, val);
    writer_close(out);
}

void writer_field_bool(struct writer *out, const char *key, bool val)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_bool(out, val);
    writer_close(out);
}

void writer_field_sym(struct writer *out, const char *key, struct str val)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_sym(out, val);
    writer_close(out);
}

void writer_field_str(struct writer *out, const char *key, struct str val)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_str(out, val);
    writer_close(out);
}

void writer_field_rgba(struct writer *out, const char *key, struct rgba val)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_rgba(out, val);
    writer_close(out);
}

void writer_field_bytes(
        struct writer *out, const char *key, const uint8_t *data, size_t len)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_bytes(out, data, len);
    writer_close(out);
}

void writer_field_path(struct writer *out, const char *key, struct str val)
{
    writer_open_nl(out);
    writer_sym_cstr(out, key);
    writer_path(out, val);
    writer_close(out);
}


// -----------------------------------------------------------------------------
// config
// -----------------------------------------------------------------------------

bool config_locus_path(struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);

    struct str home = path_home();
    if (str_empty(home)) return false;

    path_join(out, home, str_lit(".locus/locus.cfg"));
    return true;
}

bool config_resolve_path(struct str *path_io, struct strbuf *resolved)
{
    assert(path_io && resolved);
    if (str_is_nil(*path_io)) {
        if (!config_locus_path(resolved)) return false;
        *path_io = strbuf_str(resolved);
    }
    if (!path_is_valid(*path_io)) {
        err("invalid config path");
        return false;
    }
    return true;
}

bool config_open_file(
        struct config *cfg, struct str path, struct reader **out_in, bool *out_missing)
{
    assert(cfg && out_in && out_missing);
    *out_in = nullptr;
    *out_missing = false;

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    bool exists = false;
    if (!file_stat_regular(path, &exists)) return false;
    if (!exists) {
        *out_missing = true;
        return true;
    }

    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    *out_in = config_read(cfg, strbuf_cstr(&cpath));
    return *out_in != nullptr;
}

bool config_load_mem(
        struct str name, struct str src,
        config_load_fn load, void *ctx, bool *out_empty)
{
    assert(load);
    if (out_empty) *out_empty = false;
    if (!src.len) {
        if (out_empty) *out_empty = true;
        return true;
    }
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    return in && load(in, ctx);
}

bool config_load_file(
        struct str path, config_load_fn load, void *ctx, bool *out_missing)
{
    assert(load);
    if (out_missing) *out_missing = false;

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = nullptr;
    bool missing = false;
    if (!config_open_file(&cfg, path, &in, &missing)) return false;
    if (missing) {
        if (out_missing) *out_missing = true;
        return true;
    }
    return load(in, ctx);
}

static struct writer *writer_init_mem(
        struct config *cfg, enum config_mode mode, struct strbuf *out)
{
    strbuf_clear(out);
    strbuf_reserve(out, 256);

    struct writer *w = &cfg->impl.write;
    *w = (struct writer) {
        .mem = out,
        .base = out->str,
        .it = out->str,
        .end = out->str + out->cap - 1,
        .ok = true,
    };
    cfg->mode = mode;
    return w;
}

static bool config_init_path(struct config *cfg, const char *path, size_t *len_out)
{
    *cfg = (struct config) {0};
    if (!path || !path[0]) {
        err("invalid config path");
        return false;
    }

    size_t path_len = strnlen(path, sizeof(cfg->path));
    if (path_len >= sizeof(cfg->path)) {
        errf("config path too long: '%s'", path);
        return false;
    }

    memcpy(cfg->path, path, path_len + 1);
    if (len_out) *len_out = path_len;
    return true;
}

struct reader *config_read(struct config *cfg, const char *path)
{
    if (!config_init_path(cfg, path, nullptr)) return nullptr;

    struct reader *reader = &cfg->impl.read;
    if (!mfile_open_opt(make_str_cstr(cfg->path), true, &reader->file)) {
        errf_errno("unable to open config '%s'", cfg->path);
        return nullptr;
    }

    struct str src = mfile_str(reader->file);
    token_init(&reader->tok, cfg->path, src.str ? src.str : "", src.len);
    cfg->mode = config_mode_read;
    return reader;
}

struct reader *config_read_mem(
        struct config *cfg, const char *name, const char *data, size_t len)
{
    *cfg = (struct config) { .mode = config_mode_read };

    struct reader *reader = &cfg->impl.read;
    token_init(&reader->tok, name ? name : "<mem>", data ? data : "", data ? len : 0);
    return reader;
}

struct writer *config_write(struct config *cfg, const char *path)
{
    size_t path_len = 0;
    if (!config_init_path(cfg, path, &path_len)) return nullptr;

    struct str dir = {0}, base = {0};
    if (!fs_split_target(make_str(cfg->path, path_len), &dir, &base)) {
        errf_errno("invalid config path '%s'", path);
        return nullptr;
    }
    if (base.len > NAME_MAX) {
        errno = ENAMETOOLONG;
        errf_errno("invalid config name '%s'", path);
        return nullptr;
    }

    struct file_info dir_info = {0};
    if (!file_stat(dir, &dir_info)) {
        errf_errno("unable to stat config dir for '%s'", path);
        return nullptr;
    }
    if (!dir_info.is_dir) {
        errno = ENOTDIR;
        errf_errno("unable to open config dir for '%s'", path);
        return nullptr;
    }

    return writer_init_mem(cfg, config_mode_write, &cfg->write_buf);
}

struct writer *config_write_mem(struct config *cfg, struct strbuf *out)
{
    assert(out);
    *cfg = (struct config) {0};
    return writer_init_mem(cfg, config_mode_write_mem, out);
}

bool config_commit(struct config *cfg)
{
    assert(cfg->mode == config_mode_write || cfg->mode == config_mode_write_mem);
    struct writer *w = &cfg->impl.write;

    writer_out(w, '\n');
    if (!w->ok) {
        config_close(cfg);
        return false;
    }

    w->mem->len = (size_t) (w->it - w->base);
    w->mem->str[w->mem->len] = '\0';

    bool ok = true;
    if (cfg->mode == config_mode_write) {
        ok = file_write_atomic(
                make_str_cstr(cfg->path), w->mem->str, w->mem->len, true);
        if (!ok) errf_errno("unable to commit config '%s'", cfg->path);
        strbuf_free(&cfg->write_buf);
    }

    w->base = w->it = w->end = nullptr;
    cfg->mode = config_mode_nil;
    return ok;
}

void config_close(struct config *cfg)
{
    if (!cfg) return;

    switch (cfg->mode)
    {
    case config_mode_nil: { return; }
    case config_mode_read: { mfile_close(&cfg->impl.read.file); break; }
    case config_mode_write:
    {
        struct writer *w = &cfg->impl.write;
        strbuf_free(&cfg->write_buf);
        w->mem = nullptr;
        w->base = w->it = w->end = nullptr;
        break;
    }
    case config_mode_write_mem:
    {
        struct writer *w = &cfg->impl.write;
        if (w->mem) strbuf_clear(w->mem);
        w->base = w->it = w->end = nullptr;
        break;
    }
    default: { assert(false); }
    }

    cfg->mode = config_mode_nil;
}
