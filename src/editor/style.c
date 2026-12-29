/* style.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// editor style initialization
// -----------------------------------------------------------------------------

static struct editor_style editor_st = {0};

static void editor_style_init_canvas(struct editor_style *s)
{
    s->canvas = (typeof(s->canvas)) {
        .bg = ui_st.bg.canvas,
        .well = ui_st.bg.well,
        .frame = {
            .idle = ui_st.border.strong,
            .active = ui_st.accent.border,
            .pick = ui_st.pick.border.base,
            .width = editor_stroke_hairline,
        },
        .grid = {
            .width = editor_stroke_hairline,
            .dot_sz = 2,
        },
        .blur = {
            .radius = 4.0f,
            .tint = rgba_alpha(rgba_white(), 0x8C),
        },
        .pan_thresh = 4,
    };

    s->untex = (typeof(s->untex)) {
        .path         = make_rgba(0x8A, 0x95, 0xA5, 0xCC),
        .wall         = make_rgba(0xC8, 0xCE, 0xD8, 0xFF),
        .portal       = make_rgba(0x3B, 0x42, 0x52, 0xDC),
        .floor        = make_rgba(0x62, 0x72, 0x84, 0x88),
        .scatter      = make_rgba(0x8A, 0x95, 0xA5, 0xCC),
        .custom_color = make_rgba(192, 72, 56, 255),
    };

    s->missing = (typeof(s->missing)) {
        .fill    = rgba_alpha(ui_st.status.warn, editor_wash_strong),
        .outline = { .color = rgba_alpha(ui_st.status.warn, editor_alpha_strong), .width = editor_stroke_base },
        .hatch   = { .color = rgba_alpha(ui_st.status.warn, editor_alpha_mid), .width = editor_stroke_hairline },
    };

    s->portal = (typeof(s->portal)) {
        .radius = 2.0f,
        .fallback = { .color = ui_st.border.strong, .width = editor_stroke_base },
        .sel      = { .color = ui_st.accent.fg,     .width = editor_stroke_base },
        .badge = {
            .min_w = 12,
            .h = 4,
            .radius = 2.0f,
            .border = { .color = ui_st.bg.canvas, .width = editor_stroke_hairline },
            .state = {
                .open   = ui_st.status.ok,
                .window = ui_st.accent.fg,
                .closed = ui_st.fg.muted,
            },
        },
    };

    s->select = (typeof(s->select)) {
        .centerline = { .color = ui_st.accent.fg, .width = editor_stroke_base },
        .outline    = { .color = ui_st.accent.fg, .width = editor_stroke_base },
        .marquee = {
            .fill = rgba_alpha(ui_st.accent.fg, editor_wash_base),
            .border = { .color = ui_st.accent.fg, .width = editor_stroke_base },
        },
        .group_edit = {
            .pad = 4.0,
            .frame = {
                .color = rgba_alpha(ui_st.accent.fg, editor_alpha_mid),
                .width = editor_stroke_thin,
            },
        },
        .gizmo = {
            .min_half = 8.0,
            .corner = {
                .idle = {
                    .half = 3,
                    .fill = ui_st.fg.strong,
                    .stroke = { .color = ui_st.accent.fg, .width = editor_stroke_em },
                    .radius = 1.0f,
                },
                .hover = {
                    .half = 3,
                    .fill = ui_st.primary.bg,
                    .stroke = { .color = ui_st.fg.strong, .width = editor_stroke_em },
                    .radius = 1.0f,
                },
            },
            .rot = {
                .stem = 22.0,
                .idle = {
                    .radius = 4.0,
                    .inner_r = 1.4f,
                    .fill = ui_st.bg.panel,
                    .stroke = { .color = ui_st.accent.fg, .width = editor_stroke_em },
                },
                .hover = {
                    .radius = 4.0,
                    .inner_r = 1.4f,
                    .fill = ui_st.primary.bg,
                    .stroke = { .color = ui_st.fg.strong, .width = editor_stroke_em },
                },
            },
            .snap = {
                .min_r = 12.0,
                .ring = {
                    .color = rgba_alpha(ui_st.accent.fg, editor_wash_strong),
                    .width = editor_stroke_hairline,
                },
                .tick = {
                    .in  = { .cardinal = 7.0, .diagonal = 5.0, .minor = 3.0 },
                    .out = { .idle = 1.0, .active = 3.0 },
                },
                .active   = { .color = ui_st.fg.strong, .width = editor_stroke_active },
                .cardinal = { .color = rgba_alpha(ui_st.accent.fg, editor_alpha_strong), .width = editor_stroke_base },
                .diagonal = { .color = rgba_alpha(ui_st.accent.fg, editor_alpha_mid),    .width = editor_stroke_hairline },
                .minor    = { .color = rgba_alpha(ui_st.accent.fg, editor_alpha_dim),    .width = editor_stroke_hairline },
            },
        },
    };

    s->object = (typeof(s->object)) {
        .fallback = { .color = ui_st.border.strong, .width = editor_stroke_base },
        .preview = {
            .alpha = 180,
            .outline = {
                .color = rgba_alpha(ui_st.accent.fg, editor_alpha_strong),
                .width = editor_stroke_base,
            },
        },
    };

    s->text = (typeof(s->text)) {
        .nonprint = {
            .stroke = {
                .color = rgba_alpha(ui_st.fg.muted, editor_alpha_dim),
                .width = editor_stroke_hairline,
            },
            .outset = 4,
        },
        .edit_frame = { .color = ui_st.accent.border,       .width = editor_stroke_base },
        .caret      = { .color = ui_st.input.base.carret.fg, .width = editor_stroke_base },
        .select     = ui_st.input.base.select,
        .blink      = ui_st.input.base.carret.blink,
    };

    s->dash = (typeof(s->dash)) {
        .step_px = 8.0,
        .duty = 0.55,
    };
}

static void editor_style_init_curve(struct editor_style *s)
{
    s->curve = (typeof(s->curve)) {
        .line = {
            .casing  = { .color = rgba_alpha(ui_st.bg.canvas, editor_alpha_casing), .width = 4.4f },
            .active  = { .color = ui_st.accent.fg, .width = editor_stroke_active },
            .sibling = { .color = rgba_alpha(ui_st.accent.fg, editor_alpha_dim), .width = editor_stroke_thin },
            .preview = { .color = rgba_alpha(ui_st.accent.fg, editor_alpha_strong), .width = editor_stroke_base },
        },
        .limit = {
            .warn = { .color = ui_st.status.warn,  .width = 2.4f },
            .over = { .color = ui_st.status.error, .width = editor_stroke_heavy },
        },
        .handle = {
            .casing   = { .color = rgba_alpha(ui_st.bg.canvas, editor_alpha_strong), .width = 2.6f },
            .quad_tan = { .color = ui_st.fg.muted, .width = editor_stroke_hairline },
            .arm_w    = editor_stroke_thin,
            .idle = {
                .arm = rgba_alpha(ui_st.fg.base, editor_alpha_strong),
                .halo = { .radius = 6.0, .fill = ui_st.bg.canvas },
                .dot = {
                    .radius = 4.8,
                    .fill = ui_st.bg.panel,
                    .stroke = { .color = ui_st.accent.fg, .width = editor_stroke_em },
                },
            },
            .hover = {
                .arm = ui_st.primary.border,
                .halo = { .radius = 7.0, .fill = ui_st.bg.canvas },
                .dot = {
                    .radius = 5.8,
                    .fill = ui_st.primary.bg,
                    .stroke = { .color = ui_st.fg.strong, .width = editor_stroke_em },
                },
            },
        },
        .fillet = {
            .ghost = { .color = rgba_alpha(ui_st.fg.muted, editor_alpha_dim), .width = editor_stroke_hairline },
            .idle = {
                .halo = {
                    .radius = 5.5,
                    .inner_r = 1.0f,
                    .fill = rgba_alpha(ui_st.bg.canvas, editor_alpha_casing),
                },
                .ring = {
                    .radius = 4.5,
                    .inner_r = 2.0f,
                    .fill = ui_st.status.warn,
                    .stroke = { .color = ui_st.bg.canvas, .width = editor_stroke_hairline },
                },
            },
            .hover = {
                .halo = {
                    .radius = 6.5,
                    .inner_r = 1.0f,
                    .fill = rgba_alpha(ui_st.bg.canvas, editor_alpha_casing),
                },
                .ring = {
                    .radius = 5.5,
                    .inner_r = 2.0f,
                    .fill = ui_st.status.warn,
                    .stroke = { .color = ui_st.fg.strong, .width = editor_stroke_hairline },
                },
            },
        },
        .mid = {
            .hide_edge_px = 36.0,
            .idle = {
                .box = {
                    .half = 3,
                    .fill = ui_st.bg.panel,
                    .stroke = { .color = ui_st.accent.fg, .width = editor_stroke_thin },
                },
            },
            .focused = {
                .box = {
                    .half = 4,
                    .fill = ui_st.accent.fg,
                    .stroke = { .color = ui_st.bg.canvas, .width = editor_stroke_base },
                },
            },
            .hover = {
                .halo = { .half = 6, .fill = ui_st.bg.canvas },
                .box = {
                    .half = 5,
                    .fill = ui_st.primary.bg,
                    .stroke = { .color = ui_st.fg.strong, .width = editor_stroke_base },
                },
            },
        },
        .vert = {
            .idle = {
                .halo = { .half = 5, .radius = 1.5f, .fill = ui_st.bg.canvas },
                .box = {
                    .half = 4,
                    .fill = ui_st.fg.strong,
                    .stroke = { .color = ui_st.accent.fg, .width = editor_stroke_em },
                    .radius = 1.0f,
                },
            },
            .hover = {
                .halo = { .half = 6, .radius = 1.5f, .fill = ui_st.bg.canvas },
                .box = {
                    .half = 5,
                    .fill = ui_st.primary.bg,
                    .stroke = { .color = ui_st.fg.strong, .width = editor_stroke_em },
                    .radius = 1.0f,
                },
            },
        },
        .snap = {
            .vert = {
                .radius = 7.0,
                .inner_r = 5.0f,
                .fill = ui_st.primary.bg,
                .stroke = { .color = ui_st.bg.canvas, .width = editor_stroke_hairline },
            },
            .grid = {
                .radius = 3.0,
                .fill = ui_st.accent.fg,
                .stroke = { .color = ui_st.bg.canvas, .width = editor_stroke_hairline },
            },
            .close = {
                .radius = 8.0,
                .inner_r = 6.0f,
                .fill = ui_st.status.ok,
                .stroke = { .color = ui_st.bg.canvas, .width = editor_stroke_hairline },
            },
        },
    };
}

static void editor_style_init_area(struct editor_style *s)
{
    s->area = (typeof(s->area)) {
        .empty = {
            .idle = {
                .wash = rgba_alpha(ui_st.accent.fg, editor_wash_subtle),
                .line = {
                    .color = rgba_alpha(ui_st.accent.fg, editor_alpha_mid),
                    .width = editor_stroke_thin,
                },
            },
            .sel = {
                .wash = rgba_alpha(ui_st.accent.fg, editor_wash_base),
                .line = {
                    .color = ui_st.accent.fg,
                    .width = editor_stroke_em,
                },
            },
        },
        .preview = {
            .add   = ui_st.accent.fg,
            .sub   = ui_st.status.error,
            .isect = ui_st.status.warn,
            .wash_alpha = editor_wash_base,
            .outline_w = editor_stroke_em,
            .cursor = { .alpha = editor_alpha_strong, .dot_r = 2.0 },
            .close = { .alpha = editor_alpha_mid, .width = editor_stroke_base },
        },
        .pick = {
            .island = {
                .inc = {
                    .fill = rgba_alpha(ui_st.accent.fg, editor_wash_strong),
                    .edge = { .color = ui_st.accent.fg, .width = editor_stroke_em },
                },
                .exc = {
                    .fill = rgba_alpha(ui_st.fg.muted, editor_wash_base),
                    .edge = { .color = ui_st.fg.muted, .width = editor_stroke_thin },
                },
                .hover = { .color = ui_st.primary.border, .width = editor_stroke_heavy },
            },
            .ring = {
                .inc   = { .color = ui_st.accent.fg, .width = 3.0f },
                .exc   = { .color = rgba_alpha(ui_st.fg.muted, editor_alpha_mid), .width = 2.0f },
                .hover = { .color = ui_st.primary.border, .width = 5.0f },
            },
        },
    };
}

static void editor_style_init_overlay(struct editor_style *s)
{
    struct editor_pill_style pill_base = {
        .font = ui_st.font.mono_sm,
        .pad = make_dim(ui_gap_md, ui_gap_sm),
        .bg = ui_st.bg.panel,
        .fg = ui_st.fg.base,
        .border = { .color = ui_st.border.base, .width = editor_stroke_hairline },
        .radius = ui_radius_ctrl,
    };

    s->overlay.ruler = (typeof(s->overlay.ruler)) {
        .line = { .color = ui_st.accent.fg, .width = 2.0f },
        .end = {
            .radius = 4.0,
            .fill = ui_st.accent.fg,
            .stroke = { .color = ui_st.bg.canvas, .width = editor_stroke_base },
        },
        .pill = pill_base,
    };
    s->overlay.ruler.pill.border.color = ui_st.accent.border;
    s->overlay.ruler.pill.fg = ui_st.fg.strong;

    s->overlay.coords = (typeof(s->overlay.coords)) {
        .arm = 8,
        .cross = { .color = ui_st.fg.muted, .width = editor_stroke_hairline },
        .pill = pill_base,
    };

    s->overlay.highlight.pill = pill_base;
    s->overlay.highlight.pill.bg = ui_st.accent.bg;
    s->overlay.highlight.pill.border.color = ui_st.accent.border;
    s->overlay.highlight.pill.fg = ui_st.fg.strong;
}

static void editor_style_init_light(struct editor_style *s)
{
    s->light = (typeof(s->light)) {
        .tabs = ui_st.tabs,
        .marker = {
            .dot_r = 4.5,
            .ring = {
                .r = 9.0,
                .idle = { .color = ui_st.status.warn, .width = editor_stroke_base },
                .sel  = { .color = ui_st.accent.fg,   .width = editor_stroke_active },
            },
            .cross = {
                .arm = 6.0,
                .line = { .color = rgba_alpha(ui_st.fg.strong, editor_alpha_strong), .width = editor_stroke_thin },
            },
            .muted_alpha = editor_alpha_dim,
        },
        .stem = {
            .z_px_per_cell = 0.5,
            .tick_half_px = 4.0,
            .line = { .color = rgba_alpha(ui_st.status.warn, editor_alpha_strong), .width = editor_stroke_base },
            .tick = { .color = rgba_alpha(ui_st.fg.muted, editor_alpha_mid), .width = editor_stroke_hairline },
        },
        .bulb = {
            .idle = {
                .radius = 6.5,
                .inner_r = 2.2f,
                .fill = ui_st.bg.panel,
                .stroke = { .color = ui_st.status.warn, .width = editor_stroke_em },
            },
            .hover = {
                .radius = 7.5,
                .inner_r = 2.5f,
                .fill = ui_st.primary.bg,
                .stroke = { .color = ui_st.fg.strong, .width = editor_stroke_em },
            },
            .z_pill = {
                .font = ui_st.font.mono_sm,
                .pad = make_dim(ui_gap_sm, ui_gap_xs),
                .bg = ui_st.bg.panel,
                .fg = ui_st.fg.strong,
                .border = { .color = ui_st.status.warn, .width = editor_stroke_hairline },
                .radius = ui_radius_ctrl,
            },
        },
        .gizmo = {
            .radius = {
                .stroke = { .color = rgba_alpha(ui_st.status.warn, editor_alpha_mid), .width = editor_stroke_thin },
                .dash = { .len = 10.0f, .gap = 10.0f },
            },
            .core = {
                .stroke = { .color = rgba_alpha(ui_st.accent.fg, editor_alpha_dim), .width = editor_stroke_hairline },
                .dash = { .len = 8.0f, .gap = 8.0f },
            },
            .cone = {
                .fill = rgba_alpha(ui_st.status.warn, editor_wash_subtle),
                .outline = { .color = rgba_alpha(ui_st.status.warn, editor_alpha_mid), .width = editor_stroke_thin },
            },
            .idle = {
                .radius = 5.0,
                .inner_r = 1.6f,
                .fill = ui_st.bg.panel,
                .stroke = { .color = ui_st.accent.fg, .width = editor_stroke_em },
            },
            .hover = {
                .radius = 6.0,
                .inner_r = 2.0f,
                .fill = ui_st.primary.bg,
                .stroke = { .color = ui_st.fg.strong, .width = editor_stroke_em },
            },
        },
    };
    s->light.tabs.pad = make_dim(ui_gap_sm, ui_gap_sm);
}

static void editor_style_init_brush(struct editor_style *s)
{
    s->brush = (typeof(s->brush)) {
        .paint  = { .color = rgba_alpha(ui_st.accent.fg,    editor_alpha_strong), .width = editor_stroke_base },
        .erase  = { .color = rgba_alpha(ui_st.status.error, editor_alpha_strong), .width = editor_stroke_base },
        .smooth = { .color = rgba_alpha(ui_st.fg.muted,     editor_alpha_strong), .width = editor_stroke_base },
        .locked = { .color = rgba_alpha(ui_st.status.warn,  editor_alpha_strong), .width = editor_stroke_base },
        .center_dot = { .r = 2.0 },
        .inner = {
            .alpha = editor_alpha_dim,
            .width = editor_stroke_hairline,
            .dash = { .len = 4.0f, .gap = 4.0f },
        },
    };
}

static void editor_style_init_panel(struct editor_style *s)
{
    s->panel = (typeof(s->panel)) {
        .drawer = { .w = 250, .min_w = 200, .max_w = 420 },
        .palette = { .thumb_px = 22, .well_max_h = 148 },
        .prefab = {
            .size = make_dim(360, 186),
            .min = make_dim(280, 166),
            .lbl_w = 48,
        },
        .lbl_w = {
            .layer = 56,
            .area = 78,
            .brush = 68,
            .path = 56,
            .wall = 64,
            .portal = 64,
            .object = 78,
            .text = 70,
            .light = 82,
        },
        .area_ops_max_h = 128,
        .brush_masks_max_h = 120,
    };
}

static void editor_style_init(void)
{
    struct editor_style *s = &editor_st;
    *s = (struct editor_style) {0};

    editor_style_init_canvas(s);
    editor_style_init_curve(s);
    editor_style_init_area(s);
    editor_style_init_overlay(s);
    editor_style_init_light(s);
    editor_style_init_brush(s);
    editor_style_init_panel(s);
}
