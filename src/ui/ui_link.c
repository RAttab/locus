/* ui_link.c
   Rémi Attab (remi.attab@gmail.com), 13 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_link_style_default(struct ui_style *s)
{
    s->link = (struct ui_link_style) {
        .font = s->font.base,
#define make_from(src) { .fg = (src).fg, .bg = (src).bg }
        .idle =     make_from(s->rgba.link.idle),
        .hover =    make_from(s->rgba.link.hover),
        .pressed =  make_from(s->rgba.link.pressed),
#undef make_from
        .disabled = { .fg = s->rgba.disabled, .bg = s->rgba.bg },
    };
}


// -----------------------------------------------------------------------------
// link
// -----------------------------------------------------------------------------

struct ui_link ui_link_new(struct ui_str str)
{
    const struct ui_link_style *s = &ui_st.link;

    return (struct ui_link) {
        .w = make_ui_widget(ui_str_dim(&str, s->font)),
        .s = *s,
        .str = str,
    };
}

void ui_link_free(struct ui_link *link)
{
    ui_focus_unregister(&link->w);
    ui_str_free(&link->str);
    *link = (struct ui_link) {0};
}

bool ui_link_event(struct ui_link *link)
{
    bool ret = false;
    if (!ui_widget_active(link)) return ret;

    for (auto ev = ev_next_button(nullptr); ev; ev = ev_next_button(ev)) {
        if (ev->button != ev_button_left) continue;
        if (ev->state != ev_state_up) continue;
        if (!ui_widget_hover(link)) continue;
        ev_consume_button(ev);
        ret = true;
    }

    return ret;
}

void ui_link_render(struct ui_link *link, struct ui_layout *layout)
{
    if (!link->w.visible) return;
    ui_layout_add(layout, &link->w);

    struct rgba fg = {0}, bg = {0};

    bool in = ui_widget_hover(link);
    bool down = ev_button_down(ev_button_left);
    if (in) engine_set_cursor(engine_cursor_hand);

    if (link->w.disabled) {
        fg = link->s.disabled.fg;
        bg = link->s.disabled.bg;
    }
    else if (in && down) {
        fg = link->s.pressed.fg;
        bg = link->s.pressed.bg;
    }
    else if (in) {
        fg = link->s.hover.fg;
        bg = link->s.hover.bg;
    }
    else {
        fg = link->s.idle.fg;
        bg = link->s.idle.bg;
    }

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    if (!rgba_is_nil(bg))
        render_rect(layer_bg, link->w.r, (struct render_rect_opts) { .fill = bg });

    struct str s = ui_str_str(&link->str);
    if (s.len)
        render_text(layer_fg, link->s.font, rect_pos(link->w.r), s,
                (struct render_text_opts) { .fg = fg });
    ui_widget_render_focus(layer_fg, link);

    render_layer_pop();
}
