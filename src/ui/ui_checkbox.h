/* ui_checkbox.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// checkbox
// -----------------------------------------------------------------------------

struct ui_checkbox_opts
{
    const char *text;
    struct ui_str str;
    bool checked;
    const struct ui_checkbox_style *style;
    const char *id;
    const char *tooltip;
    uint64_t cmd;
};

struct ui_checkbox
{
    struct ui_widget w;
    const struct ui_checkbox_style *s;
    struct ui_str str;
    bool checked;
};

static_assert(offsetof(struct ui_checkbox, w) == 0);

[[nodiscard]] struct ui_checkbox ui_checkbox_new(struct ui_checkbox_opts);
#define ui_checkbox(...) ui_checkbox_new((struct ui_checkbox_opts) { __VA_ARGS__ })

void ui_checkbox_free(struct ui_checkbox *);
bool ui_checkbox_checked(const struct ui_checkbox *);
void ui_checkbox_set_checked(struct ui_checkbox *, bool checked);

bool ui_checkbox_event(struct ui_checkbox *);
void ui_checkbox_render(struct ui_checkbox *);
