/* ui_builder.h
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// builder DSL
// -----------------------------------------------------------------------------

struct ui_box_opts
{
    struct ui_len w, h;
    unit gap, gap_y;
    struct dim pad;
    struct rgba bg, border;
    float radius;
    enum ui_align align;
    bool hidden;
    bool help_col;
    ui_node *handle;
    struct ui_len cols[ui_grid_max_cols];
    struct ui_scroll *scroll;
    const char *id_prefix;
    const char *help;
};

struct ui_item_opts
{
    struct ui_len w, h;
    enum ui_align align;
    uint8_t col_span;
    const char *help;
};

struct ui_builder
{
    struct ui_layout_tree *tree;
    ui_node stack[ui_layout_depth_cap];
    bool help_col[ui_layout_depth_cap];
    size_t depth;
    bool done;
};

struct ui_builder_scope
{
    ui_node node;
    bool done;
};

bool ui_builder_start(struct ui_builder *, struct ui_layout_tree *);
bool ui_builder_restart(struct ui_builder *, struct ui_layout_tree *, ui_node);
void ui_builder_end(struct ui_builder *);

ui_node ui_builder_push(enum ui_node_kind, uint8_t ncols, struct ui_box_opts);
void ui_builder_pop(ui_node);
void ui_builder_scope_end(struct ui_builder_scope *);
ui_node ui_builder_spacer(void);
ui_node ui_builder_item(void *elem, struct ui_item_opts);
ui_node ui_builder_rect_slot(struct rect *out, struct ui_item_opts);
ui_node ui_builder_sublayout(struct ui_layout_tree *sub, struct ui_box_opts);
ui_node ui_builder_section_push(void *elem, ui_node *content, bool open, struct ui_box_opts);
ui_node ui_builder_text(struct ui_label_opts);
ui_node ui_builder_help(struct ui_help_opts);
ui_node ui_builder_rule(struct ui_sep_opts);
ui_node ui_builder_form_push(struct ui_len lbl_w, struct ui_box_opts);
ui_node ui_builder_field(const char *label, void *elem, struct ui_item_opts);

static inline struct ui_len ui_form_col0_len(struct ui_len len) { return len; }
static inline struct ui_len ui_form_col0_px(unit px) { return px > 0 ? ui_px(px) : ui_fit(); }

#define ui_layout_build_tree_impl(tree_, ub)                            \
    for (locus_cleanup(ui_builder_end) struct ui_builder ub = {0};      \
         !ub.done && ui_builder_start(&ub, (tree_));                    \
         ub.done = true)

#define ui_layout_build_tree(tree) \
    ui_layout_build_tree_impl((tree), locus_unique(ui_b))

#define ui_layout_build(panel) \
    ui_layout_build_tree(ui_panel_layout(panel))

#define ui_layout_rebuild_impl(tree_, node_, ub)                        \
    for (locus_cleanup(ui_builder_end) struct ui_builder ub = {0};      \
         !ub.done && ui_builder_restart(&ub, (tree_), (node_));         \
         ub.done = true)

#define ui_layout_rebuild(tree, node) \
    ui_layout_rebuild_impl((tree), (node), locus_unique(ui_b))

#define ui_box_impl(kind_, ncols_, us, ...)                                     \
    for (locus_cleanup(ui_builder_scope_end) struct ui_builder_scope us = {     \
             .node = ui_builder_push(                                           \
                     (kind_), (ncols_), (struct ui_box_opts) { __VA_ARGS__ }),  \
         }; !us.done; us.done = true)

#define ui_col(...) \
    ui_box_impl(ui_node_col, 0, locus_unique(ui_n), __VA_ARGS__)

#define ui_row(...) \
    ui_box_impl(ui_node_row, 0, locus_unique(ui_n), __VA_ARGS__)

#define ui_grid(ncols, ...) \
    ui_box_impl(ui_node_grid, (ncols), locus_unique(ui_n), __VA_ARGS__)

#define ui_spacer() \
    ui_builder_spacer()

#define ui_item(widget, ...) \
    ui_builder_item((widget), (struct ui_item_opts) { __VA_ARGS__ })

#define ui_rect_slot(rect_ptr, ...) \
    ui_builder_rect_slot((rect_ptr), (struct ui_item_opts) { __VA_ARGS__ })

#define ui_sublayout(sub_tree, ...) \
    ui_builder_sublayout((sub_tree), (struct ui_box_opts) { __VA_ARGS__ })

#define ui_section_impl(sec_, usec, us, ...)                                    \
    for (struct ui_section *usec = (sec_); usec; usec = nullptr)                \
        for (locus_cleanup(ui_builder_scope_end) struct ui_builder_scope us = { \
                 .node = ui_builder_section_push(                               \
                         usec, &usec->content, usec->open,                      \
                         (struct ui_box_opts) { __VA_ARGS__ }),                 \
             }; !us.done; us.done = true)

#define ui_section(sec, ...) \
    ui_section_impl((sec), locus_unique(ui_sec), locus_unique(ui_n), __VA_ARGS__)

#define ui_text(s, ...) \
    ui_builder_text((struct ui_label_opts) { .text = (s) __VA_OPT__(,) __VA_ARGS__ })

#define ui_help(s, ...) \
    ui_builder_help((struct ui_help_opts) { .text = (s) __VA_OPT__(,) __VA_ARGS__ })

#define ui_header(s, ...) \
    ui_builder_text((struct ui_label_opts) { \
        .text = (s), .variant = ui_label_header __VA_OPT__(,) __VA_ARGS__ })

#define ui_rule(...) \
    ui_builder_rule((struct ui_sep_opts) { __VA_ARGS__ })

#define ui_form_impl(lbl_w_, us, ...)                                           \
    for (locus_cleanup(ui_builder_scope_end) struct ui_builder_scope us = {     \
             .node = ui_builder_form_push(                                      \
                     _Generic((lbl_w_),                                         \
                             struct ui_len: ui_form_col0_len,                   \
                             default: ui_form_col0_px)(lbl_w_),                 \
                     (struct ui_box_opts) { __VA_ARGS__ }),                     \
         }; !us.done; us.done = true)

#define ui_form(lbl_w, ...) \
    ui_form_impl((lbl_w), locus_unique(ui_n), __VA_ARGS__)

#define ui_field(lbl, elem, ...) \
    ui_builder_field((lbl), (elem), (struct ui_item_opts) { __VA_ARGS__ })
