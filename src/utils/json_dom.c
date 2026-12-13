/* json_dom.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// format
// -----------------------------------------------------------------------------

static inline struct str json_pool_str(
        const struct json_doc *doc, uint32_t off, uint32_t len)
{
    const char *base = doc->pool.str ? doc->pool.str : "";
    assert(off <= doc->pool.len && len <= doc->pool.len - off);
    return make_str(base + off, len);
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
