/* ui_str.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// str
// -----------------------------------------------------------------------------

// Borrowed string slice (owned = false) or owned growable strbuf (owned = true).
// When cols > 0 (via ui_str_v), ui_str_dim() reserves fixed tabular mono width
// (cols * mono_w) for coordinate/numeric readouts; otherwise text is measured
// proportionally with font_measure().
struct ui_str
{
    bool owned;
    uint16_t cols;
    union
    {
        struct str view;
        struct strbuf buf;
    };
};

[[nodiscard]] inline struct ui_str ui_str_nil(void)
{
    return (struct ui_str) {0};
}

[[nodiscard]] struct ui_str ui_str_c(const char *);
[[nodiscard]] struct ui_str ui_str_s(struct str);
[[nodiscard]] struct ui_str ui_str_buf_new(size_t cap);
[[nodiscard]] struct ui_str ui_str_v(uint16_t cols); // Fixed-width tabular mono readout
[[nodiscard]] struct ui_str ui_str_resolve(struct ui_str str, const char *text);
void ui_str_free(struct ui_str *);

[[nodiscard]] inline struct str ui_str_str(const struct ui_str *s)
{
    return s->owned ? strbuf_str(&s->buf) : s->view;
}

[[nodiscard]] inline bool ui_str_empty(const struct ui_str *s)
{
    return !s || !ui_str_str(s).len;
}

[[nodiscard]] inline bool ui_str_has_content(const struct ui_str *s)
{
    return s && (s->cols > 0 || !ui_str_empty(s));
}

[[nodiscard]] inline size_t ui_str_cols(const struct ui_str *s)
{
    return s->cols ? s->cols : ui_str_str(s).len;
}

[[nodiscard]] struct dim ui_str_dim(const struct ui_str *, struct font_spec);

struct strbuf *ui_str_buf(struct ui_str *);
void ui_str_set_nil(struct ui_str *);
void ui_str_set_coord(struct ui_str *, struct coord val);
