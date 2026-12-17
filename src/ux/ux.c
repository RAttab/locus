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
    case ux_slot_nil:   { return "nil"; }
    case ux_slot_back:  { return "back"; }
    case ux_slot_right: { return "right"; }
    case ux_slot_left:  { return "left"; }
    default:            { return "?"; }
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
    case ux_view_nil:       { return "nil"; }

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
    case ux_view_new_map:   { return "new_map"; }
    case ux_view_prefs:     { return "prefs"; }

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


// -----------------------------------------------------------------------------
// state & lifecycle
// -----------------------------------------------------------------------------

static struct
{
    bool init;
    uint32_t cmd_gen;
    enum ux_view slots[ux_slot_len];
    struct ux_view_state views[ux_view_len];
    struct ui_panel *cursor_panel;
} ux = { .init = false };

static void ux_ui_log_cb(struct str msg, void *)
{
    ux_log_msg(st_info, msg.str, msg.len);
}

static void ux_session_on_log(uint8_t status_type, struct str msg, void *)
{
    ux_log_msg((enum status_type) status_type, msg.str, msg.len);
}

static void ux_fanout_topics(uint32_t topics)
{
    if (!topics) return;
    for (enum ux_view view = 1; view < ux_view_len; ++view) {
        struct ux_view_state *v = ux.views + view;
        if (v->view == view) v->dirty |= (topics & v->topics);
    }
}

static void ux_flush_sync(struct ux_view_state *state)
{
    if (!state->dirty) return;
    uint32_t dirty = state->dirty;
    state->dirty = 0;
    if (state->fn.sync) state->fn.sync(state->state, dirty);
}

static void ux_flush_open_modals(void)
{
    for (enum ux_view view = 1; view < ux_view_len; ++view) {
        struct ux_view_state *v = ux.views + view;
        if (v->view == view && v->modal && ui_modal_is_open(v->modal))
            ux_flush_sync(v);
    }
}

static void ux_session_on_change(uint32_t topics, void *)
{
    if (!ux.init) return;
    ux_fanout_topics(topics);
    ux_workspace_on_session_change(topics);
    if (topics & ~session_topic_cursor) engine_redraw();
}

void ux_register(const struct ux_view_state *spec)
{
    assert(spec && spec->view > ux_view_nil && spec->view < ux_view_len);
    assert(!(spec->modal && (spec->panel || spec->slots)));
    struct ux_view_state *state = ux.views + spec->view;
    assert(state->view == ux_view_nil);

    *state = *spec;
    if (state->modal) state->no_auto_show = true;
    state->dirty = state->topics;

    for (ui_scope_t s = 1; s < ux_scope_builtin_len; ++s) {
        if (ux_builtin_scope_views[s] != state->view) continue;
        assert(state->scope == ui_scope_nil);
        state->scope = s;
        break;
    }

    if (state->scope != ui_scope_nil) {
        const struct ui_scope_info *sp = ui_scope_info(state->scope);
        if (sp && sp->kind == ui_scope_kind_panel) {
            struct ui_panel *p = state->modal ? ui_modal_panel(state->modal) : state->panel;
            if (p) ui_panel_set_scope(p, state->scope);
        }
    }
    if (state->panel && (state->slots || state->no_auto_show))
        ui_panel_hide(state->panel);
}

void ux_unregister(enum ux_view view)
{
    assert(view > ux_view_nil && view < ux_view_len);
    struct ux_view_state *state = ux.views + view;
    if (state->view != view) return;

    ux_hide(view);
    void (*free_fn)(void *) = state->fn.free;
    void *view_state = state->state;
    *state = (struct ux_view_state) {0};
    if (free_fn) free_fn(view_state);
}

void ux_init(struct ux_opts opts)
{
    ux.init = true;

    session_init((struct session_opts) {
        .user_cfg = opts.user_cfg,
        .assets = { .no_default_root = !opts.user_cfg },
        .scan_async = opts.user_cfg,
        .on_change = ux_session_on_change,
        .on_log = ux_session_on_log,
    });

    ui_init();
    ui_set_log_fn(ux_ui_log_cb, nullptr);
    ux_cmd_init();
    ux.cmd_gen = ui_cmd_gen();
    ux_workspace_init();

    typedef void (*ux_view_init_fn)(struct ux_view_state *);
    static const ux_view_init_fn inits[] = {
        ux_rail_init,
        ux_status_init,
        ux_shortcuts_init,
    };
    for (size_t i = 0; i < array_len(inits); ++i) {
        struct ux_view_state vs = {0};
        inits[i](&vs);
        ux_register(&vs);
    }

    ux_reset();

    if (opts.user_cfg) (void) ux_cmd_config_load(nullptr);
    ux.cmd_gen = ui_cmd_gen();
}

