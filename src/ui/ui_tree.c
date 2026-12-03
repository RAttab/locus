/* ui_tree.c
   Rémi Attab (remi.attab@gmail.com), 15 Sep 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_tree_style_default(struct ui_style *s)
{
    s->tree = (struct ui_tree_style) {
        .indent = 16,
        .idle = {
            .font = s->font.base,
            .fg = s->rgba.fg,
            .bg = s->rgba.bg,
        },

        .hover = {
            .font = s->font.base,
            .fg = s->rgba.fg,
            .bg = s->rgba.list.hover,
        },

        .selected = {
            .font = s->font.bold,
            .fg = s->rgba.fg,
            .bg = s->rgba.list.selected,
        },
    };
}


// -----------------------------------------------------------------------------
// tree
// -----------------------------------------------------------------------------

static unit ui_tree_toggle_w(const struct ui_tree *tree)
{
    unit plus_w = font_measure(tree->s.idle.font, str_lit("+")).w;
    unit minus_w = font_measure(tree->s.idle.font, str_lit("-")).w;
    unit gap = font_metrics(tree->s.idle.font).space_w / 2;
    return locus_max(plus_w, minus_w) + locus_max(gap, (unit) 4);
}

struct ui_tree ui_tree_new(struct dim dim, size_t chars)
{
    const struct ui_tree_style *s = &ui_st.tree;
    struct font_metrics m = font_metrics(s->idle.font);
    struct font_metrics ms = font_metrics(s->selected.font);
    struct dim cell = make_dim(m.mono_w, locus_max(m.line_h, ms.line_h));

    return (struct ui_tree) {
        .w = make_ui_widget(dim),
        .s = *s,

        .scroll = ui_scroll_new(dim, cell),
        .chars = chars,

        .nodes = {0},

        .selected = 0,
        .open = nullptr,
        .path = nullptr,
    };
}

void ui_tree_free(struct ui_tree *tree)
{
    ui_focus_unregister(&tree->w);
    ui_scroll_free(&tree->scroll);

    for (size_t i = 0; i < tree->nodes.cap; ++i)
        strbuf_free(&tree->nodes.v[i].str);

    arr_free(&tree->nodes);
    hset_free(tree->open);
    hset_free(tree->path);
    *tree = (struct ui_tree) {0};
}


struct ui_tree_node *ui_tree_at(struct ui_tree *tree, ui_tree_node index)
{
    if (!tree->nodes.len && !index) return nullptr;
    assert(index < tree->nodes.len);
    return &tree->nodes.v[index];
}

ui_tree_node ui_tree_user(struct ui_tree *tree, uint64_t user)
{
    for (size_t i = 0; i < tree->nodes.len; ++i) {
        if (tree->nodes.v[i].user == user) return (ui_tree_node) i;
    }
    return ui_tree_node_nil;
}

void ui_tree_deselect(struct ui_tree *tree)
{
    hset_clear(tree->path);
    tree->selected = 0;
}

ui_tree_node ui_tree_select(struct ui_tree *tree, uint64_t user)
{
    hset_clear(tree->path);
    ui_tree_node index = ui_tree_user(tree, user);
    if (index == ui_tree_node_nil) { tree->selected = 0; return index; }

    struct ui_tree_node *node = &tree->nodes.v[index];
    tree->selected = user;

    while (true) {
        if (!node->leaf) {
            node->open = true;
            tree->open = hset_put(tree->open, node->user);
        }

        if (node->parent == ui_tree_node_nil) break;
        node = &tree->nodes.v[node->parent];
    }

    return index;
}

void ui_tree_clear(struct ui_tree *tree)
{
    for (size_t i = 0; i < tree->nodes.len; ++i)
        strbuf_clear(&tree->nodes.v[i].str);
    arr_clear(&tree->nodes);
}

ui_tree_node ui_tree_index(struct ui_tree *tree)
{
    assert(tree->nodes.len < ui_tree_node_nil);
    return (ui_tree_node) tree->nodes.len;
}

struct strbuf *ui_tree_add(
        struct ui_tree *tree, ui_tree_node parent, uint64_t user)
{
    assert(user);
    assert(tree->nodes.len < ui_tree_node_nil);
    assert(parent == ui_tree_node_nil || parent < tree->nodes.len);

    struct ui_tree_node *node = arr_add(&tree->nodes);
    node->leaf = true;
    node->open = hset_test(tree->open, user);
    node->depth = 0;
    node->user = user;
    node->parent = parent;

    if (!node->str.cap && tree->chars)
        strbuf_reserve(&node->str, tree->chars + 1);
    strbuf_clear(&node->str);

    if (parent != ui_tree_node_nil) {
        struct ui_tree_node *parent_node = &tree->nodes.v[parent];
        parent_node->leaf = false;
        node->depth = parent_node->depth + 1;
    }

    hset_clear(tree->path);
    return &node->str;
}

static ui_tree_node ui_tree_next(struct ui_tree *tree, ui_tree_node index)
{
    if (index >= tree->nodes.len) return ui_tree_node_nil;

    struct ui_tree_node *parent = &tree->nodes.v[index];
    index++;
    if (parent->open) return index;

    while (index < tree->nodes.len) {
        if (tree->nodes.v[index].depth <= parent->depth) break;
        index++;
    }

    return index < tree->nodes.len ? index : ui_tree_node_nil;
}

static ui_tree_node ui_tree_row(struct ui_tree *tree, size_t row)
{
    ui_tree_node index = 0;
    for (size_t i = 1; i <= row; ++i)
        index = ui_tree_next(tree, index);
    return index;
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

uint64_t ui_tree_event(struct ui_tree *tree)
{
    if (!ui_widget_active(tree)) return 0;
    uint64_t ret = 0;
    unit row_h = tree->scroll.cell.h;
    unit toggle_w = ui_tree_toggle_w(tree);

    ui_scroll_event(&tree->scroll);

    for (auto ev = ev_next_button(nullptr); ev; ev = ev_next_button(ev)) {
        if (ev->button != ev_button_left) continue;
        if (ev->state != ev_state_up) continue;

        if (!ui_widget_hover(tree)) continue;
        ev_consume_button(ev);

        struct pos cursor = ev_mouse_pos();
        size_t row = (size_t) ((cursor.y - tree->w.y) / row_h);
        row += ui_scroll_first_row(&tree->scroll);

        ui_tree_node index = ui_tree_row(tree, row);
        if (index == ui_tree_node_nil) continue;

        struct ui_tree_node *node = &tree->nodes.v[index];

        unit rel_x = cursor.x - tree->w.x;
        unit indent_x = (unit) node->depth * tree->s.indent;
        if (rel_x < indent_x) continue;

        if (!node->leaf && (!node->open || rel_x < indent_x + toggle_w)) {
            node->open = !node->open;
            if (!node->open) (void) hset_del(tree->open, node->user);
            else tree->open = hset_put(tree->open, node->user);
        }

        if (node->user && rel_x >= indent_x + toggle_w) {
            ret = tree->selected = node->user;
            hset_clear(tree->path);
            continue;
        }
    }

    return ret;
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_tree_update_path(struct ui_tree *tree)
{
    if (!tree->selected) return;
    if (tree->path && tree->path->len) return;

    for (ui_tree_node index = ui_tree_user(tree, tree->selected);
         index != ui_tree_node_nil; index = tree->nodes.v[index].parent)
        tree->path = hset_put(tree->path, index + 1);
}

void ui_tree_render(struct ui_tree *tree, struct ui_layout *layout)
{
    if (!tree->w.visible) return;
    tree->scroll.w.size = tree->w.size;
    if (!tree->nodes.len) ui_scroll_update_rows(&tree->scroll, 0);
    else {
        size_t n = 1;
        ui_tree_node index = 0;
        while ((index = ui_tree_next(tree, index)) < tree->nodes.len) n++;
        ui_scroll_update_rows(&tree->scroll, n);
    }

    struct ui_layout inner = ui_scroll_render(&tree->scroll, layout);
    tree->w.r = tree->scroll.w.r;
    if (ui_layout_is_nil(inner)) return;

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    unit row_h = tree->scroll.cell.h;
    unit toggle_w = ui_tree_toggle_w(tree);
    struct pos pos = inner.base.pos;

    size_t last = ui_scroll_last_row(&tree->scroll);
    size_t first = ui_scroll_first_row(&tree->scroll);

    ui_tree_node index = ui_tree_row(tree, first);
    ui_tree_update_path(tree);
    const bool hover = ui_widget_hover(tree);

    render_clip_push(make_rect_parts(inner.base.pos, inner.base.dim));
    for (size_t i = first; i < last; ++i, index = ui_tree_next(tree, index)) {
        struct ui_tree_node *node = &tree->nodes.v[index];

        struct rect rect = {
            .x = pos.x, .y = pos.y,
            .w = inner.base.dim.w,
            .h = row_h,
        };

        struct font_spec font = {0};
        struct rgba fg = {0}, bg = {0};
        bool selected = hset_test(tree->path, index + 1);

        if (hover && ev_mouse_in(rect)) {
            font = selected ? tree->s.selected.font : tree->s.hover.font;
            fg = tree->s.hover.fg;
            bg = tree->s.hover.bg;
        }
        else if (selected) {
            font = tree->s.selected.font;
            fg = tree->s.selected.fg;
            bg = tree->s.selected.bg;
        }
        else {
            font = tree->s.idle.font;
            fg = tree->s.idle.fg;
            bg = tree->s.idle.bg;
        }

        render_rect(layer_bg, rect, (struct render_rect_opts) { .fill = bg });

        pos.x += (unit) node->depth * tree->s.indent;
        if (!node->leaf) {
            render_text(
                    layer_fg, font, pos,
                    node->open ? str_lit("-") : str_lit("+"),
                    (struct render_text_opts) { .fg = fg });
        }

        pos.x += toggle_w;
        if (node->str.len) {
            render_text(layer_fg, font, pos, strbuf_str(&node->str),
                    (struct render_text_opts) { .fg = fg });
        }

        pos.x = inner.base.pos.x;
        pos.y += row_h;
    }
    render_clip_pop();
    ui_widget_render_focus(layer_fg, tree);

    render_layer_pop();
}
