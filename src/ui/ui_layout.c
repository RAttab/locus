/* ui_layout.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & lifecycle
// -----------------------------------------------------------------------------

static struct ui_builder *ui_builder_cur = nullptr;

static struct
{
    arr(unit) sizes;
    arr(uint8_t) locked;
} ui_layout_scratch = {0};

void ui_layout_close(void)
{
    arr_free(&ui_layout_scratch.sizes);
    arr_free(&ui_layout_scratch.locked);
    ui_builder_cur = nullptr;
}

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
// sizing primitives
// -----------------------------------------------------------------------------

static unit ui_layout_round_unit(double v)
{
    if (!isfinite(v) || v <= 0.0) return 0;
    if (v >= (double) INT32_MAX) return INT32_MAX;
    return (unit) lround(v);
}

static unit ui_layout_add_sat(unit a, unit b)
{
    unit sum = 0;
    if (ckd_add(&sum, a, b) || sum > INT32_MAX) return INT32_MAX;
    return sum;
}

static unit ui_len_clamp_val(struct ui_len len, unit val)
{
    if (len.min > 0 && val < len.min) val = len.min;
    if (len.max > 0 && val > len.max) val = len.max;
    return locus_max(val, (unit) 0);
}

static struct ui_len ui_node_axis_len(const struct ui_node *n, bool horiz)
{
    struct ui_len len = horiz ? n->w : n->h;
    if (n->kind == ui_node_item && len.kind == ui_len_fit && n->widget) {
        unit raw = horiz ? n->widget->size.w : n->widget->size.h;
        if (raw == ui_layout_inf)
            return ui_len_clamp(ui_grow(1.0f), len.min, len.max);
    }
    return len;
}

static unit ui_len_resolve_measure(struct ui_len len, unit intrinsic, unit avail)
{
    switch (len.kind)
    {
    case ui_len_px: { return ui_len_clamp_val(len, ui_layout_round_unit((double) len.val)); }
    case ui_len_pct: {
        unit raw = avail > 0
            ? ui_layout_round_unit((double) avail * (double) len.val)
            : intrinsic;
        return ui_len_clamp_val(len, raw);
    }
    case ui_len_grow:
    case ui_len_fit: { return ui_len_clamp_val(len, intrinsic); }
    default: { assert(false); }
    }
}

static void ui_layout_distribute(
        const struct ui_len *lens,
        const unit *intrinsic,
        size_t count,
        unit avail,
        unit *out_sizes,
        uint8_t *locked)
{
    unit fixed_sum = 0;
    size_t grow_count = 0;

    for (size_t i = 0; i < count; ++i) {
        struct ui_len l = lens[i];
        locked[i] = 0;
        switch (l.kind)
        {
        case ui_len_px: {
            out_sizes[i] = ui_len_clamp_val(l, ui_layout_round_unit((double) l.val));
            fixed_sum = ui_layout_add_sat(fixed_sum, out_sizes[i]);
            locked[i] = 1;
            break;
        }
        case ui_len_pct: {
            unit raw = ui_layout_round_unit((double) avail * (double) l.val);
            out_sizes[i] = ui_len_clamp_val(l, raw);
            fixed_sum = ui_layout_add_sat(fixed_sum, out_sizes[i]);
            locked[i] = 1;
            break;
        }
        case ui_len_fit: {
            out_sizes[i] = ui_len_clamp_val(l, intrinsic[i]);
            fixed_sum = ui_layout_add_sat(fixed_sum, out_sizes[i]);
            locked[i] = 1;
            break;
        }
        case ui_len_grow: {
            out_sizes[i] = 0;
            grow_count++;
            break;
        }
        default: { assert(false); }
        }
    }

    if (!grow_count) return;

    unit rem = locus_max(avail - fixed_sum, (unit) 0);

    // Iteratively lock grow tracks that hit min/max clamps before distributing
    // the remaining space proportionally with pixel remainder absorption.
    for (size_t iter = 0; iter < grow_count; ++iter) {
        double weight_sum = 0.0;
        for (size_t i = 0; i < count; ++i) {
            if (!locked[i]) weight_sum += (double) f32_pos_or(lens[i].val, 1.0f);
        }
        if (!isfinite(weight_sum) || weight_sum <= 0.0) return;

        bool clamped = false;
        for (size_t i = 0; i < count; ++i) {
            if (locked[i]) continue;
            double w = (double) f32_pos_or(lens[i].val, 1.0f);
            unit share = ui_layout_round_unit(floor(((double) rem * w) / weight_sum));
            if (lens[i].min > 0 && share < lens[i].min) {
                out_sizes[i] = lens[i].min;
                rem = locus_max(rem - out_sizes[i], (unit) 0);
                locked[i] = 1;
                clamped = true;
            }
            else if (lens[i].max > 0 && share > lens[i].max) {
                out_sizes[i] = lens[i].max;
                rem = locus_max(rem - out_sizes[i], (unit) 0);
                locked[i] = 1;
                clamped = true;
            }
        }
        if (!clamped) break;
    }

    double weight_sum = 0.0;
    size_t last_open = SIZE_MAX;
    for (size_t i = 0; i < count; ++i) {
        if (locked[i]) continue;
        weight_sum += (double) f32_pos_or(lens[i].val, 1.0f);
        last_open = i;
    }
    if (last_open == SIZE_MAX || !isfinite(weight_sum) || weight_sum <= 0.0) return;

    unit assigned = 0;
    for (size_t i = 0; i < count; ++i) {
        if (locked[i]) continue;
        double w = (double) f32_pos_or(lens[i].val, 1.0f);
        out_sizes[i] = ui_layout_round_unit(floor(((double) rem * w) / weight_sum));
        assigned += out_sizes[i];
    }

    unit leftover = rem - assigned;
    for (size_t i = 0; i < count && leftover > 0; ++i) {
        if (locked[i]) continue;
        if (lens[i].max > 0 && out_sizes[i] >= lens[i].max) continue;
        out_sizes[i]++;
        leftover--;
    }
}

static unit ui_align_pos(unit start, unit avail, unit sz, enum ui_align align)
{
    switch (align)
    {
    case ui_align_center: { return start + locus_max((avail - sz) / 2, (unit) 0); }
    case ui_align_end:    { return start + locus_max(avail - sz, (unit) 0); }
    case ui_align_start:
    case ui_align_stretch:
    default:              { return start; }
    }
}


// -----------------------------------------------------------------------------
// pass 1: measure
// -----------------------------------------------------------------------------

static struct dim ui_layout_measure(
        struct ui_layout_tree *, ui_block, struct dim avail);

static uint8_t ui_grid_span(const struct ui_node *cn, uint8_t ncols)
{
    uint8_t s = cn->col_span ? cn->col_span : 1;
    return locus_bound(s, (uint8_t) 1, ncols);
}

static void ui_grid_measure_cols(
        const struct ui_layout_tree *tree,
        const struct ui_node *n,
        uint8_t ncols,
        unit col_w[ui_grid_max_cols],
        unit *out_h,
        size_t *out_rows)
{
    memset(col_w, 0, sizeof(unit) * ncols);
    unit gap_x = n->gap;
    unit total_h = 0;
    size_t nrows = 0;
    uint8_t col = 0;
    unit row_h = 0;
    bool has_span = false;

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
        if (!ui_node_self_visible(tree, c)) continue;
        const struct ui_node *cn = &tree->nodes.v[c];
        uint8_t span = ui_grid_span(cn, ncols);
        if (span > 1) has_span = true;

        if (col + span > ncols) {
            total_h += row_h;
            nrows++;
            col = 0;
            row_h = 0;
        }

        if (span == 1) col_w[col] = locus_max(col_w[col], cn->measured.w);
        row_h = locus_max(row_h, cn->measured.h);
        col += span;
        if (col >= ncols) {
            total_h += row_h;
            nrows++;
            col = 0;
            row_h = 0;
        }
    }
    if (col > 0) {
        total_h += row_h;
        nrows++;
    }

    if (has_span) {
        col = 0;
        for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
            if (!ui_node_self_visible(tree, c)) continue;
            const struct ui_node *cn = &tree->nodes.v[c];
            uint8_t span = ui_grid_span(cn, ncols);
            if (col + span > ncols) col = 0;

            if (span > 1) {
                unit span_w = (unit) (span - 1) * gap_x;
                for (uint8_t k = 0; k < span; ++k) span_w += col_w[col + k];
                if (cn->measured.w > span_w)
                    col_w[col + span - 1] += cn->measured.w - span_w;
            }
            col = (uint8_t) ((col + span) % ncols);
        }
    }

    if (out_h) *out_h = total_h;
    if (out_rows) *out_rows = nrows;
}

static struct dim ui_layout_measure_linear(
        struct ui_layout_tree *tree, struct ui_node *n, struct dim inner_avail)
{
    bool is_row = (n->kind == ui_node_row);
    unit sum_main = 0;
    unit max_cross = 0;
    size_t vis = 0;

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
        struct dim cd = ui_layout_measure(tree, c, inner_avail);
        if (!ui_node_self_visible(tree, c)) continue;
        vis++;
        sum_main += is_row ? cd.w : cd.h;
        max_cross = locus_max(max_cross, is_row ? cd.h : cd.w);
    }

    if (vis > 1) sum_main += (unit) (vis - 1) * n->gap;
    if (!vis) return dim_nil();

    return make_dim(
            (is_row ? sum_main : max_cross) + n->pad.w * 2,
            (is_row ? max_cross : sum_main) + n->pad.h * 2);
}

static struct dim ui_layout_measure_grid(
        struct ui_layout_tree *tree, struct ui_node *n, struct dim inner_avail)
{
    uint8_t ncols = locus_bound(n->ncols, (uint8_t) 1, (uint8_t) ui_grid_max_cols);
    unit gap_x = n->gap;
    unit gap_y = n->gap_y ? n->gap_y : n->gap;

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling)
        (void) ui_layout_measure(tree, c, inner_avail);

    unit col_w[ui_grid_max_cols];
    unit total_h = 0;
    size_t nrows = 0;
    ui_grid_measure_cols(tree, n, ncols, col_w, &total_h, &nrows);
    if (!nrows) return dim_nil();

    unit total_w = 0;
    for (uint8_t c = 0; c < ncols; ++c) {
        if (n->cols[c].kind == ui_len_px)
            col_w[c] = ui_len_clamp_val(n->cols[c], ui_layout_round_unit((double) n->cols[c].val));
        else col_w[c] = ui_len_clamp_val(n->cols[c], col_w[c]);
        total_w += col_w[c];
    }
    if (ncols > 1) total_w += (unit) (ncols - 1) * gap_x;
    if (nrows > 1) total_h += (unit) (nrows - 1) * gap_y;

    return make_dim(total_w + n->pad.w * 2, total_h + n->pad.h * 2);
}

static struct dim ui_layout_measure(
        struct ui_layout_tree *tree, ui_block ix, struct dim avail)
{
    struct ui_node *n = &tree->nodes.v[ix];
    if (!ui_node_self_visible(tree, ix)) {
        n->measured = dim_nil();
        return dim_nil();
    }

    struct ui_len lw = ui_node_axis_len(n, true);
    struct ui_len lh = ui_node_axis_len(n, false);
    unit est_w = (lw.kind == ui_len_px) ? ui_layout_round_unit((double) lw.val) : avail.w;
    unit est_h = (lh.kind == ui_len_px) ? ui_layout_round_unit((double) lh.val) : avail.h;
    struct dim inner_avail = make_dim(
            locus_max(est_w - n->pad.w * 2, (unit) 0),
            locus_max(est_h - n->pad.h * 2, (unit) 0));

    struct dim raw = dim_nil();
    switch (n->kind)
    {
    case ui_node_spacer:
    case ui_node_custom: { break; }
    case ui_node_item: {
        const struct ui_widget *w = n->widget;
        raw = (w->ops && w->ops->measure)
            ? w->ops->measure(w, avail)
            : make_dim(locus_max(w->size.w, (unit) 0), locus_max(w->size.h, (unit) 0));
        break;
    }
    case ui_node_row:
    case ui_node_col: {
        raw = ui_layout_measure_linear(tree, n, inner_avail);
        break;
    }
    case ui_node_grid: {
        raw = ui_layout_measure_grid(tree, n, inner_avail);
        break;
    }
    default: { assert(false); }
    }

    n->measured = make_dim(
            ui_len_resolve_measure(lw, raw.w, avail.w),
            ui_len_resolve_measure(lh, raw.h, avail.h));
    return n->measured;
}


// -----------------------------------------------------------------------------
// pass 2: arrange
// -----------------------------------------------------------------------------

static void ui_layout_arrange(struct ui_layout_tree *, ui_block, struct rect);

static void ui_layout_clear_rects(struct ui_layout_tree *tree, ui_block ix)
{
    struct ui_node *n = &tree->nodes.v[ix];
    n->rect = rect_nil();
    if (n->kind == ui_node_item && n->widget) n->widget->r = rect_nil();
    else if (n->kind == ui_node_custom && n->out_rect) *n->out_rect = rect_nil();

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling)
        ui_layout_clear_rects(tree, c);
}

static struct rect ui_layout_apply_scroll(
        struct ui_node *n, struct rect rect, struct dim content)
{
    struct rect in = make_rect(
            rect.x + n->pad.w,
            rect.y + n->pad.h,
            locus_max(rect.w - n->pad.w * 2, (unit) 0),
            locus_max(rect.h - n->pad.h * 2, (unit) 0));
    if (!n->scroll) return in;

    struct dim inner_content = make_dim(
            locus_max(content.w - n->pad.w * 2, (unit) 0),
            locus_max(content.h - n->pad.h * 2, (unit) 0));
    ui_scroll_set_area(n->scroll, in, inner_content);

    struct rect vp = ui_scroll_viewport(n->scroll);
    struct pos off = ui_scroll_offset(n->scroll);
    unit w = (n->scroll->axes & ui_scroll_hori)
        ? locus_max(vp.w, inner_content.w) : vp.w;
    unit h = (n->scroll->axes & ui_scroll_vert)
        ? locus_max(vp.h, inner_content.h) : vp.h;
    return make_rect(vp.x - off.x, vp.y - off.y, w, h);
}

static unit ui_layout_child_cross(
        const struct ui_node *child,
        bool is_row,
        unit avail_cross,
        enum ui_align eff_align)
{
    struct ui_len clen = ui_node_axis_len(child, !is_row);
    unit intrinsic = is_row ? child->measured.h : child->measured.w;
    bool is_container = (child->kind == ui_node_col || child->kind == ui_node_row ||
            child->kind == ui_node_grid);

    switch (clen.kind)
    {
    case ui_len_px:   { return ui_len_clamp_val(clen, ui_layout_round_unit((double) clen.val)); }
    case ui_len_pct:  { return ui_len_clamp_val(clen, ui_layout_round_unit((double) avail_cross * (double) clen.val)); }
    case ui_len_grow: { return ui_len_clamp_val(clen, avail_cross); }
    case ui_len_fit: {
        if (eff_align == ui_align_stretch || (is_container && eff_align == ui_align_start))
            return ui_len_clamp_val(clen, avail_cross);
        return locus_min(intrinsic, avail_cross);
    }
    default: { assert(false); }
    }
}

static void ui_layout_arrange_linear(
        struct ui_layout_tree *tree, ui_block ix, struct rect rect)
{
    struct ui_node *n = &tree->nodes.v[ix];
    bool is_row = (n->kind == ui_node_row);

    size_t vis = 0;
    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
        if (ui_node_self_visible(tree, c)) vis++;
    }
    if (!vis) {
        if (n->scroll) ui_scroll_set_area(n->scroll, rect, dim_nil());
        return;
    }

    struct rect in = ui_layout_apply_scroll(n, rect, n->measured);
    unit avail_main = is_row ? in.w : in.h;
    unit avail_cross = is_row ? in.h : in.w;
    unit gaps = vis > 1 ? (unit) (vis - 1) * n->gap : 0;
    unit dist_avail = locus_max(avail_main - gaps, (unit) 0);

    unit stack_sz[16];
    uint8_t stack_lock[16];
    struct ui_len stack_lens[16];
    unit stack_intr[16];
    unit *sizes = stack_sz;
    uint8_t *locked = stack_lock;

    arr(struct ui_len) dyn_lens = {0};
    arr(unit) dyn_intr = {0};
    struct ui_len *lens = stack_lens;
    unit *intr = stack_intr;

    if (vis > 16) {
        arr_resize(&ui_layout_scratch.sizes, vis);
        arr_resize(&ui_layout_scratch.locked, vis);
        sizes = ui_layout_scratch.sizes.v;
        locked = ui_layout_scratch.locked.v;
        arr_resize(&dyn_lens, vis);
        arr_resize(&dyn_intr, vis);
        lens = dyn_lens.v;
        intr = dyn_intr.v;
    }

    size_t k = 0;
    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
        if (!ui_node_self_visible(tree, c)) continue;
        const struct ui_node *cn = &tree->nodes.v[c];
        lens[k] = ui_node_axis_len(cn, is_row);
        intr[k] = is_row ? cn->measured.w : cn->measured.h;
        k++;
    }

    ui_layout_distribute(lens, intr, vis, dist_avail, sizes, locked);

    if (vis > 16) {
        arr_free(&dyn_lens);
        arr_free(&dyn_intr);
    }

    unit cursor = is_row ? in.x : in.y;
    k = 0;
    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
        if (!ui_node_self_visible(tree, c)) {
            ui_layout_clear_rects(tree, c);
            continue;
        }

        struct ui_node *cn = &tree->nodes.v[c];
        bool is_container = (cn->kind == ui_node_col || cn->kind == ui_node_row ||
                cn->kind == ui_node_grid);
        enum ui_align align = (!is_container && cn->align != ui_align_start)
            ? cn->align : n->align;
        unit main_sz = sizes[k++];
        unit cross_sz = ui_layout_child_cross(cn, is_row, avail_cross, align);
        unit cross_pos = ui_align_pos(is_row ? in.y : in.x, avail_cross, cross_sz, align);

        cn->rect = is_row
            ? make_rect(cursor, cross_pos, main_sz, cross_sz)
            : make_rect(cross_pos, cursor, cross_sz, main_sz);
        cursor += main_sz + n->gap;
    }

    // Recurse after finishing scratch usage so child calls never alias sizes[].
    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
        if (ui_node_self_visible(tree, c))
            ui_layout_arrange(tree, c, tree->nodes.v[c].rect);
    }
}

static struct rect ui_grid_cell_item_rect(
        const struct ui_node *grid,
        const struct ui_node *cn,
        struct rect cell,
        struct ui_len col_len)
{
    enum ui_align align = (cn->align != ui_align_start) ? cn->align : grid->align;
    struct ui_len lw = ui_node_axis_len(cn, true);
    struct ui_len lh = ui_node_axis_len(cn, false);

    unit w = cell.w;
    if (lw.kind == ui_len_px) w = ui_len_clamp_val(lw, ui_layout_round_unit((double) lw.val));
    else if (lw.kind == ui_len_pct)
        w = ui_len_clamp_val(lw, ui_layout_round_unit((double) cell.w * (double) lw.val));
    else if (lw.kind == ui_len_fit && col_len.kind != ui_len_grow &&
             align != ui_align_stretch && cn->kind == ui_node_item)
        w = locus_min(cn->measured.w, cell.w);

    unit h = cell.h;
    if (lh.kind == ui_len_px) h = ui_len_clamp_val(lh, ui_layout_round_unit((double) lh.val));
    else if (lh.kind == ui_len_pct)
        h = ui_len_clamp_val(lh, ui_layout_round_unit((double) cell.h * (double) lh.val));
    else if (lh.kind == ui_len_fit && align != ui_align_stretch)
        h = locus_min(cn->measured.h, cell.h);

    unit x = ui_align_pos(cell.x, cell.w, w, align);
    unit y = ui_align_pos(cell.y, cell.h, h, align);
    return make_rect(x, y, w, h);
}

static void ui_layout_arrange_grid(
        struct ui_layout_tree *tree, ui_block ix, struct rect rect)
{
    struct ui_node *n = &tree->nodes.v[ix];
    uint8_t ncols = locus_bound(n->ncols, (uint8_t) 1, (uint8_t) ui_grid_max_cols);
    unit gap_x = n->gap;
    unit gap_y = n->gap_y ? n->gap_y : n->gap;

    unit col_intr[ui_grid_max_cols];
    ui_grid_measure_cols(tree, n, ncols, col_intr, nullptr, nullptr);

    struct rect in = ui_layout_apply_scroll(n, rect, n->measured);
    unit gaps_x = ncols > 1 ? (unit) (ncols - 1) * gap_x : 0;
    unit col_w[ui_grid_max_cols] = {0};
    uint8_t locked[ui_grid_max_cols] = {0};
    ui_layout_distribute(n->cols, col_intr, ncols, locus_max(in.w - gaps_x, (unit) 0), col_w, locked);

    unit col_x[ui_grid_max_cols];
    unit cur_x = in.x;
    for (uint8_t c = 0; c < ncols; ++c) {
        col_x[c] = cur_x;
        cur_x += col_w[c] + gap_x;
    }

    unit cur_y = in.y;
    ui_block row_head = n->first_child;
    while (row_head != ui_block_nil) {
        if (!ui_node_self_visible(tree, row_head)) {
            ui_layout_clear_rects(tree, row_head);
            row_head = tree->nodes.v[row_head].next_sibling;
            continue;
        }

        uint8_t col = 0;
        unit row_h = 0;
        ui_block it = row_head;
        ui_block row_end = ui_block_nil;

        while (it != ui_block_nil) {
            if (!ui_node_self_visible(tree, it)) {
                it = tree->nodes.v[it].next_sibling;
                continue;
            }
            const struct ui_node *cn = &tree->nodes.v[it];
            uint8_t span = ui_grid_span(cn, ncols);
            if (col + span > ncols) { row_end = it; break; }
            row_h = locus_max(row_h, cn->measured.h);
            col += span;
            it = cn->next_sibling;
            if (col >= ncols) { row_end = it; break; }
        }

        col = 0;
        for (ui_block c = row_head; c != row_end; c = tree->nodes.v[c].next_sibling) {
            if (!ui_node_self_visible(tree, c)) {
                ui_layout_clear_rects(tree, c);
                continue;
            }
            struct ui_node *cn = &tree->nodes.v[c];
            uint8_t span = ui_grid_span(cn, ncols);
            unit cell_w = (unit) (span - 1) * gap_x;
            for (uint8_t k = 0; k < span; ++k) cell_w += col_w[col + k];

            struct rect cell = make_rect(col_x[col], cur_y, cell_w, row_h);
            cn->rect = ui_grid_cell_item_rect(n, cn, cell, n->cols[col]);
            ui_layout_arrange(tree, c, cn->rect);
            col += span;
        }

        cur_y += row_h + gap_y;
        row_head = row_end;
    }
}

static void ui_layout_arrange(
        struct ui_layout_tree *tree, ui_block ix, struct rect rect)
{
    struct ui_node *n = &tree->nodes.v[ix];
    n->rect = rect;

    if (!ui_node_self_visible(tree, ix)) {
        ui_layout_clear_rects(tree, ix);
        return;
    }

    switch (n->kind)
    {
    case ui_node_spacer: { break; }
    case ui_node_item:   { if (n->widget) n->widget->r = rect; break; }
    case ui_node_custom: { if (n->out_rect) *n->out_rect = rect; break; }
    case ui_node_row:
    case ui_node_col:    { ui_layout_arrange_linear(tree, ix, rect); break; }
    case ui_node_grid:   { ui_layout_arrange_grid(tree, ix, rect); break; }
    default:             { assert(false); }
    }
}

void ui_layout_solve(struct ui_layout_tree *tree, struct rect area)
{
    assert(tree);
    if (!tree->dirty && rect_eq(tree->area, area)) return;

    tree->area = area;
    tree->dirty = false;
    if (tree->root == ui_block_nil || !tree->nodes.len) return;

    (void) ui_layout_measure(tree, tree->root, rect_dim(area));
    ui_layout_arrange(tree, tree->root, area);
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
