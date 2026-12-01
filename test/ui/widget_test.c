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

static void t_widget_init_and_set_dim(void)
{
    ui_test_begin();

    struct ui_widget w = make_ui_widget(make_dim(24, 16));
    expect(ui_widget_valid(&w));
    expect(w.visible);
    expect(!w.disabled);
    expect(ui_widget_active(&w));
    expect_eq(w.x, 0);
    expect_eq(w.y, 0);
    expect_eq(w.w, 24);
    expect_eq(w.h, 16);
    expect_eq(w.size.w, 24);
    expect_eq(w.size.h, 16);
    expect_null(w.panel);

    ui_widget_set_dim(&w, make_dim(ui_layout_inf, 32));
    expect_eq(w.size.w, ui_layout_inf);
    expect_eq(w.size.h, 32);
    expect_eq(w.w, ui_layout_inf);
    expect_eq(w.h, 32);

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

    struct ui_widget w = make_ui_widget(make_dim(10, 10));
    expect(ui_widget_active(&w));

    ui_widget_hide(&w);
    expect(!w.visible);
    expect(!ui_widget_active(&w));

    ui_widget_show(&w);
    expect(w.visible);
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

    ui_test_end();
}

static void t_widget_hover_states(void)
{
    ui_test_begin();

    struct ui_widget w = make_ui_widget(make_dim(40, 20));
    w.r = make_rect(10, 10, 40, 20);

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

    ui_test_end();
}

static void t_widget_visible(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), ui_str_c("w"));
    require_not_null(p);

    struct ui_widget a = make_ui_widget(make_dim(10, 10));
    struct ui_widget b = make_ui_widget(make_dim(10, 10));
    struct ui_widget c = make_ui_widget(make_dim(10, 10));
    void *elems[] = { &a, &b, &c };

    ui_focus_register_n(p, elems, array_len(elems));
    ui_panel_focus(p);

    ui_focus_acquire(p, &b);
    expect_eq(ui_focus_element(), &b);
    expect_eq(p->focus, &b);

    ui_widget_visible(&b, false);
    expect(!b.visible);
    expect_null(ui_focus_element());
    expect_null(p->focus);

    ui_widget_visible(&b, true);
    expect(b.visible);

    ui_widget_visible_n(nullptr, 0, false);

    ui_focus_acquire(p, &a);
    ui_widget_visible_n(elems, array_len(elems), false);
    expect(!a.visible && !b.visible && !c.visible);
    expect_null(ui_focus_element());
    expect_null(p->focus);

    ui_widget_visible_n(elems, array_len(elems), true);
    expect(a.visible && b.visible && c.visible);

    ui_panel_free(p);
    ui_test_end();
}

static void t_widget_disabled(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), ui_str_c("w"));
    require_not_null(p);

    struct ui_widget a = make_ui_widget(make_dim(10, 10));
    struct ui_widget b = make_ui_widget(make_dim(10, 10));
    struct ui_widget c = make_ui_widget(make_dim(10, 10));
    void *elems[] = { &a, &b, &c };

    ui_focus_register_n(p, elems, array_len(elems));
    ui_panel_focus(p);

    ui_focus_acquire(p, &b);
    expect_eq(ui_focus_element(), &b);

    ui_widget_disabled(&b, true);
    expect(b.disabled);
    expect_null(ui_focus_element());
    expect_null(p->focus);

    ui_widget_disabled(&b, false);
    expect(!b.disabled);

    ui_widget_disabled_n(nullptr, 0, true);

    ui_focus_acquire(p, &c);
    ui_widget_disabled_n(elems, array_len(elems), true);
    expect(a.disabled && b.disabled && c.disabled);
    expect_null(ui_focus_element());
    expect_null(p->focus);

    ui_widget_disabled_n(elems, array_len(elems), false);
    expect(!a.disabled && !b.disabled && !c.disabled);

    ui_panel_free(p);
    ui_test_end();
}

