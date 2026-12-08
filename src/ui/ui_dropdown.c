/* ui_dropdown.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static size_t ui_dropdown_count(const struct ui_dropdown *dd)
{
    return dd->items ? dd->len : dd->dyn.len;
}

static struct ui_dropdown_item ui_dropdown_at(const struct ui_dropdown *dd, size_t ix)
{
    if (dd->items) {
        assert(ix < dd->len);
        return dd->items[ix];
    }

    assert(ix < dd->dyn.len);
    const struct ui_dropdown_dyn *d = &dd->dyn.v[ix];
    return (struct ui_dropdown_item) {
        .id = d->id,
        .text = d->text.len ? d->text.str : nullptr,
        .icon = d->icon,
        .disabled = d->disabled,
    };
}

static size_t ui_dropdown_find(const struct ui_dropdown *dd, uint64_t id)
{
    if (!id) return SIZE_MAX;
    size_t n = ui_dropdown_count(dd);
    for (size_t i = 0; i < n; ++i) {
        if (ui_dropdown_at(dd, i).id == id) return i;
    }
    return SIZE_MAX;
}

static void ui_dropdown_push_dyn(struct ui_dropdown *dd, struct ui_dropdown_item item)
{
    struct ui_dropdown_dyn *slot = arr_add(&dd->dyn);
    slot->id = item.id;
    slot->icon = item.icon;
    slot->disabled = item.disabled;
    strbuf_clear(&slot->text);
    if (item.text) strbuf_set_cstr(&slot->text, item.text);
}

static struct dim ui_dropdown_intrinsic(const struct ui_dropdown *dd)
{
    const struct ui_dropdown_style *s = dd->s;
    unit max_w = 0;
    bool any_icon = false;

    size_t n = ui_dropdown_count(dd);
    for (size_t i = 0; i < n; ++i) {
        struct ui_dropdown_item it = ui_dropdown_at(dd, i);
        if (icon_valid(it.icon)) any_icon = true;
        if (it.text && it.text[0] != '\0')
            max_w = locus_max(max_w, font_measure(s->font, make_str_cstr(it.text)).w);
    }

    if (dd->placeholder && dd->placeholder[0] != '\0')
        max_w = locus_max(max_w, font_measure(s->font, make_str_cstr(dd->placeholder)).w);

    unit w = s->pad.w * 2 + max_w + s->gap + s->icon_px;
    if (any_icon) w += s->icon_px + s->gap;
    w = locus_max(w, s->min_w);

    unit h = locus_max(font_metrics(s->font).line_h + s->pad.h * 2, s->height);
    return make_dim(w, h);
}

static struct dim ui_dropdown_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_dropdown *dd = (const struct ui_dropdown *) w;
    struct dim intr = ui_dropdown_intrinsic(dd);
    return make_dim(
            w->size.w != ui_layout_inf ? w->size.w : intr.w,
            w->size.h != ui_layout_inf ? w->size.h : intr.h);
}

static void ui_dropdown_op_render(struct ui_widget *w)
{
    ui_dropdown_render((struct ui_dropdown *) w);
}

static void ui_dropdown_op_deactivate(struct ui_widget *w)
{
    struct ui_dropdown *dd = (struct ui_dropdown *) w;
    if (ui_menu_is_open(dd)) ui_menu_close_popup();
}

static void ui_dropdown_op_free(struct ui_widget *w)
{
    ui_dropdown_free((struct ui_dropdown *) w);
}

static const struct ui_widget_ops ui_dropdown_ops = {
    .measure = ui_dropdown_op_measure,
    .render = ui_dropdown_op_render,
    .deactivate = ui_dropdown_op_deactivate,
    .free = ui_dropdown_op_free,
};

static void ui_dropdown_open_menu(struct ui_dropdown *dd)
{
    size_t n = ui_dropdown_count(dd);
    if (!n) return;

    ui_menu_begin_anchored(dd, dd->w.r, dd->w.w, true);
    for (size_t i = 0; i < n; ++i) {
        struct ui_dropdown_item it = ui_dropdown_at(dd, i);
        assert(it.id != 0);
        ui_menu_add(it.id, (struct ui_menu_item_opts) {
            .text = it.text,
            .icon = it.icon,
            .disabled = it.disabled,
            .checked = (it.id == dd->selected),
        });
    }
    ui_context_menu_open();
}


// -----------------------------------------------------------------------------
// dropdown
// -----------------------------------------------------------------------------

struct ui_dropdown ui_dropdown_new(struct ui_dropdown_opts opts)
{
    const struct ui_dropdown_style *s = opts.style ? opts.style : &ui_st.dropdown;
    assert(s);
    assert(opts.items || !opts.len);

    struct ui_dropdown dd = {
        .s = s,
        .items = opts.items,
        .len = opts.len,
        .selected = opts.selected,
        .placeholder = opts.placeholder,
    };

    dd.w = make_ui_widget(ui_dropdown_intrinsic(&dd));
    dd.w.tabbable = true;
    dd.w.ops = &ui_dropdown_ops;
    dd.w.id = opts.id;
    dd.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return dd;
}

void ui_dropdown_free(struct ui_dropdown *dd)
{
    if (!dd) return;
    if (ui_menu_is_open(dd)) ui_menu_close_popup();

    for (size_t i = 0; i < dd->dyn.cap; ++i)
        strbuf_free(&dd->dyn.v[i].text);
    arr_free(&dd->dyn);
    ui_widget_free(&dd->w);
    *dd = (struct ui_dropdown) {0};
}

void ui_dropdown_clear(struct ui_dropdown *dd)
{
    assert(dd);
    if (ui_menu_is_open(dd)) ui_menu_close_popup();

    dd->items = nullptr;
    dd->len = 0;
    for (size_t i = 0; i < dd->dyn.len; ++i)
        strbuf_clear(&dd->dyn.v[i].text);
    arr_clear(&dd->dyn);
    dd->selected = 0;
    dd->w.size = ui_dropdown_intrinsic(dd);
    ui_widget_dirty(dd);
}

void ui_dropdown_add(struct ui_dropdown *dd, struct ui_dropdown_item item)
{
    assert(dd && item.id != 0);

    if (dd->items) {
        const struct ui_dropdown_item *prev = dd->items;
        size_t prev_len = dd->len;
        dd->items = nullptr;
        dd->len = 0;
        for (size_t i = 0; i < prev_len; ++i)
            ui_dropdown_push_dyn(dd, prev[i]);
    }

    ui_dropdown_push_dyn(dd, item);
    dd->w.size = ui_dropdown_intrinsic(dd);
    ui_widget_dirty(dd);
}

uint64_t ui_dropdown_selected(const struct ui_dropdown *dd)
{
    assert(dd);
    return dd->selected;
}

bool ui_dropdown_select(struct ui_dropdown *dd, uint64_t id)
{
    assert(dd);
    if (ui_dropdown_find(dd, id) == SIZE_MAX) {
        dd->selected = 0;
        return false;
    }
    dd->selected = id;
    return true;
}

bool ui_dropdown_event(struct ui_dropdown *dd)
{
    assert(dd);

    uint64_t picked = ui_context_menu_poll(dd);
    if (picked) {
        bool changed = (dd->selected != picked);
        dd->selected = picked;
        return changed;
    }

    if (!ui_widget_active(dd)) {
        if (ui_menu_is_open(dd)) ui_menu_close_popup();
        return false;
    }

    bool open_req = ui_widget_activate_event(&dd->w);
    if (ui_focus_element() == &dd->w && ev_key_press(ev_key_down, ev_mods_nil))
        open_req = true;

    if (open_req) {
        if (ui_menu_is_open(dd)) ui_menu_close_popup();
        else ui_dropdown_open_menu(dd);
    }

    return false;
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

void ui_dropdown_render(struct ui_dropdown *dd)
{
    assert(dd);
    if (!dd->w.visible || dd->w.w <= 0 || dd->w.h <= 0) return;

    const struct ui_dropdown_style *s = dd->s;
    bool open = ui_menu_is_open(dd);
    bool hover = ui_widget_hover(dd);

    auto st = &s->idle;
    if (dd->w.disabled) st = &s->disabled;
    else if (open || dd->w.pressed) st = &s->open;
    else if (hover) st = &s->hover;

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    render_rect(layer_bg, dd->w.r, (struct render_rect_opts) {
        .fill = st->bg,
        .stroke = st->border,
        .stroke_width = 1.0f,
        .radius = s->radius,
    });

    unit x = dd->w.x + s->pad.w;
    unit right_edge = dd->w.x + dd->w.w - s->pad.w;
    struct rect chev_r = make_rect(
            right_edge - s->icon_px, dd->w.y + (dd->w.h - s->icon_px) / 2,
            s->icon_px, s->icon_px);
    if (chev_r.x >= x) {
        render_icon(layer_fg, icon_chevron_down, chev_r,
                (struct render_icon_opts) { .tint = st->chevron });
    }

    size_t sel_ix = ui_dropdown_find(dd, dd->selected);
    const char *label = dd->placeholder;
    enum icon_id icon = icon_nil;
    struct rgba text_fg = dd->w.disabled ? st->fg : s->placeholder;
    if (sel_ix != SIZE_MAX) {
        struct ui_dropdown_item it = ui_dropdown_at(dd, sel_ix);
        label = it.text;
        icon = it.icon;
        text_fg = st->fg;
    }

    if (icon_valid(icon)) {
        struct rect icon_r = make_rect(
                x, dd->w.y + (dd->w.h - s->icon_px) / 2, s->icon_px, s->icon_px);
        render_icon(layer_fg, icon, icon_r, (struct render_icon_opts) { .tint = text_fg });
        x += s->icon_px + s->gap;
    }

    unit avail_w = (chev_r.x - s->gap) - x;
    if (label && label[0] != '\0' && avail_w > 0) {
        unit line_h = font_metrics(s->font).line_h;
        unit ty = dd->w.y + (dd->w.h - line_h) / 2;
        render_clip_push(make_rect(x, dd->w.y, avail_w, dd->w.h));
        render_text(layer_fg, s->font, make_pos(x, ty), make_str_cstr(label),
                (struct render_text_opts) { .fg = text_fg });
        render_clip_pop();
    }

    if (!open) ui_widget_render_focus(layer_fg, dd, s->radius);
    render_layer_pop();
}
