/* ui_layout.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// len & sizing
// -----------------------------------------------------------------------------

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
    union { unit px; float val; };
    unit min, max;
};

static inline struct ui_len ui_fit(void)
{
    return (struct ui_len) { .kind = ui_len_fit };
}

static inline struct ui_len ui_px(unit px)
{
    return (struct ui_len) { .kind = ui_len_px, .px = px };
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

enum ui_node_kind : uint8_t
{
    ui_node_col = 0,
    ui_node_row,
    ui_node_grid,
    ui_node_spacer,
    ui_node_item,
    ui_node_custom,
    ui_node_subtree,
};

struct ui_str_slab;

struct ui_node
{
    enum ui_node_kind kind;
    bool visible;
    bool owned;

    const char *prefix;
    struct
    {
        const char *id;
        const char *swatch;
        const char *popover;
    } local, mounted;

    struct
    {
        struct ui_len w, h;
        enum ui_align align;
        struct { unit x, y; } gap;
        struct dim pad;
        struct rgba bg, border;
        float radius;
    } box;

    struct
    {
        uint8_t ncols;
        uint8_t span;
        struct ui_len cols[ui_grid_max_cols];
    } grid;

    struct
    {
        ui_node parent;
        ui_node first;
        ui_node last;
        ui_node next;
    } tree;

    struct
    {
        struct ui_widget *widget;
        struct rect *rect;
        struct ui_scroll *scroll;
        struct ui_layout_tree *sub;
    } ref;

    struct
    {
        struct dim content;
        struct dim measured;
        struct rect rect;
    } out;
};

struct ui_layout_tree
{
    arr(struct ui_node) nodes;
    struct { struct ui_str_slab *id, *mount; } slabs;
    ui_node root;
    struct rect area;
    bool dirty;
    struct ui_panel *panel;

    struct
    {
        struct ui_layout_tree *tree;
        ui_node node;
    } host;
};

void ui_layout_tree_init(struct ui_layout_tree *, struct ui_panel *);
void ui_layout_tree_free(struct ui_layout_tree *);
void ui_layout_tree_clear(struct ui_layout_tree *);
void ui_layout_tree_dirty(struct ui_layout_tree *);
void ui_layout_tree_detach(struct ui_layout_tree *);
void ui_layout_set_sublayout(struct ui_layout_tree *, ui_node, struct ui_layout_tree *sub);
void ui_layout_deactivate(struct ui_layout_tree *);
void ui_layout_close(void);

static inline struct ui_layout_tree *ui_node_active_sub(const struct ui_node *n)
{
    if (!n || n->kind != ui_node_subtree) return nullptr;
    struct ui_layout_tree *sub = n->ref.sub;
    return (sub && sub->root != ui_node_nil && sub->nodes.len) ? sub : nullptr;
}


// -----------------------------------------------------------------------------
// nodes, solver & walkers
// -----------------------------------------------------------------------------

void ui_node_visible(struct ui_layout_tree *, ui_node, bool visible);
bool ui_node_is_visible(const struct ui_layout_tree *, ui_node);
void ui_node_set_w(struct ui_layout_tree *, ui_node, struct ui_len);
void ui_node_set_h(struct ui_layout_tree *, ui_node, struct ui_len);
void ui_node_set_gap(struct ui_layout_tree *, ui_node, unit gap);
bool ui_node_parent_kind(const struct ui_layout_tree *, ui_node, enum ui_node_kind *out);
struct rect ui_node_rect(const struct ui_layout_tree *, ui_node);
struct rect ui_node_clip_rect(const struct ui_layout_tree *, ui_node, struct rect);

void ui_layout_solve(struct ui_layout_tree *, struct rect area);
void ui_layout_event(struct ui_layout_tree *);
void ui_layout_scroll_event(struct ui_layout_tree *);
void ui_layout_render(struct ui_layout_tree *, struct rect area);

typedef arr(const char *) ui_id_arr;
typedef void (*ui_section_visit_fn)(void *ctx, struct str id, struct ui_section *);

ui_node ui_layout_find_id_node(const struct ui_layout_tree *, struct str id);
struct ui_widget *ui_layout_find_id(const struct ui_layout_tree *, struct str id);
void ui_layout_list_ids(const struct ui_layout_tree *, ui_id_arr *out);
void ui_layout_visit_sections(
        struct ui_layout_tree *, ui_section_visit_fn fn, void *ctx);
struct rect ui_layout_elem_rect(const struct ui_layout_tree *, struct str id);
void ui_layout_hover_tooltip(const struct ui_layout_tree *);
void ui_layout_free_widgets(struct ui_layout_tree *);
bool ui_layout_focus_cycle(
        const struct ui_layout_tree *,
        struct ui_widget *cur,
        bool reverse,
        struct ui_widget **out);