static void t_widget_set_and_set_nil(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(120, 120), ui_str_c("lbl"));
    require_not_null(p);

    struct ui_label lbl = ui_label_new(ui_str_v(8));
    ui_focus_register(p, &lbl);
    ui_focus_acquire(p, &lbl);
    expect_eq(ui_focus_element(), &lbl.w);
    expect(!lbl.w.disabled);

    ui_set_nil(&lbl);
    expect(lbl.w.disabled);
    expect_str_eq(strbuf_cstr(&lbl.str.buf), "nil");
    expect_null(ui_focus_element());
    expect_null(p->focus);

    strbuf_set_cstr(ui_set(&lbl), "ready");
    expect(!lbl.w.disabled);
    expect_str_eq(strbuf_cstr(&lbl.str.buf), "ready");

    ui_label_free(&lbl);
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

    struct ui_widget w = make_ui_widget(make_dim(32, 16));
    w.r = make_rect(10, 10, 32, 16);

    // Unfocused: returns early without touching render buffers (top == 0).
    ui_widget_render_focus(0, &w);
    widget_check_balanced_layers(test_loc_here());

    // Focused & active: draws focus outline on the pushed layer.
    ui_focus_acquire(nullptr, &w);
    expect_eq(ui_focus_element(), &w);
    render_layer layer = render_layer_push(1);
    ui_widget_render_focus(layer, &w);
    render_layer_pop();
    widget_check_balanced_layers(test_loc_here());

    // Hidden while focused: returns early without touching render buffers.
    w.visible = false;
    expect(!ui_widget_active(&w));
    ui_widget_render_focus(0, &w);
    widget_check_balanced_layers(test_loc_here());
    w.visible = true;

    // Disabled while focused: returns early without touching render buffers.
    w.disabled = true;
    expect(!ui_widget_active(&w));
    ui_widget_render_focus(0, &w);
    widget_check_balanced_layers(test_loc_here());
    w.disabled = false;

    ui_widget_hide(&w);
    expect_null(ui_focus_element());
    ui_widget_render_focus(0, &w);
    widget_check_balanced_layers(test_loc_here());

    render_clear();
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
    ui_focus_release(p, elem);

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

    struct ui_panel *p = ui_panel_alloc_title(make_dim(320, 320), ui_str_c("focus"));
    require_not_null(p);

    struct ui_button btn = ui_button_new(ui_str_c("save"));
    struct ui_input in = ui_input_new(p, 10);
    struct ui_link link = ui_link_new(ui_str_c("docs"));
    struct ui_list list = ui_list_new(make_dim(120, 48), 10);
    struct ui_tabs tabs = ui_tabs_new(8, true);
    struct ui_tree tree = ui_tree_new(make_dim(120, 48), 10);

    ui_input_set(&in, "abc");
    strbuf_set_cstr(ui_list_add(&list, 1), "row1");
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab1");
    ui_tabs_select(&tabs, 1);
    ui_tree_node root_node = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 1), "root");
    strbuf_set_cstr(ui_tree_add(&tree, root_node, 2), "leaf");
    (void) ui_tree_select(&tree, 2);

    void *elems[] = { &btn, &in, &link, &list, &tabs, &tree };
    ui_focus_register_n(p, elems, array_len(elems));
    ui_panel_focus(p);

    for (enum widget_render_state st = 0; st < widget_state_len; ++st) {
        for (size_t i = 0; i < array_len(elems); ++i) {
            test_scope("state=%u elem=%zu", st, i);

            for (size_t j = 0; j < array_len(elems); ++j)
                widget_apply_state(p, elems[j], j == i ? st : widget_state_unfocused);

            struct ui_layout root = ui_test_layout();
            struct ui_layout layout = ui_panel_render(p, &root);

            ui_button_render(&btn, &layout);
            ui_layout_next_row(&layout);
            ui_input_render(&in, &layout);
            ui_layout_next_row(&layout);
            ui_link_render(&link, &layout);
            ui_layout_next_row(&layout);
            ui_list_render(&list, &layout);
            ui_layout_next_row(&layout);
            ui_tabs_render(&tabs, &layout);
            ui_layout_next_row(&layout);
            ui_tree_render(&tree, &layout);

            render_layer_pop();
            widget_check_balanced_layers(test_loc_here());
            render_clear();
        }
    }

    ui_tree_free(&tree);
    ui_tabs_free(&tabs);
    ui_list_free(&list);
    ui_link_free(&link);
    ui_input_free(&in);
    ui_button_free(&btn);
    ui_panel_free(p);
    ui_test_end();
}

