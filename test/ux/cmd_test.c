/* cmd_test.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void cmd_check_stack(
        struct test_loc loc, const ux_scope_t *expected, size_t expected_len)
{
    test_scope_push(loc, "stack_len=%zu", expected_len);
    ux_scope_t got[ux_scope_stack_cap] = {0};
    size_t got_len = ux_scope_active_stack(got, array_len(got));
    expect_eq(got_len, expected_len);

    size_t n = locus_min(got_len, expected_len);
    for (size_t i = 0; i < n; ++i) {
        expect_eq_f(got[i], expected[i], "slot=%zu", i);
        expect_f(ux_scope_is_active(expected[i]), "scope=%u", expected[i]);
    }
    test_scope_pop();
}

static void cmd_check_rel(
        struct test_loc loc,
        ux_scope_t a,
        ux_scope_t b,
        enum ux_cmd_conflict_kind exp)
{
    test_scope_push(loc, "rel(%u,%u)", a, b);
    expect_eq(ux_scope_relation(a, b), exp);
    expect_eq(ux_scope_relation(b, a), exp);
    test_scope_pop();
}

static void cmd_inject_press(uint16_t key, enum ev_mods mods)
{
    ev_inject_key(key, ev_state_down, mods);
    ev_inject_key(key, ev_state_up, mods);
}


// -----------------------------------------------------------------------------
// registry & scopes
// -----------------------------------------------------------------------------

static void t_cmd_builtin_registry(void)
{
    ux_test_begin();

    expect_ge(ux_cmd_gen(), 1U);
    expect_eq(ux_cmd_count(), (size_t) (ux_cmd_builtin_len - 1));
    expect_eq(ux_cmd_at(ux_cmd_count()), ux_cmd_nil);
    expect_eq(ux_cmd_at(SIZE_MAX), ux_cmd_nil);

    for (size_t i = 0; i < ux_cmd_count(); ++i) {
        ux_cmd_t id = ux_cmd_at(i);
        expect_eq(id, (ux_cmd_t) (i + 1));

        const struct ux_cmd_info *info = ux_cmd_info(id);
        require_not_null(info);
        expect_eq(info->id, id);
        expect_not_null(info->name);
        expect_not_null(info->label);
        expect_eq(ux_cmd_find(make_str_cstr(info->name)), id);
        expect(ui_shortcut_eq(ux_cmd_shortcut(id), info->shortcut));
        expect(!info->custom);
    }

    for (ux_scope_t s = 1; s < ux_scope_builtin_len; ++s) {
        const struct ux_scope_spec *sp = ux_scope_info(s);
        require_not_null(sp);
        expect_not_null(sp->name);
        expect_not_null(sp->label);
        expect_eq(ux_scope_find(make_str_cstr(sp->name)), s);
    }

    expect_eq(ux_scope_for_view(ux_view_light), ux_scope_light);
    expect_eq(ux_scope_for_view(ux_view_showcase), ux_scope_showcase);
    expect_eq(ux_scope_for_view(ux_view_toolbar), ux_scope_nil);
    expect_eq(ux_scope_for_view(ux_view_len), ux_scope_nil);

    const struct ux_cmd_info *save = ux_cmd_info(ux_cmd_file_save);
    require_not_null(save);
    expect(save->flags & ux_cmd_flag_fixed);
    expect(ui_shortcut_eq(save->shortcut, make_ui_shortcut('s', ev_mods_ctrl)));

    const struct ux_cmd_info *help = ux_cmd_info(ux_cmd_help_shortcuts);
    require_not_null(help);
    expect(help->flags & ux_cmd_flag_fixed);
    expect(ui_shortcut_eq(help->shortcut, make_ui_shortcut('/', ev_mods_shift)));

    const struct ux_cmd_info *torch = ux_cmd_info(ux_cmd_light_move_torch);
    require_not_null(torch);
    expect_eq(torch->kind, ux_cmd_hint);
    expect_str_eq(torch->hint, "Left Drag");
    expect(ui_shortcut_is_nil(torch->shortcut));

    locus_cleanup(arr_cleanup) ux_cmd_conflict_arr conflicts = {0};
    expect_eq(ux_cmd_list_conflicts(&conflicts, false), 0U);

    expect_eq(ux_cmd_find(str_lit("")), ux_cmd_nil);
    expect_eq(ux_cmd_find(str_lit("missing.cmd")), ux_cmd_nil);
    expect_null(ux_cmd_info(ux_cmd_nil));
    expect_null(ux_cmd_info(9999));
    expect(ui_shortcut_is_nil(ux_cmd_shortcut(9999)));
    expect_eq(ux_scope_find(str_lit("")), ux_scope_nil);
    expect_eq(ux_scope_find(str_lit("missing.scope")), ux_scope_nil);
    expect_null(ux_scope_info(ux_scope_nil));
    expect_null(ux_scope_info(9999));

    ux_test_end();
}

static void t_cmd_scope_stack_and_modes(void)
{
    ux_test_begin();

    ux_scope_t editor = ux_scope(
            .name = "editor", .label = "Editor",
            .kind = ux_scope_kind_canvas, .view = ux_view_editor);
    ux_scope_t area = ux_scope(
            .name = "area", .label = "Area",
            .kind = ux_scope_kind_mode, .parent = editor);
    ux_scope_t square = ux_scope(
            .name = "area.square", .label = "Square",
            .kind = ux_scope_kind_mode, .parent = area);
    ux_scope_t hole = ux_scope(
            .name = "area.hole", .label = "Hole",
            .kind = ux_scope_kind_mode, .parent = square);
    ux_scope_t ellipse = ux_scope(
            .name = "area.ellipse", .label = "Ellipse",
            .kind = ux_scope_kind_mode, .parent = area);
    ux_scope_t line = ux_scope(
            .name = "line", .label = "Line",
            .kind = ux_scope_kind_mode, .parent = editor);
    ux_scope_t snap_mode = ux_scope(
            .name = "snap_mode", .label = "Snap Mode",
            .kind = ux_scope_kind_mode, .parent = ux_scope_global);

    // Clear initial focus on showcase panel so panel scope is inactive first.
    ui_focus_reset();
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global }, 1);
    expect(!ux_scope_is_active(editor));
    expect(!ux_scope_is_active(ux_scope_showcase));

    ux_scope_set_canvas(editor);
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global, editor }, 2);

    ux_scope_set_mode(area);
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global, editor, area }, 3);

    ux_scope_set_mode(square);
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, editor, area, square }, 4);

    ux_scope_set_mode(hole);
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, editor, area, square, hole }, 5);

    // Sibling submode keeps area and replaces square -> hole.
    ux_scope_set_mode(ellipse);
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, editor, area, ellipse }, 4);
    expect(!ux_scope_is_active(square));
    expect(!ux_scope_is_active(hole));

    // Sibling top-level mode replaces area -> ellipse.
    ux_scope_set_mode(line);
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global, editor, line }, 3);
    expect(!ux_scope_is_active(area));

    // Jump directly to deep submode auto-pushes ancestors; parent set_mode unwinds children.
    ux_scope_set_mode(hole);
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, editor, area, square, hole }, 5);
    ux_scope_set_mode(area);
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global, editor, area }, 3);

    // Push / pop stack semantics.
    ux_scope_push(square);
    ux_scope_push(hole);
    ux_scope_push(hole); // Idempotent duplicate push
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, editor, area, square, hole }, 5);
    ux_scope_pop(square);
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global, editor, area }, 3);
    ux_scope_pop(line); // Not on stack -> no-op
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global, editor, area }, 3);

    ux_scope_clear_modes();
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global, editor }, 2);

    // Switching canvas or clearing canvas prunes canvas-owned modes while keeping global modes.
    ux_scope_push(snap_mode);
    ux_scope_push(area);
    ux_scope_push(square);
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, editor, snap_mode, area, square }, 5);

    ux_scope_set_canvas(ux_scope_light);
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, ux_scope_light, snap_mode }, 3);
    expect(!ux_scope_is_active(area));
    expect(!ux_scope_is_active(square));

    ux_scope_set_canvas(ux_scope_nil);
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global, snap_mode }, 2);

    ux_scope_set_canvas(editor);
    ux_scope_set_mode(hole);
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, editor, area, square, hole }, 5);
    ux_scope_set_canvas(ux_scope_nil);
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global }, 1);

    // View canvas sync & focused panel scope at top of stack.
    ux_show(ux_view_light);
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, ux_scope_light }, 2);

    // Click showcase panel widget to focus it and verify panel scope is active.
    engine_step();
    struct pos btn_pos = {0};
    require(ux_elem_pos(ux_view_showcase, str_lit("apply"), &btn_pos));
    ev_inject_mouse(btn_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, ux_scope_light, ux_scope_showcase }, 3);

    ux_hide(ux_view_light);
    cmd_check_stack(test_loc_here(),
            (const ux_scope_t[]) { ux_scope_global, ux_scope_showcase }, 2);

    ux_reset();
    cmd_check_stack(test_loc_here(), (const ux_scope_t[]) { ux_scope_global }, 1);

    ux_test_end();
}

static void t_cmd_scope_relations(void)
{
    ux_test_begin();

    ux_scope_t editor = ux_scope(
            .name = "editor", .kind = ux_scope_kind_canvas, .view = ux_view_editor);
    ux_scope_t area = ux_scope(.name = "area", .kind = ux_scope_kind_mode, .parent = editor);
    ux_scope_t square = ux_scope(.name = "area.square", .kind = ux_scope_kind_mode, .parent = area);
    ux_scope_t hole = ux_scope(.name = "area.hole", .kind = ux_scope_kind_mode, .parent = square);
    ux_scope_t ellipse = ux_scope(.name = "area.ellipse", .kind = ux_scope_kind_mode, .parent = area);
    ux_scope_t line = ux_scope(.name = "line", .kind = ux_scope_kind_mode, .parent = editor);
    ux_scope_t panel2 = ux_scope(.name = "panel2", .kind = ux_scope_kind_panel);

    cmd_check_rel(test_loc_here(), ux_scope_global, ux_scope_global, ux_cmd_conflict_same);
    cmd_check_rel(test_loc_here(), ux_scope_light, ux_scope_light, ux_cmd_conflict_same);
    cmd_check_rel(test_loc_here(), area, area, ux_cmd_conflict_same);
    cmd_check_rel(test_loc_here(), ux_scope_showcase, ux_scope_showcase, ux_cmd_conflict_same);

    cmd_check_rel(test_loc_here(), ux_scope_global, ux_scope_light, ux_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), ux_scope_global, area, ux_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), ux_scope_global, ux_scope_showcase, ux_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), editor, area, ux_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), editor, hole, ux_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), area, square, ux_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), area, hole, ux_cmd_conflict_shadow);

    cmd_check_rel(test_loc_here(), square, ellipse, ux_cmd_conflict_none);
    cmd_check_rel(test_loc_here(), area, line, ux_cmd_conflict_none);
    cmd_check_rel(test_loc_here(), hole, line, ux_cmd_conflict_none);
    cmd_check_rel(test_loc_here(), ux_scope_light, editor, ux_cmd_conflict_none);
    cmd_check_rel(test_loc_here(), ux_scope_showcase, panel2, ux_cmd_conflict_none);

    cmd_check_rel(test_loc_here(), ux_scope_showcase, ux_scope_light, ux_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), ux_scope_showcase, area, ux_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), ux_scope_showcase, hole, ux_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), ux_scope_nil, ux_scope_global, ux_cmd_conflict_none);

    ux_test_end();
}


// -----------------------------------------------------------------------------
// dispatch & polling
// -----------------------------------------------------------------------------

static void t_cmd_dispatch_precedence_and_fallthrough(void)
{
    ux_test_begin();
    ui_focus_reset();

    ux_scope_t editor = ux_scope(
            .name = "editor", .kind = ux_scope_kind_canvas, .view = ux_view_editor);
    ux_scope_t area = ux_scope(.name = "area", .kind = ux_scope_kind_mode, .parent = editor);
    ux_scope_t square = ux_scope(.name = "area.square", .kind = ux_scope_kind_mode, .parent = area);
    ux_scope_t panel2 = ux_scope(.name = "panel2", .kind = ux_scope_kind_panel);

    ux_cmd_t global_x = ux_cmd(
            .name = "test.global_x", .scope = ux_scope_global,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    ux_cmd_t canvas_x = ux_cmd(
            .name = "test.canvas_x", .scope = editor,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    ux_cmd_t area_x = ux_cmd(
            .name = "test.area_x", .scope = area,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    ux_cmd_t area_y = ux_cmd(
            .name = "test.area_y", .scope = area,
            .shortcut = make_ui_shortcut('y', ev_mods_nil));
    ux_cmd_t square_x = ux_cmd(
            .name = "test.square_x", .scope = square,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    ux_cmd_t panel2_x = ux_cmd(
            .name = "test.panel2_x", .scope = panel2,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    (void) panel2_x;

    // 1. Global only.
    cmd_inject_press('x', ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect_eq(ux_cmd_triggered(), global_x);
    expect(!ux_cmd_poll(canvas_x));
    expect_eq(ux_cmd_triggered(), global_x);
    expect(ux_cmd_poll(global_x));
    expect_eq(ux_cmd_triggered(), ux_cmd_nil);
    expect(!ux_cmd_poll(global_x));
    ev_consume_all_keys();

    // 2. Canvas shadows global; global command falls through.
    ux_scope_set_canvas(editor);
    cmd_inject_press('x', ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect_eq(ux_cmd_poll_scope(ux_scope_global), ux_cmd_nil);
    expect_eq(ux_cmd_poll_scope(editor), canvas_x);
    expect_eq(ux_cmd_triggered(), ux_cmd_nil);
    ev_consume_all_keys();

    cmd_inject_press('l', ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(ux_cmd_view_light));
    ev_consume_all_keys();

    // 3. Mode -> submode shadowing & fallthrough to parent mode and global.
    ux_scope_set_mode(area);
    cmd_inject_press('x', ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(area_x));
    ev_consume_all_keys();

    ux_scope_set_mode(square);
    cmd_inject_press('x', ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(square_x));
    expect_eq(ev_next_key(nullptr)->state, ev_state_up);
    ev_consume_all_keys();

    cmd_inject_press('y', ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(area_y));
    ev_consume_all_keys();

    cmd_inject_press('/', ev_mods_shift);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(ux_cmd_help_shortcuts));
    ev_consume_all_keys();

    // 4. Focused panel scope shadows mode/canvas/global.
    ux_cmd_t showcase_x = ux_cmd(
            .name = "test.showcase_x", .scope = ux_scope_showcase,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    engine_step();
    struct pos btn_pos = {0};
    require(ux_elem_pos(ux_view_showcase, str_lit("apply"), &btn_pos));
    ev_inject_mouse(btn_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    cmd_inject_press('x', ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(showcase_x));
    ev_consume_all_keys();

    // 5. Unmatched keys are left unconsumed; ev_state_up does not trigger.
    ev_inject_key('q', ev_state_down, ev_mods_nil);
    ev_inject_key('y', ev_state_down, ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(area_y));
    const struct ev_key *rem = ev_next_key(nullptr);
    require_not_null(rem);
    expect_eq(rem->c, (uint16_t) 'q');
    expect_null(ev_next_key(rem));
    ev_consume_all_keys();

    ev_inject_key('y', ev_state_up, ev_mods_nil);
    expect(!ux_cmd_dispatch());
    expect_eq(ux_cmd_triggered(), ux_cmd_nil);
    ev_consume_all_keys();

    ux_test_end();
}

static void t_cmd_dispatch_repeat_and_hints(void)
{
    ux_test_begin();
    ui_focus_reset();

    ux_cmd_t no_rep = ux_cmd(
            .name = "test.no_rep",
            .shortcut = make_ui_shortcut('r', ev_mods_nil));
    ux_cmd_t yes_rep = ux_cmd(
            .name = "test.yes_rep",
            .flags = ux_cmd_flag_repeat,
            .shortcut = make_ui_shortcut('t', ev_mods_nil));
    ux_cmd_t hint_cmd = ux_cmd(
            .name = "test.hint",
            .kind = ux_cmd_hint,
            .hint = "Shift+Wheel",
            .shortcut = make_ui_shortcut('h', ev_mods_nil));

    expect(ui_shortcut_is_nil(ux_cmd_shortcut(hint_cmd)));

    ev_inject_key('r', ev_state_repeat, ev_mods_nil);
    expect(!ux_cmd_dispatch());
    expect_not_null(ev_next_key(nullptr));
    ev_consume_all_keys();

    ev_inject_key('r', ev_state_down, ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(no_rep));
    ev_consume_all_keys();

    ev_inject_key('t', ev_state_repeat, ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(yes_rep));
    ev_consume_all_keys();

    ev_inject_key('h', ev_state_down, ev_mods_nil);
    expect(!ux_cmd_dispatch());
    ev_consume_all_keys();

    ux_test_end();
}

static void t_cmd_suppression_overlay_and_focus(void)
{
    ux_test_begin();
    engine_step();

    ux_cmd_t f1_cmd = ux_cmd(
            .name = "test.f1",
            .shortcut = make_ui_shortcut(ev_key_f1, ev_mods_nil));
    ux_cmd_t space_cmd = ux_cmd(
            .name = "test.space",
            .shortcut = make_ui_shortcut(ev_key_space, ev_mods_nil));

    // 1. Focused text input suppresses printable keys, '?', Backspace, Ctrl+A,
    //    while allowing F1, Alt+1, Ctrl+S.
    struct pos name_pos = {0};
    require(ux_elem_pos(ux_view_showcase, str_lit("name"), &name_pos));
    ev_inject_mouse(name_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(ui_focus_is_text_input());

    static const struct { uint16_t k; enum ev_mods m; } suppressed[] = {
        { 'l', ev_mods_nil },
        { '?', ev_mods_nil },
        { '/', ev_mods_shift },
        { ev_key_backspace, ev_mods_nil },
        { 'a', ev_mods_ctrl },
    };
    for (size_t i = 0; i < array_len(suppressed); ++i) {
        ev_inject_key(suppressed[i].k, ev_state_down, suppressed[i].m);
        expect(!ux_cmd_dispatch());
        expect_not_null(ev_next_key(nullptr));
        ev_consume_all_keys();
    }

    ev_inject_key(ev_key_f1, ev_state_down, ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(f1_cmd));
    ev_consume_all_keys();

    ev_inject_key('s', ev_state_down, ev_mods_ctrl);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(ux_cmd_file_save));
    ev_consume_all_keys();

    ev_inject_key('1', ev_state_down, ev_mods_alt);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(ux_cmd_view_showcase));
    ev_consume_all_keys();

    // 2. Focused button suppresses Space/Return, allows other shortcuts.
    // Cycle Tab from name -> falloff -> radius -> offset -> color -> shadows -> hard_edges -> apply.
    for (int i = 0; i < 7; ++i) {
        cmd_inject_press(ev_key_tab, ev_mods_nil);
        engine_step();
    }
    expect(!ui_focus_is_text_input());
    const struct ui_widget *fw = ui_focus_element();
    require_not_null(fw);
    expect(rect_eq(fw->r, ux_elem_rect(ux_view_showcase, str_lit("apply"))));

    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    expect(!ux_cmd_dispatch());
    expect_eq(ux_cmd_triggered(), ux_cmd_nil);
    expect(!ux_cmd_poll(space_cmd));
    ev_consume_all_keys();

    ux_cmd_t ret_cmd = ux_cmd(
            .name = "test.ret",
            .shortcut = make_ui_shortcut(ev_key_return, ev_mods_nil));
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect(!ux_cmd_dispatch());
    expect(!ux_cmd_poll(ret_cmd));
    ev_consume_all_keys();

    ev_inject_key('d', ev_state_down, ev_mods_ctrl);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(ux_cmd_showcase_dup));
    ev_consume_all_keys();

    // 3. Open overlay (popup menu) blocks ux_cmd_dispatch() completely.
    int dummy_owner = 0;
    ui_menu_begin(&dummy_owner, make_pos(40, 40));
    ux_menu_cmd(ux_cmd_showcase_dup);
    ui_menu_open();
    expect(ui_overlay_active());

    ev_inject_key('l', ev_state_down, ev_mods_nil);
    expect(!ux_cmd_dispatch());
    expect_not_null(ev_next_key(nullptr));
    ev_consume_all_keys();

    ui_menu_close_popup();
    ux_test_end();
}


// -----------------------------------------------------------------------------
// remapping & conflicts
// -----------------------------------------------------------------------------

static void t_cmd_remapping_and_conflicts(void)
{
    ux_test_begin();
    ui_focus_reset();

    uint32_t gen0 = ux_cmd_gen();

    // Fixed, hint, and unserializable keycodes reject bind/unbind without bumping gen.
    expect(!ux_cmd_bind(ux_cmd_file_save, make_ui_shortcut('k', ev_mods_ctrl)));
    expect(!ux_cmd_unbind(ux_cmd_file_save));
    expect(!ux_cmd_bind(ux_cmd_light_move_torch, make_ui_shortcut('m', ev_mods_nil)));
    expect(!ux_cmd_unbind(ux_cmd_light_move_torch));
    static const uint16_t bad_keys[] = { 1, 31, 127, 255, ev_key_f12 + 1 };
    for (size_t i = 0; i < array_len(bad_keys); ++i) {
        expect(!ux_cmd_bind(ux_cmd_view_light, make_ui_shortcut(bad_keys[i], ev_mods_nil)));
        expect(!ux_cmd_bind(ux_cmd_view_light, make_ui_shortcut(bad_keys[i], ev_mods_ctrl)));
    }
    expect_eq(ux_cmd_gen(), gen0);

    // Remap view.light to Ctrl+Shift+K (normalized uppercase K -> 'k').
    expect(ux_cmd_bind(ux_cmd_view_light,
            make_ui_shortcut('K', ev_mods_ctrl | ev_mods_shift)));
    uint32_t gen1 = ux_cmd_gen();
    expect_gt(gen1, gen0);
    const struct ux_cmd_info *light_info = ux_cmd_info(ux_cmd_view_light);
    require_not_null(light_info);
    expect(light_info->custom);
    expect(ui_shortcut_eq(light_info->shortcut,
            make_ui_shortcut('k', ev_mods_ctrl | ev_mods_shift)));

    // Old shortcut 'l' no longer triggers; new shortcut triggers.
    cmd_inject_press('l', ev_mods_nil);
    expect(!ux_cmd_dispatch());
    ev_consume_all_keys();

    cmd_inject_press('k', ev_mods_ctrl | ev_mods_shift);
    expect(ux_cmd_dispatch());
    expect(ux_cmd_poll(ux_cmd_view_light));
    ev_consume_all_keys();

    // Idempotent re-bind does not bump gen.
    expect(ux_cmd_bind(ux_cmd_view_light,
            make_ui_shortcut('k', ev_mods_ctrl | ev_mods_shift)));
    expect_eq(ux_cmd_gen(), gen1);

    // Unbind & reset single/all bindings.
    expect(ux_cmd_unbind(ux_cmd_view_light));
    expect(ui_shortcut_is_nil(ux_cmd_shortcut(ux_cmd_view_light)));
    expect(light_info->custom);
    expect_gt(ux_cmd_gen(), gen1);

    uint32_t gen_pre_reset = ux_cmd_gen();
    ux_cmd_reset_binding(ux_cmd_view_light);
    expect(ui_shortcut_eq(ux_cmd_shortcut(ux_cmd_view_light),
            make_ui_shortcut('l', ev_mods_nil)));
    expect(!light_info->custom);
    expect_gt(ux_cmd_gen(), gen_pre_reset);

    expect(ux_cmd_bind(ux_cmd_view_light, make_ui_shortcut('k', ev_mods_nil)));
    expect(ux_cmd_unbind(ux_cmd_showcase_dup));
    uint32_t gen_pre_all = ux_cmd_gen();
    ux_cmd_reset_all_bindings();
    expect_gt(ux_cmd_gen(), gen_pre_all);
    expect(ui_shortcut_eq(ux_cmd_shortcut(ux_cmd_view_light),
            make_ui_shortcut('l', ev_mods_nil)));
    expect(ui_shortcut_eq(ux_cmd_shortcut(ux_cmd_showcase_dup),
            make_ui_shortcut('d', ev_mods_ctrl)));

    // Conflict priority: same > shadow, skipping hints & nil, sibling modes -> none.
    ux_scope_t area = ux_scope(.name = "area", .kind = ux_scope_kind_mode);
    ux_scope_t line = ux_scope(.name = "line", .kind = ux_scope_kind_mode);
    ux_cmd_t c_global = ux_cmd(
            .name = "test.c_global", .scope = ux_scope_global,
            .shortcut = make_ui_shortcut('9', ev_mods_nil));
    ux_cmd_t c_area1 = ux_cmd(
            .name = "test.c_area1", .scope = area,
            .shortcut = make_ui_shortcut('9', ev_mods_nil));
    ux_cmd_t c_area2 = ux_cmd(
            .name = "test.c_area2", .scope = area,
            .shortcut = make_ui_shortcut('0', ev_mods_nil));
    ux_cmd_t c_line = ux_cmd(
            .name = "test.c_line", .scope = line,
            .shortcut = make_ui_shortcut('8', ev_mods_nil));

    ux_cmd_t other = ux_cmd_nil;
    // c_area2 checking '9' sees BOTH c_global (shadow, earlier) and c_area1 (same, later):
    // must prefer same -> c_area1!
    expect_eq(ux_cmd_check_conflict(
            c_area2, make_ui_shortcut('9', ev_mods_nil), &other),
            ux_cmd_conflict_same);
    expect_eq(other, c_area1);

    // c_line checking '8' against itself -> none; checking '9' -> shadow with c_global.
    expect_eq(ux_cmd_check_conflict(
            c_line, make_ui_shortcut('8', ev_mods_nil), &other),
            ux_cmd_conflict_none);
    expect_eq(other, ux_cmd_nil);
    expect_eq(ux_cmd_check_conflict(
            c_line, make_ui_shortcut('9', ev_mods_nil), &other),
            ux_cmd_conflict_shadow);
    expect_eq(other, c_global);

    // Bind c_area2 to '9' -> list_conflicts reports same (exclude shadows) vs same+shadow.
    expect(ux_cmd_bind(c_area2, make_ui_shortcut('9', ev_mods_nil)));
    locus_cleanup(arr_cleanup) ux_cmd_conflict_arr list = {0};
    expect_eq(ux_cmd_list_conflicts(&list, false), 1U);
    expect_eq(list.v[0].kind, ux_cmd_conflict_same);
    expect_eq(list.v[0].a, c_area1);
    expect_eq(list.v[0].b, c_area2);

    size_t with_shadows = ux_cmd_list_conflicts(&list, true);
    expect_ge(with_shadows, 3U);

    ux_test_end();
}


// -----------------------------------------------------------------------------
// widget, menu & tooltip sync
// -----------------------------------------------------------------------------

static void t_cmd_widget_menu_tooltip_integration(void)
{
    ux_test_begin();
    ui_focus_reset();

    ux_cmd_t btn_cmd = ux_cmd(
            .name = "test.btn",
            .shortcut = make_ui_shortcut('b', ev_mods_ctrl));
    ux_cmd_t cb_cmd = ux_cmd(
            .name = "test.cb",
            .kind = ux_cmd_toggle,
            .shortcut = make_ui_shortcut('k', ev_mods_ctrl));

    struct ui_panel *panel = ui_panel_alloc_menu(make_dim(220, 120));
    struct ui_button btn = ui_button(.text = "Btn", .cmd = btn_cmd);
    struct ui_checkbox cb = ui_checkbox(.text = "Check", .cmd = cb_cmd);

    ui_layout_build(panel) {
        ui_col(.gap = ui_gap_sm, .pad = ui_pad_panel) {
            ui_item(&btn);
            ui_item(&cb);
        }
    }
    ui_panel_show(panel);
    ui_panel_render(panel, make_rect(10, 40, 220, 120));

    // Active button triggers on shortcut.
    cmd_inject_press('b', ev_mods_ctrl);
    expect(ux_cmd_dispatch());
    expect(ui_button_event(&btn));
    expect(!ui_button_event(&btn));
    ev_consume_all_keys();

    // Disabled button ignores shortcut.
    ui_widget_disable(&btn);
    cmd_inject_press('b', ev_mods_ctrl);
    expect(ux_cmd_dispatch());
    expect(!ui_button_event(&btn));
    expect(ux_cmd_poll(btn_cmd)); // Still unconsumed by disabled widget
    ev_consume_all_keys();

    // Hidden checkbox ignores shortcut; visible checkbox toggles on shortcut.
    ui_widget_hide(&cb);
    cmd_inject_press('k', ev_mods_ctrl);
    expect(ux_cmd_dispatch());
    expect(!ui_checkbox_event(&cb));
    expect(ux_cmd_poll(cb_cmd));
    ev_consume_all_keys();

    ui_widget_show(&cb);
    expect(!ui_checkbox_checked(&cb));
    cmd_inject_press('k', ev_mods_ctrl);
    expect(ux_cmd_dispatch());
    expect(ui_checkbox_event(&cb));
    expect(ui_checkbox_checked(&cb));
    ev_consume_all_keys();

    ui_panel_free(panel);

    // Menu integration: ux_menu_cmd / ux_menu_item / ux_menu_poll.
    int menu_owner = 0;
    ui_menu_begin(&menu_owner, make_pos(20, 40));
    ux_menu_cmd(ux_cmd_showcase_dup);
    ux_menu_item(ux_cmd_showcase_snap, .checked = true);
    ux_menu_item(ux_cmd_showcase_fwd, .text = "Forward Override");
    ui_menu_open();
    struct rect mr = ui_menu_rect(0);
    expect_gt(mr.w, 0);

    unit row0_y = mr.y + ui_st.menu.pad.h + ui_st.menu.row_h / 2;
    ev_inject_mouse(make_pos(mr.x + mr.w / 2, row0_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_consume_all_buttons();
    expect_eq(ux_menu_poll(&menu_owner, ux_scope_showcase), ux_cmd_showcase_dup);
    expect_eq(ux_menu_poll(&menu_owner, ux_scope_showcase), ux_cmd_nil);
    ui_menu_close_popup();

    // Menu poll fallback to scoped shortcut when showcase panel is focused.
    engine_step();
    struct pos apply_pos = {0};
    require(ux_elem_pos(ux_view_showcase, str_lit("apply"), &apply_pos));
    ev_inject_mouse(apply_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    cmd_inject_press('g', ev_mods_nil);
    expect(ux_cmd_dispatch());
    expect_eq(ux_menu_poll(&menu_owner, ux_scope_showcase), ux_cmd_showcase_snap);
    expect_eq(ux_menu_poll(&menu_owner, ux_scope_showcase), ux_cmd_nil);
    ev_consume_all_keys();

    // Tooltip shortcut sync: default -> remapped -> unbound.
    struct rect tip_r = make_rect(0, 0, 40, 20);
    ui_tooltip_set_cmd(tip_r, ui_str_c("Toggle lighting"), ux_cmd_view_light);
    expect_str_eq(ui_tooltip_str().str, "Toggle lighting (L)");

    expect(ux_cmd_bind(ux_cmd_view_light, make_ui_shortcut(ev_key_f5, ev_mods_nil)));
    ui_tooltip_set_cmd(tip_r, ui_str_c("Toggle lighting"), ux_cmd_view_light);
    expect_str_eq(ui_tooltip_str().str, "Toggle lighting (F5)");

    expect(ux_cmd_unbind(ux_cmd_view_light));
    ui_tooltip_set_cmd(tip_r, ui_str_c("Toggle lighting"), ux_cmd_view_light);
    expect_str_eq(ui_tooltip_str().str, "Toggle lighting");

    ux_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case cmd_tests[] = {
    test_case(cmd_builtin_registry),
    test_case(cmd_scope_stack_and_modes),
    test_case(cmd_scope_relations),
    test_case(cmd_dispatch_precedence_and_fallthrough),
    test_case(cmd_dispatch_repeat_and_hints),
    test_case(cmd_suppression_overlay_and_focus),
    test_case(cmd_remapping_and_conflicts),
    test_case(cmd_widget_menu_tooltip_integration),
};
