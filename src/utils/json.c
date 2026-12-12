/* json.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// parser_state & errors
// -----------------------------------------------------------------------------

enum json_state : uint8_t
{
    json_state_val = 0,
    json_state_arr_first,
    json_state_obj_first,
    json_state_after_val,
};

struct json_parser
{
    struct str name;
    struct json_opts opts;
    struct json_doc *doc;
    const char *it, *end;
    size_t row, col;
    uint32_t key_off, key_len;
    bool has_key;
    json_node_t stack[json_depth_max];
    size_t depth;
};

[[gnu::format(printf, 4, 5)]]
static bool json_fail(
        struct json_parser *p, size_t row, size_t col, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsnprintf(p->doc->err.msg, sizeof(p->doc->err.msg), fmt, args);
    va_end(args);

    p->doc->err.ok = false;
    p->doc->err.row = row;
    p->doc->err.col = col;

    if (!p->opts.quiet) {
        struct str disp = str_empty(p->name) ? str_lit("<json>") : p->name;
        errf("%.*s:%zu:%zu: %s", str_fmt(disp), row, col, p->doc->err.msg);
    }
    return false;
}

static inline bool json_eof(const struct json_parser *p) { return p->it >= p->end; }
static inline char json_peek(const struct json_parser *p) { return json_eof(p) ? '\0' : *p->it; }

static inline void json_step(struct json_parser *p)
{
    if (json_eof(p)) return;
    if (*p->it == '\n') { p->row++; p->col = 1; }
    else { p->col++; }
    p->it++;
}

static void json_skip_ws(struct json_parser *p)
{
    while (!json_eof(p)) {
        char c = *p->it;
        if (c == ' ' || c == '\t' || c == '\n') { json_step(p); continue; }
        if (c == '\r') {
            p->it++;
            if (!json_eof(p) && *p->it == '\n') json_step(p);
            else p->col++;
            continue;
        }
        break;
    }
}


// -----------------------------------------------------------------------------
// dom_nodes
// -----------------------------------------------------------------------------

static inline struct str json_pool_str(
        const struct json_doc *doc, uint32_t off, uint32_t len)
{
    const char *base = doc->pool.str ? doc->pool.str : "";
    assert(off <= doc->pool.len && len <= doc->pool.len - off);
    return make_str(base + off, len);
}

static json_node_t json_node_new(struct json_parser *p, enum json_type type)
{
    if (unlikely(p->doc->nodes.len >= UINT32_MAX - 1)) {
        json_fail(p, p->row, p->col, "node limit exceeded");
        return json_node_nil;
    }

    json_node_t id = (json_node_t) p->doc->nodes.len;
    struct json_val *v = arr_add(&p->doc->nodes);
    *v = (struct json_val) {
        .type = type,
        .first = json_node_nil,
        .last = json_node_nil,
        .next = json_node_nil,
    };

    if (!p->depth) { p->doc->root = id; return id; }

    struct json_val *parent = &p->doc->nodes.v[p->stack[p->depth - 1]];
    if (parent->type == json_obj) {
        assert(p->has_key);
        v->key_off = p->key_off;
        v->key_len = p->key_len;
        p->has_key = false;
    }
    if (parent->first == json_node_nil) parent->first = id;
    else p->doc->nodes.v[parent->last].next = id;
    parent->last = id;
    parent->len++;
    return id;
}


// -----------------------------------------------------------------------------
// string_parsing
// -----------------------------------------------------------------------------

static bool json_parse_hex4(struct json_parser *p, uint32_t *out)
{
    if ((size_t) (p->end - p->it) < 4)
        return json_fail(p, p->row, p->col, "truncated unicode escape");

    uint32_t cp = 0;
    for (size_t i = 0; i < 4; ++i) {
        uint8_t h = str_charhex(*p->it);
        if (h == 0xFF) return json_fail(p, p->row, p->col, "invalid unicode escape");
        cp = (cp << 4) | h;
        json_step(p);
    }
    *out = cp;
    return true;
}

static bool json_parse_unicode(struct json_parser *p, size_t erow, size_t ecol)
{
    uint32_t cp = 0;
    if (!json_parse_hex4(p, &cp)) return false;
    if (cp >= 0xDC00 && cp <= 0xDFFF)
        return json_fail(p, erow, ecol, "unexpected low surrogate");

    if (cp >= 0xD800 && cp <= 0xDBFF) {
        if ((size_t) (p->end - p->it) < 2 || p->it[0] != '\\' || p->it[1] != 'u')
            return json_fail(p, erow, ecol, "lone high surrogate");
        p->it += 2;
        p->col += 2;

        uint32_t lo = 0;
        if (!json_parse_hex4(p, &lo)) return false;
        if (lo < 0xDC00 || lo > 0xDFFF)
            return json_fail(p, erow, ecol, "invalid surrogate pair");
        cp = 0x10000U + (((cp - 0xD800U) << 10) | (lo - 0xDC00U));
    }

    if (!strbuf_push_utf8(&p->doc->pool, cp))
        return json_fail(p, erow, ecol, "invalid unicode codepoint");
    return true;
}

static bool json_parse_escape(struct json_parser *p)
{
    size_t erow = p->row, ecol = p->col;
    json_step(p);
    if (json_eof(p)) return json_fail(p, erow, ecol, "unterminated escape");

    char c = *p->it;
    if (c == 'u') { json_step(p); return json_parse_unicode(p, erow, ecol); }

    char out = 0;
    switch (c)
    {
    case '"':
    case '\\':
    case '/':  { out = c;    break; }
    case 'b':  { out = '\b'; break; }
    case 'f':  { out = '\f'; break; }
    case 'n':  { out = '\n'; break; }
    case 'r':  { out = '\r'; break; }
    case 't':  { out = '\t'; break; }
    default:   { return json_fail(p, erow, ecol, "invalid escape sequence"); }
    }

    json_step(p);
    strbuf_push(&p->doc->pool, out);
    return true;
}

static bool json_parse_str_raw(
        struct json_parser *p, uint32_t *off_out, uint32_t *len_out)
{
    size_t srow = p->row, scol = p->col;
    if (json_peek(p) != '"') return json_fail(p, srow, scol, "expected string");
    json_step(p);

    size_t start = p->doc->pool.len;
    if (unlikely(start > UINT32_MAX))
        return json_fail(p, srow, scol, "string pool overflow");

    while (!json_eof(p)) {
        const char *chunk = p->it;
        while (!json_eof(p) && (unsigned char) *p->it >= 0x20 &&
               *p->it != '"' && *p->it != '\\') {
            p->it++;
            p->col++;
        }
        if (p->it > chunk)
            strbuf_append(&p->doc->pool, make_str(chunk, (size_t) (p->it - chunk)));
        if (json_eof(p)) break;

        unsigned char c = (unsigned char) *p->it;
        if (c == '"') {
            json_step(p);
            size_t len = p->doc->pool.len - start;
            if (unlikely(len > UINT32_MAX))
                return json_fail(p, srow, scol, "string length overflow");
            *off_out = (uint32_t) start;
            *len_out = (uint32_t) len;
            return true;
        }
        if (c < 0x20) return json_fail(p, p->row, p->col, "unescaped control character");
        if (!json_parse_escape(p)) return false;
    }
    return json_fail(p, srow, scol, "unterminated string");
}


// -----------------------------------------------------------------------------
// number_parsing
// -----------------------------------------------------------------------------

static bool json_eval_f64(struct str raw, double *out)
{
    if (raw.len < 128) return str_parse_f64(raw, out);

    locus_cleanup(strbuf_free) struct strbuf tmp = strbuf_from(raw);
    if (!tmp.str) return false;

    char *end = nullptr;
    double val = strtod(tmp.str, &end);
    if (end != tmp.str + raw.len || !isfinite(val)) return false;

    *out = val;
    return true;
}

static bool json_scan_digits(struct json_parser *p)
{
    if (json_eof(p) || !str_is_digit(*p->it)) return false;
    while (!json_eof(p) && str_is_digit(*p->it)) json_step(p);
    return true;
}

static bool json_parse_number(struct json_parser *p)
{
    size_t nrow = p->row, ncol = p->col;
    const char *start = p->it;
    if (json_peek(p) == '-') json_step(p);
    if (json_eof(p) || !str_is_digit(*p->it))
        return json_fail(p, nrow, ncol, "invalid number");

    if (*p->it == '0') {
        json_step(p);
        if (!json_eof(p) && str_is_digit(*p->it))
            return json_fail(p, nrow, ncol, "leading zero in number");
    }
    else {
        while (!json_eof(p) && str_is_digit(*p->it)) json_step(p);
    }

    bool is_float = false;
    if (json_peek(p) == '.') {
        is_float = true;
        json_step(p);
        if (!json_scan_digits(p))
            return json_fail(p, nrow, ncol, "invalid fraction in number");
    }
    if (json_peek(p) == 'e' || json_peek(p) == 'E') {
        is_float = true;
        json_step(p);
        if (json_peek(p) == '+' || json_peek(p) == '-') json_step(p);
        if (!json_scan_digits(p))
            return json_fail(p, nrow, ncol, "invalid exponent in number");
    }

    struct str raw = make_str(start, (size_t) (p->it - start));
    int64_t ival = 0;
    if (!is_float && str_parse_i64(raw, &ival)) {
        json_node_t id = json_node_new(p, json_int);
        if (id == json_node_nil) return false;
        p->doc->nodes.v[id].v.i = ival;
        return true;
    }

    double fval = 0.0;
    if (!json_eval_f64(raw, &fval)) return json_fail(p, nrow, ncol, "number overflow");
    json_node_t id = json_node_new(p, json_float);
    if (id == json_node_nil) return false;
    p->doc->nodes.v[id].v.f = fval;
    return true;
}


// -----------------------------------------------------------------------------
// value_&_container_parsing
// -----------------------------------------------------------------------------

static bool json_parse_lit(
        struct json_parser *p, struct str lit, enum json_type type, bool bval)
{
    size_t row = p->row, col = p->col;
    if ((size_t) (p->end - p->it) < lit.len || memcmp(p->it, lit.str, lit.len) != 0)
        return json_fail(p, row, col, "unexpected token");

    p->it += lit.len;
    p->col += lit.len;
    json_node_t id = json_node_new(p, type);
    if (id == json_node_nil) return false;
    if (type == json_bool) p->doc->nodes.v[id].v.b = bval;
    return true;
}

static bool json_parse_key(struct json_parser *p)
{
    json_skip_ws(p);
    if (json_peek(p) != '"') return json_fail(p, p->row, p->col, "expected object key");
    if (!json_parse_str_raw(p, &p->key_off, &p->key_len)) return false;

    json_skip_ws(p);
    if (json_peek(p) != ':') return json_fail(p, p->row, p->col, "expected ':'");

    json_step(p);
    p->has_key = true;
    return true;
}

static bool json_parse_container(
        struct json_parser *p, enum json_type type, enum json_state *state)
{
    if (p->depth >= json_depth_max)
        return json_fail(p, p->row, p->col, "max nesting depth exceeded");
    json_step(p);
    json_node_t id = json_node_new(p, type);
    if (id == json_node_nil) return false;
    p->stack[p->depth++] = id;
    *state = (type == json_arr) ? json_state_arr_first : json_state_obj_first;
    return true;
}

static bool json_parse_str_node(struct json_parser *p)
{
    uint32_t off = 0, len = 0;
    if (!json_parse_str_raw(p, &off, &len)) return false;
    json_node_t id = json_node_new(p, json_str);
    if (id == json_node_nil) return false;
    p->doc->nodes.v[id].v.str_off = off;
    p->doc->nodes.v[id].len = len;
    return true;
}

static bool json_step_val(struct json_parser *p, enum json_state *state)
{
    json_skip_ws(p);
    if (json_eof(p)) return json_fail(p, p->row, p->col, "unexpected end of input");

    char c = *p->it;
    if (c == '[' || c == '{')
        return json_parse_container(p, c == '[' ? json_arr : json_obj, state);

    bool ok = false;
    switch (c)
    {
    case '"': { ok = json_parse_str_node(p); break; }
    case 'n': { ok = json_parse_lit(p, str_lit("null"), json_null, false); break; }
    case 't': { ok = json_parse_lit(p, str_lit("true"), json_bool, true); break; }
    case 'f': { ok = json_parse_lit(p, str_lit("false"), json_bool, false); break; }
    case '-':
    case '0'...'9': { ok = json_parse_number(p); break; }
    default: { return json_fail(p, p->row, p->col, "unexpected character"); }
    }
    if (!ok) return false;

    *state = json_state_after_val;
    return true;
}

static bool json_step_first(struct json_parser *p, enum json_state *state)
{
    bool is_obj = (*state == json_state_obj_first);
    json_skip_ws(p);
    if (json_eof(p)) return json_fail(p, p->row, p->col, "unexpected end of input");

    if (*p->it == (is_obj ? '}' : ']')) {
        json_step(p);
        p->depth--;
        *state = json_state_after_val;
        return true;
    }
    if (is_obj && !json_parse_key(p)) return false;
    *state = json_state_val;
    return true;
}

static bool json_step_after(struct json_parser *p, enum json_state *state, bool *done)
{
    json_skip_ws(p);
    if (!p->depth) {
        if (!json_eof(p)) return json_fail(p, p->row, p->col, "unexpected trailing token");
        *done = true;
        return true;
    }

    bool is_obj = (p->doc->nodes.v[p->stack[p->depth - 1]].type == json_obj);
    char close = is_obj ? '}' : ']';
    if (json_eof(p)) return json_fail(p, p->row, p->col, "unexpected end of input");
    if (*p->it == close) { json_step(p); p->depth--; return true; }
    if (*p->it != ',')
        return json_fail(p, p->row, p->col, is_obj ? "expected ',' or '}'" : "expected ',' or ']'");

    size_t crow = p->row, ccol = p->col;
    json_step(p);
    json_skip_ws(p);
    if (json_eof(p)) return json_fail(p, p->row, p->col, "unexpected end of input");
    if (*p->it == close) {
        if (p->opts.strict) return json_fail(p, crow, ccol, "trailing comma");
        json_step(p);
        p->depth--;
        return true;
    }
    if (is_obj && !json_parse_key(p)) return false;
    *state = json_state_val;
    return true;
}


// -----------------------------------------------------------------------------
// parse, lifecycle, & format
// -----------------------------------------------------------------------------

bool json_parse(struct str src, struct json_doc *out)
{
    return json_parse_opts(str_lit("<json>"), src, (struct json_opts) {0}, out);
}

bool json_parse_opts(
        struct str name, struct str src, struct json_opts opts, struct json_doc *out)
{
    assert(out);
    assert(src.str || !src.len);

    json_free(out);
    out->err = (struct json_err) {0};

    const char *ptr = src.str ? src.str : "";
    struct json_parser p = {
        .name = name, .opts = opts, .doc = out,
        .it = ptr, .end = ptr + src.len, .row = 1, .col = 1,
    };

    enum json_state state = json_state_val;
    bool done = false;
    while (!done) {
        bool ok = false;
        switch (state)
        {
        case json_state_val:       { ok = json_step_val(&p, &state); break; }
        case json_state_arr_first:
        case json_state_obj_first: { ok = json_step_first(&p, &state); break; }
        case json_state_after_val: { ok = json_step_after(&p, &state, &done); break; }
        default:                   { assert(false); }
        }
        if (!ok) { json_free(out); return false; }
    }

    out->err.ok = true;
    return true;
}

void json_free(struct json_doc *doc)
{
    if (!doc) return;
    arr_free(&doc->nodes);
    strbuf_free(&doc->pool);
    doc->root = json_node_nil;
}

static void json_write_str(struct str s, struct strbuf *out)
{
    strbuf_push(out, '"');
    size_t span = 0;

    for (size_t i = 0; i < s.len; ++i) {
        unsigned char c = (unsigned char) s.str[i];
        if (c >= 0x20 && c != '"' && c != '\\') continue;

        if (i > span) strbuf_append(out, make_str(s.str + span, i - span));
        span = i + 1;

        char esc = 0;
        switch (c)
        {
        case '"':  case '\\': { esc = (char) c; break; }
        case '\b': { esc = 'b';  break; }
        case '\f': { esc = 'f';  break; }
        case '\n': { esc = 'n';  break; }
        case '\r': { esc = 'r';  break; }
        case '\t': { esc = 't';  break; }
        default:   { break; }
        }
        if (esc) {
            char pair[2] = { '\\', esc };
            strbuf_append(out, make_str(pair, 2));
            continue;
        }
        char hex[6] = {
            '\\', 'u', '0', '0',
            str_hexchar((uint8_t) (c >> 4)), str_hexchar((uint8_t) (c & 0xF)),
        };
        strbuf_append(out, make_str(hex, sizeof(hex)));
    }
    if (s.len > span) strbuf_append(out, make_str(s.str + span, s.len - span));
    strbuf_push(out, '"');
}

static void json_write_scalar(
        const struct json_doc *doc, json_node_t id, struct strbuf *out)
{
    const struct json_val *v = &doc->nodes.v[id];
    switch (v->type)
    {
    case json_null: { strbuf_append(out, str_lit("null")); break; }
    case json_bool: { strbuf_append(out, v->v.b ? str_lit("true") : str_lit("false")); break; }
    case json_int:  { strbuf_fmt(out, "%ld", v->v.i); break; }
    case json_float: {
        double val = (v->v.f == 0.0) ? 0.0 : v->v.f;
        assert(isfinite(val));
        char buf[64] = {0};
        int n = snprintf(buf, sizeof(buf), "%.17g", val);
        assert(n > 0 && (size_t) n < sizeof(buf));
        size_t len = (size_t) n;
        strbuf_append(out, make_str(buf, len));
        if (!memchr(buf, '.', len) && !memchr(buf, 'e', len) && !memchr(buf, 'E', len))
            strbuf_append(out, str_lit(".0"));
        break;
    }
    case json_str: {
        json_write_str(json_pool_str(doc, v->v.str_off, v->len), out);
        break;
    }
    default: { assert(false); }
    }
}

struct json_write_frame { json_node_t container, next; bool first; };

static void json_write_enter(
        const struct json_doc *doc, json_node_t id,
        struct json_write_frame stack[json_depth_max], size_t *depth, struct strbuf *out)
{
    const struct json_val *v = &doc->nodes.v[id];
    if (v->type != json_arr && v->type != json_obj) { json_write_scalar(doc, id, out); return; }

    bool is_arr = (v->type == json_arr);
    strbuf_push(out, is_arr ? '[' : '{');
    if (v->first == json_node_nil) { strbuf_push(out, is_arr ? ']' : '}'); return; }

    assert(*depth < json_depth_max);
    stack[(*depth)++] = (struct json_write_frame) {
        .container = id, .next = v->first, .first = true,
    };
}

void json_write(const struct json_doc *doc, json_node_t root, struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);
    if (!doc || root >= doc->nodes.len || doc->nodes.v[root].type == json_nil) return;

    struct json_write_frame stack[json_depth_max] = {0};
    size_t depth = 0;
    json_write_enter(doc, root, stack, &depth, out);

    while (depth > 0) {
        struct json_write_frame *f = &stack[depth - 1];
        enum json_type ctype = doc->nodes.v[f->container].type;
        if (f->next == json_node_nil) {
            strbuf_push(out, ctype == json_arr ? ']' : '}');
            depth--;
            continue;
        }

        json_node_t child = f->next;
        f->next = doc->nodes.v[child].next;
        if (!f->first) strbuf_push(out, ',');
        f->first = false;

        if (ctype == json_obj) { json_write_str(json_key(doc, child), out); strbuf_push(out, ':'); }
        json_write_enter(doc, child, stack, &depth, out);
    }
}


// -----------------------------------------------------------------------------
// query
// -----------------------------------------------------------------------------

enum json_type json_type(const struct json_doc *doc, json_node_t node)
{
    return (!doc || node >= doc->nodes.len) ? json_nil : doc->nodes.v[node].type;
}

size_t json_len(const struct json_doc *doc, json_node_t node)
{
    return (!doc || node >= doc->nodes.len) ? 0 : doc->nodes.v[node].len;
}

json_node_t json_next(const struct json_doc *doc, json_node_t sibling)
{
    return (!doc || sibling >= doc->nodes.len) ? json_node_nil : doc->nodes.v[sibling].next;
}

json_node_t json_first(const struct json_doc *doc, json_node_t parent)
{
    enum json_type type = json_type(doc, parent);
    return (type == json_arr || type == json_obj) ? doc->nodes.v[parent].first : json_node_nil;
}

struct str json_key(const struct json_doc *doc, json_node_t member)
{
    if (!doc || member >= doc->nodes.len) return str_nil();
    const struct json_val *v = &doc->nodes.v[member];
    if (!v->key_len) return str_nil();
    return json_pool_str(doc, v->key_off, v->key_len);
}

json_node_t json_arr_at(const struct json_doc *doc, json_node_t arr, size_t idx)
{
    if (json_type(doc, arr) != json_arr || idx >= doc->nodes.v[arr].len) return json_node_nil;
    size_t i = 0;
    json_foreach(doc, arr, it) {
        if (i == idx) return it;
        i++;
    }
    return json_node_nil;
}

static json_node_t json_obj_find(
        const struct json_doc *doc, json_node_t obj, struct str key, bool ci)
{
    if (json_type(doc, obj) != json_obj) return json_node_nil;
    json_foreach(doc, obj, it) {
        struct str k = json_key(doc, it);
        if (ci ? str_eq_ci(k, key) : str_eq(k, key)) return it;
    }
    return json_node_nil;
}

json_node_t json_obj_get(const struct json_doc *doc, json_node_t obj, struct str key)
{
    return json_obj_find(doc, obj, key, false);
}

json_node_t json_obj_get_ci(const struct json_doc *doc, json_node_t obj, struct str key)
{
    return json_obj_find(doc, obj, key, true);
}

bool json_as_bool(const struct json_doc *doc, json_node_t node, bool *out)
{
    assert(out);
    if (json_type(doc, node) != json_bool) return false;
    *out = doc->nodes.v[node].v.b;
    return true;
}

bool json_as_i64(const struct json_doc *doc, json_node_t node, int64_t *out)
{
    assert(out);
    if (json_type(doc, node) != json_int) return false;
    *out = doc->nodes.v[node].v.i;
    return true;
}

bool json_as_u64(const struct json_doc *doc, json_node_t node, uint64_t *out)
{
    assert(out);
    if (json_type(doc, node) != json_int || doc->nodes.v[node].v.i < 0) return false;
    *out = (uint64_t) doc->nodes.v[node].v.i;
    return true;
}

bool json_as_f64(const struct json_doc *doc, json_node_t node, double *out)
{
    assert(out);
    enum json_type type = json_type(doc, node);
    if (type == json_float) { *out = doc->nodes.v[node].v.f; return true; }
    if (type == json_int)   { *out = (double) doc->nodes.v[node].v.i; return true; }
    return false;
}

bool json_as_str(const struct json_doc *doc, json_node_t node, struct str *out)
{
    assert(out);
    if (json_type(doc, node) != json_str) return false;
    const struct json_val *v = &doc->nodes.v[node];
    *out = json_pool_str(doc, v->v.str_off, v->len);
    return true;
}

bool json_get_bool(const struct json_doc *doc, json_node_t obj, struct str key, bool *out)
{
    return json_as_bool(doc, json_obj_get(doc, obj, key), out);
}

bool json_get_i64(const struct json_doc *doc, json_node_t obj, struct str key, int64_t *out)
{
    return json_as_i64(doc, json_obj_get(doc, obj, key), out);
}

bool json_get_f64(const struct json_doc *doc, json_node_t obj, struct str key, double *out)
{
    return json_as_f64(doc, json_obj_get(doc, obj, key), out);
}

bool json_get_str(const struct json_doc *doc, json_node_t obj, struct str key, struct str *out)
{
    return json_as_str(doc, json_obj_get(doc, obj, key), out);
}
