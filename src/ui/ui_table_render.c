/* ui_table_render.c
   Rémi Attab (remi.attab@gmail.com), 13 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_table_render_text_cell(
        render_layer layer,
        struct font_spec font,
        struct rect box,
        struct str text,
        struct rgba fg,
        enum ui_table_align align)
{
    if (!text.len || box.w <= 0 || box.h <= 0) return;

    struct rect draw_box = box;
    if (align == ui_table_right) {
        unit tw = font_measure(font, text).w;
        if (tw < box.w) {
            draw_box.x = box.x + (box.w - tw);
            draw_box.w = tw;
        }
    }
    ui_widget_render_text_clipped(layer, font, draw_box, text, fg);
}

static void ui_table_render_header_col(
        const struct ui_table *table,
        render_layer layer_bg,
        render_layer layer_fg,
        size_t i,
        struct rect cell,
        bool can_hover,
        unit mx,
        unit icon_px)
{
    const struct ui_table_col *col = &table->cols.v[i];
    bool active = (table->sort.col == i && table->sort.dir != ui_table_sort_none);
    bool hover = can_hover && col->sortable && mx >= cell.x && mx < cell.x + cell.w;

    if (hover) {
        render_rect(layer_bg, cell, (struct render_rect_opts) {
            .fill = table->s->header.hover,
        });
    }

    if (i > 0) {
        render_rect(layer_fg,
                make_rect(cell.x, cell.y + 4, 1, locus_max(cell.h - 8, (unit) 0)),
                (struct render_rect_opts) { .fill = table->s->sep });
    }

    struct rgba fg = (active || hover) ? table->s->header.active : table->s->header.fg;
    unit tx = cell.x + ui_gap_md;
    unit tr = cell.x + cell.w - ui_gap_md;
    struct str title = make_str_cstr(col->title);

    if (active && icon_px > 0) {
        enum icon_id sort_ic = (table->sort.dir == ui_table_sort_asc)
            ? icon_chevron_up
            : icon_chevron_down;
        if (!title.len && cell.w >= icon_px) {
            unit ix = cell.x + (cell.w - icon_px) / 2;
            ui_widget_render_icon(
                    layer_fg, sort_ic, icon_style_outline, cell, ix, icon_px,
                    table->s->header.sort_icon);
        }
        else if (tr - tx > icon_px + ui_gap_xs) {
            unit ix = tr - icon_px;
            ui_widget_render_icon(
                    layer_fg, sort_ic, icon_style_outline, cell, ix, icon_px,
                    table->s->header.sort_icon);
            tr = ix - ui_gap_xs;
        }
    }

    if (title.len && tr > tx) {
        ui_table_render_text_cell(
                layer_fg, table->s->header.font,
                make_rect(tx, cell.y, tr - tx, cell.h),
                title, fg, col->align);
    }
}

static void ui_table_render_header(
        const struct ui_table *table,
        render_layer layer_bg,
        render_layer layer_fg,
        struct rect hdr,
        const unit cx[ui_table_col_cap],
        const unit cw[ui_table_col_cap])
{
    if (rect_is_nil(hdr)) return;

    render_clip_push(hdr);
    render_rect(layer_bg, hdr, (struct render_rect_opts) {
        .fill = table->s->header.bg,
    });

    bool can_hover = ui_widget_hover(table) && ev_mouse_in(hdr);
    unit mx = ev_mouse_pos().x;
    unit icon_px = ui_widget_row_icon_px(hdr.h);

    for (size_t i = 0; i < table->cols.len; ++i) {
        if (cw[i] <= 0) continue;
        struct rect cell = make_rect(cx[i], hdr.y, cw[i], hdr.h);
        ui_table_render_header_col(
                table, layer_bg, layer_fg, i, cell, can_hover, mx, icon_px);
    }

    render_rect(layer_fg, make_rect(hdr.x, hdr.y + hdr.h - 1, hdr.w, 1),
            (struct render_rect_opts) { .fill = table->s->sep });
    render_clip_pop();
}

static void ui_table_render_checkbox_cell(
        render_layer layer_bg,
        render_layer layer_fg,
        const struct ui_table_row *row,
        struct rect cell,
        bool hover)
{
    const struct ui_checkbox_style *cs = &ui_st.checkbox;
    unit sz = locus_min(cs->box_sz, locus_min(cell.w - 4, cell.h - 4));
    if (sz <= 0) return;

    struct rect box = make_rect(
            cell.x + (cell.w - sz) / 2,
            cell.y + (cell.h - sz) / 2,
            sz, sz);
    ui_widget_render_checkbox(
            layer_bg, layer_fg, cs, box, row->checked, hover, row->disabled);
}

static struct ui_row_style ui_table_row_state(
        const struct ui_table *table, const struct ui_table_row *row,
        bool selected, bool hover)
{
    if (row->disabled) {
        struct ui_row_style st = table->s->idle;
        st.fg = ui_st.fg.disabled;
        return st;
    }
    if (selected && hover) return table->s->selected_hover;
    if (selected) return table->s->selected;
    if (hover) return table->s->hover;
    return table->s->idle;
}

static void ui_table_render_row(
        const struct ui_table *table,
        render_layer layer_bg,
        render_layer layer_fg,
        const struct ui_table_row *row,
        struct rect row_r,
        bool hover,
        const unit cx[ui_table_col_cap],
        const unit cw[ui_table_col_cap])
{
    bool selected = row->user == table->selected;
    struct ui_row_style st = ui_table_row_state(table, row, selected, hover);

    if (st.bg.a) {
        render_rect(layer_bg, row_r, (struct render_rect_opts) {
            .fill = st.bg,
            .radius = table->s->row_radius,
        });
    }

    unit icon_px = ui_widget_row_icon_px(row_r.h);
    unit mx = ev_mouse_pos().x;
    bool icon_drawn = false;

    for (size_t i = 0; i < table->cols.len; ++i) {
        if (cw[i] <= 0) continue;
        const struct ui_table_col *col = &table->cols.v[i];

        if (col->checkbox) {
            bool cell_hover = hover && mx >= cx[i] && mx < cx[i] + cw[i];
            ui_table_render_checkbox_cell(
                    layer_bg, layer_fg, row,
                    make_rect(cx[i], row_r.y, cw[i], row_r.h), cell_hover);
            continue;
        }

        unit tx = cx[i] + ui_gap_md;
        unit tr = cx[i] + cw[i] - ui_gap_md;

        if (!icon_drawn && icon_valid(row->icon) && icon_px > 0 && tr - tx > icon_px) {
            ui_widget_render_icon(
                    layer_fg, row->icon, icon_style_outline, row_r, tx, icon_px, st.fg);
            tx += icon_px + ui_gap_sm;
            icon_drawn = true;
        }

        if (tr <= tx) continue;
        struct str text = strbuf_str(&row->cells[i]);
        if (!text.len) continue;

        struct font_spec cfont = col->mono ? table->s->mono_font : st.font;
        struct rgba cfg = (col->mono && !selected && !row->disabled && !hover)
            ? table->s->fg_muted
            : st.fg;

        ui_table_render_text_cell(
                layer_fg, cfont, make_rect(tx, row_r.y, tr - tx, row_r.h),
                text, cfg, col->align);
    }
}

void ui_table_render(struct ui_table *table)
{
    assert(table);
    if (table->w.w <= 0 || table->w.h <= 0) return;

    ui_table_sync_scroll(table);

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    bool focused = (ui_focus_element() == table) && ui_widget_active(table);
    render_rect(layer_bg, table->w.r, (struct render_rect_opts) {
        .fill = table->s->bg,
        .stroke = focused ? ui_st.border.focus : table->s->border,
        .stroke_width = 1.0f,
        .radius = table->s->radius,
    });

    struct rect hdr = ui_table_header_bar_rect(table);
    struct rect vp = ui_scroll_viewport(&table->scroll);
    unit cx[ui_table_col_cap] = {0};
    unit cw[ui_table_col_cap] = {0};
    ui_table_layout_cols(table, cx, cw);

    ui_table_render_header(table, layer_bg, layer_fg, hdr, cx, cw);

    if (vp.w > 0 && vp.h > 0 && table->rows.len) {
        bool table_hover = ui_widget_hover(table) && ev_mouse_in(vp);
        size_t first = (size_t) (table->scroll.y.off / table->row_h);
        unit y0 = vp.y - (table->scroll.y.off % table->row_h);

        render_clip_push(vp);
        for (size_t i = first; i < table->rows.len && y0 < vp.y + vp.h; ++i) {
            struct rect row_r = make_rect(vp.x, y0, vp.w, table->row_h);
            bool row_hover = table_hover && ev_mouse_in(row_r);
            ui_table_render_row(
                    table, layer_bg, layer_fg, &table->rows.v[i], row_r, row_hover, cx, cw);
            y0 += table->row_h;
        }
        render_clip_pop();
    }

    ui_scroll_render(&table->scroll);
    render_layer_pop();
}
