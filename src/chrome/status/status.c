/* status.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void chrome_status_free(void *);
static void chrome_status_hide(void *);
static void chrome_status_sync(void *, uint32_t dirty);
static void chrome_status_event(void *);
static void chrome_status_layout(void *, struct rect area);
static void chrome_status_render(void *, struct rect area);
static struct rect chrome_status_elem(void *, struct str elem);
static void chrome_status_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// zoom menu & center hints/log
// -----------------------------------------------------------------------------

enum chrome_status_zoom_id : uint64_t
{
    chrome_status_zoom_fit = 1,
    chrome_status_zoom_25,
    chrome_status_zoom_50,
    chrome_status_zoom_100,
    chrome_status_zoom_200,
    chrome_status_zoom_400,
};

static void chrome_status_open_zoom_menu(struct chrome_status *st)
{
    chrome_status_pop_close(&st->pop.level);
    chrome_status_pop_close(&st->pop.layer);

    ui_menu_begin_anchored(
            st->ui.panel, st, st->ui.zoom.w.r, chrome_st.status.zoom_menu_w, true);
    ui_menu_cmd(chrome_cmd_editor_zoom_fit, .text = "Fit Map");
    ui_menu_sep();
    ui_menu_item(chrome_status_zoom_25,  .text = "25%");
    ui_menu_item(chrome_status_zoom_50,  .text = "50%");
    ui_menu_cmd(chrome_cmd_editor_zoom_100, .text = "100%");
    ui_menu_item(chrome_status_zoom_200, .text = "200%");
    ui_menu_item(chrome_status_zoom_400, .text = "400%");
    ui_menu_open();
}

static void chrome_status_poll_zoom_menu(struct chrome_status *st)
{
    uint64_t id = ui_menu_poll(st);
    if (!id) return;

    if (id == (uint64_t) chrome_cmd_editor_zoom_fit) { session_zoom_fit(); return; }
    if (id == (uint64_t) chrome_cmd_editor_zoom_100) { session_set_zoom(1.0); return; }

    switch ((enum chrome_status_zoom_id) id)
    {
    case chrome_status_zoom_25:  { session_set_zoom(0.25); break; }
    case chrome_status_zoom_50:  { session_set_zoom(0.50); break; }
    case chrome_status_zoom_200: { session_set_zoom(2.00); break; }
    case chrome_status_zoom_400: { session_set_zoom(4.00); break; }
    default:                 { break; }
    }
}

static void chrome_status_render_log(const struct chrome_status *st, render_layer layer, struct rect box)
{
    enum icon_id icon = icon_info;
    struct rgba fg = ui_st.fg.base;
    if (st->log.type == st_warn) {
        icon = icon_warn;
        fg = ui_st.status.warn;
    }
    else if (st->log.type == st_error) {
        icon = icon_error;
        fg = ui_st.status.error;
    }

    unit x = box.x + ui_gap_sm;
    ui_widget_render_icon(layer, icon, icon_style_outline, box, x, ui_icon_sm, fg);
    x += ui_icon_sm + ui_gap_sm;

    unit avail = locus_max(box.x + box.w - ui_gap_sm - x, (unit) 0);
    ui_widget_render_text_clipped(
            layer, ui_st.font.caption, make_rect(x, box.y, avail, box.h),
            strbuf_str(&st->log.msg), fg);
}


// -----------------------------------------------------------------------------
// view lifecycle & public log API
// -----------------------------------------------------------------------------

void chrome_status_init(struct chrome_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_menu(make_dim(0, chrome_st.status.h));

    struct chrome_status *st = mem_alloc_t(st);
    chrome_status_init_styles(st);
    panel->s = &st->style.panel;

    chrome_status_pop_init(&st->pop.level, false);
    chrome_status_pop_init(&st->pop.layer, true);

    chrome_status_init_widgets(st, panel);
    chrome_status_build_layout(st);
    chrome_status_sync_widgets(st, UINT32_MAX);

    constexpr uint32_t topics = session_topic_levels
        | session_topic_layers
        | session_topic_viewport
        | session_topic_cursor
        | session_topic_pick
        | chrome_topic_cmds
        | chrome_topic_slots;

    *state = (struct chrome_view_state) {
        .state = st,
        .view = chrome_view_status,
        .topics = topics,
        .panel = panel,
        .fn = {
            .free = chrome_status_free,
            .hide = chrome_status_hide,
            .sync = chrome_status_sync,
            .event = chrome_status_event,
            .layout = chrome_status_layout,
            .render = chrome_status_render,
            .elem = chrome_status_elem,
            .elem_list = chrome_status_elem_list,
        },
    };
}

static void chrome_status_free(void *state)
{
    struct chrome_status *st = state;
    chrome_status_pop_close(&st->pop.level);
    chrome_status_pop_close(&st->pop.layer);
    ui_scroll_free(&st->pop.level.scroll);
    ui_scroll_free(&st->pop.layer.scroll);
    strbuf_free(&st->log.msg);
    ui_panel_free(st->ui.panel);
    mem_free(st);
}

static void chrome_status_hide(void *state)
{
    struct chrome_status *st = state;
    chrome_status_pop_close(&st->pop.level);
    chrome_status_pop_close(&st->pop.layer);
}

static void chrome_status_sync(void *state, uint32_t dirty)
{
    chrome_status_sync_widgets(state, dirty);
}

static void chrome_status_event(void *state)
{
    struct chrome_status *st = state;

    if (st->log.active && sys_now() >= st->log.deadline) {
        st->log.active = false;
        engine_redraw();
    }

    if (st->log.active && st->ui.center_rect.w > 0 && ev_mouse_in(st->ui.center_rect)) {
        ev_foreach_button(ev) {
            if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
            st->log.active = false;
            ev_consume_button(ev);
            engine_redraw();
            break;
        }
    }

    chrome_status_poll_zoom_menu(st);

    if (ui_button_event(&st->ui.level))
        chrome_status_pop_open(st, &st->pop.level, st->ui.level.w.r);
    if (ui_button_event(&st->ui.layer))
        chrome_status_pop_open(st, &st->pop.layer, st->ui.layer.w.r);

    for (size_t i = 0; i < chrome_status_tog_len; ++i) {
        if (ui_button_event(&st->ui.toggles[i])) {
            bool cur = chrome_status_tog_specs[i].get();
            chrome_status_tog_specs[i].set(!cur);
        }
    }

    if (ui_button_event(&st->ui.zoom))
        chrome_status_open_zoom_menu(st);
}

static void chrome_status_layout(void *state, struct rect)
{
    struct chrome_status *st = state;
    if (!st->log.active) return;
    if (sys_now() >= st->log.deadline)
        st->log.active = false;
    else
        engine_wake_at(st->log.deadline);
}

static void chrome_status_render(void *state, struct rect)
{
    struct chrome_status *st = state;

    if (st->ui.center_rect.w <= 0 || st->ui.center_rect.h <= 0) return;

    render_layer layer = render_layer_push(2);
    if (st->log.active) chrome_status_render_log(st, layer + 1, st->ui.center_rect);
    else chrome_status_render_hints(layer, layer + 1, st->ui.center_rect);
    render_layer_pop();
}

static struct rect chrome_status_elem(void *state, struct str elem)
{
    const struct chrome_status *st = state;
    if (str_eq(elem, str_lit("level_popover")))
        return st->pop.level.open ? st->pop.level.rect : rect_nil();
    if (str_eq(elem, str_lit("layer_popover")))
        return st->pop.layer.open ? st->pop.layer.rect : rect_nil();
    if (str_eq(elem, str_lit("center")))
        return st->ui.center_rect;
    return rect_nil();
}

static void chrome_status_elem_list(void *state, ui_id_arr *out)
{
    static const char *const extras[] = { "level_popover", "layer_popover", "center" };
    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = chrome_status_elem(state, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
}

void chrome_status_log_ttl(enum status_type type, struct str msg, sys_ts ttl)
{
    if (!chrome_view_exists(chrome_view_status)) return;
    struct chrome_status *st = chrome_state(chrome_view_status);

    if (!msg.len) {
        st->log.active = false;
        engine_redraw();
        return;
    }

    st->log.type = type;
    strbuf_set(&st->log.msg, msg);
    st->log.active = true;

    st->log.deadline = sys_now() + ttl;
    engine_wake_at(st->log.deadline);
    engine_redraw();
}

void chrome_status_log(enum status_type type, struct str msg)
{
    sys_ts dur = (type == st_info) ? (4 * sys_sec) : (6 * sys_sec);
    chrome_status_log_ttl(type, msg, dur);
}

bool chrome_status_log_active(void)
{
    if (!chrome_view_exists(chrome_view_status)) return false;
    const struct chrome_status *st = chrome_state(chrome_view_status);
    return st->log.active;
}

struct str chrome_status_log_str(void)
{
    if (!chrome_view_exists(chrome_view_status)) return str_nil();
    const struct chrome_status *st = chrome_state(chrome_view_status);
    return st->log.active ? strbuf_str(&st->log.msg) : str_nil();
}

void chrome_status_close_popups(void)
{
    if (!chrome_view_exists(chrome_view_status)) return;
    struct chrome_status *st = chrome_state(chrome_view_status);
    chrome_status_pop_close(&st->pop.level);
    chrome_status_pop_close(&st->pop.layer);
}

unit chrome_status_pop_scroll_y(bool is_layer)
{
    if (!chrome_view_exists(chrome_view_status)) return 0;
    const struct chrome_status *st = chrome_state(chrome_view_status);
    const struct chrome_status_pop *pop = is_layer ? &st->pop.layer : &st->pop.level;
    return pop->open ? pop->scroll.y.off : 0;
}
