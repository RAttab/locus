/* str_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void str_constructors_and_cols(void)
{
    ui_test_begin();

    struct ui_str c = ui_str_c("locus");
    expect(!c.owned);
    expect_eq(ui_str_cols(&c), 5);
    expect_str_eq(ui_str_str(&c).str, "locus");
    ui_str_free(&c);

    struct ui_str s = ui_str_s(str_lit("map"));
    expect(!s.owned);
    expect_eq(ui_str_cols(&s), 3);
    ui_str_free(&s);

    struct ui_str v = ui_str_v(12);
    expect(v.owned);
    expect_eq(v.cols, 12);
    expect_eq(ui_str_cols(&v), 12);
    expect_eq(ui_str_str(&v).len, 0);
    ui_str_free(&v);
    expect(!v.owned);
    expect_eq(v.cols, 0);

    ui_test_end();
}

static void str_cow_and_setters(void)
{
    ui_test_begin();

    struct ui_str s = ui_str_c("init");
    struct strbuf *buf = ui_str_buf(&s);
    expect(s.owned);
    expect_str_eq(strbuf_cstr(buf), "init");

    ui_str_set_nil(&s);
    expect_str_eq(strbuf_cstr(&s.buf), "nil");

    ui_str_set_coord(&s, coord_nil());
    expect_str_eq(strbuf_cstr(&s.buf), "nil");

    struct coord c = make_coord(12, -34);
    char exp[coord_str_len + 1] = {0};
    coord_str(c, exp, coord_str_len);
    ui_str_set_coord(&s, c);
    expect_str_eq(strbuf_cstr(&s.buf), exp);

    ui_str_free(&s);
    expect(!s.owned);
    expect_null(s.buf.str);

    ui_test_end();
}

static void str_proportional_measure(void)
{
    ui_test_begin();

    font_test_set_advance('i', 4);
    font_test_set_advance('W', 16);

    struct ui_str prop = ui_str_c("iiWW");
    struct dim prop_dim = ui_str_dim(&prop, ui_st.font.base);
    expect_eq(prop_dim.w, 40);
    expect_eq(prop_dim.h, 16);
    ui_str_free(&prop);

    struct ui_str fixed = ui_str_v(4);
    struct dim fixed_dim = ui_str_dim(&fixed, ui_st.font.mono);
    expect_eq(fixed_dim.w, 4 * font_metrics(ui_st.font.mono).mono_w);
    expect_eq(fixed_dim.h, 16);
    ui_str_free(&fixed);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case str_tests[] = {
    test_case(str_constructors_and_cols),
    test_case(str_cow_and_setters),
    test_case(str_proportional_measure),
};
