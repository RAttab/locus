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
    s->bg.canvas = make_rgba(0x11, 0x13, 0x17, 0xFF);
    s->bg.well = make_rgba(0x12, 0x14, 0x19, 0xFF);
    s->bg.panel = make_rgba(0x19, 0x1C, 0x22, 0xFF);
    s->bg.header = make_rgba(0x1E, 0x22, 0x2A, 0xFF);
    s->bg.ctrl.base = make_rgba(0x24, 0x29, 0x33, 0xFF);
    s->bg.ctrl.hover = make_rgba(0x2D, 0x33, 0x40, 0xFF);
    s->bg.ctrl.pressed = make_rgba(0x1C, 0x20, 0x28, 0xFF);
    s->bg.ctrl.disabled = make_rgba(0x1D, 0x21, 0x29, 0xFF);
    s->bg.backdrop = make_rgba(0x00, 0x00, 0x00, 0x8C);

    s->border.subtle = make_rgba(0x24, 0x29, 0x33, 0xFF);
    s->border.base = make_rgba(0x2E, 0x34, 0x40, 0xFF);
    s->border.strong = make_rgba(0x44, 0x4D, 0x5E, 0xFF);
    s->border.focus = make_rgba(0x38, 0xBD, 0xF8, 0xFF);

    s->fg.base = make_rgba(0xE2, 0xE6, 0xEE, 0xFF);
    s->fg.strong = make_rgba(0xFF, 0xFF, 0xFF, 0xFF);
    s->fg.muted = make_rgba(0x8E, 0x97, 0xA8, 0xFF);
    s->fg.disabled = make_rgba(0x5A, 0x62, 0x70, 0xFF);
    s->fg.inverse = make_rgba(0x12, 0x14, 0x19, 0xFF);

    s->accent.fg = make_rgba(0x38, 0xBD, 0xF8, 0xFF);
    s->accent.bg = make_rgba(0x1B, 0x34, 0x46, 0xFF);
    s->accent.border = make_rgba(0x2C, 0x7C, 0xA8, 0xFF);
    s->accent.wash = rgba_alpha(s->accent.fg, 96);

    s->select.bg = make_rgba(0x20, 0x33, 0x44, 0xFF);
    s->select.hover = make_rgba(0x26, 0x3E, 0x52, 0xFF);

    s->primary.bg = make_rgba(0xE5, 0xA0, 0x28, 0xFF);
    s->primary.hover = make_rgba(0xF0, 0xB0, 0x3C, 0xFF);
    s->primary.border = make_rgba(0xF0, 0xB4, 0x43, 0xFF);

    s->status.ok = make_rgba(0x4A, 0xDE, 0x80, 0xFF);
    s->status.warn = make_rgba(0xE5, 0xA0, 0x28, 0xFF);
    s->status.error = make_rgba(0xEB, 0x6B, 0x6B, 0xFF);

    s->pick.fg = make_rgba(0xF0, 0xB4, 0x43, 0xFF);
    s->pick.bg = make_rgba(0x2A, 0x22, 0x15, 0xFF);
    s->pick.hover = make_rgba(0x34, 0x2A, 0x1A, 0xFF);
    s->pick.border.base = make_rgba(0xE5, 0xA0, 0x28, 0xFF);
    s->pick.border.muted = make_rgba(0xA8, 0x76, 0x24, 0xFF);

    s->warn.bg = make_rgba(0x30, 0x27, 0x1A, 0xFF);
    s->warn.border = make_rgba(0x8C, 0x65, 0x24, 0xFF);

    s->danger.bg = make_rgba(0x3A, 0x1D, 0x22, 0xFF);
    s->danger.border = make_rgba(0x8C, 0x34, 0x3A, 0xFF);
}

static void ui_style_init_fonts(struct ui_style *s)
{
    s->font.base = make_font(font_face_ui, 13);
    s->font.bold = make_font(font_face_ui_bold, 13);
    s->font.small = make_font(font_face_ui, 12);
    s->font.header = make_font(font_face_ui_bold, 12);
    s->font.caption = make_font(font_face_ui, 11);
    s->font.mono = make_font(font_face_mono, 12);
    s->font.mono_sm = make_font(font_face_mono, 11);
}

