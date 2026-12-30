/* chrome.c
   Rémi Attab (remi.attab@gmail.com), 27 Jul 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// utils
// -----------------------------------------------------------------------------

const char *chrome_slot_str(enum chrome_slot slot)
{
    switch (slot)
    {
    case chrome_slot_nil:   { return "nil"; }
    case chrome_slot_back:  { return "back"; }
    case chrome_slot_right: { return "right"; }
    case chrome_slot_left:  { return "left"; }
    default:            { return "?"; }
    }
}

enum chrome_slot chrome_slot_parse(struct str s)
{
    if (str_eq(s, str_lit("back")))  return chrome_slot_back;
    if (str_eq(s, str_lit("right"))) return chrome_slot_right;
    if (str_eq(s, str_lit("left")))  return chrome_slot_left;
    return chrome_slot_nil;
}

const char *chrome_view_str(enum chrome_view view)
{
    switch (view)
    {
    case chrome_view_nil:       { return "nil"; }

    case chrome_view_rail:      { return "rail"; }
    case chrome_view_status:    { return "status"; }
    case chrome_view_editor:    { return "editor"; }
    case chrome_view_tool:      { return "tool"; }
    case chrome_view_map:       { return "map"; }
    case chrome_view_scene:     { return "scene"; }
    case chrome_view_history:   { return "history"; }
    case chrome_view_showcase:  { return "showcase"; }
    case chrome_view_assets:    { return "assets"; }
    case chrome_view_light:     { return "light"; }
    case chrome_view_shortcuts: { return "shortcuts"; }
    case chrome_view_new_map:   { return "new_map"; }
    case chrome_view_prefs:     { return "prefs"; }
    case chrome_view_export:    { return "export"; }
    case chrome_view_perf_hud:  { return "perf_hud"; }

    default:                { return "?"; }
    }
}

enum chrome_view chrome_view_parse(struct str s)
{
    for (enum chrome_view view = 1; view < chrome_view_len; ++view)
        if (str_eq(s, make_str_cstr(chrome_view_str(view))))
            return view;
    return chrome_view_nil;
}


// -----------------------------------------------------------------------------
// state & lifecycle
// -----------------------------------------------------------------------------

static struct
{
    bool init;
    bool user_cfg;
    uint32_t cmd_gen;
    enum chrome_view slots[chrome_slot_len];
    struct chrome_view_state views[chrome_view_len];
    struct ui_panel *cursor_panel;
    struct { io_level_render_fn fn; void *ctx; } level_renderer;
    struct { chrome_draft_settle_fn fn; void *ctx; } draft_settler;
} chrome = { .init = false };

static void chrome_ui_log_cb(struct str msg, void *)
{
    chrome_log_msg(st_info, msg.str, msg.len);
}

static void chrome_fanout_topics(uint32_t topics)
{
    if (!topics) return;
    for (enum chrome_view view = 1; view < chrome_view_len; ++view) {
        struct chrome_view_state *v = chrome.views + view;
        if (v->view == view) v->dirty |= (topics & v->topics);
    }
}

static void chrome_flush_sync(struct chrome_view_state *state)
{
    if (!state->dirty) return;
    uint32_t dirty = state->dirty;
    state->dirty = 0;
    if (state->fn.sync) state->fn.sync(state->state, dirty);
}

static void chrome_flush_open_modals(void)
{
    for (enum chrome_view view = 1; view < chrome_view_len; ++view) {
        struct chrome_view_state *v = chrome.views + view;
        if (v->view == view && v->modal && ui_modal_is_open(v->modal))
            chrome_flush_sync(v);
    }
}

static void chrome_session_on_change(uint32_t topics, void *)
{
    if (!chrome.init) return;
    chrome_fanout_topics(topics);
    chrome_workspace_on_session_change(topics);
    if (topics & ~session_topic_cursor) engine_redraw();
}

void chrome_register(const struct chrome_view_state *spec)
{
    assert(spec && spec->view > chrome_view_nil && spec->view < chrome_view_len);
    assert(!(spec->modal && (spec->panel || spec->slots)));
    struct chrome_view_state *state = chrome.views + spec->view;
    assert(state->view == chrome_view_nil);

    *state = *spec;
    if (state->modal) state->no_auto_show = true;
    state->dirty = state->topics;

    for (ui_scope_t s = 1; s < chrome_scope_builtin_len; ++s) {
        if (chrome_builtin_scope_views[s] != state->view) continue;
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
    state->visible = !(state->slots || state->no_auto_show);
}

void chrome_init(struct chrome_opts opts)
{
    chrome.init = true;
    chrome.user_cfg = opts.user_cfg;

    bool has_assets_dir = !str_empty(opts.assets_dir);
    bool mount_user_assets = (opts.user_cfg || opts.mount_user_assets) && !has_assets_dir;
    struct assets_db_opts assets_opts = {
        .no_default_root = !mount_user_assets,
        .default_root = has_assets_dir ? opts.assets_dir : str_nil(),
        .read_only = !opts.user_cfg && mount_user_assets,
    };

    session_init((struct session_opts) {
        .user_cfg = opts.user_cfg,
        .assets = assets_opts,
        .scan_async = opts.user_cfg && !has_assets_dir,
        .on_change = chrome_session_on_change,
    });
    if (has_assets_dir) (void) assets_db_scan_sync(session_assets_db());

    ui_init();
    chrome_style_init();
    ui_set_log_fn(chrome_ui_log_cb, nullptr);
    chrome_cmd_init();
    chrome.cmd_gen = ui_cmd_gen();
    chrome_workspace_init();

    typedef void (*chrome_view_init_fn)(struct chrome_view_state *);
    static const chrome_view_init_fn inits[] = {
        chrome_rail_init,
        chrome_status_init,
        chrome_shortcuts_init,
        chrome_perf_hud_init,
    };
    for (size_t i = 0; i < array_len(inits); ++i) {
        struct chrome_view_state vs = {0};
        inits[i](&vs);
        chrome_register(&vs);
    }

    chrome_reset();

    if (opts.user_cfg) (void) chrome_cmd_config_load(nullptr);
    chrome.cmd_gen = ui_cmd_gen();
}

void chrome_close(void)
{
    chrome.init = false;
    ui_overlay_clear();

    for (enum chrome_view view = 1; view < chrome_view_len; ++view) {
        struct chrome_view_state *state = chrome.views + view;
        if (state->view != view) continue;
        void (*free_fn)(void *) = state->fn.free;
        void *view_state = state->state;
        *state = (struct chrome_view_state) {0};
        if (free_fn) free_fn(view_state);
    }

    chrome_workspace_close();
    chrome_cmd_close();
    ui_set_log_fn(nullptr, nullptr);
    ui_close();
    session_close();
    chrome = (typeof(chrome)) {0};
}

void *chrome_state(enum chrome_view view)
{
    assert(view > 0 && view < chrome_view_len);
    assert(chrome.views[view].view == view && chrome.views[view].state);
    return chrome.views[view].state;
}

enum chrome_view chrome_slot(enum chrome_slot slot)
{
    size_t ix = u64_ctz(slot);
    assert(u64_pop(slot) == 1 && ix < chrome_slot_len);
    return chrome.slots[ix];
}

bool chrome_view_exists(enum chrome_view view)
{
    return view > chrome_view_nil && view < chrome_view_len && chrome.views[view].view == view;
}

struct ui_panel *chrome_cursor_panel(void)
{
    return chrome.cursor_panel;
}

void chrome_set_level_renderer(io_level_render_fn fn, void *ctx)
{
    chrome.level_renderer.fn = fn;
    chrome.level_renderer.ctx = ctx;
}

io_level_render_fn chrome_level_renderer(void **out_ctx)
{
    if (out_ctx) *out_ctx = chrome.level_renderer.ctx;
    return chrome.level_renderer.fn;
}

void chrome_set_draft_settler(chrome_draft_settle_fn fn, void *ctx)
{
    chrome.draft_settler.fn = fn;
    chrome.draft_settler.ctx = ctx;
}

bool chrome_render_map_thumb(uint32_t max_px, u8_arr *out_webp)
{
    if (!out_webp) return false;
    arr_clear(out_webp);
    if (!engine_has_gl() || !max_px) return false;

    void *ctx = nullptr;
    io_level_render_fn render_fn = chrome_level_renderer(&ctx);
    const struct map *m = session_map();
    if (!render_fn || !m) return false;

    struct bbox bounds = map_grid_bounds(&m->grid);
    double bw = bounds.x1 - bounds.x0;
    double bh = bounds.y1 - bounds.y0;
    if (bbox_empty(bounds) || !f64_is_pos(bw) || !f64_is_pos(bh))
        return false;

    uint32_t cap = locus_min(max_px, (uint32_t) 4096U);
    double scale = (double) cap / locus_max(bw, bh);
    uint32_t dst_w = (uint32_t) locus_bound(llround(bw * scale), (long long) 1, (long long) cap);
    uint32_t dst_h = (uint32_t) locus_bound(llround(bh * scale), (long long) 1, (long long) cap);

    map_id lvl_id = m->active_level;
    if (lvl_id == map_id_nil && m->levels.len > 0) lvl_id = m->levels.v[0].id;
    if (lvl_id == map_id_nil) return false;

    locus_cleanup(image_free) struct image img = {0};
    if (!render_fn(ctx, m, lvl_id, bounds, make_dim((unit) dst_w, (unit) dst_h),
                   m->grid.visible && session_grid(), session_lighting(), false, &img))
    {
        return false;
    }

    locus_cleanup(image_buf_free) struct image_buf webp = image_encode(
            &img, (struct image_opts) { .format = image_format_webp, .quality = 85 });
    if (!webp.data || !webp.len) return false;

    arr_append(out_webp, webp.data, webp.len);
    return true;
}

bool chrome_is_user_cfg(void)
{
    return chrome.init && chrome.user_cfg;
}

bool chrome_close_req(void *)
{
    if (!chrome.init) return true;
    return chrome_file_can_close_now();
}

struct ui_panel *chrome_drawer_alloc(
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

void chrome_sync_view(enum chrome_view view)
{
    assert(view > chrome_view_nil && view < chrome_view_len);
    struct chrome_view_state *state = chrome.views + view;
    assert(state->view == view);
    chrome_flush_sync(state);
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

static void chrome_clamp_resizing_drawer(enum chrome_slot slot, unit max_w)
{
    enum chrome_view view = chrome_slot(slot);
    if (!view || view >= chrome_view_len) return;
    struct ui_panel *p = chrome.views[view].panel;
    if (!p || p->drag.mode != ui_panel_drag_resize) return;
    if (max_w > 0 && p->w.size.w > max_w)
        ui_panel_resize(p, make_dim(max_w, 0));
}

static bool chrome_slotless_visible(const struct chrome_view_state *s)
{
    return s->panel ? s->panel->visible : s->visible;
}

static bool chrome_view_visible(enum chrome_view view)
{
    if (!view) return false;
    const struct chrome_view_state *state = chrome.views + view;
    if (state->view != view) return false;
    if (state->modal) return ui_modal_is_open(state->modal);
    if (state->panel) return state->panel->visible;
    if (state->slots) {
        for (enum chrome_slot slots = state->slots; slots; slots &= slots - 1) {
            if (chrome.slots[u64_ctz(slots)] == view) return true;
        }
        return false;
    }
    return chrome_slotless_visible(state);
}

bool chrome_visible(enum chrome_view view)
{
    return view > chrome_view_nil && view < chrome_view_len && chrome_view_visible(view);
}

static struct rect chrome_chrome_and_canvas(
        struct rect win, struct rect *rail_out, struct rect *status_out)
{
    bool st_vis = chrome_view_visible(chrome_view_status);
    unit st_h = st_vis ? locus_min(chrome_st.status.h, locus_max(win.h, (unit) 0)) : 0;
    unit above_h = locus_max(win.h - st_h, (unit) 0);
    *status_out = st_vis ? make_rect(win.x, win.y + above_h, win.w, st_h) : rect_nil();

    bool rail_vis = chrome_view_visible(chrome_view_rail);
    unit rail_w = rail_vis ? locus_min(chrome_st.rail.w, locus_max(win.w, (unit) 0)) : 0;
    *rail_out = rail_vis ? make_rect(win.x, win.y, rail_w, above_h) : rect_nil();

    return make_rect(
            win.x + rail_w, win.y, locus_max(win.w - rail_w, (unit) 0), above_h);
}

static bool chrome_view_hits_point(enum chrome_view view, struct pos p);

static void chrome_event_view(enum chrome_view view, bool occluded)
{
    if (!view) return;
    struct chrome_view_state *state = chrome.views + view;
    if (state->view != view) return;

    bool pop_skip = false;
    if (state->panel) {
        state->panel->occluded = occluded;
        switch (ui_panel_event(state->panel))
        {
        case ui_panel_ev_close: { chrome_hide(view); return; }
        case ui_panel_ev_skip: {
            if (!state->panel->visible || !ui_color_is_open_for_panel(state->panel))
                return;
            pop_skip = true;
            break;
        }
        default: { break; }
        }
    }

    chrome_flush_sync(state);

    if (state->fn.event)
        state->fn.event(state->state);
    if (state->panel && !pop_skip) ui_panel_event_consume(state->panel);
}

static void chrome_workspace_debug_dump(void);

void chrome_event(void)
{
    engine_perf_scope(engine_perf_stage_events_ui, false);
    session_tick();
    uint32_t cmd_gen = ui_cmd_gen();
    if (cmd_gen != chrome.cmd_gen) {
        chrome.cmd_gen = cmd_gen;
        chrome_fanout_topics(chrome_topic_cmds);
    }
    chrome_flush_open_modals();

    // Intercept F12 before overlays/modals/text-edit so debug dumps work everywhere.
    if (ui_shortcut_match(ui_cmd_shortcut(chrome_cmd_debug_screenshot)))
        chrome_workspace_debug_dump();

    ui_tooltip_unset();
    ui_overlay_event();
    chrome_workspace_poll_background();
    if (ui_overlay_has_modal()) return;

    if (!ui_scope_is_active(chrome_scope_editor_text_edit))
        (void) ui_cmd_dispatch();

    chrome_event_view(chrome_view_perf_hud, false);
    bool hud_hit = chrome_view_hits_point(chrome_view_perf_hud, ev_mouse_pos());

    chrome_event_view(chrome_view_rail, false);
    chrome_event_view(chrome_view_status, false);
    chrome_event_view(chrome.slots[u64_ctz(chrome_slot_left)], hud_hit);
    chrome_event_view(chrome.slots[u64_ctz(chrome_slot_right)], hud_hit);

    struct rect rail_r = rect_nil(), st_r = rect_nil();
    struct rect canvas_r = chrome_chrome_and_canvas(engine_area(), &rail_r, &st_r);
    chrome_clamp_resizing_drawer(chrome_slot_left, canvas_r.w);
    chrome_clamp_resizing_drawer(chrome_slot_right, canvas_r.w);

    chrome_event_view(chrome.slots[u64_ctz(chrome_slot_back)], hud_hit);
    chrome_workspace_event();
}

static bool chrome_view_hits_point(enum chrome_view view, struct pos p)
{
    if (!chrome_view_visible(view)) return false;
    const struct chrome_view_state *state = chrome.views + view;
    if (state->panel) return rect_contains(state->panel->w.r, p);
    return state->fn.elem && rect_contains(state->fn.elem(state->state, str_lit("panel")), p);
}

bool chrome_point_occluded(struct pos p)
{
    if (ui_overlay_active()) return true;
    if (chrome_view_hits_point(chrome_view_perf_hud, p)) return true;
    if (chrome_view_hits_point(chrome_view_rail, p)) return true;
    if (chrome_view_hits_point(chrome_view_status, p)) return true;
    if (chrome_view_hits_point(chrome.slots[u64_ctz(chrome_slot_left)], p)) return true;
    if (chrome_view_hits_point(chrome.slots[u64_ctz(chrome_slot_right)], p)) return true;
    return false;
}

static unit chrome_drawer_want_w(enum chrome_view view)
{
    if (!chrome_view_visible(view)) return 0;
    const struct chrome_view_state *state = chrome.views + view;
    unit w = (state->panel && state->panel->w.size.w > 0)
        ? state->panel->w.size.w : chrome_st.drawer.default_w;
    return locus_max(w, (unit) 0);
}

static void chrome_layout_drawer_widths(
        struct rect canvas_r, enum chrome_view left_v, enum chrome_view right_v,
        unit *left_w_out, unit *right_w_out)
{
    unit left_w = locus_min(chrome_drawer_want_w(left_v), canvas_r.w);
    unit right_w = locus_min(chrome_drawer_want_w(right_v), canvas_r.w);
    if (left_w > 0 && right_w > 0 && left_w + right_w > canvas_r.w) {
        unit sum = left_w + right_w;
        left_w = (unit) (((int64_t) left_w * canvas_r.w) / sum);
        right_w = canvas_r.w - left_w;
    }
    if (left_w_out) *left_w_out = left_w;
    if (right_w_out) *right_w_out = right_w;
}

static void chrome_canvas_and_right(struct rect *canvas_out, unit *right_w_out)
{
    struct rect rail_r = rect_nil(), st_r = rect_nil();
    struct rect canvas_r = chrome_chrome_and_canvas(engine_area(), &rail_r, &st_r);
    enum chrome_view left_v = chrome.slots[u64_ctz(chrome_slot_left)];
    enum chrome_view right_v = chrome.slots[u64_ctz(chrome_slot_right)];
    chrome_layout_drawer_widths(canvas_r, left_v, right_v, nullptr, right_w_out);
    if (canvas_out) *canvas_out = canvas_r;
}

static void chrome_render_view(
        enum chrome_view view, struct rect panel_rect,
        struct ui_panel **cursor_panel, bool occluded)
{
    if (!chrome_view_visible(view)) return;
    struct chrome_view_state *state = chrome.views + view;

    chrome_flush_sync(state);

    struct rect inner = panel_rect;
    if (state->panel) {
        state->panel->occluded = occluded;
        if (state->fn.layout) state->fn.layout(state->state, panel_rect);
        ui_panel_render(state->panel, panel_rect);
        inner = ui_panel_content_rect(state->panel, panel_rect);
        if (!occluded && rect_contains(state->panel->w.r, ev_mouse_pos()))
            *cursor_panel = state->panel;
    }
    if (state->fn.render) state->fn.render(state->state, inner);
}

void chrome_render(void)
{
    struct rect win = engine_area();
    struct ui_panel *cursor_panel = nullptr;

    enum chrome_view left_v = chrome.slots[u64_ctz(chrome_slot_left)];
    enum chrome_view right_v = chrome.slots[u64_ctz(chrome_slot_right)];
    enum chrome_view back_v = chrome.slots[u64_ctz(chrome_slot_back)];

    struct rect rail_r = rect_nil(), st_r = rect_nil();
    struct rect canvas_r = chrome_chrome_and_canvas(win, &rail_r, &st_r);

    unit left_w = 0, right_w = 0;
    chrome_layout_drawer_widths(canvas_r, left_v, right_v, &left_w, &right_w);

    struct rect left_r = chrome_view_visible(left_v)
        ? make_rect(canvas_r.x, canvas_r.y, left_w, canvas_r.h) : rect_nil();
    struct rect right_r = chrome_view_visible(right_v)
        ? make_rect(win.x + win.w - right_w, canvas_r.y, right_w, canvas_r.h) : rect_nil();
    struct rect hud_area = make_rect(
            canvas_r.x, canvas_r.y,
            locus_max(canvas_r.w - right_w, (unit) 0), canvas_r.h);
    bool hud_hit = chrome_view_hits_point(chrome_view_perf_hud, ev_mouse_pos());

    chrome_render_view(back_v, canvas_r, &cursor_panel, hud_hit);

    {
        engine_perf_scope(engine_perf_stage_events_ui, false);
        {
            render_layer_push_max();
            chrome_render_view(chrome_view_rail, rail_r, &cursor_panel, false);
            chrome_render_view(chrome_view_status, st_r, &cursor_panel, false);
            chrome_render_view(left_v, left_r, &cursor_panel, hud_hit);
            chrome_render_view(right_v, right_r, &cursor_panel, hud_hit);
            render_layer_pop();
        }

        {
            render_layer_push_max();
            chrome_render_view(chrome_view_perf_hud, hud_area, &cursor_panel, false);
            render_layer_pop();
        }

        chrome_flush_open_modals();
        ui_overlay_render();

        {
            render_layer_push_max();
            ui_tooltip_render();
            render_layer_pop();
        }
    }

    chrome.cursor_panel = cursor_panel;
    if (session_assets_db()) {
        assets_db_frame_end(session_assets_db());
        chrome_workspace_check_vram_notice();
    }
    session_clear_dirty();
}


// -----------------------------------------------------------------------------
// visibility & element lookup
// -----------------------------------------------------------------------------

static void chrome_sync_canvas_scope(enum chrome_view view, bool active)
{
    if (!view || view >= chrome_view_len) return;
    ui_scope_t scope = chrome.views[view].scope;
    const struct ui_scope_info *sp = ui_scope_info(scope);
    if (!sp || sp->kind != ui_scope_kind_canvas) return;

    if (active) ui_scope_set_canvas(scope);
    else if (ui_scope_is_active(scope)) ui_scope_set_canvas(ui_scope_nil);
}

static void chrome_call_show(struct chrome_view_state *state, uint64_t arg)
{
    if (state->fn.show_arg) state->fn.show_arg(state->state, arg);
    else if (state->fn.show) state->fn.show(state->state);
}

static void chrome_hide_state(enum chrome_view view, struct chrome_view_state *state)
{
    ui_tooltip_unset();
    state->visible = false;
    if (state->fn.hide) state->fn.hide(state->state);
    if (state->modal) ui_modal_close(state->modal);
    else if (state->panel) ui_panel_hide(state->panel);
    chrome_sync_canvas_scope(view, false);
}

void chrome_reset(void)
{
    for (size_t i = ui_overlay_count(); i > 0; --i) {
        size_t idx = i - 1U;
        if (idx >= ui_overlay_count()) continue;
        const void *ctx = ui_overlay_at(idx);
        for (enum chrome_view view = 1; view < chrome_view_len; ++view) {
            struct chrome_view_state *state = chrome.views + view;
            if (state->view == view && state->modal == ctx) {
                chrome_hide(view);
                break;
            }
        }
    }

    for (size_t i = 0; i < chrome_slot_len; ++i) {
        if (chrome.slots[i]) chrome_hide(chrome.slots[i]);
    }

    for (enum chrome_view view = 1; view < chrome_view_len; ++view) {
        struct chrome_view_state *state = chrome.views + view;
        if (state->view == view && !state->slots && !state->modal && state->no_auto_show)
            chrome_hide(view);
    }

    ui_overlay_clear();
    ui_capture_clear();
    ui_tooltip_unset();
    ui_focus_reset();
    ui_cmd_reset_scopes();
    chrome.cursor_panel = nullptr;
    chrome_workspace_reset();

    enum chrome_view default_back = chrome_view_nil;
    for (enum chrome_view view = 1; view < chrome_view_len; ++view) {
        struct chrome_view_state *state = chrome.views + view;
        if (state->view != view) continue;
        if (!state->slots && !state->modal && !state->no_auto_show)
            chrome_show(view);
        if (state->default_back)
            default_back = view;
    }

    if (default_back) chrome_show(default_back);
}

static void chrome_show_modal(struct chrome_view_state *state, uint64_t arg)
{
    if (ui_modal_is_open(state->modal)) return;
    ui_menu_close_popup();
    ui_color_close_popup();
    chrome_status_close_popups();
    chrome_flush_sync(state);
    if (!ui_modal_open(state->modal)) return;
    chrome_call_show(state, arg);
}

static void chrome_place_slot(
        enum chrome_view view, struct chrome_view_state *state,
        enum chrome_slot slot, enum chrome_view *entry, uint64_t arg)
{
    enum chrome_view old_view = *entry;
    if (old_view) {
        *entry = chrome_view_nil;
        chrome_hide_state(old_view, chrome.views + old_view);
        if (*entry != chrome_view_nil || state->view != view) return;
    }

    *entry = view;
    chrome_sync_canvas_scope(view, true);
    chrome_workspace_on_slot_change(slot, old_view, view);
    if (*entry != view || state->view != view) return;

    if (state->panel) ui_panel_show(state->panel);
    chrome_flush_sync(state);
    if (*entry != view || state->view != view) return;

    chrome_call_show(state, arg);
    chrome_fanout_topics(chrome_topic_slots);
}

void chrome_show_arg(enum chrome_view view, uint64_t arg)
{
    assert(view > 0 && view < chrome_view_len);
    struct chrome_view_state *state = chrome.views + view;
    assert(state->view == view);

    if (state->modal) { chrome_show_modal(state, arg); return; }

    if (!state->slots) {
        if (chrome_slotless_visible(state)) {
            chrome_flush_sync(state);
            if (state->view != view || !chrome_slotless_visible(state)) return;
            if (arg && state->fn.show_arg) state->fn.show_arg(state->state, arg);
            return;
        }
        if (state->panel) ui_panel_show(state->panel);
        state->visible = true;
        chrome_flush_sync(state);
        if (state->view != view || !chrome_slotless_visible(state)) return;
        chrome_call_show(state, arg);
        if (state->view == view && chrome_slotless_visible(state))
            chrome_sync_canvas_scope(view, true);
        return;
    }

    enum chrome_slot target_slot = chrome_slot_nil;
    enum chrome_view *target = nullptr;
    for (enum chrome_slot slots = state->slots; slots; slots &= slots - 1) {
        enum chrome_view *entry = chrome.slots + u64_ctz(slots);
        if (*entry == view) {
            chrome_flush_sync(state);
            if (state->view == view && *entry == view && arg && state->fn.show_arg)
                state->fn.show_arg(state->state, arg);
            return;
        }
        if (!*entry && !target) {
            target = entry;
            target_slot = (enum chrome_slot) (1U << u64_ctz(slots));
        }
    }

    if (!target) {
        target_slot = (enum chrome_slot) (1U << u64_ctz(state->slots));
        target = chrome.slots + u64_ctz(state->slots);
    }
    chrome_place_slot(view, state, target_slot, target, arg);
}

void chrome_show(enum chrome_view view)
{
    chrome_show_arg(view, 0);
}

void chrome_show_slot(enum chrome_view view, enum chrome_slot slot)
{
    assert(view > 0 && view < chrome_view_len);
    if (!slot) { chrome_show(view); return; }
    assert(u64_pop(slot) == 1);

    struct chrome_view_state *state = chrome.views + view;
    assert(state->view == view);
    assert((state->slots & slot) == slot);

    for (enum chrome_slot slots = state->slots; slots; slots &= slots - 1) {
        enum chrome_slot s = (enum chrome_slot) (1U << u64_ctz(slots));
        enum chrome_view *entry = chrome.slots + u64_ctz(slots);
        if (*entry != view) continue;
        if (s == slot) {
            chrome_flush_sync(state);
            return;
        }
        *entry = chrome_view_nil;
        chrome_hide_state(view, state);
        chrome_workspace_on_slot_change(s, view, chrome_view_nil);
        chrome_fanout_topics(chrome_topic_slots);
    }

    chrome_place_slot(view, state, slot, chrome.slots + u64_ctz(slot), 0);
}

void chrome_hide(enum chrome_view view)
{
    assert(view > 0 && view < chrome_view_len);
    struct chrome_view_state *state = chrome.views + view;
    assert(state->view == view);

    if (state->modal) {
        if (!ui_modal_is_open(state->modal)) return;
        chrome_hide_state(view, state);
        return;
    }

    if (!state->slots) {
        if (!chrome_slotless_visible(state)) return;
        chrome_hide_state(view, state);
        return;
    }

    for (enum chrome_slot slots = state->slots; slots; slots &= slots - 1) {
        enum chrome_slot s = (enum chrome_slot) (1U << u64_ctz(slots));
        enum chrome_view *slot = chrome.slots + u64_ctz(slots);
        if (*slot != view) continue;

        *slot = chrome_view_nil;
        chrome_hide_state(view, state);
        chrome_workspace_on_slot_change(s, view, chrome_view_nil);
        chrome_fanout_topics(chrome_topic_slots);
        return;
    }
}

void chrome_toggle(enum chrome_view view)
{
    assert(view > 0 && view < chrome_view_len);
    struct chrome_view_state *state = chrome.views + view;
    assert(state->view == view);

    if (state->modal) {
        if (ui_modal_is_open(state->modal)) chrome_hide(view);
        else chrome_show(view);
        return;
    }

    if (!state->slots) {
        if (chrome_slotless_visible(state)) chrome_hide(view);
        else chrome_show(view);
        return;
    }

    for (enum chrome_slot slots = state->slots; slots; slots &= slots - 1) {
        if (chrome.slots[u64_ctz(slots)] == view) {
            chrome_hide(view);
            return;
        }
    }

    chrome_show(view);
}

static bool chrome_view_is_active(const struct chrome_view_state *state, enum chrome_view view)
{
    if (state->view != view) return false;
    if (state->modal) return ui_modal_is_open(state->modal);
    if (state->panel && !state->panel->visible) return false;

    if (state->slots) {
        for (enum chrome_slot slots = state->slots; slots; slots &= slots - 1) {
            if (chrome.slots[u64_ctz(slots)] == view) return true;
        }
        return false;
    }
    return chrome_slotless_visible(state);
}

struct rect chrome_elem_rect(enum chrome_view view, struct str elem)
{
    if (!view || view >= chrome_view_len) return rect_nil();

    struct chrome_view_state *state = chrome.views + view;
    if (!chrome_view_is_active(state, view)) return rect_nil();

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

bool chrome_elem_pos(enum chrome_view view, struct str elem, struct pos *out)
{
    assert(out);
    struct rect r = chrome_elem_rect(view, elem);
    if (r.w <= 0 || r.h <= 0) return false;

    *out = make_pos(r.x + r.w / 2, r.y + r.h / 2);
    return true;
}

void chrome_elem_list(enum chrome_view view, ui_id_arr *out)
{
    assert(out);
    if (!view || view >= chrome_view_len) return;

    struct chrome_view_state *state = chrome.views + view;
    if (!chrome_view_is_active(state, view)) return;

    if (state->modal) ui_modal_list_ids(state->modal, out);
    else if (state->panel) ui_panel_list_ids(state->panel, out);
    if (state->fn.elem_list) state->fn.elem_list(state->state, out);
}


// -----------------------------------------------------------------------------
// log
// -----------------------------------------------------------------------------

void chrome_log_msg(enum status_type type, const char *msg, size_t len)
{
    if (!chrome.init) return;

    const char *prefix = nullptr;
    switch (type)
    {
    case st_info:  { prefix = "inf"; break; }
    case st_warn:  { prefix = "wrn"; break; }
    case st_error: { prefix = "err"; break; }
    default:       { assert(false); }
    }

    struct str s = make_str_cstr_n(msg, len);
    chrome_status_log(type, s);
    if (type != st_info || locus_verbose()) {
        fprintf(stderr, "<%s> %.*s\n", prefix,
                (int) locus_min(s.len, (size_t) INT_MAX), s.str ? s.str : "");
    }
}

void chrome_logv(enum status_type type, const char *fmt, va_list args)
{
    static char msg[256] = {0};
    ssize_t len = vsnprintf(msg, sizeof(msg), fmt, args);
    assert(len >= 0);
    chrome_log_msg(type, msg, len);
}

void chrome_log(enum status_type type, const char *fmt, ...)
{
    va_list args = {0};
    va_start(args, fmt);
    chrome_logv(type, fmt, args);
    va_end(args);
}
