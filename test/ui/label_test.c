/* label_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void label_basics(void)
{
    ui_test_begin();

    struct ui_label lbl = ui_label_new(ui_str_c("hello"));
    struct dim exp = engine_dim(5, 1);
    expect_eq(lbl.w.w, exp.w);
    expect_eq(lbl.w.h, exp.h);
    expect(!lbl.w.disabled);

    struct ui_label fmt = ui_label_new_s(&ui_st.label.bold, ui_str_v(8));
    expect_eq(fmt.w.w, engine_dim(8, 1).w);
    expect_eq(fmt.s.font, ui_st.label.bold.font);

    strbuf_setf(ui_set(&fmt), "v=%d", 7);
    expect(!fmt.w.disabled);
    expect_str_eq(strbuf_cstr(&fmt.str.buf), "v=7");

    ui_set_nil(&fmt);
    expect(fmt.w.disabled);
    expect_str_eq(strbuf_cstr(&fmt.str.buf), "nil");

    strbuf_setf(ui_set(&fmt), "v=%d", 9);
    expect(!fmt.w.disabled);
    expect_str_eq(strbuf_cstr(&fmt.str.buf), "v=9");

    struct ui_layout layout = ui_test_layout();
    ui_label_render(&lbl, &layout);
    ui_label_render(&fmt, &layout);
    render_clear();

    ui_label_free(&fmt);
    ui_label_free(&lbl);
    ui_test_end();
}

static void label_values(void)
{
    ui_test_begin();

    const struct ui_value items[] = {
        { .user = 1, .str = "idle", .fg = rgba_white() },
        { .user = 2, .str = "busy", .fg = rgba_yellow() },
    };

    struct ui_values values = ui_values_new(items, array_len(items));
    struct ui_label lbl = ui_label_new(ui_str_v(6));

    ui_values_set(&values, &lbl, 2);
    expect_str_eq(strbuf_cstr(&lbl.str.buf), "busy");
    expect_eq(lbl.s.fg.r, rgba_yellow().r);
    expect_eq(lbl.s.fg.g, rgba_yellow().g);

    ui_values_set(&values, &lbl, 999);
    expect_str_eq(strbuf_cstr(&lbl.str.buf), "nil");

    ui_label_free(&lbl);
    ui_values_free(&values);
    expect_eq(values.len, 0);
    expect_null(values.list);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case label_tests[] = {
    test_case(label_basics),
    test_case(label_values),
};
