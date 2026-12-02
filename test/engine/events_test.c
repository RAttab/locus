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

    ev_inject_scroll(0.25, 3.5);
    ev_inject_scroll(-2.75, -1.25);

    const struct ev_scroll *s1 = ev_next_scroll(nullptr);
    require_not_null(s1);
    expect_near(s1->dx, 0.25, 1e-9);
    expect_near(s1->dy, 3.5, 1e-9);

    const struct ev_scroll *s2 = ev_next_scroll(s1);
    require_not_null(s2);
    expect_near(s2->dx, -2.75, 1e-9);
    expect_near(s2->dy, -1.25, 1e-9);
    expect_null(ev_next_scroll(s2));

    ev_consume_scroll(s1);
    const struct ev_scroll *rem = ev_next_scroll(nullptr);
    require_not_null(rem);
    expect_near(rem->dx, -2.75, 1e-9);
    expect_near(rem->dy, -1.25, 1e-9);

    ev_consume_scroll(rem);
    expect_null(ev_next_scroll(nullptr));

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
};
