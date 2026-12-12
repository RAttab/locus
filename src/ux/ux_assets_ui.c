/* ux_assets_ui.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


struct ux_assets;

static bool ux_assets_tile_at(void *ctx, size_t index, struct ui_tile *out);
static size_t ux_assets_index_of(void *ctx, uint64_t id);
static void ux_assets_tags_modal_event(struct ui_modal *);

static enum icon_id ux_assets_kind_icon(enum asset_kind);
static bool ux_assets_poll_db(struct ux_assets *);
static void ux_assets_rescan(struct ux_assets *);
static void ux_assets_preview_reset(struct ux_assets *);


// -----------------------------------------------------------------------------
// state & constants
// -----------------------------------------------------------------------------

constexpr unit ux_assets_width = 380;
constexpr unit ux_assets_min_width = 280;
constexpr unit ux_assets_max_width = 640;
constexpr unit ux_assets_tile_min = 48;
constexpr unit ux_assets_tile_max = 144;
constexpr unit ux_assets_tile_default = 88;
constexpr size_t ux_assets_link_cap = 8;
constexpr size_t ux_assets_tag_cap = 32;
constexpr uint64_t ux_assets_menu_tags = 0x1001ULL;
constexpr uint64_t ux_assets_menu_link_base = 0x1002ULL;

struct ux_assets_kind_btn
{
    enum asset_kind kind;
    const char *label;
    const char *id;
    const char *tooltip;
};

static const struct ux_assets_kind_btn ux_assets_kind_btns[] = {
    { asset_kind_nil,    "All",    "assets_kind_all",    "Show all asset kinds" },
    { asset_kind_object, "Obj",    "assets_kind_obj",    "Filter objects" },
    { asset_kind_floor,  "Floor",  "assets_kind_floor",  "Filter floors" },
    { asset_kind_path,   "Path",   "assets_kind_path",   "Filter paths" },
    { asset_kind_wall,   "Wall",   "assets_kind_wall",   "Filter walls" },
    { asset_kind_portal, "Portal", "assets_kind_portal", "Filter portals" },
    { asset_kind_light,  "Light",  "assets_kind_light",  "Filter lights" },
};

static const struct ui_tile_grid_ops ux_assets_grid_ops = {
    .tile_at = ux_assets_tile_at,
    .index_of = ux_assets_index_of,
};

static const struct ui_modal_ops ux_assets_tags_modal_ops = {
    .event = ux_assets_tags_modal_event,
};

struct ux_assets_preview_meta
{
    enum asset_kind kind;
    uint32_t w, h;
    struct strbuf line_name;
    struct strbuf line_dim;
    struct strbuf line_pack;
    struct strbuf line_tags;
    struct strbuf line_links;
};

struct ux_assets
{
    struct assets_db *db;
    struct assets_query_opts query_opts;
    struct assets_query_res res;
    struct strbuf search_last;
    struct strbuf pack_filter;
    arr(struct strbuf) pack_ids;

    uint32_t last_gen;
    uint32_t viewport_gen;
    unit last_scroll_y;
    bool query_dirty;
    bool packs_dirty;

    asset_id menu_asset;
    asset_id menu_links[ux_assets_link_cap];
    size_t menu_links_len;

    ui_node scan_row;
    struct
    {
        struct ui_panel *panel;
        struct ui_input search;
        struct ui_button rescan, libs;
        struct ui_button kinds[array_len(ux_assets_kind_btns)];
        struct ui_button fav_only, color_only;
        struct ui_dropdown pack_dd;
        struct ui_slider tile_sz;
        struct ui_progress scan_prog;
        struct ui_label scan_lbl;
        struct ui_tile_grid grid;
        struct ui_label summary;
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
        struct ux_assets_preview_meta meta;
    } preview;

    struct
    {
        struct ui_modal modal;
        struct ui_label asset_lbl;
        struct ui_input input;
        struct ui_button cancel, save;
        asset_id target;
    } tags;

    struct
    {
        struct ui_modal modal;
        struct ui_file_dialog *folder_dlg;
        struct ui_label hdr_roots, hdr_packs, status;
        struct ui_dropdown kind_dd;
        struct ui_button add, remove, rescan, close;
        struct ui_checkbox pack_enabled;
        struct ui_sep sep;
        struct ui_table roots, packs;
        struct ui_progress prog;
        struct strbuf selected_root_id;
        struct strbuf selected_pack_id;
        uint32_t last_gen;
    } libs;
};


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void ux_assets_init_widgets(struct ux_assets *ax, struct ui_panel *panel)
{
    ax->ui.panel = panel;
    ax->ui.search = ui_input(
            .placeholder = "Search (#tag, @pack, -exclude)",
            .id = "assets_search",
            .tooltip = "Filter assets (Ctrl+F)");
    ax->ui.rescan = ui_button(
            .icon = icon_refresh, .id = "assets_rescan",
            .tooltip = "Rescan asset libraries", .cmd = ux_cmd_assets_rescan);
    ax->ui.libs = ui_button(
            .icon = icon_settings, .id = "assets_libs",
            .tooltip = "Libraries & Packs", .cmd = ux_cmd_assets_libraries);

    for (size_t i = 0; i < array_len(ux_assets_kind_btns); ++i) {
        const struct ux_assets_kind_btn *k = &ux_assets_kind_btns[i];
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
    ax->ui.pack_dd = ui_dropdown(.id = "assets_pack", .tooltip = "Filter by pack");
    ax->ui.tile_sz = ui_slider(
            .value = ux_assets_tile_default,
            .min = ux_assets_tile_min, .max = ux_assets_tile_max,
            .step = 4.0, .precision = 0, .unit = "px",
            .id = "assets_tile_size", .tooltip = "Thumbnail size");
    ax->ui.scan_prog = ui_progress(.id = "assets_scan_prog");
    ax->ui.scan_lbl = ui_label(
            .str = ui_str_buf_new(40), .variant = ui_label_small, .id = "assets_scan_lbl");
    ax->ui.grid = ui_tile_grid(
            .ops = &ux_assets_grid_ops, .ctx = ax,
            .tile_size = ux_assets_tile_default, .show_labels = true,
            .id = "assets_grid");
    ax->ui.summary = ui_label(
            .str = ui_str_buf_new(48), .variant = ui_label_muted, .id = "assets_summary");

    ax->tags.modal = ui_modal(
            .title = "Edit Custom Tags",
            .id = "tags_modal",
            .size = make_dim(360, 154),
            .min_size = make_dim(280, 136),
            .closable = true,
            .ops = &ux_assets_tags_modal_ops);
    ax->tags.asset_lbl = ui_label(
            .str = ui_str_buf_new(64), .variant = ui_label_small, .id = "tags_asset");
    ax->tags.input = ui_input(
            .placeholder = "comma, separated, tags", .id = "tags_input");
    ax->tags.cancel = ui_button(.text = "Cancel", .id = "tags_cancel");
    ax->tags.save = ui_button(.text = "Save", .variant = ui_btn_primary, .id = "tags_ok");
}

static void ux_assets_build_layout(struct ux_assets *ax)
{
    ui_layout_build(ax->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_row(.gap = ui_gap_xs, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&ax->ui.search, .w = ui_grow(1));
                ui_item(&ax->ui.rescan);
                ui_item(&ax->ui.libs);
            }
            ui_row(.gap = ui_gap_xs, .w = ui_grow(1), .align = ui_align_center) {
                for (size_t i = 0; i < array_len(ux_assets_kind_btns); ++i)
                    ui_item(&ax->ui.kinds[i], .w = ui_grow(1));
            }
            ui_row(.gap = ui_gap_xs, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&ax->ui.pack_dd, .w = ui_grow(1));
                ui_item(&ax->ui.fav_only);
                ui_item(&ax->ui.color_only);
                ui_item(&ax->ui.tile_sz, .w = ui_px(84));
            }
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center,
                   .hidden = true, .handle = &ax->scan_row) {
                ui_item(&ax->ui.scan_prog, .w = ui_grow(1));
                ui_item(&ax->ui.scan_lbl);
            }
            ui_item(&ax->ui.grid, .w = ui_grow(1), .h = ui_grow(1));
            ui_item(&ax->ui.summary, .w = ui_grow(1));
        }
    }

    ui_layout_build(ui_modal_panel(&ax->tags.modal)) {
        ui_col(.gap = ui_gap_md, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_item(&ax->tags.asset_lbl, .w = ui_grow(1));
            ui_item(&ax->tags.input, .w = ui_grow(1));
            ui_spacer();
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_spacer();
                ui_item(&ax->tags.cancel);
                ui_item(&ax->tags.save);
            }
        }
    }
}
