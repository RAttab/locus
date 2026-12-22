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
    ui_node blk = ui_node_nil;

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
    ui_node sec = ui_node_nil;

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

    // ui_layout_find_id / find_id_node resolve attached widgets by .id.
    expect_eq(ui_layout_find_id_node(&p->layout, str_lit("b1")), b1.w.node);
    expect_eq(ui_layout_find_id_node(&p->layout, str_lit("b2")), b2.w.node);
    expect_eq(ui_layout_find_id_node(&p->layout, str_lit("missing")), ui_node_nil);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("b1")), &b1.w);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("b2")), &b2.w);
    expect_null(ui_layout_find_id(&p->layout, str_lit("missing")));

    // ui_layout_list_ids enumerates visible IDs into ui_id_arr.
    ui_id_arr ids = {0};
    ui_layout_list_ids(&p->layout, &ids);
    expect_eq(ids.len, 3U);
    expect_str_eq(ids.v[0], "b1");
    expect_str_eq(ids.v[1], "b2");
    expect_str_eq(ids.v[2], "b3");

    // Focus b2 inside sec, then hide sec -> focus cleared, rects cleared, b3 shifts up.
    ui_focus_acquire(p, &b2.w);
    expect_eq(ui_focus_element(), &b2.w);

    ui_node_visible(&p->layout, sec, false);
    expect(!ui_node_is_visible(&p->layout, b2.w.node));
    expect(!ui_widget_active(&b2));
    expect_null(ui_focus_element());

    ui_panel_render(p, make_rect(0, 0, 240, 200));
    render_clear();
    expect(rect_is_nil(b2.w.r));
    expect(rect_is_nil(slot));
    expect_lt(b3.w.r.y, b3_y_open);

    // Hidden subtree is skipped by ui_layout_list_ids.
    arr_clear(&ids);
    ui_layout_list_ids(&p->layout, &ids);
    expect_eq(ids.len, 2U);
    expect_str_eq(ids.v[0], "b1");
    expect_str_eq(ids.v[1], "b3");
    arr_free(&ids);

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
    ui_node_visible(&p->layout, sec, true);
    expect(ui_layout_focus_cycle(&p->layout, &b1.w, false, &next));
    expect_eq(next, &b2.w);

    ui_panel_free(p);
    ui_test_end();
}

