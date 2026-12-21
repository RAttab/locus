/* ui.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit panels_map_default_w = 288;
constexpr unit panels_map_min_w     = 244;
constexpr unit panels_map_max_w     = 420;
constexpr unit panels_map_lbl_w     = 76;

constexpr uint64_t panels_map_ckey_ppi     = 0x4D415001ULL;
constexpr uint64_t panels_map_ckey_scale   = 0x4D415002ULL;
constexpr uint64_t panels_map_ckey_cell_in = 0x4D415003ULL;
constexpr uint64_t panels_map_ckey_color   = 0x4D415004ULL;

static const struct ui_dropdown_item panels_map_line_items[map_grid_line_len] = {
    [map_grid_line_solid]     = { .id = map_grid_line_solid + 1U,     .text = "Solid"     },
    [map_grid_line_dashed]    = { .id = map_grid_line_dashed + 1U,    .text = "Dashed"    },
    [map_grid_line_crosshair] = { .id = map_grid_line_crosshair + 1U, .text = "Crosshair" },
    [map_grid_line_dots]      = { .id = map_grid_line_dots + 1U,      .text = "Dots"      },
};

static const struct ui_dropdown_item panels_map_snap_items[] = {
    { .id = map_snap_full,    .text = "1"   },
    { .id = map_snap_half,    .text = "1/2" },
    { .id = map_snap_quarter, .text = "1/4" },
};

struct panels_map
{
    bool save_preset_open;
    struct panels_grid_form grid_form;

    struct { ui_node save_preset, snap_sq, snap_hex; } node;

    struct
    {
        struct ui_panel *panel;
        struct ui_scroll scroll;

        struct ui_label summary;
        struct ui_input name;

        struct
        {
            struct ui_input name;
            struct ui_button open, save, cancel;
        } preset;

        struct
        {
            struct ui_input left, top, right, bottom;
            struct ui_label preview;
            struct ui_button apply, reset;
        } resize;

        struct
        {
            struct ui_dropdown line_style, snap_div;
            struct ui_checkbox visible;
            struct ui_color color;
            struct { struct ui_checkbox center, vertex, edge; } hex;
        } grid;
    } ui;
};


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void panels_map_init_widgets(struct panels_map *mp, struct ui_panel *panel)
{
    *mp = (struct panels_map) {
        .node = {
            .save_preset = ui_node_nil,
            .snap_sq = ui_node_nil,
            .snap_hex = ui_node_nil,
        },
        .ui = {
            .panel   = panel,
            .scroll  = ui_scroll_new(ui_scroll_vert),
            .name    = ui_input(.placeholder = "Map name...", .max_len = map_name_max, .id = "map_name"),
            .summary = ui_label(.str = ui_str_buf_new(80), .variant = ui_label_mono_sm, .id = "map_summary"),
            .preset = {
                .open   = ui_button(.text = "Save as Preset", .icon = icon_plus, .variant = ui_btn_ghost, .id = "map_save_preset", .tooltip = "Save current dimensions and grid as a user preset"),
                .name   = ui_input(.placeholder = "Preset name...", .max_len = map_name_max, .id = "map_preset_name"),
                .save   = ui_button(.text = "Save", .variant = ui_btn_primary, .id = "map_preset_save"),
                .cancel = ui_button(.icon = icon_close, .variant = ui_btn_ghost, .id = "map_preset_cancel", .tooltip = "Cancel"),
            },
            .resize = {
                .left    = ui_input(.value = "0", .mono = true, .max_len = 8, .id = "map_d_left"),
                .top     = ui_input(.value = "0", .mono = true, .max_len = 8, .id = "map_d_top"),
                .right   = ui_input(.value = "0", .mono = true, .max_len = 8, .id = "map_d_right"),
                .bottom  = ui_input(.value = "0", .mono = true, .max_len = 8, .id = "map_d_bottom"),
                .preview = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_mono_sm, .id = "map_resize_preview"),
                .apply   = ui_button(.text = "Apply", .variant = ui_btn_primary, .id = "map_resize_apply"),
                .reset   = ui_button(.text = "Reset", .id = "map_resize_reset"),
            },
            .grid = {
                .line_style = ui_dropdown(.items = panels_map_line_items, .len = array_len(panels_map_line_items), .id = "map_line_style"),
                .visible    = ui_checkbox(.text = "Show Grid", .id = "map_grid_visible"),
                .color      = ui_color(.alpha = true, .show_hex = true, .id = "map_grid_color"),
                .snap_div   = ui_dropdown(.items = panels_map_snap_items, .len = array_len(panels_map_snap_items), .id = "map_snap_div"),
                .hex = {
                    .center = ui_checkbox(.text = "Center", .id = "map_hex_center"),
                    .vertex = ui_checkbox(.text = "Vertex", .id = "map_hex_vertex"),
                    .edge   = ui_checkbox(.text = "Edge", .id = "map_hex_edge"),
                },
            },
        },
    };

    panels_grid_form_init(&mp->grid_form, (struct panels_grid_form_opts) {
        .has_sizing = false,
        .live_edit = true,
        .unit_w = 72,
    });
}

static void panels_map_build_resize_section(struct panels_map *mp)
{
    ui_header("Expand / Crop");
    ui_form(panels_map_lbl_w) {
        ui_field("Left",   &mp->ui.resize.left);
        ui_field("Top",    &mp->ui.resize.top);
        ui_field("Right",  &mp->ui.resize.right);
        ui_field("Bottom", &mp->ui.resize.bottom);
    }
    ui_item(&mp->ui.resize.preview, .w = ui_grow(1));
    ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
        ui_item(&mp->ui.resize.apply, .w = ui_grow(1));
        ui_item(&mp->ui.resize.reset, .w = ui_grow(1));
    }
}

static void panels_map_build_grid_section(struct panels_map *mp)
{
    ui_header("Grid & Scale");
    ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .id_prefix = "map_") {
        panels_grid_form_build(&mp->grid_form, &mp->ui.panel->layout, panels_map_lbl_w);
    }

    ui_rule();
    ui_header("Display & Snap");
    ui_form(panels_map_lbl_w) {
        ui_field("Line Style", &mp->ui.grid.line_style);
        ui_field("Grid Color", &mp->ui.grid.color);
    }
    ui_item(&mp->ui.grid.visible);

    ui_form(panels_map_lbl_w, .handle = &mp->node.snap_sq) {
        ui_field("Snap Div", &mp->ui.grid.snap_div);
    }
    ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true,
           .handle = &mp->node.snap_hex) {
        ui_text("Hex Snap", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
            ui_item(&mp->ui.grid.hex.center);
            ui_item(&mp->ui.grid.hex.vertex);
            ui_item(&mp->ui.grid.hex.edge);
        }
    }
}

static void panels_map_build_layout(struct panels_map *mp)
{
    ui_layout_build(mp->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1), .scroll = &mp->ui.scroll) {
            ui_header("Map");
            ui_form(panels_map_lbl_w) {
                ui_field("Name", &mp->ui.name);
            }
            ui_item(&mp->ui.summary, .w = ui_grow(1));
            ui_item(&mp->ui.preset.open, .w = ui_grow(1));
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center,
                   .hidden = true, .handle = &mp->node.save_preset) {
                ui_item(&mp->ui.preset.name, .w = ui_grow(1));
                ui_item(&mp->ui.preset.save);
                ui_item(&mp->ui.preset.cancel, .w = ui_px(ui_ctrl_h));
            }
            ui_rule();
            panels_map_build_resize_section(mp);
            ui_rule();
            panels_map_build_grid_section(mp);
        }
    }
}
