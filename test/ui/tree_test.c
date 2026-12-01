/* tree_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void tree_hierarchy_and_select(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree_new(make_dim(200, 120), 16);
    expect_null(ui_tree_at(&tree, 0));

    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    ui_tree_node child = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, root, 20), "child");

    expect(!ui_tree_at(&tree, root)->leaf);
    expect(!ui_tree_at(&tree, root)->open);
    expect(ui_tree_at(&tree, child)->leaf);
    expect_eq(ui_tree_at(&tree, child)->depth, 1);
    expect_eq(ui_tree_user(&tree, 20), child);
    expect_eq(ui_tree_user(&tree, 999), ui_tree_node_nil);

    // Selecting a child opens its ancestor chain.
    expect_eq(ui_tree_select(&tree, 20), child);
    expect_eq(tree.selected, 20);
    expect(ui_tree_at(&tree, root)->open);

    // Rebuilding preserves open state via tree.open hset.
    ui_tree_clear(&tree);
    expect_eq(tree.len, 0);
    ui_tree_node root2 = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    strbuf_set_cstr(ui_tree_add(&tree, root2, 20), "child");
    expect(ui_tree_at(&tree, root2)->open);

    ui_tree_deselect(&tree);
    expect_eq(tree.selected, 0);

    ui_tree_free(&tree);
    expect_null(tree.nodes);
    expect_null(tree.open);
    expect_null(tree.path);

    ui_test_end();
}

static void tree_event_toggle_and_select(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree_new(make_dim(200, 120), 16);
    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    strbuf_set_cstr(ui_tree_add(&tree, root, 20), "child");

    struct ui_layout layout = ui_test_layout();
    ui_tree_render(&tree, &layout);
    render_clear();

    unit row_h = font_metrics(tree.s.idle.font).line_h;

    // ev_state_down must not toggle or select.
    ev_inject_mouse(make_pos(tree.w.x + 2, tree.w.y + 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0);
    expect(!ui_tree_at(&tree, root)->open);
    ev_inject_reset();

    // ev_state_up on toggle column (0) toggles open without selecting.
    ev_inject_mouse(make_pos(tree.w.x + 2, tree.w.y + 2), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0);
    expect(ui_tree_at(&tree, root)->open);
    expect_eq(tree.selected, 0);
    ev_inject_reset();

    layout = ui_test_layout();
    ui_tree_render(&tree, &layout);
    render_clear();

    // ev_state_up on child label (row 1, past indent + toggle) selects child 20.
    unit child_x = tree.w.x + tree.s.indent + 20;
    ev_inject_mouse(make_pos(child_x, tree.w.y + row_h + 2), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 20);
    expect_eq(tree.selected, 20);
    expect_null(ev_next_button(nullptr));

    ui_tree_free(&tree);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tree_tests[] = {
    test_case(tree_hierarchy_and_select),
    test_case(tree_event_toggle_and_select),
};