static void t_layout_rebuild_detach_and_non_finite(void)
{
    ui_test_begin();

    // Rebuild detaches old subtree widgets/scroll/out_rect so find_id and free_widgets
    // only see live nodes reachable from root.
    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_button *old_btn = mem_alloc_t(old_btn);
    *old_btn = ui_button(.text = "Old", .id = "old");
    struct ui_button *new_btn = mem_alloc_t(new_btn);
    *new_btn = ui_button(.text = "New", .id = "new");
    struct ui_scroll old_sc = ui_scroll_new(ui_scroll_vert);
    struct rect old_slot = rect_nil();
    ui_node blk = ui_node_nil;

    ui_layout_build_tree(&tree) {
        ui_col(.handle = &blk) {
            ui_col(.scroll = &old_sc) {
                ui_item(old_btn);
                ui_rect_slot(&old_slot, .w = ui_px(20), .h = ui_px(10));
            }
        }
    }
    expect_eq(old_btn->w.tree, &tree);
    expect_ne(old_btn->w.node, ui_node_nil);
    expect_eq(old_sc.w.tree, &tree);

    ui_layout_rebuild(&tree, blk) {
        ui_item(new_btn);
    }

    expect_null(old_btn->w.tree);
    expect_eq(old_btn->w.node, ui_node_nil);
    expect_null(old_sc.w.tree);
    expect_eq(old_sc.w.node, ui_node_nil);

    // Free old_btn and old_sc immediately after rebuild; live tree queries and teardown
    // must not dereference detached nodes.
    ui_button_free(old_btn);
    mem_free(old_btn);
    ui_scroll_free(&old_sc);

    expect_null(ui_layout_find_id(&tree, str_lit("old")));
    expect_eq(ui_layout_find_id(&tree, str_lit("new")), &new_btn->w);

    ui_layout_solve(&tree, make_rect(0, 0, 200, 100));
    expect_gt(new_btn->w.r.w, 0);

    ui_layout_free_widgets(&tree);
    mem_free(new_btn);
    ui_layout_tree_free(&tree);

    // Non-finite floats and extreme pixel values in ui_px/ui_pct/ui_grow do not overflow or crash.
    struct ui_layout_tree bad = {0};
    ui_layout_tree_init(&bad, nullptr);
    struct ui_widget w_nan = make_ui_widget(make_dim(10, 10));
    struct ui_widget w_inf = make_ui_widget(make_dim(10, 10));
    struct ui_widget w_huge = make_ui_widget(make_dim(10, 10));
    struct ui_widget w_grow = make_ui_widget(make_dim(10, 10));

    ui_layout_build_tree(&bad) {
        ui_row(.gap = 4) {
            ui_item(&w_nan, .w = ui_px(-50), .h = ui_pct(NAN));
            ui_item(&w_inf, .w = ui_pct(INFINITY), .h = ui_pct(-INFINITY));
            ui_item(&w_huge, .w = ui_px(INT64_MAX));
            ui_item(&w_grow, .w = ui_grow(NAN));
        }
    }

    ui_layout_solve(&bad, make_rect(0, 0, 300, 100));
    expect_eq(w_nan.r.w, 0);
    expect_eq(w_nan.r.h, 0);
    expect_eq(w_inf.r.w, 0);
    expect_eq(w_inf.r.h, 0);
    expect_eq(w_huge.r.w, INT32_MAX);
    expect_eq(w_grow.r.w, 0);

    ui_layout_tree_free(&bad);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static constexpr size_t layout_fuzz_pool_cap = 19;
static constexpr size_t layout_fuzz_blocks_cap = 16;
static constexpr size_t layout_fuzz_slots_cap = 32;

typedef arr(struct rect) layout_fuzz_rect_arr;

static const struct ui_dropdown_item layout_fuzz_dd_items[] = {
    { .id = 1, .text = "Alpha" },
    { .id = 2, .text = "Beta", .disabled = true },
    { .id = 3, .text = "Gamma" },
};

struct layout_fuzz_state
{
    struct ui_panel *panel;
    struct ui_label lbl[2];
    struct ui_button btn[2];
    struct ui_input in[1];
    struct ui_checkbox cb[1];
    struct ui_slider sl[1];
    struct ui_splitter sp[1];
    struct ui_section sec[1];
    struct ui_list list[1];
    struct ui_tree tree[1];
    struct ui_tabs tabs[1];
    struct ui_progress prog[1];
    struct ui_sep sep[2];
    struct ui_color color[1];
    struct ui_dropdown dd[1];
    struct ui_link link[1];
    struct ui_table table[1];
    struct ui_scroll sc[2];
    struct rect slots[layout_fuzz_slots_cap];
    unit split_target;

    struct ui_widget *pool[layout_fuzz_pool_cap];
    const char *ids[layout_fuzz_pool_cap];
    ui_node blocks[layout_fuzz_blocks_cap];
    size_t block_len;
    struct rect area;
};

static const char *const layout_fuzz_id_names[layout_fuzz_pool_cap] = {
    "w0", "w1", "w2", "w3", "w4", "w5", "w6", "w7", "w8", "w9",
    "w10", "w11", "w12", "w13", "w14", "w15", "w16", "w17", "w18",
};

static void layout_fuzz_init_pool(struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    s->split_target = 80;
    for (size_t i = 0; i < array_len(s->slots); ++i)
        s->slots[i] = rect_nil();

    s->lbl[0] = ui_label(.text = "Label A", .id = layout_fuzz_id_names[0]);
    s->lbl[1] = ui_label(.text = "Label B", .variant = ui_label_muted,
                         .id = layout_fuzz_id_names[1], .tooltip = "Lbl tip");
    s->btn[0] = ui_button(.text = "OK", .variant = ui_btn_primary,
                          .id = layout_fuzz_id_names[2], .tooltip = "Btn tip");
    s->btn[1] = ui_button(.text = "Tog", .toggle = true, .checked = test_fuzz_bool(fz),
                          .id = layout_fuzz_id_names[3]);
    s->in[0] = ui_input(.placeholder = "Search", .value = "abc",
                        .id = layout_fuzz_id_names[4], .tooltip = "Input tip");
    s->cb[0] = ui_checkbox(.text = "Check", .checked = test_fuzz_bool(fz),
                           .id = layout_fuzz_id_names[5], .tooltip = "Check tip");
    s->sl[0] = ui_slider(.value = 25.0, .min = 0.0, .max = 100.0, .step = 1.0,
                         .id = layout_fuzz_id_names[6], .tooltip = "Slider tip");
    s->sp[0] = ui_splitter(.dir = ui_dir_row, .target = &s->split_target,
                           .min = 20, .max = 200, .reset_val = 80,
                           .id = layout_fuzz_id_names[7]);
    s->sec[0] = ui_section_w(.text = "Section", .open = test_fuzz_bool(fz),
                             .id = layout_fuzz_id_names[8], .tooltip = "Sec tip");

    s->list[0] = ui_list(.id = layout_fuzz_id_names[9], .tooltip = "List tip");
    strbuf_set_cstr(ui_list_add(&s->list[0], 1), "row0");
    strbuf_set_cstr(ui_list_add(&s->list[0], 2), "row1");
    strbuf_set_cstr(ui_list_add(&s->list[0], 3), "row2");

    s->tree[0] = ui_tree(.id = layout_fuzz_id_names[10]);
    ui_tree_node root = ui_tree_index(&s->tree[0]);
    strbuf_set_cstr(ui_tree_add(&s->tree[0], ui_tree_node_nil, 1), "root");
    strbuf_set_cstr(ui_tree_add(&s->tree[0], root, 2), "leaf");

    s->tabs[0] = ui_tabs(.closable = true, .id = layout_fuzz_id_names[11]);
    strbuf_set_cstr(ui_tabs_add(&s->tabs[0], 1), "tab1");
    strbuf_set_cstr(ui_tabs_add(&s->tabs[0], 2), "tab2");

    s->prog[0] = ui_progress(.value = 0.5f, .id = layout_fuzz_id_names[12]);
    s->sep[0] = ui_sep(.orient = ui_sep_auto);
    s->sep[1] = ui_sep(.orient = ui_sep_vert, .thickness = 2, .inset = 2);
    ui_widget_set_id(&s->sep[0], layout_fuzz_id_names[13]);
    ui_widget_set_id(&s->sep[1], layout_fuzz_id_names[14]);

    s->color[0] = ui_color(.value = make_rgba(0xE8, 0x9F, 0x3C, 0xFF),
                           .alpha = true, .show_hex = test_fuzz_bool(fz),
                           .id = layout_fuzz_id_names[15]);
    s->dd[0] = ui_dropdown(.items = layout_fuzz_dd_items,
                           .len = array_len(layout_fuzz_dd_items),
                           .selected = 1, .id = layout_fuzz_id_names[16]);
    s->link[0] = ui_link(.text = "Docs", .id = layout_fuzz_id_names[17],
                         .tooltip = "Link tip");
    const struct ui_table_col table_cols[] = {
        { .title = "Name", .w = ui_grow(1), .sortable = true },
        { .title = "Val", .w = ui_px(60), .align = ui_table_right, .mono = true },
    };
    s->table[0] = ui_table(.cols = table_cols,
                           .cols_len = array_len(table_cols),
                           .id = layout_fuzz_id_names[18]);
    size_t r0 = ui_table_add(&s->table[0], 1);
    strbuf_set_cstr(ui_table_cell(&s->table[0], r0, 0), "Item A");
    strbuf_set_cstr(ui_table_cell(&s->table[0], r0, 1), "12");
    size_t r1 = ui_table_add(&s->table[0], 2);
    strbuf_set_cstr(ui_table_cell(&s->table[0], r1, 0), "Item B");
    strbuf_set_cstr(ui_table_cell(&s->table[0], r1, 1), "45");

    enum ui_scroll_axis ax0 = test_fuzz_bool(fz) ? ui_scroll_vert : ui_scroll_both;
    s->sc[0] = ui_scroll_new(ax0);
    s->sc[1] = ui_scroll_new(ui_scroll_hori);

    s->pool[0] = &s->lbl[0].w;
    s->pool[1] = &s->lbl[1].w;
    s->pool[2] = &s->btn[0].w;
    s->pool[3] = &s->btn[1].w;
    s->pool[4] = &s->in[0].w;
    s->pool[5] = &s->cb[0].w;
    s->pool[6] = &s->sl[0].w;
    s->pool[7] = &s->sp[0].w;
    s->pool[8] = &s->sec[0].w;
    s->pool[9] = &s->list[0].w;
    s->pool[10] = &s->tree[0].w;
    s->pool[11] = &s->tabs[0].w;
    s->pool[12] = &s->prog[0].w;
    s->pool[13] = &s->sep[0].w;
    s->pool[14] = &s->sep[1].w;
    s->pool[15] = &s->color[0].w;
    s->pool[16] = &s->dd[0].w;
    s->pool[17] = &s->link[0].w;
    s->pool[18] = &s->table[0].w;
    for (size_t i = 0; i < layout_fuzz_pool_cap; ++i)
        s->ids[i] = layout_fuzz_id_names[i];
}

static void layout_fuzz_free_pool(struct layout_fuzz_state *s)
{
    ui_label_free(&s->lbl[0]);
    ui_label_free(&s->lbl[1]);
    ui_button_free(&s->btn[0]);
    ui_button_free(&s->btn[1]);
    ui_input_free(&s->in[0]);
    ui_checkbox_free(&s->cb[0]);
    ui_slider_free(&s->sl[0]);
    ui_splitter_free(&s->sp[0]);
    ui_section_free(&s->sec[0]);
    ui_list_free(&s->list[0]);
    ui_tree_free(&s->tree[0]);
    ui_tabs_free(&s->tabs[0]);
    ui_progress_free(&s->prog[0]);
    ui_sep_free(&s->sep[0]);
    ui_sep_free(&s->sep[1]);
    ui_color_free(&s->color[0]);
    ui_dropdown_free(&s->dd[0]);
    ui_link_free(&s->link[0]);
    ui_table_free(&s->table[0]);
    ui_scroll_free(&s->sc[0]);
    ui_scroll_free(&s->sc[1]);
    memset(s->pool, 0, sizeof(s->pool));
}

static struct ui_len layout_fuzz_rand_len(struct test_fuzz *fz, bool allow_grow)
{
    static constexpr float edge_vals[] = {
        0.0f, -12.0f, 1.0f, 0.25f, 0.5f, 2.0f, 40.0f, 1e20f, NAN, INFINITY, -INFINITY,
    };

    struct ui_len len = ui_fit();
    uint64_t kind = test_fuzz_range(fz, 0, allow_grow ? 3 : 2);
    switch (kind)
    {
    case 0: { len = ui_fit(); break; }
    case 1: {
        static constexpr unit edge_px[] = { 0, -12, 1, 40, INT32_MAX, INT64_MAX, INT64_MIN };
        unit v = test_fuzz_chance(fz, 1, 3)
            ? edge_px[test_fuzz_index(fz, array_len(edge_px))]
            : (unit) test_fuzz_irange(fz, 1, 160);
        len = ui_px(v);
        break;
    }
    case 2: {
        float p = test_fuzz_chance(fz, 1, 3)
            ? edge_vals[test_fuzz_index(fz, array_len(edge_vals))]
            : (float) test_fuzz_f64(fz, 0.05, 1.0);
        len = ui_pct(p);
        break;
    }
    default: {
        float g = test_fuzz_chance(fz, 1, 3)
            ? edge_vals[test_fuzz_index(fz, array_len(edge_vals))]
            : (float) test_fuzz_f64(fz, 0.5, 4.0);
        len = ui_grow(g);
        break;
    }
    }

    if (test_fuzz_chance(fz, 1, 3)) {
        static constexpr unit bounds[] = { 0, -5, 10, 40, 120, 5000 };
        unit mn = bounds[test_fuzz_index(fz, array_len(bounds))];
        unit mx = bounds[test_fuzz_index(fz, array_len(bounds))];
        len = ui_len_clamp(len, mn, mx);
    }
    return len;
}

static enum ui_align layout_fuzz_rand_align(struct test_fuzz *fz)
{
    static constexpr enum ui_align aligns[] = {
        ui_align_start, ui_align_center, ui_align_end, ui_align_stretch,
    };
    return aligns[test_fuzz_index(fz, array_len(aligns))];
}

static struct ui_box_opts layout_fuzz_rand_box_opts(
        struct test_fuzz *fz, struct layout_fuzz_state *s, bool allow_scroll)
{
    struct ui_box_opts opts = {
        .w = layout_fuzz_rand_len(fz, true),
        .h = layout_fuzz_rand_len(fz, true),
        .gap = (unit) test_fuzz_irange(fz, 0, 16),
        .gap_y = (unit) test_fuzz_irange(fz, 0, 16),
        .pad = make_dim(
                (unit) test_fuzz_irange(fz, 0, 12),
                (unit) test_fuzz_irange(fz, 0, 12)),
        .align = layout_fuzz_rand_align(fz),
        .hidden = test_fuzz_chance(fz, 1, 8),
    };

    for (size_t c = 0; c < ui_grid_max_cols; ++c)
        opts.cols[c] = layout_fuzz_rand_len(fz, true);

    if (allow_scroll && test_fuzz_chance(fz, 1, 3)) {
        for (size_t i = 0; i < array_len(s->sc); ++i) {
            if (!s->sc[i].w.tree) {
                opts.scroll = &s->sc[i];
                break;
            }
        }
    }

    return opts;
}

static void layout_fuzz_collect_blocks_walk(
        const struct ui_layout_tree *tree, ui_node ix, struct layout_fuzz_state *s)
{
    if (ix == ui_node_nil || ix >= tree->nodes.len) return;
    const struct ui_node *n = &tree->nodes.v[ix];
    bool is_box = (n->kind == ui_node_col || n->kind == ui_node_row || n->kind == ui_node_grid);
    if (!is_box) return;

    if (s->block_len < layout_fuzz_blocks_cap)
        s->blocks[s->block_len++] = ix;

    for (ui_node c = n->tree.first; c != ui_node_nil; c = tree->nodes.v[c].tree.next)
        layout_fuzz_collect_blocks_walk(tree, c, s);
}

static void layout_fuzz_refresh_blocks(struct layout_fuzz_state *s)
{
    s->block_len = 0;
    if (!s->panel || s->panel->layout.root == ui_node_nil) return;
    layout_fuzz_collect_blocks_walk(&s->panel->layout, s->panel->layout.root, s);
}

static struct ui_widget *layout_fuzz_take_free_widget(
        struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    size_t avail[layout_fuzz_pool_cap] = {0};
    size_t count = 0;
    for (size_t i = 0; i < layout_fuzz_pool_cap; ++i) {
        if (ui_widget_valid(s->pool[i]) && !s->pool[i]->tree)
            avail[count++] = i;
    }
    if (!count) return nullptr;
    return s->pool[avail[test_fuzz_index(fz, count)]];
}

static struct rect *layout_fuzz_take_free_slot(
        struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    const struct ui_layout_tree *tree = &s->panel->layout;
    size_t avail[layout_fuzz_slots_cap] = {0};
    size_t count = 0;

    for (size_t k = 0; k < layout_fuzz_slots_cap; ++k) {
        bool used = false;
        for (size_t i = 0; i < tree->nodes.len; ++i) {
            if (tree->nodes.v[i].kind == ui_node_custom &&
                tree->nodes.v[i].ref.rect == &s->slots[k]) {
                used = true;
                break;
            }
        }
        if (!used) avail[count++] = k;
    }
    if (!count) return nullptr;
    return &s->slots[avail[test_fuzz_index(fz, count)]];
}

static void layout_fuzz_emit_leaf(
        struct test_fuzz *fz, struct layout_fuzz_state *s, bool in_grid)
{
    uint64_t pick = test_fuzz_range(fz, 0, 5);
    if (pick == 0) {
        ui_spacer();
        return;
    }

    struct ui_item_opts opts = {
        .w = layout_fuzz_rand_len(fz, true),
        .h = layout_fuzz_rand_len(fz, true),
        .align = layout_fuzz_rand_align(fz),
        .col_span = in_grid ? (uint8_t) test_fuzz_range(fz, 0, 9) : 0,
    };

    if (pick == 1) {
        struct rect *slot = layout_fuzz_take_free_slot(fz, s);
        if (slot) ui_builder_rect_slot(slot, opts);
        else ui_spacer();
        return;
    }

    struct ui_widget *w = layout_fuzz_take_free_widget(fz, s);
    if (!w) {
        ui_spacer();
        return;
    }

    if (w == &s->sec[0].w) {
        struct ui_box_opts sec_opts = layout_fuzz_rand_box_opts(fz, s, false);
        ui_section(&s->sec[0], .gap = sec_opts.gap, .pad = sec_opts.pad,
                   .align = sec_opts.align, .w = sec_opts.w, .h = sec_opts.h)
        {
            struct ui_widget *inner = layout_fuzz_take_free_widget(fz, s);
            if (inner) {
                ui_builder_item(inner, (struct ui_item_opts) {
                    .w = layout_fuzz_rand_len(fz, true),
                    .h = layout_fuzz_rand_len(fz, true),
                    .align = layout_fuzz_rand_align(fz),
                });
            }
            else {
                ui_spacer();
            }
        }
        return;
    }

    ui_builder_item(w, opts);
}

static void layout_fuzz_emit_subtree(
        struct test_fuzz *fz, struct layout_fuzz_state *s, size_t depth, bool in_grid)
{
    size_t items = (size_t) test_fuzz_range(fz, 0, 4);
    for (size_t i = 0; i < items; ++i) {
        if (depth < 3 && test_fuzz_chance(fz, 1, 3)) {
            struct ui_box_opts box = layout_fuzz_rand_box_opts(fz, s, true);
            uint64_t kind = test_fuzz_range(fz, 0, 2);
            if (kind == 0) {
                ui_col(.w = box.w, .h = box.h, .gap = box.gap, .pad = box.pad,
                       .align = box.align, .hidden = box.hidden, .scroll = box.scroll)
                {
                    layout_fuzz_emit_subtree(fz, s, depth + 1, false);
                }
            }
            else if (kind == 1) {
                ui_row(.w = box.w, .h = box.h, .gap = box.gap, .pad = box.pad,
                       .align = box.align, .hidden = box.hidden, .scroll = box.scroll)
                {
                    layout_fuzz_emit_subtree(fz, s, depth + 1, false);
                }
            }
            else {
                uint8_t ncols = (uint8_t) test_fuzz_range(fz, 1, ui_grid_max_cols);
                ui_grid(ncols, .w = box.w, .h = box.h, .gap = box.gap,
                        .gap_y = box.gap_y, .pad = box.pad, .align = box.align,
                        .hidden = box.hidden, .scroll = box.scroll,
                        .cols = { box.cols[0], box.cols[1], box.cols[2], box.cols[3],
                                  box.cols[4], box.cols[5], box.cols[6], box.cols[7] })
                {
                    layout_fuzz_emit_subtree(fz, s, depth + 1, true);
                }
            }
        }
        else {
            layout_fuzz_emit_leaf(fz, s, in_grid);
        }
    }
}

static struct rect layout_fuzz_pick_area(struct test_fuzz *fz)
{
    static const struct rect edge_areas[] = {
        { 0, 0, 0, 0 },
        { 0, 0, 1, 1 },
        { 0, 0, 10, 10 },
        { 0, 0, 300, 600 },
        { 0, 0, 1920, 1080 },
        { 0, 0, 10000, 10000 },
        { -120, -80, 300, 200 },
        { 40, 25, 420, 310 },
    };

    if (test_fuzz_chance(fz, 2, 3))
        return edge_areas[test_fuzz_index(fz, array_len(edge_areas))];

    return make_rect(
            (unit) test_fuzz_irange(fz, -200, 200),
            (unit) test_fuzz_irange(fz, -200, 200),
            (unit) test_fuzz_range(fz, 0, 1920),
            (unit) test_fuzz_range(fz, 0, 1080));
}

static void layout_fuzz_check_siblings(
        const struct ui_layout_tree *tree, const struct ui_node *n)
{
    if (n->kind != ui_node_col && n->kind != ui_node_row) return;
    if (n->box.gap.x < 0) return;

    bool is_row = (n->kind == ui_node_row);
    bool has_prev = false;
    unit prev_end = 0;

    for (ui_node c = n->tree.first; c != ui_node_nil; c = tree->nodes.v[c].tree.next) {
        const struct ui_node *cn = &tree->nodes.v[c];
        if (!cn->visible) continue;

        unit pos = is_row ? cn->out.rect.x : cn->out.rect.y;
        unit sz = is_row ? cn->out.rect.w : cn->out.rect.h;
        if (has_prev) {
            unit next_cursor = 0;
            if (!ckd_add(&next_cursor, prev_end, n->box.gap.x))
                expect_ge(pos, prev_end);
        }
        has_prev = !ckd_add(&prev_end, pos, sz);
    }
}

static void layout_fuzz_check_tree_walk(
        const struct layout_fuzz_state *s,
        const struct ui_layout_tree *tree,
        ui_node ix,
        bool ancestor_vis,
        struct bits *slot_vis)
{
    if (ix == ui_node_nil || ix >= tree->nodes.len) return;
    const struct ui_node *n = &tree->nodes.v[ix];
    bool vis = ancestor_vis && n->visible;

    if (!vis) {
        expect(rect_is_nil(n->out.rect));
        if (n->kind == ui_node_item && n->ref.widget)
            expect(rect_is_nil(n->ref.widget->r));
    }
    else {
        expect_ge(n->out.rect.w, 0);
        expect_ge(n->out.rect.h, 0);
        expect_ge(n->out.measured.w, 0);
        expect_ge(n->out.measured.h, 0);

        if (n->kind == ui_node_item && n->ref.widget)
            expect(rect_eq(n->ref.widget->r, n->out.rect));
        if (n->kind == ui_node_custom && n->ref.rect) {
            expect(rect_eq(*n->ref.rect, n->out.rect));
            for (size_t k = 0; k < layout_fuzz_slots_cap; ++k) {
                if (n->ref.rect == &s->slots[k]) bits_set(slot_vis, k);
            }
        }
        if (n->ref.scroll) ui_test_check_scroll(n->ref.scroll);
        layout_fuzz_check_siblings(tree, n);
    }

    for (ui_node c = n->tree.first; c != ui_node_nil; c = tree->nodes.v[c].tree.next)
        layout_fuzz_check_tree_walk(s, tree, c, vis, slot_vis);
}

static void layout_fuzz_check_ids_parity(const struct layout_fuzz_state *s)
{
    const struct ui_layout_tree *tree = &s->panel->layout;
    ui_id_arr ids = {0};
    ui_layout_list_ids(tree, &ids);

    for (size_t i = 0; i < ids.len; ++i) {
        struct str id = make_str_cstr(ids.v[i]);
        const struct ui_widget *w = ui_layout_find_id(tree, id);
        expect_not_null(w);
        if (!w) continue;

        struct rect er = ui_layout_elem_rect(tree, id);
        expect_gt(er.w, 0);
        expect_gt(er.h, 0);
        if (str_ends_with(id, str_lit(".swatch"))) {
            const struct ui_color *c = (const struct ui_color *) w;
            expect(rect_eq(er, rect_intersect(ui_color_swatch_rect(c), ui_widget_visible_rect(w))));
        }
        else if (str_ends_with(id, str_lit(".popover"))) {
            const struct ui_color *c = (const struct ui_color *) w;
            expect(ui_color_is_open(c));
            expect(rect_eq(er, ui_color_popover_rect()));
        }
        else {
            expect(rect_eq(er, ui_widget_visible_rect(w)));
        }
    }

    for (size_t i = 0; i < layout_fuzz_pool_cap; ++i) {
        const struct ui_widget *w = s->pool[i];
        if (!ui_widget_valid(w) || w->tree != tree || w->node == ui_node_nil) continue;

        struct str id = make_str_cstr(s->ids[i]);
        expect_eq(ui_layout_find_id(tree, id), w);
        struct rect vr = ui_widget_visible_rect(w);
        expect(rect_eq(ui_layout_elem_rect(tree, id), vr));

        bool listed = false;
        for (size_t j = 0; j < ids.len; ++j) {
            if (strcmp(ids.v[j], s->ids[i]) == 0) {
                listed = true;
                break;
            }
        }
        expect_eq(listed, (bool) (vr.w > 0 && vr.h > 0));
    }
    arr_free(&ids);
}

static void layout_fuzz_snap_rects(
        const struct layout_fuzz_state *s,
        layout_fuzz_rect_arr *node_rects,
        struct rect pool_rects[layout_fuzz_pool_cap],
        struct rect slot_rects[layout_fuzz_slots_cap])
{
    const struct ui_layout_tree *tree = &s->panel->layout;
    arr_resize(node_rects, tree->nodes.len);
    for (size_t i = 0; i < tree->nodes.len; ++i)
        node_rects->v[i] = tree->nodes.v[i].out.rect;
    for (size_t i = 0; i < layout_fuzz_pool_cap; ++i) {
        pool_rects[i] = ui_widget_valid(s->pool[i]) ? s->pool[i]->r : rect_nil();
    }
    for (size_t i = 0; i < layout_fuzz_slots_cap; ++i)
        slot_rects[i] = s->slots[i];
}

static void layout_fuzz_expect_rects_eq(
        const struct layout_fuzz_state *s,
        const layout_fuzz_rect_arr *node_rects,
        const struct rect pool_rects[layout_fuzz_pool_cap],
        const struct rect slot_rects[layout_fuzz_slots_cap])
{
    const struct ui_layout_tree *tree = &s->panel->layout;
    expect_eq(tree->nodes.len, node_rects->len);
    size_t n = locus_min(tree->nodes.len, node_rects->len);
    for (size_t i = 0; i < n; ++i)
        expect(rect_eq(tree->nodes.v[i].out.rect, node_rects->v[i]));
    for (size_t i = 0; i < layout_fuzz_pool_cap; ++i) {
        if (ui_widget_valid(s->pool[i]))
            expect(rect_eq(s->pool[i]->r, pool_rects[i]));
    }
    for (size_t i = 0; i < layout_fuzz_slots_cap; ++i)
        expect(rect_eq(s->slots[i], slot_rects[i]));
}

static void layout_fuzz_build_fresh(
        struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    if (s->panel) {
        ui_panel_free(s->panel);
        s->panel = nullptr;
    }
    layout_fuzz_free_pool(s);
    layout_fuzz_init_pool(fz, s);

    s->area = layout_fuzz_pick_area(fz);
    struct dim pd = make_dim(
            locus_max(s->area.w, (unit) 1),
            locus_max(s->area.h, (unit) 1));
    s->panel = test_fuzz_bool(fz)
        ? ui_panel_alloc_title(pd, "lay_fuzz")
        : ui_panel_alloc_framed(pd, "lay_fuzz");
    require_not_null(s->panel);

    ui_layout_build(s->panel) {
        layout_fuzz_emit_subtree(fz, s, 1, false);
    }
    layout_fuzz_refresh_blocks(s);
    ui_layout_solve(&s->panel->layout, s->area);
}

static void layout_fuzz_op_rebuild_full(
        struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    layout_fuzz_build_fresh(fz, s);
}

static void layout_fuzz_op_rebuild_sub(
        struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    if (!s->block_len) return;
    ui_node blk = s->blocks[test_fuzz_index(fz, s->block_len)];
    bool in_grid = (s->panel->layout.nodes.v[blk].kind == ui_node_grid);

    for (size_t i = 0; i < array_len(s->slots); ++i)
        s->slots[i] = rect_nil();

    ui_layout_rebuild(&s->panel->layout, blk) {
        layout_fuzz_emit_subtree(fz, s, 1, in_grid);
    }
    layout_fuzz_refresh_blocks(s);
}

static void layout_fuzz_op_visibility_flags(
        struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 4))
    {
    case 0: {
        if (!s->block_len) return;
        ui_node blk = s->blocks[test_fuzz_index(fz, s->block_len)];
        ui_node_visible(&s->panel->layout, blk, test_fuzz_bool(fz));
        break;
    }
    case 1: {
        struct ui_widget *w = s->pool[test_fuzz_index(fz, layout_fuzz_pool_cap)];
        if (ui_widget_valid(w)) ui_widget_visible(w, test_fuzz_bool(fz));
        break;
    }
    case 2: {
        struct ui_widget *w = s->pool[test_fuzz_index(fz, layout_fuzz_pool_cap)];
        if (ui_widget_valid(w)) ui_widget_disabled(w, test_fuzz_bool(fz));
        break;
    }
    case 3: {
        if (ui_widget_valid(&s->sec[0].w))
            ui_section_set_open(&s->sec[0], test_fuzz_bool(fz));
        break;
    }
    default: {
        struct ui_widget *w = s->pool[test_fuzz_index(fz, layout_fuzz_pool_cap)];
        if (ui_widget_valid(w) && w->tree && w->node != ui_node_nil) {
            ui_node_set_w(w->tree, w->node,
                    test_fuzz_bool(fz) ? ui_grow(1) : ui_px((unit) test_fuzz_range(fz, 0, 120)));
            ui_node_set_h(w->tree, w->node,
                    test_fuzz_bool(fz) ? ui_fit() : ui_px((unit) test_fuzz_range(fz, 0, 60)));
        }
        break;
    }
    }
}

