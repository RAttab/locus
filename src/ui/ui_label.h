/* ui_label.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// label
// -----------------------------------------------------------------------------

enum ui_label_variant : uint8_t
{
    ui_label_base = 0,
    ui_label_bold,
    ui_label_small,
    ui_label_header,
    ui_label_muted,
    ui_label_mono,
    ui_label_error,
    ui_label_warn,
    ui_label_ok,
    ui_label_caption,
    ui_label_mono_sm,
};

struct ui_label_opts
{
    const char *text;
    struct ui_str str;
    enum icon_id icon;
    enum icon_style icon_style;
    unit icon_px;
    enum ui_label_variant variant;
    const struct ui_label_style *style;
    enum ui_align align;
    const char *id;
    const char *tooltip;
};

struct ui_label
{
    struct ui_widget w;
    const struct ui_label_style *s;
    struct ui_str str;

    enum icon_id icon;
    enum icon_style icon_style;
    unit icon_px;
    enum ui_align align;
    struct rgba fg;
};

static_assert(offsetof(struct ui_label, w) == 0);

[[nodiscard]] struct ui_label ui_label_new(struct ui_label_opts);
#define ui_label(...) ui_label_new((struct ui_label_opts) { __VA_ARGS__ })

void ui_label_free(struct ui_label *);
void ui_label_render(struct ui_label *);


// -----------------------------------------------------------------------------
// values
// -----------------------------------------------------------------------------

struct ui_value
{
    uint64_t user;
    const char *str;
    struct rgba fg;
};

struct ui_values
{
    size_t len;
    struct ui_value *list;
};

[[nodiscard]] struct ui_values ui_values_new(const struct ui_value *, size_t len);
void ui_values_free(struct ui_values *);
void ui_values_set(struct ui_values *, struct ui_label *, uint64_t user);
