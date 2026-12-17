/* ui.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit ux_map_default_w = 288;
constexpr unit ux_map_min_w     = 244;
constexpr unit ux_map_max_w     = 420;
constexpr unit ux_map_lbl_w     = 76;

constexpr uint64_t ux_map_ckey_ppi     = 0x4D415001ULL;
constexpr uint64_t ux_map_ckey_scale   = 0x4D415002ULL;
constexpr uint64_t ux_map_ckey_cell_in = 0x4D415003ULL;
constexpr uint64_t ux_map_ckey_color   = 0x4D415004ULL;

static const struct ux_grid_form_ids ux_map_form_ids = {
    .kind         = "map_grid_kind",
    .cell_scale   = "map_cell_scale",
    .unit         = "map_unit",
    .cell_in_1    = "map_cell_in_1",
    .cell_in_half = "map_cell_in_half",
    .cell_in      = "map_cell_in",
    .ppi_150      = "map_ppi_150",
    .ppi_300      = "map_ppi_300",
    .ppi          = "map_ppi",
};

static const struct ui_dropdown_item ux_map_line_items[map_grid_line_len] = {
    [map_grid_line_solid]     = { .id = map_grid_line_solid + 1U,     .text = "Solid"     },
    [map_grid_line_dashed]    = { .id = map_grid_line_dashed + 1U,    .text = "Dashed"    },
    [map_grid_line_crosshair] = { .id = map_grid_line_crosshair + 1U, .text = "Crosshair" },
    [map_grid_line_dots]      = { .id = map_grid_line_dots + 1U,      .text = "Dots"      },
};

static const struct ui_dropdown_item ux_map_snap_items[] = {
    { .id = map_snap_full,    .text = "1"   },
    { .id = map_snap_half,    .text = "1/2" },
    { .id = map_snap_quarter, .text = "1/4" },
};

struct ux_map
{
    uint32_t last_map_gen;
    bool self_commit;
    bool was_capturing;
    bool prev_foc_name;
    bool save_preset_open;

    struct ux_grid_form grid_form;

    ui_node node_save_preset;
    ui_node node_snap_sq;
    ui_node node_snap_hex;

    struct
    {
        struct ui_panel *panel;
        struct ui_scroll scroll;

        struct ui_label hdr_map, lbl_name, summary;
        struct ui_input name, preset_name;
        struct ui_button save_preset, preset_save, preset_cancel;
        struct ui_sep sep_resize;

        struct ui_label hdr_resize, lbl_left, lbl_top, lbl_right, lbl_bottom, resize_preview;
        struct ui_input d_left, d_top, d_right, d_bottom;
        struct ui_button resize_apply, resize_reset;
        struct ui_sep sep_grid;

        struct ui_label hdr_grid;
        struct ui_sep sep_display;
        struct ui_label hdr_display;
        struct ui_label lbl_line, lbl_color, lbl_snap_sq, lbl_snap_hex;
        struct ui_dropdown line_style, snap_div;
        struct ui_checkbox grid_visible, hex_center, hex_vertex, hex_edge;
        struct ui_color grid_color;
    } ui;
};


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void ux_map_init_widgets(struct ux_map *mp, struct ui_panel *panel)
{
    *mp = (struct ux_map) {
        .node_save_preset = ui_node_nil,
        .node_snap_sq = ui_node_nil,
        .node_snap_hex = ui_node_nil,
        .ui = {
            .panel          = panel,
            .scroll         = ui_scroll_new(ui_scroll_vert),
            .hdr_map        = ui_label(.text = "Map", .variant = ui_label_header),
            .lbl_name       = ui_label(.text = "Name", .variant = ui_label_small),
            .name           = ui_input(.placeholder = "Map name...", .max_len = map_name_max, .id = "map_name"),
            .summary        = ui_label(.str = ui_str_buf_new(80), .variant = ui_label_mono_sm, .id = "map_summary"),
            .save_preset    = ui_button(.text = "Save as Preset", .icon = icon_plus, .variant = ui_btn_ghost, .id = "map_save_preset", .tooltip = "Save current dimensions and grid as a user preset"),
            .preset_name    = ui_input(.placeholder = "Preset name...", .max_len = map_name_max, .id = "map_preset_name"),
            .preset_save    = ui_button(.text = "Save", .variant = ui_btn_primary, .id = "map_preset_save"),
            .preset_cancel  = ui_button(.icon = icon_close, .variant = ui_btn_ghost, .id = "map_preset_cancel", .tooltip = "Cancel"),
            .sep_resize     = ui_sep_section(),
            .hdr_resize     = ui_label(.text = "Expand / Crop", .variant = ui_label_header),
            .lbl_left       = ui_label(.text = "Left", .variant = ui_label_small),
            .lbl_top        = ui_label(.text = "Top", .variant = ui_label_small),
            .lbl_right      = ui_label(.text = "Right", .variant = ui_label_small),
            .lbl_bottom     = ui_label(.text = "Bottom", .variant = ui_label_small),
            .d_left         = ui_input(.value = "0", .mono = true, .max_len = 8, .id = "map_d_left"),
            .d_top          = ui_input(.value = "0", .mono = true, .max_len = 8, .id = "map_d_top"),
            .d_right        = ui_input(.value = "0", .mono = true, .max_len = 8, .id = "map_d_right"),
            .d_bottom       = ui_input(.value = "0", .mono = true, .max_len = 8, .id = "map_d_bottom"),
            .resize_preview = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_mono_sm, .id = "map_resize_preview"),
            .resize_apply   = ui_button(.text = "Apply", .variant = ui_btn_primary, .id = "map_resize_apply"),
            .resize_reset   = ui_button(.text = "Reset", .id = "map_resize_reset"),
            .sep_grid       = ui_sep_section(),
            .hdr_grid       = ui_label(.text = "Grid & Scale", .variant = ui_label_header),
            .sep_display    = ui_sep_section(),
            .hdr_display    = ui_label(.text = "Display & Snap", .variant = ui_label_header),
            .lbl_line       = ui_label(.text = "Line Style", .variant = ui_label_small),
            .lbl_color      = ui_label(.text = "Grid Color", .variant = ui_label_small),
            .lbl_snap_sq    = ui_label(.text = "Snap Div", .variant = ui_label_small),
            .lbl_snap_hex   = ui_label(.text = "Hex Snap", .variant = ui_label_small),
            .line_style     = ui_dropdown(.items = ux_map_line_items, .len = array_len(ux_map_line_items), .id = "map_line_style"),
            .grid_visible   = ui_checkbox(.text = "Show Grid", .id = "map_grid_visible"),
            .grid_color     = ui_color(.alpha = true, .show_hex = true, .id = "map_grid_color"),
            .snap_div       = ui_dropdown(.items = ux_map_snap_items, .len = array_len(ux_map_snap_items), .id = "map_snap_div"),
            .hex_center     = ui_checkbox(.text = "Center", .id = "map_hex_center"),
            .hex_vertex     = ui_checkbox(.text = "Vertex", .id = "map_hex_vertex"),
            .hex_edge       = ui_checkbox(.text = "Edge", .id = "map_hex_edge"),
        },
    };

    ux_grid_form_init(&mp->grid_form, &ux_map_form_ids, (struct ux_grid_form_opts) {
        .has_sizing = false,
        .live_edit = true,
        .unit_w = 72,
    });
}

static void ux_map_build_resize_section(struct ux_map *mp)
{
    ui_item(&mp->ui.hdr_resize);
    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
            .align = ui_align_center, .cols = { ui_px(ux_map_lbl_w), ui_grow(1) }) {
        ui_item(&mp->ui.lbl_left);   ui_item(&mp->ui.d_left,   .w = ui_grow(1));
        ui_item(&mp->ui.lbl_top);    ui_item(&mp->ui.d_top,    .w = ui_grow(1));
        ui_item(&mp->ui.lbl_right);  ui_item(&mp->ui.d_right,  .w = ui_grow(1));
        ui_item(&mp->ui.lbl_bottom); ui_item(&mp->ui.d_bottom, .w = ui_grow(1));
    }
    ui_item(&mp->ui.resize_preview, .w = ui_grow(1));
    ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
        ui_item(&mp->ui.resize_apply, .w = ui_grow(1));
        ui_item(&mp->ui.resize_reset, .w = ui_grow(1));
    }
}

static void ux_map_build_grid_section(struct ux_map *mp)
{
    ui_item(&mp->ui.hdr_grid);
    ux_grid_form_build(&mp->grid_form, &mp->ui.panel->layout, ux_map_lbl_w);

    ui_item(&mp->ui.sep_display, .w = ui_grow(1));
    ui_item(&mp->ui.hdr_display);
    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
            .align = ui_align_center, .cols = { ui_px(ux_map_lbl_w), ui_grow(1) }) {
        ui_item(&mp->ui.lbl_line);
        ui_item(&mp->ui.line_style, .w = ui_grow(1));
        ui_item(&mp->ui.lbl_color);
        ui_item(&mp->ui.grid_color, .w = ui_grow(1));
    }
    ui_item(&mp->ui.grid_visible);

    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center,
            .cols = { ui_px(ux_map_lbl_w), ui_grow(1) },
            .handle = &mp->node_snap_sq) {
        ui_item(&mp->ui.lbl_snap_sq);
        ui_item(&mp->ui.snap_div, .w = ui_grow(1));
    }
    ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true,
           .handle = &mp->node_snap_hex) {
        ui_item(&mp->ui.lbl_snap_hex);
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
            ui_item(&mp->ui.hex_center);
            ui_item(&mp->ui.hex_vertex);
            ui_item(&mp->ui.hex_edge);
        }
    }
}

static void ux_map_build_layout(struct ux_map *mp)
{
    ui_layout_build(mp->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1), .scroll = &mp->ui.scroll) {
            ui_item(&mp->ui.hdr_map);
            ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center,
                    .cols = { ui_px(ux_map_lbl_w), ui_grow(1) }) {
                ui_item(&mp->ui.lbl_name);
                ui_item(&mp->ui.name, .w = ui_grow(1));
            }
            ui_item(&mp->ui.summary, .w = ui_grow(1));
            ui_item(&mp->ui.save_preset, .w = ui_grow(1));
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center,
                   .hidden = true, .handle = &mp->node_save_preset) {
                ui_item(&mp->ui.preset_name, .w = ui_grow(1));
                ui_item(&mp->ui.preset_save);
                ui_item(&mp->ui.preset_cancel, .w = ui_px(ui_ctrl_h));
            }
            ui_item(&mp->ui.sep_resize, .w = ui_grow(1));
            ux_map_build_resize_section(mp);
            ui_item(&mp->ui.sep_grid, .w = ui_grow(1));
            ux_map_build_grid_section(mp);
        }
    }
}
