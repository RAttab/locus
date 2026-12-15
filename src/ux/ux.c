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

    case ux_view_rail:      { return "rail"; }
    case ux_view_status:    { return "status"; }
    case ux_view_editor:    { return "editor"; }
    case ux_view_tool:      { return "tool"; }
    case ux_view_map:       { return "map"; }
    case ux_view_scene:     { return "scene"; }
    case ux_view_history:   { return "history"; }
    case ux_view_showcase:  { return "showcase"; }
    case ux_view_assets:    { return "assets"; }
    case ux_view_light:     { return "light"; }
    case ux_view_shortcuts: { return "shortcuts"; }

    default:                { return "?"; }
    }
}

enum ux_view ux_view_parse(struct str s)
{
    for (enum ux_view view = 1; view < ux_view_len; ++view)
        if (str_eq(s, make_str_cstr(ux_view_str(view))))
            return view;
    return ux_view_nil;
}

static const struct ui_dropdown_item ux_grid_kind_items[map_grid_kind_len] = {
    [map_grid_square]     = { .id = map_grid_square + 1U,     .text = "Square"       },
    [map_grid_hex_pointy] = { .id = map_grid_hex_pointy + 1U, .text = "Hex (Pointy)" },
    [map_grid_hex_flat]   = { .id = map_grid_hex_flat + 1U,   .text = "Hex (Flat)"   },
};

static const struct ui_dropdown_item ux_grid_unit_items[map_unit_len] = {
    [map_unit_ft]    = { .id = map_unit_ft + 1U,    .text = "ft"    },
    [map_unit_m]     = { .id = map_unit_m + 1U,     .text = "m"     },
    [map_unit_mi]    = { .id = map_unit_mi + 1U,    .text = "mi"    },
    [map_unit_km]    = { .id = map_unit_km + 1U,    .text = "km"    },
    [map_unit_cells] = { .id = map_unit_cells + 1U, .text = "cells" },
};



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

    ui_init();
    ux_cmd_init();

    ux_rail_init(ux.views + ux_view_rail);
    ux_status_init(ux.views + ux_view_status);
    ux_editor_init(ux.views + ux_view_editor);
    ux_tool_init(ux.views + ux_view_tool);
    ux_map_init(ux.views + ux_view_map);
    ux_scene_init(ux.views + ux_view_scene);
    ux_history_init(ux.views + ux_view_history);
    ux_showcase_init(ux.views + ux_view_showcase);
    ux_assets_init(ux.views + ux_view_assets);
    ux_light_init(ux.views + ux_view_light);
    ux_shortcuts_init(ux.views + ux_view_shortcuts);

    for (ui_scope_t s = 1; s < ux_scope_builtin_len; ++s) {
        enum ux_view view = ux_builtin_scope_views[s];
        if (!view) continue;
        struct ux_view_state *state = ux.views + view;
        if (state->view != view) continue;
        assert(state->scope == ui_scope_nil);
        state->scope = s;
        if (state->panel && ui_scope_info(s)->kind == ui_scope_kind_panel)
            ui_panel_set_scope(state->panel, s);
    }

    ux_reset();

    if (!engine_is_headless() && engine_has_gl())
        (void) ux_cmd_config_load(nullptr);
}

