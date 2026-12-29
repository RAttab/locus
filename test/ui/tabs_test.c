/* tabs_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static enum ui_tabs_ev tabs_click(struct ui_tabs *tabs, struct pos p)
{
    ev_inject_mouse(p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) ui_tabs_event(tabs);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    enum ui_tabs_ev ev = ui_tabs_event(tabs);
    ev_inject_reset();
    return ev;
}

static void tabs_check_close(
        struct test_loc loc,
        struct ui_tabs *tabs,
        size_t idx,
        uint64_t exp_closed,
        size_t exp_len,
        uint64_t exp_selected)
{
    test_scope_push(loc, "idx=%zu exp_closed=%lu", idx, exp_closed);
    unit close_sz = ui_icon_sm;
    unit close_x = (tabs->list.v[idx].x + tabs->list.v[idx].w)
            - (tabs->s->pad.w + close_sz) + 2;
    expect_eq(tabs_click(tabs, make_pos(close_x, tabs->w.y + tabs->w.h / 2)), ui_tabs_ev_close);
    expect_eq(ui_tabs_closed(tabs), exp_closed);
    expect_eq(ui_tabs_closed(tabs), 0);
    expect_eq(tabs->list.len, exp_len);
    expect_eq(ui_tabs_selected(tabs), exp_selected);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_tabs_add_select_clear(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    expect(tabs.w.tabbable);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "one");
    strbuf_set_cstr(ui_tabs_add_s(&tabs, 2, ui_st.status.warn), "two");
    expect_eq(tabs.list.len, 2);

    ui_tabs_select(&tabs, 2);
    expect_eq(ui_tabs_selected(&tabs), 2);
    ui_tabs_deselect(&tabs);
    expect_eq(ui_tabs_selected(&tabs), 0);

    ui_tabs_clear(&tabs);
    expect_eq(tabs.list.len, 0);
    expect_eq(tabs.first, 0);

    ui_tabs_free(&tabs);
    expect_null(tabs.list.v);

    ui_test_end();
}

static void t_tabs_empty_click(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    tabs.w.r = make_rect(0, 0, 320, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    expect_eq(tabs_click(&tabs, make_pos(16, 8)), ui_tabs_ev_nil);
    expect_eq(tabs.first, 0);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_event_select_and_keys(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 10), "tabA");
    strbuf_set_cstr(ui_tabs_add(&tabs, 20), "tabB");
    strbuf_set_cstr(ui_tabs_add(&tabs, 30), "tabC");

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    struct pos body = make_pos(tabs.list.v[1].x + tabs.s->pad.w + 2, tabs.w.y + 8);
    expect_eq(tabs_click(&tabs, body), ui_tabs_ev_select);
    expect_eq(ui_tabs_selected(&tabs), 20);
    expect(rect_eq(ui_tabs_tab_rect(&tabs, 20),
            make_rect(tabs.list.v[1].x, tabs.w.y, tabs.list.v[1].w, tabs.w.h)));

    ui_focus_acquire(nullptr, &tabs.w);
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_select);
    expect_eq(ui_tabs_selected(&tabs), 30);

    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tabs_event(&tabs), ui_tabs_ev_select);
    expect_eq(ui_tabs_selected(&tabs), 20);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_event_close(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 10), "tabA");
    strbuf_set_cstr(ui_tabs_add(&tabs, 20), "tabB");
    strbuf_set_cstr(ui_tabs_add(&tabs, 30), "tabC");
    ui_tabs_select(&tabs, 20);

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    tabs_check_close(test_loc_here(), &tabs, 1, 20, 2, 30);

    ui_tabs_render(&tabs);
    render_clear();
    tabs_check_close(test_loc_here(), &tabs, 0, 10, 1, 30);

    ui_tabs_render(&tabs);
    render_clear();
    tabs_check_close(test_loc_here(), &tabs, 0, 30, 0, 0);

    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "one");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "two");
    ui_tabs_select(&tabs, 2);
    ui_tabs_render(&tabs);
    render_clear();
    tabs_check_close(test_loc_here(), &tabs, 1, 2, 1, 1);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_event_arrows(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs();
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    tabs.w.r = make_rect(0, 0, 180, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    expect_eq(tabs.first, 0);
    expect(!tabs.left.show);
    expect(tabs.right.show);

    expect_eq(tabs_click(&tabs, make_pos(tabs.right.x + 2, tabs.w.y + 8)), ui_tabs_ev_nil);
    expect_eq(tabs.first, 1);

    ui_tabs_render(&tabs);
    render_clear();
    expect(tabs.left.show);

    expect_eq(tabs_click(&tabs, make_pos(tabs.left.x + 2, tabs.w.y + 8)), ui_tabs_ev_nil);
    expect_eq(tabs.first, 0);
    expect(!tabs.left.show);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_select_scroll(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs();
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    tabs.w.r = make_rect(0, 0, 180, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect(tabs.list.v[3].hidden);

    ui_tabs_select(&tabs, 4);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 4);
    expect(!tabs.list.v[3].hidden);
    expect_gt(tabs.first, 0);

    ui_tabs_select(&tabs, 1);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 1);
    expect(!tabs.list.v[0].hidden);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_resize_reflow(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs();
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.w.w, 480);
    expect(!tabs.left.show);
    expect(!tabs.right.show);
    for (size_t i = 0; i < tabs.list.len; ++i)
        expect(!tabs.list.v[i].hidden);

    tabs.w.r = make_rect(0, 0, 180, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.w.w, 180);
    expect(tabs.right.show);
    expect_eq(tabs.right.x, 180 - tabs.right.w);
    expect(tabs.list.v[3].hidden);

    tabs.w.r = make_rect(0, 0, 8, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.w.w, 8);
    expect_le(tabs.left.w + tabs.right.w, 8);
    expect_ge(tabs.right.x, tabs.w.x);

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.w.w, 480);
    expect_eq(tabs.first, 0);
    expect(!tabs.left.show);
    expect(!tabs.right.show);
    for (size_t i = 0; i < tabs.list.len; ++i)
        expect(!tabs.list.v[i].hidden);

    unit old_x = tabs.list.v[0].x;
    tabs.w.r = make_rect(100, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(tabs.list.v[0].x, old_x + 100);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_proportional_widths(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "iiii");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "WWWW");

    tabs.w.r = make_rect(0, 0, 480, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    unit extra = ui_gap_md + ui_icon_sm + (tabs.s->pad.w * 2);
    unit narrow_w = locus_max(
            font_measure(tabs.s->font, str_lit("iiii")).w,
            font_measure(tabs.s->bold, str_lit("iiii")).w);
    unit wide_w = locus_max(
            font_measure(tabs.s->font, str_lit("WWWW")).w,
            font_measure(tabs.s->bold, str_lit("WWWW")).w);
    expect_eq(tabs.list.v[0].w, narrow_w + extra);
    expect_eq(tabs.list.v[1].w, wide_w + extra);
    expect_lt(tabs.list.v[0].w, tabs.list.v[1].w);

    tabs_check_close(test_loc_here(), &tabs, 1, 2, 1, 0);

    ui_tabs_free(&tabs);
    ui_test_end();
}

static void t_tabs_pool_reuse_and_realloc(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs(.closable = true);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "beta_old");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "delta");

    tabs.w.r = make_rect(0, 0, 640, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    const char *closed_buf = tabs.list.v[1].str.str;
    tabs_check_close(test_loc_here(), &tabs, 1, 2, 3U, 0);

    struct strbuf *reused = ui_tabs_add(&tabs, 5);
    expect_eq(reused->str, closed_buf);
    expect_eq(reused->len, 0U);
    expect_str_eq(strbuf_cstr(reused), "");
    strbuf_set_cstr(reused, "epsilon");

    for (size_t id = 6; id <= 12; ++id)
        strbuf_setf(ui_tabs_add(&tabs, id), "tab_%zu", id);

    expect_eq(tabs.list.len, 11U);
    expect_eq(tabs.list.cap, 16U);
    expect_eq(tabs.list.v[0].user, 1U);
    expect_str_eq(strbuf_cstr(&tabs.list.v[0].str), "alpha");
    expect_eq(tabs.list.v[3].user, 5U);
    expect_str_eq(strbuf_cstr(&tabs.list.v[3].str), "epsilon");
    expect_eq(tabs.list.v[10].user, 12U);
    expect_str_eq(strbuf_cstr(&tabs.list.v[10].str), "tab_12");

    tabs.w.r = make_rect(0, 0, 1280, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    tabs_check_close(test_loc_here(), &tabs, 1, 3, 10U, 0);

    ui_tabs_free(&tabs);
    expect_null(tabs.list.v);
    expect_eq(tabs.list.len, 0U);
    expect_eq(tabs.list.cap, 0U);

    ui_test_end();
}

static void t_tabs_select_invalid_under_overflow(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs();
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "tab_alpha");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "tab_beta");
    strbuf_set_cstr(ui_tabs_add(&tabs, 3), "tab_gamma");
    strbuf_set_cstr(ui_tabs_add(&tabs, 4), "tab_delta");

    tabs.w.r = make_rect(0, 0, 180, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();

    ui_tabs_select(&tabs, 2);
    ui_tabs_select(&tabs, 0);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 0U);
    expect(!tabs.select.update);

    ui_tabs_select(&tabs, 9999);
    ui_tabs_render(&tabs);
    render_clear();
    expect_eq(ui_tabs_selected(&tabs), 9999U);
    expect(!tabs.select.update);

    ui_tabs_free(&tabs);
    ui_test_end();
}


static void t_tabs_narrow_first_visible(void)
{
    ui_test_begin();

    struct ui_tabs tabs = ui_tabs();
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "VeryLongFirstTabName");
    strbuf_set_cstr(ui_tabs_add(&tabs, 2), "SecondTab");

    // Narrow container (< first tab's intrinsic width) keeps first tab visible & clipped.
    tabs.w.r = make_rect(0, 0, 64, tabs.s->height);
    ui_tabs_render(&tabs);
    render_clear();
    expect(!tabs.list.v[0].hidden);
    expect_gt(tabs.list.v[0].w, 0);
    expect_le(tabs.list.v[0].w, 64 - tabs.right.w);
    expect(tabs.right.show);
    expect(tabs.list.v[1].hidden);

    // Single tab wider than container stays visible across full width without right arrow.
    ui_tabs_clear(&tabs);
    strbuf_set_cstr(ui_tabs_add(&tabs, 1), "VeryLongSingleTabName");
    ui_tabs_render(&tabs);
    render_clear();
    expect(!tabs.list.v[0].hidden);
    expect_eq(tabs.list.v[0].w, 64);
    expect(!tabs.right.show);

    ui_tabs_free(&tabs);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

constexpr size_t tabs_fuzz_cap = 24;

struct tabs_fuzz_entry
{
    uint64_t id;
    char text[40];
};

struct tabs_fuzz_state
{
    struct ui_panel *panel;
    struct ui_tabs tabs;
    uint64_t next_id;
    struct tabs_fuzz_entry shadow[tabs_fuzz_cap];
    size_t shadow_len;
    bool allow_invalid_sel;
};

static bool tabs_fuzz_exists(const struct tabs_fuzz_state *s, uint64_t id)
{
    for (size_t i = 0; i < s->shadow_len; ++i) {
        if (s->shadow[i].id == id) return true;
    }
    return false;
}

static void tabs_fuzz_check_invariants(
        struct test_loc loc, const struct tabs_fuzz_state *s)
{
    const struct ui_tabs *tabs = &s->tabs;
    test_scope_push(loc, "len=%zu first=%zu w=%ld sel=%lu",
                    tabs->list.len, tabs->first, tabs->w.w, tabs->select.user);

    ui_test_check_globals(loc);

    if (!tabs->close.show)
        expect_eq(tabs->close.user, 0U);
    if (tabs->select.user && !s->allow_invalid_sel)
        expect(tabs_fuzz_exists(s, tabs->select.user));

    expect_eq(tabs->list.len, s->shadow_len);
    size_t n = locus_min(tabs->list.len, s->shadow_len);
    for (size_t i = 0; i < n; ++i) {
        expect_eq(tabs->list.v[i].user, s->shadow[i].id);
        expect_str_eq(strbuf_cstr(&tabs->list.v[i].str), s->shadow[i].text);
    }

    if (tabs->list.len == 0) {
        expect_eq(tabs->first, 0U);
        expect(!tabs->left.show);
        expect(!tabs->right.show);
    }
    else {
        expect_lt(tabs->first, tabs->list.len);
        if (!tabs->update && tabs->w.w > 0 && ui_widget_is_visible(tabs)) {
            expect_le(tabs->left.w + tabs->right.w, tabs->w.w);
            if (tabs->left.show) {
                expect_gt(tabs->first, 0U);
                expect_ge(tabs->left.x, tabs->w.x);
            }
            if (tabs->right.show) {
                expect_ge(tabs->right.x, tabs->w.x);
                expect_le(tabs->right.x + tabs->right.w, tabs->w.x + tabs->w.w);
            }
            size_t vis = 0;
            unit prev_end = tabs->left.show ? (tabs->left.x + tabs->left.w) : tabs->w.x;
            for (size_t i = 0; i < tabs->list.len; ++i) {
                const struct ui_tab *t = &tabs->list.v[i];
                expect_ne(t->user, 0U);
                if (i < tabs->first) expect(t->hidden);
                if (!t->hidden) {
                    vis++;
                    expect_ge(t->w, 0);
                    expect_ge(t->x, prev_end);
                    expect_le(t->x + t->w, tabs->w.x + tabs->w.w);
                    prev_end = t->x + t->w;
                }
            }
            if (tabs->right.show) expect_le(prev_end, tabs->right.x);
            if (tabs->w.w > tabs->left.w + tabs->right.w)
                expect_gt(vis, 0U);
        }
    }

    test_scope_pop();
}

static void tabs_fuzz_shadow_remove(
        struct tabs_fuzz_state *s, uint64_t closed_id, uint64_t prev_sel)
{
    size_t idx = SIZE_MAX;
    for (size_t i = 0; i < s->shadow_len; ++i) {
        if (s->shadow[i].id == closed_id) {
            idx = i;
            break;
        }
    }
    expect_ne(idx, SIZE_MAX);
    if (idx == SIZE_MAX) return;

    memmove(&s->shadow[idx], &s->shadow[idx + 1],
            (s->shadow_len - (idx + 1)) * sizeof(s->shadow[0]));
    s->shadow_len--;

    if (prev_sel == closed_id) {
        uint64_t exp_sel = 0;
        if (idx < s->shadow_len) exp_sel = s->shadow[idx].id;
        else if (idx > 0) exp_sel = s->shadow[idx - 1].id;
        expect_eq(ui_tabs_selected(&s->tabs), exp_sel);
    }
}

static void tabs_fuzz_add_one(struct test_fuzz *fz, struct tabs_fuzz_state *s)
{
    if (s->tabs.list.len >= tabs_fuzz_cap) return;

    uint64_t id = ++s->next_id;
    struct strbuf *sb = test_fuzz_chance(fz, 1, 3)
        ? ui_tabs_add_s(&s->tabs, id, ui_st.status.warn)
        : ui_tabs_add(&s->tabs, id);

    char name[40] = {0};
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: { break; }
    case 1: { test_fuzz_ascii(fz, name, 12); break; }
    case 2: { test_fuzz_ascii(fz, name, sizeof(name)); break; }
    default: { test_fuzz_utf8(fz, name, 24, false); break; }
    }
    strbuf_set_cstr(sb, name);

    struct tabs_fuzz_entry *e = &s->shadow[s->shadow_len++];
    e->id = id;
    memcpy(e->text, name, sizeof(e->text));
}

static void tabs_fuzz_op_add(struct test_fuzz *fz, struct tabs_fuzz_state *s)
{
    size_t n = test_fuzz_range(fz, 1, 3);
    for (size_t i = 0; i < n; ++i)
        tabs_fuzz_add_one(fz, s);
}

static void tabs_fuzz_op_render(struct test_fuzz *fz, struct tabs_fuzz_state *s)
{
    ui_tabs_render(&s->tabs);
    ui_test_check_render_flush(test_loc_here());

    // Render idempotency: back-to-back render without state changes keeps identical layout.
    if (test_fuzz_chance(fz, 1, 3)) {
        size_t first0 = s->tabs.first;
        bool lshow0 = s->tabs.left.show;
        bool rshow0 = s->tabs.right.show;
        struct { bool hidden; unit x, w; } snap[tabs_fuzz_cap] = {0};
        size_t n = locus_min(s->tabs.list.len, tabs_fuzz_cap);
        for (size_t i = 0; i < n; ++i) {
            snap[i].hidden = s->tabs.list.v[i].hidden;
            snap[i].x = s->tabs.list.v[i].x;
            snap[i].w = s->tabs.list.v[i].w;
        }

        ui_tabs_render(&s->tabs);
        ui_test_check_render_flush(test_loc_here());

        expect_eq(s->tabs.first, first0);
        expect_eq(s->tabs.left.show, lshow0);
        expect_eq(s->tabs.right.show, rshow0);
        for (size_t i = 0; i < n; ++i) {
            expect_eq(s->tabs.list.v[i].hidden, snap[i].hidden);
            expect_eq(s->tabs.list.v[i].x, snap[i].x);
            expect_eq(s->tabs.list.v[i].w, snap[i].w);
        }
        ui_test_check_measure(test_loc_here(), &s->tabs.w);
    }

    if (s->tabs.list.len) {
        size_t i = test_fuzz_index(fz, s->tabs.list.len);
        const struct ui_tab *t = &s->tabs.list.v[i];
        struct rect r = ui_tabs_tab_rect(&s->tabs, t->user);
        if (!ui_widget_is_visible(&s->tabs) || t->hidden)
            expect(rect_is_nil(r));
        else
            expect(rect_eq(r, make_rect(t->x, s->tabs.w.y, t->w, s->tabs.w.h)));
    }
}

static struct pos tabs_fuzz_pick_click_pos(
        struct test_fuzz *fz, const struct ui_tabs *tabs)
{
    struct pos p = make_pos(
            tabs->w.x + (unit) test_fuzz_irange(fz, -10, locus_max(tabs->w.w + 10, (unit) 16)),
            tabs->w.y + (unit) test_fuzz_irange(fz, -4, locus_max(tabs->w.h + 4, (unit) 8)));

    switch (test_fuzz_range(fz, 0, 4))
    {
    case 0: {
        if (tabs->list.len && !tabs->update) {
            size_t idx = test_fuzz_index(fz, tabs->list.len);
            const struct ui_tab *t = &tabs->list.v[idx];
            if (!t->hidden && t->w > 0)
                p = make_pos(t->x + locus_min(tabs->s->pad.w + 2, t->w / 2),
                             tabs->w.y + tabs->w.h / 2);
        }
        break;
    }
    case 1: {
        if (tabs->close.show && tabs->list.len && !tabs->update) {
            size_t idx = test_fuzz_index(fz, tabs->list.len);
            const struct ui_tab *t = &tabs->list.v[idx];
            if (!t->hidden && t->w > 0) {
                unit sz = ui_icon_sm;
                p = make_pos((t->x + t->w) - (tabs->s->pad.w + sz) + 2,
                             tabs->w.y + tabs->w.h / 2);
            }
        }
        break;
    }
    case 2: {
        if (tabs->left.show && tabs->left.w > 0)
            p = make_pos(tabs->left.x + tabs->left.w / 2, tabs->w.y + tabs->w.h / 2);
        break;
    }
    case 3: {
        if (tabs->right.show && tabs->right.w > 0)
            p = make_pos(tabs->right.x + tabs->right.w / 2, tabs->w.y + tabs->w.h / 2);
        break;
    }
    default: { break; }
    }
    return p;
}

static void tabs_fuzz_op_click(struct test_fuzz *fz, struct tabs_fuzz_state *s)
{
    struct ui_tabs *tabs = &s->tabs;
    struct pos p = tabs_fuzz_pick_click_pos(fz, tabs);

    uint64_t prev_sel = ui_tabs_selected(tabs);
    bool was_active = ui_widget_active(&tabs->w);
    uint8_t btn = test_fuzz_chance(fz, 5, 6) ? ev_button_left : ev_button_right;

    // Occasionally burst two clicks into one frame before calling ui_tabs_event.
    if (was_active && btn == ev_button_left && test_fuzz_chance(fz, 1, 5)) {
        ev_inject_mouse(p, true);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        enum ui_tabs_ev ev = ui_tabs_event(tabs);
        ev_inject_reset();
        if (!tabs->close.show) expect_ne(ev, ui_tabs_ev_close);
        uint64_t closed_id = ui_tabs_closed(tabs);
        if (closed_id) {
            expect(tabs->close.show);
            if (prev_sel == closed_id) s->allow_invalid_sel = false;
            tabs_fuzz_shadow_remove(s, closed_id, prev_sel);
            expect_eq(ui_tabs_closed(tabs), 0U);
        }
        else if (ev == ui_tabs_ev_select) {
            s->allow_invalid_sel = false;
            expect_ne(ui_tabs_selected(tabs), 0U);
        }
        return;
    }

    ev_inject_mouse(p, true);
    ev_inject_button(btn, ev_state_down, ev_mods_nil);
    enum ui_tabs_ev ev1 = ui_tabs_event(tabs);
    if (!was_active) {
        expect_eq(ev1, ui_tabs_ev_nil);
        expect_not_null(ev_next_button(nullptr));
        expect_eq(ui_tabs_selected(tabs), prev_sel);
        ev_inject_reset();
        return;
    }
    ev_inject_button(btn, ev_state_up, ev_mods_nil);
    enum ui_tabs_ev ev2 = ui_tabs_event(tabs);
    ev_inject_reset();

    if (!tabs->close.show) {
        expect_ne(ev1, ui_tabs_ev_close);
        expect_ne(ev2, ui_tabs_ev_close);
    }
    if (ev1 == ui_tabs_ev_close || ev2 == ui_tabs_ev_close) {
        uint64_t closed_id = ui_tabs_closed(tabs);
        expect_ne(closed_id, 0U);
        expect_eq(ui_tabs_closed(tabs), 0U);
        if (prev_sel == closed_id) s->allow_invalid_sel = false;
        tabs_fuzz_shadow_remove(s, closed_id, prev_sel);
    }
    if (ev1 == ui_tabs_ev_select || ev2 == ui_tabs_ev_select) {
        s->allow_invalid_sel = false;
        expect_ne(ui_tabs_selected(tabs), 0U);
    }
}

static void tabs_fuzz_op_key(struct test_fuzz *fz, struct tabs_fuzz_state *s)
{
    static constexpr uint16_t keys[] = {
        ev_key_left, ev_key_right, ev_key_home, ev_key_end, ev_key_return, ev_key_escape,
    };

    if (test_fuzz_chance(fz, 2, 3))
        ui_focus_acquire(s->panel, &s->tabs.w);

    bool was_active = ui_widget_active(&s->tabs.w);
    uint64_t prev_sel = ui_tabs_selected(&s->tabs);
    uint16_t key = keys[test_fuzz_index(fz, array_len(keys))];
    enum ev_state st = test_fuzz_chance(fz, 4, 5) ? ev_state_down : ev_state_repeat;
    enum ev_mods mods = test_fuzz_chance(fz, 1, 5) ? ev_mods_shift : ev_mods_nil;
    ev_inject_key(key, st, mods);
    enum ui_tabs_ev ev = ui_tabs_event(&s->tabs);
    if (!was_active) {
        expect_eq(ev, ui_tabs_ev_nil);
        expect_not_null(ev_next_key(nullptr));
        expect_eq(ui_tabs_selected(&s->tabs), prev_sel);
    }
    ev_inject_reset();

    if (ev == ui_tabs_ev_select) {
        s->allow_invalid_sel = false;
        expect_ne(ui_tabs_selected(&s->tabs), 0U);
    }
}

static void tabs_fuzz_op_select(struct test_fuzz *fz, struct tabs_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: {
        if (s->tabs.list.len) {
            size_t idx = test_fuzz_index(fz, s->tabs.list.len);
            ui_tabs_select(&s->tabs, s->tabs.list.v[idx].user);
            s->allow_invalid_sel = false;
        }
        break;
    }
    case 1: { ui_tabs_deselect(&s->tabs); s->allow_invalid_sel = false; break; }
    case 2: { ui_tabs_select(&s->tabs, 0); s->allow_invalid_sel = false; break; }
    default: { ui_tabs_select(&s->tabs, 999999); s->allow_invalid_sel = true; break; }
    }
}

static void tabs_fuzz_op_resize(struct test_fuzz *fz, struct tabs_fuzz_state *s)
{
    static constexpr unit edge_widths[] = { 0, 1, 4, 8, 24, 48, 64, 120, 180, 320, 640 };
    unit w = test_fuzz_bool(fz)
        ? edge_widths[test_fuzz_index(fz, array_len(edge_widths))]
        : (unit) test_fuzz_range(fz, 0, 720);
    unit x = (unit) test_fuzz_irange(fz, 0, 200);
    unit y = (unit) test_fuzz_irange(fz, 0, 100);
    s->tabs.w.r = make_rect(x, y, w, s->tabs.s->height);
    s->tabs.update = true;
}

static void tabs_fuzz_op_flags(struct test_fuzz *fz, struct tabs_fuzz_state *s)
{
    switch (test_fuzz_range(fz, 0, 5))
    {
    case 0: {
        ui_tabs_clear(&s->tabs);
        ui_tabs_deselect(&s->tabs);
        s->shadow_len = 0;
        s->allow_invalid_sel = false;
        break;
    }
    case 1: { ui_widget_hide(&s->tabs.w); break; }
    case 2: { ui_widget_show(&s->tabs.w); break; }
    case 3: { ui_widget_disable(&s->tabs.w); break; }
    case 4: { ui_widget_enable(&s->tabs.w); break; }
    default: { ui_focus_reset(); break; }
    }
}

static void t_tabs_fuzz(void)
{
    static const test_fuzz_op_t(struct tabs_fuzz_state) ops[] = {
        { 4, "add",    tabs_fuzz_op_add },
        { 5, "render", tabs_fuzz_op_render },
        { 5, "click",  tabs_fuzz_op_click },
        { 3, "key",    tabs_fuzz_op_key },
        { 3, "select", tabs_fuzz_op_select },
        { 3, "resize", tabs_fuzz_op_resize },
        { 2, "flags",  tabs_fuzz_op_flags },
    };

    ui_test_begin();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_focus_reset();

        struct tabs_fuzz_state s = {
            .panel = ui_panel_alloc_menu(make_dim(120, 60)),
            .tabs = ui_tabs(.closable = test_fuzz_bool(&fz)),
        };
        require_not_null(s.panel);
        ui_layout_build(s.panel) {
            ui_item(&s.tabs, .w = ui_grow(1));
        }
        tabs_fuzz_op_resize(&fz, &s);
        size_t init_n = test_fuzz_range(&fz, 0, 6);
        for (size_t i = 0; i < init_n; ++i)
            tabs_fuzz_add_one(&fz, &s);
        tabs_fuzz_op_render(&fz, &s);
        tabs_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 48, tabs_fuzz_check_invariants);

        ui_panel_free(s.panel);
        ev_inject_reset();
        ui_test_check_teardown(test_loc_here());
    }

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tabs_tests[] = {
    test_case(tabs_add_select_clear),
    test_case(tabs_empty_click),
    test_case(tabs_event_select_and_keys),
    test_case(tabs_event_close),
    test_case(tabs_event_arrows),
    test_case(tabs_select_scroll),
    test_case(tabs_resize_reflow),
    test_case(tabs_proportional_widths),
    test_case(tabs_pool_reuse_and_realloc),
    test_case(tabs_select_invalid_under_overflow),
    test_case(tabs_narrow_first_visible),
    test_fuzz_case(tabs_fuzz),
};