static void layout_fuzz_op_solve_render(
        struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    s->area = layout_fuzz_pick_area(fz);
    bool via_panel = test_fuzz_bool(fz);

    layout_fuzz_rect_arr node_rects = {0};
    struct rect pool_rects[layout_fuzz_pool_cap] = {0};
    struct rect slot_rects[layout_fuzz_slots_cap] = {0};

    if (via_panel) {
        ui_panel_resize(s->panel, make_dim(
                locus_max(s->area.w, (unit) 1), locus_max(s->area.h, (unit) 1)));
        render_clear();
        ui_panel_render(s->panel, s->area);
        ui_overlay_render();
        ui_tooltip_render();
        ui_test_check_render_flush(test_loc_here());
        expect(!s->panel->layout.dirty);

        layout_fuzz_snap_rects(s, &node_rects, pool_rects, slot_rects);
        ui_panel_render(s->panel, s->area);
        ui_overlay_render();
        ui_tooltip_render();
        ui_test_check_render_flush(test_loc_here());
        layout_fuzz_expect_rects_eq(s, &node_rects, pool_rects, slot_rects);
    }
    else {
        ui_layout_solve(&s->panel->layout, s->area);
        expect(!s->panel->layout.dirty);
        layout_fuzz_snap_rects(s, &node_rects, pool_rects, slot_rects);

        ui_layout_tree_dirty(&s->panel->layout);
        ui_layout_solve(&s->panel->layout, s->area);
        expect(!s->panel->layout.dirty);
        layout_fuzz_expect_rects_eq(s, &node_rects, pool_rects, slot_rects);

        render_clear();
        ui_layout_render(&s->panel->layout, s->area);
        ui_overlay_render();
        ui_test_check_render_flush(test_loc_here());
        layout_fuzz_expect_rects_eq(s, &node_rects, pool_rects, slot_rects);

        ui_layout_render(&s->panel->layout, s->area);
        ui_overlay_render();
        ui_test_check_render_flush(test_loc_here());
        layout_fuzz_expect_rects_eq(s, &node_rects, pool_rects, slot_rects);
    }

    if (test_fuzz_chance(fz, 1, 3)) {
        struct ui_widget *mw = s->pool[test_fuzz_index(fz, layout_fuzz_pool_cap)];
        if (ui_widget_valid(mw))
            ui_test_check_measure(test_loc_here(), mw);
    }
    arr_free(&node_rects);
}

