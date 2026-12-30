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

    struct ui_tree tree = ui_tree();
    expect(tree.w.tabbable);
    expect_null(ui_tree_at(&tree, 0));

    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(
            ui_tree_add_opts(&tree, ui_tree_node_nil, 10,
                (struct ui_tree_add_opts) { .icon = icon_folder }),
            "root");
    ui_tree_node child = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, root, 20), "child");

    expect(!ui_tree_at(&tree, root)->leaf);
    expect(!ui_tree_at(&tree, root)->open);
    expect_eq(ui_tree_at(&tree, root)->icon.left.id, icon_folder);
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

    struct ui_tree tree = ui_tree();
    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    ui_tree_node child = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, root, 20), "child");

    expect_eq(ui_tree_select(&tree, 20), child);
    expect_eq(ui_tree_selected(&tree), 20);
    expect(ui_tree_at(&tree, root)->open);

    expect_eq(ui_tree_select(&tree, 999), ui_tree_node_nil);
    expect_eq(ui_tree_selected(&tree), 0);

    expect_eq(ui_tree_select(&tree, 20), child);
    ui_tree_deselect(&tree);
    expect_eq(ui_tree_selected(&tree), 0);

    ui_tree_free(&tree);
    ui_test_end();
}

static void t_tree_clear_open_state(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree();
    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    ui_tree_node child = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, root, 20), "child");

    expect_eq(ui_tree_select(&tree, 20), child);
    expect(ui_tree_at(&tree, root)->open);

    ui_tree_clear(&tree);
    expect_eq(tree.nodes.len, 0);
    ui_tree_node root2 = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    strbuf_set_cstr(ui_tree_add(&tree, root2, 20), "child");
    expect(ui_tree_at(&tree, root2)->open);

    ui_tree_free(&tree);
    ui_test_end();
}

static void t_tree_event_toggle_select_and_keys(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree();
    tree.w.r = make_rect(0, 0, 200, 120);
    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "root");
    strbuf_set_cstr(ui_tree_add(&tree, root, 20), "child");

    ui_tree_render(&tree);
    render_clear();

    unit row_h = tree.row_h;
    unit vp_x = tree.w.x + tree.s->pad.w;
    unit vp_y = tree.w.y + tree.s->pad.h;

    // Click on disclosure chevron opens root without selecting.
    ev_inject_mouse(make_pos(vp_x + ui_gap_md + 4, vp_y + 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0);
    expect(ui_tree_at(&tree, root)->open);
    expect_eq(tree.selected, 0);
    ev_inject_reset();

    ui_tree_render(&tree);
    render_clear();

    // Click on child label (row 1, past indent + toggle) selects child 20.
    unit child_x = vp_x + ui_gap_md + tree.s->indent + ui_icon_sm + 10;
    ev_inject_mouse(make_pos(child_x, vp_y + row_h + 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 20);
    expect_eq(tree.selected, 20);
    expect_null(ev_next_button(nullptr));
    ev_inject_reset();

    // Keyboard nav: Left goes to parent, Left again collapses root, Right expands, Down selects child.
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 10);
    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0);
    expect(!ui_tree_at(&tree, root)->open);

    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    (void) ui_tree_event(&tree);
    expect(ui_tree_at(&tree, root)->open);

    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 20);

    ui_tree_free(&tree);
    ui_test_end();
}

static void t_tree_realloc_and_pool_free(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree();

    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 1), "root");
    for (size_t i = 2; i <= 8; ++i)
        strbuf_setf(ui_tree_add(&tree, root, i), "child_%zu", i);

    expect_eq(tree.nodes.len, 8U);
    expect_eq(tree.nodes.cap, 8U);
    expect(ui_tree_at(&tree, 7)->leaf);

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
// fuzz
// -----------------------------------------------------------------------------

constexpr size_t tree_fuzz_cap = 32;

struct tree_fuzz_entry
{
    uint64_t id;
    ui_tree_node parent;
};

struct tree_fuzz_state
{
    struct ui_panel *panel;
    struct ui_tree tree;
    struct ui_widget thief;
    uint64_t next_id;
    struct tree_fuzz_entry shadow[tree_fuzz_cap];
    size_t shadow_len;
    bool synced;
};

static size_t tree_fuzz_visible_count(const struct ui_tree *tree)
{
    size_t vis = 0;
    uint8_t skip_depth = UINT8_MAX;
    for (size_t i = 0; i < tree->nodes.len; ++i) {
        const struct ui_tree_node *n = &tree->nodes.v[i];
        if (n->depth > skip_depth) continue;
        skip_depth = n->open ? UINT8_MAX : n->depth;
        vis++;
    }
    return vis;
}

static bool tree_fuzz_exists(const struct tree_fuzz_state *s, uint64_t id)
{
    for (size_t i = 0; i < s->shadow_len; ++i) {
        if (s->shadow[i].id == id) return true;
    }
    return false;
}

static void tree_fuzz_check_invariants(
        struct test_loc loc, const struct tree_fuzz_state *s)
{
    struct ui_tree *tree = (struct ui_tree *) &s->tree;
    test_scope_push(loc, "nodes=%zu sel=%lu scroll_y=%ld/%ld",
                    tree->nodes.len, tree->selected,
                    tree->scroll.y.off, tree->scroll.y.content);

    ui_test_check_globals(loc);

    expect_ge(tree->scroll.y.off, 0);
    if (tree->scroll.y.content <= tree->scroll.y.view)
        expect_eq(tree->scroll.y.off, 0);
    else
        expect_le(tree->scroll.y.off, tree->scroll.y.content - tree->scroll.y.view);

    if (s->synced)
        expect_eq(tree->scroll.y.content, (unit) tree_fuzz_visible_count(tree) * tree->row_h);

    if (tree->selected)
        expect(tree_fuzz_exists(s, tree->selected));

