/* ui.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & constants
// -----------------------------------------------------------------------------

// Default width fits 4 default tiles (4*88 + 3*4) + well pad (6) + scrollbar (10) + panel pad (16).
constexpr unit panels_assets_width = 396;
constexpr unit panels_assets_min_width = 280;
constexpr unit panels_assets_max_width = 640;
constexpr unit panels_assets_tile_min = 48;
constexpr unit panels_assets_tile_max = 144;
constexpr unit panels_assets_tile_default = 88;
constexpr unit panels_assets_fuzzy_w = 76;
constexpr unit panels_assets_tile_sz_w = 84;
constexpr unit panels_assets_filter_list_h = 160;
constexpr unit panels_assets_filter_list_min_h = 72;
constexpr unit panels_assets_filter_list_max_h = 560;
// Height reserved for panel header/padding + 3 top filter rows + summary + minimum tile grid.
constexpr unit panels_assets_filter_base_reserve = 310;
constexpr unit panels_assets_pick_banner_reserve = 46;
// Height per collapsible filter section chrome: splitter + section header + search row + gaps.
constexpr unit panels_assets_filter_sec_chrome = 52;
constexpr size_t panels_assets_link_cap = 8;
constexpr uint64_t panels_assets_menu_tags = 0x1001ULL;
constexpr uint64_t panels_assets_menu_link_base = 0x1002ULL;

struct panels_assets_kind_btn
{
    enum asset_kind kind;
    const char *label;
    const char *id;
    const char *tooltip;
};

static const struct panels_assets_kind_btn panels_assets_kind_btns[] = {
    { asset_kind_nil,    "All",    "assets_kind_all",    "Show all asset kinds" },
    { asset_kind_object, "Obj",    "assets_kind_obj",    "Filter objects" },
    { asset_kind_floor,  "Floor",  "assets_kind_floor",  "Filter floors" },
    { asset_kind_path,   "Path",   "assets_kind_path",   "Filter paths" },
    { asset_kind_wall,   "Wall",   "assets_kind_wall",   "Filter walls" },
    { asset_kind_portal, "Portal", "assets_kind_portal", "Filter portals" },
    { asset_kind_light,  "Light",  "assets_kind_light",  "Filter lights" },
};

struct panels_assets_filter_item
{
    struct strbuf key;
    struct strbuf label;
};

struct panels_assets_filter_ui
{
    struct ui_splitter split;
    struct ui_section sec;
    struct ui_input search;
    struct ui_button fav, selected, relevant, clear;
    struct ui_list list;
};

struct panels_assets_filter_sec
{
    struct str title;
    bool is_packs;
    bool ci;
    arr(struct panels_assets_filter_item) items;
    strbuf_arr active;
    strbuf_arr relevant;
    struct strbuf search_last;
    unit scroll_saved;
    unit list_h;
    bool list_filtered;
    bool fav_only;
    bool selected_only;
    bool relevant_only;
    bool last_open;
    ui_node split_node;
    ui_node list_node;
};

struct panels_assets_filter_spec
{
    struct str title;
    bool is_packs;
    bool ci;
    const char *split_id, *split_tip;
    const char *sec_id, *sec_tip;
    const char *search_id, *search_ph;
    const char *fav_id, *fav_tip;
    const char *sel_id, *sel_tip;
    const char *rel_id, *rel_tip;
    const char *clear_id, *clear_tip;
    const char *list_id;
};

struct panels_assets_wall_cap
{
    asset_id id;
    uint32_t w, h;
};

struct panels_assets_preview_meta
{
    enum asset_kind kind;
    uint32_t w, h;
    struct panels_assets_wall_cap end_cap;
    struct strbuf line_name;
    struct strbuf line_dim;
    struct strbuf line_pack;
    struct strbuf line_tags;
    struct strbuf line_links;
};

struct panels_assets
{
    struct assets_db *last_db;
    enum session_assets_ctx loaded_ctx;
    enum asset_kind loaded_default_kind;
    struct assets_query_opts query_opts;
    struct assets_query_res res;
    struct strbuf search_last;

    struct panels_assets_filter_sec packs;
    struct panels_assets_filter_sec tags_f;

    uint32_t last_gen;
    uint32_t viewport_gen;
    unit last_scroll_y;
    bool query_dirty;
    bool packs_dirty;
    bool ui_cfg_dirty;
    bool wide_tiles;

    asset_id menu_asset;
    asset_id menu_links[panels_assets_link_cap];
    size_t menu_links_len;

    ui_node scan_row;
    ui_node pick_banner;
    struct
    {
        struct ui_panel *panel;
        struct ui_label pick_target, pick_sub;
        struct ui_button pick_cancel, pick_apply;
        struct ui_input search;
        struct ui_button rescan, libs_btn;
        struct ui_button kinds[array_len(panels_assets_kind_btns)];
        struct ui_button fav_only, color_only, wide_tiles;
        struct ui_slider fuzzy, tile_sz;
        struct panels_assets_filter_ui packs;
        struct panels_assets_filter_ui tags_f;
        struct ui_progress scan_prog;
        struct ui_label scan_lbl;
        struct ui_tile_grid grid;
        struct ui_label summary;

        struct
        {
            struct ui_modal modal;
            struct ui_label asset_lbl;
            struct ui_input input;
            struct ui_button cancel, save;
        } tags;

        struct
        {
            struct ui_modal modal;
            struct ui_file_dialog *folder_dlg;
            struct ui_label cache_info, status;
            struct ui_dropdown kind_dd;
            struct ui_button add, remove, cache_clear, rescan, close;
            struct ui_input pack_filter;
            struct ui_table roots, packs;
            struct ui_progress prog;
        } libs;
    } ui;

    struct
    {
        asset_id hover_id;
        struct rect hover_rect;
        sys_ts hover_since;
        bool active;
        struct rect card_rect;
        struct dim art_dim;
        struct assets_tex tex;
        struct assets_tex end_cap_tex;
        asset_id meta_id;
        uint32_t meta_gen;
        struct panels_assets_preview_meta meta;
    } preview;

    struct
    {
        bool active;
        uint64_t gen;
        asset_id initial_asset;
        struct strbuf hover_tip;
    } pick;

    struct
    {
        asset_id target;
    } tags;

    struct
    {
        struct strbuf selected_root_id;
        struct strbuf selected_pack_id;
        struct strbuf pack_filter_last;
        uint32_t last_gen;
        uint32_t last_thumbs_gen;
    } libs;
};


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void panels_assets_bump_vgen(struct panels_assets *ax)
{
    ax->viewport_gen++;
    if (!ax->viewport_gen) ax->viewport_gen = 1U;
}

static void panels_assets_rescan(void)
{
    assets_db_scan_async(session_assets_db());
    chrome_log(st_info, "assets rescan started");
}

static bool panels_assets_poll_db(struct panels_assets *ax)
{
    struct assets_db *db = session_assets_db();
    bool swapped = assets_db_poll(db);
    uint32_t gen = assets_db_gen(db);
    if (swapped || gen != ax->last_gen) {
        ax->last_gen = gen;
        ax->query_dirty = true;
        ax->packs_dirty = true;
        return true;
    }
    return false;
}

static const char *panels_assets_title_for_kind(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_object: { return "Assets \xc2\xb7 Objects"; }
    case asset_kind_floor:  { return "Assets \xc2\xb7 Floors"; }
    case asset_kind_path:   { return "Assets \xc2\xb7 Paths"; }
    case asset_kind_wall:   { return "Assets \xc2\xb7 Walls"; }
    case asset_kind_portal: { return "Assets \xc2\xb7 Portals"; }
    case asset_kind_light:  { return "Assets \xc2\xb7 Lights"; }
    default:                { return "Assets"; }
    }
}

static void panels_assets_update_title(struct panels_assets *ax)
{
    if (ax->ui.panel)
        ui_panel_set_title(ax->ui.panel, ui_str_c(panels_assets_title_for_kind(ax->query_opts.kind)));
}

static bool panels_assets_default_wide(enum asset_kind kind)
{
    return kind == asset_kind_path || kind == asset_kind_wall;
}

static void panels_assets_sync_filter_widgets(struct panels_assets *ax)
{
    for (size_t i = 0; i < array_len(ax->ui.kinds); ++i) {
        ui_button_set_checked(
                &ax->ui.kinds[i], panels_assets_kind_btns[i].kind == ax->query_opts.kind);
    }
    ui_button_set_checked(&ax->ui.fav_only, ax->query_opts.favorites_only);
    ui_button_set_checked(&ax->ui.color_only, ax->query_opts.colorable_only);
    ui_button_set_checked(&ax->ui.wide_tiles, ax->wide_tiles);
    panels_assets_update_title(ax);
}


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void panels_assets_init_filter_ui(
        struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui,
        const struct panels_assets_filter_spec *sp)
{
    *sec = (struct panels_assets_filter_sec) {
        .title = sp->title,
        .is_packs = sp->is_packs,
        .ci = sp->ci,
        .list_h = panels_assets_filter_list_h,
        .split_node = ui_node_nil,
        .list_node = ui_node_nil,
    };
    ui->split = ui_splitter(
            .dir = ui_dir_col,
            .target = &sec->list_h,
            .min = panels_assets_filter_list_min_h,
            .max = panels_assets_filter_list_max_h,
            .reset_val = panels_assets_filter_list_h,
            .invert = true,
            .id = sp->split_id,
            .tooltip = sp->split_tip);
    ui->sec = ui_section_w(
            .str = ui_str_buf_new(24), .open = false,
            .id = sp->sec_id, .tooltip = sp->sec_tip);
    ui->search = ui_input(
            .placeholder = sp->search_ph, .id = sp->search_id);
    ui->fav = ui_button(
            .icon = icon_star, .toggle = true,
            .id = sp->fav_id, .tooltip = sp->fav_tip);
    ui->selected = ui_button(
            .icon = icon_check, .toggle = true,
            .id = sp->sel_id, .tooltip = sp->sel_tip);
    ui->relevant = ui_button(
            .icon = icon_eye, .toggle = true,
            .id = sp->rel_id, .tooltip = sp->rel_tip);
    ui->clear = ui_button(
            .icon = icon_close, .variant = ui_btn_danger,
            .id = sp->clear_id, .tooltip = sp->clear_tip);
    ui->list = ui_list(
            .hover_icon_right = icon_star, .id = sp->list_id,
            .tooltip = "Click to toggle; click star or right-click to favorite");
}

static const struct panels_assets_filter_spec panels_assets_packs_spec = {
    .title     = str_lit("Packs"),
    .is_packs  = true,
    .ci        = false,
    .split_id  = "assets_packs_split",
    .split_tip = "Drag to resize packs list (double-click to reset)",
    .sec_id    = "assets_packs_sec",
    .sec_tip   = "Filter by packs",
    .search_id = "assets_pack_search",
    .search_ph = "Filter packs...",
    .fav_id    = "assets_packs_fav",
    .fav_tip   = "Show favorite packs only",
    .sel_id    = "assets_packs_selected",
    .sel_tip   = "Show selected packs only",
    .rel_id    = "assets_packs_relevant",
    .rel_tip   = "Show relevant packs only",
    .clear_id  = "assets_packs_clear",
    .clear_tip = "Clear selected packs",
    .list_id   = "assets_packs_list",
};

static const struct panels_assets_filter_spec panels_assets_tags_spec = {
    .title     = str_lit("Tags"),
    .is_packs  = false,
    .ci        = true,
    .split_id  = "assets_tags_split",
    .split_tip = "Drag to resize tags list (double-click to reset)",
    .sec_id    = "assets_tags_sec",
    .sec_tip   = "Filter by tags",
    .search_id = "assets_tag_search",
    .search_ph = "Filter tags...",
    .fav_id    = "assets_tags_fav",
    .fav_tip   = "Show favorite tags only",
    .sel_id    = "assets_tags_selected",
    .sel_tip   = "Show selected tags only",
    .rel_id    = "assets_tags_relevant",
    .rel_tip   = "Show relevant tags only",
    .clear_id  = "assets_tags_clear",
    .clear_tip = "Clear selected tags",
    .list_id   = "assets_tags_list",
};

static void panels_assets_init_widgets(struct panels_assets *ax, struct ui_panel *panel)
{
    ax->ui.panel = panel;
    ax->ui.pick_target = ui_label(
            .str = ui_str_buf_new(64), .variant = ui_label_header,
            .id = "assets_pick_target");
    ax->ui.pick_sub = ui_label(
            .text = "Click to preview \xc2\xb7 Esc cancels",
            .style = &ui_st.label.pick,
            .id = "assets_pick_sub");
    ax->ui.pick_cancel = ui_button(
            .text = "Cancel", .variant = ui_btn_ghost,
            .id = "assets_pick_cancel",
            .tooltip = "Cancel and restore original",
            .cmd = chrome_cmd_pick_cancel);
    ax->ui.pick_apply = ui_button(
            .text = "Apply", .variant = ui_btn_primary,
            .id = "assets_pick_apply",
            .tooltip = "Apply previewed asset",
            .cmd = chrome_cmd_pick_apply);
    ax->ui.search = ui_input(
            .placeholder = "Search (#tag, @pack, -exclude)",
            .id = "assets_search",
            .tooltip = "Filter assets (Ctrl+F)");
    ax->ui.rescan = ui_button(
            .icon = icon_refresh, .id = "assets_rescan",
            .tooltip = "Rescan asset libraries", .cmd = chrome_cmd_assets_rescan);
    ax->ui.libs_btn = ui_button(
            .icon = icon_settings, .id = "assets_libs",
            .tooltip = "Libraries & Packs", .cmd = chrome_cmd_assets_libraries);

    for (size_t i = 0; i < array_len(panels_assets_kind_btns); ++i) {
        const struct panels_assets_kind_btn *k = &panels_assets_kind_btns[i];
        ax->ui.kinds[i] = ui_button(
                .text = k->label, .toggle = true, .checked = (k->kind == asset_kind_nil),
                .id = k->id, .tooltip = k->tooltip);
    }

    ax->ui.fav_only = ui_button(
            .icon = icon_star, .toggle = true,
            .id = "assets_fav", .tooltip = "Favorites only");
    ax->ui.color_only = ui_button(
            .icon = icon_palette, .toggle = true,
            .id = "assets_color", .tooltip = "Colorable only");
    ax->ui.fuzzy = ui_slider(
            .value = round((double) assets_fuzzy_default * 100.0),
            .min = round((double) assets_fuzzy_min * 100.0), .max = 100.0,
            .step = 5.0, .precision = 0, .unit = "%",
            .id = "assets_fuzzy",
            .tooltip = "Fuzzy search threshold (100% = exact/substring only)");
    ax->ui.tile_sz = ui_slider(
            .value = panels_assets_tile_default,
            .min = panels_assets_tile_min, .max = panels_assets_tile_max,
            .step = 4.0, .precision = 0, .unit = "px",
            .id = "assets_tile_size", .tooltip = "Thumbnail size");
    ax->ui.wide_tiles = ui_button(
            .icon = icon_rows, .toggle = true,
            .id = "assets_wide",
            .tooltip = "Strip view (full-width rows for paths & walls)");

    panels_assets_init_filter_ui(&ax->packs, &ax->ui.packs, &panels_assets_packs_spec);
    panels_assets_init_filter_ui(&ax->tags_f, &ax->ui.tags_f, &panels_assets_tags_spec);

    ax->ui.scan_prog = ui_progress(.id = "assets_scan_prog");
    ax->ui.scan_lbl = ui_label(
            .str = ui_str_buf_new(40), .variant = ui_label_small, .id = "assets_scan_lbl");
    ax->ui.grid = ui_tile_grid(
            .tile_size = panels_assets_tile_default, .show_labels = true,
            .id = "assets_grid");
    ax->ui.summary = ui_label(
            .str = ui_str_buf_new(48), .variant = ui_label_muted, .id = "assets_summary");
}

static void panels_assets_build_filter_sec(
        struct panels_assets_filter_sec *sec, struct panels_assets_filter_ui *ui)
{
    sec->split_node = ui_item(&ui->split, .w = ui_grow(1));
    ui_section(&ui->sec, .gap = ui_gap_xs, .w = ui_grow(1)) {
        ui_row(.gap = ui_gap_xs, .w = ui_grow(1), .align = ui_align_center) {
            ui_item(&ui->search, .w = ui_grow(1));
            ui_item(&ui->fav);
            ui_item(&ui->selected);
            ui_item(&ui->relevant);
            ui_item(&ui->clear);
        }
        sec->list_node = ui_item(&ui->list, .w = ui_grow(1), .h = ui_px(sec->list_h));
    }
}

static void panels_assets_build_layout(struct panels_assets *ax)
{
    ui_layout_build(ax->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center,
                   .pad = make_dim(ui_pad_ctrl.w, ui_gap_md),
                   .bg = ui_st.pick.bg, .border = ui_st.pick.border_muted,
                   .radius = ui_radius_ctrl,
                   .hidden = true, .handle = &ax->pick_banner) {
                ui_col(.w = ui_grow(1), .gap = 0) {
                    ui_item(&ax->ui.pick_target, .w = ui_grow(1));
                    ui_item(&ax->ui.pick_sub, .w = ui_grow(1));
                }
                ui_item(&ax->ui.pick_cancel);
                ui_item(&ax->ui.pick_apply);
            }
            ui_row(.gap = ui_gap_xs, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&ax->ui.search, .w = ui_grow(1));
                ui_item(&ax->ui.rescan);
                ui_item(&ax->ui.libs_btn);
            }
            ui_row(.gap = ui_gap_xs, .w = ui_grow(1), .align = ui_align_center) {
                for (size_t i = 0; i < array_len(panels_assets_kind_btns); ++i)
                    ui_item(&ax->ui.kinds[i], .w = ui_grow(1));
            }
            ui_row(.gap = ui_gap_xs, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&ax->ui.fav_only);
                ui_item(&ax->ui.color_only);
                ui_spacer();
                ui_item(&ax->ui.fuzzy, .w = ui_px(panels_assets_fuzzy_w));
                ui_item(&ax->ui.tile_sz, .w = ui_px(panels_assets_tile_sz_w));
                ui_item(&ax->ui.wide_tiles);
            }
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center,
                   .hidden = true, .handle = &ax->scan_row) {
                ui_item(&ax->ui.scan_prog, .w = ui_grow(1));
                ui_item(&ax->ui.scan_lbl);
            }
            ui_item(&ax->ui.grid, .w = ui_grow(1), .h = ui_grow(1));
            panels_assets_build_filter_sec(&ax->tags_f, &ax->ui.tags_f);
            panels_assets_build_filter_sec(&ax->packs, &ax->ui.packs);
            ui_item(&ax->ui.summary, .w = ui_grow(1));
        }
    }
    ui_node_visible(&ax->ui.panel->layout, ax->tags_f.split_node, false);
    ui_node_visible(&ax->ui.panel->layout, ax->packs.split_node, false);
}
