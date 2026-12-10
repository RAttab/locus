/* ui_clipboard.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// clipboard
// -----------------------------------------------------------------------------

void ui_clipboard_init(void);
void ui_clipboard_close(void);

[[nodiscard]] struct str ui_clipboard_get(void);
void ui_clipboard_copy(const char *src, size_t len);
void ui_clipboard_clear(void);
