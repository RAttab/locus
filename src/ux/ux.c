/* ux.c
   Rémi Attab (remi.attab@gmail.com), 27 Jul 2023
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// utils
// -----------------------------------------------------------------------------

const char *ux_slot_str(enum ux_slot slot)
{
    switch (slot)
    {
    case ux_slot_nil:       { return "nil"; }
    case ux_slot_back:      { return "back"; }
    case ux_slot_right:     { return "right"; }
    case ux_slot_left:      { return "left"; }
    default:                { return "?"; }
    }
}

enum ux_slot ux_slot_parse(struct str s)
{
    if (str_eq(s, str_lit("back")))  return ux_slot_back;
    if (str_eq(s, str_lit("right"))) return ux_slot_right;
    if (str_eq(s, str_lit("left")))  return ux_slot_left;
    return ux_slot_nil;
}

const char *ux_view_str(enum ux_view view)
{
    switch (view)
    {
    case ux_view_nil:     { return "nil"; }

    case ux_view_toolbar:  { return "toolbar"; }
    case ux_view_status:   { return "status"; }
    case ux_view_editor:   { return "editor"; }
    case ux_view_showcase: { return "showcase"; }
    case ux_view_light:    { return "light"; }

    default:              { return "?"; }
    }
}

enum ux_view ux_view_parse(struct str s)
{
    for (enum ux_view view = 1; view < ux_view_len; ++view)
        if (str_eq(s, make_str_cstr(ux_view_str(view))))
            return view;
    return ux_view_nil;
}



// -----------------------------------------------------------------------------
// ui
// -----------------------------------------------------------------------------

struct
{
    bool init;
    enum ux_view slots[ux_slot_len];
    struct ux_view_state views[ux_view_len];
    struct ui_panel *cursor_panel;
} ux = { .init = false };


void ux_init(void)
{
    ux.init = true;

    ui_style_init();

    ui_focus_init();
    ui_clipboard_init();
    ui_tooltip_init();

    ux_toolbar_init(ux.views + ux_view_toolbar);
    ux_showcase_init(ux.views + ux_view_showcase);
    ux_light_init(ux.views + ux_view_light);

    ux_reset();
    ux_show_slot(ux_view_showcase, ux_slot_left);
}

void ux_close(void)
{
    for (enum ux_view view = 0; view < ux_view_len; ++view) {
        struct ux_view_state *state = ux.views + view;
        if (state->fn.free) state->fn.free(state->state);
    }

    ui_clipboard_close();
    ui_tooltip_close();
    ui_focus_close();
    ux = (typeof(ux)) {0};
}

void *ux_state(enum ux_view view)
{
    assert(view > 0 && view < ux_view_len);
    return ux.views[view].state;
}

enum ux_view ux_slot(enum ux_slot slot)
{
    size_t ix = u64_ctz(slot);
    assert(u64_pop(slot) == 1 && ix < ux_slot_len);
    return ux.slots[ix];
}

struct ui_panel *ux_cursor_panel(void)
{
    return ux.cursor_panel;
}


// -----------------------------------------------------------------------------
// callbacks
// -----------------------------------------------------------------------------

/* if poop then shit */
/* if pee then poo + pee!!! */

static void ux_event_shortcuts(void)
{
    for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev)) {
        if (ev->state != ev_state_down) continue;
        if (ev->mods != ev_mods_alt) continue;

        switch (ev->c)
        {
        default: { break; }
        }
    }
}

void ux_event(void)
{
    void event_view(enum ux_view view)
    {
        struct ux_view_state *state = ux.views + view;

        if (state->panel) {
            switch (ui_panel_event(state->panel))
            {
            case ui_panel_ev_close: { ux_hide(view); [[fallthrough]]; }
            case ui_panel_ev_skip: { return; }
            default: { break; }
            }
        }

        if (state->fn.event) state->fn.event(state->state);
        if (state->panel) ui_panel_event_consume(state->panel);
    }

    void event_slot(enum ux_slot slot)
    {
        event_view(ux.slots[u64_ctz(slot)]);
    }

    ux_event_shortcuts();
    event_view(ux_view_toolbar);
    event_view(ux_view_status);
    event_slot(ux_slot_left);
    event_slot(ux_slot_right);
    event_slot(ux_slot_back);
}

void ux_render(void)
{
    struct rect area = engine_area();
    struct ui_layout layout = make_ui_layout(rect_pos(area), rect_dim(area));
    struct ui_panel *cursor_panel = nullptr;

    void render_view(enum ux_view view)
    {
        struct ui_layout inner = layout;
        struct ux_view_state *state = ux.views + view;
        if (state->panel) {
            if (!state->panel->w.visible) return;
            inner = ui_panel_render(state->panel, &layout);
        }
        if (state->fn.render) state->fn.render(state->state, &inner);
        if (state->panel) {
            render_layer_pop();
            if (rect_contains(state->panel->w.r, ev_mouse_pos()))
                cursor_panel = state->panel;
        }
    }

    void render_slot(enum ux_slot slot)
    {
        render_view(ux.slots[u64_ctz(slot)]);
    }

    render_slot(ux_slot_back);

    {
        render_layer_push_max();

        ui_layout_dir(&layout, ui_layout_left_right | ui_layout_up_down);
        render_view(ux_view_toolbar);
        ui_layout_next_row(&layout);

        ui_layout_dir(&layout, ui_layout_left_right | ui_layout_down_up);
        render_view(ux_view_status);
        ui_layout_next_row(&layout);

        ui_layout_dir(&layout, ui_layout_left_right | ui_layout_up_down);
        render_slot(ux_slot_left);

        ui_layout_dir(&layout, ui_layout_right_left | ui_layout_up_down);
        render_slot(ux_slot_right);

        render_layer_pop();
    }

    {
        render_layer_push_max();

        ui_tooltip_render();

        render_layer_pop();
    }

    ux.cursor_panel = cursor_panel;
}


