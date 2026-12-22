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

    expect(!rgba_is_nil(ui_st.fg.base));
    expect(!rgba_is_nil(ui_st.fg.strong));
    expect(!rgba_is_nil(ui_st.fg.muted));
    expect(!rgba_is_nil(ui_st.fg.disabled));
    expect(!rgba_is_nil(ui_st.bg.panel));
    expect(!rgba_is_nil(ui_st.bg.well));
    expect(!rgba_is_nil(ui_st.border.focus));
    expect_eq(ui_st.border.focus.a, 0xFF);
    expect_gt(ui_pad_ctrl.w, 0);
    expect_gt(ui_carret_blink, 0);

    expect_eq(ui_st.font.base.face, font_face_ui);
    expect_eq(ui_st.font.base.px, 13);
    expect_eq(ui_st.font.bold.face, font_face_ui_bold);
    expect_eq(ui_st.font.header.face, font_face_ui_bold);
    expect_eq(ui_st.font.mono.face, font_face_mono);

    expect_eq(ui_ctrl_h, 26);
    expect_eq(ui_row_h, 24);
    expect_eq(ui_toolbar_h, 32);
    expect_eq(ui_status_h, 24);
    expect_eq(ui_scroll_w, 6);

    expect(font_spec_eq(ui_st.label.base.font, ui_st.font.base));
    expect(font_spec_eq(ui_st.label.bold.font, ui_st.font.bold));
    expect(!rgba_is_nil(ui_st.label.error.fg));
    expect(!rgba_is_nil(ui_st.label.pick.fg));
    expect(!rgba_is_nil(ui_st.pick.bg));
    expect(!rgba_is_nil(ui_st.pick.hover));
    expect(!rgba_is_nil(ui_st.pick.border.base));
    expect(!rgba_is_nil(ui_st.pick.border.muted));
    expect(!rgba_is_nil(ui_st.pick.fg));

    expect_eq(ui_st.button.base.height, ui_ctrl_h);
    expect_eq(ui_st.button.toolbar.height, ui_row_h);
    expect(!rgba_is_nil(ui_st.button.primary.idle.bg));
    expect(rgba_is_nil(ui_st.button.ghost.idle.bg));
    expect(!rgba_is_nil(ui_st.button.danger.idle.fg));
    expect(!rgba_is_nil(ui_st.button.active.idle.bg));

    expect(font_spec_eq(ui_st.input.base.font, ui_st.font.base));
    expect(font_spec_eq(ui_st.input.mono.font, ui_st.font.mono));
    expect_eq(ui_st.input.base.height, ui_ctrl_h);

    expect(font_spec_eq(ui_st.link.font, ui_st.font.base));
    expect(!rgba_is_nil(ui_st.link.idle.fg));

    expect(font_spec_eq(ui_st.tooltip.font, ui_st.font.small));
    expect(!rgba_is_nil(ui_st.tooltip.bg));

    expect_eq(ui_st.scroll.width, 6);
    expect_eq(ui_st.list.row.h, ui_row_h);
    expect_eq(ui_st.tree.row.h, ui_row_h);
    expect_eq(ui_st.tree.indent, 16);
    expect_gt(ui_st.tile_grid.base.tile.sz, 0);
    expect_gt(ui_st.tile_grid.base.checker.sz, 0);
    expect(!rgba_is_nil(ui_st.tile_grid.base.tile.bg));
    expect(!rgba_is_nil(ui_st.tile_grid.base.progress.fg));
    expect(rgba_eq(ui_st.tile_grid.pick.tile.sel.bg, ui_st.pick.bg));
    expect(rgba_eq(ui_st.tile_grid.pick.tile.sel.border, ui_st.pick.border.base));

    expect(font_spec_eq(ui_st.tabs.font, ui_st.font.small));
    expect(font_spec_eq(ui_st.tabs.bold, ui_st.font.header));
    expect_eq(ui_st.tabs.height, ui_bar_h);

    expect(font_spec_eq(ui_st.panel.docked.head.font, ui_st.font.header));
    expect_eq(ui_st.panel.docked.radius, 0.0f);
    expect(rgba_eq(ui_st.panel.docked_pick.border, ui_st.pick.border.base));
    expect_eq(ui_st.panel.framed.radius, ui_radius_panel);
    expect_gt(ui_st.panel.docked.pad.w, 0);

    expect_eq(ui_st.checkbox.height, ui_row_h);
    expect_eq(ui_st.checkbox.box_sz, ui_check_box);
    expect(!rgba_is_nil(ui_st.checkbox.checked.check));

    expect_eq(ui_st.sep.thickness, 1);
    expect_eq(ui_st.sep.pad, 0);
    expect_eq(ui_st.sep.section_pad, ui_gap_md);
    expect(!rgba_is_nil(ui_st.sep.color));

    expect_eq(ui_st.section.height, ui_row_h);
    expect(font_spec_eq(ui_st.section.font, ui_st.font.header));

    expect_eq(ui_st.progress.height, ui_progress_h);
    expect(!rgba_is_nil(ui_st.progress.fill));

    expect_eq(ui_st.splitter.hit_w, ui_splitter_hit);
    expect_eq(ui_st.splitter.vis_w, ui_splitter_vis);

    expect_eq(ui_st.slider.height, ui_ctrl_h);
    expect(font_spec_eq(ui_st.slider.font, ui_st.font.mono));
    expect(font_spec_eq(ui_st.slider.unit.font, ui_st.font.mono_sm));

    expect_eq(ui_st.menu.row.h, ui_row_h);
    expect(font_spec_eq(ui_st.menu.font, ui_st.font.small));
    expect(font_spec_eq(ui_st.menu.shortcut_font, ui_st.font.mono_sm));

    expect_eq(ui_st.dropdown.height, ui_ctrl_h);
    expect(font_spec_eq(ui_st.dropdown.font, ui_st.font.base));

    expect_eq(ui_st.color.swatch_sz, ui_ctrl_h);
    expect(!rgba_is_nil(ui_st.color.pop.bg));

    expect_eq(ui_st.modal.panel.radius, ui_radius_popup);
    expect_gt(ui_st.modal.default_size.w, 0);
    expect_gt(ui_st.modal.min_size.w, 0);
    expect_gt(ui_st.dialog.confirm_size.w, 0);
    expect_gt(ui_st.dialog.body_gap, 0);
    expect_gt(ui_st.file_dialog.default_size.w, 0);
    expect_gt(ui_st.file_dialog.places.w, 0);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case style_tests[] = {
    test_case(style_defaults),
};
