/* ui.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & types
// -----------------------------------------------------------------------------

constexpr unit ux_hist_default_w   = 260;
constexpr unit ux_hist_min_w       = 220;
constexpr unit ux_hist_max_w       = 440;
constexpr unit ux_hist_bm_max_h    = 102;
constexpr unit ux_hist_lane_dx     = 12;
constexpr unit ux_hist_lane_pad_x  = 12;
constexpr unit ux_hist_max_vis_lanes = 6;

enum ux_hist_menu_id : uint64_t
{
    ux_hist_menu_jump = 1,
    ux_hist_menu_bm_add,
    ux_hist_menu_bm_del,
};

struct ux_hist_row
{
    hist_id id;
    uint32_t lane;
    uint32_t parent_lane;
    int32_t parent_row;
    bool on_active_spine;
    bool is_current;
    bool is_saved;
    bool has_bookmark;
    struct strbuf label;
    char row_id[24];
};

struct ux_hist_graph
{
    struct ui_scroll scroll;
    arr(struct ux_hist_row) rows;
    uint32_t max_lane;
    size_t current_row;
    size_t hover_row;
};

struct ux_history
{
    uint32_t last_hist_gen;
    bool pending_bm_focus;
    hist_id bm_target;
    hist_id ctx_node;

    ui_node bm_wrap;
    ui_node bm_list_node;

    struct ux_hist_graph graph;

    struct
    {
        struct ui_panel *panel;
        struct ui_button undo, redo;
        struct ui_input bm_input;
        struct ui_button bm_add;
        struct ui_section bm_sec;
        struct ui_list bookmarks;
        struct ui_sep sep_graph;
        struct rect graph_rect;
    } ui;
};


// -----------------------------------------------------------------------------
// widget & layout build
// -----------------------------------------------------------------------------

static void ux_history_init_widgets(struct ux_history *hi, struct ui_panel *panel)
{
    *hi = (struct ux_history) {
        .bm_wrap = ui_node_nil,
        .bm_list_node = ui_node_nil,
        .graph = {
            .scroll = ui_scroll_new(ui_scroll_vert),
            .hover_row = SIZE_MAX,
        },
        .ui = {
            .panel     = panel,
            .undo      = ui_button(.text = "Undo", .icon = icon_undo, .id = "hist_undo", .tooltip = "Undo", .cmd = ux_cmd_edit_undo),
            .redo      = ui_button(.text = "Redo", .icon = icon_redo, .id = "hist_redo", .tooltip = "Redo", .cmd = ux_cmd_edit_redo),
            .bm_input  = ui_input(.placeholder = "Bookmark name...", .max_len = hist_label_max, .id = "hist_bm_input"),
            .bm_add    = ui_button(.text = "Bookmark", .icon = icon_bookmark, .id = "hist_bm_add", .tooltip = "Add bookmark", .cmd = ux_cmd_history_bookmark),
            .bm_sec    = ui_section_w(.text = "Bookmarks", .open = true, .id = "hist_bm_sec"),
            .bookmarks = ui_list(.id = "hist_bookmarks"),
            .sep_graph = ui_sep(),
        },
    };
    hi->graph.scroll.w.panel = panel;
    hi->graph.scroll.step = ui_row_h * 2;
}

static void ux_history_build_layout(struct ux_history *hi)
{
    ui_layout_build(hi->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&hi->ui.undo, .w = ui_grow(1));
                ui_item(&hi->ui.redo, .w = ui_grow(1));
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&hi->ui.bm_input, .w = ui_grow(1));
                ui_item(&hi->ui.bm_add);
            }
            ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true, .handle = &hi->bm_wrap) {
                ui_section(&hi->ui.bm_sec, .w = ui_grow(1), .gap = ui_gap_xs) {
                    hi->bm_list_node = ui_item(
                            &hi->ui.bookmarks, .w = ui_grow(1), .h = ui_px(ux_hist_bm_max_h));
                }
            }
            ui_item(&hi->ui.sep_graph, .w = ui_grow(1));
            ui_rect_slot(&hi->ui.graph_rect, .w = ui_grow(1), .h = ui_grow(1));
        }
    }
}
