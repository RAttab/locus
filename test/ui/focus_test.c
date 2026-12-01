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

static void focus_check_cycle(
        struct test_loc loc,
        struct ui_panel *p,
        bool reverse,
        bool exp_ok,
        const struct ui_panel *exp_panel,
        const void *exp_elem)
{
    test_scope_push(loc, "reverse=%d exp_ok=%d exp_panel=%p exp_elem=%p",
                    reverse, exp_ok, (const void *) exp_panel, exp_elem);
    expect_eq(ui_focus_cycle(p, reverse), exp_ok);
    expect_eq(ui_focus_panel(), exp_panel);
    expect_eq(ui_focus_element(), exp_elem);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void focus_widget_magic_and_valid(void)
{
    ui_test_begin();

    struct ui_widget zero = {0};
    expect(!ui_widget_valid(nullptr));
    expect(!ui_widget_valid(&zero));

    struct ui_widget w = make_ui_widget(make_dim(10, 10));
    expect(ui_widget_valid(&w));
    expect(w.visible);
    expect(!w.disabled);

    struct ui_input in = ui_input_new(nullptr, 8);
    struct ui_button btn = ui_button_new(ui_str_c("ok"));
    struct ui_link link = ui_link_new(ui_str_c("ref"));
    struct ui_list list = ui_list_new(make_dim(80, 40), 8);
    struct ui_tabs tabs = ui_tabs_new(8, false);
    struct ui_tree tree = ui_tree_new(make_dim(80, 40), 8);

    expect(ui_widget_valid(&in.w));
    expect(ui_widget_valid(&btn.w));
    expect(ui_widget_valid(&link.w));
    expect(ui_widget_valid(&list.w));
    expect(ui_widget_valid(&tabs.w));
    expect(ui_widget_valid(&tree.w));

    ui_input_free(&in);
    ui_button_free(&btn);
    ui_link_free(&link);
    ui_list_free(&list);
    ui_tabs_free(&tabs);
    ui_tree_free(&tree);

    expect(!ui_widget_valid(&in.w));
    expect(!ui_widget_valid(&btn.w));
    expect(!ui_widget_valid(&link.w));
    expect(!ui_widget_valid(&list.w));
    expect(!ui_widget_valid(&tabs.w));
    expect(!ui_widget_valid(&tree.w));

    // Double free on zeroed widgets must remain safe.
    ui_input_free(&in);
    ui_button_free(&btn);
    ui_link_free(&link);
    ui_list_free(&list);
    ui_tabs_free(&tabs);
    ui_tree_free(&tree);

    ui_test_end();
}

static void focus_standalone_and_panel_switch(void)
{
    ui_test_begin();

    struct ui_widget e1 = make_ui_widget(make_dim(10, 10));
    struct ui_widget e2 = make_ui_widget(make_dim(10, 10));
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

    struct ui_widget e1 = make_ui_widget(make_dim(10, 10));
    struct ui_widget e2 = make_ui_widget(make_dim(10, 10));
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

    struct ui_widget e1 = make_ui_widget(make_dim(10, 10));
    struct ui_widget e2 = make_ui_widget(make_dim(10, 10));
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
    expect(p1->w.visible);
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
    struct ui_button btn = ui_button_new(ui_str_c("ok"));
    ui_focus_register(p, &in.w);
    ui_focus_register(p, &btn.w);
    ui_input_focus(&in);
    focus_check_active(test_loc_here(), p, &in.w);

    // Free panel BEFORE registered children: child *_free() must never UAF p.
    ui_panel_free(p);
    focus_check_active(test_loc_here(), nullptr, nullptr);
    expect(!in.w.focus.registered);
    expect(!btn.w.focus.registered);
    expect_null(in.w.panel);
    expect_null(btn.w.panel);

    ui_button_free(&btn);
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
    expect_eq(p1->focus, &in1.w);
    focus_check_active(test_loc_here(), p2, &in2.w);

    // Freeing unfocused panel's input must scrub p1->focus without touching p2.
    ui_input_free(&in1);
    expect_null(p1->focus);
    focus_check_active(test_loc_here(), p2, &in2.w);

    // ui_focus_forget(nullptr) is a safe no-op.
    ui_focus_forget(nullptr);
    focus_check_active(test_loc_here(), p2, &in2.w);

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

    struct ui_widget e1 = make_ui_widget(make_dim(10, 10));
    struct ui_widget e2 = make_ui_widget(make_dim(10, 10));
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

    struct ui_widget e1 = make_ui_widget(make_dim(10, 10));
    struct ui_widget e2 = make_ui_widget(make_dim(10, 10));
    struct ui_widget e3 = make_ui_widget(make_dim(10, 10));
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

    struct ui_widget e1 = make_ui_widget(make_dim(10, 10));
    struct ui_widget e2 = make_ui_widget(make_dim(10, 10));
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p1"));
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), ui_str_c("p2"));
    require_not_null(p1);
    require_not_null(p2);

    ui_focus_register(p1, &e1);
    ui_focus_register(p2, &e2);
    ui_focus_acquire(p1, &e1);
    ui_focus_acquire(p2, &e2);

    // ui_focus_close() must clear links/focus/widgets on registered panels before free.
    ui_focus_close();
    focus_check_active(test_loc_here(), nullptr, nullptr);
    expect_null(p1->focus);
    expect_null(p2->focus);
    expect_null(p1->widgets.head);
    expect_null(p1->widgets.tail);
    expect(!e1.focus.registered);
    expect(!e2.focus.registered);
    expect_null(e1.panel);
    expect_null(e2.panel);
    expect_null(p1->link.prev);
    expect_null(p1->link.next);
    expect_null(p2->link.prev);
    expect_null(p2->link.next);

    ui_panel_free(p1);
    ui_panel_free(p2);
    ui_focus_init();
    ui_test_end();
}

