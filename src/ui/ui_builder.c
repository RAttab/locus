/* ui_builder.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & node helpers
// -----------------------------------------------------------------------------

static struct ui_builder *ui_builder_cur = nullptr;

static void ui_builder_close(void)
{
    ui_builder_cur = nullptr;
}

static ui_node ui_layout_alloc_node(
        struct ui_layout_tree *tree, enum ui_node_kind kind)
{
    assert(tree->nodes.len < ui_node_nil);
    ui_node ix = (ui_node) tree->nodes.len;
    struct ui_node *n = arr_add(&tree->nodes);
    *n = (struct ui_node) {
        .kind = kind,
        .visible = true,
        .tree = {
            .parent = ui_node_nil,
            .first = ui_node_nil,
            .last = ui_node_nil,
            .next = ui_node_nil,
        },
    };
    return ix;
}

static void ui_layout_append_child(
        struct ui_layout_tree *tree, ui_node parent_ix, ui_node child_ix)
{
    struct ui_node *p = &tree->nodes.v[parent_ix];
    struct ui_node *c = &tree->nodes.v[child_ix];
    c->tree.parent = parent_ix;
    c->tree.next = ui_node_nil;

    if (p->tree.last == ui_node_nil)
        p->tree.first = p->tree.last = child_ix;
    else {
        tree->nodes.v[p->tree.last].tree.next = child_ix;
        p->tree.last = child_ix;
    }
}

static inline void ui_layout_attach_widget(
        struct ui_widget *w, struct ui_layout_tree *tree, ui_node node)
{
    assert(ui_widget_valid(w));
    w->tree = tree;
    w->panel = tree->panel;
    w->node = node;
}

static void ui_layout_detach_widget(struct ui_widget *w)
{
    if (!ui_widget_valid(w)) return;
    if (w->ops && w->ops->detach) w->ops->detach(w);
    w->tree = nullptr;
    w->panel = nullptr;
    w->node = ui_node_nil;
}

static void ui_layout_detach_subtree(struct ui_layout_tree *tree, ui_node ix)
{
    if (ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    struct ui_node *n = &tree->nodes.v[ix];

    ui_node c = n->tree.first;
    while (c != ui_node_nil) {
        ui_node next = tree->nodes.v[c].tree.next;
        ui_layout_detach_subtree(tree, c);
        c = next;
    }

    if (n->kind == ui_node_item && n->ref.widget) {
        ui_layout_detach_widget(n->ref.widget);
        n->ref.widget = nullptr;
    }
    if (n->ref.scroll) {
        ui_layout_detach_widget(&n->ref.scroll->w);
        n->ref.scroll = nullptr;
    }
    n->ref.rect = nullptr;
    n->tree.first = ui_node_nil;
    n->tree.last = ui_node_nil;
    n->tree.next = ui_node_nil;
    n->tree.parent = ui_node_nil;
}


// -----------------------------------------------------------------------------
// builder DSL
// -----------------------------------------------------------------------------

static bool ui_builder_begin_at(
        struct ui_builder *b, struct ui_layout_tree *tree, ui_node root)
{
    *b = (struct ui_builder) { .tree = tree, .depth = 1 };
    b->stack[0] = root;
    ui_builder_cur = b;
    return true;
}

bool ui_builder_start(
        struct ui_builder *b, struct ui_layout_tree *tree)
{
    assert(b && tree && !ui_builder_cur);
    ui_layout_tree_clear(tree);

    ui_node root = ui_layout_alloc_node(tree, ui_node_col);
    tree->nodes.v[root].box.align = ui_align_stretch;
    tree->nodes.v[root].box.w = ui_grow(1.0f);
    tree->nodes.v[root].box.h = ui_grow(1.0f);
    tree->root = root;

    return ui_builder_begin_at(b, tree, root);
}

bool ui_builder_restart(
        struct ui_builder *b, struct ui_layout_tree *tree, ui_node node)
{
    assert(b && tree && node < tree->nodes.len && !ui_builder_cur);
    struct ui_node *n = &tree->nodes.v[node];
    ui_node c = n->tree.first;
    while (c != ui_node_nil) {
        ui_node next = tree->nodes.v[c].tree.next;
        ui_node_deactivate(tree, c);
        ui_layout_detach_subtree(tree, c);
        c = next;
    }
    n->tree.first = ui_node_nil;
    n->tree.last = ui_node_nil;
    tree->dirty = true;

    return ui_builder_begin_at(b, tree, node);
}

void ui_builder_end(struct ui_builder *b)
{
    if (!b || ui_builder_cur != b) return;
    assert(b->depth == 1);
    ui_builder_cur = nullptr;
    b->tree->dirty = true;
}

ui_node ui_builder_push(
        enum ui_node_kind kind, uint8_t ncols, struct ui_box_opts opts)
{
    struct ui_builder *b = ui_builder_cur;
    assert(b && b->depth > 0 && b->depth < ui_layout_depth_cap);
    if (kind == ui_node_grid) assert(ncols >= 1 && ncols <= ui_grid_max_cols);

    ui_node ix = ui_layout_alloc_node(b->tree, kind);
    struct ui_node *n = &b->tree->nodes.v[ix];
    n->visible = !opts.hidden;
    n->box.align = opts.align;
    n->box.w = opts.w;
    n->box.h = opts.h;
    n->box.gap = opts.gap;
    n->box.gap_y = opts.gap_y;
    n->box.pad = opts.pad;
    n->box.bg = opts.bg;
    n->box.border = opts.border;
    n->box.radius = opts.radius;
    n->grid.ncols = ncols;
    memcpy(n->grid.cols, opts.cols, sizeof(n->grid.cols));
    n->ref.scroll = opts.scroll;

    if (opts.scroll) ui_layout_attach_widget(&opts.scroll->w, b->tree, ix);

    ui_layout_append_child(b->tree, b->stack[b->depth - 1], ix);
    b->stack[b->depth++] = ix;

    if (opts.handle) *opts.handle = ix;
    return ix;
}

void ui_builder_pop(ui_node node)
{
    struct ui_builder *b = ui_builder_cur;
    assert(b && b->depth > 1);
    assert(b->stack[b->depth - 1] == node);
    b->depth--;
}

void ui_builder_scope_end(struct ui_builder_scope *s)
{
    if (s && s->node != ui_node_nil) {
        ui_builder_pop(s->node);
        s->node = ui_node_nil;
    }
}

ui_node ui_builder_spacer(void)
{
    struct ui_builder *b = ui_builder_cur;
    assert(b && b->depth > 0);

    ui_node ix = ui_layout_alloc_node(b->tree, ui_node_spacer);
    struct ui_node *n = &b->tree->nodes.v[ix];
    n->box.w = ui_grow(1.0f);
    n->box.h = ui_grow(1.0f);

    ui_layout_append_child(b->tree, b->stack[b->depth - 1], ix);
    return ix;
}

static ui_node ui_builder_leaf(enum ui_node_kind kind, struct ui_item_opts opts)
{
    struct ui_builder *b = ui_builder_cur;
    assert(b && b->depth > 0);

    ui_node ix = ui_layout_alloc_node(b->tree, kind);
    struct ui_node *n = &b->tree->nodes.v[ix];
    n->box.w = opts.w;
    n->box.h = opts.h;
    n->box.align = opts.align;
    n->grid.span = opts.col_span;

    ui_layout_append_child(b->tree, b->stack[b->depth - 1], ix);
    return ix;
}

ui_node ui_builder_item(void *elem, struct ui_item_opts opts)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));

    ui_node ix = ui_builder_leaf(ui_node_item, opts);
    struct ui_layout_tree *tree = ui_builder_cur->tree;
    tree->nodes.v[ix].ref.widget = w;
    ui_layout_attach_widget(w, tree, ix);
    return ix;
}

ui_node ui_builder_rect_slot(struct rect *out, struct ui_item_opts opts)
{
    assert(out);

    ui_node ix = ui_builder_leaf(ui_node_custom, opts);
    ui_builder_cur->tree->nodes.v[ix].ref.rect = out;
    return ix;
}

ui_node ui_builder_section_push(
        void *elem, ui_node *content, bool open, struct ui_box_opts opts)
{
    ui_builder_item(elem, (struct ui_item_opts) { .align = ui_align_stretch });
    opts.handle = content;
    opts.hidden = !open;
    if (!opts.align) opts.align = ui_align_stretch;
    return ui_builder_push(ui_node_col, 0, opts);
}
