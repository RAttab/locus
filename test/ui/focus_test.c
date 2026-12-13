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
    expect(ui_widget_is_visible(&w));
    expect(!w.disabled);

    struct ui_input in = ui_input();
    struct ui_button btn = ui_button(.text = "ok");
    struct ui_link link = ui_link(.text = "ref");
    struct ui_list list = ui_list();
    struct ui_tabs tabs = ui_tabs();
    struct ui_tree tree = ui_tree();
    struct ui_tile_grid grid = ui_tile_grid();

    expect(ui_widget_valid(&in.w));
    expect(ui_widget_valid(&btn.w));
    expect(ui_widget_valid(&link.w));
    expect(ui_widget_valid(&list.w));
    expect(ui_widget_valid(&tabs.w));
    expect(ui_widget_valid(&tree.w));
    expect(ui_widget_valid(&grid.w));

    ui_input_free(&in);
    ui_button_free(&btn);
    ui_link_free(&link);
    ui_list_free(&list);
    ui_tabs_free(&tabs);
    ui_tree_free(&tree);
    ui_tile_grid_free(&grid);

    expect(!ui_widget_valid(&in.w));
    expect(!ui_widget_valid(&btn.w));
    expect(!ui_widget_valid(&link.w));
    expect(!ui_widget_valid(&list.w));
    expect(!ui_widget_valid(&tabs.w));
    expect(!ui_widget_valid(&tree.w));
    expect(!ui_widget_valid(&grid.w));

    // Double free on zeroed widgets must remain safe.
    ui_input_free(&in);
    ui_button_free(&btn);
    ui_link_free(&link);
    ui_list_free(&list);
    ui_tabs_free(&tabs);
    ui_tree_free(&tree);
    ui_tile_grid_free(&grid);

    ui_test_end();
}

static void t_focus_standalone_and_panel_switch(void)
{
    ui_test_begin();

    struct ui_widget e1 = make_ui_widget(make_dim(10, 10));
    struct ui_widget e2 = make_ui_widget(make_dim(10, 10));
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), "p1");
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

    // Clearing non-active element must not clear active standalone element.
    ui_focus_clear(&e1);
    focus_check_active(test_loc_here(), nullptr, &e2);
    expect_null(p1->focus);

    ui_focus_clear(&e2);
    focus_check_active(test_loc_here(), nullptr, nullptr);

    ui_panel_free(p1);
    ui_test_end();
}

static void t_focus_multi_panel_memory(void)
{
    ui_test_begin();

    struct ui_widget e1 = make_ui_widget(make_dim(10, 10));
    struct ui_widget e2 = make_ui_widget(make_dim(10, 10));
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), "p1");
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), "p2");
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

    ui_focus_clear(&e1);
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
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), "p1");
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), "p2");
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

static void t_focus_teardown_order_uaf(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(100, 100), "p");
    require_not_null(p);

    struct ui_input in = ui_input();
    struct ui_button btn = ui_button(.text = "ok");
    ui_layout_build(p) {
        ui_item(&in);
        ui_item(&btn);
    }
    ui_input_focus(&in);
    focus_check_active(test_loc_here(), p, &in.w);

    // Free panel BEFORE stack children: ui_panel_free() frees layout widgets
    // and zeroes them so subsequent child *_free() calls remain safe no-ops.
    ui_panel_free(p);
    focus_check_active(test_loc_here(), nullptr, nullptr);
    expect(!ui_widget_valid(&in.w));
    expect(!ui_widget_valid(&btn.w));

    ui_button_free(&btn);
    ui_input_free(&in);
    focus_check_active(test_loc_here(), nullptr, nullptr);

    ui_test_end();
}

static void t_focus_clear_and_churn(void)
{
    ui_test_begin();

    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), "p1");
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), "p2");
    require_not_null(p1);
    require_not_null(p2);

    struct ui_input in1 = ui_input();
    struct ui_input in2 = ui_input();
    ui_layout_build(p1) { ui_item(&in1); }
    ui_layout_build(p2) { ui_item(&in2); }

    ui_input_focus(&in1);
    ui_input_focus(&in2);
    expect_eq(p1->focus, &in1.w);
    focus_check_active(test_loc_here(), p2, &in2.w);

    // Freeing unfocused panel's input must scrub p1->focus without touching p2.
    ui_input_free(&in1);
    expect_null(p1->focus);
    focus_check_active(test_loc_here(), p2, &in2.w);

    // ui_focus_clear(nullptr) is a safe no-op.
    ui_focus_clear(nullptr);
    focus_check_active(test_loc_here(), p2, &in2.w);

    // Free p2 while active, then allocate fresh panel and ensure no stale focus.
    ui_panel_free(p2);
    focus_check_active(test_loc_here(), nullptr, nullptr);

    struct ui_panel *p3 = ui_panel_alloc_title(make_dim(100, 100), "p3");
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
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), "p1");
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), "p2");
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
    ui_focus_clear(&e1);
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
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), "p1");
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), "p2");
    struct ui_panel *p3 = ui_panel_alloc_title(make_dim(100, 100), "p3");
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
    ui_focus_clear(&e3);
    expect_null(p3->focus);

    // Unregister tail panel p1; head panel p3 must stay intact.
    ui_panel_free(p1);
    focus_check_active(test_loc_here(), nullptr, nullptr);
    expect_null(p3->link.prev);
    expect_null(p3->link.next);

    ui_focus_acquire(p3, &e3);
    focus_check_active(test_loc_here(), p3, &e3);
    ui_focus_clear(&e3);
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
    struct ui_panel *p1 = ui_panel_alloc_title(make_dim(100, 100), "p1");
    struct ui_panel *p2 = ui_panel_alloc_title(make_dim(100, 100), "p2");
    require_not_null(p1);
    require_not_null(p2);

    ui_layout_build(p1) { ui_item(&e1); }
    ui_layout_build(p2) { ui_item(&e2); }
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

static void t_focus_cycle_empty_single(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(160, 160), "form");
    require_not_null(p);

    // Empty panel returns false.
    ui_panel_focus(p);
    focus_check_cycle(test_loc_here(), p, false, false, p, nullptr);
    focus_check_cycle(test_loc_here(), p, true, false, p, nullptr);

    // Single widget wraps to itself in both directions.
    struct ui_input in1 = ui_input();
    ui_layout_build(p) { ui_item(&in1); }
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &in1.w);

    ui_panel_free(p);
    ui_test_end();
}

static void t_focus_cycle_wrap(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(160, 160), "form");
    require_not_null(p);

    struct ui_input in1 = ui_input();
    struct ui_button btn1 = ui_button(.text = "mid");
    struct ui_input in2 = ui_input();

    // Build mixed input + button widgets in order: [in1, btn1, in2].
    ui_layout_build(p) {
        ui_item(&in1);
        ui_item(&btn1);
        ui_item(&in2);
    }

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
    ui_focus_clear(&in1.w);
    focus_check_active(test_loc_here(), p, nullptr);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);

    ui_focus_clear(&in1.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &in2.w);

    ui_panel_free(p);
    ui_test_end();
}

static void t_focus_cycle_hidden_widgets(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(160, 160), "form");
    require_not_null(p);

    struct ui_input in1 = ui_input();
    struct ui_button btn1 = ui_button(.text = "mid");
    struct ui_input in2 = ui_input();

    ui_layout_build(p) {
        ui_item(&in1);
        ui_item(&btn1);
        ui_item(&in2);
    }
    ui_focus_acquire(p, &in2.w);

    // Hidden layout node skipping: hide middle widget btn1.
    ui_widget_hide(&btn1.w);
    expect(!ui_widget_is_visible(&btn1.w));
    focus_check_cycle(test_loc_here(), p, true, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in2.w);

    // Attempting ui_focus_acquire on hidden widget is ignored.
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

    // Hide all widgets -> cycle returns false.
    ui_widget_hide(&in1.w);
    focus_check_active(test_loc_here(), p, nullptr);
    focus_check_cycle(test_loc_here(), p, false, false, p, nullptr);
    focus_check_cycle(test_loc_here(), p, true, false, p, nullptr);

    // Re-show btn1 and verify it re-enters Tab cycle.
    ui_widget_show(&btn1.w);
    expect(ui_widget_is_visible(&btn1.w));
    focus_check_cycle(test_loc_here(), p, false, true, p, &btn1.w);

    ui_panel_free(p);
    ui_test_end();
}

