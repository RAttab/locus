/* ui_str.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// str
// -----------------------------------------------------------------------------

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

[[nodiscard]] struct ui_str ui_str_c(const char *);
[[nodiscard]] struct ui_str ui_str_s(struct str);
[[nodiscard]] struct ui_str ui_str_v(uint16_t cols);
void ui_str_free(struct ui_str *);

[[nodiscard]] inline struct str ui_str_str(const struct ui_str *s)
{
    return s->owned ? strbuf_str(&s->buf) : s->view;
}

[[nodiscard]] inline size_t ui_str_cols(const struct ui_str *s)
{
    return s->cols ? s->cols : ui_str_str(s).len;
}

[[nodiscard]] struct dim ui_str_dim(const struct ui_str *, struct font_spec);

struct strbuf *ui_str_buf(struct ui_str *);
void ui_str_set_nil(struct ui_str *);
void ui_str_set_coord(struct ui_str *, struct coord val);
