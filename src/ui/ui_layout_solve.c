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
    arr(unit) intr;
    struct bits locked;
} ui_layout_scratch = {0};

void ui_layout_close(void)
{
    arr_free(&ui_layout_scratch.sizes);
    arr_free(&ui_layout_scratch.lens);
    arr_free(&ui_layout_scratch.intr);
    bits_free(&ui_layout_scratch.locked);
    ui_builder_cur = nullptr;
}

static bool ui_node_is_container(const struct ui_node *n)
{
    return n->kind == ui_node_col || n->kind == ui_node_row || n->kind == ui_node_grid;
}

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

static unit ui_len_resolve_axis(
        struct ui_len len, unit avail, unit fit_val, unit grow_val)
{
    switch (len.kind)
    {
    case ui_len_px:   { return ui_len_clamp_val(len, ui_layout_round_unit((double) len.val)); }
    case ui_len_pct:  { return ui_len_clamp_val(len, ui_layout_round_unit((double) avail * (double) len.val)); }
    case ui_len_fit:  { return fit_val; }
    case ui_len_grow: { return grow_val; }
    default:          { assert(false); }
    }
}

static unit ui_len_resolve_measure(struct ui_len len, unit intrinsic, unit avail)
{
    unit clamped = ui_len_clamp_val(len, intrinsic);
    if (len.kind == ui_len_pct && avail <= 0) return clamped;
    return ui_len_resolve_axis(len, avail, clamped, clamped);
}

static void ui_layout_dist_lock_clamped(
        const struct ui_len *lens, size_t count, size_t grow_count,
        unit *rem, unit *out_sizes, struct bits *locked)
{
    // Iteratively lock grow tracks that hit min/max clamps before distributing
    // the remaining space proportionally with pixel remainder absorption.
    for (size_t iter = 0; iter < grow_count; ++iter) {
        double weight_sum = 0.0;
        for (size_t i = 0; i < count; ++i)
            if (!bits_test(locked, i)) weight_sum += (double) f32_pos_or(lens[i].val, 1.0f);
        if (!isfinite(weight_sum) || weight_sum <= 0.0) return;

        bool clamped = false;
        for (size_t i = 0; i < count; ++i) {
            if (bits_test(locked, i)) continue;
            double w = (double) f32_pos_or(lens[i].val, 1.0f);
            unit share = ui_layout_round_unit(floor(((double) *rem * w) / weight_sum));
            unit bound = 0;
            if (lens[i].min > 0 && share < lens[i].min) bound = lens[i].min;
            else if (lens[i].max > 0 && share > lens[i].max) bound = lens[i].max;
            else continue;

            out_sizes[i] = bound;
            *rem = locus_max(*rem - bound, (unit) 0);
            bits_set(locked, i);
            clamped = true;
        }
        if (!clamped) break;
    }
}

static void ui_layout_dist_assign(
        const struct ui_len *lens, size_t count, unit rem,
        unit *out_sizes, const struct bits *locked)
{
    double weight_sum = 0.0;
    size_t last_open = SIZE_MAX;
    for (size_t i = 0; i < count; ++i) {
        if (bits_test(locked, i)) continue;
        weight_sum += (double) f32_pos_or(lens[i].val, 1.0f);
        last_open = i;
    }
    if (last_open == SIZE_MAX || !isfinite(weight_sum) || weight_sum <= 0.0) return;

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
        unit avail, unit *out_sizes, struct bits *locked)
{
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
        fixed_sum = ui_layout_add_sat(fixed_sum, out_sizes[i]);
        bits_set(locked, i);
    }

    if (!grow_count) return;

    unit rem = locus_max(avail - fixed_sum, (unit) 0);
    ui_layout_dist_lock_clamped(lens, count, grow_count, &rem, out_sizes, locked);
    ui_layout_dist_assign(lens, count, rem, out_sizes, locked);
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