static void t_focus_cycle_hidden_panel(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(160, 160), "form");
    require_not_null(p);

    struct ui_button btn1 = ui_button(.text = "mid");
    ui_layout_build(p) { ui_item(&btn1); }
    ui_focus_acquire(p, &btn1.w);
    focus_check_active(test_loc_here(), p, &btn1.w);

    // Hidden panel deactivates layout focus and refuses cycle.
    ui_panel_hide(p);
    expect_null(p->focus);
    focus_check_cycle(test_loc_here(), p, false, false, nullptr, nullptr);

    // Focus acquired while hidden is restored on panel_show.
    ui_focus_acquire(p, &btn1.w);
    expect_eq(p->focus, &btn1.w);
    ui_panel_show(p);
    focus_check_active(test_loc_here(), p, &btn1.w);

    // If p->focus became inactive while panel was hidden, panel_acquire clears it.
    ui_panel_hide(p);
    ui_focus_acquire(p, &btn1.w);
    btn1.w.disabled = true;
    ui_panel_show(p);
    focus_check_active(test_loc_here(), p, nullptr);
    expect_null(p->focus);

    ui_panel_free(p);
    ui_test_end();
}

static void t_focus_cycle_collapsible_section(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(180, 180), "sec");
    require_not_null(p);

    struct ui_input header = ui_input();
    struct ui_input in1 = ui_input();
    struct ui_button btn1 = ui_button(.text = "mid");
    struct ui_input in2 = ui_input();
    struct ui_button footer = ui_button(.text = "ok");

    ui_node section = ui_node_nil;
    ui_layout_build(p) {
        ui_item(&header);
        ui_col(.handle = &section) {
            ui_item(&in1);
            ui_item(&btn1);
            ui_item(&in2);
        }
        ui_item(&footer);
    }

    ui_panel_focus(p);
    ui_focus_acquire(p, &btn1);
    focus_check_active(test_loc_here(), p, &btn1);

    // Collapsing entire section skips all its widgets on Tab and clears active focus.
    ui_node_visible(&p->layout, section, false);
    expect(!ui_widget_is_visible(&in1.w));
    expect(!ui_widget_is_visible(&btn1.w));
    expect(!ui_widget_is_visible(&in2.w));
    focus_check_active(test_loc_here(), p, nullptr);
    expect_null(p->focus);

    focus_check_cycle(test_loc_here(), p, false, true, p, &header.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &footer.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &header.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &footer.w);

    // Expanding section restores all widgets in original layout order.
    ui_node_visible(&p->layout, section, true);
    expect(ui_widget_is_visible(&in1.w));
    expect(ui_widget_is_visible(&btn1.w));
    expect(ui_widget_is_visible(&in2.w));

    focus_check_cycle(test_loc_here(), p, true, true, p, &in2.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &btn1.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, true, true, p, &header.w);

    ui_panel_free(p);
    ui_test_end();
}

static void t_focus_disabled_widgets(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(180, 180), "dis");
    require_not_null(p);

    struct ui_input header = ui_input();
    struct ui_input in1 = ui_input();
    struct ui_button btn1 = ui_button(.text = "mid");
    struct ui_input in2 = ui_input();
    struct ui_button footer = ui_button(.text = "ok");

    ui_layout_build(p) {
        ui_item(&header);
        ui_item(&in1);
        ui_item(&btn1);
        ui_item(&in2);
        ui_item(&footer);
    }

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

    // Disabling all remaining widgets leaves no focusable widgets.
    ui_widget_disable(&header);
    ui_widget_disable(&in2);
    ui_widget_disable(&footer);
    focus_check_cycle(test_loc_here(), p, false, false, p, nullptr);
    focus_check_cycle(test_loc_here(), p, true, false, p, nullptr);

    // Re-enabling restores full cycling order.
    ui_widget_enable(&header);
    ui_widget_enable(&in1);
    ui_widget_enable(&btn1);
    ui_widget_enable(&in2);
    ui_widget_enable(&footer);
    focus_check_cycle(test_loc_here(), p, false, true, p, &header.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &btn1.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &in2.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &footer.w);

    // If p->focus became disabled while panel was hidden, panel_acquire clears it.
    ui_panel_hide(p);
    footer.w.disabled = true;
    ui_panel_show(p);
    focus_check_active(test_loc_here(), p, nullptr);
    expect_null(p->focus);

    ui_panel_free(p);
    ui_test_end();
}

static void t_focus_rebuild_detach_and_cycle(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(180, 180), "rebuild");
    require_not_null(p);

    struct ui_button b1 = ui_button(.text = "b1");
    struct ui_button b2 = ui_button(.text = "b2");
    struct ui_button b3 = ui_button(.text = "b3");

    ui_node box = ui_node_nil;
    ui_layout_build(p) {
        ui_col(.gap = 4, .handle = &box) {
            ui_item(&b1);
        }
        ui_item(&b2);
    }

    ui_panel_focus(p);
    ui_focus_acquire(p, &b1.w);
    focus_check_active(test_loc_here(), p, &b1.w);

    // Emptying first box detaches b1 and clears its focus/panel links.
    ui_layout_rebuild(&p->layout, box) {}
    expect_null(b1.w.tree);
    expect_null(b1.w.panel);
    expect_eq(b1.w.node, ui_node_nil);
    focus_check_active(test_loc_here(), p, nullptr);
    focus_check_cycle(test_loc_here(), p, false, true, p, &b2.w);

    // Repopulating the empty first box puts b3 ahead of tail b2 in layout cycle order.
    ui_layout_rebuild(&p->layout, box) {
        ui_item(&b3);
    }
    ui_focus_reset();
    ui_panel_focus(p);
    focus_check_cycle(test_loc_here(), p, false, true, p, &b3.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &b2.w);
    focus_check_cycle(test_loc_here(), p, false, true, p, &b3.w);

    ui_button_free(&b1);
    ui_panel_free(p);
    ui_test_end();
}


constexpr size_t focus_fuzz_max_panels = 4;
constexpr size_t focus_fuzz_max_widgets = 14;
constexpr size_t focus_fuzz_max_boxes = 3;

enum focus_fuzz_kind : uint8_t
{
    focus_fuzz_kind_none = 0,
    focus_fuzz_kind_input,
    focus_fuzz_kind_button,
    focus_fuzz_kind_section,
    focus_fuzz_kind_label,
    focus_fuzz_kind_sep,
    focus_fuzz_kind_progress,
};

struct focus_fuzz_box
{
    ui_node node;
    enum ui_node_kind kind;
    int parent_box;
    int sec_wi;
    bool hidden;
};

struct focus_fuzz_panel
{
    struct ui_panel *ptr;
    enum ui_panel_kind kind;
    bool shown;
    int focus;
    size_t reg[focus_fuzz_max_widgets];
    size_t reg_len;
    struct focus_fuzz_box boxes[focus_fuzz_max_boxes];
    size_t box_len;
};

struct focus_fuzz_widget
{
    enum focus_fuzz_kind kind;
    union
    {
        struct ui_input in;
        struct ui_button btn;
        struct ui_section sec;
        struct ui_label lbl;
        struct ui_sep sep;
        struct ui_progress prog;
    } u;
    int owner;
    int box_ix;
    bool enabled;
    bool vis_self;
    bool tabbable;
    bool sec_open;
};

