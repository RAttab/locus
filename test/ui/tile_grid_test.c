/* tile_grid_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// test provider
// -----------------------------------------------------------------------------

struct tile_grid_test_ctx
{
    size_t count;
    size_t tile_at_calls;
    size_t min_idx;
    size_t max_idx;
    bool use_checker;
    bool use_tex;
    bool use_badges;
    bool use_tag;
    bool use_picked;
    uint32_t tex_id;
    uint32_t src_w, src_h;
};

static uint64_t tile_grid_test_id(size_t index)
{
    return (uint64_t) (index + 1) * 100ULL;
}

static bool tile_grid_test_tile_at(void *ctx, size_t index, struct ui_tile *out)
{
    struct tile_grid_test_ctx *c = ctx;
    if (index >= c->count) return false;

    c->tile_at_calls++;
    if (index < c->min_idx) c->min_idx = index;
    if (index > c->max_idx) c->max_idx = index;

    static char labels[8][32];
    char *lbl = labels[index % array_len(labels)];
    snprintf(lbl, 32, "tile_%zu", index);

    *out = (struct ui_tile) {
        .id = tile_grid_test_id(index),
        .label = make_str_cstr(lbl),
        .tag = (c->use_tag && index == 0) ? str_lit("Current") : str_nil(),
        .tex = c->use_tex ? c->tex_id : 0,
        .uv = uv_nil(),
        .src_w = c->src_w,
        .src_h = c->src_h,
        .checker = c->use_checker,
        .picked = c->use_picked && index == 1,
        .placeholder = icon_assets,
    };

    if (c->use_badges) {
        out->badges[0] = (struct ui_tile_badge) {
            icon_star, icon_style_filled, ui_st.primary.bg,
        };
        out->badges[1] = (struct ui_tile_badge) {
            icon_palette, icon_style_outline, rgba_nil(),
        };
    }

    return true;
}

static size_t tile_grid_test_index_of(void *ctx, uint64_t id)
{
    struct tile_grid_test_ctx *c = ctx;
    if (!id || id % 100ULL != 0) return SIZE_MAX;
    size_t idx = (size_t) (id / 100ULL - 1);
    return idx < c->count ? idx : SIZE_MAX;
}

static const struct ui_tile_grid_ops tile_grid_test_ops = {
    .tile_at = tile_grid_test_tile_at,
    .index_of = tile_grid_test_index_of,
};

static const struct ui_tile_grid_ops tile_grid_test_ops_no_idx = {
    .tile_at = tile_grid_test_tile_at,
};

static void tile_grid_test_reset_stats(struct tile_grid_test_ctx *c)
{
    c->tile_at_calls = 0;
    c->min_idx = SIZE_MAX;
    c->max_idx = 0;
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_tile_grid_virtualization(void)
{
    ui_test_begin();

    struct tile_grid_test_ctx ctx = { .count = 50000 };
    struct ui_tile_grid grid = ui_tile_grid(
            .ops = &tile_grid_test_ops,
            .ctx = &ctx,
            .tile_size = 80,
            .show_labels = true);
    ui_tile_grid_set_count(&grid, ctx.count);
    grid.w.r = make_rect(0, 0, 300, 260);

    tile_grid_test_reset_stats(&ctx);
    ui_tile_grid_render(&grid);
    ui_test_check_render_flush(test_loc_here());

    expect_gt(ctx.tile_at_calls, 0U);
    expect_lt(ctx.tile_at_calls, 100U);
    expect_eq(ctx.min_idx, 0U);
    expect_lt(ctx.max_idx, 100U);

    // Selecting near the end must use index_of in O(1) without calling tile_at.
    tile_grid_test_reset_stats(&ctx);
    expect(ui_tile_grid_select(&grid, tile_grid_test_id(49000)));
    expect_eq(ctx.tile_at_calls, 0U);
    expect_gt(grid.scroll.y.off, 0);

    ui_tile_grid_render(&grid);
    ui_test_check_render_flush(test_loc_here());
    expect_gt(ctx.tile_at_calls, 0U);
    expect_lt(ctx.tile_at_calls, 100U);
    expect_ge(ctx.min_idx, 48000U);

    ui_tile_grid_free(&grid);
    ui_tile_grid_free(&grid);
    ui_test_check_teardown(test_loc_here());
    ui_test_end();
}

static void t_tile_grid_layout_select_scroll(void)
{
    ui_test_begin();

    struct tile_grid_test_ctx ctx = { .count = 20 };
    struct ui_tile_grid grid = ui_tile_grid(
            .ops = &tile_grid_test_ops,
            .ctx = &ctx,
            .tile_size = 64,
            .show_labels = true);
    expect(grid.w.tabbable);
    expect(grid.w.nav_keys);
    expect_lt(grid.load_progress, 0.0f);

    ui_tile_grid_set_count(&grid, ctx.count);

    // Wide enough for 3 tiles of 64 + gaps + pad + scrollbar -> cols == 3.
    unit pad = grid.s->pad.w * 2;
    unit track = ui_scroll_track_w(&grid.scroll);
    unit w3_no_sb = 3 * 64 + 2 * grid.s->gap + pad;
    unit w3 = w3_no_sb + track;

    // Reserve scrollbar track even when content does not overflow so popping up
    // the scrollbar never drops a column.
    ctx.count = 2;
    ui_tile_grid_set_count(&grid, ctx.count);
    grid.w.r = make_rect(10, 20, w3_no_sb, 180);
    ui_tile_grid_render(&grid);
    ui_test_check_render_flush(test_loc_here());
    expect(!grid.scroll.y.show);
    expect_eq(grid.cols, 2U);

    ctx.count = 20;
    ui_tile_grid_set_count(&grid, ctx.count);
    ui_tile_grid_render(&grid);
    ui_test_check_render_flush(test_loc_here());
    expect(grid.scroll.y.show);
    expect_eq(grid.cols, 2U);

    // Scrolling to the bottom at the boundary width must stick across event/render
    // (regression: two-pass sync_scroll previously clamped scroll.y.off to the
    // wider-column content_h before expanding content_h for the narrower viewport).
    unit max_y = ui_scroll_max_y(&grid.scroll);
    expect_gt(max_y, 0);
    ui_scroll_to(&grid.scroll, 0, max_y);
    (void) ui_tile_grid_event(&grid);
    ui_tile_grid_render(&grid);
    ui_test_check_render_flush(test_loc_here());
    expect_eq(grid.scroll.y.off, max_y);
    expect(!rect_is_nil(ui_tile_grid_tile_rect(&grid, ctx.count - 1)));

    grid.w.r = make_rect(10, 20, w3, 180);
    ui_tile_grid_render(&grid);
    ui_test_check_render_flush(test_loc_here());
    expect_eq(grid.cols, 3U);

    struct dim measured = grid.w.ops->measure(&grid.w, dim_nil());
    expect_eq(measured.w, 64 + pad + track);

    // Narrow width clamps to 1 column.
    grid.w.r = make_rect(10, 20, 50, 180);
    ui_tile_grid_render(&grid);
    ui_test_check_render_flush(test_loc_here());
    expect_eq(grid.cols, 1U);

    // Restore 3-col layout and test select + tile_rect + scroll-into-view.
    grid.w.r = make_rect(10, 20, w3, 180);
    ui_tile_grid_render(&grid);
    render_clear();

    expect(ui_tile_grid_select(&grid, tile_grid_test_id(15)));
    expect_eq(ui_tile_grid_selected(&grid), tile_grid_test_id(15));
    expect_gt(grid.scroll.y.off, 0);

    struct rect r15 = ui_tile_grid_tile_rect(&grid, 15);
    expect(!rect_is_nil(r15));
    expect(rect_is_nil(ui_tile_grid_tile_rect(&grid, 0)));
    expect(rect_is_nil(ui_tile_grid_tile_rect(&grid, 20)));

    expect(!ui_tile_grid_select(&grid, 999999));
    expect_eq(ui_tile_grid_selected(&grid), 0U);

    ui_tile_grid_select(&grid, tile_grid_test_id(0));
    expect_eq(grid.scroll.y.off, 0);
    ui_tile_grid_deselect(&grid);
    expect_eq(ui_tile_grid_selected(&grid), 0U);

    // Tile size change updates cols.
    ui_tile_grid_set_tile_size(&grid, 120);
    ui_tile_grid_render(&grid);
    render_clear();
    expect_lt(grid.cols, 3U);

    // Strip mode: always 1 full-width column, height = max(tile_size / 2, 32) + label_h.
    ui_tile_grid_set_tile_size(&grid, 64);
    grid.w.r = make_rect(10, 20, w3, 180);
    ui_tile_grid_render(&grid);
    render_clear();
    expect_eq(grid.cols, 3U);
    struct rect sq0 = ui_tile_grid_tile_rect(&grid, 0);
    expect_eq(sq0.w, 64);
    expect_eq(sq0.h, 64 + ui_st.tile_grid.base.label.h);

    ui_tile_grid_set_wide(&grid, true);
    ui_tile_grid_render(&grid);
    render_clear();
    expect_eq(grid.cols, 1U);
    unit avail3 = w3 - ui_st.tile_grid.base.pad.w * 2 - ui_scroll_track_w(&grid.scroll);
    struct rect strip0 = ui_tile_grid_tile_rect(&grid, 0);
    struct rect strip1 = ui_tile_grid_tile_rect(&grid, 1);
    expect_eq(strip0.w, avail3);
    expect_eq(strip0.h, 32 + ui_st.tile_grid.base.label.h); // 64 / 2 = 32
    expect_eq(strip1.x, strip0.x);
    expect_eq(strip1.y, strip0.y + strip0.h + ui_st.tile_grid.base.gap);

    // Larger tile_size scales strip height (88 / 2 = 44); smaller clamps to 32 px floor.
    ui_tile_grid_set_tile_size(&grid, 88);
    ui_tile_grid_render(&grid);
    render_clear();
    expect_eq(ui_tile_grid_tile_rect(&grid, 0).h, 44 + ui_st.tile_grid.base.label.h);

    ui_tile_grid_set_tile_size(&grid, 48);
    ui_tile_grid_render(&grid);
    render_clear();
    expect_eq(ui_tile_grid_tile_rect(&grid, 0).h, 32 + ui_st.tile_grid.base.label.h);

    // Wider viewport still stays 1 full-width column.
    unit w4 = 4 * 64 + 3 * ui_st.tile_grid.base.gap + ui_st.tile_grid.base.pad.w * 2 + ui_scroll_track_w(&grid.scroll);
    grid.w.r = make_rect(10, 20, w4, 180);
    ui_tile_grid_render(&grid);
    render_clear();
    expect_eq(grid.cols, 1U);
    unit avail4 = w4 - ui_st.tile_grid.base.pad.w * 2 - ui_scroll_track_w(&grid.scroll);
    expect_eq(ui_tile_grid_tile_rect(&grid, 0).w, avail4);

    // Narrow viewport stays clamped cleanly to available width.
    grid.w.r = make_rect(10, 20, 110, 180);
    ui_tile_grid_render(&grid);
    render_clear();
    expect_eq(grid.cols, 1U);
    struct rect clamped = ui_tile_grid_tile_rect(&grid, 0);
    expect_le(clamped.w, 110);
    expect_gt(clamped.w, 64);

    ui_tile_grid_set_tile_size(&grid, 64);
    ui_tile_grid_set_wide(&grid, false);
    grid.w.r = make_rect(10, 20, w3, 180);
    ui_tile_grid_render(&grid);
    render_clear();

    // Optional index_of == nullptr fallback still selects accurately.
    grid.ops = &tile_grid_test_ops_no_idx;
    expect(ui_tile_grid_select(&grid, tile_grid_test_id(7)));
    expect_eq(ui_tile_grid_selected(&grid), tile_grid_test_id(7));

    ui_tile_grid_free(&grid);
    ui_test_check_teardown(test_loc_here());
    ui_test_end();
}

static void t_tile_grid_mouse_and_context(void)
{
    ui_test_begin();

    struct tile_grid_test_ctx ctx = { .count = 9 };
    struct ui_tile_grid grid = ui_tile_grid(
            .ops = &tile_grid_test_ops,
            .ctx = &ctx,
            .tile_size = 64,
            .show_labels = true);
    ui_tile_grid_set_count(&grid, ctx.count);
    grid.w.r = make_rect(0, 0, 260, 260);
    ui_tile_grid_render(&grid);
    render_clear();
    expect_ge(grid.cols, 3U);

    struct rect r0 = ui_tile_grid_tile_rect(&grid, 0);
    struct rect r1 = ui_tile_grid_tile_rect(&grid, 1);
    struct rect r4 = ui_tile_grid_tile_rect(&grid, 4);
    expect(!rect_is_nil(r0));
    expect(!rect_is_nil(r1));
    expect(!rect_is_nil(r4));

    // Hover over tile 1 populates hovered + hovered_rect.
    struct rect hr = rect_nil();
    ev_inject_mouse(ui_test_rect_mid(r1), true);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect_eq(ui_tile_grid_hovered(&grid, &hr), tile_grid_test_id(1));
    expect(rect_eq(hr, r1));

    // Hover inside gap between tile 0 and tile 1 clears hover.
    ev_inject_mouse(make_pos(r0.x + r0.w + 1, r0.y + 10), true);
    (void) ui_tile_grid_event(&grid);
    expect_eq(ui_tile_grid_hovered(&grid, &hr), 0U);
    expect(rect_is_nil(hr));

    // Left click selects tile 1.
    ev_inject_mouse(ui_test_rect_mid(r1), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(1));
    expect_eq(ui_tile_grid_selected(&grid), tile_grid_test_id(1));
    expect(ui_tile_grid_clicked(&grid));
    expect(!ui_tile_grid_activated(&grid));

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect(!ui_tile_grid_clicked(&grid));

    // Double-click activates tile 1, cleared on next event frame.
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(1));
    expect(ui_tile_grid_clicked(&grid));
    expect(ui_tile_grid_activated(&grid));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect(!ui_tile_grid_clicked(&grid));
    expect(!ui_tile_grid_activated(&grid));

    // Right-click press+release on tile 4 selects and sets single-frame context_id.
    ev_inject_mouse(ui_test_rect_mid(r4), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect(!ui_tile_grid_clicked(&grid));
    expect_eq(ui_tile_grid_context_id(&grid), 0U);
    expect(ui_capture_is(&grid.w));

    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(4));
    expect_eq(ui_tile_grid_selected(&grid), tile_grid_test_id(4));
    expect(!ui_tile_grid_clicked(&grid));
    expect_eq(ui_tile_grid_context_id(&grid), tile_grid_test_id(4));
    expect(!ui_capture_any());

    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect_eq(ui_tile_grid_context_id(&grid), 0U);

    // Right-click press on tile 0, release on tile 1 must cancel without context_id.
    ev_inject_mouse(ui_test_rect_mid(r0), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    ev_inject_mouse(ui_test_rect_mid(r1), true);
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect_eq(ui_tile_grid_context_id(&grid), 0U);
    expect_eq(ui_tile_grid_selected(&grid), tile_grid_test_id(4));
    expect(!ui_capture_any());

    // Right-click press on tile 0, release outside grid cancels and releases capture.
    ev_inject_mouse(ui_test_rect_mid(r0), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect(ui_capture_is(&grid.w));
    ev_inject_mouse(make_pos(500, 500), true);
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect_eq(ui_tile_grid_context_id(&grid), 0U);
    expect(!ui_capture_any());

    // Disabled grid ignores mouse events and clears hover.
    ev_inject_mouse(ui_test_rect_mid(r1), true);
    (void) ui_tile_grid_event(&grid);
    expect_eq(ui_tile_grid_hovered(&grid, nullptr), tile_grid_test_id(1));
    ui_widget_disable(&grid.w);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect_eq(ui_tile_grid_hovered(&grid, nullptr), 0U);
    expect_not_null(ev_next_button(nullptr));
    ev_inject_reset();
    ui_widget_enable(&grid.w);

    // Wheel scroll works when overflowing.
    ctx.count = 40;
    ui_tile_grid_set_count(&grid, ctx.count);
    ev_inject_mouse(ui_test_rect_mid(grid.w.r), true);
    ev_inject_scroll(0.0, -2.0);
    (void) ui_tile_grid_event(&grid);
    expect_gt(grid.scroll.y.off, 0);

    ui_tile_grid_free(&grid);
    ev_inject_reset();
    ui_test_check_teardown(test_loc_here());
    ui_test_end();
}

static void t_tile_grid_keyboard_nav(void)
{
    ui_test_begin();

    struct tile_grid_test_ctx ctx = { .count = 25 };
    struct ui_tile_grid grid = ui_tile_grid(
            .ops = &tile_grid_test_ops,
            .ctx = &ctx,
            .tile_size = 64,
            .show_labels = false);
    ui_tile_grid_set_count(&grid, ctx.count);

    unit pad = grid.s->pad.w * 2;
    unit track = grid.scroll.s->width + grid.scroll.s->pad * 2;
    unit w3 = 3 * 64 + 2 * grid.s->gap + pad + track;
    grid.w.r = make_rect(0, 0, w3, 150);
    ui_tile_grid_render(&grid);
    render_clear();
    expect_eq(grid.cols, 3U);

    ui_focus_acquire(nullptr, &grid.w);

    // Initial Right selects index 0.
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(0));

    // Right -> 1, Down -> 1 + cols (4), Left -> 3, Up -> 0.
    ev_inject_key(ev_key_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(1));

    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(4));

    ev_inject_key(ev_key_left, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(3));

    ev_inject_key(ev_key_up, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(0));

    // PageDown advances by page_rows * cols and scrolls.
    ev_inject_key(ev_key_page_down, ev_state_down, ev_mods_nil);
    uint64_t pd = ui_tile_grid_event(&grid);
    expect_gt(pd, tile_grid_test_id(0));

    // PageUp returns towards top.
    ev_inject_key(ev_key_page_up, ev_state_down, ev_mods_nil);
    expect_lt(ui_tile_grid_event(&grid), pd);

    // End jumps to last item and scrolls down.
    ev_inject_key(ev_key_end, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(24));
    expect_gt(grid.scroll.y.off, 0);

    // Home returns to index 0 and scrolls back to top.
    ev_inject_key(ev_key_home, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(0));
    expect_eq(grid.scroll.y.off, 0);

    // Enter & Space activate selected tile.
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(0));
    expect(ui_tile_grid_activated(&grid));

    ev_inject_key(ev_key_space, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(0));
    expect(ui_tile_grid_activated(&grid));

    // Partial last row: Down from col 2 on penultimate row moves to last item; Down on last row stays.
    ctx.count = 5;
    ui_tile_grid_set_count(&grid, ctx.count);
    expect(ui_tile_grid_select(&grid, tile_grid_test_id(2)));
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(4));
    ev_inject_key(ev_key_down, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(4));

    ui_tile_grid_free(&grid);
    ev_inject_reset();
    ui_test_check_teardown(test_loc_here());
    ui_test_end();
}

static void t_tile_grid_render_and_layout(void)
{
    ui_test_begin();

    struct ui_panel *panel = ui_panel_alloc_title(make_dim(300, 260), "Assets");
    require_not_null(panel);

    struct tile_grid_test_ctx ctx = {
        .count = 8,
        .use_checker = true,
        .use_tex = true,
        .use_badges = true,
        .tex_id = 1U,
        .src_w = 24,
        .src_h = 16,
    };

    struct ui_tile_grid grid = ui_tile_grid(
            .ops = &tile_grid_test_ops,
            .ctx = &ctx,
            .show_labels = true,
            .id = "assets.grid");
    ui_tile_grid_set_count(&grid, ctx.count);

    ui_layout_build(panel) {
        ui_item(&grid, .w = ui_grow(1), .h = ui_grow(1));
    }

    ui_panel_focus(panel);
    ui_focus_acquire(panel, &grid.w);
    ui_tile_grid_select(&grid, tile_grid_test_id(0));

    struct rect area = make_rect(0, 0, 300, 260);
    // Render with progress visible (0.5), small non-upscaled tex + checker + badges.
    ui_tile_grid_set_progress(&grid, 0.5f);
    ui_panel_render(panel, area);
    ui_test_check_render_flush(test_loc_here());

    // Render with oversized tex (downscaled aspect fit) and completed progress (1.0).
    ctx.src_w = 512;
    ctx.src_h = 256;
    ui_tile_grid_set_progress(&grid, 1.0f);
    ui_panel_render(panel, area);
    ui_test_check_render_flush(test_loc_here());

    // Render placeholders (tex == 0) + hidden progress (-1.0) + NaN progress.
    ctx.use_tex = false;
    ui_tile_grid_set_progress(&grid, NAN);
    expect_lt(grid.load_progress, 0.0f);
    ui_panel_render(panel, area);
    ui_test_check_render_flush(test_loc_here());

    ui_test_check_measure(test_loc_here(), &grid.w);
    expect_eq(ui_layout_find_id(&panel->layout, str_lit("assets.grid")), &grid.w);

    ui_panel_free(panel);
    expect(!ui_widget_valid(&grid.w));
    ui_tile_grid_free(&grid);
    ui_test_check_teardown(test_loc_here());
    ui_test_end();
}


static bool tile_grid_rgba_near(struct rgba a, struct rgba b, int tol)
{
    return abs((int) a.r - (int) b.r) <= tol
        && abs((int) a.g - (int) b.g) <= tol
        && abs((int) a.b - (int) b.b) <= tol;
}

static size_t tile_grid_count_diff(
        const struct image *a, const struct image *b, struct rect r, int tol)
{
    size_t diff = 0;
    for (unit y = r.y; y < r.y + r.h; ++y) {
        if (y < 0 || (uint32_t) y >= a->h) continue;
        for (unit x = r.x; x < r.x + r.w; ++x) {
            if (x < 0 || (uint32_t) x >= a->w) continue;
            struct rgba pa = a->px[(size_t) y * a->w + (size_t) x];
            struct rgba pb = b->px[(size_t) y * b->w + (size_t) x];
            if (!tile_grid_rgba_near(pa, pb, tol)) diff++;
        }
    }
    return diff;
}

static struct image tile_grid_render_to_image(struct ui_tile_grid *grid, struct dim vp)
{
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
    });
    if (!expect_not_null(rt)) return (struct image) {0};
    render_target_begin(rt, rgba_black());
    ui_tile_grid_render(grid);
    render_target_end();
    struct image img = render_target_read(rt);
    render_target_free(rt);
    return img;
}

static void t_tile_grid_headless_pixels(void)
{
    constexpr struct dim vp = { 260, 180 };
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp,
        .no_msaa = true,
    })));
    ui_init();

    struct tile_grid_test_ctx ctx = {
        .count = 2,
        .use_checker = true,
        .use_tex = false,
        .use_badges = true,
    };
    struct ui_tile_grid grid = ui_tile_grid(
            .ops = &tile_grid_test_ops,
            .ctx = &ctx,
            .tile_size = 80,
            .show_labels = true);
    ui_tile_grid_set_count(&grid, ctx.count);
    grid.w.r = make_rect(10, 10, 220, 140);
    ui_tile_grid_select(&grid, tile_grid_test_id(0));
    ui_tile_grid_set_progress(&grid, 0.5f);
    ui_focus_acquire(nullptr, &grid.w);

    locus_cleanup(image_free) struct image with_badges = tile_grid_render_to_image(&grid, vp);
    require(!image_is_nil(with_badges));

    // Render baseline without badges to verify badge pills visibly draw in top-right of tile 0.
    ctx.use_badges = false;
    locus_cleanup(image_free) struct image no_badges = tile_grid_render_to_image(&grid, vp);
    require(!image_is_nil(no_badges));

    struct rect r0 = ui_tile_grid_tile_rect(&grid, 0);
    struct rect r1 = ui_tile_grid_tile_rect(&grid, 1);
    require(expect_gt(r0.w, 40));
    require(expect_gt(r1.w, 40));

    // 1. Focus ring on outer grid border (midpoint of top edge).
    struct rgba focus_px = with_badges.px[(size_t) grid.w.y * with_badges.w + (size_t) (grid.w.x + grid.w.w / 2)];
    expect(tile_grid_rgba_near(focus_px, ui_st.border.focus, 4));

    // 2. Progress bar at top of scroll viewport: left half = progress_fg, right half != progress_fg.
    struct rect gvp = ui_scroll_viewport(&grid.scroll);
    struct rgba prog_on = with_badges.px[(size_t) gvp.y * with_badges.w + (size_t) (gvp.x + gvp.w / 4)];
    struct rgba prog_off = with_badges.px[(size_t) gvp.y * with_badges.w + (size_t) (gvp.x + (gvp.w * 3) / 4)];
    expect(tile_grid_rgba_near(prog_on, grid.s->progress.fg, 4));
    expect(!tile_grid_rgba_near(prog_off, grid.s->progress.fg, 10));

    // 3. Selected tile 0 border highlight vs unselected tile 1 border (midpoint of bottom edge).
    struct rgba sel_edge = with_badges.px[(size_t) (r0.y + r0.h - 1) * with_badges.w + (size_t) (r0.x + r0.w / 2)];
    struct rgba unsel_edge = with_badges.px[(size_t) (r1.y + r1.h - 1) * with_badges.w + (size_t) (r1.x + r1.w / 2)];
    expect(tile_grid_rgba_near(sel_edge, grid.s->tile.sel.border, 4));
    expect(tile_grid_rgba_near(unsel_edge, grid.s->tile.border, 4));
    expect(!tile_grid_rgba_near(sel_edge, unsel_edge, 6));

    // 4. Checkerboard cells in top-left of tile 1 preview (no_badges, clear of center placeholder).
    unit lbl_h = locus_min(grid.s->label.h, r1.h);
    struct rect p1 = ui_rect_inset(make_rect(r1.x, r1.y, r1.w, r1.h - lbl_h), make_dim(ui_gap_xs, ui_gap_xs));
    unit cell = locus_max(
            grid.s->checker.sz,
            (unit) u64_ceil_div((uint64_t) locus_max(p1.w, p1.h), 8));
    struct rgba ca = no_badges.px[(size_t) (p1.y + 2) * no_badges.w + (size_t) (p1.x + 2)];
    struct rgba cb = no_badges.px[(size_t) (p1.y + 2) * no_badges.w + (size_t) (p1.x + cell + 2)];
    expect(tile_grid_rgba_near(ca, grid.s->checker.a, 4));
    expect(tile_grid_rgba_near(cb, grid.s->checker.b, 4));

    // 5. Badge pills in top-right corner of tile 0 preview alter pixels vs no_badges.
    struct rect p0 = ui_rect_inset(make_rect(r0.x, r0.y, r0.w, r0.h - lbl_h), make_dim(ui_gap_xs, ui_gap_xs));
    struct rect badge_zone = make_rect(p0.x + p0.w / 2, p0.y, p0.w / 2, p0.h / 2);
    expect_gt(tile_grid_count_diff(&with_badges, &no_badges, badge_zone, 4), 10U);

    // 6. Optional top-left corner tag ("Current") alters pixels in top-left of tile 0 preview.
    ctx.use_badges = false;
    ctx.use_tag = true;
    locus_cleanup(image_free) struct image with_tag = tile_grid_render_to_image(&grid, vp);
    require(!image_is_nil(with_tag));
    struct rect tag_zone = make_rect(p0.x, p0.y, p0.w, p0.h / 2);
    expect_gt(tile_grid_count_diff(&with_tag, &no_badges, tag_zone, 4), 10U);

    // 7. tile.picked renders tile 1 with selected border even when grid->selected != tile.id.
    ctx.use_tag = false;
    ctx.use_picked = true;
    locus_cleanup(image_free) struct image with_picked = tile_grid_render_to_image(&grid, vp);
    require(!image_is_nil(with_picked));
    struct rgba picked_edge = with_picked.px[(size_t) (r1.y + r1.h - 1) * with_picked.w + (size_t) (r1.x + r1.w / 2)];
    expect(tile_grid_rgba_near(picked_edge, grid.s->tile.sel.border, 4));

    ui_tile_grid_free(&grid);
    ui_close();
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tile_grid_tests[] = {
    test_case(tile_grid_virtualization),
    test_case(tile_grid_layout_select_scroll),
    test_case(tile_grid_mouse_and_context),
    test_case(tile_grid_keyboard_nav),
    test_case(tile_grid_render_and_layout),
    test_case(tile_grid_headless_pixels),
};
