/* ui_capture.h
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// capture
// -----------------------------------------------------------------------------

void ui_capture_init(void);
void ui_capture_close(void);

void ui_capture_set(void *elem, enum ev_button_code btn);
void ui_capture_release(void *elem);
void ui_capture_release_panel(const struct ui_panel *panel);
void ui_capture_clear(void);
bool ui_capture_is(const void *elem);
bool ui_capture_any(void);
void *ui_capture_widget(void);
enum ev_button_code ui_capture_button(void);