struct focus_fuzz_popup
{
    bool open;
    struct rect bounds;
};

struct focus_fuzz_state
{
    struct focus_fuzz_panel panels[focus_fuzz_max_panels];
    struct focus_fuzz_widget widgets[focus_fuzz_max_widgets];
    int active_panel;
    int active_elem;

    struct ui_dialog *modal_dlg;
    bool modal_open;
    bool popup_above_modal;
    int modal_saved_panel;
    int modal_saved_elem;

    struct focus_fuzz_popup popup;
};

static struct ui_widget *focus_fuzz_widget_ptr(struct focus_fuzz_widget *slot)
{
    switch (slot->kind)
    {
    case focus_fuzz_kind_input:    { return &slot->u.in.w; }
    case focus_fuzz_kind_button:   { return &slot->u.btn.w; }
    case focus_fuzz_kind_section:  { return &slot->u.sec.w; }
    case focus_fuzz_kind_label:    { return &slot->u.lbl.w; }
    case focus_fuzz_kind_sep:      { return &slot->u.sep.w; }
    case focus_fuzz_kind_progress: { return &slot->u.prog.w; }
    default:                       { return nullptr; }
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

static bool focus_fuzz_widget_visible(
        const struct focus_fuzz_state *s, size_t wi)
{
    const struct focus_fuzz_widget *mw = &s->widgets[wi];
    if (mw->kind == focus_fuzz_kind_none || !mw->vis_self) return false;
    if (mw->owner < 0) return true;

    const struct focus_fuzz_panel *p = &s->panels[mw->owner];
    int b = mw->box_ix;
    while (b >= 0 && (size_t) b < p->box_len) {
        if (p->boxes[b].hidden) return false;
        b = p->boxes[b].parent_box;
    }
    return true;
}

static bool focus_fuzz_widget_active(
        const struct focus_fuzz_state *s, size_t wi)
{
    const struct focus_fuzz_widget *mw = &s->widgets[wi];
    if (mw->kind == focus_fuzz_kind_none || !mw->enabled) return false;
    return focus_fuzz_widget_visible(s, wi);
}

static bool focus_fuzz_widget_tabbable(
        const struct focus_fuzz_state *s, size_t wi)
{
    return s->widgets[wi].tabbable && focus_fuzz_widget_active(s, wi);
}

static void focus_fuzz_clear(struct focus_fuzz_state *s, int wi)
{
    if (wi < 0) return;

    for (size_t pi = 0; pi < focus_fuzz_max_panels; ++pi) {
        if (s->panels[pi].ptr && s->panels[pi].focus == wi)
            s->panels[pi].focus = -1;
    }

    if (s->active_elem == wi)
        s->active_elem = -1;
}

static void focus_fuzz_scrub_inactive(struct focus_fuzz_state *s)
{
    for (size_t wi = 0; wi < focus_fuzz_max_widgets; ++wi) {
        if (s->widgets[wi].kind == focus_fuzz_kind_none) continue;
        if (!focus_fuzz_widget_active(s, wi))
            focus_fuzz_clear(s, (int) wi);
    }
}

static bool focus_fuzz_box_in_subtree(
        const struct focus_fuzz_panel *p, int box_ix, int root_box)
{
    int b = box_ix;
    while (b >= 0 && (size_t) b < p->box_len) {
        if (b == root_box) return true;
        b = p->boxes[b].parent_box;
    }
    return false;
}

static void focus_fuzz_emit_box_widgets(
        struct focus_fuzz_state *s, size_t pi, int box_ix)
{
    struct focus_fuzz_panel *p = &s->panels[pi];
    for (size_t i = 0; i < p->reg_len; ++i) {
        size_t wi = p->reg[i];
        struct focus_fuzz_widget *mw = &s->widgets[wi];
        if (mw->box_ix != box_ix) continue;
        struct ui_widget *w = focus_fuzz_widget_ptr(mw);
        if (mw->kind == focus_fuzz_kind_section)
            ui_builder_item(w, (struct ui_item_opts) { .align = ui_align_stretch });
        else
            ui_item(w);
        if (!mw->vis_self && w->tree && w->node != ui_node_nil)
            ui_node_visible(w->tree, w->node, false);
    }
}

static void focus_fuzz_emit_inner_box(
        struct focus_fuzz_state *s, size_t pi, const struct focus_fuzz_box *b1, ui_node *h1)
{
    if (b1->kind == ui_node_row) {
        ui_row(.gap = 4, .hidden = b1->hidden, .handle = h1) {
            focus_fuzz_emit_box_widgets(s, pi, 1);
        }
    }
    else {
        ui_grid(2, .gap = 4, .hidden = b1->hidden, .handle = h1) {
            focus_fuzz_emit_box_widgets(s, pi, 1);
        }
    }
}

static void focus_fuzz_emit_tail(
        struct focus_fuzz_state *s, size_t pi, size_t split1, int sec_wi, int sec_box)
{
    struct focus_fuzz_panel *p = &s->panels[pi];
    for (size_t i = split1; i < p->reg_len; ++i) {
        size_t wi = p->reg[i];
        if (sec_wi >= 0 && (int) wi == sec_wi) {
            struct ui_section *sec = &s->widgets[wi].u.sec;
            ui_section(sec, .gap = 4) {
                focus_fuzz_emit_box_widgets(s, pi, sec_box);
            }
            p->boxes[sec_box].node = sec->content;
            if (!s->widgets[wi].vis_self && sec->w.tree && sec->w.node != ui_node_nil)
                ui_node_visible(sec->w.tree, sec->w.node, false);
            break;
        }
        if (s->widgets[wi].box_ix == -1) {
            struct ui_widget *w = focus_fuzz_widget_ptr(&s->widgets[wi]);
            ui_item(w);
            if (!s->widgets[wi].vis_self && w->tree && w->node != ui_node_nil)
                ui_node_visible(w->tree, w->node, false);
        }
    }
}

static void focus_fuzz_rebuild_panel(
        struct test_fuzz *fz, struct focus_fuzz_state *s, size_t pi)
{
    struct focus_fuzz_panel *p = &s->panels[pi];
    if (!p->ptr) return;

    if (p->ptr->layout.nodes.len) {
        ui_layout_deactivate(&p->ptr->layout);
        p->focus = -1;
        if (s->active_panel == (int) pi)
            s->active_elem = -1;
    }

    p->box_len = 0;
    for (size_t i = 0; i < p->reg_len; ++i)
        s->widgets[p->reg[i]].box_ix = -1;

    if (p->reg_len < 2 || !fz || !test_fuzz_chance(fz, 2, 3)) {
        ui_layout_build(p->ptr) {
            focus_fuzz_emit_box_widgets(s, pi, -1);
        }
        focus_fuzz_scrub_inactive(s);
        return;
    }

    size_t split0 = p->reg_len / 2;
    size_t split1 = (p->reg_len > 3) ? (split0 + 1) : p->reg_len;
    int sec_wi = -1;
    for (size_t i = split1; i < p->reg_len; ++i) {
        if (s->widgets[p->reg[i]].kind == focus_fuzz_kind_section) {
            sec_wi = (int) p->reg[i];
            break;
        }
    }

    p->boxes[0] = (struct focus_fuzz_box) {
        .node = ui_node_nil,
        .kind = test_fuzz_bool(fz) ? ui_node_col : ui_node_row,
        .parent_box = -1,
        .sec_wi = -1,
        .hidden = test_fuzz_chance(fz, 1, 5),
    };
    p->boxes[1] = (struct focus_fuzz_box) {
        .node = ui_node_nil,
        .kind = test_fuzz_bool(fz) ? ui_node_row : ui_node_grid,
        .parent_box = 0,
        .sec_wi = -1,
        .hidden = test_fuzz_chance(fz, 1, 5),
    };
    p->box_len = 2;

    for (size_t i = 0; i < split0; ++i) s->widgets[p->reg[i]].box_ix = 0;
    for (size_t i = split0; i < split1; ++i) s->widgets[p->reg[i]].box_ix = 1;

    int sec_box = -1;
    if (sec_wi >= 0) {
        sec_box = (int) p->box_len++;
        p->boxes[sec_box] = (struct focus_fuzz_box) {
            .node = ui_node_nil, .kind = ui_node_col,
            .parent_box = -1, .sec_wi = sec_wi,
            .hidden = !s->widgets[sec_wi].sec_open,
        };
        bool after_sec = false;
        for (size_t i = split1; i < p->reg_len; ++i) {
            if ((int) p->reg[i] == sec_wi) after_sec = true;
            else if (after_sec) s->widgets[p->reg[i]].box_ix = sec_box;
        }
    }

    ui_layout_build(p->ptr) {
        if (p->boxes[0].kind == ui_node_col) {
            ui_col(.gap = 4, .hidden = p->boxes[0].hidden, .handle = &p->boxes[0].node) {
                focus_fuzz_emit_box_widgets(s, pi, 0);
                focus_fuzz_emit_inner_box(s, pi, &p->boxes[1], &p->boxes[1].node);
            }
        }
        else {
            ui_row(.gap = 4, .hidden = p->boxes[0].hidden, .handle = &p->boxes[0].node) {
                focus_fuzz_emit_box_widgets(s, pi, 0);
                focus_fuzz_emit_inner_box(s, pi, &p->boxes[1], &p->boxes[1].node);
            }
        }
        focus_fuzz_emit_tail(s, pi, split1, sec_wi, sec_box);
    }

    focus_fuzz_scrub_inactive(s);
}

static void focus_fuzz_free_widget_slot(struct focus_fuzz_widget *mw)
{
    switch (mw->kind)
    {
    case focus_fuzz_kind_input:    { ui_input_free(&mw->u.in); break; }
    case focus_fuzz_kind_button:   { ui_button_free(&mw->u.btn); break; }
    case focus_fuzz_kind_section:  { ui_section_free(&mw->u.sec); break; }
    case focus_fuzz_kind_label:    { ui_label_free(&mw->u.lbl); break; }
    case focus_fuzz_kind_sep:      { ui_sep_free(&mw->u.sep); break; }
    case focus_fuzz_kind_progress: { ui_progress_free(&mw->u.prog); break; }
    default:                       { break; }
    }
    *mw = (struct focus_fuzz_widget) { .owner = -1, .box_ix = -1 };
}

static void focus_fuzz_detach_widget(struct focus_fuzz_state *s, size_t wi)
{
    struct focus_fuzz_widget *mw = &s->widgets[wi];
    if (mw->owner < 0) return;

    size_t pi = (size_t) mw->owner;
    struct focus_fuzz_panel *p = &s->panels[pi];
    size_t dst = 0;
    for (size_t i = 0; i < p->reg_len; ++i) {
        if (p->reg[i] != wi)
            p->reg[dst++] = p->reg[i];
    }
    p->reg_len = dst;

    struct ui_widget *w = focus_fuzz_widget_ptr(mw);
    if (w) {
        w->tree = nullptr;
        w->panel = nullptr;
        w->node = ui_node_nil;
    }
    mw->owner = -1;
    mw->box_ix = -1;
    focus_fuzz_rebuild_panel(nullptr, s, pi);
}

static void focus_fuzz_free_panel(struct focus_fuzz_state *s, size_t pi)
{
    struct focus_fuzz_panel *p = &s->panels[pi];
    if (!p->ptr) return;

    ui_panel_free(p->ptr);

    for (size_t i = 0; i < p->reg_len; ++i) {
        size_t wi = p->reg[i];
        focus_fuzz_clear(s, (int) wi);
        s->widgets[wi] = (struct focus_fuzz_widget) { .owner = -1, .box_ix = -1 };
    }

    if (s->active_panel == (int) pi) {
        s->active_panel = -1;
        s->active_elem = -1;
    }
    if (s->modal_saved_panel == (int) pi) {
        s->modal_saved_panel = -1;
        s->modal_saved_elem = -1;
    }

    *p = (struct focus_fuzz_panel) { .focus = -1 };
}

static void focus_fuzz_free_widget(struct focus_fuzz_state *s, size_t wi)
{
    struct focus_fuzz_widget *w = &s->widgets[wi];
    if (w->kind == focus_fuzz_kind_none) return;

    focus_fuzz_detach_widget(s, wi);
    focus_fuzz_clear(s, (int) wi);
    if (s->modal_saved_elem == (int) wi) s->modal_saved_elem = -1;
    focus_fuzz_free_widget_slot(w);
}

static void focus_fuzz_set_disabled(
        struct focus_fuzz_state *s, size_t wi, bool disabled)
{
    s->widgets[wi].enabled = !disabled;
    if (disabled) focus_fuzz_clear(s, (int) wi);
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
    if (s->active_panel == (int) pi && cur >= 0 && s->widgets[cur].owner == (int) pi) {
        size_t cur_pos = 0;
        bool cur_seen = false;
        for (; cur_pos < p->reg_len; ++cur_pos) {
            if (p->reg[cur_pos] == (size_t) cur) {
                cur_seen = focus_fuzz_widget_tabbable(s, (size_t) cur);
                break;
            }
        }

        if (cur_seen) {
            for (size_t step = 1; step < p->reg_len; ++step) {
                size_t idx = reverse
                    ? (cur_pos + p->reg_len - step) % p->reg_len
                    : (cur_pos + step) % p->reg_len;
                size_t cand = p->reg[idx];
                if (focus_fuzz_widget_tabbable(s, cand)) {
                    p->focus = (int) cand;
                    s->active_panel = (int) pi;
                    s->active_elem = (int) cand;
                    return true;
                }
            }
            p->focus = (int) cur;
            s->active_panel = (int) pi;
            s->active_elem = (int) cur;
            return true;
        }
    }

    for (size_t step = 0; step < p->reg_len; ++step) {
        size_t idx = reverse ? (p->reg_len - 1 - step) : step;
        size_t cand = p->reg[idx];
        if (focus_fuzz_widget_tabbable(s, cand)) {
            p->focus = (int) cand;
            s->active_panel = (int) pi;
            s->active_elem = (int) cand;
            return true;
        }
    }

    if (s->active_panel == (int) pi && cur >= 0 && !focus_fuzz_widget_active(s, (size_t) cur)) {
        p->focus = -1;
        s->active_elem = -1;
    }
    return false;
}

static void focus_fuzz_activate_panel(struct focus_fuzz_state *s, int pi)
{
    struct focus_fuzz_panel *mp = &s->panels[pi];
    if (mp->focus >= 0 && !focus_fuzz_widget_active(s, (size_t) mp->focus))
        mp->focus = -1;
    s->active_panel = pi;
    s->active_elem = mp->focus;
}

static void focus_fuzz_modal_finish_shadow(struct focus_fuzz_state *s)
{
    s->modal_open = false;
    int sp = s->modal_saved_panel;
    int se = s->modal_saved_elem;
    s->modal_saved_panel = -1;
    s->modal_saved_elem = -1;

    if (sp < 0) {
        s->active_panel = -1;
        if (se >= 0 && s->widgets[se].owner < 0 && focus_fuzz_widget_active(s, (size_t) se))
            s->active_elem = se;
        else
            s->active_elem = -1;
        return;
    }

    if (!s->panels[sp].ptr || !s->panels[sp].shown) {
        s->active_panel = -1;
        s->active_elem = -1;
        return;
    }

    focus_fuzz_activate_panel(s, sp);

    if (se >= 0 && s->widgets[se].owner == sp && focus_fuzz_widget_active(s, (size_t) se)) {
        s->panels[sp].focus = se;
        s->active_elem = se;
    }
}

static void focus_fuzz_sync_modal_close(struct focus_fuzz_state *s)
{
    if (s->modal_open && !ui_dialog_is_open(s->modal_dlg)) {
        (void) ui_dialog_event(s->modal_dlg);
        focus_fuzz_modal_finish_shadow(s);
    }
}

static void focus_fuzz_popup_dismiss(void *ctx)
{
    struct focus_fuzz_popup *pop = ctx;
    pop->open = false;
}

static struct rect focus_fuzz_popup_bounds(void *ctx)
{
    const struct focus_fuzz_popup *pop = ctx;
    return pop->open ? pop->bounds : rect_nil();
}

static const struct ui_overlay_ops focus_fuzz_popup_ops = {
    .dismiss = focus_fuzz_popup_dismiss,
    .bounds = focus_fuzz_popup_bounds,
};

static void focus_fuzz_check_panels_and_widgets(struct focus_fuzz_state *s)
{
    for (size_t pi = 0; pi < focus_fuzz_max_panels; ++pi) {
        struct focus_fuzz_panel *mp = &s->panels[pi];
        struct ui_panel *p = mp->ptr;
        if (!p) continue;

        expect(ui_widget_valid(&p->w));
        expect_eq(p->visible, mp->shown);

        void *exp_pfocus = mp->focus >= 0
            ? focus_fuzz_widget_ptr(&s->widgets[mp->focus])
            : nullptr;
        expect_eq(p->focus, exp_pfocus);

        if (p->focus) {
            int fwi = focus_fuzz_find_widget(s, p->focus);
            expect_ge(fwi, 0);
            if (fwi >= 0) expect_eq(s->widgets[fwi].owner, (int) pi);
        }

        for (size_t idx = 0; idx < mp->reg_len; ++idx) {
            struct ui_widget *w = focus_fuzz_widget_ptr(&s->widgets[mp->reg[idx]]);
            expect_not_null(w);
            if (!w) continue;
            expect(ui_focus_elem_exists(p, w));
            expect_eq(w->panel, p);
        }
    }

    for (size_t wi = 0; wi < focus_fuzz_max_widgets; ++wi) {
        struct focus_fuzz_widget *mw = &s->widgets[wi];
        if (mw->kind == focus_fuzz_kind_none) continue;

        struct ui_widget *w = focus_fuzz_widget_ptr(mw);
        expect_not_null(w);
        if (!w) continue;
        expect(ui_widget_valid(w));
        expect_eq((bool) !w->disabled, mw->enabled);
        expect_eq(ui_widget_is_visible(w), focus_fuzz_widget_visible(s, wi));
        struct ui_panel *exp_owner = mw->owner >= 0 ? s->panels[mw->owner].ptr : nullptr;
        expect_eq(w->panel, exp_owner);
    }
}

static void focus_fuzz_check_invariants(
        struct test_loc loc, struct focus_fuzz_state *s)
{
    test_scope_push(loc, "active=(%d,%d) modal=%d popup=%d",
                    s->active_panel, s->active_elem, s->modal_open, s->popup.open);

    ui_test_check_globals(loc);
    expect_eq(ui_overlay_has_modal(), s->modal_open);
    expect_eq(ui_overlay_has(&s->popup), s->popup.open);
    expect_eq(ui_overlay_active(), (bool) (s->modal_open || s->popup.open));

    if (s->modal_open) {
        struct ui_panel *mp = ui_dialog_panel(s->modal_dlg);
        if (!s->popup.open || !s->popup_above_modal) {
            expect_eq(ui_focus_panel(), mp);
            expect(!ui_overlay_blocks_panel(ui_focus_panel()));
        }
        for (size_t pi = 0; pi < focus_fuzz_max_panels; ++pi) {
            if (s->panels[pi].ptr)
                expect(ui_overlay_blocks_panel(s->panels[pi].ptr));
        }
    }
    else {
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
                expect_not_null(s->panels[ow].ptr);
                expect(s->panels[ow].shown);
                expect_eq(ui_focus_panel(), s->panels[ow].ptr);
            }
        }
    }

