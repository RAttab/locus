/* layout_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_layout_row_col_grow_and_pct(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_widget fixed = make_ui_widget(make_dim(50, 20));
    struct ui_widget g1 = make_ui_widget(make_dim(10, 20));
    struct ui_widget g2 = make_ui_widget(make_dim(10, 20));
    struct ui_widget half = make_ui_widget(make_dim(10, 20));

    ui_layout_build_tree(&tree) {
        ui_row(.gap = 10, .pad = make_dim(5, 4), .h = ui_px(40)) {
            ui_item(&fixed);
            ui_item(&g1, .w = ui_grow(1.0f));
            ui_item(&g2, .w = ui_grow(2.0f));
            ui_item(&half, .w = ui_pct(0.25f));
        }
    }

    // Total width = 300; inner = 300 - 10 = 290; gaps = 3*10 = 30; dist_avail = 260.
    // fixed = 50, pct(0.25 of 260) = 65 -> rem = 260 - 115 = 145.
    // g1 = floor(145/3) = 48 (+1 leftover -> 49), g2 = floor(290/3) = 96.
    ui_layout_solve(&tree, make_rect(10, 20, 300, 100));
    expect_eq(fixed.r.x, 15);
    expect_eq(fixed.r.w, 50);
    expect_eq(g1.r.w, 49);
    expect_eq(g2.r.w, 96);
    expect_eq(half.r.w, 65);
    expect_eq(fixed.r.w + g1.r.w + g2.r.w + half.r.w + 30, 290);
    expect_eq(half.r.x + half.r.w, 10 + 300 - 5);

    // Min/max clamp on grow tracks.
    struct ui_widget c1 = make_ui_widget(make_dim(10, 20));
    struct ui_widget c2 = make_ui_widget(make_dim(10, 20));
    ui_layout_build_tree(&tree) {
        ui_row(.gap = 0) {
            ui_item(&c1, .w = ui_len_clamp(ui_grow(1.0f), 0, 40));
            ui_item(&c2, .w = ui_len_clamp(ui_grow(1.0f), 0, 0));
        }
    }
    ui_layout_solve(&tree, make_rect(0, 0, 200, 40));
    expect_eq(c1.r.w, 40);
    expect_eq(c2.r.w, 160);

    ui_layout_tree_free(&tree);
    ui_test_end();
}

static void t_layout_grid_alignment_and_span(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_widget l1 = make_ui_widget(make_dim(40, 20));
    struct ui_widget v1 = make_ui_widget(make_dim(60, 20));
    struct ui_widget l2 = make_ui_widget(make_dim(80, 24));
    struct ui_widget v2 = make_ui_widget(make_dim(50, 24));
    struct ui_widget span = make_ui_widget(make_dim(20, 26));

    ui_layout_build_tree(&tree) {
        ui_grid(2, .gap = 8, .gap_y = 6, .cols = { ui_fit(), ui_grow(1.0f) }) {
            ui_item(&l1); ui_item(&v1);
            ui_item(&l2); ui_item(&v2);
            ui_item(&span, .col_span = 2, .w = ui_grow(1.0f));
        }
    }

    ui_layout_solve(&tree, make_rect(0, 0, 300, 200));

    // Col 0 auto-fits widest child across both rows (80), aligning v1 and v2 cleanly.
    expect_eq(l1.r.x, 0);
    expect_eq(l2.r.x, 0);
    expect_eq(v1.r.x, 88);
    expect_eq(v2.r.x, 88);
    expect_eq(v1.r.w, 300 - 88);
    expect_eq(v2.r.w, 300 - 88);

    // Row heights & gaps.
    expect_eq(l1.r.y, 0);
    expect_eq(l2.r.y, 20 + 6);
    expect_eq(span.r.y, 20 + 6 + 24 + 6);
    expect_eq(span.r.w, 300);

    ui_layout_tree_free(&tree);
    ui_test_end();
}

static void t_layout_dirty_cache_and_rebuild(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_widget a = make_ui_widget(make_dim(40, 20));
    struct ui_widget b = make_ui_widget(make_dim(50, 20));
    ui_block blk = ui_block_nil;

    ui_layout_build_tree(&tree) {
        ui_col(.gap = 4, .handle = &blk) {
            ui_item(&a);
        }
    }

    expect(tree.dirty);
    ui_layout_solve(&tree, make_rect(0, 0, 200, 100));
    expect(!tree.dirty);
    expect_eq(a.r.w, 40);

    // Mutate a.r externally; solving with same area and !dirty must be an O(1) no-op.
    a.r.w = 999;
    ui_layout_solve(&tree, make_rect(0, 0, 200, 100));
    expect_eq(a.r.w, 999);

    // Area change triggers solve.
    ui_layout_solve(&tree, make_rect(0, 0, 220, 100));
    expect_eq(a.r.w, 40);

    // ui_layout_rebuild replaces children of blk and marks dirty.
    ui_layout_rebuild(&tree, blk) {
        ui_item(&a);
        ui_item(&b);
    }
    expect(tree.dirty);
    ui_layout_solve(&tree, make_rect(0, 0, 220, 100));
    expect(!tree.dirty);
    expect_eq(b.r.y, 24);

    ui_layout_tree_free(&tree);
    ui_test_end();
}

static void t_layout_block_visible_focus_and_id(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(240, 200), "lay");
    require_not_null(p);

    struct ui_button b1 = ui_button(.text = "One", .id = "b1");
    struct ui_button b2 = ui_button(.text = "Two", .id = "b2");
    struct ui_button b3 = ui_button(.text = "Three", .id = "b3");
    struct rect slot = rect_nil();
    ui_block sec = ui_block_nil;

    ui_layout_build(p) {
        ui_item(&b1);
        ui_col(.gap = 4, .handle = &sec) {
            ui_item(&b2);
            ui_rect_slot(&slot, .w = ui_grow(1), .h = ui_px(30));
        }
        ui_item(&b3);
    }

    ui_panel_render(p, make_rect(0, 0, 240, 200));
    render_clear();
    expect_gt(b2.w.r.w, 0);
    expect_eq(slot.h, 30);
    unit b3_y_open = b3.w.r.y;

    // ui_layout_find_id resolves attached widgets by .id.
    expect_eq(ui_layout_find_id(&p->layout, str_lit("b1")), &b1.w);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("b2")), &b2.w);
    expect_null(ui_layout_find_id(&p->layout, str_lit("missing")));

    // Focus b2 inside sec, then hide sec -> focus cleared, rects cleared, b3 shifts up.
    ui_focus_acquire(p, &b2.w);
    expect_eq(ui_focus_element(), &b2.w);

    ui_block_visible(&p->layout, sec, false);
    expect(!ui_block_is_visible(&p->layout, b2.w.node_ix));
    expect(!ui_widget_active(&b2));
    expect_null(ui_focus_element());

    ui_panel_render(p, make_rect(0, 0, 240, 200));
    render_clear();
    expect(rect_is_nil(b2.w.r));
    expect(rect_is_nil(slot));
    expect_lt(b3.w.r.y, b3_y_open);

    // Focus cycle skips hidden b2: b1 -> b3 -> b1 (forward) and b3 -> b1 (reverse).
    struct ui_widget *next = nullptr;
    expect(ui_layout_focus_cycle(&p->layout, nullptr, false, &next));
    expect_eq(next, &b1.w);
    expect(ui_layout_focus_cycle(&p->layout, &b1.w, false, &next));
    expect_eq(next, &b3.w);
    expect(ui_layout_focus_cycle(&p->layout, &b3.w, false, &next));
    expect_eq(next, &b1.w);
    expect(ui_layout_focus_cycle(&p->layout, &b1.w, true, &next));
    expect_eq(next, &b3.w);

    // Re-show sec and verify b2 re-enters focus cycle.
    ui_block_visible(&p->layout, sec, true);
    expect(ui_layout_focus_cycle(&p->layout, &b1.w, false, &next));
    expect_eq(next, &b2.w);

    ui_panel_free(p);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case layout_tests[] = {
    test_case(layout_row_col_grow_and_pct),
    test_case(layout_grid_alignment_and_span),
    test_case(layout_dirty_cache_and_rebuild),
    test_case(layout_block_visible_focus_and_id),
};
