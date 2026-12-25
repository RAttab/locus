/* json_write.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// streaming writer
// -----------------------------------------------------------------------------

static void json_w_indent(struct json_writer *w, uint32_t depth)
{
    if (!w->pretty) return;
    strbuf_push(w->out, '\n');
    strbuf_append_n(w->out, ' ', (size_t) depth * 2U);
}

static void json_w_begin_val(struct json_writer *w)
{
    assert(w && w->out);
    if (w->expect_val) {
        assert(w->depth > 0 && w->stack[w->depth - 1].is_obj);
        w->expect_val = false;
        return;
    }

    if (w->depth == 0) return;
    assert(!w->stack[w->depth - 1].is_obj);
    if (w->stack[w->depth - 1].comma) strbuf_push(w->out, ',');
    w->stack[w->depth - 1].comma = true;
    json_w_indent(w, w->depth);
}

void json_writer_init(struct json_writer *w, struct strbuf *dst, bool pretty)
{
    assert(w && dst);
    strbuf_clear(dst);
    *w = (struct json_writer) {
        .out = dst,
        .pretty = pretty,
    };
}

void json_w_obj_open(struct json_writer *w)
{
    json_w_begin_val(w);
    assert(w->depth < json_depth_max);
    strbuf_push(w->out, '{');
    w->stack[w->depth].is_obj = true;
    w->stack[w->depth].comma = false;
    w->depth++;
}

void json_w_obj_close(struct json_writer *w)
{
    assert(w && w->out && w->depth > 0 && !w->expect_val);
    assert(w->stack[w->depth - 1].is_obj);
    bool had_items = w->stack[w->depth - 1].comma;
    w->depth--;
    if (had_items) json_w_indent(w, w->depth);
    strbuf_push(w->out, '}');
}

void json_w_arr_open(struct json_writer *w)
{
    json_w_begin_val(w);
    assert(w->depth < json_depth_max);
    strbuf_push(w->out, '[');
    w->stack[w->depth].is_obj = false;
    w->stack[w->depth].comma = false;
    w->depth++;
}

void json_w_arr_close(struct json_writer *w)
{
    assert(w && w->out && w->depth > 0 && !w->expect_val);
    assert(!w->stack[w->depth - 1].is_obj);
    bool had_items = w->stack[w->depth - 1].comma;
    w->depth--;
    if (had_items) json_w_indent(w, w->depth);
    strbuf_push(w->out, ']');
}

void json_w_key(struct json_writer *w, struct str key)
{
    assert(w && w->out && w->depth > 0 && !w->expect_val);
    assert(w->stack[w->depth - 1].is_obj);
    if (w->stack[w->depth - 1].comma) strbuf_push(w->out, ',');
    w->stack[w->depth - 1].comma = true;
    json_w_indent(w, w->depth);
    json_write_str(key, w->out);
    strbuf_push(w->out, ':');
    if (w->pretty) strbuf_push(w->out, ' ');
    w->expect_val = true;
}

void json_w_null(struct json_writer *w)
{
    json_w_begin_val(w);
    strbuf_append(w->out, str_lit("null"));
}

void json_w_bool(struct json_writer *w, bool v)
{
    json_w_begin_val(w);
    strbuf_append(w->out, v ? str_lit("true") : str_lit("false"));
}

void json_w_i64(struct json_writer *w, int64_t v)
{
    json_w_begin_val(w);
    strbuf_fmt(w->out, "%ld", v);
}

void json_w_u64(struct json_writer *w, uint64_t v)
{
    json_w_begin_val(w);
    strbuf_fmt(w->out, "%lu", v);
}

void json_w_f64(struct json_writer *w, double v)
{
    assert(isfinite(v));
    json_w_begin_val(w);
    if (v == 0.0) v = 0.0;
    (void) strbuf_f64(w->out, v);
}

void json_w_str(struct json_writer *w, struct str s)
{
    json_w_begin_val(w);
    json_write_str(s, w->out);
}
