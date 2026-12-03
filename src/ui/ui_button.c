/* ui_button.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_button_style_default(struct ui_style *s)
{
    unit line_h = font_metrics(s->font.base).line_h;
    s->button.base = (struct ui_button_style) {
        .idle = {
            .font = s->font.base,
            .fg = s->rgba.fg,
            .bg = rgba_gray(0x22)
        },
        .hover = {
            .font = s->font.base,
            .fg = s->rgba.fg,
            .bg = rgba_gray(0x33)
        },
        .pressed = {
            .font = s->font.base,
            .fg = s->rgba.fg,
            .bg = rgba_gray(0x11)
        },
        .disabled = {
            .font = s->font.base,
            .fg = s->rgba.disabled,
            .bg = rgba_gray(0x22)
        },

        .height = line_h + (s->pad.box.h * 2),
        .margin = s->pad.box,
        .align = ui_align_left,
    };

    s->button.line = s->button.base;
    s->button.line.margin.h = 0;
    s->button.line.height = line_h;

    s->button.list.close = s->button.base;
    s->button.list.close.idle.bg = s->rgba.bg;

    s->button.list.open = s->button.base;
    s->button.list.open.idle.font = s->font.bold;
    s->button.list.open.hover.font = s->font.bold;
    s->button.list.open.pressed.font = s->font.bold;
    s->button.list.open.disabled.font = s->font.bold;
}


// -----------------------------------------------------------------------------
// button
// -----------------------------------------------------------------------------

struct ui_button ui_button_new_s(const struct ui_button_style *s, struct ui_str str)
{
    struct dim d = ui_str_dim(&str, s->idle.font);
    d.w += s->margin.w * 2;
    d.h = locus_max(d.h + (s->margin.h * 2), (unit) s->height);

    return (struct ui_button) {
        .w = make_ui_widget(d),
        .s = *s,
        .str = str,
    };
}

struct ui_button ui_button_new(struct ui_str str)
{
    return ui_button_new_s(&ui_st.button.base, str);
}

void ui_button_free(struct ui_button *button)
{
    ui_focus_unregister(&button->w);
    ui_str_free(&button->str);
    *button = (struct ui_button) {0};
}

bool ui_button_event(struct ui_button *button)
{
    bool ret = false;
    if (!ui_widget_active(button)) return ret;

    for (auto ev = ev_next_button(nullptr); ev; ev = ev_next_button(ev)) {
        if (ev->button != ev_button_left) continue;
        if (!ui_widget_hover(button)) continue;

        if (ev->state == ev_state_up) {
            ev_consume_button(ev);
            ret = true;
        }
    }

    if (ui_focus_element() == button) {
        for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev)) {
            if (ev->state != ev_state_down) continue;
            if (ev->c != ev_key_return && ev->c != ev_key_space) continue;

            ev_consume_key(ev);
            ret = true;
        }
    }

    return ret;
}

void ui_button_render(struct ui_button *button, struct ui_layout *layout)
{
    if (!button->w.visible) return;
    ui_layout_add(layout, &button->w);

    struct font_spec font = {0};
    struct rgba fg = {0}, bg = {0};

    bool in = ui_widget_hover(button);
    bool down = ev_button_down(ev_button_left);

    if (button->w.disabled) {
        font = button->s.disabled.font;
        fg = button->s.disabled.fg;
        bg = button->s.disabled.bg;
    }
    else if (in && down) {
        font = button->s.pressed.font;
        fg = button->s.pressed.fg;
        bg = button->s.pressed.bg;
    }
    else if (in) {
        font = button->s.hover.font;
        fg = button->s.hover.fg;
        bg = button->s.hover.bg;
    }
    else {
        font = button->s.idle.font;
        fg = button->s.idle.fg;
        bg = button->s.idle.bg;
    }

    struct pos pos = {
        .x = button->w.x,
        .y = button->w.y + button->s.margin.h,
    };

    struct str str = ui_str_str(&button->str);
    unit text_w = str.len ? font_measure(font, str).w : 0;

    switch (button->s.align)
    {

    case ui_align_left: {
        pos.x += button->s.margin.w;
        break;
    }

    case ui_align_center: {
        pos.x += (button->w.w / 2) - (text_w / 2);
        break;
    }

    case ui_align_right: {
        pos.x += button->w.w - button->s.margin.w - text_w;
        break;
    }

    default: { assert(false); }
    }

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    render_rect(layer_bg, button->w.r, (struct render_rect_opts) { .fill = bg });
    if (str.len)
        render_text(layer_fg, font, pos, str, (struct render_text_opts) { .fg = fg });
    ui_widget_render_focus(layer_fg, button);

    render_layer_pop();
}
