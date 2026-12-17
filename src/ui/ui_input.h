/* ui_input.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// input
// -----------------------------------------------------------------------------

struct ui_input_opts
{
    const char *placeholder;
    const char *suffix;
    const char *value;
    bool mono;
    size_t max_len;
    const struct ui_input_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_input
{
    struct ui_widget w;
    const struct ui_input_style *s;
    struct ui_str placeholder;
    struct ui_str suffix;
    size_t max_len;

    unit scroll_x;
    unit drag_x;
    struct strbuf buf;
    size_t carret;
    size_t anchor;
};

static_assert(offsetof(struct ui_input, w) == 0);

[[nodiscard]] struct ui_input ui_input_new(struct ui_input_opts);
#define ui_input(...) ui_input_new((struct ui_input_opts) { __VA_ARGS__ })

void ui_input_free(struct ui_input *);
void ui_input_focus(struct ui_input *);

void ui_input_clear(struct ui_input *);
void ui_input_set_suffix(struct ui_input *, const char *suffix);
void ui_input_set(struct ui_input *, const char *str);
void ui_input_set_end(struct ui_input *, const char *str);
void ui_input_set_str(struct ui_input *, struct str);
void ui_input_set_end_str(struct ui_input *, struct str);
[[gnu::format(printf, 2, 3)]]
void ui_input_setf(struct ui_input *, const char *fmt, ...);
void ui_input_select_all(struct ui_input *);

[[nodiscard]] struct str ui_input_str(const struct ui_input *);
size_t ui_input_get_str(struct ui_input *, const char **str);
bool ui_input_get_u64(struct ui_input *, uint64_t *ret);
bool ui_input_get_hex(struct ui_input *, uint64_t *ret);
bool ui_input_get_f64(struct ui_input *, double *ret);

bool ui_input_event(struct ui_input *);
void ui_input_render(struct ui_input *);
