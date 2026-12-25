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
constexpr unit panels_assets_pick_banner_reserve = 60;
// Height per collapsible filter section chrome: splitter + section header + search row + gaps.
constexpr unit panels_assets_filter_sec_chrome = 52;
constexpr size_t panels_assets_link_cap = 8;
constexpr uint64_t panels_assets_menu_tags = 0x1001ULL;
constexpr uint64_t panels_assets_menu_delete_prefab = 0x1002ULL;
constexpr uint64_t panels_assets_menu_link_base = 0x1003ULL;

struct panels_assets_kind_btn
{
    enum asset_kind kind;
    const char *id;
    const char *tooltip;
};

static const struct panels_assets_kind_btn panels_assets_kind_btns[] = {
    { asset_kind_nil,    "assets_kind_all",    "All assets" },
    { asset_kind_object, "assets_kind_obj",    "Filter objects" },
    { asset_kind_prefab, "assets_kind_prefab", "Filter prefabs" },
    { asset_kind_floor,  "assets_kind_floor",  "Filter floors" },
    { asset_kind_path,   "assets_kind_path",   "Filter paths" },
    { asset_kind_wall,   "assets_kind_wall",   "Filter walls" },
    { asset_kind_portal, "assets_kind_portal", "Filter portals" },
    { asset_kind_light,  "assets_kind_light",  "Filter lights" },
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
    struct { unit h; bool filtered; } list;
    struct { bool fav, selected, relevant; } only;
    bool last_open;
    struct { ui_node split, list; } node;
};

struct panels_assets_filter_spec
{
    struct str title;
    bool is_packs;
    bool ci;
    struct { const char *id, *tip; } split, sec, fav, sel, rel, clear;
    struct { const char *id, *ph; } search;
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
    struct { struct strbuf name, dim, pack, tags, links; } line;
};

struct panels_assets
{
    struct assets_db *last_db;
    struct
    {
        enum session_assets_ctx ctx;
        enum asset_kind default_kind;
    } loaded;
    struct assets_query_opts query_opts;
    struct assets_query_res res;
    struct strbuf search_last;

    struct { struct panels_assets_filter_sec packs, tags; } filter;

    uint32_t last_gen;
    uint32_t viewport_gen;
    unit last_scroll_y;
    struct { bool query, packs, ui_cfg; } dirty;
    bool wide_tiles;

    struct
    {
        asset_id asset;
        struct
        {
            asset_id v[panels_assets_link_cap];
            size_t len;
        } links;
    } menu;

    struct { ui_node scan_row, pick_banner; } node;

    struct
    {
        struct ui_panel *panel;
        struct
        {
            struct ui_label target, sub;
            struct ui_button cancel, apply;
        } pick;
        struct { struct ui_input input; struct ui_button clear; } search;
        struct ui_button rescan;
        struct ui_button kinds[array_len(panels_assets_kind_btns)];
        struct ui_button fav_only, color_only, wide_tiles;
        struct ui_slider fuzzy, tile_sz;
        struct { struct panels_assets_filter_ui packs, tags; } filter;
        struct
        {
            struct ui_progress prog;
            struct ui_label lbl;
        } scan;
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
            struct ui_dialog *dlg;
        } del_prefab;

        struct
        {
            struct ui_button btn;
            struct ui_modal modal;
            struct ui_file_dialog *folder_dlg;
            struct { struct ui_label info; struct ui_button clear; } cache;
            struct ui_label status;
            struct ui_dropdown kind_dd;
            struct ui_button add, remove, rescan, close;
            struct ui_input pack_filter;
            struct ui_table roots, packs;
            struct ui_progress prog;
        } libs;
    } ui;

    struct
    {
        struct
        {
            asset_id id;
            struct rect rect;
            sys_ts since;
        } hover;
        bool active;
        struct rect card_rect;
        struct dim art_dim;
        struct assets_tex tex;
        struct assets_tex end_cap_tex;
        struct
        {
            asset_id id;
            uint32_t gen;
            struct panels_assets_preview_meta data;
        } meta;
    } preview;

    struct
    {
        bool active;
        enum session_pick_kind kind;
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
        asset_id target;
    } del_prefab;

    struct
    {
        struct { struct strbuf root, pack; } sel;
        struct strbuf pack_filter_last;
        struct { uint32_t gen, thumbs_gen; } last;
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
        ax->dirty.query = true;
        ax->dirty.packs = true;
        return true;
    }
    return false;
}

