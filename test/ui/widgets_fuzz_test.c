/* widgets_fuzz_test.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static constexpr size_t widgets_fuzz_menu_max_depth = ui_menu_depth_cap;

static const struct rgba widgets_fuzz_presets[] = {
    { 0xE8, 0x9F, 0x3C, 0xFF },
    { 0x38, 0xBD, 0xF8, 0xFF },
    { 0xEB, 0x6B, 0x6B, 0x80 },
    { 0x4E, 0xCD, 0x93, 0xFF },
};

static const struct ui_dropdown_item widgets_fuzz_dd_items[] = {
    { .id = 1, .text = "Linear", .icon = icon_line },
    { .id = 2, .text = "Inverse Square", .icon = icon_light },
    { .id = 3, .text = "Disabled", .disabled = true },
    { .id = 4, .text = "Custom" },
};

struct widgets_fuzz_state
{
    struct ui_panel *panel;
    struct rect panel_area;

    struct ui_scroll scroll;
    struct ui_label lbl;
    struct ui_link link;
    struct ui_sep sep;
    struct ui_input input;
    struct ui_button btn_norm;
    struct ui_button btn_toggle;
    struct ui_checkbox cb;
    struct ui_slider sl_bounded;
    struct ui_slider sl_unbounded;
    struct ui_color color;
    struct ui_dropdown dropdown;
    struct ui_section section;
    struct ui_progress progress;
    unit split_w;
    struct ui_splitter splitter;
    struct ui_list list;
    struct ui_tree tree;
    struct ui_table table;
    struct ui_tabs tabs;

    struct ui_dialog *modal_confirm;
    struct ui_dialog *modal_danger;
    struct ui_dialog *modal_alert;

    int menu_owner;
    uint64_t next_id;
};

static void widgets_fuzz_build_layout(struct widgets_fuzz_state *s)
{
    ui_layout_build(s->panel) {
        ui_col(.gap = ui_gap_sm, .scroll = &s->scroll, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&s->btn_norm);
                ui_item(&s->btn_toggle);
                ui_item(&s->cb);
                ui_item(&s->link);
            }
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&s->lbl);
                ui_item(&s->input, .w = ui_grow(1));
            }
            ui_item(&s->sep);
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1)) {
                ui_item(&s->sl_bounded, .w = ui_grow(1));
                ui_item(&s->sl_unbounded, .w = ui_grow(1));
            }
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1)) {
                ui_item(&s->color);
                ui_item(&s->dropdown, .w = ui_grow(1));
            }
            ui_item(&s->progress, .w = ui_grow(1));
            ui_section(&s->section, .gap = ui_gap_sm, .w = ui_grow(1)) {
                ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_px(120)) {
                    ui_item(&s->list, .w = ui_px(s->split_w), .h = ui_grow(1));
                    ui_item(&s->splitter, .h = ui_grow(1));
                    ui_item(&s->tree, .w = ui_grow(1), .h = ui_grow(1));
                }
                ui_item(&s->table, .w = ui_grow(1), .h = ui_px(110));
                ui_item(&s->tabs, .w = ui_grow(1));
            }
        }
    }
}

static void widgets_fuzz_populate_list(struct widgets_fuzz_state *s)
{
    ui_list_clear(&s->list);
    strbuf_set_cstr(ui_list_add(&s->list, 101), "Alpha");
    strbuf_set_cstr(ui_list_add_opts(&s->list, 102,
            (struct ui_list_add_opts) { .icon = icon_folder }), "Beta");
    strbuf_set_cstr(ui_list_add_opts(&s->list, 103,
            (struct ui_list_add_opts) { .disabled = true }), "Gamma");
    strbuf_set_cstr(ui_list_add(&s->list, 104), "Delta");
    (void) ui_list_select(&s->list, 101);
}

static void widgets_fuzz_populate_tree(struct widgets_fuzz_state *s)
{
    ui_tree_clear(&s->tree);
    ui_tree_node r0 = ui_tree_index(&s->tree);
    strbuf_set_cstr(ui_tree_add_opts(&s->tree, ui_tree_node_nil, 201,
            (struct ui_tree_add_opts) { .icon = icon_folder }), "Scene");
    ui_tree_node c0 = ui_tree_index(&s->tree);
    strbuf_set_cstr(ui_tree_add(&s->tree, r0, 202), "Walls");
    strbuf_set_cstr(ui_tree_add(&s->tree, c0, 203), "North");
    strbuf_set_cstr(ui_tree_add(&s->tree, r0, 204), "Lights");
    (void) ui_tree_select(&s->tree, 202);
}

static void widgets_fuzz_populate_table(struct widgets_fuzz_state *s)
{
    ui_table_clear(&s->table);
    static const char *const names[5] = { "Wall", "Door", "Torch", "Pillar", "Stair" };
    static const char *const vals[5] = { "12", "4", "90", "18", "3" };
    for (size_t i = 0; i < 5; ++i) {
        struct ui_table_row_opts opts = {
            .icon = (i == 0) ? icon_folder : icon_nil,
            .disabled = (i == 2),
        };
        size_t row = ui_table_add_opts(&s->table, (uint64_t) (401 + i), opts);
        strbuf_set_cstr(ui_table_cell(&s->table, row, 0), names[i]);
        strbuf_set_cstr(ui_table_cell(&s->table, row, 1), vals[i]);
    }
    (void) ui_table_select(&s->table, 401);
}

static void widgets_fuzz_populate_tabs(struct widgets_fuzz_state *s)
{
    ui_tabs_clear(&s->tabs);
    strbuf_set_cstr(ui_tabs_add(&s->tabs, 301), "Plan");
    strbuf_set_cstr(ui_tabs_add_s(&s->tabs, 302, ui_st.status.warn), "2D");
    strbuf_set_cstr(ui_tabs_add(&s->tabs, 303), "3D");
    ui_tabs_select(&s->tabs, 301);
}

static void widgets_fuzz_init(struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    s->next_id = 1;
    s->panel_area = make_rect(40, 30, 520, 680);
    s->panel = test_fuzz_bool(fz)
        ? ui_panel_alloc_framed(rect_dim(s->panel_area), "Widgets")
        : ui_panel_alloc_title(rect_dim(s->panel_area), "Widgets");
    require_not_null(s->panel);
    if (s->panel->kind == ui_panel_framed) {
        ui_panel_set_resizable(s->panel, (struct ui_panel_resize_opts) {
            .edges = ui_panel_edge_all,
            .min = make_dim(240, 220),
            .max = make_dim(1200, 960),
        });
    }

    s->scroll = ui_scroll_new(ui_scroll_vert);
    s->lbl = ui_label(.text = "Name", .id = "lbl", .tooltip = "Label");
    s->link = ui_link(.text = "Reset", .id = "link", .tooltip = "Link");
    s->sep = ui_sep(.orient = ui_sep_hori);
    ui_widget_set_id(&s->sep, "sep");
    s->input = ui_input(.placeholder = "Type...", .value = "Map 1",
                        .id = "input", .tooltip = "Input");
    s->btn_norm = ui_button(.text = "Apply", .variant = ui_btn_primary,
                            .id = "btn_norm", .tooltip = "Apply");
    s->btn_toggle = ui_button(.text = "Snap", .toggle = true,
                              .checked = test_fuzz_bool(fz),
                              .id = "btn_tog", .tooltip = "Toggle");
    s->cb = ui_checkbox(.text = "Grid", .checked = test_fuzz_bool(fz),
                        .id = "cb", .tooltip = "Grid");
    s->sl_bounded = ui_slider(.value = 25.0, .min = 0.0, .max = 100.0,
                              .step = 1.0, .precision = 2, .unit = "px",
                              .id = "sl_b", .tooltip = "Bounded");
    s->sl_unbounded = ui_slider(.value = 0.0, .step = 0.5, .precision = 2,
                                .id = "sl_u", .tooltip = "Unbounded");
    s->color = ui_color(.value = make_rgba(0xE8, 0x9F, 0x3C, 0xCC),
                        .alpha = true, .show_hex = true,
                        .presets = widgets_fuzz_presets,
                        .presets_len = array_len(widgets_fuzz_presets),
                        .id = "color", .tooltip = "Color");
    s->dropdown = ui_dropdown(.items = widgets_fuzz_dd_items,
                              .len = array_len(widgets_fuzz_dd_items),
                              .selected = 1, .placeholder = "Pick...",
                              .id = "dd", .tooltip = "Mode");
    s->section = ui_section_w(.text = "Details", .open = true,
                              .id = "sec", .tooltip = "Section");
    s->progress = ui_progress(.value = 0.4f, .id = "prog", .tooltip = "Progress");
    s->split_w = 140;
    s->splitter = ui_splitter(.dir = ui_dir_row, .target = &s->split_w,
                              .min = 40, .max = 300, .reset_val = 140,
                              .id = "split", .tooltip = "Split");
    s->list = ui_list(.id = "list", .tooltip = "List");
    s->tree = ui_tree(.id = "tree", .tooltip = "Tree");

    const struct ui_table_col tcols[] = {
        { .title = "Layer", .w = ui_grow(1), .sortable = true },
        { .title = "Count", .w = ui_px(64), .align = ui_table_right, .sortable = true, .mono = true },
    };
    s->table = ui_table(.cols = tcols, .cols_len = array_len(tcols),
                        .sort_col = 0, .sort_dir = ui_table_sort_asc,
                        .id = "table", .tooltip = "Table");
    s->tabs = ui_tabs(.closable = true, .id = "tabs", .tooltip = "Tabs");

    widgets_fuzz_populate_list(s);
    widgets_fuzz_populate_tree(s);
    widgets_fuzz_populate_table(s);
    widgets_fuzz_populate_tabs(s);

    s->modal_confirm = ui_dialog_alloc_confirm("Confirm", "Apply changes?", "Apply");
    s->modal_danger = ui_dialog_alloc_danger("Delete", "Remove selected?", "Delete");
    s->modal_alert = ui_dialog_alloc_alert("Alert", "Nested alert!");

    widgets_fuzz_build_layout(s);

    render_clear();
    ui_panel_render(s->panel, s->panel_area);
    render_clear();
}

static void widgets_fuzz_frame(struct widgets_fuzz_state *s)
{
    ui_overlay_event();

    if (ui_panel_event(s->panel) == ui_panel_ev_nil) {
        (void) ui_link_event(&s->link);
        (void) ui_input_event(&s->input);
        (void) ui_button_event(&s->btn_norm);
        (void) ui_button_event(&s->btn_toggle);
        (void) ui_checkbox_event(&s->cb);
        (void) ui_slider_event(&s->sl_bounded);
        (void) ui_slider_event(&s->sl_unbounded);
        (void) ui_color_event(&s->color);
        (void) ui_dropdown_event(&s->dropdown);
        if (ui_splitter_event(&s->splitter))
            ui_node_set_w(s->list.w.tree, s->list.w.node, ui_px(s->split_w));
        (void) ui_list_event(&s->list);
        (void) ui_tree_event(&s->tree);
        (void) ui_table_event(&s->table);
        (void) ui_tabs_event(&s->tabs);
        ui_panel_event_consume(s->panel);
        if (s->panel->visible) s->panel_area = s->panel->w.r;
    }
    ui_layout_hover_tooltip(&s->panel->layout);

    (void) ui_dialog_event(s->modal_confirm);
    (void) ui_dialog_event(s->modal_danger);
    (void) ui_dialog_event(s->modal_alert);
    (void) ui_menu_poll(&s->menu_owner);

    render_clear();
    ui_panel_render(s->panel, s->panel_area);
    ui_overlay_render();
    ui_tooltip_render();
    ui_test_check_render_flush(test_loc_here());
    ev_inject_reset();
}

static struct ui_widget *widgets_fuzz_pick_widget(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    struct ui_widget *all[] = {
        &s->lbl.w,
        &s->link.w,
        &s->sep.w,
        &s->input.w,
        &s->btn_norm.w,
        &s->btn_toggle.w,
        &s->cb.w,
        &s->sl_bounded.w,
        &s->sl_unbounded.w,
        &s->color.w,
        &s->dropdown.w,
        &s->section.w,
        &s->progress.w,
        &s->splitter.w,
        &s->list.w,
        &s->tree.w,
        &s->table.w,
        &s->tabs.w,
    };
    return all[test_fuzz_index(fz, array_len(all))];
}

static struct pos widgets_fuzz_rect_pt(struct test_fuzz *fz, struct rect r)
{
    if (r.w <= 0 || r.h <= 0)
        return make_pos(r.x, r.y);

    unit dx = (unit) test_fuzz_range(fz, 0, (uint64_t) (r.w - 1));
    unit dy = (unit) test_fuzz_range(fz, 0, (uint64_t) (r.h - 1));
    if (test_fuzz_chance(fz, 1, 2)) {
        dx = r.w / 2;
        dy = r.h / 2;
    }
    return make_pos(r.x + dx, r.y + dy);
}

static struct pos widgets_fuzz_pick_pos(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    static constexpr uint32_t weights[] = { 4, 3, 2, 1 };
    switch (test_fuzz_pick(fz, weights, array_len(weights)))
    {
    case 0: {
        struct ui_widget *w = widgets_fuzz_pick_widget(fz, s);
        if (w == &s->color.w && test_fuzz_bool(fz)) {
            struct rect sw = ui_color_swatch_rect(&s->color);
            if (!rect_is_nil(sw)) return widgets_fuzz_rect_pt(fz, sw);
        }
        if (w == &s->table.w && test_fuzz_bool(fz)) {
            size_t col = test_fuzz_index(fz, s->table.cols_len);
            struct rect hr = ui_table_header_rect(&s->table, col);
            if (!rect_is_nil(hr)) return widgets_fuzz_rect_pt(fz, hr);
        }
        return widgets_fuzz_rect_pt(fz, w->r);
    }
    case 1: {
        if (ui_menu_is_open(nullptr)) {
            size_t d = test_fuzz_index(fz, widgets_fuzz_menu_max_depth);
            struct rect mr = ui_menu_rect(d);
            if (!rect_is_nil(mr)) return widgets_fuzz_rect_pt(fz, mr);
            mr = ui_menu_rect(0);
            if (!rect_is_nil(mr)) return widgets_fuzz_rect_pt(fz, mr);
        }
        if (ui_color_is_open(nullptr)) {
            struct rect pop = ui_color_popover_rect();
            if (!rect_is_nil(pop)) return widgets_fuzz_rect_pt(fz, pop);
        }
        if (ui_dialog_is_open(s->modal_alert)) {
            struct rect r = test_fuzz_bool(fz)
                ? ui_dialog_btn_rect(s->modal_alert, ui_dialog_ok)
                : ui_dialog_rect(s->modal_alert);
            if (!rect_is_nil(r)) return widgets_fuzz_rect_pt(fz, r);
        }
        if (ui_dialog_is_open(s->modal_danger)) {
            enum ui_dialog_res res = test_fuzz_bool(fz) ? ui_dialog_ok : ui_dialog_cancel;
            struct rect r = test_fuzz_bool(fz)
                ? ui_dialog_btn_rect(s->modal_danger, res)
                : ui_dialog_rect(s->modal_danger);
            if (!rect_is_nil(r)) return widgets_fuzz_rect_pt(fz, r);
        }
        if (ui_dialog_is_open(s->modal_confirm)) {
            enum ui_dialog_res res = test_fuzz_bool(fz) ? ui_dialog_ok : ui_dialog_cancel;
            struct rect r = test_fuzz_bool(fz)
                ? ui_dialog_btn_rect(s->modal_confirm, res)
                : ui_dialog_rect(s->modal_confirm);
            if (!rect_is_nil(r)) return widgets_fuzz_rect_pt(fz, r);
        }
        return widgets_fuzz_rect_pt(fz, s->panel_area);
    }
    case 2: {
        struct rect cr = ui_panel_close_rect(s->panel);
        if (!rect_is_nil(cr) && test_fuzz_chance(fz, 1, 5))
            return widgets_fuzz_rect_pt(fz, cr);
        if (test_fuzz_chance(fz, 1, 3)) {
            // Titlebar point for move drag.
            return make_pos(
                    s->panel_area.x + locus_min((unit) 40, s->panel_area.w / 2),
                    s->panel_area.y + locus_min((unit) 10, s->panel_area.h / 2));
        }
        if (test_fuzz_chance(fz, 1, 3)) {
            // Panel bottom-right / right / bottom edge for resize drag.
            return make_pos(
                    s->panel_area.x + s->panel_area.w - 1,
                    s->panel_area.y + (test_fuzz_bool(fz) ? s->panel_area.h - 1 : s->panel_area.h / 2));
        }
        return widgets_fuzz_rect_pt(fz, s->panel_area);
    }
    default: {
        return make_pos(
                (unit) test_fuzz_irange(fz, -40, 1960),
                (unit) test_fuzz_irange(fz, -40, 1120));
    }
    }
}

static enum ev_mods widgets_fuzz_rand_mods(struct test_fuzz *fz)
{
    enum ev_mods mods = ev_mods_nil;
    if (test_fuzz_chance(fz, 1, 4)) mods |= ev_mods_shift;
    if (test_fuzz_chance(fz, 1, 4)) mods |= ev_mods_ctrl;
    if (test_fuzz_chance(fz, 1, 6)) mods |= ev_mods_alt;
    if (test_fuzz_chance(fz, 1, 6)) mods |= ev_mods_caps_lock;
    return mods;
}

static void widgets_fuzz_op_mouse_click(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    struct pos p = widgets_fuzz_pick_pos(fz, s);
    ev_inject_mouse(p, true);

    if (test_fuzz_chance(fz, 4, 5)) {
        static constexpr enum ev_button_code btns[] = {
            ev_button_left, ev_button_right, ev_button_middle,
        };
        enum ev_button_code btn = btns[test_fuzz_index(fz, array_len(btns))];
        enum ev_mods mods = widgets_fuzz_rand_mods(fz);
        uint8_t clicks = test_fuzz_chance(fz, 1, 4) ? 2 : 1;

        if (test_fuzz_chance(fz, 2, 3)) {
            ev_inject_button_clicks(btn, ev_state_down, mods, clicks);
            widgets_fuzz_frame(s);
            if (test_fuzz_chance(fz, 3, 4)) {
                ev_inject_mouse(p, true);
                ev_inject_button_clicks(btn, ev_state_up, mods, clicks);
                widgets_fuzz_frame(s);
            }
            return;
        }

        enum ev_state st = test_fuzz_bool(fz) ? ev_state_down : ev_state_up;
        ev_inject_button_clicks(btn, st, mods, clicks);
    }

    widgets_fuzz_frame(s);
}

static void widgets_fuzz_op_drag(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    struct pos start = widgets_fuzz_pick_pos(fz, s);
    unit dx = (unit) test_fuzz_irange(fz, -240, 240);
    unit dy = (unit) test_fuzz_irange(fz, -180, 180);
    enum ev_mods mods = widgets_fuzz_rand_mods(fz);

    ev_inject_mouse(start, true);
    ev_inject_button(ev_button_left, ev_state_down, mods);
    widgets_fuzz_frame(s);

    ev_inject_mouse(make_pos(start.x + dx / 2, start.y + dy / 2), true);
    widgets_fuzz_frame(s);

    if (test_fuzz_chance(fz, 1, 5)) {
        struct ui_widget *w = widgets_fuzz_pick_widget(fz, s);
        if (test_fuzz_bool(fz)) ui_widget_visible(w, test_fuzz_bool(fz));
        else ui_widget_disabled(w, test_fuzz_bool(fz));
        if (test_fuzz_chance(fz, 1, 4)) {
            ui_panel_hide(s->panel);
            widgets_fuzz_frame(s);
            ui_panel_show(s->panel);
        }
    }

    ev_inject_mouse(make_pos(start.x + dx, start.y + dy), true);
    ev_inject_button(ev_button_left, ev_state_up, mods);
    widgets_fuzz_frame(s);
}

static void widgets_fuzz_op_scroll(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    static constexpr double deltas[] = {
        -3.0, -1.0, 0.0, 1.0, 3.0, -1e4, 1e4, -1e9, 1e9, NAN, INFINITY, -INFINITY,
    };

    ev_inject_mouse(widgets_fuzz_pick_pos(fz, s), true);
    double dx = deltas[test_fuzz_index(fz, array_len(deltas))];
    double dy = deltas[test_fuzz_index(fz, array_len(deltas))];
    ev_inject_scroll(dx, dy);
    widgets_fuzz_frame(s);
}

static void widgets_fuzz_op_keys_and_text(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    static constexpr uint16_t keys[] = {
        ev_key_tab,
        ev_key_escape,
        ev_key_return,
        ev_key_space,
        ev_key_left,
        ev_key_right,
        ev_key_up,
        ev_key_down,
        ev_key_home,
        ev_key_end,
        ev_key_page_up,
        ev_key_page_down,
        ev_key_backspace,
        ev_key_delete,
        'c',
        'v',
        'x',
    };

    size_t count = (size_t) test_fuzz_range(fz, 1, 4);
    for (size_t i = 0; i < count; ++i) {
        if (test_fuzz_bool(fz)) {
            uint16_t key = keys[test_fuzz_index(fz, array_len(keys))];
            enum ev_mods mods = widgets_fuzz_rand_mods(fz);
            if (key == ev_key_tab && test_fuzz_bool(fz))
                mods = test_fuzz_bool(fz) ? ev_mods_shift : ev_mods_nil;
            enum ev_state st = test_fuzz_chance(fz, 1, 5)
                ? ev_state_repeat : ev_state_down;
            ev_inject_key(key, st, mods);
        }
        else {
            uint32_t cp = test_fuzz_chance(fz, 1, 2)
                ? (uint32_t) test_fuzz_range(fz, 0x20, 0x7E)
                : test_fuzz_utf8_cp(fz);
            ev_inject_text(cp);
        }
    }

    widgets_fuzz_frame(s);
}

static void widgets_fuzz_menu_fill(
        struct test_fuzz *fz, struct widgets_fuzz_state *s, size_t depth)
{
    static const char *const names[] = {
        "Open", "Rename", "Duplicate", "Inspect", "Reset", "Delete",
    };

    size_t n = (size_t) test_fuzz_range(fz, 1, 5);
    for (size_t i = 0; i < n; ++i) {
        if (test_fuzz_chance(fz, 1, 5)) {
            ui_menu_sep();
            continue;
        }
        if (depth + 1 < widgets_fuzz_menu_max_depth && test_fuzz_chance(fz, 1, 3)) {
            if (ui_menu_sub_begin("More", icon_layers)) {
                widgets_fuzz_menu_fill(fz, s, depth + 1);
                ui_menu_sub_end();
            }
            continue;
        }

        uint64_t id = s->next_id++;
        bool dis = test_fuzz_chance(fz, 1, 4);
        bool chk = test_fuzz_chance(fz, 1, 4);
        bool rad = chk && test_fuzz_bool(fz);
        bool dng = test_fuzz_chance(fz, 1, 5);
        enum icon_id ic = test_fuzz_bool(fz) ? icon_copy : icon_nil;
        struct ui_shortcut sc = test_fuzz_bool(fz)
            ? make_ui_shortcut('a', ev_mods_ctrl)
            : ui_shortcut_nil();
        ui_menu_item(id,
                .text = names[test_fuzz_index(fz, array_len(names))],
                .icon = ic,
                .shortcut = sc,
                .disabled = dis,
                .checked = chk,
                .radio = rad,
                .danger = dng);
    }
}

static void widgets_fuzz_op_context_menu(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    uint64_t mode = test_fuzz_range(fz, 0, 2);
    if (mode == 0) {
        struct pos pos = widgets_fuzz_pick_pos(fz, s);
        ui_menu_begin(&s->menu_owner, pos);
        widgets_fuzz_menu_fill(fz, s, 0);
        ui_menu_open();
    }
    else if (mode == 1) {
        ui_menu_close_popup();
    }
    else {
        (void) ui_menu_is_open(&s->menu_owner);
        (void) ui_menu_poll(&s->menu_owner);
    }

    widgets_fuzz_frame(s);
}

static void widgets_fuzz_op_modals(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 6))
    {
    case 0: { ui_dialog_open(s->modal_confirm); break; }
    case 1: { ui_dialog_open(s->modal_danger); break; }
    case 2: { ui_dialog_open(s->modal_alert); break; }
    case 3: { ui_dialog_close(s->modal_alert); break; }
    case 4: { ui_dialog_close(s->modal_danger); break; }
    case 5: { ui_dialog_close(s->modal_confirm); break; }
    default: {
        // Simultaneous modal + context menu + color popover stacking.
        ui_dialog_open(s->modal_confirm);
        ui_menu_begin(&s->menu_owner, make_pos(220, 220));
        widgets_fuzz_menu_fill(fz, s, 0);
        ui_menu_open();
        struct rect sw = ui_color_swatch_rect(&s->color);
        if (!rect_is_nil(sw)) {
            ev_inject_mouse(ui_test_rect_mid(sw), true);
            ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
            (void) ui_color_event(&s->color);
            ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
            (void) ui_color_event(&s->color);
            ev_inject_reset();
        }
        break;
    }
    }

    widgets_fuzz_frame(s);
}

static void widgets_fuzz_op_panel_resize_render(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    if (test_fuzz_bool(fz)) {
        unit w = (unit) test_fuzz_range(fz, 120, 960);
        unit h = (unit) test_fuzz_range(fz, 120, 780);
        ui_panel_resize(s->panel, make_dim(w, h));
        s->panel_area.w = s->panel->w.w;
        s->panel_area.h = s->panel->w.h;
    }
    if (test_fuzz_chance(fz, 1, 4)) {
        enum ui_panel_edge edges = test_fuzz_bool(fz)
            ? ui_panel_edge_all : ui_panel_edge_none;
        ui_panel_set_resizable(s->panel, (struct ui_panel_resize_opts) {
            .edges = edges,
            .min = make_dim(220, 200),
            .max = make_dim(1200, 960),
        });
    }

    widgets_fuzz_frame(s);

    // Double-render idempotency and widget measure checks.
    struct rect content0 = s->panel->content;
    struct rect in0 = s->input.w.r;
    struct rect tbl0 = s->table.w.r;
    render_clear();
    ui_panel_render(s->panel, s->panel_area);
    ui_overlay_render();
    ui_tooltip_render();
    ui_test_check_render_flush(test_loc_here());
    expect(rect_eq(s->panel->content, content0));
    expect(rect_eq(s->input.w.r, in0));
    expect(rect_eq(s->table.w.r, tbl0));

    ui_test_check_measure(test_loc_here(), widgets_fuzz_pick_widget(fz, s));
}

static void widgets_fuzz_op_burst(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    struct pos p = widgets_fuzz_pick_pos(fz, s);
    ev_inject_mouse(p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ev_inject_scroll(0.0, (double) test_fuzz_irange(fz, -3, 3));
    ev_inject_key(ev_key_tab, ev_state_down,
                  test_fuzz_bool(fz) ? ev_mods_shift : ev_mods_nil);
    ev_inject_text((uint32_t) test_fuzz_range(fz, 'a', 'z'));
    widgets_fuzz_frame(s);
}

static void widgets_fuzz_op_mutate_slider(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    static constexpr double vals[] = {
        0.0, -50.0, 50.0, 200.0, 1e12, -1e12, 1e300, -1e300, NAN, INFINITY, -INFINITY,
    };

    struct ui_slider *sl = test_fuzz_bool(fz) ? &s->sl_bounded : &s->sl_unbounded;
    if (test_fuzz_chance(fz, 1, 3)) {
        double a = vals[test_fuzz_index(fz, array_len(vals))];
        double b = vals[test_fuzz_index(fz, array_len(vals))];
        double st = vals[test_fuzz_index(fz, array_len(vals))];
        if (isfinite(a) && isfinite(b) && b > a) {
            sl->has_range = true;
            sl->min = a;
            sl->max = b;
            sl->value = locus_bound(sl->value, sl->min, sl->max);
        }
        else if (test_fuzz_bool(fz)) {
            sl->has_range = false;
            sl->min = 0.0;
            sl->max = 0.0;
        }
        if (st > 0.0 && isfinite(st)) sl->step = st;
    }

    double v = vals[test_fuzz_index(fz, array_len(vals))];
    ui_slider_set(sl, v);

    // Also exercise ui_slider_new() directly with raw NaN/Inf/extreme bounds.
    struct ui_slider probe = ui_slider(
            .value = vals[test_fuzz_index(fz, array_len(vals))],
            .min = vals[test_fuzz_index(fz, array_len(vals))],
            .max = vals[test_fuzz_index(fz, array_len(vals))],
            .step = vals[test_fuzz_index(fz, array_len(vals))]);
    double pv = ui_slider_value(&probe);
    expect(isfinite(pv));
    if (probe.has_range) {
        expect_ge(pv, probe.min);
        expect_le(pv, probe.max);
    }
    ui_slider_free(&probe);

    widgets_fuzz_frame(s);
}

static void widgets_fuzz_op_mutate_widgets(
        struct test_fuzz *fz, struct widgets_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 7))
    {
    case 0: {
        ui_dropdown_clear(&s->dropdown);
        size_t n = (size_t) test_fuzz_range(fz, 0, 4);
        for (size_t i = 0; i < n; ++i) {
            uint64_t id = (uint64_t) (i + 1);
            ui_dropdown_add(&s->dropdown, (struct ui_dropdown_item) {
                .id = id,
                .text = (i & 1) ? "Opt Odd" : "Opt Even",
                .disabled = test_fuzz_chance(fz, 1, 4),
            });
        }
        (void) ui_dropdown_select(&s->dropdown, test_fuzz_range(fz, 0, 5));
        break;
    }
    case 1: {
        if (test_fuzz_bool(fz)) widgets_fuzz_populate_list(s);
        else {
            ui_list_clear(&s->list);
            if (test_fuzz_bool(fz))
                strbuf_set_cstr(ui_list_add(&s->list, 1), "Only");
        }
        break;
    }
    case 2: {
        if (test_fuzz_bool(fz)) widgets_fuzz_populate_tree(s);
        else ui_tree_clear(&s->tree);
        break;
    }
    case 3: {
        if (test_fuzz_bool(fz)) widgets_fuzz_populate_table(s);
        else ui_table_set_sort(&s->table, test_fuzz_index(fz, s->table.cols_len),
                (enum ui_table_sort_dir) test_fuzz_range(fz, 0, 2));
        break;
    }
    case 4: {
        if (test_fuzz_bool(fz)) widgets_fuzz_populate_tabs(s);
        else {
            uint64_t id = s->next_id++;
            strbuf_set_cstr(ui_tabs_add(&s->tabs, id), "Extra");
            ui_tabs_select(&s->tabs, id);
        }
        break;
    }
    case 5: {
        static constexpr float pvals[] = { -1.0f, 0.0f, 0.5f, 1.5f, NAN, INFINITY };
        ui_progress_set(&s->progress, pvals[test_fuzz_index(fz, array_len(pvals))]);
        ui_color_set(&s->color, make_rgba(
                (uint8_t) test_fuzz_range(fz, 0, 255),
                (uint8_t) test_fuzz_range(fz, 0, 255),
                (uint8_t) test_fuzz_range(fz, 0, 255),
                (uint8_t) test_fuzz_range(fz, 0, 255)));
        break;
    }
    case 6: {
        if (test_fuzz_bool(fz)) ui_input_set(&s->input, "Updated 123");
        else ui_input_clear(&s->input);
        break;
    }
    default: {
        struct ui_widget *w = widgets_fuzz_pick_widget(fz, s);
        switch (test_fuzz_range(fz, 0, 4))
        {
        case 0: { ui_widget_visible(w, test_fuzz_bool(fz)); break; }
        case 1: { ui_widget_disabled(w, test_fuzz_bool(fz)); break; }
        case 2: { ui_section_set_open(&s->section, test_fuzz_bool(fz)); break; }
        case 3: {
            if (s->panel->visible) ui_panel_hide(s->panel);
            else ui_panel_show(s->panel);
            break;
        }
        default: { ui_focus_acquire(s->panel, w); break; }
        }
        break;
    }
    }

    widgets_fuzz_frame(s);
}

static void widgets_fuzz_check_scroll(const struct ui_scroll *sc)
{
    expect_ge(sc->x.off, 0);
    expect_ge(sc->y.off, 0);
    expect_le(sc->x.off, ui_scroll_max_x(sc));
    expect_le(sc->y.off, ui_scroll_max_y(sc));
}

static void widgets_fuzz_check_invariants(
        struct test_loc loc, struct widgets_fuzz_state *s)
{
    test_scope_push(loc, "panel_vis=%d modal=(%d,%d,%d) menu=%d",
                    s->panel->visible,
                    ui_dialog_is_open(s->modal_confirm),
                    ui_dialog_is_open(s->modal_danger),
                    ui_dialog_is_open(s->modal_alert),
                    ui_menu_is_open(nullptr));

    ui_test_check_globals(loc);

    bool any_modal = ui_dialog_is_open(s->modal_confirm) ||
                     ui_dialog_is_open(s->modal_danger) ||
                     ui_dialog_is_open(s->modal_alert);
    expect_eq(ui_overlay_has_modal(), any_modal);

    if (ui_overlay_has_modal() && !ui_menu_is_open(nullptr) &&
        !ui_color_is_open(nullptr) && ui_focus_panel()) {
        expect(!ui_overlay_blocks_panel(ui_focus_panel()));
    }

    widgets_fuzz_check_scroll(&s->scroll);
    widgets_fuzz_check_scroll(&s->list.scroll);
    widgets_fuzz_check_scroll(&s->tree.scroll);
    widgets_fuzz_check_scroll(&s->table.scroll);

    expect_le(s->input.carret, s->input.buf.len);
    expect_le(s->input.anchor, s->input.buf.len);
    expect_ge(s->input.scroll_x, 0);

    double vb = ui_slider_value(&s->sl_bounded);
    expect(isfinite(vb));
    if (s->sl_bounded.has_range) {
        expect_ge(vb, s->sl_bounded.min);
        expect_le(vb, s->sl_bounded.max);
    }

    double vu = ui_slider_value(&s->sl_unbounded);
    expect(isfinite(vu));

    test_scope_pop();
}

static void t_widgets_fuzz(void)
{
    static const test_fuzz_op_t(struct widgets_fuzz_state) ops[] = {
        { 4, "mouse_click",    widgets_fuzz_op_mouse_click },
        { 3, "drag",           widgets_fuzz_op_drag },
        { 2, "scroll",         widgets_fuzz_op_scroll },
        { 4, "keys_text",      widgets_fuzz_op_keys_and_text },
        { 3, "context_menu",   widgets_fuzz_op_context_menu },
        { 2, "modals",         widgets_fuzz_op_modals },
        { 2, "panel_resize",   widgets_fuzz_op_panel_resize_render },
        { 2, "burst",          widgets_fuzz_op_burst },
        { 2, "mutate_slider",  widgets_fuzz_op_mutate_slider },
        { 3, "mutate_widgets", widgets_fuzz_op_mutate_widgets },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_clipboard_clear();
        ui_focus_reset();
        ui_tooltip_unset();

        struct widgets_fuzz_state s = {0};
        widgets_fuzz_init(&fz, &s);
        widgets_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 10, 48, widgets_fuzz_check_invariants);

        ui_dialog_free(s.modal_alert);
        ui_dialog_free(s.modal_danger);
        ui_dialog_free(s.modal_confirm);
        ui_menu_close_popup();
        ui_panel_free(s.panel);
        ui_tooltip_unset();
        ui_clipboard_clear();
        ev_inject_reset();
        render_clear();
        ui_test_check_teardown(test_loc_here());
    }

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case widgets_fuzz_tests[] = {
    test_fuzz_case(widgets_fuzz),
};
