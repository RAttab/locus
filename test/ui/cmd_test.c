/* cmd_test.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void cmd_check_stack(
        struct test_loc loc, const ui_scope_t *expected, size_t expected_len)
{
    test_scope_push(loc, "stack_len=%zu", expected_len);
    ui_scope_t got[ui_scope_stack_cap] = {0};
    size_t got_len = ui_scope_active_stack(got, array_len(got));
    expect_eq(got_len, expected_len);

    size_t n = locus_min(got_len, expected_len);
    for (size_t i = 0; i < n; ++i) {
        expect_eq_f(got[i], expected[i], "slot=%zu", i);
        expect_f(ui_scope_is_active(expected[i]), "scope=%u", expected[i]);
    }
    test_scope_pop();
}

static void cmd_check_rel(
        struct test_loc loc,
        ui_scope_t a,
        ui_scope_t b,
        enum ui_cmd_conflict_kind exp)
{
    test_scope_push(loc, "rel(%u,%u)", a, b);
    expect_eq(ui_scope_relation(a, b), exp);
    expect_eq(ui_scope_relation(b, a), exp);
    test_scope_pop();
}

static void cmd_inject_press(uint16_t key, enum ev_mods mods)
{
    ev_inject_key(key, ev_state_down, mods);
    ev_inject_key(key, ev_state_up, mods);
}

static void cmd_check_dispatch(
        struct test_loc loc, uint16_t key, enum ev_mods mods, ui_cmd_t expected)
{
    test_scope_push(loc, "key=%u mods=%u exp=%u", key, mods, expected);
    cmd_inject_press(key, mods);
    expect(ui_cmd_dispatch());
    expect(ui_cmd_poll(expected));
    expect_eq(ui_cmd_triggered(), ui_cmd_nil);
    ev_consume_all_keys();
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// registry & scopes
// -----------------------------------------------------------------------------

static void t_cmd_registry(void)
{
    ui_test_begin();

    // ui_init() seeds ui_scope_global == 1 automatically and leaves cmd count 0.
    expect_ge(ui_cmd_gen(), 1U);
    expect_eq(ui_cmd_count(), 0U);
    expect_eq(ui_cmd_at(0), ui_cmd_nil);
    expect_eq(ui_cmd_at(SIZE_MAX), ui_cmd_nil);

    const struct ui_scope_info *g = ui_scope_info(ui_scope_global);
    require_not_null(g);
    expect(str_eq(strbuf_str(&g->name), str_lit("global")));
    expect(str_eq(strbuf_str(&g->label), str_lit("Global")));
    expect_eq(g->kind, ui_scope_kind_global);
    expect_eq(ui_scope_find(str_lit("global")), ui_scope_global);

    ui_scope_t editor = ui_scope(
            .name = str_lit("editor"), .label = str_lit("Editor"), .kind = ui_scope_kind_canvas);
    ui_scope_t panel = ui_scope(
            .name = str_lit("props"), .label = str_lit("Properties"), .kind = ui_scope_kind_panel);
    expect_gt(editor, ui_scope_global);
    expect_gt(panel, editor);
    expect_eq(ui_scope_find(str_lit("editor")), editor);
    expect_eq(ui_scope_find(str_lit("props")), panel);

    ui_cmd_t save = ui_cmd(
            .name = str_lit("file.save"), .label = str_lit("Save"), .category = str_lit("File"),
            .flags = ui_cmd_flag_fixed,
            .shortcut = make_ui_shortcut('s', ev_mods_ctrl));
    ui_cmd_t help = ui_cmd(
            .name = str_lit("help.shortcuts"), .label = str_lit("Shortcuts"), .category = str_lit("Help"),
            .flags = ui_cmd_flag_fixed,
            .shortcut = make_ui_shortcut('/', ev_mods_shift));
    ui_cmd_t drag = ui_cmd(
            .name = str_lit("canvas.drag"), .label = str_lit("Drag"), .category = str_lit("Canvas"),
            .scope = editor, .kind = ui_cmd_hint, .hint = str_lit("Left Drag"),
            .shortcut = make_ui_shortcut('d', ev_mods_nil));

    expect_eq(ui_cmd_count(), 3U);
    for (size_t i = 0; i < ui_cmd_count(); ++i) {
        ui_cmd_t id = ui_cmd_at(i);
        expect_eq(id, (ui_cmd_t) (i + 1));

        const struct ui_cmd_info *info = ui_cmd_info(id);
        require_not_null(info);
        expect_eq(info->id, id);
        expect_not_null(info->name.str);
        expect_gt(info->name.len, 0U);
        expect_not_null(info->label.str);
        expect_gt(info->label.len, 0U);
        expect_eq(ui_cmd_find(strbuf_str(&info->name)), id);
        expect(ui_shortcut_eq(ui_cmd_shortcut(id), info->shortcut));
        expect(!info->custom);
    }

    const struct ui_cmd_info *save_info = ui_cmd_info(save);
    require_not_null(save_info);
    expect(!ui_cmd_is_mutable(save_info));
    expect(ui_shortcut_eq(save_info->shortcut, make_ui_shortcut('s', ev_mods_ctrl)));

    const struct ui_cmd_info *help_info = ui_cmd_info(help);
    require_not_null(help_info);
    expect(ui_shortcut_eq(help_info->shortcut, make_ui_shortcut('?', ev_mods_nil)));

    const struct ui_cmd_info *drag_info = ui_cmd_info(drag);
    require_not_null(drag_info);
    expect_eq(drag_info->kind, ui_cmd_hint);
    expect(!ui_cmd_is_mutable(drag_info));
    expect(str_eq(strbuf_str(&drag_info->hint), str_lit("Left Drag")));
    expect(ui_shortcut_is_nil(drag_info->shortcut));

    expect_eq(ui_cmd_find(str_lit("")), ui_cmd_nil);
    expect_eq(ui_cmd_find(str_lit("missing.cmd")), ui_cmd_nil);
    expect_null(ui_cmd_info(ui_cmd_nil));
    expect_null(ui_cmd_info(9999));
    expect(!ui_cmd_is_mutable(nullptr));
    expect(ui_shortcut_is_nil(ui_cmd_shortcut(9999)));
    expect_eq(ui_scope_find(str_lit("")), ui_scope_nil);
    expect_eq(ui_scope_find(str_lit("missing.scope")), ui_scope_nil);
    expect_null(ui_scope_info(ui_scope_nil));
    expect_null(ui_scope_info(9999));

    ui_test_end();
}

static void t_cmd_scope_stack_and_modes(void)
{
    ui_test_begin();

    ui_scope_t editor = ui_scope(
            .name = str_lit("editor"), .label = str_lit("Editor"), .kind = ui_scope_kind_canvas);
    ui_scope_t light = ui_scope(
            .name = str_lit("light"), .label = str_lit("Lighting"), .kind = ui_scope_kind_canvas);
    ui_scope_t area = ui_scope(
            .name = str_lit("area"), .label = str_lit("Area"), .kind = ui_scope_kind_mode, .parent = editor);
    ui_scope_t square = ui_scope(
            .name = str_lit("area.square"), .label = str_lit("Square"), .kind = ui_scope_kind_mode, .parent = area);
    ui_scope_t hole = ui_scope(
            .name = str_lit("area.hole"), .label = str_lit("Hole"), .kind = ui_scope_kind_mode, .parent = square);
    ui_scope_t ellipse = ui_scope(
            .name = str_lit("area.ellipse"), .label = str_lit("Ellipse"), .kind = ui_scope_kind_mode, .parent = area);
    ui_scope_t line = ui_scope(
            .name = str_lit("line"), .label = str_lit("Line"), .kind = ui_scope_kind_mode, .parent = editor);
    ui_scope_t snap_mode = ui_scope(
            .name = str_lit("snap_mode"), .label = str_lit("Snap Mode"),
            .kind = ui_scope_kind_mode, .parent = ui_scope_global);
    ui_scope_t props = ui_scope(
            .name = str_lit("props"), .label = str_lit("Properties"), .kind = ui_scope_kind_panel);

    struct ui_panel *panel = ui_panel_alloc_title(make_dim(220, 160), "Props");
    require_not_null(panel);
    ui_panel_set_scope(panel, props);
    ui_focus_reset();

    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global }, 1);
    expect(!ui_scope_is_active(editor));
    expect(!ui_scope_is_active(props));

    ui_scope_set_canvas(editor);
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global, editor }, 2);

    ui_scope_set_mode(area);
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global, editor, area }, 3);

    ui_scope_set_mode(square);
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, editor, area, square }, 4);

    ui_scope_set_mode(hole);
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, editor, area, square, hole }, 5);

    // Sibling submode keeps area and replaces square -> hole.
    ui_scope_set_mode(ellipse);
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, editor, area, ellipse }, 4);
    expect(!ui_scope_is_active(square));
    expect(!ui_scope_is_active(hole));

    // Sibling top-level mode replaces area -> ellipse.
    ui_scope_set_mode(line);
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global, editor, line }, 3);
    expect(!ui_scope_is_active(area));

    // Jump directly to deep submode auto-pushes ancestors; parent set_mode unwinds children.
    ui_scope_set_mode(hole);
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, editor, area, square, hole }, 5);
    ui_scope_set_mode(area);
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global, editor, area }, 3);

    // Push / pop stack semantics.
    ui_scope_push(square);
    ui_scope_push(hole);
    ui_scope_push(hole); // Idempotent duplicate push
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, editor, area, square, hole }, 5);
    ui_scope_pop(square);
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global, editor, area }, 3);
    ui_scope_pop(line); // Not on stack -> no-op
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global, editor, area }, 3);

    ui_scope_clear_modes();
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global, editor }, 2);

    // Switching canvas or clearing canvas prunes canvas-owned modes while keeping global modes.
    ui_scope_push(snap_mode);
    ui_scope_push(area);
    ui_scope_push(square);
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, editor, snap_mode, area, square }, 5);

    ui_scope_set_canvas(light);
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, light, snap_mode }, 3);
    expect(!ui_scope_is_active(area));
    expect(!ui_scope_is_active(square));

    ui_scope_set_canvas(ui_scope_nil);
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global, snap_mode }, 2);

    ui_scope_set_canvas(editor);
    ui_scope_set_mode(hole);
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, editor, area, square, hole }, 5);
    ui_scope_set_canvas(ui_scope_nil);
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global }, 1);

    // Focused panel scope sits at top of active stack and disappears on hide/unfocus.
    ui_scope_set_canvas(light);
    ui_panel_focus(panel);
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, light, props }, 3);

    ui_panel_hide(panel);
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global, light }, 2);

    ui_panel_show(panel);
    cmd_check_stack(test_loc_here(),
            (const ui_scope_t[]) { ui_scope_global, light, props }, 3);

    ui_cmd_reset_scopes();
    ui_focus_reset();
    cmd_check_stack(test_loc_here(), (const ui_scope_t[]) { ui_scope_global }, 1);

    ui_panel_free(panel);
    ui_test_end();
}

static void t_cmd_scope_max_depth(void)
{
    ui_test_begin();

    ui_scope_t canvas = ui_scope(.name = str_lit("canvas"), .kind = ui_scope_kind_canvas);
    ui_scope_t m1 = ui_scope(.name = str_lit("m1"), .kind = ui_scope_kind_mode, .parent = canvas);
    ui_scope_t m2 = ui_scope(.name = str_lit("m2"), .kind = ui_scope_kind_mode, .parent = m1);
    ui_scope_t m3 = ui_scope(.name = str_lit("m3"), .kind = ui_scope_kind_mode, .parent = m2);
    ui_scope_t m4 = ui_scope(.name = str_lit("m4"), .kind = ui_scope_kind_mode, .parent = m3);
    ui_scope_t m5 = ui_scope(.name = str_lit("m5"), .kind = ui_scope_kind_mode, .parent = m4);
    ui_scope_t p_scope = ui_scope(.name = str_lit("panel"), .kind = ui_scope_kind_panel);

    ui_cmd_t c_m5 = ui_cmd(
            .name = str_lit("test.m5"), .scope = m5,
            .shortcut = make_ui_shortcut('k', ev_mods_nil));
    ui_cmd_t c_panel = ui_cmd(
            .name = str_lit("test.panel"), .scope = p_scope,
            .shortcut = make_ui_shortcut('k', ev_mods_nil));
    (void) c_m5;

    struct ui_panel *panel = ui_panel_alloc_title(make_dim(200, 140), "Panel");
    require_not_null(panel);
    ui_panel_set_scope(panel, p_scope);
    ui_panel_focus(panel);

    // 5 nested modes + global + canvas + focused panel == ui_scope_stack_cap (8).
    ui_scope_set_canvas(canvas);
    ui_scope_set_mode(m5);
    const ui_scope_t full_stack[ui_scope_stack_cap] = {
        ui_scope_global, canvas, m1, m2, m3, m4, m5, p_scope,
    };
    cmd_check_stack(test_loc_here(), full_stack, ui_scope_stack_cap);
    cmd_check_dispatch(test_loc_here(), 'k', ev_mods_nil, c_panel);

    // Rebuilding the 5-mode stack via ui_scope_push() also preserves slot 8.
    ui_scope_clear_modes();
    ui_scope_push(m1);
    ui_scope_push(m2);
    ui_scope_push(m3);
    ui_scope_push(m4);
    ui_scope_push(m5);
    cmd_check_stack(test_loc_here(), full_stack, ui_scope_stack_cap);
    cmd_check_dispatch(test_loc_here(), 'k', ev_mods_nil, c_panel);

    ui_panel_free(panel);
    ui_test_end();
}

static void t_cmd_scope_relations(void)
{
    ui_test_begin();

    ui_scope_t light = ui_scope(.name = str_lit("light"), .kind = ui_scope_kind_canvas);
    ui_scope_t editor = ui_scope(.name = str_lit("editor"), .kind = ui_scope_kind_canvas);
    ui_scope_t area = ui_scope(.name = str_lit("area"), .kind = ui_scope_kind_mode, .parent = editor);
    ui_scope_t square = ui_scope(.name = str_lit("area.square"), .kind = ui_scope_kind_mode, .parent = area);
    ui_scope_t hole = ui_scope(.name = str_lit("area.hole"), .kind = ui_scope_kind_mode, .parent = square);
    ui_scope_t ellipse = ui_scope(.name = str_lit("area.ellipse"), .kind = ui_scope_kind_mode, .parent = area);
    ui_scope_t line = ui_scope(.name = str_lit("line"), .kind = ui_scope_kind_mode, .parent = editor);
    ui_scope_t panel1 = ui_scope(.name = str_lit("panel1"), .kind = ui_scope_kind_panel);
    ui_scope_t panel2 = ui_scope(.name = str_lit("panel2"), .kind = ui_scope_kind_panel);

    cmd_check_rel(test_loc_here(), ui_scope_global, ui_scope_global, ui_cmd_conflict_same);
    cmd_check_rel(test_loc_here(), light, light, ui_cmd_conflict_same);
    cmd_check_rel(test_loc_here(), area, area, ui_cmd_conflict_same);
    cmd_check_rel(test_loc_here(), panel1, panel1, ui_cmd_conflict_same);

    cmd_check_rel(test_loc_here(), ui_scope_global, light, ui_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), ui_scope_global, area, ui_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), ui_scope_global, panel1, ui_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), editor, area, ui_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), editor, hole, ui_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), area, square, ui_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), area, hole, ui_cmd_conflict_shadow);

    cmd_check_rel(test_loc_here(), square, ellipse, ui_cmd_conflict_none);
    cmd_check_rel(test_loc_here(), area, line, ui_cmd_conflict_none);
    cmd_check_rel(test_loc_here(), hole, line, ui_cmd_conflict_none);
    cmd_check_rel(test_loc_here(), light, editor, ui_cmd_conflict_none);
    cmd_check_rel(test_loc_here(), panel1, panel2, ui_cmd_conflict_none);

    cmd_check_rel(test_loc_here(), panel1, light, ui_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), panel1, area, ui_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), panel1, hole, ui_cmd_conflict_shadow);
    cmd_check_rel(test_loc_here(), ui_scope_nil, ui_scope_global, ui_cmd_conflict_none);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// dispatch & polling
// -----------------------------------------------------------------------------

static void t_cmd_dispatch_precedence_and_fallthrough(void)
{
    ui_test_begin();

    ui_scope_t editor = ui_scope(.name = str_lit("editor"), .kind = ui_scope_kind_canvas);
    ui_scope_t area = ui_scope(.name = str_lit("area"), .kind = ui_scope_kind_mode, .parent = editor);
    ui_scope_t square = ui_scope(.name = str_lit("area.square"), .kind = ui_scope_kind_mode, .parent = area);
    ui_scope_t panel1 = ui_scope(.name = str_lit("panel1"), .kind = ui_scope_kind_panel);
    ui_scope_t panel2 = ui_scope(.name = str_lit("panel2"), .kind = ui_scope_kind_panel);

    ui_cmd_t global_l = ui_cmd(
            .name = str_lit("test.global_l"), .scope = ui_scope_global,
            .shortcut = make_ui_shortcut('l', ev_mods_nil));
    ui_cmd_t global_help = ui_cmd(
            .name = str_lit("test.global_help"), .scope = ui_scope_global,
            .shortcut = make_ui_shortcut('/', ev_mods_shift));
    ui_cmd_t global_x = ui_cmd(
            .name = str_lit("test.global_x"), .scope = ui_scope_global,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    ui_cmd_t canvas_x = ui_cmd(
            .name = str_lit("test.canvas_x"), .scope = editor,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    ui_cmd_t area_x = ui_cmd(
            .name = str_lit("test.area_x"), .scope = area,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    ui_cmd_t area_y = ui_cmd(
            .name = str_lit("test.area_y"), .scope = area,
            .shortcut = make_ui_shortcut('y', ev_mods_nil));
    ui_cmd_t square_x = ui_cmd(
            .name = str_lit("test.square_x"), .scope = square,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    ui_cmd_t panel1_x = ui_cmd(
            .name = str_lit("test.panel1_x"), .scope = panel1,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    ui_cmd_t panel2_x = ui_cmd(
            .name = str_lit("test.panel2_x"), .scope = panel2,
            .shortcut = make_ui_shortcut('x', ev_mods_nil));
    (void) panel2_x;

    // 1. Global only.
    cmd_inject_press('x', ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect_eq(ui_cmd_triggered(), global_x);
    expect(!ui_cmd_poll(canvas_x));
    expect_eq(ui_cmd_triggered(), global_x);
    expect(ui_cmd_poll(global_x));
    expect_eq(ui_cmd_triggered(), ui_cmd_nil);
    expect(!ui_cmd_poll(global_x));
    ev_consume_all_keys();

    // 2. Canvas shadows global; global command falls through.
    ui_scope_set_canvas(editor);
    cmd_inject_press('x', ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect_eq(ui_cmd_poll_scope(ui_scope_global), ui_cmd_nil);
    expect_eq(ui_cmd_poll_scope(editor), canvas_x);
    expect_eq(ui_cmd_triggered(), ui_cmd_nil);
    ev_consume_all_keys();

    cmd_check_dispatch(test_loc_here(), 'l', ev_mods_nil, global_l);

    // 3. Mode -> submode shadowing & fallthrough to parent mode and global.
    ui_scope_set_mode(area);
    cmd_check_dispatch(test_loc_here(), 'x', ev_mods_nil, area_x);

    ui_scope_set_mode(square);
    cmd_inject_press('x', ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(ui_cmd_poll(square_x));
    expect_eq(ev_next_key(nullptr)->state, ev_state_up);
    ev_consume_all_keys();

    cmd_check_dispatch(test_loc_here(), 'y', ev_mods_nil, area_y);
    cmd_check_dispatch(test_loc_here(), '/', ev_mods_shift, global_help);

    // 4. Focused panel scope shadows mode/canvas/global.
    struct ui_panel *panel = ui_panel_alloc_title(make_dim(180, 120), "Panel1");
    require_not_null(panel);
    ui_panel_set_scope(panel, panel1);
    ui_panel_focus(panel);

    cmd_check_dispatch(test_loc_here(), 'x', ev_mods_nil, panel1_x);

    // 5. Unmatched keys are left unconsumed; ev_state_up does not trigger.
    ev_inject_key('q', ev_state_down, ev_mods_nil);
    ev_inject_key('y', ev_state_down, ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(ui_cmd_poll(area_y));
    const struct ev_key *rem = ev_next_key(nullptr);
    require_not_null(rem);
    expect_eq(rem->c, (uint16_t) 'q');
    expect_null(ev_next_key(rem));
    ev_consume_all_keys();

    ev_inject_key('y', ev_state_up, ev_mods_nil);
    expect(!ui_cmd_dispatch());
    expect_eq(ui_cmd_triggered(), ui_cmd_nil);
    ev_consume_all_keys();

    ui_panel_free(panel);
    ui_test_end();
}

static void t_cmd_dispatch_repeat_and_hints(void)
{
    ui_test_begin();

    ui_cmd_t no_rep = ui_cmd(
            .name = str_lit("test.no_rep"),
            .shortcut = make_ui_shortcut('r', ev_mods_nil));
    ui_cmd_t yes_rep = ui_cmd(
            .name = str_lit("test.yes_rep"),
            .flags = ui_cmd_flag_repeat,
            .shortcut = make_ui_shortcut('t', ev_mods_nil));
    ui_cmd_t hint_cmd = ui_cmd(
            .name = str_lit("test.hint"),
            .kind = ui_cmd_hint,
            .hint = str_lit("Shift+Wheel"),
            .shortcut = make_ui_shortcut('h', ev_mods_nil));

    expect(ui_shortcut_is_nil(ui_cmd_shortcut(hint_cmd)));

    ev_inject_key('r', ev_state_repeat, ev_mods_nil);
    expect(!ui_cmd_dispatch());
    expect_not_null(ev_next_key(nullptr));
    ev_consume_all_keys();

    ev_inject_key('r', ev_state_down, ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(ui_cmd_poll(no_rep));
    ev_consume_all_keys();

    ev_inject_key('t', ev_state_repeat, ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(ui_cmd_poll(yes_rep));
    ev_consume_all_keys();

    ev_inject_key('h', ev_state_down, ev_mods_nil);
    expect(!ui_cmd_dispatch());
    ev_consume_all_keys();

    ui_test_end();
}

static void t_cmd_suppression_overlay_and_focus(void)
{
    ui_test_begin();

    ui_scope_t panel_scope = ui_scope(.name = str_lit("panel"), .kind = ui_scope_kind_panel);
    ui_cmd_t save_cmd = ui_cmd(
            .name = str_lit("test.save"), .flags = ui_cmd_flag_fixed,
            .shortcut = make_ui_shortcut('s', ev_mods_ctrl));
    ui_cmd_t toggle_cmd = ui_cmd(
            .name = str_lit("test.toggle"),
            .shortcut = make_ui_shortcut('1', ev_mods_alt));
    ui_cmd_t dup_cmd = ui_cmd(
            .name = str_lit("test.dup"), .scope = panel_scope,
            .shortcut = make_ui_shortcut('d', ev_mods_ctrl));
    ui_cmd_t f1_cmd = ui_cmd(
            .name = str_lit("test.f1"),
            .shortcut = make_ui_shortcut(ev_key_f1, ev_mods_nil));
    ui_cmd_t space_cmd = ui_cmd(
            .name = str_lit("test.space"),
            .shortcut = make_ui_shortcut(ev_key_space, ev_mods_nil));
    ui_cmd_t ret_cmd = ui_cmd(
            .name = str_lit("test.ret"),
            .shortcut = make_ui_shortcut(ev_key_return, ev_mods_nil));

    struct ui_panel *panel = ui_panel_alloc_title(make_dim(240, 160), "Focus");
    require_not_null(panel);
    ui_panel_set_scope(panel, panel_scope);

    struct ui_input in = ui_input(.value = "abc", .id = "in");
    struct ui_button btn = ui_button(.text = "Apply", .id = "btn");
    ui_layout_build(panel) {
        ui_col(.gap = ui_gap_sm) {
            ui_item(&in, .w = ui_grow(1));
            ui_item(&btn);
        }
    }
    ui_panel_render(panel, make_rect(0, 0, 240, 160));
    render_clear();

    // 1. Focused text input suppresses printable keys, '?', Backspace, Ctrl+A,
    //    while allowing F1, Alt+1, Ctrl+S.
    ui_panel_focus(panel);
    ui_focus_acquire(panel, &in);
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
        expect(!ui_cmd_dispatch());
        expect_not_null(ev_next_key(nullptr));
        ev_consume_all_keys();
    }

    cmd_check_dispatch(test_loc_here(), ev_key_f1, ev_mods_nil, f1_cmd);
    cmd_check_dispatch(test_loc_here(), 's', ev_mods_ctrl, save_cmd);
    cmd_check_dispatch(test_loc_here(), '1', ev_mods_alt, toggle_cmd);

    // 2. Focused button suppresses Space/Return, allows other shortcuts.
    ui_focus_acquire(panel, &btn);
    expect(!ui_focus_is_text_input());
    expect_eq(ui_focus_element(), &btn);

    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    expect(!ui_cmd_dispatch());
    expect_eq(ui_cmd_triggered(), ui_cmd_nil);
    expect(!ui_cmd_poll(space_cmd));
    ev_consume_all_keys();

    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect(!ui_cmd_dispatch());
    expect(!ui_cmd_poll(ret_cmd));
    ev_consume_all_keys();

    cmd_check_dispatch(test_loc_here(), 'd', ev_mods_ctrl, dup_cmd);

    // 3. Open overlay (popup menu) blocks ui_cmd_dispatch() completely.
    int dummy_owner = 0;
    ui_menu_begin(nullptr, &dummy_owner, make_pos(40, 40));
    ui_menu_cmd(dup_cmd);
    ui_menu_open();
    expect(ui_overlay_active());

    ev_inject_key(ev_key_f1, ev_state_down, ev_mods_nil);
    expect(!ui_cmd_dispatch());
    expect_not_null(ev_next_key(nullptr));
    ev_consume_all_keys();

    ui_menu_close_popup();
    ui_panel_free(panel);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// remapping & conflicts
// -----------------------------------------------------------------------------

static void t_cmd_remapping_and_conflicts(void)
{
    ui_test_begin();

    ui_cmd_t fixed_cmd = ui_cmd(
            .name = str_lit("test.fixed"), .flags = ui_cmd_flag_fixed,
            .shortcut = make_ui_shortcut('s', ev_mods_ctrl));
    ui_cmd_t hint_cmd = ui_cmd(
            .name = str_lit("test.hint"), .kind = ui_cmd_hint, .hint = str_lit("Drag"));
    ui_cmd_t light_cmd = ui_cmd(
            .name = str_lit("test.light"),
            .shortcut = make_ui_shortcut('l', ev_mods_nil));
    ui_cmd_t dup_cmd = ui_cmd(
            .name = str_lit("test.dup"),
            .shortcut = make_ui_shortcut('d', ev_mods_ctrl));

    uint32_t gen0 = ui_cmd_gen();

    // Fixed, hint, and unserializable keycodes reject bind/unbind without bumping gen.
    expect(!ui_cmd_bind(fixed_cmd, make_ui_shortcut('k', ev_mods_ctrl)));
    expect(!ui_cmd_unbind(fixed_cmd));
    expect(!ui_cmd_bind(hint_cmd, make_ui_shortcut('m', ev_mods_nil)));
    expect(!ui_cmd_unbind(hint_cmd));
    static const uint16_t bad_keys[] = { 1, 31, 127, 255, ev_key_f12 + 1 };
    for (size_t i = 0; i < array_len(bad_keys); ++i) {
        expect(!ui_cmd_bind(light_cmd, make_ui_shortcut(bad_keys[i], ev_mods_nil)));
        expect(!ui_cmd_bind(light_cmd, make_ui_shortcut(bad_keys[i], ev_mods_ctrl)));
    }
    expect_eq(ui_cmd_gen(), gen0);

    // Remap light_cmd to Ctrl+Shift+K (normalized uppercase K -> 'k').
    expect(ui_cmd_bind(light_cmd,
            make_ui_shortcut('K', ev_mods_ctrl | ev_mods_shift)));
    uint32_t gen1 = ui_cmd_gen();
    expect_gt(gen1, gen0);
    const struct ui_cmd_info *light_info = ui_cmd_info(light_cmd);
    require_not_null(light_info);
    expect(light_info->custom);
    expect(ui_shortcut_eq(light_info->shortcut,
            make_ui_shortcut('k', ev_mods_ctrl | ev_mods_shift)));

    // Old shortcut 'l' no longer triggers; new shortcut triggers.
    cmd_inject_press('l', ev_mods_nil);
    expect(!ui_cmd_dispatch());
    ev_consume_all_keys();

    cmd_inject_press('k', ev_mods_ctrl | ev_mods_shift);
    expect(ui_cmd_dispatch());
    expect(ui_cmd_poll(light_cmd));
    ev_consume_all_keys();

    // Idempotent re-bind does not bump gen.
    expect(ui_cmd_bind(light_cmd,
            make_ui_shortcut('k', ev_mods_ctrl | ev_mods_shift)));
    expect_eq(ui_cmd_gen(), gen1);

    // Unbind & reset single/all bindings.
    expect(ui_cmd_unbind(light_cmd));
    expect(ui_shortcut_is_nil(ui_cmd_shortcut(light_cmd)));
    expect(light_info->custom);
    expect_gt(ui_cmd_gen(), gen1);

    uint32_t gen_pre_reset = ui_cmd_gen();
    ui_cmd_reset_binding(light_cmd);
    expect(ui_shortcut_eq(ui_cmd_shortcut(light_cmd),
            make_ui_shortcut('l', ev_mods_nil)));
    expect(!light_info->custom);
    expect_gt(ui_cmd_gen(), gen_pre_reset);

    expect(ui_cmd_bind(light_cmd, make_ui_shortcut('k', ev_mods_nil)));
    expect(ui_cmd_unbind(dup_cmd));
    uint32_t gen_pre_all = ui_cmd_gen();
    ui_cmd_reset_all_bindings();
    expect_gt(ui_cmd_gen(), gen_pre_all);
    expect(ui_shortcut_eq(ui_cmd_shortcut(light_cmd),
            make_ui_shortcut('l', ev_mods_nil)));
    expect(ui_shortcut_eq(ui_cmd_shortcut(dup_cmd),
            make_ui_shortcut('d', ev_mods_ctrl)));

    // Conflict priority: same > shadow, skipping hints & nil, sibling modes -> none.
    ui_scope_t area = ui_scope(.name = str_lit("area"), .kind = ui_scope_kind_mode);
    ui_scope_t line = ui_scope(.name = str_lit("line"), .kind = ui_scope_kind_mode);
    ui_cmd_t c_global = ui_cmd(
            .name = str_lit("test.c_global"), .scope = ui_scope_global,
            .shortcut = make_ui_shortcut('9', ev_mods_nil));
    ui_cmd_t c_area1 = ui_cmd(
            .name = str_lit("test.c_area1"), .scope = area,
            .shortcut = make_ui_shortcut('9', ev_mods_nil));
    ui_cmd_t c_area2 = ui_cmd(
            .name = str_lit("test.c_area2"), .scope = area,
            .shortcut = make_ui_shortcut('0', ev_mods_nil));
    ui_cmd_t c_line = ui_cmd(
            .name = str_lit("test.c_line"), .scope = line,
            .shortcut = make_ui_shortcut('8', ev_mods_nil));

    ui_cmd_t other = ui_cmd_nil;
    // c_area2 checking '9' sees BOTH c_global (shadow, earlier) and c_area1 (same, later):
    // must prefer same -> c_area1!
    expect_eq(ui_cmd_check_conflict(
            c_area2, make_ui_shortcut('9', ev_mods_nil), &other),
            ui_cmd_conflict_same);
    expect_eq(other, c_area1);

    // c_line checking '8' against itself -> none; checking '9' -> shadow with c_global.
    expect_eq(ui_cmd_check_conflict(
            c_line, make_ui_shortcut('8', ev_mods_nil), &other),
            ui_cmd_conflict_none);
    expect_eq(other, ui_cmd_nil);
    expect_eq(ui_cmd_check_conflict(
            c_line, make_ui_shortcut('9', ev_mods_nil), &other),
            ui_cmd_conflict_shadow);
    expect_eq(other, c_global);

    // Bind c_area2 to '9' -> list_conflicts reports same (exclude shadows) vs same+shadow.
    expect(ui_cmd_bind(c_area2, make_ui_shortcut('9', ev_mods_nil)));
    locus_cleanup(arr_cleanup) ui_cmd_conflict_arr list = {0};
    expect_eq(ui_cmd_list_conflicts(&list, false), 1U);
    expect_eq(list.v[0].kind, ui_cmd_conflict_same);
    expect_eq(list.v[0].a, c_area1);
    expect_eq(list.v[0].b, c_area2);

    size_t with_shadows = ui_cmd_list_conflicts(&list, true);
    expect_ge(with_shadows, 3U);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// widget, menu & tooltip sync
// -----------------------------------------------------------------------------

static void t_cmd_widget_menu_tooltip_integration(void)
{
    ui_test_begin();

    ui_scope_t panel_scope = ui_scope(.name = str_lit("panel"), .kind = ui_scope_kind_panel);
    ui_cmd_t btn_cmd = ui_cmd(
            .name = str_lit("test.btn"),
            .shortcut = make_ui_shortcut('b', ev_mods_ctrl));
    ui_cmd_t cb_cmd = ui_cmd(
            .name = str_lit("test.cb"),
            .kind = ui_cmd_toggle,
            .shortcut = make_ui_shortcut('k', ev_mods_ctrl));
    ui_cmd_t menu_dup = ui_cmd(
            .name = str_lit("test.menu_dup"), .label = str_lit("Duplicate"), .icon = icon_copy,
            .scope = panel_scope, .shortcut = make_ui_shortcut('d', ev_mods_ctrl));
    ui_cmd_t menu_snap = ui_cmd(
            .name = str_lit("test.menu_snap"), .label = str_lit("Snap"), .icon = icon_snap,
            .scope = panel_scope, .kind = ui_cmd_toggle,
            .shortcut = make_ui_shortcut('g', ev_mods_nil));
    ui_cmd_t menu_fwd = ui_cmd(
            .name = str_lit("test.menu_fwd"), .label = str_lit("Forward"),
            .scope = panel_scope);
    ui_cmd_t light_cmd = ui_cmd(
            .name = str_lit("test.light"), .label = str_lit("Toggle lighting"),
            .shortcut = make_ui_shortcut('l', ev_mods_nil));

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
    render_clear();

    // Active button triggers on shortcut.
    cmd_inject_press('b', ev_mods_ctrl);
    expect(ui_cmd_dispatch());
    expect(ui_button_event(&btn));
    expect(!ui_button_event(&btn));
    ev_consume_all_keys();

    // Disabled button ignores shortcut.
    ui_widget_disable(&btn);
    cmd_inject_press('b', ev_mods_ctrl);
    expect(ui_cmd_dispatch());
    expect(!ui_button_event(&btn));
    expect(ui_cmd_poll(btn_cmd)); // Still unconsumed by disabled widget
    ev_consume_all_keys();

    // Hidden checkbox ignores shortcut; visible checkbox toggles on shortcut.
    ui_widget_hide(&cb);
    cmd_inject_press('k', ev_mods_ctrl);
    expect(ui_cmd_dispatch());
    expect(!ui_checkbox_event(&cb));
    expect(ui_cmd_poll(cb_cmd));
    ev_consume_all_keys();

    ui_widget_show(&cb);
    expect(!ui_checkbox_checked(&cb));
    cmd_inject_press('k', ev_mods_ctrl);
    expect(ui_cmd_dispatch());
    expect(ui_checkbox_event(&cb));
    expect(ui_checkbox_checked(&cb));
    ev_consume_all_keys();

    ui_panel_free(panel);

    // Menu integration: ui_menu_cmd / ui_menu_poll / ui_cmd_poll_scope.
    int menu_owner = 0;
    ui_menu_begin(nullptr, &menu_owner, make_pos(20, 40));
    ui_menu_cmd(menu_dup);
    ui_menu_cmd(menu_snap, .checked = true);
    ui_menu_cmd(menu_fwd, .text = "Forward Override");
    ui_menu_open();
    struct rect mr = ui_menu_rect(0);
    expect_gt(mr.w, 0);

    unit row0_y = mr.y + ui_st.menu.pad.h + ui_st.menu.row_h / 2;
    ev_inject_mouse(make_pos(mr.x + mr.w / 2, row0_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_consume_all_buttons();
    expect_eq((ui_cmd_t) ui_menu_poll(&menu_owner), menu_dup);
    expect_eq(ui_menu_poll(&menu_owner), 0ULL);
    ui_menu_close_popup();

    // Menu poll fallback to scoped shortcut when panel is focused.
    struct ui_panel *scoped = ui_panel_alloc_title(make_dim(180, 120), "Scoped");
    require_not_null(scoped);
    ui_panel_set_scope(scoped, panel_scope);
    ui_panel_focus(scoped);

    cmd_inject_press('g', ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect_eq(ui_cmd_poll_scope(panel_scope), menu_snap);
    expect_eq(ui_cmd_poll_scope(panel_scope), ui_cmd_nil);
    ev_consume_all_keys();
    ui_panel_free(scoped);

    // Tooltip shortcut sync: default -> remapped -> unbound.
    struct rect tip_r = make_rect(0, 0, 40, 20);
    ui_tooltip_set_cmd(tip_r, ui_str_c("Toggle lighting"), light_cmd);
    expect_str_eq(ui_tooltip_str().str, "Toggle lighting (L)");

    expect(ui_cmd_bind(light_cmd, make_ui_shortcut(ev_key_f5, ev_mods_nil)));
    ui_tooltip_set_cmd(tip_r, ui_str_c("Toggle lighting"), light_cmd);
    expect_str_eq(ui_tooltip_str().str, "Toggle lighting (F5)");

    expect(ui_cmd_unbind(light_cmd));
    ui_tooltip_set_cmd(tip_r, ui_str_c("Toggle lighting"), light_cmd);
    expect_str_eq(ui_tooltip_str().str, "Toggle lighting");

    ui_test_end();
}

static void t_cmd_active_hints(void)
{
    ui_test_begin();

    expect_eq(ui_cmd_active_hints(nullptr, 0), 0U);

    ui_scope_t editor = ui_scope(
            .name = str_lit("editor"), .label = str_lit("Editor"), .kind = ui_scope_kind_canvas);
    ui_scope_t brush = ui_scope(
            .name = str_lit("brush"), .label = str_lit("Brush"),
            .kind = ui_scope_kind_mode, .parent = editor);
    ui_scope_t brush_sub = ui_scope(
            .name = str_lit("brush.sub"), .label = str_lit("Brush Sub"),
            .kind = ui_scope_kind_mode, .parent = brush);
    ui_scope_t assets = ui_scope(
            .name = str_lit("assets"), .label = str_lit("Assets"), .kind = ui_scope_kind_panel);

    ui_cmd_t h_glob = ui_cmd(
            .name = str_lit("glob.hint"), .kind = ui_cmd_hint, .hint = str_lit("?: Help"));
    (void) ui_cmd(
            .name = str_lit("glob.act"), .shortcut = make_ui_shortcut('q', ev_mods_ctrl));
    ui_cmd_t h_ed1 = ui_cmd(
            .name = str_lit("ed.hint1"), .scope = editor,
            .kind = ui_cmd_hint, .hint = str_lit("Pan"));
    ui_cmd_t h_ed2 = ui_cmd(
            .name = str_lit("ed.hint2"), .scope = editor,
            .kind = ui_cmd_hint, .hint = str_lit("Zoom"));
    ui_cmd_t h_br = ui_cmd(
            .name = str_lit("br.hint"), .scope = brush,
            .kind = ui_cmd_hint, .hint = str_lit("Paint"));
    ui_cmd_t h_sub = ui_cmd(
            .name = str_lit("sub.hint"), .scope = brush_sub,
            .kind = ui_cmd_hint, .hint = str_lit("Sub"));
    (void) ui_cmd(
            .name = str_lit("panel.hint"), .scope = assets,
            .kind = ui_cmd_hint, .hint = str_lit("PanelHint"));

    struct ui_panel *panel = ui_panel_alloc_title(make_dim(200, 160), "Assets");
    require_not_null(panel);
    ui_panel_set_scope(panel, assets);
    ui_panel_focus(panel);

    ui_scope_set_canvas(editor);
    ui_scope_set_mode(brush_sub);

    // Panel scope hints are excluded even when focused; modes -> canvas -> global order.
    ui_cmd_t got[8] = {0};
    size_t n = ui_cmd_active_hints(got, array_len(got));
    require(expect_eq(n, 5U));
    expect_eq(got[0], h_sub);
    expect_eq(got[1], h_br);
    expect_eq(got[2], h_ed1);
    expect_eq(got[3], h_ed2);
    expect_eq(got[4], h_glob);

    // Cap truncation returns <= cap in top-down priority order.
    ui_cmd_t trunc[2] = {0};
    expect_eq(ui_cmd_active_hints(trunc, array_len(trunc)), 2U);
    expect_eq(trunc[0], h_sub);
    expect_eq(trunc[1], h_br);

    // Clearing modes leaves canvas + global hints.
    ui_scope_clear_modes();
    n = ui_cmd_active_hints(got, array_len(got));
    require(expect_eq(n, 3U));
    expect_eq(got[0], h_ed1);
    expect_eq(got[1], h_ed2);
    expect_eq(got[2], h_glob);

    ui_panel_free(panel);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case cmd_tests[] = {
    test_case(cmd_registry),
    test_case(cmd_scope_stack_and_modes),
    test_case(cmd_scope_max_depth),
    test_case(cmd_scope_relations),
    test_case(cmd_dispatch_precedence_and_fallthrough),
    test_case(cmd_dispatch_repeat_and_hints),
    test_case(cmd_suppression_overlay_and_focus),
    test_case(cmd_remapping_and_conflicts),
    test_case(cmd_widget_menu_tooltip_integration),
    test_case(cmd_active_hints),
};
