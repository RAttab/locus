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
} ui_overlay = {0};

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

    while (ui_overlay.len > idx) {
        struct ui_overlay_entry top = ui_overlay.entries[--ui_overlay.len];
        if (top.ctx != ctx && top.ops && top.ops->dismiss)
            top.ops->dismiss(top.ctx);
    }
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
    for (size_t i = ui_overlay.len; i > 0; --i) {
        const struct ui_overlay_entry *e = &ui_overlay.entries[i - 1];
        if (panel && e->panel == panel) return false;
        return true;
    }
    return false;
}

static void ui_overlay_consume_all_text(void)
{
    ev_foreach_text(ev)
        ev_consume_text(ev);
}

static void ui_overlay_handle_escape(void *top_ctx)
{
    if (!ui_overlay.len) return;
    if (ui_overlay.entries[ui_overlay.len - 1].ctx != top_ctx) return;

    ev_foreach_key(ev) {
        if (ev->state != ev_state_down || ev->c != ev_key_escape) continue;
        ev_consume_key(ev);
        struct ui_overlay_entry e = ui_overlay.entries[--ui_overlay.len];
        if (e.ops && e.ops->dismiss) e.ops->dismiss(e.ctx);
        break;
    }
}

static bool ui_overlay_entry_hit(const struct ui_overlay_entry *e, struct pos p)
{
    if (!e->ops) return false;
    if (e->ops->hit) return e->ops->hit(e->ctx, p);
    return e->ops->bounds && rect_contains(e->ops->bounds(e->ctx), p);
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

            struct ui_overlay_entry popped = ui_overlay.entries[--ui_overlay.len];
            if (popped.ops && popped.ops->dismiss) popped.ops->dismiss(popped.ctx);
            dismissed = true;
        }

        if (dismissed) ev_consume_button(ev);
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
    if (!ui_overlay.len) return;

    struct ui_overlay_entry top = ui_overlay.entries[ui_overlay.len - 1];
    bool was_modal = (top.kind == ui_overlay_modal);

    if (top.ops && top.ops->event)
        top.ops->event(top.ctx);

    ui_overlay_handle_escape(top.ctx);
    ui_overlay_handle_outside_click();
    ui_overlay_swallow_popup_interior();

    if (was_modal || ui_overlay_has_modal()) {
        ev_consume_all_keys();
        ui_overlay_consume_all_text();
        ev_consume_all_buttons();
        ev_consume_all_scroll();
    }
}

void ui_overlay_render(void)
{
    for (size_t i = 0; i < ui_overlay.len; ++i) {
        const struct ui_overlay_entry *e = &ui_overlay.entries[i];
        render_layer layer = render_layer_push_max();

        if (e->kind == ui_overlay_modal) {
            render_rect(layer, engine_area(), (struct render_rect_opts) {
                .fill = ui_st.rgba.bg.backdrop,
            });
        }
        if (e->ops && e->ops->render) e->ops->render(e->ctx);

        render_layer_pop();
    }
}

struct rect ui_rect_clamp_popup(
        struct rect anchor, struct dim size, struct rect area, bool below)
{
    unit w = locus_max(size.w, (unit) 0);
    unit h = locus_max(size.h, (unit) 0);
    unit x = anchor.x;
    unit y = anchor.y;

    if (below) {
        y = anchor.y + anchor.h;
        if (y + h > area.y + area.h && anchor.y - h >= area.y)
            y = anchor.y - h;
        if (x + w > area.x + area.w && anchor.x + anchor.w - w >= area.x)
            x = anchor.x + anchor.w - w;
    }
    else {
        x = anchor.x + anchor.w;
        if (x + w > area.x + area.w && anchor.x - w >= area.x)
            x = anchor.x - w;
        if (y + h > area.y + area.h && anchor.y + anchor.h - h >= area.y)
            y = anchor.y + anchor.h - h;
    }

    unit max_x = area.x + locus_max(area.w - w, (unit) 0);
    unit max_y = area.y + locus_max(area.h - h, (unit) 0);
    x = locus_bound(x, area.x, max_x);
    y = locus_bound(y, area.y, max_y);

    return make_rect(x, y, w, h);
}
