/* ui_widget.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// capture
// -----------------------------------------------------------------------------

static struct
{
    struct ui_widget *widget;
    enum ev_button_code button;
} ui_capture = {0};

void ui_capture_init(void)
{
    ui_capture = (typeof(ui_capture)) {0};
}

void ui_capture_close(void)
{
    if (ui_capture.widget) ui_capture.widget->pressed = false;
    ui_capture = (typeof(ui_capture)) {0};
}

void ui_capture_set(void *elem, enum ev_button_code btn)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));

    if (ui_capture.widget && ui_capture.widget != w)
        ui_capture.widget->pressed = false;

    ui_capture.widget = w;
    ui_capture.button = btn;
}

void ui_capture_release(void *elem)
{
    if (!elem || ui_capture.widget != elem) return;
    ui_capture.widget->pressed = false;
    ui_capture = (typeof(ui_capture)) {0};
}

void ui_capture_release_panel(const struct ui_panel *panel)
{
    if (!panel || !ui_capture.widget) return;
    if (ui_capture.widget == &panel->w || ui_capture.widget->panel == panel)
        ui_capture_release(ui_capture.widget);
}

bool ui_capture_is(const void *elem)
{
    return elem && ui_capture.widget == elem;
}

bool ui_capture_any(void)
{
    return ui_capture.widget != nullptr;
}

void *ui_capture_widget(void)
{
    return ui_capture.widget;
}

enum ev_button_code ui_capture_button(void)
{
    return ui_capture.button;
}


// -----------------------------------------------------------------------------
// shortcut
// -----------------------------------------------------------------------------

static const char *ui_shortcut_key_name(uint16_t key, char buf[2])
{
    switch (key)
    {
    case ev_key_space:     { return "Space"; }
    case ev_key_escape:    { return "Esc"; }
    case ev_key_return:    { return "Enter"; }
    case ev_key_tab:       { return "Tab"; }
    case ev_key_backspace: { return "Backspace"; }
    case ev_key_insert:    { return "Ins"; }
    case ev_key_delete:    { return "Del"; }
    case ev_key_right:     { return "Right"; }
    case ev_key_left:      { return "Left"; }
    case ev_key_down:      { return "Down"; }
    case ev_key_up:        { return "Up"; }
    case ev_key_page_up:   { return "PgUp"; }
    case ev_key_page_down: { return "PgDn"; }
    case ev_key_home:      { return "Home"; }
    case ev_key_end:       { return "End"; }
    default:               { break; }
    }

    if (key >= 33 && key <= 126) {
        buf[0] = str_upper_case((char) key);
        buf[1] = '\0';
        return buf;
    }

    return nullptr;
}

bool ui_shortcut_match(struct ui_shortcut sc)
{
    if (ui_shortcut_is_nil(sc)) return false;
    return ev_key_press(sc.key, sc.mods);
}

static size_t ui_shortcut_append(char *dst, size_t cap, size_t pos, const char *s)
{
    size_t avail = (cap - 1) - pos;
    size_t n = strnlen(s, avail);
    if (n) memcpy(dst + pos, s, n);
    return pos + n;
}

size_t ui_shortcut_fmt(struct ui_shortcut sc, char *dst, size_t cap)
{
    if (!dst || !cap) return 0;
    dst[0] = '\0';
    if (ui_shortcut_is_nil(sc)) return 0;

    char key_buf[2] = {0};
    const char *key_name = ui_shortcut_key_name(sc.key, key_buf);
    if (!key_name) return 0;

    size_t pos = 0;
    if (sc.mods & ev_mods_ctrl)  pos = ui_shortcut_append(dst, cap, pos, "Ctrl+");
    if (sc.mods & ev_mods_alt)   pos = ui_shortcut_append(dst, cap, pos, "Alt+");
    if (sc.mods & ev_mods_shift) pos = ui_shortcut_append(dst, cap, pos, "Shift+");
    pos = ui_shortcut_append(dst, cap, pos, key_name);

    dst[pos] = '\0';
    return pos;
}


// -----------------------------------------------------------------------------
// widget
// -----------------------------------------------------------------------------

void ui_widget_free(void *elem)
{
    struct ui_widget *w = elem;
    if (!w || !ui_widget_valid(w)) return;

    ui_capture_release(w);
    ui_focus_unregister(w);
    ui_str_free(&w->tooltip);
}

void ui_widget_dirty(void *elem)
{
    struct ui_widget *w = elem;
    if (!w || !ui_widget_valid(w)) return;
    if (w->tree) w->tree->dirty = true;
}

void ui_widget_set_dim(void *elem, struct dim d)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    w->size = d;
    w->dim = d;
    ui_widget_dirty(w);
}

void ui_widget_set_tooltip(void *elem, struct ui_str tooltip)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    ui_str_free(&w->tooltip);
    w->tooltip = tooltip;
}

void ui_widget_set_id(void *elem, const char *id)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    w->id = id;
}

bool ui_widget_active(const void *elem)
{
    const struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    if (!w->visible || w->disabled) return false;
    if (w->tree && w->node_ix != ui_widget_no_node)
        return ui_block_is_visible(w->tree, w->node_ix);
    return true;
}

bool ui_widget_hover(const void *elem)
{
    const struct ui_widget *w = elem;
    if (!ui_widget_active(w)) return false;
    if (ui_capture_any() && !ui_capture_is(w)) return false;
    if (ui_overlay_blocks_panel(w->panel)) return false;
    return ev_mouse_in(w->r);
}

bool ui_widget_activate_event(void *elem)
{
    struct ui_widget *w = elem;
    if (!ui_widget_active(w)) return false;

    bool ret = false;
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (!ui_widget_hover(w)) continue;
            w->pressed = true;
            ui_capture_set(w, ev_button_left);
            ev_consume_button(ev);
        }
        else if (ev->state == ev_state_up && ui_capture_is(w)) {
            bool hit = ev_mouse_in(w->r);
            ui_capture_release(w);
            ev_consume_button(ev);
            if (hit) ret = true;
        }
    }

    if (ui_focus_element() == w) {
        if (ev_key_press(ev_key_return, ev_mods_nil) ||
            ev_key_press(ev_key_space, ev_mods_nil)) {
            ret = true;
        }
    }

    return ret;
}

struct rect ui_widget_visible_rect(const struct ui_widget *w)
{
    if (!w || !w->visible || w->w <= 0 || w->h <= 0) return rect_nil();
    if (w->tree && w->node_ix != ui_widget_no_node)
        return ui_block_clip_rect(w->tree, w->node_ix, w->r);
    return w->r;
}

void ui_widget_sync_child(struct ui_widget *child, const struct ui_widget *parent)
{
    assert(child && parent);
    child->panel = parent->panel;
    child->tree = parent->tree;
    child->visible = parent->visible;
    child->disabled = parent->disabled;
}

void ui_widget_visible(void *elem, bool visible)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    if (w->visible == visible) return;

    w->visible = visible;
    ui_widget_dirty(w);
    if (!visible) {
        if (w->ops && w->ops->deactivate) w->ops->deactivate(w);
        ui_focus_forget(w);
        ui_capture_release(w);
    }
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
    if (w->disabled == disabled) return;

    w->disabled = disabled;
    if (disabled) {
        if (w->ops && w->ops->deactivate) w->ops->deactivate(w);
        ui_focus_forget(w);
        ui_capture_release(w);
    }
}

void ui_widget_disabled_n(void *const *elems, size_t len, bool disabled)
{
    assert(elems || !len);

    for (size_t i = 0; i < len; ++i)
        ui_widget_disabled(elems[i], disabled);
}

void ui_widget_render_focus(render_layer layer, const void *elem, float radius)
{
    const struct ui_widget *w = elem;
    if (!ui_widget_active(w) || ui_focus_element() != w) return;
    render_rect(layer, w->r, (struct render_rect_opts) {
        .stroke = ui_st.rgba.border.focus,
        .stroke_width = 1.0f,
        .radius = radius,
    });
}

void ui_widget_render_icon(
        render_layer layer,
        enum icon_id icon,
        enum icon_style style,
        struct rect row,
        unit x,
        unit icon_px,
        struct rgba tint)
{
    if (!icon_valid(icon) || icon_px <= 0) return;
    unit iy = row.y + (row.h - icon_px) / 2;
    render_icon(layer, icon, make_rect(x, iy, icon_px, icon_px),
            (struct render_icon_opts) {
                .style = style,
                .tint = icon_is_color(icon) ? rgba_nil() : tint,
            });
}

void ui_widget_render_text_clipped(
        render_layer layer,
        struct font_spec font,
        struct rect box,
        struct str s,
        struct rgba fg)
{
    if (!s.len || box.w <= 0 || box.h <= 0) return;
    unit line_h = font_metrics(font).line_h;
    unit ty = box.y + (box.h - line_h) / 2;
    bool clipped = font_measure(font, s).w > box.w;
    if (clipped) render_clip_push(box);
    render_text(layer, font, make_pos(box.x, ty), s,
            (struct render_text_opts) { .fg = fg });
    if (clipped) render_clip_pop();
}