static void layout_fuzz_op_event(
        struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    struct ui_layout_tree *tree = &s->panel->layout;
    struct ui_widget *hw = s->pool[test_fuzz_index(fz, layout_fuzz_pool_cap)];
    struct pos mp = (ui_widget_valid(hw) && hw->tree == tree && hw->w > 0 && hw->h > 0)
        ? make_pos(hw->x + hw->w / 2, hw->y + hw->h / 2)
        : make_pos(s->area.x + 4, s->area.y + 4);

    ev_inject_mouse(mp, true);
    if (test_fuzz_chance(fz, 1, 3)) {
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    }
    if (test_fuzz_chance(fz, 1, 2))
        ev_inject_scroll(0.0, (double) test_fuzz_irange(fz, -4, 4));
    if (test_fuzz_chance(fz, 1, 3))
        ev_inject_key(ev_key_tab, ev_state_down, test_fuzz_bool(fz) ? ev_mods_shift : ev_mods_nil);

    ui_overlay_event();
    if (test_fuzz_bool(fz)) {
        enum ui_panel_ev pev = ui_panel_event(s->panel);
        if (pev == ui_panel_ev_nil) {
            if (s->color[0].w.tree == tree) (void) ui_color_event(&s->color[0]);
            if (s->dd[0].w.tree == tree) (void) ui_dropdown_event(&s->dd[0]);
            if (s->table[0].w.tree == tree) (void) ui_table_event(&s->table[0]);
            ui_panel_event_consume(s->panel);
        }
        else if (pev == ui_panel_ev_close) {
            expect(!s->panel->visible);
            ui_panel_show(s->panel);
        }
    }
    else {
        ui_layout_event(tree);
        ui_layout_scroll_event(tree);
        ui_layout_hover_tooltip(tree);
    }
    ev_inject_reset();
}

