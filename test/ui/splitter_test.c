/* splitter_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void splitter_check_drag_case(
        struct test_loc loc,
        enum ui_dir dir,
        bool invert,
        unit init_val,
        unit min_val,
        unit max_val,
        struct pos delta,
        unit exp_val,
        bool exp_changed)
{
    test_scope_push(loc, "dir=%u inv=%d init=%ld min=%ld max=%ld d=(%ld,%ld)",
                    dir, invert, init_val, min_val, max_val, delta.x, delta.y);
    ui_test_begin();

    unit size = init_val;
    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_splitter sp = ui_splitter(
            .dir = dir, .target = &size, .min = min_val, .max = max_val,
            .reset_val = 200, .invert = invert);
    ui_layout_build_tree(&tree) {
        if (dir == ui_dir_row) {
            ui_row(.align = ui_align_stretch) { ui_item(&sp); }
        }
        else {
            ui_col(.align = ui_align_stretch) { ui_item(&sp); }
        }
    }

    ui_layout_solve(&tree, make_rect(0, 0, 300, 200));
    expect(!tree.dirty);

    struct pos start = make_pos(sp.w.x + sp.w.w / 2, sp.w.y + sp.w.h / 2);
    ev_inject_mouse(start, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_splitter_event(&sp));
    expect(ui_capture_is(&sp.w));
    ev_inject_reset();

    // Drag outside initial hit zone still tracks via pointer capture.
    ev_inject_mouse(make_pos(start.x + delta.x, start.y + delta.y), true);
    expect_eq(ui_splitter_event(&sp), exp_changed);
    expect_eq(size, exp_val);
    expect_eq(tree.dirty, exp_changed);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_splitter_event(&sp));
    expect(!ui_capture_any());

    ui_layout_free_widgets(&tree);
    ui_layout_tree_free(&tree);
    ui_test_end();
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_splitter_measure_and_render(void)
{
    ui_test_begin();

    unit w = 200;
    struct ui_splitter vdiv = ui_splitter(.dir = ui_dir_row, .target = &w);
    struct ui_splitter hdiv = ui_splitter(.dir = ui_dir_col, .target = &w);
    expect_eq(vdiv.w.size.w, ui_st.metric.splitter_hit);
    expect_eq(vdiv.w.size.h, 1);
    expect_eq(hdiv.w.size.w, 1);
    expect_eq(hdiv.w.size.h, ui_st.metric.splitter_hit);

    vdiv.w.r = make_rect(100, 0, 6, 120);
    hdiv.w.r = make_rect(0, 100, 120, 6);
    ui_splitter_render(&vdiv);
    ui_splitter_render(&hdiv);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_splitter_free(&hdiv);
    ui_splitter_free(&vdiv);
    ui_test_end();
}

static void t_splitter_drag_clamp_and_invert(void)
{
    splitter_check_drag_case(
            test_loc_here(), ui_dir_row, false, 200, 120, 320,
            make_pos(45, 0), 245, true);
    splitter_check_drag_case(
            test_loc_here(), ui_dir_row, false, 200, 120, 320,
            make_pos(200, 0), 320, true);
    splitter_check_drag_case(
            test_loc_here(), ui_dir_row, false, 200, 120, 320,
            make_pos(-200, 0), 120, true);

    // Inverted right-side panel: dragging left (+negative x) grows panel width.
    splitter_check_drag_case(
            test_loc_here(), ui_dir_row, true, 200, 120, 320,
            make_pos(-50, 0), 250, true);
    splitter_check_drag_case(
            test_loc_here(), ui_dir_row, true, 200, 120, 320,
            make_pos(90, 0), 120, true);

    // Vertical drag in ui_col.
    splitter_check_drag_case(
            test_loc_here(), ui_dir_col, false, 150, 80, 260,
            make_pos(0, 40), 190, true);
    splitter_check_drag_case(
            test_loc_here(), ui_dir_col, false, 150, 80, 260,
            make_pos(0, 0), 150, false);
}

static void t_splitter_dblclick_reset_and_disabled(void)
{
    ui_test_begin();

    unit size = 280;
    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_splitter sp = ui_splitter(
            .dir = ui_dir_row, .target = &size, .min = 120, .max = 360, .reset_val = 200);
    ui_layout_build_tree(&tree) {
        ui_row(.align = ui_align_stretch) { ui_item(&sp); }
    }
    ui_layout_solve(&tree, make_rect(0, 0, 300, 100));
    expect(!tree.dirty);

    struct pos mid = make_pos(sp.w.x + sp.w.w / 2, sp.w.y + sp.w.h / 2);
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect(ui_splitter_event(&sp));
    expect_eq(size, 200);
    expect(tree.dirty);
    expect(!ui_capture_any());
    ev_inject_reset();

    // Disabled splitter ignores drag and double-click.
    size = 260;
    tree.dirty = false;
    ui_widget_disable(&sp);
    ev_inject_mouse(mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect(!ui_splitter_event(&sp));
    expect_eq(size, 260);
    expect(!tree.dirty);

    ui_layout_free_widgets(&tree);
    ui_layout_tree_free(&tree);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case splitter_tests[] = {
    test_case(splitter_measure_and_render),
    test_case(splitter_drag_clamp_and_invert),
    test_case(splitter_dblclick_reset_and_disabled),
};
