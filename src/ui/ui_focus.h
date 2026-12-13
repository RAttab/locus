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
bool ui_focus_is_text_input(void);
bool ui_focus_wants_key(const struct ev_key *ev);

bool ui_focus_cycle(struct ui_panel *panel, bool reverse);

struct ui_focus_saved
{
    struct ui_panel *panel;
    struct ui_widget *elem;
};

void ui_focus_acquire(struct ui_panel *panel, void *elem);
void ui_focus_clear(void *elem);
void ui_focus_forget(void *elem);
void ui_focus_save(struct ui_focus_saved *dst, const struct ui_panel *skip_panel);
void ui_focus_restore(struct ui_focus_saved *saved);

void ui_focus_panel_register(struct ui_panel *panel);
void ui_focus_panel_unregister(struct ui_panel *panel);
bool ui_focus_panel_exists(const struct ui_panel *panel);
bool ui_focus_elem_exists(const struct ui_panel *panel, const struct ui_widget *elem);
void ui_focus_panel_acquire(struct ui_panel *panel);
void ui_focus_panel_release(struct ui_panel *panel);