static void focus_cycle_empty_single(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(160, 160), ui_str_c("form"));
    require_not_null(p);

    // Empty panel returns false.
    ui_panel_focus(p);
    focus_check_cycle(test_loc_here(), p, false, false, p, nullptr);
    focus_check_cycle(test_loc_here(), p, true, false, p, nullptr);

    // Single widget wraps to itself in both directions.
    struct ui_input in1 = ui_input_new(p, 8);
    ui_focus_register(p, &in1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &in1.w);

    ui_input_free(&in1);
    ui_panel_free(p);
    ui_test_end();
}

static void focus_cycle_wrap(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(160, 160), ui_str_c("form"));
    require_not_null(p);

    struct ui_input in1 = ui_input_new(p, 8);
    struct ui_button btn1 = ui_button_new(ui_str_c("mid"));
    struct ui_input in2 = ui_input_new(p, 8);

    // Register mixed input + button widgets in order: [in1, btn1, in2].
    ui_focus_register(p, &in1.w);
    ui_focus_register(p, &btn1.w);
    ui_focus_register(p, &in2.w);
    expect_eq(p->widgets.head, &in1.w);
    expect_eq(p->widgets.tail, &in2.w);

    ui_panel_focus(p);
    ui_focus_acquire(p, &in1.w);

    // Forward & wrap: in1 -> btn1 -> in2 -> in1.
    focus_check_cycle(test_loc_here(), p, false, true, p, &btn1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in2.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);

    // Reverse & wrap: in1 -> in2 -> btn1 -> in1.
    focus_check_cycle(test_loc_here(), p, true, true, p, &in2.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &btn1.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &in1.w);

    // Panel-focused with no element focused: Tab -> first visible, Shift+Tab -> last visible.
    ui_focus_release(p, &in1.w);
    focus_check_active(test_loc_here(), p, nullptr);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);

    ui_focus_release(p, &in1.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &in2.w);

    ui_input_free(&in2);
    ui_button_free(&btn1);
    ui_input_free(&in1);
    ui_panel_free(p);
    ui_test_end();
}

