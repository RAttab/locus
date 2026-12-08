/* ui_modal.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct rect ui_modal_compute_rect(const struct ui_modal *m)
{
    struct rect area = engine_area();
    unit max_w = locus_max(area.w - m->s->max_margin, (unit) 1);
    unit max_h = locus_max(area.h - m->s->max_margin, (unit) 1);
    if (area.w < m->s->min_w) max_w = locus_max(area.w, (unit) 1);
    if (area.h < m->s->min_h) max_h = locus_max(area.h, (unit) 1);

    unit w = m->size.w > 0 ? m->size.w : m->s->default_size.w;
    unit h = m->size.h > 0 ? m->size.h : m->s->default_size.h;
    w = locus_bound(w, locus_min(m->s->min_w, max_w), max_w);
    h = locus_bound(h, locus_min(m->s->min_h, max_h), max_h);

    unit x = area.x + (area.w - w) / 2;
    unit y = area.y + (area.h - h) / 2;
    return make_rect(x, y, w, h);
}

static void ui_modal_build_default(struct ui_modal *m)
{
    assert(m->panel);
    ui_layout_build(m->panel) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = m->s->body_gap) {
            if (!ui_str_empty(&m->msg.str))
                ui_item(&m->msg, .w = ui_grow(1));
            ui_spacer();
            ui_row(.w = ui_grow(1), .gap = m->s->btn_gap, .align = ui_align_center) {
                ui_spacer();
                if (m->show_cancel) ui_item(&m->cancel);
                ui_item(&m->ok);
            }
        }
    }
    m->built_self = m;
}

static void ui_modal_restore_focus(struct ui_modal *m)
{
    struct ui_panel *prev_panel = m->prev_panel;
    struct ui_widget *prev_elem = m->prev_elem;
    m->prev_panel = nullptr;
    m->prev_elem = nullptr;

    if (prev_panel) {
        if (!ui_focus_panel_exists(prev_panel)) return;
        if (!ui_widget_valid(&prev_panel->w) || !prev_panel->w.visible) return;

        ui_focus_panel_acquire(prev_panel);
        if (prev_elem && ui_focus_elem_exists(prev_panel, prev_elem) &&
            ui_widget_valid(prev_elem) && prev_elem->panel == prev_panel &&
            ui_widget_active(prev_elem)) {
            ui_focus_acquire(prev_panel, prev_elem);
        }
        return;
    }

    if (prev_elem && ui_focus_elem_exists(nullptr, prev_elem) &&
        ui_widget_valid(prev_elem) && !prev_elem->panel &&
        ui_widget_active(prev_elem)) {
        ui_focus_acquire(nullptr, prev_elem);
    }
}

static void ui_modal_finish(struct ui_modal *m, enum ui_modal_res res, bool pop_overlay)
{
    if (res != ui_modal_none) m->result = res;
    if (!m->open) return;

    m->open = false;
    if (pop_overlay && ui_overlay_has(m))
        ui_overlay_pop(m);
    if (m->panel)
        ui_panel_hide(m->panel);
    ui_modal_restore_focus(m);
}


// -----------------------------------------------------------------------------
// overlay ops
// -----------------------------------------------------------------------------

static void ui_modal_overlay_event(void *ctx)
{
    struct ui_modal *m = ctx;
    if (!m || !m->open || !m->panel) return;

    if (!m->closable) (void) ev_key_press(ev_key_escape, ev_mods_nil);

    enum ui_panel_ev pev = ui_panel_event(m->panel);
    if (pev == ui_panel_ev_close) {
        ui_modal_finish(m, ui_modal_cancel, true);
        return;
    }

    // Keep Tab focus trapped inside the modal even after backdrop clicks.
    if (m->open && ui_focus_panel() != m->panel)
        ui_focus_panel_acquire(m->panel);

    if (m->custom_body) {
        if (m->on_event) m->on_event(m->user);
        return;
    }

    if (m->show_cancel && ui_button_event(&m->cancel)) {
        ui_modal_finish(m, ui_modal_cancel, true);
        return;
    }
    if (ui_button_event(&m->ok) || ev_key_press(ev_key_return, ev_mods_nil)) {
        ui_modal_finish(m, ui_modal_ok, true);
        return;
    }
}

static void ui_modal_overlay_render(void *ctx)
{
    struct ui_modal *m = ctx;
    if (!m || !m->open || !m->panel) return;

    ui_panel_render(m->panel, ui_modal_compute_rect(m));
}

static void ui_modal_overlay_dismiss(void *ctx)
{
    struct ui_modal *m = ctx;
    if (!m) return;
    ui_modal_finish(m, ui_modal_cancel, false);
}

static struct rect ui_modal_overlay_bounds(void *ctx)
{
    const struct ui_modal *m = ctx;
    return (m && m->open && m->panel) ? m->panel->w.r : rect_nil();
}

static const struct ui_overlay_ops ui_modal_overlay_ops = {
    .event = ui_modal_overlay_event,
    .render = ui_modal_overlay_render,
    .dismiss = ui_modal_overlay_dismiss,
    .bounds = ui_modal_overlay_bounds,
};


// -----------------------------------------------------------------------------
// modal
// -----------------------------------------------------------------------------

struct ui_modal ui_modal_new(struct ui_modal_opts opts)
{
    const struct ui_modal_style *s = &ui_st.modal;
    struct dim sz = make_dim(
            opts.size.w > 0 ? opts.size.w : s->default_size.w,
            opts.size.h > 0 ? opts.size.h : s->default_size.h);

    struct ui_panel *panel = ui_panel_alloc_framed(sz, opts.title ? opts.title : "");
    panel->s = &s->panel;
    panel->closable = opts.closable;
    panel->w.id = opts.id;
    ui_panel_hide(panel);

    struct ui_modal m = {
        .s = s,
        .panel = panel,
        .closable = opts.closable,
        .show_cancel = opts.show_cancel,
        .custom_body = opts.custom_body,
        .size = sz,
        .on_event = opts.on_event,
        .user = opts.user,
    };

    if (!opts.custom_body) {
        if (opts.message && opts.message[0] != '\0')
            m.msg = ui_label(.text = opts.message, .id = "message");
        m.ok = ui_button(
                .text = opts.ok_text ? opts.ok_text : "OK",
                .variant = opts.ok_variant,
                .id = "ok");
        if (opts.show_cancel) {
            m.cancel = ui_button(
                    .text = opts.cancel_text ? opts.cancel_text : "Cancel",
                    .id = "cancel");
        }
    }

    return m;
}

struct ui_modal ui_modal_confirm(
        const char *title, const char *message, const char *ok_text)
{
    return ui_modal_new((struct ui_modal_opts) {
        .title = title,
        .message = message,
        .size = ui_st.modal.confirm_size,
        .ok_text = (ok_text && ok_text[0] != '\0') ? ok_text : "Confirm",
        .cancel_text = "Cancel",
        .ok_variant = ui_btn_primary,
        .closable = true,
        .show_cancel = true,
    });
}

struct ui_modal ui_modal_alert(const char *title, const char *message)
{
    return ui_modal_new((struct ui_modal_opts) {
        .title = title,
        .message = message,
        .size = ui_st.modal.confirm_size,
        .ok_text = "OK",
        .ok_variant = ui_btn_primary,
        .closable = true,
        .show_cancel = false,
    });
}

void ui_modal_free(struct ui_modal *m)
{
    if (!m) return;
    if (m->open) ui_modal_close(m);

    if (m->panel) {
        if (!m->custom_body && m->built_self != m)
            ui_layout_tree_clear(&m->panel->layout);
        ui_panel_free(m->panel);
    }

    ui_label_free(&m->msg);
    ui_button_free(&m->ok);
    ui_button_free(&m->cancel);
    *m = (struct ui_modal) {0};
}

void ui_modal_set_event(struct ui_modal *m, void (*on_event)(void *user), void *user)
{
    assert(m);
    m->on_event = on_event;
    m->user = user;
}

void ui_modal_open(struct ui_modal *m)
{
    assert(m && m->panel);
    if (m->open) return;

    if (!m->custom_body && m->built_self != m)
        ui_modal_build_default(m);

    struct ui_panel *cur_panel = ui_focus_panel();
    struct ui_widget *cur_elem = ui_focus_element();
    if (cur_panel != m->panel) {
        m->prev_panel = cur_panel;
        m->prev_elem = cur_elem;
    }

    m->result = ui_modal_none;
    m->panel->closable = m->closable;
    ui_panel_show(m->panel);
    ui_panel_solve(m->panel, ui_modal_compute_rect(m));

    m->open = ui_overlay_push(
            ui_overlay_modal, &ui_modal_overlay_ops, m, m->panel);
    if (!m->open) {
        ui_panel_hide(m->panel);
        ui_modal_restore_focus(m);
    }
}

void ui_modal_close(struct ui_modal *m)
{
    if (!m || !m->open) return;
    ui_modal_finish(m, ui_modal_none, true);
}

bool ui_modal_is_open(const struct ui_modal *m)
{
    return m && m->open;
}

enum ui_modal_res ui_modal_event(struct ui_modal *m)
{
    assert(m);
    enum ui_modal_res res = m->result;
    m->result = ui_modal_none;
    return res;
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
    if (!m || !m->open || !m->panel) return rect_nil();
    return m->panel->w.r;
}