    focus_fuzz_check_panels_and_widgets(s);
    test_scope_pop();
}

static void focus_fuzz_op_panel_alloc(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    if (s->modal_open) return;
    int pi = focus_fuzz_pick_panel(fz, s, false);
    if (pi < 0) return;

    struct dim d = make_dim(180, 180);
    struct focus_fuzz_panel *mp = &s->panels[pi];
    switch (test_fuzz_range(fz, 0, 2))
    {
    case 0: {
        mp->kind = ui_panel_title;
        mp->ptr = ui_panel_alloc_title(d, "p");
        break;
    }
    case 1: {
        mp->kind = ui_panel_framed;
        mp->ptr = ui_panel_alloc_framed(d, "pf");
        break;
    }
    default: {
        mp->kind = ui_panel_menu;
        mp->ptr = ui_panel_alloc_menu(d);
        break;
    }
    }
    expect_not_null(mp->ptr);
    mp->shown = true;
    mp->focus = -1;
    mp->reg_len = 0;
    mp->box_len = 0;
}

static void focus_fuzz_op_panel_free(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    int pi = focus_fuzz_pick_panel(fz, s, true);
    if (pi >= 0) focus_fuzz_free_panel(s, (size_t) pi);
}

static void focus_fuzz_op_panel_state(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    int pi = focus_fuzz_pick_panel(fz, s, true);
    if (pi < 0) return;

    struct focus_fuzz_panel *mp = &s->panels[pi];
    struct ui_panel *p = mp->ptr;
    uint64_t act = test_fuzz_range(fz, 0, 4);
    if (s->modal_open && act != 1 && act != 4) act = 4;

    switch (act)
    {
    case 0: {
        ui_panel_show(p);
        mp->shown = true;
        if (mp->kind != ui_panel_menu && !ui_overlay_blocks_panel(p))
            focus_fuzz_activate_panel(s, pi);
        break;
    }
    case 1: {
        ui_panel_hide(p);
        mp->shown = false;
        mp->focus = -1;
        if (s->active_panel == pi) {
            s->active_panel = -1;
            s->active_elem = -1;
        }
        break;
    }
    case 2: {
        ui_panel_focus(p);
        if (mp->kind != ui_panel_menu && mp->shown && !ui_overlay_blocks_panel(p))
            focus_fuzz_activate_panel(s, pi);
        break;
    }
    case 3: {
        ui_focus_panel_release(p);
        if (s->active_panel == pi) {
            s->active_panel = -1;
            s->active_elem = -1;
        }
        break;
    }
    default: {
        render_clear();
        ui_panel_render(p, make_rect(10, 10, 180, 180));
        ui_test_check_render_flush(test_loc_here());
        break;
    }
    }
}

