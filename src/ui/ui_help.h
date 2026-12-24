/* ui_help.h
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// help
// -----------------------------------------------------------------------------

constexpr unit ui_help_box_px = 16;

struct ui_help_opts
{
    const char *text;
    struct ui_str str;
    const char *id;
};

struct ui_help
{
    struct ui_widget w;
};

static_assert(offsetof(struct ui_help, w) == 0);

[[nodiscard]] struct ui_help ui_help_new(struct ui_help_opts);
void ui_help_free(struct ui_help *);
void ui_help_render(struct ui_help *);