static void ui_style_init_labels(struct ui_style *s)
{
    s->label.base = (struct ui_label_style) {
        .font = s->font.base,
        .fg = s->fg.base,
        .bg = rgba_nil(),
        .disabled = s->fg.disabled,
        .icon_px = ui_icon_sm,
        .gap = ui_gap_sm,
    };

    s->label.bold = s->label.base;
    s->label.bold.font = s->font.bold;

    s->label.muted = s->label.base;
    s->label.muted.font = s->font.small;
    s->label.muted.fg = s->fg.muted;

    s->label.small = s->label.base;
    s->label.small.font = s->font.small;

    s->label.header = s->label.base;
    s->label.header.font = s->font.header;

    s->label.caption = s->label.base;
    s->label.caption.font = s->font.caption;
    s->label.caption.fg = s->fg.muted;

    s->label.mono = s->label.base;
    s->label.mono.font = s->font.mono;

    s->label.mono_sm = s->label.base;
    s->label.mono_sm.font = s->font.mono_sm;

    s->label.ok = s->label.base;
    s->label.ok.fg = s->status.ok;

    s->label.warn = s->label.base;
    s->label.warn.fg = s->status.warn;

    s->label.error = s->label.base;
    s->label.error.fg = s->status.error;

    s->label.pick = s->label.caption;
    s->label.pick.fg = s->pick.fg;
}

static void ui_style_init_buttons(struct ui_style *s)
{
    s->button.base = (struct ui_button_style) {
        .height = ui_ctrl_h,
        .pad = ui_pad_ctrl,
        .radius = ui_radius_ctrl,
        .icon_px = ui_icon_sm,
        .gap = ui_gap_sm,
        .align = ui_align_center,
        .idle = {
            .font = s->font.base,
            .fg = s->fg.base,
            .bg = s->bg.ctrl.base,
            .border = s->border.base,
        },
        .hover = {
            .font = s->font.base,
            .fg = s->fg.strong,
            .bg = s->bg.ctrl.hover,
            .border = s->border.strong,
        },
        .pressed = {
            .font = s->font.base,
            .fg = s->fg.base,
            .bg = s->bg.ctrl.pressed,
            .border = s->border.base,
        },
        .disabled = {
            .font = s->font.base,
            .fg = s->fg.disabled,
            .bg = s->bg.ctrl.disabled,
            .border = s->border.subtle,
        },
    };

    s->button.primary = s->button.base;
    s->button.primary.idle = (struct ui_button_state) {
        .font = s->font.bold,
        .fg = s->fg.inverse,
        .bg = s->primary.bg,
        .border = s->primary.border,
    };
    s->button.primary.hover = s->button.primary.idle;
    s->button.primary.hover.bg = s->primary.hover;
    s->button.primary.pressed = s->button.primary.idle;
    s->button.primary.pressed.bg = s->primary.bg;

    s->button.ghost = s->button.base;
    s->button.ghost.idle.bg = rgba_nil();
    s->button.ghost.idle.border = rgba_nil();
    s->button.ghost.hover.border = s->border.base;
    s->button.ghost.disabled.bg = rgba_nil();
    s->button.ghost.disabled.border = rgba_nil();

    s->button.danger = s->button.base;
    s->button.danger.idle.fg = s->status.error;
    s->button.danger.idle.bg = s->danger.bg;
    s->button.danger.idle.border = s->danger.border;
    s->button.danger.hover.fg = s->fg.strong;
    s->button.danger.hover.bg = s->danger.bg;
    s->button.danger.hover.border = s->status.error;
    s->button.danger.pressed.fg = s->status.error;
    s->button.danger.pressed.bg = s->bg.ctrl.pressed;
    s->button.danger.pressed.border = s->danger.border;

    s->button.active = s->button.base;
    s->button.active.idle = (struct ui_button_state) {
        .font = s->font.base,
        .fg = s->fg.strong,
        .bg = s->accent.bg,
        .border = s->accent.border,
    };
    s->button.active.disabled = (struct ui_button_state) {
        .font = s->font.base,
        .fg = s->fg.disabled,
        .bg = make_rgba(0x1D, 0x26, 0x35, 0xFF),
        .border = make_rgba(0x32, 0x45, 0x62, 0xFF),
    };
    s->button.active.hover = s->button.active.idle;
    s->button.active.hover.bg = s->select.hover;
    s->button.active.hover.border = s->accent.fg;
    s->button.active.pressed = s->button.active.idle;

    s->button.toolbar = s->button.ghost;
    s->button.toolbar.height = ui_row_h;
    s->button.toolbar.pad = make_dim(ui_gap_md, ui_gap_xs);
    s->button.toolbar.icon_px = ui_icon_md;

    s->button.bare = s->button.toolbar;
    s->button.bare.idle.bg = rgba_nil();
    s->button.bare.idle.border = rgba_nil();
    s->button.bare.hover.bg = rgba_nil();
    s->button.bare.hover.border = rgba_nil();
    s->button.bare.pressed.bg = rgba_nil();
    s->button.bare.pressed.border = rgba_nil();

    s->button.rail = s->button.ghost;
    s->button.rail.height = ui_rail_btn_sz;
    s->button.rail.pad = dim_nil();
    s->button.rail.icon_px = ui_icon_md;
    s->button.rail.radius = ui_radius_ctrl;
    s->button.rail.hover.border = s->border.strong;
}

