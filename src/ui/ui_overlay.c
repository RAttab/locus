/* ui_overlay.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// overlay
// -----------------------------------------------------------------------------

struct ui_overlay_entry
{
    enum ui_overlay_kind kind;
    const struct ui_overlay_ops *ops;
    void *ctx;
    struct ui_panel *panel;
};

static struct
{
    struct ui_overlay_entry entries[ui_overlay_cap];
    size_t len;
    uint8_t swallow_up; // Button bitmask whose matching mouse-up should be swallowed
} ui_overlay = {0};

static void ui_overlay_pop_top(bool notify)
{
    assert(ui_overlay.len > 0);
    struct ui_overlay_entry top = ui_overlay.entries[--ui_overlay.len];
    if (notify && top.ops && top.ops->dismiss)
        top.ops->dismiss(top.ctx);
}

void ui_overlay_init(void)
{
    ui_overlay = (typeof(ui_overlay)) {0};
}

void ui_overlay_close(void)
{
    ui_overlay = (typeof(ui_overlay)) {0};
}

bool ui_overlay_push(
        enum ui_overlay_kind kind,
        const struct ui_overlay_ops *ops,
        void *ctx,
        struct ui_panel *panel)
{
    assert(ops && ctx);

    if (ui_overlay_has(ctx)) ui_overlay_pop(ctx);
    if (ui_overlay.len >= ui_overlay_cap) return false;

    ui_overlay.entries[ui_overlay.len++] = (struct ui_overlay_entry) {
        .kind = kind,
        .ops = ops,
        .ctx = ctx,
        .panel = panel,
    };

    ui_tooltip_unset();

    struct ui_widget *cap = ui_capture_widget();
    if (cap && ui_overlay_blocks_panel(cap->panel))
        ui_capture_release(cap);

    return true;
}

void ui_overlay_pop(void *ctx)
{
    if (!ctx) return;

    size_t idx = ui_overlay.len;
    for (size_t i = 0; i < ui_overlay.len; ++i) {
        if (ui_overlay.entries[i].ctx == ctx) {
            idx = i;
            break;
        }
    }
    if (idx == ui_overlay.len) return;

    while (ui_overlay.len > idx)
        ui_overlay_pop_top(ui_overlay.entries[ui_overlay.len - 1].ctx != ctx);
}

void ui_overlay_clear(void)
{
    while (ui_overlay.len)
        ui_overlay_pop_top(true);
    ui_overlay.swallow_up = 0;
}

bool ui_overlay_active(void)
{
    return ui_overlay.len > 0;
}

bool ui_overlay_has(const void *ctx)
{
    if (!ctx) return false;
    for (size_t i = 0; i < ui_overlay.len; ++i)
        if (ui_overlay.entries[i].ctx == ctx) return true;
    return false;
}

bool ui_overlay_has_modal(void)
{
    for (size_t i = 0; i < ui_overlay.len; ++i)
        if (ui_overlay.entries[i].kind == ui_overlay_modal) return true;
    return false;
}

bool ui_overlay_blocks_panel(const struct ui_panel *panel)
{
    if (!ui_overlay.len) return false;
    const struct ui_overlay_entry *top = &ui_overlay.entries[ui_overlay.len - 1];
    return !panel || top->panel != panel;
}

size_t ui_overlay_count(void)
{
    return ui_overlay.len;
}

const void *ui_overlay_at(size_t idx)
{
    return (idx < ui_overlay.len) ? ui_overlay.entries[idx].ctx : nullptr;
}

static void ui_overlay_handle_escape(void *top_ctx)
{
    if (!ui_overlay.len) return;
    if (ui_overlay.entries[ui_overlay.len - 1].ctx != top_ctx) return;

    ev_foreach_key(ev) {
        if (ev->state != ev_state_down || ev->c != ev_key_escape ||
            !ev_mods_eq(ev->mods, ev_mods_nil)) {
            continue;
        }
        ev_consume_key(ev);
        ui_overlay_pop_top(true);
        break;
    }
}

static bool ui_overlay_entry_hit(const struct ui_overlay_entry *e, struct pos p)
{
    if (!e->ops) return false;
    if (e->ops->hit) return e->ops->hit(e->ctx, p);
    return e->ops->bounds && rect_contains(e->ops->bounds(e->ctx), p);
}

static void ui_overlay_swallow_dismissed_up(void)
{
    if (!ui_overlay.swallow_up) return;

    ev_foreach_button(ev) {
        if (ev->state != ev_state_up || ev->button >= 8) continue;
        uint8_t bit = (uint8_t) (1U << ev->button);
        if (!(ui_overlay.swallow_up & bit)) continue;
        ui_overlay.swallow_up &= (uint8_t) ~bit;
        ev_consume_button(ev);
    }
}

static void ui_overlay_handle_outside_click(void)
{
    if (!ui_overlay.len) return;

    ev_foreach_button(ev) {
        if (ev->state != ev_state_down) continue;

        bool dismissed = false;
        struct pos cursor = ev_mouse_pos();

        while (ui_overlay.len) {
            struct ui_overlay_entry *top = &ui_overlay.entries[ui_overlay.len - 1];
            if (top->kind == ui_overlay_modal) break;
            if (ui_overlay_entry_hit(top, cursor)) break;

            ui_overlay_pop_top(true);
            dismissed = true;
        }

        if (dismissed) {
            ev_consume_button(ev);
            if (ev->button < 8)
                ui_overlay.swallow_up |= (uint8_t) (1U << ev->button);
        }
    }
}

static void ui_overlay_swallow_popup_interior(void)
{
    if (!ui_overlay.len) return;

    struct ui_overlay_entry *top = &ui_overlay.entries[ui_overlay.len - 1];
    if (top->kind != ui_overlay_popup) return;
    if (!ui_overlay_entry_hit(top, ev_mouse_pos())) return;

    ev_consume_all_buttons();
    ev_consume_all_scroll();
}

void ui_overlay_event(void)
{
    ui_overlay_swallow_dismissed_up();
    if (!ui_overlay.len) return;

    size_t start_len = ui_overlay.len;
    struct ui_overlay_entry top = ui_overlay.entries[ui_overlay.len - 1];
    bool was_modal = (top.kind == ui_overlay_modal);

    if (top.ops && top.ops->event)
        top.ops->event(top.ctx);

    ui_overlay_handle_escape(top.ctx);
    ui_overlay_handle_outside_click();
    ui_overlay_swallow_dismissed_up();
    ui_overlay_swallow_popup_interior();

    if (was_modal || ui_overlay_has_modal()) {
        ev_consume_all_keys();
        ev_consume_all_text();
        ev_consume_all_buttons();
        ev_consume_all_scroll();
    }

    // When a child overlay pops and uncovers a parent modal, run the newly
    // uncovered modal once with empty inputs so it polls child results on the
    // same frame.
    if (ui_overlay.len < start_len) {
        for (size_t i = 0; i < ui_overlay_cap && ui_overlay.len; ++i) {
            struct ui_overlay_entry cur = ui_overlay.entries[ui_overlay.len - 1];
            if (cur.ctx == top.ctx || cur.kind != ui_overlay_modal) break;
            size_t before = ui_overlay.len;
            top = cur;
            if (cur.ops && cur.ops->event)
                cur.ops->event(cur.ctx);
            if (ui_overlay.len >= before) break;
        }
    }
}

void ui_overlay_render(void)
{
    for (size_t i = 0; i < ui_overlay.len; ++i) {
        const struct ui_overlay_entry *e = &ui_overlay.entries[i];
        render_layer layer = render_layer_push_max();

        if (e->kind == ui_overlay_modal) {
            render_rect(layer, engine_area(), (struct render_rect_opts) {
                .fill = ui_st.bg.backdrop,
            });
        }
        if (e->ops && e->ops->render) e->ops->render(e->ctx);

        render_layer_pop();
    }
}

static unit ui_clamp_axis_flip(
        unit a_pos, unit a_len, unit size, unit area_pos, unit area_len, bool after)
{
    unit p = after ? (a_pos + a_len) : a_pos;
    unit flipped = after ? (a_pos - size) : (a_pos + a_len - size);
    if (p + size > area_pos + area_len && flipped >= area_pos)
        p = flipped;
    unit max_p = area_pos + locus_max(area_len - size, (unit) 0);
    return locus_bound(p, area_pos, max_p);
}

struct rect ui_rect_clamp_popup(
        struct rect anchor, struct dim size, struct rect area, bool below)
{
    unit w = locus_max(size.w, (unit) 0);
    unit h = locus_max(size.h, (unit) 0);
    unit x = ui_clamp_axis_flip(anchor.x, anchor.w, w, area.x, area.w, !below);
    unit y = ui_clamp_axis_flip(anchor.y, anchor.h, h, area.y, area.h, below);
    return make_rect(x, y, w, h);
}