static void focus_fuzz_op_widget_alloc(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    if (s->modal_open) return;
    int wi = focus_fuzz_pick_widget(fz, s, false);
    if (wi < 0) return;

    struct focus_fuzz_widget *mw = &s->widgets[wi];
    int pi = test_fuzz_chance(fz, 3, 4) ? focus_fuzz_pick_panel(fz, s, true) : -1;

    *mw = (struct focus_fuzz_widget) {
        .owner = -1,
        .box_ix = -1,
        .enabled = true,
        .vis_self = true,
    };

    switch (test_fuzz_range(fz, 0, 5))
    {
    case 0: {
        mw->kind = focus_fuzz_kind_input;
        mw->u.in = ui_input();
        mw->tabbable = true;
        break;
    }
    case 1: {
        mw->kind = focus_fuzz_kind_button;
        mw->u.btn = ui_button(.text = "b");
        mw->tabbable = true;
        break;
    }
    case 2: {
        mw->kind = focus_fuzz_kind_section;
        mw->sec_open = test_fuzz_bool(fz);
        mw->u.sec = ui_section_w(.text = "sec", .open = mw->sec_open);
        mw->tabbable = true;
        break;
    }
    case 3: {
        mw->kind = focus_fuzz_kind_label;
        mw->u.lbl = ui_label(.text = "lbl");
        mw->tabbable = false;
        break;
    }
    case 4: {
        mw->kind = focus_fuzz_kind_sep;
        mw->u.sep = ui_sep(.orient = ui_sep_auto);
        mw->tabbable = false;
        break;
    }
    default: {
        mw->kind = focus_fuzz_kind_progress;
        mw->u.prog = ui_progress(.value = 0.5f);
        mw->tabbable = false;
        break;
    }
    }

    if (pi >= 0) {
        mw->owner = pi;
        s->panels[pi].reg[s->panels[pi].reg_len++] = (size_t) wi;
        focus_fuzz_rebuild_panel(fz, s, (size_t) pi);
    }
}

