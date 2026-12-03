/* ui_tabs.c
   Rémi Attab (remi.attab@gmail.com), 04 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_tabs_style_default(struct ui_style *s)
{
    s->tabs = (struct ui_tabs_style) {
        .margin = 4,
        .pad = s->pad.box,

        .font = s->font.base,
        .bold = s->font.bold,

        .fg = s->rgba.fg,
        .line = s->rgba.box.border,
        .hover = rgba_gray(0x33),
        .pressed = rgba_gray(0x22),
    };
}



// -----------------------------------------------------------------------------
// tabs
// -----------------------------------------------------------------------------

static unit ui_tabs_close_w(const struct ui_tabs *ui)
{
    return font_measure(ui->s.font, str_lit("x")).w;
}

static unit ui_tabs_close_slot_w(const struct ui_tabs *ui)
{
    return ui->close.show
        ? font_metrics(ui->s.font).space_w + ui_tabs_close_w(ui)
        : 0;
}

struct ui_tabs ui_tabs_new(size_t chars, bool close)
{
    const struct ui_tabs_style *s = &ui_st.tabs;

    unit line_h = locus_max(
            font_metrics(s->font).line_h,
            font_metrics(s->bold).line_h);
    return (struct ui_tabs) {
        .w = make_ui_widget(make_dim(
                        ui_layout_inf,
                        line_h + (s->pad.h * 2) + s->margin)),
        .s = *s,

        .chars = chars,
        .update = true,
        .close = { .show = close },
    };
}

void ui_tabs_free(struct ui_tabs *ui)
{
    ui_focus_unregister(&ui->w);

    for (size_t i = 0; i < ui->list.cap; ++i)
        strbuf_free(&ui->list.v[i].str);

    arr_free(&ui->list);
    *ui = (struct ui_tabs) {0};
}


void ui_tabs_deselect(struct ui_tabs *ui)
{
    ui->select.user = 0;
    ui->select.update = false;
}

void ui_tabs_select(struct ui_tabs *ui, uint64_t user)
{
    if (ui->select.user == user) return;

    ui->select.user = user;
    ui->select.update = true;
}

uint64_t ui_tabs_selected(struct ui_tabs *ui)
{
    return ui->select.user;
}

uint64_t ui_tabs_closed(struct ui_tabs *ui)
{
    return locus_xchg(&ui->close.user, 0UL);
}

void ui_tabs_clear(struct ui_tabs *ui)
{
    for (size_t i = 0; i < ui->list.len; ++i)
        strbuf_clear(&ui->list.v[i].str);
    arr_clear(&ui->list);
    ui->first = 0;
    ui->left.show = false;
    ui->right.show = false;
    ui->select.update = false;
    ui->update = true;
}

struct strbuf *ui_tabs_add_s(struct ui_tabs *ui, uint64_t user, struct rgba fg)
{
    assert(user);
    ui->update = true;

    struct ui_tab *tab = arr_add(&ui->list);
    tab->fg = fg;
    tab->user = user;

    if (!tab->str.cap && ui->chars)
        strbuf_reserve(&tab->str, ui->chars + 1);
    strbuf_clear(&tab->str);
    return &tab->str;
}

struct strbuf *ui_tabs_add(struct ui_tabs *ui, uint64_t user)
{
    return ui_tabs_add_s(ui, user, ui->s.fg);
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
    unit w = locus_max(ui->w.w, 0);

    {
        unit arrow_glyph_w = locus_max(
                font_measure(ui->s.font, str_lit("<")).w,
                font_measure(ui->s.font, str_lit(">")).w);
        unit arrow_w = (ui->s.pad.w * 2) + arrow_glyph_w;
        ui->left.w = locus_min(arrow_w, w);
        ui->left.x = x;
        ui->right.w = locus_min(arrow_w, w - ui->left.w);
        ui->right.x = x + w - ui->right.w;

        x += ui->left.w;
        w -= ui->left.w + ui->right.w;
    }

    if (!ui->list.len) {
        ui->first = 0;
        ui->left.show = false;
        ui->right.show = false;
        ui->select.update = false;
        ui->update = false;
        return;
    }

    ui->first = locus_min(ui->first, ui->list.len - 1);

    {
        unit close_slot_w = ui_tabs_close_slot_w(ui);
        unit sum = 0;
        for (size_t i = 0; i < ui->list.len; ++i) {
            struct ui_tab *tab = &ui->list.v[i];
            struct str title = strbuf_str(&tab->str);
            unit text_w = locus_max(
                    font_measure(ui->s.font, title).w,
                    font_measure(ui->s.bold, title).w);
            tab->w = text_w + close_slot_w + (ui->s.pad.w * 2);
            sum += tab->w;
        }

        if (sum < w) ui->first = 0;
    }

    if (ui->select.update) {
        size_t ix = 0;
        while (ix < ui->list.len && ui->list.v[ix].user != ui->select.user) ++ix;
        assert(ui->select.user);
        assert(ix < ui->list.len);

        size_t target = ix;
        unit sum = 0;
        ui->first = locus_min(ui->first, ix);
        for (; ix > ui->first; --ix) {
            struct ui_tab *tab = &ui->list.v[ix];
            if (sum + tab->w > w) break;
            sum += tab->w;
        }
        ui->first = (sum + ui->list.v[ix].w > w && ix < target) ? ix + 1 : ix;
        ui->select.update = false;
    }

    {
        unit sum = 0;
        for (size_t i = ui->first; i < ui->list.len; ++i) {
            struct ui_tab *tab = &ui->list.v[i];
            if (sum + tab->w > w) break;
            sum += tab->w;
        }

        for (; ui->first; --ui->first) {
            struct ui_tab *prev = &ui->list.v[ui->first - 1];
            if (sum + prev->w > w) break;
            sum += prev->w;
        }

    }

    ui->left.show = ui->first > 0;
    ui->right.show = false;

    for (size_t i = 0; i < ui->list.len; ++i) {
        struct ui_tab *tab = &ui->list.v[i];

        tab->hidden =
            i < ui->first ||
            ui->right.show ||
            (ui->right.show = tab->w > w);
        if (tab->hidden) continue;

        tab->x = x;
        x += tab->w;
        w -= tab->w;
    }

    ui->update = false;
}

enum ui_tabs_ev ui_tabs_event(struct ui_tabs *ui)
{
    if (!ui_widget_active(ui)) return ui_tabs_ev_nil;
    enum ui_tabs_ev ret = ui_tabs_ev_nil;
    unit close_w = ui_tabs_close_w(ui);

    for (auto ev = ev_next_button(nullptr); ev; ev = ev_next_button(ev)) {
        if (ev->button != ev_button_left) continue;
        if (ev->state != ev_state_up) continue;

        if (ui_widget_hover(ui))
            ev_consume_button(ev);

        if (!ui->list.len) continue;

        struct rect rect = {
            .x = 0, .y = ui->w.y,
            .w = 0, .h = ui->w.h,
        };

        rect.x = ui->left.x; rect.w = ui->left.w;
        if (ui->left.show && ev_mouse_in(rect)) {
            assert(ui->first > 0);
            ui->first--;
            if (!ui->first) ui->left.show = false;
            ui->update = true;
            continue;
        }

        rect.x = ui->right.x; rect.w = ui->right.w;
        if (ui->right.show && ev_mouse_in(rect)) {
            ui->first++;
            ui->update = true;
            continue;
        }

        for (size_t i = ui->first; i < ui->list.len; ++i) {
            struct ui_tab *tab = &ui->list.v[i];
            if (tab->hidden) continue;

            rect.x = tab->x; rect.w = tab->w;
            if (!ev_mouse_in(rect)) continue;

            rect.w = close_w;
            rect.x = (tab->x + tab->w) - (ui->s.pad.w + rect.w);
            if (!ui->close.show || !ev_mouse_in(rect)) {
                ui->select.user = tab->user;
                ret = ui_tabs_ev_select;
                break;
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

            ret = ui_tabs_ev_close;
            ui->update = true;
            break;
        }
    }

    return ret;
}

void ui_tabs_render(struct ui_tabs *ui, struct ui_layout *layout)
{
    if (!ui->w.visible) return;
    ui_layout_add(layout, &ui->w);
    ui_tabs_update(ui);

    unit close_w = ui_tabs_close_w(ui);
    const unit h = locus_max(ui->w.h - ui->s.margin, 0);
    const unit y0 = ui->w.y;
    const unit y1 = y0 + locus_max(h - 1, (unit) 0);

    constexpr render_layer layer_bg = 0;
    constexpr render_layer layer_border = 1;
    constexpr render_layer layer_fg = 2;
    constexpr render_layer layer_len = 3;
    const render_layer l = render_layer_push(layer_len);
    const bool hover = ui_widget_hover(ui);

    { // left
        struct rect rect = { .x = ui->left.x, .y = y0, .w = ui->left.w, .h = h };

        if (ui->left.show) {
            if (hover && ev_mouse_in(rect)) {
                struct rgba bg = ev_button_down(ev_button_left) ?
                    ui->s.pressed : ui->s.hover;
                render_rect(l + layer_bg, rect, (struct render_rect_opts) { .fill = bg });
            }

            render_clip_push(rect);
            struct pos pos = { rect.x + ui->s.pad.w, rect.y + ui->s.pad.h };
            render_text(l + layer_fg, ui->s.font, pos, str_lit("<"),
                    (struct render_text_opts) { .fg = ui->s.fg });
            render_clip_pop();
        }

        if (h > 0) {
            render_rect(l + layer_border,
                    make_rect(ui->left.x, y1, ui->left.w, 1),
                    (struct render_rect_opts) { .fill = ui->s.line });
        }
    }


    unit x_last = ui->left.x + ui->left.w;

    for (size_t i = ui->first; i < ui->list.len; ++i) {
        struct ui_tab *tab = &ui->list.v[i];
        if (tab->hidden) break;

        struct rect rect = { .x = tab->x, .y = y0, .w = tab->w, .h = h };
        if (hover && ev_mouse_in(rect)) {
            struct rgba bg = ev_button_down(ev_button_left) ?
                ui->s.pressed : ui->s.hover;
            render_rect(l + layer_bg, rect, (struct render_rect_opts) { .fill = bg });
        }

        struct font_spec font = tab->user == ui->select.user ?
            ui->s.bold : ui->s.font;

        render_clip_push(rect);
        struct pos pos = { .x = rect.x + ui->s.pad.w, .y = rect.y + ui->s.pad.h };
        if (tab->str.len) {
            render_text(l + layer_fg, font, pos, strbuf_str(&tab->str),
                    (struct render_text_opts) { .fg = tab->fg });
        }

        if (ui->close.show) {
            pos.x = (rect.x + rect.w) - (ui->s.pad.w + close_w);
            render_text(l + layer_fg, ui->s.font, pos, str_lit("x"),
                    (struct render_text_opts) { .fg = ui->s.fg });
        }
        render_clip_pop();

        const unit x0 = tab->x;
        const unit x1 = x0 + tab->w;
        x_last = x1;

        if (tab->user != ui->select.user) {
            render_rect(l + layer_border, rect, (struct render_rect_opts) {
                .stroke = ui->s.line,
                .stroke_width = 1.0f,
            });
            continue;
        }

        if (tab->w > 0 && h > 0) {
            const struct render_rect_opts rect_opts = { .fill = ui->s.line };
            render_rect(l + layer_border, make_rect(x0, y0, 1, h), rect_opts);
            render_rect(l + layer_border, make_rect(x0, y0, tab->w, 1), rect_opts);
            render_rect(l + layer_border, make_rect(x1 - 1, y0, 1, h), rect_opts);
        }
    }

    { // right
        struct rect rect = { .x = ui->right.x, .y = y0, .w = ui->right.w, .h = h };
        if (ui->right.show) {
            if (hover && ev_mouse_in(rect)) {
                struct rgba bg = ev_button_down(ev_button_left) ?
                    ui->s.pressed : ui->s.hover;
                render_rect(l + layer_bg, rect, (struct render_rect_opts) { .fill = bg });
            }

            render_clip_push(rect);
            struct pos pos = { .x = rect.x + ui->s.pad.w, .y = rect.y + ui->s.pad.h };
            render_text(l + layer_fg, ui->s.font, pos, str_lit(">"),
                    (struct render_text_opts) { .fg = ui->s.fg });
            render_clip_pop();
        }

        const unit x1 = ui->w.x + ui->w.w;
        x_last = locus_min(x_last, x1);
        if (h > 0) {
            render_rect(l + layer_border,
                    make_rect(x_last, y1, x1 - x_last, 1),
                    (struct render_rect_opts) { .fill = ui->s.line });
        }
    }
    ui_widget_render_focus(l + layer_fg, ui);

    render_layer_pop();
}
