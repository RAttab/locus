/* ui_widget.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// widget
// -----------------------------------------------------------------------------

void ui_widget_visible(void *elem, bool visible)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    w->visible = visible;
    if (!visible) ui_focus_forget(w);
}

void ui_widget_visible_n(void *const *elems, size_t len, bool visible)
{
    assert(elems || !len);

    for (size_t i = 0; i < len; ++i)
        ui_widget_visible(elems[i], visible);
}

void ui_widget_disabled(void *elem, bool disabled)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    w->disabled = disabled;
    if (disabled) ui_focus_forget(w);
}

void ui_widget_disabled_n(void *const *elems, size_t len, bool disabled)
{
    assert(elems || !len);

    for (size_t i = 0; i < len; ++i)
        ui_widget_disabled(elems[i], disabled);
}

void ui_widget_render_focus(render_layer layer, const void *elem)
{
    const struct ui_widget *w = elem;
    if (!ui_widget_active(w) || ui_focus_element() != w) return;
    render_rect(layer, w->r, (struct render_rect_opts) {
        .stroke = ui_st.rgba.focus,
        .stroke_width = 1.0f,
    });
}