void ux_close(void)
{
    for (enum ux_view view = 0; view < ux_view_len; ++view) {
        struct ux_view_state *state = ux.views + view;
        if (state->fn.free) state->fn.free(state->state);
    }

    ux_cmd_close();
    ui_close();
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

bool ux_view_exists(enum ux_view view)
{
    return view > ux_view_nil && view < ux_view_len && ux.views[view].view == view;
}

struct ui_panel *ux_cursor_panel(void)
{
    return ux.cursor_panel;
}


// -----------------------------------------------------------------------------
// callbacks
// -----------------------------------------------------------------------------

/* === [ NEVER REMOVE ME ] === */
/*                             */
/*   if poop then shit         */
/*   if pee then poo + pee!!!  */
/*                             */
/* === [ NEVER REMOVE ME ] === */


static void ux_toggle_assets(void)
{
    if (ux_slot(ux_slot_back) == ux_view_editor) ux_editor_toggle_assets_drawer();
    else ux_toggle(ux_view_assets);
}

static void ux_clamp_resizing_drawer(enum ux_slot slot, unit max_w)
{
    enum ux_view view = ux_slot(slot);
    if (!view || view >= ux_view_len) return;
    struct ui_panel *p = ux.views[view].panel;
    if (!p || p->drag.mode != ui_panel_drag_resize) return;
    if (max_w > 0 && p->w.size.w > max_w)
        ui_panel_resize(p, make_dim(max_w, 0));
}

static bool ux_view_visible(enum ux_view view)
{
    if (!view) return false;
    const struct ux_view_state *state = ux.views + view;
    if (state->view != view) return false;
    return !state->panel || state->panel->visible;
}

static struct rect ux_chrome_and_canvas(
        struct rect win, struct rect *rail_out, struct rect *status_out)
{
    bool st_vis = ux_view_visible(ux_view_status);
    unit st_h = st_vis ? locus_min(ui_status_h, locus_max(win.h, (unit) 0)) : 0;
    unit above_h = locus_max(win.h - st_h, (unit) 0);
    *status_out = st_vis ? make_rect(win.x, win.y + above_h, win.w, st_h) : rect_nil();

    bool rail_vis = ux_view_visible(ux_view_rail);
    unit rail_w = rail_vis ? locus_min(ui_rail_w, locus_max(win.w, (unit) 0)) : 0;
    *rail_out = rail_vis ? make_rect(win.x, win.y, rail_w, above_h) : rect_nil();

    return make_rect(
            win.x + rail_w, win.y, locus_max(win.w - rail_w, (unit) 0), above_h);
}

void ux_event(void)
{
    void event_view(enum ux_view view)
    {
        if (!view) return;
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

    ui_tooltip_unset();
    ui_overlay_event();
    if (ui_overlay_has_modal()) return;

    (void) ui_cmd_dispatch();

    event_view(ux_view_rail);
    event_view(ux_view_status);
    event_slot(ux_slot_left);
    event_slot(ux_slot_right);

    struct rect rail_r = rect_nil(), st_r = rect_nil();
    struct rect canvas_r = ux_chrome_and_canvas(engine_area(), &rail_r, &st_r);
    ux_clamp_resizing_drawer(ux_slot_left, canvas_r.w);
    ux_clamp_resizing_drawer(ux_slot_right, canvas_r.w);

    event_slot(ux_slot_back);

    if (ui_cmd_poll(ux_cmd_file_new)) ux_editor_open_new_map();
    if (ui_cmd_poll(ux_cmd_app_prefs)) ux_editor_open_prefs();
    if (ui_cmd_poll(ux_cmd_app_quit)) engine_quit();
    if (ui_cmd_poll(ux_cmd_view_showcase)) ux_toggle(ux_view_showcase);
    if (ui_cmd_poll(ux_cmd_view_assets)) ux_toggle_assets();
    if (ui_cmd_poll(ux_cmd_view_light)) ux_toggle(ux_view_light);
    if (ui_cmd_poll(ux_cmd_help_shortcuts)) ux_show(ux_view_shortcuts);
}

static bool ux_view_hits_point(enum ux_view view, struct pos p)
{
    if (!ux_view_visible(view)) return false;
    const struct ux_view_state *state = ux.views + view;
    return state->panel && rect_contains(state->panel->w.r, p);
}

bool ux_point_occluded(struct pos p)
{
    if (ui_overlay_active()) return true;
    if (ux_view_hits_point(ux_view_rail, p)) return true;
    if (ux_view_hits_point(ux_view_status, p)) return true;
    if (ux_view_hits_point(ux.slots[u64_ctz(ux_slot_left)], p)) return true;
    if (ux_view_hits_point(ux.slots[u64_ctz(ux_slot_right)], p)) return true;
    return false;
}

static constexpr unit ux_panel_default_w = 250;

static unit ux_drawer_want_w(enum ux_view view)
{
    if (!ux_view_visible(view)) return 0;
    const struct ui_panel *p = ux.views[view].panel;
    unit w = (p && p->w.size.w > 0) ? p->w.size.w : ux_panel_default_w;
    return locus_max(w, (unit) 0);
}

static void ux_render_view(
        enum ux_view view, struct rect panel_rect, struct ui_panel **cursor_panel)
{
    if (!ux_view_visible(view)) return;
    struct ux_view_state *state = ux.views + view;

    struct rect inner = panel_rect;
    if (state->panel) {
        if (state->fn.layout) state->fn.layout(state->state, panel_rect);
        ui_panel_render(state->panel, panel_rect);
        inner = ui_panel_content_rect(state->panel, panel_rect);
        if (rect_contains(state->panel->w.r, ev_mouse_pos()))
            *cursor_panel = state->panel;
    }
    if (state->fn.render) state->fn.render(state->state, inner);
}

void ux_render(void)
{
    struct rect win = engine_area();
    struct ui_panel *cursor_panel = nullptr;

    enum ux_view left_v = ux.slots[u64_ctz(ux_slot_left)];
    enum ux_view right_v = ux.slots[u64_ctz(ux_slot_right)];
    enum ux_view back_v = ux.slots[u64_ctz(ux_slot_back)];

    struct rect rail_r = rect_nil();
    struct rect st_r = rect_nil();
    struct rect canvas_r = ux_chrome_and_canvas(win, &rail_r, &st_r);

    unit left_w = locus_min(ux_drawer_want_w(left_v), canvas_r.w);
    unit right_w = locus_min(ux_drawer_want_w(right_v), canvas_r.w);
    if (left_w > 0 && right_w > 0 && left_w + right_w > canvas_r.w) {
        unit sum = left_w + right_w;
        left_w = (unit) (((int64_t) left_w * canvas_r.w) / sum);
        right_w = canvas_r.w - left_w;
    }

    struct rect left_r = ux_view_visible(left_v)
        ? make_rect(canvas_r.x, canvas_r.y, left_w, canvas_r.h)
        : rect_nil();
    struct rect right_r = ux_view_visible(right_v)
        ? make_rect(win.x + win.w - right_w, canvas_r.y, right_w, canvas_r.h)
        : rect_nil();

    ux_render_view(back_v, canvas_r, &cursor_panel);

    {
        render_layer_push_max();

        ux_render_view(ux_view_rail, rail_r, &cursor_panel);
        ux_render_view(ux_view_status, st_r, &cursor_panel);
        ux_render_view(left_v, left_r, &cursor_panel);
        ux_render_view(right_v, right_r, &cursor_panel);

        render_layer_pop();
    }

    ui_overlay_render();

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

static void ux_sync_canvas_scope(enum ux_view view, bool active)
{
    if (!view || view >= ux_view_len) return;
    ui_scope_t scope = ux.views[view].scope;
    const struct ui_scope_info *sp = ui_scope_info(scope);
    if (!sp || sp->kind != ui_scope_kind_canvas) return;

    if (active) ui_scope_set_canvas(scope);
    else if (ui_scope_is_active(scope)) ui_scope_set_canvas(ui_scope_nil);
}

static bool ux_view_is_drawer(enum ux_view view)
{
    return view == ux_view_tool
        || view == ux_view_map
        || view == ux_view_scene
        || view == ux_view_history
        || view == ux_view_assets;
}

static void ux_hide_state(enum ux_view view, struct ux_view_state *state)
{
    ui_tooltip_unset();
    if (state->fn.hide) state->fn.hide(state->state);
    if (state->panel) ui_panel_hide(state->panel);
    ux_sync_canvas_scope(view, false);
    if (ux_view_is_drawer(view))
        ux_editor_notify_view_hidden(view);
}

void ux_reset(void)
{
    for (size_t i = 0; i < ux_slot_len; ++i) {
        enum ux_view *slot = ux.slots + i;
        if (*slot) ux_hide(*slot);
    }

    ui_overlay_clear();
    ui_capture_clear();
    ui_tooltip_unset();
    ui_focus_reset();
    ui_cmd_reset_scopes();
    ux.cursor_panel = nullptr;

    for (enum ux_view view = 1; view < ux_view_len; ++view) {
        struct ux_view_state *state = ux.views + view;
        if (state->view == view && !state->slots && !state->no_auto_show)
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
            if (state->panel->visible) return;
            ui_panel_show(state->panel);
        }
        if (state->fn.show) state->fn.show(state->state);
        ux_sync_canvas_scope(view, true);
        return;
    }

    enum ux_view *target = nullptr;
    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
        enum ux_view *slot = ux.slots + u64_ctz(slots);
        if (*slot == view) return;
        if (!*slot && !target) target = slot;
    }

    if (!target) {
        target = ux.slots + u64_ctz(state->slots);
        enum ux_view old_view = *target;
        *target = ux_view_nil;
        ux_hide_state(old_view, ux.views + old_view);
    }

    *target = view;
    ux_sync_canvas_scope(view, true);
    if (state->panel) ui_panel_show(state->panel);
    if (state->fn.show) state->fn.show(state->state);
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

    *entry = view;
    ux_sync_canvas_scope(view, true);
    if (state->panel) ui_panel_show(state->panel);
    if (state->fn.show) state->fn.show(state->state);
}

void ux_hide(enum ux_view view)
{
    assert(view > 0 && view < ux_view_len);

    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);

    if (!state->slots) {
        if (state->panel && !state->panel->visible) return;
        ux_hide_state(view, state);
        return;
    }

    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
        enum ux_view *slot = ux.slots + u64_ctz(slots);
        if (*slot != view) continue;

        *slot = ux_view_nil;
        ux_hide_state(view, state);
        return;
    }
}

