/* progress_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_progress_determinate_and_clamp(void)
{
    ui_test_begin();

    struct ui_progress p = ui_progress(.value = 0.5f, .id = "prog");
    expect(!p.indeterminate);
    expect_near(p.value, 0.5f, 1e-6);
    expect_eq(p.w.size.h, ui_st.metric.progress_h);
    expect_eq(p.w.size.w, ui_layout_inf);

    ui_progress_set(&p, 1.5f);
    expect(!p.indeterminate);
    expect_near(p.value, 1.0f, 1e-6);

    ui_progress_set(&p, -0.25f);
    expect(p.indeterminate);

    ui_progress_set(&p, 0.25f);
    expect(!p.indeterminate);
    expect_near(p.value, 0.25f, 1e-6);

    ui_progress_set(&p, NAN);
    expect(!p.indeterminate);
    expect_near(p.value, 0.0f, 1e-6);

    // Stretches across parent slot in ui_col and never schedules wakeups.
    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);
    ui_layout_build_tree(&tree) { ui_item(&p); }
    ui_layout_render(&tree, make_rect(0, 0, 200, 40));
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    expect_eq(p.w.r.w, 200);
    expect_eq(p.w.r.h, ui_st.metric.progress_h);
    expect_eq(engine_test_take_wake(), 0);

    ui_layout_free_widgets(&tree);
    ui_layout_tree_free(&tree);
    ui_test_end();
}

static void t_progress_indeterminate_wake(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_progress p = ui_progress(.indeterminate = true);
    ui_block blk = ui_block_nil;
    ui_layout_build_tree(&tree) {
        ui_col(.handle = &blk, .align = ui_align_stretch) {
            ui_item(&p);
        }
    }

    // Visible + indeterminate schedules ~60Hz wakeup.
    sys_ts before = sys_now();
    ui_layout_render(&tree, make_rect(0, 0, 180, 40));
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();
    sys_ts wake = engine_test_take_wake();
    expect_ge(wake, before + 16 * sys_msec);
    expect_le(wake, before + 100 * sys_msec);

    // Hidden widget does NOT schedule wakeup.
    ui_widget_hide(&p.w);
    ui_progress_render(&p);
    render_clear();
    expect_eq(engine_test_take_wake(), 0);

    // Hidden parent block does NOT schedule wakeup.
    ui_widget_show(&p.w);
    ui_block_visible(&tree, blk, false);
    ui_progress_render(&p);
    render_clear();
    expect_eq(engine_test_take_wake(), 0);

    // Switching back to determinate stops scheduling wakeups.
    ui_block_visible(&tree, blk, true);
    ui_progress_set_indeterminate(&p, false);
    ui_layout_render(&tree, make_rect(0, 0, 180, 40));
    render_clear();
    expect_eq(engine_test_take_wake(), 0);

    ui_layout_free_widgets(&tree);
    ui_layout_tree_free(&tree);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case progress_tests[] = {
    test_case(progress_determinate_and_clamp),
    test_case(progress_indeterminate_wake),
};
