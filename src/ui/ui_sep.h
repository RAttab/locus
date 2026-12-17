/* ui_sep.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// sep
// -----------------------------------------------------------------------------

enum ui_sep_orient : uint8_t
{
    ui_sep_auto = 0, // Horizontal in ui_col/ui_grid, vertical in ui_row
    ui_sep_hori,
    ui_sep_vert,
};

struct ui_sep_opts
{
    enum ui_sep_orient orient;
    unit thickness;
    unit inset;
    unit pad;
    const struct ui_sep_style *style;
};

struct ui_sep
{
    struct ui_widget w;
    const struct ui_sep_style *s;
    enum ui_sep_orient orient;
    unit thickness;
    unit inset;
    unit pad;
};

static_assert(offsetof(struct ui_sep, w) == 0);

[[nodiscard]] struct ui_sep ui_sep_new(struct ui_sep_opts);
[[nodiscard]] struct ui_sep ui_sep_section_new(struct ui_sep_opts);
#define ui_sep(...)         ui_sep_new((struct ui_sep_opts) { __VA_ARGS__ })
#define ui_sep_section(...) ui_sep_section_new((struct ui_sep_opts) { __VA_ARGS__ })

void ui_sep_free(struct ui_sep *);
void ui_sep_render(struct ui_sep *);
