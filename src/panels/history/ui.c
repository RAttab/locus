/* ui.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & types
// -----------------------------------------------------------------------------

constexpr unit panels_hist_default_w     = 260;
constexpr unit panels_hist_min_w         = 220;
constexpr unit panels_hist_max_w         = 440;
constexpr unit panels_hist_bm_max_h      = 102;
constexpr unit panels_hist_lane_dx       = 12;
constexpr unit panels_hist_lane_pad_x    = 12;
constexpr unit panels_hist_max_vis_lanes = 6;

enum panels_hist_menu_id : uint64_t
{
    panels_hist_menu_jump = 1,
    panels_hist_menu_bm_add,
    panels_hist_menu_bm_del,
};

struct panels_hist_row
{
    hist_id id;
    uint32_t lane;
    struct
    {
        uint32_t lane;
        int32_t row;
    } parent;
    bool on_active_spine;
    bool is_current;
    bool is_saved;
    bool has_bookmark;
    struct strbuf label;
    char row_id[24];
};

struct panels_hist_graph
{
    struct ui_scroll scroll;
    arr(struct panels_hist_row) rows;
    uint32_t max_lane;
    size_t current_row;
    size_t hover_row;
    bool ensure_current;
};

struct panels_history
{
    hist_id ctx_node;

    struct
    {
        hist_id target;
        ui_node wrap, list_node;
    } bm;

    struct panels_hist_graph graph;

    struct
    {
        struct ui_panel *panel;
        struct ui_button undo, redo;
        struct
        {
            struct ui_input in;
            struct ui_button add;
            struct ui_section sec;
            struct ui_list list;
        } bm;
        struct rect graph_rect;
    } ui;
};


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void panels_history_init_widgets(struct panels_history *hi, struct ui_panel *panel)
{
    *hi = (struct panels_history) {
        .bm = {
            .wrap = ui_node_nil,
            .list_node = ui_node_nil,
        },
        .graph = {
            .scroll = ui_scroll_new(ui_scroll_vert),
            .hover_row = SIZE_MAX,
        },
        .ui = {
            .panel = panel,
            .undo  = ui_button(.text = "Undo", .icon = icon_undo, .id = "hist_undo", .tooltip = "Undo", .cmd = chrome_cmd_edit_undo),
            .redo  = ui_button(.text = "Redo", .icon = icon_redo, .id = "hist_redo", .tooltip = "Redo", .cmd = chrome_cmd_edit_redo),
            .bm = {
                .in   = ui_input(.placeholder = "Bookmark name...", .max_len = hist_label_max, .id = "hist_bm_input"),
                .add  = ui_button(.text = "Bookmark", .icon = icon_bookmark, .id = "hist_bm_add", .tooltip = "Add bookmark", .cmd = chrome_cmd_history_bookmark),
                .sec  = ui_section_w(.text = "Bookmarks", .open = true, .id = "hist_bm_sec"),
                .list = ui_list(.id = "hist_bookmarks"),
            },
        },
    };
    panel->w.nav_keys = true;
    hi->graph.scroll.w.panel = panel;
    hi->graph.scroll.step = ui_row_h * 2;
}

static void panels_history_build_layout(struct panels_history *hi)
{
    ui_layout_build(hi->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&hi->ui.undo, .w = ui_grow(1));
                ui_item(&hi->ui.redo, .w = ui_grow(1));
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&hi->ui.bm.in, .w = ui_grow(1));
                ui_item(&hi->ui.bm.add);
            }
            ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true, .handle = &hi->bm.wrap) {
                ui_section(&hi->ui.bm.sec, .w = ui_grow(1), .gap = ui_gap_xs) {
                    hi->bm.list_node = ui_item(
                            &hi->ui.bm.list, .w = ui_grow(1), .h = ui_px(panels_hist_bm_max_h));
                }
            }
            ui_rule();
            ui_rect_slot(&hi->ui.graph_rect, .w = ui_grow(1), .h = ui_grow(1));
        }
    }
}
