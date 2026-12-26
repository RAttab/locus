/* shortcuts_test.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void shortcuts_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    engine_step();
}

static struct ui_panel *shortcuts_modal_panel(void)
{
    if (!expect(chrome_shortcuts_is_open())) return nullptr;
    struct ui_panel *mp = ui_focus_panel();
    if (!expect_not_null(mp)) return nullptr;
    expect(rect_eq(mp->w.r, chrome_elem_rect(chrome_view_shortcuts, str_lit("modal"))));
    return mp;
}

static const struct ui_table_row *shortcuts_find_row(
        const struct ui_table *tbl, ui_cmd_t cmd)
{
    for (size_t i = 0; i < tbl->rows.len; ++i) {
        if (tbl->rows.v[i].user == (uint64_t) cmd)
            return &tbl->rows.v[i];
    }
    return nullptr;
}


// -----------------------------------------------------------------------------
// builtin seeding
// -----------------------------------------------------------------------------

static void t_shortcuts_builtin_seeding(void)
{
    chrome_ws_test_begin();

    expect_ge(ui_cmd_gen(), 1U);
    expect_eq(ui_cmd_count(), (size_t) (chrome_cmd_builtin_len - 1));
    expect_eq(ui_cmd_at(ui_cmd_count()), ui_cmd_nil);

    for (size_t i = 0; i < ui_cmd_count(); ++i) {
        ui_cmd_t id = ui_cmd_at(i);
        expect_eq(id, (ui_cmd_t) (i + 1));

        const struct ui_cmd_info *info = ui_cmd_info(id);
        require_not_null(info);
        expect_eq(info->id, id);
        expect_eq(ui_cmd_find(strbuf_str(&info->name)), id);
        expect(!info->custom);
    }

    for (ui_scope_t s = 1; s < chrome_scope_builtin_len; ++s) {
        const struct ui_scope_info *sp = ui_scope_info(s);
        require_not_null(sp);
        expect_eq(ui_scope_find(strbuf_str(&sp->name)), s);
    }

    locus_cleanup(arr_cleanup) ui_cmd_conflict_arr conflicts = {0};
    expect_eq(ui_cmd_list_conflicts(&conflicts, false), 0U);

    // View/panel scope bindings & live active stack integration.
    ui_focus_reset();
    ui_scope_t stack[ui_scope_stack_cap] = {0};
    expect_eq(ui_scope_active_stack(stack, array_len(stack)), 3U);
    expect_eq(stack[0], chrome_scope_global);
    expect_eq(stack[1], chrome_scope_editor);
    expect_eq(stack[2], chrome_scope_editor_select);

    chrome_show(chrome_view_light);
    expect_eq(ui_scope_active_stack(stack, array_len(stack)), 2U);
    expect_eq(stack[0], chrome_scope_global);
    expect_eq(stack[1], chrome_scope_light);

    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    struct pos btn_pos = {0};
    engine_step();
    require(chrome_elem_pos(chrome_view_showcase, str_lit("apply"), &btn_pos));
    ev_inject_mouse(btn_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(ui_scope_active_stack(stack, array_len(stack)), 3U);
    expect_eq(stack[0], chrome_scope_global);
    expect_eq(stack[1], chrome_scope_light);
    expect_eq(stack[2], chrome_scope_showcase);

    chrome_hide(chrome_view_light);
    expect_eq(ui_scope_active_stack(stack, array_len(stack)), 2U);
    expect_eq(stack[0], chrome_scope_global);
    expect_eq(stack[1], chrome_scope_showcase);

    chrome_reset();
    expect_eq(ui_scope_active_stack(stack, array_len(stack)), 3U);
    expect_eq(stack[0], chrome_scope_global);
    expect_eq(stack[1], chrome_scope_editor);
    expect_eq(stack[2], chrome_scope_editor_select);

    // editor.text_edit scope & hint command integration.
    chrome_workspace_set_text_edit(true);
    expect(chrome_workspace_text_edit());
    expect(ui_scope_is_active(chrome_scope_editor_text_edit));
    ui_cmd_t hints[4] = {0};
    size_t n_hints = ui_cmd_active_hints(hints, array_len(hints));
    expect_gt(n_hints, 0U);
    expect_eq(hints[0], chrome_cmd_text_edit_hint);
    chrome_workspace_set_text_edit(false);
    expect(!chrome_workspace_text_edit());
    expect(!ui_scope_is_active(chrome_scope_editor_text_edit));

    chrome_test_end();
}

// -----------------------------------------------------------------------------
// view & action shortcut integration
// -----------------------------------------------------------------------------

static void t_shortcuts_views_and_focus_suppression(void)
{
    chrome_ws_test_begin();
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_editor);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();

    // With Showcase docked on the left, sc->ui.name starts focused.
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_showcase);
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_editor);
    expect(ui_focus_is_text_input());

    // Typing 'g' while sc->ui.name is focused inserts 'g' instead of toggling snap.
    test_stderr_clear();
    chrome_test_press_key('g', ev_mods_nil);
    shortcuts_type_str("g");
    char log_buf[512] = {0};
    expect_eq(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    struct ui_input *name_in = ui_focus_element();
    require_not_null(name_in);
    expect_str_eq(strbuf_cstr(&name_in->buf), "gTavern Hearth");

    // Ctrl+D triggers Showcase Duplicate even while sc->ui.name is focused.
    test_stderr_clear();
    chrome_test_press_key('d', ev_mods_ctrl);
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Menu: Duplicate"));

    // Escape blurs sc->ui.name while keeping Showcase as the focused panel.
    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_focus_is_text_input());
    expect_null(ui_focus_element());
    expect_not_null(ui_focus_panel());

    // Now 'g' toggles Snap to Grid (initially true -> Off -> On), and Delete triggers Delete.
    test_stderr_clear();
    chrome_test_press_key('g', ev_mods_nil);
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Menu: Snap Off"));

    test_stderr_clear();
    chrome_test_press_key('g', ev_mods_nil);
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Menu: Snap On"));

    test_stderr_clear();
    chrome_test_press_key(ev_key_delete, ev_mods_nil);
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Menu: Delete"));

    // 'x' toggles chrome_view_assets on and off (after blurring sc->ui.name).
    chrome_test_press_key('x', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    chrome_test_press_key('x', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);

    // Show chrome_view_light explicitly; keys '1'..'7' dispatch and are consumed by chrome_light.
    chrome_show(chrome_view_light);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_light);

    for (uint16_t k = '1'; k <= '7'; ++k) {
        ev_inject_key(k, ev_state_down, ev_mods_nil);
        engine_step();
        expect_eq(ui_cmd_triggered(), chrome_cmd_nil);
        expect_null(ev_next_key(nullptr));
        ev_inject_key(k, ev_state_up, ev_mods_nil);
        engine_step();
    }

    // Hovering rail.drawer_assets shows "(X)"; rail.tool_light shows "(L)".
    struct pos assets_btn = {0};
    require(chrome_elem_pos(chrome_view_rail, str_lit("drawer_assets"), &assets_btn));
    ev_inject_mouse(assets_btn, true);
    engine_step();
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Assets (X)");

    struct pos light_btn = {0};
    require(chrome_elem_pos(chrome_view_rail, str_lit("tool_light"), &light_btn));
    ev_inject_mouse(light_btn, true);
    engine_step();
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Light (L)");

    // Global X / ? continue working when chrome_view_rail is hidden.
    chrome_hide(chrome_view_rail);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("panel"))));
    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    chrome_test_press_key('x', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    chrome_test_press_key('x', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    chrome_test_press_key('?', ev_mods_nil);
    expect(chrome_shortcuts_is_open());
    chrome_hide(chrome_view_shortcuts);
    chrome_show(chrome_view_rail);

    chrome_test_end();
}

static void t_shortcuts_light_buttons_headless(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_shortcuts_lx_XXXXXX");
    require(dir.ok);

    chrome_ws_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });

    static constexpr char setup_src[] =
            "(chrome.reset)\n"
            "(chrome.show light)\n"
            "(frame)\n";
    expect(chrome_script_run_mem("setup", setup_src, sizeof(setup_src) - 1, 0));
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_light);

    static const char *const ids[] = { "sun", "ao", "objs", "hard", "roof", "scale", "vis" };
    struct rect rects[7] = {0};
    for (size_t i = 0; i < array_len(ids); ++i) {
        rects[i] = chrome_elem_rect(chrome_view_light, make_str_cstr(ids[i]));
        expect_gt(rects[i].w, 0);
        expect_gt(rects[i].h, 0);
    }

    char before_path[PATH_MAX] = {0};
    char after_path[PATH_MAX] = {0};
    test_join_path(before_path, sizeof(before_path), dir.path, "before.png");
    test_join_path(after_path, sizeof(after_path), dir.path, "after.png");

    locus_cleanup(strbuf_free) struct strbuf script = {0};
    strbuf_fmt(&script,
            "(shot \"%s\")\n"
            "(press \"1\") (press \"2\") (press \"3\") (press \"4\")\n"
            "(press \"5\") (press \"6\") (press \"7\")\n"
            "(shot \"%s\")\n",
            before_path, after_path);
    expect(chrome_script_run_mem("toggle_1_7", strbuf_cstr(&script), script.len, 0));

    chrome_ws_test_headless_end();

    locus_cleanup(image_free) struct image img0 = image_load(make_str_cstr(before_path));
    locus_cleanup(image_free) struct image img1 = image_load(make_str_cstr(after_path));
    require(!image_is_nil(img0));
    require(!image_is_nil(img1));

    for (size_t i = 0; i < array_len(ids); ++i) {
        expect_f(chrome_test_rects_differ(&img0, &img1, rects[i]),
                "button %s did not visually toggle", ids[i]);
    }
}


// -----------------------------------------------------------------------------
// shortcuts modal (?)
// -----------------------------------------------------------------------------

static void t_shortcuts_modal_open_filter_tabs_and_dismiss(void)
{
    chrome_ws_test_begin();
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();

    // All shortcuts.* rects are nil while modal is closed.
    expect(!chrome_shortcuts_is_open());
    static const char *const elem_ids[] = {
        "modal", "filter", "tabs", "tab_all", "tab_active", "tab_conflicts",
        "table", "summary", "close",
    };
    for (size_t i = 0; i < array_len(elem_ids); ++i)
        expect(rect_is_nil(chrome_elem_rect(chrome_view_shortcuts, make_str_cstr(elem_ids[i]))));

    // Tab from sc->ui.name onto falloff (non-text widget) so Showcase has both panel and element focus.
    chrome_test_press_key(ev_key_tab, ev_mods_nil);
    struct ui_panel *prev_panel = ui_focus_panel();
    struct ui_widget *prev_elem = ui_focus_element();
    require_not_null(prev_panel);
    require_not_null(prev_elem);

    // 1. Shift+'/' opens the modal, auto-focuses filter, and exposes all 9 elements.
    chrome_test_press_key('/', ev_mods_shift);
    expect(chrome_shortcuts_is_open());
    expect(ui_overlay_has_modal());

    struct ui_panel *mp = shortcuts_modal_panel();
    require_not_null(mp);
    struct ui_input *filter = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("filter"));
    struct ui_table *table = (struct ui_table *) ui_layout_find_id(&mp->layout, str_lit("table"));
    struct ui_label *summary = (struct ui_label *) ui_layout_find_id(&mp->layout, str_lit("summary"));
    require_not_null(filter);
    require_not_null(table);
    require_not_null(summary);
    expect_eq(ui_focus_element(), &filter->w);

    for (size_t i = 0; i < array_len(elem_ids); ++i) {
        struct rect r = chrome_elem_rect(chrome_view_shortcuts, make_str_cstr(elem_ids[i]));
        expect_gt_f(r.w, 0, "elem=%s", elem_ids[i]);
        expect_gt_f(r.h, 0, "elem=%s", elem_ids[i]);
    }

    // All tab lists all built-in commands with correct formatting.
    expect_eq(table->rows.len, (size_t) (chrome_cmd_builtin_len - 1));
    char exp_summary[32] = {0};
    snprintf(exp_summary, sizeof(exp_summary), "%u shortcuts", (unsigned) (chrome_cmd_builtin_len - 1));
    expect_str_eq(ui_str_str(&summary->str).str, exp_summary);
    expect_eq(summary->s, &ui_st.label.muted);

    const struct ui_table_row *r_torch = shortcuts_find_row(table, chrome_cmd_light_move_torch);
    require_not_null(r_torch);
    expect_str_eq(strbuf_cstr(&r_torch->cells[1]), "Lighting");
    expect_str_eq(strbuf_cstr(&r_torch->cells[3]), "Left-Drag");

    const struct ui_table_row *r_fwd = shortcuts_find_row(table, chrome_cmd_showcase_fwd);
    require_not_null(r_fwd);
    expect_str_eq(strbuf_cstr(&r_fwd->cells[1]), "Showcase");
    expect_str_eq(strbuf_cstr(&r_fwd->cells[3]), "\xe2\x80\x94");

    // 2. Active tab preserves pre-modal active scopes (Global + Editor + Select + Showcase = 77).
    chrome_test_click_elem(test_loc_here(), chrome_view_shortcuts, "tab_active");
    expect_eq(table->rows.len, 77U);
    expect_str_eq(ui_str_str(&summary->str).str, "77 shortcuts");
    expect_null(shortcuts_find_row(table, chrome_cmd_light_sun));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_showcase_dup));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_view_light));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_tool_select));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_select_hint_pick));

    // 3. Live filtering matches label, name, category, scope label, and shortcut/hint.
    chrome_test_click_elem(test_loc_here(), chrome_view_shortcuts, "tab_all");
    chrome_test_click_elem(test_loc_here(), chrome_view_shortcuts, "filter");
    shortcuts_type_str("right-drag");
    expect_eq(table->rows.len, 1U);
    expect_not_null(shortcuts_find_row(table, chrome_cmd_editor_hint_pan));
    expect_str_eq(ui_str_str(&summary->str).str, "1 shortcut");

    // Escape dismisses modal even while filter ui_input is focused, restoring previous focus.
    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!chrome_shortcuts_is_open());
    expect(!ui_overlay_has_modal());
    expect_eq(ui_focus_panel(), prev_panel);
    expect_eq(ui_focus_element(), prev_elem);

    // 4. Direct '?' key opens modal; Close button dismisses it.
    chrome_test_press_key('?', ev_mods_nil);
    expect(chrome_shortcuts_is_open());
    chrome_test_click_elem(test_loc_here(), chrome_view_shortcuts, "close");
    expect(!chrome_shortcuts_is_open());
    expect_eq(ui_focus_panel(), prev_panel);
    expect_eq(ui_focus_element(), prev_elem);

    // 5. chrome_show(chrome_view_shortcuts) and (chrome.show shortcuts) preserve pre-modal active
    //    scopes and restore focus cleanly on dismiss.
    chrome_show(chrome_view_shortcuts);
    expect(chrome_shortcuts_is_open());
    chrome_test_click_elem(test_loc_here(), chrome_view_shortcuts, "tab_active");
    expect_eq(table->rows.len, 77U);
    expect_not_null(shortcuts_find_row(table, chrome_cmd_showcase_dup));
    expect_null(shortcuts_find_row(table, chrome_cmd_light_sun));
    chrome_hide(chrome_view_shortcuts);
    expect(!chrome_shortcuts_is_open());
    expect_eq(ui_focus_panel(), prev_panel);
    expect_eq(ui_focus_element(), prev_elem);

    static constexpr char script_show_sc[] =
            "(chrome.show shortcuts)\n"
            "(click left (pos shortcuts.tab_active))\n";
    expect(chrome_script_run_mem("show_sc", script_show_sc, sizeof(script_show_sc) - 1, 0));
    expect(chrome_shortcuts_is_open());
    expect_eq(table->rows.len, 77U);
    expect_not_null(shortcuts_find_row(table, chrome_cmd_showcase_dup));
    expect_null(shortcuts_find_row(table, chrome_cmd_light_sun));
    static constexpr char script_hide_sc[] = "(chrome.hide shortcuts)\n(frame)\n";
    expect(chrome_script_run_mem("hide_sc", script_hide_sc, sizeof(script_hide_sc) - 1, 0));
    expect(!chrome_shortcuts_is_open());
    expect_eq(ui_focus_panel(), prev_panel);
    expect_eq(ui_focus_element(), prev_elem);

    // 6. Toggle Light + '?' opens modal with Global + Light + Showcase active (29);
    //    chrome_reset() closes it.
    chrome_toggle(chrome_view_light);
    chrome_test_press_key('?', ev_mods_nil);
    expect(chrome_shortcuts_is_open());

    chrome_test_click_elem(test_loc_here(), chrome_view_shortcuts, "tab_active");
    expect_eq(table->rows.len, 29U);

    chrome_reset();
    expect(!chrome_shortcuts_is_open());
    expect(!ui_overlay_has_modal());
    expect(rect_is_nil(chrome_elem_rect(chrome_view_shortcuts, str_lit("modal"))));

    chrome_test_end();
}

static void t_shortcuts_modal_conflicts_custom_and_hierarchy(void)
{
    chrome_ws_test_begin();
    engine_step();
    ui_focus_reset();

    // Hierarchical mode scope ("Area / Square") and custom binding ("F6 *").
    ui_scope_t custom_canvas = ui_scope(
            .name = str_lit("custom_canvas"), .label = str_lit("Custom"),
            .kind = ui_scope_kind_canvas);
    ui_scope_t area = ui_scope(
            .name = str_lit("custom_area"), .label = str_lit("Area"),
            .kind = ui_scope_kind_mode, .parent = custom_canvas);
    ui_scope_t square = ui_scope(
            .name = str_lit("custom_area.square"), .label = str_lit("Square"),
            .kind = ui_scope_kind_mode, .parent = area);
    ui_cmd_t sq_cmd = chrome_cmd(
            .name = str_lit("custom_area.square.draw"), .label = str_lit("Draw Square"), .category = str_lit("Area"),
            .scope = square, .shortcut = make_ui_shortcut('r', ev_mods_nil));

    expect(ui_cmd_bind(chrome_cmd_view_light, make_ui_shortcut(ev_key_f6, ev_mods_nil)));
    // Inject a same-scope conflict in Global ('s'+Ctrl) and verify Conflicts tab + warning.
    expect(ui_cmd_bind(chrome_cmd_view_showcase, make_ui_shortcut('s', ev_mods_ctrl)));

    chrome_show(chrome_view_shortcuts);
    engine_step();
    struct ui_panel *mp = shortcuts_modal_panel();
    require_not_null(mp);
    struct ui_table *table = (struct ui_table *) ui_layout_find_id(&mp->layout, str_lit("table"));
    struct ui_label *summary = (struct ui_label *) ui_layout_find_id(&mp->layout, str_lit("summary"));
    require_not_null(table);
    require_not_null(summary);

    expect_eq(summary->s, &ui_st.label.warn);
    expect_not_null(strstr(ui_str_str(&summary->str).str, "1 conflict"));

    const struct ui_table_row *r_sq = shortcuts_find_row(table, sq_cmd);
    require_not_null(r_sq);
    expect_str_eq(strbuf_cstr(&r_sq->cells[1]), "Area / Square");
    expect_eq(r_sq->icon, icon_nil);

    const struct ui_table_row *r_light = shortcuts_find_row(table, chrome_cmd_view_light);
    require_not_null(r_light);
    expect_str_eq(strbuf_cstr(&r_light->cells[3]), "F6 *");

    const struct ui_table_row *r_save = shortcuts_find_row(table, chrome_cmd_file_save);
    require_not_null(r_save);
    expect_eq(r_save->icon, icon_warn);

    const struct ui_table_row *r_sc = shortcuts_find_row(table, chrome_cmd_view_showcase);
    require_not_null(r_sc);
    expect_eq(r_sc->icon, icon_warn);

    // Conflicts tab shows conflicting commands plus the built-in cross-scope shadow groups
    // (G: editor.toggle_grid/showcase.snap; Ctrl+D: edit.duplicate/showcase.dup;
    //  Ctrl+F: select/scene/assets.search; Shift+F: select/object.flip_v/assets.favorite;
    //  Delete: select/showcase.delete).
    chrome_test_click_elem(test_loc_here(), chrome_view_shortcuts, "tab_conflicts");
    expect_eq(table->rows.len, 14U);
    expect_not_null(shortcuts_find_row(table, chrome_cmd_file_save));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_view_showcase));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_editor_toggle_grid));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_showcase_snap));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_assets_favorite));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_select_flip_v));
    expect_not_null(shortcuts_find_row(table, chrome_cmd_object_flip_v));
    expect_null(shortcuts_find_row(table, chrome_cmd_view_light));
    expect_null(shortcuts_find_row(table, chrome_cmd_wall_flip));
    expect_str_eq(ui_str_str(&summary->str).str, "14 shortcuts \xc2\xb7 1 conflict");

    // Live gen bump updates the open modal on next frame without reopening.
    ui_cmd_reset_binding(chrome_cmd_view_showcase);
    engine_step();
    expect_eq(table->rows.len, 12U);
    expect_eq(summary->s, &ui_st.label.muted);
    expect_str_eq(ui_str_str(&summary->str).str, "12 shortcuts");

    chrome_hide(chrome_view_shortcuts);
    expect(!chrome_shortcuts_is_open());
    chrome_test_end();
}

static void t_shortcuts_modal_stacking_and_popups(void)
{
    chrome_ws_test_begin();
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();

    // Opening shortcuts dismisses active menu popup cleanly.
    chrome_test_click_elem(test_loc_here(), chrome_view_showcase, "menu_btn");
    expect(ui_menu_is_open(nullptr));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("menu"))));

    chrome_show(chrome_view_shortcuts);
    expect(chrome_shortcuts_is_open());
    expect(!ui_menu_is_open(nullptr));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("menu"))));
    struct ui_panel *sc_p = shortcuts_modal_panel();
    require_not_null(sc_p);
    expect(!ui_overlay_blocks_panel(sc_p));
    chrome_hide(chrome_view_shortcuts);

    // Opening shortcuts dismisses active color popover cleanly.
    chrome_test_click_elem(test_loc_here(), chrome_view_showcase, "color.swatch");
    expect(ui_color_is_open(nullptr));
    chrome_show(chrome_view_shortcuts);
    expect(chrome_shortcuts_is_open());
    expect(!ui_color_is_open(nullptr));
    chrome_hide(chrome_view_shortcuts);

    // Stacked chrome_shortcuts over ui_dialog keeps topmost modal focused & unblocked,
    // and showing background panels while modal is open does not steal focus.
    chrome_test_click_elem(test_loc_here(), chrome_view_showcase, "tab_dialogs");
    chrome_test_click_elem(test_loc_here(), chrome_view_showcase, "open_confirm");
    expect(ui_overlay_has_modal());
    struct ui_panel *dlg_p = ui_focus_panel();
    require_not_null(dlg_p);
    expect(!ui_overlay_blocks_panel(dlg_p));

    chrome_show(chrome_view_shortcuts);
    expect(chrome_shortcuts_is_open());
    sc_p = shortcuts_modal_panel();
    require_not_null(sc_p);
    expect_ne(sc_p, dlg_p);
    expect(!ui_overlay_blocks_panel(sc_p));

    // Background chrome_show / ui_panel_show / ui_panel_focus must not steal focus from topmost modal.
    struct ui_panel *bg_panel = ui_panel_alloc_title(make_dim(180, 120), "Bg");
    require_not_null(bg_panel);
    ui_panel_hide(bg_panel);
    chrome_show(chrome_view_light);
    ui_panel_show(bg_panel);
    ui_panel_focus(bg_panel);
    expect_eq(ui_focus_panel(), sc_p);
    expect(!ui_overlay_blocks_panel(sc_p));
    ui_panel_free(bg_panel);

    chrome_hide(chrome_view_shortcuts);
    expect_eq(ui_focus_panel(), dlg_p);
    expect(!ui_overlay_blocks_panel(dlg_p));
    chrome_test_click_elem(test_loc_here(), chrome_view_showcase, "modal_cancel");
    expect(!ui_overlay_has_modal());

    // Stacked chrome_shortcuts over ui_file_dialog also keeps focus on topmost modal.
    chrome_test_click_elem(test_loc_here(), chrome_view_showcase, "open_file");
    expect(ui_overlay_has_modal());
    struct ui_panel *fd_p = ui_focus_panel();
    require_not_null(fd_p);
    expect(!ui_overlay_blocks_panel(fd_p));

    chrome_show(chrome_view_shortcuts);
    sc_p = shortcuts_modal_panel();
    require_not_null(sc_p);
    expect_ne(sc_p, fd_p);
    expect(!ui_overlay_blocks_panel(sc_p));

    chrome_hide(chrome_view_shortcuts);
    expect_eq(ui_focus_panel(), fd_p);
    expect(!ui_overlay_blocks_panel(fd_p));
    chrome_test_click_elem(test_loc_here(), chrome_view_showcase, "file_dialog.cancel");
    expect(!ui_overlay_has_modal());

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case shortcuts_tests[] = {
    test_case(shortcuts_builtin_seeding),
    test_case(shortcuts_views_and_focus_suppression),
    test_case(shortcuts_light_buttons_headless),
    test_case(shortcuts_modal_open_filter_tabs_and_dismiss),
    test_case(shortcuts_modal_conflicts_custom_and_hierarchy),
    test_case(shortcuts_modal_stacking_and_popups),
};
