/* ui_modal.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static unit ui_modal_clamp_axis(unit req, unit area_len, unit min_len, unit margin)
{
    unit max_len = locus_max(area_len - margin, (unit) 1);
    if (area_len < min_len) max_len = locus_max(area_len, (unit) 1);
    return locus_bound(req, locus_min(min_len, max_len), max_len);
}

static struct rect ui_modal_center_rect(const struct ui_modal *m)
{
    struct rect area = engine_area();
    unit w = ui_modal_clamp_axis(
            m->panel->w.size.w, area.w, m->s->min_w, m->s->max_margin);
    unit h = ui_modal_clamp_axis(
            m->panel->w.size.h, area.h, m->s->min_h, m->s->max_margin);
    return make_rect(area.x + (area.w - w) / 2, area.y + (area.h - h) / 2, w, h);
}

static struct rect ui_modal_live_rect(const struct ui_modal *m)
{
    struct rect area = engine_area();
    struct rect r = m->panel->w.r;
    r.w = locus_bound(r.w, (unit) 1, locus_max(area.w, (unit) 1));
    r.h = locus_bound(r.h, (unit) 1, locus_max(area.h, (unit) 1));
    return ui_panel_clamp_pos(m->panel, r);
}

static void ui_modal_focus_save(struct ui_modal *m)
{
    struct ui_panel *cur_panel = ui_focus_panel();
    struct ui_widget *cur_elem = ui_focus_element();
    if (cur_panel != m->panel) {
        m->prev_focus = (typeof(m->prev_focus)) {
            .panel = cur_panel,
            .elem = cur_elem,
        };
    }
}

static void ui_modal_focus_restore(struct ui_modal *m)
{
    struct ui_panel *prev_panel = m->prev_focus.panel;
    struct ui_widget *prev_elem = m->prev_focus.elem;
    m->prev_focus = (typeof(m->prev_focus)) {0};

    if (!prev_panel) return;
    if (!ui_focus_panel_exists(prev_panel)) return;
    if (!ui_widget_valid(&prev_panel->w) || !prev_panel->visible) return;
    if (ui_overlay_has_modal() && ui_overlay_blocks_panel(prev_panel)) return;

    ui_focus_panel_acquire(prev_panel);
    if (prev_elem && ui_focus_elem_exists(prev_panel, prev_elem) &&
        ui_widget_valid(prev_elem) && prev_elem->panel == prev_panel &&
        ui_widget_active(prev_elem)) {
        ui_focus_acquire(prev_panel, prev_elem);
    }
}

static void ui_modal_finish(struct ui_modal *m, bool notify_dismiss, bool pop_overlay)
{
    if (!m->open) return;

    m->open = false;
    if (notify_dismiss && m->ops && m->ops->dismiss)
        m->ops->dismiss(m);
    if (pop_overlay && ui_overlay_has(m))
        ui_overlay_pop(m);
    if (m->panel)
        ui_panel_hide(m->panel);
    ui_modal_focus_restore(m);
}


// -----------------------------------------------------------------------------
// overlay ops
// -----------------------------------------------------------------------------

static void ui_modal_overlay_event(void *ctx)
{
    struct ui_modal *m = ctx;
    assert(m && m->panel);
    if (!m->open) return;

    if (!m->panel->closable) {
        ev_foreach_key(ev) {
            if (ev->state == ev_state_down && ev->c == ev_key_escape)
                ev_consume_key(ev);
        }
    }

    if (ui_panel_event(m->panel) == ui_panel_ev_close) {
        ui_modal_finish(m, true, true);
        return;
    }

    // Keep Tab focus trapped inside the modal even after backdrop clicks.
    if (ui_focus_panel() != m->panel)
        ui_focus_panel_acquire(m->panel);

    if (m->ops && m->ops->event)
        m->ops->event(m);

    if (m->open)
        ui_layout_scroll_event(&m->panel->layout);
}

static void ui_modal_overlay_render(void *ctx)
{
    struct ui_modal *m = ctx;
    assert(m && m->panel);
    if (!m->open) return;

    ui_panel_render(m->panel, ui_modal_live_rect(m));
}

static void ui_modal_overlay_dismiss(void *ctx)
{
    struct ui_modal *m = ctx;
    assert(m);
    ui_modal_finish(m, true, false);
}

static const struct ui_overlay_ops ui_modal_overlay_ops = {
    .event = ui_modal_overlay_event,
    .render = ui_modal_overlay_render,
    .dismiss = ui_modal_overlay_dismiss,
};


// -----------------------------------------------------------------------------
// modal
// -----------------------------------------------------------------------------

struct ui_modal ui_modal_new(struct ui_modal_opts opts)
{
    const struct ui_modal_style *s = opts.style ? opts.style : &ui_st.modal;
    assert(s);
    struct dim sz = make_dim(
            opts.size.w > 0 ? opts.size.w : s->default_size.w,
            opts.size.h > 0 ? opts.size.h : s->default_size.h);

    struct ui_panel *panel = ui_panel_alloc_framed(sz, opts.title ? opts.title : "");
    panel->s = &s->panel;
    panel->closable = opts.closable;
    ui_widget_set_id(panel, opts.id);
    if (opts.resizable) {
        ui_panel_set_resizable(panel, (struct ui_panel_resize_opts) {
            .edges = ui_panel_edge_all,
            .min = make_dim(
                    opts.min_size.w > 0 ? opts.min_size.w : s->min_w,
                    opts.min_size.h > 0 ? opts.min_size.h : s->min_h),
        });
    }
    ui_panel_hide(panel);

    return (struct ui_modal) {
        .s = s,
        .ops = opts.ops,
        .panel = panel,
    };
}

void ui_modal_free(struct ui_modal *m)
{
    if (!m) return;
    if (m->open) ui_modal_close(m);
    if (m->panel) ui_panel_free(m->panel);
    *m = (struct ui_modal) {0};
}

bool ui_modal_open(struct ui_modal *m)
{
    assert(m && m->panel);
    if (m->open) return true;

    ui_modal_focus_save(m);
    ui_panel_show(m->panel);
    ui_panel_solve(m->panel, ui_modal_center_rect(m));

    m->open = ui_overlay_push(ui_overlay_modal, &ui_modal_overlay_ops, m, m->panel);
    if (m->open) ui_panel_focus(m->panel);
    else {
        ui_panel_hide(m->panel);
        ui_modal_focus_restore(m);
    }
    return m->open;
}

void ui_modal_close(struct ui_modal *m)
{
    assert(m);
    if (!m->open) return;
    ui_modal_finish(m, false, true);
}

bool ui_modal_is_open(const struct ui_modal *m)
{
    assert(m);
    return m->open;
}

struct ui_panel *ui_modal_panel(struct ui_modal *m)
{
    assert(m);
    return m->panel;
}

struct ui_layout_tree *ui_modal_layout(struct ui_modal *m)
{
    assert(m && m->panel);
    return ui_panel_layout(m->panel);
}

struct rect ui_modal_rect(const struct ui_modal *m)
{
    assert(m);
    if (!m->open || !m->panel) return rect_nil();
    return m->panel->w.r;
}

struct rect ui_modal_elem(const struct ui_modal *m, struct str id)
{
    assert(m);
    if (!m->open || !m->panel) return rect_nil();
    if (str_empty(id) || str_eq(id, str_lit("panel")))
        return m->panel->w.r;
    if (str_eq(id, str_lit("close")))
        return ui_panel_close_rect(m->panel);

    return ui_layout_elem_rect(&m->panel->layout, id);
}
