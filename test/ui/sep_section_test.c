/* sep_section_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// sep cases
// -----------------------------------------------------------------------------

static void t_sep_section_sep_auto_orient(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_sep s_col = ui_sep();
    struct ui_sep s_row = ui_sep();
    struct ui_sep s_grid = ui_sep();
    struct ui_sep s_forced_h = ui_sep(.orient = ui_sep_hori, .thickness = 2, .inset = 4);
    struct ui_sep s_forced_v = ui_sep(.orient = ui_sep_vert, .thickness = 3, .inset = 2);

    ui_layout_build_tree(&tree) {
        ui_col(.align = ui_align_stretch, .gap = 4) {
            ui_item(&s_col);
            ui_item(&s_forced_v);
            ui_row(.align = ui_align_stretch, .h = ui_px(40), .gap = 4) {
                ui_item(&s_row);
                ui_item(&s_forced_h);
            }
            ui_grid(2, .align = ui_align_stretch, .cols = { ui_grow(1), ui_grow(1) }) {
                ui_item(&s_grid, .col_span = 2);
            }
        }
    }

    ui_layout_render(&tree, make_rect(0, 0, 200, 120));
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    // Auto in ui_col -> horizontal hairline spanning cross-axis width.
    expect_eq(s_col.w.w, 200);
    expect_eq(s_col.w.h, 1);

    // Auto in ui_row -> vertical hairline spanning row height.
    expect_eq(s_row.w.w, 1);
    expect_eq(s_row.w.h, 40);

    // Auto in ui_grid -> horizontal hairline spanning grid width.
    expect_eq(s_grid.w.w, 200);
    expect_eq(s_grid.w.h, 1);

    // Forced orientations ignore parent container kind in measure().
    struct dim mv = s_forced_v.w.ops->measure(&s_forced_v.w, make_dim(200, 200));
    struct dim mh = s_forced_h.w.ops->measure(&s_forced_h.w, make_dim(200, 200));
    expect_eq(mv.w, 3);
    expect_eq(mv.h, 1);
    expect_eq(mh.w, 1);
    expect_eq(mh.h, 2);

    ui_layout_free_widgets(&tree);
    ui_layout_tree_free(&tree);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// section cases
// -----------------------------------------------------------------------------

static void t_sep_section_toggle_and_layout(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 200), "insp");
    require_not_null(p);

    struct ui_section sec = ui_section_w(.text = "Light", .open = true, .id = "sec_light");
    struct ui_button inside = ui_button(.text = "Apply");
    struct ui_button after = ui_button(.text = "Done");

    ui_layout_build(p) {
        ui_section(&sec, .gap = 4) {
            ui_item(&inside);
        }
        ui_item(&after);
    }

    ui_panel_render(p, make_rect(0, 0, 220, 200));
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    expect(ui_section_open(&sec));
    expect_ne(sec.content, ui_block_nil);
    expect(ui_block_is_visible(&p->layout, sec.content));
    expect(ui_widget_active(&inside));
    expect_gt(inside.w.r.w, 0);
    expect_gt(sec.w.r.w, 100);
    unit after_y_open = after.w.r.y;
    expect_gt(after_y_open, inside.w.r.y);

    // Click header to collapse.
    struct pos hdr_mid = make_pos(sec.w.x + 12, sec.w.y + sec.w.h / 2);
    ev_inject_mouse(hdr_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect(!ui_section_event(&sec));
    expect(ui_capture_is(&sec.w));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(ui_section_event(&sec));
    expect(!ui_section_open(&sec));
    expect(!ui_block_is_visible(&p->layout, sec.content));
    expect(!ui_widget_active(&inside));
    expect(p->layout.dirty);

    ui_panel_render(p, make_rect(0, 0, 220, 200));
    render_clear();
    expect(rect_is_nil(inside.w.r));
    expect_lt(after.w.r.y, after_y_open);

    // Focus cycle skips collapsed content.
    struct ui_widget *next = nullptr;
    expect(ui_layout_focus_cycle(&p->layout, &sec.w, false, &next));
    expect_eq(next, &after.w);

    // Space when focused expands section again.
    ui_focus_acquire(p, &sec.w);
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    expect(ui_section_event(&sec));
    expect(ui_section_open(&sec));
    expect(ui_block_is_visible(&p->layout, sec.content));
    expect(p->layout.dirty);

    ui_panel_render(p, make_rect(0, 0, 220, 200));
    render_clear();
    expect_eq(after.w.r.y, after_y_open);

    // Focus cycle includes expanded child again.
    expect(ui_layout_focus_cycle(&p->layout, &sec.w, false, &next));
    expect_eq(next, &inside.w);

    // Disabled section ignores click and keys.
    ui_widget_disable(&sec.w);
    ev_inject_mouse(hdr_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect(!ui_section_event(&sec));
    expect(ui_section_open(&sec));

    ui_panel_free(p);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case sep_section_tests[] = {
    test_case(sep_section_sep_auto_orient),
    test_case(sep_section_toggle_and_layout),
};
