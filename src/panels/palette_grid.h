/* palette_grid.h
   Rémi Attab (remi.attab@gmail.com), 26 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// reusable clickable color-palette swatch grid widget
// -----------------------------------------------------------------------------

constexpr size_t panels_palette_grid_cols = 8;

struct panels_palette_grid
{
    struct ui_widget w;
    const struct rgba *colors;
    size_t len;
    size_t selected;
    unit swatch_sz;
    bool changed;
};
static_assert(offsetof(struct panels_palette_grid, w) == 0);

[[nodiscard]] struct panels_palette_grid panels_palette_grid_new(
        unit swatch_sz, const char *id);
void panels_palette_grid_set(
        struct panels_palette_grid *, const struct rgba *colors, size_t len, size_t selected);
bool panels_palette_grid_event(struct panels_palette_grid *);
struct rect panels_palette_grid_slot_rect(const struct panels_palette_grid *, size_t ix);
