/* ui_tree.c
   Rémi Attab (remi.attab@gmail.com), 15 Sep 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static unit ui_tree_toggle_w(void)
{
    return ui_st.metric.icon_sm + ui_st.gap.sm;
}

static struct rect ui_tree_inner(const struct ui_tree *tree)
{
    return make_rect(
            tree->w.x + tree->s->pad.w,
            tree->w.y + tree->s->pad.h,
            locus_max(tree->w.w - tree->s->pad.w * 2, (unit) 0),
            locus_max(tree->w.h - tree->s->pad.h * 2, (unit) 0));
}

static ui_tree_node ui_tree_next(const struct ui_tree *tree, ui_tree_node index)
{
    if (index >= tree->nodes.len) return ui_tree_node_nil;

    const struct ui_tree_node *parent = &tree->nodes.v[index];
    index++;
    if (parent->open) return index < tree->nodes.len ? index : ui_tree_node_nil;

    while (index < tree->nodes.len) {
        if (tree->nodes.v[index].depth <= parent->depth) break;
        index++;
    }

    return index < tree->nodes.len ? index : ui_tree_node_nil;
}

static ui_tree_node ui_tree_row(const struct ui_tree *tree, size_t row)
{
    ui_tree_node index = tree->nodes.len ? 0 : ui_tree_node_nil;
    for (size_t i = 1; i <= row && index != ui_tree_node_nil; ++i)
        index = ui_tree_next(tree, index);
    return index;
}

static size_t ui_tree_visible_count(const struct ui_tree *tree)
{
    if (!tree->nodes.len) return 0;
    size_t n = 1;
    ui_tree_node index = 0;
    while ((index = ui_tree_next(tree, index)) != ui_tree_node_nil) n++;
    return n;
}

static size_t ui_tree_row_of(const struct ui_tree *tree, ui_tree_node target)
{
    if (!tree->nodes.len || target >= tree->nodes.len) return SIZE_MAX;
    size_t row = 0;
    for (ui_tree_node it = 0; it != ui_tree_node_nil; it = ui_tree_next(tree, it)) {
        if (it == target) return row;
        row++;
    }
    return SIZE_MAX;
}

static void ui_tree_sync_scroll(struct ui_tree *tree)
{
    tree->scroll.w.panel = tree->w.panel;
    tree->scroll.w.tree = tree->w.tree;
    tree->scroll.w.visible = tree->w.visible;
    tree->scroll.w.disabled = tree->w.disabled;
    tree->scroll.step = tree->row_h;

    size_t vis_n = ui_tree_visible_count(tree);
    struct rect inner = ui_tree_inner(tree);
    struct dim content = make_dim(inner.w, (unit) vis_n * tree->row_h);
    ui_scroll_set_area(&tree->scroll, inner, content);
}

static void ui_tree_set_open(struct ui_tree *tree, struct ui_tree_node *node, bool open)
{
    if (node->leaf || node->open == open) return;
    node->open = open;
    if (!open) (void) hset_del(tree->open, node->user);
    else tree->open = hset_put(tree->open, node->user);
}

static struct dim ui_tree_intrinsic(const struct ui_tree *tree)
{
    unit max_w = 0;
    unit icon_sz = ui_st.metric.icon_sm;
    unit toggle_w = ui_tree_toggle_w();
    unit pad_x = ui_st.gap.md;

    for (size_t i = 0; i < tree->nodes.len; ++i) {
        const struct ui_tree_node *n = &tree->nodes.v[i];
        unit w = pad_x * 2 + (unit) n->depth * tree->s->indent + toggle_w;
        if (icon_valid(n->icon)) w += icon_sz + ui_st.gap.sm;
        if (n->str.len) w += font_measure(tree->s->idle.font, strbuf_str(&n->str)).w;
        if (icon_valid(n->icon_right)) w += icon_sz + ui_st.gap.sm;
        max_w = locus_max(max_w, w);
    }

    size_t vis_rows = locus_bound(ui_tree_visible_count(tree), (size_t) 1, (size_t) 8);
    unit w = locus_max(max_w, (unit) 140) + tree->s->pad.w * 2;
    unit h = ((unit) vis_rows * tree->row_h) + tree->s->pad.h * 2;
    return make_dim(w, h);
}

static struct dim ui_tree_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_tree *tree = (const struct ui_tree *) w;
    if (w->size.w > 0 && w->size.h > 0) return w->size;
    struct dim intr = ui_tree_intrinsic(tree);
    return make_dim(
            w->size.w > 0 ? w->size.w : intr.w,
            w->size.h > 0 ? w->size.h : intr.h);
}

static void ui_tree_op_render(struct ui_widget *w)
{
    ui_tree_render((struct ui_tree *) w);
}

static void ui_tree_op_deactivate(struct ui_widget *w)
{
    struct ui_tree *tree = (struct ui_tree *) w;
    tree->scroll.drag = (typeof(tree->scroll.drag)) {0};
    ui_capture_release(&tree->scroll.w);
    ui_focus_forget(&tree->scroll.w);
}

static void ui_tree_op_free(struct ui_widget *w)
{
    ui_tree_free((struct ui_tree *) w);
}

static const struct ui_widget_ops ui_tree_ops = {
    .measure = ui_tree_op_measure,
    .render = ui_tree_op_render,
    .deactivate = ui_tree_op_deactivate,
    .free = ui_tree_op_free,
};


// -----------------------------------------------------------------------------
// tree
// -----------------------------------------------------------------------------

struct ui_tree ui_tree_new(struct ui_tree_opts opts)
{
    const struct ui_tree_style *s = opts.style ? opts.style : &ui_st.tree;
    assert(s);

    unit row_h = opts.row_h > 0 ? opts.row_h : s->row_h;
    struct ui_tree tree = {
        .s = s,
        .row_h = row_h,
        .scroll = ui_scroll_new(ui_scroll_vert),
    };
    tree.scroll.step = row_h;

    tree.w = make_ui_widget(dim_nil());
    tree.w.tabbable = true;
    tree.w.ops = &ui_tree_ops;
    tree.w.id = opts.id;
    tree.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return tree;
}

void ui_tree_free(struct ui_tree *tree)
{
    if (!tree) return;
    ui_widget_free(&tree->w);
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
    assert(tree);
    if (!tree->nodes.len && !index) return nullptr;
    assert(index < tree->nodes.len);
    return &tree->nodes.v[index];
}

ui_tree_node ui_tree_user(struct ui_tree *tree, uint64_t user)
{
    assert(tree);
    for (size_t i = 0; i < tree->nodes.len; ++i) {
        if (tree->nodes.v[i].user == user) return (ui_tree_node) i;
    }
    return ui_tree_node_nil;
}

void ui_tree_deselect(struct ui_tree *tree)
{
    assert(tree);
    hset_clear(tree->path);
    tree->selected = 0;
}

ui_tree_node ui_tree_select(struct ui_tree *tree, uint64_t user)
{
    assert(tree);
    hset_clear(tree->path);
    ui_tree_node index = ui_tree_user(tree, user);
    if (index == ui_tree_node_nil) {
        tree->selected = 0;
        return index;
    }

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

    if (tree->scroll.y.view > 0) {
        size_t row = ui_tree_row_of(tree, index);
        if (row != SIZE_MAX)
            ui_scroll_ensure_visible(&tree->scroll, (unit) row * tree->row_h, tree->row_h, true);
    }

    return index;
}

uint64_t ui_tree_selected(const struct ui_tree *tree)
{
    assert(tree);
    return tree->selected;
}

bool ui_tree_activated(const struct ui_tree *tree)
{
    assert(tree);
    return tree->activated;
}

void ui_tree_clear(struct ui_tree *tree)
{
    assert(tree);
    for (size_t i = 0; i < tree->nodes.len; ++i)
        strbuf_clear(&tree->nodes.v[i].str);
    arr_clear(&tree->nodes);
    ui_widget_dirty(tree);
}

ui_tree_node ui_tree_index(struct ui_tree *tree)
{
    assert(tree);
    assert(tree->nodes.len < ui_tree_node_nil);
    return (ui_tree_node) tree->nodes.len;
}

struct strbuf *ui_tree_add_opts(
        struct ui_tree *tree, ui_tree_node parent, uint64_t user, struct ui_tree_add_opts opts)
{
    assert(tree && user);
    assert(tree->nodes.len < ui_tree_node_nil);
    assert(parent == ui_tree_node_nil || parent < tree->nodes.len);

    struct ui_tree_node *node = arr_add(&tree->nodes);
    node->leaf = true;
    node->open = hset_test(tree->open, user);
    node->depth = 0;
    node->icon = opts.icon;
    node->icon_right = opts.icon_right;
    node->user = user;
    node->parent = parent;
    strbuf_clear(&node->str);

    if (parent != ui_tree_node_nil) {
        struct ui_tree_node *parent_node = &tree->nodes.v[parent];
        parent_node->leaf = false;
        node->depth = parent_node->depth + 1;
    }

    hset_clear(tree->path);
    ui_widget_dirty(tree);
    return &node->str;
}

struct strbuf *ui_tree_add(
        struct ui_tree *tree, ui_tree_node parent, uint64_t user)
{
    return ui_tree_add_opts(tree, parent, user, (struct ui_tree_add_opts) {0});
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static uint64_t ui_tree_handle_buttons(struct ui_tree *tree)
{
    uint64_t ret = 0;
    unit toggle_w = ui_tree_toggle_w();
    struct rect vp = ui_scroll_viewport(&tree->scroll);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;
        if (!ui_widget_hover(tree) || !ev_mouse_in(vp)) continue;

        if (ev->state == ev_state_up) {
            ev_consume_button(ev);
            continue;
        }
        if (ev->state != ev_state_down) continue;

        ev_consume_button(ev);
        ui_focus_acquire(tree->w.panel, tree);

        struct pos cursor = ev_mouse_pos();
        unit rel_y = (cursor.y - vp.y) + tree->scroll.y.off;
        if (rel_y < 0) continue;
        size_t row = (size_t) (rel_y / tree->row_h);

        ui_tree_node index = ui_tree_row(tree, row);
        if (index == ui_tree_node_nil) continue;

        struct ui_tree_node *node = &tree->nodes.v[index];
        unit rel_x = cursor.x - (vp.x + ui_st.gap.md);
        unit indent_x = (unit) node->depth * tree->s->indent;
        if (rel_x < indent_x) continue;

        if (!node->leaf && rel_x < indent_x + toggle_w) {
            ui_tree_set_open(tree, node, !node->open);
            ui_widget_dirty(tree);
            continue;
        }

        if (node->user) {
            ret = tree->selected = node->user;
            hset_clear(tree->path);
            if (ev->clicks >= 2) {
                if (!node->leaf) {
                    ui_tree_set_open(tree, node, !node->open);
                    ui_widget_dirty(tree);
                }
                tree->activated = true;
            }
        }
    }

    return ret;
}

static uint64_t ui_tree_select_row(struct ui_tree *tree, size_t row)
{
    ui_tree_node ix = ui_tree_row(tree, row);
    if (ix == ui_tree_node_nil) return 0;

    tree->selected = tree->nodes.v[ix].user;
    hset_clear(tree->path);
    ui_scroll_ensure_visible(&tree->scroll, (unit) row * tree->row_h, tree->row_h, true);
    return tree->selected;
}

static uint64_t ui_tree_handle_keys(struct ui_tree *tree)
{
    if (ui_focus_element() != tree || !tree->nodes.len) return 0;

    uint64_t ret = 0;
    size_t vis_n = ui_tree_visible_count(tree);
    if (!vis_n) return 0;

    ui_tree_node cur_ix = ui_tree_user(tree, tree->selected);
    size_t cur_row = ui_tree_row_of(tree, cur_ix);

    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;

        switch (ev->c)
        {
        case ev_key_up: {
            ev_consume_key(ev);
            size_t next = (cur_row == SIZE_MAX) ? (vis_n - 1) : (cur_row > 0 ? cur_row - 1 : 0);
            uint64_t sel = ui_tree_select_row(tree, next);
            if (sel) { ret = sel; cur_row = next; cur_ix = ui_tree_user(tree, sel); }
            break;
        }
        case ev_key_down: {
            ev_consume_key(ev);
            size_t next = (cur_row == SIZE_MAX) ? 0 : locus_min(cur_row + 1, vis_n - 1);
            uint64_t sel = ui_tree_select_row(tree, next);
            if (sel) { ret = sel; cur_row = next; cur_ix = ui_tree_user(tree, sel); }
            break;
        }
        case ev_key_home: {
            ev_consume_key(ev);
            uint64_t sel = ui_tree_select_row(tree, 0);
            if (sel) { ret = sel; cur_row = 0; cur_ix = ui_tree_user(tree, sel); }
            break;
        }
        case ev_key_end: {
            ev_consume_key(ev);
            uint64_t sel = ui_tree_select_row(tree, vis_n - 1);
            if (sel) { ret = sel; cur_row = vis_n - 1; cur_ix = ui_tree_user(tree, sel); }
            break;
        }
        case ev_key_right: {
            ev_consume_key(ev);
            if (cur_ix == ui_tree_node_nil) break;
            struct ui_tree_node *n = &tree->nodes.v[cur_ix];
            if (!n->leaf && !n->open) {
                ui_tree_set_open(tree, n, true);
                ui_widget_dirty(tree);
                vis_n = ui_tree_visible_count(tree);
            }
            else if (!n->leaf && n->open && cur_row + 1 < vis_n) {
                uint64_t sel = ui_tree_select_row(tree, cur_row + 1);
                if (sel) { ret = sel; cur_row++; cur_ix = ui_tree_user(tree, sel); }
            }
            break;
        }
        case ev_key_left: {
            ev_consume_key(ev);
            if (cur_ix == ui_tree_node_nil) break;
            struct ui_tree_node *n = &tree->nodes.v[cur_ix];
            if (!n->leaf && n->open) {
                ui_tree_set_open(tree, n, false);
                ui_widget_dirty(tree);
                vis_n = ui_tree_visible_count(tree);
            }
            else if (n->parent != ui_tree_node_nil) {
                ui_tree_node p = n->parent;
                size_t prow = ui_tree_row_of(tree, p);
                if (prow != SIZE_MAX) {
                    uint64_t sel = ui_tree_select_row(tree, prow);
                    if (sel) { ret = sel; cur_row = prow; cur_ix = p; }
                }
            }
            break;
        }
        case ev_key_return: {
            if (ev->state != ev_state_down || cur_ix == ui_tree_node_nil) break;
            ev_consume_key(ev);
            struct ui_tree_node *n = &tree->nodes.v[cur_ix];
            if (!n->leaf) {
                ui_tree_set_open(tree, n, !n->open);
                ui_widget_dirty(tree);
            }
            tree->activated = true;
            ret = n->user;
            break;
        }
        default: { break; }
        }
    }

    return ret;
}

uint64_t ui_tree_event(struct ui_tree *tree)
{
    assert(tree);
    tree->activated = false;
    if (!ui_widget_active(tree)) return 0;

    ui_tree_sync_scroll(tree);
    ui_scroll_event(&tree->scroll);

    uint64_t btn_ret = ui_tree_handle_buttons(tree);
    uint64_t key_ret = ui_tree_handle_keys(tree);
    return key_ret ? key_ret : btn_ret;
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

static void ui_tree_render_row(
        const struct ui_tree *tree,
        render_layer layer_bg,
        render_layer layer_fg,
        const struct ui_tree_node *node,
        struct rect row_r,
        bool selected,
        bool hover)
{
    struct font_spec font = tree->s->idle.font;
    struct rgba fg = tree->s->idle.fg;
    struct rgba bg = tree->s->idle.bg;

    if (selected && hover) {
        font = tree->s->selected_hover.font;
        fg = tree->s->selected_hover.fg;
        bg = tree->s->selected_hover.bg;
    }
    else if (selected) {
        font = tree->s->selected.font;
        fg = tree->s->selected.fg;
        bg = tree->s->selected.bg;
    }
    else if (hover) {
        font = tree->s->hover.font;
        fg = tree->s->hover.fg;
        bg = tree->s->hover.bg;
    }

    if (!rgba_is_nil(bg)) {
        render_rect(layer_bg, row_r, (struct render_rect_opts) {
            .fill = bg,
            .radius = tree->s->row_radius,
        });
    }

    unit pad_x = ui_st.gap.md;
    unit icon_sz = locus_min(ui_st.metric.icon_sm, locus_max(row_r.h - 2, (unit) 0));
    unit toggle_w = ui_tree_toggle_w();
    unit x = row_r.x + pad_x + (unit) node->depth * tree->s->indent;
    unit right_x = row_r.x + row_r.w - pad_x;

    if (icon_valid(node->icon_right) && icon_sz > 0) {
        right_x -= icon_sz;
        unit iy = row_r.y + (row_r.h - icon_sz) / 2;
        render_icon(layer_fg, node->icon_right, make_rect(right_x, iy, icon_sz, icon_sz),
                (struct render_icon_opts) {
                    .style = icon_style_outline,
                    .tint = icon_is_color(node->icon_right) ? rgba_nil() : fg,
                });
        right_x -= ui_st.gap.sm;
    }

    if (!node->leaf && icon_sz > 0) {
        enum icon_id chev = node->open ? icon_chevron_down : icon_chevron_right;
        unit iy = row_r.y + (row_r.h - icon_sz) / 2;
        render_icon(layer_fg, chev, make_rect(x, iy, icon_sz, icon_sz),
                (struct render_icon_opts) {
                    .style = icon_style_outline,
                    .tint = ui_st.rgba.fg.muted,
                });
    }
    x += toggle_w;

    if (icon_valid(node->icon) && icon_sz > 0) {
        unit iy = row_r.y + (row_r.h - icon_sz) / 2;
        render_icon(layer_fg, node->icon, make_rect(x, iy, icon_sz, icon_sz),
                (struct render_icon_opts) {
                    .style = icon_style_outline,
                    .tint = icon_is_color(node->icon) ? rgba_nil() : fg,
                });
        x += icon_sz + ui_st.gap.sm;
    }

    if (node->str.len && right_x > x) {
        unit line_h = font_metrics(font).line_h;
        unit ty = row_r.y + (row_r.h - line_h) / 2;
        render_text(layer_fg, font, make_pos(x, ty), strbuf_str(&node->str),
                (struct render_text_opts) { .fg = fg });
    }
}

void ui_tree_render(struct ui_tree *tree)
{
    assert(tree);
    if (!tree->w.visible) return;
    if (tree->w.w <= 0 || tree->w.h <= 0) return;

    ui_tree_sync_scroll(tree);
    ui_tree_update_path(tree);

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    bool focused = (ui_focus_element() == tree) && ui_widget_active(tree);
    render_rect(layer_bg, tree->w.r, (struct render_rect_opts) {
        .fill = tree->s->bg,
        .stroke = focused ? ui_st.rgba.border.focus : tree->s->border,
        .stroke_width = 1.0f,
        .radius = tree->s->radius,
    });

    struct rect vp = ui_scroll_viewport(&tree->scroll);
    if (vp.w > 0 && vp.h > 0 && tree->nodes.len) {
        bool tree_hover = ui_widget_hover(tree) && ev_mouse_in(vp);
        size_t first = (size_t) (tree->scroll.y.off / tree->row_h);
        unit y0 = vp.y - (tree->scroll.y.off % tree->row_h);
        ui_tree_node index = ui_tree_row(tree, first);

        render_clip_push(vp);
        while (index != ui_tree_node_nil && y0 < vp.y + vp.h) {
            const struct ui_tree_node *node = &tree->nodes.v[index];
            struct rect row_r = make_rect(vp.x, y0, vp.w, tree->row_h);
            bool selected = hset_test(tree->path, index + 1);
            bool row_hover = tree_hover && ev_mouse_in(row_r);

            ui_tree_render_row(tree, layer_bg, layer_fg, node, row_r, selected, row_hover);
            y0 += tree->row_h;
            index = ui_tree_next(tree, index);
        }
        render_clip_pop();
    }

    ui_scroll_render(&tree->scroll);
    render_layer_pop();
}
