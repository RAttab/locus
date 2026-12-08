/* ui_style.c
   Rémi Attab (remi.attab@gmail.com), 30 Sep 2022
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

struct ui_style ui_st = {0};

static void ui_style_init_rgba(struct ui_style *s)
{
    s->rgba.bg.canvas = make_rgba(0x11, 0x13, 0x17, 0xFF);
    s->rgba.bg.well = make_rgba(0x12, 0x14, 0x19, 0xFF);
    s->rgba.bg.panel = make_rgba(0x19, 0x1C, 0x22, 0xFF);
    s->rgba.bg.header = make_rgba(0x1E, 0x22, 0x2A, 0xFF);
    s->rgba.bg.ctrl = make_rgba(0x24, 0x29, 0x33, 0xFF);
    s->rgba.bg.ctrl_hover = make_rgba(0x2D, 0x33, 0x40, 0xFF);
    s->rgba.bg.ctrl_pressed = make_rgba(0x1C, 0x20, 0x28, 0xFF);
    s->rgba.bg.ctrl_disabled = make_rgba(0x1D, 0x21, 0x29, 0xFF);
    s->rgba.bg.backdrop = make_rgba(0x00, 0x00, 0x00, 0x8C);

    s->rgba.border.subtle = make_rgba(0x24, 0x29, 0x33, 0xFF);
    s->rgba.border.base = make_rgba(0x2E, 0x34, 0x40, 0xFF);
    s->rgba.border.strong = make_rgba(0x44, 0x4D, 0x5E, 0xFF);
    s->rgba.border.focus = make_rgba(0x38, 0xBD, 0xF8, 0xFF);

    s->rgba.fg.base = make_rgba(0xE2, 0xE6, 0xEE, 0xFF);
    s->rgba.fg.strong = make_rgba(0xFF, 0xFF, 0xFF, 0xFF);
    s->rgba.fg.muted = make_rgba(0x8E, 0x97, 0xA8, 0xFF);
    s->rgba.fg.disabled = make_rgba(0x5A, 0x62, 0x70, 0xFF);
    s->rgba.fg.inverse = make_rgba(0x12, 0x14, 0x19, 0xFF);

    s->rgba.accent.fg = make_rgba(0x38, 0xBD, 0xF8, 0xFF);
    s->rgba.accent.bg = make_rgba(0x1B, 0x34, 0x46, 0xFF);
    s->rgba.accent.border = make_rgba(0x2C, 0x7C, 0xA8, 0xFF);

    s->rgba.select.bg = make_rgba(0x20, 0x33, 0x44, 0xFF);
    s->rgba.select.hover = make_rgba(0x26, 0x3E, 0x52, 0xFF);

    s->rgba.primary.bg = make_rgba(0xE5, 0xA0, 0x28, 0xFF);
    s->rgba.primary.hover = make_rgba(0xF0, 0xB0, 0x3C, 0xFF);
    s->rgba.primary.border = make_rgba(0xF0, 0xB4, 0x43, 0xFF);

    s->rgba.status.ok = make_rgba(0x4A, 0xDE, 0x80, 0xFF);
    s->rgba.status.warn = make_rgba(0xE5, 0xA0, 0x28, 0xFF);
    s->rgba.status.error = make_rgba(0xEB, 0x6B, 0x6B, 0xFF);

    s->rgba.danger.bg = make_rgba(0x3A, 0x1D, 0x22, 0xFF);
    s->rgba.danger.border = make_rgba(0x8C, 0x34, 0x3A, 0xFF);
}

static void ui_style_init_tokens(struct ui_style *s)
{
    s->font.base = make_font(font_face_ui, 13);
    s->font.bold = make_font(font_face_ui_bold, 13);
    s->font.small = make_font(font_face_ui, 12);
    s->font.header = make_font(font_face_ui_bold, 12);
    s->font.caption = make_font(font_face_ui, 11);
    s->font.mono = make_font(font_face_mono, 12);
    s->font.mono_sm = make_font(font_face_mono, 11);

    s->metric.ctrl_h = 26;
    s->metric.row_h = 24;
    s->metric.bar_h = 26;
    s->metric.toolbar_h = 32;
    s->metric.status_h = 24;
    s->metric.check_box = 14;
    s->metric.progress_h = 6;
    s->metric.scroll_w = 6;
    s->metric.splitter_hit = 6;
    s->metric.splitter_vis = 1;
    s->metric.icon_sm = 14;
    s->metric.icon_md = 16;

    s->radius.ctrl = 3.0f;
    s->radius.panel = 3.0f;
    s->radius.popup = 4.0f;
    s->radius.row = 2.0f;

    s->gap.xs = 2;
    s->gap.sm = 4;
    s->gap.md = 6;
    s->gap.lg = 10;

    s->pad.panel = make_dim(8, 8);
    s->pad.ctrl = make_dim(8, 4);
    s->pad.menu = make_dim(4, 4);
    s->pad.well = make_dim(3, 3);

    s->carret.blink = 500 * sys_msec;
}

static void ui_style_init_labels(struct ui_style *s)
{
    s->label.base = (struct ui_label_style) {
        .font = s->font.base,
        .fg = s->rgba.fg.base,
        .bg = rgba_nil(),
        .disabled = s->rgba.fg.disabled,
        .icon_px = s->metric.icon_sm,
        .gap = s->gap.sm,
    };

    s->label.bold = s->label.base;
    s->label.bold.font = s->font.bold;

    s->label.muted = s->label.base;
    s->label.muted.font = s->font.small;
    s->label.muted.fg = s->rgba.fg.muted;

    s->label.small = s->label.base;
    s->label.small.font = s->font.small;

    s->label.header = s->label.base;
    s->label.header.font = s->font.header;

    s->label.caption = s->label.base;
    s->label.caption.font = s->font.caption;
    s->label.caption.fg = s->rgba.fg.muted;

    s->label.mono = s->label.base;
    s->label.mono.font = s->font.mono;

    s->label.mono_sm = s->label.base;
    s->label.mono_sm.font = s->font.mono_sm;

    s->label.ok = s->label.base;
    s->label.ok.fg = s->rgba.status.ok;

    s->label.warn = s->label.base;
    s->label.warn.fg = s->rgba.status.warn;

    s->label.error = s->label.base;
    s->label.error.fg = s->rgba.status.error;
}

static void ui_style_init_buttons(struct ui_style *s)
{
    s->button.base = (struct ui_button_style) {
        .height = s->metric.ctrl_h,
        .pad = s->pad.ctrl,
        .radius = s->radius.ctrl,
        .icon_px = s->metric.icon_sm,
        .gap = s->gap.sm,
        .align = ui_align_center,
        .idle = {
            .font = s->font.base,
            .fg = s->rgba.fg.base,
            .bg = s->rgba.bg.ctrl,
            .border = s->rgba.border.base,
        },
        .hover = {
            .font = s->font.base,
            .fg = s->rgba.fg.strong,
            .bg = s->rgba.bg.ctrl_hover,
            .border = s->rgba.border.strong,
        },
        .pressed = {
            .font = s->font.base,
            .fg = s->rgba.fg.base,
            .bg = s->rgba.bg.ctrl_pressed,
            .border = s->rgba.border.base,
        },
        .disabled = {
            .font = s->font.base,
            .fg = s->rgba.fg.disabled,
            .bg = s->rgba.bg.ctrl_disabled,
            .border = s->rgba.border.subtle,
        },
    };

    s->button.primary = s->button.base;
    s->button.primary.idle = (struct ui_button_state) {
        .font = s->font.bold,
        .fg = s->rgba.fg.inverse,
        .bg = s->rgba.primary.bg,
        .border = s->rgba.primary.border,
    };
    s->button.primary.hover = s->button.primary.idle;
    s->button.primary.hover.bg = s->rgba.primary.hover;
    s->button.primary.pressed = s->button.primary.idle;
    s->button.primary.pressed.bg = s->rgba.primary.bg;

    s->button.ghost = s->button.base;
    s->button.ghost.idle.bg = rgba_nil();
    s->button.ghost.idle.border = rgba_nil();
    s->button.ghost.hover.border = s->rgba.border.base;
    s->button.ghost.disabled.bg = rgba_nil();
    s->button.ghost.disabled.border = rgba_nil();

    s->button.danger = s->button.base;
    s->button.danger.idle.fg = s->rgba.status.error;
    s->button.danger.idle.bg = s->rgba.danger.bg;
    s->button.danger.idle.border = s->rgba.danger.border;
    s->button.danger.hover.fg = s->rgba.fg.strong;
    s->button.danger.hover.bg = s->rgba.danger.bg;
    s->button.danger.hover.border = s->rgba.status.error;
    s->button.danger.pressed.fg = s->rgba.status.error;
    s->button.danger.pressed.bg = s->rgba.bg.ctrl_pressed;
    s->button.danger.pressed.border = s->rgba.danger.border;

    s->button.active = s->button.base;
    s->button.active.idle = (struct ui_button_state) {
        .font = s->font.base,
        .fg = s->rgba.fg.strong,
        .bg = s->rgba.accent.bg,
        .border = s->rgba.accent.border,
    };
    s->button.active.hover = s->button.active.idle;
    s->button.active.hover.bg = s->rgba.select.hover;
    s->button.active.hover.border = s->rgba.accent.fg;
    s->button.active.pressed = s->button.active.idle;

    s->button.toolbar = s->button.ghost;
    s->button.toolbar.height = s->metric.row_h;
    s->button.toolbar.pad = make_dim(s->gap.md, s->gap.xs);
    s->button.toolbar.icon_px = s->metric.icon_md;
}

static void ui_style_init_controls(struct ui_style *s)
{
    s->link = (struct ui_link_style) {
        .font = s->font.base,
        .idle = { .fg = s->rgba.accent.fg, .bg = rgba_nil() },
        .hover = { .fg = s->rgba.fg.strong, .bg = rgba_nil() },
        .pressed = { .fg = s->rgba.accent.border, .bg = rgba_nil() },
        .disabled = { .fg = s->rgba.fg.disabled, .bg = rgba_nil() },
    };

    s->input.base = (struct ui_input_style) {
        .height = s->metric.ctrl_h,
        .pad = s->pad.ctrl,
        .radius = s->radius.ctrl,
        .font = s->font.base,
        .fg = s->rgba.fg.base,
        .placeholder = s->rgba.fg.muted,
        .bg = s->rgba.bg.well,
        .border = s->rgba.border.base,
        .border_focus = s->rgba.border.focus,
        .disabled_fg = s->rgba.fg.disabled,
        .disabled_bg = s->rgba.bg.ctrl_disabled,
        .carret = { .fg = s->rgba.accent.fg, .blink = s->carret.blink },
    };
    s->input.mono = s->input.base;
    s->input.mono.font = s->font.mono;

    s->checkbox = (struct ui_checkbox_style) {
        .height = s->metric.row_h,
        .box_sz = s->metric.check_box,
        .gap = s->gap.md,
        .radius = s->radius.ctrl,
        .font = s->font.base,
        .unchecked = {
            .fg = s->rgba.fg.base,
            .bg = s->rgba.bg.well,
            .border = s->rgba.border.strong,
            .check = rgba_nil(),
        },
        .checked = {
            .fg = s->rgba.fg.strong,
            .bg = s->rgba.accent.bg,
            .border = s->rgba.accent.border,
            .check = s->rgba.accent.fg,
        },
        .disabled = {
            .fg = s->rgba.fg.disabled,
            .bg = s->rgba.bg.ctrl_disabled,
            .border = s->rgba.border.subtle,
            .check = s->rgba.fg.disabled,
        },
        .hover = {
            .fg = s->rgba.fg.strong,
            .border = s->rgba.accent.fg,
        },
    };

    s->sep = (struct ui_sep_style) {
        .thickness = 1,
        .inset = 0,
        .color = s->rgba.border.subtle,
    };

    s->progress = (struct ui_progress_style) {
        .height = s->metric.progress_h,
        .radius = s->radius.ctrl,
        .indet_frac = 0.30f,
        .period = 1200 * sys_msec,
        .bg = s->rgba.bg.well,
        .border = s->rgba.border.base,
        .fill = s->rgba.accent.fg,
    };

    s->splitter = (struct ui_splitter_style) {
        .hit_w = s->metric.splitter_hit,
        .vis_w = s->metric.splitter_vis,
        .idle = s->rgba.border.base,
        .hover = s->rgba.border.strong,
        .drag = s->rgba.accent.fg,
    };

    s->slider = (struct ui_slider_style) {
        .height = s->metric.ctrl_h,
        .pad = s->pad.ctrl,
        .radius = s->radius.ctrl,
        .font = s->font.mono,
        .unit_font = s->font.mono_sm,
        .fg = s->rgba.fg.base,
        .unit_fg = s->rgba.fg.muted,
        .bg = s->rgba.bg.well,
        .fill = s->rgba.accent.bg,
        .fill_edge = s->rgba.accent.border,
        .border = s->rgba.border.base,
        .border_hover = s->rgba.border.strong,
        .border_focus = s->rgba.border.focus,
        .disabled_fg = s->rgba.fg.disabled,
        .disabled_bg = s->rgba.bg.ctrl_disabled,
        .disabled_fill = s->rgba.bg.ctrl,
    };
}

static void ui_style_init_lists(struct ui_style *s)
{
    s->list = (struct ui_list_style) {
        .row_h = s->metric.row_h,
        .pad = s->pad.well,
        .radius = s->radius.ctrl,
        .row_radius = s->radius.row,
        .bg = s->rgba.bg.well,
        .border = s->rgba.border.base,
        .idle = { .font = s->font.small, .fg = s->rgba.fg.base, .bg = rgba_nil() },
        .hover = { .font = s->font.small, .fg = s->rgba.fg.strong, .bg = s->rgba.bg.ctrl_hover },
        .selected = { .font = s->font.small, .fg = s->rgba.fg.strong, .bg = s->rgba.select.bg },
        .selected_hover = { .font = s->font.small, .fg = s->rgba.fg.strong, .bg = s->rgba.select.hover },
    };

    s->tree = (struct ui_tree_style) {
        .row_h = s->metric.row_h,
        .indent = 16,
        .pad = s->pad.well,
        .radius = s->radius.ctrl,
        .row_radius = s->radius.row,
        .bg = s->rgba.bg.well,
        .border = s->rgba.border.base,
        .idle = { .font = s->font.small, .fg = s->rgba.fg.base, .bg = rgba_nil() },
        .hover = { .font = s->font.small, .fg = s->rgba.fg.strong, .bg = s->rgba.bg.ctrl_hover },
        .selected = { .font = s->font.small, .fg = s->rgba.fg.strong, .bg = s->rgba.select.bg },
        .selected_hover = { .font = s->font.small, .fg = s->rgba.fg.strong, .bg = s->rgba.select.hover },
    };

    s->tabs = (struct ui_tabs_style) {
        .height = s->metric.bar_h,
        .pad = make_dim(s->gap.lg, s->gap.sm),
        .font = s->font.small,
        .bold = s->font.header,
        .bg = s->rgba.bg.header,
        .fg = s->rgba.fg.muted,
        .fg_active = s->rgba.fg.strong,
        .border = s->rgba.border.base,
        .hover = s->rgba.bg.ctrl_hover,
        .pressed = s->rgba.bg.ctrl_pressed,
        .accent = s->rgba.accent.fg,
    };

    s->section = (struct ui_section_style) {
        .height = s->metric.row_h,
        .icon_px = s->metric.icon_sm,
        .gap = s->gap.sm,
        .pad = make_dim(s->gap.sm, s->gap.xs),
        .radius = s->radius.ctrl,
        .font = s->font.header,
        .idle = {
            .fg = s->rgba.fg.base,
            .bg = rgba_nil(),
            .icon = s->rgba.fg.muted,
        },
        .hover = {
            .fg = s->rgba.fg.strong,
            .bg = s->rgba.bg.ctrl_hover,
            .icon = s->rgba.fg.strong,
        },
        .pressed = {
            .fg = s->rgba.fg.base,
            .bg = s->rgba.bg.ctrl_pressed,
            .icon = s->rgba.fg.base,
        },
        .disabled = {
            .fg = s->rgba.fg.disabled,
            .bg = rgba_nil(),
            .icon = s->rgba.fg.disabled,
        },
    };
}

static void ui_style_init_overlays(struct ui_style *s)
{
    s->menu = (struct ui_menu_style) {
        .row_h = s->metric.row_h,
        .sep_h = 9,
        .icon_px = s->metric.icon_sm,
        .gap = s->gap.md,
        .min_w = 120,
        .pad = s->pad.menu,
        .row_pad = make_dim(s->gap.md, 0),
        .radius = s->radius.popup,
        .row_radius = s->radius.row,
        .font = s->font.small,
        .shortcut_font = s->font.mono_sm,
        .bg = s->rgba.bg.panel,
        .border = s->rgba.border.strong,
        .sep = s->rgba.border.subtle,
        .fg = s->rgba.fg.base,
        .fg_hover = s->rgba.fg.strong,
        .fg_disabled = s->rgba.fg.disabled,
        .fg_danger = s->rgba.status.error,
        .fg_shortcut = s->rgba.fg.muted,
        .fg_icon = s->rgba.fg.muted,
        .check = s->rgba.accent.fg,
        .row_hover = s->rgba.select.bg,
    };

    s->dropdown = (struct ui_dropdown_style) {
        .height = s->metric.ctrl_h,
        .icon_px = s->metric.icon_sm,
        .gap = s->gap.sm,
        .min_w = 96,
        .pad = s->pad.ctrl,
        .radius = s->radius.ctrl,
        .font = s->font.base,
        .placeholder = s->rgba.fg.muted,
        .idle = {
            .fg = s->rgba.fg.base,
            .bg = s->rgba.bg.ctrl,
            .border = s->rgba.border.base,
            .chevron = s->rgba.fg.muted,
        },
        .hover = {
            .fg = s->rgba.fg.strong,
            .bg = s->rgba.bg.ctrl_hover,
            .border = s->rgba.border.strong,
            .chevron = s->rgba.fg.strong,
        },
        .open = {
            .fg = s->rgba.fg.strong,
            .bg = s->rgba.bg.ctrl_pressed,
            .border = s->rgba.border.focus,
            .chevron = s->rgba.accent.fg,
        },
        .disabled = {
            .fg = s->rgba.fg.disabled,
            .bg = s->rgba.bg.ctrl_disabled,
            .border = s->rgba.border.subtle,
            .chevron = s->rgba.fg.disabled,
        },
    };

    s->color = (struct ui_color_style) {
        .swatch_sz = s->metric.ctrl_h,
        .gap = s->gap.sm,
        .checker_sz = 6,
        .pop_sv_w = 196,
        .pop_sv_h = 150,
        .pop_bar_h = 14,
        .pop_preset_sz = 21,
        .pop_pad = s->pad.panel,
        .radius = s->radius.ctrl,
        .pop_radius = s->radius.popup,
        .preset_radius = s->radius.row,
        .border = s->rgba.border.strong,
        .border_hover = s->rgba.fg.muted,
        .border_focus = s->rgba.border.focus,
        .pop_bg = s->rgba.bg.panel,
        .pop_border = s->rgba.border.strong,
        .checker_a = s->rgba.bg.ctrl,
        .checker_b = s->rgba.bg.well,
        .slot_empty_bg = s->rgba.bg.well,
        .slot_empty_border = s->rgba.border.subtle,
        .reticle_outer = s->rgba.bg.canvas,
        .reticle_inner = s->rgba.fg.strong,
    };

    s->file_dialog = (struct ui_file_dialog_style) {
        .default_size = make_dim(680, 440),
        .places_w = 140,
        .places_min = 90,
        .places_max = 260,
        .row_h = s->metric.row_h,
        .gap = s->gap.md,
        .bar_gap = s->gap.sm,
    };
}

static void ui_style_init_widgets(struct ui_style *s)
{
    ui_style_init_controls(s);
    ui_style_init_lists(s);
    ui_style_init_overlays(s);
}

static void ui_style_init_modal(struct ui_style *s)
{
    s->modal = (struct ui_modal_style) {
        .panel = s->panel.framed,
        .default_size = make_dim(420, 180),
        .confirm_size = make_dim(380, 140),
        .min_w = 180,
        .min_h = 90,
        .max_margin = 32,
        .body_gap = s->gap.lg,
        .btn_gap = s->gap.sm,
    };
    s->modal.panel.radius = s->radius.popup;
    s->modal.panel.bg = s->rgba.bg.panel;
    s->modal.panel.border = s->rgba.border.strong;
    s->modal.panel.head.font = s->font.bold;
    s->modal.panel.focused.font = s->font.bold;
}

void ui_style_init(void)
{
    struct ui_style *s = &ui_st;
    *s = (struct ui_style) {0};

    ui_style_init_rgba(s);
    ui_style_init_tokens(s);
    ui_style_init_labels(s);
    ui_style_init_buttons(s);
    ui_style_init_widgets(s);

    ui_tooltip_style_default(s);
    ui_scroll_style_default(s);
    ui_panel_style_default(s);
    ui_style_init_modal(s);
}

void ui_init(void)
{
    ui_style_init();
    ui_focus_init();
    ui_clipboard_init();
    ui_tooltip_init();
    ui_overlay_init();
    ui_capture_init();
    ui_menu_init();
    ui_color_init();
}

void ui_close(void)
{
    ui_color_close();
    ui_menu_close();
    ui_capture_close();
    ui_overlay_close();
    ui_tooltip_close();
    ui_clipboard_close();
    ui_focus_close();
    ui_layout_close();
}
