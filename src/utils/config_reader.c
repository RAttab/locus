/* config_reader.c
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

