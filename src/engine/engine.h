/* engine.h
   Remi Attab (remi.attab@gmail.com), 23 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// engine
// -----------------------------------------------------------------------------

constexpr size_t engine_frame_rate = 60;

// Entire UX layout is designed to be 240 columns of our base font glyph due to
// historical reasons. Not going to change without major changes to UX layout.
constexpr uint16_t engine_cols_len = 240;

void engine_init(void);
void engine_close(void);
bool engine_initialized(void);

void engine_test_init(struct dim cell, struct rect area);
void engine_test_close(void);

struct rect engine_area(void);
struct dim engine_viewport(void);
GLFWwindow *engine_window(void);

struct dpi { float h, v; };
struct dpi engine_dpi(void);

struct dim engine_cell(void);
unit engine_cell_baseline(void);
struct dim engine_dim(unit cols, unit rows);
struct dim engine_dim_margin(unit cols, unit rows, struct dim margin);

void engine_loop(void);
bool engine_done(void);
void engine_fork(void);
void engine_join(void);
void engine_quit(void);

void engine_populate(void);
void engine_populate_tests(void);