static void layout_fuzz_op_focus_and_queries(
        struct test_fuzz *fz, struct layout_fuzz_state *s)
{
    struct ui_layout_tree *tree = &s->panel->layout;
    struct ui_widget *cur = ui_focus_element();
    if (test_fuzz_chance(fz, 1, 3)) cur = nullptr;
    else if (test_fuzz_chance(fz, 1, 3))
        cur = s->pool[test_fuzz_index(fz, layout_fuzz_pool_cap)];

    struct ui_widget *next = nullptr;
    bool reverse = test_fuzz_bool(fz);
    if (ui_layout_focus_cycle(tree, cur, reverse, &next)) {
        expect_not_null(next);
        if (next) {
            expect(ui_widget_valid(next));
            expect(ui_widget_active(next));
            expect(next->tabbable);
            if (test_fuzz_bool(fz))
                ui_focus_acquire(s->panel, next);
        }
    }

    size_t id_ix = test_fuzz_index(fz, layout_fuzz_pool_cap);
    struct str id = test_fuzz_chance(fz, 1, 5)
        ? str_lit("missing")
        : make_str_cstr(s->ids[id_ix]);
    struct ui_widget *found = ui_layout_find_id(tree, id);
    struct rect r = ui_layout_elem_rect(tree, id);
    if (found) {
        expect(ui_widget_valid(found));
        if (!tree->dirty && ui_widget_active(found)) {
            expect_ge(r.w, 0);
            expect_ge(r.h, 0);
        }
    }
    else {
        expect(rect_is_nil(r));
    }

    if (s->block_len) {
        ui_node blk = s->blocks[test_fuzz_index(fz, s->block_len)];
        (void) ui_node_rect(tree, blk);
        (void) ui_node_clip_rect(tree, blk, s->area);
    }

    struct ui_widget *hw = s->pool[test_fuzz_index(fz, layout_fuzz_pool_cap)];
    struct pos mp = (ui_widget_valid(hw) && hw->tree == tree && hw->w > 0 && hw->h > 0)
        ? make_pos(hw->x + hw->w / 2, hw->y + hw->h / 2)
        : make_pos(s->area.x + 4, s->area.y + 4);
    ev_inject_mouse(mp, true);
    ui_layout_hover_tooltip(tree);
    ev_inject_reset();
}

static void layout_fuzz_check_invariants(
        struct test_loc loc, struct layout_fuzz_state *s)
{
    test_scope_push(loc, "area=(%ld,%ld,%ld,%ld) dirty=%d",
                    s->area.x, s->area.y, s->area.w, s->area.h,
                    s->panel->layout.dirty);

    ui_test_check_globals(loc);

    struct ui_layout_tree *tree = &s->panel->layout;
    if (!tree->dirty) {
        locus_cleanup(bits_free) struct bits slot_vis = {0};
        bits_grow(&slot_vis, layout_fuzz_slots_cap);
        if (tree->root != ui_node_nil && tree->nodes.len)
            layout_fuzz_check_tree_walk(s, tree, tree->root, true, &slot_vis);
        for (size_t k = 0; k < layout_fuzz_slots_cap; ++k) {
            if (!bits_test(&slot_vis, k)) expect(rect_is_nil(s->slots[k]));
        }
        layout_fuzz_check_ids_parity(s);
    }

    struct ui_panel *fp = ui_focus_panel();
    if (fp && fp == s->panel)
        expect(ui_focus_panel_exists(fp));

