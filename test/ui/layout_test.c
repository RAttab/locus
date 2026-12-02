/* layout_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_layout_nil(void)
{
    ui_test_begin();

    struct ui_layout nil = ui_layout_nil();
    expect(ui_layout_is_nil(nil));

    struct ui_layout l = make_ui_layout(make_pos(10, 20), make_dim(200, 100));
    expect(!ui_layout_is_nil(l));
    expect_eq(l.dir, ui_layout_left_right);

    ui_test_end();
}

static void t_layout_add_and_reflow(void)
{
    ui_test_begin();

    struct ui_layout l = make_ui_layout(make_pos(10, 20), make_dim(200, 100));

    struct ui_widget a = make_ui_widget(make_dim(40, 16));
    ui_layout_add(&l, &a);
    expect_eq(a.x, 10);
    expect_eq(a.y, 20);
    expect_eq(l.row.pos.x, 50);
    expect_eq(l.row.dim.w, 160);

    struct ui_widget inf = make_ui_widget(make_dim(ui_layout_inf, 20));
    ui_layout_add(&l, &inf);
    expect_eq(inf.x, 50);
    expect_eq(inf.w, 160);

    ui_layout_next_row(&l);
    expect_eq(l.row.pos.x, 10);
    expect_eq(l.row.pos.y, 40);
    expect_eq(l.row.dim.w, 200);

    struct dim rem = ui_layout_remaining(&l);
    expect_eq(rem.w, 200);
    expect_eq(rem.h, 80);

    // ui_layout_inf preserves requested size across grow and shrink passes.
    struct ui_widget fill = make_ui_widget(make_dim(ui_layout_inf, ui_layout_inf));
    struct ui_widget fixed = make_ui_widget(make_dim(100, 30));

    l = make_ui_layout(make_pos(0, 0), make_dim(400, 200));
    ui_layout_add(&l, &fixed);
    ui_layout_add(&l, &fill);
    expect_eq(fixed.w, 100);
    expect_eq(fixed.h, 30);
    expect_eq(fill.x, 100);
    expect_eq(fill.w, 300);
    expect_eq(fill.h, 200);
    expect_eq(fill.size.w, ui_layout_inf);
    expect_eq(fill.size.h, ui_layout_inf);

    // Shrink container smaller than fixed widget: clamps cleanly, restores on grow.
    l = make_ui_layout(make_pos(0, 0), make_dim(40, 12));
    ui_layout_add(&l, &fixed);
    expect_eq(fixed.w, 40);
    expect_eq(fixed.h, 12);
    expect_eq(fixed.size.w, 100);
    expect_eq(fixed.size.h, 30);
    expect_eq(l.row.dim.w, 0);

    ui_layout_add(&l, &fill);
    expect_eq(fill.w, 0);
    expect_eq(fill.h, 12);
    expect_eq(fill.size.w, ui_layout_inf);
    expect_eq(fill.size.h, ui_layout_inf);

    // Grow back up: both widgets recover full/expanded geometry.
    l = make_ui_layout(make_pos(0, 0), make_dim(600, 300));
    ui_layout_add(&l, &fixed);
    ui_layout_add(&l, &fill);
    expect_eq(fixed.w, 100);
    expect_eq(fixed.h, 30);
    expect_eq(fill.w, 500);
    expect_eq(fill.h, 300);

    ui_test_end();
}

static void t_layout_dirs(void)
{
    ui_test_begin();

    struct ui_layout l = make_ui_layout(make_pos(0, 0), make_dim(200, 100));
    ui_layout_dir(&l, ui_layout_right_left | ui_layout_down_up);

    struct ui_widget w = make_ui_widget(make_dim(30, 10));
    ui_layout_add(&l, &w);
    expect_eq(w.x, 170);
    expect_eq(w.y, 90);

    // Right-to-left + down-to-up clamping when container is smaller than widget.
    struct ui_widget fixed = make_ui_widget(make_dim(100, 30));
    l = make_ui_layout(make_pos(5, 7), make_dim(20, 10));
    ui_layout_dir(&l, ui_layout_right_left | ui_layout_down_up);
    ui_layout_add(&l, &fixed);
    expect_eq(fixed.x, 5);
    expect_eq(fixed.y, 7);
    expect_eq(fixed.w, 20);
    expect_eq(fixed.h, 10);

    struct ui_layout s = make_ui_layout(make_pos(70, 35), make_dim(140, 75));
    ui_layout_dir_hori(&s, ui_layout_right_left);
    expect_eq(s.dir & ui_layout_hori_mask, ui_layout_right_left);
    ui_layout_dir_vert(&s, ui_layout_down_up);
    expect_eq(s.dir & ui_layout_vert_mask, ui_layout_down_up);

    ui_test_end();
}

static void t_layout_split(void)
{
    ui_test_begin();

    struct ui_layout s = make_ui_layout(make_pos(10, 10), make_dim(200, 100));
    struct ui_layout left = ui_layout_split_x(&s, 60);
    expect_eq(left.base.pos.x, 10);
    expect_eq(left.base.dim.w, 60);
    expect_eq(s.base.pos.x, 70);
    expect_eq(s.base.dim.w, 140);

    struct ui_layout top = ui_layout_split_y(&s, 25);
    expect_eq(top.base.pos.y, 10);
    expect_eq(top.base.dim.h, 25);
    expect_eq(s.base.pos.y, 35);
    expect_eq(s.row.pos.y, 35);

    struct ui_layout bot_src = make_ui_layout(make_pos(0, 0), make_dim(100, 100));
    ui_layout_dir_vert(&bot_src, ui_layout_down_up);
    struct ui_layout bot = ui_layout_split_y(&bot_src, 25);
    expect_eq(bot.base.pos.y, 75);
    expect_eq(bot.base.dim.h, 25);
    expect_eq(bot_src.base.dim.h, 75);

    // Splits clamp cleanly on tiny/zero rects.
    struct ui_layout tiny = make_ui_layout(make_pos(10, 10), make_dim(12, 8));
    struct ui_layout sx = ui_layout_split_x(&tiny, 50);
    expect_eq(sx.base.dim.w, 12);
    expect_eq(sx.base.dim.h, 8);
    expect_eq(tiny.base.dim.w, 0);

    struct ui_layout sy = ui_layout_split_y(&sx, 50);
    expect_eq(sy.base.dim.h, 8);
    expect_eq(sx.base.dim.h, 0);

    ui_test_end();
}

static void t_layout_sep_and_row(void)
{
    ui_test_begin();

    struct font_metrics m = font_metrics(ui_st.font.base);
    struct ui_layout s = make_ui_layout(make_pos(70, 35), make_dim(140, 75));

    ui_layout_sep_y(&s, 5);
    ui_layout_sep_row(&s);
    expect_eq(s.row.pos.y, 35 + 5 + m.line_h);

    ui_layout_sep_col(&s);
    ui_layout_sep_cols(&s, 2);
    expect_eq(s.row.pos.x, 70 + 3 * m.space_w);

    // Separators and next_row clamp cleanly on tiny/zero rects.
    struct ui_layout sep = make_ui_layout(make_pos(0, 0), make_dim(10, 6));
    ui_layout_sep_x(&sep, 40);
    expect_eq(sep.row.pos.x, 10);
    expect_eq(sep.row.dim.w, 0);
    ui_layout_sep_col(&sep);
    expect_eq(sep.row.pos.x, 10);
    expect_eq(sep.row.dim.w, 0);

    ui_layout_next_row(&sep);
    ui_layout_sep_y(&sep, 40);
    expect_eq(sep.row.pos.y, 6);
    ui_layout_sep_row(&sep);
    expect_eq(sep.row.pos.y, 6);
    expect_eq(ui_layout_remaining(&sep).h, 0);

    ui_test_end();
}

static void t_layout_tab_mid_inner(void)
{
    ui_test_begin();

    struct font_metrics m = font_metrics(ui_st.font.base);
    struct ui_layout s = make_ui_layout(make_pos(70, 35), make_dim(140, 75));

    ui_layout_tab(&s, 6);
    expect_eq(s.row.pos.x, 70 + 6 * m.space_w);

    ui_layout_mid(&s, 40);
    expect_eq(s.row.pos.x, 70 + (140 / 2 - 20));
    expect_eq(s.row.dim.w, 40);

    struct ui_layout inner = ui_layout_inner(&s);
    expect_eq(inner.base.pos.x, s.row.pos.x);
    expect_eq(inner.base.dim.w, s.row.dim.w);

    // Tabs and mid clamp cleanly on tiny/zero rects.
    struct ui_layout tab_l = make_ui_layout(make_pos(0, 0), make_dim(10, 10));
    ui_layout_tab(&tab_l, 20);
    expect_eq(tab_l.row.pos.x, 10);
    expect_eq(tab_l.row.dim.w, 0);

    struct ui_layout mid_l = make_ui_layout(make_pos(0, 0), make_dim(10, 10));
    ui_layout_mid(&mid_l, 50);
    expect_eq(mid_l.row.pos.x, 0);
    expect_eq(mid_l.row.dim.w, 10);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case layout_tests[] = {
    test_case(layout_nil),
    test_case(layout_add_and_reflow),
    test_case(layout_dirs),
    test_case(layout_split),
    test_case(layout_sep_and_row),
    test_case(layout_tab_mid_inner),
};
