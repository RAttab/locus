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
    bool was_capturing;
    map_id foc_lvl_id;
    map_id foc_lyr_id;
    map_id last_lvl_id;
    map_id last_lyr_id;
    struct strbuf filter_last;

    ui_node node_bg_tex;
    ui_node node_bg_trans;

    struct
    {
        struct ui_panel *panel;

        struct
        {
            struct ui_label hdr, lbl_name, lbl_bg, lbl_scale, lbl_tint;
            struct ui_button add, up, down, del, bg_clear;
            struct ui_list list;
            struct ui_input name;
            struct ux_asset_slot bg_pick;
            struct ui_slider bg_scale;
            struct ui_color bg_tint;
            struct ui_checkbox blur_below;
        } lvl;

        struct ui_sep sep_mid;

        struct
        {
            struct ui_label hdr, lbl_name, lbl_h, lbl_slot;
            struct ui_button add, up, down, del, prefs, inf;
            struct ui_input filter, name;
            struct ui_tree tree;
            struct ui_slider h;
            struct ui_dropdown slot;
            struct ui_checkbox vis, lock, print;
        } lyr;
    } ui;
};


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void ux_scene_init_level_widgets(struct ux_scene *sc)
{
    auto ui = &sc->ui.lvl;
    ui->hdr        = ui_label(.text = "Levels", .variant = ui_label_header);
    ui->add        = ui_button(.icon = icon_plus, .id = "scene_lvl_add", .tooltip = "Add level");
    ui->up         = ui_button(.icon = icon_chevron_up, .id = "scene_lvl_up", .tooltip = "Move level up");
    ui->down       = ui_button(.icon = icon_chevron_down, .id = "scene_lvl_down", .tooltip = "Move level down");
    ui->del        = ui_button(.icon = icon_trash, .id = "scene_lvl_del", .tooltip = "Delete level");
    ui->list       = ui_list(.id = "scene_levels");
    ui->lbl_name   = ui_label(.text = "Name", .variant = ui_label_small);
    ui->name       = ui_input(.placeholder = "Level name...", .max_len = map_name_max, .id = "scene_lvl_name");
    ui->lbl_bg     = ui_label(.text = "Floor", .variant = ui_label_small);
    ui->bg_pick    = ux_asset_slot(
            .kind = asset_kind_floor, .empty_checker = true,
            .id = "scene_lvl_bg_pick", .tooltip = "Click to audition floor textures in Assets");
    ui->bg_clear   = ui_button(.icon = icon_close, .id = "scene_lvl_bg_clear", .tooltip = "Clear floor texture");
    ui->lbl_scale  = ui_label(.text = "Scale", .variant = ui_label_small);
    ui->bg_scale   = ui_slider(.value = 1.0, .min = 0.1, .max = 8.0, .step = 0.05, .precision = 2, .unit = "x", .id = "scene_lvl_bg_scale");
    ui->lbl_tint   = ui_label(.text = "Tint", .variant = ui_label_small);
    ui->bg_tint    = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .id = "scene_lvl_bg_tint");
    ui->blur_below = ui_checkbox(.text = "Show & blur level below", .id = "scene_lvl_blur_below");
}

