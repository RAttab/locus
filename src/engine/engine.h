/* engine.h
   Remi Attab (remi.attab@gmail.com), 23 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// engine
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

struct engine_scale { float x, y; };

void engine_init(void);
void engine_close(void);
bool engine_initialized(void);
bool engine_has_gl(void);

void engine_test_init(struct dim cell, struct rect area);
void engine_test_close(void);

struct rect engine_area(void);
struct dim engine_viewport(void);
struct engine_scale engine_scale(void);

void engine_set_title(const char *title);
void engine_set_cursor(enum engine_cursor cursor);

void engine_clipboard_set(struct str text);
[[nodiscard]] struct str engine_clipboard_get(struct strbuf *scratch);

struct dim engine_cell(void);
unit engine_cell_baseline(void);
struct dim engine_dim(unit cols, unit rows);
struct dim engine_dim_margin(unit cols, unit rows, struct dim margin);

void engine_loop(void);
void engine_redraw(void);
void engine_wake_at(sys_ts deadline);
void engine_quit(void);

sys_ts engine_test_next_wake(void);
bool engine_test_take_redraw(void);
void engine_test_reset_loop_state(void);

void engine_populate(void);
void engine_populate_tests(void);