static void focus_cycle_hidden_widgets(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(160, 160), ui_str_c("form"));
    require_not_null(p);

    struct ui_input in1 = ui_input_new(p, 8);
    struct ui_button btn1 = ui_button_new(ui_str_c("mid"));
    struct ui_input in2 = ui_input_new(p, 8);

    ui_focus_register(p, &in1.w);
    ui_focus_register(p, &btn1.w);
    ui_focus_register(p, &in2.w);
    ui_focus_acquire(p, &in2.w);

    // Collapsible !visible skipping: hide middle widget btn1.
    ui_widget_hide(&btn1.w);
    expect(!btn1.w.visible);
    focus_check_cycle(test_loc_here(), p, true, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in2.w);

    // Attempting ui_focus_acquire on !visible widget is ignored.
    ui_focus_acquire(p, &btn1.w);
    focus_check_active(test_loc_here(), p, &in2.w);
    expect_eq(p->focus, &in2.w);

    // Hiding currently focused widget clears active focus and p->focus.
    ui_widget_hide(&in2.w);
    focus_check_active(test_loc_here(), p, nullptr);
    expect_null(p->focus);

    // Only in1 is visible now: Tab selects in1 and keeps it on cycle.
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);

    // Hide all registered widgets -> cycle returns false.
    ui_widget_hide(&in1.w);
    focus_check_active(test_loc_here(), p, nullptr);
    focus_check_cycle(test_loc_here(), p, false, false, p, nullptr);
    focus_check_cycle(test_loc_here(), p, true, false, p, nullptr);

    // Re-show btn1 and verify it re-enters Tab cycle.
    ui_widget_show(&btn1.w);
    expect(btn1.w.visible);
    focus_check_cycle(test_loc_here(), p, false, true, p, &btn1.w);

    ui_input_free(&in2);
    ui_button_free(&btn1);
    ui_input_free(&in1);
    ui_panel_free(p);
    ui_test_end();
}

static void focus_cycle_hidden_panel(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(160, 160), ui_str_c("form"));
    require_not_null(p);

    struct ui_button btn1 = ui_button_new(ui_str_c("mid"));
    ui_focus_register(p, &btn1.w);
    ui_focus_acquire(p, &btn1.w);
    focus_check_active(test_loc_here(), p, &btn1.w);

    // Hidden panel refuses cycle; panel_show restores visible p->focus.
    ui_panel_hide(p);
    focus_check_cycle(test_loc_here(), p, false, false, nullptr, nullptr);
    ui_panel_show(p);
    focus_check_active(test_loc_here(), p, &btn1.w);

    // If p->focus became hidden while panel was hidden, panel_acquire clears it.
    ui_panel_hide(p);
    btn1.w.visible = false;
    ui_panel_show(p);
    focus_check_active(test_loc_here(), p, nullptr);
    expect_null(p->focus);

    ui_button_free(&btn1);
    ui_panel_free(p);
    ui_test_end();
}

static void focus_widget_unregister_positions(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(160, 160), ui_str_c("list"));
    require_not_null(p);

    struct ui_widget w1 = make_ui_widget(make_dim(10, 10));
    struct ui_widget w2 = make_ui_widget(make_dim(10, 10));
    struct ui_widget w3 = make_ui_widget(make_dim(10, 10));
    struct ui_widget w4 = make_ui_widget(make_dim(10, 10));

    ui_focus_register(p, &w1);
    ui_focus_register(p, &w2);
    ui_focus_register(p, &w3);
    ui_focus_register(p, &w4);
    ui_focus_acquire(p, &w2);

    // Unregister middle (w2): [w1, w3, w4], clears active focus.
    ui_focus_unregister(&w2);
    expect(!w2.focus.registered);
    expect_null(w2.panel);
    expect_null(w2.focus.prev);
    expect_null(w2.focus.next);
    expect_eq(w1.focus.next, &w3);
    expect_eq(w3.focus.prev, &w1);
    focus_check_active(test_loc_here(), p, nullptr);

    // Unregister head (w1): [w3, w4].
    ui_focus_unregister(&w1);
    expect_eq(p->widgets.head, &w3);
    expect_null(w3.focus.prev);

    // Unregister tail (w4): [w3].
    ui_focus_unregister(&w4);
    expect_eq(p->widgets.head, &w3);
    expect_eq(p->widgets.tail, &w3);
    expect_null(w3.focus.next);

    // Unregister remaining (w3): [].
    ui_focus_unregister(&w3);
    expect_null(p->widgets.head);
    expect_null(p->widgets.tail);
    ui_focus_unregister(nullptr);

    ui_panel_free(p);
    ui_test_end();
}

