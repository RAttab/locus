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
        .tex = c->use_tex ? c->tex_id : 0,
        .uv = uv_nil(),
        .src_w = c->src_w,
        .src_h = c->src_h,
        .checker = c->use_checker,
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
    unit track = grid.scroll.s->width + grid.scroll.s->pad * 2;
    unit w3 = 3 * 64 + 2 * grid.s->gap + pad + track;
    grid.w.r = make_rect(10, 20, w3, 180);
    ui_tile_grid_render(&grid);
    ui_test_check_render_flush(test_loc_here());
    expect_eq(grid.cols, 3U);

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
    expect(!ui_tile_grid_activated(&grid));

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);

    // Double-click activates tile 1, cleared on next event frame.
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(1));
    expect(ui_tile_grid_activated(&grid));
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect(!ui_tile_grid_activated(&grid));

    // Right-click press+release on tile 4 selects and sets single-frame context_id.
    ev_inject_mouse(ui_test_rect_mid(r4), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), 0U);
    expect_eq(ui_tile_grid_context_id(&grid), 0U);
    expect(ui_capture_is(&grid.w));

    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    expect_eq(ui_tile_grid_event(&grid), tile_grid_test_id(4));
    expect_eq(ui_tile_grid_selected(&grid), tile_grid_test_id(4));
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


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case tile_grid_tests[] = {
    test_case(tile_grid_virtualization),
    test_case(tile_grid_layout_select_scroll),
    test_case(tile_grid_mouse_and_context),
    test_case(tile_grid_keyboard_nav),
    test_case(tile_grid_render_and_layout),
};
