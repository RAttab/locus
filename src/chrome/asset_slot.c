/* asset_slot.c
   Rémi Attab (remi.attab@gmail.com), 16 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers & widget ops
// -----------------------------------------------------------------------------

constexpr unit chrome_asset_slot_thumb_sz = 26;
constexpr unit chrome_asset_slot_pad      = 4;
constexpr unit chrome_asset_slot_min_w    = 96;

enum icon_id chrome_asset_kind_icon(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_object: { return icon_stamp; }
    case asset_kind_floor:  { return icon_rect; }
    case asset_kind_path:   { return icon_curve; }
    case asset_kind_wall:   { return icon_wall; }
    case asset_kind_portal: { return icon_door; }
    case asset_kind_light:  { return icon_light; }
    case asset_kind_prefab: { return icon_folder; }
    default:                { return icon_assets; }
    }
}

static struct dim chrome_asset_slot_op_measure(const struct ui_widget *, struct dim)
{
    return make_dim(chrome_asset_slot_min_w, chrome_asset_slot_h);
}

static void chrome_asset_slot_op_render(struct ui_widget *w)
{
    chrome_asset_slot_render((struct chrome_asset_slot *) w);
}

static void chrome_asset_slot_op_free(struct ui_widget *w)
{
    chrome_asset_slot_free((struct chrome_asset_slot *) w);
}

static const struct ui_widget_ops chrome_asset_slot_ops = {
    .measure = chrome_asset_slot_op_measure,
    .render = chrome_asset_slot_op_render,
    .free = chrome_asset_slot_op_free,
};


// -----------------------------------------------------------------------------
// lifecycle & setters
// -----------------------------------------------------------------------------

struct chrome_asset_slot chrome_asset_slot_new(struct chrome_asset_slot_opts opts)
{
    struct chrome_asset_slot slot = {
        .kind = opts.kind,
        .empty_checker = opts.empty_checker,
    };

    slot.w = make_ui_widget(make_dim(chrome_asset_slot_min_w, chrome_asset_slot_h));
    slot.w.tabbable = true;
    slot.w.ops = &chrome_asset_slot_ops;
    slot.w.id = opts.id;
    slot.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    return slot;
}

void chrome_asset_slot_free(struct chrome_asset_slot *slot)
{
    if (!slot) return;
    ui_widget_free(&slot->w);
    strbuf_free(&slot->name);
    strbuf_free(&slot->sub);
    *slot = (struct chrome_asset_slot) {0};
}

void chrome_asset_slot_set(
        struct chrome_asset_slot *slot,
        asset_id asset,
        struct str name,
        struct str sub,
        enum chrome_asset_slot_mode mode)
{
    assert(slot);
    slot->asset = asset;
    slot->mode = mode;
    strbuf_set(&slot->name, name);
    strbuf_set(&slot->sub, sub);
}


// -----------------------------------------------------------------------------
// event & render
// -----------------------------------------------------------------------------

bool chrome_asset_slot_event(struct chrome_asset_slot *slot)
{
    assert(slot);
    if (!ui_widget_active(slot)) {
        ui_capture_release(&slot->w);
        return false;
    }

    bool clicked = false;
    bool hover = ui_widget_hover(slot);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;
        if (ev->state == ev_state_down && hover) {
            ui_focus_acquire(slot->w.panel, slot);
            ui_capture_set(&slot->w, ev_button_left);
            ev_consume_button(ev);
        }
        else if (ev->state == ev_state_up && ui_capture_is(&slot->w)) {
            ui_capture_release(&slot->w);
            ev_consume_button(ev);
            if (hover) clicked = true;
        }
    }

    if (ui_focus_element() == &slot->w) {
        ev_foreach_key(ev) {
            if (ev->state != ev_state_down) continue;
            if (ev->mods & ui_shortcut_mod_mask) continue;
            if (ev->c == ev_key_return || ev->c == ev_key_space) {
                ev_consume_key(ev);
                if (ev->c == ev_key_space) ui_widget_consume_space_text();
                clicked = true;
            }
        }
    }

    return clicked;
}

static void chrome_asset_slot_colors(
        const struct chrome_asset_slot *slot,
        bool hover,
        bool down,
        struct rgba *bg_out,
        struct rgba *border_out,
        struct rgba *name_out,
        struct rgba *sub_out)
{
    if (slot->w.disabled) {
        *bg_out = ui_st.bg.ctrl.disabled;
        *border_out = ui_st.border.subtle;
        *name_out = ui_st.fg.disabled;
        *sub_out = ui_st.fg.disabled;
        return;
    }

    switch (slot->mode)
    {
    case chrome_asset_slot_picking: {
        *bg_out = down ? ui_st.pick.bg : (hover ? ui_st.pick.hover : ui_st.pick.bg);
        *border_out = ui_st.pick.border.base;
        *name_out = ui_st.fg.strong;
        *sub_out = ui_st.pick.fg;
        return;
    }
    case chrome_asset_slot_active: {
        *bg_out = down ? ui_st.accent.bg : (hover ? ui_st.select.hover : ui_st.accent.bg);
        *border_out = ui_st.accent.border;
        *name_out = ui_st.fg.strong;
        *sub_out = ui_st.accent.fg;
        return;
    }
    default: {
        *bg_out = down ? ui_st.bg.ctrl.pressed : (hover ? ui_st.bg.ctrl.hover : ui_st.bg.ctrl.base);
        *border_out = hover ? ui_st.border.strong : ui_st.border.base;
        *name_out = (slot->asset || hover) ? ui_st.fg.strong : ui_st.fg.base;
        *sub_out = ui_st.fg.muted;
        return;
    }
    }
}

void chrome_asset_slot_render(struct chrome_asset_slot *slot)
{
    assert(slot);
    struct rect r = slot->w.r;
    if (r.w <= 0 || r.h <= 0) return;

    bool hover = ui_widget_hover(slot);
    bool down = ui_capture_is(&slot->w) && hover;

    struct rgba bg = {0}, border = {0}, name_fg = {0}, sub_fg = {0};
    chrome_asset_slot_colors(slot, hover, down, &bg, &border, &name_fg, &sub_fg);

    render_layer l = render_layer_push(4);
    render_rect(l, r, (struct render_rect_opts) {
        .fill = bg,
        .stroke = border,
        .stroke_width = 1.0f,
        .radius = ui_radius_ctrl,
    });

    unit thumb_sz = locus_min(chrome_asset_slot_thumb_sz, locus_max(r.h - chrome_asset_slot_pad * 2, (unit) 0));
    unit thumb_w = locus_min(thumb_sz, locus_max(r.w - chrome_asset_slot_pad * 2, (unit) 0));
    unit tx = r.x + chrome_asset_slot_pad;
    if (thumb_w > 0 && thumb_sz > 0) {
        struct rect thumb_r = make_rect(
                r.x + chrome_asset_slot_pad, r.y + (r.h - thumb_sz) / 2, thumb_w, thumb_sz);
        render_rect(l + 1, thumb_r, (struct render_rect_opts) {
            .fill = ui_st.bg.well,
            .stroke = ui_st.border.strong,
            .stroke_width = 1.0f,
            .radius = ui_radius_row,
        });

        struct assets_tex tex = {0};
        struct assets_info info = {0};
        struct assets_db *db = session_assets_db();
        if (db && slot->asset) {
            tex = assets_db_thumb_get(db, slot->asset, 0U);
            (void) assets_db_info(db, slot->asset, &info);
        }

        struct rect inner = ui_rect_inset(thumb_r, make_dim(1, 1));
        if (inner.w > 0 && inner.h > 0) {
            ui_widget_render_preview(l + 2, l + 3, (struct ui_preview_render_opts) {
                .box = inner,
                .tex = tex.tex,
                .uv = tex.uv,
                .src = { info.w ? info.w : tex.w, info.h ? info.h : tex.h },
                .checker = { .on = slot->empty_checker || slot->asset != asset_id_nil, .sz = 6 },
                .placeholder = {
                    .icon = chrome_asset_kind_icon(slot->kind),
                    .px = ui_icon_sm,
                    .fg = ui_st.fg.muted,
                },
            });
        }
        tx = thumb_r.x + thumb_r.w + ui_gap_md;
    }

    unit tw = locus_max((r.x + r.w - ui_gap_md) - tx, (unit) 0);
    if (tw > 0) {
        struct str name = strbuf_str(&slot->name);
        struct str sub = strbuf_str(&slot->sub);
        if (sub.len > 0) {
            unit h_name = font_metrics(ui_st.font.small).line_h;
            unit h_sub = font_metrics(ui_st.font.caption).line_h;
            unit total_h = h_name + h_sub;
            unit ty = r.y + (r.h - total_h) / 2;
            if (name.len) {
                ui_widget_render_text_clipped(
                        l + 3, ui_st.font.small, make_rect(tx, ty, tw, h_name), name, name_fg);
            }
            ui_widget_render_text_clipped(
                    l + 3, ui_st.font.caption, make_rect(tx, ty + h_name, tw, h_sub), sub, sub_fg);
        }
        else if (name.len) {
            ui_widget_render_text_clipped(
                    l + 3, ui_st.font.small, make_rect(tx, r.y, tw, r.h), name, name_fg);
        }
    }

    ui_widget_render_focus(l + 3, slot, ui_radius_ctrl);
    render_layer_pop();
}
