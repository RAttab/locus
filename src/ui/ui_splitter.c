/* ui_splitter.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static unit ui_splitter_clamp(const struct ui_splitter *sp, unit val)
{
    if (sp->max > sp->min) return locus_bound(val, sp->min, sp->max);
    if (sp->min > 0) val = locus_max(val, sp->min);
    if (sp->max > 0) val = locus_min(val, sp->max);
    return val;
}

static struct dim ui_splitter_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_splitter *sp = (const struct ui_splitter *) w;
    return (sp->dir == ui_dir_row)
        ? make_dim(sp->s->hit_w, 1)
        : make_dim(1, sp->s->hit_w);
}

static void ui_splitter_op_render(struct ui_widget *w)
{
    ui_splitter_render((struct ui_splitter *) w);
}

static void ui_splitter_op_free(struct ui_widget *w)
{
    ui_splitter_free((struct ui_splitter *) w);
}

static const struct ui_widget_ops ui_splitter_ops = {
    .measure = ui_splitter_op_measure,
    .render = ui_splitter_op_render,
    .free = ui_splitter_op_free,
};


// -----------------------------------------------------------------------------
// splitter
// -----------------------------------------------------------------------------

struct ui_splitter ui_splitter_new(struct ui_splitter_opts opts)
{
    const struct ui_splitter_style *s = opts.style ? opts.style : &ui_st.splitter;
    assert(s);

    struct dim d = (opts.dir == ui_dir_row)
        ? make_dim(s->hit_w, 1)
        : make_dim(1, s->hit_w);

    struct ui_splitter sp = {
        .w = make_ui_widget(d),
        .s = s,
        .dir = opts.dir,
        .target = opts.target,
        .min = opts.min,
        .max = opts.max,
        .reset_val = opts.reset_val,
        .invert = opts.invert,
    };
    sp.w.ops = &ui_splitter_ops;
    sp.w.id = opts.id;
    sp.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return sp;
}

void ui_splitter_free(struct ui_splitter *sp)
{
    if (!sp) return;
    ui_widget_free(&sp->w);
    *sp = (struct ui_splitter) {0};
}

bool ui_splitter_event(struct ui_splitter *sp)
{
    assert(sp);
    if (!ui_widget_active(sp)) return false;

    bool changed = false;
    if (ui_widget_hover(sp) && ev_dblclick(sp->w.r, ev_button_left)) {
        if (sp->target && sp->reset_val > 0) {
            *sp->target = ui_splitter_clamp(sp, sp->reset_val);
            ui_widget_dirty(sp);
            changed = true;
        }
        return changed;
    }

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (!ui_widget_hover(sp)) continue;
            struct pos m = ev_mouse_pos();
            sp->w.pressed = true;
            sp->drag.start_mouse = (sp->dir == ui_dir_row) ? m.x : m.y;
            sp->drag.start_val = sp->target ? *sp->target : 0;
            ui_capture_set(&sp->w, ev_button_left);
            ev_consume_button(ev);
        }
        else if (ev->state == ev_state_up && ui_capture_is(&sp->w)) {
            ui_capture_release(&sp->w);
            ev_consume_button(ev);
        }
    }

    if (ui_capture_is(&sp->w) && sp->target) {
        struct pos m = ev_mouse_pos();
        unit cur = (sp->dir == ui_dir_row) ? m.x : m.y;
        unit delta = cur - sp->drag.start_mouse;
        if (sp->invert) delta = -delta;

        unit next = ui_splitter_clamp(sp, sp->drag.start_val + delta);
        if (next != *sp->target) {
            *sp->target = next;
            ui_widget_dirty(sp);
            changed = true;
        }
    }

    return changed;
}

void ui_splitter_render(struct ui_splitter *sp)
{
    assert(sp);
    if (!sp->w.visible || sp->w.w <= 0 || sp->w.h <= 0) return;

    bool dragging = ui_capture_is(&sp->w);
    bool hover = ui_widget_hover(sp);
    if (hover || dragging) {
        engine_set_cursor(sp->dir == ui_dir_row
                ? engine_cursor_hresize : engine_cursor_vresize);
    }

    struct rgba color = dragging
        ? sp->s->drag
        : (hover ? sp->s->hover : sp->s->idle);

    struct rect line = rect_nil();
    if (sp->dir == ui_dir_row) {
        unit x = sp->w.x + (sp->w.w - sp->s->vis_w) / 2;
        line = make_rect(x, sp->w.y, sp->s->vis_w, sp->w.h);
    }
    else {
        unit y = sp->w.y + (sp->w.h - sp->s->vis_w) / 2;
        line = make_rect(sp->w.x, y, sp->w.w, sp->s->vis_w);
    }

    const render_layer layer = render_layer_push(1);
    render_rect(layer, line, (struct render_rect_opts) { .fill = color });
    render_layer_pop();
}
