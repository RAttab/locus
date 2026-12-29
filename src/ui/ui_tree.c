/* ui_tree.c
   Rémi Attab (remi.attab@gmail.com), 15 Sep 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static unit ui_tree_toggle_w(void)
{
    return ui_icon_sm + ui_gap_sm;
}

static unit ui_tree_thumb_px(unit row_h)
{
    return locus_bound(row_h - 4, (unit) 0, (unit) 16);
}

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
    ui_widget_sync_child(&tree->scroll.w, &tree->w);
    tree->scroll.step = tree->row_h;

    size_t vis_n = ui_tree_visible_count(tree);
    struct rect inner = ui_rect_inset(tree->w.r, tree->s->pad);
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
    unit icon_sz = ui_icon_sm;
    unit thumb_sz = ui_tree_thumb_px(tree->row_h);
    unit toggle_w = ui_tree_toggle_w();
    unit pad_x = ui_gap_md;

    for (size_t i = 0; i < tree->nodes.len; ++i) {
        const struct ui_tree_node *n = &tree->nodes.v[i];
        unit w = pad_x * 2 + (unit) n->depth * tree->s->indent + toggle_w;
        if (n->thumb.tex != 0 && thumb_sz > 0) w += thumb_sz + ui_gap_sm;
        else if (icon_valid(n->icon.left.id)) w += icon_sz + ui_gap_sm;
        if (n->str.len) w += font_measure(tree->s->idle.font, strbuf_str(&n->str)).w;
        if (n->meta.len) w += font_measure(ui_st.font.mono_sm, strbuf_str(&n->meta)).w + ui_gap_md;
        if (icon_valid(n->badge.id)) w += icon_sz + ui_gap_sm;
        if (icon_valid(n->icon.right)) w += icon_sz + ui_gap_sm;
        max_w = locus_max(max_w, w);
    }

    size_t vis_rows = locus_bound(ui_tree_visible_count(tree), (size_t) 1, (size_t) 8);
    unit w = locus_max(max_w, (unit) 140) + tree->s->pad.w * 2;
    unit h = ((unit) vis_rows * tree->row_h) + tree->s->pad.h * 2;
    return make_dim(w, h);
}

static struct dim ui_tree_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_tree_intrinsic((const struct ui_tree *) w);
}

static void ui_tree_op_render(struct ui_widget *w)
{
    ui_tree_render((struct ui_tree *) w);
}

static void ui_tree_drag_reset(struct ui_tree *tree)
{
    tree->drag.pending = false;
    tree->drag.active = false;
    tree->drag.src_user = 0;
    tree->drag.start = pos_nil();
    tree->drag.dst_node = ui_tree_node_nil;
    tree->drag.pos = ui_tree_drop_none;
}

static void ui_tree_op_deactivate(struct ui_widget *w)
{
    struct ui_tree *tree = (struct ui_tree *) w;
    ui_capture_release(&tree->w);
    ui_tree_drag_reset(tree);
    ui_widget_deactivate(&tree->scroll.w);
}

static void ui_tree_op_detach(struct ui_widget *w)
{
    struct ui_tree *tree = (struct ui_tree *) w;
    ui_layout_detach_widget(&tree->scroll.w);
}

static void ui_tree_op_free(struct ui_widget *w)
{
    ui_tree_free((struct ui_tree *) w);
}

static const struct ui_widget_ops ui_tree_ops = {
    .measure = ui_tree_op_measure,
    .render = ui_tree_op_render,
    .deactivate = ui_tree_op_deactivate,
    .detach = ui_tree_op_detach,
    .free = ui_tree_op_free,
};


// -----------------------------------------------------------------------------
// tree
// -----------------------------------------------------------------------------

struct ui_tree ui_tree_new(struct ui_tree_opts opts)
{
    const struct ui_tree_style *s = opts.style ? opts.style : &ui_st.tree;
    assert(s);

    unit row_h = opts.row_h > 0 ? opts.row_h : s->row.h;
    struct ui_tree tree = {
        .s = s,
        .row_h = row_h,
        .multi = { .enabled = opts.multi_select },
        .drag = { .enabled = opts.draggable, .dst_node = ui_tree_node_nil },
        .scroll = ui_scroll_new(ui_scroll_vert),
    };
    tree.scroll.step = row_h;

    tree.w = make_ui_widget(dim_nil());
    tree.w.tabbable = true;
    tree.w.nav_keys = true;
    tree.w.page_keys = true;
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

    for (size_t i = 0; i < tree->nodes.cap; ++i) {
        strbuf_free(&tree->nodes.v[i].str);
        strbuf_free(&tree->nodes.v[i].meta);
    }

    arr_free(&tree->nodes);
    hset_free(tree->open);
    hset_free(tree->path);
    hset_free(tree->multi.set);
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
    if (tree->multi.set) hset_clear(tree->multi.set);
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

    bool opened = false;
    while (true) {
        if (!node->leaf && !node->open) {
            node->open = true;
            tree->open = hset_put(tree->open, node->user);
            opened = true;
        }

        if (node->parent == ui_tree_node_nil) break;
        node = &tree->nodes.v[node->parent];
    }

    if (opened && tree->w.w > 0 && tree->w.h > 0)
        ui_tree_sync_scroll(tree);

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

void ui_tree_set_multi(struct ui_tree *tree, const uint64_t *ids, size_t len)
{
    assert(tree);
    assert(!len || ids);
    if (tree->multi.set) hset_clear(tree->multi.set);
    for (size_t i = 0; i < len; ++i) {
        if (ids[i]) tree->multi.set = hset_put(tree->multi.set, ids[i]);
    }
}

uint64_t ui_tree_clicked(const struct ui_tree *tree)
{
    assert(tree);
    return tree->click.user;
}

enum ev_mods ui_tree_click_mods(const struct ui_tree *tree)
{
    assert(tree);
    return tree->click.mods;
}

uint64_t ui_tree_icon_id(const struct ui_tree *tree)
{
    assert(tree);
    return tree->icon_id;
}

bool ui_tree_activated(const struct ui_tree *tree)
{
    assert(tree);
    return tree->activated;
}

bool ui_tree_dropped(const struct ui_tree *tree, struct ui_tree_drop *out)
{
    assert(tree);
    if (tree->drag.dropped.pos == ui_tree_drop_none) return false;
    if (out) *out = tree->drag.dropped;
    return true;
}

size_t ui_tree_collect_range(
        const struct ui_tree *tree, uint64_t a_user, uint64_t b_user,
        uint64_t *out, size_t cap)
{
    assert(tree);
    if (!a_user || !b_user || !tree->nodes.len) return 0;

    size_t pos_a = SIZE_MAX;
    size_t pos_b = SIZE_MAX;
    size_t pos = 0;
    for (ui_tree_node it = 0; it != ui_tree_node_nil; it = ui_tree_next(tree, it)) {
        uint64_t u = tree->nodes.v[it].user;
        if (u == a_user && pos_a == SIZE_MAX) pos_a = pos;
        if (u == b_user && pos_b == SIZE_MAX) pos_b = pos;
        pos++;
    }
    if (pos_a == SIZE_MAX || pos_b == SIZE_MAX) return 0;

    size_t lo = locus_min(pos_a, pos_b);
    size_t hi = locus_max(pos_a, pos_b);
    size_t count = 0;
    pos = 0;
    for (ui_tree_node it = 0; it != ui_tree_node_nil && pos <= hi; it = ui_tree_next(tree, it)) {
        if (pos >= lo) {
            if (out && count < cap) out[count] = tree->nodes.v[it].user;
            count++;
        }
        pos++;
    }
    return count;
}

void ui_tree_clear(struct ui_tree *tree)
{
    assert(tree);
    for (size_t i = 0; i < tree->nodes.len; ++i) {
        strbuf_clear(&tree->nodes.v[i].str);
        strbuf_clear(&tree->nodes.v[i].meta);
    }
    arr_clear(&tree->nodes);
    tree->drag.dst_node = ui_tree_node_nil;
    tree->drag.pos = ui_tree_drop_none;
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
    node->selected = opts.selected;
    node->depth = 0;
    node->icon = (typeof(node->icon)) {
        .left = {
            .id = opts.icon,
            .clickable = opts.icon_clickable,
            .muted = opts.icon_muted,
        },
        .right = opts.icon_right,
    };
    node->badge = (typeof(node->badge)) { .id = opts.badge, .tint = opts.badge_tint };
    node->thumb = opts.thumb;
    node->user = user;
    node->parent = parent;
    strbuf_clear(&node->str);
    strbuf_clear(&node->meta);
    if (opts.meta && *opts.meta) strbuf_set_cstr(&node->meta, opts.meta);

    if (parent != ui_tree_node_nil) {
        struct ui_tree_node *parent_node = &tree->nodes.v[parent];
        assert(parent_node->depth < UINT8_MAX);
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

struct ui_tree_rebuild_guard ui_tree_rebuild_begin(
        struct ui_tree *tree, uint64_t sel_id, bool keep_scroll)
{
    assert(tree);
    unit scroll_y = tree->scroll.y.off;
    ui_tree_clear(tree);
    return (struct ui_tree_rebuild_guard) {
        .tree = tree,
        .sel_id = sel_id,
        .scroll_y = scroll_y,
        .keep_scroll = keep_scroll,
    };
}

void ui_tree_rebuild_end(struct ui_tree_rebuild_guard *g)
{
    if (!g || !g->tree) return;
    struct ui_tree *tree = g->tree;
    g->tree = nullptr;

    ui_tree_sync_scroll(tree);
    if (g->sel_id) (void) ui_tree_select(tree, g->sel_id);
    else ui_tree_deselect(tree);

    if (g->keep_scroll)
        ui_scroll_to(&tree->scroll, tree->scroll.x.off, g->scroll_y);
}

