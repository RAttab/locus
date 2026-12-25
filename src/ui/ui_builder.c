/* ui_builder.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & node helpers
// -----------------------------------------------------------------------------

static struct ui_builder *ui_builder_cur = nullptr;

static bool ui_widget_is_color(const struct ui_widget *w);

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

    if (n->kind == ui_node_subtree && n->ref.sub) {
        ui_layout_tree_detach(n->ref.sub);
        n->ref.sub = nullptr;
    }
    if (n->kind == ui_node_item && n->ref.widget) {
        struct ui_widget *w = n->ref.widget;
        bool owned = n->owned;
        ui_layout_detach_widget(w);
        n->ref.widget = nullptr;
        n->owned = false;
        if (owned && ui_widget_valid(w)) {
            if (w->ops && w->ops->free) w->ops->free(w);
            else ui_widget_free(w);
            mem_free(w);
        }
    }
    if (n->ref.scroll) {
        ui_layout_detach_widget(&n->ref.scroll->w);
        n->ref.scroll = nullptr;
    }
    n->prefix = nullptr;
    n->local = (typeof(n->local)) {0};
    n->mounted = (typeof(n->mounted)) {0};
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

static const char *ui_builder_active_prefix(
        const struct ui_layout_tree *tree, ui_node node)
{
    for (ui_node it = node; it != ui_node_nil; it = tree->nodes.v[it].tree.parent) {
        const char *p = tree->nodes.v[it].prefix;
        if (p && p[0] != '\0') return p;
    }
    return nullptr;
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
    n->prefix = ui_builder_active_prefix(tree, node);
    ui_layout_tree_dirty(tree);

    return ui_builder_begin_at(b, tree, node);
}

void ui_builder_end(struct ui_builder *b)
{
    if (!b || ui_builder_cur != b) return;
    assert(b->depth == 1);
    ui_builder_cur = nullptr;
    if (b->tree->host.tree) ui_layout_sync_mount(b->tree);
    ui_layout_tree_dirty(b->tree);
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
    n->box.gap.x = opts.gap;
    n->box.gap.y = opts.gap_y;
    n->box.pad = opts.pad;
    n->box.bg = opts.bg;
    n->box.border = opts.border;
    n->box.radius = opts.radius;
    n->grid.ncols = ncols;
    memcpy(n->grid.cols, opts.cols, sizeof(n->grid.cols));
    n->ref.scroll = opts.scroll;

    const char *parent_prefix = ui_builder_active_prefix(b->tree, b->stack[b->depth - 1]);
    if (opts.id_prefix && opts.id_prefix[0] != '\0') {
        n->prefix = (parent_prefix && parent_prefix[0] != '\0')
            ? ui_layout_intern_cat(
                    b->tree, make_str_cstr(parent_prefix), make_str_cstr(opts.id_prefix))
            : ui_layout_intern_cat(b->tree, make_str_cstr(opts.id_prefix), str_nil());
    }
    else {
        n->prefix = parent_prefix;
    }

    if (opts.scroll) ui_layout_attach_widget(&opts.scroll->w, b->tree, ix);

    ui_layout_append_child(b->tree, b->stack[b->depth - 1], ix);
    b->help_col[b->depth] = false;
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
    struct ui_node *n = &tree->nodes.v[ix];
    n->ref.widget = w;
    ui_layout_attach_widget(w, tree, ix);

    const char *prefix = ui_builder_active_prefix(tree, ui_builder_cur->stack[ui_builder_cur->depth - 1]);
    if (w->id && w->id[0] != '\0') {
        n->local.id = (prefix && prefix[0] != '\0')
            ? ui_layout_intern_cat(tree, make_str_cstr(prefix), make_str_cstr(w->id))
            : w->id;
    }
    if (ui_widget_is_color(w) && n->local.id && n->local.id[0] != '\0') {
        struct str nid = make_str_cstr(n->local.id);
        n->local.swatch = ui_layout_intern_cat(tree, nid, str_lit(".swatch"));
        n->local.popover = ui_layout_intern_cat(tree, nid, str_lit(".popover"));
    }
    n->mounted = n->local;
    return ix;
}

ui_node ui_builder_rect_slot(struct rect *out, struct ui_item_opts opts)
{
    assert(out);

    ui_node ix = ui_builder_leaf(ui_node_custom, opts);
    ui_builder_cur->tree->nodes.v[ix].ref.rect = out;
    return ix;
}

ui_node ui_builder_sublayout(struct ui_layout_tree *sub, struct ui_box_opts opts)
{
    struct ui_builder *b = ui_builder_cur;
    assert(b && b->depth > 0);

    ui_node ix = ui_layout_alloc_node(b->tree, ui_node_subtree);
    struct ui_node *n = &b->tree->nodes.v[ix];
    n->visible = !opts.hidden;
    n->box.align = opts.align;
    n->box.w = opts.w;
    n->box.h = opts.h;
    n->box.pad = opts.pad;
    n->box.bg = opts.bg;
    n->box.border = opts.border;
    n->box.radius = opts.radius;
    n->ref.scroll = opts.scroll;

    const char *parent_prefix = ui_builder_active_prefix(b->tree, b->stack[b->depth - 1]);
    if (opts.id_prefix && opts.id_prefix[0] != '\0') {
        n->prefix = (parent_prefix && parent_prefix[0] != '\0')
            ? ui_layout_intern_cat(
                    b->tree, make_str_cstr(parent_prefix), make_str_cstr(opts.id_prefix))
            : ui_layout_intern_cat(b->tree, make_str_cstr(opts.id_prefix), str_nil());
    }
    else {
        n->prefix = parent_prefix;
    }

    if (opts.scroll) ui_layout_attach_widget(&opts.scroll->w, b->tree, ix);

    ui_layout_append_child(b->tree, b->stack[b->depth - 1], ix);
    if (sub) ui_layout_attach_sublayout(b->tree, ix, sub);

    if (opts.handle) *opts.handle = ix;
    return ix;
}

ui_node ui_builder_section_push(
        void *elem, ui_node *content, bool open, struct ui_box_opts opts)
{
    if (opts.help && opts.help[0] != '\0') {
        ui_node row = ui_builder_push(ui_node_row, 0, (struct ui_box_opts) {
            .w = ui_grow(1),
            .gap = ui_gap_xs,
            .align = ui_align_center,
        });
        ui_builder_item(elem, (struct ui_item_opts) { .w = ui_grow(1) });
        ui_builder_help((struct ui_help_opts) { .text = opts.help });
        ui_builder_pop(row);
    }
    else {
        ui_builder_item(elem, (struct ui_item_opts) { .align = ui_align_stretch });
    }
    opts.help = nullptr;
    opts.handle = content;
    opts.hidden = !open;
    if (!opts.align) opts.align = ui_align_stretch;
    return ui_builder_push(ui_node_col, 0, opts);
}

ui_node ui_builder_text(struct ui_label_opts opts)
{
    struct ui_label *lbl = mem_alloc_t(lbl);
    *lbl = ui_label_new(opts);
    ui_node ix = ui_builder_item(lbl, (struct ui_item_opts) { .align = opts.align });
    ui_builder_cur->tree->nodes.v[ix].owned = true;
    return ix;
}

ui_node ui_builder_help(struct ui_help_opts opts)
{
    struct ui_help *help = mem_alloc_t(help);
    *help = ui_help_new(opts);
    ui_node ix = ui_builder_item(help, (struct ui_item_opts) { .align = ui_align_center });
    ui_builder_cur->tree->nodes.v[ix].owned = true;
    return ix;
}

ui_node ui_builder_rule(struct ui_sep_opts opts)
{
    struct ui_sep *sep = mem_alloc_t(sep);
    bool vert = (opts.orient == ui_sep_vert);
    *sep = vert ? ui_sep_new(opts) : ui_sep_section_new(opts);
    ui_node ix = ui_builder_item(sep, vert
            ? (struct ui_item_opts) { .h = ui_grow(1) }
            : (struct ui_item_opts) { .w = ui_grow(1) });
    ui_builder_cur->tree->nodes.v[ix].owned = true;
    return ix;
}

ui_node ui_builder_form_push(struct ui_len lbl_w, struct ui_box_opts opts)
{
    if (opts.w.kind == ui_len_fit && opts.w.px == 0 && opts.w.min == 0 && opts.w.max == 0)
        opts.w = ui_grow(1);
    if (!opts.gap) opts.gap = ui_gap_sm;
    if (!opts.gap_y) opts.gap_y = ui_gap_sm;
    if (!opts.align) opts.align = ui_align_center;
    opts.cols[0] = lbl_w;
    opts.cols[1] = ui_grow(1);
    ui_node ix = ui_builder_push(ui_node_grid, 2, opts);
    ui_builder_cur->help_col[ui_builder_cur->depth - 1] = opts.help_col;
    return ix;
}

ui_node ui_builder_field(const char *label, void *elem, struct ui_item_opts opts)
{
    ui_builder_text((struct ui_label_opts) {
        .text = label,
        .variant = ui_label_small,
    });
    if (opts.w.kind == ui_len_fit && opts.w.px == 0 && opts.w.min == 0 && opts.w.max == 0)
        opts.w = ui_grow(1);

    struct ui_builder *b = ui_builder_cur;
    bool has_help = opts.help && opts.help[0] != '\0';
    bool reserve_help = b->help_col[b->depth - 1];
    if (!has_help && !reserve_help)
        return ui_builder_item(elem, opts);

    const char *help = opts.help;
    uint8_t span = opts.col_span;
    opts.help = nullptr;
    opts.col_span = 0;

    ui_node row = ui_builder_push(ui_node_row, 0, (struct ui_box_opts) {
        .w = ui_grow(1),
        .gap = ui_gap_xs,
        .align = ui_align_center,
    });
    b->tree->nodes.v[row].grid.span = span;

    ui_node ix = ui_builder_item(elem, opts);
    if (has_help) {
        ui_builder_help((struct ui_help_opts) { .text = help });
    }
    else {
        ui_node pad = ui_builder_push(ui_node_row, 0, (struct ui_box_opts) {
            .w = ui_px(ui_help_box_px),
            .h = ui_px(1),
        });
        ui_builder_pop(pad);
    }
    ui_builder_pop(row);
    return ix;
}