// -----------------------------------------------------------------------------
// visibility
// -----------------------------------------------------------------------------

void ux_reset(void)
{
    for (size_t i = 0; i < ux_slot_len; ++i) {
        enum ux_view *slot = ux.slots + i;
        if (*slot) ux_hide(*slot);
    }

    ui_focus_reset();
    ux.cursor_panel = nullptr;

    for (enum ux_view view = 1; view < ux_view_len; ++view) {
        struct ux_view_state *state = ux.views + view;
        if (state->view == view && !state->slots)
            ux_show(view);
    }

    if (ux.views[ux_view_editor].view) ux_show(ux_view_editor);
}

void ux_show(enum ux_view view)
{
    assert(view > 0 && view < ux_view_len);

    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);

    if (!state->slots) {
        if (state->panel) {
            if (state->panel->w.visible) return;
            ui_panel_show(state->panel);
        }
        if (state->fn.show) state->fn.show(state->state);
        return;
    }

    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1)
        if (ux.slots[u64_ctz(slots)] == view)
            return;

    if (state->panel) ui_panel_show(state->panel);
    if (state->fn.show) state->fn.show(state->state);

    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
        enum ux_view *slot = ux.slots + u64_ctz(slots);
        if (!*slot) { *slot = view; return; }
    }

    enum ux_view *slot = ux.slots + u64_ctz(state->slots);
    struct ux_view_state *old = ux.views + *slot;

    if (old->fn.hide) old->fn.hide(old->state);
    if (old->panel) ui_panel_hide(old->panel);
    *slot = view;
}

void ux_show_slot(enum ux_view view, enum ux_slot slot)
{
    assert(view > 0 && view < ux_view_len);

    if (!slot) { ux_show(view); return; }
    assert(u64_pop(slot) == 1);

    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);
    assert((state->slots & slot) == slot);

    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
        enum ux_view *entry = ux.slots + u64_ctz(slots);
        if (*entry != view) continue;
        if (u64_ctz(slots) == u64_ctz(slot)) return;
        *entry = ux_view_nil;
    }

    enum ux_view *entry = ux.slots  + u64_ctz(slot);
    if (*entry) ux_hide(*entry);

    if (state->panel) ui_panel_show(state->panel);
    if (state->fn.show) state->fn.show(state->state);
    *entry = view;
}

void ux_hide(enum ux_view view)
{
    assert(view > 0 && view < ux_view_len);

    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);

    if (!state->slots) {
        if (state->panel && !state->panel->w.visible) return;
        if (state->fn.hide) state->fn.hide(state->state);
        if (state->panel) ui_panel_hide(state->panel);
        return;
    }

    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
        enum ux_view *slot = ux.slots + u64_ctz(slots);
        if (*slot != view) continue;

        if (state->fn.hide) state->fn.hide(state->state);
        if (state->panel) ui_panel_hide(state->panel);
        *slot = ux_view_nil;
        return;
    }
}

void ux_toggle(enum ux_view view)
{
    assert(view > 0 && view < ux_view_len);

    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);

    if (!state->slots) {
        if (state->panel && state->panel->w.visible) ux_hide(view);
        else ux_show(view);
        return;
    }

    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
        enum ux_view *slot = ux.slots + u64_ctz(slots);
        if (*slot != view) continue;

        if (state->fn.hide) state->fn.hide(state->state);
        if (state->panel) ui_panel_hide(state->panel);
        *slot = ux_view_nil;
        return;
    }

    ux_show(view);
}

struct rect ux_elem_rect(enum ux_view view, struct str elem)
{
    if (!view || view >= ux_view_len) return rect_nil();

    struct ux_view_state *state = ux.views + view;
    if (state->view != view) return rect_nil();
    if (state->panel && !state->panel->w.visible) return rect_nil();

    if (state->slots) {
        bool active = false;
        for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
            if (ux.slots[u64_ctz(slots)] == view) { active = true; break; }
        }
        if (!active) return rect_nil();
    }

    if (str_empty(elem) || str_eq(elem, str_lit("panel")))
        return state->panel ? state->panel->w.r : rect_nil();

    return state->fn.elem ? state->fn.elem(state->state, elem) : rect_nil();
}

bool ux_elem_pos(enum ux_view view, struct str elem, struct pos *out)
{
    assert(out);
    struct rect r = ux_elem_rect(view, elem);
    if (r.w <= 0 || r.h <= 0) return false;

    *out = make_pos(r.x + r.w / 2, r.y + r.h / 2);
    return true;
}


// -----------------------------------------------------------------------------
// log
// -----------------------------------------------------------------------------

void ux_log_msg(enum status_type type, const char *msg, size_t)
{
    if (!ux.init) return;

    const char *prefix = nullptr;
    switch (type) {
    case st_info: { prefix = "inf"; break; }
    case st_warn: { prefix = "wrn"; break; }
    case st_error: { prefix = "err"; break; }
    default: { assert(false); }
    }

    /* ux_status_set(type, msg, len); */
    fprintf(stderr, "<%s> %s\n", prefix, msg);
}

void ux_logv(enum status_type type, const char *fmt, va_list args)
{
    static char msg[256] = {0};
    ssize_t len = vsnprintf(msg, sizeof(msg), fmt, args);
    assert(len >= 0);
    ux_log_msg(type, msg, len);
}

void ux_log(enum status_type type, const char *fmt, ...)
{
    va_list args = {0};
    va_start(args, fmt);
    ux_logv(type, fmt, args);
    va_end(args);
}
