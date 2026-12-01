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

static void t_focus_widget_magic_and_valid(void)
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

static void t_focus_standalone_and_panel_switch(void)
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

static void t_focus_multi_panel_memory(void)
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

static void t_focus_hidden_panel(void)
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

static void t_focus_teardown_order_uaf(void)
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

static void t_focus_forget_and_churn(void)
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

static void t_focus_reset_preserves_panels(void)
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

static void t_focus_unregister_middle_and_tail(void)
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

static void t_focus_close_with_registered_panels(void)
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

static void t_focus_cycle_empty_single(void)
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

static void t_focus_cycle_wrap(void)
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

static void t_focus_cycle_hidden_widgets(void)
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

static void t_focus_cycle_hidden_panel(void)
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

static void t_focus_widget_unregister_positions(void)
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

static void t_focus_register_unregister_n(void)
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

static void t_focus_cycle_collapsible_section(void)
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

static void t_focus_disabled_single(void)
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

static void t_focus_disabled_bulk(void)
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


constexpr size_t focus_fuzz_max_panels = 4;
constexpr size_t focus_fuzz_max_widgets = 12;

enum focus_fuzz_kind : uint8_t
{
    focus_fuzz_kind_none = 0,
    focus_fuzz_kind_input,
    focus_fuzz_kind_button,
};

struct focus_fuzz_panel
{
    struct ui_panel *ptr;
    bool shown;
    int focus;
    size_t reg[focus_fuzz_max_widgets];
    size_t reg_len;
};

struct focus_fuzz_widget
{
    enum focus_fuzz_kind kind;
    union
    {
        struct ui_input in;
        struct ui_button btn;
    } u;
    int owner;
    bool owner_freed;
    bool registered;
    bool visible;
    bool enabled;
};

struct focus_fuzz_state
{
    struct focus_fuzz_panel panels[focus_fuzz_max_panels];
    struct focus_fuzz_widget widgets[focus_fuzz_max_widgets];
    int active_panel;
    int active_elem;
};

static struct ui_widget *focus_fuzz_widget_ptr(struct focus_fuzz_widget *slot)
{
    switch (slot->kind)
    {
    case focus_fuzz_kind_input: { return &slot->u.in.w; }
    case focus_fuzz_kind_button: { return &slot->u.btn.w; }
    default: { return nullptr; }
    }
}

static int focus_fuzz_find_widget(
        struct focus_fuzz_state *s, const void *ptr)
{
    if (!ptr) return -1;
    for (size_t i = 0; i < focus_fuzz_max_widgets; ++i) {
        if (s->widgets[i].kind == focus_fuzz_kind_none) continue;
        if (focus_fuzz_widget_ptr(&s->widgets[i]) == ptr) return (int) i;
    }
    return -1;
}

static void focus_fuzz_forget(struct focus_fuzz_state *s, int wi)
{
    if (wi < 0) return;

    for (size_t pi = 0; pi < focus_fuzz_max_panels; ++pi) {
        if (s->panels[pi].ptr && s->panels[pi].focus == wi)
            s->panels[pi].focus = -1;
    }

    if (s->active_elem == wi)
        s->active_elem = -1;
}

static void focus_fuzz_detach_widget(struct focus_fuzz_state *s, size_t wi)
{
    struct focus_fuzz_widget *w = &s->widgets[wi];
    if (!w->registered) return;

    struct focus_fuzz_panel *p = &s->panels[w->owner];
    size_t dst = 0;
    for (size_t i = 0; i < p->reg_len; ++i) {
        if (p->reg[i] != wi)
            p->reg[dst++] = p->reg[i];
    }
    p->reg_len = dst;
    w->registered = false;
    w->owner = -1;
}