static void ui_style_init_text_controls(struct ui_style *s)
{
    s->link = (struct ui_link_style) {
        .font = s->font.base,
        .idle = { .fg = s->accent.fg, .bg = rgba_nil() },
        .hover = { .fg = s->fg.strong, .bg = rgba_nil() },
        .pressed = { .fg = s->accent.border, .bg = rgba_nil() },
        .disabled = { .fg = s->fg.disabled, .bg = rgba_nil() },
    };

    s->input.base = (struct ui_input_style) {
        .height = ui_ctrl_h,
        .pad = ui_pad_ctrl,
        .radius = ui_radius_ctrl,
        .font = s->font.base,
        .fg = s->fg.base,
        .placeholder = s->fg.muted,
        .bg = s->bg.well,
        .select = s->select.hover,
        .border = { .idle = s->border.base, .focus = s->border.focus },
        .disabled = { .fg = s->fg.disabled, .bg = s->bg.ctrl.disabled },
        .carret = { .fg = s->accent.fg, .blink = ui_carret_blink },
    };
    s->input.mono = s->input.base;
    s->input.mono.font = s->font.mono;

    s->checkbox = (struct ui_checkbox_style) {
        .height = ui_row_h,
        .box_sz = ui_check_box,
        .gap = ui_gap_md,
        .radius = ui_radius_ctrl,
        .font = s->font.base,
        .unchecked = {
            .fg = s->fg.base,
            .bg = s->bg.well,
            .border = s->border.strong,
            .check = rgba_nil(),
        },
        .checked = {
            .fg = s->fg.strong,
            .bg = s->accent.bg,
            .border = s->accent.border,
            .check = s->accent.fg,
        },
        .disabled = {
            .fg = s->fg.disabled,
            .bg = s->bg.ctrl.disabled,
            .border = s->border.subtle,
            .check = s->fg.disabled,
        },
        .hover = {
            .fg = s->fg.strong,
            .border = s->accent.fg,
        },
    };
}

static void ui_style_init_value_controls(struct ui_style *s)
{
    s->sep = (struct ui_sep_style) {
        .thickness = 1,
        .inset = 0,
        .pad = 0,
        .section_pad = ui_gap_md,
        .color = s->border.subtle,
    };

    s->progress = (struct ui_progress_style) {
        .height = ui_progress_h,
        .radius = ui_radius_ctrl,
        .indet_frac = 0.30f,
        .period = 1200 * sys_msec,
        .bg = s->bg.well,
        .border = s->border.base,
        .fill = s->accent.fg,
    };

    s->splitter = (struct ui_splitter_style) {
        .hit_w = ui_splitter_hit,
        .vis_w = ui_splitter_vis,
        .idle = s->border.base,
        .hover = s->border.strong,
        .drag = s->accent.fg,
    };

    s->slider = (struct ui_slider_style) {
        .height = ui_ctrl_h,
        .pad = ui_pad_ctrl,
        .radius = ui_radius_ctrl,
        .font = s->font.mono,
        .fg = s->fg.base,
        .bg = s->bg.well,
        .unit = { .font = s->font.mono_sm, .fg = s->fg.muted },
        .fill = { .bg = s->accent.bg, .edge = s->accent.border },
        .border = {
            .idle = s->border.base,
            .hover = s->border.strong,
            .focus = s->border.focus,
        },
        .disabled = {
            .fg = s->fg.disabled,
            .bg = s->bg.ctrl.disabled,
            .fill = s->bg.ctrl.base,
        },
    };
}