void ux_close(void)
{
    ux.init = false;
    ui_overlay_clear();

    for (enum ux_view view = 1; view < ux_view_len; ++view) {
        struct ux_view_state *state = ux.views + view;
        if (state->view != view) continue;
        void (*free_fn)(void *) = state->fn.free;
        void *view_state = state->state;
        *state = (struct ux_view_state) {0};
        if (free_fn) free_fn(view_state);
    }

    ux_workspace_close();
    ux_cmd_close();
    ui_set_log_fn(nullptr, nullptr);
    ui_close();
    session_close();
    ux = (typeof(ux)) {0};
}

void *ux_state(enum ux_view view)
{
    assert(view > 0 && view < ux_view_len);
    assert(ux.views[view].view == view && ux.views[view].state);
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

struct ui_panel *ux_drawer_alloc(
        const char *title, enum ui_panel_edge resize_edge,
        unit def_w, unit min_w, unit max_w)
{
    struct ui_panel *panel = ui_panel_alloc_title(make_dim(def_w, 0), title);
    ui_panel_set_resizable(panel, (struct ui_panel_resize_opts) {
        .edges = resize_edge,
        .min = make_dim(min_w, 0),
        .max = make_dim(max_w, 0),
    });
    return panel;
}

void ux_sync_view(enum ux_view view)
{
    assert(view > ux_view_nil && view < ux_view_len);
    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);
    ux_flush_sync(state);
}


// -----------------------------------------------------------------------------
// event & render
// -----------------------------------------------------------------------------

/* === [ NEVER REMOVE ME ] === */
/*                             */
/*   if poop then shit         */
/*   if pee then poo + pee!!!  */
/*                             */
/* === [ NEVER REMOVE ME ] === */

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
    if (state->modal) return ui_modal_is_open(state->modal);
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

static void ux_event_view(enum ux_view view)
{
    if (!view) return;
    struct ux_view_state *state = ux.views + view;
    if (state->view != view) return;

    if (state->panel) {
        switch (ui_panel_event(state->panel))
        {
        case ui_panel_ev_close: { ux_hide(view); [[fallthrough]]; }
        case ui_panel_ev_skip:  { return; }
        default: { break; }
        }
    }

    ux_flush_sync(state);

    if (state->fn.event) {
        if (state->panel) ui_panel_event_push(state->panel);
        state->fn.event(state->state);
        if (state->panel) ui_panel_event_pop(state->panel);
    }
    if (state->panel) ui_panel_event_consume(state->panel);
}

void ux_event(void)
{
    session_tick();
    uint32_t cmd_gen = ui_cmd_gen();
    if (cmd_gen != ux.cmd_gen) {
        ux.cmd_gen = cmd_gen;
        ux_fanout_topics(ux_topic_cmds);
    }
    ux_flush_open_modals();

    ui_tooltip_unset();
    ui_overlay_event();
    if (ui_overlay_has_modal()) return;

    (void) ui_cmd_dispatch();

    ux_event_view(ux_view_rail);
    ux_event_view(ux_view_status);
    ux_event_view(ux.slots[u64_ctz(ux_slot_left)]);
    ux_event_view(ux.slots[u64_ctz(ux_slot_right)]);

    struct rect rail_r = rect_nil(), st_r = rect_nil();
    struct rect canvas_r = ux_chrome_and_canvas(engine_area(), &rail_r, &st_r);
    ux_clamp_resizing_drawer(ux_slot_left, canvas_r.w);
    ux_clamp_resizing_drawer(ux_slot_right, canvas_r.w);

    ux_event_view(ux.slots[u64_ctz(ux_slot_back)]);
    ux_workspace_event();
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
    const struct ux_view_state *state = ux.views + view;
    unit w = (state->panel && state->panel->w.size.w > 0)
        ? state->panel->w.size.w : ux_panel_default_w;
    return locus_max(w, (unit) 0);
}

static void ux_render_view(
        enum ux_view view, struct rect panel_rect, struct ui_panel **cursor_panel)
{
    if (!ux_view_visible(view)) return;
    struct ux_view_state *state = ux.views + view;

    ux_flush_sync(state);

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

    struct rect rail_r = rect_nil(), st_r = rect_nil();
    struct rect canvas_r = ux_chrome_and_canvas(win, &rail_r, &st_r);

