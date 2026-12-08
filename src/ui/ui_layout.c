/* ui_layout.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & lifecycle
// -----------------------------------------------------------------------------

static struct ui_builder *ui_builder_cur = nullptr;

void ui_layout_tree_init(struct ui_layout_tree *tree, struct ui_panel *panel)
{
    assert(tree);
    *tree = (struct ui_layout_tree) {
        .root = ui_block_nil,
        .dirty = true,
        .panel = panel,
    };
}

void ui_layout_tree_free(struct ui_layout_tree *tree)
{
    if (!tree) return;
    arr_free(&tree->nodes);
    *tree = (struct ui_layout_tree) { .root = ui_block_nil };
}

void ui_layout_tree_clear(struct ui_layout_tree *tree)
{
    assert(tree);
    arr_clear(&tree->nodes);
    tree->root = ui_block_nil;
    tree->area = rect_nil();
    tree->dirty = true;
}

void ui_layout_tree_dirty(struct ui_layout_tree *tree)
{
    if (tree) tree->dirty = true;
}


// -----------------------------------------------------------------------------
// builder DSL
// -----------------------------------------------------------------------------

static ui_block ui_layout_alloc_node(
        struct ui_layout_tree *tree, enum ui_node_kind kind)
{
    assert(tree->nodes.len < ui_block_nil);
    ui_block ix = (ui_block) tree->nodes.len;
    struct ui_node *n = arr_add(&tree->nodes);
    *n = (struct ui_node) {
        .kind = kind,
        .visible = true,
        .parent = ui_block_nil,
        .first_child = ui_block_nil,
        .last_child = ui_block_nil,
        .next_sibling = ui_block_nil,
    };
    return ix;
}

static void ui_layout_append_child(
        struct ui_layout_tree *tree, ui_block parent_ix, ui_block child_ix)
{
    struct ui_node *p = &tree->nodes.v[parent_ix];
    struct ui_node *c = &tree->nodes.v[child_ix];
    c->parent = parent_ix;
    c->next_sibling = ui_block_nil;

    if (p->last_child == ui_block_nil)
        p->first_child = p->last_child = child_ix;
    else {
        tree->nodes.v[p->last_child].next_sibling = child_ix;
        p->last_child = child_ix;
    }
}

struct ui_builder *ui_builder_start(
        struct ui_builder *b, struct ui_layout_tree *tree)
{
    assert(b && tree);
    ui_layout_tree_clear(tree);

    ui_block root = ui_layout_alloc_node(tree, ui_node_col);
    tree->nodes.v[root].align = ui_align_stretch;
    tree->nodes.v[root].w = ui_grow(1.0f);
    tree->nodes.v[root].h = ui_grow(1.0f);
    tree->root = root;

    *b = (struct ui_builder) {
        .tree = tree,
        .depth = 1,
        .prev = ui_builder_cur,
    };
    b->stack[0] = root;
    ui_builder_cur = b;
    return b;
}

static void ui_node_forget_subtree(struct ui_layout_tree *, ui_block);

static void ui_layout_detach_subtree(struct ui_layout_tree *tree, ui_block ix)
{
    if (ix == ui_block_nil || ix >= tree->nodes.len) return;
    struct ui_node *n = &tree->nodes.v[ix];

    ui_block c = n->first_child;
    while (c != ui_block_nil) {
        ui_block next = tree->nodes.v[c].next_sibling;
        ui_layout_detach_subtree(tree, c);
        c = next;
    }

    if (n->kind == ui_node_item && n->widget) {
        struct ui_widget *w = n->widget;
        if (ui_widget_valid(w)) {
            w->tree = nullptr;
            w->node_ix = ui_widget_no_node;
        }
        n->widget = nullptr;
    }
    if (n->scroll) {
        struct ui_scroll *sc = n->scroll;
        if (ui_widget_valid(&sc->w)) {
            sc->w.tree = nullptr;
            sc->w.node_ix = ui_widget_no_node;
        }
        n->scroll = nullptr;
    }
    n->out_rect = nullptr;
    n->first_child = ui_block_nil;
    n->last_child = ui_block_nil;
    n->next_sibling = ui_block_nil;
    n->parent = ui_block_nil;
}

struct ui_builder *ui_builder_restart(
        struct ui_builder *b, struct ui_layout_tree *tree, ui_block blk)
{
    assert(b && tree && blk < tree->nodes.len);
    struct ui_node *n = &tree->nodes.v[blk];
    ui_block c = n->first_child;
    while (c != ui_block_nil) {
        ui_block next = tree->nodes.v[c].next_sibling;
        ui_node_forget_subtree(tree, c);
        ui_layout_detach_subtree(tree, c);
        c = next;
    }
    n->first_child = ui_block_nil;
    n->last_child = ui_block_nil;
    tree->dirty = true;

    *b = (struct ui_builder) {
        .tree = tree,
        .depth = 1,
        .prev = ui_builder_cur,
    };
    b->stack[0] = blk;
    ui_builder_cur = b;
    return b;
}

void ui_builder_end(struct ui_builder *b)
{
    assert(b && ui_builder_cur == b);
    assert(b->depth == 1);
    ui_builder_cur = b->prev;
    b->tree->dirty = true;
}

ui_block ui_builder_push(
        enum ui_node_kind kind, uint8_t ncols, struct ui_box_opts opts)
{
    struct ui_builder *b = ui_builder_cur;
    assert(b && b->depth > 0 && b->depth < ui_layout_depth_cap);

    ui_block ix = ui_layout_alloc_node(b->tree, kind);
    struct ui_node *n = &b->tree->nodes.v[ix];
    n->visible = !opts.hidden;
    n->align = opts.align;
    n->ncols = ncols;
    n->w = opts.w;
    n->h = opts.h;
    n->gap = opts.gap;
    n->gap_y = opts.gap_y;
    n->pad = opts.pad;
    n->scroll = opts.scroll;
    memcpy(n->cols, opts.cols, sizeof(n->cols));

    if (opts.scroll) {
        assert(ui_widget_valid(&opts.scroll->w));
        opts.scroll->w.tree = b->tree;
        opts.scroll->w.panel = b->tree->panel;
        opts.scroll->w.node_ix = ix;
    }

    ui_layout_append_child(b->tree, b->stack[b->depth - 1], ix);
    b->stack[b->depth++] = ix;

    if (opts.handle) *opts.handle = ix;
    return ix;
}

void ui_builder_pop(ui_block blk)
{
    struct ui_builder *b = ui_builder_cur;
    assert(b && b->depth > 1);
    assert(b->stack[b->depth - 1] == blk);
    b->depth--;
}

ui_block ui_builder_spacer(void)
{
    struct ui_builder *b = ui_builder_cur;
    assert(b && b->depth > 0);

    ui_block ix = ui_layout_alloc_node(b->tree, ui_node_spacer);
    struct ui_node *n = &b->tree->nodes.v[ix];
    n->w = ui_grow(1.0f);
    n->h = ui_grow(1.0f);

    ui_layout_append_child(b->tree, b->stack[b->depth - 1], ix);
    return ix;
}

ui_block ui_builder_item(void *elem, struct ui_item_opts opts)
{
    struct ui_builder *b = ui_builder_cur;
    struct ui_widget *w = elem;
    assert(b && b->depth > 0);
    assert(ui_widget_valid(w));

    ui_block ix = ui_layout_alloc_node(b->tree, ui_node_item);
    struct ui_node *n = &b->tree->nodes.v[ix];
    n->w = opts.w;
    n->h = opts.h;
    n->align = opts.align;
    n->col_span = opts.col_span;
    n->widget = w;

    w->tree = b->tree;
    w->panel = b->tree->panel;
    w->node_ix = ix;

    ui_layout_append_child(b->tree, b->stack[b->depth - 1], ix);
    return ix;
}

ui_block ui_builder_rect_slot(struct rect *out, struct ui_item_opts opts)
{
    struct ui_builder *b = ui_builder_cur;
    assert(b && b->depth > 0 && out);

    ui_block ix = ui_layout_alloc_node(b->tree, ui_node_custom);
    struct ui_node *n = &b->tree->nodes.v[ix];
    n->w = opts.w;
    n->h = opts.h;
    n->align = opts.align;
    n->col_span = opts.col_span;
    n->out_rect = out;

    ui_layout_append_child(b->tree, b->stack[b->depth - 1], ix);
    return ix;
}

ui_block ui_builder_section_push(
        void *elem, ui_block *content, bool open, struct ui_box_opts opts)
{
    ui_builder_item(elem, (struct ui_item_opts) { .align = ui_align_stretch });
    opts.handle = content;
    opts.hidden = !open;
    if (!opts.align) opts.align = ui_align_stretch;
    return ui_builder_push(ui_node_col, 0, opts);
}


// -----------------------------------------------------------------------------
// visibility & helpers
// -----------------------------------------------------------------------------

static bool ui_node_self_visible(const struct ui_layout_tree *tree, ui_block ix)
{
    const struct ui_node *n = &tree->nodes.v[ix];
    if (!n->visible) return false;
    if (n->kind == ui_node_item)
        return n->widget && n->widget->visible;
    return true;
}

static void ui_node_forget_subtree(struct ui_layout_tree *tree, ui_block ix)
{
    struct ui_node *n = &tree->nodes.v[ix];
    if (n->kind == ui_node_item && n->widget) {
        if (n->widget->ops && n->widget->ops->deactivate)
            n->widget->ops->deactivate(n->widget);
        ui_focus_forget(n->widget);
        ui_capture_release(n->widget);
    }
    if (n->scroll) {
        n->scroll->drag = (typeof(n->scroll->drag)) {0};
        ui_capture_release(&n->scroll->w);
    }

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling)
        ui_node_forget_subtree(tree, c);
}

void ui_block_visible(struct ui_layout_tree *tree, ui_block blk, bool visible)
{
    if (!tree || blk >= tree->nodes.len) return;
    if (tree->nodes.v[blk].visible == visible) return;

    tree->nodes.v[blk].visible = visible;
    tree->dirty = true;
    if (!visible) ui_node_forget_subtree(tree, blk);
}

bool ui_block_is_visible(const struct ui_layout_tree *tree, ui_block blk)
{
    if (!tree || blk >= tree->nodes.len) return false;

    for (ui_block it = blk; it != ui_block_nil; it = tree->nodes.v[it].parent) {
        if (!ui_node_self_visible(tree, it)) return false;
    }
    return true;
}

struct rect ui_block_rect(const struct ui_layout_tree *tree, ui_block blk)
{
    assert(tree && blk < tree->nodes.len);
    return tree->nodes.v[blk].rect;
}

struct rect ui_block_clip_rect(
        const struct ui_layout_tree *tree, ui_block blk, struct rect r)
{
    if (!tree || blk >= tree->nodes.len || r.w <= 0 || r.h <= 0) return rect_nil();

    for (ui_block it = blk; it != ui_block_nil; it = tree->nodes.v[it].parent) {
        if (!ui_node_self_visible(tree, it)) return rect_nil();
        const struct ui_node *n = &tree->nodes.v[it];
        if (!n->scroll) continue;

        struct rect vp = ui_scroll_viewport(n->scroll);
        unit x0 = locus_max(r.x, vp.x);
        unit y0 = locus_max(r.y, vp.y);
        unit x1 = locus_min(r.x + r.w, vp.x + vp.w);
        unit y1 = locus_min(r.y + r.h, vp.y + vp.h);
        if (x1 <= x0 || y1 <= y0) return rect_nil();
        r = make_rect(x0, y0, x1 - x0, y1 - y0);
    }
    return r;
}


// -----------------------------------------------------------------------------
// render & walkers
// -----------------------------------------------------------------------------

static void ui_layout_render_node(const struct ui_layout_tree *tree, ui_block ix)
{
    const struct ui_node *n = &tree->nodes.v[ix];
    if (!ui_node_self_visible(tree, ix)) return;

    if (n->kind == ui_node_item) {
        struct ui_widget *w = n->widget;
        if (w && w->ops && w->ops->render) w->ops->render(w);
        return;
    }

    if (n->scroll) render_clip_push(ui_scroll_viewport(n->scroll));

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling)
        ui_layout_render_node(tree, c);

    if (n->scroll) {
        render_clip_pop();
        ui_scroll_render(n->scroll);
    }
}

void ui_layout_render(struct ui_layout_tree *tree, struct rect area)
{
    assert(tree);
    ui_layout_solve(tree, area);
    if (tree->root == ui_block_nil || !tree->nodes.len) return;

    ui_layout_render_node(tree, tree->root);
}

static struct ui_widget *ui_layout_find_id_node(
        const struct ui_layout_tree *tree, ui_block ix, struct str id)
{
    if (ix == ui_block_nil || ix >= tree->nodes.len) return nullptr;
    const struct ui_node *n = &tree->nodes.v[ix];
    if (n->kind == ui_node_item && n->widget && n->widget->id &&
        str_eq(make_str_cstr(n->widget->id), id)) {
        return n->widget;
    }

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
        struct ui_widget *hit = ui_layout_find_id_node(tree, c, id);
        if (hit) return hit;
    }
    return nullptr;
}

struct ui_widget *ui_layout_find_id(const struct ui_layout_tree *tree, struct str id)
{
    if (!tree || !id.len || tree->root == ui_block_nil || !tree->nodes.len)
        return nullptr;
    return ui_layout_find_id_node(tree, tree->root, id);
}

struct rect ui_layout_elem_rect(const struct ui_layout_tree *tree, struct str id)
{
    return ui_widget_visible_rect(ui_layout_find_id(tree, id));
}

static struct ui_widget *ui_layout_hover_node(
        const struct ui_layout_tree *tree, ui_block ix)
{
    const struct ui_node *n = &tree->nodes.v[ix];
    if (!ui_node_self_visible(tree, ix)) return nullptr;

    if (n->kind == ui_node_item) {
        struct ui_widget *w = n->widget;
        if (w && !ui_str_empty(&w->tooltip) && ui_widget_hover(w))
            return w;
        return nullptr;
    }

    struct ui_widget *best = nullptr;
    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
        struct ui_widget *hit = ui_layout_hover_node(tree, c);
        if (hit) best = hit;
    }
    return best;
}

void ui_layout_hover_tooltip(const struct ui_layout_tree *tree)
{
    if (!tree || tree->root == ui_block_nil || !tree->nodes.len) return;
    if (tree->area.w <= 0 || tree->area.h <= 0) return;
    struct ui_widget *hit = ui_layout_hover_node(tree, tree->root);
    if (hit) ui_tooltip_set(hit->r, ui_str_s(ui_str_str(&hit->tooltip)));
    else if (ev_mouse_in(tree->area)) ui_tooltip_unset();
}

static void ui_layout_free_node_widgets(struct ui_layout_tree *tree, ui_block ix)
{
    if (ix == ui_block_nil || ix >= tree->nodes.len) return;
    struct ui_node *n = &tree->nodes.v[ix];

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling)
        ui_layout_free_node_widgets(tree, c);

    if (n->kind == ui_node_item && n->widget) {
        struct ui_widget *w = n->widget;
        n->widget = nullptr;
        if (ui_widget_valid(w) && w->ops && w->ops->free)
            w->ops->free(w);
    }
    else if (n->scroll) {
        struct ui_scroll *sc = n->scroll;
        n->scroll = nullptr;
        if (ui_widget_valid(&sc->w)) ui_scroll_free(sc);
    }
}

void ui_layout_free_widgets(struct ui_layout_tree *tree)
{
    if (!tree || tree->root == ui_block_nil || !tree->nodes.len) return;
    ui_layout_free_node_widgets(tree, tree->root);
}

struct ui_focus_scan
{
    struct ui_widget *cur;
    struct ui_widget *first;
    struct ui_widget *last;
    struct ui_widget *prev_of_cur;
    struct ui_widget *next_of_cur;
    bool seen_cur;
};

static void ui_layout_focus_walk(
        const struct ui_layout_tree *tree, ui_block ix, struct ui_focus_scan *st)
{
    const struct ui_node *n = &tree->nodes.v[ix];
    if (!ui_node_self_visible(tree, ix)) return;

    if (n->kind == ui_node_item) {
        struct ui_widget *w = n->widget;
        if (!w || !ui_widget_active(w) || !w->tabbable) return;

        if (!st->first) st->first = w;
        if (st->seen_cur && !st->next_of_cur) st->next_of_cur = w;
        if (w == st->cur) {
            st->seen_cur = true;
            st->prev_of_cur = st->last;
        }
        st->last = w;
        return;
    }

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling)
        ui_layout_focus_walk(tree, c, st);
}

bool ui_layout_focus_cycle(
        const struct ui_layout_tree *tree,
        struct ui_widget *cur,
        bool reverse,
        struct ui_widget **out)
{
    assert(out);
    *out = nullptr;
    if (!tree || tree->root == ui_block_nil || !tree->nodes.len) return false;

    struct ui_focus_scan st = { .cur = cur };
    ui_layout_focus_walk(tree, tree->root, &st);
    if (!st.first) return false;

    if (!cur || !st.seen_cur)
        *out = reverse ? st.last : st.first;
    else if (!reverse)
        *out = st.next_of_cur ? st.next_of_cur : st.first;
    else
        *out = st.prev_of_cur ? st.prev_of_cur : st.last;

    return true;
}