static void ui_grid_apply_spans(
        const struct ui_layout_tree *tree, const struct ui_node *n,
        uint8_t ncols, unit col_w[ui_grid_max_cols])
{
    unit gap_x = n->gap;
    uint8_t col = 0;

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

static void ui_grid_measure_cols(
        const struct ui_layout_tree *tree, const struct ui_node *n, uint8_t ncols,
        unit col_w[ui_grid_max_cols], unit *out_h, size_t *out_rows)
{
    memset(col_w, 0, sizeof(unit) * ncols);
    unit total_h = 0, row_h = 0;
    size_t nrows = 0;
    uint8_t col = 0;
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
    if (col > 0) { total_h += row_h; nrows++; }

    if (has_span) ui_grid_apply_spans(tree, n, ncols, col_w);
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
    case ui_node_col:  { raw = ui_layout_measure_linear(tree, n, inner_avail); break; }
    case ui_node_grid: { raw = ui_layout_measure_grid(tree, n, inner_avail); break; }
    default:           { assert(false); }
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
    struct rect in = ui_rect_inset(rect, n->pad);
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
        const struct ui_node *child, bool is_row, unit avail_cross, enum ui_align eff_align)
{
    struct ui_len clen = ui_node_axis_len(child, !is_row);
    unit intrinsic = is_row ? child->measured.h : child->measured.w;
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

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling) {
        if (!ui_node_self_visible(tree, c)) {
            ui_layout_clear_rects(tree, c);
            continue;
        }

        struct ui_node *cn = &tree->nodes.v[c];
        enum ui_align align = (!ui_node_is_container(cn) && cn->align != ui_align_start)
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
    unit gaps = vis > 1 ? (unit) (vis - 1) * n->gap : 0;
    unit dist_avail = locus_max(avail_main - gaps, (unit) 0);

    unit stack_sz[16];
    struct ui_len stack_lens[16];
    unit stack_intr[16];
    struct bits stack_lock;
    bits_init(&stack_lock);

    unit *sizes = stack_sz;
    struct ui_len *lens = stack_lens;
    unit *intr = stack_intr;
    struct bits *locked = &stack_lock;

    if (vis > 16) {
        arr_resize(&ui_layout_scratch.sizes, vis);
        arr_resize(&ui_layout_scratch.lens, vis);
        arr_resize(&ui_layout_scratch.intr, vis);
        sizes = ui_layout_scratch.sizes.v;
        lens = ui_layout_scratch.lens.v;
        intr = ui_layout_scratch.intr.v;
        locked = &ui_layout_scratch.locked;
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
    ui_layout_linear_place(tree, n, in, is_row, sizes);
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

    unit fit_w = (col_len.kind != ui_len_grow && align != ui_align_stretch && cn->kind == ui_node_item)
        ? locus_min(cn->measured.w, cell.w) : cell.w;
    unit fit_h = (align != ui_align_stretch) ? locus_min(cn->measured.h, cell.h) : cell.h;

    unit w = ui_len_resolve_axis(lw, cell.w, fit_w, cell.w);
    unit h = ui_len_resolve_axis(lh, cell.h, fit_h, cell.h);
    unit x = ui_align_pos(cell.x, cell.w, w, align);
    unit y = ui_align_pos(cell.y, cell.h, h, align);
    return make_rect(x, y, w, h);
}

static ui_block ui_grid_row_end(
        const struct ui_layout_tree *tree, ui_block row_head, uint8_t ncols, unit *out_row_h)
{
    uint8_t col = 0;
    unit row_h = 0;
    ui_block it = row_head;

    while (it != ui_block_nil) {
        if (!ui_node_self_visible(tree, it)) {
            it = tree->nodes.v[it].next_sibling;
            continue;
        }
        const struct ui_node *cn = &tree->nodes.v[it];
        uint8_t span = ui_grid_span(cn, ncols);
        if (col + span > ncols) break;
        row_h = locus_max(row_h, cn->measured.h);
        col += span;
        it = cn->next_sibling;
        if (col >= ncols) break;
    }

    *out_row_h = row_h;
    return it;
}

static void ui_grid_arrange_row(
        struct ui_layout_tree *tree, const struct ui_node *n,
        ui_block row_head, ui_block row_end, uint8_t ncols,
        const unit col_x[ui_grid_max_cols], const unit col_w[ui_grid_max_cols],
        unit cur_y, unit row_h)
{
    uint8_t col = 0;
    for (ui_block c = row_head; c != row_end; c = tree->nodes.v[c].next_sibling) {
        if (!ui_node_self_visible(tree, c)) {
            ui_layout_clear_rects(tree, c);
            continue;
        }
        struct ui_node *cn = &tree->nodes.v[c];
        uint8_t span = ui_grid_span(cn, ncols);
        unit cell_w = (unit) (span - 1) * n->gap;
        for (uint8_t k = 0; k < span; ++k) cell_w += col_w[col + k];

        struct rect cell = make_rect(col_x[col], cur_y, cell_w, row_h);
        cn->rect = ui_grid_cell_item_rect(n, cn, cell, n->cols[col]);
        ui_layout_arrange(tree, c, cn->rect);
        col += span;
    }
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
    struct bits locked;
    bits_init(&locked);
    ui_layout_distribute(n->cols, col_intr, ncols, locus_max(in.w - gaps_x, (unit) 0), col_w, &locked);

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

        unit row_h = 0;
        ui_block row_end = ui_grid_row_end(tree, row_head, ncols, &row_h);
        ui_grid_arrange_row(tree, n, row_head, row_end, ncols, col_x, col_w, cur_y, row_h);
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
