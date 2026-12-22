/* widget_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_widget_valid(void)
{
    ui_test_begin();

    struct ui_widget zero = {0};
    expect(!ui_widget_valid(nullptr));
    expect(!ui_widget_valid(&zero));

    struct ui_widget w = make_ui_widget(make_dim(24, 16));
    expect(ui_widget_valid(&w));

    ui_test_end();
}

static void t_widget_init(void)
{
    ui_test_begin();

    struct ui_widget w = make_ui_widget(make_dim(24, 16));
    expect(ui_widget_valid(&w));
    expect(ui_widget_is_visible(&w));
    expect(!w.disabled);
    expect(ui_widget_active(&w));
    expect_eq(w.x, 0);
    expect_eq(w.y, 0);
    expect_eq(w.w, 24);
    expect_eq(w.h, 16);
    expect_eq(w.size.w, 24);
    expect_eq(w.size.h, 16);
    expect_null(w.panel);

    ui_widget_init(&w, make_dim(12, 8));
    expect(ui_widget_valid(&w));
    expect_eq(w.size.w, 12);
    expect_eq(w.size.h, 8);
    expect_eq(w.w, 12);
    expect_eq(w.h, 8);

    ui_test_end();
}

static void t_widget_active_states(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_widget w = make_ui_widget(make_dim(10, 10));
    ui_layout_build_tree(&tree) { ui_item(&w); }
    expect(ui_widget_active(&w));

    ui_widget_hide(&w);
    expect(!ui_widget_is_visible(&w));
    expect(!ui_widget_active(&w));

    ui_widget_show(&w);
    expect(ui_widget_is_visible(&w));
    expect(ui_widget_active(&w));

    ui_widget_disable(&w);
    expect(w.disabled);
    expect(!ui_widget_active(&w));

    ui_widget_hide(&w);
    expect(!ui_widget_active(&w));
    ui_widget_show(&w);
    expect(!ui_widget_active(&w));

    ui_widget_enable(&w);
    expect(!w.disabled);
    expect(ui_widget_active(&w));

    ui_layout_tree_free(&tree);
    ui_test_end();
}

static void t_widget_hover_and_capture(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_widget w = make_ui_widget(make_dim(40, 20));
    struct ui_widget other = make_ui_widget(make_dim(40, 20));
    ui_layout_build_tree(&tree) {
        ui_item(&w);
        ui_item(&other);
    }
    w.r = make_rect(10, 10, 40, 20);
    other.r = make_rect(100, 10, 40, 20);

    const struct pos inside = make_pos(20, 15);
    const struct pos outside = make_pos(200, 200);

    for (int vis = 0; vis <= 1; ++vis) {
        for (int dis = 0; dis <= 1; ++dis) {
            for (int in = 0; in <= 1; ++in) {
                test_scope("visible=%d disabled=%d inside=%d", vis, dis, in);
                ui_widget_visible(&w, vis);
                ui_widget_disabled(&w, dis);
                ev_inject_mouse(in ? inside : outside, true);
                const bool exp = vis && !dis && in;
                expect_eq(ui_widget_hover(&w), exp);
            }
        }
    }

    // Foreign capture blocks hover on other widgets, allows captured widget.
    ui_widget_visible(&w, true);
    ui_widget_disabled(&w, false);
    ui_capture_set(&other, ev_button_left);
    expect(ui_capture_any());
    expect(ui_capture_is(&other));
    expect(!ui_capture_is(&w));
    expect_eq(ui_capture_widget(), &other);
    expect_eq(ui_capture_button(), ev_button_left);

    ev_inject_mouse(inside, true);
    expect(!ui_widget_hover(&w));

    ev_inject_mouse(make_pos(110, 15), true);
    expect(ui_widget_hover(&other));

    // Hiding or disabling releases capture automatically.
    ui_widget_hide(&other);
    expect(!ui_capture_any());

    ui_widget_show(&other);
    ui_capture_set(&other, ev_button_left);
    ui_widget_disable(&other);
    expect(!ui_capture_any());

    ui_capture_release(&w);
    ui_layout_tree_free(&tree);
    ui_test_end();
}

static void t_widget_shortcut(void)
{
    ui_test_begin();

    struct ui_shortcut nil = ui_shortcut_nil();
    expect(ui_shortcut_is_nil(nil));
    expect(!ui_shortcut_match(nil));

    struct ui_shortcut_str s = ui_shortcut_fmt(nil);
    expect_eq(s.len, 0);
    expect_str_eq(s.data, "");

    struct ui_shortcut sc_dup = make_ui_shortcut('d', ev_mods_ctrl | ev_mods_shift);
    expect(!ui_shortcut_is_nil(sc_dup));
    s = ui_shortcut_fmt(sc_dup);
    expect(str_eq(ui_shortcut_str(&s), str_lit("Ctrl+Shift+D")));

    s = ui_shortcut_fmt(make_ui_shortcut(ev_key_delete, ev_mods_nil));
    expect(str_eq(ui_shortcut_str(&s), str_lit("Del")));

    s = ui_shortcut_fmt(make_ui_shortcut(ev_key_space, ev_mods_nil));
    expect(str_eq(ui_shortcut_str(&s), str_lit("Space")));

    s = ui_shortcut_fmt(make_ui_shortcut(ev_key_escape, ev_mods_alt));
    expect(str_eq(ui_shortcut_str(&s), str_lit("Alt+Esc")));

    // Longest possible combination fits without truncation.
    s = ui_shortcut_fmt(make_ui_shortcut(
            ev_key_backspace, ev_mods_ctrl | ev_mods_alt | ev_mods_shift));
    expect(str_eq(ui_shortcut_str(&s), str_lit("Ctrl+Alt+Shift+Backspace")));

    // Matching consumes matching key press and ignores non-matching.
    ev_inject_key('d', ev_state_down, ev_mods_ctrl);
    expect(!ui_shortcut_match(sc_dup));
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    ev_inject_key('d', ev_state_down, ev_mods_ctrl | ev_mods_shift);
    expect(ui_shortcut_match(sc_dup));
    expect_null(ev_next_key(nullptr));

    // F1..F12 format & match.
    for (uint16_t i = 0; i < 12; ++i) {
        char exp[8] = {0};
        snprintf(exp, sizeof(exp), "F%u", (unsigned) (i + 1));
        struct ui_shortcut fk = make_ui_shortcut((uint16_t) (ev_key_f1 + i), ev_mods_nil);
        s = ui_shortcut_fmt(fk);
        expect_str_eq(s.data, exp);
        ev_inject_key((uint16_t) (ev_key_f1 + i), ev_state_down, ev_mods_nil);
        expect(ui_shortcut_match(fk));
        expect_null(ev_next_key(nullptr));
    }

    ui_test_end();
}

static void widget_check_sc_norm(
        struct test_loc loc,
        struct ui_shortcut in,
        uint16_t exp_key,
        enum ev_mods exp_mods)
{
    test_scope_push(loc, "in=(%u,0x%x) exp=(%u,0x%x)", in.key, in.mods, exp_key, exp_mods);
    struct ui_shortcut n = ui_shortcut_norm(in);
    expect_eq(n.key, exp_key);
    expect_eq(n.mods, exp_mods);

    // Idempotence.
    struct ui_shortcut n2 = ui_shortcut_norm(n);
    expect_eq(n2.key, n.key);
    expect_eq(n2.mods, n.mods);
    expect(ui_shortcut_eq(in, n));
    expect_eq(ui_shortcut_hash(in), ui_shortcut_hash(n));
    test_scope_pop();
}

static void widget_check_sc_parse_ok(
        struct test_loc loc,
        const char *str,
        uint16_t exp_key,
        enum ev_mods exp_mods,
        const char *exp_fmt)
{
    test_scope_push(loc, "str='%s'", str);
    struct ui_shortcut got = ui_shortcut_nil();
    bool ok = ui_shortcut_parse(make_str_cstr(str), &got);
    expect(ok);
    if (ok) {
        expect_eq(got.key, exp_key);
        expect_eq(got.mods, exp_mods);
        struct ui_shortcut_str fmt = ui_shortcut_fmt(got);
        expect_str_eq(fmt.data, exp_fmt);

        // Round-trip formatted output.
        struct ui_shortcut rt = ui_shortcut_nil();
        expect(ui_shortcut_parse(ui_shortcut_str(&fmt), &rt));
        expect(ui_shortcut_eq(got, rt));
    }
    test_scope_pop();
}

static void widget_check_sc_parse_fail(struct test_loc loc, const char *str)
{
    test_scope_push(loc, "bad='%s'", str);
    struct ui_shortcut out = make_ui_shortcut('x', ev_mods_ctrl);
    bool ok = ui_shortcut_parse(make_str_cstr(str), &out);
    expect(!ok);
    expect(ui_shortcut_is_nil(out));
    expect_eq(out.mods, ev_mods_nil);
    test_scope_pop();
}

static void t_widget_shortcut_norm_and_parse(void)
{
    ui_test_begin();

    widget_check_sc_norm(test_loc_here(), ui_shortcut_nil(), 0, ev_mods_nil);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('S', ev_mods_ctrl | ev_mods_caps_lock),
            's', ev_mods_ctrl);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('A', ev_mods_shift | (enum ev_mods) 0x80U),
            'a', ev_mods_shift);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('/', ev_mods_shift), '?', ev_mods_nil);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('?', ev_mods_shift), '?', ev_mods_nil);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('?', ev_mods_nil), '?', ev_mods_nil);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('=', ev_mods_shift), '+', ev_mods_nil);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('+', ev_mods_shift), '+', ev_mods_nil);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('1', ev_mods_shift), '1', ev_mods_shift);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('!', ev_mods_shift), '!', ev_mods_nil);
    widget_check_sc_norm(
            test_loc_here(), make_ui_shortcut('/', ev_mods_ctrl | ev_mods_shift),
            '/', ev_mods_ctrl | ev_mods_shift);

    expect(!ui_shortcut_eq(
            make_ui_shortcut('s', ev_mods_ctrl),
            make_ui_shortcut('s', ev_mods_alt)));
    expect(!ui_shortcut_eq(
            make_ui_shortcut('a', ev_mods_nil),
            make_ui_shortcut('b', ev_mods_nil)));

    // matches_ev (non-consuming) and match_repeat.
    struct ui_shortcut sc_q = make_ui_shortcut('?', ev_mods_nil);
    ev_inject_key('/', ev_state_down, ev_mods_shift | ev_mods_caps_lock);
    const struct ev_key *ev = ev_next_key(nullptr);
    require_not_null(ev);
    expect(ui_shortcut_matches_ev(sc_q, ev, false));
    expect_not_null(ev_next_key(nullptr));
    expect(ui_shortcut_match(sc_q));
    expect_null(ev_next_key(nullptr));

    struct ui_shortcut sc_rep = make_ui_shortcut(ev_key_up, ev_mods_nil);
    ev_inject_key(ev_key_up, ev_state_repeat, ev_mods_nil);
    ev = ev_next_key(nullptr);
    require_not_null(ev);
    expect(!ui_shortcut_matches_ev(sc_rep, ev, false));
    expect(ui_shortcut_matches_ev(sc_rep, ev, true));
    expect(!ui_shortcut_match(sc_rep));
    expect(ui_shortcut_match_repeat(sc_rep));
    expect_null(ev_next_key(nullptr));

    ev_inject_key(ev_key_up, ev_state_up, ev_mods_nil);
    ev = ev_next_key(nullptr);
    require_not_null(ev);
    expect(!ui_shortcut_matches_ev(sc_rep, ev, true));
    ev_inject_reset();

    // Parse valid & round-trip.
    widget_check_sc_parse_ok(test_loc_here(), "Ctrl+S", 's', ev_mods_ctrl, "Ctrl+S");
    widget_check_sc_parse_ok(test_loc_here(), "ctrl+shift+d", 'd', ev_mods_ctrl | ev_mods_shift, "Ctrl+Shift+D");
    widget_check_sc_parse_ok(test_loc_here(), "Shift+Ctrl+D", 'd', ev_mods_ctrl | ev_mods_shift, "Ctrl+Shift+D");
    widget_check_sc_parse_ok(test_loc_here(), "Alt+1", '1', ev_mods_alt, "Alt+1");
    widget_check_sc_parse_ok(test_loc_here(), "?", '?', ev_mods_nil, "?");
    widget_check_sc_parse_ok(test_loc_here(), "Shift+/", '?', ev_mods_nil, "?");
    widget_check_sc_parse_ok(test_loc_here(), "+", '+', ev_mods_nil, "+");
    widget_check_sc_parse_ok(test_loc_here(), "Ctrl++", '+', ev_mods_ctrl, "Ctrl++");
    widget_check_sc_parse_ok(test_loc_here(), "Ctrl+Shift++", '+', ev_mods_ctrl | ev_mods_shift, "Ctrl+Shift++");
    widget_check_sc_parse_ok(test_loc_here(), "Del", ev_key_delete, ev_mods_nil, "Del");
    widget_check_sc_parse_ok(test_loc_here(), "delete", ev_key_delete, ev_mods_nil, "Del");
    widget_check_sc_parse_ok(test_loc_here(), "Esc", ev_key_escape, ev_mods_nil, "Esc");
    widget_check_sc_parse_ok(test_loc_here(), "Escape", ev_key_escape, ev_mods_nil, "Esc");
    widget_check_sc_parse_ok(test_loc_here(), "Enter", ev_key_return, ev_mods_nil, "Enter");
    widget_check_sc_parse_ok(test_loc_here(), "Return", ev_key_return, ev_mods_nil, "Enter");
    widget_check_sc_parse_ok(test_loc_here(), "Space", ev_key_space, ev_mods_nil, "Space");
    widget_check_sc_parse_ok(test_loc_here(), "Tab", ev_key_tab, ev_mods_nil, "Tab");
    widget_check_sc_parse_ok(test_loc_here(), "Bksp", ev_key_backspace, ev_mods_nil, "Backspace");
    widget_check_sc_parse_ok(test_loc_here(), "Backspace", ev_key_backspace, ev_mods_nil, "Backspace");
    widget_check_sc_parse_ok(test_loc_here(), "Ins", ev_key_insert, ev_mods_nil, "Ins");
    widget_check_sc_parse_ok(test_loc_here(), "Insert", ev_key_insert, ev_mods_nil, "Ins");
    widget_check_sc_parse_ok(test_loc_here(), "Up", ev_key_up, ev_mods_nil, "Up");
    widget_check_sc_parse_ok(test_loc_here(), "Down", ev_key_down, ev_mods_nil, "Down");
    widget_check_sc_parse_ok(test_loc_here(), "Left", ev_key_left, ev_mods_nil, "Left");
    widget_check_sc_parse_ok(test_loc_here(), "Right", ev_key_right, ev_mods_nil, "Right");
    widget_check_sc_parse_ok(test_loc_here(), "Home", ev_key_home, ev_mods_nil, "Home");
    widget_check_sc_parse_ok(test_loc_here(), "End", ev_key_end, ev_mods_nil, "End");
    widget_check_sc_parse_ok(test_loc_here(), "PgUp", ev_key_page_up, ev_mods_nil, "PgUp");
    widget_check_sc_parse_ok(test_loc_here(), "page_up", ev_key_page_up, ev_mods_nil, "PgUp");
    widget_check_sc_parse_ok(test_loc_here(), "PgDn", ev_key_page_down, ev_mods_nil, "PgDn");
    widget_check_sc_parse_ok(test_loc_here(), "page_down", ev_key_page_down, ev_mods_nil, "PgDn");
    widget_check_sc_parse_ok(test_loc_here(), "f1", ev_key_f1, ev_mods_nil, "F1");
    widget_check_sc_parse_ok(test_loc_here(), "Ctrl+F12", ev_key_f12, ev_mods_ctrl, "Ctrl+F12");

    expect(ui_shortcut_key_valid(ev_key_space));
    expect(ui_shortcut_key_valid('a'));
    expect(ui_shortcut_key_valid('~'));
    expect(ui_shortcut_key_valid(ev_key_escape));
    expect(ui_shortcut_key_valid(ev_key_f12));
    expect(!ui_shortcut_key_valid(0));
    expect(!ui_shortcut_key_valid(1));
    expect(!ui_shortcut_key_valid(31));
    expect(!ui_shortcut_key_valid(127));
    expect(!ui_shortcut_key_valid(255));
    expect(!ui_shortcut_key_valid(ev_key_f12 + 1));

    expect(str_eq(ui_shortcut_key_str(ev_key_page_up), str_lit("page_up")));
    expect(str_eq(ui_shortcut_key_str(ev_key_page_down), str_lit("page_down")));
    expect(str_eq(ui_shortcut_key_str(ev_key_f1), str_lit("f1")));
    expect(str_eq(ui_shortcut_key_str('z'), str_lit("z")));
    expect(str_is_nil(ui_shortcut_key_str(127)));

    // Parse invalid strings.
    widget_check_sc_parse_fail(test_loc_here(), "");
    widget_check_sc_parse_fail(test_loc_here(), " ");
    widget_check_sc_parse_fail(test_loc_here(), "Super+S");
    widget_check_sc_parse_fail(test_loc_here(), "Meta+S");
    widget_check_sc_parse_fail(test_loc_here(), "Ctrl+");
    widget_check_sc_parse_fail(test_loc_here(), "+S");
    widget_check_sc_parse_fail(test_loc_here(), "++");
    widget_check_sc_parse_fail(test_loc_here(), "Ctrl+++");
    widget_check_sc_parse_fail(test_loc_here(), "Ctrl+Ctrl+S");
    widget_check_sc_parse_fail(test_loc_here(), "F0");
    widget_check_sc_parse_fail(test_loc_here(), "F01");
    widget_check_sc_parse_fail(test_loc_here(), "F13");
    widget_check_sc_parse_fail(test_loc_here(), "Ctrl+Bogus");

    ui_test_end();
}

static void t_widget_cmd_activation(void)
{
    ui_test_begin();

    ui_cmd_t btn_cmd = ui_cmd(
            .name = str_lit("test.btn"),
            .shortcut = make_ui_shortcut('l', ev_mods_nil));
    ui_cmd_t cb_cmd = ui_cmd(
            .name = str_lit("test.cb"), .kind = ui_cmd_toggle,
            .shortcut = make_ui_shortcut('g', ev_mods_nil));
    ui_cmd_t plain_cmd = ui_cmd(
            .name = str_lit("test.plain"),
            .shortcut = make_ui_shortcut('p', ev_mods_nil));
    ui_cmd_t other_cmd = ui_cmd(
            .name = str_lit("test.other"),
            .shortcut = make_ui_shortcut('o', ev_mods_nil));
    (void) other_cmd;

    struct ui_panel *p = ui_panel_alloc_title(make_dim(200, 140), "cmd");
    require_not_null(p);

    struct ui_button btn = ui_button(.text = "Light", .toggle = true, .cmd = btn_cmd);
    struct ui_checkbox cb = ui_checkbox(.text = "Snap", .cmd = cb_cmd);
    struct ui_button plain = ui_button(.text = "Plain");
    ui_widget_set_cmd(&plain, plain_cmd);
    expect_eq(plain.w.cmd, plain_cmd);
    expect_eq(btn.w.cmd, btn_cmd);
    expect_eq(cb.w.cmd, cb_cmd);

    ui_layout_build(p) {
        ui_item(&btn);
        ui_item(&cb);
        ui_item(&plain);
    }

    // Active widgets activate and consume when their cmd is triggered.
    ev_inject_key('l', ev_state_down, ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(ui_button_event(&btn));
    expect(ui_button_checked(&btn));
    expect_eq(ui_cmd_triggered(), ui_cmd_nil);
    ev_consume_all_keys();

    ev_inject_key('g', ev_state_down, ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(ui_checkbox_event(&cb));
    expect(ui_checkbox_checked(&cb));
    expect_eq(ui_cmd_triggered(), ui_cmd_nil);
    ev_consume_all_keys();

    ev_inject_key('p', ev_state_down, ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(ui_button_event(&plain));
    expect_eq(ui_cmd_triggered(), ui_cmd_nil);
    ev_consume_all_keys();

    // Non-matching cmd stays false and leaves triggered cmd unconsumed.
    ev_inject_key('o', ev_state_down, ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(!ui_button_event(&btn));
    expect(!ui_checkbox_event(&cb));
    expect_eq(ui_cmd_triggered(), other_cmd);
    expect(ui_cmd_poll(other_cmd));
    ev_consume_all_keys();

    // Disabled widget ignores cmd without consuming it.
    ui_widget_disable(&btn);
    ev_inject_key('l', ev_state_down, ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(!ui_button_event(&btn));
    expect_eq(ui_cmd_triggered(), btn_cmd);
    expect(ui_cmd_poll(btn_cmd));
    ev_consume_all_keys();
    ui_widget_enable(&btn);

    // Hidden widget ignores cmd without consuming it.
    ui_widget_hide(&cb);
    ev_inject_key('g', ev_state_down, ev_mods_nil);
    expect(ui_cmd_dispatch());
    expect(!ui_checkbox_event(&cb));
    expect_eq(ui_cmd_triggered(), cb_cmd);
    expect(ui_cmd_poll(cb_cmd));
    ev_consume_all_keys();

    // ui_close() / ui_init() resets cmd registry.
    ui_panel_free(p);
    ui_test_end();

    ui_test_begin();
    expect_eq(ui_cmd_count(), 0U);
    struct ui_button after = ui_button(.text = "After", .cmd = btn_cmd);
    ev_inject_key('l', ev_state_down, ev_mods_nil);
    expect(!ui_cmd_dispatch());
    expect(!ui_button_event(&after));
    ev_consume_all_keys();
    ui_button_free(&after);
    ui_test_end();
}

static void t_widget_universal_tooltip(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 140), "tips");
    require_not_null(p);

    struct ui_button b1 = ui_button(.text = "Save", .tooltip = "Save project");
    struct ui_button b2 = ui_button(.text = "Plain");
    ui_layout_build(p) {
        ui_row(.gap = 4) {
            ui_item(&b1);
            ui_item(&b2);
        }
    }

    ui_panel_render(p, make_rect(0, 0, 220, 140));
    render_clear();

    // Hovering b1 publishes its tooltip automatically during ui_panel_event.
    ev_inject_mouse(make_pos(b1.w.x + 4, b1.w.y + 4), true);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(ui_tooltip_active());
    expect_str_eq(ui_tooltip_str().str, "Save project");

    // Disabled widget does not publish tooltip.
    ui_tooltip_unset();
    ui_widget_disable(&b1);
    expect_eq(ui_panel_event(p), ui_panel_ev_nil);
    expect(!ui_tooltip_active());

    ui_panel_free(p);
    ui_test_end();
}

static void t_widget_visible(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), "w");
    require_not_null(p);

    struct ui_widget a = make_ui_widget(make_dim(10, 10));
    struct ui_widget b = make_ui_widget(make_dim(10, 10));
    struct ui_widget c = make_ui_widget(make_dim(10, 10));
    ui_node group = ui_node_nil;

    ui_layout_build(p) {
        ui_col(.handle = &group) {
            ui_item(&a);
            ui_item(&b);
            ui_item(&c);
        }
    }
    ui_panel_focus(p);

    ui_focus_acquire(p, &b);
    expect_eq(ui_focus_element(), &b);
    expect_eq(p->focus, &b);

    ui_widget_visible(&b, false);
    expect(!ui_widget_is_visible(&b));
    expect_null(ui_focus_element());
    expect_null(p->focus);

    ui_widget_visible(&b, true);
    expect(ui_widget_is_visible(&b));

    ui_focus_acquire(p, &a);
    ui_node_visible(&p->layout, group, false);
    expect(!ui_widget_is_visible(&a) && !ui_widget_is_visible(&b) && !ui_widget_is_visible(&c));
    expect_null(ui_focus_element());
    expect_null(p->focus);

    ui_node_visible(&p->layout, group, true);
    expect(ui_widget_is_visible(&a) && ui_widget_is_visible(&b) && ui_widget_is_visible(&c));

    ui_panel_free(p);
    ui_test_end();
}

static void t_widget_disabled(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), "w");
    require_not_null(p);

    struct ui_widget a = make_ui_widget(make_dim(10, 10));
    struct ui_widget b = make_ui_widget(make_dim(10, 10));
    ui_layout_build(p) {
        ui_item(&a);
        ui_item(&b);
    }
    ui_panel_focus(p);

    ui_focus_acquire(p, &b);
    expect_eq(ui_focus_element(), &b);

    ui_widget_disabled(&b, true);
    expect(b.disabled);
    expect_null(ui_focus_element());
    expect_null(p->focus);

    ui_widget_disabled(&b, false);
    expect(!b.disabled);

    ui_panel_free(p);
    ui_test_end();
}

static void t_widget_set(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), "lbl");
    require_not_null(p);

    struct ui_label lbl = ui_label(.str = ui_str_v(8));
    ui_layout_build(p) { ui_item(&lbl); }
    ui_widget_disable(&lbl);
    expect(lbl.w.disabled);

    strbuf_set_cstr(ui_set(&lbl), "ready");
    expect(!lbl.w.disabled);
    expect_str_eq(strbuf_cstr(&lbl.str.buf), "ready");

    ui_panel_free(p);
    ui_test_end();
}

static void widget_check_balanced_layers(struct test_loc loc)
{
    test_scope_push(loc, "balanced render layers");
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    test_scope_pop();
}

static void t_widget_render_focus_direct(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_widget w = make_ui_widget(make_dim(32, 16));
    ui_layout_build_tree(&tree) { ui_item(&w); }
    w.r = make_rect(10, 10, 32, 16);

    ui_widget_render_focus(0, &w, ui_radius_ctrl);
    widget_check_balanced_layers(test_loc_here());

    ui_focus_acquire(nullptr, &w);
    expect_eq(ui_focus_element(), &w);
    render_layer layer = render_layer_push(1);
    ui_widget_render_focus(layer, &w, ui_radius_ctrl);
    render_layer_pop();
    widget_check_balanced_layers(test_loc_here());

    w.disabled = true;
    expect(!ui_widget_active(&w));
    ui_widget_render_focus(0, &w, ui_radius_ctrl);
    widget_check_balanced_layers(test_loc_here());
    w.disabled = false;

    ui_widget_hide(&w);
    expect_null(ui_focus_element());
    expect(!ui_widget_active(&w));
    ui_widget_render_focus(0, &w, ui_radius_ctrl);
    widget_check_balanced_layers(test_loc_here());

    render_clear();
    ui_layout_tree_free(&tree);
    ui_test_end();
}

enum widget_render_state : uint8_t
{
    widget_state_unfocused = 0,
    widget_state_focused,
    widget_state_hidden,
    widget_state_disabled,
    widget_state_len,
};

static void widget_apply_state(
        struct ui_panel *p, void *elem, enum widget_render_state state)
{
    ui_widget_show(elem);
    ui_widget_enable(elem);
    ui_focus_clear(elem);

    switch (state)
    {
    case widget_state_unfocused: { break; }
    case widget_state_focused: { ui_focus_acquire(p, elem); break; }
    case widget_state_hidden: {
        ui_focus_acquire(p, elem);
        ui_widget_hide(elem);
        break;
    }
    case widget_state_disabled: {
        ui_focus_acquire(p, elem);
        ui_widget_disable(elem);
        break;
    }
    default: { assert(false); }
    }
}

static void t_widget_render_all_focusable(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(320, 320), "focus");
    require_not_null(p);

    struct ui_button btn = ui_button(.text = "save");
    struct ui_input in = ui_input();
    struct ui_link link = ui_link(.text = "docs");
    struct ui_list list = ui_list();
    struct ui_tabs tabs = ui_tabs(.closable = true);
    struct ui_tree tree = ui_tree();

    ui_input_set(&in, "abc");
    strbuf_set_cstr(ui_list_add(&list, 1), "row1");
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab1");
    ui_tabs_select(&tabs, 1);
    ui_tree_node root_node = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 1), "root");
    strbuf_set_cstr(ui_tree_add(&tree, root_node, 2), "leaf");
    (void) ui_tree_select(&tree, 2);

    ui_layout_build(p) {
        ui_item(&btn);
        ui_item(&in, .w = ui_grow(1));
        ui_item(&link);
        ui_item(&list, .w = ui_grow(1), .h = ui_px(48));
        ui_item(&tabs);
        ui_item(&tree, .w = ui_grow(1), .h = ui_px(48));
    }

    void *elems[] = { &btn, &in, &link, &list, &tabs, &tree };
    ui_panel_focus(p);

    for (enum widget_render_state st = 0; st < widget_state_len; ++st) {
        for (size_t i = 0; i < array_len(elems); ++i) {
            test_scope("state=%u elem=%zu", st, i);

            for (size_t j = 0; j < array_len(elems); ++j)
                widget_apply_state(p, elems[j], j == i ? st : widget_state_unfocused);

            ui_panel_render(p, make_rect(0, 0, 320, 320));
            widget_check_balanced_layers(test_loc_here());
            render_clear();
        }
    }

    ui_panel_free(p);
    ui_test_end();
}

static void t_widget_deactivate_and_str_resolve(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(320, 320), "deact");
    require_not_null(p);

    static const struct ui_dropdown_item dd_items[] = {
        { .id = 1, .text = "One" },
        { .id = 2, .text = "Two" },
    };

    struct ui_button btn = ui_button(.text = "Btn");
    struct ui_list list = ui_list();
    strbuf_set_cstr(ui_list_add(&list, 1), "row");
    struct ui_slider sl = ui_slider(.value = 10.0, .min = 0.0, .max = 50.0);
    struct ui_color col = ui_color(.value = make_rgba(0x40, 0x80, 0xC0, 0xFF), .show_hex = true);
    struct ui_dropdown dd = ui_dropdown(.items = dd_items, .len = array_len(dd_items));

    ui_node blk = ui_node_nil;
    ui_layout_build(p) {
        ui_col(.handle = &blk) {
            ui_item(&btn);
            ui_item(&list, .w = ui_grow(1), .h = ui_px(60));
            ui_item(&sl, .w = ui_grow(1));
            ui_item(&col);
            ui_item(&dd);
        }
    }
    ui_panel_render(p, make_rect(0, 0, 320, 320));
    render_clear();

    // 1. ui_panel_hide releases capture on child button.
    ui_capture_set(&btn.w, ev_button_left);
    ui_panel_hide(p);
    expect(!ui_capture_any());
    ui_panel_show(p);

    // 2. ui_node_visible(..., false) deactivates list.scroll drag & capture.
    list.scroll.drag.axis = ui_scroll_vert;
    ui_capture_set(&list.scroll.w, ev_button_left);
    ui_focus_acquire(p, &list.scroll.w);
    ui_node_visible(&p->layout, blk, false);
    expect_eq(list.scroll.drag.axis, ui_scroll_none);
    expect(!ui_capture_any());
    expect_null(ui_focus_element());
    ui_node_visible(&p->layout, blk, true);

    // 3. ui_node_visible(..., false) cancels slider inline edit & capture/focus.
    struct pos sl_mid = make_pos(sl.w.x + sl.w.w / 2, sl.w.y + sl.w.h / 2);
    ev_inject_mouse(sl_mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    (void) ui_slider_event(&sl);
    expect(sl.editing);
    expect_eq(ui_focus_element(), &sl.edit.w);
    ui_capture_set(&sl.edit.w, ev_button_left);
    ui_node_visible(&p->layout, blk, false);
    expect(!sl.editing);
    expect(!ui_capture_any());
    expect_null(ui_focus_element());
    ui_node_visible(&p->layout, blk, true);

    // 4. ui_node_visible(..., false) closes color popover & releases hex capture/focus.
    struct pos sw_mid = make_pos(col.w.x + ui_st.color.swatch_sz / 2, col.w.y + col.w.h / 2);
    ev_inject_mouse(sw_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_color_event(&col);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_color_event(&col);
    expect(ui_color_is_open(&col));
    ui_capture_set(&col.hex.w, ev_button_left);
    ui_focus_acquire(p, &col.hex.w);
    ui_node_visible(&p->layout, blk, false);
    expect(!ui_color_is_open(&col));
    expect(!ui_capture_any());
    expect_null(ui_focus_element());
    ui_node_visible(&p->layout, blk, true);

    // 5. ui_widget_disable closes open dropdown menu.
    struct pos dd_mid = make_pos(dd.w.x + dd.w.w / 2, dd.w.y + dd.w.h / 2);
    ev_inject_mouse(dd_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_dropdown_event(&dd);
    expect(ui_menu_is_open(&dd));
    ui_widget_disable(&dd);
    expect(!ui_menu_is_open(&dd));
    ev_inject_reset();

    // 6. ui_str_resolve preserves owned ui_str buffers when fallback .text is also given.
    struct ui_label lbl = ui_label(.str = ui_str_buf_new(16), .text = "fallback");
    struct ui_button b_own = ui_button(.str = ui_str_buf_new(16), .text = "fallback");
    struct ui_checkbox cb_own = ui_checkbox(.str = ui_str_buf_new(16), .text = "fallback");
    struct ui_link lnk_own = ui_link(.str = ui_str_buf_new(16), .text = "fallback");
    struct ui_section sec_own = ui_section_w(.str = ui_str_buf_new(16), .text = "fallback");
    expect(lbl.str.owned && b_own.str.owned && cb_own.str.owned &&
           lnk_own.str.owned && sec_own.str.owned);
    ui_section_free(&sec_own);
    ui_link_free(&lnk_own);
    ui_checkbox_free(&cb_own);
    ui_button_free(&b_own);
    ui_label_free(&lbl);

    ui_panel_free(p);
    ui_test_end();
}


static void t_widget_scroll_clipped_hit_reject(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(180, 100), "clip");
    require_not_null(p);

    struct ui_scroll sc = ui_scroll_new(ui_scroll_vert);
    struct ui_button b0 = ui_button(.text = "Top");
    struct ui_button b1 = ui_button(.text = "Mid");
    struct ui_button b2 = ui_button(.text = "Low");
    struct ui_button b3 = ui_button(.text = "Bot");
    ui_layout_build(p) {
        ui_col(.gap = 4, .h = ui_grow(1), .scroll = &sc) {
            ui_item(&b0, .w = ui_grow(1));
            ui_item(&b1, .w = ui_grow(1));
            ui_item(&b2, .w = ui_grow(1));
            ui_item(&b3, .w = ui_grow(1));
        }
    }

    ui_panel_render(p, make_rect(0, 0, 180, 100));
    render_clear();

    // Scroll down so b0 is completely above the scroll viewport.
    ui_scroll_to(&sc, 0, 48);
    ui_panel_render(p, make_rect(0, 0, 180, 100));
    render_clear();

    struct rect vis0 = ui_widget_visible_rect(&b0.w);
    expect_eq(vis0.h, 0);

    // Clicking inside b0's raw (unclipped) rect must NOT hover or activate b0.
    struct pos raw_mid = make_pos(b0.w.x + b0.w.w / 2, b0.w.y + b0.w.h / 2);
    ev_inject_mouse(raw_mid, true);
    expect(!ui_widget_hover(&b0));
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_button_event(&b0));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_button_event(&b0));
    expect(!ui_capture_any());
    ev_inject_reset();

    // Clicking inside a visible button's visible rect activates it normally.
    struct rect vis2 = ui_widget_visible_rect(&b2.w);
    require(expect_gt(vis2.w, 0));
    require(expect_gt(vis2.h, 0));
    struct pos vis_mid = make_pos(vis2.x + vis2.w / 2, vis2.y + vis2.h / 2);
    ev_inject_mouse(vis_mid, true);
    expect(ui_widget_hover(&b2));
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_button_event(&b2));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(ui_button_event(&b2));

    ui_panel_free(p);
    ui_test_end();
}

static size_t widget_count_bright_pixels(const struct image *img, struct rect r)
{
    size_t count = 0;
    unit x0 = locus_max(r.x, (unit) 0);
    unit y0 = locus_max(r.y, (unit) 0);
    unit x1 = locus_min(r.x + r.w, (unit) img->w);
    unit y1 = locus_min(r.y + r.h, (unit) img->h);
    for (unit y = y0; y < y1; ++y) {
        for (unit x = x0; x < x1; ++x) {
            struct rgba p = img->px[(size_t) y * img->w + (size_t) x];
            if (p.r > 20 || p.g > 20 || p.b > 20) count++;
        }
    }
    return count;
}

static bool widget_render_clipped_to_target(
        struct render_target *rt, struct font_spec font, struct rect box, struct str s,
        struct image *out)
{
    render_target_begin(rt, rgba_black());
    render_layer layer = render_layer_push(1);
    ui_widget_render_text_clipped(layer, font, box, s, rgba_white());
    render_layer_pop();
    render_target_end();
    *out = render_target_read(rt);
    return !image_is_nil(*out);
}

static void t_widget_render_text_clipped(void)
{
    ui_test_begin();

    // Shared bare button style has transparent bg/border on idle, hover, pressed, disabled.
    expect(rgba_is_nil(ui_st.button.bare.idle.bg));
    expect(rgba_is_nil(ui_st.button.bare.idle.border));
    expect(rgba_is_nil(ui_st.button.bare.hover.bg));
    expect(rgba_is_nil(ui_st.button.bare.hover.border));
    expect(rgba_is_nil(ui_st.button.bare.pressed.bg));
    expect(rgba_is_nil(ui_st.button.bare.pressed.border));
    expect(rgba_is_nil(ui_st.button.bare.disabled.bg));
    expect(rgba_is_nil(ui_st.button.bare.disabled.border));

    struct font_spec font = ui_st.font.base;
    struct rgba fg = ui_st.fg.base;

    render_layer layer = render_layer_push(1);

    // Fitting text, ASCII overflow, UTF-8 multibyte overflow, embedded newline, tiny boxes,
    // and >256-byte heap fallback.
    ui_widget_render_text_clipped(layer, font, make_rect(0, 0, 200, 24), str_lit("Short"), fg);
    ui_widget_render_text_clipped(layer, font, make_rect(0, 24, 48, 20),
            str_lit("Long ASCII label that overflows"), fg);
    ui_widget_render_text_clipped(layer, font, make_rect(0, 48, 48, 20),
            str_lit("\xc3\x89" "clair \xe2\x80\x94 Caf\xc3\xa9 \xc2\xb7 \xce\xb1\xce\xb2\xce\xb3\xce\xb4"), fg);
    ui_widget_render_text_clipped(layer, font, make_rect(0, 72, 2, 20), str_lit("Tiny"), fg);
    ui_widget_render_text_clipped(layer, font, make_rect(0, 96, 1, 1), str_lit("Tiny"), fg);
    ui_widget_render_text_clipped(layer, font, make_rect(0, 112, 80, 20),
            str_lit("Line1\nVery long second line overflowing"), fg);
    ui_widget_render_text_clipped(layer, font, make_rect(0, 136, 120, 20),
            str_lit("Hi\nLine2"), fg);

    char long_buf[320];
    memset(long_buf, 'w', sizeof(long_buf));
    struct str long_s = make_str(long_buf, sizeof(long_buf));
    ui_widget_render_text_clipped(layer, font, make_rect(0, 160, 48, 20), long_s, fg);
    ui_widget_render_text_clipped(layer, font, make_rect(0, 184, 1800, 20), long_s, fg);

    render_layer_pop();
    ui_test_check_render_flush(test_loc_here());
    ui_test_end();

    // Headless GL pixel verification:
    // 1) Truncation growth stops at '\n' (never leaks second line below box).
    // 2) Multi-line text that fits horizontally still clips vertically via draw_dim.h > box.h.
    // 3) Box narrower than ellipsis clips horizontally via draw_dim.w > box.w.
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(200, 80),
        .no_msaa = true,
    })));
    ui_init();

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(200, 80),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    struct font_spec gl_font = ui_st.font.base;
    unit lh = font_metrics(gl_font).line_h;
    struct rect box_nl = make_rect(10, 10, 80, lh + 4);
    struct rect below_nl = make_rect(0, box_nl.y + box_nl.h + 2, 200, 80 - (box_nl.y + box_nl.h + 2));

    // Case 1: Overflowing multiline string -> stops at '\n' and draws "Alpha..." on line 1 only.
    locus_cleanup(image_free) struct image img_nl = {0};
    require(widget_render_clipped_to_target(
            rt, gl_font, box_nl, str_lit("Alpha\nMMMMMMMMMMMMMMMMMMMM"), &img_nl));
    expect_gt(widget_count_bright_pixels(&img_nl, box_nl), 0U);
    expect_eq(widget_count_bright_pixels(&img_nl, below_nl), 0U);

    // Case 2: Narrow multiline string fitting box_nl.w -> draw_dim.h > box_nl.h clips line 2!
    locus_cleanup(image_free) struct image img_ml = {0};
    require(widget_render_clipped_to_target(
            rt, gl_font, box_nl, str_lit("Hi\nMMMM"), &img_ml));
    expect_gt(widget_count_bright_pixels(&img_ml, box_nl), 0U);
    expect_eq(widget_count_bright_pixels(&img_ml, below_nl), 0U);

    // Case 3: Tiny box narrower than ellipsis clips horizontally to box.
    struct rect box_tiny = make_rect(10, 10, 4, lh + 4);
    struct rect right_tiny = make_rect(box_tiny.x + box_tiny.w + 1, 0, 180, 80);
    locus_cleanup(image_free) struct image img_tiny = {0};
    require(widget_render_clipped_to_target(
            rt, gl_font, box_tiny, str_lit("Overflow"), &img_tiny));
    expect_eq(widget_count_bright_pixels(&img_tiny, right_tiny), 0U);

    render_target_free(rt);
    ui_close();
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case widget_tests[] = {
    test_case(widget_valid),
    test_case(widget_init),
    test_case(widget_active_states),
    test_case(widget_hover_and_capture),
    test_case(widget_shortcut),
    test_case(widget_shortcut_norm_and_parse),
    test_case(widget_cmd_activation),
    test_case(widget_universal_tooltip),
    test_case(widget_visible),
    test_case(widget_disabled),
    test_case(widget_set),
    test_case(widget_render_focus_direct),
    test_case(widget_render_all_focusable),
    test_case(widget_deactivate_and_str_resolve),
    test_case(widget_scroll_clipped_hit_reject),
    test_case(widget_render_text_clipped),
};
