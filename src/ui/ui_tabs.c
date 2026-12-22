/* ui_tabs.c
   Rémi Attab (remi.attab@gmail.com), 04 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static unit ui_tabs_close_sz(const struct ui_tabs *ui)
{
    return locus_min(ui_icon_sm, locus_max(ui->s->height - 4, (unit) 0));
}

static unit ui_tabs_close_slot_w(const struct ui_tabs *ui)
{
    return ui->close.show ? ui_gap_md + ui_tabs_close_sz(ui) : 0;
}

static struct rect ui_tabs_close_rect(const struct ui_tabs *ui, const struct ui_tab *tab)
{
    unit sz = ui_tabs_close_sz(ui);
    unit x = (tab->x + tab->w) - (ui->s->pad.w + sz);
    unit y = ui->w.y + (ui->w.h - sz) / 2;
    return make_rect(x, y, sz, sz);
}

static unit ui_tabs_tab_width(const struct ui_tabs *ui, const struct ui_tab *tab)
{
    struct str title = strbuf_str(&tab->str);
    unit text_w = locus_max(
            font_measure(ui->s->font, title).w,
            font_measure(ui->s->bold, title).w);
    return text_w + ui_tabs_close_slot_w(ui) + (ui->s->pad.w * 2);
}

static struct dim ui_tabs_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_tabs *ui = (const struct ui_tabs *) w;
    unit sum = 0;
    for (size_t i = 0; i < ui->list.len; ++i)
        sum += ui_tabs_tab_width(ui, &ui->list.v[i]);
    return make_dim(sum, ui->s->height);
}

static void ui_tabs_op_render(struct ui_widget *w)
{
    ui_tabs_render((struct ui_tabs *) w);
}

static void ui_tabs_op_free(struct ui_widget *w)
{
    ui_tabs_free((struct ui_tabs *) w);
}

static const struct ui_widget_ops ui_tabs_ops = {
    .measure = ui_tabs_op_measure,
    .render = ui_tabs_op_render,
    .free = ui_tabs_op_free,
};


// -----------------------------------------------------------------------------
// tabs
// -----------------------------------------------------------------------------

struct ui_tabs ui_tabs_new(struct ui_tabs_opts opts)
{
    const struct ui_tabs_style *s = opts.style ? opts.style : &ui_st.tabs;
    assert(s);

    struct ui_tabs ui = {
        .w = make_ui_widget(make_dim(0, s->height)),
        .s = s,
        .update = true,
        .close = { .show = opts.closable },
    };
    ui.w.tabbable = true;
    ui.w.nav_keys = true;
    ui.w.ops = &ui_tabs_ops;
    ui.w.id = opts.id;
    ui.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return ui;
}

void ui_tabs_free(struct ui_tabs *ui)
{
    if (!ui) return;
    ui_widget_free(&ui->w);

    for (size_t i = 0; i < ui->list.cap; ++i)
        strbuf_free(&ui->list.v[i].str);

    arr_free(&ui->list);
    *ui = (struct ui_tabs) {0};
}

void ui_tabs_deselect(struct ui_tabs *ui)
{
    assert(ui);
    ui->select.user = 0;
    ui->select.update = false;
}

void ui_tabs_select(struct ui_tabs *ui, uint64_t user)
{
    assert(ui);
    if (ui->select.user == user) return;

    ui->select.user = user;
    ui->select.update = true;
}

uint64_t ui_tabs_selected(const struct ui_tabs *ui)
{
    assert(ui);
    return ui->select.user;
}

uint64_t ui_tabs_closed(struct ui_tabs *ui)
{
    assert(ui);
    return locus_xchg(&ui->close.user, 0UL);
}

struct rect ui_tabs_tab_rect(const struct ui_tabs *ui, uint64_t user)
{
    assert(ui);
    if (!ui_widget_is_visible(ui) || !user) return rect_nil();

    for (size_t i = 0; i < ui->list.len; ++i) {
        const struct ui_tab *tab = &ui->list.v[i];
        if (tab->user == user && !tab->hidden)
            return make_rect(tab->x, ui->w.y, tab->w, ui->w.h);
    }
    return rect_nil();
}

void ui_tabs_clear(struct ui_tabs *ui)
{
    assert(ui);
    for (size_t i = 0; i < ui->list.len; ++i)
        strbuf_clear(&ui->list.v[i].str);
    arr_clear(&ui->list);
    ui->first = 0;
    ui->left.show = false;
    ui->right.show = false;
    ui->select.update = false;
    ui->update = true;
    ui_widget_dirty(ui);
}

struct strbuf *ui_tabs_add_s(struct ui_tabs *ui, uint64_t user, struct rgba fg)
{
    assert(ui && user);
    ui->update = true;
    ui_widget_dirty(ui);

    struct ui_tab *tab = arr_add(&ui->list);
    tab->fg = fg;
    tab->user = user;
    strbuf_clear(&tab->str);
    return &tab->str;
}

struct strbuf *ui_tabs_add(struct ui_tabs *ui, uint64_t user)
{
    return ui_tabs_add_s(ui, user, rgba_nil());
}

static size_t ui_tabs_find_user(const struct ui_tabs *ui, uint64_t user)
{
    if (!user) return SIZE_MAX;
    for (size_t i = 0; i < ui->list.len; ++i) {
        if (ui->list.v[i].user == user) return i;
    }
    return SIZE_MAX;
}

static void ui_tabs_scroll_to_selected(struct ui_tabs *ui, unit nav_w)
{
    if (!ui->select.update || !ui->select.user) return;
    size_t ix = ui_tabs_find_user(ui, ui->select.user);
    if (ix == SIZE_MAX) return;

    size_t target = ix;
    unit fit = 0;
    ui->first = locus_min(ui->first, ix);
    for (; ix > ui->first; --ix) {
        unit w = ui->list.v[ix].w;
        if (fit + w > nav_w) break;
        fit += w;
    }
    ui->first = (fit + ui->list.v[ix].w > nav_w && ix < target) ? ix + 1 : ix;
}

static void ui_tabs_fit_first(struct ui_tabs *ui, unit total_w, unit sum)
{
    if (sum <= total_w) {
        ui->first = 0;
        return;
    }

    unit nav_w = locus_max(total_w - (ui->left.w + ui->right.w), (unit) 0);
    ui_tabs_scroll_to_selected(ui, nav_w);

    unit vis_sum = 0;
    for (size_t i = ui->first; i < ui->list.len; ++i) {
        if (vis_sum + ui->list.v[i].w > nav_w) break;
        vis_sum += ui->list.v[i].w;
    }
    for (; ui->first; --ui->first) {
        struct ui_tab *prev = &ui->list.v[ui->first - 1];
        if (vis_sum + prev->w > nav_w) break;
        vis_sum += prev->w;
    }
}

static void ui_tabs_layout_visible(struct ui_tabs *ui, unit x, unit total_w)
{
    unit inner_w = total_w;
    ui->left.show = ui->first > 0;
    if (ui->left.show) {
        x += ui->left.w;
        inner_w = locus_max(inner_w - ui->left.w, (unit) 0);
    }

    unit tail_sum = 0;
    for (size_t i = ui->first; i < ui->list.len; ++i)
        tail_sum += ui->list.v[i].w;
    if (ui->first + 1 < ui->list.len && tail_sum > inner_w)
        inner_w = locus_max(inner_w - ui->right.w, (unit) 0);

    ui->right.show = false;
    for (size_t i = 0; i < ui->list.len; ++i) {
        struct ui_tab *tab = &ui->list.v[i];
        if (i < ui->first || ui->right.show) {
            tab->hidden = true;
            continue;
        }
        if (i > ui->first && tab->w > inner_w) {
            ui->right.show = true;
            tab->hidden = true;
            continue;
        }
        if (inner_w <= 0) {
            ui->right.show = (i + 1 < ui->list.len);
            tab->hidden = true;
            continue;
        }

        tab->hidden = false;
        tab->x = x;
        if (tab->w > inner_w) {
            tab->w = inner_w;
            ui->right.show = (i + 1 < ui->list.len);
        }
        x += tab->w;
        inner_w -= tab->w;
    }
}

static void ui_tabs_update(struct ui_tabs *ui)
{
    if (ui->w.x != ui->last.x || ui->w.w != ui->last.w) {
        ui->update = true;
        ui->last.x = ui->w.x;
        ui->last.w = ui->w.w;
    }
    if (!ui->update && !ui->select.update) return;

    unit x = ui->w.x;
    unit total_w = locus_max(ui->w.w, (unit) 0);
    unit arrow_w = locus_max(ui->s->height, (unit) 20);
    ui->left.x = x;
    ui->left.w = locus_min(arrow_w, total_w);
    ui->right.w = locus_min(arrow_w, total_w - ui->left.w);
    ui->right.x = x + total_w - ui->right.w;

    if (!ui->list.len) {
        ui->first = 0;
        ui->left.show = false;
        ui->right.show = false;
        ui->select.update = false;
        ui->update = false;
        return;
    }

    ui->first = locus_min(ui->first, ui->list.len - 1);

    unit sum = 0;
    for (size_t i = 0; i < ui->list.len; ++i) {
        ui->list.v[i].w = ui_tabs_tab_width(ui, &ui->list.v[i]);
        sum += ui->list.v[i].w;
    }

    ui_tabs_fit_first(ui, total_w, sum);
    ui->select.update = false;
    ui_tabs_layout_visible(ui, x, total_w);
    ui->update = false;
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static enum ui_tabs_ev ui_tabs_handle_click(struct ui_tabs *ui, struct pos cursor)
{
    if (!ui->list.len) return ui_tabs_ev_nil;

    struct rect lrect = make_rect(ui->left.x, ui->w.y, ui->left.w, ui->w.h);
    if (ui->left.show && rect_contains(lrect, cursor)) {
        assert(ui->first > 0);
        ui->first--;
        if (!ui->first) ui->left.show = false;
        ui->update = true;
        return ui_tabs_ev_nil;
    }

    struct rect rrect = make_rect(ui->right.x, ui->w.y, ui->right.w, ui->w.h);
    if (ui->right.show && rect_contains(rrect, cursor)) {
        if (ui->first + 1 < ui->list.len) ui->first++;
        if (ui->first + 1 >= ui->list.len) ui->right.show = false;
        ui->update = true;
        return ui_tabs_ev_nil;
    }

    for (size_t i = ui->first; i < ui->list.len; ++i) {
        struct ui_tab *tab = &ui->list.v[i];
        if (tab->hidden) continue;

        struct rect rect = make_rect(tab->x, ui->w.y, tab->w, ui->w.h);
        if (!rect_contains(rect, cursor)) continue;

        struct rect close_r = ui_tabs_close_rect(ui, tab);
        if (!ui->close.show || !rect_contains(close_r, cursor)) {
            ui->select.user = tab->user;
            return ui_tabs_ev_select;
        }

        ui->close.user = tab->user;
        struct ui_tab swap = *tab;
        memmove(tab, tab + 1, (ui->list.len - (i + 1)) * sizeof(*tab));
        ui->list.v[ui->list.len - 1] = swap;
        ui->list.len--;

        if (ui->close.user == ui->select.user) {
            if (i < ui->list.len) ui->select.user = tab->user;
            else if (i > 0) ui->select.user = (tab - 1)->user;
            else ui->select.user = 0;
        }

        if (!ui->list.len) {
            ui->first = 0;
            ui->left.show = false;
            ui->right.show = false;
        }
        else if (ui->first >= ui->list.len) {
            ui->first = ui->list.len - 1;
            if (!ui->first) ui->left.show = false;
        }

        ui->update = true;
        ui_widget_dirty(ui);
        return ui_tabs_ev_close;
    }

    return ui_tabs_ev_nil;
}

static enum ui_tabs_ev ui_tabs_handle_keys(struct ui_tabs *ui)
{
    if (ui_focus_element() != ui || !ui->list.len) return ui_tabs_ev_nil;

    enum ui_tabs_ev ret = ui_tabs_ev_nil;
    size_t cur = ui_tabs_find_user(ui, ui->select.user);

    if (ev_key_press(ev_key_left, ev_mods_nil)) {
        size_t next = (cur == SIZE_MAX || cur == 0) ? ui->list.len - 1 : cur - 1;
        ui_tabs_select(ui, ui->list.v[next].user);
        ret = ui_tabs_ev_select;
    }
    else if (ev_key_press(ev_key_right, ev_mods_nil)) {
        size_t next = (cur == SIZE_MAX || cur + 1 >= ui->list.len) ? 0 : cur + 1;
        ui_tabs_select(ui, ui->list.v[next].user);
        ret = ui_tabs_ev_select;
    }

    return ret;
}

enum ui_tabs_ev ui_tabs_event(struct ui_tabs *ui)
{
    assert(ui);
    if (!ui_widget_active(ui)) return ui_tabs_ev_nil;
    ui_tabs_update(ui);

    enum ui_tabs_ev ret = ui_tabs_ev_nil;
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (!ui_widget_hover(ui)) continue;
            ui_capture_set(&ui->w, ev_button_left);
            ev_consume_button(ev);
        }
        else if (ev->state == ev_state_up && ui_capture_is(&ui->w)) {
            bool hit = ev_mouse_in(ui_widget_visible_rect(&ui->w));
            ui_capture_release(&ui->w);
            ev_consume_button(ev);
            if (hit) ret = ui_tabs_handle_click(ui, ev_mouse_pos());
        }
    }

    enum ui_tabs_ev kret = ui_tabs_handle_keys(ui);
    return kret != ui_tabs_ev_nil ? kret : ret;
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_tabs_render_nav(
        const struct ui_tabs *ui,
        render_layer l,
        struct rect rect,
        enum icon_id icon,
        bool hover,
        bool down)
{
    if (hover) {
        struct rgba bg = down ? ui->s->pressed : ui->s->hover;
        render_rect(l, rect, (struct render_rect_opts) { .fill = bg });
    }

    unit icon_sz = ui_widget_row_icon_px(rect.h);
    ui_widget_render_icon(
            l + 2, icon, icon_style_outline, rect,
            rect.x + (rect.w - icon_sz) / 2, icon_sz,
            hover ? ui->s->fg.active : ui->s->fg.base);
}

static void ui_tabs_render_tab(
        const struct ui_tabs *ui,
        render_layer l,
        const struct ui_tab *tab,
        bool hover,
        bool down)
{
    struct rect rect = make_rect(tab->x, ui->w.y, tab->w, ui->w.h);
    bool selected = (tab->user == ui->select.user);
    bool tab_hover = hover && ev_mouse_in(rect);

    if (tab_hover) {
        struct rgba bg = down ? ui->s->pressed : ui->s->hover;
        render_rect(l, rect, (struct render_rect_opts) { .fill = bg });
    }

    struct font_spec font = selected ? ui->s->bold : ui->s->font;
    struct rgba fg = selected
        ? ui->s->fg.active
        : (!rgba_is_nil(tab->fg) ? tab->fg : (tab_hover ? ui->s->fg.active : ui->s->fg.base));

    if (tab->str.len) {
        unit avail_w = locus_max(
                rect.w - (ui->s->pad.w * 2) - ui_tabs_close_slot_w(ui), (unit) 0);
        ui_widget_render_text_clipped(
                l + 2, font, make_rect(rect.x + ui->s->pad.w, rect.y, avail_w, rect.h),
                strbuf_str(&tab->str), fg);
    }

    if (ui->close.show) {
        struct rect close_r = ui_tabs_close_rect(ui, tab);
        if (close_r.x >= rect.x) {
            bool close_hover = tab_hover && ev_mouse_in(close_r);
            ui_widget_render_icon(
                    l + 2, icon_close, icon_style_outline, rect,
                    close_r.x, close_r.w,
                    close_hover ? ui->s->fg.active : ui->s->fg.base);
        }
    }

    if (selected && rect.h >= 2) {
        render_rect(l + 1,
                make_rect(rect.x, rect.y + rect.h - 2, rect.w, 2),
                (struct render_rect_opts) { .fill = ui->s->accent });
    }
}

void ui_tabs_render(struct ui_tabs *ui)
{
    assert(ui);
    if (ui->w.w <= 0 || ui->w.h <= 0) return;

    ui_tabs_update(ui);

    constexpr render_layer layer_bg = 0;
    constexpr render_layer layer_border = 1;
    constexpr render_layer layer_fg = 2;
    constexpr render_layer layer_len = 3;
    const render_layer l = render_layer_push(layer_len);

    const bool hover = ui_widget_hover(ui);
    const bool down = ui_capture_is(&ui->w) && hover;

    render_rect(l + layer_bg, ui->w.r, (struct render_rect_opts) { .fill = ui->s->bg });
    render_rect(l + layer_border,
            make_rect(ui->w.x, ui->w.y + ui->w.h - 1, ui->w.w, 1),
            (struct render_rect_opts) { .fill = ui->s->border });

    if (ui->left.show) {
        struct rect r = make_rect(ui->left.x, ui->w.y, ui->left.w, ui->w.h);
        ui_tabs_render_nav(ui, l, r, icon_chevron_left, hover && ev_mouse_in(r), down);
    }

    for (size_t i = ui->first; i < ui->list.len; ++i) {
        const struct ui_tab *tab = &ui->list.v[i];
        if (tab->hidden) break;
        ui_tabs_render_tab(ui, l, tab, hover, down);
    }

    if (ui->right.show) {
        struct rect r = make_rect(ui->right.x, ui->w.y, ui->right.w, ui->w.h);
        ui_tabs_render_nav(ui, l, r, icon_chevron_right, hover && ev_mouse_in(r), down);
    }

    ui_widget_render_focus(l + layer_fg, ui, 0.0f);
    render_layer_pop();
}
