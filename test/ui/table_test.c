/* table_test.c
   Rémi Attab (remi.attab@gmail.com), 10 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static const struct ui_table_col table_test_cols[] = {
    {
        .title = "Name",
        .w = { .kind = ui_len_grow, .val = 1.0f, .min = 80 },
        .align = ui_table_left,
        .sortable = true,
    },
    {
        .title = "Size",
        .w = { .kind = ui_len_px, .px = 70 },
        .align = ui_table_right,
        .sortable = true,
        .mono = true,
    },
    {
        .title = "Kind",
        .w = { .kind = ui_len_px, .px = 60 },
        .align = ui_table_left,
        .sortable = false,
    },
};

static uint64_t table_click(struct ui_table *t, struct pos p, uint8_t clicks)
{
    ev_inject_mouse(p, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, clicks);
    uint64_t ev = ui_table_event(t);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_table_event(t);
    ev_inject_reset();
    return ev;
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_table_add_clear_and_pool(void)
{
    ui_test_begin();

    struct ui_table t = ui_table(
            .cols = table_test_cols,
            .cols_len = array_len(table_test_cols),
            .sort_col = 0,
            .sort_dir = ui_table_sort_asc);
    expect(t.w.tabbable);
    expect_eq(t.row_h, ui_st.table.row.h);
    expect_eq(t.header_h, ui_st.table.header.h);
    expect_eq(ui_table_sort_col(&t), 0U);
    expect_eq(ui_table_sort_dir(&t), ui_table_sort_asc);

    size_t r0 = ui_table_add_opts(&t, 10, (struct ui_table_row_opts) { .icon = icon_folder });
    strbuf_set_cstr(ui_table_cell(&t, r0, 0), "alpha");
    strbuf_set_cstr(ui_table_cell(&t, r0, 1), "12 B");
    strbuf_set_cstr(ui_table_cell(&t, r0, 2), "dir");

    size_t r1 = ui_table_add(&t, 20);
    strbuf_set_cstr(ui_table_cell(&t, r1, 0), "beta");
    expect_eq(t.rows.len, 2U);
    expect_str_eq(strbuf_cstr(&t.rows.v[0].cells[0]), "alpha");
    expect_str_eq(strbuf_cstr(&t.rows.v[0].cells[1]), "12 B");

    const char *old_buf = t.rows.v[0].cells[0].str;
    size_t old_cap = t.rows.cap;
    ui_table_clear(&t);
    expect_eq(t.rows.len, 0U);
    expect_eq(t.rows.cap, old_cap);

    // Re-adding reuses pooled strbuf capacity and clears prior cells/opts.
    size_t r2 = ui_table_add(&t, 30);
    struct strbuf *reused = ui_table_cell(&t, r2, 0);
    expect_eq(reused->str, old_buf);
    expect_eq(reused->len, 0U);
    expect_eq(t.rows.v[0].icon, icon_nil);
    expect_eq(ui_table_cell(&t, r2, 1)->len, 0U);

    ui_table_free(&t);
    expect_null(t.rows.v);
    ui_test_end();
}

static void t_table_header_sort_and_toggle(void)
{
    ui_test_begin();

    struct ui_table t = ui_table(
            .cols = table_test_cols,
            .cols_len = array_len(table_test_cols),
            .sort_col = 0,
            .sort_dir = ui_table_sort_asc);
    t.w.r = make_rect(0, 0, 320, 160);
    size_t r0 = ui_table_add(&t, 1);
    strbuf_set_cstr(ui_table_cell(&t, r0, 0), "alpha");
    strbuf_set_cstr(ui_table_cell(&t, r0, 1), "1 KB");

    ui_table_render(&t);
    ui_test_check_render_flush(test_loc_here());

    struct rect h0 = ui_table_header_rect(&t, 0);
    struct rect h1 = ui_table_header_rect(&t, 1);
    struct rect h2 = ui_table_header_rect(&t, 2);
    expect_gt(h0.w, 0);
    expect_eq(h1.w, 70);
    expect_eq(h2.w, 60);
    expect_eq(h0.x + h0.w, h1.x);
    expect_eq(h1.x + h1.w, h2.x);
    expect(rect_is_nil(ui_table_header_rect(&t, 3)));

    // Clicking active column 0 toggles asc -> desc.
    ev_inject_mouse(ui_test_rect_mid(h0), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_table_event(&t), 0U);
    expect(ui_table_sort_changed(&t));
    expect_eq(ui_table_sort_col(&t), 0U);
    expect_eq(ui_table_sort_dir(&t), ui_table_sort_desc);
    ev_inject_reset();

    // Clicking sortable column 1 switches to col 1 asc.
    ev_inject_mouse(ui_test_rect_mid(h1), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_table_event(&t), 0U);
    expect(ui_table_sort_changed(&t));
    expect_eq(ui_table_sort_col(&t), 1U);
    expect_eq(ui_table_sort_dir(&t), ui_table_sort_asc);
    ev_inject_reset();

    // Clicking non-sortable column 2 does not change sort.
    ev_inject_mouse(ui_test_rect_mid(h2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_table_event(&t), 0U);
    expect(!ui_table_sort_changed(&t));
    expect_eq(ui_table_sort_col(&t), 1U);
    expect_eq(ui_table_sort_dir(&t), ui_table_sort_asc);
    expect_null(ev_next_button(nullptr));
    ev_inject_reset();

    // Programmatic sort reset.
    ui_table_set_sort(&t, 0, ui_table_sort_none);
    expect_eq(ui_table_sort_col(&t), SIZE_MAX);
    expect_eq(ui_table_sort_dir(&t), ui_table_sort_none);

    ui_table_render(&t);
    ui_test_check_render_flush(test_loc_here());

    ui_table_free(&t);
    ui_test_end();
}

static void t_table_click_activate_and_keys(void)
{
    ui_test_begin();

    struct ui_table t = ui_table(
            .cols = table_test_cols,
            .cols_len = array_len(table_test_cols));
    t.w.r = make_rect(0, 0, 320, 120);

    size_t r0 = ui_table_add(&t, 101);
    strbuf_set_cstr(ui_table_cell(&t, r0, 0), "row0");
    size_t r1 = ui_table_add(&t, 202);
    strbuf_set_cstr(ui_table_cell(&t, r1, 0), "row1");
    size_t r2 = ui_table_add_opts(&t, 303, (struct ui_table_row_opts) { .disabled = true });
    strbuf_set_cstr(ui_table_cell(&t, r2, 0), "row2_dis");
    size_t r3 = ui_table_add(&t, 404);
    strbuf_set_cstr(ui_table_cell(&t, r3, 0), "row3");

    ui_table_render(&t);
    ui_test_check_render_flush(test_loc_here());

    // Single click selects row 1; double click activates row 1.
    struct rect rr1 = ui_table_row_rect(&t, 1);
    expect_eq(table_click(&t, ui_test_rect_mid(rr1), 1), 202U);
    expect_eq(ui_table_selected(&t), 202U);
    expect(!ui_table_activated(&t));

    ev_inject_mouse(ui_test_rect_mid(rr1), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect_eq(ui_table_event(&t), 202U);
    expect(ui_table_activated(&t));
    ev_inject_reset();

    // Clicking disabled row 2 does not change selection.
    struct rect rr2 = ui_table_row_rect(&t, 2);
    expect_eq(table_click(&t, ui_test_rect_mid(rr2), 1), 0U);
    expect_eq(ui_table_selected(&t), 202U);

    // Keyboard Down skips disabled row 2 -> selects row 3 (404), Return activates.
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_table_event(&t), 404U);
    expect_eq(ui_table_selected(&t), 404U);

    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect_eq(ui_table_event(&t), 404U);
    expect(ui_table_activated(&t));

    ev_inject_key(ev_key_home, ev_state_down, ev_mods_nil);
    expect_eq(ui_table_event(&t), 101U);

    ev_inject_key(ev_key_end, ev_state_down, ev_mods_nil);
    expect_eq(ui_table_event(&t), 404U);

    ui_table_free(&t);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

constexpr size_t table_fuzz_cap = 32;

struct table_fuzz_entry
{
    uint64_t id;
    bool disabled;
};

struct table_fuzz_state
{
    struct ui_panel *panel;
    struct ui_table table;
    struct ui_widget thief;
    uint64_t next_id;
    struct table_fuzz_entry shadow[table_fuzz_cap];
    size_t shadow_len;
    bool synced;
};

static bool table_fuzz_is_disabled(const struct table_fuzz_state *s, uint64_t id)
{
    for (size_t i = 0; i < s->shadow_len; ++i) {
        if (s->shadow[i].id == id) return s->shadow[i].disabled;
    }
    return false;
}

static bool table_fuzz_exists(const struct table_fuzz_state *s, uint64_t id)
{
    for (size_t i = 0; i < s->shadow_len; ++i) {
        if (s->shadow[i].id == id) return true;
    }
    return false;
}

static void table_fuzz_check_invariants(
        struct test_loc loc, const struct table_fuzz_state *s)
{
    const struct ui_table *t = &s->table;
    test_scope_push(loc, "rows=%zu cols=%zu sel=%lu sort=(%zu,%u)",
                    t->rows.len, t->cols.len, t->selected, t->sort.col, t->sort.dir);

    ui_test_check_globals(loc);

    expect_ge(t->scroll.y.off, 0);
    if (t->scroll.y.content <= t->scroll.y.view)
        expect_eq(t->scroll.y.off, 0);
    else
        expect_le(t->scroll.y.off, t->scroll.y.content - t->scroll.y.view);

    if (s->synced)
        expect_eq(t->scroll.y.content, (unit) t->rows.len * t->row_h);

    if (t->selected) {
        expect(table_fuzz_exists(s, t->selected));
        expect(!table_fuzz_is_disabled(s, t->selected));
    }

    if (t->sort.dir == ui_table_sort_none)
        expect_eq(t->sort.col, SIZE_MAX);
    else
        expect_lt(t->sort.col, t->cols.len);

    expect_eq(t->rows.len, s->shadow_len);
    size_t n = locus_min(t->rows.len, s->shadow_len);
    for (size_t i = 0; i < n; ++i) {
        expect_ne(t->rows.v[i].user, 0U);
        expect_eq(t->rows.v[i].user, s->shadow[i].id);
        expect_eq(t->rows.v[i].disabled, s->shadow[i].disabled);
    }

    if (ui_capture_is(&t->scroll.w))
        expect(ui_widget_active(&t->w));

    test_scope_pop();
}

static void table_fuzz_add_one(struct test_fuzz *fz, struct table_fuzz_state *s)
{
    if (s->table.rows.len >= table_fuzz_cap) return;

    static constexpr enum icon_id icons[] = {
        icon_nil, icon_folder, icon_file_new, icon_layers,
    };

    uint64_t id = ++s->next_id;
    bool use_opts = test_fuzz_bool(fz);
    struct ui_table_row_opts opts = {
        .icon = icons[test_fuzz_index(fz, array_len(icons))],
        .disabled = test_fuzz_chance(fz, 1, 5),
    };
    size_t r = use_opts
        ? ui_table_add_opts(&s->table, id, opts)
        : ui_table_add(&s->table, id);

    for (size_t c = 0; c < s->table.cols.len; ++c) {
        char buf[28] = {0};
        if (test_fuzz_chance(fz, 3, 4))
            test_fuzz_utf8(fz, buf, sizeof(buf), false);
        strbuf_set_cstr(ui_table_cell(&s->table, r, c), buf);
    }

    s->shadow[s->shadow_len++] = (struct table_fuzz_entry) {
        .id = id,
        .disabled = use_opts && opts.disabled,
    };
}

static void table_fuzz_op_add(struct test_fuzz *fz, struct table_fuzz_state *s)
{
    size_t n = test_fuzz_range(fz, 1, 4);
    for (size_t i = 0; i < n; ++i)
        table_fuzz_add_one(fz, s);
    s->synced = false;
}

static void table_fuzz_op_render(struct test_fuzz *fz, struct table_fuzz_state *s)
{
    ui_table_render(&s->table);
    ui_test_check_render_flush(test_loc_here());
    if (s->table.w.w > 0 && s->table.w.h > 0) {
        s->synced = true;
        expect_eq(s->table.scroll.y.content, (unit) s->table.rows.len * s->table.row_h);
    }
    else {
        s->synced = false;
    }

    if (test_fuzz_chance(fz, 1, 3)) {
        unit off0 = s->table.scroll.y.off;
        struct rect h0 = ui_table_header_rect(&s->table, 0);
        ui_table_render(&s->table);
        ui_test_check_render_flush(test_loc_here());
        expect_eq(s->table.scroll.y.off, off0);
        expect(rect_eq(ui_table_header_rect(&s->table, 0), h0));
        ui_test_check_measure(test_loc_here(), &s->table.w);
    }
}

static void table_fuzz_op_click(struct test_fuzz *fz, struct table_fuzz_state *s)
{
    struct ui_table *t = &s->table;
    struct pos p = make_pos(
            t->w.x + (unit) test_fuzz_irange(fz, -10, locus_max(t->w.w + 10, (unit) 16)),
            t->w.y + (unit) test_fuzz_irange(fz, -10, locus_max(t->w.h + 10, (unit) 16)));

    bool hit_hdr = false;
    size_t hdr_col = 0;
    if (test_fuzz_chance(fz, 1, 3)) {
        hdr_col = test_fuzz_index(fz, t->cols.len);
        struct rect hr = ui_table_header_rect(t, hdr_col);
        if (!rect_is_nil(hr)) {
            p = ui_test_rect_mid(hr);
            hit_hdr = true;
        }
    }
    else if (t->rows.len && test_fuzz_chance(fz, 3, 4)) {
        size_t idx = test_fuzz_index(fz, t->rows.len);
        struct rect rr = ui_table_row_rect(t, idx);
        if (!rect_is_nil(rr)) p = ui_test_rect_mid(rr);
    }

    bool was_active = ui_widget_active(&t->w);
    uint64_t prev_sel = ui_table_selected(t);
    size_t prev_col = ui_table_sort_col(t);
    enum ui_table_sort_dir prev_dir = ui_table_sort_dir(t);
    uint8_t clicks = (!hit_hdr && test_fuzz_chance(fz, 1, 4)) ? 2 : 1;

    ev_inject_mouse(p, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, clicks);
    uint64_t ev = ui_table_event(t);
    if (!was_active) {
        expect_eq(ev, 0U);
        expect(!ui_table_sort_changed(t));
        expect_eq(ui_table_selected(t), prev_sel);
        expect_eq(ui_table_sort_col(t), prev_col);
        expect_eq(ui_table_sort_dir(t), prev_dir);
        expect_not_null(ev_next_button(nullptr));
        ev_inject_reset();
        return;
    }

    if (hit_hdr) {
        expect_eq(ev, 0U);
        if (t->cols.v[hdr_col].sortable) {
            expect(ui_table_sort_changed(t));
            expect_eq(ui_table_sort_col(t), hdr_col);
            if (prev_col == hdr_col && prev_dir == ui_table_sort_asc)
                expect_eq(ui_table_sort_dir(t), ui_table_sort_desc);
            else
                expect_eq(ui_table_sort_dir(t), ui_table_sort_asc);
        }
        else {
            expect(!ui_table_sort_changed(t));
            expect_eq(ui_table_sort_col(t), prev_col);
            expect_eq(ui_table_sort_dir(t), prev_dir);
        }
    }
    else if (ev) {
        expect_eq(ui_table_selected(t), ev);
        expect(!table_fuzz_is_disabled(s, ev));
        if (clicks == 2) expect(ui_table_activated(t));
    }

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_table_event(t);
    ev_inject_reset();
}

static void table_fuzz_op_key(struct test_fuzz *fz, struct table_fuzz_state *s)
{
    static constexpr uint16_t keys[] = {
        ev_key_up, ev_key_down, ev_key_home, ev_key_end,
        ev_key_page_up, ev_key_page_down, ev_key_return,
    };

    if (test_fuzz_chance(fz, 3, 4))
        ui_focus_acquire(s->panel, &s->table.w);

    bool was_active = ui_widget_active(&s->table.w);
    uint64_t prev_sel = ui_table_selected(&s->table);
    size_t burst = (was_active && test_fuzz_chance(fz, 1, 4)) ? test_fuzz_range(fz, 2, 3) : 1;
    for (size_t i = 0; i < burst; ++i)
        ev_inject_key(keys[test_fuzz_index(fz, array_len(keys))], ev_state_down, ev_mods_nil);

    uint64_t ev = ui_table_event(&s->table);
    if (!was_active) {
        expect_eq(ev, 0U);
        expect_eq(ui_table_selected(&s->table), prev_sel);
        expect_not_null(ev_next_key(nullptr));
    }
    else if (ev) {
        expect_eq(ui_table_selected(&s->table), ev);
        if (ev != prev_sel) expect(!table_fuzz_is_disabled(s, ev));
    }
    ev_inject_reset();
}

static void table_fuzz_op_scroll_and_mutate(struct test_fuzz *fz, struct table_fuzz_state *s)
{
    static constexpr double deltas[] = {
        -5.0, -1.0, 0.0, 1.0, 5.0, -1e9, 1e9, NAN, INFINITY, -INFINITY,
    };

    switch (test_fuzz_range(fz, 0, 8))
    {
    case 0: {
        ev_inject_mouse(ui_test_rect_mid(s->table.w.r), true);
        ev_inject_scroll(0.0, deltas[test_fuzz_index(fz, array_len(deltas))]);
        (void) ui_table_event(&s->table);
        ev_inject_reset();
        break;
    }
    case 1: {
        struct ui_table *t = &s->table;
        unit x = t->w.x + locus_max(t->w.w - 4, (unit) 0);
        unit y0 = t->w.y + t->header_h +
            (unit) test_fuzz_irange(fz, 0, locus_max(t->w.h - t->header_h, (unit) 1));
        unit y1 = t->w.y + (unit) test_fuzz_irange(fz, -20, t->w.h + 20);
        ev_inject_mouse(make_pos(x, y0), true);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        (void) ui_table_event(t);
        if (test_fuzz_chance(fz, 1, 5)) {
            ui_capture_set(&s->thief, ev_button_left);
            ui_capture_release(&s->thief);
        }
        ev_inject_mouse(make_pos(x, y1), true);
        (void) ui_table_event(t);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        (void) ui_table_event(t);
        ev_inject_reset();
        break;
    }
    case 2: {
        if (s->table.rows.len) {
            size_t idx = test_fuzz_index(fz, s->table.rows.len);
            if (!s->table.rows.v[idx].disabled) {
                uint64_t id = s->table.rows.v[idx].user;
                expect(ui_table_select(&s->table, id));
                expect_eq(ui_table_selected(&s->table), id);
            }
        }
        break;
    }
    case 3: { ui_table_deselect(&s->table); break; }
    case 4: {
        ui_table_clear(&s->table);
        ui_table_deselect(&s->table);
        s->shadow_len = 0;
        s->synced = false;
        break;
    }
    case 5: {
        size_t col = test_fuzz_range(fz, 0, s->table.cols.len);
        enum ui_table_sort_dir dir = (enum ui_table_sort_dir) test_fuzz_range(fz, 0, 2);
        ui_table_set_sort(&s->table, col, dir);
        break;
    }
    case 6: {
        static constexpr unit dims[] = { 0, 4, 24, 80, 200, 420 };
        s->table.w.r = make_rect(
                10, 10,
                dims[test_fuzz_index(fz, array_len(dims))],
                dims[test_fuzz_index(fz, array_len(dims))]);
        break;
    }
    case 7: {
        if (test_fuzz_bool(fz)) ui_widget_disable(&s->table.w);
        else ui_widget_enable(&s->table.w);
        break;
    }
    default: {
        if (test_fuzz_bool(fz)) ui_widget_hide(&s->table.w);
        else ui_widget_show(&s->table.w);
        break;
    }
    }
}

static void t_table_checkbox_and_tooltip(void)
{
    ui_test_begin();

    static const struct ui_table_col cb_cols[] = {
        { .title = "", .w = { .kind = ui_len_px, .px = 30 }, .sortable = true, .checkbox = true,
          .tooltip = "Enable or disable item" },
        { .title = "Name", .w = { .kind = ui_len_grow, .val = 1.0f }, .align = ui_table_left, .sortable = true },
    };

    struct ui_panel *panel = ui_panel_alloc_menu(make_dim(280, 180));
    require_not_null(panel);

    struct ui_table table = ui_table(
            .cols = cb_cols,
            .cols_len = array_len(cb_cols),
            .sort_col = 1,
            .sort_dir = ui_table_sort_asc);
    ui_layout_build(panel) {
        ui_item(&table, .w = ui_grow(1), .h = ui_grow(1));
    }
    table.w.r = make_rect(10, 10, 260, 140);

    size_t r0 = ui_table_add_opts(&table, 10, (struct ui_table_row_opts) { .checked = true });
    strbuf_set_cstr(ui_table_cell(&table, r0, 1), "Alpha");
    size_t r1 = ui_table_add_opts(&table, 20, (struct ui_table_row_opts) { .checked = false });
    strbuf_set_cstr(ui_table_cell(&table, r1, 1), "Beta");
    size_t r2 = ui_table_add_opts(&table, 30, (struct ui_table_row_opts) { .checked = true, .disabled = true });
    strbuf_set_cstr(ui_table_cell(&table, r2, 1), "Locked");

    ui_table_render(&table);
    expect(ui_table_checked(&table, 0));
    expect(!ui_table_checked(&table, 1));
    expect(ui_table_checked(&table, 2));

    // Clicking the checkbox column toggles row 0 without triggering double-click activate.
    struct rect cb0 = ui_table_cell_rect(&table, 0, 0);
    require(expect_gt(cb0.w, 0));
    ev_inject_mouse(ui_test_rect_mid(cb0), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    uint64_t ev = ui_table_event(&table);
    expect_eq(ev, 10ULL);
    expect(ui_table_toggled(&table));
    expect(!ui_table_activated(&table));
    expect(!ui_table_checked(&table, 0));
    expect(str_eq(ui_tooltip_str(), str_lit("Enable or disable item")));
    ev_inject_reset();

    // Hovering checkbox column header sets the column tooltip and sorting works.
    ui_tooltip_unset();
    struct rect h0 = ui_table_header_rect(&table, 0);
    require(expect_gt(h0.w, 0));
    ev_inject_mouse(ui_test_rect_mid(h0), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_table_event(&table), 0ULL);
    expect(ui_table_sort_changed(&table));
    expect_eq(ui_table_sort_col(&table), 0U);
    expect_eq(ui_table_sort_dir(&table), ui_table_sort_asc);
    expect(str_eq(ui_tooltip_str(), str_lit("Enable or disable item")));
    ev_inject_reset();
    ui_table_render(&table);

    // Clicking non-checkbox column selects row 1 without toggling.
    struct rect name1 = ui_table_cell_rect(&table, 1, 1);
    require(expect_gt(name1.w, 0));
    ev_inject_mouse(ui_test_rect_mid(name1), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev = ui_table_event(&table);
    expect_eq(ev, 20ULL);
    expect(!ui_table_toggled(&table));
    expect(!ui_table_checked(&table, 1));
    ev_inject_reset();

    // Space toggles the selected row's checkbox; disabled row ignores clicks.
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    ev = ui_table_event(&table);
    expect_eq(ev, 20ULL);
    expect(ui_table_toggled(&table));
    expect(ui_table_checked(&table, 1));
    ev_inject_reset();

    struct rect cb2 = ui_table_cell_rect(&table, 2, 0);
    ev_inject_mouse(ui_test_rect_mid(cb2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev = ui_table_event(&table);
    expect_eq(ev, 0ULL);
    expect(!ui_table_toggled(&table));
    expect(ui_table_checked(&table, 2));
    ev_inject_reset();

    ui_panel_free(panel);
    ui_test_end();
}

static void t_table_fuzz(void)
{
    static const test_fuzz_op_t(struct table_fuzz_state) ops[] = {
        { 4, "add",          table_fuzz_op_add },
        { 5, "render",       table_fuzz_op_render },
        { 6, "click",        table_fuzz_op_click },
        { 4, "key",          table_fuzz_op_key },
        { 4, "scroll_mut",   table_fuzz_op_scroll_and_mutate },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_focus_reset();

        size_t cols_len = test_fuzz_range(&fz, 1, array_len(table_test_cols));
        struct table_fuzz_state s = {
            .panel = ui_panel_alloc_menu(make_dim(120, 120)),
            .table = ui_table(
                    .cols = table_test_cols,
                    .cols_len = cols_len,
                    .sort_col = 0,
                    .sort_dir = (enum ui_table_sort_dir) test_fuzz_range(&fz, 0, 2)),
            .thief = make_ui_widget(make_dim(10, 10)),
        };
        require_not_null(s.panel);
        ui_layout_build(s.panel) {
            ui_item(&s.table, .w = ui_grow(1), .h = ui_grow(1));
        }
        s.table.w.r = make_rect(
                10, 10,
                (unit) test_fuzz_range(&fz, 20, 400),
                (unit) test_fuzz_range(&fz, 20, 240));

        size_t init_n = test_fuzz_range(&fz, 0, 10);
        for (size_t i = 0; i < init_n; ++i)
            table_fuzz_add_one(&fz, &s);
        table_fuzz_op_render(&fz, &s);
        table_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 48, table_fuzz_check_invariants);

        ui_capture_release(&s.thief);
        ui_panel_free(s.panel);
        ui_widget_free(&s.thief);
        ev_inject_reset();
        ui_test_check_teardown(test_loc_here());
    }

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case table_tests[] = {
    test_case(table_add_clear_and_pool),
    test_case(table_header_sort_and_toggle),
    test_case(table_click_activate_and_keys),
    test_case(table_checkbox_and_tooltip),
    test_fuzz_case(table_fuzz),
};
