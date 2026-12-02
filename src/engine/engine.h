/* engine.h
   Remi Attab (remi.attab@gmail.com), 23 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// engine
// -----------------------------------------------------------------------------

void engine_init(void);
void engine_close(void);
bool engine_initialized(void);
bool engine_has_gl(void);
void engine_populate(void);

struct engine_scale { float x, y; };
struct rect engine_area(void);
struct dim engine_viewport(void);
struct engine_scale engine_scale(void);
void engine_set_title(const char *title);


// -----------------------------------------------------------------------------
// cursor
// -----------------------------------------------------------------------------

enum engine_cursor : uint8_t
{
    engine_cursor_nil = 0,
    engine_cursor_arrow,
    engine_cursor_ibeam,
    engine_cursor_hand,
    engine_cursor_crosshair,
    engine_cursor_hresize,
    engine_cursor_vresize,
    engine_cursor_len,
};

void engine_set_cursor(enum engine_cursor cursor);


// -----------------------------------------------------------------------------
// clipboard
// -----------------------------------------------------------------------------

void engine_clipboard_set(const struct strbuf *text);
[[nodiscard]] struct str engine_clipboard_get(struct strbuf *scratch);


// -----------------------------------------------------------------------------
// loop
// -----------------------------------------------------------------------------

void engine_loop(void);
void engine_redraw(void);
void engine_wake_at(sys_ts deadline);
void engine_quit(void);


// -----------------------------------------------------------------------------
// test
// -----------------------------------------------------------------------------

void engine_test_init(struct rect area);
void engine_test_close(void);
sys_ts engine_test_take_wake(void);
