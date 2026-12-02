/* style_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_style_defaults(void)
{
    ui_test_begin();

    struct font_metrics base_m = font_metrics(ui_st.font.base);

    expect(!rgba_is_nil(ui_st.rgba.fg));
    expect(rgba_is_nil(ui_st.rgba.bg));
    expect(!rgba_is_nil(ui_st.rgba.focus));
    expect_eq(ui_st.rgba.focus.a, 0xFF);
    expect_gt(ui_st.pad.box.w, 0);
    expect_gt(ui_st.carret.blink, 0);

    expect_eq(ui_st.font.base.face, font_face_ui);
    expect_eq(ui_st.font.base.px, 14);
    expect_eq(ui_st.font.bold.face, font_face_ui_bold);
    expect_eq(ui_st.font.italic.face, font_face_ui_italic);
    expect_eq(ui_st.font.mono.face, font_face_mono);

    expect(font_spec_eq(ui_st.label.base.font, ui_st.font.base));
    expect(font_spec_eq(ui_st.label.bold.font, ui_st.font.bold));
    expect(!rgba_is_nil(ui_st.label.error.fg));

    expect_gt(ui_st.button.base.height, 0);
    expect_eq(ui_st.button.line.height, base_m.line_h);

    expect(font_spec_eq(ui_st.input.base.font, ui_st.font.base));
    expect_eq(ui_st.input.line.pad.h, 0);

    expect(font_spec_eq(ui_st.link.font, ui_st.font.base));
    expect(!rgba_is_nil(ui_st.link.idle.fg));

    expect(font_spec_eq(ui_st.tooltip.font, ui_st.font.base));
    expect(!rgba_is_nil(ui_st.tooltip.bg));

    expect_eq(ui_st.scroll.width, 12);
    expect(font_spec_eq(ui_st.list.selected.font, ui_st.font.bold));
    expect(font_spec_eq(ui_st.tree.selected.font, ui_st.font.bold));
    expect_eq(ui_st.tree.indent, 16);

    expect(font_spec_eq(ui_st.tabs.font, ui_st.font.base));
    expect(font_spec_eq(ui_st.tabs.bold, ui_st.font.bold));
    expect_gt(ui_st.tabs.margin, 0);

    expect(font_spec_eq(ui_st.panel.head.font, ui_st.font.base));
    expect(font_spec_eq(ui_st.panel.focused.font, ui_st.font.bold));
    expect_gt(ui_st.panel.margin.w, 0);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case style_tests[] = {
    test_case(style_defaults),
};
