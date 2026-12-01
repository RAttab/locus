/* style_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void style_defaults(void)
{
    ui_test_begin();

    expect(!rgba_is_nil(ui_st.rgba.fg));
    expect(rgba_is_nil(ui_st.rgba.bg));
    expect(!rgba_is_nil(ui_st.rgba.focus));
    expect_eq(ui_st.rgba.focus.a, 0xFF);
    expect_gt(ui_st.pad.box.w, 0);
    expect_gt(ui_st.carret.blink, 0);

    expect_eq(ui_st.label.base.font, font_base);
    expect_eq(ui_st.label.bold.font, font_bold);
    expect(!rgba_is_nil(ui_st.label.error.fg));

    expect_gt(ui_st.button.base.height, 0);
    expect_eq(ui_st.button.line.height, engine_cell().h);

    expect_eq(ui_st.input.base.font, font_base);
    expect_eq(ui_st.input.line.pad.h, 0);

    expect_eq(ui_st.link.font, font_base);
    expect(!rgba_is_nil(ui_st.link.idle.fg));

    expect_eq(ui_st.tooltip.font, font_base);
    expect(!rgba_is_nil(ui_st.tooltip.bg));

    expect_eq(ui_st.scroll.width, engine_cell().w);
    expect_eq(ui_st.list.selected.font, font_bold);
    expect_eq(ui_st.tree.selected.font, font_bold);

    expect_eq(ui_st.tabs.font, font_base);
    expect_eq(ui_st.tabs.bold, font_bold);
    expect_gt(ui_st.tabs.margin, 0);

    expect_eq(ui_st.panel.head.font, font_base);
    expect_eq(ui_st.panel.focused.font, font_bold);
    expect_gt(ui_st.panel.margin.w, 0);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case style_tests[] = {
    test_case(style_defaults),
};
