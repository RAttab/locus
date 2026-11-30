/* focus_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void focus_check_active(
        struct test_loc loc,
        const struct ui_panel *exp_panel,
        const void *exp_elem)
{
    test_scope_push(loc, "exp_panel=%p exp_elem=%p",
                    (const void *) exp_panel, exp_elem);
    expect_eq(ui_focus_panel(), exp_panel);
    expect_eq(ui_focus_element(), exp_elem);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void focus_standalone_and_panel_switch(void)
{
    ui_test_begin();

    int e1 = 0, e2 = 0;
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p1"));
    require_not_null(p1);

    focus_check_active(test_loc_here(), nullptr, nullptr);

    ui_focus_acquire(nullptr, &e1);
    focus_check_active(test_loc_here(), nullptr, &e1);

    // Same element moving from standalone to a panel must update ui_focus_panel().
    ui_focus_acquire(p1, &e1);
    focus_check_active(test_loc_here(), p1, &e1);
    expect_eq(p1->focus, &e1);

    ui_focus_acquire(nullptr, &e2);
    focus_check_active(test_loc_here(), nullptr, &e2);
    expect_eq(p1->focus, &e1);

    // Releasing non-active element must not clear active standalone element.
    ui_focus_release(nullptr, &e1);
    focus_check_active(test_loc_here(), nullptr, &e2);

    ui_focus_release(nullptr, &e2);
    focus_check_active(test_loc_here(), nullptr, nullptr);

    ui_panel_free(p1);
    ui_test_end();
}

static void focus_multi_panel_memory(void)
{
    ui_test_begin();

    int e1 = 0, e2 = 0;
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p1"));
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p2"));
    require_not_null(p1);
    require_not_null(p2);

    ui_focus_acquire(p1, &e1);
    ui_focus_acquire(p2, &e2);
    focus_check_active(test_loc_here(), p2, &e2);
    expect_eq(p1->focus, &e1);
    expect_eq(p2->focus, &e2);

    ui_focus_panel_acquire(p1);
    focus_check_active(test_loc_here(), p1, &e1);

    // Panel release clears live focus while preserving p1->focus memory.
    ui_focus_panel_release(p1);
    focus_check_active(test_loc_here(), nullptr, nullptr);
    expect_eq(p1->focus, &e1);

    // Releasing an unfocused panel is a no-op.
    ui_focus_panel_acquire(p2);
    ui_focus_panel_release(p1);
    focus_check_active(test_loc_here(), p2, &e2);

    ui_focus_panel_acquire(p1);
    focus_check_active(test_loc_here(), p1, &e1);

    ui_focus_release(p1, &e1);
    focus_check_active(test_loc_here(), p1, nullptr);
    expect_null(p1->focus);

    ui_panel_free(p2);
    ui_panel_free(p1);
    ui_test_end();
}

static void focus_hidden_panel(void)
{
    ui_test_begin();

    int e1 = 0, e2 = 0;
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p1"));
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p2"));
    require_not_null(p1);
    require_not_null(p2);

    ui_panel_hide(p1);
    ui_focus_acquire(p2, &e2);

    // Hidden panel remembers element without stealing live focus.
    ui_focus_acquire(p1, &e1);
    expect_eq(p1->focus, &e1);
    focus_check_active(test_loc_here(), p2, &e2);

    ui_focus_panel_acquire(p1);
    focus_check_active(test_loc_here(), p2, &e2);

    ui_panel_show(p1);
    expect(p1->visible);
    focus_check_active(test_loc_here(), p1, &e1);

    ui_panel_free(p2);
    ui_panel_free(p1);
    ui_test_end();
}

static void focus_teardown_order_uaf(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p"));
    require_not_null(p);

    struct ui_input in = ui_input_new(p, 16);
    ui_input_focus(&in);
    focus_check_active(test_loc_here(), p, &in);

    // Free panel BEFORE input: ui_input_free() must never dereference in.panel.
    ui_panel_free(p);
    focus_check_active(test_loc_here(), nullptr, nullptr);

    ui_input_free(&in);
    focus_check_active(test_loc_here(), nullptr, nullptr);

    ui_test_end();
}

static void focus_forget_and_churn(void)
{
    ui_test_begin();

    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p1"));
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p2"));
    require_not_null(p1);
    require_not_null(p2);

    struct ui_input in1 = ui_input_new(p1, 16);
    struct ui_input in2 = ui_input_new(p2, 16);

    ui_input_focus(&in1);
    ui_input_focus(&in2);
    expect_eq(p1->focus, &in1);
    focus_check_active(test_loc_here(), p2, &in2);

    // Freeing unfocused panel's input must scrub p1->focus without touching p2.
    ui_input_free(&in1);
    expect_null(p1->focus);
    focus_check_active(test_loc_here(), p2, &in2);

    // ui_focus_forget(nullptr) is a safe no-op.
    ui_focus_forget(nullptr);
    focus_check_active(test_loc_here(), p2, &in2);

    // Free p2 while active, then allocate fresh panel and ensure no stale focus.
    ui_panel_free(p2);
    focus_check_active(test_loc_here(), nullptr, nullptr);

    struct ui_panel *p3 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p3"));
    require_not_null(p3);
    expect_null(p3->focus);
    ui_panel_focus(p3);
    focus_check_active(test_loc_here(), p3, nullptr);

    ui_input_free(&in2);
    ui_panel_free(p3);
    ui_panel_free(p1);
    ui_test_end();
}

static void focus_reset_preserves_panels(void)
{
    ui_test_begin();

    int e1 = 0, e2 = 0;
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p1"));
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p2"));
    require_not_null(p1);
    require_not_null(p2);

    ui_focus_acquire(p1, &e1);
    ui_focus_acquire(p2, &e2);

    ui_focus_reset();
    focus_check_active(test_loc_here(), nullptr, nullptr);
    expect_null(p1->focus);
    expect_null(p2->focus);

    // Panels remain registered and usable after ui_focus_reset().
    ui_focus_panel_acquire(p1);
    focus_check_active(test_loc_here(), p1, nullptr);

    ui_focus_acquire(p1, &e1);
    ui_focus_forget(&e1);
    expect_null(p1->focus);
    focus_check_active(test_loc_here(), p1, nullptr);

    ui_panel_free(p2);
    ui_panel_free(p1);
    ui_test_end();
}

static void focus_unregister_middle_and_tail(void)
{
    ui_test_begin();

    int e1 = 0, e2 = 0, e3 = 0;
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p1"));
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p2"));
    struct ui_panel *p3 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p3"));
    require_not_null(p1);
    require_not_null(p2);
    require_not_null(p3);

    // Registration prepends: list is [p3, p2, p1].
    ui_focus_acquire(p1, &e1);
    ui_focus_acquire(p3, &e3);
    ui_focus_acquire(p2, &e2);
    focus_check_active(test_loc_here(), p2, &e2);

    // Unregister middle panel p2; relinking [p3 <-> p1] must stay intact.
    ui_panel_free(p2);
    focus_check_active(test_loc_here(), nullptr, nullptr);
    expect_eq(p3->link.next, p1);
    expect_eq(p1->link.prev, p3);
    expect_eq(p1->focus, &e1);
    expect_eq(p3->focus, &e3);

    ui_focus_panel_acquire(p1);
    focus_check_active(test_loc_here(), p1, &e1);
    ui_focus_forget(&e3);
    expect_null(p3->focus);

    // Unregister tail panel p1; head panel p3 must stay intact.
    ui_panel_free(p1);
    focus_check_active(test_loc_here(), nullptr, nullptr);
    expect_null(p3->link.prev);
    expect_null(p3->link.next);

    ui_focus_acquire(p3, &e3);
    focus_check_active(test_loc_here(), p3, &e3);
    ui_focus_forget(&e3);
    expect_null(p3->focus);
    focus_check_active(test_loc_here(), p3, nullptr);

    ui_panel_free(p3);
    ui_test_end();
}

static void focus_close_with_registered_panels(void)
{
    ui_test_begin();

    int e1 = 0, e2 = 0;
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p1"));
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p2"));
    require_not_null(p1);
    require_not_null(p2);

    ui_focus_acquire(p1, &e1);
    ui_focus_acquire(p2, &e2);

    // ui_focus_close() must clear links/focus on registered panels before free.
    ui_focus_close();
    focus_check_active(test_loc_here(), nullptr, nullptr);
    expect_null(p1->focus);
    expect_null(p2->focus);
    expect_null(p1->link.prev);
    expect_null(p1->link.next);
    expect_null(p2->link.prev);
    expect_null(p2->link.next);

    ui_panel_free(p1);
    ui_panel_free(p2);
    ui_focus_init();
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case focus_tests[] = {
    test_case(focus_standalone_and_panel_switch),
    test_case(focus_multi_panel_memory),
    test_case(focus_hidden_panel),
    test_case(focus_teardown_order_uaf),
    test_case(focus_forget_and_churn),
    test_case(focus_reset_preserves_panels),
    test_case(focus_unregister_middle_and_tail),
    test_case(focus_close_with_registered_panels),
};