static void focus_fuzz_free_panel(struct focus_fuzz_state *s, size_t pi)
{
    struct focus_fuzz_panel *p = &s->panels[pi];
    if (!p->ptr) return;

    ui_panel_free(p->ptr);

    for (size_t i = 0; i < p->reg_len; ++i) {
        size_t wi = p->reg[i];
        s->widgets[wi].registered = false;
        s->widgets[wi].owner = -1;
    }

    for (size_t wi = 0; wi < focus_fuzz_max_widgets; ++wi) {
        if (s->widgets[wi].kind == focus_fuzz_kind_none) continue;
        if (s->widgets[wi].owner == (int) pi)
            s->widgets[wi].owner_freed = true;
    }

    if (s->active_panel == (int) pi) {
        s->active_panel = -1;
        s->active_elem = -1;
    }

    *p = (struct focus_fuzz_panel) { .focus = -1 };
}

static void focus_fuzz_free_widget(struct focus_fuzz_state *s, size_t wi)
{
    struct focus_fuzz_widget *w = &s->widgets[wi];
    switch (w->kind)
    {
    case focus_fuzz_kind_input: { ui_input_free(&w->u.in); break; }
    case focus_fuzz_kind_button: { ui_button_free(&w->u.btn); break; }
    default: { return; }
    }

    focus_fuzz_detach_widget(s, wi);
    focus_fuzz_forget(s, (int) wi);
    *w = (struct focus_fuzz_widget) { .owner = -1 };
}

static void focus_fuzz_set_visible(
        struct focus_fuzz_state *s, size_t wi, bool visible)
{
    s->widgets[wi].visible = visible;
    if (!visible) focus_fuzz_forget(s, (int) wi);
}

static void focus_fuzz_set_disabled(
        struct focus_fuzz_state *s, size_t wi, bool disabled)
{
    s->widgets[wi].enabled = !disabled;
    if (disabled) focus_fuzz_forget(s, (int) wi);
}

static int focus_fuzz_pick_panel(
        struct test_fuzz *fz, const struct focus_fuzz_state *s, bool want_live)
{
    size_t candidates[focus_fuzz_max_panels] = {0};
    size_t len = 0;
    for (size_t i = 0; i < focus_fuzz_max_panels; ++i) {
        bool live = s->panels[i].ptr != nullptr;
        if (live == want_live) candidates[len++] = i;
    }
    if (!len) return -1;
    return (int) candidates[test_fuzz_index(fz, len)];
}

static int focus_fuzz_pick_widget(
        struct test_fuzz *fz, const struct focus_fuzz_state *s, bool want_live)
{
    size_t candidates[focus_fuzz_max_widgets] = {0};
    size_t len = 0;
    for (size_t i = 0; i < focus_fuzz_max_widgets; ++i) {
        bool live = s->widgets[i].kind != focus_fuzz_kind_none;
        if (live == want_live) candidates[len++] = i;
    }
    if (!len) return -1;
    return (int) candidates[test_fuzz_index(fz, len)];
}

static bool focus_fuzz_model_cycle(
        struct focus_fuzz_state *s, size_t pi, bool reverse)
{
    struct focus_fuzz_panel *p = &s->panels[pi];
    if (!p->shown || !p->reg_len) return false;

    int cur = s->active_elem;
    if (s->active_panel == (int) pi && cur >= 0
            && s->widgets[cur].registered && s->widgets[cur].owner == (int) pi)
    {
        size_t cur_pos = 0;
        for (; cur_pos < p->reg_len; ++cur_pos)
            if (p->reg[cur_pos] == (size_t) cur) break;

        for (size_t step = 1; step < p->reg_len; ++step) {
            size_t idx = reverse
                ? (cur_pos + p->reg_len - step) % p->reg_len
                : (cur_pos + step) % p->reg_len;
            size_t cand = p->reg[idx];
            if (s->widgets[cand].visible && s->widgets[cand].enabled) {
                p->focus = (int) cand;
                s->active_panel = (int) pi;
                s->active_elem = (int) cand;
                return true;
            }
        }

        if (s->widgets[cur].visible && s->widgets[cur].enabled)
            return true;

        p->focus = -1;
        s->active_elem = -1;
        return false;
    }