    unit left_w = locus_min(ux_drawer_want_w(left_v), canvas_r.w);
    unit right_w = locus_min(ux_drawer_want_w(right_v), canvas_r.w);
    if (left_w > 0 && right_w > 0 && left_w + right_w > canvas_r.w) {
        unit sum = left_w + right_w;
        left_w = (unit) (((int64_t) left_w * canvas_r.w) / sum);
        right_w = canvas_r.w - left_w;
    }

    struct rect left_r = ux_view_visible(left_v)
        ? make_rect(canvas_r.x, canvas_r.y, left_w, canvas_r.h) : rect_nil();
    struct rect right_r = ux_view_visible(right_v)
        ? make_rect(win.x + win.w - right_w, canvas_r.y, right_w, canvas_r.h) : rect_nil();

    ux_render_view(back_v, canvas_r, &cursor_panel);

    {
        render_layer_push_max();
        ux_render_view(ux_view_rail, rail_r, &cursor_panel);
        ux_render_view(ux_view_status, st_r, &cursor_panel);
        ux_render_view(left_v, left_r, &cursor_panel);
        ux_render_view(right_v, right_r, &cursor_panel);
        render_layer_pop();
    }

    ux_flush_open_modals();
    ui_overlay_render();

    {
        render_layer_push_max();
        ui_tooltip_render();
        render_layer_pop();
    }

    ux.cursor_panel = cursor_panel;
}


// -----------------------------------------------------------------------------
// visibility & element lookup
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

static void ux_call_show(struct ux_view_state *state, uint64_t arg)
{
    if (state->fn.show_arg) state->fn.show_arg(state->state, arg);
    else if (state->fn.show) state->fn.show(state->state);
}

static void ux_hide_state(enum ux_view view, struct ux_view_state *state)
{
    ui_tooltip_unset();
    if (state->fn.hide) state->fn.hide(state->state);
    if (state->modal) ui_modal_close(state->modal);
    else if (state->panel) ui_panel_hide(state->panel);
    ux_sync_canvas_scope(view, false);
}

void ux_reset(void)
{
    for (size_t i = ui_overlay_count(); i > 0; --i) {
        size_t idx = i - 1U;
        if (idx >= ui_overlay_count()) continue;
        const void *ctx = ui_overlay_at(idx);
        for (enum ux_view view = 1; view < ux_view_len; ++view) {
            struct ux_view_state *state = ux.views + view;
            if (state->view == view && state->modal == ctx) {
                ux_hide(view);
                break;
            }
        }
    }

    for (size_t i = 0; i < ux_slot_len; ++i) {
        if (ux.slots[i]) ux_hide(ux.slots[i]);
    }

    for (enum ux_view view = 1; view < ux_view_len; ++view) {
        struct ux_view_state *state = ux.views + view;
        if (state->view == view && !state->slots && !state->modal && state->no_auto_show)
            ux_hide(view);
    }

    ui_overlay_clear();
    ui_capture_clear();
    ui_tooltip_unset();
    ui_focus_reset();
    ui_cmd_reset_scopes();
    ux.cursor_panel = nullptr;
    ux_workspace_reset();

    enum ux_view default_back = ux_view_nil;
    for (enum ux_view view = 1; view < ux_view_len; ++view) {
        struct ux_view_state *state = ux.views + view;
        if (state->view != view) continue;
        if (!state->slots && !state->modal && !state->no_auto_show)
            ux_show(view);
        if (state->default_back)
            default_back = view;
    }

    if (default_back) ux_show(default_back);
}

static void ux_show_modal(struct ux_view_state *state, uint64_t arg)
{
    if (ui_modal_is_open(state->modal)) return;
    ui_menu_close_popup();
    ui_color_close_popup();
    ux_status_close_popups();
    ux_flush_sync(state);
    if (!ui_modal_open(state->modal)) return;
    ux_call_show(state, arg);
}

static void ux_place_slot(
        enum ux_view view, struct ux_view_state *state,
        enum ux_slot slot, enum ux_view *entry, uint64_t arg)
{
    enum ux_view old_view = *entry;
    if (old_view) {
        *entry = ux_view_nil;
        ux_hide_state(old_view, ux.views + old_view);
        if (*entry != ux_view_nil || state->view != view) return;
    }

    *entry = view;
    ux_sync_canvas_scope(view, true);
    ux_workspace_on_slot_change(slot, old_view, view);
    if (*entry != view || state->view != view) return;

    if (state->panel) ui_panel_show(state->panel);
    ux_flush_sync(state);
    if (*entry != view || state->view != view) return;

    ux_call_show(state, arg);
    ux_fanout_topics(ux_topic_slots);
}

