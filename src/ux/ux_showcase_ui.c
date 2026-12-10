/* ux_showcase_ui.c
   Rémi Attab (remi.attab@gmail.com), 10 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr unit ux_showcase_width = 340;
constexpr unit ux_showcase_min_width = 240;
constexpr unit ux_showcase_max_width = 640;
constexpr size_t ux_showcase_count_width = 5;
constexpr unit ux_showcase_palette_init = 220;
constexpr unit ux_showcase_palette_min = 100;
constexpr unit ux_showcase_palette_max = 420;

enum ux_showcase_tab : uint64_t
{
    ux_showcase_tab_nil       = 0,
    ux_showcase_tab_inspector = 1,
    ux_showcase_tab_lists     = 2,
    ux_showcase_tab_dialogs   = 3,
};

enum ux_showcase_menu_id : uint64_t
{
    ux_showcase_menu_nil = 0,
    ux_showcase_menu_dup,
    ux_showcase_menu_snap,
    ux_showcase_menu_fwd,
    ux_showcase_menu_back,
    ux_showcase_menu_group,
    ux_showcase_menu_delete,
};

static const struct ui_dropdown_item ux_showcase_falloffs[] = {
    { 1, "Inverse Square", icon_nil, false },
    { 2, "Linear",         icon_nil, false },
    { 3, "Quadratic",      icon_nil, false },
};

static const struct rgba ux_showcase_presets[] = {
    { 0xFF, 0xC6, 0x76, 0xFF }, { 0xFF, 0x7A, 0x38, 0xFF }, // Torch, ember
    { 0xFF, 0xA8, 0x4C, 0xFF }, { 0xFF, 0xF0, 0xD0, 0xFF }, // Amber, daylight
    { 0x80, 0xA8, 0xFF, 0xFF }, { 0x40, 0xD8, 0xF8, 0xFF }, // Moonlight, arcane
    { 0x60, 0xE8, 0x88, 0xFF }, { 0xE8, 0x44, 0x54, 0xFF }, // Eldritch, crimson
};

static const struct ui_file_filter ux_showcase_filters[] = {
    { "Locus Maps (*.locus)", ".locus" },
    { "PNG Images (*.png)",   ".png" },
    { "All Files (*)",        "" },
};

struct ux_showcase
{
    struct
    {
        struct ui_panel *panel;
        struct ui_tabs tabs;

        struct ui_scroll scroll_inspector;
        struct ui_section sec_light, sec_export;
        struct ui_label lbl_name, lbl_falloff, lbl_radius, lbl_offset, lbl_color;
        struct ui_input name;
        struct ui_dropdown falloff;
        struct ui_slider radius, offset;
        struct ui_color color;
        struct ui_checkbox shadows, hard_edges;
        struct ui_button apply, reset, bake;
        struct ui_sep sep;
        struct ui_label lbl_progress, lbl_clicks, count;
        struct ui_progress progress;
        struct ui_button busy, menu_btn;
        struct ui_link reset_link;

        struct ui_label list_hdr, tree_hdr;
        struct ui_list list;
        struct ui_splitter split;
        struct ui_tree tree;

        struct ui_button open_menu, open_confirm, open_alert;
        struct ui_button open_file, save_file, pick_folder;
        struct ui_label dialog_status;

        struct ui_dialog *confirm, *alert;
        struct ui_file_dialog *file_open, *file_save, *file_folder;
    } ui;

    ui_node body_inspector, body_lists, body_dialogs, pane_palette;
    unit palette_h;
    uint64_t clicks;
    bool snap_grid;
};


// -----------------------------------------------------------------------------
// fixture population
// -----------------------------------------------------------------------------

static void ux_showcase_populate_list(struct ui_list *list)
{
    static const struct { const char *name; enum icon_id icon; } items[] = {
        { "Stone Floor", icon_rect },      { "Brick Wall", icon_wall },
        { "Cobblestone", icon_rect },      { "Marble Tile", icon_rect },
        { "Wood Plank", icon_rect },       { "Dirt Path", icon_polygon },
        { "Grass Meadow", icon_tree },     { "Deep Water", icon_fill },
        { "Shallow Stream", icon_fill },   { "Lava Flow", icon_torch },
        { "Sand Dune", icon_polygon },     { "Snow Drift", icon_polygon },
        { "Mossy Ruin", icon_wall },       { "Slate Roof", icon_roof },
        { "Iron Gate", icon_door },        { "Oak Door", icon_door },
        { "Torch Sconce", icon_torch },    { "Campfire", icon_torch },
        { "Stone Pillar", icon_circle },   { "Spiral Stairs", icon_polygon },
        { "Trapdoor", icon_door },         { "Secret Passage", icon_door },
    };

    for (size_t i = 0; i < array_len(items); ++i) {
        struct strbuf *sb = ui_list_add_opts(
                list, i + 1, (struct ui_list_add_opts) { .icon = items[i].icon });
        strbuf_set_cstr(sb, items[i].name);
    }

    ui_list_select(list, 3);
}

struct ux_showcase_tree_group
{
    const char *name;
    enum icon_id right;
    struct { const char *name; enum icon_id right; } children[5];
    size_t len;
};

static uint64_t ux_showcase_add_tree_group(
        struct ui_tree *tree,
        ui_tree_node root,
        const struct ux_showcase_tree_group *grp,
        uint64_t *next_id,
        uint64_t *select_id,
        bool select_second)
{
    ui_tree_node gnode = ui_tree_index(tree);
    strbuf_set_cstr(
            ui_tree_add_opts(tree, root, (*next_id)++,
                (struct ui_tree_add_opts) { .icon = icon_folder, .icon_right = grp->right }),
            grp->name);

    uint64_t last_id = 0;
    for (size_t c = 0; c < grp->len; ++c) {
        uint64_t id = (*next_id)++;
        strbuf_set_cstr(
                ui_tree_add_opts(tree, gnode, id,
                    (struct ui_tree_add_opts) { .icon_right = grp->children[c].right }),
                grp->children[c].name);
        last_id = id;
        if (select_second && c == 1) *select_id = id;
    }
    return last_id;
}

static void ux_showcase_populate_tree(struct ui_tree *tree)
{
    static const struct ux_showcase_tree_group groups[] = {
        { "Terrain", icon_eye,
          { { "Grass", icon_eye }, { "Water", icon_eye }, { "Cliff", icon_eye },
            { "Road", icon_eye }, { "Bridge", icon_eye_off } }, 5 },
        { "Walls", icon_eye,
          { { "Outer Keep", icon_lock }, { "Inner Hall", icon_eye },
            { "Gatehouse", icon_eye }, { "Battlement", icon_eye } }, 4 },
        { "Props", icon_eye,
          { { "Altar", icon_eye }, { "Chest", icon_eye }, { "Table", icon_eye },
            { "Bookshelf", icon_eye }, { "Barrel", icon_eye_off } }, 5 },
        { "Lighting", icon_eye,
          { { "Torch 1", icon_eye }, { "Torch 2", icon_eye }, { "Brazier", icon_eye },
            { "Lantern", icon_eye }, { "Moonbeam", icon_eye_off } }, 5 },
        { "Grid", icon_lock,
          { { "Major Lines", icon_lock }, { "Minor Lines", icon_eye } }, 2 },
    };

    uint64_t next_id = 1;
    ui_tree_node root = ui_tree_index(tree);
    strbuf_set_cstr(
            ui_tree_add_opts(tree, ui_tree_node_nil, next_id++,
                (struct ui_tree_add_opts) { .icon = icon_layers, .icon_right = icon_eye }),
            "Map");

    uint64_t select_id = 0;
    uint64_t expand_ids[array_len(groups)] = {0};
    for (size_t g = 0; g < array_len(groups); ++g) {
        expand_ids[g] = ux_showcase_add_tree_group(
                tree, root, &groups[g], &next_id, &select_id, g == 0);
    }

    for (size_t g = 0; g < array_len(expand_ids); ++g)
        ui_tree_select(tree, expand_ids[g]);
    if (select_id) ui_tree_select(tree, select_id);
}


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void ux_showcase_init_inspector_ui(struct ux_showcase *sc)
{
    sc->ui.sec_light = ui_section_w(.text = "Light Source", .open = true, .id = "sec_light");
    sc->ui.lbl_name = ui_label(.text = "Name", .variant = ui_label_muted);
    sc->ui.name = ui_input(.value = "Tavern Hearth", .placeholder = "Light name", .id = "name");
    sc->ui.lbl_falloff = ui_label(.text = "Falloff", .variant = ui_label_muted);
    sc->ui.falloff = ui_dropdown(
            .items = ux_showcase_falloffs, .len = array_len(ux_showcase_falloffs),
            .selected = 1, .id = "falloff");
    sc->ui.lbl_radius = ui_label(.text = "Radius", .variant = ui_label_muted);
    sc->ui.radius = ui_slider(
            .value = 15.0, .min = 1.0, .max = 50.0, .step = 0.5,
            .precision = 1, .unit = "ft", .id = "radius");
    sc->ui.lbl_offset = ui_label(.text = "Offset", .variant = ui_label_muted);
    sc->ui.offset = ui_slider(.value = 0.0, .step = 0.5, .precision = 1, .unit = "px", .id = "offset");
    sc->ui.lbl_color = ui_label(.text = "Tint", .variant = ui_label_muted);
    sc->ui.color = ui_color(
            .value = ux_showcase_presets[0], .alpha = true, .show_hex = true,
            .presets = ux_showcase_presets, .presets_len = array_len(ux_showcase_presets), .id = "color");
    sc->ui.shadows = ui_checkbox(.text = "Cast shadows", .checked = true, .id = "shadows");
    sc->ui.hard_edges = ui_checkbox(.text = "Hard edges", .id = "hard_edges");
    sc->ui.apply = ui_button(
            .text = "Apply", .variant = ui_btn_primary, .id = "apply",
            .tooltip = "Apply light parameters and increment counter");
    sc->ui.reset = ui_button(.text = "Reset", .id = "reset", .tooltip = "Restore default light parameters");
    sc->ui.bake = ui_button(.text = "Bake", .id = "bake");
    sc->ui.sep = ui_sep();
    sc->ui.sec_export = ui_section_w(.text = "Export", .open = true, .id = "sec_export");
    sc->ui.lbl_progress = ui_label(.text = "Progress", .variant = ui_label_muted);
    sc->ui.progress = ui_progress(.value = 0.64f, .id = "progress");
    sc->ui.busy = ui_button(.text = "Busy", .toggle = true, .id = "busy", .tooltip = "Toggle indeterminate progress");
    sc->ui.lbl_clicks = ui_label(.text = "Clicks:", .variant = ui_label_muted);
    sc->ui.count = ui_label(.str = ui_str_v(ux_showcase_count_width), .variant = ui_label_mono, .id = "count");
    sc->ui.reset_link = ui_link(.text = "Reset", .id = "reset_link", .tooltip = "Reset counter to zero");
    sc->ui.menu_btn = ui_button(.text = "Menu", .icon = icon_menu, .id = "menu_btn", .tooltip = "Open showcase context menu");
}

static void ux_showcase_init_lists_dialogs_ui(struct ux_showcase *sc)
{
    sc->ui.list_hdr = ui_label(.text = "Palette", .variant = ui_label_header);
    sc->ui.list = ui_list(.id = "list");
    sc->ui.split = ui_splitter(
            .dir = ui_dir_col, .target = &sc->palette_h,
            .min = ux_showcase_palette_min, .max = ux_showcase_palette_max,
            .reset_val = ux_showcase_palette_init, .id = "split", .tooltip = "Drag to resize Palette pane");
    sc->ui.tree_hdr = ui_label(.text = "Layers", .variant = ui_label_header);
    sc->ui.tree = ui_tree(.id = "tree");
    sc->ui.open_menu = ui_button(.text = "Context Menu", .icon = icon_menu, .id = "open_menu");
    sc->ui.open_confirm = ui_button(.text = "Confirm Dialog", .id = "open_confirm");
    sc->ui.open_alert = ui_button(.text = "Alert Dialog", .id = "open_alert");
    sc->ui.open_file = ui_button(.text = "Open File...", .icon = icon_file_open, .id = "open_file");
    sc->ui.save_file = ui_button(.text = "Save File...", .icon = icon_file_save, .id = "save_file");
    sc->ui.pick_folder = ui_button(.text = "Pick Folder...", .icon = icon_folder, .id = "pick_folder");
    sc->ui.dialog_status = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_small, .id = "dialog_status");
    sc->ui.confirm = ui_dialog_alloc_danger(
            "Delete Layer", "Remove the selected layer and its contents?", "Delete");
    sc->ui.alert = ui_dialog_alloc_alert("Export Complete", "Saved battlemap at 150 DPI.");
    sc->ui.file_open = ui_file_dialog_alloc(
            .mode = ui_file_open,
            .filters = ux_showcase_filters,
            .filters_len = array_len(ux_showcase_filters));
    sc->ui.file_save = ui_file_dialog_alloc(
            .mode = ui_file_save, .filename = "tavern.locus",
            .filters = ux_showcase_filters,
            .filters_len = array_len(ux_showcase_filters));
    sc->ui.file_folder = ui_file_dialog_alloc(.mode = ui_file_folder);
}

static void ux_showcase_init_widgets(struct ux_showcase *sc, struct ui_panel *panel)
{
    *sc = (struct ux_showcase) {
        .ui = { .panel = panel, .tabs = ui_tabs(.id = "tabs"), .scroll_inspector = ui_scroll_new(ui_scroll_vert) },
        .body_inspector = ui_node_nil, .body_lists = ui_node_nil,
        .body_dialogs = ui_node_nil,   .pane_palette = ui_node_nil,
        .palette_h = ux_showcase_palette_init, .clicks = 42, .snap_grid = true,
    };

    ux_showcase_init_inspector_ui(sc);
    ux_showcase_init_lists_dialogs_ui(sc);

    ui_widget_disable(&sc->ui.bake);
    strbuf_set_cstr(ui_tabs_add(&sc->ui.tabs, ux_showcase_tab_inspector), "Inspector");
    strbuf_set_cstr(ui_tabs_add(&sc->ui.tabs, ux_showcase_tab_lists), "Lists");
    strbuf_set_cstr(ui_tabs_add(&sc->ui.tabs, ux_showcase_tab_dialogs), "Dialogs");
    ui_tabs_select(&sc->ui.tabs, ux_showcase_tab_inspector);
    strbuf_set_cstr(ui_set(&sc->ui.dialog_status), "Last: none");

    ux_showcase_populate_list(&sc->ui.list);
    ux_showcase_populate_tree(&sc->ui.tree);
}

static void ux_showcase_build_inspector(struct ux_showcase *sc)
{
    ui_col(.gap = ui_gap_md, .h = ui_grow(1),
           .scroll = &sc->ui.scroll_inspector, .handle = &sc->body_inspector) {
        ui_section(&sc->ui.sec_light, .gap = ui_gap_md) {
            ui_grid(2, .gap = ui_gap_md, .cols = { ui_fit(), ui_grow(1) }, .align = ui_align_center) {
                ui_item(&sc->ui.lbl_name);    ui_item(&sc->ui.name);
                ui_item(&sc->ui.lbl_falloff); ui_item(&sc->ui.falloff);
                ui_item(&sc->ui.lbl_radius);  ui_item(&sc->ui.radius);
                ui_item(&sc->ui.lbl_offset);  ui_item(&sc->ui.offset);
                ui_item(&sc->ui.lbl_color);   ui_item(&sc->ui.color);
            }
            ui_row(.gap = ui_gap_lg, .align = ui_align_center) {
                ui_item(&sc->ui.shadows);
                ui_item(&sc->ui.hard_edges);
            }
            ui_row(.gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&sc->ui.apply, .w = ui_grow(1));
                ui_item(&sc->ui.reset, .w = ui_grow(1));
                ui_item(&sc->ui.bake, .w = ui_grow(1));
            }
        }
        ui_item(&sc->ui.sep);
        ui_section(&sc->ui.sec_export, .gap = ui_gap_md) {
            ui_row(.gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&sc->ui.lbl_progress);
                ui_item(&sc->ui.progress, .w = ui_grow(1));
                ui_item(&sc->ui.busy, .w = ui_grow(1));
            }
            ui_row(.gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&sc->ui.lbl_clicks);
                ui_item(&sc->ui.count);
                ui_spacer();
                ui_item(&sc->ui.reset_link);
                ui_item(&sc->ui.menu_btn);
            }
        }
    }
}

static void ux_showcase_build_lists(struct ux_showcase *sc)
{
    ui_col(.gap = ui_gap_sm, .h = ui_grow(1), .hidden = true, .handle = &sc->body_lists) {
        ui_col(.gap = ui_gap_sm, .h = ui_px(sc->palette_h), .handle = &sc->pane_palette) {
            ui_item(&sc->ui.list_hdr);
            ui_item(&sc->ui.list, .w = ui_grow(1), .h = ui_grow(1));
        }
        ui_item(&sc->ui.split);
        ui_col(.gap = ui_gap_sm, .h = ui_grow(1)) {
            ui_item(&sc->ui.tree_hdr);
            ui_item(&sc->ui.tree, .w = ui_grow(1), .h = ui_grow(1));
        }
    }
}

static void ux_showcase_build_dialogs(struct ux_showcase *sc)
{
    struct ui_button *btns[] = {
        &sc->ui.open_menu, &sc->ui.open_confirm, &sc->ui.open_alert,
        &sc->ui.open_file, &sc->ui.save_file,    &sc->ui.pick_folder,
    };
    ui_col(.gap = ui_gap_md, .h = ui_grow(1), .hidden = true, .handle = &sc->body_dialogs) {
        for (size_t i = 0; i < array_len(btns); ++i)
            ui_item(btns[i], .w = ui_grow(1));
        ui_item(&sc->ui.dialog_status, .w = ui_grow(1));
        ui_spacer();
    }
}

static void ux_showcase_build_layout(struct ux_showcase *sc)
{
    ui_layout_build(sc->ui.panel) {
        ui_col(.gap = ui_gap_md, .h = ui_grow(1)) {
            ui_item(&sc->ui.tabs, .w = ui_grow(1));
            ux_showcase_build_inspector(sc);
            ux_showcase_build_lists(sc);
            ux_showcase_build_dialogs(sc);
        }
    }
}
