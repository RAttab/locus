/* ui_link.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// link
// -----------------------------------------------------------------------------

struct ui_link_opts
{
    const char *text;
    struct ui_str str;
    const struct ui_link_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_link
{
    struct ui_widget w;
    const struct ui_link_style *s;
    struct ui_str str;
};

static_assert(offsetof(struct ui_link, w) == 0);

[[nodiscard]] struct ui_link ui_link_new(struct ui_link_opts);
#define ui_link(...) ui_link_new((struct ui_link_opts) { __VA_ARGS__ })

void ui_link_free(struct ui_link *);
bool ui_link_event(struct ui_link *);
void ui_link_render(struct ui_link *);
