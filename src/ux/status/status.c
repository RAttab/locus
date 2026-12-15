/* status.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_status_free(void *);
static void ux_status_hide(void *);
static void ux_status_event(void *);
static void ux_status_layout(void *, struct rect area);
static void ux_status_render(void *, struct rect area);
static struct rect ux_status_elem(void *, struct str elem);
static void ux_status_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// zoom menu & center hints/log
// -----------------------------------------------------------------------------

enum ux_status_zoom_id : uint64_t
{
    ux_status_zoom_fit = 1,
    ux_status_zoom_25,
    ux_status_zoom_50,
    ux_status_zoom_100,
    ux_status_zoom_200,
    ux_status_zoom_400,
};

static void ux_status_open_zoom_menu(struct ux_status *st)
{
    ux_status_pop_close(&st->level_pop);
    ux_status_pop_close(&st->layer_pop);

    ui_menu_begin_anchored(st, st->ui.zoom.w.r, ux_status_zoom_menu_w, true);
    ui_menu_cmd(ux_cmd_editor_zoom_fit, .text = "Fit Map");
    ui_menu_sep();
    ui_menu_item(ux_status_zoom_25,  .text = "25%");
    ui_menu_item(ux_status_zoom_50,  .text = "50%");
    ui_menu_cmd(ux_cmd_editor_zoom_100, .text = "100%");
    ui_menu_item(ux_status_zoom_200, .text = "200%");
    ui_menu_item(ux_status_zoom_400, .text = "400%");
    ui_menu_open();
}

static void ux_status_poll_zoom_menu(struct ux_status *st)
{
    uint64_t id = ui_menu_poll(st);
    if (!id) return;

    if (id == (uint64_t) ux_cmd_editor_zoom_fit) { ux_editor_zoom_fit(); return; }
    if (id == (uint64_t) ux_cmd_editor_zoom_100) { ux_editor_set_zoom(1.0); return; }

    switch ((enum ux_status_zoom_id) id)
    {
    case ux_status_zoom_25:  { ux_editor_set_zoom(0.25); break; }
    case ux_status_zoom_50:  { ux_editor_set_zoom(0.50); break; }
    case ux_status_zoom_200: { ux_editor_set_zoom(2.00); break; }
    case ux_status_zoom_400: { ux_editor_set_zoom(4.00); break; }
    default:                 { break; }
    }
}

static void ux_status_render_log(const struct ux_status *st, render_layer layer, struct rect box)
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

static void ux_status_render_hints(render_layer layer, struct rect box)
{
    ui_cmd_t hints[ux_status_hint_cap] = {0};
    size_t n = ui_cmd_active_hints(hints, array_len(hints));
    if (!n) return;

    locus_cleanup(strbuf_free) struct strbuf line = {0};
    for (size_t i = 0; i < n; ++i) {
        const struct ui_cmd_info *info = ui_cmd_info(hints[i]);
        if (!info) continue;
        struct str part = info->hint.len ? strbuf_str(&info->hint) : strbuf_str(&info->label);
        if (!part.len) continue;
        if (!strbuf_empty(&line)) strbuf_append(&line, str_lit("  \xc2\xb7  "));
        strbuf_append(&line, part);
    }
    if (strbuf_empty(&line)) return;

    struct rect text_box = make_rect(
            box.x + ui_gap_sm, box.y,
            locus_max(box.w - ui_gap_sm * 2, (unit) 0), box.h);
    ui_widget_render_text_clipped(
            layer, ui_st.font.caption, text_box, strbuf_str(&line), ui_st.fg.muted);
}


// -----------------------------------------------------------------------------
// view lifecycle & public log API
// -----------------------------------------------------------------------------

void ux_status_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_menu(make_dim(0, ui_status_h));

    struct ux_status *st = mem_alloc_t(st);
    ux_status_init_styles(st);
    panel->s = &st->panel_style;

    st->level_pop = (struct ux_status_pop) {
        .is_layer = false,
        .scroll = ui_scroll_new(ui_scroll_vert),
    };
    st->layer_pop = (struct ux_status_pop) {
        .is_layer = true,
        .scroll = ui_scroll_new(ui_scroll_vert),
    };

    ux_status_init_widgets(st, panel);
    ux_status_build_layout(st);
    ux_status_sync_widgets(st);

    *state = (struct ux_view_state) {
        .state = st,
        .view = ux_view_status,
        .panel = panel,
        .fn = {
            .free = ux_status_free,
            .hide = ux_status_hide,
            .event = ux_status_event,
            .layout = ux_status_layout,
            .render = ux_status_render,
            .elem = ux_status_elem,
            .elem_list = ux_status_elem_list,
        },
    };
}

static void ux_status_free(void *state)
{
    struct ux_status *st = state;
    ux_status_pop_close(&st->level_pop);
    ux_status_pop_close(&st->layer_pop);
    if (ui_menu_is_open(st)) ui_menu_close_popup();
    ui_scroll_free(&st->level_pop.scroll);
    ui_scroll_free(&st->layer_pop.scroll);
    strbuf_free(&st->log.msg);
    ui_panel_free(st->ui.panel);
    mem_free(st);
}

static void ux_status_hide(void *state)
{
    struct ux_status *st = state;
    ux_status_pop_close(&st->level_pop);
    ux_status_pop_close(&st->layer_pop);
    if (ui_menu_is_open(st)) ui_menu_close_popup();
}

static void ux_status_event(void *state)
{
    struct ux_status *st = state;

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

    ux_status_poll_zoom_menu(st);

    if (ui_button_event(&st->ui.level))
        ux_status_pop_open(st, &st->level_pop, st->ui.level.w.r);
    if (ui_button_event(&st->ui.layer))
        ux_status_pop_open(st, &st->layer_pop, st->ui.layer.w.r);

    for (size_t i = 0; i < ux_status_tog_len; ++i) {
        if (ui_button_event(&st->ui.toggles[i])) {
            bool cur = ux_status_tog_specs[i].get();
            ux_status_tog_specs[i].set(!cur);
        }
    }

    if (ui_button_event(&st->ui.zoom))
        ux_status_open_zoom_menu(st);

    ux_status_sync_widgets(st);
}

static void ux_status_layout(void *state, struct rect)
{
    struct ux_status *st = state;
    if (st->log.active && sys_now() >= st->log.deadline)
        st->log.active = false;
    ux_status_sync_widgets(st);
}

static void ux_status_render(void *state, struct rect)
{
    struct ux_status *st = state;

    if (st->ui.center_rect.w <= 0 || st->ui.center_rect.h <= 0) return;

    render_layer layer = render_layer_push(1);
    if (st->log.active) ux_status_render_log(st, layer, st->ui.center_rect);
    else ux_status_render_hints(layer, st->ui.center_rect);
    render_layer_pop();
}

static struct rect ux_status_elem(void *state, struct str elem)
{
    const struct ux_status *st = state;
    if (str_eq(elem, str_lit("level_popover")))
        return st->level_pop.open ? st->level_pop.rect : rect_nil();
    if (str_eq(elem, str_lit("layer_popover")))
        return st->layer_pop.open ? st->layer_pop.rect : rect_nil();
    if (str_eq(elem, str_lit("menu")))
        return ui_menu_is_open(st) ? ui_menu_rect(0) : rect_nil();
    if (str_eq(elem, str_lit("center")))
        return st->ui.center_rect;
    return rect_nil();
}

static void ux_status_elem_list(void *state, ui_id_arr *out)
{
    const struct ux_status *st = state;
    static const char *const extras[] = { "level_popover", "layer_popover", "menu", "center" };
    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = ux_status_elem((void *) st, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
}

void ux_status_log_ttl(enum status_type type, struct str msg, sys_ts ttl)
{
    if (!ux_view_exists(ux_view_status)) return;
    struct ux_status *st = ux_state(ux_view_status);
    if (!st) return;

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

void ux_status_log(enum status_type type, struct str msg)
{
    sys_ts dur = (type == st_info) ? (4 * sys_sec) : (6 * sys_sec);
    ux_status_log_ttl(type, msg, dur);
}

bool ux_status_log_active(void)
{
    if (!ux_view_exists(ux_view_status)) return false;
    const struct ux_status *st = ux_state(ux_view_status);
    return st && st->log.active;
}
