/* ux_test.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// parse & lookup
// -----------------------------------------------------------------------------

static void t_ux_slot_and_view_parse(void)
{
    expect_eq(ux_slot_parse(str_lit("back")), ux_slot_back);
    expect_eq(ux_slot_parse(str_lit("right")), ux_slot_right);
    expect_eq(ux_slot_parse(str_lit("left")), ux_slot_left);
    expect_eq(ux_slot_parse(str_lit("nil")), ux_slot_nil);
    expect_eq(ux_slot_parse(str_lit("")), ux_slot_nil);
    expect_eq(ux_slot_parse(str_lit("unknown")), ux_slot_nil);

    static const enum ux_slot slots[] = { ux_slot_back, ux_slot_right, ux_slot_left };
    for (size_t i = 0; i < array_len(slots); ++i)
        expect_eq(ux_slot_parse(make_str_cstr(ux_slot_str(slots[i]))), slots[i]);

    expect_eq(ux_view_parse(str_lit("rail")), ux_view_rail);
    expect_eq(ux_view_parse(str_lit("status")), ux_view_status);
    expect_eq(ux_view_parse(str_lit("editor")), ux_view_editor);
    expect_eq(ux_view_parse(str_lit("showcase")), ux_view_showcase);
    expect_eq(ux_view_parse(str_lit("assets")), ux_view_assets);
    expect_eq(ux_view_parse(str_lit("light")), ux_view_light);
    expect_eq(ux_view_parse(str_lit("shortcuts")), ux_view_shortcuts);
    expect_eq(ux_view_parse(str_lit("nil")), ux_view_nil);
    expect_eq(ux_view_parse(str_lit("")), ux_view_nil);
    expect_eq(ux_view_parse(str_lit("unknown")), ux_view_nil);

    for (enum ux_view v = 1; v < ux_view_len; ++v)
        expect_eq(ux_view_parse(make_str_cstr(ux_view_str(v))), v);
}

static void t_ux_fixed_chrome_visibility(void)
{
    ux_test_begin();
    engine_step();

    struct pos p = {0};
    expect(ux_elem_pos(ux_view_rail, str_lit("panel"), &p));
    expect(!rect_is_nil(ux_elem_rect(ux_view_rail, str_lit("panel"))));
    expect(ux_elem_pos(ux_view_status, str_lit("panel"), &p));

    // Hiding fixed-chrome view must hide panel without touching ux.slots[].
    ux_hide(ux_view_rail);
    expect(rect_is_nil(ux_elem_rect(ux_view_rail, str_lit("panel"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_rail, str_lit("menu_btn"))));
    expect(!ux_elem_pos(ux_view_rail, str_lit("menu_btn"), &p));

    // Repeated hide is safe.
    ux_hide(ux_view_rail);
    expect(!ux_elem_pos(ux_view_rail, str_lit("panel"), &p));

    // Showing fixed-chrome view restores visibility without OOB slot writes.
    ux_show(ux_view_rail);
    ux_show(ux_view_rail);
    engine_step();
    expect(ux_elem_pos(ux_view_rail, str_lit("menu_btn"), &p));

    // Toggle flips fixed-chrome visibility cleanly.
    ux_toggle(ux_view_rail);
    expect(!ux_elem_pos(ux_view_rail, str_lit("panel"), &p));
    ux_toggle(ux_view_rail);
    engine_step();
    expect(ux_elem_pos(ux_view_rail, str_lit("panel"), &p));

    // ux_reset restores fixed-chrome views and clears cursor_panel.
    ux_hide(ux_view_rail);
    ux_reset();
    expect_null(ux_cursor_panel());
    engine_step();
    expect(ux_elem_pos(ux_view_rail, str_lit("panel"), &p));

    ux_test_end();
}

static void t_ux_elem_lookup(void)
{
    ux_test_begin();
    engine_step();

    struct rect panel = ux_elem_rect(ux_view_rail, str_lit("panel"));
    struct rect panel_empty = ux_elem_rect(ux_view_rail, str_lit(""));
    struct rect r_menu = ux_elem_rect(ux_view_rail, str_lit("menu_btn"));
    struct rect r_sel = ux_elem_rect(ux_view_rail, str_lit("tool_select"));
    struct rect r_wall = ux_elem_rect(ux_view_rail, str_lit("tool_wall"));
    struct rect r_map = ux_elem_rect(ux_view_rail, str_lit("drawer_map"));
    struct rect r_assets = ux_elem_rect(ux_view_rail, str_lit("drawer_assets"));

    expect(rect_eq(panel, panel_empty));
    expect_eq(panel.w, ui_rail_w);
    expect_eq(panel.h, 800 - ui_status_h);

    expect_gt(r_menu.w, 0);
    expect_gt(r_sel.w, 0);
    expect_gt(r_wall.w, 0);
    expect_gt(r_map.w, 0);
    expect_gt(r_assets.w, 0);
    expect_lt(r_menu.y, r_sel.y);
    expect_lt(r_sel.y, r_wall.y);
    expect_lt(r_wall.y, r_map.y);
    expect_lt(r_map.y, r_assets.y);
    expect(rect_contains(panel, rect_pos(r_menu)));
    expect(rect_contains(panel, rect_pos(r_sel)));
    expect(rect_contains(panel, rect_pos(r_wall)));
    expect(rect_contains(panel, rect_pos(r_map)));
    expect(rect_contains(panel, rect_pos(r_assets)));

    struct pos p_menu = {0};
    expect(ux_elem_pos(ux_view_rail, str_lit("menu_btn"), &p_menu));
    expect_eq(p_menu.x, r_menu.x + r_menu.w / 2);
    expect_eq(p_menu.y, r_menu.y + r_menu.h / 2);

    // ux_elem_list enumerates all visible elements and skips hidden/invalid views.
    ui_id_arr rail_ids = {0};
    ux_elem_list(ux_view_rail, &rail_ids);
    expect_eq(rail_ids.len, 14U);
    for (size_t i = 0; i < rail_ids.len; ++i)
        expect(!rect_is_nil(ux_elem_rect(ux_view_rail, make_str_cstr(rail_ids.v[i]))));
    arr_clear(&rail_ids);
    ux_elem_list(ux_view_nil, &rail_ids);
    ux_elem_list(ux_view_map, &rail_ids);
    expect_eq(rail_ids.len, 0U);
    ux_elem_list(ux_view_editor, &rail_ids);
    expect_eq(rail_ids.len, 1U);
    expect_str_eq(rail_ids.v[0], "canvas");
    arr_free(&rail_ids);

    // Status bar exposes panel + level/layer/coords/6 toggles/zoom + center.
    struct rect st_panel = ux_elem_rect(ux_view_status, str_lit("panel"));
    expect_eq(st_panel.y, 800 - ui_status_h);
    expect_eq(st_panel.h, ui_status_h);
    expect(!rect_is_nil(ux_elem_rect(ux_view_status, str_lit("status_level"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_status, str_lit("status_layer"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_status, str_lit("status_zoom"))));

    // Invalid/unregistered views & unknown elements return nil/false.
    expect(rect_is_nil(ux_elem_rect(ux_view_nil, str_lit("menu"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_len, str_lit("menu"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_map, str_lit("panel"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_editor, str_lit("panel"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_rail, str_lit("bogus"))));
    expect(!ux_elem_pos(ux_view_rail, str_lit("bogus"), &p_menu));

    ux_test_end();
}

static void t_ux_showcase_visibility_and_elem(void)
{
    ux_test_begin();
    engine_step();

    // Left/right drawers start closed and editor occupies ux_slot_back.
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    expect_eq(ux_slot(ux_slot_back), ux_view_editor);

    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();
    expect_eq(ux_slot(ux_slot_left), ux_view_showcase);

    struct rect panel = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    expect_gt(panel.w, 0);
    expect_gt(panel.h, 0);

    static const char *const elems[] = {
        "tabs", "tab_inspector", "tab_lists", "tab_dialogs",
        "sec_light", "name", "falloff", "radius", "offset", "color", "color_swatch",
        "shadows", "hard_edges", "apply", "reset", "bake",
        "sec_export", "progress", "busy", "count", "reset_link", "menu_btn",
    };
    for (size_t i = 0; i < array_len(elems); ++i) {
        struct rect r = ux_elem_rect(ux_view_showcase, make_str_cstr(elems[i]));
        expect_gt(r.w, 0);
        expect_gt(r.h, 0);
        expect_ge(r.x, panel.x);
        expect_ge(r.y, panel.y);
        expect_le(r.x + r.w, panel.x + panel.w);
        expect_le(r.y + r.h, panel.y + panel.h);
    }

    static const char *const hidden_elems[] = {
        "list", "split", "tree", "open_menu", "open_confirm",
        "dialog_status", "modal", "file_dialog", "color_popover", "menu", "bogus",
    };
    for (size_t i = 0; i < array_len(hidden_elems); ++i)
        expect(rect_is_nil(ux_elem_rect(ux_view_showcase, make_str_cstr(hidden_elems[i]))));

    // Hiding clears the slot and returns nil rects for all elements.
    ux_hide(ux_view_showcase);
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("panel"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("apply"))));

    // Showing on ux_slot_left restores the left-docked panel.
    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();
    expect_eq(ux_slot(ux_slot_left), ux_view_showcase);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    struct rect left_panel = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    expect_eq(left_panel.x, ui_rail_w);

    // Toggle hides and restores, and ux_reset clears dockable slots.
    ux_toggle(ux_view_showcase);
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    ux_toggle(ux_view_showcase);
    expect_eq(ux_slot(ux_slot_left), ux_view_showcase);

    ux_reset();
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("panel"))));

    ux_test_end();
}

static void t_ux_showcase_interaction(void)
{
    ux_test_begin();
    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();

    // Toggle showcase off and back on, focusing name input.
    static constexpr char toggle_off[] = "(ux.toggle showcase)\n";
    expect(ux_script_run_mem("toggle_off", toggle_off, sizeof(toggle_off) - 1, 0));
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("panel"))));

    static constexpr char toggle_on[] = "(ux.toggle showcase)\n";
    expect(ux_script_run_mem("toggle_on", toggle_on, sizeof(toggle_on) - 1, 0));
    expect_eq(ux_slot(ux_slot_left), ux_view_showcase);
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("panel"))));
    const struct ui_widget *fw = ui_focus_element();
    require_not_null(fw);
    expect(rect_eq(fw->r, ux_elem_rect(ux_view_showcase, str_lit("name"))));

    // Hovering Apply publishes tooltip; clicking increments counter.
    static constexpr char hover_btn[] = "(mouse (pos showcase.apply))\n(frame)\n";
    expect(ux_script_run_mem("hover_btn", hover_btn, sizeof(hover_btn) - 1, 0));
    expect(ui_tooltip_active());
    expect(str_contains(ui_tooltip_str(), str_lit("Apply")));

    test_stderr_clear();
    static constexpr char click_btn[] = "(click left (pos showcase.apply))\n";
    expect(ux_script_run_mem("click_btn", click_btn, sizeof(click_btn) - 1, 0));
    char log_buf[256] = {0};
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase apply (43)"));

    // Clicking disabled Bake button does nothing; clicking Reset link resets counter.
    test_stderr_clear();
    static constexpr char click_disabled[] = "(click left (pos showcase.bake))\n";
    expect(ux_script_run_mem("click_disabled", click_disabled, sizeof(click_disabled) - 1, 0));
    expect_eq(test_stderr_read(log_buf, sizeof(log_buf)), 0U);

    test_stderr_clear();
    static constexpr char click_link[] = "(click left (pos showcase.reset_link))\n";
    expect(ux_script_run_mem("click_link", click_link, sizeof(click_link) - 1, 0));
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase reset"));

    // Focusing input and typing + pressing Return logs updated text.
    test_stderr_clear();
    static constexpr char edit_input[] =
            "(click left (pos showcase.name))\n"
            "(text \" II\")\n"
            "(press return)\n";
    expect(ux_script_run_mem("edit_input", edit_input, sizeof(edit_input) - 1, 0));
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase input: Tavern Hearth II"));

    // Dropdown and color popover open and dismiss via Escape; section collapses/expands.
    static constexpr char popovers_and_sec[] =
            "(click left (pos showcase.falloff))\n";
    expect(ux_script_run_mem("open_dd", popovers_and_sec, sizeof(popovers_and_sec) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("menu"))));
    static constexpr char close_esc[] = "(press escape)\n";
    expect(ux_script_run_mem("close_dd", close_esc, sizeof(close_esc) - 1, 0));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("menu"))));

    static constexpr char open_cp[] = "(click left (pos showcase.color_swatch))\n";
    expect(ux_script_run_mem("open_cp", open_cp, sizeof(open_cp) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("color_popover"))));
    expect(ux_script_run_mem("close_cp", close_esc, sizeof(close_esc) - 1, 0));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("color_popover"))));

    static constexpr char toggle_sec[] = "(click left (pos showcase.sec_light))\n";
    expect(ux_script_run_mem("collapse_sec", toggle_sec, sizeof(toggle_sec) - 1, 0));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("name"))));
    expect(ux_script_run_mem("expand_sec", toggle_sec, sizeof(toggle_sec) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("name"))));

    // Tab and Shift+Tab cycle focus through Inspector widgets, skipping disabled Bake.
    // Collapsing sec_light cleared focus from name, so first Tab lands on tabs.
    static constexpr char step_tab[] = "(press tab)\n";
    expect(ux_script_run_mem("focus_tabs", step_tab, sizeof(step_tab) - 1, 0));
    fw = ui_focus_element();
    require_not_null(fw);
    expect(rect_eq(fw->r, ux_elem_rect(ux_view_showcase, str_lit("tabs"))));

    static const char *const tab_order[] = {
        "sec_light", "name", "falloff", "radius", "offset", "color",
        "shadows", "hard_edges", "apply", "reset", "sec_export",
        "busy", "reset_link", "menu_btn", "tabs",
    };
    for (size_t i = 0; i < array_len(tab_order); ++i) {
        expect(ux_script_run_mem("step_tab", step_tab, sizeof(step_tab) - 1, 0));
        fw = ui_focus_element();
        require_not_null(fw);
        expect(rect_eq(fw->r, ux_elem_rect(ux_view_showcase, make_str_cstr(tab_order[i]))));
    }
    static const char *const shift_tab_order[] = {
        "menu_btn", "reset_link", "busy", "sec_export",
        "reset", "apply", "hard_edges", "shadows", "color",
        "offset", "radius", "falloff", "name", "sec_light", "tabs",
    };
    for (size_t i = 0; i < array_len(shift_tab_order); ++i) {
        static constexpr char step_shift_tab[] = "(press tab shift)\n";
        expect(ux_script_run_mem("step_shift_tab", step_shift_tab, sizeof(step_shift_tab) - 1, 0));
        fw = ui_focus_element();
        require_not_null(fw);
        expect(rect_eq(fw->r, ux_elem_rect(ux_view_showcase, make_str_cstr(shift_tab_order[i]))));
    }

    // Lists tab shows list, splitter, and tree; hides Inspector widgets.
    static constexpr char tab_lists[] =
            "(click left (pos showcase.tab_lists))\n"
            "(mouse (pos showcase.list))\n"
            "(scroll (0 -2))\n"
            "(click left (pos showcase.list))\n"
            "(mouse (pos showcase.tree))\n"
            "(scroll (0 -1))\n"
            "(click left (pos showcase.tree))\n";
    expect(ux_script_run_mem("tab_lists", tab_lists, sizeof(tab_lists) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("list"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("split"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("tree"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("apply"))));

    // Dialogs tab opens context menu, confirm modal, and file dialog.
    static constexpr char tab_dialogs[] = "(click left (pos showcase.tab_dialogs))\n";
    expect(ux_script_run_mem("tab_dialogs", tab_dialogs, sizeof(tab_dialogs) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("open_menu"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("dialog_status"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("list"))));

    test_stderr_clear();
    static constexpr char confirm_flow[] =
            "(click left (pos showcase.open_confirm))\n";
    expect(ux_script_run_mem("open_confirm", confirm_flow, sizeof(confirm_flow) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("modal"))));
    static constexpr char confirm_ok[] = "(click left (pos showcase.modal_ok))\n";
    expect(ux_script_run_mem("confirm_ok", confirm_ok, sizeof(confirm_ok) - 1, 0));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("modal"))));
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Confirm: Delete"));

    static constexpr char open_fd[] = "(click left (pos showcase.open_file))\n";
    expect(ux_script_run_mem("open_fd", open_fd, sizeof(open_fd) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("file_dialog"))));
    expect(ux_script_run_mem("close_fd", close_esc, sizeof(close_esc) - 1, 0));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("file_dialog"))));

    test_stderr_clear();
    static constexpr char alert_flow[] = "(click left (pos showcase.open_alert))\n";
    expect(ux_script_run_mem("open_alert", alert_flow, sizeof(alert_flow) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("modal"))));
    expect(ux_script_run_mem("alert_ok", confirm_ok, sizeof(confirm_ok) - 1, 0));
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Alert: OK"));

    // Right-clicking inside showcase opens the context menu.
    static constexpr char rclick_menu[] = "(click right (pos showcase.dialog_status))\n";
    expect(ux_script_run_mem("rclick_menu", rclick_menu, sizeof(rclick_menu) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("menu"))));
    expect(ux_script_run_mem("close_rmenu", close_esc, sizeof(close_esc) - 1, 0));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("menu"))));

    // Dragging the showcase panel's right edge resizes it live (clamped to [240, 640]).
    struct rect sc_before = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    ev_inject_mouse(make_pos(sc_before.x + sc_before.w, sc_before.y + sc_before.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(sc_before.x + sc_before.w + 80, sc_before.y + sc_before.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect sc_after = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    expect_eq(sc_after.w, sc_before.w + 80);

    static constexpr char tab_insp[] =
            "(click left (pos showcase.tab_inspector))\n"
            "(click left (pos showcase.busy))\n";
    expect(ux_script_run_mem("tab_insp", tab_insp, sizeof(tab_insp) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("apply"))));

    // Panel X close button hides showcase and clears ux_slot_left.
    struct ui_panel *sc_panel = ui_focus_panel();
    require_not_null(sc_panel);
    expect(rect_eq(sc_panel->w.r, ux_elem_rect(ux_view_showcase, str_lit("panel"))));
    struct rect close_r = ui_panel_close_rect(sc_panel);
    expect_gt(close_r.w, 0);
    expect_gt(close_r.h, 0);

    char close_script[64] = {0};
    int close_len = snprintf(close_script, sizeof(close_script), "(click left (%ld %ld))\n",
            close_r.x + close_r.w / 2, close_r.y + close_r.h / 2);
    require(expect_gt(close_len, 0));
    expect(ux_script_run_mem("close_x", close_script, (size_t) close_len, 0));
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("panel"))));

    ux_test_end();
}

static void t_ux_light_visibility_and_elem(void)
{
    ux_test_begin();
    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();

    // Editor view starts in ux_slot_back with light hidden.
    expect_eq(ux_slot(ux_slot_back), ux_view_editor);
    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("canvas"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("sun"))));

    // Toggle light view on in ux_slot_back alongside overlay showcase (zero reflow).
    static constexpr char toggle_on[] = "(ux.toggle light)\n(frame)\n";
    expect(ux_script_run_mem("light_on", toggle_on, sizeof(toggle_on) - 1, 0));
    expect_eq(ux_slot(ux_slot_back), ux_view_light);

    struct rect rail = ux_elem_rect(ux_view_rail, str_lit("panel"));
    struct rect sc = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    struct rect st = ux_elem_rect(ux_view_status, str_lit("panel"));
    struct rect canvas = ux_elem_rect(ux_view_light, str_lit("canvas"));
    expect_gt(canvas.w, 0);
    expect_gt(canvas.h, 0);
    expect_ge(canvas.x, rail.x + rail.w);
    expect_lt(canvas.x, sc.x + sc.w);
    expect_le(canvas.y + canvas.h, st.y);

    static const char *const elems[] = {
        "sun", "ao", "objs", "hard", "roof", "scale", "vis", "status", "canvas",
    };
    for (size_t i = 0; i < array_len(elems); ++i) {
        struct rect r = ux_elem_rect(ux_view_light, make_str_cstr(elems[i]));
        expect_gt(r.w, 0);
        expect_gt(r.h, 0);
        expect_ge(r.x, rail.x + rail.w);
        expect_le(r.y + r.h, st.y);
    }

    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("panel"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("bogus"))));

    // Hide showcase so light bar buttons are unoccluded for direct clicks.
    ux_hide(ux_view_showcase);
    engine_step();
    // Mock-mode clicks and drags succeed safely when engine_has_gl() is false.
    static constexpr char mock_interact[] =
            "(click left (pos light.sun))\n"
            "(click left (pos light.vis))\n"
            "(drag left (pos light.canvas (-40 -20)) (pos light.canvas (40 20)) 2)\n";
    expect(ux_script_run_mem("mock_interact", mock_interact, sizeof(mock_interact) - 1, 0));

    // Toggle light view off and clear all element rects.
    expect(ux_script_run_mem("light_off", toggle_on, sizeof(toggle_on) - 1, 0));
    expect_eq(ux_slot(ux_slot_back), ux_view_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("canvas"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("sun"))));

    // ux_show / ux_hide / ux_toggle / ux_reset round-trip cleanly.
    ux_show(ux_view_light);
    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("canvas"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("sun"))));
    engine_step();
    expect_eq(ux_slot(ux_slot_back), ux_view_light);
    expect(!rect_is_nil(ux_elem_rect(ux_view_light, str_lit("canvas"))));

    ux_hide(ux_view_light);
    expect_eq(ux_slot(ux_slot_back), ux_view_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("canvas"))));

    ux_toggle(ux_view_light);
    expect_eq(ux_slot(ux_slot_back), ux_view_light);
    ux_reset();
    expect_eq(ux_slot(ux_slot_back), ux_view_editor);
    expect(rect_is_nil(ux_elem_rect(ux_view_light, str_lit("canvas"))));

    ux_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

struct ux_fuzz_state
{
    struct strbuf cmd;
    struct config cfg;
    struct writer *w;
    ui_id_arr ids;
    bool rail_visible;
    bool status_visible;
};

static void ux_fuzz_step_begin(struct ux_fuzz_state *s)
{
    strbuf_clear(&s->cmd);
    s->w = config_write_mem(&s->cfg, &s->cmd);
    require_not_null(s->w);
}

static void ux_fuzz_write_xy(struct test_fuzz *fz, struct writer *w)
{
    unit x = 0, y = 0;
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0:
    {
        x = test_fuzz_irange(fz, 0, 639);
        y = test_fuzz_irange(fz, 0, 39);
        break;
    }
    case 1:
    {
        x = test_fuzz_irange(fz, 0, 639);
        y = test_fuzz_irange(fz, 40, 399);
        break;
    }
    case 2:
    {
        static constexpr unit edge_x[] = { 0, 1, 638, 639, 640, -1 };
        static constexpr unit edge_y[] = { 0, 1, 398, 399, 400, -1 };
        x = edge_x[test_fuzz_index(fz, array_len(edge_x))];
        y = edge_y[test_fuzz_index(fz, array_len(edge_y))];
        break;
    }
    default:
    {
        x = test_fuzz_irange(fz, -64, 704);
        y = test_fuzz_irange(fz, -64, 464);
        break;
    }
    }

    writer_open(w);
    writer_i64(w, x);
    writer_i64(w, y);
    writer_close(w);
}

static bool ux_fuzz_write_elem_pos(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    static constexpr enum ux_view views[] = {
        ux_view_rail, ux_view_status, ux_view_editor, ux_view_tool,
        ux_view_map, ux_view_scene, ux_view_history, ux_view_showcase,
        ux_view_assets, ux_view_light, ux_view_shortcuts,
    };

    arr(struct { enum ux_view view; const char *id; }) targets = {0};

    for (size_t vi = 0; vi < array_len(views); ++vi) {
        enum ux_view v = views[vi];
        arr_clear(&s->ids);
        ux_elem_list(v, &s->ids);
        for (size_t i = 0; i < s->ids.len; ++i) {
            auto slot = arr_add(&targets);
            slot->view = v;
            slot->id = s->ids.v[i];
        }
    }
    if (!targets.len) {
        arr_free(&targets);
        return false;
    }

    size_t pick = test_fuzz_index(fz, targets.len);
    char full[96];
    snprintf(full, sizeof(full), "%s.%s",
            ux_view_str(targets.v[pick].view), targets.v[pick].id);
    arr_free(&targets);

    writer_open(s->w);
    writer_sym_cstr(s->w, "pos");
    if (test_fuzz_bool(fz)) writer_sym_cstr(s->w, full);
    else writer_str(s->w, make_str_cstr(full));

    if (test_fuzz_bool(fz)) {
        writer_open(s->w);
        writer_i64(s->w, test_fuzz_irange(fz, -8, 8));
        writer_i64(s->w, test_fuzz_irange(fz, -8, 8));
        writer_close(s->w);
    }
    writer_close(s->w);
    return true;
}

static void ux_fuzz_write_pos(
        struct test_fuzz *fz, struct ux_fuzz_state *s, bool allow_elem)
{
    if (!allow_elem || !ux_fuzz_write_elem_pos(fz, s))
        ux_fuzz_write_xy(fz, s->w);
}

static void ux_fuzz_write_button(struct test_fuzz *fz, struct writer *w)
{
    static const char *const btns[] = { "left", "right", "middle" };
    writer_sym_cstr(w, btns[test_fuzz_index(fz, array_len(btns))]);
}

static void ux_fuzz_write_mods(struct test_fuzz *fz, struct writer *w)
{
    static const char *const mods[] = { "alt", "ctrl", "shift" };
    uint64_t mask = test_fuzz_range(fz, 0, 7);
    for (size_t i = 0; i < array_len(mods); ++i) {
        if (mask & (1ULL << i)) writer_sym_cstr(w, mods[i]);
    }
}

static void ux_fuzz_write_key(struct test_fuzz *fz, struct writer *w)
{
    static const char *const specials[] = {
        "space", "escape", "return", "tab", "backspace", "insert", "delete",
        "right", "left", "down", "up", "page_up", "page_down", "home", "end",
        "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11", "f12",
    };

    if (test_fuzz_bool(fz)) {
        writer_sym_cstr(w, specials[test_fuzz_index(fz, array_len(specials))]);
        return;
    }

    char c = (char) test_fuzz_range(fz, 32, 126);
    struct str s = make_str(&c, 1);
    if (test_fuzz_bool(fz) && token_is_symbol(s)) writer_sym(w, s);
    else writer_str(w, s);
}

static const char *ux_fuzz_pick_view(
        struct test_fuzz *fz, bool *is_rail, bool *is_status)
{
    static const char *const views[] = {
        "rail", "status", "editor", "tool", "map", "scene", "history",
        "showcase", "assets", "light", "shortcuts",
    };
    size_t idx = test_fuzz_index(fz, array_len(views));
    *is_rail = (idx == 0);
    *is_status = (idx == 1);
    return views[idx];
}

static void ux_fuzz_op_ux_show(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    bool is_rail = false, is_status = false;
    const char *view = ux_fuzz_pick_view(fz, &is_rail, &is_status);
    writer_open_form(s->w, "ux.show");
    writer_sym_cstr(s->w, view);
    writer_close(s->w);
    if (is_rail) s->rail_visible = true;
    if (is_status) s->status_visible = true;
}

static void ux_fuzz_op_ux_hide(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    bool is_rail = false, is_status = false;
    const char *view = ux_fuzz_pick_view(fz, &is_rail, &is_status);
    writer_open_form(s->w, "ux.hide");
    writer_sym_cstr(s->w, view);
    writer_close(s->w);
    if (is_rail) s->rail_visible = false;
    if (is_status) s->status_visible = false;
}

static void ux_fuzz_op_ux_toggle(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    bool is_rail = false, is_status = false;
    const char *view = ux_fuzz_pick_view(fz, &is_rail, &is_status);
    writer_open_form(s->w, "ux.toggle");
    writer_sym_cstr(s->w, view);
    writer_close(s->w);
    if (is_rail) s->rail_visible = !s->rail_visible;
    if (is_status) s->status_visible = !s->status_visible;
}

static void ux_fuzz_op_ux_reset(struct test_fuzz *, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "ux.reset");
    writer_close(s->w);
    s->rail_visible = true;
    s->status_visible = true;
}

static void ux_fuzz_op_mouse_xy(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "mouse");
    ux_fuzz_write_xy(fz, s->w);
    writer_close(s->w);
}

static void ux_fuzz_op_mouse_elem(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "mouse");
    ux_fuzz_write_pos(fz, s, true);
    writer_close(s->w);
}

static void ux_fuzz_op_mouse_leave(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "mouse.leave");
    ux_fuzz_write_xy(fz, s->w);
    writer_close(s->w);
}

static void ux_fuzz_op_click_xy(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "click");
    ux_fuzz_write_button(fz, s->w);
    ux_fuzz_write_xy(fz, s->w);
    ux_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void ux_fuzz_op_click_elem(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "click");
    ux_fuzz_write_button(fz, s->w);
    ux_fuzz_write_pos(fz, s, true);
    ux_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void ux_fuzz_op_button(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "button");
    writer_sym_cstr(s->w, test_fuzz_bool(fz) ? "down" : "up");
    ux_fuzz_write_button(fz, s->w);
    ux_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void ux_fuzz_op_key(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    static const char *const states[] = { "down", "up", "repeat" };
    writer_open_form(s->w, "key");
    writer_sym_cstr(s->w, states[test_fuzz_index(fz, array_len(states))]);
    ux_fuzz_write_key(fz, s->w);
    ux_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void ux_fuzz_op_press(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "press");
    ux_fuzz_write_key(fz, s->w);
    ux_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void ux_fuzz_op_text(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    static const struct str unicode_samples[] = {
        str_lit("\xc3\xa9"), str_lit("\xc3\xa8"), str_lit("\xc3\xa0"),
        str_lit("\xc3\xa7"), str_lit("\xc3\xbc"), str_lit("\xc3\xb6"),
        str_lit("\xc3\xa4"), str_lit("\xc3\x9f"), str_lit("\xc3\xb1"),
        str_lit("\xc3\xb8"), str_lit("\xc3\xa5"), str_lit("\xc3\xa6"),
        str_lit("\xc5\x93"), str_lit("\xe2\x82\xac"), str_lit("\xc2\xa3"),
        str_lit("\xc2\xa5"), str_lit("\xc2\xb0"), str_lit("\xc2\xb1"),
        str_lit("\xc3\x97"), str_lit("\xc3\xb7"), str_lit("\xe2\x80\x94"),
        str_lit("\xe2\x80\x93"), str_lit("\xe2\x80\xa6"), str_lit("\xe2\x80\xa2"),
        str_lit("\xe2\x86\x92"), str_lit("\xe2\x86\x90"), str_lit("\xe2\x86\x91"),
        str_lit("\xe2\x86\x93"), str_lit("\xe2\x98\x85"), str_lit("\xe2\x9c\x93"),
        str_lit("\xf0\x9f\x94\xa5"), str_lit("\xf0\x9f\x90\x89"),
    };

    char buf[64] = {0};
    size_t len = 0;
    if (test_fuzz_bool(fz)) {
        len = test_fuzz_ascii(fz, buf, sizeof(buf));
    }
    else {
        size_t count = test_fuzz_len(fz, 0, 12);
        for (size_t i = 0; i < count; ++i) {
            if (test_fuzz_chance(fz, 1, 16)) {
                if (len + 1 >= sizeof(buf)) break;
                buf[len++] = (char) 0xff; // invalid UTF-8 -> U+FFFD
                continue;
            }
            struct str u = unicode_samples[test_fuzz_index(fz, array_len(unicode_samples))];
            if (len + u.len >= sizeof(buf)) break;
            memcpy(buf + len, u.str, u.len);
            len += u.len;
        }
        buf[len] = '\0';
    }

    writer_open_form(s->w, "text");
    writer_str(s->w, make_str(buf, len));
    writer_close(s->w);
}

static void ux_fuzz_op_scroll(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "scroll");
    writer_open(s->w);
    writer_f64(s->w, test_fuzz_f64(fz, -4.0, 4.0));
    writer_f64(s->w, test_fuzz_f64(fz, -4.0, 4.0));
    writer_close(s->w);
    writer_close(s->w);
}

static void ux_fuzz_op_drag(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "drag");
    ux_fuzz_write_button(fz, s->w);
    ux_fuzz_write_pos(fz, s, test_fuzz_bool(fz));
    ux_fuzz_write_pos(fz, s, test_fuzz_bool(fz));
    if (test_fuzz_bool(fz))
        writer_i64(s->w, test_fuzz_irange(fz, 1, 4));
    writer_close(s->w);
}

static void ux_fuzz_write_light_pos(
        struct test_fuzz *fz, struct writer *w, const char *target, unit range)
{
    writer_open(w);
    writer_sym_cstr(w, "pos");
    writer_sym_cstr(w, target);
    if (test_fuzz_bool(fz)) {
        writer_open(w);
        writer_i64(w, test_fuzz_irange(fz, -range, range));
        writer_i64(w, test_fuzz_irange(fz, -range, range));
        writer_close(w);
    }
    writer_close(w);
}

static void ux_fuzz_op_light_click(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    static const char *const always_fit[] = { "light.sun", "light.ao", "light.canvas" };
    static const char *const full_fit[] = {
        "light.sun", "light.ao", "light.objs", "light.hard",
        "light.roof", "light.scale", "light.vis", "light.canvas",
    };

    bool hide_sides = test_fuzz_bool(fz);
    if (hide_sides) {
        writer_open_form(s->w, "ux.hide");
        writer_sym_cstr(s->w, "showcase");
        writer_close(s->w);
        writer_open_form(s->w, "ux.hide");
        writer_sym_cstr(s->w, "assets");
        writer_close(s->w);
    }
    writer_open_form(s->w, "ux.show");
    writer_sym_cstr(s->w, "light");
    writer_close(s->w);

    const char *target = hide_sides
        ? full_fit[test_fuzz_index(fz, array_len(full_fit))]
        : always_fit[test_fuzz_index(fz, array_len(always_fit))];

    writer_open_form(s->w, "click");
    ux_fuzz_write_button(fz, s->w);
    ux_fuzz_write_light_pos(fz, s->w, target, 8);
    ux_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void ux_fuzz_op_light_drag(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "ux.show");
    writer_sym_cstr(s->w, "light");
    writer_close(s->w);

    writer_open_form(s->w, "drag");
    ux_fuzz_write_button(fz, s->w);
    ux_fuzz_write_light_pos(fz, s->w, "light.canvas", 60);
    ux_fuzz_write_light_pos(fz, s->w, "light.canvas", 60);
    if (test_fuzz_bool(fz))
        writer_i64(s->w, test_fuzz_irange(fz, 1, 4));
    writer_close(s->w);
}

static void ux_fuzz_op_frame(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    writer_open_form(s->w, "frame");
    if (test_fuzz_bool(fz))
        writer_i64(s->w, test_fuzz_irange(fz, 1, 3));
    writer_close(s->w);
}

static void ux_fuzz_op_burst(struct test_fuzz *fz, struct ux_fuzz_state *s)
{
    size_t count = (size_t) test_fuzz_range(fz, 2, 6);
    bool used_text = false;

    for (size_t i = 0; i < count; ++i) {
        switch (test_fuzz_range(fz, 0, 6))
        {
        case 0: { ux_fuzz_op_mouse_xy(fz, s); break; }
        case 1:
        {
            if (i == 0) ux_fuzz_op_mouse_elem(fz, s);
            else ux_fuzz_op_mouse_xy(fz, s);
            break;
        }
        case 2: { ux_fuzz_op_mouse_leave(fz, s); break; }
        case 3: { ux_fuzz_op_button(fz, s); break; }
        case 4: { ux_fuzz_op_key(fz, s); break; }
        case 5: { ux_fuzz_op_scroll(fz, s); break; }
        default:
        {
            if (!used_text) {
                ux_fuzz_op_text(fz, s);
                used_text = true;
            }
            else {
                ux_fuzz_op_key(fz, s);
            }
            break;
        }
        }
    }

    if (test_fuzz_chance(fz, 1, 3)) {
        ux_fuzz_op_frame(fz, s);
        ux_fuzz_op_mouse_xy(fz, s);
        ux_fuzz_op_button(fz, s);
    }
}

static void ux_fuzz_check_box_in_panel(
        struct test_loc loc, struct rect panel, struct rect r)
{
    test_scope_push(loc, "panel=(%ld,%ld,%ld,%ld) elem=(%ld,%ld,%ld,%ld)",
            panel.x, panel.y, panel.w, panel.h, r.x, r.y, r.w, r.h);
    expect_gt(r.w, 0);
    expect_gt(r.h, 0);
    expect_ge(r.x, panel.x);
    expect_ge(r.y, panel.y);
    expect_le(r.x + r.w, panel.x + panel.w);
    expect_le(r.y + r.h, panel.y + panel.h);
    test_scope_pop();
}

static void ux_fuzz_check_focus_and_overlays(
        struct test_loc loc, struct rect rail_panel, struct rect st_panel, struct rect sc_panel)
{
    test_scope_push(loc, "focus_overlays");

    expect_eq(ui_overlay_blocks_panel(nullptr), ui_overlay_active());

    struct rect modal_r = ux_elem_rect(ux_view_showcase, str_lit("modal"));
    struct rect fd_r = ux_elem_rect(ux_view_showcase, str_lit("file_dialog"));
    struct rect sc_modal_r = ux_elem_rect(ux_view_shortcuts, str_lit("modal"));
    struct rect nm_modal_r = ux_elem_rect(ux_view_new_map, str_lit("modal"));
    struct rect pr_modal_r = ux_elem_rect(ux_view_prefs, str_lit("modal"));
    struct rect ax_tags_r = ux_elem_rect(ux_view_assets, str_lit("tags_modal"));
    struct rect ax_libs_r = ux_elem_rect(ux_view_assets, str_lit("libs_modal"));
    struct rect ax_fd_r = ux_elem_rect(ux_view_assets, str_lit("file_dialog"));
    struct rect menu_r = ux_elem_rect(ux_view_showcase, str_lit("menu"));
    struct rect rail_menu_r = ux_elem_rect(ux_view_rail, str_lit("menu"));
    struct rect st_menu_r = ux_elem_rect(ux_view_status, str_lit("menu"));
    struct rect st_lvl_r = ux_elem_rect(ux_view_status, str_lit("level_popover"));
    struct rect st_lay_r = ux_elem_rect(ux_view_status, str_lit("layer_popover"));
    struct rect ed_menu_r = ux_elem_rect(ux_view_editor, str_lit("menu"));
    struct rect ax_menu_r = ux_elem_rect(ux_view_assets, str_lit("menu"));
    struct rect cp_r = ux_elem_rect(ux_view_showcase, str_lit("color_popover"));
    struct rect map_cp_r = ux_elem_rect(ux_view_map, str_lit("color_popover"));
    struct rect map_menu_r = ux_elem_rect(ux_view_map, str_lit("menu"));
    struct rect scn_cp_r = ux_elem_rect(ux_view_scene, str_lit("color_popover"));
    struct rect scn_menu_r = ux_elem_rect(ux_view_scene, str_lit("menu"));
    struct rect hist_menu_r = ux_elem_rect(ux_view_history, str_lit("menu"));

    bool any_popup = !rect_is_nil(menu_r) || !rect_is_nil(rail_menu_r) ||
        !rect_is_nil(st_menu_r) || !rect_is_nil(st_lvl_r) || !rect_is_nil(st_lay_r) ||
        !rect_is_nil(ed_menu_r) || !rect_is_nil(ax_menu_r) || !rect_is_nil(cp_r) ||
        !rect_is_nil(map_cp_r) || !rect_is_nil(map_menu_r) ||
        !rect_is_nil(scn_cp_r) || !rect_is_nil(scn_menu_r) || !rect_is_nil(hist_menu_r);

    if (!rect_is_nil(modal_r) || !rect_is_nil(fd_r) || !rect_is_nil(sc_modal_r) ||
        !rect_is_nil(nm_modal_r) || !rect_is_nil(pr_modal_r) ||
        !rect_is_nil(ax_tags_r) || !rect_is_nil(ax_libs_r) || !rect_is_nil(ax_fd_r)) {
        expect(ui_overlay_has_modal());
        expect(ui_overlay_active());
    }
    if (any_popup) expect(ui_overlay_active());

    const struct ui_panel *fp = ui_focus_panel();
    if (ui_overlay_has_modal()) expect_not_null(fp);
    if (fp) {
        expect_ne(fp->kind, ui_panel_menu);
        if (!ui_overlay_active())
            expect(!ui_overlay_blocks_panel(fp));
        if (ui_overlay_has_modal()) {
            if (!any_popup) expect(!ui_overlay_blocks_panel(fp));
            expect((!rect_is_nil(modal_r) && rect_eq(fp->w.r, modal_r)) ||
                   (!rect_is_nil(fd_r) && rect_eq(fp->w.r, fd_r)) ||
                   (!rect_is_nil(sc_modal_r) && rect_eq(fp->w.r, sc_modal_r)) ||
                   (!rect_is_nil(nm_modal_r) && rect_eq(fp->w.r, nm_modal_r)) ||
                   (!rect_is_nil(pr_modal_r) && rect_eq(fp->w.r, pr_modal_r)) ||
                   (!rect_is_nil(ax_tags_r) && rect_eq(fp->w.r, ax_tags_r)) ||
                   (!rect_is_nil(ax_libs_r) && rect_eq(fp->w.r, ax_libs_r)) ||
                   (!rect_is_nil(ax_fd_r) && rect_eq(fp->w.r, ax_fd_r)));
        }
    }

    struct rect ax_panel = ux_elem_rect(ux_view_assets, str_lit("panel"));
    struct rect tl_panel = ux_elem_rect(ux_view_tool, str_lit("panel"));
    struct rect map_panel = ux_elem_rect(ux_view_map, str_lit("panel"));
    struct rect scn_panel = ux_elem_rect(ux_view_scene, str_lit("panel"));
    struct rect hist_panel = ux_elem_rect(ux_view_history, str_lit("panel"));
    const struct ui_panel *cp = ux_cursor_panel();
    if (cp) {
        expect(ui_widget_valid(&cp->w));
        expect(cp->visible);
        expect(rect_contains(cp->w.r, ev_mouse_pos()));
        expect(rect_eq(cp->w.r, rail_panel) || rect_eq(cp->w.r, st_panel) ||
               rect_eq(cp->w.r, sc_panel) || rect_eq(cp->w.r, ax_panel) ||
               rect_eq(cp->w.r, tl_panel) || rect_eq(cp->w.r, map_panel) ||
               rect_eq(cp->w.r, scn_panel) || rect_eq(cp->w.r, hist_panel));
    }
    else {
        if (!rect_is_nil(rail_panel)) expect(!rect_contains(rail_panel, ev_mouse_pos()));
        if (!rect_is_nil(st_panel)) expect(!rect_contains(st_panel, ev_mouse_pos()));
        if (!rect_is_nil(sc_panel)) expect(!rect_contains(sc_panel, ev_mouse_pos()));
        if (!rect_is_nil(ax_panel)) expect(!rect_contains(ax_panel, ev_mouse_pos()));
        if (!rect_is_nil(tl_panel)) expect(!rect_contains(tl_panel, ev_mouse_pos()));
        if (!rect_is_nil(map_panel)) expect(!rect_contains(map_panel, ev_mouse_pos()));
        if (!rect_is_nil(scn_panel)) expect(!rect_contains(scn_panel, ev_mouse_pos()));
        if (!rect_is_nil(hist_panel)) expect(!rect_contains(hist_panel, ev_mouse_pos()));
    }

    test_scope_pop();
}

static void ux_fuzz_check_showcase_layout(
        struct test_loc loc, struct ux_fuzz_state *s, enum ux_view left, struct rect sc_panel)
{
    if (left != ux_view_showcase) {
        expect(rect_is_nil(sc_panel));
        arr_clear(&s->ids);
        ux_elem_list(ux_view_showcase, &s->ids);
        expect_eq(s->ids.len, 0U);
        return;
    }

    expect_eq(left, ux_view_showcase);
    expect(!rect_is_nil(sc_panel));
    expect_gt(sc_panel.w, 0);
    expect_gt(sc_panel.h, 0);
    ux_fuzz_check_box_in_panel(loc, sc_panel, ux_elem_rect(ux_view_showcase, str_lit("tabs")));

    struct rect open_menu = ux_elem_rect(ux_view_showcase, str_lit("open_menu"));
    struct rect list = ux_elem_rect(ux_view_showcase, str_lit("list"));
    struct rect split = ux_elem_rect(ux_view_showcase, str_lit("split"));
    if (!rect_is_nil(open_menu)) {
        static const char *const dlg_elems[] = {
            "open_menu", "open_confirm", "open_alert",
            "open_file", "save_file", "pick_folder", "dialog_status",
        };
        for (size_t i = 0; i < array_len(dlg_elems); ++i) {
            ux_fuzz_check_box_in_panel(
                    loc, sc_panel, ux_elem_rect(ux_view_showcase, make_str_cstr(dlg_elems[i])));
        }
        expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("apply"))));
    }
    else if (!rect_is_nil(list) || !rect_is_nil(split)) {
        ux_fuzz_check_box_in_panel(loc, sc_panel, split);
        static const char *const list_elems[] = { "list", "tree" };
        for (size_t i = 0; i < array_len(list_elems); ++i) {
            struct rect r = ux_elem_rect(ux_view_showcase, make_str_cstr(list_elems[i]));
            if (!rect_is_nil(r)) ux_fuzz_check_box_in_panel(loc, sc_panel, r);
        }
        expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("apply"))));
    }
    else {
        struct rect sec_light = ux_elem_rect(ux_view_showcase, str_lit("sec_light"));
        if (!rect_is_nil(sec_light))
            ux_fuzz_check_box_in_panel(loc, sc_panel, sec_light);
        expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("list"))));
    }
}

static void ux_fuzz_check_light_layout(
        struct test_loc loc,
        struct ux_fuzz_state *s,
        struct rect rail_panel,
        struct rect st_panel)
{
    static const char *const lx_bar[] = {
        "sun", "ao", "objs", "hard", "roof", "scale", "vis", "status",
    };
    enum ux_view back = ux_slot(ux_slot_back);
    if (back != ux_view_light) {
        arr_clear(&s->ids);
        ux_elem_list(ux_view_light, &s->ids);
        expect_eq(s->ids.len, 0U);
        return;
    }

    expect_eq(back, ux_view_light);
    struct rect area = make_rect(0, 0, 640, 400);
    if (s->rail_visible) {
        area.x = rail_panel.x + rail_panel.w;
        area.w = 640 - area.x;
    }
    if (s->status_visible)
        area.h = locus_max(st_panel.y - area.y, (unit) 0);

    struct rect canvas = ux_elem_rect(ux_view_light, str_lit("canvas"));
    ux_fuzz_check_box_in_panel(loc, area, canvas);

    struct rect sun = ux_elem_rect(ux_view_light, str_lit("sun"));
    ux_fuzz_check_box_in_panel(loc, area, sun);
    expect_le(sun.y + sun.h, canvas.y);

    for (size_t i = 0; i < array_len(lx_bar); ++i) {
        struct rect r = ux_elem_rect(ux_view_light, make_str_cstr(lx_bar[i]));
        if (rect_is_nil(r)) continue;
        ux_fuzz_check_box_in_panel(loc, area, r);
        expect_le(r.y + r.h, canvas.y);
    }
}

static void ux_fuzz_check_invariants(struct test_loc loc, struct ux_fuzz_state *s)
{
    expect(config_commit(&s->cfg));
    config_close(&s->cfg);
    s->w = nullptr;

    expect(ux_script_run_mem("ux_fuzz", strbuf_cstr(&s->cmd), s->cmd.len, 0));
    engine_step();

    ux_test_check_state(loc);

    static const char *const btns[] = {
        "menu_btn", "tool_select", "tool_area", "tool_brush", "tool_path",
        "tool_wall", "tool_portal", "tool_object", "tool_text", "tool_light",
        "drawer_map", "drawer_scene", "drawer_history", "drawer_assets",
    };
    struct rect rail_panel = ux_elem_rect(ux_view_rail, str_lit("panel"));
    struct rect st_panel = ux_elem_rect(ux_view_status, str_lit("panel"));

    if (!s->rail_visible) {
        expect(rect_is_nil(rail_panel));
        arr_clear(&s->ids);
        ux_elem_list(ux_view_rail, &s->ids);
        expect_eq(s->ids.len, 0U);
    }
    else {
        expect(!rect_is_nil(rail_panel));
        expect_eq(rail_panel.w, ui_rail_w);
        expect_gt(rail_panel.h, 0);
        for (size_t i = 0; i < array_len(btns); ++i) {
            ux_fuzz_check_box_in_panel(
                    loc, rail_panel,
                    ux_elem_rect(ux_view_rail, make_str_cstr(btns[i])));
        }
    }

    enum ux_view left = ux_slot(ux_slot_left);
    struct rect sc_panel = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    ux_fuzz_check_focus_and_overlays(loc, rail_panel, st_panel, sc_panel);
    ux_fuzz_check_showcase_layout(loc, s, left, sc_panel);
    ux_fuzz_check_light_layout(loc, s, rail_panel, st_panel);

    ux_fuzz_step_begin(s);
}

static void ux_fuzz_check_double_step(struct test_loc loc)
{
    test_scope_push(loc, "double_step");
    enum ux_view left0 = ux_slot(ux_slot_left);
    enum ux_view right0 = ux_slot(ux_slot_right);
    enum ux_view back0 = ux_slot(ux_slot_back);
    struct rect rail0 = ux_elem_rect(ux_view_rail, str_lit("panel"));
    struct rect st0 = ux_elem_rect(ux_view_status, str_lit("panel"));
    struct rect sc0 = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    struct rect lx0 = ux_elem_rect(ux_view_light, str_lit("canvas"));

    engine_step();

    expect_eq(ux_slot(ux_slot_left), left0);
    expect_eq(ux_slot(ux_slot_right), right0);
    expect_eq(ux_slot(ux_slot_back), back0);
    expect(rect_eq(ux_elem_rect(ux_view_rail, str_lit("panel")), rail0));
    expect(rect_eq(ux_elem_rect(ux_view_status, str_lit("panel")), st0));
    expect(rect_eq(ux_elem_rect(ux_view_showcase, str_lit("panel")), sc0));
    expect(rect_eq(ux_elem_rect(ux_view_light, str_lit("canvas")), lx0));
    test_scope_pop();
}

static void t_ux_fuzz(void)
{
    static const test_fuzz_op_t(struct ux_fuzz_state) ops[] = {
        { 2, "ux_show",     ux_fuzz_op_ux_show },
        { 2, "ux_hide",     ux_fuzz_op_ux_hide },
        { 2, "ux_toggle",   ux_fuzz_op_ux_toggle },
        { 1, "ux_reset",    ux_fuzz_op_ux_reset },
        { 4, "mouse_xy",    ux_fuzz_op_mouse_xy },
        { 4, "mouse_elem",  ux_fuzz_op_mouse_elem },
        { 2, "mouse_leave", ux_fuzz_op_mouse_leave },
        { 3, "click_xy",    ux_fuzz_op_click_xy },
        { 4, "click_elem",  ux_fuzz_op_click_elem },
        { 2, "button",      ux_fuzz_op_button },
        { 3, "key",         ux_fuzz_op_key },
        { 3, "press",       ux_fuzz_op_press },
        { 3, "text",        ux_fuzz_op_text },
        { 2, "scroll",      ux_fuzz_op_scroll },
        { 3, "drag",        ux_fuzz_op_drag },
        { 3, "light_click", ux_fuzz_op_light_click },
        { 2, "light_drag",  ux_fuzz_op_light_drag },
        { 3, "frame",       ux_fuzz_op_frame },
        { 4, "burst",       ux_fuzz_op_burst },
    };

    // Start AFL++ forkserver before engine_init_headless() spawns Mesa driver
    // threads (forking after EGL/DRM init deadlocks multi-threaded drivers).
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(16);
    locus_cleanup(assets_test_fuzz_fixture_close) struct assets_test_fuzz_fixture ff = {0};

    ux_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 400),
        .no_msaa = true,
    });
    engine_step();

    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ux_reset();
        ux_editor_reset_map(nullptr);
        assets_test_fuzz_fixture_reset(&ff);
        ev_inject_reset();
        ux_test_check_reset(test_loc_here());
        engine_step();

        struct ux_fuzz_state s = { .rail_visible = true, .status_visible = true };
        ux_fuzz_step_begin(&s);
        test_fuzz_steps(&fz, &s, ops, 8, 32, ux_fuzz_check_invariants);
        config_close(&s.cfg);
        strbuf_free(&s.cmd);
        arr_free(&s.ids);

        ux_fuzz_check_double_step(test_loc_here());
        expect_eq(glad_glGetError(), ux_gl_no_error);
        ux_test_check_stderr(test_loc_here(), true);

        if (fz.mode == test_fuzz_mode_prng
                && ((fz.iter % 4) == 0 || fz.iter + 1 == fz.iters))
        {
            locus_cleanup(image_free) struct image img = engine_capture();
            expect(!image_is_nil(img));
            expect_eq(img.w, 640U);
            expect_eq(img.h, 400U);
            expect_eq(glad_glGetError(), ux_gl_no_error);
        }
    }

    ux_assets_set_db(nullptr);
    expect_eq(glad_glGetError(), ux_gl_no_error);
    ux_test_headless_end();
    expect(!engine_initialized());
    expect(!engine_has_gl());
    expect(!engine_is_headless());
}

static void t_ux_scroll_clip_elem_rect(void)
{
    ux_test_begin_rect(make_rect(0, 0, 1280, 260));
    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();

    // In a short 260px window, top widget 'name' is visible while bottom 'menu_btn'
    // is clipped out of the scroll viewport.
    struct rect r_name = ux_elem_rect(ux_view_showcase, str_lit("name"));
    expect_gt(r_name.w, 0);
    expect_gt(r_name.h, 0);
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("menu_btn"))));

    // Scrolling down clips 'name' out at the top and reveals 'menu_btn' inside viewport.
    static constexpr char scroll_down[] =
            "(mouse (pos showcase.name))\n"
            "(scroll (0 -20))\n"
            "(frame)\n";
    expect(ux_script_run_mem("scroll_clip", scroll_down, sizeof(scroll_down) - 1, 0));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("name"))));
    struct rect r_menu = ux_elem_rect(ux_view_showcase, str_lit("menu_btn"));
    expect_gt(r_menu.w, 0);
    expect_gt(r_menu.h, 0);

    ux_test_end();
}

static void t_ux_reset_clears_overlays_and_state(void)
{
    ux_test_begin();
    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();

    // Switch to Lists, record initial palette list height, and drag splitter down.
    static constexpr char tab_lists[] = "(click left (pos showcase.tab_lists))\n";
    expect(ux_script_run_mem("tab_lists", tab_lists, sizeof(tab_lists) - 1, 0));
    struct rect init_list = ux_elem_rect(ux_view_showcase, str_lit("list"));
    expect_gt(init_list.h, 0);

    static constexpr char drag_split[] =
            "(drag left (pos showcase.split) (pos showcase.split (0 80)) 2)\n";
    expect(ux_script_run_mem("drag_split", drag_split, sizeof(drag_split) - 1, 0));
    struct rect grown_list = ux_elem_rect(ux_view_showcase, str_lit("list"));
    expect_gt(grown_list.h, init_list.h);

    // Switch to Inspector and open color popover, standalone modal, tooltip, and capture.
    static constexpr char open_cp[] =
            "(click left (pos showcase.tab_inspector))\n"
            "(click left (pos showcase.color_swatch))\n";
    expect(ux_script_run_mem("open_cp", open_cp, sizeof(open_cp) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("color_popover"))));
    expect(ui_overlay_active());

    struct ui_dialog *modal = ui_dialog_alloc_alert("Alert", "Active modal");
    ui_dialog_open(modal);
    expect(ui_dialog_is_open(modal));
    expect(ui_overlay_has_modal());

    ui_tooltip_set(make_rect(0, 0, 100, 100), ui_str_c("stale tooltip"));
    expect(ui_tooltip_active());

    struct ui_widget cap_w = make_ui_widget(make_dim(10, 10));
    ui_capture_set(&cap_w, ev_button_left);
    expect(ui_capture_any());

    ux_reset();
    expect(!ui_overlay_active());
    expect(!ui_overlay_has_modal());
    expect(!ui_dialog_is_open(modal));
    expect(!ui_tooltip_active());
    expect(!ui_capture_any());
    expect(!ui_color_is_open(nullptr));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("color_popover"))));

    // Re-showing showcase restores initial palette height cleanly.
    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();
    expect(ux_script_run_mem("tab_lists2", tab_lists, sizeof(tab_lists) - 1, 0));
    struct rect reset_list = ux_elem_rect(ux_view_showcase, str_lit("list"));
    expect_eq(reset_list.h, init_list.h);

    ui_dialog_free(modal);
    ux_test_end();
}

static void t_ux_showcase_file_dialog_overwrite_and_filter(void)
{
    ux_test_begin();
    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_ux_fd_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf target = {0};
    path_join(&target, make_str_cstr(tmp.path), str_lit("existing.locus"));
    test_write_file(test_loc_here(), strbuf_cstr(&target), "data", 4);

    // 1. Open Save File in showcase, type existing path, confirm overwrite through ux_event().
    static constexpr char open_save[] =
            "(click left (pos showcase.tab_dialogs))\n"
            "(click left (pos showcase.save_file))\n";
    expect(ux_script_run_mem("ux_fd_save", open_save, sizeof(open_save) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("file_dialog"))));

    // Replace default filename with full existing target path and submit via Ok button.
    static constexpr char sel_all[] = "(press \"a\" ctrl)\n";
    expect(ux_script_run_mem("ux_fd_sel", sel_all, sizeof(sel_all) - 1, 0));
    for (size_t i = 0; i < target.len; ++i)
        ev_inject_text((uint32_t) (unsigned char) target.str[i]);
    engine_step();

    static constexpr char click_ok[] = "(click left (pos showcase.file_dialog.ok))\n";
    expect(ux_script_run_mem("ux_fd_ok", click_ok, sizeof(click_ok) - 1, 0));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("modal"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("modal_ok"))));

    // Clicking Overwrite confirms and closes both overwrite and file_dialog under ux_event().
    static constexpr char confirm_ow[] = "(click left (pos showcase.modal_ok))\n";
    expect(ux_script_run_mem("ux_fd_ow", confirm_ow, sizeof(confirm_ow) - 1, 0));
    expect(!ui_overlay_has_modal());
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("modal"))));
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("file_dialog"))));

    // 2. Open File dialog and open its filter dropdown -> showcase.menu resolves it.
    static constexpr char open_filter[] =
            "(click left (pos showcase.open_file))\n"
            "(click left (pos showcase.file_dialog.filter))\n";
    expect(ux_script_run_mem("ux_fd_filter", open_filter, sizeof(open_filter) - 1, 0));
    struct rect menu_r = ux_elem_rect(ux_view_showcase, str_lit("menu"));
    expect_gt(menu_r.w, 0);
    expect_gt(menu_r.h, 0);

    // Click second filter item ("All Files (*)") -> menu closes and file dialog stays open.
    unit row1_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row_h + ui_st.menu.row_h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, row1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("menu"))));
    expect(!rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("file_dialog"))));

    static constexpr char esc[] = "(press escape)\n";
    expect(ux_script_run_mem("ux_fd_esc", esc, sizeof(esc) - 1, 0));
    expect(!ui_overlay_has_modal());
    ux_test_end();
}

static void t_ux_side_dock_reserves_back_width(void)
{
    ux_test_begin_rect(make_rect(0, 0, 640, 400));
    engine_step();

    struct rect canvas0 = ux_elem_rect(ux_view_editor, str_lit("canvas"));
    expect_eq(canvas0.x, ui_rail_w);
    expect_eq(canvas0.y, 0);
    expect_eq(canvas0.w, 640 - ui_rail_w);
    expect_eq(canvas0.h, 400 - ui_status_h);

    // Opening overlay drawers never shifts or shrinks the back canvas (zero reflow).
    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();

    struct rect sc = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    expect_eq(sc.x, ui_rail_w);
    expect_gt(sc.w, 0);
    expect(rect_eq(ux_elem_rect(ux_view_editor, str_lit("canvas")), canvas0));

    // Drag showcase right edge all the way to the viewport edge; clamps to canvas_r.w
    // and back canvas stays completely unchanged.
    ev_inject_mouse(make_pos(sc.x + sc.w, sc.y + sc.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(635, sc.y + sc.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    struct rect sc_after = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    expect_le(sc_after.w, 640 - ui_rail_w);
    expect(rect_eq(ux_elem_rect(ux_view_editor, str_lit("canvas")), canvas0));

    // Opening Right drawer simultaneously on a narrow 640px viewport shrinks overlay
    // widths proportionally without overlapping AND without permanently overwriting
    // each panel's preferred w.size.w across window resize.
    ux_show_slot(ux_view_assets, ux_slot_right);
    engine_step();

    struct rect sc_narrow = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    struct rect ax_narrow = ux_elem_rect(ux_view_assets, str_lit("panel"));
    expect_gt(sc_narrow.w, 0);
    expect_gt(ax_narrow.w, 0);
    expect_eq(sc_narrow.x, ui_rail_w);
    expect_le(sc_narrow.x + sc_narrow.w, ax_narrow.x);
    expect_eq(ax_narrow.x + ax_narrow.w, 640);
    expect(rect_eq(ux_elem_rect(ux_view_editor, str_lit("canvas")), canvas0));

    engine_test_resize(make_rect(0, 0, 1280, 800));
    engine_step();
    struct rect sc_wide = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    struct rect ax_wide = ux_elem_rect(ux_view_assets, str_lit("panel"));
    expect_eq(sc_wide.w, sc_after.w);
    expect_gt(ax_wide.w, ax_narrow.w);
    struct rect canvas_wide = ux_elem_rect(ux_view_editor, str_lit("canvas"));
    expect_eq(canvas_wide.x, ui_rail_w);
    expect_eq(canvas_wide.w, 1280 - ui_rail_w);
    expect_eq(canvas_wide.h, 800 - ui_status_h);

    ux_test_end();
}


static void t_ux_outside_right_click_dismisses_menu(void)
{
    ux_test_begin();
    ux_show_slot(ux_view_showcase, ux_slot_left);
    engine_step();

    struct rect panel = ux_elem_rect(ux_view_showcase, str_lit("panel"));
    require(expect_gt(panel.w, 0));
    require(expect_gt(panel.h, 0));

    // Right-click inside showcase opens context menu.
    struct pos p1 = make_pos(panel.x + 20, panel.y + panel.h - 20);
    ev_inject_mouse(p1, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect menu_r = ux_elem_rect(ux_view_showcase, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));

    // Right-click outside menu (still inside showcase panel) dismisses without re-opening.
    struct pos p2 = make_pos(panel.x + 12, panel.y + 40);
    if (rect_contains(menu_r, p2))
        p2 = make_pos(panel.x + panel.w - 12, panel.y + panel.h - 12);
    require(expect(!rect_contains(menu_r, p2)));

    ev_inject_mouse(p2, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    expect(rect_is_nil(ux_elem_rect(ux_view_showcase, str_lit("menu"))));

    ux_test_end();
}

static void t_ux_editor_modals_activate_editor(void)
{
    ux_test_begin();
    engine_step();

    // Pressing Ctrl+N while ux_view_light occupies ux_slot_back opens first-class
    // ux_view_new_map without forcing ux_slot_back away from light until Create.
    ux_show(ux_view_light);
    engine_step();
    expect_eq(ux_slot(ux_slot_back), ux_view_light);

    ux_test_press_key('n', ev_mods_ctrl);
    expect_eq(ux_slot(ux_slot_back), ux_view_light);
    expect(ui_overlay_has_modal());
    struct rect nm_r = ux_elem_rect(ux_view_new_map, str_lit("modal"));
    expect(!rect_is_nil(nm_r));
    const struct ui_panel *fp = ui_focus_panel();
    require_not_null(fp);
    expect(rect_eq(fp->w.r, nm_r));

    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_overlay_has_modal());
    expect_eq(ux_slot(ux_slot_back), ux_view_light);

    // Creating a map from ux_view_new_map while light is active switches to ux_view_editor.
    ux_test_press_key('n', ev_mods_ctrl);
    expect(!rect_is_nil(ux_elem_rect(ux_view_new_map, str_lit("modal"))));
    ux_test_click_elem(test_loc_here(), ux_view_new_map, "new_map_create");
    expect(!ui_overlay_has_modal());
    expect_eq(ux_slot(ux_slot_back), ux_view_editor);

    // Opening Preferences while ux_slot_back is nil works independently as a first-class modal.
    ux_hide(ux_view_editor);
    expect_eq(ux_slot(ux_slot_back), ux_view_nil);
    ux_show_arg(ux_view_prefs, ux_prefs_tab_presets);
    engine_step();
    expect_eq(ux_slot(ux_slot_back), ux_view_nil);
    expect(ui_overlay_has_modal());
    struct rect pr_r = ux_elem_rect(ux_view_prefs, str_lit("modal"));
    expect(!rect_is_nil(pr_r));
    fp = ui_focus_panel();
    require_not_null(fp);
    expect(rect_eq(fp->w.r, pr_r));
    expect(!rect_is_nil(ux_elem_rect(ux_view_prefs, str_lit("prefs_presets_list"))));

    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_overlay_has_modal());

    // Hiding rail while its Locus menu is open must dismiss the popup overlay.
    ux_test_click_elem(test_loc_here(), ux_view_rail, "menu_btn");
    expect(!rect_is_nil(ux_elem_rect(ux_view_rail, str_lit("menu"))));
    expect(ui_overlay_active());
    ux_hide(ux_view_rail);
    expect(!ui_overlay_active());

    ux_test_end();
}

struct ux_sync_spy
{
    struct ui_panel *panel;
    uint32_t sync_count;
    uint32_t last_dirty;
};

static void ux_sync_spy_free(void *state)
{
    struct ux_sync_spy *spy = state;
    ui_panel_free(spy->panel);
    mem_free(spy);
}

static void ux_sync_spy_sync(void *state, uint32_t dirty)
{
    struct ux_sync_spy *spy = state;
    spy->sync_count++;
    spy->last_dirty = dirty;
}

static void t_ux_register_and_dirty_sync(void)
{
    ux_test_begin();
    engine_step();

    ux_unregister(ux_view_map);
    struct ux_sync_spy *spy = mem_alloc_t(spy);
    spy->panel = ux_drawer_alloc("Spy", ui_panel_edge_right, 260, 200, 360);
    ux_register(&(struct ux_view_state) {
        .state = spy,
        .view = ux_view_map,
        .slots = ux_slot_left,
        .topics = session_topic_tool | ux_topic_slots | ux_topic_cmds,
        .panel = spy->panel,
        .fn = { .free = ux_sync_spy_free, .sync = ux_sync_spy_sync },
    });

    // Hidden views accumulate dirty topics without running fn.sync until shown.
    expect_eq(spy->sync_count, 0U);
    expect_eq(spy->panel->w.size.w, 260);

    session_set_tool(session_tool_wall);
    ux_show(ux_view_tool);
    ux_hide(ux_view_tool);
    expect(ui_cmd_bind(ux_cmd_tool_wall, (struct ui_shortcut) { .key = 'q' }));
    engine_step();
    expect_eq(spy->sync_count, 0U);

    // First ux_show flushes all accumulated topics at once.
    ux_show(ux_view_map);
    expect_eq(spy->sync_count, 1U);
    expect_eq(spy->last_dirty, session_topic_tool | ux_topic_slots | ux_topic_cmds);

    // While visible, topic changes flush on next engine_step() and via ux_sync_view().
    session_set_tool(session_tool_select);
    engine_step();
    expect_eq(spy->sync_count, 2U);
    expect(spy->last_dirty & session_topic_tool);

    session_set_tool(session_tool_wall);
    ux_sync_view(ux_view_map);
    expect_eq(spy->sync_count, 3U);
    expect(spy->last_dirty & session_topic_tool);

    ux_test_end();
}

static void t_ux_modal_show_arg_and_focus_restore(void)
{
    ux_test_begin();
    engine_step();

    ux_show(ux_view_map);
    engine_step();
    struct ui_panel *map_p = ui_focus_panel();
    require_not_null(map_p);
    struct ui_input *map_name = (struct ui_input *) ui_layout_find_id(&map_p->layout, str_lit("map_name"));
    require_not_null(map_name);

    ux_test_click_elem(test_loc_here(), ux_view_map, "map_name");
    expect_eq(ui_focus_panel(), map_p);
    expect_eq(ui_focus_element(), &map_name->w);

    // ux_show_arg opens prefs directly on requested tab and restores pre-modal focus on close.
    ux_show_arg(ux_view_prefs, ux_prefs_tab_presets);
    engine_step();
    expect(!rect_is_nil(ux_elem_rect(ux_view_prefs, str_lit("prefs_presets_list"))));
    expect_ne(ui_focus_panel(), map_p);
    ux_test_click_elem(test_loc_here(), ux_view_prefs, "prefs_cancel");
    expect_eq(ui_focus_panel(), map_p);
    expect_eq(ui_focus_element(), &map_name->w);

    ux_show_arg(ux_view_prefs, ux_prefs_tab_layers);
    engine_step();
    expect(!rect_is_nil(ux_elem_rect(ux_view_prefs, str_lit("prefs_layers_list"))));
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(ui_focus_panel(), map_p);
    expect_eq(ui_focus_element(), &map_name->w);

    // ux_view_new_map focuses new_map_name cleanly and restores pre-modal focus on cancel.
    ux_show(ux_view_new_map);
    engine_step();
    expect(ui_focus_is_text_input());
    expect_ne(ui_focus_panel(), map_p);
    ux_test_click_elem(test_loc_here(), ux_view_new_map, "new_map_cancel");
    expect_eq(ui_focus_panel(), map_p);
    expect_eq(ui_focus_element(), &map_name->w);

    ux_test_end();
}

static void t_ux_workspace_slot_transitions(void)
{
    ux_test_begin();
    engine_step();

    // Closing Assets via panel X during an active bg pick synchronously cancels pick & updates pin.
    ux_workspace_set_tool(session_tool_wall, false);
    engine_step();
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);
    expect_eq(ux_workspace_assets_pin(), ux_assets_pin_auto);

    ux_workspace_begin_level_bg_pick(session_map()->active_level);
    engine_step();
    require(session_picking_level_bg() != map_id_nil);
    expect(ui_scope_is_active(ux_scope_editor_pick));
    expect(ux_assets_is_picking());

    ux_test_click_elem(test_loc_here(), ux_view_assets, "close");
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect(!ui_scope_is_active(ux_scope_editor_pick));
    expect(!ux_assets_is_picking());
    expect_eq(ux_workspace_assets_pin(), ux_assets_pin_closed);

    // restore_tool_drawer restores tool drawer across structure drawer toggles,
    // and clears when leaving {tool, map, scene, history}.
    ux_test_click_elem(test_loc_here(), ux_view_rail, "tool_wall");
    expect_eq(ux_slot(ux_slot_left), ux_view_tool);
    ux_workspace_toggle_left(ux_view_map);
    expect_eq(ux_slot(ux_slot_left), ux_view_map);
    ux_workspace_toggle_left(ux_view_map);
    expect_eq(ux_slot(ux_slot_left), ux_view_tool);

    ux_workspace_toggle_left(ux_view_map);
    ux_show(ux_view_showcase);
    expect_eq(ux_slot(ux_slot_left), ux_view_showcase);
    ux_hide(ux_view_showcase);
    ux_workspace_toggle_left(ux_view_map);
    expect_eq(ux_slot(ux_slot_left), ux_view_map);
    ux_workspace_toggle_left(ux_view_map);
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);

    ux_test_end();
}

static void t_ux_grid_form_id_prefix(void)
{
    ux_test_begin();

    struct ui_panel *p = ux_drawer_alloc("Grid Form Prefix", ui_panel_edge_right, 300, 220, 420);
    struct ux_grid_form f = {0};
    ux_grid_form_init(&f, (struct ux_grid_form_opts) {
        .has_sizing = true,
        .live_edit = false,
    });

    ui_layout_build(p) {
        ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .id_prefix = "custom_") {
            ux_grid_form_build(&f, &p->layout, 96);
        }
    }

    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_cfg_resolve_default(session_presets());
    ux_grid_form_load_preset(&f, &def);
    ui_panel_show(p);
    ui_panel_solve(p, make_rect(0, 0, 300, 500));

    static const char *const prefixed[] = {
        "custom_mode_grid", "custom_mode_print", "custom_paper",
        "custom_grid_kind", "custom_cell_scale", "custom_ppi",
    };
    for (size_t i = 0; i < array_len(prefixed); ++i) {
        struct rect r = ui_panel_elem(p, make_str_cstr(prefixed[i]));
        expect_gt(r.w, 0);
        expect_gt(r.h, 0);
    }

    expect(rect_is_nil(ui_panel_elem(p, str_lit("grid_kind"))));
    expect(rect_is_nil(ui_panel_elem(p, str_lit("ppi"))));

    ux_grid_form_free(&f);
    ui_panel_free(p);
    ux_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case ux_tests[] = {
    test_case(ux_slot_and_view_parse),
    test_case(ux_fixed_chrome_visibility),
    test_case(ux_elem_lookup),
    test_case(ux_showcase_visibility_and_elem),
    test_case(ux_showcase_interaction),
    test_case(ux_light_visibility_and_elem),
    test_case(ux_scroll_clip_elem_rect),
    test_case(ux_reset_clears_overlays_and_state),
    test_case(ux_showcase_file_dialog_overwrite_and_filter),
    test_case(ux_side_dock_reserves_back_width),
    test_case(ux_outside_right_click_dismisses_menu),
    test_case(ux_editor_modals_activate_editor),
    test_case(ux_register_and_dirty_sync),
    test_case(ux_modal_show_arg_and_focus_restore),
    test_case(ux_workspace_slot_transitions),
    test_case(ux_grid_form_id_prefix),
    test_fuzz_case(ux_fuzz),
};
