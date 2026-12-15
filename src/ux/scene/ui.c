/* ui.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit ux_scene_default_w     = 260;
constexpr unit ux_scene_min_w         = 220;
constexpr unit ux_scene_max_w         = 460;
constexpr unit ux_scene_lbl_w         = 56;
constexpr unit ux_scene_levels_h      = 102;
constexpr unit ux_scene_tree_min_h    = 72;
constexpr uint64_t ux_scene_areas_id  = 1ULL;

constexpr uint64_t ux_scene_ckey_bg_scale = 0x53434E01ULL;
constexpr uint64_t ux_scene_ckey_bg_tint  = 0x53434E02ULL;
constexpr uint64_t ux_scene_ckey_lyr_h    = 0x53434E03ULL;

static const struct ui_dropdown_item ux_scene_slot_items[map_layer_slots + 1U] = {
    { .id = 1,  .text = "None" },
    { .id = 2,  .text = "[1]"  },
    { .id = 3,  .text = "[2]"  },
    { .id = 4,  .text = "[3]"  },
    { .id = 5,  .text = "[4]"  },
    { .id = 6,  .text = "[5]"  },
    { .id = 7,  .text = "[6]"  },
    { .id = 8,  .text = "[7]"  },
    { .id = 9,  .text = "[8]"  },
    { .id = 10, .text = "[9]"  },
    { .id = 11, .text = "[0]"  },
};

struct ux_scene
{
    uint32_t last_map_gen;
    uint32_t last_view_gen;
    bool self_commit;
    bool prev_foc_lvl_name;
    bool prev_foc_lyr_name;
    bool cap_bg_scale;
    bool cap_bg_tint;
    bool cap_lyr_h;
    struct strbuf filter_last;

    ui_node node_bg_tex;
    ui_node node_bg_trans;

    struct
    {
        struct ui_panel *panel;

        struct ui_label hdr_levels, lbl_lvl_name, lbl_bg, lbl_bg_scale, lbl_bg_tint;
        struct ui_button lvl_add, lvl_up, lvl_down, lvl_del;
        struct ui_list levels;
        struct ui_input lvl_name;
        struct ui_button lvl_bg_pick, lvl_bg_clear;
        struct ui_slider lvl_bg_scale;
        struct ui_color lvl_bg_tint;
        struct ui_checkbox lvl_blur_below;

        struct ui_sep sep_mid;

        struct ui_label hdr_layers, lbl_lyr_name, lbl_lyr_h, lbl_lyr_slot;
        struct ui_button lyr_add, lyr_up, lyr_down, lyr_del, prefs;
        struct ui_input filter;
        struct ui_tree tree;
        struct ui_input lyr_name;
        struct ui_slider lyr_h;
        struct ui_button lyr_inf;
        struct ui_dropdown lyr_slot;
        struct ui_checkbox lyr_vis, lyr_lock, lyr_print;
    } ui;
};


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void ux_scene_init_level_widgets(struct ux_scene *sc)
{
    sc->ui.hdr_levels   = ui_label(.text = "Levels", .variant = ui_label_header);
    sc->ui.lvl_add      = ui_button(.icon = icon_plus, .id = "scene_lvl_add", .tooltip = "Add level");
    sc->ui.lvl_up       = ui_button(.icon = icon_chevron_up, .id = "scene_lvl_up", .tooltip = "Move level up");
    sc->ui.lvl_down     = ui_button(.icon = icon_chevron_down, .id = "scene_lvl_down", .tooltip = "Move level down");
    sc->ui.lvl_del      = ui_button(.icon = icon_trash, .id = "scene_lvl_del", .tooltip = "Delete level");
    sc->ui.levels       = ui_list(.id = "scene_levels");
    sc->ui.lbl_lvl_name = ui_label(.text = "Name", .variant = ui_label_small);
    sc->ui.lvl_name     = ui_input(.placeholder = "Level name...", .max_len = map_name_max, .id = "scene_lvl_name");
    sc->ui.lbl_bg       = ui_label(.text = "Floor", .variant = ui_label_small);
    sc->ui.lvl_bg_pick  = ui_button(.text = "Pick Floor", .icon = icon_assets, .toggle = true, .id = "scene_lvl_bg_pick", .tooltip = "Pick floor texture in Assets");
    sc->ui.lvl_bg_clear = ui_button(.text = "Clear", .icon = icon_close, .id = "scene_lvl_bg_clear", .tooltip = "Clear floor texture");
    sc->ui.lbl_bg_scale = ui_label(.text = "Scale", .variant = ui_label_small);
    sc->ui.lvl_bg_scale = ui_slider(.value = 1.0, .min = 0.1, .max = 8.0, .step = 0.05, .precision = 2, .unit = "x", .id = "scene_lvl_bg_scale");
    sc->ui.lbl_bg_tint  = ui_label(.text = "Tint", .variant = ui_label_small);
    sc->ui.lvl_bg_tint  = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .id = "scene_lvl_bg_tint");
    sc->ui.lvl_blur_below = ui_checkbox(.text = "Show & blur level below", .id = "scene_lvl_blur_below");
}

static void ux_scene_init_layer_widgets(struct ux_scene *sc)
{
    sc->ui.sep_mid    = ui_sep();
    sc->ui.hdr_layers = ui_label(.text = "Layers", .variant = ui_label_header);
    sc->ui.lyr_add    = ui_button(.icon = icon_plus, .id = "scene_lyr_add", .tooltip = "Add layer");
    sc->ui.lyr_up     = ui_button(.icon = icon_chevron_up, .id = "scene_lyr_up", .tooltip = "Move layer up");
    sc->ui.lyr_down   = ui_button(.icon = icon_chevron_down, .id = "scene_lyr_down", .tooltip = "Move layer down");
    sc->ui.lyr_del    = ui_button(.icon = icon_trash, .id = "scene_lyr_del", .tooltip = "Delete layer");
    sc->ui.prefs      = ui_button(.icon = icon_settings, .id = "scene_prefs", .tooltip = "Default Layers & Preferences");
    sc->ui.filter     = ui_input(.placeholder = "Filter layers...", .id = "scene_filter", .tooltip = "Filter layers (Ctrl+F)");
    sc->ui.tree       = ui_tree(.id = "scene_tree");

    sc->ui.lbl_lyr_name = ui_label(.text = "Name", .variant = ui_label_small);
    sc->ui.lyr_name     = ui_input(.placeholder = "Layer name...", .max_len = map_name_max, .id = "scene_lyr_name");
    sc->ui.lbl_lyr_h    = ui_label(.text = "Height", .variant = ui_label_small);
    sc->ui.lyr_h        = ui_slider(.value = 0.0, .min = 0.0, .max = 10.0, .step = 0.5, .precision = 1, .id = "scene_lyr_h");
    sc->ui.lyr_inf      = ui_button(.text = "\xe2\x88\x9e", .toggle = true, .id = "scene_lyr_inf", .tooltip = "Infinite shadow height");
    sc->ui.lbl_lyr_slot = ui_label(.text = "Slot", .variant = ui_label_small);
    sc->ui.lyr_slot     = ui_dropdown(.items = ux_scene_slot_items, .len = array_len(ux_scene_slot_items), .id = "scene_lyr_slot");
    sc->ui.lyr_vis      = ui_checkbox(.text = "Visible", .id = "scene_lyr_vis");
    sc->ui.lyr_lock     = ui_checkbox(.text = "Locked", .id = "scene_lyr_lock");
    sc->ui.lyr_print    = ui_checkbox(.text = "Print", .id = "scene_lyr_print");
}

static void ux_scene_build_levels_layout(struct ux_scene *sc)
{
    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
        ui_item(&sc->ui.hdr_levels);
        ui_spacer();
        ui_item(&sc->ui.lvl_add);
        ui_item(&sc->ui.lvl_up);
        ui_item(&sc->ui.lvl_down);
        ui_item(&sc->ui.lvl_del);
    }
    ui_item(&sc->ui.levels, .w = ui_grow(1), .h = ui_px(ux_scene_levels_h));
    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_xs,
            .align = ui_align_center, .cols = { ui_px(ux_scene_lbl_w), ui_grow(1) }) {
        ui_item(&sc->ui.lbl_lvl_name);
        ui_item(&sc->ui.lvl_name, .w = ui_grow(1));
        ui_item(&sc->ui.lbl_bg);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&sc->ui.lvl_bg_pick, .w = ui_grow(1));
            ui_item(&sc->ui.lvl_bg_clear);
        }
    }
    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_xs,
            .align = ui_align_center, .cols = { ui_px(ux_scene_lbl_w), ui_grow(1) },
            .hidden = true, .handle = &sc->node_bg_tex) {
        ui_item(&sc->ui.lbl_bg_scale);
        ui_item(&sc->ui.lvl_bg_scale, .w = ui_grow(1));
        ui_item(&sc->ui.lbl_bg_tint);
        ui_item(&sc->ui.lvl_bg_tint, .w = ui_grow(1));
    }
    ui_row(.w = ui_grow(1), .align = ui_align_center, .handle = &sc->node_bg_trans) {
        ui_item(&sc->ui.lvl_blur_below);
    }
}

static void ux_scene_build_layers_layout(struct ux_scene *sc)
{
    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
        ui_item(&sc->ui.hdr_layers);
        ui_spacer();
        ui_item(&sc->ui.lyr_add);
        ui_item(&sc->ui.lyr_up);
        ui_item(&sc->ui.lyr_down);
        ui_item(&sc->ui.lyr_del);
        ui_item(&sc->ui.prefs);
    }
    ui_item(&sc->ui.filter, .w = ui_grow(1));
    ui_item(&sc->ui.tree, .w = ui_grow(1), .h = ui_len_clamp(ui_grow(1), ux_scene_tree_min_h, 0));

    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_xs,
            .align = ui_align_center, .cols = { ui_px(ux_scene_lbl_w), ui_grow(1) }) {
        ui_item(&sc->ui.lbl_lyr_name);
        ui_item(&sc->ui.lyr_name, .w = ui_grow(1));
        ui_item(&sc->ui.lbl_lyr_h);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&sc->ui.lyr_h, .w = ui_grow(1));
            ui_item(&sc->ui.lyr_inf);
        }
        ui_item(&sc->ui.lbl_lyr_slot);
        ui_item(&sc->ui.lyr_slot, .w = ui_grow(1));
    }
    ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
        ui_item(&sc->ui.lyr_vis);
        ui_item(&sc->ui.lyr_lock);
        ui_item(&sc->ui.lyr_print);
    }
}

static void ux_scene_build_layout(struct ux_scene *sc)
{
    ui_layout_build(sc->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1)) {
            ux_scene_build_levels_layout(sc);
            ui_item(&sc->ui.sep_mid, .w = ui_grow(1));
            ux_scene_build_layers_layout(sc);
        }
    }
}
