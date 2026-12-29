/* config_splice.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// span scanner
// -----------------------------------------------------------------------------

struct config_splice_span
{
    size_t start;
    size_t end;
};

typedef arr(struct config_splice_span) config_splice_span_arr;

static bool config_splice_close_top_form(
        struct tokenizer *tok, struct str form_name, bool *match_out)
{
    *match_out = false;

    struct token head = {0};
    token_next(tok, &head);
    if (!token_ok(tok)) return false;

    if (head.type == token_nil) {
        token_err(tok, "unexpected eof");
        return false;
    }

    if (head.type == token_close) return true;
    if (head.type == token_open) return config_skip_form(tok, 2);

    *match_out = (head.type == token_symbol && str_eq(head.value.s, form_name));
    return config_skip_form(tok, 1);
}

static bool config_splice_scan_spans(
        struct str name, struct str src, struct str form_name, config_splice_span_arr *spans)
{
    if (!src.len) return true;

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    struct tokenizer tok = {0};
    token_init(&tok, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);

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

        bool match = false;
        if (!config_splice_close_top_form(&tok, form_name, &match)) return false;
        if (match) {
            arr_push(spans, (struct config_splice_span) {
                .start = (size_t) t.pos,
                .end = (size_t) (tok.it - tok.base),
            });
        }
    }
}


// -----------------------------------------------------------------------------
// splice
// -----------------------------------------------------------------------------

static bool config_splice_is_hspace(char c)
{
    return c == ' ' || c == '\t';
}

static size_t config_splice_out_trim_end(const struct strbuf *out)
{
    size_t n = out->len;
    while (n > 0 && config_splice_is_hspace(out->str[n - 1]))
        n--;
    return n;
}

static bool config_splice_prev_blank_line(
        struct str src, size_t ls, size_t cursor, const struct strbuf *out)
{
    if (ls == 0 || (ls == cursor && out->len == 0)) return true;
    if (ls >= 2 && src.str[ls - 1] == '\n' && src.str[ls - 2] == '\n') return true;
    if (ls == cursor && out->len >= 2 &&
        out->str[out->len - 1] == '\n' && out->str[out->len - 2] == '\n')
        return true;
    return false;
}

static size_t config_splice_skip_eol(struct str src, size_t pos, size_t limit)
{
    if (pos + 1 < limit && src.str[pos] == '\r' && src.str[pos + 1] == '\n')
        return pos + 2;
    if (pos < limit && src.str[pos] == '\n')
        return pos + 1;
    return pos;
}

static void config_splice_adjust_removed_span(
        struct str src, size_t cursor, size_t limit,
        size_t *start_io, size_t *end_io, struct strbuf *out)
{
    size_t ls = *start_io;
    while (ls > cursor && config_splice_is_hspace(src.str[ls - 1]))
        ls--;

    size_t out_trim = (ls == cursor) ? config_splice_out_trim_end(out) : out->len;
    bool bol = (ls == 0 || src.str[ls - 1] == '\n' ||
            (ls == cursor && (out_trim == 0 || out->str[out_trim - 1] == '\n')));

    size_t le = *end_io;
    while (le < limit && config_splice_is_hspace(src.str[le]))
        le++;
    size_t after_eol = config_splice_skip_eol(src, le, limit);
    bool eol = (after_eol > le) || (le == src.len);

    if (bol && eol) {
        if (ls == cursor && out_trim < out->len) strbuf_trunc(out, out_trim);
        le = after_eol;
        if (config_splice_prev_blank_line(src, ls, cursor, out))
            le = config_splice_skip_eol(src, le, limit);
        *start_io = ls;
        *end_io = le;
        return;
    }

    if (!bol && eol) {
        if (ls == cursor && out_trim < out->len) strbuf_trunc(out, out_trim);
        *start_io = ls;
    }
    else if (le > *end_io) *end_io = le;
}

static void config_splice_emit(
        struct str src,
        const struct config_splice_span *spans,
        size_t n_spans,
        struct str rep,
        struct strbuf *out)
{
    strbuf_clear(out);

    if (!n_spans) {
        if (src.len) strbuf_append(out, src);
        if (rep.len) {
            if (out->len && out->str[out->len - 1] != '\n')
                strbuf_push(out, '\n');
            strbuf_append(out, rep);
            strbuf_push(out, '\n');
        }
        return;
    }

    size_t cursor = 0;
    for (size_t i = 0; i < n_spans; ++i) {
        size_t s = spans[i].start;
        size_t e = spans[i].end;
        if (i == 0 && rep.len) {
            if (s > cursor) strbuf_append(out, str_slice(src, cursor, s));
            strbuf_append(out, rep);
            cursor = e;
            continue;
        }

        size_t limit = (i + 1 < n_spans) ? spans[i + 1].start : src.len;
        config_splice_adjust_removed_span(src, cursor, limit, &s, &e, out);
        if (s > cursor) strbuf_append(out, str_slice(src, cursor, s));
        cursor = e;
    }

    if (src.len > cursor) strbuf_append(out, str_slice(src, cursor, src.len));
    if (rep.len && out->len && out->str[out->len - 1] != '\n')
        strbuf_push(out, '\n');
}

bool config_splice_form_mem(
        struct str name, struct str src, struct str form_name,
        struct str replacement, struct strbuf *out)
{
    assert(out && form_name.len);
    if (src.len) assert(src.str);
    strbuf_clear(out);

    locus_cleanup(arr_cleanup) config_splice_span_arr spans = {0};
    if (!config_splice_scan_spans(name, src, form_name, &spans))
        return false;

    struct str rep = str_strip_suffix(replacement, str_lit("\n"));
    config_splice_emit(src, spans.v, spans.len, rep, out);
    return true;
}

bool config_splice_forms_mem(
        struct str name, struct str src,
        const struct config_splice_op *ops, size_t len, struct strbuf *out)
{
    assert(out && (ops || !len));
    locus_cleanup(strbuf_free) struct strbuf cur = strbuf_from(src);
    locus_cleanup(strbuf_free) struct strbuf next = {0};
    for (size_t i = 0; i < len; ++i) {
        if (!config_splice_form_mem(
                name, strbuf_str(&cur), ops[i].form_name, ops[i].replacement, &next))
            return false;
        struct strbuf tmp = cur;
        cur = next;
        next = tmp;
    }
    strbuf_set(out, strbuf_str(&cur));
    return true;
}

bool config_splice_forms(
        struct str path, const struct config_splice_op *ops, size_t len)
{
    assert(ops || !len);
    if (!path_is_valid(path)) {
        err("invalid config path");
        return false;
    }

    bool exists = false;
    if (!file_stat_regular(path, &exists)) return false;

    locus_cleanup(strbuf_free) struct strbuf final_buf = {0};
    if (!exists) {
        if (!config_splice_forms_mem(path, str_nil(), ops, len, &final_buf))
            return false;
        if (!final_buf.len) return true;

        struct str parent = path_parent(path);
        if (!dir_create_all(parent)) {
            errf_errno("unable to create config directory '%.*s'", str_fmt(parent));
            return false;
        }
    }
    else {
        struct mfile mf = {0};
        if (!mfile_open_opt(path, true, &mf)) {
            errf_errno("unable to open config '%.*s'", str_fmt(path));
            return false;
        }

        struct str cur = mfile_str(mf);
        bool ok = config_splice_forms_mem(path, cur, ops, len, &final_buf);
        bool unchanged = ok && str_eq(cur, strbuf_str(&final_buf));
        mfile_close(&mf);
        if (!ok) return false;
        if (unchanged) return true;
    }

    if (!file_write_atomic(path, final_buf.str, final_buf.len, true)) {
        errf_errno("unable to write config '%.*s'", str_fmt(path));
        return false;
    }
    return true;
}

bool config_splice_form(struct str path, struct str form_name, struct str replacement)
{
    assert(form_name.len);
    struct config_splice_op op = { .form_name = form_name, .replacement = replacement };
    return config_splice_forms(path, &op, 1);
}
