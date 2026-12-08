/* label_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_label_basics(void)
{
    ui_test_begin();

    struct ui_label lbl = ui_label(.text = "hello");
    struct dim exp = font_measure(ui_st.label.base.font, str_lit("hello"));
    expect_eq(lbl.w.w, exp.w);
    expect_eq(lbl.w.h, exp.h);
    expect(!lbl.w.disabled);
    expect(!lbl.w.tabbable);

    struct ui_label fmt = ui_label(.str = ui_str_v(8), .variant = ui_label_bold);
    expect_eq(fmt.w.w, 8 * font_metrics(ui_st.label.bold.font).mono_w);
    expect(font_spec_eq(fmt.s->font, ui_st.label.bold.font));

    strbuf_setf(ui_set(&fmt), "v=%d", 7);
    expect(!fmt.w.disabled);
    expect_str_eq(strbuf_cstr(&fmt.str.buf), "v=7");

    ui_set_nil(&fmt);
    expect(fmt.w.disabled);
    expect_str_eq(strbuf_cstr(&fmt.str.buf), "nil");

    strbuf_setf(ui_set(&fmt), "v=%d", 9);
    expect(!fmt.w.disabled);
    expect_str_eq(strbuf_cstr(&fmt.str.buf), "v=9");

    lbl.w.r = make_rect(10, 10, lbl.w.size.w, lbl.w.size.h);
    fmt.w.r = make_rect(10, 40, fmt.w.size.w, fmt.w.size.h);
    ui_label_render(&lbl);
    ui_label_render(&fmt);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_label_free(&fmt);
    ui_label_free(&lbl);
    ui_test_end();
}

static void t_label_icons_and_variants(void)
{
    ui_test_begin();

    struct ui_label icon_only = ui_label(.icon = icon_warn, .variant = ui_label_warn);
    expect_eq(icon_only.w.w, ui_st.metric.icon_sm);
    expect_eq(icon_only.w.h, ui_st.metric.icon_sm);
    expect_eq(icon_only.s, &ui_st.label.warn);

    struct ui_label both = ui_label(.text = "Error", .icon = icon_error, .variant = ui_label_error);
    struct dim td = font_measure(ui_st.label.error.font, str_lit("Error"));
    expect_eq(both.w.w, ui_st.metric.icon_sm + ui_st.gap.sm + td.w);
    expect_eq(both.w.h, locus_max(ui_st.metric.icon_sm, td.h));

    icon_only.w.r = make_rect(0, 0, icon_only.w.size.w, icon_only.w.size.h);
    both.w.r = make_rect(0, 30, both.w.size.w + 20, both.w.size.h);
    both.align = ui_align_center;
    ui_label_render(&icon_only);
    ui_label_render(&both);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_label_free(&both);
    ui_label_free(&icon_only);
    ui_test_end();
}

static void t_label_values(void)
{
    ui_test_begin();

    const struct ui_value items[] = {
        { .user = 1, .str = "idle", .fg = ui_st.rgba.fg.base },
        { .user = 2, .str = "busy", .fg = ui_st.rgba.status.warn },
    };

    struct ui_values values = ui_values_new(items, array_len(items));
    struct ui_label lbl = ui_label(.str = ui_str_v(6));

    ui_values_set(&values, &lbl, 2);
    expect_str_eq(strbuf_cstr(&lbl.str.buf), "busy");
    expect_eq(lbl.fg.r, ui_st.rgba.status.warn.r);
    expect_eq(lbl.fg.g, ui_st.rgba.status.warn.g);
    expect_eq(lbl.s, &ui_st.label.base);

    ui_values_set(&values, &lbl, 999);
    expect_str_eq(strbuf_cstr(&lbl.str.buf), "nil");
    expect(rgba_is_nil(lbl.fg));
    expect(lbl.w.disabled);

    ui_label_free(&lbl);
    ui_values_free(&values);
    expect_eq(values.len, 0);
    expect_null(values.list);

    ui_test_end();
}

static void t_label_proportional(void)
{
    ui_test_begin();

    struct font_spec font = ui_st.label.base.font;
    struct font_metrics m = font_metrics(font);

    struct ui_label narrow = ui_label(.text = "iiii");
    struct ui_label wide = ui_label(.text = "WWWW");
    struct ui_label zeroes = ui_label(.text = "00WW");
    struct ui_label slot = ui_label(.str = ui_str_v(4));

    expect_eq(narrow.w.w, font_measure(font, str_lit("iiii")).w);
    expect_eq(wide.w.w, font_measure(font, str_lit("WWWW")).w);
    expect_lt(narrow.w.w, wide.w.w);
    expect_eq(zeroes.w.w, font_measure(font, str_lit("00WW")).w);
    expect_eq(slot.w.w, 4 * m.mono_w);
    expect_eq(narrow.w.h, m.line_h);
    expect_eq(slot.w.h, m.line_h);

    narrow.w.r = make_rect(0, 0, narrow.w.w, narrow.w.h);
    wide.w.r = make_rect(0, 20, wide.w.w, wide.w.h);
    zeroes.w.r = make_rect(0, 40, zeroes.w.w, zeroes.w.h);
    ui_label_render(&narrow);
    ui_label_render(&wide);
    ui_label_render(&zeroes);
    expect_eq(render_layer_push(1), 0);
    render_layer_pop();
    render_clear();

    ui_label_free(&slot);
    ui_label_free(&zeroes);
    ui_label_free(&wide);
    ui_label_free(&narrow);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case label_tests[] = {
    test_case(label_basics),
    test_case(label_icons_and_variants),
    test_case(label_values),
    test_case(label_proportional),
};