static void widget_check_layout_unchanged(
        struct test_loc loc, struct ui_layout before, struct ui_layout after)
{
    test_scope_push(loc, "hidden render layout unchanged");
    expect_eq(after.row.pos.x, before.row.pos.x);
    expect_eq(after.row.pos.y, before.row.pos.y);
    expect_eq(after.row.dim.w, before.row.dim.w);
    expect_eq(after.row.dim.h, before.row.dim.h);
    widget_check_balanced_layers(loc);
    test_scope_pop();
}

static void t_widget_hidden_render_skips_layout(void)
{
    ui_test_begin();

    struct ui_button btn = ui_button_new(ui_str_c("save"));
    struct ui_input in = ui_input_new(nullptr, 10);
    struct ui_label lbl = ui_label_new(ui_str_c("hello"));
    struct ui_link link = ui_link_new(ui_str_c("docs"));
    struct ui_list list = ui_list_new(make_dim(120, 48), 10);
    struct ui_scroll scroll = ui_scroll_new(make_dim(120, 48), make_dim(8, 16));
    struct ui_tabs tabs = ui_tabs_new(8, true);
    struct ui_tree tree = ui_tree_new(make_dim(120, 48), 10);

    strbuf_set_cstr(ui_list_add(&list, 1), "row1");
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab1");
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 1), "root");

    void *elems[] = { &btn, &in, &lbl, &link, &list, &scroll, &tabs, &tree };
    ui_widget_visible_n(elems, array_len(elems), false);

    struct ui_layout layout = ui_test_layout();
    ui_layout_sep_x(&layout, 12);
    const struct ui_layout before = layout;

    ui_button_render(&btn, &layout);
    widget_check_layout_unchanged(test_loc_here(), before, layout);

    ui_input_render(&in, &layout);
    widget_check_layout_unchanged(test_loc_here(), before, layout);

    ui_label_render(&lbl, &layout);
    widget_check_layout_unchanged(test_loc_here(), before, layout);

    ui_link_render(&link, &layout);
    widget_check_layout_unchanged(test_loc_here(), before, layout);

    ui_list_render(&list, &layout);
    widget_check_layout_unchanged(test_loc_here(), before, layout);

    struct ui_layout inner = ui_scroll_render(&scroll, &layout);
    expect(ui_layout_is_nil(inner));
    widget_check_layout_unchanged(test_loc_here(), before, layout);

    ui_tabs_render(&tabs, &layout);
    widget_check_layout_unchanged(test_loc_here(), before, layout);

    ui_tree_render(&tree, &layout);
    widget_check_layout_unchanged(test_loc_here(), before, layout);

    render_clear();

    ui_tree_free(&tree);
    ui_tabs_free(&tabs);
    ui_scroll_free(&scroll);
    ui_list_free(&list);
    ui_link_free(&link);
    ui_label_free(&lbl);
    ui_input_free(&in);
    ui_button_free(&btn);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case widget_tests[] = {
    test_case(widget_valid),
    test_case(widget_init_and_set_dim),
    test_case(widget_active_states),
    test_case(widget_hover_states),
    test_case(widget_visible),
    test_case(widget_disabled),
    test_case(widget_set_and_set_nil),
    test_case(widget_render_focus_direct),
    test_case(widget_render_all_focusable),
    test_case(widget_hidden_render_skips_layout),
};