    for (size_t step = 0; step < p->reg_len; ++step) {
        size_t idx = reverse ? (p->reg_len - 1 - step) : step;
        size_t cand = p->reg[idx];
        if (s->widgets[cand].visible && s->widgets[cand].enabled) {
            p->focus = (int) cand;
            s->active_panel = (int) pi;
            s->active_elem = (int) cand;
            return true;
        }
    }

    return false;
}

static void focus_fuzz_check_invariants(
        struct test_loc loc, struct focus_fuzz_state *s)
{
    test_scope_push(loc, "active_panel=%d active_elem=%d",
                    s->active_panel, s->active_elem);

    struct ui_panel *exp_panel = s->active_panel >= 0
        ? s->panels[s->active_panel].ptr
        : nullptr;
    void *exp_elem = s->active_elem >= 0
        ? focus_fuzz_widget_ptr(&s->widgets[s->active_elem])
        : nullptr;

    expect_eq(ui_focus_panel(), exp_panel);
    expect_eq(ui_focus_element(), exp_elem);

    void *got_el = ui_focus_element();
    if (got_el) {
        int wi = focus_fuzz_find_widget(s, got_el);
        expect_ge(wi, 0);
        expect(ui_widget_valid(got_el));
        expect(ui_widget_active(got_el));

        if (wi >= 0 && s->widgets[wi].owner >= 0) {
            int ow = s->widgets[wi].owner;
            expect(!s->widgets[wi].owner_freed);
            expect_not_null(s->panels[ow].ptr);
            expect(s->panels[ow].shown);
            expect_eq(ui_focus_panel(), s->panels[ow].ptr);
        }
    }

    for (size_t pi = 0; pi < focus_fuzz_max_panels; ++pi) {
        struct focus_fuzz_panel *mp = &s->panels[pi];
        struct ui_panel *p = mp->ptr;
        if (!p) continue;

        expect(ui_widget_valid(&p->w));
        expect_eq(p->w.visible, mp->shown);

        void *exp_pfocus = mp->focus >= 0
            ? focus_fuzz_widget_ptr(&s->widgets[mp->focus])
            : nullptr;
        expect_eq(p->focus, exp_pfocus);

        if (p->focus) {
            int fwi = focus_fuzz_find_widget(s, p->focus);
            expect_ge(fwi, 0);
            if (fwi >= 0) expect_eq(s->widgets[fwi].owner, (int) pi);
        }

        if (!mp->reg_len) {
            expect_null(p->widgets.head);
            expect_null(p->widgets.tail);
        }
        else {
            struct ui_widget *head = focus_fuzz_widget_ptr(&s->widgets[mp->reg[0]]);
            struct ui_widget *tail = focus_fuzz_widget_ptr(&s->widgets[mp->reg[mp->reg_len - 1]]);
            expect_eq(p->widgets.head, head);
            expect_eq(p->widgets.tail, tail);

            struct ui_widget *it = p->widgets.head;
            for (size_t idx = 0; idx < mp->reg_len; ++idx) {
                struct ui_widget *exp_w = focus_fuzz_widget_ptr(&s->widgets[mp->reg[idx]]);
                expect_eq(it, exp_w);
                if (!it) break;

                expect(it->focus.registered);
                expect_eq(it->panel, p);
                struct ui_widget *exp_prev = idx > 0
                    ? focus_fuzz_widget_ptr(&s->widgets[mp->reg[idx - 1]])
                    : nullptr;
                struct ui_widget *exp_next = idx + 1 < mp->reg_len
                    ? focus_fuzz_widget_ptr(&s->widgets[mp->reg[idx + 1]])
                    : nullptr;
                expect_eq(it->focus.prev, exp_prev);
                expect_eq(it->focus.next, exp_next);
                it = it->focus.next;
            }
            expect_null(it);
        }
    }