    expect_eq(tree->nodes.len, s->shadow_len);
    size_t len = locus_min(tree->nodes.len, s->shadow_len);
    for (size_t i = 0; i < len; ++i) {
        const struct ui_tree_node *n = &tree->nodes.v[i];
        expect_ne(n->user, 0U);
        expect_eq(n->user, s->shadow[i].id);
        expect_eq(n->parent, s->shadow[i].parent);
        expect_eq(ui_tree_user(tree, n->user), (ui_tree_node) i);
        if (n->parent == ui_tree_node_nil) {
            expect_eq(n->depth, 0U);
        }
        else {
            expect_lt(n->parent, i);
            expect_eq(n->depth, (uint8_t) (tree->nodes.v[n->parent].depth + 1));
            expect(!tree->nodes.v[n->parent].leaf);
        }
        expect_eq(n->open, hset_test(tree->open, n->user));
    }

    if (ui_capture_is(&tree->scroll.w))
        expect(ui_widget_active(&tree->w));

    test_scope_pop();
}

static void tree_fuzz_populate_dfs(
        struct test_fuzz *fz,
        struct tree_fuzz_state *s,
        ui_tree_node parent,
        uint8_t depth,
        size_t *budget,
        bool stable_ids)
{
    if (!*budget || depth >= 10 || s->shadow_len >= tree_fuzz_cap) return;

    static constexpr enum icon_id icons[] = {
        icon_nil, icon_folder, icon_file_new, icon_layers, icon_eye,
    };

    size_t children = test_fuzz_range(fz, 1, 3);
    for (size_t i = 0; i < children && *budget && s->shadow_len < tree_fuzz_cap; ++i) {
        (*budget)--;
        ui_tree_node idx = ui_tree_index(&s->tree);
        uint64_t id = stable_ids ? (uint64_t) (idx + 1) : ++s->next_id;
        static const char *const metas[] = { nullptr, "0.5", "1.0", "2.5", "\xe2\x88\x9e" };
        struct ui_tree_add_opts opts = {
            .icon = icons[test_fuzz_index(fz, array_len(icons))],
            .icon_right = icons[test_fuzz_index(fz, array_len(icons))],
            .icon_clickable = test_fuzz_chance(fz, 1, 3),
            .icon_muted = test_fuzz_chance(fz, 1, 3),
            .selected = test_fuzz_chance(fz, 1, 8),
            .meta = metas[test_fuzz_index(fz, array_len(metas))],
        };
        if (test_fuzz_chance(fz, 1, 5)) {
            opts.thumb = (struct ui_tree_thumb) {
                .tex = 1,
                .uv = uv_top_down(),
                .src_w = 16,
                .src_h = 16,
                .checker = test_fuzz_bool(fz),
            };
        }
        struct strbuf *sb = ui_tree_add_opts(&s->tree, parent, id, opts);

        char name[24] = {0};
        if (test_fuzz_chance(fz, 3, 4))
            test_fuzz_utf8(fz, name, sizeof(name), false);
        strbuf_set_cstr(sb, name);

        s->shadow[s->shadow_len++] = (struct tree_fuzz_entry) {
            .id = id,
            .parent = parent,
        };

        if (*budget && depth < 9 && test_fuzz_chance(fz, 1, 2))
            tree_fuzz_populate_dfs(fz, s, idx, (uint8_t) (depth + 1), budget, stable_ids);
    }
}

static void tree_fuzz_rebuild(struct test_fuzz *fz, struct tree_fuzz_state *s)
{
    ui_tree_clear(&s->tree);
    s->shadow_len = 0;
    s->synced = false;
    size_t budget = test_fuzz_range(fz, 0, 28);
    // Reuse small stable IDs half the time to exercise tree->open persistence across clears.
    bool stable_ids = test_fuzz_bool(fz);
    if (budget)
        tree_fuzz_populate_dfs(fz, s, ui_tree_node_nil, 0, &budget, stable_ids);
    if (s->tree.selected && !tree_fuzz_exists(s, s->tree.selected))
        ui_tree_deselect(&s->tree);
}

static void tree_fuzz_op_rebuild(struct test_fuzz *fz, struct tree_fuzz_state *s)
{
    tree_fuzz_rebuild(fz, s);
}

static void tree_fuzz_op_render(struct test_fuzz *fz, struct tree_fuzz_state *s)
{
    ui_tree_render(&s->tree);
    ui_test_check_render_flush(test_loc_here());
    if (s->tree.w.w > 0 && s->tree.w.h > 0) {
        s->synced = true;
        expect_eq(s->tree.scroll.y.content,
                  (unit) tree_fuzz_visible_count(&s->tree) * s->tree.row_h);
    }
    else {
        s->synced = false;
    }

    if (test_fuzz_chance(fz, 1, 3)) {
        unit off0 = s->tree.scroll.y.off;
        unit view0 = s->tree.scroll.y.view;
        unit content0 = s->tree.scroll.y.content;

        ui_tree_render(&s->tree);
        ui_test_check_render_flush(test_loc_here());

        expect_eq(s->tree.scroll.y.off, off0);
        expect_eq(s->tree.scroll.y.view, view0);
        expect_eq(s->tree.scroll.y.content, content0);
        ui_test_check_measure(test_loc_here(), &s->tree.w);
    }
}

