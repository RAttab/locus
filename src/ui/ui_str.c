/* ui_str.c
   Rémi Attab (remi.attab@gmail.com), 19 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// str
// -----------------------------------------------------------------------------

extern inline struct ui_str ui_str_nil(void);
extern inline struct str ui_str_str(const struct ui_str *);
extern inline bool ui_str_empty(const struct ui_str *);
extern inline bool ui_str_has_content(const struct ui_str *);
extern inline size_t ui_str_cols(const struct ui_str *);

struct dim ui_str_dim(const struct ui_str *s, struct font_spec font)
{
    if (s->cols) {
        struct font_metrics m = font_metrics(font);
        return make_dim((unit) s->cols * m.mono_w, m.line_h);
    }
    return font_measure(font, ui_str_str(s));
}

struct ui_str ui_str_c(const char *str)
{
    return ui_str_s(make_str_cstr(str));
}

struct ui_str ui_str_s(struct str view)
{
    return (struct ui_str) {
        .owned = false,
        .cols = 0,
        .view = view,
    };
}

struct ui_str ui_str_buf_new(size_t cap)
{
    struct ui_str s = {
        .owned = true,
        .cols = 0,
    };
    strbuf_init(&s.buf, cap);
    return s;
}

struct ui_str ui_str_v(uint16_t cols)
{
    struct ui_str s = {
        .owned = true,
        .cols = cols,
    };
    strbuf_init(&s.buf, cols ? (size_t) cols + 1 : 0);
    return s;
}

struct ui_str ui_str_resolve(struct ui_str str, const char *text)
{
    if (!str.owned && ui_str_empty(&str) && !str.cols && text)
        return ui_str_c(text);
    return str;
}

void ui_str_free(struct ui_str *s)
{
    if (!s) return;
    if (s->owned) strbuf_free(&s->buf);
    *s = (struct ui_str) {0};
}

struct strbuf *ui_str_buf(struct ui_str *s)
{
    if (!s->owned) {
        struct str view = s->view;
        s->owned = true;
        s->buf = strbuf_from(view);
    }
    return &s->buf;
}

void ui_str_set_nil(struct ui_str *s)
{
    strbuf_set(ui_str_buf(s), str_lit("nil"));
}

void ui_str_set_coord(struct ui_str *s, struct coord val)
{
    struct strbuf *buf = ui_str_buf(s);
    if (coord_is_nil(val)) {
        strbuf_set(buf, str_lit("nil"));
        return;
    }

    strbuf_clear(buf);
    char *dst = strbuf_grow_tail(buf, coord_str_len);
    size_t n = coord_str(val, dst, coord_str_len);
    strbuf_commit(buf, n);
}
