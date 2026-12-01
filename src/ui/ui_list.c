/* ui_list.c
   Rémi Attab (remi.attab@gmail.com), 15 May 2022
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_list_style_default(struct ui_style *s)
{
    s->list = (struct ui_list_style) {
        .idle = {
            .font = s->font.base,
            .fg = s->rgba.fg,
            .bg = s->rgba.bg,
        },

        .hover = {
            .font = s->font.base,
            .fg = s->rgba.fg,
            .bg = s->rgba.list.hover,
        },

        .selected = {
            .font = s->font.bold,
            .fg = s->rgba.fg,
            .bg = s->rgba.list.selected,
        },
    };
}



// -----------------------------------------------------------------------------
// list
// -----------------------------------------------------------------------------

struct ui_list ui_list_new(struct dim dim, size_t chars)
{
    const struct ui_list_style *s = &ui_st.list;
    struct font_metrics m = font_metrics(s->idle.font);
    struct font_metrics ms = font_metrics(s->selected.font);
    struct dim cell = make_dim(m.mono_w, locus_max(m.line_h, ms.line_h));

    return (struct ui_list) {
        .w = make_ui_widget(dim),
        .s = *s,

        .scroll = ui_scroll_new(dim, cell),
        .chars = chars,

        .len = 0,
        .cap = 0,
        .entries = nullptr,

        .selected = 0,
    };
}

void ui_list_free(struct ui_list *list)
{
    ui_focus_unregister(&list->w);
    ui_scroll_free(&list->scroll);

    for (size_t i = 0; i < list->cap; ++i)
        strbuf_free(&list->entries[i].str);
    mem_free(list->entries);
    *list = (struct ui_list) {0};
}


void ui_list_deselect(struct ui_list *list)
{
    list->selected = 0;
}

bool ui_list_select(struct ui_list *list, uint64_t user)
{
    for (size_t i = 0; i < list->len; ++i) {
        if (list->entries[i].user != user) continue;
        list->selected = user;
        return true;
    }

    list->selected = 0;
    return false;
}

void ui_list_clear(struct ui_list *list)
{
    for (size_t i = 0; i < list->len; ++i)
        strbuf_clear(&list->entries[i].str);
    list->len = 0;
}

struct strbuf *ui_list_add(struct ui_list *list, uint64_t user)
{
    assert(user);

    if (list->len == list->cap) {
        size_t old = mem_array_len_grow(&list->cap, 8);
        list->entries = mem_array_realloc_t(list->entries, old, list->cap);
    }

    struct ui_list_entry *entry = list->entries + list->len;
    list->len++;

    entry->user = user;

    if (!entry->str.cap && list->chars)
        strbuf_reserve(&entry->str, list->chars + 1);
    strbuf_clear(&entry->str);

    return &entry->str;
}


uint64_t ui_list_event(struct ui_list *list)
{
    if (!ui_widget_active(list)) return 0;
    ui_scroll_event(&list->scroll);

    uint64_t ret = 0;

    for (auto ev = ev_next_button(nullptr); ev; ev = ev_next_button(ev)) {
        if (ev->button != ev_button_left) continue;
        if (ev->state != ev_state_up) continue;

        if (!ui_widget_hover(list)) continue;
        ev_consume_button(ev);

        struct pos cursor = ev_mouse_pos();
        size_t row = (size_t) ((cursor.y - list->w.y) / list->scroll.cell.h);
        row += ui_scroll_first_row(&list->scroll);
        if (row >= list->len) continue;

        ret = list->selected = list->entries[row].user;
    }

    return ret;
}

void ui_list_render(struct ui_list *list, struct ui_layout *layout)
{
    if (!list->w.visible) return;
    list->scroll.w.size = list->w.size;
    ui_scroll_update_rows(&list->scroll, list->len);

    struct ui_layout inner = ui_scroll_render(&list->scroll, layout);
    if (ui_layout_is_nil(inner)) return;
    list->w.r = list->scroll.w.r;

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    unit row_h = list->scroll.cell.h;
    struct pos pos = inner.base.pos;

    size_t last = ui_scroll_last_row(&list->scroll);
    size_t first = ui_scroll_first_row(&list->scroll);
    const bool list_hover = ui_widget_hover(list);

    render_clip_push(make_rect_parts(inner.base.pos, inner.base.dim));
    for (size_t i = first; i < last; ++i) {
        const struct ui_list_entry *entry = list->entries + i;

        struct rect rect = {
            .x = pos.x, .y = pos.y,
            .w = inner.base.dim.w, .h = row_h,
        };

        struct font_spec font = {0};
        struct rgba fg = {0}, bg = {0};

        bool selected = entry->user == list->selected;
        bool hover = list_hover && ev_mouse_in(rect);

        if (hover) {
            font = selected ? list->s.selected.font : list->s.hover.font;
            fg = list->s.hover.fg;
            bg = list->s.hover.bg;
        }
        else if (selected) {
            font = list->s.selected.font;
            fg = list->s.selected.fg;
            bg = list->s.selected.bg;
        }
        else {
            font = list->s.idle.font;
            fg = list->s.idle.fg;
            bg = list->s.idle.bg;
        }

        render_rect_fill(layer_bg, bg, rect);
        if (entry->str.len)
            render_text(layer_fg, font, fg, pos, strbuf_str(&entry->str));
        pos.y += row_h;
    }
    render_clip_pop();
    ui_widget_render_focus(layer_fg, list);

    render_layer_pop();
}