    for (size_t wi = 0; wi < focus_fuzz_max_widgets; ++wi) {
        struct focus_fuzz_widget *mw = &s->widgets[wi];
        if (mw->kind == focus_fuzz_kind_none) continue;

        struct ui_widget *w = focus_fuzz_widget_ptr(mw);
        if (!w) {
            expect_not_null(w);
            continue;
        }
        expect(ui_widget_valid(w));
        expect_eq(w->visible, mw->visible);
        expect_eq((bool) !w->disabled, mw->enabled);
        expect_eq(w->focus.registered, mw->registered);
        if (!mw->owner_freed) {
            struct ui_panel *exp_owner = mw->owner >= 0 ? s->panels[mw->owner].ptr : nullptr;
            expect_eq(w->panel, exp_owner);
        }
    }

    test_scope_pop();
}

static void t_focus_fuzz(void)
{
    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ui_focus_reset();

        struct focus_fuzz_state s = { .active_panel = -1, .active_elem = -1 };
        for (size_t i = 0; i < focus_fuzz_max_panels; ++i)
            s.panels[i].focus = -1;
        for (size_t i = 0; i < focus_fuzz_max_widgets; ++i)
            s.widgets[i].owner = -1;

        size_t steps = test_fuzz_range(&fz, 16, 64);
        for (size_t step = 0; step < steps && !test_failed() && !test_fuzz_eof(&fz); ++step) {
            static constexpr uint32_t op_weights[] = {
                2, // panel alloc
                1, // panel free
                2, // panel show/hide/focus
                4, // widget alloc
                2, // widget free
                3, // register / unregister (single or _n)
                3, // widget visible / disabled (single or _n)
                4, // acquire / release / forget
                4, // cycle (+1 / -1)
                1, // reset
            };
            size_t op = test_fuzz_pick(&fz, op_weights, array_len(op_weights));

            test_scope("step=%zu op=%zu", step, op) {
                switch (op)
                {
                case 0: {
                    int pi = focus_fuzz_pick_panel(&fz, &s, false);
                    if (pi >= 0) {
                        s.panels[pi].ptr = ui_panel_alloc_title(
                                make_dim(140, 140), ui_str_c("p"));
                        expect_not_null(s.panels[pi].ptr);
                        s.panels[pi].shown = true;
                        s.panels[pi].focus = -1;
                        s.panels[pi].reg_len = 0;
                    }
                    break;
                }

                case 1: {
                    int pi = focus_fuzz_pick_panel(&fz, &s, true);
                    if (pi >= 0) focus_fuzz_free_panel(&s, (size_t) pi);
                    break;
                }

                case 2: {
                    int pi = focus_fuzz_pick_panel(&fz, &s, true);
                    if (pi >= 0) {
                        struct ui_panel *p = s.panels[pi].ptr;
                        switch (test_fuzz_range(&fz, 0, 2))
                        {
                        case 0: {
                            ui_panel_show(p);
                            s.panels[pi].shown = true;
                            int fw = s.panels[pi].focus;
                            if (fw >= 0 && (!s.widgets[fw].visible || !s.widgets[fw].enabled))
                                s.panels[pi].focus = -1;
                            s.active_panel = pi;
                            s.active_elem = s.panels[pi].focus;
                            break;
                        }
                        case 1: {
                            ui_panel_hide(p);
                            s.panels[pi].shown = false;
                            if (s.active_panel == pi) {
                                s.active_panel = -1;
                                s.active_elem = -1;
                            }
                            break;
                        }
                        default: {
                            ui_panel_focus(p);
                            if (s.panels[pi].shown) {
                                int fw = s.panels[pi].focus;
                                if (fw >= 0 && (!s.widgets[fw].visible || !s.widgets[fw].enabled))
                                    s.panels[pi].focus = -1;
                                s.active_panel = pi;
                                s.active_elem = s.panels[pi].focus;
                            }
                            break;
                        }
                        }
                    }
                    break;
                }

                case 3: {
                    int wi = focus_fuzz_pick_widget(&fz, &s, false);
                    if (wi >= 0) {
                        struct focus_fuzz_widget *mw = &s.widgets[wi];
                        int pi = test_fuzz_chance(&fz, 2, 3)
                            ? focus_fuzz_pick_panel(&fz, &s, true)
                            : -1;
                        struct ui_panel *p = pi >= 0 ? s.panels[pi].ptr : nullptr;

                        if (test_fuzz_bool(&fz)) {
                            mw->kind = focus_fuzz_kind_input;
                            mw->u.in = ui_input_new(p, 8);
                            mw->owner = pi;
                            mw->owner_freed = false;
                            mw->visible = true;
                            mw->enabled = true;
                            if (p && test_fuzz_chance(&fz, 3, 4)) {
                                ui_focus_register(p, &mw->u.in.w);
                                mw->registered = true;
                                s.panels[pi].reg[s.panels[pi].reg_len++] = (size_t) wi;
                            }
                        }
                        else {
                            mw->kind = focus_fuzz_kind_button;
                            mw->u.btn = ui_button_new(ui_str_c("b"));
                            mw->owner = -1;
                            mw->owner_freed = false;
                            mw->visible = true;
                            mw->enabled = true;
                            if (p && test_fuzz_chance(&fz, 3, 4)) {
                                ui_focus_register(p, &mw->u.btn.w);
                                mw->owner = pi;
                                mw->registered = true;
                                s.panels[pi].reg[s.panels[pi].reg_len++] = (size_t) wi;
                            }
                        }
                    }
                    break;
                }

                case 4: {
                    int wi = focus_fuzz_pick_widget(&fz, &s, true);
                    if (wi >= 0) focus_fuzz_free_widget(&s, (size_t) wi);
                    break;
                }

                case 5: {
                    switch (test_fuzz_range(&fz, 0, 3))
                    {
                    case 0: {
                        int pi = focus_fuzz_pick_panel(&fz, &s, true);
                        int wi = focus_fuzz_pick_widget(&fz, &s, true);
                        if (pi >= 0 && wi >= 0) {
                            struct focus_fuzz_widget *mw = &s.widgets[wi];
                            if (!mw->registered && !mw->owner_freed
                                    && (mw->owner == -1 || mw->owner == pi))
                            {
                                ui_focus_register(s.panels[pi].ptr, focus_fuzz_widget_ptr(mw));
                                if (s.active_elem == wi && s.active_panel != pi)
                                    focus_fuzz_forget(&s, wi);
                                mw->owner = pi;
                                mw->registered = true;
                                s.panels[pi].reg[s.panels[pi].reg_len++] = (size_t) wi;
                            }
                        }
                        break;
                    }
                    case 1: {
                        if (test_fuzz_chance(&fz, 1, 8)) {
                            ui_focus_unregister(nullptr);
                        }
                        else {
                            int wi = focus_fuzz_pick_widget(&fz, &s, true);
                            if (wi >= 0) {
                                ui_focus_unregister(focus_fuzz_widget_ptr(&s.widgets[wi]));
                                focus_fuzz_detach_widget(&s, (size_t) wi);
                                focus_fuzz_forget(&s, wi);
                            }
                        }
                        break;
                    }
                    case 2: {
                        int pi = focus_fuzz_pick_panel(&fz, &s, true);
                        if (pi >= 0) {
                            void *elems[4] = {nullptr};
                            size_t idxs[4] = {0};
                            size_t n = 0;
                            size_t want = test_fuzz_range(&fz, 0, 4);
                            for (size_t wi = 0; wi < focus_fuzz_max_widgets && n < want; ++wi) {
                                struct focus_fuzz_widget *mw = &s.widgets[wi];
                                if (mw->kind == focus_fuzz_kind_none) continue;
                                if (mw->registered || mw->owner_freed) continue;
                                if (mw->owner != -1 && mw->owner != pi) continue;
                                idxs[n] = wi;
                                elems[n] = focus_fuzz_widget_ptr(mw);
                                n++;
                            }
                            ui_focus_register_n(s.panels[pi].ptr, elems, n);
                            for (size_t i = 0; i < n; ++i) {
                                size_t wi = idxs[i];
                                if (s.active_elem == (int) wi && s.active_panel != pi)
                                    focus_fuzz_forget(&s, (int) wi);
                                s.widgets[wi].owner = pi;
                                s.widgets[wi].registered = true;
                                s.panels[pi].reg[s.panels[pi].reg_len++] = wi;
                            }
                        }
                        break;
                    }
                    default: {
                        void *elems[4] = {nullptr};
                        int idxs[4] = { -1, -1, -1, -1 };
                        size_t n = test_fuzz_range(&fz, 0, 4);
                        size_t count = 0;
                        for (size_t i = 0; i < n; ++i) {
                            int wi = test_fuzz_chance(&fz, 1, 6)
                                ? -1
                                : focus_fuzz_pick_widget(&fz, &s, true);
                            bool dup = false;
                            for (size_t j = 0; j < count; ++j)
                                if (wi >= 0 && idxs[j] == wi) dup = true;
                            if (dup) continue;
                            idxs[count] = wi;
                            elems[count] = wi >= 0
                                ? focus_fuzz_widget_ptr(&s.widgets[wi])
                                : nullptr;
                            count++;
                        }
                        ui_focus_unregister_n(elems, count);
                        for (size_t i = 0; i < count; ++i) {
                            if (idxs[i] < 0) continue;
                            focus_fuzz_detach_widget(&s, (size_t) idxs[i]);
                            focus_fuzz_forget(&s, idxs[i]);
                        }
                        break;
                    }
                    }
                    break;
                }

                case 6: {
                    if (test_fuzz_chance(&fz, 1, 3)) {
                        void *elems[4] = {nullptr};
                        size_t idxs[4] = {0};
                        size_t count = 0;
                        size_t want = test_fuzz_range(&fz, 0, 4);
                        for (size_t i = 0; i < want; ++i) {
                            int wi = focus_fuzz_pick_widget(&fz, &s, true);
                            if (wi < 0) break;
                            bool dup = false;
                            for (size_t j = 0; j < count; ++j)
                                if (idxs[j] == (size_t) wi) dup = true;
                            if (dup) continue;
                            idxs[count] = (size_t) wi;
                            elems[count] = focus_fuzz_widget_ptr(&s.widgets[wi]);
                            count++;
                        }
                        bool flag = test_fuzz_bool(&fz);
                        if (test_fuzz_bool(&fz)) {
                            ui_widget_visible_n(elems, count, flag);
                            for (size_t i = 0; i < count; ++i)
                                focus_fuzz_set_visible(&s, idxs[i], flag);
                        }
                        else {
                            ui_widget_disabled_n(elems, count, flag);
                            for (size_t i = 0; i < count; ++i)
                                focus_fuzz_set_disabled(&s, idxs[i], flag);
                        }
                    }
                    else {
                        int wi = focus_fuzz_pick_widget(&fz, &s, true);
                        if (wi >= 0) {
                            struct ui_widget *w = focus_fuzz_widget_ptr(&s.widgets[wi]);
                            switch (test_fuzz_range(&fz, 0, 3))
                            {
                            case 0: {
                                ui_widget_show(w);
                                focus_fuzz_set_visible(&s, (size_t) wi, true);
                                break;
                            }
                            case 1: {
                                ui_widget_hide(w);
                                focus_fuzz_set_visible(&s, (size_t) wi, false);
                                break;
                            }
                            case 2: {
                                ui_widget_enable(w);
                                focus_fuzz_set_disabled(&s, (size_t) wi, false);
                                break;
                            }
                            default: {
                                ui_widget_disable(w);
                                focus_fuzz_set_disabled(&s, (size_t) wi, true);
                                break;
                            }
                            }
                        }
                    }
                    break;
                }

                case 7: {
                    switch (test_fuzz_range(&fz, 0, 2))
                    {
                    case 0: {
                        int wi = focus_fuzz_pick_widget(&fz, &s, true);
                        if (wi >= 0 && !s.widgets[wi].owner_freed) {
                            struct focus_fuzz_widget *mw = &s.widgets[wi];
                            struct ui_panel *p = mw->owner >= 0 ? s.panels[mw->owner].ptr : nullptr;
                            ui_focus_acquire(p, focus_fuzz_widget_ptr(mw));
                            if (mw->visible && mw->enabled) {
                                if (mw->owner >= 0) {
                                    s.panels[mw->owner].focus = wi;
                                    if (s.panels[mw->owner].shown) {
                                        s.active_panel = mw->owner;
                                        s.active_elem = wi;
                                    }
                                }
                                else {
                                    s.active_panel = -1;
                                    s.active_elem = wi;
                                }
                            }
                        }
                        break;
                    }
                    case 1: {
                        int wi = focus_fuzz_pick_widget(&fz, &s, true);
                        if (wi >= 0 && !s.widgets[wi].owner_freed) {
                            struct focus_fuzz_widget *mw = &s.widgets[wi];
                            int pi = mw->owner;
                            if (test_fuzz_chance(&fz, 1, 5))
                                pi = focus_fuzz_pick_panel(&fz, &s, true);
                            struct ui_panel *p = pi >= 0 ? s.panels[pi].ptr : nullptr;
                            ui_focus_release(p, focus_fuzz_widget_ptr(mw));
                            if (pi >= 0 && s.panels[pi].focus == wi)
                                s.panels[pi].focus = -1;
                            if (s.active_elem == wi && s.active_panel == pi)
                                s.active_elem = -1;
                        }
                        break;
                    }
                    default: {
                        if (test_fuzz_chance(&fz, 1, 8)) {
                            ui_focus_forget(nullptr);
                        }
                        else {
                            int wi = focus_fuzz_pick_widget(&fz, &s, true);
                            if (wi >= 0) {
                                ui_focus_forget(focus_fuzz_widget_ptr(&s.widgets[wi]));
                                focus_fuzz_forget(&s, wi);
                            }
                        }
                        break;
                    }
                    }
                    break;
                }

                case 8: {
                    int pi = focus_fuzz_pick_panel(&fz, &s, true);
                    if (pi >= 0) {
                        bool reverse = test_fuzz_bool(&fz);
                        bool got = ui_focus_cycle(s.panels[pi].ptr, reverse);
                        bool exp = focus_fuzz_model_cycle(&s, (size_t) pi, reverse);
                        expect_eq(got, exp);
                    }
                    break;
                }

                default: {
                    ui_focus_reset();
                    s.active_panel = -1;
                    s.active_elem = -1;
                    for (size_t pi = 0; pi < focus_fuzz_max_panels; ++pi)
                        s.panels[pi].focus = -1;
                    break;
                }
                }

                focus_fuzz_check_invariants(test_loc_here(), &s);
            }
        }

        // Randomized teardown order to exercise arbitrary UAF/teardown sequences.
        size_t ids[focus_fuzz_max_panels + focus_fuzz_max_widgets] = {0};
        size_t count = 0;
        for (size_t pi = 0; pi < focus_fuzz_max_panels; ++pi)
            if (s.panels[pi].ptr) ids[count++] = pi;
        for (size_t wi = 0; wi < focus_fuzz_max_widgets; ++wi)
            if (s.widgets[wi].kind != focus_fuzz_kind_none)
                ids[count++] = focus_fuzz_max_panels + wi;

        test_fuzz_shuffle(&fz, ids, count, sizeof(ids[0]));
        for (size_t i = 0; i < count; ++i) {
            size_t id = ids[i];
            if (id < focus_fuzz_max_panels)
                focus_fuzz_free_panel(&s, id);
            else
                focus_fuzz_free_widget(&s, id - focus_fuzz_max_panels);
        }

        expect_null(ui_focus_panel());
        expect_null(ui_focus_element());
    }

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
    test_fuzz_case(focus_fuzz),
};
