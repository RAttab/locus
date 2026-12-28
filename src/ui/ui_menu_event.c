/* ui_menu_event.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// search & focus helpers
// -----------------------------------------------------------------------------

static void ui_menu_search_sync(void)
{
    strbuf_set(&ui_menu.search.prev, strbuf_str(&ui_menu.search.in.buf));
    ui_menu_shrink_depth(1);

    struct ui_menu_pane *p = &ui_menu.panes.v[0];
    p->content_h = ui_menu_pane_content_h(0);
    struct rect list_inner = ui_menu_pane_list_rect(0, false);
    ui_scroll_set_area(&p->scroll, list_inner, make_dim(list_inner.w, p->content_h));
    ui_scroll_to(&p->scroll, 0, 0);
    p->hover_ix = ui_menu_step_selectable(0, ui_menu_nil, 1);
}

static bool ui_menu_step_key(uint32_t pane_ix, uint16_t key, bool allow_home_end)
{
    struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    struct rect vp = ui_scroll_viewport(&p->scroll);
    size_t page_rows = (size_t) locus_max(vp.h / ui_menu.s->row.h, (unit) 1);

    uint32_t next = ui_menu_nil;
    switch (key)
    {
    case ev_key_up:        { next = ui_menu_step_selectable(pane_ix, p->hover_ix, -1); break; }
    case ev_key_down:      { next = ui_menu_step_selectable(pane_ix, p->hover_ix, 1); break; }
    case ev_key_page_up:   { next = ui_menu_step_page(pane_ix, p->hover_ix, -1, page_rows); break; }
    case ev_key_page_down: { next = ui_menu_step_page(pane_ix, p->hover_ix, 1, page_rows); break; }
    case ev_key_home: {
        if (!allow_home_end) return false;
        next = ui_menu_step_selectable(pane_ix, ui_menu_nil, 1);
        break;
    }
    case ev_key_end: {
        if (!allow_home_end) return false;
        next = ui_menu_step_selectable(pane_ix, ui_menu_nil, -1);
        break;
    }
    default: { return false; }
    }

    p->hover_ix = next;
    ui_menu_ensure_visible(pane_ix, next);
    return true;
}

static void ui_menu_search_nav_keys(void)
{
    uint32_t pane_ix = ui_menu.open.panes[ui_menu.open.depth - 1];
    ev_foreach_key(ev) {
        if (ev->state == ev_state_up || !ev_mods_eq(ev->mods, ev_mods_nil))
            continue;
        if (ui_menu_step_key(pane_ix, ev->c, false))
            ev_consume_key(ev);
    }
}


// -----------------------------------------------------------------------------
// overlay ops
// -----------------------------------------------------------------------------

static void ui_menu_overlay_dismiss(void *)
{
    ui_menu_reset_open();
    ui_menu.result = (typeof(ui_menu.result)) {0};
}

static ssize_t ui_menu_pane_at(struct pos pos)
{
    for (size_t d = ui_menu.open.depth; d > 0; --d) {
        uint32_t pane_ix = ui_menu.open.panes[d - 1];
        if (rect_contains(ui_menu.panes.v[pane_ix].rect, pos))
            return (ssize_t) (d - 1);
    }
    return -1;
}

static bool ui_menu_overlay_hit(void *, struct pos p)
{
    return ui_menu_pane_at(p) >= 0;
}

static void ui_menu_activate_item(size_t depth, uint32_t ix)
{
    if (ix == ui_menu_nil) return;
    const struct ui_menu_item *it = &ui_menu.items.v[ix];
    if (!ui_menu_item_selectable(it)) return;

    if (it->kind == ui_menu_item_sub) {
        (void) ui_menu_open_sub(depth, ix, true);
        return;
    }

    ui_menu.result = (typeof(ui_menu.result)) { .id = it->id, .owner = ui_menu.owner.ptr };
    ui_menu_close_popup();
}

static void ui_menu_update_hover(struct pos cursor, ssize_t hit_d)
{
    if (hit_d < 0) {
        uint32_t leaf = ui_menu.open.panes[ui_menu.open.depth - 1];
        ui_menu.panes.v[leaf].hover_ix = ui_menu_nil;
        return;
    }
    if (ui_menu.search.enabled && hit_d == 0 && rect_contains(ui_menu.search.in.w.r, cursor))
        return;

    size_t d = (size_t) hit_d;
    uint32_t pane_ix = ui_menu.open.panes[d];
    uint32_t ix = ui_menu_hit_item(pane_ix, cursor);
    ui_menu.panes.v[pane_ix].hover_ix = ix;

    if (ix != ui_menu_nil && ui_menu.items.v[ix].kind == ui_menu_item_sub) {
        uint32_t sub_ix = ui_menu.items.v[ix].sub_pane;
        if (d + 1 >= ui_menu.open.depth || ui_menu.open.panes[d + 1] != sub_ix)
            (void) ui_menu_open_sub(d, ix, false);
    }
    else if (ix != ui_menu_nil) {
        ui_menu_shrink_depth(d + 1);
    }
}

static void ui_menu_event_mouse(void)
{
    if (ui_menu.search.enabled && ui_capture_is(&ui_menu.search.in.w)) return;

    struct pos cursor = ev_mouse_pos();
    ssize_t hit_d = ui_menu_pane_at(cursor);

    bool scrolled = false;
    bool dragging = false;
    for (size_t d = ui_menu.open.depth; d > 0; --d) {
        struct ui_menu_pane *p = &ui_menu.panes.v[ui_menu.open.panes[d - 1]];
        if (!ui_capture_is(&p->scroll.w) && (ssize_t) (d - 1) != hit_d) continue;
        if (ui_scroll_event(&p->scroll)) scrolled = true;
        if (ui_capture_is(&p->scroll.w)) dragging = true;
    }

    if (hit_d >= 0) ev_consume_all_scroll();
    if (dragging) return;

    if (ev_mouse() != nullptr || scrolled)
        ui_menu_update_hover(cursor, hit_d);

    ev_foreach_button(ev) {
        if (!ui_menu.open.active) break;
        if (ev->button != ev_button_left) continue;
        ssize_t d = ui_menu_pane_at(cursor);
        if (d < 0) continue;
        if (ui_menu.search.enabled && d == 0 && rect_contains(ui_menu.search.in.w.r, cursor))
            continue;

        ev_consume_button(ev);
        if (ev->state == ev_state_down) {
            uint32_t ix = ui_menu_hit_item(ui_menu.open.panes[d], cursor);
            ui_menu.panes.v[ui_menu.open.panes[d]].hover_ix = ix;
            ui_menu_activate_item((size_t) d, ix);
        }
    }
}

static void ui_menu_handle_key(size_t d, uint32_t pane_ix, const struct ev_key *ev)
{
    if (ui_menu_step_key(pane_ix, ev->c, true)) {
        ev_consume_key(ev);
        return;
    }

    struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    switch (ev->c)
    {
    case ev_key_right: {
        if (p->hover_ix != ui_menu_nil) (void) ui_menu_open_sub(d, p->hover_ix, true);
        ev_consume_key(ev);
        break;
    }
    case ev_key_left: {
        if (ui_menu.open.depth > 1) ui_menu_shrink_depth(ui_menu.open.depth - 1);
        ev_consume_key(ev);
        break;
    }
    case ev_key_return:
    case ev_key_space: {
        ev_consume_key(ev);
        if (ev->c == ev_key_space) ui_widget_consume_space_text();
        ui_menu_activate_item(d, p->hover_ix);
        break;
    }
    default: { break; }
    }
}

static void ui_menu_event_keys(void)
{
    ev_foreach_key(ev) {
        if (!ui_menu.open.active) break;
        if (ev->state == ev_state_up) continue;
        if (!ev_mods_eq(ev->mods, ev_mods_nil)) continue;

        size_t d = ui_menu.open.depth - 1;
        ui_menu_handle_key(d, ui_menu.open.panes[d], ev);
    }
}

static void ui_menu_event_search(void)
{
    ui_menu_search_nav_keys();
    bool submitted = ui_input_event(&ui_menu.search.in);
    if (!str_eq(strbuf_str(&ui_menu.search.in.buf), strbuf_str(&ui_menu.search.prev)))
        ui_menu_search_sync();

    if (submitted) {
        size_t d = ui_menu.open.depth - 1;
        uint32_t pane_ix = ui_menu.open.panes[d];
        struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
        uint32_t ix = p->hover_ix;
        if (ix == ui_menu_nil || !ui_menu_item_visible(pane_ix, &ui_menu.items.v[ix]) ||
            !ui_menu_item_selectable(&ui_menu.items.v[ix])) {
            ix = ui_menu_step_selectable(pane_ix, ui_menu_nil, 1);
        }
        ui_menu_activate_item(d, ix);
        if (!ui_menu.open.active) return;
    }

    ui_menu_event_mouse();
    if (ui_menu.open.active && ui_menu.search.enabled && !ui_capture_any() &&
        ui_focus_element() != &ui_menu.search.in) {
        ui_input_focus(&ui_menu.search.in);
    }
}

static void ui_menu_sync_tooltip(void)
{
    ui_tooltip_unset();
    if (!ui_menu.open.active || !ui_menu.open.depth) return;

    ssize_t hit_d = ui_menu_pane_at(ev_mouse_pos());
    if (hit_d < 0) return;

    uint32_t pane_ix = ui_menu.open.panes[hit_d];
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    if (p->hover_ix == ui_menu_nil) return;

    const struct ui_menu_item *it = &ui_menu.items.v[p->hover_ix];
    if (strbuf_empty(&it->tooltip)) return;

    struct rect vp = ui_scroll_viewport(&p->scroll);
    struct pos mp = ev_mouse_pos();
    if (!rect_contains(vp, mp)) return;
    unit y = ui_menu_item_y(pane_ix, p->hover_ix);
    struct rect row_r = make_rect(vp.x, y, vp.w, ui_menu.s->row.h);
    if (!rect_contains(row_r, mp)) return;
    ui_tooltip_set(row_r, ui_str_s(strbuf_str(&it->tooltip)));
}

static void ui_menu_overlay_event(void *)
{
    if (!ui_menu.open.active || !ui_menu.open.depth) return;
    if (ui_menu.search.enabled) {
        ui_menu_event_search();
        ui_menu_sync_tooltip();
        return;
    }

    ui_menu_event_mouse();
    if (ui_menu.open.active) ui_menu_event_keys();
    ui_menu_sync_tooltip();
}

static const struct ui_overlay_ops ui_menu_overlay_ops = {
    .event = ui_menu_overlay_event,
    .render = ui_menu_overlay_render,
    .dismiss = ui_menu_overlay_dismiss,
    .hit = ui_menu_overlay_hit,
};
