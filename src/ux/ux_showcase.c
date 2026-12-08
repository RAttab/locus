/* ux_showcase.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_showcase_free(void *);
static void ux_showcase_show(void *);
static void ux_showcase_hide(void *);
static void ux_showcase_event(void *);
static struct rect ux_showcase_elem(void *, struct str elem);


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr unit ux_showcase_width = 340;
constexpr size_t ux_showcase_count_width = 5;
constexpr unit ux_showcase_palette_init = 220;
constexpr unit ux_showcase_palette_min = 100;
constexpr unit ux_showcase_palette_max = 420;

enum ux_showcase_tab : uint64_t
{
    ux_showcase_tab_inspector = 1,
    ux_showcase_tab_lists     = 2,
    ux_showcase_tab_dialogs   = 3,
};

enum ux_showcase_menu_id : uint64_t
{
    ux_showcase_menu_dup = 1,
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
    { 0xFF, 0xC6, 0x76, 0xFF }, // Warm torchlight
    { 0xFF, 0x7A, 0x38, 0xFF }, // Hearth ember
    { 0xFF, 0xA8, 0x4C, 0xFF }, // Candle amber
    { 0xFF, 0xF0, 0xD0, 0xFF }, // Daylight sun
    { 0x80, 0xA8, 0xFF, 0xFF }, // Moonlight blue
    { 0x40, 0xD8, 0xF8, 0xFF }, // Arcane cyan
    { 0x60, 0xE8, 0x88, 0xFF }, // Eldritch green
    { 0xE8, 0x44, 0x54, 0xFF }, // Crimson glow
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

        struct ui_modal confirm, alert;
        struct ui_file_dialog file_open, file_save, file_folder;
    } ui;

    ui_block body_inspector, body_lists, body_dialogs, pane_palette;
    unit palette_h;
    uint64_t clicks;
    bool snap_grid;
};

static void ux_showcase_update(struct ux_showcase *);


// -----------------------------------------------------------------------------
// init / free
// -----------------------------------------------------------------------------

static void ux_showcase_populate_list(struct ui_list *list)
{
    static const struct { const char *name; enum icon_id icon; } items[] = {
        { "Stone Floor",    icon_rect },
        { "Brick Wall",     icon_wall },
        { "Cobblestone",    icon_rect },
        { "Marble Tile",    icon_rect },
        { "Wood Plank",     icon_rect },
        { "Dirt Path",      icon_polygon },
        { "Grass Meadow",   icon_tree },
        { "Deep Water",     icon_fill },
        { "Shallow Stream", icon_fill },
        { "Lava Flow",      icon_torch },
        { "Sand Dune",      icon_polygon },
        { "Snow Drift",     icon_polygon },
        { "Mossy Ruin",     icon_wall },
        { "Slate Roof",     icon_roof },
        { "Iron Gate",      icon_door },
        { "Oak Door",       icon_door },
        { "Torch Sconce",   icon_torch },
        { "Campfire",       icon_torch },
        { "Stone Pillar",   icon_circle },
        { "Spiral Stairs",  icon_polygon },
        { "Trapdoor",       icon_door },
        { "Secret Passage", icon_door },
    };

    for (size_t i = 0; i < array_len(items); ++i) {
        struct strbuf *sb = ui_list_add_opts(
                list, i + 1, (struct ui_list_add_opts) { .icon = items[i].icon });
        strbuf_set_cstr(sb, items[i].name);
    }

    ui_list_select(list, 3);
}

static void ux_showcase_populate_tree(struct ui_tree *tree)
{
    static const struct
    {
        const char *name;
        enum icon_id right;
        struct { const char *name; enum icon_id right; } children[5];
        size_t len;
    } groups[] = {
        { "Terrain", icon_eye, {
            { "Grass", icon_eye }, { "Water", icon_eye }, { "Cliff", icon_eye },
            { "Road", icon_eye }, { "Bridge", icon_eye_off },
        }, 5 },
        { "Walls", icon_eye, {
            { "Outer Keep", icon_lock }, { "Inner Hall", icon_eye },
            { "Gatehouse", icon_eye }, { "Battlement", icon_eye },
        }, 4 },
        { "Props", icon_eye, {
            { "Altar", icon_eye }, { "Chest", icon_eye }, { "Table", icon_eye },
            { "Bookshelf", icon_eye }, { "Barrel", icon_eye_off },
        }, 5 },
        { "Lighting", icon_eye, {
            { "Torch 1", icon_eye }, { "Torch 2", icon_eye }, { "Brazier", icon_eye },
            { "Lantern", icon_eye }, { "Moonbeam", icon_eye_off },
        }, 5 },
        { "Grid", icon_lock, {
            { "Major Lines", icon_lock }, { "Minor Lines", icon_eye },
        }, 2 },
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
        ui_tree_node grp = ui_tree_index(tree);
        strbuf_set_cstr(
                ui_tree_add_opts(tree, root, next_id++,
                    (struct ui_tree_add_opts) { .icon = icon_folder, .icon_right = groups[g].right }),
                groups[g].name);

        for (size_t c = 0; c < groups[g].len; ++c) {
            uint64_t id = next_id++;
            strbuf_set_cstr(
                    ui_tree_add_opts(tree, grp, id,
                        (struct ui_tree_add_opts) { .icon_right = groups[g].children[c].right }),
                    groups[g].children[c].name);
            expand_ids[g] = id;
            if (g == 0 && c == 1) select_id = id;
        }
    }

    for (size_t g = 0; g < array_len(expand_ids); ++g)
        ui_tree_select(tree, expand_ids[g]);
    if (select_id) ui_tree_select(tree, select_id);
}

static void ux_showcase_init_widgets(struct ux_showcase *sc, struct ui_panel *panel)
{
    *sc = (struct ux_showcase) {
        .ui = {
            .panel = panel,
            .tabs = ui_tabs(.id = "tabs"),
            .scroll_inspector = ui_scroll_new(ui_scroll_vert),
            .sec_light = ui_section_w(.text = "Light Source", .open = true, .id = "sec_light"),
            .lbl_name = ui_label(.text = "Name", .variant = ui_label_muted),
            .name = ui_input(.value = "Tavern Hearth", .placeholder = "Light name", .id = "name"),
            .lbl_falloff = ui_label(.text = "Falloff", .variant = ui_label_muted),
            .falloff = ui_dropdown(
                    .items = ux_showcase_falloffs, .len = array_len(ux_showcase_falloffs),
                    .selected = 1, .id = "falloff"),
            .lbl_radius = ui_label(.text = "Radius", .variant = ui_label_muted),
            .radius = ui_slider(
                    .value = 15.0, .min = 1.0, .max = 50.0, .step = 0.5,
                    .precision = 1, .unit = "ft", .id = "radius"),
            .lbl_offset = ui_label(.text = "Offset", .variant = ui_label_muted),
            .offset = ui_slider(.value = 0.0, .step = 0.5, .precision = 1, .unit = "px", .id = "offset"),
            .lbl_color = ui_label(.text = "Tint", .variant = ui_label_muted),
            .color = ui_color(
                    .value = ux_showcase_presets[0], .alpha = true, .show_hex = true,
                    .presets = ux_showcase_presets, .presets_len = array_len(ux_showcase_presets),
                    .id = "color"),
            .shadows = ui_checkbox(.text = "Cast shadows", .checked = true, .id = "shadows"),
            .hard_edges = ui_checkbox(.text = "Hard edges", .id = "hard_edges"),
            .apply = ui_button(
                    .text = "Apply", .variant = ui_btn_primary, .id = "apply",
                    .tooltip = "Apply light parameters and increment counter"),
            .reset = ui_button(.text = "Reset", .id = "reset", .tooltip = "Restore default light parameters"),
            .bake = ui_button(.text = "Bake", .id = "bake"),
            .sep = ui_sep(),
            .sec_export = ui_section_w(.text = "Export", .open = true, .id = "sec_export"),
            .lbl_progress = ui_label(.text = "Progress", .variant = ui_label_muted),
            .progress = ui_progress(.value = 0.64f, .id = "progress"),
            .busy = ui_button(
                    .text = "Busy", .toggle = true, .id = "busy",
                    .tooltip = "Toggle indeterminate progress"),
            .lbl_clicks = ui_label(.text = "Clicks:", .variant = ui_label_muted),
            .count = ui_label(.str = ui_str_v(ux_showcase_count_width), .variant = ui_label_mono, .id = "count"),
            .reset_link = ui_link(.text = "Reset", .id = "reset_link", .tooltip = "Reset counter to zero"),
            .menu_btn = ui_button(
                    .text = "Menu", .icon = icon_menu, .id = "menu_btn",
                    .tooltip = "Open showcase context menu"),
            .list_hdr = ui_label(.text = "Palette", .variant = ui_label_header),
            .list = ui_list(.id = "list"),
            .split = ui_splitter(
                    .dir = ui_dir_col, .target = &sc->palette_h,
                    .min = ux_showcase_palette_min, .max = ux_showcase_palette_max,
                    .reset_val = ux_showcase_palette_init, .id = "split",
                    .tooltip = "Drag to resize Palette pane"),
            .tree_hdr = ui_label(.text = "Layers", .variant = ui_label_header),
            .tree = ui_tree(.id = "tree"),
            .open_menu = ui_button(.text = "Context Menu", .icon = icon_menu, .id = "open_menu"),
            .open_confirm = ui_button(.text = "Confirm Dialog", .id = "open_confirm"),
            .open_alert = ui_button(.text = "Alert Dialog", .id = "open_alert"),
            .open_file = ui_button(.text = "Open File...", .icon = icon_file_open, .id = "open_file"),
            .save_file = ui_button(.text = "Save File...", .icon = icon_file_save, .id = "save_file"),
            .pick_folder = ui_button(.text = "Pick Folder...", .icon = icon_folder, .id = "pick_folder"),
            .dialog_status = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_small, .id = "dialog_status"),
            .confirm = ui_modal_confirm("Delete Layer", "Remove the selected layer and its contents?", "Delete"),
            .alert = ui_modal_alert("Export Complete", "Saved battlemap at 150 DPI."),
            .file_open = ui_file_dialog(
                    .mode = ui_file_open,
                    .filters = ux_showcase_filters, .filters_len = array_len(ux_showcase_filters)),
            .file_save = ui_file_dialog(
                    .mode = ui_file_save, .filename = "tavern.locus",
                    .filters = ux_showcase_filters, .filters_len = array_len(ux_showcase_filters)),
            .file_folder = ui_file_dialog(.mode = ui_file_folder),
        },
        .body_inspector = ui_block_nil,
        .body_lists = ui_block_nil,
        .body_dialogs = ui_block_nil,
        .pane_palette = ui_block_nil,
        .palette_h = ux_showcase_palette_init,
        .clicks = 42,
        .snap_grid = true,
    };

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
    ui_col(.gap = ui_st.gap.md, .h = ui_grow(1),
           .scroll = &sc->ui.scroll_inspector, .handle = &sc->body_inspector) {
        ui_section(&sc->ui.sec_light, .gap = ui_st.gap.md) {
            ui_grid(2, .gap = ui_st.gap.md, .cols = { ui_fit(), ui_grow(1) },
                    .align = ui_align_center) {
                ui_item(&sc->ui.lbl_name);
                ui_item(&sc->ui.name);
                ui_item(&sc->ui.lbl_falloff);
                ui_item(&sc->ui.falloff);
                ui_item(&sc->ui.lbl_radius);
                ui_item(&sc->ui.radius);
                ui_item(&sc->ui.lbl_offset);
                ui_item(&sc->ui.offset);
                ui_item(&sc->ui.lbl_color);
                ui_item(&sc->ui.color);
            }
            ui_row(.gap = ui_st.gap.lg, .align = ui_align_center) {
                ui_item(&sc->ui.shadows);
                ui_item(&sc->ui.hard_edges);
            }
            ui_row(.gap = ui_st.gap.sm, .align = ui_align_center) {
                ui_item(&sc->ui.apply, .w = ui_grow(1));
                ui_item(&sc->ui.reset, .w = ui_grow(1));
                ui_item(&sc->ui.bake, .w = ui_grow(1));
            }
        }
        ui_item(&sc->ui.sep);
        ui_section(&sc->ui.sec_export, .gap = ui_st.gap.md) {
            ui_row(.gap = ui_st.gap.md, .align = ui_align_center) {
                ui_item(&sc->ui.lbl_progress);
                ui_item(&sc->ui.progress, .w = ui_grow(1));
                ui_item(&sc->ui.busy);
            }
            ui_row(.gap = ui_st.gap.sm, .align = ui_align_center) {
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
    ui_col(.gap = ui_st.gap.sm, .h = ui_grow(1), .hidden = true, .handle = &sc->body_lists) {
        ui_col(.gap = ui_st.gap.sm, .h = ui_px(sc->palette_h), .handle = &sc->pane_palette) {
            ui_item(&sc->ui.list_hdr);
            ui_item(&sc->ui.list, .w = ui_grow(1), .h = ui_grow(1));
        }
        ui_item(&sc->ui.split);
        ui_col(.gap = ui_st.gap.sm, .h = ui_grow(1)) {
            ui_item(&sc->ui.tree_hdr);
            ui_item(&sc->ui.tree, .w = ui_grow(1), .h = ui_grow(1));
        }
    }
}

static void ux_showcase_build_dialogs(struct ux_showcase *sc)
{
    ui_col(.gap = ui_st.gap.md, .h = ui_grow(1), .hidden = true, .handle = &sc->body_dialogs) {
        ui_item(&sc->ui.open_menu, .w = ui_grow(1));
        ui_item(&sc->ui.open_confirm, .w = ui_grow(1));
        ui_item(&sc->ui.open_alert, .w = ui_grow(1));
        ui_item(&sc->ui.open_file, .w = ui_grow(1));
        ui_item(&sc->ui.save_file, .w = ui_grow(1));
        ui_item(&sc->ui.pick_folder, .w = ui_grow(1));
        ui_item(&sc->ui.dialog_status, .w = ui_grow(1));
        ui_spacer();
    }
}

void ux_showcase_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(ux_showcase_width, ui_layout_inf),
            "Showcase");

    struct ux_showcase *sc = mem_alloc_t(sc);
    ux_showcase_init_widgets(sc, panel);

    ui_layout_build(panel) {
        ui_col(.gap = ui_st.gap.md, .h = ui_grow(1)) {
            ui_item(&sc->ui.tabs);
            ux_showcase_build_inspector(sc);
            ux_showcase_build_lists(sc);
            ux_showcase_build_dialogs(sc);
        }
    }

    ux_showcase_update(sc);

    *state = (struct ux_view_state) {
        .state = sc,
        .view = ux_view_showcase,
        .slots = ux_slot_left,
        .panel = panel,
        .fn = {
            .free = ux_showcase_free,
            .show = ux_showcase_show,
            .hide = ux_showcase_hide,
            .event = ux_showcase_event,
            .elem = ux_showcase_elem,
        },
    };
}

static void ux_showcase_free(void *state)
{
    struct ux_showcase *sc = state;
    ui_modal_free(&sc->ui.confirm);
    ui_modal_free(&sc->ui.alert);
    ui_file_dialog_free(&sc->ui.file_open);
    ui_file_dialog_free(&sc->ui.file_save);
    ui_file_dialog_free(&sc->ui.file_folder);
    ui_panel_free(sc->ui.panel);
    mem_free(sc);
}


// -----------------------------------------------------------------------------
// show / hide
// -----------------------------------------------------------------------------

static void ux_showcase_show(void *state)
{
    struct ux_showcase *sc = state;
    ux_showcase_update(sc);
    if (ui_tabs_selected(&sc->ui.tabs) == ux_showcase_tab_inspector && sc->ui.sec_light.open)
        ui_input_focus(&sc->ui.name);
}

static void ux_showcase_hide(void *state)
{
    struct ux_showcase *sc = state;
    if (ui_menu_is_open(sc) || ui_menu_is_open(&sc->ui.falloff))
        ui_menu_close_popup();
    ui_modal_close(&sc->ui.confirm);
    ui_modal_close(&sc->ui.alert);
    ui_file_dialog_close(&sc->ui.file_open);
    ui_file_dialog_close(&sc->ui.file_save);
    ui_file_dialog_close(&sc->ui.file_folder);
    ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// update
// -----------------------------------------------------------------------------

static void ux_showcase_update_visibility(struct ux_showcase *sc)
{
    uint64_t tab = ui_tabs_selected(&sc->ui.tabs);
    ui_block_visible(&sc->ui.panel->layout, sc->body_inspector, tab == ux_showcase_tab_inspector);
    ui_block_visible(&sc->ui.panel->layout, sc->body_lists, tab == ux_showcase_tab_lists);
    ui_block_visible(&sc->ui.panel->layout, sc->body_dialogs, tab == ux_showcase_tab_dialogs);
}

static void ux_showcase_update(struct ux_showcase *sc)
{
    strbuf_utoa(
            strbuf_clear(ui_set(&sc->ui.count)),
            sc->clicks,
            ux_showcase_count_width);
    ux_showcase_update_visibility(sc);
}

static void ux_showcase_set_status(struct ux_showcase *sc, const char *fmt, ...)
{
    va_list args = {0};
    va_start(args, fmt);
    char buf[128] = {0};
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    strbuf_set_cstr(ui_set(&sc->ui.dialog_status), buf);
    ux_log(st_info, "showcase %s", buf);
}

static void ux_showcase_reset_inspector(struct ux_showcase *sc)
{
    ui_input_set(&sc->ui.name, "Tavern Hearth");
    (void) ui_dropdown_select(&sc->ui.falloff, 1);
    ui_slider_set(&sc->ui.radius, 15.0);
    ui_slider_set(&sc->ui.offset, 0.0);
    ui_color_set(&sc->ui.color, ux_showcase_presets[0]);
    ui_checkbox_set_checked(&sc->ui.shadows, true);
    ui_checkbox_set_checked(&sc->ui.hard_edges, false);
    ux_log(st_info, "showcase reset defaults");
}


// -----------------------------------------------------------------------------
// context menu & dialogs
// -----------------------------------------------------------------------------

static void ux_showcase_open_menu(struct ux_showcase *sc, const struct rect *anchor, struct pos pos)
{
    if (anchor) ui_menu_begin_anchored(sc, *anchor, 0, true);
    else ui_context_menu_begin(sc, pos);

    ui_menu_item(ux_showcase_menu_dup,
            .text = "Duplicate", .icon = icon_copy,
            .shortcut = make_ui_shortcut('d', ev_mods_ctrl));
    ui_menu_item(ux_showcase_menu_snap,
            .text = "Snap to Grid", .icon = icon_snap,
            .shortcut = make_ui_shortcut('g', ev_mods_nil),
            .checked = sc->snap_grid);
    ui_menu_sep();

    if (ui_menu_sub_begin("Arrange", icon_layers)) {
        ui_menu_item(ux_showcase_menu_fwd, .text = "Bring Forward", .icon = icon_chevron_up);
        ui_menu_item(ux_showcase_menu_back, .text = "Send Backward", .icon = icon_chevron_down);
        ui_menu_sub_end();
    }

    ui_menu_item(ux_showcase_menu_group,
            .text = "Group", .icon = icon_folder, .disabled = true);
    ui_menu_sep();
    ui_menu_item(ux_showcase_menu_delete,
            .text = "Delete", .icon = icon_trash,
            .shortcut = make_ui_shortcut(ev_key_delete, ev_mods_nil),
            .danger = true);

    ui_context_menu_open();
}

static void ux_showcase_poll_menu(struct ux_showcase *sc)
{
    uint64_t picked = ui_context_menu_poll(sc);
    if (!picked) return;

    switch (picked)
    {
    case ux_showcase_menu_dup:    { ux_showcase_set_status(sc, "Menu: Duplicate"); break; }
    case ux_showcase_menu_snap: {
        sc->snap_grid = !sc->snap_grid;
        ux_showcase_set_status(sc, "Menu: Snap %s", sc->snap_grid ? "On" : "Off");
        break;
    }
    case ux_showcase_menu_fwd:    { ux_showcase_set_status(sc, "Menu: Bring Forward"); break; }
    case ux_showcase_menu_back:   { ux_showcase_set_status(sc, "Menu: Send Backward"); break; }
    case ux_showcase_menu_delete: { ux_showcase_set_status(sc, "Menu: Delete"); break; }
    default:                      { break; }
    }
}

static void ux_showcase_poll_file_dialog(
        struct ux_showcase *sc, struct ui_file_dialog *fd, const char *verb)
{
    enum ui_modal_res res = ui_file_dialog_event(fd);
    if (res == ui_modal_none) return;
    if (res == ui_modal_cancel) {
        ux_showcase_set_status(sc, "%s: Cancelled", verb);
        return;
    }

    struct str path = ui_file_dialog_path(fd);
    struct str_split tail = str_rcut_char(path, '/');
    struct str name = tail.ok && tail.tail.len ? tail.tail : path;
    ux_showcase_set_status(sc, "%s: %.*s", verb, (int) locus_min(name.len, (size_t) 40), name.str);
}

static void ux_showcase_poll_modals(struct ux_showcase *sc)
{
    enum ui_modal_res confirm_res = ui_modal_event(&sc->ui.confirm);
    if (confirm_res == ui_modal_ok) ux_showcase_set_status(sc, "Confirm: Delete");
    else if (confirm_res == ui_modal_cancel) ux_showcase_set_status(sc, "Confirm: Cancelled");

    enum ui_modal_res alert_res = ui_modal_event(&sc->ui.alert);
    if (alert_res == ui_modal_ok) ux_showcase_set_status(sc, "Alert: OK");
    else if (alert_res == ui_modal_cancel) ux_showcase_set_status(sc, "Alert: Dismissed");

    ux_showcase_poll_file_dialog(sc, &sc->ui.file_open, "Open");
    ux_showcase_poll_file_dialog(sc, &sc->ui.file_save, "Save");
    ux_showcase_poll_file_dialog(sc, &sc->ui.file_folder, "Folder");
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static void ux_showcase_event_inspector(struct ux_showcase *sc)
{
    (void) ui_section_event(&sc->ui.sec_light);
    (void) ui_section_event(&sc->ui.sec_export);

    if (ui_input_event(&sc->ui.name))
        ux_log(st_info, "showcase input: %s", strbuf_cstr(&sc->ui.name.buf));

    (void) ui_dropdown_event(&sc->ui.falloff);
    (void) ui_slider_event(&sc->ui.radius);
    (void) ui_slider_event(&sc->ui.offset);
    (void) ui_color_event(&sc->ui.color);
    (void) ui_checkbox_event(&sc->ui.shadows);
    (void) ui_checkbox_event(&sc->ui.hard_edges);

    if (ui_button_event(&sc->ui.apply)) {
        sc->clicks++;
        ux_showcase_update(sc);
        ux_log(st_info, "showcase apply (%lu)", sc->clicks);
    }
    if (ui_button_event(&sc->ui.reset))
        ux_showcase_reset_inspector(sc);
    (void) ui_button_event(&sc->ui.bake);

    if (ui_button_event(&sc->ui.busy)) {
        bool indet = ui_button_checked(&sc->ui.busy);
        if (indet) ui_progress_set_indeterminate(&sc->ui.progress, true);
        else ui_progress_set(&sc->ui.progress, 0.64f);
    }

    if (ui_link_event(&sc->ui.reset_link)) {
        sc->clicks = 0;
        ux_showcase_update(sc);
        ux_log(st_info, "showcase reset");
    }

    if (ui_button_event(&sc->ui.menu_btn))
        ux_showcase_open_menu(sc, &sc->ui.menu_btn.w.r, pos_nil());

    (void) ui_scroll_event(&sc->ui.scroll_inspector);
}

static void ux_showcase_event_lists(struct ux_showcase *sc)
{
    if (ui_splitter_event(&sc->ui.split) && sc->pane_palette != ui_block_nil) {
        struct ui_layout_tree *tree = &sc->ui.panel->layout;
        if (sc->pane_palette < tree->nodes.len)
            tree->nodes.v[sc->pane_palette].h = ui_px(sc->palette_h);
    }

    (void) ui_list_event(&sc->ui.list);
    (void) ui_tree_event(&sc->ui.tree);
}

static void ux_showcase_event_dialogs(struct ux_showcase *sc)
{
    if (ui_button_event(&sc->ui.open_menu))
        ux_showcase_open_menu(sc, &sc->ui.open_menu.w.r, pos_nil());
    if (ui_button_event(&sc->ui.open_confirm))
        ui_modal_open(&sc->ui.confirm);
    if (ui_button_event(&sc->ui.open_alert))
        ui_modal_open(&sc->ui.alert);
    if (ui_button_event(&sc->ui.open_file))
        ui_file_dialog_open(&sc->ui.file_open, nullptr, nullptr);
    if (ui_button_event(&sc->ui.save_file))
        ui_file_dialog_open(&sc->ui.file_save, nullptr, "tavern.locus");
    if (ui_button_event(&sc->ui.pick_folder))
        ui_file_dialog_open(&sc->ui.file_folder, nullptr, nullptr);
}

static void ux_showcase_event(void *state)
{
    struct ux_showcase *sc = state;

    ux_showcase_poll_modals(sc);
    ux_showcase_poll_menu(sc);

    if (ui_tabs_event(&sc->ui.tabs) == ui_tabs_ev_select)
        ux_showcase_update(sc);

    switch (ui_tabs_selected(&sc->ui.tabs))
    {
    case ux_showcase_tab_inspector: { ux_showcase_event_inspector(sc); break; }
    case ux_showcase_tab_lists:     { ux_showcase_event_lists(sc); break; }
    case ux_showcase_tab_dialogs:   { ux_showcase_event_dialogs(sc); break; }
    default:                        { break; }
    }

    if (!ui_overlay_blocks_panel(sc->ui.panel) && !ui_capture_any() &&
        ev_click(sc->ui.panel->w.r, ev_button_right)) {
        ux_showcase_open_menu(sc, nullptr, ev_mouse_pos());
    }
}


// -----------------------------------------------------------------------------
// elem
// -----------------------------------------------------------------------------

static struct rect ux_showcase_widget_rect(const struct ui_widget *w)
{
    return (w && w->visible && w->w > 0 && w->h > 0) ? w->r : rect_nil();
}

static struct rect ux_showcase_color_swatch_rect(const struct ux_showcase *sc)
{
    const struct ui_color *c = &sc->ui.color;
    if (!c->w.visible || c->w.w <= 0 || c->w.h <= 0 || !c->s) return rect_nil();

    unit sz = locus_min(c->s->swatch_sz, locus_min(c->w.w, c->w.h));
    if (sz <= 0) return rect_nil();

    struct rect r = make_rect(c->w.x, c->w.y + (c->w.h - sz) / 2, sz, sz);
    if (c->w.node_ix != ui_widget_no_node)
        return ui_block_clip_rect(&sc->ui.panel->layout, c->w.node_ix, r);
    return r;
}

static const struct ui_file_dialog *ux_showcase_active_fd(const struct ux_showcase *sc)
{
    if (ui_file_dialog_is_open(&sc->ui.file_open)) return &sc->ui.file_open;
    if (ui_file_dialog_is_open(&sc->ui.file_save)) return &sc->ui.file_save;
    if (ui_file_dialog_is_open(&sc->ui.file_folder)) return &sc->ui.file_folder;
    return nullptr;
}

static struct rect ux_showcase_elem_modal(const struct ux_showcase *sc, struct str elem)
{
    const struct ui_modal *m = ui_modal_is_open(&sc->ui.confirm)
        ? &sc->ui.confirm
        : (ui_modal_is_open(&sc->ui.alert) ? &sc->ui.alert : nullptr);
    if (m) {
        if (str_eq(elem, str_lit("modal"))) return ui_modal_rect(m);
        if (str_eq(elem, str_lit("modal_ok"))) return ux_showcase_widget_rect(&m->ok.w);
        if (str_eq(elem, str_lit("modal_cancel")))
            return m->show_cancel ? ux_showcase_widget_rect(&m->cancel.w) : rect_nil();
    }

    const struct ui_file_dialog *fd = ux_showcase_active_fd(sc);
    if (!fd) return rect_nil();
    if (str_eq(elem, str_lit("file_dialog"))) return ui_file_dialog_rect(fd);
    if (str_starts_with(elem, str_lit("file_dialog.")))
        return ui_file_dialog_elem(fd, str_tail(elem, elem.len - 12));
    return rect_nil();
}

static struct rect ux_showcase_elem(void *state, struct str elem)
{
    struct ux_showcase *sc = state;
    if (str_eq(elem, str_lit("tab_inspector")))
        return ui_tabs_tab_rect(&sc->ui.tabs, ux_showcase_tab_inspector);
    if (str_eq(elem, str_lit("tab_lists")))
        return ui_tabs_tab_rect(&sc->ui.tabs, ux_showcase_tab_lists);
    if (str_eq(elem, str_lit("tab_dialogs")))
        return ui_tabs_tab_rect(&sc->ui.tabs, ux_showcase_tab_dialogs);
    if (str_eq(elem, str_lit("color_swatch")))
        return ux_showcase_color_swatch_rect(sc);
    if (str_eq(elem, str_lit("color_popover")))
        return ui_color_is_open(&sc->ui.color) ? ui_color_popover_rect() : rect_nil();
    if (str_eq(elem, str_lit("menu"))) {
        bool own_menu = ui_menu_is_open(sc) || ui_menu_is_open(&sc->ui.falloff);
        return own_menu ? ui_menu_rect(0) : rect_nil();
    }
    if (str_eq(elem, str_lit("submenu"))) {
        bool own_menu = ui_menu_is_open(sc) || ui_menu_is_open(&sc->ui.falloff);
        return own_menu ? ui_menu_rect(1) : rect_nil();
    }
    return ux_showcase_elem_modal(sc, elem);
}