static void tree_fuzz_op_click(struct test_fuzz *fz, struct tree_fuzz_state *s)
{
    struct ui_tree *tree = &s->tree;
    struct rect vp = ui_scroll_viewport(&tree->scroll);
    struct pos p = make_pos(
            tree->w.x + (unit) test_fuzz_irange(fz, -10, locus_max(tree->w.w + 10, (unit) 16)),
            tree->w.y + (unit) test_fuzz_irange(fz, -10, locus_max(tree->w.h + 10, (unit) 16)));

    if (tree->nodes.len && vp.w > 0 && vp.h > 0 && test_fuzz_chance(fz, 3, 4)) {
        size_t row = test_fuzz_range(fz, 0, locus_min(tree->nodes.len - 1, (size_t) 16));
        unit y = vp.y + (unit) row * tree->row_h - tree->scroll.y.off + tree->row_h / 2;
        uint8_t depth = tree->nodes.v[locus_min(row, tree->nodes.len - 1)].depth;
        unit chevron_x = vp.x + ui_gap_md + (unit) depth * tree->s->indent + ui_icon_sm / 2;
        unit label_x = chevron_x + ui_icon_sm + 12;
        p = make_pos(test_fuzz_bool(fz) ? chevron_x : label_x, y);
    }

    bool was_active = ui_widget_active(&tree->w);
    uint64_t prev_sel = ui_tree_selected(tree);
    uint8_t clicks = test_fuzz_chance(fz, 1, 4) ? 2 : 1;
    uint8_t btn = test_fuzz_chance(fz, 5, 6) ? ev_button_left : ev_button_right;

    ev_inject_mouse(p, true);
    ev_inject_button_clicks(btn, ev_state_down, ev_mods_nil, clicks);
    uint64_t ev = ui_tree_event(tree);
    if (!was_active) {
        expect_eq(ev, 0U);
        expect_eq(ui_tree_selected(tree), prev_sel);
        expect_not_null(ev_next_button(nullptr));
        ev_inject_reset();
        return;
    }
    if (ev) expect_eq(ui_tree_selected(tree), ev);
    ev_inject_button(btn, ev_state_up, ev_mods_nil);
    (void) ui_tree_event(tree);
    ev_inject_reset();
    s->synced = false;
}

static void tree_fuzz_op_key(struct test_fuzz *fz, struct tree_fuzz_state *s)
{
    static constexpr uint16_t keys[] = {
        ev_key_up, ev_key_down, ev_key_left, ev_key_right,
        ev_key_home, ev_key_end, ev_key_page_up, ev_key_page_down,
        ev_key_return, ev_key_space,
    };

    if (test_fuzz_chance(fz, 3, 4))
        ui_focus_acquire(s->panel, &s->tree.w);

    bool was_active = ui_widget_active(&s->tree.w);
    uint64_t prev_sel = ui_tree_selected(&s->tree);
    size_t burst = (was_active && test_fuzz_chance(fz, 1, 4)) ? test_fuzz_range(fz, 2, 3) : 1;
    for (size_t i = 0; i < burst; ++i) {
        uint16_t key = keys[test_fuzz_index(fz, array_len(keys))];
        ev_inject_key(key, ev_state_down, ev_mods_nil);
    }
    uint64_t ev = ui_tree_event(&s->tree);
    if (!was_active) {
        expect_eq(ev, 0U);
        expect_eq(ui_tree_selected(&s->tree), prev_sel);
        expect_not_null(ev_next_key(nullptr));
    }
    ev_inject_reset();

    if (ev) expect_eq(ui_tree_selected(&s->tree), ev);
    s->synced = false;
}

static void tree_fuzz_op_scroll_and_drag(struct test_fuzz *fz, struct tree_fuzz_state *s)
{
    static constexpr double deltas[] = {
        -5.0, -1.0, 0.0, 1.0, 5.0, -1e9, 1e9, NAN, INFINITY, -INFINITY,
    };
    struct ui_tree *tree = &s->tree;
    if (test_fuzz_bool(fz)) {
        struct pos p = make_pos(tree->w.x + tree->w.w / 2, tree->w.y + tree->w.h / 2);
        ev_inject_mouse(p, true);
        ev_inject_scroll(0.0, deltas[test_fuzz_index(fz, array_len(deltas))]);
        (void) ui_tree_event(tree);
        ev_inject_reset();
    }
    else {
        unit x = tree->w.x + locus_max(tree->w.w - 4, (unit) 0);
        unit y0 = tree->w.y + (unit) test_fuzz_irange(fz, 0, locus_max(tree->w.h, (unit) 1));
        unit y1 = tree->w.y + (unit) test_fuzz_irange(fz, -20, tree->w.h + 20);
        ev_inject_mouse(make_pos(x, y0), true);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        (void) ui_tree_event(tree);
        if (test_fuzz_chance(fz, 1, 5)) {
            ui_capture_set(&s->thief, ev_button_left);
            ui_capture_release(&s->thief);
        }
        ev_inject_mouse(make_pos(x, y1), true);
        (void) ui_tree_event(tree);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        (void) ui_tree_event(tree);
        ev_inject_reset();
    }
}

static void tree_fuzz_op_select(struct test_fuzz *fz, struct tree_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 4))
    {
    case 0: {
        if (s->tree.nodes.len) {
            size_t idx = test_fuzz_index(fz, s->tree.nodes.len);
            uint64_t id = s->tree.nodes.v[idx].user;
            ui_tree_node res = ui_tree_select(&s->tree, id);
            expect_eq(res, (ui_tree_node) idx);
            expect_eq(ui_tree_selected(&s->tree), id);
            s->synced = false;
            // Every ancestor of selected node must be opened.
            ui_tree_node p = s->tree.nodes.v[res].parent;
            while (p != ui_tree_node_nil) {
                expect(s->tree.nodes.v[p].open);
                p = s->tree.nodes.v[p].parent;
            }
        }
        break;
    }
    case 1: {
        expect_eq(ui_tree_select(&s->tree, 999999), ui_tree_node_nil);
        expect_eq(ui_tree_selected(&s->tree), 0U);
        break;
    }
    case 2: {
        uint64_t ids[8] = {0};
        size_t n = 0;
        if (s->tree.nodes.len) {
            size_t want = test_fuzz_range(fz, 0, array_len(ids));
            for (size_t i = 0; i < want; ++i) {
                size_t idx = test_fuzz_index(fz, s->tree.nodes.len);
                ids[n++] = s->tree.nodes.v[idx].user;
            }
        }
        ui_tree_set_multi(&s->tree, ids, n);
        break;
    }
    case 3: {
        if (s->tree.nodes.len) {
            uint64_t a = s->tree.nodes.v[test_fuzz_index(fz, s->tree.nodes.len)].user;
            uint64_t b = s->tree.nodes.v[test_fuzz_index(fz, s->tree.nodes.len)].user;
            uint64_t out[tree_fuzz_cap] = {0};
            size_t count = ui_tree_collect_range(&s->tree, a, b, out, array_len(out));
            expect_le(count, s->tree.nodes.len);
            for (size_t i = 0; i < count; ++i)
                expect(tree_fuzz_exists(s, out[i]));
        }
        break;
    }
    default: {
        ui_tree_deselect(&s->tree);
        expect_eq(ui_tree_selected(&s->tree), 0U);
        if (s->tree.multi.set) expect_eq(s->tree.multi.set->len, 0U);
        break;
    }
    }
}

