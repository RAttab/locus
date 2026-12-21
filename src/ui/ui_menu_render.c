/* ui_menu_render.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_menu_render_leading(
        render_layer layer,
        const struct ui_menu_style *s,
        const struct ui_menu_item *it,
        struct rect row,
        unit x,
        struct rgba fg)
{
    if (it->radio) {
        struct pos c = make_pos(x + s->icon_px / 2, row.y + row.h / 2);
        struct rgba ring = it->disabled ? s->fg.disabled : s->fg.icon;
        struct rgba dot = it->disabled ? s->fg.disabled : s->check;
        render_circle(layer, c, 4.5, (struct render_circle_opts) {
            .stroke = it->checked ? dot : ring,
            .stroke_width = 1.0f,
        });
        if (it->checked)
            render_circle(layer, c, 2.5, (struct render_circle_opts) { .center = dot, .edge = dot });
        return;
    }

    if (it->checked) {
        struct rgba tint = it->disabled ? s->fg.disabled : s->check;
        ui_widget_render_icon(layer, icon_check, icon_style_outline, row, x, s->icon_px, tint);
        return;
    }

    if (icon_valid(it->icon)) {
        struct rgba tint = it->disabled
            ? s->fg.disabled
            : (it->danger ? s->fg.danger : fg);
        ui_widget_render_icon(layer, it->icon, icon_style_outline, row, x, s->icon_px, tint);
    }
}

static void ui_menu_render_trailing(
        render_layer layer,
        const struct ui_menu_style *s,
        const struct ui_menu_item *it,
        struct rect row_r,
        unit right_edge,
        bool hovered)
{
    if (it->kind == ui_menu_item_sub) {
        struct rgba tint = it->disabled ? s->fg.disabled : (hovered ? s->fg.hover : s->fg.icon);
        ui_widget_render_icon(
                layer, icon_chevron_right, icon_style_outline,
                row_r, right_edge - s->icon_px, s->icon_px, tint);
        return;
    }
    if (ui_shortcut_is_nil(it->shortcut)) return;

    struct ui_shortcut_str sc = ui_shortcut_fmt(it->shortcut);
    if (!sc.len) return;

    struct str text = ui_shortcut_str(&sc);
    unit sc_w = font_measure(s->shortcut_font, text).w;
    struct rgba sc_fg = it->disabled ? s->fg.disabled : s->fg.shortcut;
    ui_widget_render_text_clipped(
            layer, s->shortcut_font,
            make_rect(right_edge - sc_w, row_r.y, sc_w, row_r.h), text, sc_fg);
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
                (struct render_rect_opts) { .fill = s->sep.color });
        return;
    }

    if (hovered) {
        render_rect(layer_bg, row_r, (struct render_rect_opts) {
                    .fill = s->row.hover,
                    .radius = s->row.radius
                });
    }

    struct rgba fg = it->disabled
        ? s->fg.disabled
        : (it->danger ? s->fg.danger : (hovered ? s->fg.hover : s->fg.base));

    unit x = row_r.x + s->row.pad.w;
    if (p->has_leading) {
        ui_menu_render_leading(layer_fg, s, it, row_r, x, it->danger ? fg : s->fg.icon);
        x += s->icon_px + s->gap;
    }

    unit right_edge = row_r.x + row_r.w - s->row.pad.w;
    ui_menu_render_trailing(layer_fg, s, it, row_r, right_edge, hovered);

    if (it->text.len) {
        unit avail_w = right_edge - x - (p->trail_w > 0 ? (s->gap * 2 + p->trail_w) : 0);
        ui_widget_render_text_clipped(
                layer_fg, s->font, make_rect(x, row_r.y, avail_w, row_r.h),
                strbuf_str(&it->text), fg);
    }
}

static void ui_menu_render_pane(uint32_t pane_ix)
{
    const struct ui_menu_style *s = ui_menu.s;
    struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];

    const render_layer layer_bg = render_layer_push(3);
    render_rect(layer_bg, p->rect, (struct render_rect_opts) {
        .fill = s->bg,
        .stroke = s->border,
        .stroke_width = 1.0f,
        .radius = s->radius,
    });

    if (pane_ix == 0 && ui_menu.search.enabled)
        ui_input_render(&ui_menu.search.in);

    struct rect vp = ui_scroll_viewport(&p->scroll);
    if (vp.w > 0 && vp.h > 0) {
        unit y = vp.y - p->scroll.y.off;
        bool any_visible = false;
        render_clip_push(vp);
        ui_menu_foreach_item(p, ix) {
            const struct ui_menu_item *it = &ui_menu.items.v[ix];
            if (!ui_menu_item_visible(pane_ix, it)) continue;
            any_visible = true;
            unit h = ui_menu_item_h(s, it);
            if (y + h > vp.y && y < vp.y + vp.h) {
                ui_menu_render_row(
                        layer_bg + 1, layer_bg + 2, p, it,
                        make_rect(vp.x, y, vp.w, h), ix == p->hover_ix);
            }
            y += h;
            if (y >= vp.y + vp.h) break;
        }
        if (!any_visible) {
            struct str msg = str_lit("No matches");
            unit tw = font_measure(s->font, msg).w;
            unit tx = vp.x + locus_max((vp.w - tw) / 2, (unit) 0);
            ui_widget_render_text_clipped(
                    layer_bg + 2, s->font, make_rect(tx, vp.y, vp.w - (tx - vp.x), vp.h),
                    msg, ui_st.fg.muted);
        }
        render_clip_pop();
    }

    ui_scroll_render(&p->scroll);
    render_layer_pop();
}

static void ui_menu_overlay_render(void *)
{
    if (!ui_menu.open.active || !ui_menu.open.depth) return;
    for (size_t d = 0; d < ui_menu.open.depth; ++d) {
        render_layer_push_max();
        ui_menu_render_pane(ui_menu.open.panes[d]);
        render_layer_pop();
    }
}

#undef ui_menu_foreach_item