static void ux_scene_init_layer_widgets(struct ux_scene *sc)
{
    auto ui = &sc->ui.lyr;
    sc->ui.sep_mid = ui_sep_section();
    ui->hdr      = ui_label(.text = "Layers", .variant = ui_label_header);
    ui->add      = ui_button(.icon = icon_plus, .id = "scene_lyr_add", .tooltip = "Add layer");
    ui->up       = ui_button(.icon = icon_chevron_up, .id = "scene_lyr_up", .tooltip = "Move layer up");
    ui->down     = ui_button(.icon = icon_chevron_down, .id = "scene_lyr_down", .tooltip = "Move layer down");
    ui->del      = ui_button(.icon = icon_trash, .id = "scene_lyr_del", .tooltip = "Delete layer");
    ui->prefs    = ui_button(.icon = icon_settings, .id = "scene_prefs", .tooltip = "Default Layers & Preferences");
    ui->filter   = ui_input(.placeholder = "Filter layers...", .id = "scene_filter", .tooltip = "Filter layers (Ctrl+F)");
    ui->tree     = ui_tree(.id = "scene_tree");

    ui->lbl_name = ui_label(.text = "Name", .variant = ui_label_small);
    ui->name     = ui_input(.placeholder = "Layer name...", .max_len = map_name_max, .id = "scene_lyr_name");
    ui->lbl_h    = ui_label(.text = "Height", .variant = ui_label_small);
    ui->h        = ui_slider(.value = 0.0, .min = 0.0, .max = 10.0, .step = 0.5, .precision = 1, .id = "scene_lyr_h");
    ui->inf      = ui_button(.text = "\xe2\x88\x9e", .toggle = true, .id = "scene_lyr_inf", .tooltip = "Infinite shadow height");
    ui->lbl_slot = ui_label(.text = "Slot", .variant = ui_label_small);
    ui->slot     = ui_dropdown(.items = ux_scene_slot_items, .len = array_len(ux_scene_slot_items), .id = "scene_lyr_slot");
    ui->vis      = ui_checkbox(.text = "Visible", .id = "scene_lyr_vis");
    ui->lock     = ui_checkbox(.text = "Locked", .id = "scene_lyr_lock");
    ui->print    = ui_checkbox(.text = "Print", .id = "scene_lyr_print");
}

static void ux_scene_build_levels_layout(struct ux_scene *sc)
{
    auto ui = &sc->ui.lvl;
    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
        ui_item(&ui->hdr);
        ui_spacer();
        ui_item(&ui->add);
        ui_item(&ui->up);
        ui_item(&ui->down);
        ui_item(&ui->del);
    }
    ui_item(&ui->list, .w = ui_grow(1), .h = ui_px(ux_scene_levels_h));
    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_xs,
            .align = ui_align_center, .cols = { ui_px(ux_scene_lbl_w), ui_grow(1) }) {
        ui_item(&ui->lbl_name);
        ui_item(&ui->name, .w = ui_grow(1));
        ui_item(&ui->lbl_bg);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&ui->bg_pick, .w = ui_grow(1));
            ui_item(&ui->bg_clear, .w = ui_px(ui_ctrl_h), .h = ui_px(ux_asset_slot_h));
        }
    }
    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_xs,
            .align = ui_align_center, .cols = { ui_px(ux_scene_lbl_w), ui_grow(1) },
            .hidden = true, .handle = &sc->node_bg_tex) {
        ui_item(&ui->lbl_scale);
        ui_item(&ui->bg_scale, .w = ui_grow(1));
        ui_item(&ui->lbl_tint);
        ui_item(&ui->bg_tint, .w = ui_grow(1));
    }
    ui_row(.w = ui_grow(1), .align = ui_align_center, .handle = &sc->node_bg_trans) {
        ui_item(&ui->blur_below);
    }
}

static void ux_scene_build_layers_layout(struct ux_scene *sc)
{
    auto ui = &sc->ui.lyr;
    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
        ui_item(&ui->hdr);
        ui_spacer();
        ui_item(&ui->add);
        ui_item(&ui->up);
        ui_item(&ui->down);
        ui_item(&ui->del);
        ui_item(&ui->prefs);
    }
    ui_item(&ui->filter, .w = ui_grow(1));
    ui_item(&ui->tree, .w = ui_grow(1), .h = ui_len_clamp(ui_grow(1), ux_scene_tree_min_h, 0));

    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_xs,
            .align = ui_align_center, .cols = { ui_px(ux_scene_lbl_w), ui_grow(1) }) {
        ui_item(&ui->lbl_name);
        ui_item(&ui->name, .w = ui_grow(1));
        ui_item(&ui->lbl_h);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&ui->h, .w = ui_grow(1));
            ui_item(&ui->inf);
        }
        ui_item(&ui->lbl_slot);
        ui_item(&ui->slot, .w = ui_grow(1));
    }
    ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
        ui_item(&ui->vis);
        ui_item(&ui->lock);
        ui_item(&ui->print);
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