static void focus_fuzz_op_widget_free(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    int wi = focus_fuzz_pick_widget(fz, s, true);
    if (wi >= 0) focus_fuzz_free_widget(s, (size_t) wi);
}

static bool focus_fuzz_toggle_box(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    int pi = focus_fuzz_pick_panel(fz, s, true);
    if (pi < 0 || s->panels[pi].box_len == 0) return false;

    size_t bi = test_fuzz_index(fz, s->panels[pi].box_len);
    struct focus_fuzz_box *b = &s->panels[pi].boxes[bi];
    bool vis = test_fuzz_bool(fz);
    if (b->sec_wi >= 0) {
        s->widgets[b->sec_wi].sec_open = vis;
        ui_section_set_open(&s->widgets[b->sec_wi].u.sec, vis);
    }
    else if (b->node != ui_node_nil) {
        ui_node_visible(&s->panels[pi].ptr->layout, b->node, vis);
    }
    b->hidden = !vis;
    focus_fuzz_scrub_inactive(s);
    return true;
}

static void focus_fuzz_toggle_section(
        struct test_fuzz *fz, struct focus_fuzz_state *s, size_t wi)
{
    struct focus_fuzz_widget *mw = &s->widgets[wi];
    if (mw->kind != focus_fuzz_kind_section) return;

    bool open = test_fuzz_bool(fz);
    mw->sec_open = open;
    ui_section_set_open(&mw->u.sec, open);
    if (mw->owner >= 0) {
        struct focus_fuzz_panel *p = &s->panels[mw->owner];
        for (size_t bi = 0; bi < p->box_len; ++bi) {
            if (p->boxes[bi].sec_wi == (int) wi)
                p->boxes[bi].hidden = !open;
        }
    }
    focus_fuzz_scrub_inactive(s);
}

static void focus_fuzz_op_widget_flags(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    if (test_fuzz_chance(fz, 1, 4) && focus_fuzz_toggle_box(fz, s)) return;

    int wi = focus_fuzz_pick_widget(fz, s, true);
    if (wi < 0) return;

    struct focus_fuzz_widget *mw = &s->widgets[wi];
    struct ui_widget *w = focus_fuzz_widget_ptr(mw);
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: {
        ui_widget_enable(w);
        focus_fuzz_set_disabled(s, (size_t) wi, false);
        break;
    }
    case 1: {
        ui_widget_disable(w);
        focus_fuzz_set_disabled(s, (size_t) wi, true);
        break;
    }
    case 2: {
        bool vis = test_fuzz_bool(fz);
        ui_widget_visible(w, vis);
        if (mw->owner >= 0) mw->vis_self = vis;
        focus_fuzz_scrub_inactive(s);
        break;
    }
    default: {
        focus_fuzz_toggle_section(fz, s, (size_t) wi);
        break;
    }
    }
}

static void focus_fuzz_op_layout_rebuild(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    int pi = focus_fuzz_pick_panel(fz, s, true);
    if (pi < 0) return;

    struct focus_fuzz_panel *p = &s->panels[pi];
    if (p->box_len == 0 || p->boxes[0].node == ui_node_nil) {
        focus_fuzz_rebuild_panel(fz, s, (size_t) pi);
        return;
    }

    size_t dst = 0;
    for (size_t i = 0; i < p->reg_len; ++i) {
        size_t wi = p->reg[i];
        if (focus_fuzz_box_in_subtree(p, s->widgets[wi].box_ix, 0)) {
            focus_fuzz_clear(s, (int) wi);
            if (s->modal_saved_elem == (int) wi) s->modal_saved_elem = -1;
            focus_fuzz_free_widget_slot(&s->widgets[wi]);
        }
        else {
            p->reg[dst++] = wi;
        }
    }
    p->reg_len = dst;

    size_t added[focus_fuzz_max_widgets] = {0};
    size_t added_len = 0;
    for (size_t wi = 0; wi < focus_fuzz_max_widgets && added_len < 2; ++wi) {
        struct focus_fuzz_widget *mw = &s->widgets[wi];
        if (mw->kind != focus_fuzz_kind_none && mw->owner < 0 &&
            s->active_elem != (int) wi && test_fuzz_bool(fz)) {
            mw->owner = pi;
            mw->box_ix = 0;
            added[added_len++] = wi;
        }
    }

    if (added_len) {
        // boxes[0].node is always the first child of root, before tail widgets.
        memmove(&p->reg[added_len], &p->reg[0], p->reg_len * sizeof(p->reg[0]));
        for (size_t i = 0; i < added_len; ++i)
            p->reg[i] = added[i];
        p->reg_len += added_len;
    }

    ui_layout_rebuild(&p->ptr->layout, p->boxes[0].node) {
        focus_fuzz_emit_box_widgets(s, (size_t) pi, 0);
    }
    p->boxes[1] = (struct focus_fuzz_box) { .node = ui_node_nil, .parent_box = -1, .sec_wi = -1 };
    focus_fuzz_scrub_inactive(s);
}

static void focus_fuzz_op_focus(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    if (s->modal_open) return;

    if (test_fuzz_chance(fz, 1, 2)) {
        int wi = focus_fuzz_pick_widget(fz, s, true);
        if (wi < 0) return;

        struct focus_fuzz_widget *mw = &s->widgets[wi];
        struct ui_panel *p = mw->owner >= 0 ? s->panels[mw->owner].ptr : nullptr;
        ui_focus_acquire(p, focus_fuzz_widget_ptr(mw));
        if (focus_fuzz_widget_active(s, (size_t) wi)) {
            if (mw->owner >= 0) {
                s->panels[mw->owner].focus = wi;
                if (s->panels[mw->owner].shown) {
                    s->active_panel = mw->owner;
                    s->active_elem = wi;
                }
            }
            else {
                s->active_panel = -1;
                s->active_elem = wi;
            }
        }
        return;
    }

    if (test_fuzz_chance(fz, 1, 3)) {
        int pi = focus_fuzz_pick_panel(fz, s, true);
        if (pi >= 0) {
            ui_focus_panel_acquire(s->panels[pi].ptr);
            if (s->panels[pi].shown)
                focus_fuzz_activate_panel(s, pi);
        }
        return;
    }

    if (test_fuzz_chance(fz, 1, 6)) {
        ui_focus_clear(nullptr);
        return;
    }
    int wi = focus_fuzz_pick_widget(fz, s, true);
    if (wi >= 0) {
        ui_focus_clear(focus_fuzz_widget_ptr(&s->widgets[wi]));
        focus_fuzz_clear(s, wi);
    }
}

