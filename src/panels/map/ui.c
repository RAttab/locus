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
constexpr uint64_t panels_map_pal_custom_id = 1U;
constexpr uint64_t panels_map_pal_user_base = 1000U;
constexpr uint64_t panels_map_pal_builtin_base = 100U;

enum panels_map_ckey : uint64_t
{
    panels_map_ckey_ppi = hist_ckey(session_ckey_ns_map, 1),
    panels_map_ckey_scale,
    panels_map_ckey_cell_in,
    panels_map_ckey_color,
};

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
    struct panels_grid_form grid_form;

    struct { ui_node snap_sq, snap_hex; } node;

    struct
    {
        struct ui_panel *panel;
        struct ui_scroll scroll;

        struct ui_label summary;
        struct ui_input name;
        struct ui_checkbox portable;

        struct
        {
            struct ui_section grid, display, resize, palette;
        } sec;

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
        struct
        {
            struct ui_dropdown preset;
            struct panels_palette_grid grid;
            struct ui_color color;
            struct ui_button add, del, pull, manage;
        } palette;
    } ui;
    size_t palette_ix;
};


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void panels_map_init_widgets(struct panels_map *mp, struct ui_panel *panel)
{
    *mp = (struct panels_map) {
        .node = {
            .snap_sq = ui_node_nil,
            .snap_hex = ui_node_nil,
        },
        .ui = {
            .panel    = panel,
            .scroll   = ui_scroll_new(ui_scroll_vert),
            .name     = ui_input(.placeholder = "Map name...", .max_len = map_name_max, .id = "map_name"),
            .summary  = ui_label(.str = ui_str_buf_new(80), .variant = ui_label_mono_sm, .id = "map_summary"),
            .portable = ui_checkbox(.text = "Embed assets (portable)", .id = "map_portable"),
            .sec = {
                .grid    = ui_section_w(.text = "Grid & Scale",  .open = true,  .id = "map_sec_grid"),
                .display = ui_section_w(.text = "Display & Snap", .open = true, .id = "map_sec_display"),
                .resize  = ui_section_w(.text = "Expand / Crop", .open = false, .id = "map_sec_resize"),
                .palette = ui_section_w(.text = "Color Palette", .open = true,  .id = "map_sec_palette"),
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
                .color      = ui_color(.alpha = true, .show_hex = true, .palette = ui_color_palette_generic, .id = "map_grid_color"),
                .snap_div   = ui_dropdown(.items = panels_map_snap_items, .len = array_len(panels_map_snap_items), .id = "map_snap_div"),
                .hex = {
                    .center = ui_checkbox(.text = "Center", .id = "map_hex_center"),
                    .vertex = ui_checkbox(.text = "Vertex", .id = "map_hex_vertex"),
                    .edge   = ui_checkbox(.text = "Edge", .id = "map_hex_edge"),
                },
            },
            .palette = {
                .preset = ui_dropdown(.id = "map_palette_preset"),
                .grid   = panels_palette_grid_new(22, "map_palette_grid"),
                .color  = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .palette = ui_color_palette_none, .id = "map_palette_color"),
                .add    = ui_button(.icon = icon_plus, .variant = ui_btn_ghost, .id = "map_palette_add", .tooltip = "Add color to map palette"),
                .del    = ui_button(.icon = icon_trash, .variant = ui_btn_ghost, .id = "map_palette_del", .tooltip = "Remove selected swatch"),
                .pull   = ui_button(.text = "Pull Used", .icon = icon_palette, .id = "map_palette_pull", .tooltip = "Append colors currently used on this map"),
                .manage = ui_button(.icon = icon_settings, .variant = ui_btn_ghost, .id = "map_palette_manage", .tooltip = "Manage color palette presets"),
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
    ui_section(&mp->ui.sec.resize, .gap = ui_gap_sm,
            .help = "Adds or removes grid cells along each edge (positive expands, negative crops).")
    {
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
}

static void panels_map_build_grid_section(struct panels_map *mp)
{
    ui_section(&mp->ui.sec.grid, .gap = ui_gap_sm) {
        ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .id_prefix = "map_") {
            panels_grid_form_build(&mp->grid_form, &mp->ui.panel->layout, panels_map_lbl_w);
        }
    }

    ui_rule();
    ui_section(&mp->ui.sec.display, .gap = ui_gap_sm) {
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
}

static void panels_map_build_palette_section(struct panels_map *mp)
{
    ui_section(&mp->ui.sec.palette, .gap = ui_gap_sm,
            .help = "Quick-pick swatches saved with this map. Switching presets changes the swatch set without altering existing entity colors.")
    {
        ui_form(panels_map_lbl_w) {
            ui_text("Preset", .variant = ui_label_small);
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&mp->ui.palette.preset, .w = ui_grow(1));
                ui_item(&mp->ui.palette.manage, .w = ui_px(ui_ctrl_h));
            }
        }
        ui_item(&mp->ui.palette.grid);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&mp->ui.palette.color, .w = ui_grow(1));
            ui_item(&mp->ui.palette.add, .w = ui_px(ui_ctrl_h));
            ui_item(&mp->ui.palette.del, .w = ui_px(ui_ctrl_h));
        }
        ui_item(&mp->ui.palette.pull, .w = ui_grow(1));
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
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&mp->ui.portable);
                ui_spacer();
                ui_help("Embeds referenced textures and objects into this .locus file on save (preserved when reopened).");
            }
            ui_rule();
            panels_map_build_grid_section(mp);
            ui_rule();
            panels_map_build_resize_section(mp);
            ui_rule();
            panels_map_build_palette_section(mp);
        }
    }
}
