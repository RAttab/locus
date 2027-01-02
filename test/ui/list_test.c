/* list_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_list_add_and_clear(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    expect(list.w.tabbable);
    expect_eq(list.row_h, ui_st.list.row.h);

    strbuf_set_cstr(ui_list_add(&list, 10), "alpha");
    strbuf_set_cstr(ui_list_add_opts(&list, 20,
            (struct ui_list_add_opts) { .icon = icon_folder, .icon_right = icon_eye }),
            "beta");
    expect_eq(list.entries.len, 2);
    expect_eq(list.selected, 0);
    expect_eq(list.entries.v[1].icon.left, icon_folder);
    expect_eq(list.entries.v[1].icon.right.id, icon_eye);

    size_t old_cap = list.entries.cap;
    const char *old_buf = list.entries.v[0].str.str;
    ui_list_clear(&list);
    expect_eq(list.entries.len, 0);
    expect_eq(list.entries.cap, old_cap);

    // Re-adding reuses pooled strbuf capacity without reallocating and clears opts.
    struct strbuf *reused = ui_list_add(&list, 30);
    strbuf_set_cstr(reused, "gamma");
    expect_eq(reused->str, old_buf);
    expect_eq(list.entries.len, 1);
    expect_eq(list.entries.v[0].icon.left, icon_nil);

    ui_list_free(&list);
    expect_null(list.entries.v);
    expect_eq(list.entries.cap, 0);

    ui_test_end();
}

static void t_list_select_and_deselect(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    strbuf_set_cstr(ui_list_add(&list, 10), "alpha");
    strbuf_set_cstr(ui_list_add(&list, 20), "beta");

    expect(ui_list_select(&list, 20));
    expect_eq(ui_list_selected(&list), 20);

    expect(!ui_list_select(&list, 999));
    expect_eq(ui_list_selected(&list), 0);

    expect(ui_list_select(&list, 10));
    expect_eq(ui_list_selected(&list), 10);
    ui_list_deselect(&list);
    expect_eq(ui_list_selected(&list), 0);

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_event_click_and_activate(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    list.w.r = make_rect(0, 0, 160, 120);
    strbuf_set_cstr(ui_list_add(&list, 101), "row0");
    strbuf_set_cstr(ui_list_add(&list, 202), "row1");
    strbuf_set_cstr(ui_list_add_opts(&list, 303,
            (struct ui_list_add_opts) { .disabled = true }), "row2_dis");

    ui_list_render(&list);
    render_clear();

    unit y0 = list.w.y + list.s->pad.h;
    struct pos row1 = make_pos(list.w.x + 20, y0 + list.row_h + 4);
    struct pos row2 = make_pos(list.w.x + 20, y0 + 2 * list.row_h + 4);

    // Click down selects row1; ev_state_up consumes without re-firing.
    ev_inject_mouse(row1, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 202);
    expect_eq(ui_list_selected(&list), 202);
    expect(ui_list_clicked(&list));
    expect(!ui_list_activated(&list));
    expect_null(ev_next_button(nullptr));

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect(!ui_list_clicked(&list));
    expect_null(ev_next_button(nullptr));

    // Double-click activates row1.
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect_eq(ui_list_event(&list), 202);
    expect(ui_list_clicked(&list));
    expect(ui_list_activated(&list));

    // Disabled row ignores selection.
    ev_inject_mouse(row2, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect(!ui_list_clicked(&list));
    expect_eq(ui_list_selected(&list), 202);

    // Clicking empty row below entries consumes click and keeps selection.
    ev_inject_mouse(make_pos(list.w.x + 20, y0 + 4 * list.row_h + 4), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect(!ui_list_clicked(&list));
    expect_eq(ui_list_selected(&list), 202);
    expect_null(ev_next_button(nullptr));

    // Clicking outside leaves event unconsumed.
    ev_inject_mouse(make_pos(500, 500), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0);
    expect_not_null(ev_next_button(nullptr));

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_keyboard_nav(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    list.w.r = make_rect(0, 0, 160, 60);
    for (uint64_t i = 1; i <= 6; ++i)
        strbuf_setf(ui_list_add(&list, i * 10), "item_%lu", i);

    ui_list_render(&list);
    render_clear();
    ui_focus_acquire(nullptr, &list.w);

    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 10);
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 20);
    ev_inject_key(ev_key_end, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 60);
    expect_gt(list.scroll.y.off, 0);

    ev_inject_key(ev_key_home, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 10);
    expect_eq(list.scroll.y.off, 0);

    ev_inject_key(ev_key_page_down, ev_state_down, ev_mods_nil);
    expect_gt(ui_list_event(&list), 10);

    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), ui_list_selected(&list));
    expect(ui_list_activated(&list));
    expect(!ui_list_clicked(&list));

    // Space also activates without setting clicked, while Down moves without activating.
    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), ui_list_selected(&list));
    expect(ui_list_activated(&list));
    expect(!ui_list_clicked(&list));

    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_gt(ui_list_event(&list), 0U);
    expect(!ui_list_activated(&list));
    expect(!ui_list_clicked(&list));

    // Modified navigation/activation keys are ignored and left unconsumed.
    uint64_t sel_keep = ui_list_selected(&list);
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_ctrl);
    expect_eq(ui_list_event(&list), 0U);
    expect_eq(ui_list_selected(&list), sel_keep);
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    ev_inject_key(ev_key_return, ev_state_down, ev_mods_ctrl);
    expect_eq(ui_list_event(&list), 0U);
    expect(!ui_list_activated(&list));
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    ev_inject_key(ev_key_space, ev_state_down, ev_mods_ctrl);
    expect_eq(ui_list_event(&list), 0U);
    expect(!ui_list_activated(&list));
    expect_not_null(ev_next_key(nullptr));
    ev_inject_reset();

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_set_icon_preserves_scroll(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    list.w.r = make_rect(0, 0, 160, 60);
    for (uint64_t i = 1; i <= 20; ++i)
        strbuf_setf(ui_list_add(&list, i), "row_%lu", i);

    ui_list_render(&list);
    render_clear();

    ui_scroll_to(&list.scroll, 0, 120);
    unit off_before = list.scroll.y.off;
    require(expect_gt(off_before, 0));

    ui_list_set_icon(&list, 10, icon_check);
    expect_eq(list.entries.v[9].icon.left, icon_check);
    expect_eq(list.scroll.y.off, off_before);

    ui_list_set_icon(&list, 10, icon_nil);
    expect_eq(list.entries.v[9].icon.left, icon_nil);
    expect_eq(list.scroll.y.off, off_before);

    ui_list_set_icon_right(&list, 10, icon_star, true);
    expect_eq(list.entries.v[9].icon.right.id, icon_star);
    expect(list.entries.v[9].icon.right.accent);
    expect_eq(list.scroll.y.off, off_before);

    // Clicking the right-icon slot reports icon_right_id without triggering normal click.
    list.hover_icon_right = icon_star;
    struct rect vp = ui_scroll_viewport(&list.scroll);
    unit y0 = vp.y + list.row_h / 2;
    ev_inject_mouse(make_pos(vp.x + vp.w - ui_gap_md - 4, y0), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0U);
    expect(!ui_list_clicked(&list));
    expect_gt(ui_list_icon_right_id(&list), 0U);
    ev_inject_reset();

    // Right-clicking a row reports context_id without changing selection.
    ev_inject_mouse(make_pos(vp.x + 20, y0), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0U);
    expect_gt(ui_list_context_id(&list), 0U);
    ev_inject_reset();

    // Unknown user id is a safe no-op.
    ui_list_set_icon(&list, 9999, icon_check);
    ui_list_set_icon_right(&list, 9999, icon_star, true);
    expect_eq(list.scroll.y.off, off_before);

    ui_list_render(&list);
    ui_test_check_render_flush(test_loc_here());
    expect_eq(list.scroll.y.off, off_before);

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_narrow_hides_right_icon_hit(void)
{
    ui_test_begin();

    // Narrow list where right icon does not fit (vp.w <= ui_gap_md * 2 + icon_px):
    // clicking anywhere on the row must select the row and NOT fire icon_right_id.
    struct ui_list list = ui_list(.hover_icon_right = icon_star);
    list.w.r = make_rect(0, 0, 24, 80);
    strbuf_set_cstr(ui_list_add_opts(&list, 11,
            (struct ui_list_add_opts) { .icon_right = icon_star }), "a");
    ui_list_render(&list);
    render_clear();

    struct rect vp = ui_scroll_viewport(&list.scroll);
    require(expect_gt(vp.w, 0));
    unit y0 = vp.y + list.row_h / 2;
    ev_inject_mouse(make_pos(vp.x + vp.w - 1, y0), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 11U);
    expect(ui_list_clicked(&list));
    expect_eq(ui_list_icon_right_id(&list), 0U);
    ev_inject_reset();

    // Widen list so right icon fits -> clicking right edge fires icon_right_id cleanly.
    list.w.r = make_rect(0, 0, 160, 80);
    ui_list_sync_scroll(&list);
    vp = ui_scroll_viewport(&list.scroll);
    ev_inject_mouse(make_pos(vp.x + vp.w - ui_gap_md - 4, vp.y + list.row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0U);
    expect(!ui_list_clicked(&list));
    expect_eq(ui_list_icon_right_id(&list), 11U);
    ev_inject_reset();

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_realloc_pool_and_free(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();

    for (size_t i = 1; i <= 12; ++i)
        strbuf_setf(ui_list_add(&list, i), "item_%zu", i);

    expect_eq(list.entries.len, 12U);
    expect_eq(list.entries.cap, 16U);
    expect(ui_list_select(&list, 12));
    expect_eq(list.selected, 12U);
    expect_str_eq(strbuf_cstr(&list.entries.v[0].str), "item_1");
    expect_str_eq(strbuf_cstr(&list.entries.v[11].str), "item_12");

    const char *old_buf0 = list.entries.v[0].str.str;
    ui_list_clear(&list);
    expect_eq(list.entries.len, 0U);
    expect_eq(list.entries.cap, 16U);

    for (size_t i = 0; i < 3; ++i) {
        struct strbuf *sb = ui_list_add(&list, 100 + i);
        expect_eq(sb->len, 0U);
        expect_str_eq(strbuf_cstr(sb), "");
        if (i == 0) expect_eq(sb->str, old_buf0);
        strbuf_setf(sb, "re_%zu", i);
    }
    expect_eq(list.entries.len, 3U);
    expect_eq(list.entries.cap, 16U);

    ui_list_free(&list);
    expect_null(list.entries.v);
    expect_eq(list.entries.len, 0U);
    expect_eq(list.entries.cap, 0U);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

constexpr size_t list_fuzz_cap = 32;

struct list_fuzz_entry
{
    uint64_t id;
    bool disabled;
};

struct list_fuzz_state
{
    struct ui_panel *panel;
    struct ui_list list;
    struct ui_widget thief;
    uint64_t next_id;
    struct list_fuzz_entry shadow[list_fuzz_cap];
    size_t shadow_len;
    bool synced;
};

static bool list_fuzz_is_disabled(const struct list_fuzz_state *s, uint64_t id)
{
    for (size_t i = 0; i < s->shadow_len; ++i) {
        if (s->shadow[i].id == id) return s->shadow[i].disabled;
    }
    return false;
}

static bool list_fuzz_exists(const struct list_fuzz_state *s, uint64_t id)
{
    for (size_t i = 0; i < s->shadow_len; ++i) {
        if (s->shadow[i].id == id) return true;
    }
    return false;
}

static void list_fuzz_check_invariants(
        struct test_loc loc, const struct list_fuzz_state *s)
{
    const struct ui_list *list = &s->list;
    test_scope_push(loc, "len=%zu sel=%lu scroll_y=%ld/%ld",
                    list->entries.len, list->selected,
                    list->scroll.y.off, list->scroll.y.content);

    ui_test_check_globals(loc);

    expect_ge(list->scroll.y.off, 0);
    if (list->scroll.y.content <= list->scroll.y.view)
        expect_eq(list->scroll.y.off, 0);
    else
        expect_le(list->scroll.y.off, list->scroll.y.content - list->scroll.y.view);

    if (s->synced)
        expect_eq(list->scroll.y.content, (unit) list->entries.len * list->row_h);

    if (list->selected) {
        expect(list_fuzz_exists(s, list->selected));
        expect(!list_fuzz_is_disabled(s, list->selected));
    }

    expect_eq(list->entries.len, s->shadow_len);
    size_t n = locus_min(list->entries.len, s->shadow_len);
    for (size_t i = 0; i < n; ++i) {
        expect_ne(list->entries.v[i].user, 0U);
        expect_eq(list->entries.v[i].user, s->shadow[i].id);
        expect_eq(list->entries.v[i].disabled, s->shadow[i].disabled);
    }

    if (ui_capture_is(&list->scroll.w) || ui_capture_is(&list->w))
        expect(ui_widget_active(&list->w));

    test_scope_pop();
}

static void list_fuzz_add_one(struct test_fuzz *fz, struct list_fuzz_state *s)
{
    if (s->list.entries.len >= list_fuzz_cap) return;

    static constexpr enum icon_id icons[] = {
        icon_nil, icon_folder, icon_file_new, icon_eye, icon_layers,
    };

    uint64_t id = ++s->next_id;
    bool use_opts = test_fuzz_bool(fz);
    struct ui_list_add_opts opts = {
        .icon = icons[test_fuzz_index(fz, array_len(icons))],
        .icon_right = icons[test_fuzz_index(fz, array_len(icons))],
        .disabled = test_fuzz_chance(fz, 1, 5),
    };
    struct strbuf *sb = use_opts
        ? ui_list_add_opts(&s->list, id, opts)
        : ui_list_add(&s->list, id);

    char name[32] = {0};
    if (test_fuzz_chance(fz, 3, 4))
        test_fuzz_utf8(fz, name, sizeof(name), false);
    strbuf_set_cstr(sb, name);

    s->shadow[s->shadow_len++] = (struct list_fuzz_entry) {
        .id = id,
        .disabled = use_opts && opts.disabled,
    };
}

static void list_fuzz_op_add(struct test_fuzz *fz, struct list_fuzz_state *s)
{
    size_t n = test_fuzz_range(fz, 1, 4);
    for (size_t i = 0; i < n; ++i)
        list_fuzz_add_one(fz, s);
    s->synced = false;
}

static void list_fuzz_op_render(struct test_fuzz *fz, struct list_fuzz_state *s)
{
    ui_list_render(&s->list);
    ui_test_check_render_flush(test_loc_here());
    if (s->list.w.w > 0 && s->list.w.h > 0) {
        s->synced = true;
        expect_eq(s->list.scroll.y.content, (unit) s->list.entries.len * s->list.row_h);
    }
    else {
        s->synced = false;
    }

    if (!test_fuzz_chance(fz, 1, 3)) return;

    unit off0 = s->list.scroll.y.off;
    unit view0 = s->list.scroll.y.view;
    unit content0 = s->list.scroll.y.content;

    ui_list_render(&s->list);
    ui_test_check_render_flush(test_loc_here());

    expect_eq(s->list.scroll.y.off, off0);
    expect_eq(s->list.scroll.y.view, view0);
    expect_eq(s->list.scroll.y.content, content0);
    ui_test_check_measure(test_loc_here(), &s->list.w);
}

static void list_fuzz_op_click(struct test_fuzz *fz, struct list_fuzz_state *s)
{
    struct ui_list *list = &s->list;
    struct rect vp = ui_scroll_viewport(&list->scroll);
    struct pos p = make_pos(
            list->w.x + (unit) test_fuzz_irange(fz, -10, locus_max(list->w.w + 10, (unit) 16)),
            list->w.y + (unit) test_fuzz_irange(fz, -10, locus_max(list->w.h + 10, (unit) 16)));

    if (list->entries.len && vp.w > 0 && vp.h > 0 && test_fuzz_chance(fz, 3, 4)) {
        size_t idx = test_fuzz_index(fz, list->entries.len);
        unit row_y = vp.y + (unit) idx * list->row_h - list->scroll.y.off + list->row_h / 2;
        p = make_pos(vp.x + locus_min(vp.w / 2, (unit) 20), row_y);
    }

    bool was_active = ui_widget_active(&list->w);
    uint64_t prev_sel = ui_list_selected(list);
    uint8_t clicks = test_fuzz_chance(fz, 1, 4) ? 2 : 1;
    uint8_t btn = test_fuzz_chance(fz, 5, 6) ? ev_button_left : ev_button_right;

    ev_inject_mouse(p, true);
    ev_inject_button_clicks(btn, ev_state_down, ev_mods_nil, clicks);
    uint64_t ev = ui_list_event(list);
    if (!was_active) {
        expect_eq(ev, 0U);
        expect_eq(ui_list_selected(list), prev_sel);
        expect_not_null(ev_next_button(nullptr));
        ev_inject_reset();
        return;
    }
    if (ev) {
        expect_eq(ui_list_selected(list), ev);
        expect(!list_fuzz_is_disabled(s, ev));
        if (clicks == 2 && btn == ev_button_left)
            expect(ui_list_activated(list));
    }
    ev_inject_button(btn, ev_state_up, ev_mods_nil);
    (void) ui_list_event(list);
    ev_inject_reset();
}

static void list_fuzz_op_scroll_and_drag(struct test_fuzz *fz, struct list_fuzz_state *s)
{
    static constexpr double deltas[] = {
        -5.0, -1.0, 0.0, 1.0, 5.0, -1e9, 1e9, NAN, INFINITY, -INFINITY,
    };
    struct ui_list *list = &s->list;
    struct rect vp = ui_scroll_viewport(&list->scroll);
    if (list->drag.enabled && list->entries.len >= 2 && vp.w > 0 && vp.h > 0 &&
        test_fuzz_chance(fz, 1, 2))
    {
        size_t src_ix = test_fuzz_index(fz, list->entries.len);
        size_t dst_ix = test_fuzz_index(fz, list->entries.len);
        unit x = vp.x + locus_min(vp.w / 2, (unit) 20);
        unit y0 = vp.y + (unit) src_ix * list->row_h - list->scroll.y.off + list->row_h / 2;
        unit y1_off = test_fuzz_bool(fz) ? 2 : locus_max(list->row_h - 2, (unit) 0);
        unit y1 = vp.y + (unit) dst_ix * list->row_h - list->scroll.y.off + y1_off;
        ev_inject_mouse(make_pos(x, y0), true);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        (void) ui_list_event(list);
        if (test_fuzz_chance(fz, 1, 5)) {
            ui_capture_set(&s->thief, ev_button_left);
            ui_capture_release(&s->thief);
        }
        ev_inject_mouse(make_pos(x, y1), true);
        (void) ui_list_event(list);
        if (test_fuzz_chance(fz, 1, 2)) {
            ui_list_render(list);
            ui_test_check_render_flush(test_loc_here());
        }
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        (void) ui_list_event(list);
        (void) ui_list_dropped(list, nullptr);
        ev_inject_reset();
    }
    else if (test_fuzz_bool(fz)) {
        struct pos p = make_pos(list->w.x + list->w.w / 2, list->w.y + list->w.h / 2);
        ev_inject_mouse(p, true);
        ev_inject_scroll(0.0, deltas[test_fuzz_index(fz, array_len(deltas))]);
        (void) ui_list_event(list);
        ev_inject_reset();
    }
    else {
        // Drag near the right edge to hit the vertical scrollbar thumb/track.
        unit x = list->w.x + locus_max(list->w.w - 4, (unit) 0);
        unit y0 = list->w.y + (unit) test_fuzz_irange(fz, 0, locus_max(list->w.h, (unit) 1));
        unit y1 = list->w.y + (unit) test_fuzz_irange(fz, -20, list->w.h + 20);
        ev_inject_mouse(make_pos(x, y0), true);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        (void) ui_list_event(list);
        if (test_fuzz_chance(fz, 1, 5)) {
            ui_capture_set(&s->thief, ev_button_left);
            ui_capture_release(&s->thief);
        }
        ev_inject_mouse(make_pos(x, y1), true);
        (void) ui_list_event(list);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        (void) ui_list_event(list);
        ev_inject_reset();
    }
}

static void list_fuzz_op_key(struct test_fuzz *fz, struct list_fuzz_state *s)
{
    static constexpr uint16_t keys[] = {
        ev_key_up, ev_key_down, ev_key_home, ev_key_end,
        ev_key_page_up, ev_key_page_down, ev_key_return, ev_key_space,
    };

    if (test_fuzz_chance(fz, 3, 4))
        ui_focus_acquire(s->panel, &s->list.w);

    bool was_active = ui_widget_active(&s->list.w);
    uint64_t prev_sel = ui_list_selected(&s->list);
    size_t burst = (was_active && test_fuzz_chance(fz, 1, 4)) ? test_fuzz_range(fz, 2, 3) : 1;
    for (size_t i = 0; i < burst; ++i) {
        uint16_t key = keys[test_fuzz_index(fz, array_len(keys))];
        ev_inject_key(key, ev_state_down, ev_mods_nil);
    }
    uint64_t ev = ui_list_event(&s->list);
    if (!was_active) {
        expect_eq(ev, 0U);
        expect_eq(ui_list_selected(&s->list), prev_sel);
        expect_not_null(ev_next_key(nullptr));
    }
    ev_inject_reset();

    if (ev) {
        expect_eq(ui_list_selected(&s->list), ev);
        if (ev != prev_sel) expect(!list_fuzz_is_disabled(s, ev));
    }
}

static void list_fuzz_op_select(struct test_fuzz *fz, struct list_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: {
        if (s->list.entries.len) {
            size_t idx = test_fuzz_index(fz, s->list.entries.len);
            if (!s->list.entries.v[idx].disabled) {
                uint64_t id = s->list.entries.v[idx].user;
                expect(ui_list_select(&s->list, id));
                expect_eq(ui_list_selected(&s->list), id);
            }
        }
        break;
    }
    case 1: {
        expect(!ui_list_select(&s->list, 999999));
        expect_eq(ui_list_selected(&s->list), 0U);
        break;
    }
    case 2: {
        ui_list_deselect(&s->list);
        expect_eq(ui_list_selected(&s->list), 0U);
        break;
    }
    default: {
        ui_list_clear(&s->list);
        ui_list_deselect(&s->list);
        s->shadow_len = 0;
        s->synced = false;
        expect_eq(s->list.entries.len, 0U);
        break;
    }
    }
}

static void list_fuzz_op_resize_flags(struct test_fuzz *fz, struct list_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 5))
    {
    case 0: {
        static constexpr unit dims[] = { 0, 4, 24, 60, 120, 240, 400 };
        unit w = dims[test_fuzz_index(fz, array_len(dims))];
        unit h = dims[test_fuzz_index(fz, array_len(dims))];
        s->list.w.r = make_rect(10, 10, w, h);
        break;
    }
    case 1: { ui_widget_hide(&s->list.w); break; }
    case 2: { ui_widget_show(&s->list.w); break; }
    case 3: { ui_widget_disable(&s->list.w); break; }
    case 4: { ui_widget_enable(&s->list.w); break; }
    default: { ui_focus_reset(); break; }
    }
}

static void t_list_fuzz(void)
{
    static const test_fuzz_op_t(struct list_fuzz_state) ops[] = {
        { 4, "add",          list_fuzz_op_add },
        { 5, "render",       list_fuzz_op_render },
        { 5, "click",        list_fuzz_op_click },
        { 4, "scroll_drag",  list_fuzz_op_scroll_and_drag },
        { 4, "key",          list_fuzz_op_key },
        { 3, "select_clear", list_fuzz_op_select },
        { 2, "resize_flags", list_fuzz_op_resize_flags },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_focus_reset();

        unit row_h = test_fuzz_chance(&fz, 1, 4)
            ? (unit) test_fuzz_range(&fz, 12, 36) : 0;
        struct list_fuzz_state s = {
            .panel = ui_panel_alloc_menu(make_dim(120, 120)),
            .list = ui_list(.row_h = row_h, .draggable = test_fuzz_chance(&fz, 1, 2)),
            .thief = make_ui_widget(make_dim(10, 10)),
        };
        require_not_null(s.panel);
        ui_layout_build(s.panel) {
            ui_item(&s.list, .w = ui_grow(1), .h = ui_grow(1));
        }
        s.list.w.r = make_rect(
                10, 10,
                (unit) test_fuzz_range(&fz, 20, 300),
                (unit) test_fuzz_range(&fz, 20, 200));

        size_t init_n = test_fuzz_range(&fz, 0, 10);
        for (size_t i = 0; i < init_n; ++i)
            list_fuzz_add_one(&fz, &s);
        list_fuzz_op_render(&fz, &s);
        list_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 48, list_fuzz_check_invariants);

        ui_capture_release(&s.thief);
        ui_panel_free(s.panel);
        ui_widget_free(&s.thief);
        ev_inject_reset();
        ui_test_check_teardown(test_loc_here());
    }

    ui_test_end();
}

static void t_list_rebuild_guard(void)
{
    ui_test_begin();

    struct ui_list list = ui_list();
    list.w.r = make_rect(0, 0, 180, 100);
    for (uint64_t i = 1; i <= 20; ++i)
        strbuf_setf(ui_list_add(&list, i), "item-%lu", i);
    ui_list_render(&list);
    render_clear();

    expect(ui_list_select(&list, 12));
    ui_scroll_to(&list.scroll, 0, 80);
    expect_eq(list.scroll.y.off, 80);

    // Rebuilding with keep_scroll=true restores selection and scroll offset.
    ui_list_rebuild(&list, 12, true) {
        for (uint64_t i = 1; i <= 20; ++i)
            strbuf_setf(ui_list_add(&list, i), "rebuilt-%lu", i);
    }
    expect_eq(ui_list_selected(&list), 12);
    expect_eq(list.scroll.y.off, 80);

    // Rebuilding with keep_scroll=false scrolls newly added/selected bottom item into view.
    ui_scroll_to(&list.scroll, 0, 0);
    expect_eq(list.scroll.y.off, 0);
    ui_list_rebuild(&list, 25, false) {
        for (uint64_t i = 1; i <= 25; ++i)
            strbuf_setf(ui_list_add(&list, i), "grown-%lu", i);
    }
    expect_eq(ui_list_selected(&list), 25);
    unit sel_y = 24 * list.row_h;
    expect_gt(list.scroll.y.off, 0);
    expect_le(list.scroll.y.off, sel_y);
    expect_ge(list.scroll.y.off + list.scroll.y.view, sel_y + list.row_h);

    // Rebuilding with fewer items clamps scroll offset; absent sel_id deselects.
    ui_list_rebuild(&list, 999, true) {
        for (uint64_t i = 1; i <= 6; ++i) {
            strbuf_setf(ui_list_add(&list, i), "short-%lu", i);
            if (i == 5) break;
        }
    }
    expect_eq(ui_list_selected(&list), 0);
    expect_eq(list.entries.len, 5U);
    expect_le(list.scroll.y.off, ui_scroll_max_y(&list.scroll));

    // sel_id == 0 deselects even if items exist.
    expect(ui_list_select(&list, 3));
    ui_list_rebuild(&list, 0, true) {
        strbuf_set_cstr(ui_list_add(&list, 3), "kept");
    }
    expect_eq(ui_list_selected(&list), 0);

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_drag_drop(void)
{
    ui_test_begin();

    struct ui_list list = ui_list(.draggable = true);
    list.w.r = make_rect(0, 0, 180, 140);
    strbuf_set_cstr(ui_list_add(&list, 10), "row-a");
    strbuf_set_cstr(ui_list_add(&list, 20), "row-b");
    strbuf_set_cstr(ui_list_add(&list, 30), "row-c");
    strbuf_set_cstr(ui_list_add_opts(&list, 40,
            (struct ui_list_add_opts) { .disabled = true }), "row-dis");
    ui_list_render(&list);
    render_clear();

    struct rect vp = ui_scroll_viewport(&list.scroll);
    unit x = vp.x + vp.w / 2;

    // 1. Plain click without drag still selects the row.
    ev_inject_mouse(make_pos(x, vp.y + list.row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0U);
    ev_inject_reset();
    ev_inject_mouse(make_pos(x, vp.y + list.row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_list_event(&list), 10U);
    expect(ui_list_clicked(&list));
    expect(!ui_list_dropped(&list, nullptr));
    ev_inject_reset();

    // 2. Drag row 2 (30) onto top half of row 0 (10) -> drop_before.
    ev_inject_mouse(make_pos(x, vp.y + 2 * list.row_h + list.row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0U);
    ev_inject_reset();
    ev_inject_mouse(make_pos(x, vp.y + 2), true);
    expect_eq(ui_list_event(&list), 0U);
    ui_list_render(&list);
    ui_test_check_render_flush(test_loc_here());
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_list_event(&list), 0U);
    struct ui_list_drop drop = {0};
    expect(ui_list_dropped(&list, &drop));
    expect_eq(drop.src_user, 30U);
    expect_eq(drop.dst_user, 10U);
    expect_eq(drop.pos, ui_list_drop_before);
    ev_inject_reset();

    // 3. Drag row 0 (10) onto bottom half of row 2 (30) -> drop_after.
    ev_inject_mouse(make_pos(x, vp.y + list.row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_list_event(&list);
    ev_inject_reset();
    ev_inject_mouse(make_pos(x, vp.y + 3 * list.row_h - 2), true);
    (void) ui_list_event(&list);
    ui_list_render(&list);
    ui_test_check_render_flush(test_loc_here());
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_list_event(&list);
    expect(ui_list_dropped(&list, &drop));
    expect_eq(drop.src_user, 10U);
    expect_eq(drop.dst_user, 30U);
    expect_eq(drop.pos, ui_list_drop_after);
    ev_inject_reset();

    // 4. Drag onto disabled row (40) produces no drop.
    ev_inject_mouse(make_pos(x, vp.y + list.row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_list_event(&list);
    ev_inject_reset();
    ev_inject_mouse(make_pos(x, vp.y + 3 * list.row_h + list.row_h / 2), true);
    (void) ui_list_event(&list);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_list_event(&list);
    expect(!ui_list_dropped(&list, nullptr));
    ev_inject_reset();

    // 5. Escape cancels active drag cleanly.
    ev_inject_mouse(make_pos(x, vp.y + list.row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_list_event(&list);
    ev_inject_reset();
    ev_inject_mouse(make_pos(x, vp.y + 2 * list.row_h + 2), true);
    (void) ui_list_event(&list);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    (void) ui_list_event(&list);
    ev_inject_reset();
    ev_inject_mouse(make_pos(x, vp.y + 2 * list.row_h + 2), true);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    (void) ui_list_event(&list);
    expect(!ui_list_dropped(&list, nullptr));
    ev_inject_reset();

    ui_list_free(&list);
    ui_test_end();
}

static void t_list_set_icon_marks_layout_dirty(void)
{
    ui_test_begin();

    struct ui_panel *p = ui_panel_alloc_menu(make_dim(220, 140));
    require_not_null(p);

    struct ui_list list = ui_list();
    strbuf_set_cstr(ui_list_add(&list, 1), "alpha");
    ui_layout_build(p) { ui_item(&list); }
    ui_panel_solve(p, make_rect(0, 0, 220, 140));
    expect(!p->layout.dirty);

    ui_list_set_icon(&list, 1, icon_check);
    expect(p->layout.dirty);

    ui_panel_solve(p, make_rect(0, 0, 220, 140));
    expect(!p->layout.dirty);
    ui_list_set_icon(&list, 1, icon_check);
    ui_list_set_icon(&list, 999, icon_star);
    expect(!p->layout.dirty);

    ui_list_set_icon_right(&list, 1, icon_star, true);
    expect(p->layout.dirty);

    ui_panel_solve(p, make_rect(0, 0, 220, 140));
    expect(!p->layout.dirty);
    ui_list_set_icon_right(&list, 1, icon_star, true);
    ui_list_set_icon_right(&list, 999, icon_eye, false);
    expect(!p->layout.dirty);

    ui_list_set_icon_right(&list, 1, icon_star, false);
    expect(p->layout.dirty);

    ui_panel_free(p);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case list_tests[] = {
    test_case(list_add_and_clear),
    test_case(list_select_and_deselect),
    test_case(list_event_click_and_activate),
    test_case(list_keyboard_nav),
    test_case(list_set_icon_preserves_scroll),
    test_case(list_narrow_hides_right_icon_hit),
    test_case(list_realloc_pool_and_free),
    test_case(list_rebuild_guard),
    test_case(list_drag_drop),
    test_case(list_set_icon_marks_layout_dirty),
    test_fuzz_case(list_fuzz),
};