static void tree_fuzz_op_resize_flags(struct test_fuzz *fz, struct tree_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 5))
    {
    case 0: {
        static constexpr unit dims[] = { 0, 4, 24, 80, 160, 260, 420 };
        unit w = dims[test_fuzz_index(fz, array_len(dims))];
        unit h = dims[test_fuzz_index(fz, array_len(dims))];
        s->tree.w.r = make_rect(10, 10, w, h);
        break;
    }
    case 1: { ui_widget_hide(&s->tree.w); break; }
    case 2: { ui_widget_show(&s->tree.w); break; }
    case 3: { ui_widget_disable(&s->tree.w); break; }
    case 4: { ui_widget_enable(&s->tree.w); break; }
    default: { ui_focus_reset(); break; }
    }
}

static void t_tree_fuzz(void)
{
    static const test_fuzz_op_t(struct tree_fuzz_state) ops[] = {
        { 3, "rebuild",      tree_fuzz_op_rebuild },
        { 5, "render",       tree_fuzz_op_render },
        { 5, "click",        tree_fuzz_op_click },
        { 5, "key",          tree_fuzz_op_key },
        { 3, "scroll_drag",  tree_fuzz_op_scroll_and_drag },
        { 3, "select",       tree_fuzz_op_select },
        { 2, "resize_flags", tree_fuzz_op_resize_flags },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_focus_reset();

        unit row_h = test_fuzz_chance(&fz, 1, 4)
            ? (unit) test_fuzz_range(&fz, 12, 36) : 0;
        struct tree_fuzz_state s = {
            .panel = ui_panel_alloc_menu(make_dim(120, 120)),
            .tree = ui_tree(.row_h = row_h, .multi_select = test_fuzz_bool(&fz)),
            .thief = make_ui_widget(make_dim(10, 10)),
        };
        require_not_null(s.panel);
        ui_layout_build(s.panel) {
            ui_item(&s.tree, .w = ui_grow(1), .h = ui_grow(1));
        }
        s.tree.w.r = make_rect(
                10, 10,
                (unit) test_fuzz_range(&fz, 20, 320),
                (unit) test_fuzz_range(&fz, 20, 220));

        tree_fuzz_rebuild(&fz, &s);
        tree_fuzz_op_render(&fz, &s);
        tree_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 48, tree_fuzz_check_invariants);

        ui_capture_release(&s.thief);
        ui_panel_free(s.panel);
        ui_widget_free(&s.thief);
        ev_inject_reset();
        ui_test_check_teardown(test_loc_here());
    }

    ui_test_end();
}


