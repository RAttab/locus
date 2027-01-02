/* ui_tree_view.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// view helpers
// -----------------------------------------------------------------------------

static bool ui_tree_has_icon_right(const struct ui_tree *tree)
{
    for (size_t i = 0; i < tree->nodes.len; ++i) {
        if (icon_valid(tree->nodes.v[i].icon.right)) return true;
    }
    return false;
}

static unit ui_tree_row_right_x(
        const struct ui_tree_node *node, struct rect row_r, unit tx, bool reserve_icon_right)
{
    unit right_x = row_r.x + row_r.w - ui_gap_md;
    unit icon_px = ui_widget_row_icon_px(row_r.h);
    unit icon_rx = 0;
    if ((icon_valid(node->icon.right) || reserve_icon_right) &&
        ui_widget_row_right_icon_x(row_r, ui_gap_md, tx, icon_px, &icon_rx))
    {
        right_x = icon_rx - ui_gap_sm;
    }
    if (icon_valid(node->badge.id) && icon_px > 0 && right_x - icon_px >= tx)
        right_x -= icon_px + ui_gap_sm;
    return right_x;
}

static struct rect ui_tree_icon_rect(
        const struct ui_tree *tree,
        const struct ui_tree_node *node,
        struct rect row_r,
        bool reserve_icon_right)
{
    if (node->thumb.tex != 0 || !icon_valid(node->icon.left.id)) return rect_nil();
    unit icon_px = ui_widget_row_icon_px(row_r.h);
    if (icon_px <= 0) return rect_nil();

    unit x = row_r.x + ui_gap_md + (unit) node->depth * tree->s->indent + ui_tree_toggle_w();
    unit right_x = ui_tree_row_right_x(node, row_r, x, reserve_icon_right);
    if (x + icon_px > right_x) return rect_nil();

    unit pad_l = node->leaf ? ui_gap_xs : 0;
    unit pad_r = ui_gap_xs;
    return make_rect(x - pad_l, row_r.y, icon_px + pad_l + pad_r, row_r.h);
}

static ui_tree_node ui_tree_row(const struct ui_tree *tree, size_t row)
{
    ui_tree_node index = tree->nodes.len ? 0 : ui_tree_node_nil;
    for (size_t i = 1; i <= row && index != ui_tree_node_nil; ++i)
        index = ui_tree_next(tree, index);
    return index;
}

static void ui_tree_set_open(struct ui_tree *tree, struct ui_tree_node *node, bool open)
{
    if (node->leaf || node->open == open) return;
    node->open = open;
    if (!open) (void) hset_del(tree->open, node->user);
    else tree->open = hset_put(tree->open, node->user);
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static bool ui_tree_hit_row(
        struct ui_tree *tree, struct rect vp, struct pos cursor,
        size_t *out_row_ix, struct ui_tree_node **out_node)
{
    unit rel_y = (cursor.y - vp.y) + tree->scroll.y.off;
    if (rel_y < 0 || tree->row_h <= 0) return false;

    size_t row_ix = (size_t) (rel_y / tree->row_h);
    ui_tree_node index = ui_tree_row(tree, row_ix);
    if (index == ui_tree_node_nil) return false;

    struct ui_tree_node *node = &tree->nodes.v[index];
    unit rel_x = cursor.x - (vp.x + ui_gap_md);
    unit indent_x = (unit) node->depth * tree->s->indent;
    if (rel_x < indent_x) return false;

    if (!node->leaf && rel_x < indent_x + ui_tree_toggle_w()) {
        ui_tree_set_open(tree, node, !node->open);
        ui_widget_dirty(tree);
        return false;
    }

    if (!node->user) return false;

    if (node->icon.left.clickable) {
        struct rect row_r = make_rect(
                vp.x, vp.y + (unit) row_ix * tree->row_h - tree->scroll.y.off,
                vp.w, tree->row_h);
        bool reserve_right = ui_tree_has_icon_right(tree);
        if (rect_contains(ui_tree_icon_rect(tree, node, row_r, reserve_right), cursor)) {
            tree->icon_id = node->user;
            return false;
        }
    }

    *out_row_ix = row_ix;
    *out_node = node;
    return true;
}

static uint64_t ui_tree_click_row(
        struct ui_tree *tree, struct rect vp, struct pos cursor, uint8_t clicks, enum ev_mods mods)
{
    size_t row_ix = 0;
    struct ui_tree_node *node = nullptr;
    if (!ui_tree_hit_row(tree, vp, cursor, &row_ix, &node)) return 0;

    tree->selected = node->user;
    tree->click = (typeof(tree->click)) { .user = node->user, .mods = mods };
    hset_clear(tree->path);
    if (clicks >= 2) {
        if (!node->leaf) {
            ui_tree_set_open(tree, node, !node->open);
            ui_widget_dirty(tree);
        }
        tree->activated = true;
    }
    return node->user;
}

static void ui_tree_drag_cancel(struct ui_tree *tree)
{
    ui_capture_release(&tree->w);
    ui_tree_drag_reset(tree);
    ui_widget_dirty(tree);
}

static void ui_tree_drag_target(struct ui_tree *tree, struct rect vp, struct pos mp)
{
    struct ui_scroll_drag_hit hit = ui_scroll_drag_row(
            &tree->scroll, vp, mp, tree->row_h, ui_tree_visible_count(tree));
    if (!hit.ok) {
        tree->drag.dst_node = ui_tree_node_nil;
        tree->drag.pos = ui_tree_drop_none;
        return;
    }

    ui_tree_node dst = ui_tree_row(tree, hit.row);
    if (dst == ui_tree_node_nil || tree->nodes.v[dst].user == tree->drag.src_user) {
        tree->drag.dst_node = ui_tree_node_nil;
        tree->drag.pos = ui_tree_drop_none;
        return;
    }

    enum ui_tree_drop_pos pos = ui_tree_drop_none;
    if (hit.in_row * 4 < tree->row_h) pos = ui_tree_drop_before;
    else if (hit.in_row * 4 >= tree->row_h * 3) pos = ui_tree_drop_after;
    else if (!tree->nodes.v[dst].leaf) pos = ui_tree_drop_into;
    else pos = (hit.in_row * 2 < tree->row_h) ? ui_tree_drop_before : ui_tree_drop_after;

    tree->drag.dst_node = dst;
    tree->drag.pos = pos;
}

static void ui_tree_drag_update(struct ui_tree *tree, struct rect vp)
{
    if (!tree->drag.enabled) return;
    if (!tree->drag.pending && !tree->drag.active) return;

    if (!ui_capture_is(&tree->w)) {
        ui_tree_drag_reset(tree);
        ui_widget_dirty(tree);
        return;
    }

    if (ui_tree_user(tree, tree->drag.src_user) == ui_tree_node_nil) {
        ui_tree_drag_cancel(tree);
        return;
    }

    ev_foreach_key(ev) {
        if (ev->c == ev_key_escape && ev->state == ev_state_down) {
            ev_consume_key(ev);
            ui_tree_drag_cancel(tree);
            return;
        }
    }

    struct pos mp = ev_mouse_pos();
    if (tree->drag.pending) {
        double dx = (double) (mp.x - tree->drag.start.x);
        double dy = (double) (mp.y - tree->drag.start.y);
        if (hypot(dx, dy) > 4.0) {
            tree->drag.active = true;
            tree->drag.pending = false;
        }
    }

    if (tree->drag.active) {
        ui_tree_drag_target(tree, vp, mp);
        ui_widget_dirty(tree);
    }
}

static uint64_t ui_tree_drag_release(
        struct ui_tree *tree, struct rect vp, uint8_t clicks, enum ev_mods mods)
{
    struct pos start = tree->drag.start;
    bool was_active = tree->drag.active;
    bool was_pending = tree->drag.pending;
    uint64_t src_user = tree->drag.src_user;
    ui_tree_node dst_node = tree->drag.dst_node;
    enum ui_tree_drop_pos drop_pos = tree->drag.pos;

    ui_capture_release(&tree->w);
    ui_tree_drag_reset(tree);
    ui_widget_dirty(tree);

    if (ui_tree_user(tree, src_user) == ui_tree_node_nil) return 0;

    if (was_active) {
        if (dst_node != ui_tree_node_nil && dst_node < tree->nodes.len &&
            drop_pos != ui_tree_drop_none)
        {
            uint64_t dst_user = tree->nodes.v[dst_node].user;
            if (dst_user && dst_user != src_user)
                tree->drag.dropped = (struct ui_tree_drop) { src_user, dst_user, drop_pos };
        }
        return 0;
    }

    if (was_pending) {
        size_t hit_row = 0;
        struct ui_tree_node *hit_node = nullptr;
        if (ui_tree_hit_row(tree, vp, start, &hit_row, &hit_node) &&
            hit_node->user == src_user)
            return ui_tree_click_row(tree, vp, start, clicks, mods);
    }
    return 0;
}

static uint64_t ui_tree_handle_buttons(struct ui_tree *tree)
{
    uint64_t ret = 0;
    struct rect vp = ui_scroll_viewport(&tree->scroll);
    ui_tree_drag_update(tree, vp);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;
        if (ev->state == ev_state_up) {
            if (tree->drag.enabled && ui_capture_is(&tree->w)) {
                ev_consume_button(ev);
                uint64_t sel = ui_tree_drag_release(tree, vp, ev->clicks, ev->mods);
                if (sel) ret = sel;
                continue;
            }
            if (ui_widget_hover(tree) && ev_mouse_in(vp)) ev_consume_button(ev);
            continue;
        }
        if (!ui_widget_hover(tree) || !ev_mouse_in(vp) || ev->state != ev_state_down)
            continue;

        ev_consume_button(ev);
        ui_focus_acquire(tree->w.panel, tree);

        if (!tree->drag.enabled) {
            uint64_t sel = ui_tree_click_row(tree, vp, ev_mouse_pos(), ev->clicks, ev->mods);
            if (sel) ret = sel;
            continue;
        }

        size_t row_ix = 0;
        struct ui_tree_node *node = nullptr;
        struct pos mp = ev_mouse_pos();
        if (ui_tree_hit_row(tree, vp, mp, &row_ix, &node)) {
            ui_tree_drag_reset(tree);
            tree->drag.pending = true;
            tree->drag.src_user = node->user;
            tree->drag.start = mp;
            ui_capture_set(&tree->w, ev_button_left);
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

static uint64_t ui_tree_move_row(
        struct ui_tree *tree, size_t row, ui_tree_node *cur_ix, size_t *cur_row)
{
    uint64_t sel = ui_tree_select_row(tree, row);
    if (!sel) return 0;
    *cur_row = row;
    *cur_ix = ui_tree_user(tree, sel);
    return sel;
}

static uint64_t ui_tree_key_horiz(
        struct ui_tree *tree, ui_tree_node *cur_ix, size_t *cur_row, size_t *vis_n, bool expand)
{
    if (*cur_ix == ui_tree_node_nil) return 0;
    struct ui_tree_node *n = &tree->nodes.v[*cur_ix];

    if (!n->leaf && n->open != expand) {
        ui_tree_set_open(tree, n, expand);
        ui_widget_dirty(tree);
        *vis_n = ui_tree_visible_count(tree);
        return 0;
    }

    if (expand && !n->leaf && n->open && *cur_row + 1 < *vis_n)
        return ui_tree_move_row(tree, *cur_row + 1, cur_ix, cur_row);

    if (!expand && n->parent != ui_tree_node_nil) {
        size_t prow = ui_tree_row_of(tree, n->parent);
        if (prow != SIZE_MAX) return ui_tree_move_row(tree, prow, cur_ix, cur_row);
    }
    return 0;
}

static bool ui_tree_handle_key(
        struct ui_tree *tree,
        const struct ev_key *ev,
        size_t page_rows,
        ui_tree_node *cur_ix,
        size_t *cur_row,
        size_t *vis_n,
        uint64_t *sel_out)
{
    if (ev->c == ev_key_return) {
        if (ev->state != ev_state_down ||
            (ev->mods & ui_shortcut_mod_mask) ||
            *cur_ix == ui_tree_node_nil)
            return false;
        struct ui_tree_node *n = &tree->nodes.v[*cur_ix];
        if (!n->leaf) {
            ui_tree_set_open(tree, n, !n->open);
            ui_widget_dirty(tree);
        }
        tree->activated = true;
        *sel_out = n->user;
        return true;
    }

    if (!ev_mods_allows(ev->mods & ui_shortcut_mod_mask, ev_mods_shift))
        return false;

    uint64_t sel = 0;
    switch (ev->c)
    {
    case ev_key_up: {
        size_t next = (*cur_row == SIZE_MAX) ? (*vis_n - 1) : (*cur_row > 0 ? *cur_row - 1 : 0);
        sel = ui_tree_move_row(tree, next, cur_ix, cur_row);
        break;
    }
    case ev_key_down: {
        size_t next = (*cur_row == SIZE_MAX) ? 0 : locus_min(*cur_row + 1, *vis_n - 1);
        sel = ui_tree_move_row(tree, next, cur_ix, cur_row);
        break;
    }
    case ev_key_page_up: {
        size_t next = (*cur_row == SIZE_MAX)
            ? (*vis_n - 1)
            : (*cur_row > page_rows ? *cur_row - page_rows : 0);
        sel = ui_tree_move_row(tree, next, cur_ix, cur_row);
        break;
    }
    case ev_key_page_down: {
        size_t next = (*cur_row == SIZE_MAX)
            ? 0
            : ((*vis_n - 1 - *cur_row <= page_rows) ? (*vis_n - 1) : (*cur_row + page_rows));
        sel = ui_tree_move_row(tree, next, cur_ix, cur_row);
        break;
    }
    case ev_key_home:  { sel = ui_tree_move_row(tree, 0, cur_ix, cur_row); break; }
    case ev_key_end:   { sel = ui_tree_move_row(tree, *vis_n - 1, cur_ix, cur_row); break; }
    case ev_key_right: { sel = ui_tree_key_horiz(tree, cur_ix, cur_row, vis_n, true); break; }
    case ev_key_left:  { sel = ui_tree_key_horiz(tree, cur_ix, cur_row, vis_n, false); break; }
    default: { return false; }
    }

    *sel_out = sel;
    return true;
}

static uint64_t ui_tree_handle_keys(struct ui_tree *tree)
{
    if (ui_focus_element() != tree || !tree->nodes.len ||
        tree->drag.pending || tree->drag.active)
        return 0;

    uint64_t ret = 0;
    size_t vis_n = ui_tree_visible_count(tree);
    if (!vis_n) return 0;

    struct rect vp = ui_scroll_viewport(&tree->scroll);
    size_t page_rows = (tree->row_h > 0)
        ? (size_t) locus_max(vp.h / tree->row_h, (unit) 1)
        : 1U;
    ui_tree_node cur_ix = ui_tree_user(tree, tree->selected);
    size_t cur_row = ui_tree_row_of(tree, cur_ix);

    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;
        uint64_t sel = 0;
        if (!ui_tree_handle_key(tree, ev, page_rows, &cur_ix, &cur_row, &vis_n, &sel)) continue;
        ev_consume_key(ev);
        if (sel) ret = sel;
    }

    return ret;
}

uint64_t ui_tree_event(struct ui_tree *tree)
{
    assert(tree);
    tree->activated = false;
    tree->icon_id = 0;
    tree->click = (typeof(tree->click)) {0};
    tree->drag.dropped = (struct ui_tree_drop) {0};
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
        bool hover,
        bool reserve_icon_right)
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

    bool icon_hover = hover && node->icon.left.clickable &&
        rect_contains(ui_tree_icon_rect(tree, node, row_r, reserve_icon_right), ev_mouse_pos());
    struct rgba icon_tint = icon_hover
        ? ui_st.accent.fg
        : (node->icon.left.muted ? ui_st.fg.muted : fg);

    unit x = row_r.x + ui_gap_md + (unit) node->depth * tree->s->indent;
    unit tx = x + ui_tree_toggle_w();
    unit text_x = tx;
    bool draw_thumb = false;
    unit thumb_sz = ui_tree_thumb_px(row_r.h);

    if (node->thumb.tex != 0 && thumb_sz > 0) {
        unit right_x = ui_tree_row_right_x(node, row_r, tx, reserve_icon_right);
        if (tx + thumb_sz <= right_x) {
            draw_thumb = true;
            text_x = tx + thumb_sz + ui_gap_sm;
        }
    }

    ui_widget_render_row(layer_bg, layer_fg, (struct ui_row_render_opts) {
        .row = row_r,
        .radius = tree->s->row.radius,
        .font = font,
        .fg = fg,
        .bg = bg,
        .pad_x = ui_gap_md,
        .text_x = text_x,
        .icon = { .id = (node->thumb.tex != 0) ? icon_nil : node->icon.left.id, .tint = icon_tint },
        .badge = { .id = node->badge.id, .tint = node->badge.tint },
        .icon_right = {
            .id = node->icon.right,
            .tint = fg,
            .reserve = reserve_icon_right,
        },
        .text = strbuf_str(&node->str),
        .text_right = {
            .str = strbuf_str(&node->meta),
            .font = ui_st.font.mono_sm,
            .fg = ui_st.fg.muted,
        },
    });

    if (draw_thumb) {
        struct rect tbox = make_rect(tx, row_r.y + (row_r.h - thumb_sz) / 2, thumb_sz, thumb_sz);
        ui_widget_render_preview(layer_bg, layer_fg, (struct ui_preview_render_opts) {
            .box = tbox,
            .tex = node->thumb.tex,
            .uv = node->thumb.uv,
            .src = { node->thumb.src_w, node->thumb.src_h },
            .checker = { .on = node->thumb.checker },
        });
    }

    unit icon_sz = ui_widget_row_icon_px(row_r.h);
    if (!node->leaf && icon_sz > 0) {
        enum icon_id chev = node->open ? icon_chevron_down : icon_chevron_right;
        ui_widget_render_icon(
                layer_fg, chev, icon_style_outline, row_r, x, icon_sz, ui_st.fg.muted);
    }
}

static void ui_tree_render_drop_line(
        const struct ui_tree_style *s, render_layer layer_fg,
        struct rect drop_r, enum ui_tree_drop_pos pos)
{
    unit x = drop_r.x + s->drop.line.inset;
    unit w = drop_r.w - s->drop.line.inset * 2;
    unit h = s->drop.line.h;
    if (pos == ui_tree_drop_before) {
        render_rect(layer_fg, make_rect(x, drop_r.y, w, h),
                    (struct render_rect_opts) { .fill = s->drop.line.color });
        render_rect(layer_fg, make_rect(x, drop_r.y, s->drop.cap.w, s->drop.cap.h),
                    (struct render_rect_opts) {
                        .fill = s->drop.line.color,
                        .radius = s->drop.cap.radius,
                    });
    }
    else if (pos == ui_tree_drop_after) {
        render_rect(layer_fg, make_rect(x, drop_r.y + drop_r.h - h, w, h),
                    (struct render_rect_opts) { .fill = s->drop.line.color });
    }
}

static void ui_tree_render_rows(
        struct ui_tree *tree,
        render_layer layer_bg,
        render_layer layer_fg,
        struct rect vp)
{
    if (vp.w <= 0 || vp.h <= 0 || !tree->nodes.len) return;

    bool has_icon_right = ui_tree_has_icon_right(tree);
    bool dragging = tree->drag.active && ui_capture_is(&tree->w);
    bool has_drop = dragging &&
                    tree->drag.dst_node != ui_tree_node_nil &&
                    tree->drag.pos != ui_tree_drop_none;
    struct rect drop_r = rect_nil();

    bool tree_hover = ui_widget_hover(tree) && ev_mouse_in(vp);
    size_t first = (size_t) (tree->scroll.y.off / tree->row_h);
    unit y0 = vp.y - (tree->scroll.y.off % tree->row_h);
    ui_tree_node index = ui_tree_row(tree, first);

    render_clip_push(vp);
    while (index != ui_tree_node_nil && y0 < vp.y + vp.h) {
        const struct ui_tree_node *node = &tree->nodes.v[index];
        struct rect row_r = make_rect(vp.x, y0, vp.w, tree->row_h);
        bool selected = node->selected || (tree->multi.enabled
            ? (tree->multi.set && hset_test(tree->multi.set, node->user))
            : (node->user == tree->selected || hset_test(tree->path, index + 1)));
        bool row_hover = !dragging && tree_hover && ev_mouse_in(row_r);

        ui_tree_render_row(
                tree, layer_bg, layer_fg, node, row_r,
                selected, row_hover, has_icon_right);
        if (has_drop && index == tree->drag.dst_node) {
            drop_r = row_r;
            if (tree->drag.pos == ui_tree_drop_into) {
                render_rect(layer_bg, row_r, (struct render_rect_opts) {
                    .fill = tree->s->drop.into.fill,
                    .stroke = tree->s->drop.into.border,
                    .stroke_width = tree->s->drop.into.stroke_w,
                    .radius = tree->s->row.radius,
                });
            }
        }
        y0 += tree->row_h;
        index = ui_tree_next(tree, index);
    }
    if (has_drop && !rect_is_nil(drop_r))
        ui_tree_render_drop_line(tree->s, layer_fg, drop_r, tree->drag.pos);
    render_clip_pop();
}

void ui_tree_render(struct ui_tree *tree)
{
    assert(tree);
    if (tree->w.w <= 0 || tree->w.h <= 0) return;

    ui_tree_sync_scroll(tree);
    if (!tree->multi.enabled) ui_tree_update_path(tree);

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    bool focused = (ui_focus_element() == tree) && ui_widget_active(tree);
    render_rect(layer_bg, tree->w.r, (struct render_rect_opts) {
        .fill = tree->s->bg,
        .stroke = focused ? ui_st.border.focus : tree->s->border,
        .stroke_width = 1.0f,
        .radius = tree->s->radius,
    });

    ui_tree_render_rows(tree, layer_bg, layer_fg, ui_scroll_viewport(&tree->scroll));

    ui_scroll_render(&tree->scroll);
    render_layer_pop();
}