void ux_toggle(enum ux_view view)
{
    assert(view > 0 && view < ux_view_len);

    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);

    if (!state->slots) {
        bool open = (view == ux_view_shortcuts)
            ? ux_shortcuts_is_open()
            : (state->panel && state->panel->visible);
        if (open) ux_hide(view);
        else ux_show(view);
        return;
    }

    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
        if (ux.slots[u64_ctz(slots)] == view) {
            ux_hide(view);
            return;
        }
    }

    ux_show(view);
}

static bool ux_view_is_active(const struct ux_view_state *state, enum ux_view view)
{
    if (state->view != view) return false;
    if (state->panel && !state->panel->visible) return false;

    if (state->slots) {
        for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
            if (ux.slots[u64_ctz(slots)] == view) return true;
        }
        return false;
    }
    return true;
}

struct rect ux_elem_rect(enum ux_view view, struct str elem)
{
    if (!view || view >= ux_view_len) return rect_nil();

    struct ux_view_state *state = ux.views + view;
    if (!ux_view_is_active(state, view)) return rect_nil();

    if (str_empty(elem) || str_eq(elem, str_lit("panel"))) {
        if (state->panel) return state->panel->w.r;
        return state->fn.elem ? state->fn.elem(state->state, elem) : rect_nil();
    }

    if (state->panel) {
        struct rect r = ui_layout_elem_rect(&state->panel->layout, elem);
        if (!rect_is_nil(r)) return r;
    }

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

void ux_elem_list(enum ux_view view, ui_id_arr *out)
{
    assert(out);
    if (!view || view >= ux_view_len) return;

    struct ux_view_state *state = ux.views + view;
    if (!ux_view_is_active(state, view)) return;

    if (state->panel) ui_layout_list_ids(&state->panel->layout, out);
    if (state->fn.elem_list) state->fn.elem_list(state->state, out);
}


// -----------------------------------------------------------------------------
// log
// -----------------------------------------------------------------------------

void ux_log_msg(enum status_type type, const char *msg, size_t len)
{
    if (!ux.init) return;

    const char *prefix = nullptr;
    switch (type) {
    case st_info: { prefix = "inf"; break; }
    case st_warn: { prefix = "wrn"; break; }
    case st_error: { prefix = "err"; break; }
    default: { assert(false); }
    }

    struct str s = make_str_cstr_n(msg, len);
    ux_status_log(type, s);
    fprintf(stderr, "<%s> %.*s\n", prefix, (int) locus_min(s.len, (size_t) INT_MAX), s.str ? s.str : "");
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