static void t_tree_clickable_icon(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree();
    tree.w.r = make_rect(0, 0, 220, 120);
    strbuf_set_cstr(
            ui_tree_add_opts(&tree, ui_tree_node_nil, 10,
                (struct ui_tree_add_opts) { .icon = icon_polygon }),
            "Areas");
    strbuf_set_cstr(
            ui_tree_add_opts(&tree, ui_tree_node_nil, 20,
                (struct ui_tree_add_opts) {
                    .icon = icon_eye,
                    .icon_clickable = true,
                }),
            "Walls");
    ui_tree_select(&tree, 10);

    ui_tree_render(&tree);
    render_clear();

    unit row_h = tree.row_h;
    unit vp_x = tree.w.x + tree.s->pad.w;
    unit vp_y = tree.w.y + tree.s->pad.h;
    unit icon_cx = vp_x + ui_gap_md + ui_icon_sm + ui_gap_sm + ui_icon_sm / 2;
    unit text_x = vp_x + ui_gap_md + ui_icon_sm + ui_gap_sm + ui_icon_sm + ui_gap_sm + 10;

    // Clicking clickable left icon reports icon_id without changing selection.
    ev_inject_mouse(make_pos(icon_cx, vp_y + row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0);
    expect_eq(ui_tree_icon_id(&tree), 20);
    expect_eq(ui_tree_selected(&tree), 10);
    ev_inject_reset();

    // Next event frame clears icon_id.
    expect_eq(ui_tree_event(&tree), 0);
    expect_eq(ui_tree_icon_id(&tree), 0);

    // Clicking the label selects the row normally.
    ev_inject_mouse(make_pos(text_x, vp_y + row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 20);
    expect_eq(ui_tree_icon_id(&tree), 0);
    expect_eq(ui_tree_selected(&tree), 20);
    ev_inject_reset();

    // Clicking a non-clickable left icon selects the row rather than reporting icon_id.
    ev_inject_mouse(make_pos(icon_cx, vp_y + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 10);
    expect_eq(ui_tree_icon_id(&tree), 0);
    expect_eq(ui_tree_selected(&tree), 10);
    ev_inject_reset();

    // Hovering a clickable muted icon + right-aligned meta renders cleanly.
    tree.nodes.v[1].icon.left.id = icon_eye_off;
    tree.nodes.v[1].icon.left.muted = true;
    strbuf_set_cstr(&tree.nodes.v[1].meta, "2.5");
    tree.nodes.v[0].icon.right = icon_printer_off;
    ev_inject_mouse(make_pos(icon_cx, vp_y + row_h + row_h / 2), true);
    ui_tree_render(&tree);
    ui_test_check_render_flush(test_loc_here());
    ev_inject_reset();

    // Clear resets meta strings cleanly without leaking on rebuild.
    ui_tree_clear(&tree);
    strbuf_set_cstr(
            ui_tree_add_opts(&tree, ui_tree_node_nil, 30,
                (struct ui_tree_add_opts) { .meta = "3.5" }),
            "Canopy");
    expect_str_eq(strbuf_cstr(&tree.nodes.v[0].meta), "3.5");
    ui_tree_clear(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 31), "Ground");
    expect_eq(tree.nodes.v[0].meta.len, 0U);

    // Narrow row where another node has icon_right suppresses left icon drawing
    // and must NOT trigger ui_tree_icon_id on click.
    ui_tree_clear(&tree);
    strbuf_set_cstr(
            ui_tree_add_opts(&tree, ui_tree_node_nil, 40,
                (struct ui_tree_add_opts) { .icon_right = icon_printer_off }),
            "Notes");
    strbuf_set_cstr(
            ui_tree_add_opts(&tree, ui_tree_node_nil, 41,
                (struct ui_tree_add_opts) { .icon = icon_eye, .icon_clickable = true }),
            "Walls");
    tree.w.r = make_rect(0, 0, tree.s->pad.w * 2 + ui_gap_md * 2 + ui_icon_sm + ui_gap_sm + ui_icon_sm + 4, 120);
    ui_tree_render(&tree);
    render_clear();
    ev_inject_mouse(make_pos(icon_cx, vp_y + row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 41);
    expect_eq(ui_tree_icon_id(&tree), 0);
    ev_inject_reset();

    ui_tree_free(&tree);
    ui_test_end();
}

static void t_tree_rebuild_guard(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree();
    tree.w.r = make_rect(0, 0, 200, 100);
    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 100), "Root");
    for (uint64_t i = 1; i <= 20; ++i)
        strbuf_setf(ui_tree_add(&tree, root, i), "child-%lu", i);
    expect_ne(ui_tree_select(&tree, 1), ui_tree_node_nil);
    ui_tree_render(&tree);
    render_clear();

    ui_scroll_to(&tree.scroll, 0, 96);
    expect_eq(tree.scroll.y.off, 96);

    // Rebuilding with keep_scroll=true re-selects sel_id without clobbering scroll.y.off.
    ui_tree_rebuild(&tree, 1, true) {
        ui_tree_node r2 = ui_tree_index(&tree);
        strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 100), "Root");
        for (uint64_t i = 1; i <= 20; ++i)
            strbuf_setf(ui_tree_add(&tree, r2, i), "child-%lu", i);
    }
    expect_eq(ui_tree_selected(&tree), 1);
    expect_eq(tree.scroll.y.off, 96);

    // Rebuilding with keep_scroll=false scrolls newly added/selected bottom row into view.
    ui_scroll_to(&tree.scroll, 0, 0);
    expect_eq(tree.scroll.y.off, 0);
    ui_tree_rebuild(&tree, 25, false) {
        ui_tree_node r_grow = ui_tree_index(&tree);
        strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 100), "Root");
        for (uint64_t i = 1; i <= 25; ++i)
            strbuf_setf(ui_tree_add(&tree, r_grow, i), "child-%lu", i);
    }
    expect_eq(ui_tree_selected(&tree), 25);
    unit sel_y = 25 * tree.row_h;
    expect_gt(tree.scroll.y.off, 0);
    expect_le(tree.scroll.y.off, sel_y);
    expect_ge(tree.scroll.y.off + tree.scroll.y.view, sel_y + tree.row_h);

    // Early break + absent sel_id deselects and clamps scroll offset.
    ui_tree_rebuild(&tree, 999, true) {
        ui_tree_node r3 = ui_tree_index(&tree);
        strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 100), "Root");
        for (uint64_t i = 1; i <= 10; ++i) {
            strbuf_setf(ui_tree_add(&tree, r3, i), "short-%lu", i);
            if (i == 4) break;
        }
    }
    expect_eq(ui_tree_selected(&tree), 0);
    expect_eq(tree.nodes.len, 5U);
    expect_le(tree.scroll.y.off, ui_scroll_max_y(&tree.scroll));

    // sel_id == 0 deselects even when matching node exists.
    expect_ne(ui_tree_select(&tree, 2), ui_tree_node_nil);
    ui_tree_rebuild(&tree, 0, true) {
        strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 2), "two");
    }
    expect_eq(ui_tree_selected(&tree), 0);

    ui_tree_free(&tree);
    ui_test_end();
}


