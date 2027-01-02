/* modals_test.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// new_map & prefs modals
// -----------------------------------------------------------------------------

static void t_modals_new_map(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_panels_newmap_XXXXXX");
    require(tmp.ok);

    char cfg_file[PATH_MAX] = {0};
    test_join_path(cfg_file, sizeof(cfg_file), tmp.path, "locus.cfg");

    panels_test_begin();
    session_set_cfg_path(make_str_cstr(cfg_file));
    engine_step();

    // Edit current map first so old history has an undoable step; Create resets to a fresh history tree.
    expect(session_set_map_name(str_lit("Old Dirty Map")));
    expect(hist_can_undo(session_hist()));

    // Open New Map via Locus menu -> New (dirty map triggers Unsaved Changes -> Discard).
    panels_test_click_elem(test_loc_here(), chrome_view_rail, "menu_btn");
    struct rect menu_r = chrome_elem_rect(chrome_view_rail, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    test_chrome_click_pos(make_pos(menu_r.x + menu_r.w / 2, menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h / 2));
    struct rect disc_r = chrome_file_elem(str_lit("discard"));
    require(expect_gt(disc_r.w, 0));
    test_chrome_click_pos(make_pos(disc_r.x + disc_r.w / 2, disc_r.y + disc_r.h / 2));
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal")))));

    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);
    struct ui_input *in_w = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("new_map_w"));
    struct ui_input *in_h = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("new_map_h"));
    struct ui_input *in_pw = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("new_map_paper_w"));
    struct ui_input *in_ph = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("new_map_paper_h"));
    struct ui_input *in_ppi = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("new_map_ppi"));
    struct ui_input *in_scale = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("new_map_cell_scale"));
    struct ui_button *btn_create = (struct ui_button *) ui_layout_find_id(&mp->layout, str_lit("new_map_create"));
    struct ui_button *btn_upd = (struct ui_button *) ui_layout_find_id(&mp->layout, str_lit("new_map_preset_update"));
    struct ui_label *lbl_sum = (struct ui_label *) ui_layout_find_id(&mp->layout, str_lit("new_map_summary"));
    require_not_null(in_w);
    require_not_null(in_h);
    require_not_null(in_pw);
    require_not_null(in_ph);
    require_not_null(in_ppi);
    require_not_null(in_scale);
    require_not_null(btn_create);
    require_not_null(btn_upd);
    require_not_null(lbl_sum);

    // Opens on default ANSI D (Print mode): 24x36 in @ 300 PPI; built-in Update is disabled.
    expect_str_eq(strbuf_cstr(&in_pw->buf), "24");
    expect_str_eq(strbuf_cstr(&in_ph->buf), "36");
    expect(btn_upd->w.disabled);

    // Paper swap flips Portrait -> Landscape (36x24 in); 0.5" chip doubles derived cells to 72x48.
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_paper_swap");
    expect_str_eq(strbuf_cstr(&in_pw->buf), "36");
    expect_str_eq(strbuf_cstr(&in_ph->buf), "24");
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_cell_in_half");
    expect_not_null(strstr(ui_str_str(&lbl_sum->str).str, "72\xc3\x97" "48 cells"));

    // Switching Print -> Grid preserves derived 72x48 cells and swaps PPI chips.
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_mode_grid");
    expect_str_eq(strbuf_cstr(&in_w->buf), "72");
    expect_str_eq(strbuf_cstr(&in_h->buf), "48");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_ppi_100"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_cell_in"))));

    // Switching Cell Scale unit converts the input value (ft -> m -> ft; cells leaves unchanged).
    expect_str_eq(strbuf_cstr(&in_scale->buf), "5");
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_unit");
    struct rect um_r = chrome_elem_rect(chrome_view_new_map, str_lit("menu"));
    require(expect_gt(um_r.w, 0));
    test_chrome_click_pos(make_pos(um_r.x + um_r.w / 2, um_r.y + ui_st.menu.pad.h + 1 * ui_st.menu.row.h + ui_st.menu.row.h / 2)); // m
    expect_str_eq(strbuf_cstr(&in_scale->buf), "1.524");

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_unit");
    um_r = chrome_elem_rect(chrome_view_new_map, str_lit("menu"));
    require(expect_gt(um_r.w, 0));
    test_chrome_click_pos(make_pos(um_r.x + um_r.w / 2, um_r.y + ui_st.menu.pad.h + 4 * ui_st.menu.row.h + ui_st.menu.row.h / 2)); // cells
    expect_str_eq(strbuf_cstr(&in_scale->buf), "1.524");

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_unit");
    um_r = chrome_elem_rect(chrome_view_new_map, str_lit("menu"));
    require(expect_gt(um_r.w, 0));
    test_chrome_click_pos(make_pos(um_r.x + um_r.w / 2, um_r.y + ui_st.menu.pad.h + 1 * ui_st.menu.row.h + ui_st.menu.row.h / 2)); // m
    expect_str_eq(strbuf_cstr(&in_scale->buf), "1.524");

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_unit");
    um_r = chrome_elem_rect(chrome_view_new_map, str_lit("menu"));
    require(expect_gt(um_r.w, 0));
    test_chrome_click_pos(make_pos(um_r.x + um_r.w / 2, um_r.y + ui_st.menu.pad.h + 0 * ui_st.menu.row.h + ui_st.menu.row.h / 2)); // ft
    expect_str_eq(strbuf_cstr(&in_scale->buf), "5");

    // Switching units with tiny positive cell scale (1e-7) preserves positive scale instead of snapping to 0.
    test_chrome_replace_input(chrome_view_new_map, "new_map_cell_scale", "1e-7");
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_unit");
    um_r = chrome_elem_rect(chrome_view_new_map, str_lit("menu"));
    require(expect_gt(um_r.w, 0));
    test_chrome_click_pos(make_pos(um_r.x + um_r.w / 2, um_r.y + ui_st.menu.pad.h + 1 * ui_st.menu.row.h + ui_st.menu.row.h / 2)); // m
    double tiny_scale = 0.0;
    expect(ui_input_get_f64(in_scale, &tiny_scale));
    expect_gt(tiny_scale, 0.0);

    // Select last preset (VTT Dungeon 48x32 @ 100 PPI = item index 12).
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_preset");
    struct rect dd_r = chrome_elem_rect(chrome_view_new_map, str_lit("menu"));
    require(expect_gt(dd_r.w, 0));
    unit y_dungeon = dd_r.y + ui_st.menu.pad.h + 12 * ui_st.menu.row.h + ui_st.menu.row.h / 2;
    test_chrome_click_pos(make_pos(dd_r.x + dd_r.w / 2, y_dungeon));
    expect_str_eq(strbuf_cstr(&in_w->buf), "48");
    expect_str_eq(strbuf_cstr(&in_h->buf), "32");
    expect_str_eq(strbuf_cstr(&in_ppi->buf), "100");
    expect(!btn_create->w.disabled);

    // Inline Save As creates a new user preset; editing enables Update and saves in place.
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_preset_save_as");
    test_chrome_replace_input(chrome_view_new_map, "new_map_preset_name", "My Dungeon");
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_preset_save");
    expect_eq(session_presets()->user.len, 1U);
    expect(btn_upd->w.disabled);

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_ppi_140");
    expect_str_eq(strbuf_cstr(&in_ppi->buf), "140");
    expect(!btn_upd->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_preset_update");
    expect_eq(session_presets()->user.v[0].ppi, 140U);
    expect(btn_upd->w.disabled);

    // Oversized pixel dimension (4000 * 140 > 32768) shows validation error & disables Create.
    test_chrome_replace_input(chrome_view_new_map, "new_map_w", "4000");
    expect(btn_create->w.disabled);
    expect_eq(lbl_sum->s, &ui_st.label.error);

    // Valid custom inputs + Swap W<->H + name -> Create resets map, history, and Map & Grid drawer.
    test_chrome_replace_input(chrome_view_new_map, "new_map_w", "16");
    test_chrome_replace_input(chrome_view_new_map, "new_map_h", "24");
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_swap");
    expect_str_eq(strbuf_cstr(&in_w->buf), "24");
    expect_str_eq(strbuf_cstr(&in_h->buf), "16");
    test_chrome_replace_input(chrome_view_new_map, "new_map_name", "Dungeon Keep");
    expect(!btn_create->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_create");

    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));
    const struct map *m = session_map();
    expect_str_eq(strbuf_cstr(&m->name), "Dungeon Keep");
    expect_eq(m->grid.w, 24U);
    expect_eq(m->grid.h, 16U);
    expect_eq(m->grid.ppi, 140U);
    expect(!hist_can_undo(session_hist()));
    expect_eq(hist_count(session_hist()), 1U);

    // Map & Grid drawer reflects the new map name (both when opened afterward and when already open).
    panels_test_press_key('m', ev_mods_nil);
    engine_step();
    struct rect map_pr = chrome_elem_rect(chrome_view_map, str_lit("panel"));
    require(expect_gt(map_pr.w, 0));
    test_chrome_click_pos(make_pos(map_pr.x + 16, map_pr.y + 12));
    struct ui_panel *map_panel = ui_focus_panel();
    require_not_null(map_panel);
    struct ui_input *map_name = (struct ui_input *) ui_layout_find_id(
            &map_panel->layout, str_lit("map_name"));
    require_not_null(map_name);
    expect_str_eq(strbuf_cstr(&map_name->buf), "Dungeon Keep");
    expect_eq(map_name->scroll_x, 0);

    // Focus map_name in Map & Grid, then create another map via Ctrl+N -> focus clears & name updates.
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_name");
    expect_eq(ui_focus_element(), &map_name->w);
    panels_test_press_key('n', ev_mods_ctrl);
    engine_step();
    struct rect disc_r2 = chrome_file_elem(str_lit("discard"));
    require(expect_gt(disc_r2.w, 0));
    test_chrome_click_pos(make_pos(disc_r2.x + disc_r2.w / 2, disc_r2.y + disc_r2.h / 2));
    test_chrome_replace_input(chrome_view_new_map, "new_map_name", "Emerald Citadel");
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_create");
    engine_step();
    expect_str_eq(strbuf_cstr(&session_map()->name), "Emerald Citadel");
    expect_str_eq(strbuf_cstr(&map_name->buf), "Emerald Citadel");
    expect_null(ui_focus_element());

    panels_test_end();
}

static void t_modals_prefs(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_panels_prefs_XXXXXX");
    require(tmp.ok);

    char cfg_file[PATH_MAX] = {0};
    test_join_path(cfg_file, sizeof(cfg_file), tmp.path, "locus.cfg");

    panels_test_begin();
    session_set_cfg_path(make_str_cstr(cfg_file));
    engine_step();

    // Open Preferences via Locus menu -> lands on General tab (Imperial default).
    panels_test_click_elem(test_loc_here(), chrome_view_rail, "menu_btn");
    struct rect menu_r = chrome_elem_rect(chrome_view_rail, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    unit y_prefs = menu_r.y + ui_st.menu.pad.h + 6 * ui_st.menu.row.h + 2 * ui_st.menu.sep.h +
                   ui_st.menu.row.h / 2;
    test_chrome_click_pos(make_pos(menu_r.x + menu_r.w / 2, y_prefs));
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal")))));
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_units_metric")))));

    // Switch global unit system to Metric and adjust Highlight Tint, Texture Cache, Quality, Draft, Autosave, Map Backups.
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_units_metric");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_quality");
    struct rect lq_menu = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(lq_menu.w, 0));
    // Index 2 = "Medium (0.5x)".
    test_chrome_click_pos(make_pos(lq_menu.x + lq_menu.w / 2,
            lq_menu.y + ui_st.menu.pad.h + 2 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_draft_on");
    expect_eq(session_light_quality(), map_light_quality_auto); // draft until Apply
    expect_eq(session_draft_mode(), map_draft_auto);            // draft until Apply
    expect_eq(session_autosave_sec(), map_prefs_autosave_def_sec);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_autosave");
    struct rect as_menu = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(as_menu.w, 0));
    // Index 4 = "5 min" (300s).
    test_chrome_click_pos(make_pos(as_menu.x + as_menu.w / 2,
            as_menu.y + ui_st.menu.pad.h + 4 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    expect_eq(session_autosave_sec(), map_prefs_autosave_def_sec); // draft until Apply
    expect(session_backup_on_save());
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_backup_on_save");
    expect(session_backup_on_save()); // draft until Apply
    expect(session_nonprint_outline());
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_nonprint_outline");
    expect(session_nonprint_outline()); // draft until Apply

    struct rect tint_r = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_hi_tint.swatch"));
    struct rect cache_r = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_gpu_cache"));
    require(expect_gt(tint_r.w, 0));
    require(expect_gt(cache_r.w, 0));

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_hi_tint.swatch");
    struct rect pop_r = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_hi_tint.popover"));
    require(expect_gt(pop_r.w, 0));
    test_chrome_click_pos(make_pos(pop_r.x + 24, pop_r.y + 24));
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_hi_tint.popover"))));

    ev_inject_mouse(make_pos(cache_r.x + 8, cache_r.y + cache_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(cache_r.x + cache_r.w - 16, cache_r.y + cache_r.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    struct ui_panel *gen_p = ui_focus_panel();
    require_not_null(gen_p);
    struct ui_color *w_tint = (struct ui_color *) ui_layout_find_id(&gen_p->layout, str_lit("prefs_hi_tint"));
    struct ui_slider *w_cache = (struct ui_slider *) ui_layout_find_id(&gen_p->layout, str_lit("prefs_gpu_cache"));
    require_not_null(w_tint);
    require_not_null(w_cache);
    struct rgba picked_tint = ui_color_value(w_tint);
    uint32_t picked_cache = ui_slider_u32(w_cache);
    expect(!rgba_eq(picked_tint, map_default_highlight_tint));
    expect_gt(picked_cache, map_prefs_gpu_cache_def_mb);

    // Switch to Map Presets tab.
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_presets");
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_presets_list")))));

    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);
    struct ui_button *btn_pdel = (struct ui_button *) ui_layout_find_id(&mp->layout, str_lit("prefs_preset_del"));
    struct ui_input *in_pname = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("prefs_preset_name"));
    struct ui_input *in_scale = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("prefs_cell_scale"));
    struct ui_input *in_pw = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("prefs_paper_w"));
    struct ui_input *in_cin = (struct ui_input *) ui_layout_find_id(&mp->layout, str_lit("prefs_cell_in"));
    require_not_null(btn_pdel);
    require_not_null(in_pname);
    require_not_null(in_scale);
    require_not_null(in_pw);
    require_not_null(in_cin);

    // Built-in default preset switches to A1 (Metric: 594x841 mm, 1.5 m, 25 mm) and stays read-only.
    expect(btn_pdel->w.disabled);
    expect(in_pname->w.disabled);
    expect_str_eq(strbuf_cstr(&in_pname->buf), "A1 (23x33)");
    expect_str_eq(strbuf_cstr(&in_pw->buf), "594");
    expect_str_eq(strbuf_cstr(&in_scale->buf), "1.5");
    expect_str_eq(strbuf_cstr(&in_cin->buf), "25");

    // Create a new user preset (seeded from Metric -> 1.5 m), then customize as Grid 32x24 @ 140 PPI.
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_add");
    expect(!btn_pdel->w.disabled);
    expect(!in_pname->w.disabled);
    expect_str_eq(strbuf_cstr(&in_scale->buf), "1.5");
    test_chrome_replace_input(chrome_view_prefs, "prefs_preset_name", "Campaign VTT");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_mode_grid");
    test_chrome_replace_input(chrome_view_prefs, "prefs_w", "32");
    test_chrome_replace_input(chrome_view_prefs, "prefs_h", "24");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_ppi_140");
    test_chrome_replace_input(chrome_view_prefs, "prefs_cell_scale", "10");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_default");

    // Duplicate and then delete the duplicate cleanly.
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_dup");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_del");

    // UTF-8 truncation on long preset duplicate keeps valid UTF-8 and <= map_name_max bytes.
    char utf8_name[map_name_max + 1] = {0};
    memset(utf8_name, 'a', map_name_max - 8U);
    memcpy(utf8_name + (map_name_max - 8U), "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9", 8);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_add");
    test_chrome_replace_input(chrome_view_prefs, "prefs_preset_name", utf8_name);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_dup");
    expect(map_valid_name(ui_input_str(in_pname)));
    expect_le(in_pname->buf.len, map_name_max);
    for (size_t pos = 0; pos < in_pname->buf.len; ) {
        size_t next = str_utf8_next(strbuf_str(&in_pname->buf), pos);
        expect_gt(next, pos);
        const char *it = in_pname->buf.str + pos;
        expect_ne(str_utf8_decode(&it, in_pname->buf.str + in_pname->buf.len),
                  str_utf8_replacement);
        pos = next;
    }
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_dup");
    expect(map_valid_name(ui_input_str(in_pname)));
    expect_le(in_pname->buf.len, map_name_max);
    for (size_t pos = 0; pos < in_pname->buf.len; ) {
        size_t next = str_utf8_next(strbuf_str(&in_pname->buf), pos);
        expect_gt(next, pos);
        const char *it = in_pname->buf.str + pos;
        expect_ne(str_utf8_decode(&it, in_pname->buf.str + in_pname->buf.len),
                  str_utf8_replacement);
        pos = next;
    }
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_del");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_del");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_del");
    // Re-select Campaign VTT (last user preset at index 0) and restore default star.
    struct rect pr_list_r = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_presets_list"));
    test_chrome_click_pos(make_pos(pr_list_r.x + 24, pr_list_r.y + ui_pad_well.h + ui_row_h / 2));

    // Switch to Default Layers tab.
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_layers");
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_layers_list")))));

    struct ui_list *list = (struct ui_list *) ui_layout_find_id(&mp->layout, str_lit("prefs_layers_list"));
    require_not_null(list);
    expect_eq(list->entries.len, 10U);

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_add");
    expect_eq(list->entries.len, 11U);
    test_chrome_replace_input(chrome_view_prefs, "prefs_layer_name", "Fog");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_inf");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_down");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_up");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_del");
    expect_eq(list->entries.len, 10U);

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_reset");
    expect_eq(list->entries.len, 10U);

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_add");
    test_chrome_replace_input(chrome_view_prefs, "prefs_layer_name", "Secret Traps");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));

    expect_eq(session_unit_system(), map_units_metric);
    expect_eq(session_presets()->user.len, 1U);
    expect_str_eq(strbuf_cstr(&session_presets()->default_name), "Campaign VTT");
    expect_eq(session_presets()->user.v[0].w, 32U);
    expect_eq(session_presets()->user.v[0].h, 24U);
    expect_eq(session_presets()->user.v[0].ppi, 140U);
    expect_near(session_presets()->user.v[0].cell.scale, 10.0, 0.001);
    expect_eq(session_default_layers()->len, 11U);
    expect(rgba_eq(session_highlight_tint(), picked_tint));
    expect_eq(session_gpu_cache_mb(), picked_cache);
    expect_eq(session_light_quality(), map_light_quality_medium);
    expect_eq(session_draft_mode(), map_draft_on);
    expect_eq(session_autosave_sec(), 300U);
    expect(!session_backup_on_save());
    expect(!session_nonprint_outline());

    // Verify saved config file reloads identically.
    locus_cleanup(map_preset_cfg_free) struct map_preset_cfg loaded_presets = {0};
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr loaded_layers = {0};
    struct map_prefs_cfg loaded_prefs = {0};
    expect(map_preset_cfg_load(&loaded_presets, make_str_cstr(cfg_file)));
    expect(map_layer_cfg_load(&loaded_layers, make_str_cstr(cfg_file)));
    expect(map_prefs_cfg_load(&loaded_prefs, make_str_cstr(cfg_file)));
    expect(rgba_eq(loaded_prefs.highlight_tint, picked_tint));
    expect_eq(loaded_prefs.gpu_cache_mb, picked_cache);
    expect_eq(loaded_prefs.light_quality, map_light_quality_medium);
    expect_eq(loaded_prefs.draft_mode, map_draft_on);
    expect_eq(loaded_prefs.autosave_sec, 300U);
    expect(!loaded_prefs.backup_on_save);
    expect(!loaded_prefs.nonprint_outline);
    expect_eq(loaded_presets.units, map_units_metric);
    expect_eq(loaded_presets.user.len, 1U);
    expect_str_eq(strbuf_cstr(&loaded_presets.default_name), "Campaign VTT");
    expect_eq(loaded_presets.user.v[0].ppi, 140U);
    expect_near(loaded_presets.user.v[0].cell.scale, 10.0, 0.001);
    expect_eq(loaded_layers.len, 11U);

    // Map & Grid drawer reflects Metric mode: 25mm chip sets cell_in = 25/25.4 in.
    panels_test_press_key('m', ev_mods_nil);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_cell_in_1");
    expect_near(session_map()->grid.cell.in, 25.0 / 25.4, 1e-6);
    panels_test_press_key('m', ev_mods_nil);
    engine_step();

    // Reopen General tab and disable autosave ("Off" = row 0).
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_autosave");
    as_menu = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(as_menu.w, 0));
    test_chrome_click_pos(make_pos(as_menu.x + as_menu.w / 2,
            as_menu.y + ui_st.menu.pad.h + ui_st.menu.row.h / 2));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect_eq(session_autosave_sec(), 0U);

    // Preferences regressions: default user rename preserves [*] across empty clear,
    // deleting blank-named user preset works by index, and unchecking layer_inf with
    // negative text resets layer_h to "1".
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_presets);
    engine_step();
    struct ui_panel *pp2 = ui_focus_panel();
    require_not_null(pp2);
    struct ui_list *pl2 = (struct ui_list *) ui_layout_find_id(&pp2->layout, str_lit("prefs_presets_list"));
    require_not_null(pl2);
    expect_eq(pl2->entries.len, 1U + map_preset_count());
    expect(str_starts_with(strbuf_str(&pl2->entries.v[0].str), str_lit("[*] ")));

    test_chrome_replace_input(chrome_view_prefs, "prefs_preset_name", "");
    test_chrome_replace_input(chrome_view_prefs, "prefs_preset_name", "Renamed Default");
    expect(str_starts_with(strbuf_str(&pl2->entries.v[0].str), str_lit("[*] ")));

    size_t n_before = pl2->entries.len;
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_add");
    expect_eq(pl2->entries.len, n_before + 1U);
    test_chrome_replace_input(chrome_view_prefs, "prefs_preset_name", "");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_del");
    expect_eq(pl2->entries.len, n_before);

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_layers");
    test_chrome_replace_input(chrome_view_prefs, "prefs_layer_height", "-5");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_inf");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_inf");
    struct ui_input *lh_in = (struct ui_input *) ui_layout_find_id(&pp2->layout, str_lit("prefs_layer_height"));
    require_not_null(lh_in);
    expect_str_eq(strbuf_cstr(&lh_in->buf), "1");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_cancel");

    // Opening New Map seeds from default preset (Campaign VTT), and Save As invalid
    // Return preserves error feedback while Paper change preserves Margin.
    hist_mark_saved(session_hist());
    panels_test_press_key('n', ev_mods_ctrl);
    engine_step();
    struct ui_panel *nmp = ui_focus_panel();
    require_not_null(nmp);
    struct ui_input *nm_w = (struct ui_input *) ui_layout_find_id(&nmp->layout, str_lit("new_map_w"));
    struct ui_label *nm_sum = (struct ui_label *) ui_layout_find_id(&nmp->layout, str_lit("new_map_summary"));
    require_not_null(nm_w);
    require_not_null(nm_sum);
    expect_str_eq(strbuf_cstr(&nm_w->buf), "32");

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_preset_save_as");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(nm_sum->s, &ui_st.label.error);
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_preset_cancel");

    // Reopening New Map after Cancel with a previous save_err clears stale error cleanly.
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_preset_save_as");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(nm_sum->s, &ui_st.label.error);
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_cancel");
    panels_test_press_key('n', ev_mods_ctrl);
    engine_step();
    expect_ne(nm_sum->s, &ui_st.label.error);

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_mode_print");
    test_chrome_replace_input(chrome_view_new_map, "new_map_margin", "0.5");
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_paper");
    struct rect pmr = chrome_elem_rect(chrome_view_new_map, str_lit("menu"));
    require(pmr.w > 0 && pmr.h > 0);
    test_chrome_click_pos(make_pos(pmr.x + pmr.w / 2, pmr.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2));
    struct ui_input *nm_m = (struct ui_input *) ui_layout_find_id(&nmp->layout, str_lit("new_map_margin"));
    require_not_null(nm_m);
    double mval = 0.0;
    expect(ui_input_get_f64(nm_m, &mval));
    expect_gt(mval, 0.1);
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_cancel");

    // Overflowing prefs_presets_list and prefs_layers_list scroll added/moved items into view.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_presets);
    engine_step();
    struct ui_panel *pp3 = ui_focus_panel();
    require_not_null(pp3);
    struct ui_list *pl3 = (struct ui_list *) ui_layout_find_id(&pp3->layout, str_lit("prefs_presets_list"));
    struct ui_list *ll3 = (struct ui_list *) ui_layout_find_id(&pp3->layout, str_lit("prefs_layers_list"));
    require_not_null(pl3);
    require_not_null(ll3);

    for (int i = 0; i < 10; ++i)
        panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_add");
    expect_gt(ui_scroll_max_y(&pl3->scroll), 0);
    ui_scroll_to(&pl3->scroll, 0, ui_scroll_max_y(&pl3->scroll));
    expect_gt(pl3->scroll.y.off, 0);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_add");
    size_t sel_p_row = SIZE_MAX;
    for (size_t i = 0; i < pl3->entries.len; ++i) {
        if (pl3->entries.v[i].user == ui_list_selected(pl3)) { sel_p_row = i; break; }
    }
    require(sel_p_row != SIZE_MAX);
    unit py = (unit) sel_p_row * pl3->row_h;
    expect_le(pl3->scroll.y.off, py);
    expect_ge(pl3->scroll.y.off + pl3->scroll.y.view, py + pl3->row_h);

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_layers");
    for (int i = 0; i < 12; ++i)
        panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_add");
    expect_gt(ui_scroll_max_y(&ll3->scroll), 0);
    // Top-most layer is currently selected (row 0); scroll to bottom, then move down until off-screen.
    ui_scroll_to(&ll3->scroll, 0, ui_scroll_max_y(&ll3->scroll));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_down");
    size_t sel_l_row = SIZE_MAX;
    for (size_t i = 0; i < ll3->entries.len; ++i) {
        if (ll3->entries.v[i].user == ui_list_selected(ll3)) { sel_l_row = i; break; }
    }
    require(sel_l_row != SIZE_MAX);
    unit ly = (unit) sel_l_row * ll3->row_h;
    expect_le(ll3->scroll.y.off, ly);
    expect_ge(ll3->scroll.y.off + ll3->scroll.y.view, ly + ll3->row_h);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_cancel");

    panels_test_end();
}

static void t_modals_activate_editor_and_focus_restore(void)
{
    panels_test_begin();
    hist_mark_saved(session_hist());
    engine_step();

    // Focus map_name in Map & Grid drawer and test prefs/new_map focus restoration.
    chrome_show(chrome_view_map);
    engine_step();
    struct rect map_pr = chrome_elem_rect(chrome_view_map, str_lit("panel"));
    test_chrome_click_pos(make_pos(map_pr.x + 16, map_pr.y + 12));
    struct ui_panel *map_p = ui_focus_panel();
    require_not_null(map_p);
    struct ui_input *map_name = (struct ui_input *) ui_layout_find_id(&map_p->layout, str_lit("map_name"));
    require_not_null(map_name);

    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_name");
    expect_eq(ui_focus_panel(), map_p);
    expect_eq(ui_focus_element(), &map_name->w);

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_presets);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_presets_list"))));
    expect_ne(ui_focus_panel(), map_p);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_cancel");
    expect_eq(ui_focus_panel(), map_p);
    expect_eq(ui_focus_element(), &map_name->w);

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_layers);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_layers_list"))));
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(ui_focus_panel(), map_p);
    expect_eq(ui_focus_element(), &map_name->w);

    chrome_show(chrome_view_new_map);
    engine_step();
    expect(ui_focus_is_text_input());
    expect_ne(ui_focus_panel(), map_p);
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_cancel");
    expect_eq(ui_focus_panel(), map_p);
    expect_eq(ui_focus_element(), &map_name->w);

    // Pressing Ctrl+N while chrome_slot_back is nil opens first-class
    // chrome_view_new_map without forcing chrome_slot_back open until Create.
    chrome_hide(chrome_view_editor);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_nil);

    panels_test_press_key('n', ev_mods_ctrl);
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_nil);
    expect(ui_overlay_has_modal());
    struct rect nm_r = chrome_elem_rect(chrome_view_new_map, str_lit("modal"));
    expect(!rect_is_nil(nm_r));
    const struct ui_panel *fp = ui_focus_panel();
    require_not_null(fp);
    expect(rect_eq(fp->w.r, nm_r));

    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_overlay_has_modal());
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_nil);

    // Creating a map from chrome_view_new_map while back is nil switches to chrome_view_editor.
    panels_test_press_key('n', ev_mods_ctrl);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_create");
    expect(!ui_overlay_has_modal());
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_editor);

    // Opening Preferences while chrome_slot_back is nil works independently as a first-class modal.
    chrome_hide(chrome_view_editor);
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_nil);
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_presets);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_back), chrome_view_nil);
    expect(ui_overlay_has_modal());
    struct rect pr_r = chrome_elem_rect(chrome_view_prefs, str_lit("modal"));
    expect(!rect_is_nil(pr_r));
    fp = ui_focus_panel();
    require_not_null(fp);
    expect(rect_eq(fp->w.r, pr_r));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_presets_list"))));

    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_overlay_has_modal());

    // Hiding rail while its Locus menu is open must dismiss the popup overlay.
    panels_test_click_elem(test_loc_here(), chrome_view_rail, "menu_btn");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("menu"))));
    expect(ui_overlay_active());
    chrome_hide(chrome_view_rail);
    expect(!ui_overlay_active());

    panels_test_end();
}

static void t_modals_new_map_reset_on_reopen(void)
{
    panels_test_begin_rect(make_rect(0, 0, 640, 430));
    hist_mark_saved(session_hist());
    engine_step();

    panels_test_press_key('n', ev_mods_ctrl);
    engine_step();

    struct rect r0 = chrome_elem_rect(chrome_view_new_map, str_lit("modal"));
    require(!rect_is_nil(r0));
    expect_eq(r0.w, 480);
    expect_eq(r0.x, (640 - r0.w) / 2);
    expect_eq(r0.y, (430 - r0.h) / 2);

    struct rect paper_r0 = chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper"));
    struct rect grid_r0 = chrome_elem_rect(chrome_view_new_map, str_lit("new_map_mode_grid"));
    require(!rect_is_nil(paper_r0));
    require(!rect_is_nil(grid_r0));

    // Resize width, switch modes, open inline Save As, and scroll down -> Escape resets all on reopen.
    ev_inject_mouse(make_pos(r0.x + r0.w, r0.y + r0.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(r0.x + r0.w - 40, r0.y + r0.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect resized = chrome_elem_rect(chrome_view_new_map, str_lit("modal"));
    expect_lt(resized.w, r0.w);

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_preset_save_as");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_preset_save"))));

    ev_inject_mouse(make_pos(resized.x + resized.w / 2, resized.y + resized.h / 2), true);
    ev_inject_scroll(0.0, -6.0);
    engine_step();
    expect_lt(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper")).y, paper_r0.y);

    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_preset_save"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));

    panels_test_press_key('n', ev_mods_ctrl);
    engine_step();
    expect(rect_eq(chrome_elem_rect(chrome_view_new_map, str_lit("modal")), r0));
    expect(rect_eq(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper")), paper_r0));
    expect(rect_eq(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_mode_grid")), grid_r0));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_preset_save"))));

    // Scrolling & switching to Grid mode then closing via Cancel also restores center/size/scroll.
    ev_inject_mouse(make_pos(r0.x + r0.w / 2, r0.y + r0.h / 2), true);
    ev_inject_scroll(0.0, -4.0);
    engine_step();
    expect_lt(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper")).y, paper_r0.y);

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_mode_grid");
    struct rect grid_modal = chrome_elem_rect(chrome_view_new_map, str_lit("modal"));
    expect_lt(grid_modal.h, r0.h);

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_cancel");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));

    chrome_show(chrome_view_new_map);
    engine_step();
    expect(rect_eq(chrome_elem_rect(chrome_view_new_map, str_lit("modal")), r0));
    expect(rect_eq(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper")), paper_r0));

    // Clicking the original grid mode chip coordinate hits grid mode cleanly (never scrolled paper).
    test_chrome_click_pos(make_pos(grid_r0.x + grid_r0.w / 2, grid_r0.y + grid_r0.h / 2));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("menu"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper"))));

    // Closing via chrome_hide resets scrolled/resized Print mode cleanly as well.
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_mode_print");
    ev_inject_mouse(make_pos(r0.x + r0.w / 2, r0.y + r0.h / 2), true);
    ev_inject_scroll(0.0, -4.0);
    engine_step();
    expect_lt(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper")).y, paper_r0.y);
    chrome_hide(chrome_view_new_map);

    chrome_show(chrome_view_new_map);
    engine_step();
    expect(rect_eq(chrome_elem_rect(chrome_view_new_map, str_lit("modal")), r0));
    expect(rect_eq(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper")), paper_r0));

    panels_test_end();
}

static void t_modals_grid_form_id_prefix(void)
{
    panels_test_begin();

    struct ui_panel *p = chrome_drawer_alloc("Grid Form Prefix", ui_panel_edge_right, 300, 220, 420);
    struct panels_grid_form f = {0};
    panels_grid_form_init(&f, (struct panels_grid_form_opts) {
        .has_sizing = true,
        .live_edit = false,
    });

    ui_layout_build(p) {
        ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .id_prefix = "custom_") {
            panels_grid_form_build(&f, &p->layout, 96);
        }
    }

    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_cfg_resolve_default(session_presets());
    panels_grid_form_load_preset(&f, &def);
    ui_panel_show(p);
    ui_panel_solve(p, make_rect(0, 0, 300, 500));

    static const char *const prefixed[] = {
        "custom_mode_grid", "custom_mode_print", "custom_paper",
        "custom_grid_kind", "custom_cell_scale", "custom_ppi",
    };
    for (size_t i = 0; i < array_len(prefixed); ++i) {
        struct rect r = ui_panel_elem(p, make_str_cstr(prefixed[i]));
        expect_gt(r.w, 0);
        expect_gt(r.h, 0);
    }

    expect(rect_is_nil(ui_panel_elem(p, str_lit("grid_kind"))));
    expect(rect_is_nil(ui_panel_elem(p, str_lit("ppi"))));

    ui_panel_free(p);
    panels_test_end();
}

static void t_modals_grid_form_chip_after_focused_input(void)
{
    panels_test_begin();

    struct ui_panel *p = chrome_drawer_alloc("Grid Form Chip", ui_panel_edge_right, 340, 240, 460);
    struct panels_grid_form f = {0};
    panels_grid_form_init(&f, (struct panels_grid_form_opts) {
        .has_sizing = true,
        .live_edit = true,
    });
    ui_layout_build(p) { panels_grid_form_build(&f, &p->layout, 96); }

    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_cfg_resolve_default(session_presets());
    panels_grid_form_load_preset(&f, &def);
    ui_panel_show(p);
    ui_panel_render(p, make_rect(0, 0, 340, 500));
    render_clear();

    // Focus cell_in and poll once so was_focused latches, then click 0.5" chip.
    ui_input_focus(&f.ui.cell.in);
    expect_eq(panels_grid_form_event(&f), panels_grid_ev_none);
    expect(f.ui.cell.in.was_focused);

    struct rect chip_r = f.ui.cell.in_half.w.r;
    struct pos chip_mid = make_pos(chip_r.x + chip_r.w / 2, chip_r.y + chip_r.h / 2);
    ev_inject_mouse(chip_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) panels_grid_form_event(&f);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    uint32_t ev = panels_grid_form_event(&f);
    expect(ev & panels_grid_ev_cell_in);
    expect(ev & panels_grid_ev_discrete);
    expect(!(ev & panels_grid_ev_blur_in));
    expect(!f.ui.cell.in.was_focused);
    expect_ne(ui_focus_element(), &f.ui.cell.in.w);
    ev_inject_reset();
    expect_eq(panels_grid_form_event(&f), panels_grid_ev_none);

    // Focus ppi and poll once so was_focused latches, then click 300 PPI chip.
    ui_input_focus(&f.ui.ppi.input);
    expect_eq(panels_grid_form_event(&f), panels_grid_ev_none);
    expect(f.ui.ppi.input.was_focused);

    struct rect ppi_r = f.ui.ppi.p300.w.r;
    struct pos ppi_mid = make_pos(ppi_r.x + ppi_r.w / 2, ppi_r.y + ppi_r.h / 2);
    ev_inject_mouse(ppi_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    (void) panels_grid_form_event(&f);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ev = panels_grid_form_event(&f);
    expect(ev & panels_grid_ev_ppi);
    expect(ev & panels_grid_ev_discrete);
    expect(!(ev & panels_grid_ev_blur_ppi));
    expect(!f.ui.ppi.input.was_focused);
    expect_ne(ui_focus_element(), &f.ui.ppi.input.w);
    ev_inject_reset();
    expect_eq(panels_grid_form_event(&f), panels_grid_ev_none);

    ui_panel_free(p);
    panels_test_end();
}

static void t_modals_prefs_save_failure_stays_open(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_panels_prefs_fail_XXXXXX");
    require(tmp.ok);

    // Point cfg_path at the directory itself so file_stat_regular() / write fails.
    panels_test_begin();
    session_set_cfg_path(make_str_cstr(tmp.path));
    engine_step();

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    require(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));

    struct ui_panel *pp = ui_focus_panel();
    require_not_null(pp);
    struct ui_label *err_lbl = (struct ui_label *) ui_layout_find_id(&pp->layout, str_lit("prefs_error"));
    require_not_null(err_lbl);

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_units_metric");
    test_stderr_clear();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    test_stderr_clear();

    // Modal stays open with an error message on immediate and subsequent frames; session unchanged.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));
    expect_gt(ui_str_str(&err_lbl->str).len, 0U);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));
    expect_gt(ui_str_str(&err_lbl->str).len, 0U);

    expect_eq(session_unit_system(), map_units_imperial);
    expect_eq(session_presets()->user.len, 0U);
    expect_eq(session_default_layers()->len, 10U);

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_cancel");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));

    panels_test_end();
}

static void t_modals_prefs_lights(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_panels_prefs_lights_XXXXXX");
    require(tmp.ok);

    char cfg_file[PATH_MAX] = {0};
    test_join_path(cfg_file, sizeof(cfg_file), tmp.path, "locus.cfg");

    panels_test_begin();
    session_set_cfg_path(make_str_cstr(cfg_file));
    engine_step();

    // General tab Lighting Quality & Draft toggle switch cleanly and save.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_draft_off");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect_eq(session_draft_mode(), map_draft_off);

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_draft_auto");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect_eq(session_draft_mode(), map_draft_auto);

    // Open Lighting Presets tab directly.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_light_presets);
    engine_step();
    struct ui_panel *pp = ui_focus_panel();
    require_not_null(pp);

    struct ui_list *llist = (struct ui_list *) ui_layout_find_id(&pp->layout, str_lit("prefs_lights_list"));
    struct ui_input *lname = (struct ui_input *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_name"));
    struct ui_button *bdel = (struct ui_button *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_del"));
    struct ui_button *bdup = (struct ui_button *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_dup"));
    struct ui_button *bdef = (struct ui_button *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_default"));
    struct ui_button *bapply = (struct ui_button *) ui_layout_find_id(&pp->layout, str_lit("prefs_apply"));
    struct ui_checkbox *sun_on = (struct ui_checkbox *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_sun_on"));
    struct ui_checkbox *hard_walls = (struct ui_checkbox *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_hard_walls"));
    struct ui_checkbox *obj_shadows = (struct ui_checkbox *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_obj_shadows"));
    struct ui_checkbox *smooth_objs = (struct ui_checkbox *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_smooth_objs"));
    struct ui_checkbox *soft_objs = (struct ui_checkbox *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_soft_objs"));
    struct ui_checkbox *denoise = (struct ui_checkbox *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_denoise"));
    struct ui_checkbox *ao_on = (struct ui_checkbox *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_ao_on"));
    struct ui_slider *ao_rad = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_ao_radius"));
    struct ui_slider *ao_str = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_ao_strength"));
    struct ui_color *out_col = (struct ui_color *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_out_color"));
    struct ui_color *in_col = (struct ui_color *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_in_color"));
    struct ui_color *sun_col = (struct ui_color *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_sun_color"));
    struct ui_slider *sun_indoor = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_sun_indoor"));
    struct ui_slider *sun_elev = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_sun_elevation"));
    struct ui_slider *sun_az = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_sun_azimuth"));
    struct ui_slider *sun_soft = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_sun_softness"));
    struct ui_slider *out_int = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_out_intensity"));
    struct ui_slider *in_int = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_in_intensity"));
    struct ui_slider *sun_int = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_sun_intensity"));
    struct ui_slider *grade_exp = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_exposure"));
    struct ui_slider *grade_knee = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_knee"));
    struct ui_slider *grade_desat = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_shadow_desat"));
    struct ui_slider *grade_floor = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_shadow_floor"));
    struct ui_dropdown *grade_bands = (struct ui_dropdown *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_style_bands"));
    struct ui_dropdown *grade_scope = (struct ui_dropdown *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_band_scope"));
    struct ui_slider *grade_soft = (struct ui_slider *) ui_layout_find_id(&pp->layout, str_lit("prefs_light_band_soft"));
    require_not_null(llist);
    require_not_null(lname);
    require_not_null(bdel);
    require_not_null(bdup);
    require_not_null(bdef);
    require_not_null(bapply);
    require_not_null(sun_on);
    require_not_null(hard_walls);
    require_not_null(obj_shadows);
    require_not_null(smooth_objs);
    require_not_null(soft_objs);
    require_not_null(denoise);
    require_not_null(ao_on);
    require_not_null(ao_rad);
    require_not_null(ao_str);
    require_not_null(out_col);
    require_not_null(in_col);
    require_not_null(sun_col);
    require_not_null(sun_indoor);
    require_not_null(sun_elev);
    require_not_null(sun_az);
    require_not_null(sun_soft);
    require_not_null(out_int);
    require_not_null(in_int);
    require_not_null(sun_int);
    require_not_null(grade_exp);
    require_not_null(grade_knee);
    require_not_null(grade_desat);
    require_not_null(grade_floor);
    require_not_null(grade_bands);
    require_not_null(grade_scope);
    require_not_null(grade_soft);

    expect_near(out_int->max, (double) map_light_max_intensity, 1e-6);
    expect_near(in_int->max, (double) map_light_max_intensity, 1e-6);
    expect_near(sun_int->max, (double) map_light_max_intensity, 1e-6);
    expect_near(sun_soft->max, 45.0, 1e-6);

    // 5 built-ins are listed, read-only, and Day is initially default.
    expect_eq(llist->entries.len, map_light_preset_count());
    expect(lname->w.disabled);
    expect(bdel->w.disabled);
    expect(sun_on->w.disabled);
    expect(smooth_objs->w.disabled);
    expect(soft_objs->w.disabled);
    expect(denoise->w.disabled);
    expect(grade_exp->w.disabled);
    expect(grade_knee->w.disabled);
    expect(grade_desat->w.disabled);
    expect(grade_floor->w.disabled);
    expect(grade_bands->w.disabled);
    expect(!bdup->w.disabled);
    expect(bdef->w.disabled); // already default

    // Selecting Night enables Set Default but keeps inputs disabled.
    struct rect lr = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_lights_list"));
    test_chrome_click_pos(make_pos(lr.x + 24, lr.y + ui_pad_well.h + 3 * llist->row_h + llist->row_h / 2));
    expect_str_eq(strbuf_cstr(&lname->buf), "Night");
    expect(lname->w.disabled);
    expect(!bdef->w.disabled);

    // Duplicate Night -> edits enabled; test name collision / empty validation.
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_dup");
    expect_eq(llist->entries.len, map_light_preset_count() + 1U);
    expect(!lname->w.disabled);
    expect(!bdel->w.disabled);

    test_chrome_replace_input(chrome_view_prefs, "prefs_light_name", "Dawn");
    expect(bapply->w.disabled);
    test_chrome_replace_input(chrome_view_prefs, "prefs_light_name", "");
    expect(bapply->w.disabled);
    test_chrome_replace_input(chrome_view_prefs, "prefs_light_name", "Moonlit Cavern");
    expect(!bapply->w.disabled);

    // Verify disabled gating on Out/In ambient toggles, then drag out_intensity up to 8.0.
    expect(!out_col->w.disabled && !out_int->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_out_on");
    expect(out_col->w.disabled && out_int->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_out_on");
    expect(!out_col->w.disabled && !out_int->w.disabled);

    expect(!in_col->w.disabled && !in_int->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_in_on");
    expect(in_col->w.disabled && in_int->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_in_on");
    expect(!in_col->w.disabled && !in_int->w.disabled);

    struct rect out_r = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_light_out_intensity"));
    require(expect_gt(out_r.w, 0));
    ev_inject_mouse(make_pos(out_r.x + 8, out_r.y + out_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(out_r.x + out_r.w - 4, out_r.y + out_r.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_gt(ui_slider_value(out_int), 6.0);

    // Scroll right-hand pane slightly down so Sun controls are in view; verify Sun gating + 360->0 wrap.
    ev_inject_mouse(make_pos(out_r.x + out_r.w / 2, out_r.y + out_r.h / 2), true);
    for (int i = 0; i < 3; ++i)
        ev_inject_scroll(0.0, -4.0);
    engine_step();

    expect(!sun_col->w.disabled && !sun_int->w.disabled && !sun_indoor->w.disabled &&
           !sun_az->w.disabled && !sun_elev->w.disabled && !sun_soft->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_sun_on");
    expect(sun_col->w.disabled && sun_int->w.disabled && sun_indoor->w.disabled &&
           sun_az->w.disabled && sun_elev->w.disabled && sun_soft->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_sun_on");
    expect(!sun_col->w.disabled && !sun_int->w.disabled && !sun_indoor->w.disabled &&
           !sun_az->w.disabled && !sun_elev->w.disabled && !sun_soft->w.disabled);

    struct rect az_r = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_light_sun_azimuth"));
    require(expect_gt(az_r.w, 0));
    ev_inject_mouse(make_pos(az_r.x + 8, az_r.y + az_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(az_r.x + az_r.w + 16, az_r.y + az_r.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_near(ui_slider_value(sun_az), 0.0, 1e-6);

    // Scroll right-hand pane further down so Shadows & Contact AO widgets are in view.
    ev_inject_mouse(make_pos(az_r.x + az_r.w / 2, az_r.y + az_r.h / 2), true);
    for (int i = 0; i < 2; ++i)
        ev_inject_scroll(0.0, -4.0);
    engine_step();
    expect(!smooth_objs->w.disabled);
    expect(!soft_objs->w.disabled);
    expect(!denoise->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_smooth_objs");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_soft_objs");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_denoise");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_obj_shadows");
    expect(smooth_objs->w.disabled);
    expect(soft_objs->w.disabled);
    expect(!denoise->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_obj_shadows");
    expect(!smooth_objs->w.disabled);
    expect(!soft_objs->w.disabled);
    expect(!ao_rad->w.disabled && !ao_str->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_ao_on");
    expect(ao_rad->w.disabled && ao_str->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_default");

    // Scroll down to Tone & Style and pick 3 Bands.
    struct rect ao_r = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_light_ao_on"));
    require(expect_gt(ao_r.w, 0));
    ev_inject_mouse(make_pos(ao_r.x + 8, ao_r.y + ao_r.h / 2), true);
    for (int i = 0; i < 8; ++i)
        ev_inject_scroll(0.0, -4.0);
    engine_step();
    expect(!grade_exp->w.disabled);
    expect(!grade_bands->w.disabled);
    expect(grade_scope->w.disabled);
    expect(!grade_soft->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_style_bands");
    struct rect bm = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(bm.w, 0));
    // Index 2 ("3 Bands"): row 0 = Off, row 1 = 2 Bands, row 2 = 3 Bands.
    test_chrome_click_pos(make_pos(bm.x + 24, bm.y + 8 + 2 * 24 + 12));
    expect_eq(ui_dropdown_selected(grade_bands), 3U);
    expect(!grade_scope->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_band_scope");
    struct rect sm = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(sm.w, 0));
    // Index 1 ("Indoors"): row 0 = All, row 1 = Indoors, row 2 = Local Lights.
    test_chrome_click_pos(make_pos(sm.x + 24, sm.y + 8 + 1 * 24 + 12));
    expect_eq(ui_dropdown_selected(grade_scope), 2U);

    // Add a second user preset and delete it cleanly; check duplicate name conflict too.
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_add");
    expect_eq(llist->entries.len, map_light_preset_count() + 2U);
    test_chrome_replace_input(chrome_view_prefs, "prefs_light_name", "Moonlit Cavern");
    expect(bapply->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_del");
    expect_eq(llist->entries.len, map_light_preset_count() + 1U);
    expect(!bapply->w.disabled);

    // Apply and verify session + cfg persistence round-trip.
    double saved_out_int = ui_slider_value(out_int);
    bool saved_ao = ui_checkbox_checked(ao_on);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));

    expect_eq(session_light_presets()->user.len, 1U);
    expect_str_eq(strbuf_cstr(&session_light_presets()->default_name), "Moonlit Cavern");
    expect_near(session_light_presets()->user.v[0].env.ambient.out.intensity, saved_out_int, 0.05);
    expect_near((double) session_light_presets()->user.v[0].env.sun.azimuth, 0.0, 1e-6);
    expect_eq(session_light_presets()->user.v[0].env.ao.enabled, saved_ao);
    expect(!session_light_presets()->user.v[0].env.shadows.smooth_obj_edges);
    expect(!session_light_presets()->user.v[0].env.shadows.soft_obj_shadows);
    expect(session_light_presets()->user.v[0].env.shadows.denoise_shadows);
    expect_eq(session_light_presets()->user.v[0].env.grade.bands, 3U);
    expect_eq(session_light_presets()->user.v[0].env.grade.scope, map_light_bands_indoors);

    locus_cleanup(map_light_preset_cfg_free) struct map_light_preset_cfg loaded = {0};
    expect(map_light_preset_cfg_load(&loaded, make_str_cstr(cfg_file)));
    expect_eq(loaded.user.len, 1U);
    expect_str_eq(strbuf_cstr(&loaded.default_name), "Moonlit Cavern");
    expect_str_eq(strbuf_cstr(&loaded.user.v[0].name), "Moonlit Cavern");
    expect_near(loaded.user.v[0].env.ambient.out.intensity, saved_out_int, 0.05);
    expect_near((double) loaded.user.v[0].env.sun.azimuth, 0.0, 1e-6);
    expect_eq(loaded.user.v[0].env.ao.enabled, saved_ao);
    expect_eq(loaded.user.v[0].env.grade.bands, 3U);

    // Newly added level picks up the new default lighting preset!
    map_id new_lvl = session_add_level(str_lit("Underdark"), -1);
    require(expect_ne(new_lvl, map_id_nil));
    const struct map_level *ul = map_level_c(session_map(), new_lvl);
    require_not_null(ul);
    expect_near(ul->lighting.ambient.out.intensity, saved_out_int, 0.05);
    expect_eq(ul->lighting.ao.enabled, saved_ao);
    expect_eq(ul->lighting.grade.bands, 3U);

    // Cancel discards draft quality/draft & light_presets changes.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_draft_on");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_lights");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_light_add");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_cancel");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));
    expect_eq(session_draft_mode(), map_draft_auto);
    expect_eq(session_light_presets()->user.len, 1U);

    panels_test_end();
}

static bool modals_mock_level_render(
        void *, const struct map *, map_id,
        struct bbox, struct dim px,
        bool, bool, bool, struct image *out)
{
    if (px.w <= 0 || px.h <= 0) return false;
    *out = image_new((uint32_t) px.w, (uint32_t) px.h);
    if (image_is_nil(*out)) return false;
    size_t n = (size_t) out->w * (size_t) out->h;
    struct rgba c = make_rgba(0x40, 0x60, 0x80, 0xFF);
    for (size_t i = 0; i < n; ++i) out->px[i] = c;
    return true;
}

static void t_modals_export(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_panels_export_XXXXXX");
    require(tmp.ok);

    char cfg_file[PATH_MAX] = {0};
    test_join_path(cfg_file, sizeof(cfg_file), tmp.path, "locus.cfg");

    // 1. Non-GL test: modal open/close, tabs, presets, tiling, size-cap rec, Manage jump, no-GL guard.
    panels_test_begin();
    session_set_cfg_path(make_str_cstr(cfg_file));
    expect(session_set_map_name(str_lit("Export Keep")));
    engine_step();

    // Open via Ctrl+E shortcut.
    panels_test_press_key('e', ev_mods_ctrl);
    require(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("modal"))));

    struct ui_panel *ep = ui_focus_panel();
    require_not_null(ep);
    struct ui_label *sum = (struct ui_label *) ui_layout_find_id(&ep->layout, str_lit("export_summary"));
    struct ui_checkbox *tile_en = (struct ui_checkbox *) ui_layout_find_id(&ep->layout, str_lit("export_tile_en"));
    struct ui_dropdown *format = (struct ui_dropdown *) ui_layout_find_id(&ep->layout, str_lit("export_format"));
    struct ui_input *ppi = (struct ui_input *) ui_layout_find_id(&ep->layout, str_lit("export_ppi"));
    struct ui_button *ppi_match = (struct ui_button *) ui_layout_find_id(&ep->layout, str_lit("export_ppi_match"));
    struct ui_input *cell_in = (struct ui_input *) ui_layout_find_id(&ep->layout, str_lit("export_cell_in"));
    struct ui_button *cell_match = (struct ui_button *) ui_layout_find_id(&ep->layout, str_lit("export_cell_match"));
    struct ui_button *go = (struct ui_button *) ui_layout_find_id(&ep->layout, str_lit("export_go"));
    require_not_null(sum);
    require_not_null(tile_en);
    require_not_null(format);
    require_not_null(ppi);
    require_not_null(ppi_match);
    require_not_null(cell_in);
    require_not_null(cell_match);
    require_not_null(go);

    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_preview"))));
    expect(!ui_checkbox_checked(tile_en));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_quality"))));
    expect_not_null(strstr(ui_str_str(&sum->str).str, "1 image"));

    // Print (Match Map) checks both Match Map chips and shows resolved map values in disabled inputs.
    expect(ui_button_checked(ppi_match));
    expect(ppi->w.disabled);
    expect_str_eq(strbuf_cstr(&ppi->buf), "300");
    expect(ui_button_checked(cell_match));
    expect(cell_in->w.disabled);
    expect_str_eq(strbuf_cstr(&cell_in->buf), "1");

    // Clicking 0.5" chip switches Cell Size to override, and clicking Match Map restores inheritance.
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_cell_half");
    expect(!ui_button_checked(cell_match));
    expect(!cell_in->w.disabled);
    expect_str_eq(strbuf_cstr(&cell_in->buf), "0.5");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_cell_match");
    expect(ui_button_checked(cell_match));
    expect(cell_in->w.disabled);
    expect_str_eq(strbuf_cstr(&cell_in->buf), "1");

    // Select built-in Letter Tiled preset (index 1) -> enables tiling.
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_preset");
    struct rect pmenu0 = chrome_elem_rect(chrome_view_export, str_lit("menu"));
    require(expect_gt(pmenu0.w, 0));
    test_chrome_click_pos(make_pos(pmenu0.x + 24, pmenu0.y + ui_st.menu.pad.h + 1 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    expect(ui_checkbox_checked(tile_en));
    expect_not_null(strstr(ui_str_str(&sum->str).str, "sheets"));

    // Select built-in VTT WebP preset (index 3).
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_preset");
    struct rect pmenu = chrome_elem_rect(chrome_view_export, str_lit("menu"));
    require(expect_gt(pmenu.w, 0));
    test_chrome_click_pos(make_pos(pmenu.x + 24, pmenu.y + ui_st.menu.pad.h + 3 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    expect(!ui_checkbox_checked(tile_en));
    expect_eq(ui_dropdown_selected(format), (uint64_t) image_format_webp);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_quality"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_lossless"))));
    expect_str_eq(strbuf_cstr(&ppi->buf), "100");
    expect_not_null(strstr(ui_str_str(&sum->str).str, "1 image"));

    // Toggle tiled sheets on, switch paper to Letter then Custom, verify custom W/H appear.
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_tile_en");
    expect(ui_checkbox_checked(tile_en));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_custom_w"))));

    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_paper");
    struct rect pap_m = chrome_elem_rect(chrome_view_export, str_lit("menu"));
    require(expect_gt(pap_m.w, 0));
    // Custom is last item (index 9).
    test_chrome_click_pos(make_pos(pap_m.x + 24, pap_m.y + ui_st.menu.pad.h + 9 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_custom_w"))));
    test_chrome_replace_input(chrome_view_export, "export_custom_w", "10");
    test_chrome_replace_input(chrome_view_export, "export_custom_h", "12");

    // Inline Save preset row: Escape closes only the inline row (keeps Export modal open),
    // and OK creates a user preset in session_export_presets().
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_preset_save");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_preset_name"))));
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("modal"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_preset_name"))));

    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_preset_save");
    test_chrome_replace_input(chrome_view_export, "export_preset_name", "Tabletop Custom");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_preset_save_ok");
    expect_eq(session_export_presets()->user.len, 1U);
    expect_str_eq(strbuf_cstr(&session_export_presets()->user.v[0].name), "Tabletop Custom");

    // Size cap recommendation banner: lossy quality-only drop auto-tunes on export (hides Apply),
    // while tighter cap requiring PPI/format drop shows Apply Recommended and clears over_cap.
    test_chrome_replace_input(chrome_view_export, "export_ppi", "300");
    struct rect ppi_r = chrome_elem_rect(chrome_view_export, str_lit("export_ppi"));
    ev_inject_mouse(make_pos(ppi_r.x + ppi_r.w / 2, ppi_r.y + ppi_r.h / 2), true);
    for (int i = 0; i < 8; ++i) ev_inject_scroll(0.0, -4.0);
    engine_step();
    test_chrome_replace_input(chrome_view_export, "export_max_mb", "0.55");
    struct ui_label *rec_try = (struct ui_label *) ui_layout_find_id(&ep->layout, str_lit("export_rec_try"));
    require_not_null(rec_try);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_rec_try"))));
    expect(str_contains(ui_str_str(&rec_try->str), str_lit("auto-tune")));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_apply_rec"))));

    test_chrome_replace_input(chrome_view_export, "export_max_mb", "0.2");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_apply_rec"))));
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_apply_rec");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_apply_rec"))));

    // Clicking Export... without GL/renderer logs error cleanly without crashing.
    test_stderr_clear();
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_go");
    expect(chrome_status_log_active());
    test_stderr_clear();

    // Switch to Map File tab; footer Export... hides while inline Portable/DD CTAs appear.
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_tab_files");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_go"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_portable_go"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_dd_go"))));
    struct ui_button *pgo = (struct ui_button *) ui_layout_find_id(
            &ep->layout, str_lit("export_portable_go"));
    struct ui_button *dgo = (struct ui_button *) ui_layout_find_id(
            &ep->layout, str_lit("export_dd_go"));
    require_not_null(pgo);
    require_not_null(dgo);
    expect(!pgo->w.disabled);
    expect(!dgo->w.disabled);

    // Switch back to Print / Image, scroll back to top, and jump to Preferences -> Export Presets via Manage...
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_tab_print");
    struct rect ppi_r2 = chrome_elem_rect(chrome_view_export, str_lit("export_ppi"));
    ev_inject_mouse(make_pos(ppi_r2.x + ppi_r2.w / 2, ppi_r2.y + ppi_r2.h / 2), true);
    for (int i = 0; i < 8; ++i) ev_inject_scroll(0.0, 4.0);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_preset_manage");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("modal"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_exp_list"))));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_cancel");

    panels_test_end();

    // 2. Headless GL test: frame-paced tiled Print export + Cancel + Portable .locus export.
    panels_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });
    session_set_cfg_path(make_str_cstr(cfg_file));
    chrome_set_level_renderer(modals_mock_level_render, nullptr);
    expect(session_set_map_name(str_lit("Headless Export")));
    char orig_path[PATH_MAX] = {0};
    test_join_path(orig_path, sizeof(orig_path), tmp.path, "original.locus");
    session_set_file_path(make_str_cstr(orig_path));
    engine_step();

    // Portable .locus export does NOT overwrite session_file_path() or clear session_dirty(),
    // and preserves a linked export preset even before the user edits print options.
    session_set_map_export_preset(str_lit("vtt-webp"));
    expect(session_dirty());
    panels_test_press_key('e', ev_mods_ctrl);
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_tab_files");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_portable_go");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("file_dialog"))));

    test_chrome_replace_input(chrome_view_export, "file_dialog.path", tmp.path);
    panels_test_press_key(ev_key_return, ev_mods_nil);
    test_chrome_replace_input(chrome_view_export, "file_dialog.filename", "keep_portable.locus");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "file_dialog.ok");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("file_dialog"))));

    char port_path[PATH_MAX] = {0};
    test_join_path(port_path, sizeof(port_path), tmp.path, "keep_portable.locus");
    expect(file_exists(make_str_cstr(port_path)));
    expect_str_eq(session_file_path().str, orig_path);
    expect(session_dirty());

    locus_cleanup(io_locus_meta_free) struct io_locus_meta meta = {0};
    expect(io_locus_probe(make_str_cstr(port_path), &meta, nullptr));
    expect(meta.portable);
    expect(meta.has_thumb);
    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded_port = {0};
    require(io_locus_load(make_str_cstr(port_path), &loaded_port, nullptr));
    expect(loaded_port.export_cfg.has_opts);
    expect_str_eq(strbuf_cstr(&loaded_port.export_cfg.preset), "vtt-webp");

    // Frame-paced Print / Image export (Letter Tiled at 72 PPI on 24x36 map).
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_tab_print");

    // Empirical 4-quadrant BPP probe runs under GL tile renderer and lowers flat-fill estimate.
    struct ui_panel *ep_gl = ui_focus_panel();
    require_not_null(ep_gl);
    struct ui_label *sum_gl = (struct ui_label *) ui_layout_find_id(&ep_gl->layout, str_lit("export_summary"));
    require_not_null(sum_gl);
    struct io_print_opts base_opts = io_export_preset_get(io_export_preset_print_match)->opts;
    locus_cleanup(io_print_plan_free) struct io_print_plan static_plan = {0};
    expect(io_print_plan_build(&session_map()->grid, &base_opts, &static_plan));
    locus_cleanup(strbuf_free) struct strbuf static_sz = {0};
    file_fmt_size(&static_sz, static_plan.est_bytes_per_sheet);
    expect(!str_contains(ui_str_str(&sum_gl->str), strbuf_str(&static_sz)));

    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_preset");
    struct rect pm2 = chrome_elem_rect(chrome_view_export, str_lit("menu"));
    require(expect_gt(pm2.w, 0));
    // Letter Tiled (300 PPI) is row 2 (after 1 user preset + Print (Match Map)).
    test_chrome_click_pos(make_pos(pm2.x + 24, pm2.y + ui_st.menu.pad.h + 2 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    test_chrome_replace_input(chrome_view_export, "export_ppi", "72");

    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_go");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("file_dialog"))));
    test_chrome_replace_input(chrome_view_export, "file_dialog.path", tmp.path);
    panels_test_press_key(ev_key_return, ev_mods_nil);
    test_chrome_replace_input(chrome_view_export, "file_dialog.filename", "sheet_test.png");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "file_dialog.ok");

    // Progress bar is active (determinate for multi-sheet); Escape is blocked while exporting;
    // step 2 frames -> first 2 sheets written, then Cancel aborts cleanly.
    struct ui_progress *pbar = (struct ui_progress *) ui_layout_find_id(&ep_gl->layout, str_lit("export_progress"));
    require_not_null(pbar);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_progress"))));
    expect(!pbar->indeterminate);
    expect(!ep_gl->closable);
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("modal"))));
    engine_step();
    char s1[PATH_MAX] = {0}, s2[PATH_MAX] = {0};
    test_join_path(s1, sizeof(s1), tmp.path, "sheet_test_r1c1.png");
    test_join_path(s2, sizeof(s2), tmp.path, "sheet_test_r1c2.png");
    expect(file_exists(make_str_cstr(s1)));
    expect(file_exists(make_str_cstr(s2)));

    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_progress_cancel");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_progress"))));

    // Re-run single-image export to completion (indeterminate busy bar while 0/1 is in progress).
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_tile_en");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_go");
    test_chrome_replace_input(chrome_view_export, "file_dialog.path", tmp.path);
    panels_test_press_key(ev_key_return, ev_mods_nil);
    test_chrome_replace_input(chrome_view_export, "file_dialog.filename", "full_map.png");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "file_dialog.ok");
    expect(pbar->indeterminate);
    engine_step();
    expect(!pbar->indeterminate);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("export_progress"))));
    char full_png[PATH_MAX] = {0};
    test_join_path(full_png, sizeof(full_png), tmp.path, "full_map.png");
    expect(file_exists(make_str_cstr(full_png)));

    // Dungeondraft .dungeondraft_map export writes valid DD Format 3 file.
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_tab_files");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_dd_go");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("file_dialog"))));
    test_chrome_replace_input(chrome_view_export, "file_dialog.path", tmp.path);
    panels_test_press_key(ev_key_return, ev_mods_nil);
    test_chrome_replace_input(chrome_view_export, "file_dialog.filename", "exported.dungeondraft_map");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "file_dialog.ok");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("file_dialog"))));

    char dd_out_path[PATH_MAX] = {0};
    test_join_path(dd_out_path, sizeof(dd_out_path), tmp.path, "exported.dungeondraft_map");
    expect(file_exists(make_str_cstr(dd_out_path)));
    struct map *dd_rt = nullptr;
    expect(io_dd_import(make_str_cstr(dd_out_path), nullptr, &dd_rt, nullptr));
    expect(map_validate(dd_rt));
    map_free(dd_rt);

    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_close");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("modal"))));

    // Export modal tracks selected preset by name across session_topic_presets shifts,
    // and converts valid length fields independently on unit toggle even when PPI is invalid.
    struct io_export_preset_cfg pcfg = {0};
    io_export_preset_cfg_copy(&pcfg, session_export_presets());
    struct io_export_preset_def p1 = { .name = strbuf_from(str_lit("First Preset")), .opts = io_print_opts_default() };
    struct io_export_preset_def p2 = { .name = strbuf_from(str_lit("Second Preset")), .opts = io_print_opts_default() };
    expect(io_export_preset_cfg_upsert(&pcfg, &p1));
    expect(io_export_preset_cfg_upsert(&pcfg, &p2));
    io_export_preset_def_free(&p1);
    io_export_preset_def_free(&p2);
    expect(session_apply_prefs((struct session_prefs_update) {
        .presets = session_presets(),
        .default_layers = session_default_layers(),
        .prefs = session_prefs(),
        .light_presets = session_light_presets(),
        .export_presets = &pcfg,
    }));
    io_export_preset_cfg_free(&pcfg);

    panels_test_press_key('e', ev_mods_ctrl);
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_tab_print");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_preset");
    struct rect pdd_m = chrome_elem_rect(chrome_view_export, str_lit("menu"));
    require(expect_gt(pdd_m.w, 0));
    // Index 2 in user presets = "Second Preset" (after "Tabletop Custom" [0], "First Preset" [1]).
    test_chrome_click_pos(make_pos(pdd_m.x + 24, pdd_m.y + ui_st.menu.pad.h + 2 * ui_st.menu.row.h + ui_st.menu.row.h / 2));

    io_export_preset_cfg_copy(&pcfg, session_export_presets());
    expect(io_export_preset_cfg_remove(&pcfg, str_lit("First Preset")));
    expect(session_apply_prefs((struct session_prefs_update) {
        .presets = session_presets(),
        .default_layers = session_default_layers(),
        .prefs = session_prefs(),
        .light_presets = session_light_presets(),
        .export_presets = &pcfg,
    }));
    io_export_preset_cfg_free(&pcfg);
    engine_step();

    struct ui_panel *ep2 = ui_focus_panel();
    require_not_null(ep2);
    struct ui_dropdown *pdd = (struct ui_dropdown *) ui_layout_find_id(&ep2->layout, str_lit("export_preset"));
    require_not_null(pdd);
    uint64_t sel_pdd = ui_dropdown_selected(pdd);
    const char *sel_txt = nullptr;
    for (size_t i = 0; i < pdd->dyn.len; ++i) {
        if (pdd->dyn.v[i].id == sel_pdd) { sel_txt = strbuf_cstr(&pdd->dyn.v[i].text); break; }
    }
    require_not_null(sel_txt);
    expect_str_eq(sel_txt, "Second Preset");

    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_tile_en");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_cell_match");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_ppi_match");
    test_chrome_replace_input(chrome_view_export, "export_margin", "0.5");
    test_chrome_replace_input(chrome_view_export, "export_cell_in", "1");
    test_chrome_replace_input(chrome_view_export, "export_ppi", "9999");

    locus_cleanup(map_preset_cfg_free) struct map_preset_cfg m_metric = {0};
    map_preset_cfg_copy(&m_metric, session_presets());
    m_metric.units = map_units_metric;
    expect(session_apply_prefs((struct session_prefs_update) {
        .presets = &m_metric,
        .default_layers = session_default_layers(),
        .prefs = session_prefs(),
        .light_presets = session_light_presets(),
        .export_presets = session_export_presets(),
    }));
    engine_step();

    struct ui_input *in_ppi2 = (struct ui_input *) ui_layout_find_id(&ep2->layout, str_lit("export_ppi"));
    struct ui_input *in_cin2 = (struct ui_input *) ui_layout_find_id(&ep2->layout, str_lit("export_cell_in"));
    struct ui_input *in_mgn2 = (struct ui_input *) ui_layout_find_id(&ep2->layout, str_lit("export_margin"));
    require_not_null(in_ppi2);
    require_not_null(in_cin2);
    require_not_null(in_mgn2);
    expect_str_eq(strbuf_cstr(&in_ppi2->buf), "9999");
    expect_str_eq(strbuf_cstr(&in_cin2->buf), "25.4");
    expect_str_eq(strbuf_cstr(&in_mgn2->buf), "12.7");

    m_metric.units = map_units_imperial;
    expect(session_apply_prefs((struct session_prefs_update) {
        .presets = &m_metric,
        .default_layers = session_default_layers(),
        .prefs = session_prefs(),
        .light_presets = session_light_presets(),
        .export_presets = session_export_presets(),
    }));
    engine_step();
    expect_str_eq(strbuf_cstr(&in_cin2->buf), "1");
    expect_str_eq(strbuf_cstr(&in_mgn2->buf), "0.5");

    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_close");

    panels_test_check_stderr(test_loc_here(), true);
    panels_test_headless_end();
}

static void t_modals_prefs_export(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_panels_prefs_exp_XXXXXX");
    require(tmp.ok);

    char cfg_file[PATH_MAX] = {0};
    test_join_path(cfg_file, sizeof(cfg_file), tmp.path, "locus.cfg");

    panels_test_begin();
    session_set_cfg_path(make_str_cstr(cfg_file));
    engine_step();

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_export);
    engine_step();
    struct ui_panel *pp = ui_focus_panel();
    require_not_null(pp);

    struct ui_list *elist = (struct ui_list *) ui_layout_find_id(&pp->layout, str_lit("prefs_exp_list"));
    struct ui_input *ename = (struct ui_input *) ui_layout_find_id(&pp->layout, str_lit("prefs_exp_name"));
    struct ui_button *bdel = (struct ui_button *) ui_layout_find_id(&pp->layout, str_lit("prefs_exp_del"));
    struct ui_button *bdef = (struct ui_button *) ui_layout_find_id(&pp->layout, str_lit("prefs_exp_default"));
    struct ui_button *bapply = (struct ui_button *) ui_layout_find_id(&pp->layout, str_lit("prefs_apply"));
    struct ui_dropdown *fmt = (struct ui_dropdown *) ui_layout_find_id(&pp->layout, str_lit("prefs_exp_format"));
    struct ui_dropdown *scope = (struct ui_dropdown *) ui_layout_find_id(&pp->layout, str_lit("prefs_exp_scope"));
    struct ui_button *lossless = (struct ui_button *) ui_layout_find_id(&pp->layout, str_lit("prefs_exp_lossless"));
    struct ui_checkbox *grid_cb = (struct ui_checkbox *) ui_layout_find_id(&pp->layout, str_lit("prefs_exp_show_grid"));
    struct ui_checkbox *tile_cb = (struct ui_checkbox *) ui_layout_find_id(&pp->layout, str_lit("prefs_exp_tile_en"));
    require_not_null(elist);
    require_not_null(ename);
    require_not_null(bdel);
    require_not_null(bdef);
    require_not_null(bapply);
    require_not_null(fmt);
    require_not_null(scope);
    require_not_null(lossless);
    require_not_null(grid_cb);
    require_not_null(tile_cb);

    // Built-ins listed and read-only.
    expect_eq(elist->entries.len, io_export_preset_count());
    expect(ename->w.disabled);
    expect(bdel->w.disabled);
    expect(fmt->w.disabled);
    expect(tile_cb->w.disabled);
    expect(bdef->w.disabled);

    // Select VTT WebP (index 3) and duplicate.
    struct rect lr = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_exp_list"));
    test_chrome_click_pos(make_pos(lr.x + 24, lr.y + ui_pad_well.h + 3 * elist->row_h + elist->row_h / 2));
    expect(!bdef->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_dup");
    expect_eq(elist->entries.len, io_export_preset_count() + 1U);
    expect(!ename->w.disabled);
    expect(!bdel->w.disabled);

    // Collision / empty / invalid PPI checks disable Apply.
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "Handout");
    expect(bapply->w.disabled);
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "");
    expect(bapply->w.disabled);
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "Custom WebP");
    expect(!bapply->w.disabled);

    // Edit WebP lossless, All Levels, PPI 150, Max MB 5, Set Default.
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_lossless");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_show_grid");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_scope");
    struct rect sm = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(sm.w, 0));
    test_chrome_click_pos(make_pos(sm.x + 24, sm.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2));
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_ppi", "150");
    struct rect ppi_er = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_exp_ppi"));
    ev_inject_mouse(make_pos(ppi_er.x + ppi_er.w / 2, ppi_er.y + ppi_er.h / 2), true);
    for (int i = 0; i < 6; ++i) ev_inject_scroll(0.0, -4.0);
    engine_step();
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_max_mb", "5");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_default");

    // Add a second user preset and delete it cleanly.
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_add");
    expect_eq(elist->entries.len, io_export_preset_count() + 2U);
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_del");
    expect_eq(elist->entries.len, io_export_preset_count() + 1U);

    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));

    // Verify session and config file persistence round-trip.
    expect_eq(session_export_presets()->user.len, 1U);
    expect_str_eq(strbuf_cstr(&session_export_presets()->default_name), "Custom WebP");
    const struct io_export_preset_def *saved = &session_export_presets()->user.v[0];
    expect_eq(saved->opts.format, image_format_webp);
    expect(saved->opts.lossless);
    expect_eq(saved->opts.scope, io_print_all_levels);
    expect_eq(saved->opts.ppi, 150U);
    expect_eq(saved->opts.size_cap_bytes, 5ULL << 20);
    expect(saved->opts.show.grid);

    locus_cleanup(io_export_preset_cfg_free) struct io_export_preset_cfg loaded = {0};
    expect(io_export_preset_cfg_load(&loaded, make_str_cstr(cfg_file)));
    expect_eq(loaded.user.len, 1U);
    expect_str_eq(strbuf_cstr(&loaded.default_name), "Custom WebP");
    expect_eq(loaded.user.v[0].opts.ppi, 150U);
    expect_eq(loaded.user.v[0].opts.size_cap_bytes, 5ULL << 20);

    // Map Preset <-> Export Preset linking:
    // 1. Built-in VTT map preset in New Map links to VTT WebP on Export open.
    chrome_show(chrome_view_new_map);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_mode_grid");
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_create");
    expect_str_eq(session_map_export_preset().str, "vtt-webp");

    panels_test_press_key('e', ev_mods_ctrl);
    struct ui_panel *ep_vtt = ui_focus_panel();
    require_not_null(ep_vtt);
    struct ui_dropdown *vtt_dd = (struct ui_dropdown *) ui_layout_find_id(&ep_vtt->layout, str_lit("export_preset"));
    require_not_null(vtt_dd);
    expect_eq(ui_dropdown_selected(vtt_dd), (uint64_t) io_export_preset_vtt_webp);
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_close");

    // 2. Preferences -> Map Presets "Default Export" links user map preset to Letter Tiled.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_presets);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_add");
    test_chrome_replace_input(chrome_view_prefs, "prefs_preset_name", "Tiled Battlemap");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_export");
    struct rect em = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(em.w, 0));
    // Rows: [0] Auto, [1] Custom WebP (user), [2] Print (Match Map), [3] Letter Tiled (300 PPI).
    test_chrome_click_pos(make_pos(em.x + 24, em.y + ui_st.menu.pad.h + 3 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_default");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");

    const struct map_preset_def *mp = map_preset_cfg_find_user_c(session_presets(), str_lit("Tiled Battlemap"));
    require_not_null(mp);
    expect_str_eq(strbuf_cstr(&mp->export_preset), "letter-tiled");

    chrome_show(chrome_view_new_map);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_create");
    expect_str_eq(session_map_export_preset().str, "letter-tiled");

    panels_test_press_key('e', ev_mods_ctrl);
    struct ui_panel *ep_lt = ui_focus_panel();
    require_not_null(ep_lt);
    struct ui_dropdown *lt_dd = (struct ui_dropdown *) ui_layout_find_id(&ep_lt->layout, str_lit("export_preset"));
    require_not_null(lt_dd);
    expect_eq(ui_dropdown_selected(lt_dd), (uint64_t) io_export_preset_letter_tiled);
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_close");

    // 3. Renaming and deleting a user export preset retargets/clears linked Map Presets.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_presets);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_export");
    em = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(em.w, 0));
    // Row 1 is user preset "Custom WebP".
    test_chrome_click_pos(make_pos(em.x + 24, em.y + ui_st.menu.pad.h + 1 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_export");
    engine_step();
    lr = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_exp_list"));
    test_chrome_click_pos(make_pos(lr.x + 24, lr.y + ui_pad_well.h + elist->row_h / 2));
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "Custom WebP v2");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    mp = map_preset_cfg_find_user_c(session_presets(), str_lit("Tiled Battlemap"));
    require_not_null(mp);
    expect_str_eq(strbuf_cstr(&mp->export_preset), "Custom WebP v2");

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_export);
    engine_step();
    lr = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_exp_list"));
    test_chrome_click_pos(make_pos(lr.x + 24, lr.y + ui_pad_well.h + elist->row_h / 2));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_del");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    mp = map_preset_cfg_find_user_c(session_presets(), str_lit("Tiled Battlemap"));
    require_not_null(mp);
    expect_str_eq(strbuf_cstr(&mp->export_preset), "");

    // Clearing export preset name to "" mid-typing then typing "VTT Ultra" retargets linked Map Preset.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_export);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_add");
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "VTT Fast");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_presets);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_export");
    em = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(em.w, 0));
    // Row 1 is user preset "VTT Fast".
    test_chrome_click_pos(make_pos(em.x + 24, em.y + ui_st.menu.pad.h + 1 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_export");
    engine_step();
    lr = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_exp_list"));
    test_chrome_click_pos(make_pos(lr.x + 24, lr.y + ui_pad_well.h + elist->row_h / 2));
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "");
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "VTT Ultra");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    mp = map_preset_cfg_find_user_c(session_presets(), str_lit("Tiled Battlemap"));
    require_not_null(mp);
    expect_str_eq(strbuf_cstr(&mp->export_preset), "VTT Ultra");

    // Passing through a colliding user or built-in export preset name while renaming
    // must not hijack the other preset's linked Map Presets.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_export);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_exp_add");
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "Bar");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");

    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_presets);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_add");
    test_chrome_replace_input(chrome_view_prefs, "prefs_preset_name", "Linked Map");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_preset_export");
    em = chrome_elem_rect(chrome_view_prefs, str_lit("menu"));
    require(expect_gt(em.w, 0));
    // Rows: [0] Auto, [1] VTT Ultra, [2] Bar.
    test_chrome_click_pos(make_pos(em.x + 24, em.y + ui_st.menu.pad.h + 2 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_tab_export");
    engine_step();
    lr = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_exp_list"));
    test_chrome_click_pos(make_pos(lr.x + 24, lr.y + ui_pad_well.h + elist->row_h + elist->row_h / 2));
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "VTT Ultra");
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "letter-tiled");
    test_chrome_replace_input(chrome_view_prefs, "prefs_exp_name", "Qux");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    mp = map_preset_cfg_find_user_c(session_presets(), str_lit("Tiled Battlemap"));
    const struct map_preset_def *mp2 = map_preset_cfg_find_user_c(session_presets(), str_lit("Linked Map"));
    require_not_null(mp);
    require_not_null(mp2);
    expect_str_eq(strbuf_cstr(&mp->export_preset), "VTT Ultra");
    expect_str_eq(strbuf_cstr(&mp2->export_preset), "Qux");

    // 4. Editing export settings persists into the .locus file and restores on reopen.
    char exp_map_file[512];
    snprintf(exp_map_file, sizeof(exp_map_file), "%s/exp_prefs.locus", tmp.path);
    panels_test_press_key('e', ev_mods_ctrl);
    struct ui_panel *ep_p = ui_focus_panel();
    require_not_null(ep_p);
    test_chrome_replace_input(chrome_view_export, "export_ppi", "225");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_close");

    struct io_print_opts saved_opts = {0};
    expect(session_map_export_opts(&saved_opts, nullptr));
    expect_eq(saved_opts.ppi, 225U);
    expect(session_save_locus(make_str_cstr(exp_map_file), false, nullptr, 0, nullptr));

    session_reset_map(nullptr);
    expect(!session_map_export_opts(&saved_opts, nullptr));
    expect(session_load_locus(make_str_cstr(exp_map_file), nullptr));

    panels_test_press_key('e', ev_mods_ctrl);
    ep_p = ui_focus_panel();
    require_not_null(ep_p);
    struct ui_dropdown *re_dd = (struct ui_dropdown *) ui_layout_find_id(
            &ep_p->layout, str_lit("export_preset"));
    struct ui_input *re_ppi = (struct ui_input *) ui_layout_find_id(
            &ep_p->layout, str_lit("export_ppi"));
    require_not_null(re_dd);
    require_not_null(re_ppi);
    expect_eq(ui_dropdown_selected(re_dd), 999ULL); // Custom
    expect_str_eq(ui_input_str(re_ppi).str, "225");
    panels_test_click_elem(test_loc_here(), chrome_view_export, "export_close");

    panels_test_end();
}

static void t_modals_color_palettes(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_pal_XXXXXX");
    require(tmp.ok);
    char cfg_file[512];
    snprintf(cfg_file, sizeof(cfg_file), "%s/locus.cfg", tmp.path);

    panels_test_begin_rect(make_rect(0, 0, 1280, 800));
    session_set_cfg_path(make_str_cstr(cfg_file));
    hist_mark_saved(session_hist());
    engine_step();

    // 1. Preferences -> Color Palettes: Duplicate built-in, rename, add/remove swatch, Set Default, Apply.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_palettes);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_pal_dup");
    test_chrome_replace_input(chrome_view_prefs, "prefs_pal_name", "Campaign Ink");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_pal_col_add");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_pal_default");
    panels_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("modal"))));

    const struct map_palette *upal =
        map_palette_cfg_find_user_c(session_palettes(), str_lit("Campaign Ink"));
    require_not_null(upal);
    expect_eq(upal->colors.len, 17U);
    expect_str_eq(strbuf_cstr(&session_palettes()->default_name), "Campaign Ink");

    // 2. New Map modal picks default user palette and stamps it onto the created map + syncs ui_color.
    panels_test_press_key('n', ev_mods_ctrl);
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_create");
    expect_eq(session_map()->palette.colors.len, 17U);
    size_t ui_n = 0;
    (void) ui_color_palette_get(ui_color_palette_generic, &ui_n);
    expect_eq(ui_n, 17U);

    // 3. Map drawer: place a colored object, switch palette preset -> entity color preserved, palette updated & undoable!
    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    locus_cleanup(map_object_free) struct map_object obj = map_object_default();
    obj.pos = make_pt(4.0, 4.0);
    obj.custom_color = make_rgba(0xFE, 0x01, 0x77, 0xFF);
    map_id oid = session_add_object(lvl->layers.v[0].id, &obj);
    require(expect_ne(oid, map_id_nil));

    chrome_show(chrome_view_map);
    engine_step();
    // Scroll Map drawer down so Color Palette section is visible.
    struct rect mp_r = chrome_elem_rect(chrome_view_map, str_lit("panel"));
    ev_inject_mouse(make_pos(mp_r.x + mp_r.w / 2, mp_r.y + mp_r.h / 2), true);
    ev_inject_scroll(0.0, -30.0);
    engine_step();

    // Pull Used adds the object's #FE0177FF custom color into the map's palette!
    size_t before_pull = session_map()->palette.colors.len;
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_palette_pull");
    expect_gt(session_map()->palette.colors.len, before_pull);
    expect(rgba_eq(map_object_get_c(session_map(), oid)->custom_color,
            make_rgba(0xFE, 0x01, 0x77, 0xFF)));

    // Switch palette preset via dropdown (index 2 = Parchment & Ink -> 16 colors) preserves entity color!
    panels_test_click_elem(test_loc_here(), chrome_view_map, "map_palette_preset");
    struct rect menu = chrome_elem_rect(chrome_view_map, str_lit("menu"));
    require(expect_gt(menu.w, 0));
    test_chrome_click_pos(make_pos(menu.x + 24,
            menu.y + ui_st.menu.pad.h + 2 * ui_st.menu.row.h + ui_st.menu.row.h / 2));
    expect_eq(session_map()->palette.colors.len, 16U);
    expect(rgba_eq(map_object_get_c(session_map(), oid)->custom_color,
            make_rgba(0xFE, 0x01, 0x77, 0xFF)));
    session_undo();
    expect_gt(session_map()->palette.colors.len, before_pull);

    panels_test_end();
}

static void t_modals_new_map_save_as_escape(void)
{
    panels_test_begin();
    engine_step();

    chrome_show(chrome_view_new_map);
    engine_step();
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal")))));

    panels_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_preset_save_as");
    require(expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_preset_name")))));
    test_chrome_type_str("Unsaved Preset");

    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("new_map_preset_name"))));
    expect_eq(session_presets()->user.len, 0U);

    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));

    panels_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case modals_tests[] = {
    test_case(modals_new_map),
    test_case(modals_prefs),
    test_case(modals_activate_editor_and_focus_restore),
    test_case(modals_new_map_reset_on_reopen),
    test_case(modals_grid_form_id_prefix),
    test_case(modals_grid_form_chip_after_focused_input),
    test_case(modals_prefs_save_failure_stays_open),
    test_case(modals_prefs_lights),
    test_case(modals_export),
    test_case(modals_prefs_export),
    test_case(modals_color_palettes),
    test_case(modals_new_map_save_as_escape),
};
