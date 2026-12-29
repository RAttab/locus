/* ui_layout_solve.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// scratch & sizing primitives
// -----------------------------------------------------------------------------

static struct
{
    arr(unit) sizes;
    arr(struct ui_len) lens;
    arr(unit) intrinsic;
    struct bits locked;
} ui_layout_scratch = {0};

static void ui_layout_solve_close(void)
{
    arr_free(&ui_layout_scratch.sizes);
    arr_free(&ui_layout_scratch.lens);
    arr_free(&ui_layout_scratch.intrinsic);
    bits_free(&ui_layout_scratch.locked);
}

static bool ui_node_is_container(const struct ui_node *n)
{
    return n->kind == ui_node_col || n->kind == ui_node_row ||
           n->kind == ui_node_grid || n->kind == ui_node_subtree;
}

static unit ui_layout_round_unit(double v)
{
    if (!f64_is_pos(v)) return 0;
    if (v >= (double) INT32_MAX) return INT32_MAX;
    return (unit) lround(v);
}

static unit ui_len_px_val(unit px)
{
    return locus_bound(px, (unit) 0, (unit) INT32_MAX);
}

static unit ui_len_clamp_val(struct ui_len len, unit val)
{
    if (len.min > 0 && val < len.min) val = len.min;
    if (len.max > 0 && val > len.max) val = len.max;
    return locus_bound(val, (unit) 0, (unit) INT32_MAX);
}

static unit ui_len_resolve_axis(
        struct ui_len len, unit avail, unit fit_val, unit grow_val)
{
    switch (len.kind)
    {
    case ui_len_px:   { return ui_len_clamp_val(len, ui_len_px_val(len.px)); }
    case ui_len_pct:  { return ui_len_clamp_val(len, ui_layout_round_unit((double) avail * (double) len.val)); }
    case ui_len_fit:  { return fit_val; }
    case ui_len_grow: { return grow_val; }
    default:          { assert(false); }
    }
}

static unit ui_len_resolve_measure(struct ui_len len, unit intrinsic, unit avail)
{
    if (len.kind == ui_len_px) return ui_len_clamp_val(len, ui_len_px_val(len.px));
    if (len.kind == ui_len_pct && avail > 0)
        return ui_len_clamp_val(len, ui_layout_round_unit((double) avail * (double) len.val));
    return ui_len_clamp_val(len, intrinsic);
}

static void ui_layout_dist_lock_clamped(
        const struct ui_len *lens, size_t count, size_t grow_count,
        unit *rem, struct bits *locked, unit *out_sizes)
{
    // Iteratively freeze grow tracks that violate min/max clamps against a
    // pass-consistent (rem_snap, weight_sum) snapshot before distributing space.
    for (size_t iter = 0; iter < grow_count; ++iter) {
        double weight_sum = 0.0;
        for (size_t i = 0; i < count; ++i)
            if (!bits_test(locked, i)) weight_sum += (double) f32_pos_or(lens[i].val, 1.0f);
        if (!f64_is_pos(weight_sum)) return;

        unit rem_snap = *rem;
        int64_t delta = 0;
        bool has_min = false, has_max = false;
        for (size_t i = 0; i < count; ++i) {
            if (bits_test(locked, i)) continue;
            double w = (double) f32_pos_or(lens[i].val, 1.0f);
            unit share = ui_layout_round_unit(floor(((double) rem_snap * w) / weight_sum));
            if (lens[i].min > 0 && share < lens[i].min) {
                delta += (int64_t) lens[i].min - share;
                has_min = true;
            }
            else if (lens[i].max > 0 && share > lens[i].max) {
                delta += (int64_t) lens[i].max - share;
                has_max = true;
            }
        }
        if (!has_min && !has_max) break;

        bool freeze_min = (delta >= 0);
        bool freeze_max = (delta <= 0);
        bool froze = false;
        for (size_t i = 0; i < count; ++i) {
            if (bits_test(locked, i)) continue;
            double w = (double) f32_pos_or(lens[i].val, 1.0f);
            unit share = ui_layout_round_unit(floor(((double) rem_snap * w) / weight_sum));
            unit bound = 0;
            if (freeze_min && lens[i].min > 0 && share < lens[i].min) bound = lens[i].min;
            else if (freeze_max && lens[i].max > 0 && share > lens[i].max) bound = lens[i].max;
            else continue;

            out_sizes[i] = bound;
            *rem = locus_max(*rem - bound, (unit) 0);
            bits_set(locked, i);
            froze = true;
        }
        if (!froze) break;
    }
}

static void ui_layout_dist_assign(
        const struct ui_len *lens, size_t count, unit rem,
        const struct bits *locked, unit *out_sizes)
{
    double weight_sum = 0.0;
    for (size_t i = 0; i < count; ++i) {
        if (bits_test(locked, i)) continue;
        weight_sum += (double) f32_pos_or(lens[i].val, 1.0f);
    }
    if (!f64_is_pos(weight_sum)) return;

    unit assigned = 0;
    for (size_t i = 0; i < count; ++i) {
        if (bits_test(locked, i)) continue;
        double w = (double) f32_pos_or(lens[i].val, 1.0f);
        out_sizes[i] = ui_layout_round_unit(floor(((double) rem * w) / weight_sum));
        assigned += out_sizes[i];
    }

    unit leftover = rem - assigned;
    for (size_t i = 0; i < count && leftover > 0; ++i) {
        if (bits_test(locked, i)) continue;
        if (lens[i].max > 0 && out_sizes[i] >= lens[i].max) continue;
        out_sizes[i]++;
        leftover--;
    }
}

static void ui_layout_distribute(
        const struct ui_len *lens, const unit *intrinsic, size_t count,
        unit avail, unit *out_sizes)
{
    struct bits *locked = &ui_layout_scratch.locked;
    bits_grow(locked, count);
    bits_clear(locked);

    unit fixed_sum = 0;
    size_t grow_count = 0;

    for (size_t i = 0; i < count; ++i) {
        struct ui_len l = lens[i];
        if (l.kind == ui_len_grow) {
            out_sizes[i] = 0;
            grow_count++;
            continue;
        }

        out_sizes[i] = ui_len_resolve_axis(l, avail, ui_len_clamp_val(l, intrinsic[i]), 0);
        fixed_sum = locus_min(fixed_sum + out_sizes[i], (unit) INT32_MAX);
        bits_set(locked, i);
    }

    if (!grow_count) return;

    unit rem = locus_max(avail - fixed_sum, (unit) 0);
    ui_layout_dist_lock_clamped(lens, count, grow_count, &rem, locked, out_sizes);
    ui_layout_dist_assign(lens, count, rem, locked, out_sizes);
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
        struct ui_layout_tree *, ui_node, struct dim avail);

static uint8_t ui_grid_span(const struct ui_node *cn, uint8_t ncols)
{
    uint8_t s = cn->grid.span ? cn->grid.span : 1;
    return locus_bound(s, (uint8_t) 1, ncols);
}

static ui_node ui_grid_row_end(
        const struct ui_layout_tree *tree, ui_node row_head, uint8_t ncols, unit *out_row_h)
{
    uint8_t col = 0;
    unit row_h = 0;
    ui_node it = row_head;

    while (it != ui_node_nil) {
        const struct ui_node *cn = &tree->nodes.v[it];
        if (!cn->visible) {
            it = cn->tree.next;
            continue;
        }
        uint8_t span = ui_grid_span(cn, ncols);
        if (col + span > ncols) break; // Flush partial row; item starts next row at col 0.
        row_h = locus_max(row_h, cn->out.measured.h);
        col += span;
        it = cn->tree.next;
        if (col >= ncols) break;
    }

    if (out_row_h) *out_row_h = row_h;
    return it;
}

static void ui_grid_apply_spans(
        const struct ui_layout_tree *tree, const struct ui_node *n,
        uint8_t ncols, unit col_w[ui_grid_max_cols])
{
    unit gap_x = n->box.gap.x;
    ui_node row_head = n->tree.first;

    while (row_head != ui_node_nil) {
        ui_node row_end = ui_grid_row_end(tree, row_head, ncols, nullptr);
        uint8_t col = 0;
        for (ui_node c = row_head; c != row_end; c = tree->nodes.v[c].tree.next) {
            const struct ui_node *cn = &tree->nodes.v[c];
            if (!cn->visible) continue;
            uint8_t span = ui_grid_span(cn, ncols);
            if (span > 1) {
                unit span_w = (unit) (span - 1) * gap_x;
                for (uint8_t k = 0; k < span; ++k) span_w += col_w[col + k];
                if (cn->out.measured.w > span_w)
                    col_w[col + span - 1] += cn->out.measured.w - span_w;
            }
            col += span;
        }
        row_head = row_end;
    }
}

static void ui_grid_measure_cols(
        const struct ui_layout_tree *tree, const struct ui_node *n, uint8_t ncols,
        unit col_w[ui_grid_max_cols], unit *out_h, size_t *out_rows)
{
    memset(col_w, 0, sizeof(unit) * ncols);
    unit total_h = 0;
    size_t nrows = 0;
    bool has_span = false;
    ui_node row_head = n->tree.first;

    while (row_head != ui_node_nil) {
        unit row_h = 0;
        ui_node row_end = ui_grid_row_end(tree, row_head, ncols, &row_h);
        uint8_t col = 0;
        bool row_has_vis = false;
        for (ui_node c = row_head; c != row_end; c = tree->nodes.v[c].tree.next) {
            const struct ui_node *cn = &tree->nodes.v[c];
            if (!cn->visible) continue;
            row_has_vis = true;
            uint8_t span = ui_grid_span(cn, ncols);
            if (span > 1) has_span = true;
            else col_w[col] = locus_max(col_w[col], cn->out.measured.w);
            col += span;
        }
        if (row_has_vis) { total_h += row_h; nrows++; }
        row_head = row_end;
    }

    if (has_span) ui_grid_apply_spans(tree, n, ncols, col_w);
    if (out_h) *out_h = total_h;
    if (out_rows) *out_rows = nrows;
}

static struct dim ui_layout_measure_grid(
        struct ui_layout_tree *tree, struct ui_node *n, struct dim inner_avail)
{
    uint8_t ncols = n->grid.ncols;
    assert(ncols >= 1 && ncols <= ui_grid_max_cols);

    unit gap_x = n->box.gap.x;
    unit gap_y = n->box.gap.y ? n->box.gap.y : n->box.gap.x;

    ui_node_foreach_visible_child(tree, n, c) {
        (void) ui_layout_measure(tree, c, inner_avail);
    }

    unit col_w[ui_grid_max_cols];
    unit total_h = 0;
    size_t nrows = 0;
    ui_grid_measure_cols(tree, n, ncols, col_w, &total_h, &nrows);
    if (!nrows) return dim_nil();

    unit total_w = 0;
    for (uint8_t c = 0; c < ncols; ++c) {
        if (n->grid.cols[c].kind == ui_len_px)
            col_w[c] = ui_len_clamp_val(n->grid.cols[c], ui_len_px_val(n->grid.cols[c].px));
        else col_w[c] = ui_len_clamp_val(n->grid.cols[c], col_w[c]);
        total_w += col_w[c];
    }
    if (ncols > 1) total_w += (unit) (ncols - 1) * gap_x;
    if (nrows > 1) total_h += (unit) (nrows - 1) * gap_y;

    return make_dim(total_w + n->box.pad.w * 2, total_h + n->box.pad.h * 2);
}

static struct dim ui_layout_measure_linear(
        struct ui_layout_tree *tree, struct ui_node *n, struct dim inner_avail)
{
    bool is_row = (n->kind == ui_node_row);
    unit sum_main = 0;
    unit max_cross = 0;
    size_t vis = 0;

    ui_node_foreach_visible_child(tree, n, c) {
        struct dim cd = ui_layout_measure(tree, c, inner_avail);
        vis++;
        sum_main += is_row ? cd.w : cd.h;
        max_cross = locus_max(max_cross, is_row ? cd.h : cd.w);
    }

    if (vis > 1) sum_main += (unit) (vis - 1) * n->box.gap.x;
    if (!vis) return dim_nil();

    return make_dim(
            (is_row ? sum_main : max_cross) + n->box.pad.w * 2,
            (is_row ? max_cross : sum_main) + n->box.pad.h * 2);
}

static struct dim ui_layout_measure(
        struct ui_layout_tree *tree, ui_node ix, struct dim avail)
{
    struct ui_node *n = &tree->nodes.v[ix];
    assert(n->visible);

    struct ui_len lw = n->box.w;
    struct ui_len lh = n->box.h;
    unit est_w = (lw.kind == ui_len_px) ? ui_len_px_val(lw.px) : avail.w;
    unit est_h = (lh.kind == ui_len_px) ? ui_len_px_val(lh.px) : avail.h;
    struct dim inner_avail = ui_dim_inset(make_dim(est_w, est_h), n->box.pad);

    struct dim raw = dim_nil();
    switch (n->kind)
    {
    case ui_node_spacer:
    case ui_node_custom: { break; }
    case ui_node_item: {
        const struct ui_widget *w = n->ref.widget;
        raw = (w->ops && w->ops->measure)
            ? w->ops->measure(w, avail)
            : make_dim(locus_max(w->size.w, (unit) 0), locus_max(w->size.h, (unit) 0));
        break;
    }
    case ui_node_row:
    case ui_node_col:  { raw = ui_layout_measure_linear(tree, n, inner_avail); break; }
    case ui_node_grid: { raw = ui_layout_measure_grid(tree, n, inner_avail); break; }
    case ui_node_subtree: {
        struct ui_layout_tree *sub = ui_node_active_sub(n);
        if (sub && sub->nodes.v[sub->root].visible) {
            struct dim sd = ui_layout_measure(sub, sub->root, inner_avail);
            raw = make_dim(sd.w + n->box.pad.w * 2, sd.h + n->box.pad.h * 2);
        }
        break;
    }
    default:           { assert(false); }
    }

    n->out.content = raw;
    n->out.measured = make_dim(
            ui_len_resolve_measure(lw, raw.w, avail.w),
            ui_len_resolve_measure(lh, raw.h, avail.h));
    return n->out.measured;
}


// -----------------------------------------------------------------------------
// pass 2: arrange
// -----------------------------------------------------------------------------

static void ui_layout_arrange(struct ui_layout_tree *, ui_node, struct rect);

static void ui_layout_clear_rects(struct ui_layout_tree *tree, ui_node ix)
{
    struct ui_node *n = &tree->nodes.v[ix];
    n->out = (typeof(n->out)) {0};
    if (n->kind == ui_node_item) n->ref.widget->r = rect_nil();
    else if (n->kind == ui_node_custom) *n->ref.rect = rect_nil();
    else if (n->kind == ui_node_subtree && n->ref.sub) {
        struct ui_layout_tree *sub = n->ref.sub;
        sub->area = rect_nil();
        if (sub->root != ui_node_nil && sub->nodes.len)
            ui_layout_clear_rects(sub, sub->root);
    }

    ui_node_foreach_child(tree, n, c)
        ui_layout_clear_rects(tree, c);
}

static struct rect ui_layout_apply_scroll(
        struct ui_node *n, struct rect rect, struct dim content)
{
    struct rect in = ui_rect_inset(rect, n->box.pad);
    if (!n->ref.scroll) return in;

    struct dim inner_content = ui_dim_inset(content, n->box.pad);
    ui_scroll_set_area(n->ref.scroll, in, inner_content);

    struct rect vp = ui_scroll_viewport(n->ref.scroll);
    struct pos off = ui_scroll_offset(n->ref.scroll);
    unit w = (n->ref.scroll->axes & ui_scroll_hori)
        ? locus_max(vp.w, inner_content.w) : vp.w;
    unit h = (n->ref.scroll->axes & ui_scroll_vert)
        ? locus_max(vp.h, inner_content.h) : vp.h;
    return make_rect(vp.x - off.x, vp.y - off.y, w, h);
}

static unit ui_layout_child_cross(
        const struct ui_node *child, bool is_row, unit avail_cross, enum ui_align eff_align)
{
    struct ui_len clen = is_row ? child->box.h : child->box.w;
    unit intrinsic = is_row ? child->out.measured.h : child->out.measured.w;
    bool stretch_fit = (eff_align == ui_align_stretch) ||
        (ui_node_is_container(child) && eff_align == ui_align_start);
    unit fit = stretch_fit
        ? ui_len_clamp_val(clen, avail_cross)
        : locus_min(intrinsic, avail_cross);
    return ui_len_resolve_axis(clen, avail_cross, fit, ui_len_clamp_val(clen, avail_cross));
}

static void ui_layout_linear_place(
        struct ui_layout_tree *tree, const struct ui_node *n,
        struct rect in, bool is_row, const unit *sizes)
{
    unit avail_cross = is_row ? in.h : in.w;
    unit cursor = is_row ? in.x : in.y;
    size_t k = 0;

    ui_node_foreach_child(tree, n, c) {
        struct ui_node *cn = &tree->nodes.v[c];
        if (!cn->visible) {
            ui_layout_clear_rects(tree, c);
            continue;
        }

        enum ui_align align = (!ui_node_is_container(cn) && cn->box.align != ui_align_start)
            ? cn->box.align : n->box.align;
        unit main_sz = sizes[k++];
        unit cross_sz = ui_layout_child_cross(cn, is_row, avail_cross, align);
        unit cross_pos = ui_align_pos(is_row ? in.y : in.x, avail_cross, cross_sz, align);

        cn->out.rect = is_row
            ? make_rect(cursor, cross_pos, main_sz, cross_sz)
            : make_rect(cross_pos, cursor, cross_sz, main_sz);
        cursor += main_sz + n->box.gap.x;
    }

    // Recurse after finishing scratch usage so child calls never alias sizes[].
    ui_node_foreach_visible_child(tree, n, c) {
        ui_layout_arrange(tree, c, tree->nodes.v[c].out.rect);
    }
}

static void ui_layout_arrange_linear(
        struct ui_layout_tree *tree, ui_node ix, struct rect rect)
{
    struct ui_node *n = &tree->nodes.v[ix];
    bool is_row = (n->kind == ui_node_row);

    size_t vis = 0;
    ui_node_foreach_visible_child(tree, n, c) { vis++; }

    if (!vis) {
        ui_node_foreach_child(tree, n, c)
            ui_layout_clear_rects(tree, c);
        if (n->ref.scroll) ui_scroll_set_area(n->ref.scroll, rect, dim_nil());
        return;
    }

    struct rect in = ui_layout_apply_scroll(n, rect, n->out.content);
    unit avail_main = is_row ? in.w : in.h;
    unit gaps = vis > 1 ? (unit) (vis - 1) * n->box.gap.x : 0;
    unit dist_avail = locus_max(avail_main - gaps, (unit) 0);

    arr_resize(&ui_layout_scratch.sizes, vis);
    arr_resize(&ui_layout_scratch.lens, vis);
    arr_resize(&ui_layout_scratch.intrinsic, vis);

    size_t k = 0;
    ui_node_foreach_visible_child(tree, n, c) {
        const struct ui_node *cn = &tree->nodes.v[c];
        ui_layout_scratch.lens.v[k] = is_row ? cn->box.w : cn->box.h;
        ui_layout_scratch.intrinsic.v[k] = is_row ? cn->out.measured.w : cn->out.measured.h;
        k++;
    }

    ui_layout_distribute(
            ui_layout_scratch.lens.v, ui_layout_scratch.intrinsic.v, vis,
            dist_avail, ui_layout_scratch.sizes.v);
    ui_layout_linear_place(tree, n, in, is_row, ui_layout_scratch.sizes.v);
}

static struct rect ui_grid_cell_item_rect(
        const struct ui_node *grid,
        const struct ui_node *cn,
        struct rect cell,
        struct ui_len col_len)
{
    enum ui_align align_y = (cn->box.align != ui_align_start) ? cn->box.align : grid->box.align;
    enum ui_align align_x = (cn->box.align != ui_align_start) ? cn->box.align : ui_align_start;
    struct ui_len lw = cn->box.w;
    struct ui_len lh = cn->box.h;

    unit fit_w = (col_len.kind != ui_len_grow && align_x != ui_align_stretch && cn->kind == ui_node_item)
        ? locus_min(cn->out.measured.w, cell.w) : cell.w;
    unit fit_h = (align_y != ui_align_stretch) ? locus_min(cn->out.measured.h, cell.h) : cell.h;

    unit w = ui_len_resolve_axis(lw, cell.w, fit_w, cell.w);
    unit h = ui_len_resolve_axis(lh, cell.h, fit_h, cell.h);
    unit x = ui_align_pos(cell.x, cell.w, w, align_x);
    unit y = ui_align_pos(cell.y, cell.h, h, align_y);
    return make_rect(x, y, w, h);
}

struct ui_grid_row_ctx
{
    struct ui_layout_tree *tree;
    const struct ui_node *n;
    uint8_t ncols;
    struct { const unit *x, *w; } col;
};

static void ui_grid_arrange_row(
        const struct ui_grid_row_ctx *gc,
        ui_node row_head, ui_node row_end, unit cur_y, unit row_h)
{
    uint8_t col = 0;
    for (ui_node c = row_head; c != row_end; c = gc->tree->nodes.v[c].tree.next) {
        struct ui_node *cn = &gc->tree->nodes.v[c];
        if (!cn->visible) {
            ui_layout_clear_rects(gc->tree, c);
            continue;
        }

        uint8_t span = ui_grid_span(cn, gc->ncols);
        unit cell_w = (unit) (span - 1) * gc->n->box.gap.x;
        for (uint8_t k = 0; k < span; ++k) cell_w += gc->col.w[col + k];

        struct rect cell = make_rect(gc->col.x[col], cur_y, cell_w, row_h);
        cn->out.rect = ui_grid_cell_item_rect(gc->n, cn, cell, gc->n->grid.cols[col]);
        ui_layout_arrange(gc->tree, c, cn->out.rect);
        col += span;
    }
}

static void ui_layout_arrange_grid(
        struct ui_layout_tree *tree, ui_node ix, struct rect rect)
{
    struct ui_node *n = &tree->nodes.v[ix];
    uint8_t ncols = n->grid.ncols;
    assert(ncols >= 1 && ncols <= ui_grid_max_cols);

    unit gap_x = n->box.gap.x;
    unit gap_y = n->box.gap.y ? n->box.gap.y : n->box.gap.x;

    unit col_intrinsic[ui_grid_max_cols];
    ui_grid_measure_cols(tree, n, ncols, col_intrinsic, nullptr, nullptr);

    struct rect in = ui_layout_apply_scroll(n, rect, n->out.content);
    unit gaps_x = ncols > 1 ? (unit) (ncols - 1) * gap_x : 0;
    unit col_w[ui_grid_max_cols] = {0};
    ui_layout_distribute(n->grid.cols, col_intrinsic, ncols, locus_max(in.w - gaps_x, (unit) 0), col_w);

    unit col_x[ui_grid_max_cols];
    unit cur_x = in.x;
    for (uint8_t c = 0; c < ncols; ++c) {
        col_x[c] = cur_x;
        cur_x += col_w[c] + gap_x;
    }

    struct ui_grid_row_ctx gc = {
        .tree = tree, .n = n, .ncols = ncols, .col = { .x = col_x, .w = col_w },
    };
    unit cur_y = in.y;
    ui_node row_head = n->tree.first;
    while (row_head != ui_node_nil) {
        unit row_h = 0;
        ui_node row_end = ui_grid_row_end(tree, row_head, ncols, &row_h);
        ui_grid_arrange_row(&gc, row_head, row_end, cur_y, row_h);
        cur_y += row_h + gap_y;
        row_head = row_end;
    }
}

static void ui_layout_arrange(
        struct ui_layout_tree *tree, ui_node ix, struct rect rect)
{
    struct ui_node *n = &tree->nodes.v[ix];
    n->out.rect = rect;

    if (!n->visible) {
        ui_layout_clear_rects(tree, ix);
        return;
    }

    switch (n->kind)
    {
    case ui_node_spacer: { break; }
    case ui_node_item:   { n->ref.widget->r = rect; break; }
    case ui_node_custom: { *n->ref.rect = rect; break; }
    case ui_node_row:
    case ui_node_col:    { ui_layout_arrange_linear(tree, ix, rect); break; }
    case ui_node_grid:   { ui_layout_arrange_grid(tree, ix, rect); break; }
    case ui_node_subtree: {
        struct ui_layout_tree *sub = ui_node_active_sub(n);
        if (sub) {
            struct rect in = ui_layout_apply_scroll(n, rect, n->out.content);
            sub->area = in;
            sub->dirty = false;
            ui_layout_arrange(sub, sub->root, in);
        }
        else if (n->ref.scroll) {
            ui_scroll_set_area(n->ref.scroll, rect, dim_nil());
        }
        break;
    }
    default:             { assert(false); }
    }
}

void ui_layout_solve(struct ui_layout_tree *tree, struct rect area)
{
    assert(tree);
    if (!tree->dirty && rect_eq(tree->area, area)) return;

    tree->area = area;
    tree->dirty = false;
    if (tree->root == ui_node_nil || !tree->nodes.len) return;

    if (tree->nodes.v[tree->root].visible)
        (void) ui_layout_measure(tree, tree->root, rect_dim(area));
    ui_layout_arrange(tree, tree->root, area);
}