static void t_tree_thumb_and_multi_select(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree(.multi_select = true, .id = "multi_tree");
    tree.w.r = make_rect(0, 0, 240, 160);

    ui_tree_node n_root = ui_tree_index(&tree);
    strbuf_set_cstr(
            ui_tree_add_opts(&tree, ui_tree_node_nil, 10,
                (struct ui_tree_add_opts) { .icon = icon_folder }),
            "Layer 1");
    strbuf_set_cstr(ui_tree_add(&tree, n_root, 11), "Collapsed Child");
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 20), "Path A");
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 30), "Wall B");
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 40), "Portal C");

    // Range collection skips collapsed child 11, works in both directions, and clamps to cap.
    uint64_t range[8] = {0};
    expect_eq(ui_tree_collect_range(&tree, 10, 40, range, 8), 4U);
    expect_eq(range[0], 10U);
    expect_eq(range[1], 20U);
    expect_eq(range[2], 30U);
    expect_eq(range[3], 40U);

    expect_eq(ui_tree_collect_range(&tree, 40, 20, range, 8), 3U);
    expect_eq(range[0], 20U);
    expect_eq(range[1], 30U);
    expect_eq(range[2], 40U);

    expect_eq(ui_tree_collect_range(&tree, 30, 30, range, 8), 1U);
    expect_eq(range[0], 30U);

    uint64_t small[2] = {0};
    expect_eq(ui_tree_collect_range(&tree, 10, 40, small, 2), 4U);
    expect_eq(small[0], 10U);
    expect_eq(small[1], 20U);

    expect_eq(ui_tree_collect_range(&tree, 11, 40, range, 8), 0U);
    expect_eq(ui_tree_collect_range(&tree, 10, 999, range, 8), 0U);

    // Clicking a row records clicked_user + click_mods, cleared on next ui_tree_event(),
    // and still returns clicked_user when clicking an already-selected row in multi_select.
    ui_tree_render(&tree);
    render_clear();

    unit row_h = tree.row_h;
    unit vp_x = tree.w.x + tree.s->pad.w;
    unit vp_y = tree.w.y + tree.s->pad.h;
    unit label_x = vp_x + ui_gap_md + ui_icon_sm + ui_gap_sm + 12;

    ev_inject_mouse(make_pos(label_x, vp_y + row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_ctrl);
    expect_eq(ui_tree_event(&tree), 20U);
    expect_eq(ui_tree_clicked(&tree), 20U);
    expect_eq(ui_tree_click_mods(&tree), ev_mods_ctrl);
    ev_inject_reset();

    // Clicking same row again (20 == tree.selected) still returns 20 in multi_select.
    ev_inject_mouse(make_pos(label_x, vp_y + row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_shift);
    expect_eq(ui_tree_event(&tree), 20U);
    expect_eq(ui_tree_clicked(&tree), 20U);
    expect_eq(ui_tree_click_mods(&tree), ev_mods_shift);
    ev_inject_reset();

    // Next frame with no click clears clicked_user and click_mods.
    expect_eq(ui_tree_event(&tree), 0U);
    expect_eq(ui_tree_clicked(&tree), 0U);
    expect_eq(ui_tree_click_mods(&tree), ev_mods_nil);

    // Chevron toggle does NOT record clicked_user.
    ev_inject_mouse(make_pos(vp_x + ui_gap_md + 4, vp_y + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0U);
    expect_eq(ui_tree_clicked(&tree), 0U);
    expect(ui_tree_at(&tree, n_root)->open);
    ev_inject_reset();

    ui_tree_free(&tree);
    ui_test_end();

    // Headless GL verification: 16x16 thumb rendering vs icon fallback + multi_sel highlight.
    struct dim vp = make_dim(240, 160);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));
    ui_init();

    struct image green_img = image_new(4, 4);
    for (uint32_t i = 0; i < 16; ++i)
        green_img.px[i] = make_rgba(20, 220, 40, 255);
    uint32_t green_tex = render_tex_alloc(&green_img, (struct render_tex_alloc_opts) {0});
    image_free(&green_img);
    require(expect_ne(green_tex, 0U));

    // Intrinsic width opt-in: default measure_width=false stays O(1) baseline even for long text.
    struct ui_tree compact_tree = ui_tree();
    strbuf_set_cstr(
            ui_tree_add(&compact_tree, ui_tree_node_nil, 201),
            "Very Long Node Label That Would Exceed Default Minimum Intrinsic Width");
    expect(!compact_tree.measure_width);
    expect_eq(compact_tree.w.ops->measure(&compact_tree.w, dim_nil()).w,
            (unit) 140 + compact_tree.s->pad.w * 2);
    ui_tree_free(&compact_tree);

    struct ui_tree gl_tree = ui_tree(.multi_select = true, .measure_width = true);
    gl_tree.w.r = make_rect(0, 0, vp.w, vp.h);
    strbuf_set_cstr(
            ui_tree_add_opts(&gl_tree, ui_tree_node_nil, 101,
                (struct ui_tree_add_opts) {
                    .icon = icon_folder,
                    .thumb = { .tex = green_tex, .uv = uv_top_down(), .src_w = 4, .src_h = 4 },
                }),
            "Thumb Row With A Long Label");
    strbuf_set_cstr(
            ui_tree_add_opts(&gl_tree, ui_tree_node_nil, 102,
                (struct ui_tree_add_opts) { .icon = icon_folder }),
            "Icon Row");
    strbuf_set_cstr(
            ui_tree_add(&gl_tree, ui_tree_node_nil, 103),
            "Multi Row");
    strbuf_set_cstr(
            ui_tree_add_opts(&gl_tree, ui_tree_node_nil, 104,
                (struct ui_tree_add_opts) { .selected = true }),
            "NodeSel Row");
    strbuf_set_cstr(
            ui_tree_add(&gl_tree, ui_tree_node_nil, 105),
            "Idle Row");

    // Intrinsic width reflects thumb_sz (16) vs icon_sm (14).
    struct dim d_with_thumb = gl_tree.w.ops->measure(&gl_tree.w, dim_nil());
    gl_tree.nodes.v[0].thumb.tex = 0;
    struct dim d_no_thumb = gl_tree.w.ops->measure(&gl_tree.w, dim_nil());
    expect_eq(d_with_thumb.w, d_no_thumb.w + 2);
    gl_tree.nodes.v[0].thumb.tex = green_tex;

    const uint64_t multi_ids[] = { 103 };
    ui_tree_set_multi(&gl_tree, multi_ids, array_len(multi_ids));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
    });
    require_not_null(rt);

    render_target_begin(rt, make_rgba(0, 0, 0, 255));
    render_layer_push(1);
    ui_tree_render(&gl_tree);
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    unit g_vp_x = gl_tree.w.x + gl_tree.s->pad.w;
    unit g_vp_y = gl_tree.w.y + gl_tree.s->pad.h;
    unit g_row_h = gl_tree.row_h;
    unit thumb_cx = g_vp_x + ui_gap_md + ui_icon_sm + ui_gap_sm + 8;
    unit bg_probe_x = g_vp_x + 180;

    // Row 0 thumb center pixel is bright green; Row 1 fallback icon center is NOT green.
    struct rgba px_thumb = img.px[(g_vp_y + g_row_h / 2) * (unit) img.w + thumb_cx];
    struct rgba px_icon  = img.px[(g_vp_y + g_row_h + g_row_h / 2) * (unit) img.w + thumb_cx];
    expect_gt(px_thumb.g, 180);
    expect_lt(px_thumb.r, 60);
    expect_lt(px_icon.g, 150);

    // Row 2 (multi_sel) & Row 3 (node->selected) render selected bg; Row 4 renders idle well bg.
    struct rgba px_multi = img.px[(g_vp_y + 2 * g_row_h + g_row_h / 2) * (unit) img.w + bg_probe_x];
    struct rgba px_nsel  = img.px[(g_vp_y + 3 * g_row_h + g_row_h / 2) * (unit) img.w + bg_probe_x];
    struct rgba px_idle  = img.px[(g_vp_y + 4 * g_row_h + g_row_h / 2) * (unit) img.w + bg_probe_x];
    expect_gt(px_multi.b, px_idle.b + 15);
    expect_gt(px_nsel.b, px_idle.b + 15);
    expect_le(abs((int) px_multi.b - (int) ui_st.tree.selected.bg.b), 4);
    expect_le(abs((int) px_nsel.b - (int) ui_st.tree.selected.bg.b), 4);

    // Setting tree->selected in multi_select must NOT highlight Row 4 (only multi_sel highlights).
    gl_tree.selected = 105;
    render_target_begin(rt, make_rgba(0, 0, 0, 255));
    render_layer_push(1);
    ui_tree_render(&gl_tree);
    render_layer_pop();
    render_target_end();
    locus_cleanup(image_free) struct image img2 = render_target_read(rt);
    require(!image_is_nil(img2));
    struct rgba px_row4_sel = img2.px[(g_vp_y + 4 * g_row_h + g_row_h / 2) * (unit) img2.w + bg_probe_x];
    expect_le(abs((int) px_row4_sel.b - (int) px_idle.b), 4);

    // ui_tree_deselect() clears multi_sel as well as selected/path.
    ui_tree_deselect(&gl_tree);
    expect_eq(gl_tree.selected, 0U);
    render_target_begin(rt, make_rgba(0, 0, 0, 255));
    render_layer_push(1);
    ui_tree_render(&gl_tree);
    render_layer_pop();
    render_target_end();
    locus_cleanup(image_free) struct image img3 = render_target_read(rt);
    require(!image_is_nil(img3));
    struct rgba px_row2_desel = img3.px[(g_vp_y + 2 * g_row_h + g_row_h / 2) * (unit) img3.w + bg_probe_x];
    expect_le(abs((int) px_row2_desel.b - (int) px_idle.b), 4);

    render_target_free(rt);
    ui_tree_free(&gl_tree);
    expect_null(gl_tree.multi.set);
    render_tex_free(green_tex);
    ui_close();
    engine_close();
}


