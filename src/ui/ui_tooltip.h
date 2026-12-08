/* ui_tooltip.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tooltip
// -----------------------------------------------------------------------------

struct ui_tooltip_style
{
    struct font_spec font;
    struct rgba fg, bg, border;
    struct dim pad;
    float radius;
};

void ui_tooltip_style_default(struct ui_style *);

void ui_tooltip_init(void);
void ui_tooltip_close(void);

void ui_tooltip_set(struct rect, struct ui_str);
void ui_tooltip_unset(void);
bool ui_tooltip_active(void);
struct str ui_tooltip_str(void);
struct rowcol ui_tooltip_rc(void);

void ui_tooltip_render(void);
