/* ui.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit panels_scene_default_w     = 260;
constexpr unit panels_scene_min_w         = 220;
constexpr unit panels_scene_max_w         = 460;
constexpr unit panels_scene_lbl_w         = 56;
constexpr unit panels_scene_levels_h      = 102;
constexpr unit panels_scene_missing_max_h = 102;
constexpr unit panels_scene_tree_min_h    = 72;

enum panels_scene_ckey : uint64_t
{
    panels_scene_ckey_bg_scale = hist_ckey(session_ckey_ns_scene, 1),
    panels_scene_ckey_bg_tint,
    panels_scene_ckey_layer_h,
};

static const struct ui_dropdown_item panels_scene_slot_items[map_layer_slots + 1U] = {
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

struct panels_scene
{
    const struct map *last_map;
    struct { map_id lvl, lyr; } last, foc;
    struct strbuf filter_last;
    struct
    {
        session_missing_asset_arr items;
        ui_node wrap, list_node;
    } missing;
    struct { ui_node tex, trans; } bg_node;

    struct
    {
        struct ui_panel *panel;

        struct
        {
            struct ui_section sec;
            struct ui_label summary;
            struct ui_list list;
        } missing;

        struct
        {
            struct ui_button add, up, down, del;
            struct ui_list list;
            struct ui_input name;
            struct
            {
                struct chrome_asset_slot pick;
                struct ui_button clear;
                struct ui_slider scale;
                struct ui_color tint;
                struct ui_checkbox blur_below;
            } bg;
        } lvl;

        struct
        {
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

static void panels_scene_init_missing_widgets(struct panels_scene *sc)
{
    auto ui = &sc->ui.missing;
    ui->sec = ui_section_w(.text = "Missing Assets", .open = true, .id = "scene_missing_sec");
    ui->summary = ui_label(
            .str = ui_str_nil(), .icon = icon_warn,
            .variant = ui_label_warn, .id = "scene_missing_summary");
    ui->list = ui_list(
            .id = "scene_missing_list",
            .tooltip = "Click to select affected entities");
}

static void panels_scene_init_level_widgets(struct panels_scene *sc)
{
    auto ui = &sc->ui.lvl;
    ui->add           = ui_button(.icon = icon_plus, .id = "scene_lvl_add", .tooltip = "Add level");
    ui->up            = ui_button(.icon = icon_chevron_up, .id = "scene_lvl_up", .tooltip = "Move level up");
    ui->down          = ui_button(.icon = icon_chevron_down, .id = "scene_lvl_down", .tooltip = "Move level down");
    ui->del           = ui_button(.icon = icon_trash, .id = "scene_lvl_del", .tooltip = "Delete level");
    ui->list          = ui_list(.draggable = true, .id = "scene_levels");
    ui->name          = ui_input(.placeholder = "Level name...", .max_len = map_name_max, .id = "scene_lvl_name");
    ui->bg.pick       = chrome_asset_slot(
            .kind = asset_kind_floor, .empty_checker = true,
            .id = "scene_lvl_bg_pick", .tooltip = "Click to audition floor textures in Assets");
    ui->bg.clear      = ui_button(.icon = icon_close, .id = "scene_lvl_bg_clear", .tooltip = "Clear floor texture");
    ui->bg.scale      = ui_slider(.value = 1.0, .min = 0.1, .max = 8.0, .step = 0.05, .precision = 2, .log = true, .unit = "x", .id = "scene_lvl_bg_scale");
    ui->bg.tint       = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .palette = ui_color_palette_generic, .id = "scene_lvl_bg_tint");
    ui->bg.blur_below = ui_checkbox(.text = "Show & blur level below", .id = "scene_lvl_blur_below");
}

static void panels_scene_init_layer_widgets(struct panels_scene *sc)
{
    auto ui = &sc->ui.lyr;
    ui->add    = ui_button(.icon = icon_plus, .id = "scene_lyr_add", .tooltip = "Add layer");
    ui->up     = ui_button(.icon = icon_chevron_up, .id = "scene_lyr_up", .tooltip = "Move layer up");
    ui->down   = ui_button(.icon = icon_chevron_down, .id = "scene_lyr_down", .tooltip = "Move layer down");
    ui->del    = ui_button(.icon = icon_trash, .id = "scene_lyr_del", .tooltip = "Delete layer");
    ui->prefs  = ui_button(.icon = icon_settings, .id = "scene_prefs", .tooltip = "Default Layers & Preferences");
    ui->filter = ui_input(.placeholder = "Filter layers...", .id = "scene_filter", .tooltip = "Filter layers (Ctrl+F)");
    ui->tree   = ui_tree(.draggable = true, .id = "scene_tree");

    ui->name   = ui_input(.placeholder = "Layer name...", .max_len = map_name_max, .id = "scene_lyr_name");
    ui->h      = ui_slider(.value = 0.0, .min = 0.0, .max = 10.0, .step = 0.5, .precision = 1, .id = "scene_lyr_h");
    ui->inf    = ui_button(.text = "\xe2\x88\x9e", .toggle = true, .id = "scene_lyr_inf", .tooltip = "Infinite shadow height");
    ui->slot   = ui_dropdown(.items = panels_scene_slot_items, .len = array_len(panels_scene_slot_items), .id = "scene_lyr_slot");
    ui->vis    = ui_checkbox(.text = "Visible", .id = "scene_lyr_vis");
    ui->lock   = ui_checkbox(.text = "Locked", .id = "scene_lyr_lock");
    ui->print  = ui_checkbox(.text = "Print", .id = "scene_lyr_print");
}

static void panels_scene_build_missing_layout(struct panels_scene *sc)
{
    auto ui = &sc->ui.missing;
    ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true, .handle = &sc->missing.wrap) {
        ui_section(&ui->sec, .w = ui_grow(1), .gap = ui_gap_xs) {
            ui_item(&ui->summary, .w = ui_grow(1));
            sc->missing.list_node = ui_item(
                    &ui->list, .w = ui_grow(1), .h = ui_px(panels_scene_missing_max_h));
        }
        ui_rule();
    }
}

static void panels_scene_build_levels_layout(struct panels_scene *sc)
{
    auto ui = &sc->ui.lvl;
    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
        ui_header("Levels");
        ui_spacer();
        ui_item(&ui->add);
        ui_item(&ui->up);
        ui_item(&ui->down);
        ui_item(&ui->del);
    }
    ui_item(&ui->list, .w = ui_grow(1), .h = ui_px(panels_scene_levels_h));
    ui_form(panels_scene_lbl_w, .gap_y = ui_gap_xs) {
        ui_field("Name", &ui->name);
        ui_text("Floor", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&ui->bg.pick, .w = ui_grow(1));
            ui_item(&ui->bg.clear, .w = ui_px(ui_ctrl_h), .h = ui_px(chrome_asset_slot_h));
        }
    }
    ui_form(panels_scene_lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &sc->bg_node.tex) {
        ui_field("Scale", &ui->bg.scale);
        ui_field("Tint",  &ui->bg.tint);
    }
    ui_row(.w = ui_grow(1), .align = ui_align_center, .handle = &sc->bg_node.trans) {
        ui_item(&ui->bg.blur_below);
    }
}

static void panels_scene_build_layers_layout(struct panels_scene *sc)
{
    auto ui = &sc->ui.lyr;
    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
        ui_header("Layers");
        ui_spacer();
        ui_item(&ui->add);
        ui_item(&ui->up);
        ui_item(&ui->down);
        ui_item(&ui->del);
        ui_item(&ui->prefs);
    }
    ui_item(&ui->filter, .w = ui_grow(1));
    ui_item(&ui->tree, .w = ui_grow(1), .h = ui_len_clamp(ui_grow(1), panels_scene_tree_min_h, 0));

    ui_form(panels_scene_lbl_w, .gap_y = ui_gap_xs) {
        ui_field("Name", &ui->name);
        ui_text("Height", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&ui->h, .w = ui_grow(1));
            ui_item(&ui->inf);
        }
        ui_field("Slot", &ui->slot);
    }
    ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
        ui_item(&ui->vis);
        ui_item(&ui->lock);
        ui_item(&ui->print);
    }
}

static void panels_scene_build_layout(struct panels_scene *sc)
{
    ui_layout_build(sc->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1)) {
            panels_scene_build_missing_layout(sc);
            panels_scene_build_levels_layout(sc);
            ui_rule();
            panels_scene_build_layers_layout(sc);
        }
    }
}