static void t_tree_drag_drop(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree(.draggable = true, .id = "drag_tree");
    tree.w.r = make_rect(0, 0, 220, 160);

    ui_tree_node n_dir = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "Folder");
    strbuf_set_cstr(ui_tree_add(&tree, n_dir, 11), "Child");
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 20), "Item A");
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 30), "Item B");
    ui_tree_at(&tree, n_dir)->open = true;
    tree.open = hset_put(tree.open, 10);

    ui_tree_render(&tree);
    render_clear();

    unit row_h = tree.row_h;
    unit vp_x = tree.w.x + tree.s->pad.w;
    unit vp_y = tree.w.y + tree.s->pad.h;
    unit cx = vp_x + 80;

    // 1. <= 4px click preserves normal selection without emitting drop.
    ev_inject_mouse(make_pos(cx, vp_y + 2 * row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0U);
    expect(tree.drag.pending);
    expect(!tree.drag.active);
    expect(ui_capture_is(&tree.w));

    ev_inject_mouse(make_pos(cx + 2, vp_y + 2 * row_h + row_h / 2 + 1), true);
    expect_eq(ui_tree_event(&tree), 0U);
    expect(tree.drag.pending);
    expect(!tree.drag.active);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 20U);
    expect_eq(ui_tree_selected(&tree), 20U);
    expect_eq(ui_tree_clicked(&tree), 20U);
    expect(!ui_capture_is(&tree.w));
    struct ui_tree_drop drop = {0};
    expect(!ui_tree_dropped(&tree, &drop));
    ev_inject_reset();

    // 2. Drag Item B (row 3) to top 25% of Item A (row 2) -> drop_before.
    ev_inject_mouse(make_pos(cx, vp_y + 3 * row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0U);
    ev_inject_mouse(make_pos(cx, vp_y + 2 * row_h + 2), true);
    expect_eq(ui_tree_event(&tree), 0U);
    expect(tree.drag.active);
    expect_eq(tree.drag.pos, ui_tree_drop_before);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0U);
    expect_eq(ui_tree_clicked(&tree), 0U);
    expect(ui_tree_dropped(&tree, &drop));
    expect_eq(drop.src_user, 30U);
    expect_eq(drop.dst_user, 20U);
    expect_eq(drop.pos, ui_tree_drop_before);
    expect_eq(ui_tree_selected(&tree), 20U);
    ev_inject_reset();

    // Next event clears latched drop.
    expect_eq(ui_tree_event(&tree), 0U);
    expect(!ui_tree_dropped(&tree, &drop));

    // 3. Drag Item A (row 2) to middle 50% of container Folder (row 0) -> drop_into.
    ev_inject_mouse(make_pos(cx, vp_y + 2 * row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_tree_event(&tree);
    ev_inject_mouse(make_pos(cx, vp_y + row_h / 2), true);
    (void) ui_tree_event(&tree);
    expect(tree.drag.active);
    expect_eq(tree.drag.pos, ui_tree_drop_into);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_tree_event(&tree);
    expect(ui_tree_dropped(&tree, &drop));
    expect_eq(drop.src_user, 20U);
    expect_eq(drop.dst_user, 10U);
    expect_eq(drop.pos, ui_tree_drop_into);
    ev_inject_reset();

    // 4. Drag Item A (row 2) to bottom 25% of Item B (row 3) -> drop_after.
    ev_inject_mouse(make_pos(cx, vp_y + 2 * row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_tree_event(&tree);
    ev_inject_mouse(make_pos(cx, vp_y + 3 * row_h + row_h - 2), true);
    (void) ui_tree_event(&tree);
    expect(tree.drag.active);
    expect_eq(tree.drag.pos, ui_tree_drop_after);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_tree_event(&tree);
    expect(ui_tree_dropped(&tree, &drop));
    expect_eq(drop.src_user, 20U);
    expect_eq(drop.dst_user, 30U);
    expect_eq(drop.pos, ui_tree_drop_after);
    ev_inject_reset();

    // 5. Escape mid-drag cancels cleanly and suppresses drop on release.
    ev_inject_mouse(make_pos(cx, vp_y + 2 * row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_tree_event(&tree);
    ev_inject_mouse(make_pos(cx, vp_y + 3 * row_h + row_h - 2), true);
    (void) ui_tree_event(&tree);
    expect(tree.drag.active);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    (void) ui_tree_event(&tree);
    expect(!tree.drag.active);
    expect(!tree.drag.pending);
    expect(!ui_capture_is(&tree.w));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_tree_event(&tree);
    expect(!ui_tree_dropped(&tree, &drop));
    ev_inject_reset();

    // 6. External capture release (e.g. overlay push) resets drag cleanly instead of freezing.
    ev_inject_mouse(make_pos(cx, vp_y + 2 * row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_tree_event(&tree);
    ev_inject_mouse(make_pos(cx, vp_y + 3 * row_h + row_h - 2), true);
    (void) ui_tree_event(&tree);
    expect(tree.drag.active);
    ui_capture_release(&tree.w);
    (void) ui_tree_event(&tree);
    expect(!tree.drag.active);
    expect(!tree.drag.pending);
    expect_eq(tree.drag.dst_node, ui_tree_node_nil);
    ev_inject_reset();

    // 7. Key navigation is ignored during active drag; mid-drag rebuild removing src cancels drag.
    ev_inject_mouse(make_pos(cx, vp_y + 2 * row_h + row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_tree_event(&tree);
    ev_inject_mouse(make_pos(cx, vp_y + 3 * row_h + row_h - 2), true);
    (void) ui_tree_event(&tree);
    expect(tree.drag.active);
    uint64_t sel_before_key = ui_tree_selected(&tree);
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 0U);
    expect_eq(ui_tree_selected(&tree), sel_before_key);
    expect(!ui_tree_activated(&tree));

    ui_tree_clear(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10U), "Folder");
    strbuf_set_cstr(ui_tree_add(&tree, 0, 30U), "Item B");
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_tree_event(&tree);
    expect(!tree.drag.active);
    expect(!ui_tree_dropped(&tree, &drop));
    ev_inject_reset();

    ui_tree_free(&tree);
    ui_test_end();
}


static void t_tree_page_keys_and_mods(void)
{
    ui_test_begin();

    struct ui_tree tree = ui_tree();
    unit row_h = tree.row_h;
    tree.w.r = make_rect(0, 0, 200, row_h * 3 + tree.s->pad.h * 2);
    for (uint64_t i = 1; i <= 10; ++i)
        strbuf_setf(ui_tree_add(&tree, ui_tree_node_nil, i * 10), "row_%lu", i);

    ui_tree_render(&tree);
    render_clear();
    ui_focus_acquire(nullptr, &tree.w);

    expect_eq(ui_tree_select(&tree, 10), 0U);
    ev_inject_key(ev_key_page_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 40U);
    ev_inject_key(ev_key_page_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 70U);
    ev_inject_key(ev_key_page_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 100U);
    ev_inject_key(ev_key_page_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 100U);
    expect_gt(tree.scroll.y.off, 0);

    ev_inject_key(ev_key_page_up, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 70U);
    ev_inject_key(ev_key_page_up, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 40U);
    ev_inject_key(ev_key_page_up, ev_state_down, ev_mods_nil);
    expect_eq(ui_tree_event(&tree), 10U);
    expect_eq(tree.scroll.y.off, 0);

    // Modified navigation/activation keys are ignored and left unconsumed.
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_ctrl);
    expect_eq(ui_tree_event(&tree), 0U);
    expect_eq(ui_tree_selected(&tree), 10U);
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    ev_inject_key(ev_key_return, ev_state_down, ev_mods_ctrl);
    expect_eq(ui_tree_event(&tree), 0U);
    expect(!ui_tree_activated(&tree));
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    ui_tree_free(&tree);
    ui_test_end();
}

static void t_tree_select_expand_dirties_layout(void)
{
    ui_test_begin();

    struct ui_panel *panel = ui_panel_alloc_menu(make_dim(200, 120));
    require_not_null(panel);

    struct ui_tree tree = ui_tree();
    ui_tree_node root = ui_tree_index(&tree);
    strbuf_set_cstr(ui_tree_add(&tree, ui_tree_node_nil, 10), "Root");
    strbuf_set_cstr(ui_tree_add(&tree, root, 11), "Child A");
    strbuf_set_cstr(ui_tree_add(&tree, root, 12), "Child B");
    strbuf_set_cstr(ui_tree_add(&tree, root, 13), "Child C");

    unit h_collapsed = tree.w.ops->measure(&tree.w, dim_nil()).h;

    ui_layout_build(panel) {
        ui_item(&tree, .w = ui_grow(1), .h = ui_grow(1));
    }
    struct rect area = make_rect(0, 0, 200, 120);
    ui_panel_solve(panel, area);
    expect(!panel->layout.dirty);
    expect(!ui_tree_at(&tree, root)->open);

    expect_eq(ui_tree_select(&tree, 11), 1U);
    expect(ui_tree_at(&tree, root)->open);
    expect(panel->layout.dirty);

    unit h_expanded = tree.w.ops->measure(&tree.w, dim_nil()).h;
    expect_gt(h_expanded, h_collapsed);

    ui_panel_solve(panel, area);
    expect(!panel->layout.dirty);

    ui_panel_free(panel);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tree_tests[] = {
    test_case(tree_add_and_query),
    test_case(tree_select_and_deselect),
    test_case(tree_clear_open_state),
    test_case(tree_event_toggle_select_and_keys),
    test_case(tree_page_keys_and_mods),
    test_case(tree_realloc_and_pool_free),
    test_case(tree_clickable_icon),
    test_case(tree_rebuild_guard),
    test_case(tree_thumb_and_multi_select),
    test_case(tree_drag_drop),
    test_case(tree_select_expand_dirties_layout),
    test_fuzz_case(tree_fuzz),
};
