/* popovers.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// geometry & hit helpers
// -----------------------------------------------------------------------------

static size_t chrome_status_pop_count(const struct chrome_status_pop *pop)
{
    const struct map *m = session_map();
    if (!m) return 0;
    if (!pop->is_layer) return m->levels.len;
    const struct map_level *lvl = map_active_level_c(m);
    return lvl ? lvl->layers.len : 0;
}

static void chrome_status_pop_layout(struct chrome_status_pop *pop)
{
    const struct map *m = session_map();
    size_t count = chrome_status_pop_count(pop);
    if (!m || !count) { pop->rect = rect_nil(); return; }

    unit max_w = 0;
    const struct font_spec font = ui_st.menu.font;
    if (!pop->is_layer) {
        for (size_t i = 0; i < m->levels.len; ++i) {
            locus_cleanup(strbuf_free) struct strbuf lbl = {0};
            strbuf_setf(&lbl, "L%zu: %.*s", i + 1U, str_fmt(strbuf_str(&m->levels.v[i].name)));
            max_w = locus_max(max_w, font_measure(font, strbuf_str(&lbl)).w);
        }
        max_w += ui_icon_sm + ui_gap_md;
    }
    else {
        const struct map_level *lvl = map_active_level_c(m);
        for (size_t i = 0; i < lvl->layers.len; ++i) {
            unit nw = font_measure(font, strbuf_str(&lvl->layers.v[i].name)).w;
            max_w = locus_max(max_w, nw);
        }
        unit slot_w = font_measure(ui_st.font.mono_sm, str_lit("[0] ")).w;
        max_w += slot_w + (ui_icon_sm + ui_gap_sm) * 2 + ui_gap_md;
    }

    unit content_h = (unit) count * ui_row_h;
    unit want_h = content_h + ui_pad_menu.h * 2;
    unit pop_h = locus_min(want_h, chrome_st.status.pop.max_h);
    unit pop_w = locus_bound(
            max_w + ui_pad_menu.w * 2 + ui_gap_md * 2,
            chrome_st.status.pop.min_w, chrome_st.status.pop.max_w);
    if (want_h > pop_h) pop_w += ui_scroll_track_w(&pop->scroll);

    struct rect area = engine_area();
    pop_w = locus_min(pop_w, locus_max(area.w - 8, (unit) 40));
    pop_h = locus_min(pop_h, locus_max(area.h - 8, (unit) 40));
    pop->rect = ui_rect_clamp_popup(pop->anchor, make_dim(pop_w, pop_h), area, true);

    struct rect inner = ui_rect_inset(pop->rect, ui_pad_menu);
    pop->scroll.step = ui_row_h * 2;
    ui_scroll_set_area(&pop->scroll, inner, make_dim(inner.w, content_h));
}

static void chrome_status_layer_icon_rects(
        struct rect row, struct rect *eye_out, struct rect *lock_out)
{
    unit sz = ui_row_h - 4;
    unit y = row.y + (row.h - sz) / 2;
    unit lock_x = row.x + row.w - ui_gap_sm - sz;
    unit eye_x = lock_x - ui_gap_xs - sz;
    *eye_out = make_rect(eye_x, y, sz, sz);
    *lock_out = make_rect(lock_x, y, sz, sz);
}


// -----------------------------------------------------------------------------
// overlay ops
// -----------------------------------------------------------------------------

static void chrome_status_pop_init(struct chrome_status_pop *pop, bool is_layer)
{
    *pop = (struct chrome_status_pop) {
        .is_layer = is_layer,
        .scroll = ui_scroll_new(ui_scroll_vert),
    };
    ui_widget_init(&pop->panel.w, dim_nil());
    pop->panel.visible = true;
    pop->scroll.w.panel = &pop->panel;
}

static void chrome_status_pop_close(struct chrome_status_pop *pop)
{
    if (!pop->open) return;
    pop->open = false;
    ui_widget_deactivate(&pop->scroll.w);
    if (ui_overlay_has(pop)) ui_overlay_pop(pop);
}

static void chrome_status_pop_dismiss(void *ctx)
{
    struct chrome_status_pop *pop = ctx;
    pop->open = false;
    ui_widget_deactivate(&pop->scroll.w);
}

static struct rect chrome_status_pop_bounds(void *ctx)
{
    const struct chrome_status_pop *pop = ctx;
    return pop->open ? pop->rect : rect_nil();
}

static void chrome_status_pop_click_row(
        struct chrome_status_pop *pop, size_t doc_ix, enum chrome_status_pop_part part)
{
    struct map *m = session_map();
    if (!m) return;

    if (!pop->is_layer) {
        if (doc_ix < m->levels.len)
            (void) session_set_active_level(m->levels.v[doc_ix].id);
        chrome_status_pop_close(pop);
        return;
    }

    const struct map_level *lvl = map_active_level_c(m);
    if (!lvl || doc_ix >= lvl->layers.len) return;
    const struct map_layer *layer = &lvl->layers.v[doc_ix];

    if (part == chrome_status_part_eye) {
        (void) session_set_layer_visible(layer->id, !layer->visible);
        return;
    }
    if (part == chrome_status_part_lock) {
        (void) session_set_layer_locked(layer->id, !layer->locked);
        return;
    }

    (void) session_set_active_layer(layer->id);
    chrome_status_pop_close(pop);
}

static void chrome_status_pop_update_hover(
        struct chrome_status_pop *pop, struct rect vp, struct pos mp, size_t count)
{
    pop->hover.row = SIZE_MAX;
    pop->hover.part = chrome_status_part_body;
    if (!rect_contains(vp, mp)) return;

    unit rel_y = mp.y - (vp.y - pop->scroll.y.off);
    if (rel_y < 0) return;

    size_t vis_ix = (size_t) (rel_y / ui_row_h);
    if (vis_ix >= count) return;

    pop->hover.row = vis_ix;
    if (!pop->is_layer) return;

    unit ry = vp.y - pop->scroll.y.off + (unit) vis_ix * ui_row_h;
    struct rect row_r = make_rect(vp.x, ry, vp.w, ui_row_h);
    struct rect eye_r = {0}, lock_r = {0};
    chrome_status_layer_icon_rects(row_r, &eye_r, &lock_r);
    if (rect_contains(eye_r, mp)) pop->hover.part = chrome_status_part_eye;
    else if (rect_contains(lock_r, mp)) pop->hover.part = chrome_status_part_lock;
}

static void chrome_status_pop_event(void *ctx)
{
    struct chrome_status_pop *pop = ctx;
    if (!pop->open) return;

    chrome_status_pop_layout(pop);
    size_t count = chrome_status_pop_count(pop);
    if (!count) { chrome_status_pop_close(pop); return; }

    if (ui_scroll_event(&pop->scroll)) ev_consume_all_scroll();
    if (ui_capture_any()) return;

    struct pos mp = ev_mouse_pos();
    struct rect vp = ui_scroll_viewport(&pop->scroll);
    chrome_status_pop_update_hover(pop, vp, mp, count);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        if (!rect_contains(vp, mp) || pop->hover.row >= count) continue;

        ev_consume_button(ev);
        size_t doc_ix = count - 1U - pop->hover.row;
        chrome_status_pop_click_row(pop, doc_ix, pop->hover.part);
        break;
    }
}

static void chrome_status_pop_render_level_row(
        render_layer layer_bg, render_layer layer_fg,
        const struct map *m, size_t doc_ix, struct rect row_r, bool hover)
{
    const struct map_level *lvl = &m->levels.v[doc_ix];
    bool active = (lvl->id == m->active_level);

    struct rgba bg = active ? (hover ? ui_st.select.hover : ui_st.select.bg)
                            : (hover ? ui_st.bg.ctrl.hover : rgba_nil());
    if (!rgba_is_nil(bg))
        render_rect(layer_bg, row_r, (struct render_rect_opts) { .fill = bg, .radius = ui_radius_row });

    unit x = row_r.x + ui_gap_sm;
    if (active) {
        ui_widget_render_icon(
                layer_fg, icon_check, icon_style_outline, row_r, x, ui_icon_sm, ui_st.accent.fg);
    }
    x += ui_icon_sm + ui_gap_sm;

    locus_cleanup(strbuf_free) struct strbuf lbl = {0};
    strbuf_setf(&lbl, "L%zu: %.*s", doc_ix + 1U, str_fmt(strbuf_str(&lvl->name)));
    unit avail = locus_max(row_r.x + row_r.w - ui_gap_sm - x, (unit) 0);
    ui_widget_render_text_clipped(
            layer_fg, ui_st.font.small, make_rect(x, row_r.y, avail, row_r.h),
            strbuf_str(&lbl), active ? ui_st.fg.strong : ui_st.fg.base);
}

static void chrome_status_pop_render_layer_row(
        render_layer layer_bg, render_layer layer_fg,
        const struct map_level *lvl, size_t doc_ix, struct rect row_r,
        bool hover, enum chrome_status_pop_part hover_part)
{
    const struct map_layer *l = &lvl->layers.v[doc_ix];
    bool active = (l->id == lvl->active_layer);

    struct rgba bg = active ? (hover ? ui_st.select.hover : ui_st.select.bg)
                            : (hover ? ui_st.bg.ctrl.hover : rgba_nil());
    if (!rgba_is_nil(bg))
        render_rect(layer_bg, row_r, (struct render_rect_opts) { .fill = bg, .radius = ui_radius_row });

    struct rect eye_r = {0}, lock_r = {0};
    chrome_status_layer_icon_rects(row_r, &eye_r, &lock_r);

    unit x = row_r.x + ui_gap_sm;
    char slot_buf[8] = {0};
    if (l->slot > 0) snprintf(slot_buf, sizeof(slot_buf), "[%u]", l->slot == 10 ? 0U : l->slot);
    else snprintf(slot_buf, sizeof(slot_buf), "[-]");
    struct str slot_s = make_str_cstr(slot_buf);
    unit slot_w = font_measure(ui_st.font.mono_sm, slot_s).w;
    ui_widget_render_text_clipped(
            layer_fg, ui_st.font.mono_sm, make_rect(x, row_r.y, slot_w + 2, row_r.h),
            slot_s, active ? ui_st.accent.fg : ui_st.fg.muted);
    x += slot_w + ui_gap_sm;

    unit text_w = locus_max(eye_r.x - ui_gap_sm - x, (unit) 0);
    struct rgba name_fg = !l->visible ? ui_st.fg.disabled
        : (active ? ui_st.fg.strong : ui_st.fg.base);
    ui_widget_render_text_clipped(
            layer_fg, ui_st.font.small, make_rect(x, row_r.y, text_w, row_r.h),
            strbuf_str(&l->name), name_fg);

    bool eye_hov = hover && hover_part == chrome_status_part_eye;
    bool lock_hov = hover && hover_part == chrome_status_part_lock;
    if (eye_hov)
        render_rect(layer_bg, eye_r, (struct render_rect_opts) { .fill = ui_st.bg.ctrl.base, .radius = ui_radius_row });
    if (lock_hov)
        render_rect(layer_bg, lock_r, (struct render_rect_opts) { .fill = ui_st.bg.ctrl.base, .radius = ui_radius_row });

    struct rgba eye_fg = eye_hov ? ui_st.fg.strong
        : (l->visible ? ui_st.fg.base : ui_st.fg.disabled);
    struct rgba lock_fg = lock_hov ? ui_st.fg.strong
        : (l->locked ? ui_st.status.warn : ui_st.fg.muted);
    ui_widget_render_icon(
            layer_fg, l->visible ? icon_eye : icon_eye_off, icon_style_outline,
            eye_r, eye_r.x + (eye_r.w - ui_icon_sm) / 2, ui_icon_sm, eye_fg);
    ui_widget_render_icon(
            layer_fg, l->locked ? icon_lock : icon_lock_open, icon_style_outline,
            lock_r, lock_r.x + (lock_r.w - ui_icon_sm) / 2, ui_icon_sm, lock_fg);
}

static void chrome_status_pop_render(void *ctx)
{
    struct chrome_status_pop *pop = ctx;
    if (!pop->open) return;

    const struct map *m = session_map();
    size_t count = chrome_status_pop_count(pop);
    if (!m || !count) return;

    render_layer layer_bg = render_layer_push(3);
    render_layer layer_row = layer_bg + 1;
    render_layer layer_fg = layer_bg + 2;

    render_rect(layer_bg, pop->rect, (struct render_rect_opts) {
        .fill = ui_st.bg.panel,
        .stroke = ui_st.border.strong,
        .stroke_width = 1.0f,
        .radius = ui_radius_popup,
    });

    struct rect vp = ui_scroll_viewport(&pop->scroll);
    const struct map_level *lvl = pop->is_layer ? map_active_level_c(m) : nullptr;
    if (vp.w > 0 && vp.h > 0) {
        render_clip_push(vp);
        unit y = vp.y - pop->scroll.y.off;
        for (size_t vis_ix = 0; vis_ix < count; ++vis_ix, y += ui_row_h) {
            if (y + ui_row_h <= vp.y || y >= vp.y + vp.h) continue;
            size_t doc_ix = count - 1U - vis_ix;
            struct rect row_r = make_rect(vp.x, y, vp.w, ui_row_h);
            bool hover = (vis_ix == pop->hover.row);
            if (!pop->is_layer)
                chrome_status_pop_render_level_row(layer_row, layer_fg, m, doc_ix, row_r, hover);
            else if (lvl)
                chrome_status_pop_render_layer_row(
                        layer_row, layer_fg, lvl, doc_ix, row_r, hover, pop->hover.part);
        }
        render_clip_pop();
    }

    ui_scroll_render(&pop->scroll);
    render_layer_pop();
}

static const struct ui_overlay_ops chrome_status_pop_ops = {
    .event = chrome_status_pop_event,
    .render = chrome_status_pop_render,
    .dismiss = chrome_status_pop_dismiss,
    .bounds = chrome_status_pop_bounds,
};

static void chrome_status_pop_open(
        struct chrome_status *st, struct chrome_status_pop *pop, struct rect anchor)
{
    if (pop->open) { chrome_status_pop_close(pop); return; }
    chrome_status_pop_close(&st->pop.level);
    chrome_status_pop_close(&st->pop.layer);
    if (ui_menu_is_open(st)) ui_menu_close_popup();

    pop->anchor = anchor;
    pop->hover.row = SIZE_MAX;
    pop->hover.part = chrome_status_part_body;
    ui_scroll_to(&pop->scroll, 0, 0);
    chrome_status_pop_layout(pop);
    if (rect_is_nil(pop->rect)) return;

    pop->open = ui_overlay_push(ui_overlay_popup, &chrome_status_pop_ops, pop, &pop->panel);
}