static void focus_fuzz_op_cycle(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    int pi = focus_fuzz_pick_panel(fz, s, true);
    if (pi < 0) return;

    struct focus_fuzz_panel *mp = &s->panels[pi];
    bool reverse = test_fuzz_bool(fz);

    if (s->modal_open || s->popup.open || test_fuzz_bool(fz)) {
        enum ev_mods mods = reverse ? ev_mods_shift : ev_mods_nil;
        ev_inject_key(ev_key_tab, ev_state_down, mods);
        enum ui_panel_ev ev = ui_panel_event(mp->ptr);
        bool blocked = !mp->shown || ui_overlay_blocks_panel(mp->ptr);
        if (blocked) {
            expect_eq(ev, ui_panel_ev_skip);
        }
        else if (mp->kind != ui_panel_menu && s->active_panel == pi) {
            bool cycled = focus_fuzz_model_cycle(s, (size_t) pi, reverse);
            expect_eq((bool) (ev_next_key(nullptr) == nullptr), cycled);
        }
        ui_panel_event_consume(mp->ptr);
        ev_inject_reset();
        return;
    }

    bool got = ui_focus_cycle(mp->ptr, reverse);
    bool exp = focus_fuzz_model_cycle(s, (size_t) pi, reverse);
    expect_eq(got, exp);
}

static void focus_fuzz_op_overlay(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 4))
    {
    case 0: {
        if (!s->modal_open) {
            s->modal_saved_panel = s->active_panel;
            s->modal_saved_elem = s->active_elem;
            ui_dialog_open(s->modal_dlg);
            s->modal_open = ui_dialog_is_open(s->modal_dlg);
            s->popup_above_modal = false;
            expect(s->modal_open);
        }
        break;
    }
    case 1: {
        if (s->modal_open) {
            ui_dialog_close(s->modal_dlg);
            s->popup.open = ui_overlay_has(&s->popup);
            s->popup_above_modal = false;
            focus_fuzz_modal_finish_shadow(s);
        }
        break;
    }
    case 2: {
        if (!s->popup.open) {
            s->popup.bounds = make_rect(100, 100, 120, 80);
            s->popup.open = ui_overlay_push(
                    ui_overlay_popup, &focus_fuzz_popup_ops, &s->popup, nullptr);
            s->popup_above_modal = s->modal_open;
            expect(s->popup.open);
        }
        else {
            ui_overlay_pop(&s->popup);
            s->popup.open = false;
            s->popup_above_modal = false;
            focus_fuzz_sync_modal_close(s);
        }
        break;
    }
    case 3: {
        if (!s->modal_open && !s->popup.open) break;
        if (test_fuzz_bool(fz)) {
            ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
            ui_overlay_event();
            ev_inject_reset();
            if (s->popup.open && !ui_overlay_has(&s->popup)) {
                s->popup.open = false;
                s->popup_above_modal = false;
            }
            focus_fuzz_sync_modal_close(s);
        }
        else if (s->modal_open && (!s->popup.open || !s->popup_above_modal)) {
            enum ev_mods mods = test_fuzz_bool(fz) ? ev_mods_shift : ev_mods_nil;
            ev_inject_key(ev_key_tab, ev_state_down, mods);
            ui_overlay_event();
            ev_inject_reset();
            struct ui_panel *mp = ui_dialog_panel(s->modal_dlg);
            expect_eq(ui_focus_panel(), mp);
            expect(!ui_overlay_blocks_panel(mp));
        }
        break;
    }
    default: {
        render_clear();
        ui_overlay_render();
        ui_test_check_render_flush(test_loc_here());
        break;
    }
    }
}

static void focus_fuzz_op_reset(struct test_fuzz *, struct focus_fuzz_state *s)
{
    if (s->modal_open) {
        ui_dialog_close(s->modal_dlg);
        s->popup.open = ui_overlay_has(&s->popup);
        s->popup_above_modal = false;
        focus_fuzz_modal_finish_shadow(s);
        return;
    }
    ui_focus_reset();
    s->active_panel = -1;
    s->active_elem = -1;
    for (size_t pi = 0; pi < focus_fuzz_max_panels; ++pi)
        s->panels[pi].focus = -1;
}

static void focus_fuzz_teardown(
        struct test_fuzz *fz, struct focus_fuzz_state *s)
{
    if (s->popup.open) {
        ui_overlay_pop(&s->popup);
        s->popup.open = false;
    }
    if (s->modal_open) {
        ui_dialog_close(s->modal_dlg);
        focus_fuzz_modal_finish_shadow(s);
    }
    ui_dialog_free(s->modal_dlg);
    s->modal_dlg = nullptr;

    // Randomized teardown order to exercise arbitrary UAF/teardown sequences.
    size_t ids[focus_fuzz_max_panels + focus_fuzz_max_widgets] = {0};
    size_t count = 0;
    for (size_t pi = 0; pi < focus_fuzz_max_panels; ++pi)
        if (s->panels[pi].ptr) ids[count++] = pi;
    for (size_t wi = 0; wi < focus_fuzz_max_widgets; ++wi)
        if (s->widgets[wi].kind != focus_fuzz_kind_none)
            ids[count++] = focus_fuzz_max_panels + wi;

    test_fuzz_shuffle(fz, ids, count, sizeof(ids[0]));
    for (size_t i = 0; i < count; ++i) {
        size_t id = ids[i];
        if (id < focus_fuzz_max_panels) focus_fuzz_free_panel(s, id);
        else focus_fuzz_free_widget(s, id - focus_fuzz_max_panels);
    }

    ev_inject_reset();
    ui_tooltip_unset();
    render_clear();
    ui_test_check_teardown(test_loc_here());
}

static void t_focus_fuzz(void)
{
    static const test_fuzz_op_t(struct focus_fuzz_state) ops[] = {
        { 2, "panel_alloc",    focus_fuzz_op_panel_alloc },
        { 1, "panel_free",     focus_fuzz_op_panel_free },
        { 2, "panel_state",    focus_fuzz_op_panel_state },
        { 4, "widget_alloc",   focus_fuzz_op_widget_alloc },
        { 2, "widget_free",    focus_fuzz_op_widget_free },
        { 3, "widget_flags",   focus_fuzz_op_widget_flags },
        { 2, "layout_rebuild", focus_fuzz_op_layout_rebuild },
        { 4, "focus",          focus_fuzz_op_focus },
        { 4, "cycle",          focus_fuzz_op_cycle },
        { 3, "overlay",        focus_fuzz_op_overlay },
        { 1, "reset",          focus_fuzz_op_reset },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_focus_reset();
        ui_tooltip_unset();

        struct focus_fuzz_state s = {
            .active_panel = -1,
            .active_elem = -1,
            .modal_saved_panel = -1,
            .modal_saved_elem = -1,
            .modal_dlg = ui_dialog_alloc_confirm("Confirm", "Proceed?", "OK"),
        };
        require_not_null(s.modal_dlg);
        for (size_t i = 0; i < focus_fuzz_max_panels; ++i)
            s.panels[i].focus = -1;
        for (size_t i = 0; i < focus_fuzz_max_widgets; ++i) {
            s.widgets[i].owner = -1;
            s.widgets[i].box_ix = -1;
        }

        test_fuzz_steps(&fz, &s, ops, 16, 64, focus_fuzz_check_invariants);
        focus_fuzz_teardown(&fz, &s);
    }

    ui_test_end();
}

static void focus_check_wants_key(
        struct test_loc loc,
        uint16_t key,
        enum ev_state state,
        enum ev_mods mods,
        bool exp)
{
    test_scope_push(loc, "key=%u state=%u mods=0x%x exp=%d", key, state, mods, exp);
    struct ev_key ev = { .state = state, .mods = mods, .c = key };
    expect_eq(ui_focus_wants_key(&ev), exp);
    test_scope_pop();
}

