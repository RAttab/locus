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
    struct ui_sep s_sec = ui_sep_section();
    struct ui_sep s_pad_v = ui_sep(.orient = ui_sep_vert, .thickness = 2, .pad = 5);

    ui_layout_build_tree(&tree) {
        ui_col(.align = ui_align_stretch, .gap = 4) {
            ui_item(&s_col);
            ui_item(&s_sec);
            ui_item(&s_forced_v);
            ui_row(.align = ui_align_stretch, .h = ui_px(40), .gap = 4) {
                ui_item(&s_row);
                ui_item(&s_forced_h);
                ui_item(&s_pad_v);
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

    // Section separator adds cross-axis padding (thickness + 2 * section_pad).
    expect_eq(s_sec.pad, ui_st.sep.section_pad);
    expect_eq(s_sec.w.w, 200);
    expect_eq(s_sec.w.h, ui_st.sep.thickness + ui_st.sep.section_pad * 2);

    // Auto in ui_row -> vertical hairline spanning row height.
    expect_eq(s_row.w.w, 1);
    expect_eq(s_row.w.h, 40);

    // Vertical separator with custom cross-axis pad.
    expect_eq(s_pad_v.w.w, 2 + 5 * 2);
    expect_eq(s_pad_v.w.h, 40);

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

    // Degenerate bounds and extreme values must not overflow or fail render flush.
    struct ui_sep s_deg = ui_sep(.orient = ui_sep_hori, .thickness = 4, .inset = 20, .pad = 0);
    s_deg.w.r = make_rect(0, 0, 10, 2);
    ui_sep_render(&s_deg);
    s_deg.inset = 0;
    ui_sep_render(&s_deg);
    s_deg.w.r = make_rect(0, 0, 0, 0);
    ui_sep_render(&s_deg);
    s_deg.inset = INT64_MAX;
    s_deg.w.r = make_rect(0, 0, 20, 20);
    ui_sep_render(&s_deg);
    struct ui_sep s_ovf = ui_sep(.orient = ui_sep_vert, .thickness = 2, .pad = INT64_MAX);
    struct dim m_ovf = s_ovf.w.ops->measure(&s_ovf.w, make_dim(200, 200));
    expect_eq(m_ovf.w, INT64_MAX);
    ui_test_check_render_flush(test_loc_here());
    ui_sep_free(&s_deg);
    ui_sep_free(&s_ovf);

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
    expect_ne(sec.content, ui_node_nil);
    expect(ui_node_is_visible(&p->layout, sec.content));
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
    expect(!ui_node_is_visible(&p->layout, sec.content));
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
    expect(ui_node_is_visible(&p->layout, sec.content));
    expect(p->layout.dirty);

    ui_panel_render(p, make_rect(0, 0, 220, 200));
    render_clear();
    expect_eq(after.w.r.y, after_y_open);

    // Focus cycle includes expanded child again.
    expect(ui_layout_focus_cycle(&p->layout, &sec.w, false, &next));
    expect_eq(next, &inside.w);

    // Active state toggles cleanly and renders accented header without crashing.
    expect(!sec.active);
    ui_section_set_active(&sec, true);
    expect(sec.active);
    ui_panel_render(p, make_rect(0, 0, 220, 200));
    ui_test_check_render_flush(test_loc_here());
    ui_section_set_active(&sec, false);
    expect(!sec.active);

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

static void t_sep_section_detach_clears_content(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 240), "sec_detach");
    require_not_null(p);

    struct ui_section sec = ui_section_w(.text = "Group", .open = true);
    struct ui_button b1 = ui_button(.text = "B1");
    struct ui_button b2 = ui_button(.text = "B2");
    struct ui_button b3 = ui_button(.text = "B3");
    struct ui_button b4 = ui_button(.text = "B4");
    struct ui_button keep = ui_button(.text = "Keep");

    // Place sec with enough children so sec.content > 2, and focus b1.
    ui_layout_build(p) {
        ui_section(&sec, .gap = 4) {
            ui_item(&b1);
            ui_item(&b2);
            ui_item(&b3);
            ui_item(&b4);
        }
    }
    ui_node old_content = sec.content;
    expect_gt(old_content, 1U);
    ui_focus_acquire(p, &b1.w);
    expect_eq(ui_focus_element(), &b1.w);

    // 1. Full rebuild dropping sec must deactivate focus and clear tree/panel/node/content.
    ui_layout_build(p) {
        ui_item(&keep);
    }
    expect_null(ui_focus_element());
    expect_null(sec.w.tree);
    expect_null(sec.w.panel);
    expect_eq(sec.w.node, ui_node_nil);
    expect_eq(sec.content, ui_node_nil);
    expect_null(b1.w.tree);
    expect_null(b1.w.panel);
    expect_eq(b1.w.node, ui_node_nil);

    // Toggling detached section must not index into the smaller rebuilt tree.
    ui_section_set_open(&sec, false);
    expect(!ui_section_open(&sec));
    ui_section_set_open(&sec, true);
    expect(ui_section_open(&sec));

    // 2. Rebuilding sec as plain ui_item must keep sec.content nil so toggling
    //    cannot alias or hide an unrelated node at the old node index.
    ui_layout_build(p) {
        ui_item(&sec);
        ui_item(&b1);
        ui_item(&b2);
        ui_item(&b3);
        ui_item(&b4);
        ui_item(&keep);
    }
    expect_eq(sec.content, ui_node_nil);
    ui_section_set_open(&sec, false);
    expect(ui_widget_is_visible(&b1.w));
    expect(ui_widget_is_visible(&b2.w));
    expect(ui_widget_is_visible(&keep.w));

    // 3. Rebuilding a parent container detaches sec, whereas rebuilding sec.content
    //    preserves sec.content so collapsing still hides the rebuilt children.
    ui_node box = ui_node_nil;
    sec.open = true;
    ui_layout_build(p) {
        ui_col(.handle = &box) {
            ui_section(&sec, .gap = 4) {
                ui_item(&b1);
            }
        }
    }
    expect_ne(sec.content, ui_node_nil);
    ui_layout_rebuild(&p->layout, box) {
        ui_item(&keep);
    }
    expect_null(sec.w.tree);
    expect_null(sec.w.panel);
    expect_eq(sec.w.node, ui_node_nil);
    expect_eq(sec.content, ui_node_nil);
    ui_section_set_open(&sec, false);
    expect(ui_widget_is_visible(&keep.w));

    sec.open = true;
    ui_layout_build(p) {
        ui_section(&sec, .gap = 4) {
            ui_item(&b1);
        }
    }
    ui_node content_node = sec.content;
    ui_layout_rebuild(&p->layout, content_node) {
        ui_item(&b2);
    }
    expect_eq(sec.content, content_node);
    expect(ui_widget_is_visible(&b2.w));
    ui_section_set_open(&sec, false);
    expect(!ui_widget_is_visible(&b2.w));

    ui_button_free(&b1);
    ui_button_free(&b3);
    ui_button_free(&b4);
    ui_button_free(&keep);
    ui_panel_free(p);
    ui_test_end();
}

static void t_sep_section_tree_free_detaches_widgets(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(220, 240), "tree_free");
    require_not_null(p);

    struct ui_section sec = ui_section_w(.text = "Sec", .open = true);
    struct ui_button btn = ui_button(.text = "Btn");
    struct ui_list list = ui_list();
    struct strbuf *entry = ui_list_add(&list, 1);
    require_not_null(entry);
    strbuf_append(entry, str_lit("Row 1"));
    struct ui_slider sl = ui_slider(.value = 10.0, .min = 0.0, .max = 100.0);

    ui_layout_build(p) {
        ui_section(&sec, .gap = 4) {
            ui_item(&btn);
        }
        ui_item(&list);
        ui_item(&sl);
    }

    ui_panel_render(p, make_rect(0, 0, 220, 240));
    render_clear();

    expect_ne(sec.content, ui_node_nil);
    expect_eq(list.scroll.w.tree, &p->layout);
    expect_eq(list.scroll.w.panel, p);

    ev_inject_mouse(ui_test_rect_mid(sl.w.r), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    (void) ui_slider_event(&sl);
    ev_inject_reset();
    expect(sl.editing);
    expect_eq(sl.edit.w.panel, p);
    expect_eq(ui_focus_element(), &sl.edit.w);

    ui_layout_tree_free(&p->layout);

    expect_null(ui_focus_element());
    expect_null(sec.w.tree);
    expect_null(sec.w.panel);
    expect_eq(sec.w.node, ui_node_nil);
    expect_eq(sec.content, ui_node_nil);
    expect_null(btn.w.tree);
    expect_null(btn.w.panel);
    expect_eq(btn.w.node, ui_node_nil);
    expect_null(list.w.tree);
    expect_null(list.w.panel);
    expect_eq(list.w.node, ui_node_nil);
    expect_null(list.scroll.w.tree);
    expect_null(list.scroll.w.panel);
    expect_null(sl.w.tree);
    expect_null(sl.w.panel);
    expect_eq(sl.w.node, ui_node_nil);
    expect_null(sl.edit.w.tree);
    expect_null(sl.edit.w.panel);
    expect(!sl.editing);

    ui_section_free(&sec);
    ui_button_free(&btn);
    ui_list_free(&list);
    ui_slider_free(&sl);
    ui_panel_free(p);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case sep_section_tests[] = {
    test_case(sep_section_sep_auto_orient),
    test_case(sep_section_toggle_and_layout),
    test_case(sep_section_detach_clears_content),
    test_case(sep_section_tree_free_detaches_widgets),
};
