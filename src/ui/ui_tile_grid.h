/* ui_tile_grid.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tile_grid
// -----------------------------------------------------------------------------

constexpr size_t ui_tile_badge_cap = 3;

struct ui_tile_badge
{
    enum icon_id icon;
    enum icon_style style;
    struct rgba tint; // rgba_nil() -> ui_st.fg.strong
};

struct ui_tile
{
    uint64_t id;            // Non-zero item identifier (0 = invalid)
    struct str label;       // Displayed below thumbnail when show_labels is true
    struct str tag;         // Optional quiet top-left corner pill (e.g. "Current")
    uint32_t tex;           // GLuint texture (0 = pending/placeholder)
    struct uv uv;           // uv_nil() -> uv_top_down()
    uint32_t src_w, src_h;  // Optional source dims for aspect-ratio fit inside cell
    bool checker;           // Draw transparency checkerboard behind preview texture
    bool picked;            // Highlights tile as actively picked alongside grid->selected
    enum icon_id placeholder;
    struct ui_tile_badge badges[ui_tile_badge_cap];
};

struct ui_tile_grid_ops
{
    bool (*tile_at)(void *ctx, size_t index, struct ui_tile *out);
    size_t (*index_of)(void *ctx, uint64_t id); // Optional (SIZE_MAX if absent)
    // Optional custom preview renderer (returns true if handled; otherwise default
    // texture/placeholder). May draw on layer_bg, layer_fg, and layer_fg + 1.
    bool (*render_preview)(
            void *ctx, render_layer layer_bg, render_layer layer_fg,
            struct rect box, const struct ui_tile *tile);
};

struct ui_tile_grid_opts
{
    const struct ui_tile_grid_ops *ops;
    void *ctx;
    unit tile_size; // 0 -> style->tile_sz
    bool wide;      // Full-width strip rows (1 col, height max(tile_size / 2, 32)) for strip assets
    bool show_labels;
    const struct ui_tile_grid_style *style;
    const char *id;
};

struct ui_tile_grid
{
    struct ui_widget w;
    const struct ui_tile_grid_style *s;
    const struct ui_tile_grid_ops *ops;
    void *ctx;

    struct ui_scroll scroll;
    size_t count;
    size_t cols;
    unit tile_size;
    bool wide;
    bool show_labels;

    uint64_t selected;
    struct { uint64_t id; struct rect rect; } hover;
    struct { uint64_t id, press_id; } context;
    float load_progress; // < 0: hidden; 0..1: thin top-edge background loading bar
    bool clicked;
    bool activated;
};

static_assert(offsetof(struct ui_tile_grid, w) == 0);

[[nodiscard]] struct ui_tile_grid ui_tile_grid_new(struct ui_tile_grid_opts);
#define ui_tile_grid(...) ui_tile_grid_new((struct ui_tile_grid_opts) { __VA_ARGS__ })
void ui_tile_grid_free(struct ui_tile_grid *);

void ui_tile_grid_set_count(struct ui_tile_grid *, size_t count);
void ui_tile_grid_set_tile_size(struct ui_tile_grid *, unit tile_size);
void ui_tile_grid_set_wide(struct ui_tile_grid *, bool wide);
void ui_tile_grid_set_progress(struct ui_tile_grid *, float frac);

void ui_tile_grid_deselect(struct ui_tile_grid *);
bool ui_tile_grid_select(struct ui_tile_grid *, uint64_t id);
uint64_t ui_tile_grid_selected(const struct ui_tile_grid *);
bool ui_tile_grid_clicked(const struct ui_tile_grid *);
bool ui_tile_grid_activated(const struct ui_tile_grid *);
uint64_t ui_tile_grid_context_id(const struct ui_tile_grid *);
uint64_t ui_tile_grid_hovered(const struct ui_tile_grid *, struct rect *rect_out);
struct rect ui_tile_grid_tile_rect(const struct ui_tile_grid *, size_t index);

uint64_t ui_tile_grid_event(struct ui_tile_grid *);
void ui_tile_grid_render(struct ui_tile_grid *);