static void ui_style_init_lists(struct ui_style *s)
{
    struct ui_row_style row_idle = { .font = s->font.small, .fg = s->fg.base, .bg = rgba_nil() };
    struct ui_row_style row_hover = { .font = s->font.small, .fg = s->fg.strong, .bg = s->bg.ctrl.hover };
    struct ui_row_style row_sel = { .font = s->font.small, .fg = s->fg.strong, .bg = s->select.bg };
    struct ui_row_style row_sel_hover = { .font = s->font.small, .fg = s->fg.strong, .bg = s->select.hover };

    s->list = (struct ui_list_style) {
        .row = { .h = ui_row_h, .radius = ui_radius_row },
        .pad = ui_pad_well,
        .radius = ui_radius_ctrl,
        .bg = s->bg.well,
        .border = s->border.base,
        .idle = row_idle,
        .hover = row_hover,
        .selected = row_sel,
        .selected_hover = row_sel_hover,
        .drop = {
            .line = { .inset = 2, .h = 2, .color = s->accent.fg },
            .cap  = { .w = 4, .h = 3, .radius = 1.5f },
        },
    };

    s->table = (struct ui_table_style) {
        .row = { .h = ui_row_h, .radius = ui_radius_row },
        .pad = ui_pad_well,
        .radius = ui_radius_ctrl,
        .mono_font = s->font.mono_sm,
        .bg = s->bg.well,
        .border = s->border.base,
        .sep = s->border.subtle,
        .fg_muted = s->fg.muted,
        .header = {
            .h = ui_bar_h,
            .font = s->font.header,
            .bg = s->bg.header,
            .hover = s->bg.ctrl.hover,
            .fg = s->fg.muted,
            .active = s->fg.strong,
            .sort_icon = s->accent.fg,
        },
        .idle = row_idle,
        .hover = row_hover,
        .selected = row_sel,
        .selected_hover = row_sel_hover,
    };

    s->tree = (struct ui_tree_style) {
        .row = { .h = ui_row_h, .radius = ui_radius_row },
        .indent = 16,
        .pad = ui_pad_well,
        .radius = ui_radius_ctrl,
        .bg = s->bg.well,
        .border = s->border.base,
        .idle = row_idle,
        .hover = row_hover,
        .selected = row_sel,
        .selected_hover = row_sel_hover,
        .drop = {
            .line = { .inset = 2, .h = 2, .color = s->accent.fg },
            .cap  = { .w = 4, .h = 3, .radius = 1.5f },
            .into = { .fill = s->accent.bg, .border = s->accent.border, .stroke_w = 1.0f },
        },
    };
}

static void ui_style_init_tile_grid(struct ui_style *s)
{
    s->tile_grid.base = (struct ui_tile_grid_style) {
        .gap = ui_gap_sm,
        .pad = ui_pad_well,
        .radius = ui_radius_ctrl,
        .font = s->font.caption,
        .bg = s->bg.well,
        .placeholder_fg = s->fg.muted,
        .border = { .w = 1.0f, .idle = s->border.base, .focus = s->border.focus },
        .tile = {
            .sz = 88,
            .bg = s->bg.panel,
            .hover = s->bg.ctrl.hover,
            .sel = { .bg = s->select.bg, .border = s->accent.border },
            .border = s->border.base,
        },
        .checker = { .sz = 8, .a = s->bg.ctrl.base, .b = s->bg.well },
        .label = { .h = 18, .fg = s->fg.base },
        .badge = {
            .sz = ui_icon_sm,
            .bg = make_rgba(s->bg.canvas.r, s->bg.canvas.g, s->bg.canvas.b, 0xCC),
        },
        .progress = { .h = 2, .fg = s->accent.fg },
    };

    s->tile_grid.pick = s->tile_grid.base;
    s->tile_grid.pick.border.focus = s->pick.border.base;
    s->tile_grid.pick.tile.sel.bg = s->pick.bg;
    s->tile_grid.pick.tile.sel.border = s->pick.border.base;
}

