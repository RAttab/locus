/* ui_progress.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static constexpr unit ui_progress_default_w = 120;
static constexpr sys_ts ui_progress_wake_step = 16 * sys_msec;

static struct dim ui_progress_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_progress *p = (const struct ui_progress *) w;
    unit mw = w->size.w != ui_layout_inf ? w->size.w : ui_progress_default_w;
    unit mh = w->size.h != ui_layout_inf ? w->size.h : p->s->height;
    return make_dim(locus_max(mw, (unit) 1), locus_max(mh, (unit) 1));
}

static void ui_progress_op_render(struct ui_widget *w)
{
    ui_progress_render((struct ui_progress *) w);
}

static void ui_progress_op_free(struct ui_widget *w)
{
    ui_progress_free((struct ui_progress *) w);
}

static const struct ui_widget_ops ui_progress_ops = {
    .measure = ui_progress_op_measure,
    .render = ui_progress_op_render,
    .free = ui_progress_op_free,
};

static struct rect ui_progress_indet_bar(const struct ui_progress *p, struct rect track)
{
    sys_ts now = sys_now();
    engine_wake_at(now + ui_progress_wake_step);

    sys_ts period = p->s->period > 0 ? p->s->period : 1200 * sys_msec;
    double phase = (double) (now % period) / (double) period;
    double osc = 0.5 - 0.5 * cos(2.0 * M_PI * phase);

    unit min_pill = locus_min(track.h * 2, track.w);
    unit pill_w = (unit) lround((double) track.w * (double) p->s->indet_frac);
    pill_w = locus_bound(pill_w, min_pill, track.w);
    unit travel = locus_max(track.w - pill_w, (unit) 0);
    unit pill_x = track.x + (unit) lround(osc * (double) travel);
    return make_rect(pill_x, track.y, pill_w, track.h);
}


// -----------------------------------------------------------------------------
// progress
// -----------------------------------------------------------------------------

struct ui_progress ui_progress_new(struct ui_progress_opts opts)
{
    const struct ui_progress_style *s = opts.style ? opts.style : &ui_st.progress;
    assert(s);

    struct ui_progress p = {
        .w = make_ui_widget(make_dim(ui_layout_inf, s->height)),
        .s = s,
    };
    p.w.ops = &ui_progress_ops;
    p.w.id = opts.id;
    p.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();

    ui_progress_set(&p, opts.value);
    if (opts.indeterminate) p.indeterminate = true;
    return p;
}

void ui_progress_free(struct ui_progress *p)
{
    if (!p) return;
    ui_widget_free(&p->w);
    *p = (struct ui_progress) {0};
}

void ui_progress_set(struct ui_progress *p, float value)
{
    assert(p);
    if (!isfinite(value)) {
        p->indeterminate = false;
        p->value = 0.0f;
        return;
    }

    if (value < 0.0f) {
        p->indeterminate = true;
        p->value = 0.0f;
        return;
    }

    p->indeterminate = false;
    p->value = locus_bound(value, 0.0f, 1.0f);
}

void ui_progress_set_indeterminate(struct ui_progress *p, bool indeterminate)
{
    assert(p);
    p->indeterminate = indeterminate;
}

void ui_progress_render(struct ui_progress *p)
{
    assert(p);
    if (!p->w.visible || p->w.w <= 0 || p->w.h <= 0) return;
    if (p->w.tree && p->w.node_ix != ui_widget_no_node &&
        !ui_block_is_visible(p->w.tree, p->w.node_ix)) {
        return;
    }

    unit th = locus_min(p->s->height, p->w.h);
    unit ty = p->w.y + (p->w.h - th) / 2;
    struct rect track = make_rect(p->w.x, ty, p->w.w, th);

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    render_rect(layer_bg, track, (struct render_rect_opts) {
        .fill = p->s->bg,
        .stroke = p->s->border,
        .stroke_width = 1.0f,
        .radius = p->s->radius,
    });

    bool indet = p->indeterminate || p->value < 0.0f;
    struct rect bar = rect_nil();
    if (indet) {
        bar = ui_progress_indet_bar(p, track);
    }
    else {
        float v = locus_bound(p->value, 0.0f, 1.0f);
        unit fill_w = (unit) lround((double) track.w * (double) v);
        if (fill_w > 0) bar = make_rect(track.x, track.y, fill_w, track.h);
    }

    if (bar.w > 0) {
        render_clip_push(track);
        render_rect(layer_fg, bar, (struct render_rect_opts) {
            .fill = p->s->fill,
            .radius = p->s->radius,
        });
        render_clip_pop();
    }

    render_layer_pop();
}
