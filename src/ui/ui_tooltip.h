/* ui_tooltip.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tooltip
// -----------------------------------------------------------------------------

typedef struct ui_shortcut (*ui_tooltip_shortcut_fn)(uint64_t cmd);

void ui_tooltip_init(void);
void ui_tooltip_close(void);

void ui_tooltip_set_shortcut_fn(ui_tooltip_shortcut_fn fn);
void ui_tooltip_set(struct rect, struct ui_str);
void ui_tooltip_set_cmd(struct rect, struct ui_str, uint64_t cmd);
void ui_tooltip_unset(void);
bool ui_tooltip_active(void);
struct str ui_tooltip_str(void);

void ui_tooltip_render(void);
