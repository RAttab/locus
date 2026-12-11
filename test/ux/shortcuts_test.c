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
    if (!expect(ux_shortcuts_is_open())) return nullptr;
    struct ui_panel *mp = ui_focus_panel();
    if (!expect_not_null(mp)) return nullptr;
    expect(rect_eq(mp->w.r, ux_elem_rect(ux_view_shortcuts, str_lit("modal"))));
    return mp;
}

static const struct ui_table_row *shortcuts_find_row(
        const struct ui_table *tbl, ux_cmd_t cmd)
{
    for (size_t i = 0; i < tbl->rows.len; ++i) {
        if (tbl->rows.v[i].user == (uint64_t) cmd)
            return &tbl->rows.v[i];
    }
    return nullptr;
}


// -----------------------------------------------------------------------------
// view & action shortcut integration
// -----------------------------------------------------------------------------

static void t_shortcuts_views_and_focus_suppression(void)
{
    ux_test_begin();
    engine_step();

    // At startup Showcase is docked on the left with sc->ui.name focused.
    expect_eq(ux_slot(ux_slot_left), ux_view_showcase);
    expect_eq(ux_slot(ux_slot_back), ux_view_nil);
    expect(ui_focus_is_text_input());

    // Typing 'g' while sc->ui.name is focused inserts 'g' instead of toggling snap.
    test_stderr_clear();
    ux_test_press_key('g', ev_mods_nil);
    shortcuts_type_str("g");
    char log_buf[512] = {0};
    expect_eq(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    struct ui_input *name_in = ui_focus_element();
    require_not_null(name_in);
    expect_str_eq(strbuf_cstr(&name_in->buf), "gTavern Hearth");

    // Ctrl+D triggers Showcase Duplicate even while sc->ui.name is focused.
    test_stderr_clear();
    ux_test_press_key('d', ev_mods_ctrl);
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Menu: Duplicate"));

    // Escape blurs sc->ui.name while keeping Showcase as the focused panel.
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_focus_is_text_input());
    expect_null(ui_focus_element());
    expect_not_null(ui_focus_panel());

    // Now 'g' toggles Snap to Grid (initially true -> Off -> On), and Delete triggers Delete.
    test_stderr_clear();
    ux_test_press_key('g', ev_mods_nil);
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Menu: Snap Off"));

    test_stderr_clear();
    ux_test_press_key('g', ev_mods_nil);
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Menu: Snap On"));

    test_stderr_clear();
    ux_test_press_key(ev_key_delete, ev_mods_nil);
    expect_gt(test_stderr_read(log_buf, sizeof(log_buf)), 0U);
    expect_not_null(strstr(log_buf, "showcase Menu: Delete"));

    // 'l' toggles ux_view_light on and off.
    ux_test_press_key('l', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_back), ux_view_light);

    // Keys '1'..'7' dispatch and are consumed by ux_light toggle buttons.
    for (uint16_t k = '1'; k <= '7'; ++k) {
        ev_inject_key(k, ev_state_down, ev_mods_nil);
        engine_step();
        expect_eq(ux_cmd_triggered(), ux_cmd_nil);
        expect_null(ev_next_key(nullptr));
        ev_inject_key(k, ev_state_up, ev_mods_nil);
        engine_step();
    }

    // Alt+1 toggles ux_view_showcase off and back on.
    ux_test_press_key('1', ev_mods_alt);
    expect_eq(ux_slot(ux_slot_left), ux_view_nil);
    ux_test_press_key('1', ev_mods_alt);
    expect_eq(ux_slot(ux_slot_left), ux_view_showcase);

    // Blur sc->ui.name and toggle light back off with 'l'.
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    ux_test_press_key('l', ev_mods_nil);
    expect_eq(ux_slot(ux_slot_back), ux_view_nil);

    // Hovering toolbar.light publishes tooltip with active shortcut suffix.
    struct pos light_btn = {0};
    require(ux_elem_pos(ux_view_toolbar, str_lit("light"), &light_btn));
    ev_inject_mouse(light_btn, true);
    engine_step();
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Toggle lighting preview (L)");

    ux_test_end();
}

static void t_shortcuts_light_buttons_headless(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_shortcuts_lx_XXXXXX");
    require(dir.ok);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    })));

    static constexpr char setup_src[] =
            "(ux.reset)\n"
            "(ux.show light)\n"
            "(frame)\n";
    expect(ux_script_run_mem("setup", setup_src, sizeof(setup_src) - 1, 0));
    expect_eq(ux_slot(ux_slot_back), ux_view_light);

    static const char *const ids[] = { "sun", "ao", "objs", "hard", "roof", "scale", "vis" };
    struct rect rects[7] = {0};
    for (size_t i = 0; i < array_len(ids); ++i) {
        rects[i] = ux_elem_rect(ux_view_light, make_str_cstr(ids[i]));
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
    expect(ux_script_run_mem("toggle_1_7", strbuf_cstr(&script), script.len, 0));

    engine_close();

    locus_cleanup(image_free) struct image img0 = image_load(before_path);
    locus_cleanup(image_free) struct image img1 = image_load(after_path);
    require(!image_is_nil(img0));
    require(!image_is_nil(img1));

    for (size_t i = 0; i < array_len(ids); ++i) {
        expect_f(ux_test_rects_differ(&img0, &img1, rects[i]),
                "button %s did not visually toggle", ids[i]);
    }
}


