/* hints.c
   Rémi Attab (remi.attab@gmail.com), 16 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// structured status-bar shortcut hints
// -----------------------------------------------------------------------------

constexpr size_t ux_status_hint_item_cap = 16;
constexpr size_t ux_status_hint_tok_cap  = 12;
constexpr unit   ux_status_keycap_h      = 18;
constexpr unit   ux_status_keycap_pad_x  = 4;
constexpr unit   ux_status_keycap_icon_p = 3;
constexpr unit   ux_status_keycap_ico_px = 13;
constexpr unit   ux_status_mouse_ico_px  = 16;
constexpr unit   ux_status_hint_tok_gap  = 2;
constexpr unit   ux_status_hint_alt_gap  = 4;
constexpr unit   ux_status_hint_act_gap  = 5;
constexpr unit   ux_status_hint_item_gap = 14;

struct ux_status_hint_tok
{
    struct ux_hint_tok tok;
    unit w;
};

struct ux_status_hint_item
{
    struct ux_status_hint_tok toks[ux_status_hint_tok_cap];
    size_t n_toks;
    struct str action;
    unit keys_w;
    unit action_w;
    unit total_w;
};

struct ux_status_hint_palette
{
    struct rgba cap_bg;
    struct rgba cap_border;
    struct rgba key_fg;
    struct rgba conn_fg;
    struct rgba action_fg;
};


// -----------------------------------------------------------------------------
// measurement & collection
// -----------------------------------------------------------------------------

static unit ux_status_hint_tok_width(struct ux_status_hint_tok *m)
{
    const struct ux_hint_tok *tok = &m->tok;
    switch (tok->kind)
    {
    case ux_hint_tok_mouse: {
        unit w = ux_status_mouse_ico_px;
        if (tok->text.len)
            w += ux_status_hint_tok_gap + font_measure(ui_st.font.mono_sm, tok->text).w;
        m->w = w;
        return w;
    }
    case ux_hint_tok_keycap: {
        unit inner = 0;
        if (tok->icon != icon_nil) inner += ux_status_keycap_ico_px;
        if (tok->text.len) {
            if (inner > 0) inner += ux_status_hint_tok_gap;
            inner += font_measure(ui_st.font.mono_sm, tok->text).w;
        }
        unit pad = (tok->icon != icon_nil && !tok->text.len)
            ? ux_status_keycap_icon_p
            : ux_status_keycap_pad_x;
        m->w = inner + pad * 2;
        return m->w;
    }
    case ux_hint_tok_plus: {
        m->w = font_measure(ui_st.font.caption, str_lit("+")).w + ux_status_hint_tok_gap * 2;
        return m->w;
    }
    case ux_hint_tok_slash: {
        m->w = font_measure(ui_st.font.caption, str_lit("/")).w + ux_status_hint_alt_gap * 2;
        return m->w;
    }
    }
    return 0;
}

static void ux_status_hint_push_item(
        const struct ux_hint_tok *toks,
        size_t n_toks,
        struct str action,
        struct ux_status_hint_item *out,
        size_t *out_len)
{
    if (*out_len >= ux_status_hint_item_cap) return;
    if (!n_toks && !action.len) return;

    struct ux_status_hint_item *it = &out[*out_len];
    *it = (struct ux_status_hint_item) { .action = action };

    size_t lim = locus_min(n_toks, ux_status_hint_tok_cap);
    for (size_t i = 0; i < lim; ++i) {
        it->toks[i].tok = toks[i];
        it->keys_w += ux_status_hint_tok_width(&it->toks[i]);
    }
    it->n_toks = lim;

    if (action.len) it->action_w = font_measure(ui_st.font.caption, action).w;
    it->total_w = it->keys_w + it->action_w
        + ((it->keys_w > 0 && it->action_w > 0) ? ux_status_hint_act_gap : 0);
    if (it->total_w > 0) (*out_len)++;
}

static bool ux_status_hints_have_action(
        const struct ux_status_hint_item *items, size_t n, struct str action)
{
    for (size_t i = 0; i < n; ++i)
        if (str_eq_ci(items[i].action, action)) return true;
    return false;
}

static void ux_status_hint_push_cmd(
        ui_cmd_t cmd,
        struct ux_status_hint_item *out,
        size_t *out_len)
{
    if (cmd > ux_cmd_nil && cmd < ux_cmd_builtin_len) {
        struct ux_hint_span sp = ux_builtin_hint_spans[cmd];
        for (size_t i = 0; i < sp.item_len && *out_len < ux_status_hint_item_cap; ++i) {
            const struct ux_hint_item_spec *spec = &ux_builtin_hint_items[sp.item_off + i];
            ux_status_hint_push_item(
                    &ux_builtin_hint_toks[spec->tok_off], spec->tok_len,
                    spec->action, out, out_len);
        }
        return;
    }

    const struct ui_cmd_info *info = ui_cmd_info(cmd);
    if (!info) return;
    struct str keys = strbuf_str(&info->hint);
    struct str action = strbuf_str(&info->label);
    if (keys.len) {
        struct ux_hint_tok tok = { .kind = ux_hint_tok_keycap, .text = keys };
        ux_status_hint_push_item(&tok, 1U, action, out, out_len);
    }
    else if (action.len) {
        ux_status_hint_push_item(nullptr, 0U, action, out, out_len);
    }
}

static size_t ux_status_collect_hints(struct ux_status_hint_item *out, bool *picking_out)
{
    *picking_out = ux_assets_is_picking();
    size_t n_items = 0;

    if (*picking_out) {
        ux_status_hint_push_cmd(ux_cmd_pick_hint, out, &n_items);
        if (n_items > 0) return n_items;
        *picking_out = false;
    }

    bool bare_zoom = ux_editor_bare_wheel_zoom(ux_editor_tool());
    ui_cmd_t cmds[ux_status_hint_cap] = {0};
    size_t n_cmds = ui_cmd_active_hints(cmds, array_len(cmds));
    for (size_t i = 0; i < n_cmds && n_items < ux_status_hint_item_cap; ++i) {
        if (cmds[i] == ux_cmd_editor_hint_zoom && bare_zoom) {
            if (!ux_status_hints_have_action(out, n_items, str_lit("Zoom"))) {
                static constexpr struct ux_hint_tok wheel_tok = {
                    .kind = ux_hint_tok_mouse,
                    .icon = icon_mouse_wheel,
                };
                ux_status_hint_push_item(&wheel_tok, 1U, str_lit("Zoom"), out, &n_items);
            }
            continue;
        }
        ux_status_hint_push_cmd(cmds[i], out, &n_items);
    }
    return n_items;
}


// -----------------------------------------------------------------------------
// rendering
// -----------------------------------------------------------------------------

static void ux_status_render_hint_text(
        render_layer layer,
        struct font_spec font,
        struct rect box,
        unit x,
        struct str text,
        struct rgba fg)
{
    struct dim td = font_measure(font, text);
    render_text(layer, font,
            make_pos(x, box.y + (box.h - td.h) / 2),
            text, (struct render_text_opts) { .fg = fg });
}

static void ux_status_render_hint_tok(
        render_layer bg_layer,
        render_layer fg_layer,
        const struct ux_status_hint_tok *m,
        struct rect box,
        unit x,
        const struct ux_status_hint_palette *pal)
{
    const struct ux_hint_tok *tok = &m->tok;
    switch (tok->kind)
    {
    case ux_hint_tok_mouse: {
        ui_widget_render_icon(
                fg_layer, tok->icon, icon_style_outline, box, x,
                ux_status_mouse_ico_px, pal->key_fg);
        if (tok->text.len) {
            ux_status_render_hint_text(
                    fg_layer, ui_st.font.mono_sm, box,
                    x + ux_status_mouse_ico_px + ux_status_hint_tok_gap,
                    tok->text, pal->key_fg);
        }
        break;
    }
    case ux_hint_tok_keycap: {
        unit cap_h = locus_min(ux_status_keycap_h, box.h);
        struct rect cap = make_rect(x, box.y + (box.h - cap_h) / 2, m->w, cap_h);
        render_rect(bg_layer, cap, (struct render_rect_opts) {
            .fill = pal->cap_bg,
            .stroke = pal->cap_border,
            .stroke_width = 1.0f,
            .radius = ui_radius_ctrl,
        });

        unit pad = (tok->icon != icon_nil && !tok->text.len)
            ? ux_status_keycap_icon_p
            : ux_status_keycap_pad_x;
        unit cx = cap.x + pad;
        if (tok->icon != icon_nil) {
            ui_widget_render_icon(
                    fg_layer, tok->icon, icon_style_outline, cap, cx,
                    ux_status_keycap_ico_px, pal->key_fg);
            cx += ux_status_keycap_ico_px + ux_status_hint_tok_gap;
        }
        if (tok->text.len) {
            ux_status_render_hint_text(
                    fg_layer, ui_st.font.mono_sm, cap, cx, tok->text, pal->key_fg);
        }
        break;
    }
    case ux_hint_tok_plus: {
        ux_status_render_hint_text(
                fg_layer, ui_st.font.caption, box,
                x + ux_status_hint_tok_gap, str_lit("+"), pal->conn_fg);
        break;
    }
    case ux_hint_tok_slash: {
        ux_status_render_hint_text(
                fg_layer, ui_st.font.caption, box,
                x + ux_status_hint_alt_gap, str_lit("/"), pal->conn_fg);
        break;
    }
    }
}

static void ux_status_render_hints(
        render_layer bg_layer, render_layer fg_layer, struct rect box)
{
    struct rect text_box = make_rect(
            box.x + ui_gap_sm, box.y,
            locus_max(box.w - ui_gap_sm * 2, (unit) 0), box.h);
    if (text_box.w <= 0 || text_box.h <= 0) return;

    struct ux_status_hint_item items[ux_status_hint_item_cap] = {0};
    bool picking = false;
    size_t n = ux_status_collect_hints(items, &picking);
    if (!n) return;

    // Fit as many complete hint items as possible; always keep at least one (clipped if ultra-narrow).
    size_t fit_n = 0;
    unit total_w = 0;
    for (size_t i = 0; i < n; ++i) {
        unit add = items[i].total_w + (fit_n > 0 ? ux_status_hint_item_gap : 0);
        if (fit_n > 0 && total_w + add > text_box.w) break;
        total_w += add;
        fit_n++;
    }

    struct ux_status_hint_palette pal = picking
        ? (struct ux_status_hint_palette) {
            .cap_bg = ui_st.pick.bg,
            .cap_border = ui_st.pick.border_muted,
            .key_fg = ui_st.pick.fg,
            .conn_fg = ui_st.pick.border_muted,
            .action_fg = ui_st.fg.base,
        }
        : (struct ux_status_hint_palette) {
            .cap_bg = ui_st.bg.ctrl,
            .cap_border = ui_st.border.strong,
            .key_fg = ui_st.fg.strong,
            .conn_fg = ui_st.fg.muted,
            .action_fg = ui_st.fg.muted,
        };

    render_clip_push(text_box);

    unit x = text_box.x + locus_max((text_box.w - total_w) / 2, (unit) 0);
    for (size_t i = 0; i < fit_n; ++i) {
        if (i > 0) x += ux_status_hint_item_gap;
        const struct ux_status_hint_item *it = &items[i];

        for (size_t t = 0; t < it->n_toks; ++t) {
            ux_status_render_hint_tok(bg_layer, fg_layer, &it->toks[t], text_box, x, &pal);
            x += it->toks[t].w;
        }
        if (it->action.len) {
            if (it->keys_w > 0) x += ux_status_hint_act_gap;
            ux_status_render_hint_text(
                    fg_layer, ui_st.font.caption, text_box, x, it->action, pal.action_fg);
            x += it->action_w;
        }
    }

    render_clip_pop();
}
