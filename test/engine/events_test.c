/* events_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void events_check_mouse_proj(
        struct test_loc loc,
        struct dim win,
        struct dim viewport,
        struct engine_scale scale,
        struct rect exp_area,
        double raw_x,
        double raw_y,
        struct pos exp_pos)
{
    test_scope_push(loc, "win=(%ld,%ld) vp=(%ld,%ld) scale=(%.1f,%.1f) raw=(%.2f,%.2f)",
            win.w, win.h, viewport.w, viewport.h, scale.x, scale.y, raw_x, raw_y);

    test_set_window(win, viewport, scale);
    struct rect area = engine_area();
    expect_eq(area.x, exp_area.x);
    expect_eq(area.y, exp_area.y);
    expect_eq(area.w, exp_area.w);
    expect_eq(area.h, exp_area.h);

    ev_inject_mouse(ev_mouse_convert(raw_x, raw_y), true);
    struct pos got = ev_mouse_pos();
    expect_eq(got.x, exp_pos.x);
    expect_eq(got.y, exp_pos.y);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_events_mods_helpers(void)
{
    expect(ev_mods_allows(ev_mods_nil, ev_mods_nil));
    expect(ev_mods_allows(ev_mods_ctrl, ev_mods_ctrl | ev_mods_shift));
    expect(!ev_mods_allows(ev_mods_ctrl | ev_mods_alt, ev_mods_ctrl));
    expect(!ev_mods_allows(ev_mods_caps_lock, ev_mods_shift));

    expect(ev_mods_has(ev_mods_ctrl | ev_mods_shift, ev_mods_ctrl));
    expect(ev_mods_has(ev_mods_ctrl | ev_mods_shift, ev_mods_ctrl | ev_mods_shift));
    expect(!ev_mods_has(ev_mods_ctrl, ev_mods_ctrl | ev_mods_shift));
    expect(ev_mods_has(ev_mods_alt, ev_mods_nil));

    expect(ev_mods_eq(ev_mods_nil, ev_mods_nil));
    expect(ev_mods_eq(ev_mods_caps_lock, ev_mods_nil));
    expect(ev_mods_eq(ev_mods_nil, ev_mods_caps_lock));
    expect(ev_mods_eq(ev_mods_ctrl | ev_mods_caps_lock, ev_mods_ctrl));
    expect(!ev_mods_eq(ev_mods_ctrl | ev_mods_shift, ev_mods_ctrl));
    expect(!ev_mods_eq(ev_mods_alt, ev_mods_ctrl));
}

static void t_events_key_queue_and_consume(void)
{
    engine_test_begin();

    expect_null(ev_next_key(nullptr));

    ev_inject_key('A', ev_state_down, ev_mods_ctrl);
    ev_inject_key('z', ev_state_repeat, ev_mods_nil);
    ev_inject_key(ev_key_escape, ev_state_up, ev_mods_shift);

    const struct ev_key *k1 = ev_next_key(nullptr);
    require_not_null(k1);
    expect_eq(k1->c, 'a');
    expect_eq(k1->state, ev_state_down);
    expect_eq(k1->mods, ev_mods_ctrl);

    const struct ev_key *k2 = ev_next_key(k1);
    require_not_null(k2);
    expect_eq(k2->c, 'z');
    expect_eq(k2->state, ev_state_repeat);
    expect_eq(k2->mods, ev_mods_nil);

    const struct ev_key *k3 = ev_next_key(k2);
    require_not_null(k3);
    expect_eq(k3->c, ev_key_escape);
    expect_eq(k3->state, ev_state_up);
    expect_eq(k3->mods, ev_mods_shift);
    expect_null(ev_next_key(k3));

    ev_consume_key(k2);

    const struct ev_key *r1 = ev_next_key(nullptr);
    require_not_null(r1);
    expect_eq(r1->c, 'a');
    const struct ev_key *r2 = ev_next_key(r1);
    require_not_null(r2);
    expect_eq(r2->c, ev_key_escape);
    expect_null(ev_next_key(r2));

    ev_consume_key(r1);
    ev_consume_key(r2);
    expect_null(ev_next_key(nullptr));

    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();
    expect_null(ev_next_key(nullptr));

    engine_test_end();
}

static void t_events_text_queue_and_consume(void)
{
    engine_test_begin();

    ev_inject_text(0);
    expect_null(ev_next_text(nullptr));

    ev_inject_text('h');
    ev_inject_text(0x00E9);
    ev_inject_text(0x1F600);

    const struct ev_text *t1 = ev_next_text(nullptr);
    require_not_null(t1);
    expect_eq(t1->codepoint, 'h');

    const struct ev_text *t2 = ev_next_text(t1);
    require_not_null(t2);
    expect_eq(t2->codepoint, 0x00E9U);

    const struct ev_text *t3 = ev_next_text(t2);
    require_not_null(t3);
    expect_eq(t3->codepoint, 0x1F600U);
    expect_null(ev_next_text(t3));

    ev_consume_text(t1);
    ev_consume_text(t3);

    const struct ev_text *rem = ev_next_text(nullptr);
    require_not_null(rem);
    expect_eq(rem->codepoint, 0x00E9U);
    expect_null(ev_next_text(rem));

    ev_consume_text(rem);
    expect_null(ev_next_text(nullptr));

    engine_test_end();
}

static void t_events_button_queue_and_state(void)
{
    engine_test_begin();

    expect_eq(ev_button_state(ev_button_left), ev_state_nil);
    expect(!ev_button_down(ev_button_left));

    ev_inject_button(ev_button_left, ev_state_down, ev_mods_shift);
    expect_eq(ev_button_state(ev_button_left), ev_state_down);
    expect(ev_button_down(ev_button_left));

    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    expect_eq(ev_button_state(ev_button_right), ev_state_up);
    expect(!ev_button_down(ev_button_right));

    const struct ev_button *b1 = ev_next_button(nullptr);
    require_not_null(b1);
    expect_eq(b1->button, ev_button_left);
    expect_eq(b1->state, ev_state_down);
    expect_eq(b1->mods, ev_mods_shift);

    const struct ev_button *b2 = ev_next_button(b1);
    require_not_null(b2);
    expect_eq(b2->button, ev_button_right);
    expect_eq(b2->state, ev_state_down);

    const struct ev_button *b3 = ev_next_button(b2);
    require_not_null(b3);
    expect_eq(b3->button, ev_button_right);
    expect_eq(b3->state, ev_state_up);
    expect_null(ev_next_button(b3));

    ev_consume_button(b1);
    // Consuming an event removes it from the queue without altering live state.
    expect(ev_button_down(ev_button_left));

    const struct ev_button *rem = ev_next_button(nullptr);
    require_not_null(rem);
    expect_eq(rem->button, ev_button_right);

    engine_test_end();
}

static void t_events_scroll_queue_and_consume(void)
{
    engine_test_begin();

    expect_eq(ev_mods(), ev_mods_nil);
    ev_inject_mods(ev_mods_ctrl);
    expect_eq(ev_mods(), ev_mods_ctrl);
    ev_inject_scroll(0.25, 3.5);
    ev_inject_mods(ev_mods_nil);
    ev_inject_scroll(-2.75, -1.25);

    const struct ev_scroll *s1 = ev_next_scroll(nullptr);
    require_not_null(s1);
    expect_near(s1->dx, 0.25, 1e-9);
    expect_near(s1->dy, 3.5, 1e-9);
    expect_eq(s1->mods, ev_mods_ctrl);

    const struct ev_scroll *s2 = ev_next_scroll(s1);
    require_not_null(s2);
    expect_near(s2->dx, -2.75, 1e-9);
    expect_near(s2->dy, -1.25, 1e-9);
    expect_eq(s2->mods, ev_mods_nil);
    expect_null(ev_next_scroll(s2));

    ev_consume_scroll(s1);
    const struct ev_scroll *rem = ev_next_scroll(nullptr);
    require_not_null(rem);
    expect_near(rem->dx, -2.75, 1e-9);
    expect_near(rem->dy, -1.25, 1e-9);

    ev_consume_scroll(rem);
    expect_null(ev_next_scroll(nullptr));

    ev_inject_key('a', ev_state_down, ev_mods_alt | ev_mods_shift);
    expect_eq(ev_mods(), ev_mods_alt | ev_mods_shift);
    ev_inject_reset();
    expect_eq(ev_mods(), ev_mods_nil);

    engine_test_end();
}

static void t_events_mouse_delta_and_in(void)
{
    engine_test_begin();

    expect_null(ev_mouse());
    expect(pos_is_nil(ev_mouse_pos()));

    ev_inject_mouse(make_pos(100, 50), true);
    struct pos p = ev_mouse_pos();
    expect_eq(p.x, 100);
    expect_eq(p.y, 50);
    expect(ev_mouse_in(make_rect(100, 50, 10, 10)));
    expect(!ev_mouse_in(make_rect(101, 50, 10, 10)));

    const struct ev_mouse *m = ev_mouse();
    require_not_null(m);
    expect_eq(m->p.x, 100);
    expect_eq(m->p.y, 50);
    expect_eq(m->d.x, 100);
    expect_eq(m->d.y, 50);

    // Repeat call within the same frame keeps cached delta.
    const struct ev_mouse *m_again = ev_mouse();
    require_not_null(m_again);
    expect_eq(m_again->d.x, 100);
    expect_eq(m_again->d.y, 50);

    // Zero-delta update yields nullptr from ev_mouse().
    ev_inject_mouse(make_pos(100, 50), true);
    expect_null(ev_mouse());

    // Non-zero move while outside window yields nullptr, while pos still tracks.
    ev_inject_mouse(make_pos(120, 75), false);
    expect_null(ev_mouse());
    p = ev_mouse_pos();
    expect_eq(p.x, 120);
    expect_eq(p.y, 75);

    // Subsequent move inside computes delta from prev (120, 75).
    ev_inject_mouse(make_pos(150, 90), true);
    m = ev_mouse();
    require_not_null(m);
    expect_eq(m->d.x, 30);
    expect_eq(m->d.y, 15);

    engine_test_end();
}

static void t_events_mouse_dpi_projection(void)
{
    engine_test_begin();

    // 1x display: win == viewport, scale == 1 -> 1:1 with floor + clamp
    const struct rect std_area = make_rect(0, 0, 1280, 800);
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(1280, 800), make_dim(1280, 800), (struct engine_scale) { 1.0f, 1.0f },
            std_area, 640.9, 400.7, make_pos(640, 400));
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(1280, 800), make_dim(1280, 800), (struct engine_scale) { 1.0f, 1.0f },
            std_area, -25.0, -10.0, make_pos(0, 0));
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(1280, 800), make_dim(1280, 800), (struct engine_scale) { 1.0f, 1.0f },
            std_area, 2000.0, 1200.0, make_pos(1280, 800));

    // 2x Wayland: logical win_dim, 2x physical viewport -> 1:1 mouse coords
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(1280, 800), make_dim(2560, 1600), (struct engine_scale) { 2.0f, 2.0f },
            std_area, 640.0, 400.0, make_pos(640, 400));

    // 2x X11: win_dim == physical viewport == 2560x1600 -> mouse coords halved
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(2560, 1600), make_dim(2560, 1600), (struct engine_scale) { 2.0f, 2.0f },
            std_area, 640.0, 400.0, make_pos(320, 200));
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(2560, 1600), make_dim(2560, 1600), (struct engine_scale) { 2.0f, 2.0f },
            std_area, 2560.0, 1600.0, make_pos(1280, 800));

    // 1.5x Wayland: logical win_dim, 1.5x physical viewport -> 1:1 mouse coords
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(1280, 800), make_dim(1920, 1200), (struct engine_scale) { 1.5f, 1.5f },
            std_area, 640.8, 400.9, make_pos(640, 400));

    // 1.5x X11: win_dim == physical viewport == 1920x1200 -> mouse coords scaled by 1/1.5
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(1920, 1200), make_dim(1920, 1200), (struct engine_scale) { 1.5f, 1.5f },
            std_area, 300.0, 150.0, make_pos(200, 100));
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(1920, 1200), make_dim(1920, 1200), (struct engine_scale) { 1.5f, 1.5f },
            std_area, 1920.0, 1200.0, make_pos(1280, 800));

    // Zero-size window edge case: must not divide by zero, returns (0, 0)
    events_check_mouse_proj(
            test_loc_here(),
            make_dim(0, 0), make_dim(0, 0), (struct engine_scale) { 1.0f, 1.0f },
            std_area, 500.0, 300.0, pos_nil());

    engine_test_end();
}

static void t_events_queue_overflow(void)
{
    engine_test_begin();
    test_stderr_clear();

    for (uint32_t i = 0; i < 260; ++i)
        ev_inject_text(0x100U + i);

    char err[512] = {0};
    size_t n = test_stderr_read(err, sizeof(err));
    expect_gt(n, 0);
    expect_not_null(strstr(err, "event queue overflow"));

    size_t count = 0;
    for (auto ev = ev_next_text(nullptr); ev; ev = ev_next_text(ev)) {
        expect_eq(ev->codepoint, 0x100U + (uint32_t) count);
        count++;
    }
    expect_eq(count, 256);

    while (true) {
        const struct ev_text *ev = ev_next_text(nullptr);
        if (!ev) break;
        ev_consume_text(ev);
    }
    expect_null(ev_next_text(nullptr));

    engine_test_end();
}

static void t_events_loop_redraw_and_wake(void)
{
    engine_test_begin();

    expect(!test_take_redraw());
    expect_eq(engine.wake.next, 0);

    engine_redraw();
    expect(test_take_redraw());
    expect(!test_take_redraw());

    // Zero deadline is a no-op; smaller positive deadline wins.
    engine_wake_at(0);
    expect_eq(engine.wake.next, 0);

    engine_wake_at(1000);
    expect_eq(engine.wake.next, 1000);

    engine_wake_at(2000);
    expect_eq(engine.wake.next, 1000);

    engine_wake_at(500);
    expect_eq(engine.wake.next, 500);

    engine_wake_at(0);
    expect_eq(engine.wake.next, 500);

    expect_eq(engine_test_take_wake(), 500);
    expect_eq(engine.wake.next, 0);

    engine_redraw();
    engine_wake_at(700);
    engine_wake_reset();
    expect(!test_take_redraw());
    expect_eq(engine.wake.next, 0);

    engine_test_end();
}

static void events_inject_click(
        enum ev_button_code btn, struct pos pos, enum ev_mods mods,
        uint8_t *down_clicks, uint8_t *up_clicks)
{
    ev_inject_mouse(pos, true);
    ev_inject_button(btn, ev_state_down, mods);
    ev_inject_button(btn, ev_state_up, mods);

    const struct ev_button *d = ev_next_button(nullptr);
    require_not_null(d);
    const struct ev_button *u = ev_next_button(d);
    require_not_null(u);
    if (down_clicks) *down_clicks = d->clicks;
    if (up_clicks) *up_clicks = u->clicks;
    ev_consume_all_buttons();
}

static void t_events_button_clicks_tracking(void)
{
    engine_test_begin();

    uint8_t dc = 0, uc = 0;

    // 1. Single, double, triple click within window and distance.
    events_inject_click(ev_button_left, make_pos(100, 100), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 1);
    expect_eq(uc, 1);

    // Distance (4, 0) -> Euclidean 4 <= 4: increments to 2 across frame boundary.
    events_clear();
    events_inject_click(ev_button_left, make_pos(104, 100), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 2);
    expect_eq(uc, 2);

    // Distance (0, -4) -> Euclidean 4 <= 4: increments to 3.
    events_inject_click(ev_button_left, make_pos(104, 96), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 3);
    expect_eq(uc, 3);

    // 2. Distance > 4 DIP resets to 1 (both (4, 1) and (5, 0)).
    events_inject_click(ev_button_left, make_pos(108, 97), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 1);
    expect_eq(uc, 1);

    events_inject_click(ev_button_left, make_pos(113, 97), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 1);
    expect_eq(uc, 1);

    // 3. Timeout > 400ms resets to 1, while <= 399ms increments.
    events.click.ts -= 350 * sys_msec;
    events_inject_click(ev_button_left, make_pos(113, 97), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 2);

    events.click.ts -= 401 * sys_msec;
    events_inject_click(ev_button_left, make_pos(113, 97), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 1);

    // 4. Button mismatch resets sequence.
    events_inject_click(ev_button_right, make_pos(113, 97), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 1);
    events_inject_click(ev_button_left, make_pos(113, 97), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 1);

    // 5. ev_inject_reset() resets click sequence.
    ev_inject_reset();
    events_inject_click(ev_button_left, make_pos(113, 97), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 1);

    // 6. Explicit click count injection on down/up.
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 3);
    ev_inject_button_clicks(ev_button_left, ev_state_up, ev_mods_nil, 3);
    const struct ev_button *b1 = ev_next_button(nullptr);
    require_not_null(b1);
    expect_eq(b1->clicks, 3);
    const struct ev_button *b2 = ev_next_button(b1);
    require_not_null(b2);
    expect_eq(b2->clicks, 3);
    ev_consume_all_buttons();

    engine_test_end();
}

static void t_events_match_and_consume_helpers(void)
{
    engine_test_begin();

    const struct rect box = make_rect(10, 20, 40, 30);
    const struct rect other = make_rect(100, 100, 20, 20);
    ev_inject_mouse(make_pos(25, 35), true);

    // Button press/release/click/dblclick + rect checks.
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);

    expect(!ev_button_press(other, ev_button_left, nullptr));
    expect(!ev_button_press(rect_nil(), ev_button_left, nullptr));
    expect(!ev_button_press(box, ev_button_right, nullptr));

    uint8_t clicks = 0;
    expect(ev_button_press(box, ev_button_left, &clicks));
    expect_eq(clicks, 1);

    expect(ev_dblclick(box, ev_button_left));
    expect(!ev_dblclick(box, ev_button_left));

    expect(!ev_click(other, ev_button_left));
    expect(ev_click(box, ev_button_left));
    expect_null(ev_next_button(nullptr));

    // ev_button_release matches regardless of rect; ev_dblclick rejects clicks == 1.
    ev_inject_reset();
    ev_inject_mouse(make_pos(25, 35), true);
    ev_inject_button(ev_button_middle, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_middle, ev_state_up, ev_mods_nil);
    expect(!ev_dblclick(box, ev_button_middle));
    expect(ev_button_press(box, ev_button_middle, &clicks));
    expect_eq(clicks, 1);
    expect(ev_button_release(ev_button_middle));
    expect_null(ev_next_button(nullptr));

    // Key press/repeat with caps_lock ignored and uppercase normalization.
    ev_inject_key('A', ev_state_down, ev_mods_ctrl | ev_mods_caps_lock);
    ev_inject_key('b', ev_state_repeat, ev_mods_shift);
    ev_inject_key('c', ev_state_up, ev_mods_nil);

    expect(!ev_key_press('a', ev_mods_nil));
    expect(!ev_key_press('b', ev_mods_shift));
    expect(ev_key_press('A', ev_mods_ctrl));
    expect(ev_key_repeat('b', ev_mods_shift | ev_mods_caps_lock));
    expect(!ev_key_repeat('c', ev_mods_nil));
    ev_consume_all_keys();
    expect_null(ev_next_key(nullptr));

    // Foreach macros + consume_all_scroll.
    ev_inject_text('x');
    ev_inject_text('y');
    size_t text_cnt = 0;
    ev_foreach_text(ev) {
        text_cnt++;
        ev_consume_text(ev);
    }
    expect_eq(text_cnt, 2U);
    expect_null(ev_next_text(nullptr));

    ev_inject_scroll(1.0, 2.0);
    ev_inject_scroll(-1.0, 0.5);
    size_t scroll_cnt = 0;
    ev_foreach_scroll(ev) scroll_cnt++;
    expect_eq(scroll_cnt, 2U);
    ev_consume_all_scroll();
    expect_null(ev_next_scroll(nullptr));

    engine_test_end();
}

static void t_events_function_keys(void)
{
    engine_test_begin();

    for (int i = 0; i < 12; ++i) {
        test_scope("f%d", i + 1);
        uint16_t exp = (uint16_t) (ev_key_f1 + i);
        expect_eq(ev_key_translate(GLFW_KEY_F1 + i), exp);

        ev_inject_key(exp, ev_state_down, ev_mods_ctrl);
        expect(ev_key_press(exp, ev_mods_ctrl));
        expect_null(ev_next_key(nullptr));

        ev_inject_key(exp, ev_state_repeat, ev_mods_shift);
        expect(!ev_key_press(exp, ev_mods_shift));
        expect(ev_key_repeat(exp, ev_mods_shift));
        expect_null(ev_next_key(nullptr));
    }

    expect_eq(ev_key_translate(GLFW_KEY_F13), ev_key_nil);

    engine_test_end();
}

static void t_events_space_and_mods_consistency(void)
{
    engine_test_begin();

    expect(!ev_space_down());

    // Press -> repeat -> frame clear keeps space down; release clears it.
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    expect(ev_space_down());
    ev_inject_key(ev_key_space, ev_state_repeat, ev_mods_nil);
    expect(ev_space_down());
    events_clear();
    expect(ev_space_down());
    ev_inject_key(ev_key_space, ev_state_up, ev_mods_nil);
    expect(!ev_space_down());

    // Non-space keys do not alter space state; ev_inject_reset() clears space state.
    ev_inject_key('a', ev_state_down, ev_mods_nil);
    expect(!ev_space_down());
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    expect(ev_space_down());
    ev_inject_reset();
    expect(!ev_space_down());

    // GLFW callback updates space state and focus loss clears held state.
    ev_key_fn(nullptr, GLFW_KEY_SPACE, 0, GLFW_PRESS, GLFW_MOD_CAPS_LOCK);
    expect(ev_space_down());
    expect_eq(ev_mods(), ev_mods_nil);
    events_focus(false);
    expect(!ev_space_down());
    expect_eq(ev_mods(), ev_mods_nil);
    ev_consume_all_keys();

    // Caps Lock is masked out of ev_mods() consistently across button, key, and mods injection.
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_ctrl | ev_mods_caps_lock);
    expect_eq(ev_mods(), ev_mods_ctrl);
    const struct ev_button *bev = ev_next_button(nullptr);
    require_not_null(bev);
    expect(ev_mods_eq(bev->mods, ev_mods_ctrl));
    ev_consume_all_buttons();

    ev_inject_key('x', ev_state_down, ev_mods_shift | ev_mods_caps_lock);
    expect_eq(ev_mods(), ev_mods_shift);
    ev_consume_all_keys();

    ev_inject_mods(ev_mods_alt | ev_mods_caps_lock);
    expect_eq(ev_mods(), ev_mods_alt);

    // Modifier-only key callback wakes redraw when ev_mods() changes even when !c.
    (void) test_take_redraw();
    ev_key_fn(nullptr, GLFW_KEY_LEFT_ALT, 0, GLFW_RELEASE, 0);
    expect_eq(ev_mods(), ev_mods_nil);
    expect(test_take_redraw());
    expect_null(ev_next_key(nullptr));

    engine_test_end();
}

static void t_events_extreme_coords_no_ub(void)
{
    engine_test_begin();

    ev_inject_mouse(make_pos(unit_min, unit_max), true);
    (void) ev_mouse();

    ev_inject_mouse(make_pos(unit_max, unit_min), true);
    const struct ev_mouse *m1 = ev_mouse();
    require_not_null(m1);
    expect_eq(m1->d.x, unit_max);
    expect_eq(m1->d.y, unit_min);

    ev_inject_mouse(make_pos(unit_min, unit_max), true);
    const struct ev_mouse *m2 = ev_mouse();
    require_not_null(m2);
    expect_eq(m2->d.x, unit_min);
    expect_eq(m2->d.y, unit_max);

    expect(ev_mouse_in(make_rect(unit_min, 0, unit_max, unit_max)));
    expect(!ev_mouse_in(make_rect(0, 0, unit_max, unit_max)));

    uint8_t dc = 0, uc = 0;
    events_inject_click(ev_button_left, make_pos(unit_min, unit_max), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 1);
    events_inject_click(ev_button_left, make_pos(unit_max, unit_min), ev_mods_nil, &dc, &uc);
    expect_eq(dc, 1);

    engine_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case events_tests[] = {
    test_case(events_mods_helpers),
    test_case(events_key_queue_and_consume),
    test_case(events_text_queue_and_consume),
    test_case(events_button_queue_and_state),
    test_case(events_scroll_queue_and_consume),
    test_case(events_mouse_delta_and_in),
    test_case(events_mouse_dpi_projection),
    test_case(events_queue_overflow),
    test_case(events_loop_redraw_and_wake),
    test_case(events_button_clicks_tracking),
    test_case(events_match_and_consume_helpers),
    test_case(events_function_keys),
    test_case(events_space_and_mods_consistency),
    test_case(events_extreme_coords_no_ub),
};