// -----------------------------------------------------------------------------
// shortcuts modal (?)
// -----------------------------------------------------------------------------

static void t_shortcuts_modal_open_filter_tabs_and_dismiss(void)
{
    ux_test_begin();
    engine_step();

    // All shortcuts.* rects are nil while modal is closed.
    expect(!ux_shortcuts_is_open());
    static const char *const elem_ids[] = {
        "modal", "filter", "tabs", "tab_all", "tab_active", "tab_conflicts",
        "table", "summary", "close",
    };
    for (size_t i = 0; i < array_len(elem_ids); ++i)
        expect(rect_is_nil(ux_elem_rect(ux_view_shortcuts, make_str_cstr(elem_ids[i]))));

    // Tab from sc->ui.name onto falloff (non-text widget) so Showcase has both panel and element focus.
    ux_test_press_key(ev_key_tab, ev_mods_nil);
    struct ui_panel *prev_panel = ui_focus_panel();
    struct ui_widget *prev_elem = ui_focus_element();
    require_not_null(prev_panel);
    require_not_null(prev_elem);

    // 1. Shift+'/' opens the modal, auto-focuses filter, and exposes all 9 elements.
    ux_test_press_key('/', ev_mods_shift);
    expect(ux_shortcuts_is_open());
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
        struct rect r = ux_elem_rect(ux_view_shortcuts, make_str_cstr(elem_ids[i]));
        expect_gt_f(r.w, 0, "elem=%s", elem_ids[i]);
        expect_gt_f(r.h, 0, "elem=%s", elem_ids[i]);
    }

    // All tab lists all 20 built-in commands with correct formatting.
    expect_eq(table->rows.len, (size_t) (ux_cmd_builtin_len - 1));
    expect_str_eq(ui_str_str(&summary->str).str, "20 shortcuts");
    expect_eq(summary->s, &ui_st.label.muted);

    const struct ui_table_row *r_torch = shortcuts_find_row(table, ux_cmd_light_move_torch);
    require_not_null(r_torch);
    expect_str_eq(strbuf_cstr(&r_torch->cells[1]), "Lighting");
    expect_str_eq(strbuf_cstr(&r_torch->cells[3]), "Left Drag");

    const struct ui_table_row *r_fwd = shortcuts_find_row(table, ux_cmd_showcase_fwd);
    require_not_null(r_fwd);
    expect_str_eq(strbuf_cstr(&r_fwd->cells[1]), "Showcase");
    expect_str_eq(strbuf_cstr(&r_fwd->cells[3]), "\xe2\x80\x94");

    // 2. Active tab preserves pre-modal active scopes (Global + Showcase = 12, excludes Lighting).
    ux_test_click_elem(test_loc_here(), ux_view_shortcuts, "tab_active");
    expect_eq(table->rows.len, 12U);
    expect_str_eq(ui_str_str(&summary->str).str, "12 shortcuts");
    expect_null(shortcuts_find_row(table, ux_cmd_light_sun));
    expect_not_null(shortcuts_find_row(table, ux_cmd_showcase_dup));
    expect_not_null(shortcuts_find_row(table, ux_cmd_view_light));

    // 3. Live filtering matches label, name, category, scope label, and shortcut/hint.
    ux_test_click_elem(test_loc_here(), ux_view_shortcuts, "tab_all");
    ux_test_click_elem(test_loc_here(), ux_view_shortcuts, "filter");
    shortcuts_type_str("left drag");
    expect_eq(table->rows.len, 1U);
    expect_not_null(shortcuts_find_row(table, ux_cmd_light_move_torch));
    expect_str_eq(ui_str_str(&summary->str).str, "1 shortcut");

    // Escape dismisses modal even while filter ui_input is focused, restoring previous focus.
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ux_shortcuts_is_open());
    expect(!ui_overlay_has_modal());
    expect_eq(ui_focus_panel(), prev_panel);
    expect_eq(ui_focus_element(), prev_elem);

    // 4. Direct '?' key opens modal; Close button dismisses it.
    ux_test_press_key('?', ev_mods_nil);
    expect(ux_shortcuts_is_open());
    ux_test_click_elem(test_loc_here(), ux_view_shortcuts, "close");
    expect(!ux_shortcuts_is_open());
    expect_eq(ui_focus_panel(), prev_panel);
    expect_eq(ui_focus_element(), prev_elem);

    // 5. ux_show(ux_view_shortcuts) and (ux.show shortcuts) preserve pre-modal active
    //    scopes and restore focus cleanly on dismiss.
    ux_show(ux_view_shortcuts);
    expect(ux_shortcuts_is_open());
    ux_test_click_elem(test_loc_here(), ux_view_shortcuts, "tab_active");
    expect_eq(table->rows.len, 12U);
    expect_not_null(shortcuts_find_row(table, ux_cmd_showcase_dup));
    expect_null(shortcuts_find_row(table, ux_cmd_light_sun));
    ux_hide(ux_view_shortcuts);
    expect(!ux_shortcuts_is_open());
    expect_eq(ui_focus_panel(), prev_panel);
    expect_eq(ui_focus_element(), prev_elem);

    static constexpr char script_show_sc[] =
            "(ux.show shortcuts)\n"
            "(click left (pos shortcuts.tab_active))\n";
    expect(ux_script_run_mem("show_sc", script_show_sc, sizeof(script_show_sc) - 1, 0));
    expect(ux_shortcuts_is_open());
    expect_eq(table->rows.len, 12U);
    expect_not_null(shortcuts_find_row(table, ux_cmd_showcase_dup));
    expect_null(shortcuts_find_row(table, ux_cmd_light_sun));
    static constexpr char script_hide_sc[] = "(ux.hide shortcuts)\n(frame)\n";
    expect(ux_script_run_mem("hide_sc", script_hide_sc, sizeof(script_hide_sc) - 1, 0));
    expect(!ux_shortcuts_is_open());
    expect_eq(ui_focus_panel(), prev_panel);
    expect_eq(ui_focus_element(), prev_elem);

    // 6. Toolbar '?' button opens modal with Light + Showcase active; ux_reset() closes it.
    ux_test_click_elem(test_loc_here(), ux_view_toolbar, "light");
    ux_test_click_elem(test_loc_here(), ux_view_toolbar, "shortcuts");
    expect(ux_shortcuts_is_open());

    ux_test_click_elem(test_loc_here(), ux_view_shortcuts, "tab_active");
    expect_eq(table->rows.len, 20U);

    ux_reset();
    expect(!ux_shortcuts_is_open());
    expect(!ui_overlay_has_modal());
    expect(rect_is_nil(ux_elem_rect(ux_view_shortcuts, str_lit("modal"))));

    ux_test_end();
}