static void focus_register_unregister_n(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(180, 180), ui_str_c("sec"));
    require_not_null(p);

    struct ui_input header = ui_input_new(p, 8);
    struct ui_input in1 = ui_input_new(p, 8);
    struct ui_button btn1 = ui_button_new(ui_str_c("mid"));
    struct ui_input in2 = ui_input_new(p, 8);
    struct ui_button footer = ui_button_new(ui_str_c("ok"));

    void *section[] = { &in1, &btn1, &in2 };
    ui_focus_register(p, &header);
    ui_focus_register_n(p, section, array_len(section));
    ui_focus_register(p, &footer);

    expect(in1.w.focus.registered);
    expect(btn1.w.focus.registered);
    expect(in2.w.focus.registered);
    expect_eq(header.w.focus.next, &in1.w);
    expect_eq(in2.w.focus.next, &footer.w);

    ui_focus_acquire(p, &header);

    // Bulk unregister removes section leaving [header, footer].
    ui_focus_unregister_n(section, array_len(section));
    expect(!in1.w.focus.registered);
    expect(!btn1.w.focus.registered);
    expect(!in2.w.focus.registered);
    expect_eq(header.w.focus.next, &footer.w);
    expect_eq(footer.w.focus.prev, &header.w);

    focus_check_cycle(test_loc_here(), p, false, true, p, &footer.w);

    ui_button_free(&footer);
    ui_input_free(&in2);
    ui_button_free(&btn1);
    ui_input_free(&in1);
    ui_input_free(&header);
    ui_panel_free(p);
    ui_test_end();
}

static void focus_cycle_collapsible_section(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(180, 180), ui_str_c("sec"));
    require_not_null(p);

    struct ui_input header = ui_input_new(p, 8);
    struct ui_input in1 = ui_input_new(p, 8);
    struct ui_button btn1 = ui_button_new(ui_str_c("mid"));
    struct ui_input in2 = ui_input_new(p, 8);
    struct ui_button footer = ui_button_new(ui_str_c("ok"));

    void *section[] = { &in1, &btn1, &in2 };
    ui_focus_register(p, &header);
    ui_focus_register_n(p, section, array_len(section));
    ui_focus_register(p, &footer);

    ui_panel_focus(p);
    ui_focus_acquire(p, &btn1);
    focus_check_active(test_loc_here(), p, &btn1);

    // Collapsing entire section skips all its widgets on Tab and clears active focus.
    ui_widget_visible_n(section, array_len(section), false);
    expect(!in1.w.visible);
    expect(!btn1.w.visible);
    expect(!in2.w.visible);
    focus_check_active(test_loc_here(), p, nullptr);
    expect_null(p->focus);

    focus_check_cycle(test_loc_here(), p, false, true, p, &header.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &footer.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &header.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &footer.w);

    // Expanding section restores all widgets in original registration order.
    ui_widget_visible_n(section, array_len(section), true);
    expect(in1.w.visible);
    expect(btn1.w.visible);
    expect(in2.w.visible);

    focus_check_cycle(test_loc_here(), p, true, true, p, &in2.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &btn1.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &header.w);

    ui_button_free(&footer);
    ui_input_free(&in2);
    ui_button_free(&btn1);
    ui_input_free(&in1);
    ui_input_free(&header);
    ui_panel_free(p);
    ui_test_end();
}

