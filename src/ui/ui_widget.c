/* ui_widget.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// widget
// -----------------------------------------------------------------------------

void ui_widget_set_cmd(void *elem, ui_cmd_t cmd)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    w->cmd = cmd;
}

void ui_widget_deactivate(void *elem)
{
    struct ui_widget *w = elem;
    if (!w || !ui_widget_valid(w)) return;

    if (w->ops && w->ops->deactivate) w->ops->deactivate(w);
    ui_focus_clear(w);
    ui_capture_release(w);
}

void ui_widget_free(void *elem)
{
    struct ui_widget *w = elem;
    if (!w || !ui_widget_valid(w)) return;

    ui_capture_release(w);
    ui_focus_forget(w);
    ui_tooltip_unset();
    ui_str_free(&w->tooltip);
}

void ui_widget_dirty(void *elem)
{
    struct ui_widget *w = elem;
    if (!w || !ui_widget_valid(w)) return;
    if (w->tree) ui_layout_tree_dirty(w->tree);
}

void ui_widget_set_tooltip(void *elem, struct ui_str tooltip)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    ui_str_free(&w->tooltip);
    w->tooltip = tooltip;
}

void ui_widget_set_id(void *elem, const char *id)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    w->id = id;
}

bool ui_widget_active(const void *elem)
{
    const struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    if (w->disabled) return false;
    if (w->tree && w->node != ui_node_nil)
        return ui_node_is_visible(w->tree, w->node);
    return true;
}

static bool ui_widget_can_hover(const struct ui_widget *w)
{
    if (!ui_widget_active(w)) return false;
    if (w->panel && !w->panel->visible) return false;
    if (ui_capture_any() && !ui_capture_is(w)) return false;
    if (w->panel && w->panel->occluded && !ui_capture_is(w)) return false;
    if (ui_overlay_blocks_panel(w->panel)) return false;
    return true;
}

bool ui_widget_hover(const void *elem)
{
    const struct ui_widget *w = elem;
    if (!ui_widget_can_hover(w)) return false;
    struct rect vr = ui_widget_visible_rect(w);
    return !rect_is_nil(vr) && ev_mouse_in(vr);
}

void ui_widget_consume_space_text(void)
{
    ev_foreach_text(ev) {
        if (ev->codepoint == ' ') {
            ev_consume_text(ev);
            break;
        }
    }
}

bool ui_widget_activate_rect_event(void *elem, struct rect hit)
{
    struct ui_widget *w = elem;
    if (!ui_widget_active(w)) return false;

    bool ret = false;
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;

        if (ev->state == ev_state_down) {
            if (!ui_widget_can_hover(w) || rect_is_nil(hit) || !ev_mouse_in(hit))
                continue;
            ui_capture_set(w, ev_button_left);
            ev_consume_button(ev);
        }
        else if (ev->state == ev_state_up && ui_capture_is(w)) {
            bool ok = !rect_is_nil(hit) && ev_mouse_in(hit);
            ui_capture_release(w);
            ev_consume_button(ev);
            if (ok) ret = true;
        }
    }

    if (!w->panel || (w->panel->visible && !ui_overlay_blocks_panel(w->panel))) {
        if (ui_focus_element() == w) {
            if (ev_key_press(ev_key_return, ev_mods_nil)) {
                ret = true;
            }
            else if (ev_key_press(ev_key_space, ev_mods_nil)) {
                ui_widget_consume_space_text();
                ret = true;
            }
        }

        if (w->cmd && ui_cmd_poll(w->cmd))
            ret = true;
    }

    return ret;
}

bool ui_widget_activate_event(void *elem)
{
    const struct ui_widget *w = elem;
    return ui_widget_activate_rect_event(elem, ui_widget_visible_rect(w));
}

struct rect ui_widget_visible_rect(const struct ui_widget *w)
{
    if (!w || w->w <= 0 || w->h <= 0) return rect_nil();
    if (w->tree && w->node != ui_node_nil)
        return ui_node_clip_rect(w->tree, w->node, w->r);
    return w->r;
}

void ui_widget_sync_child(struct ui_widget *child, const struct ui_widget *parent)
{
    assert(child && parent);
    child->panel = parent->panel;
    child->tree = parent->tree;
    child->node = parent->node;
    child->disabled = parent->disabled;
}

void ui_widget_visible(void *elem, bool visible)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    if (w->tree && w->node != ui_node_nil)
        ui_node_visible(w->tree, w->node, visible);
}

bool ui_widget_is_visible(const void *elem)
{
    const struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    if (w->tree && w->node != ui_node_nil)
        return ui_node_is_visible(w->tree, w->node);
    return true;
}

void ui_widget_disabled(void *elem, bool disabled)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    if (w->disabled == disabled) return;

    w->disabled = disabled;
    if (disabled) ui_widget_deactivate(w);
}


// -----------------------------------------------------------------------------
// shared render helpers
// -----------------------------------------------------------------------------

void ui_widget_render_focus(render_layer layer, const void *elem, float radius)
{
    const struct ui_widget *w = elem;
    if (!ui_widget_active(w) || ui_focus_element() != w) return;
    render_rect(layer, w->r, (struct render_rect_opts) {
        .stroke = ui_st.border.focus,
        .stroke_width = 1.0f,
        .radius = radius,
    });
}

void ui_widget_render_checker(
        render_layer layer, struct rect r, unit cell, struct rgba a, struct rgba b)
{
    if (r.w <= 0 || r.h <= 0 || cell <= 0) return;
    render_checker(layer, r, (struct render_checker_opts) {
        .a = a, .b = b, .cell = (float) cell,
    });
}

struct rect ui_rect_fit_center(struct rect box, uint32_t src_w, uint32_t src_h)
{
    if (box.w <= 0 || box.h <= 0) return rect_nil();
    if (!src_w || !src_h) return box;

    uint32_t dw = 0, dh = 0;
    image_fit_size(src_w, src_h, (uint32_t) box.w, (uint32_t) box.h, &dw, &dh);
    if (!dw || !dh) return box;

    return make_rect(
            box.x + (box.w - (unit) dw) / 2,
            box.y + (box.h - (unit) dh) / 2,
            (unit) dw, (unit) dh);
}

void ui_widget_render_icon(
        render_layer layer,
        enum icon_id icon,
        enum icon_style style,
        struct rect row,
        unit x,
        unit icon_px,
        struct rgba tint)
{
    if (!icon_valid(icon) || icon_px <= 0) return;
    unit iy = row.y + (row.h - icon_px) / 2;
    render_icon(layer, icon, make_rect(x, iy, icon_px, icon_px),
            (struct render_icon_opts) {
                .style = style,
                .tint = icon_is_color(icon) ? rgba_nil() : tint,
            });
}

static struct str ui_widget_join_ellipsis(
        struct str s, size_t prefix_len, struct str ell,
        char *stack_buf, size_t stack_cap, struct strbuf *heap_buf)
{
    size_t total = prefix_len + ell.len;
    if (total <= stack_cap) {
        if (prefix_len) memcpy(stack_buf, s.str, prefix_len);
        memcpy(stack_buf + prefix_len, ell.str, ell.len);
        return make_str(stack_buf, total);
    }
    strbuf_reserve(heap_buf, total);
    strbuf_set(heap_buf, make_str(s.str, prefix_len));
    strbuf_append(heap_buf, ell);
    return strbuf_str(heap_buf);
}

static struct str ui_widget_trunc_ellipsis(
        struct font_spec font, struct str s, unit max_w,
        char *stack_buf, size_t stack_cap, struct strbuf *heap_buf,
        struct dim *out_dim)
{
    struct str ell = str_lit("\xe2\x80\xa6");
    struct dim ell_dim = font_measure(font, ell);
    if (max_w <= ell_dim.w) {
        *out_dim = ell_dim;
        return ell;
    }

    size_t limit = 0;
    while (limit < s.len && s.str[limit] != '\n') limit++;

    size_t cut = locus_min(
            font_hit_test(font, make_str(s.str, limit), make_pos(max_w - ell_dim.w, 0)),
            limit);

    struct dim best_dim = ell_dim;
    while (cut > 0) {
        struct str cand = ui_widget_join_ellipsis(
                s, cut, ell, stack_buf, stack_cap, heap_buf);
        struct dim d = font_measure(font, cand);
        if (d.w <= max_w) {
            best_dim = d;
            break;
        }
        cut = str_utf8_prev(s, cut);
    }
    while (cut < limit) {
        size_t next = str_utf8_next(s, cut);
        struct str cand = ui_widget_join_ellipsis(
                s, next, ell, stack_buf, stack_cap, heap_buf);
        struct dim d = font_measure(font, cand);
        if (d.w > max_w) break;
        cut = next;
        best_dim = d;
    }
    *out_dim = best_dim;
    return cut ? ui_widget_join_ellipsis(
            s, cut, ell, stack_buf, stack_cap, heap_buf) : ell;
}

void ui_widget_render_text_clipped(
        render_layer layer,
        struct font_spec font,
        struct rect box,
        struct str s,
        struct rgba fg)
{
    if (!s.len || box.w <= 0 || box.h <= 0) return;

    unit line_h = font_metrics(font).line_h;
    unit ty = box.y + (box.h - line_h) / 2;
    char stack_buf[256];
    locus_cleanup(strbuf_free) struct strbuf heap_buf = {0};

    struct str draw = s;
    struct dim draw_dim = font_measure(font, s);
    if (draw_dim.w > box.w) {
        draw = ui_widget_trunc_ellipsis(
                font, s, box.w, stack_buf, sizeof(stack_buf), &heap_buf, &draw_dim);
    }

    bool clipped = (line_h > box.h) || (draw_dim.h > box.h) || (draw_dim.w > box.w);
    if (clipped) render_clip_push(box);
    render_text(layer, font, make_pos(box.x, ty), draw,
            (struct render_text_opts) { .fg = fg });
    if (clipped) render_clip_pop();
}

void ui_widget_render_icon_text(render_layer layer, struct ui_icon_text_opts opts)
{
    if (opts.box.w <= 0 || opts.box.h <= 0) return;

    bool has_icon = icon_valid(opts.icon.id) && opts.icon.px > 0;
    bool has_text = opts.text.len > 0;
    if (!has_icon && !has_text) return;

    struct rect inner = ui_rect_inset(opts.box, opts.pad);
    if (inner.w <= 0 || inner.h <= 0) return;

    unit text_w = has_text ? font_measure(opts.font, opts.text).w : 0;
    unit line_h = has_text ? font_metrics(opts.font).line_h : 0;
    unit gap = (has_icon && has_text) ? opts.gap : 0;
    unit content_w = (has_icon ? opts.icon.px : 0) + gap + text_w;

    unit x = inner.x;
    if (opts.align == ui_align_center)
        x = inner.x + locus_max((inner.w - content_w) / 2, (unit) 0);
    else if (opts.align == ui_align_end)
        x = inner.x + locus_max(inner.w - content_w, (unit) 0);

    bool clipped = (content_w > inner.w) ||
                   (has_icon && opts.icon.px > inner.h) ||
                   (has_text && line_h > inner.h);
    if (clipped) render_clip_push(inner);

    if (has_icon) {
        ui_widget_render_icon(
                layer, opts.icon.id, opts.icon.style, inner, x, opts.icon.px, opts.icon.tint);
        x += opts.icon.px + gap;
    }
    if (has_text) {
        unit ty = inner.y + (inner.h - line_h) / 2;
        render_text(layer, opts.font, make_pos(x, ty), opts.text,
                (struct render_text_opts) { .fg = opts.fg });
    }

    if (clipped) render_clip_pop();
}

unit ui_widget_row_icon_px(unit h)
{
    return locus_bound(h - 2, (unit) 0, ui_icon_sm);
}

const struct ui_row_style *ui_widget_row_state(
        const struct ui_row_states *rows, bool selected, bool hover, bool disabled)
{
    assert(rows);
    if (disabled) return &rows->idle;
    if (selected && hover) return &rows->selected_hover;
    if (selected) return &rows->selected;
    if (hover) return &rows->hover;
    return &rows->idle;
}

void ui_widget_render_row(
        render_layer layer_bg, render_layer layer_fg, struct ui_row_render_opts opts)
{
    if (opts.row.w <= 0 || opts.row.h <= 0) return;
    if (!rgba_is_nil(opts.bg)) {
        render_rect(layer_bg, opts.row, (struct render_rect_opts) {
            .fill = opts.bg,
            .radius = opts.radius,
        });
    }

    unit icon_px = ui_widget_row_icon_px(opts.row.h);
    unit right_x = opts.row.x + opts.row.w - opts.pad_x;
    unit icon_rx = 0;
    if ((icon_valid(opts.icon_right.id) || opts.icon_right.reserve) &&
        ui_widget_row_right_icon_x(opts.row, opts.pad_x, opts.text_x, icon_px, &icon_rx))
    {
        if (icon_valid(opts.icon_right.id)) {
            ui_widget_render_icon(
                    layer_fg, opts.icon_right.id, opts.icon_right.style,
                    opts.row, icon_rx, icon_px, opts.icon_right.tint);
        }
        right_x = icon_rx - ui_gap_sm;
    }

    if (icon_valid(opts.badge.id) && icon_px > 0 && right_x - icon_px >= opts.text_x) {
        unit bx = right_x - icon_px;
        struct rgba btint = rgba_is_nil(opts.badge.tint) ? opts.fg : opts.badge.tint;
        ui_widget_render_icon(
                layer_fg, opts.badge.id, icon_style_outline,
                opts.row, bx, icon_px, btint);
        right_x = bx - ui_gap_sm;
    }

    unit tx = opts.text_x;
    if (icon_valid(opts.icon.id) && icon_px > 0 && tx + icon_px <= right_x) {
        ui_widget_render_icon(
                layer_fg, opts.icon.id, icon_style_outline,
                opts.row, tx, icon_px, opts.icon.tint);
        tx += icon_px + ui_gap_sm;
    }

    if (opts.text_right.str.len && right_x > tx) {
        struct font_spec rfont = opts.text_right.font.px > 0 ? opts.text_right.font : opts.font;
        struct rgba rfg = rgba_is_nil(opts.text_right.fg) ? opts.fg : opts.text_right.fg;
        unit rw = font_measure(rfont, opts.text_right.str).w;
        if (rw > 0 && tx + ui_gap_md + rw <= right_x) {
            unit rx = right_x - rw;
            ui_widget_render_text_clipped(
                    layer_fg, rfont,
                    make_rect(rx, opts.row.y, rw, opts.row.h),
                    opts.text_right.str, rfg);
            right_x = rx - ui_gap_md;
        }
    }

    if (opts.text.len && right_x > tx) {
        ui_widget_render_text_clipped(
                layer_fg, opts.font,
                make_rect(tx, opts.row.y, right_x - tx, opts.row.h),
                opts.text, opts.fg);
    }
}

void ui_widget_render_preview(
        render_layer layer_bg, render_layer layer_fg, struct ui_preview_render_opts opts)
{
    if (opts.box.w <= 0 || opts.box.h <= 0) return;

    if (opts.checker.on) {
        unit base = opts.checker.sz > 0 ? opts.checker.sz : ui_st.tile_grid.base.checker.sz;
        struct rgba a = rgba_is_nil(opts.checker.a) ? ui_st.tile_grid.base.checker.a : opts.checker.a;
        struct rgba b = rgba_is_nil(opts.checker.b) ? ui_st.tile_grid.base.checker.b : opts.checker.b;
        double area_cell = ceil(sqrt(((double) opts.box.w * (double) opts.box.h) / 64.0));
        unit cell = locus_max(base, (unit) area_cell);
        ui_widget_render_checker(layer_bg, opts.box, cell, a, b);
    }

    if (opts.tex) {
        struct rect dst = ui_rect_fit_center(opts.box, opts.src.w, opts.src.h);
        struct uv uv = uv_is_nil(opts.uv) ? uv_top_down() : opts.uv;
        render_tex(layer_fg, opts.tex, dst, (struct render_tex_opts) {
            .tint = rgba_white(),
            .uv = uv,
        });
        return;
    }

    if (!icon_valid(opts.placeholder.icon)) return;

    unit min_side = locus_min(opts.box.w, opts.box.h);
    unit icon_px = opts.placeholder.px > 0
        ? opts.placeholder.px
        : locus_bound(min_side / 2, (unit) 12, (unit) 32);
    icon_px = locus_min(icon_px, min_side);
    if (icon_px <= 0) return;

    struct rect ir = make_rect(
            opts.box.x + (opts.box.w - icon_px) / 2,
            opts.box.y + (opts.box.h - icon_px) / 2,
            icon_px, icon_px);
    render_icon(layer_fg, opts.placeholder.icon, ir, (struct render_icon_opts) {
        .tint = icon_is_color(opts.placeholder.icon) ? rgba_nil() : opts.placeholder.fg,
    });
}

void ui_widget_render_checkbox(
        render_layer layer_bg, render_layer layer_fg,
        const struct ui_checkbox_style *cs, struct rect box,
        bool checked, bool hover, bool disabled)
{
    assert(cs);
    if (box.w <= 0 || box.h <= 0) return;

    struct rgba bg = cs->unchecked.bg;
    struct rgba border = cs->unchecked.border;
    struct rgba check = cs->checked.check;

    if (disabled) {
        bg = cs->disabled.bg;
        border = cs->disabled.border;
        check = cs->disabled.check;
    }
    else if (checked) {
        bg = cs->checked.bg;
        border = hover ? cs->hover.border : cs->checked.border;
    }
    else if (hover) {
        border = cs->hover.border;
    }

    render_rect(layer_bg, box, (struct render_rect_opts) {
        .fill = bg,
        .stroke = border,
        .stroke_width = 1.0f,
        .radius = cs->radius,
    });

    if (checked) {
        unit inset = locus_min(box.w, box.h) > 4 ? 1 : 0;
        render_icon(layer_fg, icon_check, ui_rect_inset(box, make_dim(inset, inset)),
                (struct render_icon_opts) {
                    .style = icon_style_outline,
                    .tint = check,
                });
    }
}