static void t_shortcuts_modal_conflicts_custom_and_hierarchy(void)
{
    ux_test_begin();
    engine_step();
    ui_focus_reset();

    // Hierarchical mode scope ("Area / Square") and custom binding ("F5 *").
    ux_scope_t editor = ux_scope(
            .name = "editor", .label = "Editor",
            .kind = ux_scope_kind_canvas, .view = ux_view_editor);
    ux_scope_t area = ux_scope(
            .name = "area", .label = "Area",
            .kind = ux_scope_kind_mode, .parent = editor);
    ux_scope_t square = ux_scope(
            .name = "area.square", .label = "Square",
            .kind = ux_scope_kind_mode, .parent = area);
    ux_cmd_t sq_cmd = ux_cmd(
            .name = "area.square.draw", .label = "Draw Square", .category = "Area",
            .scope = square, .shortcut = make_ui_shortcut('r', ev_mods_nil));

    expect(ux_cmd_bind(ux_cmd_view_light, make_ui_shortcut(ev_key_f5, ev_mods_nil)));
    // Inject a same-scope conflict in Global ('s'+Ctrl) and verify Conflicts tab + warning.
    expect(ux_cmd_bind(ux_cmd_view_showcase, make_ui_shortcut('s', ev_mods_ctrl)));

    ux_test_click_elem(test_loc_here(), ux_view_toolbar, "shortcuts");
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

    const struct ui_table_row *r_light = shortcuts_find_row(table, ux_cmd_view_light);
    require_not_null(r_light);
    expect_str_eq(strbuf_cstr(&r_light->cells[3]), "F5 *");

    const struct ui_table_row *r_save = shortcuts_find_row(table, ux_cmd_file_save);
    require_not_null(r_save);
    expect_eq(r_save->icon, icon_warn);

    const struct ui_table_row *r_sc = shortcuts_find_row(table, ux_cmd_view_showcase);
    require_not_null(r_sc);
    expect_eq(r_sc->icon, icon_warn);

    // Conflicts tab shows only the conflicting commands.
    ux_test_click_elem(test_loc_here(), ux_view_shortcuts, "tab_conflicts");
    expect_eq(table->rows.len, 2U);
    expect_not_null(shortcuts_find_row(table, ux_cmd_file_save));
    expect_not_null(shortcuts_find_row(table, ux_cmd_view_showcase));
    expect_null(shortcuts_find_row(table, ux_cmd_view_light));
    expect_str_eq(ui_str_str(&summary->str).str, "2 shortcuts \xc2\xb7 1 conflict");

    // Live gen bump updates the open modal on next frame without reopening.
    ux_cmd_reset_binding(ux_cmd_view_showcase);
    engine_step();
    expect_eq(table->rows.len, 0U);
    expect_eq(summary->s, &ui_st.label.muted);
    expect_str_eq(ui_str_str(&summary->str).str, "0 shortcuts");

    ux_shortcuts_close_modal();
    expect(!ux_shortcuts_is_open());
    ux_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case shortcuts_tests[] = {
    test_case(shortcuts_views_and_focus_suppression),
    test_case(shortcuts_light_buttons_headless),
    test_case(shortcuts_modal_open_filter_tabs_and_dismiss),
    test_case(shortcuts_modal_conflicts_custom_and_hierarchy),
};
