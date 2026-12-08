/* ui_focus.h
   Rémi Attab (remi.attab@gmail.com), 22 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// focus
// -----------------------------------------------------------------------------

void ui_focus_init(void);
void ui_focus_close(void);
void ui_focus_reset(void);

struct ui_panel *ui_focus_panel(void);
void *ui_focus_element(void);

void ui_focus_register(struct ui_panel *panel, void *elem);
void ui_focus_register_n(struct ui_panel *panel, void *const *elems, size_t len);
void ui_focus_unregister(void *elem);
void ui_focus_unregister_n(void *const *elems, size_t len);
bool ui_focus_cycle(struct ui_panel *panel, bool reverse);

void ui_focus_acquire(struct ui_panel *panel, void *elem);
void ui_focus_release(struct ui_panel *panel, void *elem);
void ui_focus_forget(void *elem);

void ui_focus_panel_register(struct ui_panel *panel);
void ui_focus_panel_unregister(struct ui_panel *panel);
bool ui_focus_panel_exists(const struct ui_panel *panel);
bool ui_focus_elem_exists(const struct ui_panel *panel, const struct ui_widget *elem);
void ui_focus_panel_acquire(struct ui_panel *panel);
void ui_focus_panel_release(struct ui_panel *panel);