    test_scope_pop();
}

static void t_layout_fuzz(void)
{
    static const test_fuzz_op_t(struct layout_fuzz_state) ops[] = {
        { 2, "rebuild_full",      layout_fuzz_op_rebuild_full },
        { 3, "rebuild_sub",       layout_fuzz_op_rebuild_sub },
        { 3, "visibility_flags",  layout_fuzz_op_visibility_flags },
        { 4, "solve_render",      layout_fuzz_op_solve_render },
        { 3, "event",             layout_fuzz_op_event },
        { 3, "focus_and_queries", layout_fuzz_op_focus_and_queries },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_menu_close_popup();
        ui_focus_reset();
        ui_tooltip_unset();
        ui_clipboard_clear();

        struct layout_fuzz_state s = {0};
        layout_fuzz_build_fresh(&fz, &s);
        layout_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 40, layout_fuzz_check_invariants);

        ui_menu_close_popup();
        ui_panel_free(s.panel);
        s.panel = nullptr;
        layout_fuzz_free_pool(&s);
        ui_tooltip_unset();
        ui_clipboard_clear();
        ui_focus_reset();
        ev_inject_reset();
        render_clear();
        ui_test_check_teardown(test_loc_here());
    }

    ui_test_end();
}


static void layout_early_return_helper(
        struct ui_layout_tree *tree, struct ui_widget *a, struct ui_widget *b)
{
    ui_layout_build_tree(tree) {
        ui_col(.gap = 4) {
            ui_item(a);
            ui_row(.gap = 4) {
                ui_item(b);
                return;
            }
        }
    }
}

static void t_layout_builder_early_exit(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_widget a = make_ui_widget(make_dim(40, 20));
    struct ui_widget b = make_ui_widget(make_dim(50, 20));
    struct ui_widget c = make_ui_widget(make_dim(60, 20));

    // Early return inside nested ui_col / ui_row unwinds all scopes cleanly.
    layout_early_return_helper(&tree, &a, &b);
    ui_layout_solve(&tree, make_rect(0, 0, 200, 100));
    expect_eq(a.r.w, 40);
    expect_eq(b.r.w, 50);

    // Early break inside ui_col and ui_layout_build_tree leaves builder clean.
    ui_layout_build_tree(&tree) {
        ui_col(.gap = 4) {
            ui_item(&a);
            break;
        }
        ui_item(&c);
        break;
    }
    ui_layout_solve(&tree, make_rect(0, 0, 200, 100));
    expect_eq(a.r.w, 40);
    expect_eq(c.r.w, 200);
    expect_eq(c.r.h, 20);

    // Subsequent build succeeds (proving ui_builder_cur was reset to nullptr).
    ui_layout_build_tree(&tree) {
        ui_item(&b);
    }
    ui_layout_solve(&tree, make_rect(0, 0, 200, 100));
    expect_eq(b.r.w, 200);
    expect_eq(b.r.h, 20);

    ui_layout_tree_free(&tree);
    ui_test_end();
}


static void t_layout_grow_mixed_min_max_clamp(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_widget a = make_ui_widget(make_dim(10, 20));
    struct ui_widget b = make_ui_widget(make_dim(10, 20));
    struct ui_widget c = make_ui_widget(make_dim(10, 20));

    // Equal weights: max=30 freezes child a; remaining 270 splits evenly (135, 135)
    // without falsely pinning child b to its min=120.
    ui_layout_build_tree(&tree) {
        ui_row() {
            ui_item(&a, .w = ui_len_clamp(ui_grow(1), 0, 30));
            ui_item(&b, .w = ui_len_clamp(ui_grow(1), 120, 0));
            ui_item(&c, .w = ui_grow(1));
        }
    }
    ui_layout_solve(&tree, make_rect(0, 0, 300, 40));
    expect_eq(a.r.w, 30);
    expect_eq(b.r.w, 135);
    expect_eq(c.r.w, 135);
    expect_eq(a.r.w + b.r.w + c.r.w, 300);

    // Opposite direction: min=200 freezes child b; remaining 100 splits (50, 50)
    // without falsely pinning child a to max=80.
    ui_layout_build_tree(&tree) {
        ui_row() {
            ui_item(&a, .w = ui_len_clamp(ui_grow(1), 0, 80));
            ui_item(&b, .w = ui_len_clamp(ui_grow(1), 200, 0));
            ui_item(&c, .w = ui_grow(1));
        }
    }
    ui_layout_solve(&tree, make_rect(0, 0, 300, 40));
    expect_eq(a.r.w, 50);
    expect_eq(b.r.w, 200);
    expect_eq(c.r.w, 50);
    expect_eq(a.r.w + b.r.w + c.r.w, 300);

    ui_layout_tree_free(&tree);
    ui_test_end();
}

static void t_layout_node_set_gap(void)
{
    ui_test_begin();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    struct ui_widget a = make_ui_widget(make_dim(50, 20));
    struct ui_widget b = make_ui_widget(make_dim(50, 20));
    struct ui_widget c = make_ui_widget(make_dim(30, 15));
    struct ui_widget d = make_ui_widget(make_dim(30, 15));
    ui_node row = ui_node_nil;
    ui_node col = ui_node_nil;

    ui_layout_build_tree(&tree) {
        ui_col(.gap = 4, .handle = &col) {
            ui_row(.gap = 4, .handle = &row) {
                ui_item(&a);
                ui_item(&b);
            }
            ui_item(&c);
            ui_item(&d);
        }
    }

    ui_layout_solve(&tree, make_rect(0, 0, 300, 200));
    expect(!tree.dirty);
    expect_eq(b.r.x, 54);
    expect_eq(c.r.y, 24);
    expect_eq(d.r.y, 43);

    // Null/nil guards are harmless no-ops.
    ui_node_set_gap(nullptr, row, 12);
    ui_node_set_gap(&tree, ui_node_nil, 12);

    ui_node_set_gap(&tree, row, 16);
    expect(tree.dirty);
    ui_layout_solve(&tree, make_rect(0, 0, 300, 200));
    expect(!tree.dirty);
    expect_eq(b.r.x, 66);

    ui_node_set_gap(&tree, col, 12);
    expect(tree.dirty);
    ui_layout_solve(&tree, make_rect(0, 0, 300, 200));
    expect(!tree.dirty);
    expect_eq(c.r.y, 32);
    expect_eq(d.r.y, 59);

    ui_layout_tree_free(&tree);
    ui_test_end();
}

static void t_layout_box_bg_and_border_render(void)
{
    constexpr struct dim vp = { 120, 80 };
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp,
        .no_msaa = true,
    })));
    ui_init();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);
    struct ui_label lbl = ui_label(.text = "Pick");
    ui_node box = ui_node_nil;

    ui_layout_build_tree(&tree) {
        ui_col(.handle = &box, .pad = make_dim(8, 8),
                .bg = ui_st.pick.bg, .border = ui_st.pick.border.base, .radius = 0) {
            ui_item(&lbl, .h = ui_px(20));
        }
    }

    struct rect area = make_rect(10, 10, 100, 60);
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
    });
    require_not_null(rt);

    render_target_begin(rt, make_rgba(12, 14, 18, 255));
    render_layer_push(1);
    ui_layout_render(&tree, area);
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    render_target_free(rt);
    require(!image_is_nil(img));

    // Top border pixel at (60, 10) matches pick.border; interior pixel (14, 42) blends pick.bg over clear.
    struct rgba bpx = img.px[10 * img.w + 60];
    struct rgba ipx = img.px[42 * img.w + 14];
    struct rgba opx = img.px[2 * img.w + 2];
    expect_le(abs((int) bpx.r - (int) ui_st.pick.border.base.r), 4);
    expect_le(abs((int) bpx.g - (int) ui_st.pick.border.base.g), 4);
    expect_le(abs((int) bpx.b - (int) ui_st.pick.border.base.b), 4);
    expect_gt(ipx.r, opx.r + 4);

    ui_label_free(&lbl);
    ui_layout_tree_free(&tree);
    ui_close();
    engine_close();
}