static void t_focus_wants_key_and_flags(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 220), "fk");
    require_not_null(p);

    struct ui_input in = ui_input();
    struct ui_button btn = ui_button(.text = "OK");
    struct ui_checkbox cb = ui_checkbox(.text = "Check");
    struct ui_label lbl = ui_label(.text = "Info");
    struct ui_list list = ui_list();
    static const struct ui_table_col cols[] = { { .title = "A" } };
    struct ui_table table = ui_table(.cols = cols, .cols_len = 1);
    struct ui_tree tree = ui_tree();
    struct ui_tabs tabs = ui_tabs();
    struct ui_slider sl = ui_slider(.min = 0.0, .max = 10.0);
    struct ui_tile_grid grid = ui_tile_grid();

    expect(in.w.text_input && !in.w.nav_keys);
    expect(!btn.w.text_input && !btn.w.nav_keys && btn.w.tabbable);
    expect(!cb.w.text_input && !cb.w.nav_keys && cb.w.tabbable);
    expect(!lbl.w.text_input && !lbl.w.nav_keys && !lbl.w.tabbable);
    expect(list.w.nav_keys && !list.w.text_input);
    expect(table.w.nav_keys && !table.w.text_input);
    expect(tree.w.nav_keys && !tree.w.text_input);
    expect(tabs.w.nav_keys && !tabs.w.text_input);
    expect(sl.w.nav_keys && !sl.w.text_input);
    expect(grid.w.nav_keys && !grid.w.text_input && grid.w.tabbable);

    ui_layout_build(p) {
        ui_item(&in);
        ui_item(&btn);
        ui_item(&cb);
        ui_item(&lbl);
        ui_item(&list);
        ui_item(&table);
        ui_item(&tree);
        ui_item(&tabs);
        ui_item(&sl);
        ui_item(&grid);
    }

    // Null / unfocused checks.
    expect(!ui_focus_is_text_input());
    expect(!ui_focus_wants_key(nullptr));
    focus_check_wants_key(test_loc_here(), ev_key_tab, ev_state_down, ev_mods_nil, false);
    focus_check_wants_key(test_loc_here(), 'a', ev_state_down, ev_mods_nil, false);

    // Panel focused without element: Tab/Shift+Tab wanted, Ctrl+Tab not wanted.
    ui_panel_focus(p);
    expect(!ui_focus_is_text_input());
    focus_check_wants_key(test_loc_here(), ev_key_tab, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_tab, ev_state_down, ev_mods_shift, true);
    focus_check_wants_key(test_loc_here(), ev_key_tab, ev_state_down, ev_mods_ctrl, false);
    focus_check_wants_key(test_loc_here(), ev_key_space, ev_state_down, ev_mods_nil, false);

    // Text input focused.
    ui_focus_acquire(p, &in.w);
    expect(ui_focus_is_text_input());
    focus_check_wants_key(test_loc_here(), 'a', ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), 'a', ev_state_down, ev_mods_shift, true);
    focus_check_wants_key(test_loc_here(), 'a', ev_state_down, ev_mods_caps_lock, true);
    focus_check_wants_key(test_loc_here(), '/', ev_state_down, ev_mods_shift, true);
    focus_check_wants_key(test_loc_here(), '?', ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_space, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), 'a', ev_state_up, ev_mods_nil, false);

    focus_check_wants_key(test_loc_here(), ev_key_backspace, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_delete, ev_state_down, ev_mods_ctrl, true);
    focus_check_wants_key(test_loc_here(), ev_key_return, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_left, ev_state_repeat, ev_mods_shift, true);
    focus_check_wants_key(test_loc_here(), ev_key_home, ev_state_down, ev_mods_ctrl, true);
    focus_check_wants_key(test_loc_here(), ev_key_end, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_backspace, ev_state_down, ev_mods_alt, false);

    focus_check_wants_key(test_loc_here(), 'a', ev_state_down, ev_mods_ctrl, true);
    focus_check_wants_key(test_loc_here(), 'c', ev_state_down, ev_mods_ctrl | ev_mods_caps_lock, true);
    focus_check_wants_key(test_loc_here(), 'v', ev_state_down, ev_mods_ctrl, true);
    focus_check_wants_key(test_loc_here(), 'x', ev_state_down, ev_mods_ctrl, true);
    focus_check_wants_key(test_loc_here(), 'c', ev_state_down, ev_mods_ctrl | ev_mods_shift, false);
    focus_check_wants_key(test_loc_here(), 'c', ev_state_down, ev_mods_ctrl | ev_mods_alt, false);

    focus_check_wants_key(test_loc_here(), ev_key_escape, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_escape, ev_state_down, ev_mods_shift, false);

    focus_check_wants_key(test_loc_here(), ev_key_f1, ev_state_down, ev_mods_nil, false);
    focus_check_wants_key(test_loc_here(), ev_key_f12, ev_state_down, ev_mods_nil, false);
    focus_check_wants_key(test_loc_here(), '1', ev_state_down, ev_mods_alt, false);
    focus_check_wants_key(test_loc_here(), 's', ev_state_down, ev_mods_ctrl, false);
    focus_check_wants_key(test_loc_here(), 'd', ev_state_down, ev_mods_ctrl | ev_mods_shift, false);

    // Non-text tabbable widget (button).
    ui_focus_acquire(p, &btn.w);
    expect(!ui_focus_is_text_input());
    focus_check_wants_key(test_loc_here(), ev_key_space, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_return, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_space, ev_state_down, ev_mods_shift, false);
    focus_check_wants_key(test_loc_here(), ev_key_up, ev_state_down, ev_mods_nil, false);
    focus_check_wants_key(test_loc_here(), 'l', ev_state_down, ev_mods_nil, false);

    // Nav widget (list).
    ui_focus_acquire(p, &list.w);
    focus_check_wants_key(test_loc_here(), ev_key_up, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_down, ev_state_repeat, ev_mods_shift, true);
    focus_check_wants_key(test_loc_here(), ev_key_page_up, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_page_down, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_home, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_end, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_up, ev_state_down, ev_mods_ctrl, false);
    focus_check_wants_key(test_loc_here(), ev_key_return, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), 'g', ev_state_down, ev_mods_nil, false);

    // Nav widget (tile_grid).
    ui_focus_acquire(p, &grid.w);
    focus_check_wants_key(test_loc_here(), ev_key_left, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_right, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_up, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_down, ev_state_repeat, ev_mods_shift, true);
    focus_check_wants_key(test_loc_here(), ev_key_page_up, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_page_down, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_home, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_end, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_return, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), ev_key_space, ev_state_down, ev_mods_nil, true);
    focus_check_wants_key(test_loc_here(), 'g', ev_state_down, ev_mods_nil, false);

    // Standalone text input: Tab is NOT wanted because ui_focus_panel() == nullptr.
    ui_focus_acquire(nullptr, &in.w);
    expect(ui_focus_is_text_input());
    focus_check_wants_key(test_loc_here(), ev_key_tab, ev_state_down, ev_mods_nil, false);
    focus_check_wants_key(test_loc_here(), 'a', ev_state_down, ev_mods_nil, true);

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
    test_case(focus_clear_and_churn),
    test_case(focus_reset_preserves_panels),
    test_case(focus_unregister_middle_and_tail),
    test_case(focus_close_with_registered_panels),
    test_case(focus_cycle_empty_single),
    test_case(focus_cycle_wrap),
    test_case(focus_cycle_hidden_widgets),
    test_case(focus_cycle_hidden_panel),
    test_case(focus_cycle_collapsible_section),
    test_case(focus_disabled_widgets),
    test_case(focus_rebuild_detach_and_cycle),
    test_case(focus_wants_key_and_flags),
    test_fuzz_case(focus_fuzz),
};
