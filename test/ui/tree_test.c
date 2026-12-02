/* tree_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_tree_add_and_query(void)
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

    ui_tree_free(&tree);
    expect_null(tree.nodes.v);
    expect_null(tree.open);
    expect_null(tree.path);

    ui_test_end();
}

static void t_tree_select_and_deselect(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree_new(make_dim(200, 120), 16);
    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    ui_tree_node child = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, root, 20), "child");

    // Selecting a child opens its ancestor chain.
    expect_eq(ui_tree_select(&tree, 20), child);
    expect_eq(tree.selected, 20);
    expect(ui_tree_at(&tree, root)->open);

    expect_eq(ui_tree_select(&tree, 999), ui_tree_node_nil);
    expect_eq(tree.selected, 0);

    expect_eq(ui_tree_select(&tree, 20), child);
    ui_tree_deselect(&tree);
    expect_eq(tree.selected, 0);

    ui_tree_free(&tree);
    ui_test_end();
}

static void t_tree_clear_open_state(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree_new(make_dim(200, 120), 16);
    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    ui_tree_node child = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, root, 20), "child");

    expect_eq(ui_tree_select(&tree, 20), child);
    expect(ui_tree_at(&tree, root)->open);

    // Rebuilding preserves open state via tree.open hset.
    ui_tree_clear(&tree);
    expect_eq(tree.nodes.len, 0);
    ui_tree_node root2 = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    strbuf_set_cstr(ui_tree_add(&tree, root2, 20), "child");
    expect(ui_tree_at(&tree, root2)->open);

    ui_tree_free(&tree);
    ui_test_end();
}

static void t_tree_event_toggle_and_select(void)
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

static void t_tree_realloc_and_pool_free(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree_new(make_dim(200, 120), 16);

    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 1), "root");
    for (size_t i = 2; i <= 8; ++i)
        strbuf_setf(ui_tree_add(&tree, root, i), "child_%zu", i);

    expect_eq(tree.nodes.len, 8U);
    expect_eq(tree.nodes.cap, 8U);
    expect(ui_tree_at(&tree, 7)->leaf);

    // Adding node 8 as child of node 7 triggers realloc (8 -> 16) and updates parent links.
    ui_tree_node branch = 7;
    ui_tree_node n8 = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, branch, 9), "grand_9");
    ui_tree_node n9 = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, n8, 10), "great_10");
    strbuf_set_cstr(ui_tree_add(&tree, root, 11), "child_11");
    strbuf_set_cstr(ui_tree_add(&tree, n9, 12), "deep_12");

    expect_eq(tree.nodes.len, 12U);
    expect_eq(tree.nodes.cap, 16U);
    expect(!ui_tree_at(&tree, branch)->leaf);
    expect_eq(ui_tree_at(&tree, branch)->depth, 1U);
    expect(!ui_tree_at(&tree, n8)->leaf);
    expect_eq(ui_tree_at(&tree, n8)->parent, branch);
    expect_eq(ui_tree_at(&tree, n8)->depth, 2U);
    expect(!ui_tree_at(&tree, n9)->leaf);
    expect_eq(ui_tree_at(&tree, n9)->depth, 3U);
    expect(ui_tree_at(&tree, 11)->leaf);
    expect_eq(ui_tree_at(&tree, 11)->depth, 4U);

    expect_eq(ui_tree_select(&tree, 12), 11U);
    expect(ui_tree_at(&tree, root)->open);
    expect(ui_tree_at(&tree, branch)->open);
    expect(ui_tree_at(&tree, n8)->open);
    expect(ui_tree_at(&tree, n9)->open);

    const char *old_buf0 = tree.nodes.v[0].str.str;
    ui_tree_clear(&tree);
    expect_eq(tree.nodes.len, 0U);
    expect_eq(tree.nodes.cap, 16U);

    // Re-add < 8 nodes so free covers active [0..2], pooled [3..11], and zeroed [12..15].
    ui_tree_node r2 = ui_tree_index(&tree);
    struct strbuf *sb0 = ui_tree_add(&tree, ui_tree_node_nil, 1);
    expect_eq(sb0->len, 0U);
    expect_eq(sb0->str, old_buf0);
    strbuf_set_cstr(sb0, "root_re");

    ui_tree_node c2 = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, r2, 8), "branch_re");
    strbuf_set_cstr(ui_tree_add(&tree, c2, 9), "grand_re");

    expect(ui_tree_at(&tree, r2)->open);
    expect(ui_tree_at(&tree, c2)->open);
    expect_eq(ui_tree_at(&tree, 2)->depth, 2U);

    ui_tree_free(&tree);
    expect_null(tree.nodes.v);
    expect_eq(tree.nodes.len, 0U);
    expect_eq(tree.nodes.cap, 0U);
    expect_null(tree.open);
    expect_null(tree.path);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tree_tests[] = {
    test_case(tree_add_and_query),
    test_case(tree_select_and_deselect),
    test_case(tree_clear_open_state),
    test_case(tree_event_toggle_and_select),
    test_case(tree_realloc_and_pool_free),
};