static void t_layout_prefix_slabs_and_color_sub_ids(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(300, 320), "Prefix");
    require_not_null(p);

    struct ui_input name = ui_input(.id = "name");
    struct ui_input width = ui_input(.id = "w");
    struct ui_input plain = ui_input();
    struct ui_color tint = ui_color(
            .value = make_rgba(0x40, 0x80, 0xC0, 0xFF),
            .show_hex = true, .id = "tint");
    struct ui_button *reb_btn = nullptr;
    ui_node dyn = ui_node_nil;

    ui_layout_build(p) {
        ui_col(.w = ui_grow(1), .id_prefix = "grid.") {
            ui_item(&name, .w = ui_grow(1));
            ui_item(&plain, .w = ui_grow(1));
            ui_row(.w = ui_grow(1), .id_prefix = "cell.") {
                ui_item(&width, .w = ui_grow(1));
                ui_col(.w = ui_grow(1)) {
                    ui_item(&tint);
                }
            }
            ui_col(.w = ui_grow(1), .handle = &dyn) {
                ui_text("Old", .id = "old_lbl");
            }
        }
    }

    ui_panel_render(p, make_rect(0, 0, 300, 320));
    render_clear();

    expect_eq(ui_layout_find_id(&p->layout, str_lit("grid.name")), &name.w);
    expect_null(ui_layout_find_id(&p->layout, str_lit("name")));
    expect_null(ui_layout_find_id(&p->layout, str_lit("grid.")));
    expect_eq(ui_layout_find_id(&p->layout, str_lit("grid.cell.w")), &width.w);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("grid.cell.tint")), &tint.w);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("grid.cell.tint.swatch")), &tint.w);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("grid.cell.tint.popover")), &tint.w);

    struct rect sw = ui_layout_elem_rect(&p->layout, str_lit("grid.cell.tint.swatch"));
    expect(rect_eq(sw, rect_intersect(ui_color_swatch_rect(&tint), ui_widget_visible_rect(&tint.w))));
    expect_lt(sw.w, tint.w.w);
    expect(rect_is_nil(ui_layout_elem_rect(&p->layout, str_lit("grid.cell.tint.popover"))));

    // Open color popover and verify .popover rect + list_ids.
    ev_inject_mouse(ui_test_rect_mid(sw), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_color_poll(&tint), ui_color_ev_none);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_color_poll(&tint), ui_color_ev_none);
    ev_inject_reset();
    expect(ui_color_is_open(&tint));
    struct rect pop_r = ui_layout_elem_rect(&p->layout, str_lit("grid.cell.tint.popover"));
    expect(rect_eq(pop_r, ui_color_popover_rect()));

    ui_id_arr ids = {0};
    ui_layout_list_ids(&p->layout, &ids);
    bool has_name = false, has_sw = false, has_pop = false;
    for (size_t i = 0; i < ids.len; ++i) {
        if (strcmp(ids.v[i], "grid.name") == 0) has_name = true;
        if (strcmp(ids.v[i], "grid.cell.tint.swatch") == 0) has_sw = true;
        if (strcmp(ids.v[i], "grid.cell.tint.popover") == 0) has_pop = true;
    }
    expect(has_name);
    expect(has_sw);
    expect(has_pop);
    arr_free(&ids);
    ui_color_close_popup();

    // ui_layout_rebuild walks parent chain for active prefix and frees owned leaves.
    reb_btn = mem_alloc_t(reb_btn);
    *reb_btn = ui_button(.text = "Rebuilt", .id = "btn");
    ui_layout_rebuild(&p->layout, dyn) {
        ui_text("New", .id = "new_lbl");
        ui_row(.id_prefix = "sub.") {
            ui_item(reb_btn);
        }
    }
    expect_null(ui_layout_find_id(&p->layout, str_lit("grid.old_lbl")));
    expect_not_null(ui_layout_find_id(&p->layout, str_lit("grid.new_lbl")));
    expect_eq(ui_layout_find_id(&p->layout, str_lit("grid.sub.btn")), &reb_btn->w);

    ui_panel_render(p, make_rect(0, 0, 300, 320));
    render_clear();
    expect_gt(ui_layout_elem_rect(&p->layout, str_lit("grid.sub.btn")).w, 0);

    ui_panel_free(p);
    ui_button_free(reb_btn);
    mem_free(reb_btn);
    ui_test_end();
}

static void t_layout_owned_leaves_form_and_field(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(320, 320), "Form");
    require_not_null(p);

    struct ui_input f_grow = ui_input(.id = "grow");
    struct ui_input f_px = ui_input(.id = "fixed");
    struct ui_button ok = ui_button(.text = "OK", .id = "ok");

    ui_layout_build(p) {
        ui_col(.w = ui_grow(1), .gap = ui_gap_sm) {
            ui_header("Section", .id = "hdr");
            ui_text("Subtext", .id = "txt");
            ui_rule();
            ui_form(80, .id_prefix = "f.") {
                ui_field("Name", &f_grow);
                ui_field("Short", &f_px, .w = ui_px(60));
            }
            ui_row(.w = ui_grow(1), .h = ui_px(24)) {
                ui_rule(.orient = ui_sep_vert);
                ui_item(&ok);
            }
            ui_form(ui_fit(), .gap = ui_gap_md) {
                ui_text("A");
                ui_text("B");
            }
        }
    }

    ui_panel_render(p, make_rect(0, 0, 320, 320));
    render_clear();

    const struct ui_label *hdr = (const struct ui_label *) ui_layout_find_id(&p->layout, str_lit("hdr"));
    const struct ui_label *txt = (const struct ui_label *) ui_layout_find_id(&p->layout, str_lit("txt"));
    require_not_null(hdr);
    require_not_null(txt);
    expect_eq(hdr->s, &ui_st.label.header);
    expect_eq(txt->s, &ui_st.label.base);

    expect_eq(ui_layout_find_id(&p->layout, str_lit("f.grow")), &f_grow.w);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("f.fixed")), &f_px.w);
    expect_gt(f_grow.w.w, 100);
    expect_eq(f_px.w.w, 60);

    // Owned label of ui_field("Name", ...) starts at content x and has small variant.
    ui_node form_node = p->layout.nodes.v[f_grow.w.node].tree.parent;
    ui_node lbl_node = p->layout.nodes.v[form_node].tree.first;
    expect(p->layout.nodes.v[lbl_node].owned);
    const struct ui_label *flbl = (const struct ui_label *) p->layout.nodes.v[lbl_node].ref.widget;
    expect_eq(flbl->s, &ui_st.label.small);
    expect_eq(flbl->w.x, p->content.x);

    // Vertical rule stretched to row height (24).
    ui_node ok_row = p->layout.nodes.v[ok.w.node].tree.parent;
    ui_node vrule_node = p->layout.nodes.v[ok_row].tree.first;
    expect(p->layout.nodes.v[vrule_node].owned);
    expect_eq(p->layout.nodes.v[vrule_node].ref.widget->h, 24);

    // Horizontal rule stretched across panel content width.
    ui_node hdr_node = hdr->w.node;
    ui_node hrule_node = p->layout.nodes.v[p->layout.nodes.v[hdr_node].tree.next].tree.next;
    expect(p->layout.nodes.v[hrule_node].owned);
    expect_eq(p->layout.nodes.v[hrule_node].ref.widget->w, p->content.w);

    ui_panel_free(p);
    ui_test_end();
}

