/* ui_button.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static const struct ui_button_style *ui_button_style_for(enum ui_btn_variant v)
{
    switch (v)
    {
    case ui_btn_base:    { return &ui_st.button.base; }
    case ui_btn_primary: { return &ui_st.button.primary; }
    case ui_btn_ghost:   { return &ui_st.button.ghost; }
    case ui_btn_danger:  { return &ui_st.button.danger; }
    case ui_btn_toolbar: { return &ui_st.button.toolbar; }
    case ui_btn_rail:    { return &ui_st.button.rail; }
    default:             { assert(false); }
    }
}

static unit ui_button_icon_px(const struct ui_button *btn, enum icon_id icon)
{
    if (!icon_valid(icon)) return 0;
    return btn->icon.px > 0 ? btn->icon.px : btn->s->icon_px;
}

static struct dim ui_button_intrinsic(const struct ui_button *btn)
{
    unit icon_sz = ui_button_icon_px(btn, btn->icon.idle);
    bool has_icon = icon_sz > 0;
    bool has_text = ui_str_has_content(&btn->str);
    const struct font_spec font = btn->s->idle.font;
    struct dim td = has_text ? ui_str_dim(&btn->str, font) : dim_nil();

    if (has_icon && !has_text) {
        unit sq = locus_max(btn->s->height, icon_sz + btn->s->pad.h * 2);
        return make_dim(sq, sq);
    }

    unit content_w = (has_icon ? icon_sz : 0)
        + ((has_icon && has_text) ? btn->s->gap : 0)
        + td.w;
    unit content_h = locus_max(icon_sz, td.h);

    return make_dim(
            content_w + btn->s->pad.w * 2,
            locus_max(content_h + btn->s->pad.h * 2, btn->s->height));
}

static struct dim ui_button_op_measure(const struct ui_widget *w, struct dim)
{
    return ui_button_intrinsic((const struct ui_button *) w);
}

static void ui_button_op_render(struct ui_widget *w)
{
    ui_button_render((struct ui_button *) w);
}

static void ui_button_op_free(struct ui_widget *w)
{
    ui_button_free((struct ui_button *) w);
}

static const struct ui_widget_ops ui_button_ops = {
    .measure = ui_button_op_measure,
    .render = ui_button_op_render,
    .free = ui_button_op_free,
};


// -----------------------------------------------------------------------------
// button
// -----------------------------------------------------------------------------

struct ui_button ui_button_new(struct ui_button_opts opts)
{
    const struct ui_button_style *s = opts.style
        ? opts.style
        : ui_button_style_for(opts.variant);
    assert(s);

    struct ui_str str = ui_str_resolve(opts.str, opts.text);

    struct ui_button btn = {
        .s = s,
        .str = str,
        .icon = { .idle = opts.icon, .active = opts.icon_active, .px = opts.icon_px },
        .align = (opts.align != ui_align_start) ? opts.align : s->align,
        .toggle = opts.toggle,
        .checked = opts.toggle && opts.checked,
        .badge_cmd = opts.badge_cmd,
    };

    struct dim d = ui_button_intrinsic(&btn);
    btn.w = make_ui_widget(d);
    btn.w.tabbable = true;
    btn.w.ops = &ui_button_ops;
    btn.w.id = opts.id;
    btn.w.tooltip = opts.tooltip ? ui_str_c(opts.tooltip) : ui_str_nil();
    btn.w.cmd = opts.cmd;
    return btn;
}

void ui_button_free(struct ui_button *btn)
{
    if (!btn) return;
    ui_widget_free(&btn->w);
    ui_str_free(&btn->str);
    *btn = (struct ui_button) {0};
}

void ui_button_set_checked(struct ui_button *btn, bool checked)
{
    assert(btn);
    btn->checked = btn->toggle && checked;
}

bool ui_button_checked(const struct ui_button *btn)
{
    assert(btn);
    return btn->toggle && btn->checked;
}

bool ui_button_event(struct ui_button *btn)
{
    assert(btn);
    if (!ui_widget_activate_event(&btn->w)) return false;
    if (btn->toggle) btn->checked = !btn->checked;
    return true;
}

static char ui_button_badge_char(const struct ui_button *btn)
{
    if (!btn->badge_cmd || btn->w.cmd == ui_cmd_nil) return '\0';

    struct ui_shortcut sc = ui_cmd_shortcut(btn->w.cmd);
    if (ui_shortcut_is_nil(sc) || sc.mods != ev_mods_nil) return '\0';

    struct str ks = ui_shortcut_key_str(sc.key);
    if (ks.len != 1) return '\0';
    return str_upper_case(ks.str[0]);
}

static void ui_button_render_content(
        const struct ui_button *btn,
        render_layer layer,
        const struct ui_button_state *bs,
        bool active_checked)
{
    enum icon_id icon = (active_checked && icon_valid(btn->icon.active))
        ? btn->icon.active
        : btn->icon.idle;
    unit icon_sz = ui_button_icon_px(btn, icon);
    struct str str = ui_str_str(&btn->str);

    struct rect box = btn->w.r;
    if (!str.len && ui_button_badge_char(btn) &&
        box.w >= icon_sz + 4 && box.h >= icon_sz + 4)
    {
        box.w -= 4;
        box.h -= 4;
    }

    ui_widget_render_icon_text(layer, (struct ui_icon_text_opts) {
        .box = box,
        .pad = make_dim((str.len && btn->align != ui_align_center) ? btn->s->pad.w : 0, 0),
        .align = btn->align,
        .icon = {
            .id = icon,
            .style = active_checked ? icon_style_filled : icon_style_outline,
            .px = icon_sz,
            .tint = bs->fg,
        },
        .gap = btn->s->gap,
        .font = bs->font,
        .text = str,
        .fg = bs->fg,
    });
}

static void ui_button_render_badge(
        const struct ui_button *btn, render_layer layer, bool active_checked)
{
    char ch = ui_button_badge_char(btn);
    if (!ch) return;

    struct str badge = make_str(&ch, 1);
    struct font_spec font = ui_st.font.mono_sm;
    struct dim bd = font_measure(font, badge);
    if (bd.w <= 0 || bd.h <= 0 || btn->w.w < bd.w + 4 || btn->w.h < bd.h) return;

    unit bx = btn->w.x + btn->w.w - bd.w - 2;
    unit by = btn->w.y + btn->w.h - bd.h + 1;
    struct rgba fg = btn->w.disabled
        ? ui_st.fg.disabled
        : (active_checked ? ui_st.accent.fg : ui_st.fg.muted);
    render_clip_push(btn->w.r);
    render_text(layer, font, make_pos(bx, by), badge, (struct render_text_opts) { .fg = fg });
    render_clip_pop();
}

void ui_button_render(struct ui_button *btn)
{
    assert(btn);
    if (btn->w.w <= 0 || btn->w.h <= 0) return;

    bool checked = btn->toggle && btn->checked;
    bool active_checked = !btn->w.disabled && checked;
    const struct ui_button_style *palette = checked ? &ui_st.button.active : btn->s;

    bool hover = ui_widget_hover(btn);
    bool down = ui_capture_is(&btn->w) && hover;

    const struct ui_button_state *bs = nullptr;
    if (btn->w.disabled) bs = &palette->disabled;
    else if (down)       bs = &palette->pressed;
    else if (hover)      bs = &palette->hover;
    else                 bs = &palette->idle;

    const render_layer layer_bg = render_layer_push(2);
    const render_layer layer_fg = layer_bg + 1;

    if (!rgba_is_nil(bs->bg) || !rgba_is_nil(bs->border)) {
        render_rect(layer_bg, btn->w.r, (struct render_rect_opts) {
            .fill = bs->bg,
            .stroke = bs->border,
            .stroke_width = rgba_is_nil(bs->border) ? 0.0f : 1.0f,
            .radius = btn->s->radius,
        });
    }

    ui_button_render_content(btn, layer_fg, bs, active_checked);
    ui_button_render_badge(btn, layer_fg, active_checked);
    ui_widget_render_focus(layer_fg, btn, btn->s->radius);
    render_layer_pop();
}
