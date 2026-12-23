/* text_tool_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void text_test_type_with_keys(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p) {
        unsigned char c = *p;
        if (c == '\n') {
            editor_test_press_key(ev_key_return, ev_mods_nil);
            continue;
        }
        enum ev_mods mods = (c >= 'A' && c <= 'Z') ? ev_mods_shift : ev_mods_nil;
        uint16_t key = (c >= 'A' && c <= 'Z') ? (uint16_t) (c - 'A' + 'a') : (uint16_t) c;
        ev_inject_key(key, ev_state_down, mods);
        ev_inject_text((uint32_t) c);
        engine_step();
        ev_inject_key(key, ev_state_up, mods);
        engine_step();
    }
}


// -----------------------------------------------------------------------------
// 1. Text (T) inline editing, shortcut suppression, multiline nav, clipboard &
//    empty-label auto-cleanup
// -----------------------------------------------------------------------------

static void t_editor_text_tool_inline_editing(void)
{
    const struct str empty_dir = {0};
    font_sys_set_dirs(&empty_dir, 0);

    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_text, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 1. Click empty canvas -> creates new label and enters inline editing (editor.text_edit scope).
    struct pos p0 = editor_world_to_screen(make_pt(6.0, 6.0));
    tools_test_click_pos(p0, ev_mods_nil, 1);
    require(expect_eq(lvl->texts.len, 1U));
    map_id tid = lvl->texts.v[0].id;
    expect(editor_text_editing());
    expect(chrome_workspace_text_edit());
    expect(ui_scope_is_active(chrome_scope_editor_text_edit));
    expect_eq(editor_text_edit_entity(), tid);

    // 2. Type "Tavern\nVault 01" with real key+text events:
    //    bare 't', 'v', 'a', 'o', 'g' must insert text instead of switching tools or toggling grid!
    bool grid_before = session_grid();
    text_test_type_with_keys("Tavern\nVault 01");
    expect_eq(session_tool(), session_tool_text);
    expect_eq(session_grid(), grid_before);
    expect_str_eq(editor_text_edit_draft().str, "Tavern\nVault 01");

    // 3. Multiline navigation: Up from end of "Vault 01" -> line 0, Left/Right, Shift select,
    //    Backspace, Ctrl+C/V.
    editor_test_press_key(ev_key_up, ev_mods_nil);
    editor_test_press_key(ev_key_home, ev_mods_nil);
    editor_test_press_key(ev_key_right, ev_mods_shift);
    editor_test_press_key(ev_key_right, ev_mods_shift);
    editor_test_press_key('c', ev_mods_ctrl);
    editor_test_press_key(ev_key_end, ev_mods_nil);
    editor_test_press_key('v', ev_mods_ctrl); // "TavernTa\nVault 01"
    expect_str_eq(editor_text_edit_draft().str, "TavernTa\nVault 01");

    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    editor_test_press_key(ev_key_backspace, ev_mods_nil); // "Tavern\nVault 01"
    expect_str_eq(editor_text_edit_draft().str, "Tavern\nVault 01");

    // Down back to line 1, Shift+Left, Backspace -> "Tavern\nVault 0"
    editor_test_press_key(ev_key_down, ev_mods_nil);
    editor_test_press_key(ev_key_end, ev_mods_nil);
    editor_test_press_key(ev_key_left, ev_mods_shift);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    expect_str_eq(editor_text_edit_draft().str, "Tavern\nVault 0");

    // 4. Ctrl+Enter commits cleanly and exits inline editing.
    editor_test_press_key(ev_key_return, ev_mods_ctrl);
    expect(!editor_text_editing());
    expect(!chrome_workspace_text_edit());
    expect(!ui_scope_is_active(chrome_scope_editor_text_edit));
    const struct map_text *txt = map_text_get_c(m, tid);
    require_not_null(txt);
    expect_str_eq(strbuf_cstr(&txt->text), "Tavern\nVault 0");

    // 5. Clicking empty canvas and committing empty brand-new label via Esc auto-deletes it.
    tools_test_click_pos(editor_world_to_screen(make_pt(10.0, 10.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->texts.len, 2U));
    expect(editor_text_editing());
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!editor_text_editing());
    expect_eq(lvl->texts.len, 1U);

    // 6. Idle Esc in Text (T) switches to Select (V).
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_tool(), session_tool_select);

    editor_test_end();
    font_sys_set_dirs(nullptr, 0);
}


// -----------------------------------------------------------------------------
// 2. Select (V) double-click edit, Inspector controls & non-print layer badge
// -----------------------------------------------------------------------------

static void t_editor_text_inspector_and_select_edit(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_text_insp_XXXXXX");
    require(tmp.ok);

    // Expose a custom font directory with IbmPlexMonoMedium to test font_sys_set_dirs() discovery.
    locus_cleanup(strbuf_free) struct strbuf font_src = {0};
    require(file_read_all(str_lit("res/font/IbmPlexMonoMedium.otf"), file_read_default_max, &font_src));
    char font_dst[PATH_MAX] = {0};
    test_join_path(font_dst, sizeof(font_dst), tmp.path, "IbmPlexMonoMedium.otf");
    test_write_file(test_loc_here(), font_dst, font_src.str, font_src.len);

    const struct str font_dir = make_str_cstr(tmp.path);
    font_sys_set_dirs(&font_dir, 1);

    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_text init_t = map_text_default();
    strbuf_set_cstr(&init_t.text, "Keep");
    init_t.pos = make_pt(6.0, 6.0);
    init_t.cached_dim.w = 2.0;
    init_t.cached_dim.h = 0.8;
    map_id tid = session_add_text(lvl->active_layer, &init_t);
    map_text_free(&init_t);
    require(expect_ne(tid, map_id_nil));

    // 1. Switch to Select (V) and double-click text on canvas -> starts inline editing.
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(6.0, 6.0)), ev_mods_nil);
    expect(editor_text_editing());
    expect_eq(editor_text_edit_entity(), tid);
    editor_test_press_key(ev_key_home, ev_mods_nil);
    text_test_type_with_keys("Hall ");
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!editor_text_editing());

    const struct map_text *txt = map_text_get_c(m, tid);
    require_not_null(txt);
    expect_str_eq(strbuf_cstr(&txt->text), "Hall Keep");

    // 2. Select -> Inspector delegates to Text tool controls:
    //    Family (searchable dropdown -> IBM Plex Mono), Bold/Italic, Size, Angle, Align,
    //    Color, Halo, Box.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("text.text_content"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("text.text_family"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("text.text_nonprint"))));

    // Open searchable Family dropdown, filter to "Mono", and select via Down + Return.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "text.text_family", ev_mods_nil);
    tools_test_type_str("Mono");
    editor_test_press_key(ev_key_down, ev_mods_nil);
    editor_test_press_key(ev_key_return, ev_mods_nil);
    expect_str_eq(strbuf_cstr(&txt->font.family), "IBM Plex Mono");

    // Style dropdown has discovered Medium style alongside Regular/Bold/Italic.
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "text.text_style", 3);
    expect_str_eq(strbuf_cstr(&txt->font.style), "Medium");

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "text.text_bold", ev_mods_nil);
    expect_str_eq(strbuf_cstr(&txt->font.style), "Bold");
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "text.text_italic", ev_mods_nil);
    expect_str_eq(strbuf_cstr(&txt->font.style), "Italic");

    tools_test_set_slider(test_loc_here(), chrome_view_tool, "text.text_size", "1.25");
    expect_near(txt->font.size, 1.25, 1e-6);

    tools_test_set_slider(test_loc_here(), chrome_view_tool, "text.text_angle", "45");
    expect_near(txt->angle, M_PI_4, 1e-6);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "text.text_align_center", ev_mods_nil);
    expect_eq(txt->font.align, map_text_align_center);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "text.text_align_right", ev_mods_nil);
    expect_eq(txt->font.align, map_text_align_right);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "text.text_halo", ev_mods_nil);
    expect(!txt->halo.enabled);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("text.text_halo_width"))));

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "text.text_box", ev_mods_nil);
    expect(txt->box.enabled);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("text.text_box_fill"))));
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "text.text_box_pad", "0.4");
    expect_near(txt->box.padding, 0.4, 1e-6);

    // 3. Clicking a rail button while inline editing commits and exits inline editing cleanly.
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(6.0, 6.0)), ev_mods_nil);
    expect(editor_text_editing());
    editor_test_press_key(ev_key_home, ev_mods_nil);
    text_test_type_with_keys("!");
    tools_test_click_elem(test_loc_here(), chrome_view_rail, "tool_area", ev_mods_nil);
    expect(!editor_text_editing());
    expect(!chrome_workspace_text_edit());
    expect_eq(session_tool(), session_tool_area);
    expect_str_eq(strbuf_cstr(&map_text_get_c(m, tid)->text), "!Hall Keep");

    // 4. Non-print layer indicator ("GM Notes" on Alt+0 has printable == false).
    chrome_workspace_set_tool(session_tool_text, true);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("text.text_nonprint"))));
    editor_test_press_key('0', ev_mods_alt);
    engine_step();
    const struct map_layer *gm = map_active_layer(m);
    require_not_null(gm);
    expect(!gm->printable);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("text.text_nonprint"))));

    editor_test_end();
    font_sys_set_dirs(nullptr, 0);
}


// -----------------------------------------------------------------------------
// 3. Text regressions: text_content focus retention, multiline preservation,
//    clean single-undo empty add, UTF-8 caret/edit, begin(same_id) & pick commit
// -----------------------------------------------------------------------------

static void t_editor_text_regressions(void)
{
    const struct str empty_dir = {0};
    font_sys_set_dirs(&empty_dir, 0);

    editor_test_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_text, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 1. Clicking text.text_content while inline-editing a brand-new empty label
    //    must keep the label alive and sync live into the canvas draft.
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 5.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->texts.len, 1U));
    map_id tid = lvl->texts.v[0].id;
    expect(editor_text_editing());

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "text.text_content", ev_mods_nil);
    expect(editor_text_editing());
    expect_eq(lvl->texts.len, 1U);
    tools_test_type_str("Tavern Sign");
    expect(editor_text_editing());
    expect_str_eq(editor_text_edit_draft().str, "Tavern Sign");

    // Re-calling editor_text_edit_begin(same_id, ...) preserves uncommitted draft & is_new.
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 5.0)), ev_mods_nil, 1);
    expect(editor_text_editing());
    editor_test_press_key(ev_key_end, ev_mods_nil);
    text_test_type_with_keys("!");
    editor_text_edit_begin(tid, false, false, pt_nil());
    expect_str_eq(editor_text_edit_draft().str, "Tavern Sign!");
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!editor_text_editing());
    expect_str_eq(strbuf_cstr(&map_text_get_c(m, tid)->text), "Tavern Sign!");

    // 2. Empty new-label Esc undoes cleanly without pushing a Delete entry that resurrects it.
    hist_id h_before = hist_current(session_hist());
    tools_test_click_pos(editor_world_to_screen(make_pt(9.0, 9.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->texts.len, 2U));
    expect_ne(hist_current(session_hist()), h_before);
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!editor_text_editing());
    expect_eq(lvl->texts.len, 1U);
    expect_eq(hist_current(session_hist()), h_before);
    session_undo();
    // Undoing from h_before reverts the earlier Edit Text on tid, never resurrecting the deleted label!
    expect_eq(lvl->texts.len, 1U);
    session_redo();

    // 3. UTF-8 multi-byte caret, Backspace, Delete, Ctrl+A, Ctrl+X, Ctrl+V.
    tools_test_click_pos(editor_world_to_screen(make_pt(7.0, 7.0)), ev_mods_nil, 1);
    require(expect_eq(lvl->texts.len, 2U));
    map_id utid = lvl->texts.v[1].id;
    text_test_type_with_keys("A");
    ev_inject_text(0x00E9U);  // 'é' (2 bytes)
    engine_step();
    ev_inject_text(0x1F600U); // '😀' (4 bytes)
    engine_step();
    text_test_type_with_keys("Z");
    expect_str_eq(editor_text_edit_draft().str, "A\xc3\xa9\xf0\x9f\x98\x80Z");

    editor_test_press_key(ev_key_left, ev_mods_nil);
    editor_test_press_key(ev_key_left, ev_mods_nil);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    expect_str_eq(editor_text_edit_draft().str, "A\xf0\x9f\x98\x80Z");
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_str_eq(editor_text_edit_draft().str, "AZ");

    editor_test_press_key('a', ev_mods_ctrl);
    editor_test_press_key('x', ev_mods_ctrl);
    expect_str_eq(editor_text_edit_draft().str, "");
    editor_test_press_key('v', ev_mods_ctrl);
    expect_str_eq(editor_text_edit_draft().str, "AZ");
    editor_test_press_key(ev_key_return, ev_mods_nil);
    text_test_type_with_keys("Line2");
    editor_test_press_key(ev_key_return, ev_mods_ctrl);
    expect_str_eq(strbuf_cstr(&map_text_get_c(m, utid)->text), "AZ\nLine2");

    // 4. Multiline label in Select -> Inspector disables text.text_content and preserves '\n'.
    chrome_workspace_set_tool(session_tool_select, true);
    session_select_set(&utid, 1);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_inspector", ev_mods_nil);

    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_input *content_in = (struct ui_input *) ui_layout_find_id(
            &tp->layout, str_lit("text.text_content"));
    require_not_null(content_in);
    expect(content_in->w.disabled);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "text.text_size", "1.5");
    expect_str_eq(strbuf_cstr(&map_text_get_c(m, utid)->text), "AZ\nLine2");

    // 5. Starting pick mode while inline-editing auto-commits and does not deadlock Esc.
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(5.0, 5.0)), ev_mods_nil);
    expect(editor_text_editing());
    map_id oid = session_add_object(lvl->active_layer, &(struct map_object) {
        .pos = make_pt(12.0, 12.0), .scale = 1.0, .tint = rgba_white(),
    });
    require(expect_ne(oid, map_id_nil));
    chrome_workspace_begin_entity_pick(&oid, 1, asset_kind_object);
    engine_step();
    expect(!editor_text_editing());
    expect(session_pick_active());
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!session_pick_active());

    editor_test_end();
    font_sys_set_dirs(nullptr, 0);
}