static const char *panels_assets_title_for_kind(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_object: { return "Assets \xc2\xb7 Objects"; }
    case asset_kind_prefab: { return "Assets \xc2\xb7 Prefabs"; }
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

static bool panels_assets_kind_allowed(uint32_t mask, enum asset_kind kind)
{
    if (!mask) return true;
    if (kind == asset_kind_nil) return (mask & (mask - 1U)) != 0U;
    return (mask & asset_kind_bit(kind)) != 0U;
}

static enum asset_kind panels_assets_first_allowed_kind(uint32_t mask, enum asset_kind fallback)
{
    if (panels_assets_kind_allowed(mask, fallback)) return fallback;
    for (enum asset_kind k = asset_kind_nil + 1; k < asset_kind_len; ++k) {
        if (mask & asset_kind_bit(k)) return k;
    }
    return asset_kind_nil;
}

static bool panels_assets_sync_allowed_kinds(struct panels_assets *ax)
{
    uint32_t mask = session_assets_allowed_kinds();
    enum asset_kind next_kind = ax->query_opts.kind;
    if (!panels_assets_kind_allowed(mask, next_kind))
        next_kind = panels_assets_first_allowed_kind(mask, ax->loaded.default_kind);

    bool changed = (ax->query_opts.kind_mask != mask) || (ax->query_opts.kind != next_kind);
    ax->query_opts.kind_mask = mask;
    ax->query_opts.kind = next_kind;
    return changed;
}

static void panels_assets_sync_filter_widgets(struct panels_assets *ax)
{
    uint32_t mask = ax->query_opts.kind_mask;
    for (size_t i = 0; i < array_len(ax->ui.kinds); ++i) {
        enum asset_kind k = panels_assets_kind_btns[i].kind;
        ui_widget_disabled(&ax->ui.kinds[i], !panels_assets_kind_allowed(mask, k));
        ui_button_set_checked(&ax->ui.kinds[i], k == ax->query_opts.kind);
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
        .list = { .h = panels_assets_filter_list_h },
        .node = { .split = ui_node_nil, .list = ui_node_nil },
    };
    ui->split = ui_splitter(
            .dir = ui_dir_col,
            .target = &sec->list.h,
            .min = panels_assets_filter_list_min_h,
            .max = panels_assets_filter_list_max_h,
            .reset_val = panels_assets_filter_list_h,
            .invert = true,
            .id = sp->split.id,
            .tooltip = sp->split.tip);
    ui->sec = ui_section_w(
            .str = ui_str_buf_new(24), .open = false,
            .id = sp->sec.id, .tooltip = sp->sec.tip);
    ui->search = ui_input(
            .placeholder = sp->search.ph, .id = sp->search.id);
    ui->fav = ui_button(
            .icon = icon_star, .toggle = true,
            .id = sp->fav.id, .tooltip = sp->fav.tip);
    ui->selected = ui_button(
            .icon = icon_check, .toggle = true,
            .id = sp->sel.id, .tooltip = sp->sel.tip);
    ui->relevant = ui_button(
            .icon = icon_eye, .toggle = true,
            .id = sp->rel.id, .tooltip = sp->rel.tip);
    ui->clear = ui_button(
            .icon = icon_close, .variant = ui_btn_danger,
            .id = sp->clear.id, .tooltip = sp->clear.tip);
    ui->list = ui_list(
            .hover_icon_right = icon_star, .id = sp->list_id,
            .tooltip = "Click to toggle; click star or right-click to favorite");
}

static const struct panels_assets_filter_spec panels_assets_packs_spec = {
    .title    = str_lit("Packs"),
    .is_packs = true,
    .ci       = false,
    .split    = { "assets_packs_split",    "Drag to resize packs list (double-click to reset)" },
    .sec      = { "assets_packs_sec",      "Filter by packs" },
    .search   = { "assets_pack_search",    "Filter packs..." },
    .fav      = { "assets_packs_fav",      "Show favorite packs only" },
    .sel      = { "assets_packs_selected", "Show selected packs only" },
    .rel      = { "assets_packs_relevant", "Show relevant packs only" },
    .clear    = { "assets_packs_clear",    "Clear selected packs" },
    .list_id  = "assets_packs_list",
};

static const struct panels_assets_filter_spec panels_assets_tags_spec = {
    .title    = str_lit("Tags"),
    .is_packs = false,
    .ci       = true,
    .split    = { "assets_tags_split",    "Drag to resize tags list (double-click to reset)" },
    .sec      = { "assets_tags_sec",      "Filter by tags" },
    .search   = { "assets_tag_search",    "Filter tags..." },
    .fav      = { "assets_tags_fav",      "Show favorite tags only" },
    .sel      = { "assets_tags_selected", "Show selected tags only" },
    .rel      = { "assets_tags_relevant", "Show relevant tags only" },
    .clear    = { "assets_tags_clear",    "Clear selected tags" },
    .list_id  = "assets_tags_list",
};

static void panels_assets_init_widgets(struct panels_assets *ax, struct ui_panel *panel)
{
    ax->ui.panel = panel;
    ax->ui.pick.target = ui_label(
            .str = ui_str_buf_new(64), .variant = ui_label_header,
            .id = "assets_pick_target");
    ax->ui.pick.sub = ui_label(
            .str = ui_str_buf_new(64),
            .style = &ui_st.label.pick,
            .id = "assets_pick_sub");
    ax->ui.pick.cancel = ui_button(
            .text = "Cancel", .variant = ui_btn_ghost,
            .id = "assets_pick_cancel",
            .tooltip = "Cancel and restore original",
            .cmd = chrome_cmd_pick_cancel);
    ax->ui.pick.apply = ui_button(
            .text = "Apply", .variant = ui_btn_primary,
            .id = "assets_pick_apply",
            .tooltip = "Apply previewed asset",
            .cmd = chrome_cmd_pick_apply);
    ax->ui.search.input = ui_input(
            .placeholder = "Search (#tag, @pack, -exclude)",
            .id = "assets_search",
            .tooltip = "Filter assets (Ctrl+F)");
    ax->ui.search.clear = ui_button(
            .icon = icon_close, .id = "assets_search_clear",
            .tooltip = "Clear search");
    ui_widget_disabled(&ax->ui.search.clear, true);
    ax->ui.rescan = ui_button(
            .icon = icon_refresh, .id = "assets_rescan",
            .tooltip = "Rescan asset libraries", .cmd = chrome_cmd_assets_rescan);
    ax->ui.libs.btn = ui_button(
            .icon = icon_settings, .id = "assets_libs",
            .tooltip = "Libraries & Packs", .cmd = chrome_cmd_assets_libraries);

    for (size_t i = 0; i < array_len(panels_assets_kind_btns); ++i) {
        const struct panels_assets_kind_btn *k = &panels_assets_kind_btns[i];
        ax->ui.kinds[i] = ui_button(
                .icon = chrome_asset_kind_icon(k->kind),
                .toggle = true, .checked = (k->kind == asset_kind_nil),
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

    panels_assets_init_filter_ui(&ax->filter.packs, &ax->ui.filter.packs, &panels_assets_packs_spec);
    panels_assets_init_filter_ui(&ax->filter.tags, &ax->ui.filter.tags, &panels_assets_tags_spec);

    ax->ui.scan.prog = ui_progress(.id = "assets_scan_prog");
    ax->ui.scan.lbl = ui_label(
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
    sec->node.split = ui_item(&ui->split, .w = ui_grow(1));
    ui_section(&ui->sec, .gap = ui_gap_xs, .w = ui_grow(1)) {
        ui_row(.gap = ui_gap_xs, .w = ui_grow(1), .align = ui_align_center) {
            ui_item(&ui->search, .w = ui_grow(1));
            ui_item(&ui->fav);
            ui_item(&ui->selected);
            ui_item(&ui->relevant);
            ui_item(&ui->clear);
        }
        sec->node.list = ui_item(&ui->list, .w = ui_grow(1), .h = ui_px(sec->list.h));
    }
}

static void panels_assets_build_layout(struct panels_assets *ax)
{
    ui_layout_build(ax->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_col(.w = ui_grow(1), .gap = 0, .hidden = true, .handle = &ax->node.pick_banner) {
                ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center,
                       .pad = make_dim(ui_pad_ctrl.w, ui_gap_md),
                       .bg = ui_st.pick.bg, .border = ui_st.pick.border.muted,
                       .radius = ui_radius_ctrl)
                {
                    ui_col(.w = ui_grow(1), .gap = 0) {
                        ui_item(&ax->ui.pick.target, .w = ui_grow(1));
                        ui_item(&ax->ui.pick.sub, .w = ui_grow(1));
                    }
                    ui_item(&ax->ui.pick.cancel);
                    ui_item(&ax->ui.pick.apply);
                }
                ui_rule(.pad = ui_gap_md);
            }
            ui_row(.gap = ui_gap_xs, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&ax->ui.search.input, .w = ui_grow(1));
                ui_item(&ax->ui.search.clear);
                ui_item(&ax->ui.rescan);
                ui_item(&ax->ui.libs.btn);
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
                   .hidden = true, .handle = &ax->node.scan_row) {
                ui_item(&ax->ui.scan.prog, .w = ui_grow(1));
                ui_item(&ax->ui.scan.lbl);
            }
            ui_item(&ax->ui.grid, .w = ui_grow(1), .h = ui_grow(1));
            panels_assets_build_filter_sec(&ax->filter.tags, &ax->ui.filter.tags);
            panels_assets_build_filter_sec(&ax->filter.packs, &ax->ui.filter.packs);
            ui_item(&ax->ui.summary, .w = ui_grow(1));
        }
    }
    ui_node_visible(&ax->ui.panel->layout, ax->filter.tags.node.split, false);
    ui_node_visible(&ax->ui.panel->layout, ax->filter.packs.node.split, false);
}
