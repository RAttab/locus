/* ui_scroll.c
   Rémi Attab (remi.attab@gmail.com), 12 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_scroll_style_default(struct ui_style *s)
{
    s->scroll = (struct ui_scroll_style) {
        .bg = rgba_nil(),
        .thumb = s->rgba.bg.ctrl,
        .thumb_hover = s->rgba.bg.ctrl_hover,
        .width = s->metric.scroll_w,
        .min_thumb = 24,
        .pad = 2,
        .radius = (float) s->metric.scroll_w * 0.5f,
    };
}


// -----------------------------------------------------------------------------
// scroll
// -----------------------------------------------------------------------------

struct ui_scroll ui_scroll_new_s(
        const struct ui_scroll_style *s, enum ui_scroll_axis axes)
{
    assert(s);
    return (struct ui_scroll) {
        .w = make_ui_widget(dim_nil()),
        .s = s,
        .axes = axes ? axes : ui_scroll_vert,
        .step = ui_st.metric.row_h,
    };
}

struct ui_scroll ui_scroll_new(enum ui_scroll_axis axes)
{
    return ui_scroll_new_s(&ui_st.scroll, axes);
}

void ui_scroll_free(struct ui_scroll *scroll)
{
    if (!scroll) return;
    ui_widget_free(&scroll->w);
    *scroll = (struct ui_scroll) {0};
}

static void ui_scroll_clamp(struct ui_scroll *scroll)
{
    scroll->x.off = locus_bound(scroll->x.off, (unit) 0, ui_scroll_max_x(scroll));
    scroll->y.off = locus_bound(scroll->y.off, (unit) 0, ui_scroll_max_y(scroll));
}

void ui_scroll_set_content(struct ui_scroll *scroll, struct dim content)
{
    assert(ui_widget_valid(&scroll->w));
    ui_scroll_set_area(scroll, scroll->w.r, content);
}

void ui_scroll_set_area(
        struct ui_scroll *scroll, struct rect area, struct dim content)
{
    assert(ui_widget_valid(&scroll->w));
    scroll->w.r = area;
    scroll->x.content = locus_max(content.w, (unit) 0);
    scroll->y.content = locus_max(content.h, (unit) 0);

    unit track = scroll->s->width + scroll->s->pad * 2;
    bool allow_y = (scroll->axes & ui_scroll_vert) != 0;
    bool allow_x = (scroll->axes & ui_scroll_hori) != 0;

    bool show_y = allow_y && scroll->y.content > area.h;
    unit view_w = locus_max(area.w - (show_y ? track : 0), (unit) 0);
    bool show_x = allow_x && scroll->x.content > view_w;
    unit view_h = locus_max(area.h - (show_x ? track : 0), (unit) 0);

    if (allow_y && !show_y && scroll->y.content > view_h) {
        show_y = true;
        view_w = locus_max(area.w - track, (unit) 0);
    }

    scroll->x.show = show_x && view_w > 0;
    scroll->y.show = show_y && view_h > 0;
    scroll->x.view = view_w;
    scroll->y.view = view_h;
    scroll->viewport = make_rect(area.x, area.y, view_w, view_h);

    ui_scroll_clamp(scroll);
}

void ui_scroll_by(struct ui_scroll *scroll, unit dx, unit dy)
{
    assert(ui_widget_valid(&scroll->w));
    unit ox = scroll->x.off;
    unit oy = scroll->y.off;

    if (scroll->axes & ui_scroll_hori) scroll->x.off += dx;
    if (scroll->axes & ui_scroll_vert) scroll->y.off += dy;
    ui_scroll_clamp(scroll);

    if (scroll->x.off != ox || scroll->y.off != oy)
        ui_widget_dirty(&scroll->w);
}

void ui_scroll_to(struct ui_scroll *scroll, unit x, unit y)
{
    assert(ui_widget_valid(&scroll->w));
    unit ox = scroll->x.off;
    unit oy = scroll->y.off;

    if (scroll->axes & ui_scroll_hori) scroll->x.off = x;
    if (scroll->axes & ui_scroll_vert) scroll->y.off = y;
    ui_scroll_clamp(scroll);

    if (scroll->x.off != ox || scroll->y.off != oy)
        ui_widget_dirty(&scroll->w);
}

void ui_scroll_ensure_visible(
        struct ui_scroll *scroll, unit pos, unit len, bool vertical)
{
    assert(ui_widget_valid(&scroll->w));
    struct ui_scroll_state *st = vertical ? &scroll->y : &scroll->x;
    if (st->view <= 0) return;

    unit prev = st->off;
    if (pos < st->off)
        st->off = pos;
    else if (pos + len > st->off + st->view)
        st->off = (pos + len) - st->view;

    ui_scroll_clamp(scroll);
    if (st->off != prev) ui_widget_dirty(&scroll->w);
}

void ui_scroll_page_up(struct ui_scroll *scroll)
{
    ui_scroll_by(scroll, 0, -locus_max(scroll->y.view, scroll->step));
}

void ui_scroll_page_down(struct ui_scroll *scroll)
{
    ui_scroll_by(scroll, 0, locus_max(scroll->y.view, scroll->step));
}


// -----------------------------------------------------------------------------
// event / render
// -----------------------------------------------------------------------------

static struct rect ui_scroll_thumb_rect(
        const struct ui_scroll *scroll, enum ui_scroll_axis axis)
{
    const struct ui_scroll_state *st =
        (axis == ui_scroll_vert) ? &scroll->y : &scroll->x;
    if (!st->show || st->view <= 0 || st->content <= st->view)
        return rect_nil();

    unit track = st->view;
    unit min_len = locus_min(scroll->s->min_thumb, track);
    unit thumb_len = locus_bound((track * st->view) / st->content, min_len, track);
    unit max_off = st->content - st->view;
    unit travel = track - thumb_len;
    unit thumb_off = max_off > 0 ? (travel * st->off) / max_off : 0;

    if (axis == ui_scroll_vert) {
        unit x = scroll->w.x + scroll->w.w - scroll->s->pad - scroll->s->width;
        return make_rect(x, scroll->w.y + thumb_off, scroll->s->width, thumb_len);
    }

    unit y = scroll->w.y + scroll->w.h - scroll->s->pad - scroll->s->width;
    return make_rect(scroll->w.x + thumb_off, y, thumb_len, scroll->s->width);
}

static struct rect ui_scroll_track_rect(
        const struct ui_scroll *scroll, enum ui_scroll_axis axis)
{
    unit band = scroll->s->width + scroll->s->pad * 2;
    if (axis == ui_scroll_vert) {
        if (!scroll->y.show) return rect_nil();
        return make_rect(
                scroll->w.x + scroll->w.w - band, scroll->w.y,
                band, scroll->y.view);
    }

    if (!scroll->x.show) return rect_nil();
    return make_rect(
            scroll->w.x, scroll->w.y + scroll->w.h - band,
            scroll->x.view, band);
}

static bool ui_scroll_wheel_event(struct ui_scroll *scroll)
{
    bool changed = false;
    ev_foreach_scroll(ev) {
        if (!ui_widget_hover(scroll)) continue;
        if (!f64_all_finite(ev->dx, ev->dy)) {
            ev_consume_scroll(ev);
            continue;
        }

        unit dx = 0;
        unit dy = 0;

        if (scroll->axes & ui_scroll_vert) {
            scroll->y.rem += -ev->dy * (double) scroll->step;
            double iy = trunc(scroll->y.rem);
            scroll->y.rem -= iy;
            dy = (unit) iy;
        }

        if (scroll->axes & ui_scroll_hori) {
            double src = (scroll->axes == ui_scroll_hori && ev->dx == 0.0)
                ? -ev->dy : ev->dx;
            scroll->x.rem += src * (double) scroll->step;
            double ix = trunc(scroll->x.rem);
            scroll->x.rem -= ix;
            dx = (unit) ix;
        }

        if (dx || dy) {
            unit ox = scroll->x.off;
            unit oy = scroll->y.off;
            ui_scroll_by(scroll, dx, dy);
            if (scroll->x.off != ox || scroll->y.off != oy) changed = true;
        }

        ev_consume_scroll(ev);
    }
    return changed;
}

static bool ui_scroll_track_jump(
        struct ui_scroll *scroll, enum ui_scroll_axis axis, struct pos cursor)
{
    struct rect track = ui_scroll_track_rect(scroll, axis);
    if (!rect_contains(track, cursor)) return false;

    struct rect thumb = ui_scroll_thumb_rect(scroll, axis);
    if (axis == ui_scroll_vert) {
        unit step = locus_max(scroll->y.view - scroll->step, scroll->step);
        ui_scroll_by(scroll, 0, cursor.y < thumb.y ? -step : step);
    }
    else {
        unit step = locus_max(scroll->x.view - scroll->step, scroll->step);
        ui_scroll_by(scroll, cursor.x < thumb.x ? -step : step, 0);
    }
    return true;
}

static bool ui_scroll_drag_buttons(struct ui_scroll *scroll)
{
    bool changed = false;
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (!ui_widget_hover(scroll)) continue;
            struct pos cursor = ev_mouse_pos();

            struct rect ty = ui_scroll_thumb_rect(scroll, ui_scroll_vert);
            if (rect_contains(ty, cursor)) {
                scroll->drag = (typeof(scroll->drag)) {
                    .axis = ui_scroll_vert,
                    .start_mouse = cursor.y,
                    .start_off = scroll->y.off,
                };
                ui_capture_set(&scroll->w, ev_button_left);
                ev_consume_button(ev);
                continue;
            }

            struct rect tx = ui_scroll_thumb_rect(scroll, ui_scroll_hori);
            if (rect_contains(tx, cursor)) {
                scroll->drag = (typeof(scroll->drag)) {
                    .axis = ui_scroll_hori,
                    .start_mouse = cursor.x,
                    .start_off = scroll->x.off,
                };
                ui_capture_set(&scroll->w, ev_button_left);
                ev_consume_button(ev);
                continue;
            }

            if (ui_scroll_track_jump(scroll, ui_scroll_vert, cursor) ||
                ui_scroll_track_jump(scroll, ui_scroll_hori, cursor)) {
                changed = true;
                ev_consume_button(ev);
            }
        }
        else if (ev->state == ev_state_up && ui_capture_is(&scroll->w)) {
            scroll->drag = (typeof(scroll->drag)) {0};
            ui_capture_release(&scroll->w);
            ev_consume_button(ev);
        }
    }
    return changed;
}

static bool ui_scroll_drag_motion(struct ui_scroll *scroll)
{
    if (!ui_capture_is(&scroll->w) || !scroll->drag.axis) return false;

    enum ui_scroll_axis axis = scroll->drag.axis;
    struct rect thumb = ui_scroll_thumb_rect(scroll, axis);
    struct ui_scroll_state *st = (axis == ui_scroll_vert) ? &scroll->y : &scroll->x;

    unit max_off = locus_max(st->content - st->view, (unit) 0);
    unit thumb_len = (axis == ui_scroll_vert) ? thumb.h : thumb.w;
    unit travel = st->view - thumb_len;
    if (travel <= 0 || max_off <= 0) return false;

    unit cur = (axis == ui_scroll_vert) ? ev_mouse_pos().y : ev_mouse_pos().x;
    unit delta = cur - scroll->drag.start_mouse;
    unit next_off = locus_bound(
            scroll->drag.start_off + (delta * max_off) / travel,
            (unit) 0, max_off);

    if (next_off == st->off) return false;
    st->off = next_off;
    ui_widget_dirty(&scroll->w);
    return true;
}

bool ui_scroll_event(struct ui_scroll *scroll)
{
    if (!ui_widget_active(scroll)) return false;

    bool changed = false;
    if (ui_scroll_wheel_event(scroll)) changed = true;
    if (ui_scroll_drag_buttons(scroll)) changed = true;
    if (ui_scroll_drag_motion(scroll)) changed = true;
    return changed;
}

void ui_scroll_render(struct ui_scroll *scroll)
{
    if (!scroll->w.visible) return;

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    if (!rgba_is_nil(scroll->s->bg))
        render_rect(layer_bg, scroll->w.r, (struct render_rect_opts) { .fill = scroll->s->bg });

    bool hover = ui_widget_hover(scroll);
    struct pos cursor = ev_mouse_pos();

    if (scroll->y.show) {
        struct rect ty = ui_scroll_thumb_rect(scroll, ui_scroll_vert);
        bool active = (scroll->drag.axis == ui_scroll_vert)
            || (hover && rect_contains(ty, cursor));
        render_rect(layer_fg, ty, (struct render_rect_opts) {
            .fill = active ? scroll->s->thumb_hover : scroll->s->thumb,
            .radius = scroll->s->radius,
        });
    }

    if (scroll->x.show) {
        struct rect tx = ui_scroll_thumb_rect(scroll, ui_scroll_hori);
        bool active = (scroll->drag.axis == ui_scroll_hori)
            || (hover && rect_contains(tx, cursor));
        render_rect(layer_fg, tx, (struct render_rect_opts) {
            .fill = active ? scroll->s->thumb_hover : scroll->s->thumb,
            .radius = scroll->s->radius,
        });
    }

    render_layer_pop();
}