static void focus_disabled_single(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(180, 180), ui_str_c("dis"));
    require_not_null(p);

    struct ui_input header = ui_input_new(p, 8);
    struct ui_input in1 = ui_input_new(p, 8);
    struct ui_button btn1 = ui_button_new(ui_str_c("mid"));
    struct ui_input in2 = ui_input_new(p, 8);
    struct ui_button footer = ui_button_new(ui_str_c("ok"));

    void *section[] = { &in1, &btn1, &in2 };
    ui_focus_register(p, &header);
    ui_focus_register_n(p, section, array_len(section));
    ui_focus_register(p, &footer);

    ui_panel_focus(p);

    // Disabling middle widget skips it in Tab and Shift+Tab cycling.
    ui_widget_disable(&btn1);
    expect(btn1.w.disabled);
    focus_check_cycle(test_loc_here(), p, false, true, p, &header.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in2.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &in1.w);

    // ui_focus_acquire is blocked while disabled.
    ui_focus_acquire(p, &btn1);
    focus_check_active(test_loc_here(), p, &in1);
    expect_eq(p->focus, &in1.w);

    // Disabling currently focused widget releases active focus and clears p->focus.
    ui_widget_disable(&in1);
    expect(in1.w.disabled);
    focus_check_active(test_loc_here(), p, nullptr);
    expect_null(p->focus);

    // Re-enabling restores both to Tab cycling in original order.
    ui_widget_enable(&in1);
    ui_widget_enable(&btn1);
    expect(!in1.w.disabled);
    expect(!btn1.w.disabled);
    ui_focus_acquire(p, &in1);
    focus_check_cycle(test_loc_here(), p, false, true, p, &btn1.w);

    // If p->focus became disabled while panel was hidden, panel_acquire clears it.
    ui_panel_hide(p);
    btn1.w.disabled = true;
    ui_panel_show(p);
    focus_check_active(test_loc_here(), p, nullptr);
    expect_null(p->focus);

    ui_button_free(&footer);
    ui_input_free(&in2);
    ui_button_free(&btn1);
    ui_input_free(&in1);
    ui_input_free(&header);
    ui_panel_free(p);
    ui_test_end();
}

static void focus_disabled_bulk(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(180, 180), ui_str_c("dis"));
    require_not_null(p);

    struct ui_input header = ui_input_new(p, 8);
    struct ui_input in1 = ui_input_new(p, 8);
    struct ui_button btn1 = ui_button_new(ui_str_c("mid"));
    struct ui_input in2 = ui_input_new(p, 8);
    struct ui_button footer = ui_button_new(ui_str_c("ok"));

    void *section[] = { &in1, &btn1, &in2 };
    ui_focus_register(p, &header);
    ui_focus_register_n(p, section, array_len(section));
    ui_focus_register(p, &footer);

    ui_panel_focus(p);

    // Bulk disable skips entire section; clears active focus and p->focus.
    ui_focus_acquire(p, &btn1);
    ui_widget_disabled_n(section, array_len(section), true);
    expect(in1.w.disabled);
    expect(btn1.w.disabled);
    expect(in2.w.disabled);
    focus_check_active(test_loc_here(), p, nullptr);
    expect_null(p->focus);

    focus_check_cycle(test_loc_here(), p, false, true, p, &header.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &footer.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &header.w);

    // Disabling header and footer too leaves no focusable widgets.
    ui_widget_disable(&header);
    ui_widget_disable(&footer);
    focus_check_active(test_loc_here(), p, nullptr);
    focus_check_cycle(test_loc_here(), p, false, false, p, nullptr);
    focus_check_cycle(test_loc_here(), p, true, false, p, nullptr);

    // Re-enabling everything restores full cycling order.
    ui_widget_enable(&header);
    ui_widget_enable(&footer);
    ui_widget_disabled_n(section, array_len(section), false);
    expect(!in1.w.disabled);
    expect(!btn1.w.disabled);
    expect(!in2.w.disabled);

    focus_check_cycle(test_loc_here(), p, false, true, p, &header.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &btn1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in2.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &footer.w);

    ui_button_free(&footer);
    ui_input_free(&in2);
    ui_button_free(&btn1);
    ui_input_free(&in1);
    ui_input_free(&header);
    ui_panel_free(p);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case focus_tests[] = {
    test_case(focus_widget_magic_and_valid),
    test_case(focus_standalone_and_panel_switch),
    test_case(focus_multi_panel_memory),
    test_case(focus_hidden_panel),
    test_case(focus_teardown_order_uaf),
    test_case(focus_forget_and_churn),
    test_case(focus_reset_preserves_panels),
    test_case(focus_unregister_middle_and_tail),
    test_case(focus_close_with_registered_panels),
    test_case(focus_cycle_empty_single),
    test_case(focus_cycle_wrap),
    test_case(focus_cycle_hidden_widgets),
    test_case(focus_cycle_hidden_panel),
    test_case(focus_widget_unregister_positions),
    test_case(focus_register_unregister_n),
    test_case(focus_cycle_collapsible_section),
    test_case(focus_disabled_single),
    test_case(focus_disabled_bulk),
};