static void t_layout_composable_sublayout(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_title(make_dim(300, 140), "Host");
    require_not_null(p);

    struct ui_button btn = ui_button(.text = "Click", .id = "btn");
    struct ui_color tint = ui_color(.value = rgba_white(), .alpha = true, .id = "tint");
    struct ui_button leaf = ui_button(.text = "Leaf", .id = "leaf");
    struct ui_button alt = ui_button(.text = "Alt", .id = "alt");
    struct ui_scroll scroll = ui_scroll_new(ui_scroll_vert);

    struct ui_layout_tree inner = {0};
    ui_layout_tree_init(&inner, nullptr);
    ui_layout_build_tree(&inner) {
        ui_col(.w = ui_grow(1)) {
            ui_item(&leaf, .w = ui_grow(1));
        }
    }

    struct ui_layout_tree sub = {0};
    ui_node inner_slot = ui_node_nil;
    ui_layout_tree_init(&sub, nullptr);
    ui_layout_build_tree(&sub) {
        ui_col(.w = ui_grow(1), .gap = ui_gap_sm) {
            ui_item(&btn, .w = ui_grow(1));
            ui_item(&tint, .w = ui_grow(1));
            ui_sublayout(&inner, .w = ui_grow(1), .id_prefix = "in.", .handle = &inner_slot);
            for (int i = 0; i < 6; ++i) ui_text("Filler");
        }
    }

    struct ui_layout_tree sub2 = {0};
    ui_layout_tree_init(&sub2, nullptr);
    ui_layout_build_tree(&sub2) {
        ui_col(.w = ui_grow(1)) {
            ui_item(&alt, .w = ui_grow(1));
        }
    }

    ui_node mount_slot = ui_node_nil;
    ui_layout_build(p) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .scroll = &scroll) {
            ui_sublayout(&sub, .w = ui_grow(1), .id_prefix = "tool.", .handle = &mount_slot);
        }
    }

    // Panel binding propagates through nested sublayouts.
    expect_eq(sub.panel, p);
    expect_eq(inner.panel, p);
    expect_eq(btn.w.panel, p);
    expect_eq(tint.w.panel, p);
    expect_eq(leaf.w.panel, p);

    ui_panel_render(p, make_rect(0, 0, 300, 140));
    render_clear();

    // Prefixed ID lookup, color sub-IDs, list_ids, and local lookup all work.
    expect_eq(ui_layout_find_id(&p->layout, str_lit("tool.btn")), &btn.w);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("tool.tint.swatch")), &tint.w);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("tool.in.leaf")), &leaf.w);
    expect_eq(ui_layout_find_id(&sub, str_lit("btn")), &btn.w);
    expect_eq(ui_layout_find_id(&sub, str_lit("in.leaf")), &leaf.w);
    expect_eq(ui_layout_find_id_node(&p->layout, str_lit("tool.btn")), ui_node_nil);
    expect(!rect_is_nil(ui_layout_elem_rect(&p->layout, str_lit("tool.tint.swatch"))));

    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    ui_layout_list_ids(&p->layout, &ids);
    bool saw_btn = false, saw_swatch = false, saw_leaf = false;
    for (size_t i = 0; i < ids.len; ++i) {
        if (strcmp(ids.v[i], "tool.btn") == 0) saw_btn = true;
        if (strcmp(ids.v[i], "tool.tint.swatch") == 0) saw_swatch = true;
        if (strcmp(ids.v[i], "tool.in.leaf") == 0) saw_leaf = true;
    }
    expect(saw_btn && saw_swatch && saw_leaf);

    // Focus cycling & existence traverse mounted sublayouts.
    expect(ui_focus_elem_exists(p, &leaf.w));
    ui_panel_focus(p);
    expect(ui_focus_cycle(p, false));
    expect_eq(ui_focus_element(), &btn.w);

    // Clicking button inside mounted sublayout dispatches through host panel.
    struct rect br = ui_layout_elem_rect(&p->layout, str_lit("tool.btn"));
    require(expect(!rect_is_nil(br)));
    ev_inject_mouse(make_pos(br.x + br.w / 2, br.y + br.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_panel_event(p);
    expect(!ui_button_event(&btn));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_panel_event(p);
    expect(ui_button_event(&btn));

    // Upward dirty & visibility propagation from child tree to host panel.
    expect(!p->layout.dirty);
    ui_node_visible(&sub, inner_slot, false);
    expect(p->layout.dirty);
    expect(!ui_widget_is_visible(&leaf.w));
    ui_panel_render(p, make_rect(0, 0, 300, 140));
    render_clear();
    expect(rect_is_nil(ui_layout_elem_rect(&p->layout, str_lit("tool.in.leaf"))));

    ui_node_visible(&sub, inner_slot, true);
    expect(p->layout.dirty);
    expect(ui_widget_is_visible(&leaf.w));

    // Parent scroll viewport clips widgets inside mounted sublayout.
    ui_panel_render(p, make_rect(0, 0, 300, 60));
    render_clear();
    struct rect vp = ui_scroll_viewport(&scroll);
    struct rect clipped = ui_widget_visible_rect(&leaf.w);
    expect(clipped.h == 0 || (clipped.y >= vp.y && clipped.y + clipped.h <= vp.y + vp.h));

    // Hot-swapping mount slot detaches old sublayout without freeing its widgets.
    ui_layout_set_sublayout(&p->layout, mount_slot, &sub2);
    expect_null(sub.host.tree);
    expect_null(sub.panel);
    expect_null(btn.w.panel);
    expect_null(leaf.w.panel);
    expect(ui_widget_valid(&btn.w));
    expect_eq(sub2.panel, p);
    expect_eq(alt.w.panel, p);
    expect_eq(ui_layout_find_id(&p->layout, str_lit("tool.alt")), &alt.w);
    expect_null(ui_layout_find_id(&p->layout, str_lit("tool.btn")));

    // Freeing a mounted sublayout while attached cleanly detaches it from host.
    ui_layout_free_widgets(&sub2);
    ui_layout_tree_free(&sub2);
    expect_null(p->layout.nodes.v[mount_slot].ref.sub);
    expect(p->layout.dirty);
    expect_null(ui_layout_find_id(&p->layout, str_lit("tool.alt")));

    // Re-mount sub, then free host panel FIRST -> sub detaches intact, owner frees widgets.
    ui_layout_set_sublayout(&p->layout, mount_slot, &sub);
    expect_eq(btn.w.panel, p);
    ui_panel_free(p);
    expect_null(sub.host.tree);
    expect_null(sub.panel);
    expect_null(btn.w.panel);
    expect(ui_widget_valid(&btn.w));
    expect(ui_widget_valid(&leaf.w));

    ui_layout_free_widgets(&sub);
    ui_layout_tree_free(&sub);
    expect_null(inner.host.tree);
    expect(ui_widget_valid(&leaf.w));
    ui_layout_free_widgets(&inner);
    ui_layout_tree_free(&inner);

    ui_test_end();
}

static void t_layout_scroll_track_and_thumb_click(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_menu(make_dim(220, 200));
    struct ui_scroll outer = ui_scroll_new(ui_scroll_vert);
    struct ui_scroll inner = ui_scroll_new(ui_scroll_vert);
    struct ui_button rows[10];
    for (size_t i = 0; i < array_len(rows); ++i)
        rows[i] = ui_button(.text = "Row");

    ui_layout_build(p) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .scroll = &outer) {
            ui_col(.w = ui_grow(1), .h = ui_len_clamp(ui_fit(), 0, 80), .scroll = &inner) {
                for (size_t i = 0; i < array_len(rows); ++i)
                    ui_item(&rows[i], .w = ui_grow(1));
            }
        }
    }

    struct rect area = make_rect(0, 0, 220, 200);
    ui_panel_render(p, area);
    require(inner.y.show);
    expect_eq(inner.y.off, 0);

    // Scrollbar track sits to the right of inner's viewport and MUST remain hoverable/clickable.
    struct rect vr = ui_widget_visible_rect(&inner.w);
    expect_eq(vr.w, inner.w.w);
    unit track_x = inner.w.x + inner.w.w - 3;

    // Clicking the lower track jumps down.
    ev_inject_mouse(make_pos(track_x, inner.w.y + inner.w.h - 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_layout_scroll_event(&p->layout);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_layout_scroll_event(&p->layout);
    ev_inject_reset();
    expect_gt(inner.y.off, 0);

    // Dragging the thumb back up to the top scrolls back to 0.
    ui_scroll_to(&inner, 0, ui_scroll_max_y(&inner));
    ui_panel_render(p, area);
    unit before = inner.y.off;
    require(expect_gt(before, 0));
    ev_inject_mouse(make_pos(track_x, inner.w.y + inner.w.h - 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_layout_scroll_event(&p->layout);
    expect(ui_capture_is(&inner.w));
    ev_inject_reset();
    ev_inject_mouse(make_pos(track_x, inner.w.y + 2), true);
    ui_layout_scroll_event(&p->layout);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_layout_scroll_event(&p->layout);
    ev_inject_reset();
    expect_lt(inner.y.off, before);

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
    test_case(layout_rebuild_detach_and_non_finite),
    test_case(layout_builder_early_exit),
    test_case(layout_grow_mixed_min_max_clamp),
    test_case(layout_node_set_gap),
    test_case(layout_box_bg_and_border_render),
    test_case(layout_prefix_slabs_and_color_sub_ids),
    test_case(layout_owned_leaves_form_and_field),
    test_case(layout_composable_sublayout),
    test_case(layout_scroll_track_and_thumb_click),
    test_fuzz_case(layout_fuzz),
};
