/* ui_layout.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// len & sizing
// -----------------------------------------------------------------------------

constexpr unit ui_layout_inf = -1;
constexpr size_t ui_grid_max_cols = 8;
constexpr size_t ui_layout_depth_cap = 32;

enum ui_len_kind : uint8_t
{
    ui_len_fit = 0, // Intrinsic size from widget->ops->measure() or children
    ui_len_px,      // Fixed DIP size
    ui_len_grow,    // Flex weight sharing remaining space
    ui_len_pct,     // Percentage of parent axis (0.0 .. 1.0)
};

struct ui_len
{
    enum ui_len_kind kind;
    float val;
    unit min, max;
};

static inline struct ui_len ui_fit(void)
{
    return (struct ui_len) { .kind = ui_len_fit };
}

static inline struct ui_len ui_px(unit px)
{
    return (struct ui_len) { .kind = ui_len_px, .val = (float) px };
}

static inline struct ui_len ui_grow(float w)
{
    return (struct ui_len) { .kind = ui_len_grow, .val = w };
}

static inline struct ui_len ui_pct(float p)
{
    return (struct ui_len) { .kind = ui_len_pct, .val = p };
}

static inline struct ui_len ui_len_clamp(struct ui_len len, unit min, unit max)
{
    len.min = min;
    len.max = max;
    return len;
}


// -----------------------------------------------------------------------------
// tree & nodes
// -----------------------------------------------------------------------------

typedef uint32_t ui_block;
constexpr ui_block ui_block_nil = UINT32_MAX;

enum ui_node_kind : uint8_t
{
    ui_node_col = 0,
    ui_node_row,
    ui_node_grid,
    ui_node_spacer,
    ui_node_item,
    ui_node_custom,
};

struct ui_box_opts
{
    struct ui_len w, h;
    unit gap, gap_y;
    struct dim pad;
    enum ui_align align;
    bool hidden;
    ui_block *handle;
    struct ui_len cols[ui_grid_max_cols];
    struct ui_scroll *scroll;
};

struct ui_item_opts
{
    struct ui_len w, h;
    enum ui_align align;
    uint8_t col_span;
};

struct ui_node
{
    enum ui_node_kind kind;
    bool visible;
    enum ui_align align;
    uint8_t ncols;
    uint8_t col_span;

    struct ui_len w, h;
    unit gap, gap_y;
    struct dim pad;
    struct ui_len cols[ui_grid_max_cols];

    ui_block parent;
    ui_block first_child;
    ui_block last_child;
    ui_block next_sibling;

    struct ui_widget *widget;
    struct rect *out_rect;
    struct ui_scroll *scroll;

    struct dim measured;
    struct rect rect;
};

struct ui_layout_tree
{
    arr(struct ui_node) nodes;
    ui_block root;
    struct rect area;
    bool dirty;
    struct ui_panel *panel;
};

void ui_layout_tree_init(struct ui_layout_tree *, struct ui_panel *);
void ui_layout_tree_free(struct ui_layout_tree *);
void ui_layout_tree_clear(struct ui_layout_tree *);
void ui_layout_tree_dirty(struct ui_layout_tree *);
void ui_layout_close(void);


// -----------------------------------------------------------------------------
// builder DSL
// -----------------------------------------------------------------------------

struct ui_builder
{
    struct ui_layout_tree *tree;
    ui_block stack[ui_layout_depth_cap];
    size_t depth;
    struct ui_builder *prev;
};

struct ui_layout_tree *ui_panel_layout(struct ui_panel *);

struct ui_builder *ui_builder_start(struct ui_builder *, struct ui_layout_tree *);
struct ui_builder *ui_builder_restart(struct ui_builder *, struct ui_layout_tree *, ui_block);
void ui_builder_end(struct ui_builder *);

ui_block ui_builder_push(enum ui_node_kind, uint8_t ncols, struct ui_box_opts);
void ui_builder_pop(ui_block);
ui_block ui_builder_spacer(void);
ui_block ui_builder_item(void *elem, struct ui_item_opts);
ui_block ui_builder_rect_slot(struct rect *out, struct ui_item_opts);
ui_block ui_builder_section_push(void *elem, ui_block *content, bool open, struct ui_box_opts);

#define ui_layout_build_tree_impl(tree_, ub, ud)                \
    for (struct ui_builder ub = {0},                            \
         *ud = ui_builder_start(&ub, (tree_));                  \
         ud; ui_builder_end(ud), ud = nullptr)

#define ui_layout_build_tree(tree) \
    ui_layout_build_tree_impl((tree), locus_unique(ui_b), locus_unique(ui_d))

#define ui_layout_build(panel) \
    ui_layout_build_tree(ui_panel_layout(panel))

#define ui_layout_rebuild_impl(tree_, blk_, ub, ud)             \
    for (struct ui_builder ub = {0},                            \
         *ud = ui_builder_restart(&ub, (tree_), (blk_));        \
         ud; ui_builder_end(ud), ud = nullptr)

#define ui_layout_rebuild(tree, block) \
    ui_layout_rebuild_impl((tree), (block), locus_unique(ui_b), locus_unique(ui_d))

#define ui_box_impl(kind_, ncols_, ublk, ...)                           \
    for (ui_block ublk = ui_builder_push(                               \
                 (kind_), (ncols_), (struct ui_box_opts) { __VA_ARGS__ }); \
         ublk != ui_block_nil; ui_builder_pop(ublk), ublk = ui_block_nil)

#define ui_col(...) \
    ui_box_impl(ui_node_col, 0, locus_unique(ui_blk), __VA_ARGS__)

#define ui_row(...) \
    ui_box_impl(ui_node_row, 0, locus_unique(ui_blk), __VA_ARGS__)

#define ui_grid(ncols, ...) \
    ui_box_impl(ui_node_grid, (ncols), locus_unique(ui_blk), __VA_ARGS__)

#define ui_spacer() \
    ui_builder_spacer()

#define ui_item(widget, ...) \
    ui_builder_item((widget), (struct ui_item_opts) { __VA_ARGS__ })

#define ui_rect_slot(rect_ptr, ...) \
    ui_builder_rect_slot((rect_ptr), (struct ui_item_opts) { __VA_ARGS__ })

#define ui_section_impl(sec_, usec, ublk, ...)                            \
    for (struct ui_section *usec = (sec_); usec; usec = nullptr)          \
        for (ui_block ublk = ui_builder_section_push(                     \
                     usec, &usec->content, usec->open,                    \
                     (struct ui_box_opts) { __VA_ARGS__ });               \
             ublk != ui_block_nil;                                        \
             ui_builder_pop(ublk), ublk = ui_block_nil)

#define ui_section(sec, ...) \
    ui_section_impl((sec), locus_unique(ui_sec), locus_unique(ui_blk), __VA_ARGS__)


// -----------------------------------------------------------------------------
// solver & walkers
// -----------------------------------------------------------------------------

void ui_block_visible(struct ui_layout_tree *, ui_block, bool visible);
bool ui_block_is_visible(const struct ui_layout_tree *, ui_block);
struct rect ui_block_rect(const struct ui_layout_tree *, ui_block);
struct rect ui_block_clip_rect(const struct ui_layout_tree *, ui_block, struct rect);

void ui_layout_solve(struct ui_layout_tree *, struct rect area);
void ui_layout_render(struct ui_layout_tree *, struct rect area);

struct ui_widget *ui_layout_find_id(const struct ui_layout_tree *, struct str id);
struct rect ui_layout_elem_rect(const struct ui_layout_tree *, struct str id);
void ui_layout_hover_tooltip(const struct ui_layout_tree *);
void ui_layout_free_widgets(struct ui_layout_tree *);
bool ui_layout_focus_cycle(
        const struct ui_layout_tree *,
        struct ui_widget *cur,
        bool reverse,
        struct ui_widget **out);
