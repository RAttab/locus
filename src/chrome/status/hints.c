/* hints.c
   Rémi Attab (remi.attab@gmail.com), 16 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// structured status-bar shortcut hints
// -----------------------------------------------------------------------------

constexpr size_t chrome_status_hint_item_cap = 16;
constexpr size_t chrome_status_hint_tok_cap  = 12;
constexpr unit   chrome_status_keycap_h      = 18;
constexpr unit   chrome_status_keycap_pad_x  = 4;
constexpr unit   chrome_status_keycap_icon_p = 3;
constexpr unit   chrome_status_keycap_ico_px = 13;
constexpr unit   chrome_status_mouse_ico_px  = 16;
constexpr unit   chrome_status_hint_tok_gap  = 2;
constexpr unit   chrome_status_hint_alt_gap  = 4;
constexpr unit   chrome_status_hint_act_gap  = 5;
constexpr unit   chrome_status_hint_item_gap = 14;

struct chrome_status_hint_tok
{
    struct chrome_hint_tok tok;
    unit w;
};

struct chrome_status_hint_item
{
    struct
    {
        struct chrome_status_hint_tok v[chrome_status_hint_tok_cap];
        size_t len;
    } toks;

    struct str action;
    struct { unit keys, action, total; } w;
};

struct chrome_status_hint_palette
{
    struct { struct rgba bg, border; } cap;
    struct { struct rgba key, conn, action; } fg;
};


// -----------------------------------------------------------------------------
// measurement & collection
// -----------------------------------------------------------------------------

static unit chrome_status_hint_tok_width(struct chrome_status_hint_tok *m)
{
    const struct chrome_hint_tok *tok = &m->tok;
    switch (tok->kind)
    {
    case chrome_hint_tok_mouse: {
        unit w = chrome_status_mouse_ico_px;
        if (tok->text.len)
            w += chrome_status_hint_tok_gap + font_measure(ui_st.font.mono_sm, tok->text).w;
        m->w = w;
        return w;
    }
    case chrome_hint_tok_keycap: {
        unit inner = 0;
        if (tok->icon != icon_nil) inner += chrome_status_keycap_ico_px;
        if (tok->text.len) {
            if (inner > 0) inner += chrome_status_hint_tok_gap;
            inner += font_measure(ui_st.font.mono_sm, tok->text).w;
        }
        unit pad = (tok->icon != icon_nil && !tok->text.len)
            ? chrome_status_keycap_icon_p
            : chrome_status_keycap_pad_x;
        m->w = inner + pad * 2;
        return m->w;
    }
    case chrome_hint_tok_plus: {
        m->w = font_measure(ui_st.font.caption, str_lit("+")).w + chrome_status_hint_tok_gap * 2;
        return m->w;
    }
    case chrome_hint_tok_slash: {
        m->w = font_measure(ui_st.font.caption, str_lit("/")).w + chrome_status_hint_alt_gap * 2;
        return m->w;
    }
    }
    return 0;
}

static bool chrome_status_hints_have_action(
        const struct chrome_status_hint_item *items, size_t n, struct str action)
{
    for (size_t i = 0; i < n; ++i)
        if (str_eq_ci(items[i].action, action)) return true;
    return false;
}

static void chrome_status_hint_push_item(
        const struct chrome_hint_tok *toks,
        size_t n_toks,
        struct str action,
        struct chrome_status_hint_item *out,
        size_t *out_len)
{
    if (*out_len >= chrome_status_hint_item_cap) return;
    if (!n_toks && !action.len) return;
    if (action.len && chrome_status_hints_have_action(out, *out_len, action)) return;

    struct chrome_status_hint_item *it = &out[*out_len];
    *it = (struct chrome_status_hint_item) { .action = action };

    size_t lim = locus_min(n_toks, chrome_status_hint_tok_cap);
    for (size_t i = 0; i < lim; ++i) {
        it->toks.v[i].tok = toks[i];
        it->w.keys += chrome_status_hint_tok_width(&it->toks.v[i]);
    }
    it->toks.len = lim;

    if (action.len) it->w.action = font_measure(ui_st.font.caption, action).w;
    it->w.total = it->w.keys + it->w.action
        + ((it->w.keys > 0 && it->w.action > 0) ? chrome_status_hint_act_gap : 0);
    if (it->w.total > 0) (*out_len)++;
}

static void chrome_status_hint_push_cmd(
        ui_cmd_t cmd,
        struct chrome_status_hint_item *out,
        size_t *out_len)
{
    if (cmd > chrome_cmd_nil && cmd < chrome_cmd_builtin_len) {
        struct chrome_hint_span sp = chrome_builtin_hint_spans[cmd];
        for (size_t i = 0; i < sp.item_len && *out_len < chrome_status_hint_item_cap; ++i) {
            const struct chrome_hint_item_spec *spec = &chrome_builtin_hint_items[sp.item_off + i];
            chrome_status_hint_push_item(
                    &chrome_builtin_hint_toks[spec->tok_off], spec->tok_len,
                    spec->action, out, out_len);
        }
        return;
    }

    const struct ui_cmd_info *info = ui_cmd_info(cmd);
    if (!info) return;
    struct str keys = strbuf_str(&info->hint);
    struct str action = strbuf_str(&info->label);
    if (keys.len) {
        struct chrome_hint_tok tok = { .kind = chrome_hint_tok_keycap, .text = keys };
        chrome_status_hint_push_item(&tok, 1U, action, out, out_len);
    }
    else if (action.len) {
        chrome_status_hint_push_item(nullptr, 0U, action, out, out_len);
    }
}

static size_t chrome_status_collect_hints(struct chrome_status_hint_item *out, bool *picking_out)
{
    *picking_out = session_pick_active();
    size_t n_items = 0;

    if (*picking_out) {
        chrome_status_hint_push_cmd(chrome_cmd_pick_hint, out, &n_items);
        if (n_items > 0) return n_items;
        *picking_out = false;
    }

    if (ui_scope_is_active(chrome_scope_editor_area_pick)) {
        chrome_status_hint_push_cmd(chrome_cmd_area_pick_hint, out, &n_items);
        if (n_items > 0) return n_items;
    }

    if (!session_ruler() && chrome_workspace_area_bool()) {
        chrome_status_hint_push_cmd(chrome_cmd_area_hint_draw, out, &n_items);
        chrome_status_hint_push_cmd(chrome_cmd_area_hint_bool, out, &n_items);
        if (n_items > 0) return n_items;
    }

    if (ui_scope_is_active(chrome_scope_editor_text_edit)) {
        chrome_status_hint_push_cmd(chrome_cmd_text_edit_hint, out, &n_items);
        if (n_items > 0) return n_items;
    }

    if (ui_scope_is_active(chrome_scope_editor_curve_edit)) {
        chrome_status_hint_push_cmd(chrome_cmd_curve_edit_hint_pts, out, &n_items);
        chrome_status_hint_push_cmd(chrome_cmd_curve_edit_hint_curve, out, &n_items);
        if (n_items > 0) return n_items;
    }

    if (ui_scope_is_active(chrome_scope_editor_group_edit)) {
        chrome_status_hint_push_cmd(chrome_cmd_group_edit_hint, out, &n_items);
        if (n_items > 0) return n_items;
    }

    ui_cmd_t cmds[chrome_status_hint_cap] = {0};
    size_t n_cmds = ui_cmd_active_hints(cmds, array_len(cmds));
    bool hide_area_hints = (session_tool() == session_tool_select && !chrome_workspace_area_bool());
    for (size_t i = 0; i < n_cmds && n_items < chrome_status_hint_item_cap; ++i) {
        if (hide_area_hints &&
            (cmds[i] == chrome_cmd_area_hint_draw || cmds[i] == chrome_cmd_area_hint_bool))
        {
            continue;
        }
        chrome_status_hint_push_cmd(cmds[i], out, &n_items);
    }
    return n_items;
}


// -----------------------------------------------------------------------------
// rendering
// -----------------------------------------------------------------------------

static void chrome_status_render_hint_text(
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

static void chrome_status_render_hint_tok(
        render_layer bg_layer,
        render_layer fg_layer,
        const struct chrome_status_hint_tok *m,
        struct rect box,
        unit x,
        const struct chrome_status_hint_palette *pal)
{
    const struct chrome_hint_tok *tok = &m->tok;
    switch (tok->kind)
    {
    case chrome_hint_tok_mouse: {
        ui_widget_render_icon(
                fg_layer, tok->icon, icon_style_outline, box, x,
                chrome_status_mouse_ico_px, pal->fg.key);
        if (tok->text.len) {
            chrome_status_render_hint_text(
                    fg_layer, ui_st.font.mono_sm, box,
                    x + chrome_status_mouse_ico_px + chrome_status_hint_tok_gap,
                    tok->text, pal->fg.key);
        }
        break;
    }
    case chrome_hint_tok_keycap: {
        unit cap_h = locus_min(chrome_status_keycap_h, box.h);
        struct rect cap = make_rect(x, box.y + (box.h - cap_h) / 2, m->w, cap_h);
        render_rect(bg_layer, cap, (struct render_rect_opts) {
            .fill = pal->cap.bg,
            .stroke = pal->cap.border,
            .stroke_width = 1.0f,
            .radius = ui_radius_ctrl,
        });

        unit pad = (tok->icon != icon_nil && !tok->text.len)
            ? chrome_status_keycap_icon_p
            : chrome_status_keycap_pad_x;
        unit cx = cap.x + pad;
        if (tok->icon != icon_nil) {
            ui_widget_render_icon(
                    fg_layer, tok->icon, icon_style_outline, cap, cx,
                    chrome_status_keycap_ico_px, pal->fg.key);
            cx += chrome_status_keycap_ico_px + chrome_status_hint_tok_gap;
        }
        if (tok->text.len) {
            chrome_status_render_hint_text(
                    fg_layer, ui_st.font.mono_sm, cap, cx, tok->text, pal->fg.key);
        }
        break;
    }
    case chrome_hint_tok_plus: {
        chrome_status_render_hint_text(
                fg_layer, ui_st.font.caption, box,
                x + chrome_status_hint_tok_gap, str_lit("+"), pal->fg.conn);
        break;
    }
    case chrome_hint_tok_slash: {
        chrome_status_render_hint_text(
                fg_layer, ui_st.font.caption, box,
                x + chrome_status_hint_alt_gap, str_lit("/"), pal->fg.conn);
        break;
    }
    }
}

static void chrome_status_render_hints(
        render_layer bg_layer, render_layer fg_layer, struct rect box)
{
    struct rect text_box = make_rect(
            box.x + ui_gap_sm, box.y,
            locus_max(box.w - ui_gap_sm * 2, (unit) 0), box.h);
    if (text_box.w <= 0 || text_box.h <= 0) return;

    struct chrome_status_hint_item items[chrome_status_hint_item_cap] = {0};
    bool picking = false;
    size_t n = chrome_status_collect_hints(items, &picking);
    if (!n) return;

    // Fit as many complete hint items as possible; always keep at least one (clipped if ultra-narrow).
    size_t fit_n = 0;
    unit total_w = 0;
    for (size_t i = 0; i < n; ++i) {
        unit add = items[i].w.total + (fit_n > 0 ? chrome_status_hint_item_gap : 0);
        if (fit_n > 0 && total_w + add > text_box.w) break;
        total_w += add;
        fit_n++;
    }

    struct chrome_status_hint_palette pal = picking
        ? (struct chrome_status_hint_palette) {
            .cap = { .bg = ui_st.pick.bg, .border = ui_st.pick.border.muted },
            .fg = { .key = ui_st.pick.fg, .conn = ui_st.pick.border.muted, .action = ui_st.fg.base },
        }
        : (struct chrome_status_hint_palette) {
            .cap = { .bg = ui_st.bg.ctrl.base, .border = ui_st.border.strong },
            .fg = { .key = ui_st.fg.strong, .conn = ui_st.fg.muted, .action = ui_st.fg.muted },
        };

    render_clip_push(text_box);

    unit x = text_box.x + locus_max((text_box.w - total_w) / 2, (unit) 0);
    for (size_t i = 0; i < fit_n; ++i) {
        if (i > 0) x += chrome_status_hint_item_gap;
        const struct chrome_status_hint_item *it = &items[i];

        for (size_t t = 0; t < it->toks.len; ++t) {
            chrome_status_render_hint_tok(bg_layer, fg_layer, &it->toks.v[t], text_box, x, &pal);
            x += it->toks.v[t].w;
        }
        if (it->action.len) {
            if (it->w.keys > 0) x += chrome_status_hint_act_gap;
            chrome_status_render_hint_text(
                    fg_layer, ui_st.font.caption, text_box, x, it->action, pal.fg.action);
            x += it->w.action;
        }
    }

    render_clip_pop();
}
