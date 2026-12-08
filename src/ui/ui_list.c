/* ui_list.c
   Rémi Attab (remi.attab@gmail.com), 15 May 2022
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct rect ui_list_inner(const struct ui_list *list)
{
    return make_rect(
            list->w.x + list->s->pad.w,
            list->w.y + list->s->pad.h,
            locus_max(list->w.w - list->s->pad.w * 2, (unit) 0),
            locus_max(list->w.h - list->s->pad.h * 2, (unit) 0));
}

static void ui_list_sync_scroll(struct ui_list *list)
{
    list->scroll.w.panel = list->w.panel;
    list->scroll.w.tree = list->w.tree;
    list->scroll.w.visible = list->w.visible;
    list->scroll.w.disabled = list->w.disabled;
    list->scroll.step = list->row_h;

    struct rect inner = ui_list_inner(list);
    struct dim content = make_dim(inner.w, (unit) list->entries.len * list->row_h);
    ui_scroll_set_area(&list->scroll, inner, content);
}

static size_t ui_list_find_index(const struct ui_list *list, uint64_t user)
{
    if (!user) return SIZE_MAX;
    for (size_t i = 0; i < list->entries.len; ++i) {
        if (list->entries.v[i].user == user) return i;
    }
    return SIZE_MAX;
}

static size_t ui_list_step_index(
        const struct ui_list *list, size_t start, int dir, size_t steps)
{
    if (!list->entries.len) return SIZE_MAX;

    if (start >= list->entries.len) {
        size_t from = (dir >= 0) ? 0 : list->entries.len - 1;
        while (from < list->entries.len && list->entries.v[from].disabled) {
            if (dir >= 0) from++;
            else if (from == 0) return SIZE_MAX;
            else from--;
        }
        return from < list->entries.len ? from : SIZE_MAX;
    }

    size_t cur = start;
    for (size_t s = 0; s < steps; ++s) {
        size_t next = cur;
        bool moved = false;
        while (true) {
            if (dir >= 0) {
                if (next + 1 >= list->entries.len) break;
                next++;
            }
            else {
                if (next == 0) break;
                next--;
            }
            if (!list->entries.v[next].disabled) {
                cur = next;
                moved = true;
                break;
            }
        }
        if (!moved) break;
    }
    return cur;
}

static struct dim ui_list_intrinsic(const struct ui_list *list)
{
    unit max_w = 0;
    unit icon_sz = ui_st.metric.icon_sm;
    unit pad_x = ui_st.gap.md;

    for (size_t i = 0; i < list->entries.len; ++i) {
        const struct ui_list_entry *e = &list->entries.v[i];
        unit w = pad_x * 2;
        if (icon_valid(e->icon)) w += icon_sz + ui_st.gap.sm;
        if (e->str.len) w += font_measure(list->s->idle.font, strbuf_str(&e->str)).w;
        if (icon_valid(e->icon_right)) w += icon_sz + ui_st.gap.sm;
        max_w = locus_max(max_w, w);
    }

    size_t vis_rows = locus_bound(list->entries.len, (size_t) 1, (size_t) 8);
    unit w = locus_max(max_w, (unit) 120) + list->s->pad.w * 2;
    unit h = ((unit) vis_rows * list->row_h) + list->s->pad.h * 2;
    return make_dim(w, h);
}

static struct dim ui_list_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_list *list = (const struct ui_list *) w;
    if (w->size.w > 0 && w->size.h > 0) return w->size;
    struct dim intr = ui_list_intrinsic(list);
    return make_dim(
            w->size.w > 0 ? w->size.w : intr.w,
            w->size.h > 0 ? w->size.h : intr.h);
}

static void ui_list_op_render(struct ui_widget *w)
{
    ui_list_render((struct ui_list *) w);
}

static void ui_list_op_deactivate(struct ui_widget *w)
{
    struct ui_list *list = (struct ui_list *) w;
    list->scroll.drag = (typeof(list->scroll.drag)) {0};
    ui_capture_release(&list->scroll.w);
    ui_focus_forget(&list->scroll.w);
}

static void ui_list_op_free(struct ui_widget *w)
{
    ui_list_free((struct ui_list *) w);
}

static const struct ui_widget_ops ui_list_ops = {
    .measure = ui_list_op_measure,
    .render = ui_list_op_render,
    .deactivate = ui_list_op_deactivate,
    .free = ui_list_op_free,
};


// -----------------------------------------------------------------------------
// list
// -----------------------------------------------------------------------------

struct ui_list ui_list_new(struct ui_list_opts opts)
{
    const struct ui_list_style *s = opts.style ? opts.style : &ui_st.list;
    assert(s);

    unit row_h = opts.row_h > 0 ? opts.row_h : s->row_h;
    struct ui_list list = {
        .s = s,
        .row_h = row_h,
        .scroll = ui_scroll_new(ui_scroll_vert),
    };
    list.scroll.step = row_h;

    list.w = make_ui_widget(dim_nil());
    list.w.tabbable = true;
    list.w.ops = &ui_list_ops;
    list.w.id = opts.id;
    list.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return list;
}

void ui_list_free(struct ui_list *list)
{
    if (!list) return;
    ui_widget_free(&list->w);
    ui_scroll_free(&list->scroll);

    for (size_t i = 0; i < list->entries.cap; ++i)
        strbuf_free(&list->entries.v[i].str);
    arr_free(&list->entries);
    *list = (struct ui_list) {0};
}

void ui_list_deselect(struct ui_list *list)
{
    assert(list);
    list->selected = 0;
}

bool ui_list_select(struct ui_list *list, uint64_t user)
{
    assert(list);
    size_t idx = ui_list_find_index(list, user);
    if (idx == SIZE_MAX) {
        list->selected = 0;
        return false;
    }

    list->selected = user;
    if (list->scroll.y.view > 0)
        ui_scroll_ensure_visible(&list->scroll, (unit) idx * list->row_h, list->row_h, true);
    return true;
}

uint64_t ui_list_selected(const struct ui_list *list)
{
    assert(list);
    return list->selected;
}

bool ui_list_activated(const struct ui_list *list)
{
    assert(list);
    return list->activated;
}

void ui_list_clear(struct ui_list *list)
{
    assert(list);
    for (size_t i = 0; i < list->entries.len; ++i)
        strbuf_clear(&list->entries.v[i].str);
    arr_clear(&list->entries);
    ui_widget_dirty(list);
}

struct strbuf *ui_list_add_opts(
        struct ui_list *list, uint64_t user, struct ui_list_add_opts opts)
{
    assert(list && user);

    struct ui_list_entry *entry = arr_add(&list->entries);
    entry->user = user;
    entry->icon = opts.icon;
    entry->icon_right = opts.icon_right;
    entry->disabled = opts.disabled;
    strbuf_clear(&entry->str);
    ui_widget_dirty(list);
    return &entry->str;
}

struct strbuf *ui_list_add(struct ui_list *list, uint64_t user)
{
    return ui_list_add_opts(list, user, (struct ui_list_add_opts) {0});
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static uint64_t ui_list_handle_buttons(struct ui_list *list)
{
    uint64_t ret = 0;
    struct rect vp = ui_scroll_viewport(&list->scroll);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;
        if (!ui_widget_hover(list) || !ev_mouse_in(vp)) continue;

        if (ev->state == ev_state_up) {
            ev_consume_button(ev);
            continue;
        }
        if (ev->state != ev_state_down) continue;

        ev_consume_button(ev);
        ui_focus_acquire(list->w.panel, list);

        unit rel_y = (ev_mouse_pos().y - vp.y) + list->scroll.y.off;
        if (rel_y < 0) continue;
        size_t row = (size_t) (rel_y / list->row_h);
        if (row >= list->entries.len) continue;

        const struct ui_list_entry *entry = &list->entries.v[row];
        if (entry->disabled) continue;

        ret = list->selected = entry->user;
        if (ev->clicks >= 2) list->activated = true;
    }

    return ret;
}

static uint64_t ui_list_handle_keys(struct ui_list *list)
{
    if (ui_focus_element() != list || !list->entries.len) return 0;

    uint64_t ret = 0;
    struct rect vp = ui_scroll_viewport(&list->scroll);
    size_t page_rows = (size_t) locus_max(vp.h / list->row_h, (unit) 1);
    size_t cur = ui_list_find_index(list, list->selected);

    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;

        size_t next = SIZE_MAX;
        switch (ev->c)
        {
        case ev_key_up:        { next = ui_list_step_index(list, cur, -1, 1); break; }
        case ev_key_down:      { next = ui_list_step_index(list, cur, 1, 1); break; }
        case ev_key_page_up:   { next = ui_list_step_index(list, cur, -1, page_rows); break; }
        case ev_key_page_down: { next = ui_list_step_index(list, cur, 1, page_rows); break; }
        case ev_key_home:      { next = ui_list_step_index(list, SIZE_MAX, 1, 1); break; }
        case ev_key_end:       { next = ui_list_step_index(list, SIZE_MAX, -1, 1); break; }
        case ev_key_return: {
            if (ev->state == ev_state_down && cur != SIZE_MAX && !list->entries.v[cur].disabled) {
                ev_consume_key(ev);
                list->activated = true;
                ret = list->entries.v[cur].user;
            }
            continue;
        }
        default: { continue; }
        }

        ev_consume_key(ev);
        if (next != SIZE_MAX) {
            cur = next;
            ret = list->selected = list->entries.v[next].user;
            ui_scroll_ensure_visible(&list->scroll, (unit) next * list->row_h, list->row_h, true);
        }
    }

    return ret;
}

uint64_t ui_list_event(struct ui_list *list)
{
    assert(list);
    list->activated = false;
    if (!ui_widget_active(list)) return 0;

    ui_list_sync_scroll(list);
    ui_scroll_event(&list->scroll);

    uint64_t btn_ret = ui_list_handle_buttons(list);
    uint64_t key_ret = ui_list_handle_keys(list);
    return key_ret ? key_ret : btn_ret;
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_list_render_row(
        const struct ui_list *list,
        render_layer layer_bg,
        render_layer layer_fg,
        const struct ui_list_entry *entry,
        struct rect row_r,
        bool hover)
{
    bool selected = entry->user == list->selected;
    struct font_spec font = list->s->idle.font;
    struct rgba fg = list->s->idle.fg;
    struct rgba bg = list->s->idle.bg;

    if (entry->disabled) {
        fg = ui_st.rgba.fg.disabled;
    }
    else if (selected && hover) {
        font = list->s->selected_hover.font;
        fg = list->s->selected_hover.fg;
        bg = list->s->selected_hover.bg;
    }
    else if (selected) {
        font = list->s->selected.font;
        fg = list->s->selected.fg;
        bg = list->s->selected.bg;
    }
    else if (hover) {
        font = list->s->hover.font;
        fg = list->s->hover.fg;
        bg = list->s->hover.bg;
    }

    if (!rgba_is_nil(bg)) {
        render_rect(layer_bg, row_r, (struct render_rect_opts) {
            .fill = bg,
            .radius = list->s->row_radius,
        });
    }

    unit pad_x = ui_st.gap.md;
    unit icon_sz = locus_min(ui_st.metric.icon_sm, locus_max(row_r.h - 2, (unit) 0));
    unit x = row_r.x + pad_x;
    unit right_x = row_r.x + row_r.w - pad_x;

    if (icon_valid(entry->icon_right) && icon_sz > 0) {
        right_x -= icon_sz;
        unit iy = row_r.y + (row_r.h - icon_sz) / 2;
        render_icon(layer_fg, entry->icon_right, make_rect(right_x, iy, icon_sz, icon_sz),
                (struct render_icon_opts) {
                    .style = icon_style_outline,
                    .tint = icon_is_color(entry->icon_right) ? rgba_nil() : fg,
                });
        right_x -= ui_st.gap.sm;
    }

    if (icon_valid(entry->icon) && icon_sz > 0) {
        unit iy = row_r.y + (row_r.h - icon_sz) / 2;
        render_icon(layer_fg, entry->icon, make_rect(x, iy, icon_sz, icon_sz),
                (struct render_icon_opts) {
                    .style = icon_style_outline,
                    .tint = icon_is_color(entry->icon) ? rgba_nil() : fg,
                });
        x += icon_sz + ui_st.gap.sm;
    }

    if (entry->str.len && right_x > x) {
        unit line_h = font_metrics(font).line_h;
        unit ty = row_r.y + (row_r.h - line_h) / 2;
        render_text(layer_fg, font, make_pos(x, ty), strbuf_str(&entry->str),
                (struct render_text_opts) { .fg = fg });
    }
}

void ui_list_render(struct ui_list *list)
{
    assert(list);
    if (!list->w.visible) return;
    if (list->w.w <= 0 || list->w.h <= 0) return;

    ui_list_sync_scroll(list);

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    bool focused = (ui_focus_element() == list) && ui_widget_active(list);
    render_rect(layer_bg, list->w.r, (struct render_rect_opts) {
        .fill = list->s->bg,
        .stroke = focused ? ui_st.rgba.border.focus : list->s->border,
        .stroke_width = 1.0f,
        .radius = list->s->radius,
    });

    struct rect vp = ui_scroll_viewport(&list->scroll);
    if (vp.w > 0 && vp.h > 0 && list->entries.len) {
        bool list_hover = ui_widget_hover(list) && ev_mouse_in(vp);
        size_t first = (size_t) (list->scroll.y.off / list->row_h);
        unit y0 = vp.y - (list->scroll.y.off % list->row_h);

        render_clip_push(vp);
        for (size_t i = first; i < list->entries.len && y0 < vp.y + vp.h; ++i) {
            struct rect row_r = make_rect(vp.x, y0, vp.w, list->row_h);
            bool row_hover = list_hover && ev_mouse_in(row_r);
            ui_list_render_row(
                    list, layer_bg, layer_fg, &list->entries.v[i], row_r, row_hover);
            y0 += list->row_h;
        }
        render_clip_pop();
    }

    ui_scroll_render(&list->scroll);
    render_layer_pop();
}