static void ui_style_init_nav(struct ui_style *s)
{
    s->tabs = (struct ui_tabs_style) {
        .height = ui_bar_h,
        .pad = make_dim(ui_gap_lg, ui_gap_sm),
        .font = s->font.small,
        .bold = s->font.header,
        .bg = s->bg.header,
        .fg = { .base = s->fg.muted, .active = s->fg.strong },
        .border = s->border.base,
        .hover = s->bg.ctrl.hover,
        .pressed = s->bg.ctrl.pressed,
        .accent = s->accent.fg,
    };

    s->section = (struct ui_section_style) {
        .height = ui_row_h,
        .icon_px = ui_icon_sm,
        .gap = ui_gap_sm,
        .pad = make_dim(ui_gap_sm, ui_gap_xs),
        .radius = ui_radius_ctrl,
        .font = s->font.header,
        .idle = {
            .fg = s->fg.base,
            .bg = rgba_nil(),
            .icon = s->fg.muted,
        },
        .hover = {
            .fg = s->fg.strong,
            .bg = s->bg.ctrl.hover,
            .icon = s->fg.strong,
        },
        .pressed = {
            .fg = s->fg.base,
            .bg = s->bg.ctrl.pressed,
            .icon = s->fg.base,
        },
        .active = {
            .fg = s->accent.fg,
            .bg = s->accent.bg,
            .icon = s->accent.fg,
        },
        .disabled = {
            .fg = s->fg.disabled,
            .bg = rgba_nil(),
            .icon = s->fg.disabled,
        },
    };
}

static void ui_style_init_menus(struct ui_style *s)
{
    s->menu = (struct ui_menu_style) {
        .icon_px = ui_icon_sm,
        .gap = ui_gap_md,
        .min_w = 120,
        .pad = ui_pad_menu,
        .radius = ui_radius_popup,
        .font = s->font.small,
        .shortcut_font = s->font.mono_sm,
        .bg = s->bg.panel,
        .border = s->border.strong,
        .check = s->accent.fg,
        .row = {
            .h = ui_row_h,
            .pad = make_dim(ui_gap_md, 0),
            .radius = ui_radius_row,
            .hover = s->select.bg,
        },
        .sep = { .h = 9, .color = s->border.subtle },
        .fg = {
            .base = s->fg.base,
            .hover = s->fg.strong,
            .disabled = s->fg.disabled,
            .danger = s->status.error,
            .shortcut = s->fg.muted,
            .icon = s->fg.muted,
        },
    };

    s->dropdown = (struct ui_dropdown_style) {
        .height = ui_ctrl_h,
        .icon_px = ui_icon_sm,
        .gap = ui_gap_sm,
        .min_w = 96,
        .pad = ui_pad_ctrl,
        .radius = ui_radius_ctrl,
        .font = s->font.base,
        .placeholder = s->fg.muted,
        .idle = {
            .fg = s->fg.base,
            .bg = s->bg.ctrl.base,
            .border = s->border.base,
            .chevron = s->fg.muted,
        },
        .hover = {
            .fg = s->fg.strong,
            .bg = s->bg.ctrl.hover,
            .border = s->border.strong,
            .chevron = s->fg.strong,
        },
        .open = {
            .fg = s->fg.strong,
            .bg = s->bg.ctrl.pressed,
            .border = s->border.focus,
            .chevron = s->accent.fg,
        },
        .disabled = {
            .fg = s->fg.disabled,
            .bg = s->bg.ctrl.disabled,
            .border = s->border.subtle,
            .chevron = s->fg.disabled,
        },
    };
}

static void ui_style_init_color(struct ui_style *s)
{
    s->color = (struct ui_color_style) {
        .swatch_sz = ui_ctrl_h,
        .gap = ui_gap_sm,
        .radius = ui_radius_ctrl,
        .border = {
            .idle = s->border.strong,
            .hover = s->fg.muted,
            .focus = s->border.focus,
        },
        .checker = { .sz = 6, .a = s->bg.ctrl.base, .b = s->bg.well },
        .pop = {
            .sv = make_dim(220, 150),
            .pad = ui_pad_panel,
            .bar_h = 14,
            .radius = ui_radius_popup,
            .preset = { .sz = 21, .radius = ui_radius_row },
            .bg = s->bg.panel,
            .border = s->border.strong,
        },
        .slot_empty = { .bg = s->bg.well, .border = s->border.subtle },
        .reticle = { .outer = s->bg.canvas, .inner = s->fg.strong },
    };
}