void ux_show_arg(enum ux_view view, uint64_t arg)
{
    assert(view > 0 && view < ux_view_len);
    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);

    if (state->modal) { ux_show_modal(state, arg); return; }

    if (!state->slots) {
        if (state->panel) {
            if (state->panel->visible) {
                ux_flush_sync(state);
                if (state->view != view || !state->panel->visible) return;
                if (arg && state->fn.show_arg) state->fn.show_arg(state->state, arg);
                return;
            }
            ui_panel_show(state->panel);
        }
        ux_flush_sync(state);
        if (state->view != view || (state->panel && !state->panel->visible)) return;
        ux_call_show(state, arg);
        if (state->view == view && (!state->panel || state->panel->visible))
            ux_sync_canvas_scope(view, true);
        return;
    }

    enum ux_slot target_slot = ux_slot_nil;
    enum ux_view *target = nullptr;
    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
        enum ux_view *entry = ux.slots + u64_ctz(slots);
        if (*entry == view) {
            ux_flush_sync(state);
            if (state->view == view && *entry == view && arg && state->fn.show_arg)
                state->fn.show_arg(state->state, arg);
            return;
        }
        if (!*entry && !target) {
            target = entry;
            target_slot = (enum ux_slot) (1U << u64_ctz(slots));
        }
    }

    if (!target) {
        target_slot = (enum ux_slot) (1U << u64_ctz(state->slots));
        target = ux.slots + u64_ctz(state->slots);
    }
    ux_place_slot(view, state, target_slot, target, arg);
}

void ux_show(enum ux_view view)
{
    ux_show_arg(view, 0);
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
        enum ux_slot s = (enum ux_slot) (1U << u64_ctz(slots));
        enum ux_view *entry = ux.slots + u64_ctz(slots);
        if (*entry != view) continue;
        if (s == slot) {
            ux_flush_sync(state);
            return;
        }
        *entry = ux_view_nil;
        ux_hide_state(view, state);
        ux_workspace_on_slot_change(s, view, ux_view_nil);
        ux_fanout_topics(ux_topic_slots);
    }

    ux_place_slot(view, state, slot, ux.slots + u64_ctz(slot), 0);
}

void ux_hide(enum ux_view view)
{
    assert(view > 0 && view < ux_view_len);
    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);

    if (state->modal) {
        if (!ui_modal_is_open(state->modal)) return;
        ux_hide_state(view, state);
        return;
    }

    if (!state->slots) {
        if (state->panel && !state->panel->visible) return;
        ux_hide_state(view, state);
        return;
    }

    for (enum ux_slot slots = state->slots; slots; slots &= slots - 1) {
        enum ux_slot s = (enum ux_slot) (1U << u64_ctz(slots));
        enum ux_view *slot = ux.slots + u64_ctz(slots);
        if (*slot != view) continue;

        *slot = ux_view_nil;
        ux_hide_state(view, state);
        ux_workspace_on_slot_change(s, view, ux_view_nil);
        ux_fanout_topics(ux_topic_slots);
        return;
    }
}

void ux_toggle(enum ux_view view)
{
    assert(view > 0 && view < ux_view_len);
    struct ux_view_state *state = ux.views + view;
    assert(state->view == view);

    if (state->modal) {
        if (ui_modal_is_open(state->modal)) ux_hide(view);
        else ux_show(view);
        return;
    }

    if (!state->slots) {
        if (state->panel && state->panel->visible) ux_hide(view);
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
    if (state->modal) return ui_modal_is_open(state->modal);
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

    if (state->modal) {
        struct rect r = ui_modal_elem(state->modal, elem);
        if (!rect_is_nil(r)) return r;
    }
    else if (state->panel) {
        struct rect r = ui_panel_elem(state->panel, elem);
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

    if (state->modal) ui_modal_list_ids(state->modal, out);
    else if (state->panel) ui_panel_list_ids(state->panel, out);
    if (state->fn.elem_list) state->fn.elem_list(state->state, out);
}


// -----------------------------------------------------------------------------
// log
// -----------------------------------------------------------------------------

void ux_log_msg(enum status_type type, const char *msg, size_t len)
{
    if (!ux.init) return;

    const char *prefix = nullptr;
    switch (type)
    {
    case st_info:  { prefix = "inf"; break; }
    case st_warn:  { prefix = "wrn"; break; }
    case st_error: { prefix = "err"; break; }
    default:       { assert(false); }
    }

    struct str s = make_str_cstr_n(msg, len);
    ux_status_log(type, s);
    fprintf(stderr, "<%s> %.*s\n", prefix,
            (int) locus_min(s.len, (size_t) INT_MAX), s.str ? s.str : "");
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
