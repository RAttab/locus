/* ui_list.c
   Rémi Attab (remi.attab@gmail.com), 15 May 2022
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

void ui_list_sync_scroll(struct ui_list *list)
{
    assert(list);
    ui_widget_sync_child(&list->scroll.w, &list->w);
    list->scroll.step = list->row_h;

    struct rect inner = ui_rect_inset(list->w.r, list->s->pad);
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

static size_t ui_list_step_one(const struct ui_list *list, size_t cur, int dir)
{
    size_t n = list->entries.len;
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
        if (!list->entries.v[next].disabled) return next;
    }
}

static size_t ui_list_step_index(
        const struct ui_list *list, size_t start, int dir, size_t steps)
{
    size_t n = list->entries.len;
    if (!n) return SIZE_MAX;

    if (start >= n) {
        size_t first = (dir >= 0) ? 0 : n - 1;
        if (!list->entries.v[first].disabled) return first;
        return ui_list_step_one(list, first, dir);
    }

    size_t cur = start;
    for (size_t s = 0; s < steps; ++s) {
        size_t next = ui_list_step_one(list, cur, dir);
        if (next == SIZE_MAX) break;
        cur = next;
    }
    return cur;
}

static struct dim ui_list_intrinsic(const struct ui_list *list)
{
    unit max_w = 0;
    unit icon_sz = ui_icon_sm;
    unit pad_x = ui_gap_md;

    for (size_t i = 0; i < list->entries.len; ++i) {
        const struct ui_list_entry *e = &list->entries.v[i];
        unit w = pad_x * 2;
        if (icon_valid(e->icon.left)) w += icon_sz + ui_gap_sm;
        if (e->str.len) w += font_measure(list->s->idle.font, strbuf_str(&e->str)).w;
        if (icon_valid(e->icon.right.id)) w += icon_sz + ui_gap_sm;
        max_w = locus_max(max_w, w);
    }

    size_t vis_rows = locus_bound(list->entries.len, (size_t) 1, (size_t) 8);
    unit w = locus_max(max_w, (unit) 120) + list->s->pad.w * 2;
    unit h = ((unit) vis_rows * list->row_h) + list->s->pad.h * 2;
    return make_dim(w, h);
}

static struct dim ui_list_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_list_intrinsic((const struct ui_list *) w);
}

static void ui_list_op_render(struct ui_widget *w)
{
    ui_list_render((struct ui_list *) w);
}

static void ui_list_op_deactivate(struct ui_widget *w)
{
    struct ui_list *list = (struct ui_list *) w;
    ui_widget_deactivate(&list->scroll.w);
}

static void ui_list_op_detach(struct ui_widget *w)
{
    struct ui_list *list = (struct ui_list *) w;
    ui_layout_detach_widget(&list->scroll.w);
}

static void ui_list_op_free(struct ui_widget *w)
{
    ui_list_free((struct ui_list *) w);
}

static const struct ui_widget_ops ui_list_ops = {
    .measure = ui_list_op_measure,
    .render = ui_list_op_render,
    .deactivate = ui_list_op_deactivate,
    .detach = ui_list_op_detach,
    .free = ui_list_op_free,
};


// -----------------------------------------------------------------------------
// list
// -----------------------------------------------------------------------------

struct ui_list ui_list_new(struct ui_list_opts opts)
{
    const struct ui_list_style *s = opts.style ? opts.style : &ui_st.list;
    assert(s);

    unit row_h = opts.row_h > 0 ? opts.row_h : s->row.h;
    struct ui_list list = {
        .s = s,
        .row_h = row_h,
        .hover_icon_right = opts.hover_icon_right,
        .scroll = ui_scroll_new(ui_scroll_vert),
    };
    list.scroll.step = row_h;

    list.w = make_ui_widget(dim_nil());
    list.w.tabbable = true;
    list.w.nav_keys = true;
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

bool ui_list_clicked(const struct ui_list *list)
{
    assert(list);
    return list->clicked;
}

uint64_t ui_list_icon_right_id(const struct ui_list *list)
{
    assert(list);
    return list->icon_right_id;
}

uint64_t ui_list_context_id(const struct ui_list *list)
{
    assert(list);
    return list->context_id;
}

void ui_list_set_icon(struct ui_list *list, uint64_t user, enum icon_id icon)
{
    assert(list);
    size_t idx = ui_list_find_index(list, user);
    if (idx == SIZE_MAX) return;
    list->entries.v[idx].icon.left = icon;
}

void ui_list_set_icon_right(struct ui_list *list, uint64_t user, enum icon_id icon, bool accent)
{
    assert(list);
    size_t idx = ui_list_find_index(list, user);
    if (idx == SIZE_MAX) return;
    list->entries.v[idx].icon.right.id = icon;
    list->entries.v[idx].icon.right.accent = accent;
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
    entry->icon.left = opts.icon;
    entry->icon.right.id = opts.icon_right;
    entry->icon.right.accent = opts.icon_right_accent;
    entry->disabled = opts.disabled;
    strbuf_clear(&entry->str);
    ui_widget_dirty(list);
    return &entry->str;
}

struct strbuf *ui_list_add(struct ui_list *list, uint64_t user)
{
    return ui_list_add_opts(list, user, (struct ui_list_add_opts) {0});
}

struct ui_list_rebuild_guard ui_list_rebuild_begin(
        struct ui_list *list, uint64_t sel_id, bool keep_scroll)
{
    assert(list);
    unit scroll_y = list->scroll.y.off;
    ui_list_clear(list);
    return (struct ui_list_rebuild_guard) {
        .list = list,
        .sel_id = sel_id,
        .scroll_y = scroll_y,
        .keep_scroll = keep_scroll,
    };
}

void ui_list_rebuild_end(struct ui_list_rebuild_guard *g)
{
    if (!g || !g->list) return;
    struct ui_list *list = g->list;
    g->list = nullptr;

    ui_list_sync_scroll(list);
    if (g->sel_id) (void) ui_list_select(list, g->sel_id);
    else ui_list_deselect(list);

    if (g->keep_scroll)
        ui_scroll_to(&list->scroll, list->scroll.x.off, g->scroll_y);
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static uint64_t ui_list_handle_buttons(struct ui_list *list)
{
    uint64_t ret = 0;
    struct rect vp = ui_scroll_viewport(&list->scroll);
    unit icon_px = ui_widget_row_icon_px(list->row_h);
    unit icon_rx = 0;
    bool right_fits = ui_widget_row_right_icon_x(
            vp, ui_gap_md, vp.x + ui_gap_md, icon_px, &icon_rx);
    unit right_hit_x = locus_max(icon_rx - ui_gap_sm, vp.x);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left && ev->button != ev_button_right) continue;
        if (!ui_widget_hover(list) || !ev_mouse_in(vp)) continue;

        if (ev->state == ev_state_up) {
            ev_consume_button(ev);
            continue;
        }
        if (ev->state != ev_state_down) continue;

        ev_consume_button(ev);
        struct pos m = ev_mouse_pos();
        unit rel_y = (m.y - vp.y) + list->scroll.y.off;
        if (rel_y < 0) continue;
        size_t row = (size_t) (rel_y / list->row_h);
        if (row >= list->entries.len) continue;

        const struct ui_list_entry *entry = &list->entries.v[row];
        if (entry->disabled) continue;

        if (ev->button == ev_button_right) {
            list->context_id = entry->user;
            continue;
        }

        ui_focus_acquire(list->w.panel, list);
        bool has_right = right_fits &&
            (icon_valid(entry->icon.right.id) || icon_valid(list->hover_icon_right));
        if (has_right && m.x >= right_hit_x) {
            list->icon_right_id = entry->user;
            continue;
        }

        ret = list->selected = entry->user;
        list->clicked = true;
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

        if (ev->c == ev_key_return || ev->c == ev_key_space) {
            if (ev->state == ev_state_down && cur != SIZE_MAX && !list->entries.v[cur].disabled) {
                ev_consume_key(ev);
                list->activated = true;
                ret = list->entries.v[cur].user;
            }
            continue;
        }

        size_t next = SIZE_MAX;
        switch (ev->c)
        {
        case ev_key_up:        { next = ui_list_step_index(list, cur, -1, 1); break; }
        case ev_key_down:      { next = ui_list_step_index(list, cur, 1, 1); break; }
        case ev_key_page_up:   { next = ui_list_step_index(list, cur, -1, page_rows); break; }
        case ev_key_page_down: { next = ui_list_step_index(list, cur, 1, page_rows); break; }
        case ev_key_home:      { next = ui_list_step_index(list, SIZE_MAX, 1, 1); break; }
        case ev_key_end:       { next = ui_list_step_index(list, SIZE_MAX, -1, 1); break; }
        default:               { continue; }
        }

        ev_consume_key(ev);
        if (next == SIZE_MAX) continue;

        cur = next;
        ret = list->selected = list->entries.v[next].user;
        ui_scroll_ensure_visible(&list->scroll, (unit) next * list->row_h, list->row_h, true);
    }

    return ret;
}

uint64_t ui_list_event(struct ui_list *list)
{
    assert(list);
    list->activated = false;
    list->clicked = false;
    list->icon_right_id = 0;
    list->context_id = 0;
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
        fg = ui_st.fg.disabled;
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

    enum icon_id icon_r = entry->icon.right.id;
    enum icon_style icon_r_style = entry->icon.right.accent
        ? icon_style_filled : icon_style_outline;
    struct rgba icon_r_tint = entry->icon.right.accent ? ui_st.primary.bg : fg;
    if (!icon_valid(icon_r) && hover && !entry->disabled && icon_valid(list->hover_icon_right)) {
        icon_r = list->hover_icon_right;
        icon_r_style = icon_style_outline;
        icon_r_tint = ui_st.fg.muted;
    }

    ui_widget_render_row(layer_bg, layer_fg, (struct ui_row_render_opts) {
        .row = row_r,
        .radius = list->s->row.radius,
        .font = font,
        .fg = fg,
        .bg = bg,
        .pad_x = ui_gap_md,
        .text_x = row_r.x + ui_gap_md,
        .icon = { .id = entry->icon.left, .tint = fg },
        .icon_right = { .id = icon_r, .style = icon_r_style, .tint = icon_r_tint },
        .text = strbuf_str(&entry->str),
    });
}

void ui_list_render(struct ui_list *list)
{
    assert(list);
    if (list->w.w <= 0 || list->w.h <= 0) return;

    ui_list_sync_scroll(list);

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    bool focused = (ui_focus_element() == list) && ui_widget_active(list);
    render_rect(layer_bg, list->w.r, (struct render_rect_opts) {
        .fill = list->s->bg,
        .stroke = focused ? ui_st.border.focus : list->s->border,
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
