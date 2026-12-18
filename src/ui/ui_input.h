/* ui_input.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// input
// -----------------------------------------------------------------------------

enum ui_input_ev : uint8_t
{
    ui_input_ev_none      = 0,
    ui_input_ev_changed   = 1U << 0,
    ui_input_ev_submitted = 1U << 1,
    ui_input_ev_blurred   = 1U << 2,
    ui_input_ev_cancelled = 1U << 3,
};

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
    bool was_focused;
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
bool ui_input_sync(struct ui_input *, struct str);
bool ui_input_sync_cstr(struct ui_input *, const char *);
[[gnu::format(printf, 2, 3)]]
bool ui_input_syncf(struct ui_input *, const char *fmt, ...);
void ui_input_select_all(struct ui_input *);

[[nodiscard]] struct str ui_input_str(const struct ui_input *);
size_t ui_input_get_str(const struct ui_input *, const char **str);
bool ui_input_get_i64(const struct ui_input *, int64_t *ret);
bool ui_input_get_i32(const struct ui_input *, int32_t *ret);
bool ui_input_get_u64(const struct ui_input *, uint64_t *ret);
bool ui_input_get_u32(const struct ui_input *, uint32_t *ret);
bool ui_input_get_hex(const struct ui_input *, uint64_t *ret);
bool ui_input_get_f64(const struct ui_input *, double *ret);
bool ui_input_get_f32(const struct ui_input *, float *ret);

enum ui_input_ev ui_input_poll(struct ui_input *);
static inline bool ui_input_event(struct ui_input *in)
{
    return (ui_input_poll(in) & ui_input_ev_submitted) != 0;
}
void ui_input_render(struct ui_input *);
