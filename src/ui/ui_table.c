/* ui_table.c
   Rémi Attab (remi.attab@gmail.com), 10 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct rect ui_table_header_bar_rect(const struct ui_table *table)
{
    unit inner_w = locus_max(table->w.w - 2, (unit) 0);
    unit h = locus_min(table->header_h, locus_max(table->w.h - 2, (unit) 0));
    if (inner_w <= 0 || h <= 0) return rect_nil();
    return make_rect(table->w.x + 1, table->w.y + 1, inner_w, h);
}

static struct rect ui_table_body_rect(const struct ui_table *table)
{
    struct rect hdr = ui_table_header_bar_rect(table);
    unit y0 = hdr.h > 0 ? hdr.y + hdr.h : table->w.y + 1;
    unit bottom = table->w.y + table->w.h - table->s->pad.h;
    unit x0 = table->w.x + table->s->pad.w;
    unit w = locus_max(table->w.w - table->s->pad.w * 2, (unit) 0);
    unit top = y0 + table->s->pad.h;
    unit h = locus_max(bottom - top, (unit) 0);
    return make_rect(x0, top, w, h);
}

static void ui_table_col_span(
        const struct ui_table *table, unit *out_x, unit *out_w)
{
    struct rect body = ui_table_body_rect(table);
    unit content_h = (unit) table->rows.len * table->row_h;
    unit track = table->scroll.s->width + table->scroll.s->pad * 2;
    unit avail_w = (content_h > body.h) ? locus_max(body.w - track, (unit) 0) : body.w;
    *out_x = body.x;
    *out_w = avail_w;
}

static void ui_table_sync_scroll(struct ui_table *table)
{
    ui_widget_sync_child(&table->scroll.w, &table->w);
    table->scroll.step = table->row_h;

    struct rect body = ui_table_body_rect(table);
    struct dim content = make_dim(body.w, (unit) table->rows.len * table->row_h);
    ui_scroll_set_area(&table->scroll, body, content);
}

static void ui_table_layout_cols(
        const struct ui_table *table,
        unit x0,
        unit avail_w,
        unit out_x[ui_table_col_cap],
        unit out_w[ui_table_col_cap])
{
    size_t n = table->cols_len;
    if (!n || avail_w <= 0) {
        for (size_t i = 0; i < n; ++i) { out_x[i] = x0; out_w[i] = 0; }
        return;
    }

    struct ui_len lens[ui_table_col_cap] = {0};
    unit intr[ui_table_col_cap] = {0};
    for (size_t i = 0; i < n; ++i) {
        lens[i] = table->cols[i].w;
        if (lens[i].kind == ui_len_fit) {
            lens[i].kind = ui_len_grow;
            lens[i].val = 1.0f;
        }
    }

    ui_layout_distribute(lens, intr, n, avail_w, out_w);

    unit x = x0;
    unit x_end = x0 + avail_w;
    for (size_t i = 0; i < n; ++i) {
        out_x[i] = x;
        unit max_w = locus_max(x_end - x, (unit) 0);
        out_w[i] = locus_bound(out_w[i], (unit) 0, max_w);
        x += out_w[i];
    }
}

static size_t ui_table_find_index(const struct ui_table *table, uint64_t user)
{
    if (!user) return SIZE_MAX;
    for (size_t i = 0; i < table->rows.len; ++i) {
        if (table->rows.v[i].user == user) return i;
    }
    return SIZE_MAX;
}

static size_t ui_table_step_one(const struct ui_table *table, size_t cur, int dir)
{
    size_t n = table->rows.len;
    size_t next = cur;
    while (true) {
        if (dir >= 0) {
            if (next + 1 >= n) return SIZE_MAX;
            next++;
        }
        else {
            if (next == 0) return SIZE_MAX;
            next--;
        }
        if (!table->rows.v[next].disabled) return next;
    }
}

static size_t ui_table_step_index(
        const struct ui_table *table, size_t start, int dir, size_t steps)
{
    size_t n = table->rows.len;
    if (!n) return SIZE_MAX;

    if (start >= n) {
        size_t first = (dir >= 0) ? 0 : n - 1;
        if (!table->rows.v[first].disabled) return first;
        return ui_table_step_one(table, first, dir);
    }

    size_t cur = start;
    for (size_t s = 0; s < steps; ++s) {
        size_t next = ui_table_step_one(table, cur, dir);
        if (next == SIZE_MAX) break;
        cur = next;
    }
    return cur;
}

static struct dim ui_table_intrinsic(const struct ui_table *table)
{
    unit min_w = 0;
    for (size_t i = 0; i < table->cols_len; ++i) {
        struct ui_len len = table->cols[i].w;
        if (len.kind == ui_len_px) min_w += ui_len_px_val(len.px);
        else min_w += locus_max(len.min, (unit) 80);
    }

    size_t vis_rows = locus_bound(table->rows.len, (size_t) 1, (size_t) 8);
    unit w = locus_max(min_w, (unit) 180) + table->s->pad.w * 2;
    unit h = table->header_h + ((unit) vis_rows * table->row_h) + table->s->pad.h * 2 + 2;
    return make_dim(w, h);
}

static struct dim ui_table_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_table_intrinsic((const struct ui_table *) w);
}

static void ui_table_op_render(struct ui_widget *w)
{
    ui_table_render((struct ui_table *) w);
}

static void ui_table_op_deactivate(struct ui_widget *w)
{
    struct ui_table *table = (struct ui_table *) w;
    ui_widget_deactivate(&table->scroll.w);
}

static void ui_table_op_detach(struct ui_widget *w)
{
    struct ui_table *table = (struct ui_table *) w;
    ui_layout_detach_widget(&table->scroll.w);
}

static void ui_table_op_free(struct ui_widget *w)
{
    ui_table_free((struct ui_table *) w);
}

static const struct ui_widget_ops ui_table_ops = {
    .measure = ui_table_op_measure,
    .render = ui_table_op_render,
    .deactivate = ui_table_op_deactivate,
    .detach = ui_table_op_detach,
    .free = ui_table_op_free,
};


// -----------------------------------------------------------------------------
// table
// -----------------------------------------------------------------------------

struct ui_table ui_table_new(struct ui_table_opts opts)
{
    const struct ui_table_style *s = opts.style ? opts.style : &ui_st.table;
    assert(s);
    assert(opts.cols && opts.cols_len > 0 && opts.cols_len <= ui_table_col_cap);

    unit row_h = opts.row_h > 0 ? opts.row_h : s->row_h;
    unit header_h = opts.header_h > 0 ? opts.header_h : s->header_h;

    struct ui_table table = {
        .s = s,
        .row_h = row_h,
        .header_h = header_h,
        .cols_len = opts.cols_len,
        .sort_col = SIZE_MAX,
        .sort_dir = ui_table_sort_none,
        .scroll = ui_scroll_new(ui_scroll_vert),
    };
    table.scroll.step = row_h;

    for (size_t i = 0; i < opts.cols_len; ++i)
        table.cols[i] = opts.cols[i];

    if (opts.sort_dir != ui_table_sort_none && opts.sort_col < opts.cols_len) {
        table.sort_col = opts.sort_col;
        table.sort_dir = opts.sort_dir;
    }

    table.w = make_ui_widget(dim_nil());
    table.w.tabbable = true;
    table.w.nav_keys = true;
    table.w.ops = &ui_table_ops;
    table.w.id = opts.id;
    table.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return table;
}

void ui_table_free(struct ui_table *table)
{
    if (!table) return;
    ui_widget_free(&table->w);
    ui_scroll_free(&table->scroll);

    for (size_t r = 0; r < table->rows.cap; ++r) {
        for (size_t c = 0; c < ui_table_col_cap; ++c)
            strbuf_free(&table->rows.v[r].cells[c]);
    }
    arr_free(&table->rows);
    *table = (struct ui_table) {0};
}

void ui_table_clear(struct ui_table *table)
{
    assert(table);
    for (size_t r = 0; r < table->rows.len; ++r) {
        for (size_t c = 0; c < table->cols_len; ++c)
            strbuf_clear(&table->rows.v[r].cells[c]);
    }
    arr_clear(&table->rows);
    ui_widget_dirty(table);
}

size_t ui_table_add_opts(
        struct ui_table *table, uint64_t user, struct ui_table_row_opts opts)
{
    assert(table && user);

    size_t idx = table->rows.len;
    struct ui_table_row *row = arr_add(&table->rows);
    row->user = user;
    row->icon = opts.icon;
    row->disabled = opts.disabled;
    for (size_t c = 0; c < table->cols_len; ++c)
        strbuf_clear(&row->cells[c]);
    ui_widget_dirty(table);
    return idx;
}

size_t ui_table_add(struct ui_table *table, uint64_t user)
{
    return ui_table_add_opts(table, user, (struct ui_table_row_opts) {0});
}

struct strbuf *ui_table_cell(struct ui_table *table, size_t row, size_t col)
{
    assert(table);
    assert(row < table->rows.len);
    assert(col < table->cols_len);
    return &table->rows.v[row].cells[col];
}

void ui_table_deselect(struct ui_table *table)
{
    assert(table);
    table->selected = 0;
}

bool ui_table_select(struct ui_table *table, uint64_t user)
{
    assert(table);
    size_t idx = ui_table_find_index(table, user);
    if (idx == SIZE_MAX) {
        table->selected = 0;
        return false;
    }

    table->selected = user;
    if (table->scroll.y.view > 0)
        ui_scroll_ensure_visible(&table->scroll, (unit) idx * table->row_h, table->row_h, true);
    return true;
}

uint64_t ui_table_selected(const struct ui_table *table)
{
    assert(table);
    return table->selected;
}

bool ui_table_activated(const struct ui_table *table)
{
    assert(table);
    return table->activated;
}

void ui_table_set_sort(struct ui_table *table, size_t col, enum ui_table_sort_dir dir)
{
    assert(table);
    if (dir == ui_table_sort_none || col >= table->cols_len) {
        table->sort_col = SIZE_MAX;
        table->sort_dir = ui_table_sort_none;
    }
    else {
        table->sort_col = col;
        table->sort_dir = dir;
    }
    ui_widget_dirty(table);
}

size_t ui_table_sort_col(const struct ui_table *table)
{
    assert(table);
    return table->sort_col;
}

enum ui_table_sort_dir ui_table_sort_dir(const struct ui_table *table)
{
    assert(table);
    return table->sort_dir;
}

bool ui_table_sort_changed(const struct ui_table *table)
{
    assert(table);
    return table->sort_changed;
}

struct rect ui_table_header_rect(const struct ui_table *table, size_t col)
{
    assert(table);
    if (!ui_widget_is_visible(table) || col >= table->cols_len) return rect_nil();

    struct rect hdr = ui_table_header_bar_rect(table);
    if (rect_is_nil(hdr)) return rect_nil();

    unit x0 = 0, avail_w = 0;
    ui_table_col_span(table, &x0, &avail_w);

    unit cx[ui_table_col_cap] = {0};
    unit cw[ui_table_col_cap] = {0};
    ui_table_layout_cols(table, x0, avail_w, cx, cw);
    if (cw[col] <= 0) return rect_nil();
    return make_rect(cx[col], hdr.y, cw[col], hdr.h);
}

struct rect ui_table_row_rect(const struct ui_table *table, size_t row)
{
    assert(table);
    if (!ui_widget_is_visible(table) || row >= table->rows.len) return rect_nil();

    struct rect vp = ui_scroll_viewport(&table->scroll);
    if (vp.w <= 0 || vp.h <= 0) return rect_nil();

    unit y = vp.y + (unit) row * table->row_h - table->scroll.y.off;
    struct rect r = make_rect(vp.x, y, vp.w, table->row_h);
    return rect_intersect(r, vp);
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static void ui_table_click_header(struct ui_table *table, struct pos cursor)
{
    struct rect hdr = ui_table_header_bar_rect(table);
    if (rect_is_nil(hdr)) return;

    unit x0 = 0, avail_w = 0;
    ui_table_col_span(table, &x0, &avail_w);

    unit cx[ui_table_col_cap] = {0};
    unit cw[ui_table_col_cap] = {0};
    ui_table_layout_cols(table, x0, avail_w, cx, cw);

    for (size_t i = 0; i < table->cols_len; ++i) {
        if (cw[i] <= 0) continue;
        if (cursor.x < cx[i] || cursor.x >= cx[i] + cw[i]) continue;

        if (!table->cols[i].sortable) return;

        if (table->sort_col == i) {
            table->sort_dir = (table->sort_dir == ui_table_sort_asc)
                ? ui_table_sort_desc
                : ui_table_sort_asc;
        }
        else {
            table->sort_col = i;
            table->sort_dir = ui_table_sort_asc;
        }
        table->sort_changed = true;
        ui_widget_dirty(table);
        return;
    }
}

static uint64_t ui_table_handle_buttons(struct ui_table *table)
{
    uint64_t ret = 0;
    struct rect hdr = ui_table_header_bar_rect(table);
    struct rect vp = ui_scroll_viewport(&table->scroll);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;
        if (!ui_widget_hover(table)) continue;

        bool in_hdr = !rect_is_nil(hdr) && ev_mouse_in(hdr);
        bool in_vp = vp.w > 0 && vp.h > 0 && ev_mouse_in(vp);
        if (!in_hdr && !in_vp) continue;

        if (ev->state == ev_state_up) {
            ev_consume_button(ev);
            continue;
        }
        if (ev->state != ev_state_down) continue;

        ev_consume_button(ev);
        ui_focus_acquire(table->w.panel, table);

        if (in_hdr) {
            ui_table_click_header(table, ev_mouse_pos());
            continue;
        }

        unit rel_y = (ev_mouse_pos().y - vp.y) + table->scroll.y.off;
        if (rel_y < 0) continue;
        size_t row = (size_t) (rel_y / table->row_h);
        if (row >= table->rows.len) continue;

        const struct ui_table_row *entry = &table->rows.v[row];
        if (entry->disabled) continue;

        ret = table->selected = entry->user;
        if (ev->clicks >= 2) table->activated = true;
    }

    return ret;
}

static uint64_t ui_table_handle_keys(struct ui_table *table)
{
    if (ui_focus_element() != table || !table->rows.len) return 0;

    uint64_t ret = 0;
    struct rect vp = ui_scroll_viewport(&table->scroll);
    size_t page_rows = (size_t) locus_max(vp.h / table->row_h, (unit) 1);
    size_t cur = ui_table_find_index(table, table->selected);

    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;

        if (ev->c == ev_key_return) {
            if (ev->state == ev_state_down && cur != SIZE_MAX && !table->rows.v[cur].disabled) {
                ev_consume_key(ev);
                table->activated = true;
                ret = table->rows.v[cur].user;
            }
            continue;
        }

        size_t next = SIZE_MAX;
        switch (ev->c)
        {
        case ev_key_up:        { next = ui_table_step_index(table, cur, -1, 1); break; }
        case ev_key_down:      { next = ui_table_step_index(table, cur, 1, 1); break; }
        case ev_key_page_up:   { next = ui_table_step_index(table, cur, -1, page_rows); break; }
        case ev_key_page_down: { next = ui_table_step_index(table, cur, 1, page_rows); break; }
        case ev_key_home:      { next = ui_table_step_index(table, SIZE_MAX, 1, 1); break; }
        case ev_key_end:       { next = ui_table_step_index(table, SIZE_MAX, -1, 1); break; }
        default:               { continue; }
        }

        ev_consume_key(ev);
        if (next == SIZE_MAX) continue;

        cur = next;
        ret = table->selected = table->rows.v[next].user;
        ui_scroll_ensure_visible(&table->scroll, (unit) next * table->row_h, table->row_h, true);
    }

    return ret;
}

uint64_t ui_table_event(struct ui_table *table)
{
    assert(table);
    table->activated = false;
    table->sort_changed = false;
    if (!ui_widget_active(table)) return 0;

    ui_table_sync_scroll(table);
    ui_scroll_event(&table->scroll);

    uint64_t btn_ret = ui_table_handle_buttons(table);
    uint64_t key_ret = ui_table_handle_keys(table);
    return key_ret ? key_ret : btn_ret;
}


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
        .fill = table->s->header_bg,
    });

    bool can_hover = ui_widget_hover(table) && ev_mouse_in(hdr);
    unit mx = ev_mouse_pos().x;
    unit pad_x = ui_gap_md;
    unit icon_px = ui_widget_row_icon_px(hdr.h);

    for (size_t i = 0; i < table->cols_len; ++i) {
        if (cw[i] <= 0) continue;
        const struct ui_table_col *col = &table->cols[i];
        struct rect cell = make_rect(cx[i], hdr.y, cw[i], hdr.h);
        bool active = (table->sort_col == i && table->sort_dir != ui_table_sort_none);
        bool hover = can_hover && col->sortable && mx >= cx[i] && mx < cx[i] + cw[i];

        if (hover) {
            render_rect(layer_bg, cell, (struct render_rect_opts) {
                .fill = table->s->header_hover,
            });
        }

        if (i > 0) {
            render_rect(layer_fg, make_rect(cell.x, cell.y + 4, 1, locus_max(cell.h - 8, (unit) 0)),
                    (struct render_rect_opts) { .fill = table->s->sep });
        }

        struct rgba fg = (active || hover) ? table->s->header_active : table->s->header_fg;
        unit tx = cell.x + pad_x;
        unit tr = cell.x + cell.w - pad_x;

        if (active && icon_px > 0 && tr - tx > icon_px + ui_gap_xs) {
            enum icon_id sort_ic = (table->sort_dir == ui_table_sort_asc)
                ? icon_chevron_up
                : icon_chevron_down;
            unit ix = tr - icon_px;
            ui_widget_render_icon(
                    layer_fg, sort_ic, icon_style_outline, cell, ix, icon_px, table->s->sort_icon);
            tr = ix - ui_gap_xs;
        }

        struct str title = make_str_cstr(col->title);
        if (title.len && tr > tx) {
            ui_table_render_text_cell(
                    layer_fg, table->s->header_font,
                    make_rect(tx, cell.y, tr - tx, cell.h),
                    title, fg, col->align);
        }
    }

    render_rect(layer_fg, make_rect(hdr.x, hdr.y + hdr.h - 1, hdr.w, 1),
            (struct render_rect_opts) { .fill = table->s->sep });
    render_clip_pop();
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
    struct font_spec font = table->s->idle.font;
    struct rgba fg = table->s->idle.fg;
    struct rgba bg = table->s->idle.bg;

    if (row->disabled) {
        fg = ui_st.fg.disabled;
    }
    else if (selected && hover) {
        font = table->s->selected_hover.font;
        fg = table->s->selected_hover.fg;
        bg = table->s->selected_hover.bg;
    }
    else if (selected) {
        font = table->s->selected.font;
        fg = table->s->selected.fg;
        bg = table->s->selected.bg;
    }
    else if (hover) {
        font = table->s->hover.font;
        fg = table->s->hover.fg;
        bg = table->s->hover.bg;
    }

    if (bg.a) {
        render_rect(layer_bg, row_r, (struct render_rect_opts) {
            .fill = bg,
            .radius = table->s->row_radius,
        });
    }

    unit pad_x = ui_gap_md;
    unit icon_px = ui_widget_row_icon_px(row_r.h);

    for (size_t i = 0; i < table->cols_len; ++i) {
        if (cw[i] <= 0) continue;
        const struct ui_table_col *col = &table->cols[i];
        unit tx = cx[i] + pad_x;
        unit tr = cx[i] + cw[i] - pad_x;

        if (i == 0 && icon_valid(row->icon) && icon_px > 0 && tr - tx > icon_px) {
            ui_widget_render_icon(
                    layer_fg, row->icon, icon_style_outline, row_r, tx, icon_px, fg);
            tx += icon_px + ui_gap_sm;
        }

        if (tr <= tx) continue;
        struct str text = strbuf_str(&row->cells[i]);
        if (!text.len) continue;

        struct font_spec cfont = col->mono ? table->s->mono_font : font;
        struct rgba cfg = (col->mono && !selected && !row->disabled && !hover)
            ? table->s->fg_muted
            : fg;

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
    unit x0 = 0, avail_w = 0;
    ui_table_col_span(table, &x0, &avail_w);

    unit cx[ui_table_col_cap] = {0};
    unit cw[ui_table_col_cap] = {0};
    ui_table_layout_cols(table, x0, avail_w, cx, cw);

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