static void ui_style_init_widgets(struct ui_style *s)
{
    ui_style_init_text_controls(s);
    ui_style_init_value_controls(s);
    ui_style_init_lists(s);
    ui_style_init_tile_grid(s);
    ui_style_init_nav(s);
    ui_style_init_menus(s);
    ui_style_init_color(s);
}

static void ui_style_init_chrome(struct ui_style *s)
{
    s->tooltip = (struct ui_tooltip_style) {
        .font = s->font.small,
        .fg = s->fg.base,
        .bg = s->bg.panel,
        .border = s->border.strong,
        .pad = ui_pad_ctrl,
        .radius = ui_radius_ctrl,
    };

    s->scroll = (struct ui_scroll_style) {
        .bg = rgba_nil(),
        .thumb = { .idle = s->bg.ctrl.base, .hover = s->bg.ctrl.hover },
        .width = ui_scroll_w,
        .min_thumb = 24,
        .pad = 2,
        .radius = (float) ui_scroll_w * 0.5f,
    };

    s->panel.docked = (struct ui_panel_style) {
        .pad = ui_pad_panel,
        .bar_h = ui_bar_h,
        .radius = 0.0f,
        .bg = s->bg.panel,
        .border = s->border.strong,
        .head = {
            .font = s->font.header,
            .fg = s->fg.muted,
            .bg = s->bg.header,
            .border = s->border.subtle,
        },
        .focused = {
            .font = s->font.header,
            .fg = s->fg.base,
            .bg = s->bg.header,
            .border = s->border.base,
        },
        .resize = {
            .hit_w = ui_splitter_hit,
            .vis_w = ui_splitter_vis,
            .hover = s->border.strong,
            .drag = s->accent.fg,
        },
    };

    s->panel.docked_pick = s->panel.docked;
    s->panel.docked_pick.border = s->pick.border.base;
    s->panel.docked_pick.resize.hover = s->pick.border.base;
    s->panel.docked_pick.resize.drag = s->pick.fg;

    s->panel.framed = s->panel.docked;
    s->panel.framed.radius = ui_radius_panel;
    s->panel.framed.border = s->border.strong;

    s->panel.menu = (struct ui_panel_style) {
        .pad = make_dim(ui_gap_md, ui_gap_sm),
        .bar_h = 0,
        .radius = 0.0f,
        .bg = s->bg.header,
        .border = s->border.base,
    };
}

static void ui_style_init_modal(struct ui_style *s)
{
    s->modal = (struct ui_modal_style) {
        .panel = s->panel.framed,
        .default_size = make_dim(420, 180),
        .min_size = make_dim(180, 90),
        .max_margin = 32,
    };
    s->modal.panel.radius = ui_radius_popup;
    s->modal.panel.head.font = s->font.bold;
    s->modal.panel.focused.font = s->font.bold;

    s->dialog = (struct ui_dialog_style) {
        .confirm_size = make_dim(380, 140),
        .body_gap = ui_gap_lg,
        .btn_gap = ui_gap_sm,
    };

    s->file_dialog = (struct ui_file_dialog_style) {
        .default_size = make_dim(680, 440),
        .wide_size = make_dim(860, 520),
        .min_size = make_dim(420, 260),
        .places = { .w = 140, .min = 90, .max = 260 },
        .preview_w = 220,
        .art_max_sz = 196,
        .badge_pad_y = 2,
        .row_h = ui_row_h,
        .gap = ui_gap_md,
        .bar_gap = ui_gap_sm,
    };
}

void ui_style_init(void)
{
    struct ui_style *s = &ui_st;
    *s = (struct ui_style) {0};

    ui_style_init_rgba(s);
    ui_style_init_fonts(s);
    ui_style_init_labels(s);
    ui_style_init_buttons(s);
    ui_style_init_widgets(s);
    ui_style_init_chrome(s);
    ui_style_init_modal(s);
}
