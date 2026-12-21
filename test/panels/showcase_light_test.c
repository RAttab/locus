/* showcase_light_test.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// showcase tests
// -----------------------------------------------------------------------------

static void t_showcase_visibility_and_elem(void)
{
    panels_test_begin();
    engine_step();

    // Left/right drawers start closed and editor occupies chrome_slot_back.
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_editor);

    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_showcase);

    struct rect panel = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    expect_gt(panel.w, 0);
    expect_gt(panel.h, 0);

    static const char *const elems[] = {
        "tabs", "tab_inspector", "tab_lists", "tab_dialogs",
        "sec_light", "name", "falloff", "radius", "offset", "color", "color.swatch",
        "shadows", "hard_edges", "apply", "reset", "bake",
        "sec_export", "progress", "busy", "count", "reset_link", "menu_btn",
    };
    for (size_t i = 0; i < array_len(elems); ++i) {
        struct rect r = chrome_elem_rect(chrome_view_showcase, make_str_cstr(elems[i]));
        expect_gt(r.w, 0);
        expect_gt(r.h, 0);
        expect_ge(r.x, panel.x);
        expect_ge(r.y, panel.y);
        expect_le(r.x + r.w, panel.x + panel.w);
        expect_le(r.y + r.h, panel.y + panel.h);
    }

    static const char *const hidden_elems[] = {
        "list", "split", "tree", "open_menu", "open_confirm",
        "dialog_status", "modal", "file_dialog", "color.popover", "menu", "bogus",
    };
    for (size_t i = 0; i < array_len(hidden_elems); ++i)
        expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, make_str_cstr(hidden_elems[i]))));

    // Hiding clears the slot and returns nil rects for all elements.
    chrome_hide(chrome_view_showcase);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("panel"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("apply"))));

    // Showing on chrome_slot_left restores the left-docked panel.
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_showcase);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    struct rect left_panel = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    expect_eq(left_panel.x, ui_rail_w);

    // Toggle hides and restores, and chrome_reset clears dockable slots.
    chrome_toggle(chrome_view_showcase);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    chrome_toggle(chrome_view_showcase);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_showcase);

    chrome_reset();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("panel"))));

    panels_test_end();
}

static void t_showcase_interaction(void)
{
    panels_test_begin();
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();

    // Toggle showcase off and back on, focusing name input.
    static constexpr char toggle_off[] = "(chrome.toggle showcase)\n";
    expect(chrome_script_run_mem("toggle_off", toggle_off, sizeof(toggle_off) - 1, 0));
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("panel"))));

    static constexpr char toggle_on[] = "(chrome.toggle showcase)\n";
    expect(chrome_script_run_mem("toggle_on", toggle_on, sizeof(toggle_on) - 1, 0));
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_showcase);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("panel"))));
    const struct ui_widget *fw = ui_focus_element();
    require_not_null(fw);
    expect(rect_eq(fw->r, chrome_elem_rect(chrome_view_showcase, str_lit("name"))));

    // Hovering Apply publishes tooltip; clicking increments counter.
    static constexpr char hover_btn[] = "(mouse (pos showcase.apply))\n(frame)\n";
    expect(chrome_script_run_mem("hover_btn", hover_btn, sizeof(hover_btn) - 1, 0));
    expect(ui_tooltip_active());
    expect(str_contains(ui_tooltip_str(), str_lit("Apply")));

    test_stderr_clear();
    static constexpr char click_btn[] = "(click left (pos showcase.apply))\n";
    expect(chrome_script_run_mem("click_btn", click_btn, sizeof(click_btn) - 1, 0));
    char log_buf[256] = {0};
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase apply (43)"));

    // Clicking disabled Bake button does nothing; clicking Reset link resets counter.
    test_stderr_clear();
    static constexpr char click_disabled[] = "(click left (pos showcase.bake))\n";
    expect(chrome_script_run_mem("click_disabled", click_disabled, sizeof(click_disabled) - 1, 0));
    expect_eq(test_stderr_read(log_buf, sizeof(log_buf)), 0U);

    test_stderr_clear();
    static constexpr char click_link[] = "(click left (pos showcase.reset_link))\n";
    expect(chrome_script_run_mem("click_link", click_link, sizeof(click_link) - 1, 0));
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase reset"));

    // Focusing input and typing + pressing Return logs updated text.
    test_stderr_clear();
    static constexpr char edit_input[] =
            "(click left (pos showcase.name))\n"
            "(text \" II\")\n"
            "(press return)\n";
    expect(chrome_script_run_mem("edit_input", edit_input, sizeof(edit_input) - 1, 0));
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase input: Tavern Hearth II"));

    // Dropdown and color popover open and dismiss via Escape; section collapses/expands.
    static constexpr char popovers_and_sec[] =
            "(click left (pos showcase.falloff))\n";
    expect(chrome_script_run_mem("open_dd", popovers_and_sec, sizeof(popovers_and_sec) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("menu"))));
    static constexpr char close_esc[] = "(press escape)\n";
    expect(chrome_script_run_mem("close_dd", close_esc, sizeof(close_esc) - 1, 0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("menu"))));

    static constexpr char open_cp[] = "(click left (pos showcase.color.swatch))\n";
    expect(chrome_script_run_mem("open_cp", open_cp, sizeof(open_cp) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("color.popover"))));
    expect(chrome_script_run_mem("close_cp", close_esc, sizeof(close_esc) - 1, 0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("color.popover"))));

    static constexpr char toggle_sec[] = "(click left (pos showcase.sec_light))\n";
    expect(chrome_script_run_mem("collapse_sec", toggle_sec, sizeof(toggle_sec) - 1, 0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("name"))));
    expect(chrome_script_run_mem("expand_sec", toggle_sec, sizeof(toggle_sec) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("name"))));

    // Tab and Shift+Tab cycle focus through Inspector widgets, skipping disabled Bake.
    static constexpr char step_tab[] = "(press tab)\n";
    expect(chrome_script_run_mem("focus_tabs", step_tab, sizeof(step_tab) - 1, 0));
    fw = ui_focus_element();
    require_not_null(fw);
    expect(rect_eq(fw->r, chrome_elem_rect(chrome_view_showcase, str_lit("tabs"))));

    static const char *const tab_order[] = {
        "sec_light", "name", "falloff", "radius", "offset", "color",
        "shadows", "hard_edges", "apply", "reset", "sec_export",
        "busy", "reset_link", "menu_btn", "tabs",
    };
    for (size_t i = 0; i < array_len(tab_order); ++i) {
        expect(chrome_script_run_mem("step_tab", step_tab, sizeof(step_tab) - 1, 0));
        fw = ui_focus_element();
        require_not_null(fw);
        expect(rect_eq(fw->r, chrome_elem_rect(chrome_view_showcase, make_str_cstr(tab_order[i]))));
    }
    static const char *const shift_tab_order[] = {
        "menu_btn", "reset_link", "busy", "sec_export",
        "reset", "apply", "hard_edges", "shadows", "color",
        "offset", "radius", "falloff", "name", "sec_light", "tabs",
    };
    for (size_t i = 0; i < array_len(shift_tab_order); ++i) {
        static constexpr char step_shift_tab[] = "(press tab shift)\n";
        expect(chrome_script_run_mem("step_shift_tab", step_shift_tab, sizeof(step_shift_tab) - 1, 0));
        fw = ui_focus_element();
        require_not_null(fw);
        expect(rect_eq(fw->r, chrome_elem_rect(chrome_view_showcase, make_str_cstr(shift_tab_order[i]))));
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
    expect(chrome_script_run_mem("tab_lists", tab_lists, sizeof(tab_lists) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("list"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("split"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("tree"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("apply"))));

    // Dialogs tab opens context menu, confirm modal, and file dialog.
    static constexpr char tab_dialogs[] = "(click left (pos showcase.tab_dialogs))\n";
    expect(chrome_script_run_mem("tab_dialogs", tab_dialogs, sizeof(tab_dialogs) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("open_menu"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("dialog_status"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("list"))));

    test_stderr_clear();
    static constexpr char confirm_flow[] = "(click left (pos showcase.open_confirm))\n";
    expect(chrome_script_run_mem("open_confirm", confirm_flow, sizeof(confirm_flow) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("modal"))));
    static constexpr char confirm_ok[] = "(click left (pos showcase.modal_ok))\n";
    expect(chrome_script_run_mem("confirm_ok", confirm_ok, sizeof(confirm_ok) - 1, 0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("modal"))));
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Confirm: Delete"));

    static constexpr char open_fd[] = "(click left (pos showcase.open_file))\n";
    expect(chrome_script_run_mem("open_fd", open_fd, sizeof(open_fd) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("file_dialog"))));
    expect(chrome_script_run_mem("close_fd", close_esc, sizeof(close_esc) - 1, 0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("file_dialog"))));

    test_stderr_clear();
    static constexpr char alert_flow[] = "(click left (pos showcase.open_alert))\n";
    expect(chrome_script_run_mem("open_alert", alert_flow, sizeof(alert_flow) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("modal"))));
    expect(chrome_script_run_mem("alert_ok", confirm_ok, sizeof(confirm_ok) - 1, 0));
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Alert: OK"));

    // Right-clicking inside showcase opens the context menu.
    static constexpr char rclick_menu[] = "(click right (pos showcase.dialog_status))\n";
    expect(chrome_script_run_mem("rclick_menu", rclick_menu, sizeof(rclick_menu) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("menu"))));
    expect(chrome_script_run_mem("close_rmenu", close_esc, sizeof(close_esc) - 1, 0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("menu"))));

    // Dragging the showcase panel's right edge resizes it live (clamped to [240, 640]).
    struct rect sc_before = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    ev_inject_mouse(make_pos(sc_before.x + sc_before.w, sc_before.y + sc_before.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(sc_before.x + sc_before.w + 80, sc_before.y + sc_before.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect sc_after = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    expect_eq(sc_after.w, sc_before.w + 80);

    static constexpr char tab_insp[] =
            "(click left (pos showcase.tab_inspector))\n"
            "(click left (pos showcase.busy))\n";
    expect(chrome_script_run_mem("tab_insp", tab_insp, sizeof(tab_insp) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("apply"))));

    // Panel X close button hides showcase and clears chrome_slot_left.
    struct ui_panel *sc_panel = ui_focus_panel();
    require_not_null(sc_panel);
    expect(rect_eq(sc_panel->w.r, chrome_elem_rect(chrome_view_showcase, str_lit("panel"))));
    struct rect close_r = ui_panel_close_rect(sc_panel);
    expect_gt(close_r.w, 0);
    expect_gt(close_r.h, 0);

    char close_script[64] = {0};
    int close_len = snprintf(close_script, sizeof(close_script), "(click left (%ld %ld))\n",
            close_r.x + close_r.w / 2, close_r.y + close_r.h / 2);
    require(expect_gt(close_len, 0));
    expect(chrome_script_run_mem("close_x", close_script, (size_t) close_len, 0));
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("panel"))));

    panels_test_end();
}

static void t_showcase_scroll_clip_elem_rect(void)
{
    panels_test_begin_rect(make_rect(0, 0, 1280, 260));
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();

    // In a short 260px window, top widget 'name' is visible while bottom 'menu_btn'
    // is clipped out of the scroll viewport.
    struct rect r_name = chrome_elem_rect(chrome_view_showcase, str_lit("name"));
    expect_gt(r_name.w, 0);
    expect_gt(r_name.h, 0);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("menu_btn"))));

    // Scrolling down clips 'name' out at the top and reveals 'menu_btn' inside viewport.
    static constexpr char scroll_down[] =
            "(mouse (pos showcase.name))\n"
            "(scroll (0 -20))\n"
            "(frame)\n";
    expect(chrome_script_run_mem("scroll_clip", scroll_down, sizeof(scroll_down) - 1, 0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("name"))));
    struct rect r_menu = chrome_elem_rect(chrome_view_showcase, str_lit("menu_btn"));
    expect_gt(r_menu.w, 0);
    expect_gt(r_menu.h, 0);

    panels_test_end();
}

static void t_showcase_file_dialog_overwrite_and_filter(void)
{
    panels_test_begin();
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_panels_fd_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf target = {0};
    path_join(&target, make_str_cstr(tmp.path), str_lit("existing.locus"));
    test_write_file(test_loc_here(), strbuf_cstr(&target), "data", 4);

    // 1. Open Save File in showcase, type existing path, confirm overwrite through chrome_event().
    static constexpr char open_save[] =
            "(click left (pos showcase.tab_dialogs))\n"
            "(click left (pos showcase.save_file))\n";
    expect(chrome_script_run_mem("chrome_fd_save", open_save, sizeof(open_save) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("file_dialog"))));

    static constexpr char sel_all[] = "(press \"a\" ctrl)\n";
    expect(chrome_script_run_mem("chrome_fd_sel", sel_all, sizeof(sel_all) - 1, 0));
    for (size_t i = 0; i < target.len; ++i)
        ev_inject_text((uint32_t) (unsigned char) target.str[i]);
    engine_step();

    static constexpr char click_ok[] = "(click left (pos showcase.file_dialog.ok))\n";
    expect(chrome_script_run_mem("chrome_fd_ok", click_ok, sizeof(click_ok) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("modal"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("modal_ok"))));

    static constexpr char confirm_ow[] = "(click left (pos showcase.modal_ok))\n";
    expect(chrome_script_run_mem("chrome_fd_ow", confirm_ow, sizeof(confirm_ow) - 1, 0));
    expect(!ui_overlay_has_modal());
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("modal"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("file_dialog"))));

    // 2. Open File dialog and open its filter dropdown -> showcase.menu resolves it.
    static constexpr char open_filter[] =
            "(click left (pos showcase.open_file))\n"
            "(click left (pos showcase.file_dialog.filter))\n";
    expect(chrome_script_run_mem("chrome_fd_filter", open_filter, sizeof(open_filter) - 1, 0));
    struct rect menu_r = chrome_elem_rect(chrome_view_showcase, str_lit("menu"));
    expect_gt(menu_r.w, 0);
    expect_gt(menu_r.h, 0);

    unit row1_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, row1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("menu"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("file_dialog"))));

    static constexpr char esc[] = "(press escape)\n";
    expect(chrome_script_run_mem("chrome_fd_esc", esc, sizeof(esc) - 1, 0));
    expect(!ui_overlay_has_modal());
    panels_test_end();
}

static bool showcase_light_save_shot(const char *path)
{
    locus_cleanup(strbuf_free) struct strbuf cmd = {0};
    strbuf_fmt(&cmd, "(shot \"%s\")\n", path);
    return chrome_script_run_mem("shot", strbuf_cstr(&cmd), cmd.len, 0);
}

static void t_showcase_headless(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_panels_showcase_XXXXXX");
    require(dir.ok);

    panels_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });

    char shot_insp[PATH_MAX] = {0};
    char shot_tip[PATH_MAX] = {0};
    char shot_ctrl[PATH_MAX] = {0};
    char shot_lists[PATH_MAX] = {0};
    char shot_split[PATH_MAX] = {0};
    char shot_dd[PATH_MAX] = {0};
    char shot_color[PATH_MAX] = {0};
    char shot_menu[PATH_MAX] = {0};
    char shot_dialogs[PATH_MAX] = {0};
    char shot_modal[PATH_MAX] = {0};
    char shot_fd[PATH_MAX] = {0};
    char shot_fd_menu[PATH_MAX] = {0};
    test_join_path(shot_insp, sizeof(shot_insp), dir.path, "01_inspector.png");
    test_join_path(shot_tip, sizeof(shot_tip), dir.path, "01b_tooltip.png");
    test_join_path(shot_ctrl, sizeof(shot_ctrl), dir.path, "01c_controls.png");
    test_join_path(shot_lists, sizeof(shot_lists), dir.path, "02_lists.png");
    test_join_path(shot_split, sizeof(shot_split), dir.path, "02b_split.png");
    test_join_path(shot_dd, sizeof(shot_dd), dir.path, "03_dropdown.png");
    test_join_path(shot_color, sizeof(shot_color), dir.path, "04_color.png");
    test_join_path(shot_menu, sizeof(shot_menu), dir.path, "05_menu.png");
    test_join_path(shot_dialogs, sizeof(shot_dialogs), dir.path, "06_dialogs.png");
    test_join_path(shot_modal, sizeof(shot_modal), dir.path, "07_modal.png");
    test_join_path(shot_fd, sizeof(shot_fd), dir.path, "08_file_dialog.png");
    test_join_path(shot_fd_menu, sizeof(shot_fd_menu), dir.path, "09_file_dialog_menu.png");

    static constexpr char init_src[] = "(chrome.reset)\n(chrome.show showcase left)\n(frame)\n";
    expect(chrome_script_run_mem("sc_init", init_src, sizeof(init_src) - 1, 0));
    expect(showcase_light_save_shot(shot_insp));

    struct rect r_panel = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    struct rect r_rail = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    struct rect r_shadows = chrome_elem_rect(chrome_view_showcase, str_lit("shadows"));
    struct rect r_progress = chrome_elem_rect(chrome_view_showcase, str_lit("progress"));
    struct rect r_radius = chrome_elem_rect(chrome_view_showcase, str_lit("radius"));
    expect_gt(r_panel.w, 0);
    expect_gt(r_rail.w, 0);
    expect_gt(r_shadows.w, 0);
    expect_gt(r_progress.w, 0);
    expect_gt(r_radius.w, 0);

    static constexpr char hover_tip[] = "(mouse (pos showcase.apply))\n(frame)\n";
    expect(chrome_script_run_mem("sc_tip", hover_tip, sizeof(hover_tip) - 1, 0));
    expect(showcase_light_save_shot(shot_tip));

    static constexpr char tweak_ctrls[] =
            "(click left (pos showcase.shadows))\n"
            "(click left (pos showcase.busy))\n"
            "(drag left (pos showcase.radius) (pos showcase.radius (48 0)) 3)\n"
            "(mouse (0 0))\n"
            "(frame)\n";
    expect(chrome_script_run_mem("sc_ctrl", tweak_ctrls, sizeof(tweak_ctrls) - 1, 0));
    expect(showcase_light_save_shot(shot_ctrl));

    static constexpr char to_lists[] = "(click left (pos showcase.tab_lists))\n";
    expect(chrome_script_run_mem("sc_lists", to_lists, sizeof(to_lists) - 1, 0));
    expect(showcase_light_save_shot(shot_lists));

    static constexpr char drag_split[] =
            "(drag left (pos showcase.split) (pos showcase.split (0 48)) 3)\n"
            "(mouse (0 0))\n"
            "(frame)\n";
    expect(chrome_script_run_mem("sc_split", drag_split, sizeof(drag_split) - 1, 0));
    expect(showcase_light_save_shot(shot_split));

    static constexpr char open_dd[] =
            "(click left (pos showcase.tab_inspector))\n"
            "(click left (pos showcase.falloff))\n";
    expect(chrome_script_run_mem("sc_dd", open_dd, sizeof(open_dd) - 1, 0));
    struct rect r_dd = chrome_elem_rect(chrome_view_showcase, str_lit("menu"));
    expect_gt(r_dd.w, 0);
    expect_gt(r_dd.h, 0);
    expect(showcase_light_save_shot(shot_dd));

    static constexpr char open_cp[] =
            "(press escape)\n"
            "(click left (pos showcase.color.swatch))\n";
    expect(chrome_script_run_mem("sc_cp", open_cp, sizeof(open_cp) - 1, 0));
    struct rect r_cp = chrome_elem_rect(chrome_view_showcase, str_lit("color.popover"));
    expect_gt(r_cp.w, 0);
    expect_gt(r_cp.h, 0);
    expect(showcase_light_save_shot(shot_color));

    static constexpr char open_menu[] =
            "(press escape)\n"
            "(click left (pos showcase.menu_btn))\n";
    expect(chrome_script_run_mem("sc_menu", open_menu, sizeof(open_menu) - 1, 0));
    struct rect r_menu = chrome_elem_rect(chrome_view_showcase, str_lit("menu"));
    expect_gt(r_menu.w, 0);
    expect_gt(r_menu.h, 0);
    expect(showcase_light_save_shot(shot_menu));

    static constexpr char to_dialogs[] =
            "(press escape)\n"
            "(click left (pos showcase.tab_dialogs))\n";
    expect(chrome_script_run_mem("sc_dialogs", to_dialogs, sizeof(to_dialogs) - 1, 0));
    expect(showcase_light_save_shot(shot_dialogs));

    static constexpr char open_modal[] = "(click left (pos showcase.open_confirm))\n";
    expect(chrome_script_run_mem("sc_modal", open_modal, sizeof(open_modal) - 1, 0));
    struct rect r_modal = chrome_elem_rect(chrome_view_showcase, str_lit("modal"));
    expect_gt(r_modal.w, 0);
    expect_gt(r_modal.h, 0);
    expect(showcase_light_save_shot(shot_modal));

    static constexpr char open_fd[] =
            "(press escape)\n"
            "(click left (pos showcase.open_file))\n";
    expect(chrome_script_run_mem("sc_fd", open_fd, sizeof(open_fd) - 1, 0));
    struct rect r_fd = chrome_elem_rect(chrome_view_showcase, str_lit("file_dialog"));
    expect_gt(r_fd.w, 0);
    expect_gt(r_fd.h, 0);
    expect(showcase_light_save_shot(shot_fd));

    static constexpr char open_fd_menu[] =
            "(click left (pos showcase.file_dialog.filter))\n";
    expect(chrome_script_run_mem("sc_fd_menu", open_fd_menu, sizeof(open_fd_menu) - 1, 0));
    struct rect r_fd_menu = chrome_elem_rect(chrome_view_showcase, str_lit("menu"));
    expect_gt(r_fd_menu.w, 0);
    expect_gt(r_fd_menu.h, 0);
    expect(showcase_light_save_shot(shot_fd_menu));

    panels_test_headless_end();

    locus_cleanup(image_free) struct image img_insp = image_load(make_str_cstr(shot_insp));
    locus_cleanup(image_free) struct image img_tip = image_load(make_str_cstr(shot_tip));
    locus_cleanup(image_free) struct image img_ctrl = image_load(make_str_cstr(shot_ctrl));
    locus_cleanup(image_free) struct image img_lists = image_load(make_str_cstr(shot_lists));
    locus_cleanup(image_free) struct image img_split = image_load(make_str_cstr(shot_split));
    locus_cleanup(image_free) struct image img_dd = image_load(make_str_cstr(shot_dd));
    locus_cleanup(image_free) struct image img_color = image_load(make_str_cstr(shot_color));
    locus_cleanup(image_free) struct image img_menu = image_load(make_str_cstr(shot_menu));
    locus_cleanup(image_free) struct image img_dialogs = image_load(make_str_cstr(shot_dialogs));
    locus_cleanup(image_free) struct image img_modal = image_load(make_str_cstr(shot_modal));
    locus_cleanup(image_free) struct image img_fd = image_load(make_str_cstr(shot_fd));
    locus_cleanup(image_free) struct image img_fd_menu = image_load(make_str_cstr(shot_fd_menu));

    require(!image_is_nil(img_insp));
    require(!image_is_nil(img_tip));
    require(!image_is_nil(img_ctrl));
    require(!image_is_nil(img_lists));
    require(!image_is_nil(img_split));
    require(!image_is_nil(img_dd));
    require(!image_is_nil(img_color));
    require(!image_is_nil(img_menu));
    require(!image_is_nil(img_dialogs));
    require(!image_is_nil(img_modal));
    require(!image_is_nil(img_fd));
    require(!image_is_nil(img_fd_menu));

    expect(panels_test_rects_differ(&img_insp, &img_tip, make_rect(0, 0, 1280, 800)));
    expect(panels_test_rects_differ(&img_insp, &img_ctrl, r_shadows));
    expect(panels_test_rects_differ(&img_insp, &img_ctrl, r_progress));
    expect(panels_test_rects_differ(&img_insp, &img_ctrl, r_radius));
    expect(panels_test_rects_differ(&img_insp, &img_lists, r_panel));
    expect(panels_test_rects_differ(&img_lists, &img_split, r_panel));
    expect(panels_test_rects_differ(&img_insp, &img_dd, r_dd));
    expect(panels_test_rects_differ(&img_insp, &img_color, r_cp));
    expect(panels_test_rects_differ(&img_insp, &img_menu, r_menu));
    expect(panels_test_rects_differ(&img_dialogs, &img_modal, r_modal));
    expect(panels_test_rects_differ(&img_dialogs, &img_fd, r_fd));
    expect(panels_test_rects_differ(&img_fd, &img_fd_menu, r_fd_menu));

    struct rgba before_px = *image_at(&img_dialogs, 12, 12);
    struct rgba dimmed_px = *image_at(&img_modal, 12, 12);
    expect(before_px.r > 0 || before_px.g > 0 || before_px.b > 0);
    expect_lt(dimmed_px.r, before_px.r);
    expect_lt(dimmed_px.g, before_px.g);
    expect_lt(dimmed_px.b, before_px.b);
}


// -----------------------------------------------------------------------------
// light showcase tests
// -----------------------------------------------------------------------------

static void t_light_visibility_and_elem(void)
{
    panels_test_begin();
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();

    // Editor view starts in chrome_slot_back with light hidden.
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_editor);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("canvas"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("sun"))));

    // Toggle light view on in chrome_slot_back alongside overlay showcase (zero reflow).
    static constexpr char toggle_on[] = "(chrome.toggle light)\n(frame)\n";
    expect(chrome_script_run_mem("light_on", toggle_on, sizeof(toggle_on) - 1, 0));
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_light);

    struct rect rail = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    struct rect sc = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    struct rect st = chrome_elem_rect(chrome_view_status, str_lit("panel"));
    struct rect canvas = chrome_elem_rect(chrome_view_light, str_lit("canvas"));
    expect_gt(canvas.w, 0);
    expect_gt(canvas.h, 0);
    expect_ge(canvas.x, rail.x + rail.w);
    expect_lt(canvas.x, sc.x + sc.w);
    expect_le(canvas.y + canvas.h, st.y);

    static const char *const elems[] = {
        "sun", "ao", "objs", "hard", "roof", "scale", "vis", "status", "canvas",
    };
    for (size_t i = 0; i < array_len(elems); ++i) {
        struct rect r = chrome_elem_rect(chrome_view_light, make_str_cstr(elems[i]));
        expect_gt(r.w, 0);
        expect_gt(r.h, 0);
        expect_ge(r.x, rail.x + rail.w);
        expect_le(r.y + r.h, st.y);
    }

    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("panel"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("bogus"))));

    chrome_hide(chrome_view_showcase);
    engine_step();
    static constexpr char mock_interact[] =
            "(click left (pos light.sun))\n"
            "(click left (pos light.vis))\n"
            "(drag left (pos light.canvas (-40 -20)) (pos light.canvas (40 20)) 2)\n";
    expect(chrome_script_run_mem("mock_interact", mock_interact, sizeof(mock_interact) - 1, 0));

    expect(chrome_script_run_mem("light_off", toggle_on, sizeof(toggle_on) - 1, 0));
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("canvas"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("sun"))));

    chrome_show(chrome_view_light);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("canvas"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("sun"))));
    engine_step();
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_light);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("canvas"))));

    chrome_hide(chrome_view_light);
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("canvas"))));

    chrome_toggle(chrome_view_light);
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_light);
    chrome_reset();
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_editor);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_light, str_lit("canvas"))));

    panels_test_end();
}

static void t_light_headless(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_panels_light_XXXXXX");
    require(dir.ok);

    panels_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });

    char shot1[PATH_MAX] = {0};
    char shot2[PATH_MAX] = {0};
    char shot3[PATH_MAX] = {0};
    char shot4[PATH_MAX] = {0};
    test_join_path(shot1, sizeof(shot1), dir.path, "01_default.png");
    test_join_path(shot2, sizeof(shot2), dir.path, "02_drag.png");
    test_join_path(shot3, sizeof(shot3), dir.path, "03_no_roof.png");
    test_join_path(shot4, sizeof(shot4), dir.path, "04_night_vis.png");

    static constexpr char show_src[] = "(chrome.reset)\n(chrome.show light)\n(frame)\n";
    expect(chrome_script_run_mem("light_show", show_src, sizeof(show_src) - 1, 0));

    struct rect r_canvas = chrome_elem_rect(chrome_view_light, str_lit("canvas"));
    struct rect r_sun = chrome_elem_rect(chrome_view_light, str_lit("sun"));
    struct rect r_roof = chrome_elem_rect(chrome_view_light, str_lit("roof"));
    struct rect r_scale = chrome_elem_rect(chrome_view_light, str_lit("scale"));
    struct rect r_vis = chrome_elem_rect(chrome_view_light, str_lit("vis"));
    struct rect r_status = chrome_elem_rect(chrome_view_light, str_lit("status"));
    expect_gt(r_canvas.w, 0);
    expect_gt(r_sun.w, 0);
    expect_gt(r_roof.w, 0);
    expect_gt(r_scale.w, 0);
    expect_gt(r_vis.w, 0);
    expect_gt(r_status.w, 0);

    locus_cleanup(strbuf_free) struct strbuf script = {0};
    strbuf_fmt(&script,
            "(shot \"%s\")\n"
            "(drag left (pos light.canvas (-180 -20)) (pos light.canvas (100 30)) 3)\n"
            "(shot \"%s\")\n"
            "(click left (pos light.roof))\n"
            "(mouse (pos light.canvas))\n"
            "(shot \"%s\")\n"
            "(click left (pos light.sun))\n"
            "(click left (pos light.vis))\n"
            "(click left (pos light.scale))\n"
            "(mouse (pos light.canvas))\n"
            "(shot \"%s\")\n",
            shot1, shot2, shot3, shot4);

    expect(chrome_script_run_mem("light_headless", strbuf_cstr(&script), script.len, 0));
    panels_test_headless_end();

    locus_cleanup(image_free) struct image img1 = image_load(make_str_cstr(shot1));
    locus_cleanup(image_free) struct image img2 = image_load(make_str_cstr(shot2));
    locus_cleanup(image_free) struct image img3 = image_load(make_str_cstr(shot3));
    locus_cleanup(image_free) struct image img4 = image_load(make_str_cstr(shot4));

    require(!image_is_nil(img1));
    require(!image_is_nil(img2));
    require(!image_is_nil(img3));
    require(!image_is_nil(img4));

    expect_eq(img1.w, 1280U);
    expect_eq(img1.h, 800U);

    expect(panels_test_rects_differ(&img1, &img2, r_canvas));
    expect(panels_test_rects_differ(&img1, &img2, r_status));

    uint32_t tx = (uint32_t) (r_canvas.x + (r_canvas.w * 78) / 100);
    uint32_t ty = (uint32_t) (r_canvas.y + (r_canvas.h * 22) / 100);
    struct rgba roof_on_px = *image_at(&img2, tx, ty);
    struct rgba roof_off_px = *image_at(&img3, tx, ty);
    expect_gt((int) roof_off_px.b, (int) roof_on_px.b + 10);

    uint32_t gx = (uint32_t) (r_canvas.x + (r_canvas.w * 50) / 100);
    uint32_t gy = (uint32_t) (r_canvas.y + (r_canvas.h * 34) / 100);
    struct rgba glass_on = *image_at(&img2, gx, gy);
    struct rgba glass_off = *image_at(&img3, gx, gy);
    expect_gt((int) glass_off.g, (int) glass_on.g + 20);
    expect(panels_test_rects_differ(&img2, &img3, r_roof));

    struct rgba lawn_sun = *image_at(
            &img3, (uint32_t) (r_canvas.x + 24), (uint32_t) (r_canvas.y + 24));
    struct rgba lawn_night = *image_at(
            &img4, (uint32_t) (r_canvas.x + 24), (uint32_t) (r_canvas.y + 24));
    expect_gt((int) lawn_sun.g, (int) lawn_night.g + 40);
    expect(panels_test_rects_differ(&img3, &img4, r_canvas));
    expect(panels_test_rects_differ(&img3, &img4, r_sun));
    expect(panels_test_rects_differ(&img3, &img4, r_vis));
    expect(panels_test_rects_differ(&img3, &img4, r_scale));
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case showcase_light_tests[] = {
    test_case(showcase_visibility_and_elem),
    test_case(showcase_interaction),
    test_case(showcase_scroll_clip_elem_rect),
    test_case(showcase_file_dialog_overwrite_and_filter),
    test_case(showcase_headless),
    test_case(light_visibility_and_elem),
    test_case(light_headless),
};
