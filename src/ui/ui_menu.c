/* ui_menu.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr uint32_t ui_menu_nil = UINT32_MAX;

enum ui_menu_item_kind : uint8_t
{
    ui_menu_item_action = 0,
    ui_menu_item_sep,
    ui_menu_item_sub,
};

struct ui_menu_item
{
    enum ui_menu_item_kind kind;
    uint64_t id;
    struct strbuf text;
    char shortcut[32];
    enum icon_id icon;
    bool disabled, checked, radio, danger;
    uint32_t sub_pane;
    uint32_t next;
};

struct ui_menu_pane
{
    uint32_t head, tail;
    uint32_t count;
    uint32_t hover_ix;
    bool has_leading;
    unit trail_w;
    struct rect rect;
};

static struct
{
    arr(struct ui_menu_item) items;
    arr(struct ui_menu_pane) panes;

    const struct ui_menu_style *s;
    const void *owner;
    struct rect anchor;
    unit min_w;
    bool below;

    bool building;
    struct { uint32_t stack[ui_menu_depth_cap]; size_t depth; } build;

    bool open;
    uint32_t open_panes[ui_menu_depth_cap];
    size_t open_depth;

    uint64_t result_id;
    const void *result_owner;
} ui_menu = {0};


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static uint32_t ui_menu_alloc_pane(void)
{
    uint32_t ix = (uint32_t) ui_menu.panes.len;
    struct ui_menu_pane *p = arr_add(&ui_menu.panes);
    *p = (struct ui_menu_pane) {
        .head = ui_menu_nil,
        .tail = ui_menu_nil,
        .hover_ix = ui_menu_nil,
    };
    return ix;
}

static uint32_t ui_menu_append_item(uint32_t pane_ix, enum ui_menu_item_kind kind)
{
    uint32_t ix = (uint32_t) ui_menu.items.len;
    struct ui_menu_item *it = arr_add(&ui_menu.items);
    it->kind = kind;
    it->id = 0;
    strbuf_clear(&it->text);
    it->shortcut[0] = '\0';
    it->icon = icon_nil;
    it->disabled = false;
    it->checked = false;
    it->radio = false;
    it->danger = false;
    it->sub_pane = ui_menu_nil;
    it->next = ui_menu_nil;

    struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    if (p->tail == ui_menu_nil) p->head = ix;
    else ui_menu.items.v[p->tail].next = ix;
    p->tail = ix;
    p->count++;
    return ix;
}

static void ui_menu_format_shortcut(
        struct ui_menu_item *it, struct ui_shortcut sc, const char *fallback)
{
    if (!ui_shortcut_is_nil(sc)) {
        if (ui_shortcut_fmt(sc, it->shortcut, sizeof(it->shortcut)) > 0)
            return;
    }
    if (fallback && fallback[0] != '\0') {
        size_t len = strnlen(fallback, sizeof(it->shortcut) - 1);
        memcpy(it->shortcut, fallback, len);
        it->shortcut[len] = '\0';
    }
}

static unit ui_menu_item_h(const struct ui_menu_style *s, const struct ui_menu_item *it)
{
    return it->kind == ui_menu_item_sep ? s->sep_h : s->row_h;
}

static struct dim ui_menu_measure_pane(uint32_t pane_ix, unit min_w)
{
    const struct ui_menu_style *s = ui_menu.s;
    struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];

    bool has_lead = false;
    unit max_label_w = 0;
    unit max_trail_w = 0;
    unit total_h = s->pad.h * 2;

    for (uint32_t ix = p->head; ix != ui_menu_nil; ix = ui_menu.items.v[ix].next) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        total_h += ui_menu_item_h(s, it);
        if (it->kind == ui_menu_item_sep) continue;

        if (icon_valid(it->icon) || it->checked || it->radio)
            has_lead = true;
        if (it->text.len)
            max_label_w = locus_max(max_label_w, font_measure(s->font, strbuf_str(&it->text)).w);

        if (it->kind == ui_menu_item_sub)
            max_trail_w = locus_max(max_trail_w, s->icon_px);
        else if (it->shortcut[0] != '\0')
            max_trail_w = locus_max(max_trail_w,
                    font_measure(s->shortcut_font, make_str_cstr(it->shortcut)).w);
    }

    p->has_leading = has_lead;
    p->trail_w = max_trail_w;

    unit row_w = s->row_pad.w * 2 + max_label_w;
    if (has_lead) row_w += s->icon_px + s->gap;
    if (max_trail_w > 0) row_w += (s->gap * 2) + max_trail_w;

    unit w = locus_max(row_w + (s->pad.w * 2), locus_max(min_w, s->min_w));
    return make_dim(w, total_h);
}

static unit ui_menu_item_y(uint32_t pane_ix, uint32_t target_ix)
{
    const struct ui_menu_style *s = ui_menu.s;
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    unit y = p->rect.y + s->pad.h;

    for (uint32_t ix = p->head; ix != ui_menu_nil; ix = ui_menu.items.v[ix].next) {
        if (ix == target_ix) return y;
        y += ui_menu_item_h(s, &ui_menu.items.v[ix]);
    }
    return p->rect.y + s->pad.h;
}

static uint32_t ui_menu_hit_item(uint32_t pane_ix, struct pos pos)
{
    const struct ui_menu_style *s = ui_menu.s;
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    if (!rect_contains(p->rect, pos)) return ui_menu_nil;

    unit y = p->rect.y + s->pad.h;
    unit x0 = p->rect.x + s->pad.w;
    unit x1 = p->rect.x + p->rect.w - s->pad.w;
    if (pos.x < x0 || pos.x >= x1) return ui_menu_nil;

    for (uint32_t ix = p->head; ix != ui_menu_nil; ix = ui_menu.items.v[ix].next) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        unit h = ui_menu_item_h(s, it);
        if (pos.y >= y && pos.y < y + h)
            return (it->kind == ui_menu_item_sep || it->disabled) ? ui_menu_nil : ix;
        y += h;
    }
    return ui_menu_nil;
}

static bool ui_menu_item_selectable(const struct ui_menu_item *it)
{
    return it->kind != ui_menu_item_sep && !it->disabled;
}

static uint32_t ui_menu_first_selectable(uint32_t pane_ix)
{
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    for (uint32_t ix = p->head; ix != ui_menu_nil; ix = ui_menu.items.v[ix].next) {
        if (ui_menu_item_selectable(&ui_menu.items.v[ix])) return ix;
    }
    return ui_menu_nil;
}

static uint32_t ui_menu_step_selectable(uint32_t pane_ix, uint32_t cur, int dir)
{
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    uint32_t first = ui_menu_nil;
    uint32_t last = ui_menu_nil;
    uint32_t prev_before = ui_menu_nil;
    bool seen = false;

    for (uint32_t ix = p->head; ix != ui_menu_nil; ix = ui_menu.items.v[ix].next) {
        if (!ui_menu_item_selectable(&ui_menu.items.v[ix])) continue;
        if (first == ui_menu_nil) first = ix;
        last = ix;

        if (ix == cur) {
            seen = true;
            continue;
        }
        if (dir > 0 && seen) return ix;
        if (dir < 0 && !seen) prev_before = ix;
    }

    if (cur == ui_menu_nil) return dir > 0 ? first : last;
    if (dir > 0) return first;
    return prev_before != ui_menu_nil ? prev_before : last;
}

static bool ui_menu_open_sub(size_t parent_depth, uint32_t item_ix, bool select_first)
{
    if (parent_depth + 1 >= ui_menu_depth_cap) return false;
    const struct ui_menu_item *it = &ui_menu.items.v[item_ix];
    if (it->kind != ui_menu_item_sub || it->disabled || it->sub_pane == ui_menu_nil)
        return false;

    struct ui_menu_pane *sub = &ui_menu.panes.v[it->sub_pane];
    if (!sub->count) return false;

    const struct ui_menu_pane *parent = &ui_menu.panes.v[ui_menu.open_panes[parent_depth]];
    struct dim sub_dim = ui_menu_measure_pane(it->sub_pane, ui_menu.s->min_w);
    unit item_y = ui_menu_item_y(ui_menu.open_panes[parent_depth], item_ix);
    struct rect anchor = make_rect(
            parent->rect.x, item_y - ui_menu.s->pad.h, parent->rect.w, ui_menu.s->row_h);

    sub->rect = ui_rect_clamp_popup(anchor, sub_dim, engine_area(), false);
    sub->hover_ix = select_first ? ui_menu_first_selectable(it->sub_pane) : ui_menu_nil;

    ui_menu.open_panes[parent_depth + 1] = it->sub_pane;
    ui_menu.open_depth = parent_depth + 2;
    return true;
}


// -----------------------------------------------------------------------------
// overlay ops
// -----------------------------------------------------------------------------

static void ui_menu_reset_open(void)
{
    ui_menu.open = false;
    ui_menu.open_depth = 0;
    ui_menu.building = false;
    ui_menu.owner = nullptr;
}

static void ui_menu_overlay_dismiss(void *)
{
    ui_menu_reset_open();
    ui_menu.result_id = 0;
    ui_menu.result_owner = nullptr;
}

static struct rect ui_menu_overlay_bounds(void *)
{
    return ui_menu_rect(0);
}

static ssize_t ui_menu_pane_at(struct pos pos)
{
    for (size_t d = ui_menu.open_depth; d > 0; --d) {
        uint32_t pane_ix = ui_menu.open_panes[d - 1];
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

    ui_menu.result_id = it->id;
    ui_menu.result_owner = ui_menu.owner;
    ui_menu_close_popup();
}

static void ui_menu_event_mouse(void)
{
    struct pos cursor = ev_mouse_pos();
    ssize_t hit_d = ui_menu_pane_at(cursor);

    if (ev_mouse() != nullptr) {
        if (hit_d < 0) {
            uint32_t leaf = ui_menu.open_panes[ui_menu.open_depth - 1];
            ui_menu.panes.v[leaf].hover_ix = ui_menu_nil;
        }
        else {
            size_t d = (size_t) hit_d;
            uint32_t pane_ix = ui_menu.open_panes[d];
            uint32_t ix = ui_menu_hit_item(pane_ix, cursor);
            ui_menu.panes.v[pane_ix].hover_ix = ix;

            if (ix != ui_menu_nil && ui_menu.items.v[ix].kind == ui_menu_item_sub) {
                uint32_t sub_ix = ui_menu.items.v[ix].sub_pane;
                if (d + 1 >= ui_menu.open_depth || ui_menu.open_panes[d + 1] != sub_ix)
                    (void) ui_menu_open_sub(d, ix, false);
            }
            else if (ix != ui_menu_nil) {
                ui_menu.open_depth = d + 1;
            }
        }
    }

    if (hit_d >= 0) ev_consume_all_scroll();

    ev_foreach_button(ev) {
        if (!ui_menu.open) break;
        if (ev->button != ev_button_left) continue;
        ssize_t d = ui_menu_pane_at(cursor);
        if (d < 0) continue;

        ev_consume_button(ev);
        if (ev->state == ev_state_down) {
            uint32_t ix = ui_menu_hit_item(ui_menu.open_panes[d], cursor);
            ui_menu.panes.v[ui_menu.open_panes[d]].hover_ix = ix;
            ui_menu_activate_item((size_t) d, ix);
        }
    }
}

static void ui_menu_event_keys(void)
{
    ev_foreach_key(ev) {
        if (!ui_menu.open) break;
        if (ev->state == ev_state_up) continue;
        if (!ev_mods_eq(ev->mods, ev_mods_nil)) continue;

        size_t d = ui_menu.open_depth - 1;
        uint32_t pane_ix = ui_menu.open_panes[d];
        struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];

        switch (ev->c)
        {
        case ev_key_up: {
            p->hover_ix = ui_menu_step_selectable(pane_ix, p->hover_ix, -1);
            ev_consume_key(ev);
            break;
        }
        case ev_key_down: {
            p->hover_ix = ui_menu_step_selectable(pane_ix, p->hover_ix, 1);
            ev_consume_key(ev);
            break;
        }
        case ev_key_right: {
            if (p->hover_ix != ui_menu_nil)
                (void) ui_menu_open_sub(d, p->hover_ix, true);
            ev_consume_key(ev);
            break;
        }
        case ev_key_left: {
            if (ui_menu.open_depth > 1) ui_menu.open_depth--;
            ev_consume_key(ev);
            break;
        }
        case ev_key_return:
        case ev_key_space: {
            ev_consume_key(ev);
            ui_menu_activate_item(d, p->hover_ix);
            break;
        }
        default: { break; }
        }
    }
}

static void ui_menu_overlay_event(void *)
{
    if (!ui_menu.open || !ui_menu.open_depth) return;
    ui_menu_event_mouse();
    if (ui_menu.open) ui_menu_event_keys();
}

static void ui_menu_render_leading(
        render_layer layer,
        const struct ui_menu_style *s,
        const struct ui_menu_item *it,
        struct rect slot,
        struct rgba fg)
{
    if (it->radio) {
        struct pos c = make_pos(slot.x + slot.w / 2, slot.y + slot.h / 2);
        struct rgba ring = it->disabled ? s->fg_disabled : s->fg_icon;
        render_circle(layer, c, 4.5, (struct render_circle_opts) {
            .stroke = it->checked ? (it->disabled ? s->fg_disabled : s->check) : ring,
            .stroke_width = 1.0f,
        });
        if (it->checked) {
            render_circle(layer, c, 2.5, (struct render_circle_opts) {
                .center = it->disabled ? s->fg_disabled : s->check,
                .edge = it->disabled ? s->fg_disabled : s->check,
            });
        }
        return;
    }

    if (it->checked) {
        struct rgba tint = it->disabled ? s->fg_disabled : s->check;
        render_icon(layer, icon_check, slot, (struct render_icon_opts) { .tint = tint });
        return;
    }

    if (icon_valid(it->icon)) {
        struct rgba tint = it->disabled
            ? s->fg_disabled
            : (it->danger ? s->fg_danger : fg);
        render_icon(layer, it->icon, slot, (struct render_icon_opts) { .tint = tint });
    }
}

static void ui_menu_render_row(
        render_layer layer_bg,
        render_layer layer_fg,
        const struct ui_menu_pane *p,
        const struct ui_menu_item *it,
        struct rect row_r,
        bool hovered)
{
    const struct ui_menu_style *s = ui_menu.s;

    if (it->kind == ui_menu_item_sep) {
        unit ly = row_r.y + row_r.h / 2;
        render_rect(layer_bg, make_rect(row_r.x, ly, row_r.w, 1),
                (struct render_rect_opts) { .fill = s->sep });
        return;
    }

    if (hovered) {
        render_rect(layer_bg, row_r, (struct render_rect_opts) {
            .fill = s->row_hover,
            .radius = s->row_radius,
        });
    }

    struct rgba fg = it->disabled
        ? s->fg_disabled
        : (it->danger ? s->fg_danger : (hovered ? s->fg_hover : s->fg));

    unit x = row_r.x + s->row_pad.w;
    if (p->has_leading) {
        struct rect icon_r = make_rect(
                x, row_r.y + (row_r.h - s->icon_px) / 2, s->icon_px, s->icon_px);
        ui_menu_render_leading(layer_fg, s, it, icon_r, it->danger ? fg : s->fg_icon);
        x += s->icon_px + s->gap;
    }

    unit right_edge = row_r.x + row_r.w - s->row_pad.w;
    if (it->kind == ui_menu_item_sub) {
        struct rect chev_r = make_rect(
                right_edge - s->icon_px, row_r.y + (row_r.h - s->icon_px) / 2,
                s->icon_px, s->icon_px);
        struct rgba tint = it->disabled ? s->fg_disabled : (hovered ? s->fg_hover : s->fg_icon);
        render_icon(layer_fg, icon_chevron_right, chev_r, (struct render_icon_opts) { .tint = tint });
    }
    else if (it->shortcut[0] != '\0') {
        struct str sc = make_str_cstr(it->shortcut);
        unit sc_w = font_measure(s->shortcut_font, sc).w;
        unit sc_h = font_metrics(s->shortcut_font).line_h;
        unit sx = right_edge - sc_w;
        unit sy = row_r.y + (row_r.h - sc_h) / 2;
        struct rgba sc_fg = it->disabled ? s->fg_disabled : s->fg_shortcut;
        render_text(layer_fg, s->shortcut_font, make_pos(sx, sy), sc,
                (struct render_text_opts) { .fg = sc_fg });
    }

    if (it->text.len) {
        unit avail_w = right_edge - x - (p->trail_w > 0 ? (s->gap * 2 + p->trail_w) : 0);
        if (avail_w > 0) {
            unit line_h = font_metrics(s->font).line_h;
            unit ty = row_r.y + (row_r.h - line_h) / 2;
            render_clip_push(make_rect(x, row_r.y, avail_w, row_r.h));
            render_text(layer_fg, s->font, make_pos(x, ty), strbuf_str(&it->text),
                    (struct render_text_opts) { .fg = fg });
            render_clip_pop();
        }
    }
}

static void ui_menu_render_pane(uint32_t pane_ix)
{
    const struct ui_menu_style *s = ui_menu.s;
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];

    const render_layer layer_bg = render_layer_push(3);
    render_rect(layer_bg, p->rect, (struct render_rect_opts) {
        .fill = s->bg,
        .stroke = s->border,
        .stroke_width = 1.0f,
        .radius = s->radius,
    });

    unit x = p->rect.x + s->pad.w;
    unit y = p->rect.y + s->pad.h;
    unit w = locus_max(p->rect.w - (s->pad.w * 2), (unit) 0);

    for (uint32_t ix = p->head; ix != ui_menu_nil; ix = ui_menu.items.v[ix].next) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        unit h = ui_menu_item_h(s, it);
        if (w > 0) {
            ui_menu_render_row(
                    layer_bg + 1, layer_bg + 2, p, it,
                    make_rect(x, y, w, h), ix == p->hover_ix);
        }
        y += h;
    }

    render_layer_pop();
}

static void ui_menu_overlay_render(void *)
{
    if (!ui_menu.open || !ui_menu.open_depth) return;
    for (size_t d = 0; d < ui_menu.open_depth; ++d)
        ui_menu_render_pane(ui_menu.open_panes[d]);
}

static const struct ui_overlay_ops ui_menu_overlay_ops = {
    .event = ui_menu_overlay_event,
    .render = ui_menu_overlay_render,
    .dismiss = ui_menu_overlay_dismiss,
    .bounds = ui_menu_overlay_bounds,
    .hit = ui_menu_overlay_hit,
};


// -----------------------------------------------------------------------------
// menu
// -----------------------------------------------------------------------------

void ui_menu_init(void)
{
    ui_menu_close();
}

void ui_menu_close(void)
{
    if (ui_overlay_has(&ui_menu))
        ui_overlay_pop(&ui_menu);

    for (size_t i = 0; i < ui_menu.items.cap; ++i)
        strbuf_free(&ui_menu.items.v[i].text);
    arr_free(&ui_menu.items);
    arr_free(&ui_menu.panes);
    ui_menu = (typeof(ui_menu)) {0};
}

static void ui_menu_begin_common(
        const void *owner, struct rect anchor, unit min_w, bool below)
{
    assert(owner);
    if (ui_overlay_has(&ui_menu))
        ui_overlay_pop(&ui_menu);

    for (size_t i = 0; i < ui_menu.items.len; ++i)
        strbuf_clear(&ui_menu.items.v[i].text);
    arr_clear(&ui_menu.items);
    arr_clear(&ui_menu.panes);

    ui_menu.s = &ui_st.menu;
    ui_menu.owner = owner;
    ui_menu.anchor = anchor;
    ui_menu.min_w = min_w;
    ui_menu.below = below;
    ui_menu.building = true;
    ui_menu.open = false;
    ui_menu.open_depth = 0;
    ui_menu.result_id = 0;
    ui_menu.result_owner = nullptr;

    ui_menu.build.stack[0] = ui_menu_alloc_pane();
    ui_menu.build.depth = 1;
}

void ui_context_menu_begin(const void *owner, struct pos pos)
{
    ui_menu_begin_common(owner, make_rect(pos.x, pos.y, 0, 0), 0, true);
}

void ui_menu_begin_anchored(
        const void *owner, struct rect anchor, unit min_w, bool below)
{
    ui_menu_begin_common(owner, anchor, min_w, below);
}

void ui_menu_add(uint64_t id, struct ui_menu_item_opts opts)
{
    assert(ui_menu.building && ui_menu.build.depth > 0);
    assert(id != 0);

    uint32_t pane_ix = ui_menu.build.stack[ui_menu.build.depth - 1];
    uint32_t ix = ui_menu_append_item(pane_ix, ui_menu_item_action);
    struct ui_menu_item *it = &ui_menu.items.v[ix];
    it->id = id;
    if (opts.text) strbuf_set_cstr(&it->text, opts.text);
    ui_menu_format_shortcut(it, opts.shortcut, opts.shortcut_text);
    it->icon = opts.icon;
    it->disabled = opts.disabled;
    it->checked = opts.checked;
    it->radio = opts.radio;
    it->danger = opts.danger;
}

void ui_menu_sep(void)
{
    assert(ui_menu.building && ui_menu.build.depth > 0);
    uint32_t pane_ix = ui_menu.build.stack[ui_menu.build.depth - 1];
    (void) ui_menu_append_item(pane_ix, ui_menu_item_sep);
}

bool ui_menu_sub_begin(const char *text, enum icon_id icon)
{
    assert(ui_menu.building && ui_menu.build.depth > 0);
    if (ui_menu.build.depth >= ui_menu_depth_cap) return false;

    uint32_t parent_ix = ui_menu.build.stack[ui_menu.build.depth - 1];
    uint32_t sub_pane = ui_menu_alloc_pane();
    uint32_t ix = ui_menu_append_item(parent_ix, ui_menu_item_sub);

    struct ui_menu_item *it = &ui_menu.items.v[ix];
    if (text) strbuf_set_cstr(&it->text, text);
    it->icon = icon;
    it->sub_pane = sub_pane;

    ui_menu.build.stack[ui_menu.build.depth++] = sub_pane;
    return true;
}

void ui_menu_sub_end(void)
{
    assert(ui_menu.building && ui_menu.build.depth > 1);
    ui_menu.build.depth--;
}

void ui_context_menu_open(void)
{
    assert(ui_menu.building && ui_menu.build.depth == 1);
    ui_menu.building = false;

    if (!ui_menu.panes.len || !ui_menu.panes.v[0].count) {
        ui_menu.owner = nullptr;
        return;
    }

    struct dim d = ui_menu_measure_pane(0, ui_menu.min_w);
    ui_menu.panes.v[0].rect = ui_rect_clamp_popup(
            ui_menu.anchor, d, engine_area(), ui_menu.below);
    ui_menu.panes.v[0].hover_ix = ui_menu_nil;

    ui_menu.open_panes[0] = 0;
    ui_menu.open_depth = 1;
    ui_menu.open = ui_overlay_push(
            ui_overlay_popup, &ui_menu_overlay_ops, &ui_menu, nullptr);
    if (!ui_menu.open) ui_menu_reset_open();
}

void ui_menu_close_popup(void)
{
    if (ui_overlay_has(&ui_menu))
        ui_overlay_pop(&ui_menu);
    ui_menu_reset_open();
}

bool ui_menu_is_open(const void *owner)
{
    if (!ui_menu.open) return false;
    return owner ? (ui_menu.owner == owner) : true;
}

uint64_t ui_context_menu_poll(const void *owner)
{
    assert(owner);
    if (!ui_menu.result_id || ui_menu.result_owner != owner) return 0;

    uint64_t id = ui_menu.result_id;
    ui_menu.result_id = 0;
    ui_menu.result_owner = nullptr;
    return id;
}

struct rect ui_menu_rect(size_t depth)
{
    if (!ui_menu.open || depth >= ui_menu.open_depth) return rect_nil();
    return ui_menu.panes.v[ui_menu.open_panes[depth]].rect;
}
