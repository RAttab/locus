/* ui_tooltip.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tooltip
// -----------------------------------------------------------------------------

constexpr sys_ts ui_tooltip_delay_default = 1000 * sys_msec;

void ui_tooltip_init(void);
void ui_tooltip_close(void);

void ui_tooltip_set_delay(sys_ts delay);
void ui_tooltip_set(struct rect, struct ui_str);
void ui_tooltip_set_cmd(struct rect, struct ui_str, ui_cmd_t cmd);
void ui_tooltip_unset(void);
bool ui_tooltip_active(void);
bool ui_tooltip_visible(void);
struct str ui_tooltip_str(void);

void ui_tooltip_render(void);
