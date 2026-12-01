/* ui_layout.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// layout
// -----------------------------------------------------------------------------

extern inline struct ui_layout ui_layout_nil(void);

void ui_layout_resize(struct ui_layout *layout, struct dim dim)
{
    layout->base.dim = make_dim(locus_max(dim.w, 0), locus_max(dim.h, 0));
    layout->row.dim = make_dim(layout->base.dim.w, 0);
}

struct ui_layout make_ui_layout(struct pos pos, struct dim dim)
{
    struct ui_layout layout = { 0 };
    layout.base.pos = pos;
    layout.row.pos = pos;
    layout.dir = ui_layout_left_right;
    ui_layout_resize(&layout, dim);

    return layout;
}

struct dim ui_layout_remaining(struct ui_layout *layout)
{
    unit h = layout->base.dim.h - (layout->row.pos.y - layout->base.pos.y);
    return make_dim(
            locus_max(layout->row.dim.w, 0),
            locus_max(h, 0));
}

void ui_layout_add(struct ui_layout *layout, struct ui_widget *widget)
{
    assert(ui_widget_valid(widget));

    unit rem_w = locus_max(layout->row.dim.w, 0);
    unit rem_h = locus_max(
            layout->base.dim.h - (layout->row.pos.y - layout->base.pos.y), 0);

    unit w = widget->size.w == ui_layout_inf ? rem_w : widget->size.w;
    unit h = widget->size.h == ui_layout_inf ? rem_h : widget->size.h;
    w = locus_bound(w, 0, rem_w);
    h = locus_bound(h, 0, rem_h);

    layout->row.dim.w = rem_w - w;
    layout->row.dim.h = locus_max(layout->row.dim.h, h);

    widget->r = make_rect(layout->row.pos.x, layout->row.pos.y, w, h);

    if ((layout->dir & ui_layout_hori_mask) == ui_layout_left_right)
        layout->row.pos.x += w;
    else widget->x += layout->row.dim.w;

    if ((layout->dir & ui_layout_vert_mask) == ui_layout_down_up)
        widget->y = layout->base.pos.y + layout->base.dim.h - h;
}

struct ui_layout ui_layout_inner(struct ui_layout *layout)
{
    return make_ui_layout(layout->row.pos, layout->row.dim);
}

struct ui_layout ui_layout_split_x(struct ui_layout *layout, unit width)
{
    unit rem_w = locus_max(layout->row.dim.w, 0);
    width = locus_bound(width, 0, rem_w);
    unit height = locus_max(
            layout->base.dim.h - (layout->row.pos.y - layout->base.pos.y), 0);

    struct ui_layout inner =
        make_ui_layout(layout->row.pos, make_dim(width, height));

    if ((layout->dir & ui_layout_hori_mask) == ui_layout_left_right) {
        layout->row.pos.x += width;
        layout->base.pos.x = layout->row.pos.x;
    }
    else {
        inner.row.pos.x += width;
        inner.base.pos.x = inner.row.pos.x;
    }

    layout->base.dim.w = rem_w - width;
    layout->row.dim.w = layout->base.dim.w;

    return inner;
}

struct ui_layout ui_layout_split_y(struct ui_layout *layout, unit height)
{
    unit rem_h = locus_max(
            layout->base.dim.h - (layout->row.pos.y - layout->base.pos.y), 0);
    height = locus_bound(height, 0, rem_h);
    unit width = locus_max(layout->base.dim.w, 0);

    struct ui_layout inner =
        make_ui_layout(layout->row.pos, make_dim(width, height));

    if ((layout->dir & ui_layout_vert_mask) == ui_layout_up_down) {
        layout->row.pos.y += height;
        layout->base.pos.y = layout->row.pos.y;
        layout->base.dim.h = rem_h - height;
    }
    else {
        inner.base.pos.y = layout->base.pos.y + (layout->base.dim.h - height);
        inner.row.pos.y = inner.base.pos.y;
        layout->base.dim.h = locus_max(layout->base.dim.h - height, 0);
    }

    return inner;
}

void ui_layout_sep_x(struct ui_layout *layout, unit px)
{
    unit rem_w = locus_max(layout->row.dim.w, 0);
    px = locus_bound(px, 0, rem_w);

    if ((layout->dir & ui_layout_hori_mask) == ui_layout_left_right)
        layout->row.pos.x += px;
    layout->row.dim.w = rem_w - px;
}

void ui_layout_sep_col(struct ui_layout *layout)
{
    ui_layout_sep_x(layout, font_metrics(ui_st.font.base).space_w);
}

void ui_layout_sep_cols(struct ui_layout *layout, size_t n)
{
    ui_layout_sep_x(layout, (unit) n * font_metrics(ui_st.font.base).space_w);
}

void ui_layout_tab(struct ui_layout *layout, size_t n)
{
    // \todo I don't have a need for it yet.
    assert(layout->dir == ui_layout_left_right);

    unit tab_w = (unit) n * font_metrics(ui_st.font.base).space_w;
    unit w = locus_min(tab_w, locus_max(layout->base.dim.w, 0));
    unit x = layout->base.pos.x + w;
    if (x <= layout->row.pos.x) return;

    unit dx = locus_min(x - layout->row.pos.x, locus_max(layout->row.dim.w, 0));
    layout->row.dim.w -= dx;
    layout->row.pos.x += dx;
}

void ui_layout_mid(struct ui_layout *layout, unit width)
{
    unit rem_w = locus_max(layout->row.dim.w, 0);
    width = locus_bound(width, 0, locus_max(layout->base.dim.w, 0));
    unit x = layout->base.pos.x + (layout->base.dim.w / 2 - width / 2);
    if (x < layout->row.pos.x) {
        layout->row.dim.w = locus_min(width, rem_w);
        return;
    }

    unit right = layout->row.pos.x + rem_w;
    layout->row.pos.x = x;
    layout->row.dim.w = locus_max(locus_min(width, right - x), 0);
}


void ui_layout_sep_y(struct ui_layout *layout, unit px)
{
    assert(layout->row.dim.h == 0);
    unit rem_h = locus_max(
            layout->base.dim.h - (layout->row.pos.y - layout->base.pos.y), 0);
    px = locus_bound(px, 0, rem_h);

    if ((layout->dir & ui_layout_vert_mask) == ui_layout_up_down)
        layout->row.pos.y += px;
    else layout->base.dim.h = locus_max(layout->base.dim.h - px, 0);
}

void ui_layout_sep_row(struct ui_layout *layout)
{
    ui_layout_sep_y(layout, font_metrics(ui_st.font.base).line_h);
}

void ui_layout_next_row(struct ui_layout *layout)
{
    unit rem_h = locus_max(
            layout->base.dim.h - (layout->row.pos.y - layout->base.pos.y), 0);
    unit step = locus_bound(layout->row.dim.h, 0, rem_h);

    layout->row.pos.x = layout->base.pos.x;

    if ((layout->dir & ui_layout_vert_mask) == ui_layout_up_down)
        layout->row.pos.y += step;
    else layout->base.dim.h = locus_max(layout->base.dim.h - step, 0);

    layout->row.dim.w = locus_max(layout->base.dim.w, 0);
    layout->row.dim.h = 0;
}

void ui_layout_dir(struct ui_layout *layout, enum ui_layout_dir dir)
{
     layout->dir = dir;
}

static void ui_layout_dir_mask(
        struct ui_layout *layout, enum ui_layout_dir dir, enum ui_layout_dir mask)
{
    layout->dir = (layout->dir & ~mask) | (dir & mask);
}

void ui_layout_dir_hori(struct ui_layout *layout, enum ui_layout_dir dir)
{
    ui_layout_dir_mask(layout, dir, ui_layout_hori_mask);
}

void ui_layout_dir_vert(struct ui_layout *layout, enum ui_layout_dir dir)
{
    ui_layout_dir_mask(layout, dir, ui_layout_vert_mask);
}
