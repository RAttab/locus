/* light_test.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct rgba light_test_sample(const struct image *img, struct pos p)
{
    if (!img || !img->px || p.x < 0 || p.y < 0 ||
        (uint32_t) p.x >= img->w || (uint32_t) p.y >= img->h)
        return rgba_nil();
    return *image_at((struct image *) img, (uint32_t) p.x, (uint32_t) p.y);
}

static uint32_t light_test_luma(struct rgba c)
{
    return (uint32_t) c.r + (uint32_t) c.g + (uint32_t) c.b;
}

static void light_test_drag_checked_dyn(
        struct pos a, struct pos b, map_id expect_dyn_id)
{
    ev_inject_mouse(a, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(b, true);
    engine_step();
    expect_eq(editor_dyn_light(), expect_dyn_id);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(editor_dyn_light(), map_id_nil);
}


// -----------------------------------------------------------------------------
// 1. Lighting (L) enter, 3 tabs, Ambiance, Presets & Layer Heights
// -----------------------------------------------------------------------------

static void t_editor_light_tool_tabs_and_ambiance(void)
{
    tools_test_full_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    engine_step();

    expect(!session_lighting());
    chrome_workspace_set_tool(session_tool_light, true);
    engine_step();

    // Auto-enables lighting and keeps Right Assets drawer closed.
    expect(session_lighting());
    expect_ne(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 3 tabs present and switchable.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_sources"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_ambiance"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_heights"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_z"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_preset"))));

    // Switch to Ambiance tab -> apply Night preset, mutate Sun, save custom preset, Undo.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_ambiance", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_preset"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_z"))));

    const struct map_light_preset *night = map_light_preset_get(map_light_preset_night);
    require_not_null(night);
    // Built-in presets are ordered Dawn(0), Day(1), Dusk(2), Night(3), Dungeon(4).
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "light.light_preset", 3);
    expect(map_light_env_eq(&lvl->lighting, &night->env));

    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_color *amb_out_col = (struct ui_color *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_amb_out_color"));
    struct ui_slider *amb_out_int = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_amb_out_intensity"));
    struct ui_color *amb_in_col = (struct ui_color *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_amb_in_color"));
    struct ui_slider *amb_in_int = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_amb_in_intensity"));
    struct ui_color *sun_col = (struct ui_color *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sun_color"));
    struct ui_slider *sun_int = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sun_intensity"));
    struct ui_slider *sun_in = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sun_indoor"));
    struct ui_slider *sun_az = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sun_azimuth"));
    struct ui_slider *sun_el = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sun_elevation"));
    struct ui_slider *sun_soft = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sun_softness"));
    struct ui_slider *ao_rad = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_ao_radius"));
    struct ui_slider *ao_str = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_ao_strength"));
    require_not_null(amb_out_col);
    require_not_null(amb_out_int);
    require_not_null(amb_in_col);
    require_not_null(amb_in_int);
    require_not_null(sun_col);
    require_not_null(sun_int);
    require_not_null(sun_in);
    require_not_null(sun_az);
    require_not_null(sun_el);
    require_not_null(sun_soft);
    require_not_null(ao_rad);
    require_not_null(ao_str);

    // All 5 Ambiance sections start collapsed; expanding each reveals its controls.
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_amb_out_on"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_amb_in_on"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_sun_on"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_denoise_objs"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_exposure"))));

    // Toggling Sun off disables its child widgets; toggling back on re-enables them.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_sun", ev_mods_nil);
    expect(!sun_col->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sun_on", ev_mods_nil);
    expect(lvl->lighting.sun.enabled != night->env.sun.enabled);
    expect(sun_col->w.disabled);
    expect(sun_int->w.disabled);
    expect(sun_in->w.disabled);
    expect(sun_az->w.disabled);
    expect(sun_el->w.disabled);
    expect(sun_soft->w.disabled);

    // Re-enable Sun so Sun softness/indoor sliders are interactive, then collapse Sun.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sun_on", ev_mods_nil);
    expect(lvl->lighting.sun.enabled);
    expect(!sun_col->w.disabled && !sun_int->w.disabled && !sun_in->w.disabled &&
           !sun_az->w.disabled && !sun_el->w.disabled && !sun_soft->w.disabled);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_sun_softness", "45.0");
    expect_near((double) lvl->lighting.sun.softness, 45.0 * M_PI / 180.0, 1e-4);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_sun_indoor", "0.35");
    expect_near((double) lvl->lighting.sun.indoor, 0.35, 1e-4);
    session_undo();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_sun", ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_sun_on"))));

    // Outdoor & Indoor Ambient sections: brightness edit, preset save, undo, and disable gating.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_amb_out", ev_mods_nil);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_amb_out_intensity", "1.75");
    expect_near(lvl->lighting.ambient.out.intensity, 1.75f, 1e-4f);

    size_t user_n0 = session_light_presets()->user.len;
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_preset_name", ev_mods_nil);
    tools_test_type_str("Test Mood");
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_preset_save", ev_mods_nil);
    expect_eq(session_light_presets()->user.len, user_n0 + 1U);
    expect_not_null(map_light_preset_cfg_find_user_c(session_light_presets(), str_lit("Test Mood")));

    session_undo();
    expect_near(lvl->lighting.ambient.out.intensity, night->env.ambient.out.intensity, 1e-4f);

    expect(!amb_out_col->w.disabled && !amb_out_int->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_amb_out_on", ev_mods_nil);
    expect(amb_out_col->w.disabled && amb_out_int->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_amb_out_on", ev_mods_nil);
    expect(!amb_out_col->w.disabled && !amb_out_int->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_amb_out", ev_mods_nil);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_amb_in", ev_mods_nil);
    expect(!amb_in_col->w.disabled && !amb_in_int->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_amb_in_on", ev_mods_nil);
    expect(amb_in_col->w.disabled && amb_in_int->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_amb_in_on", ev_mods_nil);
    expect(!amb_in_col->w.disabled && !amb_in_int->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_amb_in", ev_mods_nil);

    // Shadows & AO section: toggle smooth/soft/denoise/obj_shadows & AO disable gating.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_shadows", ev_mods_nil);
    struct ui_checkbox *cb_smooth = (struct ui_checkbox *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_smooth_objs"));
    struct ui_checkbox *cb_soft = (struct ui_checkbox *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_soft_objs"));
    struct ui_checkbox *cb_denoise = (struct ui_checkbox *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_denoise_objs"));
    require_not_null(cb_smooth);
    require_not_null(cb_soft);
    require_not_null(cb_denoise);
    expect(lvl->lighting.shadows.smooth_obj_edges);
    expect(lvl->lighting.shadows.soft_obj_shadows);
    expect(!lvl->lighting.shadows.denoise_shadows);
    expect(!cb_smooth->w.disabled);
    expect(!cb_soft->w.disabled);
    expect(!cb_denoise->w.disabled);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_smooth_objs", ev_mods_nil);
    expect(!lvl->lighting.shadows.smooth_obj_edges);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_soft_objs", ev_mods_nil);
    expect(!lvl->lighting.shadows.soft_obj_shadows);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_denoise_objs", ev_mods_nil);
    expect(lvl->lighting.shadows.denoise_shadows);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_obj_shadows", ev_mods_nil);
    expect(!lvl->lighting.shadows.obj_shadows);
    expect(cb_smooth->w.disabled);
    expect(cb_soft->w.disabled);
    expect(!cb_denoise->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_obj_shadows", ev_mods_nil);
    expect(lvl->lighting.shadows.obj_shadows);
    expect(!cb_smooth->w.disabled);
    expect(!cb_soft->w.disabled);

    expect(!ao_rad->w.disabled && !ao_str->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_ao_on", ev_mods_nil);
    expect(ao_rad->w.disabled && ao_str->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_ao_on", ev_mods_nil);
    expect(!ao_rad->w.disabled && !ao_str->w.disabled);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_shadows", ev_mods_nil);

    // Tone & Style section: exposure, knee, shadow desat/floor, style bands/scope/soft + undo.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_tone", ev_mods_nil);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_exposure", "1.45");
    expect_near((double) lvl->lighting.grade.exposure, 1.45, 1e-4);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_knee", "0.60");
    expect_near((double) lvl->lighting.grade.knee, 0.60, 1e-4);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_shadow_desat", "0.65");
    expect_near((double) lvl->lighting.grade.shadow_desat, 0.65, 1e-4);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_shadow_floor", "0.12");
    expect_near((double) lvl->lighting.grade.shadow_floor, 0.12, 1e-4);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "light.light_style_bands", 2);
    expect_eq(lvl->lighting.grade.bands, 3U);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "light.light_band_scope", 1);
    expect_eq(lvl->lighting.grade.scope, map_light_bands_indoors);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "light.light_band_scope", 2);
    expect_eq(lvl->lighting.grade.scope, map_light_bands_lights);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_band_soft", "0.65");
    expect_near((double) lvl->lighting.grade.band_soft, 0.65, 1e-4);
    session_undo();
    expect_near((double) lvl->lighting.grade.band_soft, (double) map_light_default_band_soft, 1e-4);
    session_undo();
    expect_eq(lvl->lighting.grade.scope, map_light_bands_indoors);
    session_undo();
    expect_eq(lvl->lighting.grade.scope, map_light_bands_all);
    session_undo();
    expect_eq(lvl->lighting.grade.bands, 0U);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_tone", ev_mods_nil);

    // Ambiance section collapse regressions: focus cleanup, color popover close + reopen,
    // and scroll offset clamping after collapsing expanded sections.
    struct ui_str desat_lbl = ui_str_c("Desaturation");
    expect_le(ui_str_dim(&desat_lbl, ui_st.font.small).w, 82);
    struct ui_section *sec_out = (struct ui_section *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sec_amb_out"));
    struct ui_section *sec_in = (struct ui_section *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sec_amb_in"));
    struct ui_section *sec_sun = (struct ui_section *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sec_sun"));
    struct ui_section *sec_sh = (struct ui_section *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sec_shadows"));
    struct ui_section *sec_tone = (struct ui_section *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_sec_tone"));
    require_not_null(sec_out);
    require_not_null(sec_in);
    require_not_null(sec_sun);
    require_not_null(sec_sh);
    require_not_null(sec_tone);

    // 1. Collapsing a section while a child widget holds focus clears focus cleanly.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_amb_out", ev_mods_nil);
    ui_focus_acquire(tp, &amb_out_int->w);
    expect_eq(ui_focus_element(), &amb_out_int->w);
    ui_section_set_open(sec_out, false);
    engine_step();
    expect_eq(ui_focus_element(), nullptr);

    // 2. Collapsing while a child ui_color popover is open closes the popover AND keeps
    //    subsequent ui_color opens working cleanly (catches ui_color_close() misuse).
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_amb_out", ev_mods_nil);
    struct rect sw = ui_color_swatch_rect(amb_out_col);
    require(!rect_is_nil(sw));
    tools_test_click_pos(make_pos(sw.x + sw.w / 2, sw.y + sw.h / 2), ev_mods_nil, 1);
    expect(ui_color_is_open(amb_out_col));
    ui_section_set_open(sec_out, false);
    engine_step();
    expect(!ui_color_is_open(nullptr));

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_sec_amb_out", ev_mods_nil);
    sw = ui_color_swatch_rect(amb_out_col);
    require(!rect_is_nil(sw));
    tools_test_click_pos(make_pos(sw.x + sw.w / 2, sw.y + sw.h / 2), ev_mods_nil, 1);
    expect(ui_color_is_open(amb_out_col));
    expect(!rect_is_nil(ui_color_popover_rect()));
    // Exercise light_amb_event() closed-section guard directly as well.
    sec_out->open = false;
    engine_step();
    expect(!ui_color_is_open(nullptr));
    sec_out->open = true;
    engine_step();
    sw = ui_color_swatch_rect(amb_out_col);
    tools_test_click_pos(make_pos(sw.x + sw.w / 2, sw.y + sw.h / 2), ev_mods_nil, 1);
    expect(ui_color_is_open(amb_out_col));
    expect(!rect_is_nil(ui_color_popover_rect()));
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_color_is_open(nullptr));
    ui_section_set_open(sec_out, false);
    engine_step();

    // 3. Expanding all 5 sections, scrolling down, then collapsing clamps scroll.off.
    ui_section_set_open(sec_out, true);
    ui_section_set_open(sec_in, true);
    ui_section_set_open(sec_sun, true);
    ui_section_set_open(sec_sh, true);
    ui_section_set_open(sec_tone, true);
    engine_step();

    struct ui_scroll *amb_scroll = nullptr;
    for (ui_node n = sec_out->w.node; sec_out->w.tree && n != ui_node_nil; ) {
        if (sec_out->w.tree->nodes.v[n].ref.scroll) {
            amb_scroll = sec_out->w.tree->nodes.v[n].ref.scroll;
            break;
        }
        n = sec_out->w.tree->nodes.v[n].tree.parent;
    }
    require_not_null(amb_scroll);
    expect_gt(amb_scroll->y.content, amb_scroll->y.view);
    ui_scroll_by(amb_scroll, 0, 500);
    engine_step();
    expect_gt(amb_scroll->y.off, 0);

    ui_section_set_open(sec_out, false);
    ui_section_set_open(sec_in, false);
    ui_section_set_open(sec_sun, false);
    ui_section_set_open(sec_sh, false);
    ui_section_set_open(sec_tone, false);
    engine_step();
    expect_eq(amb_scroll->y.off, 0);

    // Per-light Style Bands dropdown in Sources tab edits selected light and supports undo.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_sources", ev_mods_nil);
    struct map_light sl = map_light_default(map_light_point);
    sl.pos = make_pt(6.0, 6.0);
    map_id lid = session_add_light(lvl->id, &sl);
    map_light_free(&sl);
    require(expect_ne(lid, map_id_nil));
    session_select_set(&lid, 1);
    engine_step();
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "light.light_src_bands", 5);
    expect_eq(map_light_get_c(m, lid)->style_bands, 5U);
    session_undo();
    expect_eq(map_light_get_c(m, lid)->style_bands, map_light_bands_inherit);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_ambiance", ev_mods_nil);

    // Manage button opens Preferences -> Lighting Presets tab.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_preset_manage", ev_mods_nil);
    expect(ui_overlay_has_modal());
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_light_add"))));
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_overlay_has_modal());

    // Switch to Layer Heights tab -> edit top layer height & toggle infinite, undo/redo.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_heights", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.lh_h_0"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.lh_inf_0"))));

    const struct map_layer *top = &lvl->layers.v[lvl->layers.len - 1U];
    double h0 = top->shadow_h;
    if (isinf(h0)) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.lh_inf_0", ev_mods_nil);
        expect(!isinf(top->shadow_h));
    }
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.lh_h_0", "2.5");
    expect_near(top->shadow_h, 2.5, 1e-6);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.lh_inf_0", ev_mods_nil);
    expect(isinf(top->shadow_h));
    session_undo();
    expect_near(top->shadow_h, 2.5, 1e-6);

    // Switch back to Sources tab and verify light_softness cap up to 6.0g + Falloff dropdown.
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_sources", ev_mods_nil);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_z"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_falloff"))));
    struct ui_dropdown *dd_falloff = (struct ui_dropdown *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_falloff"));
    require_not_null(dd_falloff);
    expect_eq(ui_dropdown_selected(dd_falloff), (uint64_t) map_light_falloff_smooth + 1U);
    tools_test_pick_dropdown(test_loc_here(), chrome_view_tool, "light.light_falloff", 1);
    expect_eq(ui_dropdown_selected(dd_falloff), (uint64_t) map_light_falloff_tabletop + 1U);

    struct ui_slider *src_soft = (struct ui_slider *) ui_layout_find_id(
            &tp->layout, str_lit("light.light_softness"));
    require_not_null(src_soft);
    expect_near(src_soft->max, 6.0, 1e-6);
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_softness", "6.0");
    expect_near(ui_slider_value(src_soft), 6.0, 1e-4);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 2. Canvas placement, Gizmo drags (dyn isolation) & Zoom-preserving wheel
// -----------------------------------------------------------------------------

static void t_editor_light_canvas_gizmo_and_zoom_preservation(void)
{
    tools_test_full_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_light, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 1. Single-click empty canvas does NOT place a light; double-click places Point light
    //    at snapped position and selects it.
    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 6.0)), ev_mods_nil, 1);
    expect_eq(lvl->lights.len, 0U);
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(6.0, 6.0)), ev_mods_nil);
    require(expect_eq(lvl->lights.len, 1U));
    map_id pt_id = lvl->lights.v[0].id;
    const struct map_light *pt = map_light_get_c(m, pt_id);
    require_not_null(pt);
    expect_eq(pt->kind, map_light_point);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], pt_id);
    expect_near(pt->pos.x, 6.0, 1e-6);
    expect_near(pt->pos.y, 6.0, 1e-6);

    // Single-click empty canvas deselects selected light without creating a new one;
    // clicking the light marker re-selects it.
    tools_test_click_pos(editor_world_to_screen(make_pt(12.0, 12.0)), ev_mods_nil, 1);
    expect_eq(lvl->lights.len, 1U);
    expect_eq(session_select_count(), 0U);
    tools_test_click_pos(editor_world_to_screen(make_pt(6.0, 6.0)), ev_mods_nil, 1);
    expect_eq(lvl->lights.len, 1U);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], pt_id);

    // 2. Drag elevated bulb vertically -> adjusts z and isolates dyn_light_id during drag.
    double ppc = editor_px_per_cell();
    struct pos ground_px = editor_world_to_screen(pt->pos);
    struct pos bulb_px = make_pos(
            ground_px.x,
            ground_px.y - (unit) llround((double) pt->z * ppc * 0.5));
    float z0 = pt->z;
    light_test_drag_checked_dyn(bulb_px, make_pos(bulb_px.x, bulb_px.y - 32), pt_id);
    expect_near(pt->z, z0 + 1.0f, 0.05f);

    // 3. Drag outer radius handle -> resizes radius.outer and clears dyn_light_id.
    struct pos rad_px = editor_world_to_screen(make_pt(pt->pos.x + (double) pt->radius.outer, pt->pos.y));
    light_test_drag_checked_dyn(rad_px, make_pos(rad_px.x + 64, rad_px.y), pt_id);
    expect_near(pt->radius.outer, 7.0f, 0.1f);

    // 4. Drag ground crosshair -> moves XY and isolates dyn_light_id.
    light_test_drag_checked_dyn(
            editor_world_to_screen(pt->pos),
            editor_world_to_screen(make_pt(7.0, 6.0)),
            pt_id);
    expect_near(pt->pos.x, 7.0, 1e-6);
    expect_near(pt->pos.y, 6.0, 1e-6);

    // 5. Zoom preservation with single light selected in Lighting (L):
    //    bare Wheel and Ctrl+Wheel MUST zoom without changing z or radius.outer!
    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(canvas.x + canvas.w / 2, canvas.y + canvas.h / 2);
    float z_before = pt->z;
    float r_before = pt->radius.outer;

    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_nil);
    expect_gt(session_zoom(), 1.0);
    expect_near(pt->z, z_before, 1e-6f);
    expect_near(pt->radius.outer, r_before, 1e-6f);

    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_ctrl);
    expect_gt(session_zoom(), 1.0);
    expect_near(pt->z, z_before, 1e-6f);
    expect_near(pt->radius.outer, r_before, 1e-6f);

    // Shift+Wheel (+/-0.25g z), Shift+Alt+Wheel (+/-0.05g z), Alt+Wheel (+/-0.5g radius)
    // adjust the light WITHOUT zooming!
    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_shift);
    expect_near(session_zoom(), 1.0, 1e-9);
    expect_near(pt->z, z_before + 0.25f, 1e-4f);

    editor_scroll_at(mid, 1.0, ev_mods_shift | ev_mods_alt);
    expect_near(session_zoom(), 1.0, 1e-9);
    expect_near(pt->z, z_before + 0.30f, 1e-4f);

    editor_scroll_at(mid, 1.0, ev_mods_alt);
    expect_near(session_zoom(), 1.0, 1e-9);
    expect_near(pt->radius.outer, r_before + 0.5f, 1e-4f);

    // 6. Escape deselects; switch creation default to Cone and double-click-drag to aim Cone light.
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_select_count(), 0U);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_kind_cone", ev_mods_nil);

    struct pos cone_p0 = editor_world_to_screen(make_pt(10.0, 10.0));
    struct pos cone_p1 = editor_world_to_screen(make_pt(14.0, 10.0));
    ev_inject_mouse(cone_p0, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    engine_step();
    ev_inject_mouse(cone_p1, true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    require(expect_eq(lvl->lights.len, 2U));
    map_id cone_id = lvl->lights.v[1].id;
    const struct map_light *cone = map_light_get_c(m, cone_id);
    require_not_null(cone);
    expect_eq(cone->kind, map_light_cone);
    expect_near(cone->pos.x, 10.0, 1e-6);
    expect_near(cone->pos.y, 10.0, 1e-6);
    expect_near(cone->radius.outer, 4.0f, 0.1f);
    expect_near(cone->angle, 0.0f, 0.05f);

    // Drag cone aim handle downward (+90 deg) and +spread handle wider.
    struct pos aim_px = editor_world_to_screen(
            make_pt(cone->pos.x + (double) cone->radius.outer, cone->pos.y));
    light_test_drag_checked_dyn(aim_px, editor_world_to_screen(make_pt(10.0, 15.0)), cone_id);
    expect_near(cone->angle, f32_pi * 0.5f, 0.08f);
    expect_near(cone->radius.outer, 5.0f, 0.1f);

    double sp_ang = (double) cone->angle + (double) cone->cone.spread;
    struct pos sp_px = editor_world_to_screen(make_pt(
            cone->pos.x + (double) cone->radius.outer * cos(sp_ang),
            cone->pos.y + (double) cone->radius.outer * sin(sp_ang)));
    double target_ang = (double) cone->angle + (75.0 * M_PI / 180.0);
    struct pos sp_dst = editor_world_to_screen(make_pt(
            cone->pos.x + (double) cone->radius.outer * cos(target_ang),
            cone->pos.y + (double) cone->radius.outer * sin(target_ang)));
    light_test_drag_checked_dyn(sp_px, sp_dst, cone_id);
    expect_near(cone->cone.spread, (float) (75.0 * M_PI / 180.0), 0.08f);

    // Delete key deletes selected cone light.
    editor_test_press_key(ev_key_delete, ev_mods_nil);
    expect_eq(lvl->lights.len, 1U);
    expect_eq(session_select_count(), 0U);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 3. Select (V) integration: Filter, Lights tree, Inspector, Groups, Clipboard
// -----------------------------------------------------------------------------

static void t_editor_light_select_integration_and_clipboard(void)
{
    tools_test_full_begin();
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_select, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_light ldef = map_light_default(map_light_point);
    strbuf_set_cstr(&ldef.name, "Torch A");
    ldef.pos = make_pt(5.0, 5.0);
    map_id lid = session_add_light(lvl->id, &ldef);
    map_light_free(&ldef);
    require(expect_ne(lid, map_id_nil));

    map_id oid = sel_test_add_obj(lvl->active_layer, 8.0, 5.0, "Crate", nullptr);
    require(expect_ne(oid, map_id_nil));
    engine_step();

    struct ui_panel *tp = ui_focus_panel();
    if (!tp) {
        tools_test_click_elem(test_loc_here(), chrome_view_tool, "panel", ev_mods_nil);
        tp = ui_focus_panel();
    }
    require_not_null(tp);
    struct ui_tree *tree = (struct ui_tree *) ui_layout_find_id(
            &tp->layout, str_lit("select.select_tree"));
    require_not_null(tree);

    // 1. Lights top group exists in Items tree; 8th Light filter solos Lights cleanly.
    const uint64_t lights_grp = (0xFFULL << 56) | 3ULL;
    expect_ne(ui_tree_user(tree, lights_grp), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, lid), ui_tree_node_nil);

    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_light", ev_mods_alt);
    expect_ne(ui_tree_user(tree, lid), ui_tree_node_nil);
    expect_eq(ui_tree_user(tree, oid), ui_tree_node_nil);
    tools_test_click_pos(editor_world_to_screen(make_pt(8.0, 5.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 0U);
    tools_test_click_pos(editor_world_to_screen(make_pt(5.0, 5.0)), ev_mods_nil, 1);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], lid);

    // 2. Standalone Sources Inspector reuse: tabs/Ambiance/Heights & Layer/Z-order hidden.
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_z"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.light_radius"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_sources"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_ambiance"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("light.tab_heights"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.insp_layer"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("select.z_back"))));

    // 3. Zoom preservation in Select (V) with single light selected + Shift+Wheel.
    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    struct pos mid = make_pos(canvas.x + canvas.w / 2, canvas.y + canvas.h / 2);
    const struct map_light *lptr = map_light_get_c(m, lid);
    float z0 = lptr->z;

    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_nil);
    expect_gt(session_zoom(), 1.0);
    expect_near(lptr->z, z0, 1e-6f);

    session_set_zoom(1.0);
    editor_scroll_at(mid, 1.0, ev_mods_shift);
    expect_near(session_zoom(), 1.0, 1e-9);
    expect_near(lptr->z, z0 + 0.25f, 1e-4f);

    // 4. Reset filter, group Object + Light (Ctrl+G), and Duplicate (Ctrl+D).
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.filter_reset", ev_mods_nil);
    const map_id grp_ids[2] = { oid, lid };
    session_select_set(grp_ids, 2);
    engine_step();
    editor_test_press_key('g', ev_mods_ctrl);
    require(expect_eq(session_select_count(), 1U));
    map_id gid = session_select_ids()[0];
    expect_eq(map_id_kind(gid), map_kind_group);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "select.tab_objects", ev_mods_nil);
    expect_ne(ui_tree_user(tree, gid), ui_tree_node_nil);
    expect_ne(ui_tree_user(tree, lid), ui_tree_node_nil);

    editor_test_press_key('d', ev_mods_ctrl);
    expect_eq(lvl->lights.len, 2U);
    expect_eq(lvl->objects.len, 2U);
    expect_eq(lvl->groups.len, 2U);

    // Ungroup & copy/paste single light.
    session_select_set(&gid, 1);
    editor_test_press_key('g', ev_mods_ctrl | ev_mods_shift);
    session_select_set(&lid, 1);
    editor_test_press_key('c', ev_mods_ctrl);
    ev_inject_mouse(editor_world_to_screen(make_pt(11.0, 9.0)), true);
    engine_step();
    editor_test_press_key('v', ev_mods_ctrl);
    expect_eq(lvl->lights.len, 3U);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 4. Headless-GL lit canvas rendering (albedo + roof_mask + shadow_h + unlit)
// -----------------------------------------------------------------------------

static void t_editor_light_headless_render(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_light_render_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");

    area_test_write_tex(root, "textures/terrain/bright_floor.png", 32, make_rgba(220, 220, 220, 255));
    area_test_write_tex(root, "textures/objects/tall_pillar.png", 128, make_rgba(180, 180, 180, 255));
    area_test_write_tex(root, "textures/objects/gm_note.png", 128, make_rgba(240, 230, 80, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    editor_test_drain_tex(db, "fs:default/textures/terrain/bright_floor.png");
    editor_test_drain_tex(db, "fs:default/textures/objects/tall_pillar.png");
    editor_test_drain_tex(db, "fs:default/textures/objects/gm_note.png");

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 6.0));
    chrome_workspace_set_tool(session_tool_wall, false);

    // Dark indoor ambient, bright sun from upper-left (-x/-y -> casts shadow toward +x/+y).
    struct map_light_env env = map_light_env_default();
    env.ambient.out = (struct map_light_amb) { .enabled = true, .color = rgba_white(), .intensity = 0.8f };
    env.ambient.in  = (struct map_light_amb) { .enabled = true, .color = make_rgba(20, 20, 30, 255), .intensity = 0.05f };
    env.sun = (typeof(env.sun)) {
        .enabled = true,
        .color = rgba_white(),
        .intensity = 1.6f,
        .azimuth = 0.785398f,
        .elevation = 0.60f,
        .softness = 0.01f,
    };
    env.shadows = (typeof(env.shadows)) {
        .hard_walls = false,
        .obj_shadows = true,
        .smooth_obj_edges = true,
        .soft_obj_shadows = false,
    };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Test Env"), 0));

    // Floor layer (shadow_h = 0), printable pillar layer (shadow_h = 2.0), and GM Notes.
    map_id print_lyr = lvl->active_layer;
    expect(session_set_layer_height(print_lyr, 2.0, 0));

    struct map_layer_def fl_def = {
        .name = strbuf_from(str_lit("Floor Base")),
        .shadow_h = 0.0,
        .visible = true,
        .printable = true,
    };
    map_id floor_lyr = session_add_layer(lvl->id, &fl_def, 0);
    map_layer_def_free(&fl_def);
    require(expect_ne(floor_lyr, map_id_nil));
    require(expect_ne(floor_lyr, print_lyr));

    struct map_layer_def gm_def = {
        .name = strbuf_from(str_lit("GM Notes")),
        .shadow_h = 0.0,
        .visible = true,
        .printable = false,
    };
    map_id gm_lyr = session_add_layer(lvl->id, &gm_def, lvl->layers.len);
    map_layer_def_free(&gm_def);
    require(expect_ne(gm_lyr, map_id_nil));

    // Floor area across [1..15] x [1..11] (unroofed) + roofed room [10..14] x [2..5].
    map_id floor_area = area_test_add_rect(lvl->id, make_pt(1.0, 1.0), make_pt(15.0, 11.0));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset, str_lit("fs:default/textures/terrain/bright_floor.png"), 32, 32);
    expect_ne(session_add_area_op(floor_area, floor_lyr, &fop), map_id_nil);
    map_area_op_free(&fop);

    map_id roof_area = area_test_add_rect(lvl->id, make_pt(10.0, 2.0), make_pt(14.0, 5.0));
    require(expect_ne(roof_area, map_id_nil));
    expect(session_set_area_props(roof_area, str_lit("Roof"), true));
    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.wall.light.height = map_wall_height_layer;
    wop.wall.light.mode = map_wall_light_opaque;
    expect_ne(session_add_area_op(roof_area, print_lyr, &wop), map_id_nil);
    map_area_op_free(&wop);

    // Tall pillar on printable layer at (4.0, 4.0) casts shadow toward (5.5, 5.5).
    struct map_object pillar = map_object_default();
    pillar.pos = make_pt(4.0, 4.0);
    pillar.scale = 2.0;
    map_asset_ref_set(&pillar.asset, str_lit("fs:default/textures/objects/tall_pillar.png"), 128, 128);
    expect_ne(session_add_object(print_lyr, &pillar), map_id_nil);
    map_object_free(&pillar);

    // Non-printable note inside the dark roofed room at (12.0, 3.5) -> must stay bright unlit!
    struct map_object note = map_object_default();
    note.pos = make_pt(12.0, 3.5);
    note.scale = 1.0;
    map_asset_ref_set(&note.asset, str_lit("fs:default/textures/objects/gm_note.png"), 128, 128);
    expect_ne(session_add_object(gm_lyr, &note), map_id_nil);
    map_object_free(&note);

    session_set_lighting(true);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image lit_img = engine_capture();

    // Outdoor sunlit floor (4.0, 8.0) must be much brighter than dark roofed floor (10.5, 4.0).
    struct rgba out_px = light_test_sample(&lit_img, editor_world_to_screen(make_pt(4.0, 8.0)));
    struct rgba roof_px = light_test_sample(&lit_img, editor_world_to_screen(make_pt(10.5, 4.0)));
    expect_gt(light_test_luma(out_px), light_test_luma(roof_px) + 120U);

    // Shadow behind tall pillar (5.4, 5.4) must be darker than sunlit outdoor floor (4.0, 8.0).
    struct rgba sh_px = light_test_sample(&lit_img, editor_world_to_screen(make_pt(5.4, 5.4)));
    expect_lt(light_test_luma(sh_px) + 40U, light_test_luma(out_px));

    // Non-printable GM Note inside dark roofed room must remain unlit & bright yellow.
    struct rgba gm_px = light_test_sample(&lit_img, editor_world_to_screen(make_pt(12.0, 3.5)));
    expect_gt((uint32_t) gm_px.r, 150U);
    expect_gt((uint32_t) gm_px.g, 150U);

    // Toggling smooth_obj_edges off and soft_obj_shadows + denoise_shadows + grade on renders cleanly in headless GL.
    env.shadows.smooth_obj_edges = false;
    env.shadows.soft_obj_shadows = true;
    env.shadows.denoise_shadows = true;
    env.grade = (typeof(env.grade)) {
        .exposure = 1.25f, .knee = 0.70f,
        .shadow_desat = 0.50f, .shadow_floor = 0.08f, .bands = 4,
    };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Soft Shadows"), 0));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image soft_img = engine_capture();
    struct rgba soft_sh = light_test_sample(&soft_img, editor_world_to_screen(make_pt(5.4, 5.4)));
    expect_lt(light_test_luma(soft_sh) + 40U, light_test_luma(out_px));
    struct rgba roof_graded = light_test_sample(&soft_img, editor_world_to_screen(make_pt(10.5, 4.0)));
    expect_gt(roof_graded.b, roof_graded.r); // Purkinje cool shift + shadow floor in dark roofed room

    // Verify white translucent wall/window actually dims light according to Opacity.
    env.ambient.out.enabled = false;
    env.sun.enabled = false;
    env.grade = (typeof(env.grade)) { .exposure = 1.0f, .knee = 1.0f };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Dark Window Test"), 0));

    struct map_light wl = map_light_default(map_light_point);
    wl.pos = make_pt(6.0, 8.0);
    wl.z = 1.0f;
    wl.radius.outer = 6.0f;
    wl.radius.core = 0.0f;
    wl.intensity = 1.2f;
    wl.color.center = rgba_white();
    require(expect_ne(session_add_light(lvl->id, &wl), map_id_nil));
    map_light_free(&wl);

    struct map_wall pane = map_wall_default();
    map_curve_push(&pane.curve, make_pt(7.0, 6.0));
    map_curve_push(&pane.curve, make_pt(7.0, 10.0));
    pane.style.light.mode = map_wall_light_translucent;
    pane.style.light.height = map_wall_height_infinite;
    pane.style.light.tint = rgba_white();
    pane.style.light.opacity = 0.05;
    map_id pane_id = session_add_wall(print_lyr, &pane);
    require(expect_ne(pane_id, map_id_nil));

    engine_step();
    locus_cleanup(image_free) struct image clear_img = engine_capture();
    struct rgba clear_px = light_test_sample(&clear_img, editor_world_to_screen(make_pt(8.0, 8.0)));
    uint32_t clear_luma = light_test_luma(clear_px);

    pane.style.light.opacity = 0.75;
    expect(session_set_walls_props(&pane_id, 1, &pane, str_lit("Dim White Glass"), 0));

    engine_step();
    locus_cleanup(image_free) struct image dim_img = engine_capture();
    uint32_t dim_luma = light_test_luma(
            light_test_sample(&dim_img, editor_world_to_screen(make_pt(8.0, 8.0))));
    expect_gt(clear_luma, dim_luma + 40U);

    // Black translucent wall at opacity = 0.05 stays bright (~85-95% of clear, not opaque).
    pane.style.light.tint = rgba_black();
    pane.style.light.opacity = 0.05;
    expect(session_set_walls_props(&pane_id, 1, &pane, str_lit("Clear Black Glass"), 0));
    engine_step();
    locus_cleanup(image_free) struct image black_05_img = engine_capture();
    uint32_t black_05_luma = light_test_luma(
            light_test_sample(&black_05_img, editor_world_to_screen(make_pt(8.0, 8.0))));
    expect_ge(black_05_luma * 100U, clear_luma * 85U);

    // Red translucent wall at opacity = 0.05 preserves G/B channels; at 0.50 tints red.
    pane.style.light.tint = make_rgba(255, 0, 0, 255);
    pane.style.light.opacity = 0.05;
    expect(session_set_walls_props(&pane_id, 1, &pane, str_lit("Faint Red Glass"), 0));
    engine_step();
    locus_cleanup(image_free) struct image red_05_img = engine_capture();
    struct rgba red_05_px = light_test_sample(&red_05_img, editor_world_to_screen(make_pt(8.0, 8.0)));
    expect_ge((uint32_t) red_05_px.g * 100U, (uint32_t) clear_px.g * 85U);
    expect_ge((uint32_t) red_05_px.b * 100U, (uint32_t) clear_px.b * 85U);

    pane.style.light.opacity = 0.50;
    expect(session_set_walls_props(&pane_id, 1, &pane, str_lit("Red Glass"), 0));
    map_wall_free(&pane);

    engine_step();
    locus_cleanup(image_free) struct image red_50_img = engine_capture();
    struct rgba red_50_px = light_test_sample(&red_50_img, editor_world_to_screen(make_pt(8.0, 8.0)));
    expect_gt((uint32_t) red_50_px.r, (uint32_t) red_50_px.g + 25U);
    expect_gt((uint32_t) red_50_px.r, (uint32_t) red_50_px.b + 25U);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}


// -----------------------------------------------------------------------------
// 5. Interaction regressions (cookie clear, radius 64, Esc cancel, z=0, dyn)
// -----------------------------------------------------------------------------

static void t_editor_light_interaction_regressions(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_light_int_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    area_test_write_tex(root, "textures/lights/torch_cookie.png", 64, make_rgba(255, 220, 140, 255));

    tools_test_full_begin();
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_light, true);
    engine_step();

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // 1. Clear cookie with asset still selected -> place light -> Esc deselect
    //    does NOT re-attach the previously selected cookie; re-selecting re-binds cleanly.
    asset_id cookie_aid = assets_uri_id(str_lit("fs:default/textures/lights/torch_cookie.png"));
    require(expect_ne(cookie_aid, asset_id_nil));
    session_set_selected_asset(cookie_aid);
    engine_step();
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.light_cookie_clear", ev_mods_nil);
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(3.0, 3.0)), ev_mods_nil);
    require(expect_eq(lvl->lights.len, 1U));
    map_id cleared_id = lvl->lights.v[0].id;
    const struct map_light *cleared_l = map_light_get_c(m, cleared_id);
    require_not_null(cleared_l);
    expect_str_eq(strbuf_cstr(&cleared_l->cookie.uri), "");
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(session_select_count(), 0U);

    tools_test_dblclick_pos(editor_world_to_screen(make_pt(4.0, 3.0)), ev_mods_nil);
    require(expect_eq(lvl->lights.len, 2U));
    map_id after_esc_id = lvl->lights.v[1].id;
    const struct map_light *after_esc_l = map_light_get_c(m, after_esc_id);
    require_not_null(after_esc_l);
    expect_str_eq(strbuf_cstr(&after_esc_l->cookie.uri), "");
    editor_test_press_key(ev_key_escape, ev_mods_nil);
    map_id del_tmp[2] = { cleared_id, after_esc_id };
    require(session_del_entities(del_tmp, 2));

    session_set_selected_asset(asset_id_nil);
    engine_step();
    session_set_selected_asset(cookie_aid);
    engine_step();

    // Place a light with the re-bound default cookie and verify cookie URI stuck.
    tools_test_dblclick_pos(editor_world_to_screen(make_pt(5.0, 5.0)), ev_mods_nil);
    require(expect_eq(lvl->lights.len, 1U));
    map_id lid1 = lvl->lights.v[0].id;
    const struct map_light *l1 = map_light_get_c(m, lid1);
    require_not_null(l1);
    expect_str_eq(strbuf_cstr(&l1->cookie.uri), "fs:default/textures/lights/torch_cookie.png");

    // 2. Radius up to 64.0 preserved cleanly in Sources slider.
    tools_test_set_slider(test_loc_here(), chrome_view_tool, "light.light_radius", "64.0");
    expect_near(l1->radius.outer, 64.0f, 1e-4f);
    session_select_clear();
    engine_step();
    session_select_set(&lid1, 1);
    engine_step();
    expect_near(l1->radius.outer, 64.0f, 1e-4f);

    // 3. Switching tabs in Light (L) clears active dyn_light_id.
    editor_set_dyn_light(lid1);
    expect_eq(editor_dyn_light(), lid1);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_ambiance", ev_mods_nil);
    expect_eq(editor_dyn_light(), map_id_nil);
    tools_test_click_elem(test_loc_here(), chrome_view_tool, "light.tab_sources", ev_mods_nil);

    // 4. z == 0 light: dragging center moves XY; dragging z badge raises z.
    struct map_light z0_def = map_light_default(map_light_point);
    z0_def.pos = make_pt(9.0, 6.0);
    z0_def.z = 0.0f;
    map_id lid2 = session_add_light(lvl->id, &z0_def);
    map_light_free(&z0_def);
    require(expect_ne(lid2, map_id_nil));
    const struct map_light *l2 = map_light_get_c(m, lid2);
    require_not_null(l2);

    // Changing inspect selection clears stale dyn_light_id.
    chrome_workspace_set_tool(session_tool_select, true);
    session_select_clear();
    engine_step();
    tools_test_click_pos(editor_world_to_screen(l1->pos), ev_mods_nil, 1);
    require(expect_eq(session_select_count(), 1U));
    expect_eq(session_select_ids()[0], lid1);
    editor_set_dyn_light(lid1);
    expect_eq(editor_dyn_light(), lid1);
    session_select_set(&lid2, 1);
    engine_step();
    expect_eq(editor_dyn_light(), map_id_nil);

    // Drag center crosshair (+) -> moves XY while keeping z == 0.0.
    light_test_drag_checked_dyn(
            editor_world_to_screen(l2->pos),
            editor_world_to_screen(make_pt(10.0, 6.0)),
            lid2);
    expect_near(l2->pos.x, 10.0, 1e-6);
    expect_near(l2->pos.y, 6.0, 1e-6);
    expect_near(l2->z, 0.0f, 1e-6f);

    // Drag z: 0.00 pill upward -> raises z while preserving XY.
    struct pos gs = editor_world_to_screen(l2->pos);
    struct pos pill_mid = make_pos(gs.x + 28, gs.y);
    light_test_drag_checked_dyn(pill_mid, make_pos(pill_mid.x, pill_mid.y - 24), lid2);
    expect_gt(l2->z, 0.5f);
    expect_near(l2->pos.x, 10.0, 1e-6);
    expect_near(l2->pos.y, 6.0, 1e-6);

    // 5. Esc in Select (V) mid light-gizmo drag cancels drag WITHOUT clearing selection.
    double ppc = editor_px_per_cell();
    struct pos bulb_px = make_pos(gs.x, gs.y - (unit) llround((double) l2->z * ppc * 0.5));
    ev_inject_mouse(bulb_px, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(bulb_px.x, bulb_px.y - 20), true);
    engine_step();
    expect(editor_light_gizmo_dragging());
    expect_eq(editor_dyn_light(), lid2);

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!editor_light_gizmo_dragging());
    expect_eq(editor_dyn_light(), map_id_nil);
    expect_eq(session_select_count(), 1U);
    expect_eq(session_select_ids()[0], lid2);

    editor_test_end();
}


// -----------------------------------------------------------------------------
// 6. Headless-GL regressions (LRU eviction, async cookie, dyn+add, text edit)
// -----------------------------------------------------------------------------

static void light_test_write_border_tex(
        const char *root, const char *rel, uint32_t sz, uint32_t core_sz, struct rgba col)
{
    locus_cleanup(strbuf_free) struct strbuf p = {0};
    path_join(&p, make_str_cstr(root), make_str_cstr(rel));
    require(dir_create_all(path_parent(strbuf_str(&p))));

    locus_cleanup(image_free) struct image img = image_new(sz, sz);
    uint32_t pad = (sz - core_sz) / 2U;
    for (uint32_t y = pad; y < pad + core_sz; ++y) {
        for (uint32_t x = pad; x < pad + core_sz; ++x)
            *image_at(&img, x, y) = col;
    }
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);
    test_write_file(test_loc_here(), strbuf_cstr(&p), png.data, png.len);
}

static void light_test_async_height_tex_regression(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_light_async_h_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");

    area_test_write_tex(root, "textures/terrain/bright_floor.png", 32, make_rgba(220, 220, 220, 255));
    // 256x256 sprite with transparent outer borders and only a 32x32 opaque core.
    light_test_write_border_tex(
            root, "textures/objects/thin_post.png", 256, 32, make_rgba(180, 180, 180, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);
    editor_test_drain_tex(db, "fs:default/textures/terrain/bright_floor.png");

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.5, 6.0));
    chrome_workspace_set_tool(session_tool_select, false);

    struct map_light_env env = map_light_env_default();
    env.ambient.out = (struct map_light_amb) {
        .enabled = true, .color = make_rgba(20, 20, 24, 255), .intensity = 0.12f,
    };
    env.sun = (typeof(env.sun)) {
        .enabled = true,
        .color = rgba_white(),
        .intensity = 1.8f,
        .azimuth = 0.0f,
        .elevation = 0.60f,
        .softness = 0.01f,
    };
    env.shadows = (typeof(env.shadows)) {
        .hard_walls = false,
        .obj_shadows = true,
        .smooth_obj_edges = false,
        .soft_obj_shadows = false,
    };
    env.ao.enabled = false;
    env.grade = (typeof(env.grade)) { .exposure = 1.0f, .knee = 1.0f };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Async Height Env"), 0));

    map_id caster_lyr = lvl->active_layer;
    expect(session_set_layer_height(caster_lyr, 2.0, 0));

    struct map_layer_def fl_def = {
        .name = strbuf_from(str_lit("Floor Base")),
        .shadow_h = 0.0,
        .visible = true,
        .printable = true,
    };
    map_id floor_lyr = session_add_layer(lvl->id, &fl_def, 0);
    map_layer_def_free(&fl_def);
    require(expect_ne(floor_lyr, map_id_nil));

    map_id floor_area = area_test_add_rect(lvl->id, make_pt(1.0, 1.0), make_pt(13.0, 11.0));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset, str_lit("fs:default/textures/terrain/bright_floor.png"), 32, 32);
    expect_ne(session_add_area_op(floor_area, floor_lyr, &fop), map_id_nil);
    map_area_op_free(&fop);

    // 256x256 @ scale 2.0 covers [4.0, 6.0] x [4.0, 6.0]; opaque core is [4.875, 5.125]^2.
    struct map_object post = map_object_default();
    post.pos = make_pt(5.0, 5.0);
    post.scale = 2.0;
    map_asset_ref_set(&post.asset, str_lit("fs:default/textures/objects/thin_post.png"), 256, 256);
    require(expect_ne(session_add_object(caster_lyr, &post), map_id_nil));
    map_object_free(&post);

    // Enable lighting BEFORE draining thin_post.png -> fallback box casts shadow at (6.8, 4.25).
    session_set_lighting(true);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    struct pos open_px = editor_world_to_screen(make_pt(2.0, 8.0));
    struct pos border_sh_px = editor_world_to_screen(make_pt(6.8, 4.25));
    struct pos core_sh_px = editor_world_to_screen(make_pt(6.5, 5.0));
    {
        locus_cleanup(image_free) struct image before_img = engine_capture();
        uint32_t open_luma = light_test_luma(light_test_sample(&before_img, open_px));
        uint32_t border_luma = light_test_luma(light_test_sample(&before_img, border_sh_px));
        expect_gt(open_luma, 450U);
        expect_lt(border_luma + 200U, open_luma);
    }

    // Drain async texture and step frames without panning or editing -> border shadow clears!
    editor_test_drain_tex(db, "fs:default/textures/objects/thin_post.png");
    engine_step();
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    {
        locus_cleanup(image_free) struct image after_img = engine_capture();
        uint32_t open_luma = light_test_luma(light_test_sample(&after_img, open_px));
        uint32_t border_luma = light_test_luma(light_test_sample(&after_img, border_sh_px));
        uint32_t core_luma = light_test_luma(light_test_sample(&after_img, core_sh_px));
        expect_le(abs((int) open_luma - (int) border_luma), 30);
        expect_lt(core_luma + 200U, open_luma);
    }

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_light_headless_regressions(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_light_hreg_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");

    area_test_write_tex(root, "textures/terrain/dark_floor.png", 32, make_rgba(160, 160, 160, 255));
    area_test_write_tex(root, "textures/lights/cookie_a.png", 256, make_rgba(30, 255, 30, 255));
    area_test_write_tex(root, "textures/objects/evict_0.png", 512, make_rgba(100, 100, 100, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    assets_db_set_canvas_budget(db, 300U * 1024U);
    session_set_assets_db(db);

    editor_test_drain_tex(db, "fs:default/textures/terrain/dark_floor.png");

    struct map *m = session_map();
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 6.0));
    chrome_workspace_set_tool(session_tool_select, false);

    struct map_light_env env = map_light_env_default();
    env.ambient.out = (struct map_light_amb) { .enabled = true, .color = make_rgba(15, 15, 20, 255), .intensity = 0.05f };
    env.sun.enabled = false;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Dark"), 0));

    map_id floor_area = area_test_add_rect(lvl->id, make_pt(1.0, 1.0), make_pt(15.0, 11.0));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset, str_lit("fs:default/textures/terrain/dark_floor.png"), 32, 32);
    expect_ne(session_add_area_op(floor_area, lvl->active_layer, &fop), map_id_nil);
    map_area_op_free(&fop);

    // 1. Async cookie completion while dyn_light_id is active rebuilds both buckets.
    struct map_light l_static = map_light_default(map_light_point);
    l_static.pos = make_pt(4.0, 6.0);
    l_static.radius.outer = 5.0f;
    l_static.intensity = 1.2f;
    l_static.color.center = rgba_white();
    map_asset_ref_set(&l_static.cookie, str_lit("fs:default/textures/lights/cookie_a.png"), 256, 256);
    map_id sid = session_add_light(lvl->id, &l_static);
    map_light_free(&l_static);
    require(expect_ne(sid, map_id_nil));

    struct map_light l_dyn = map_light_default(map_light_point);
    l_dyn.pos = make_pt(12.0, 6.0);
    l_dyn.radius.outer = 4.0f;
    l_dyn.intensity = 2.0f;
    map_id did = session_add_light(lvl->id, &l_dyn);
    map_light_free(&l_dyn);
    require(expect_ne(did, map_id_nil));

    session_set_lighting(true);
    editor_set_dyn_light(did);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);

    editor_test_drain_tex(db, "fs:default/textures/lights/cookie_a.png");
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    {
        locus_cleanup(image_free) struct image loaded_img = engine_capture();
        struct rgba px = light_test_sample(&loaded_img, editor_world_to_screen(make_pt(4.8, 6.0)));
        expect_gt((uint32_t) px.g, (uint32_t) px.r + 30U);
    }

    // 2. Evict cookie texture via 512x512 GPU LRU pressure while lighting stays enabled,
    //    then re-drain cookie and confirm no GL errors and green cookie lighting returns.
    editor_test_drain_tex(db, "fs:default/textures/objects/evict_0.png");
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);

    editor_test_drain_tex(db, "fs:default/textures/lights/cookie_a.png");
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    {
        locus_cleanup(image_free) struct image reload_img = engine_capture();
        struct rgba px = light_test_sample(&reload_img, editor_world_to_screen(make_pt(4.8, 6.0)));
        expect_gt((uint32_t) px.g, (uint32_t) px.r + 30U);
    }

    // 3. Adding a new light while dyn_light_id is active still updates statics,
    //    and dragging dyn light moves its illumination cleanly.
    struct map_light l_added = map_light_default(map_light_point);
    l_added.pos = make_pt(8.0, 9.0);
    l_added.radius.outer = 3.0f;
    l_added.intensity = 3.0f;
    l_added.color.center = make_rgba(80, 240, 120, 255);
    map_id aid = session_add_light(lvl->id, &l_added);
    map_light_free(&l_added);
    require(expect_ne(aid, map_id_nil));
    expect(session_move_entities(&did, 1, 0.0, -2.0, 0));
    engine_step();
    {
        locus_cleanup(image_free) struct image added_img = engine_capture();
        struct rgba add_px = light_test_sample(&added_img, editor_world_to_screen(make_pt(8.0, 9.0)));
        expect_gt((uint32_t) add_px.g, 80U);
    }

    // 3b. Modifying static light B while dyn_light_id == A updates static lightmap immediately.
    expect_eq(editor_dyn_light(), did);
    const struct map_light *a_cur = map_light_get_c(m, aid);
    require_not_null(a_cur);
    struct map_light a_mut = map_light_clone(a_cur);
    a_mut.color.center = make_rgba(255, 0, 0, 255);
    a_mut.intensity = 1.5f;
    expect(session_set_lights_props(&aid, 1, &a_mut, str_lit("Recolor Static Light"), 0));
    map_light_free(&a_mut);
    engine_step();
    {
        locus_cleanup(image_free) struct image mut_img = engine_capture();
        struct rgba mut_px = light_test_sample(&mut_img, editor_world_to_screen(make_pt(8.5, 9.0)));
        expect_gt((uint32_t) mut_px.r, (uint32_t) mut_px.g + 100U);
    }
    editor_set_dyn_light(map_id_nil);

    // 4. Inline editing printable text while lit skips old text in lit_albedo pass.
    struct map_text txt = map_text_default();
    txt.pos = make_pt(8.0, 3.0);
    txt.font.size = 1.0;
    txt.color = make_rgba(240, 40, 40, 255);
    strbuf_set_cstr(&txt.text, "MMMM");
    map_id tid = session_add_text(lvl->active_layer, &txt);
    map_text_free(&txt);
    require(expect_ne(tid, map_id_nil));

    struct map_light l_txt = map_light_default(map_light_point);
    l_txt.pos = make_pt(8.0, 3.0);
    l_txt.radius.outer = 4.0f;
    l_txt.intensity = 3.0f;
    l_txt.color.center = rgba_white();
    expect_ne(session_add_light(lvl->id, &l_txt), map_id_nil);
    map_light_free(&l_txt);
    engine_step();

    chrome_workspace_set_tool(session_tool_text, false);
    engine_step();

    editor_text_edit_begin(tid, false, true, make_pt(8.0, 3.0));
    expect(editor_text_editing());
    editor_test_press_key('a', ev_mods_ctrl);
    editor_test_press_key(ev_key_backspace, ev_mods_nil);
    expect(editor_text_editing());
    expect_str_eq(editor_text_edit_draft().str, "");
    engine_step();
    {
        locus_cleanup(image_free) struct image edit_img = engine_capture();
        struct pos tp = editor_world_to_screen(make_pt(8.0, 3.0));
        bool any_red = false;
        for (unit dy = 0; dy <= 40; ++dy) {
            for (unit dx = 0; dx <= 80; ++dx) {
                struct rgba p = light_test_sample(&edit_img, make_pos(tp.x + dx, tp.y + dy));
                if (p.r > p.g + 40 && p.r > p.b + 40) any_red = true;
            }
        }
        expect(!any_red);
    }

    editor_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();

    light_test_async_height_tex_regression();
}


// -----------------------------------------------------------------------------
// 7. Zoom-invariance of world-space roof_mask sun blocking through windows
// -----------------------------------------------------------------------------

static void light_test_add_seg_wall(
        map_id layer_id, struct pt a, struct pt b, enum map_wall_light mode)
{
    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, a);
    map_curve_push(&w.curve, b);
    w.style.light.mode = mode;
    w.style.light.height = map_wall_height_layer;
    w.style.light.tint = rgba_white();
    w.style.light.opacity = (mode == map_wall_light_translucent) ? 0.05 : 1.0;
    require(expect_ne(session_add_wall(layer_id, &w), map_id_nil));
    map_wall_free(&w);
}

static void t_editor_light_roof_zoom_invariant(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_light_roof_zoom_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    area_test_write_tex(root, "textures/terrain/bright_floor.png", 32, make_rgba(220, 220, 220, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);
    editor_test_drain_tex(db, "fs:default/textures/terrain/bright_floor.png");

    struct map *m = session_map();
    int32_t d_right = (m->grid.w < 64) ? (int32_t) (64 - m->grid.w) : 0;
    int32_t d_bottom = (m->grid.h < 40) ? (int32_t) (40 - m->grid.h) : 0;
    if (d_right || d_bottom)
        require(session_resize_map(0, 0, d_right, d_bottom));

    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);
    session_set_grid(false);
    chrome_workspace_set_tool(session_tool_select, false);

    // Dusk low-elevation sun (elev=17 deg, az=152 deg): sunlight travels WSW, so the west
    // wall (x=39) is shadowed while s_roof = 3.0 / tan(17 deg) = 9.81 cells traces back
    // over the roofed interior [39,50]x[16,26].
    struct map_light_env env = map_light_env_default();
    env.ambient.out = (struct map_light_amb) {
        .enabled = true, .color = make_rgba(20, 24, 32, 255), .intensity = 0.05f,
    };
    env.ambient.in = (struct map_light_amb) {
        .enabled = true, .color = make_rgba(20, 24, 32, 255), .intensity = 0.05f,
    };
    env.sun = (typeof(env.sun)) {
        .enabled = true,
        .color = rgba_white(),
        .intensity = 1.6f,
        .azimuth = (float) (152.0 * M_PI / 180.0),
        .elevation = (float) (17.0 * M_PI / 180.0),
        .softness = 0.02f,
    };
    env.shadows = (typeof(env.shadows)) {
        .hard_walls = false,
        .obj_shadows = false,
        .smooth_obj_edges = false,
        .soft_obj_shadows = false,
    };
    env.ao.strength = 0.0f;
    env.grade = (typeof(env.grade)) { .exposure = 1.0f, .knee = 1.0f };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Dusk Sun"), 0));

    map_id wall_lyr = lvl->active_layer;
    expect(session_set_layer_height(wall_lyr, 3.0, 0));

    struct map_layer_def fl_def = {
        .name = strbuf_from(str_lit("Floor Base")),
        .shadow_h = 0.0,
        .visible = true,
        .printable = true,
    };
    map_id floor_lyr = session_add_layer(lvl->id, &fl_def, 0);
    map_layer_def_free(&fl_def);
    require(expect_ne(floor_lyr, map_id_nil));

    // Bright outdoor ground spanning [28..58] x [10..32].
    map_id floor_area = area_test_add_rect(lvl->id, make_pt(28.0, 10.0), make_pt(58.0, 32.0));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&fop.floor.asset, str_lit("fs:default/textures/terrain/bright_floor.png"), 32, 32);
    expect_ne(session_add_area_op(floor_area, floor_lyr, &fop), map_id_nil);
    map_area_op_free(&fop);

    // No roof yet: renders cleanly with roof_mask unallocated/disabled.
    session_set_lighting(true);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(38.5, 22.0));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);

    // Roofed building [39,50]x[16,26] (11x10 cells) with h=3.0 perimeter walls and a
    // translucent window along the shadowed west wall x=39, y in [21,23].
    map_id roof_area = area_test_add_rect(lvl->id, make_pt(39.0, 16.0), make_pt(50.0, 26.0));
    require(expect_ne(roof_area, map_id_nil));
    expect(session_set_area_props(roof_area, str_lit("Building"), true));

    light_test_add_seg_wall(wall_lyr, make_pt(39.0, 16.0), make_pt(50.0, 16.0), map_wall_light_opaque);
    light_test_add_seg_wall(wall_lyr, make_pt(50.0, 16.0), make_pt(50.0, 26.0), map_wall_light_opaque);
    light_test_add_seg_wall(wall_lyr, make_pt(50.0, 26.0), make_pt(39.0, 26.0), map_wall_light_opaque);
    light_test_add_seg_wall(wall_lyr, make_pt(39.0, 16.0), make_pt(39.0, 21.0), map_wall_light_opaque);
    light_test_add_seg_wall(wall_lyr, make_pt(39.0, 21.0), make_pt(39.0, 23.0), map_wall_light_translucent);
    light_test_add_seg_wall(wall_lyr, make_pt(39.0, 23.0), make_pt(39.0, 26.0), map_wall_light_opaque);

    // Low zoom (1.0x): pixel right outside the west window is roof-blocked while open
    // ground to the west-northwest (clear of the west wall shadow) stays sunlit.
    const struct pt sample_w = make_pt(38.5, 22.0);
    const struct pt sun_w = make_pt(34.5, 18.0);
    struct rect canvas = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    struct pos sun_px = editor_world_to_screen(sun_w);
    struct pos win_1x = editor_world_to_screen(sample_w);
    require(rect_contains(canvas, sun_px));
    require(rect_contains(canvas, win_1x));
    locus_cleanup(image_free) struct image img_1x = engine_capture();
    struct rgba out_sun_px = light_test_sample(&img_1x, sun_px);
    struct rgba win_1x_px = light_test_sample(&img_1x, win_1x);
    expect_gt(light_test_luma(out_sun_px), 450U);
    expect_lt(light_test_luma(win_1x_px), 120U);

    // High zoom (7.0x) centered on sample_w: cam_world is ~1.8x1.3 cells, so s_roof=9.81
    // (q_center=(47.16, 17.39)) falls well outside cam_world + overscan(4.0). With
    // world-space roof_mask, the pixel right outside the window remains roof-blocked.
    session_set_zoom(7.0);
    session_set_cam_center(sample_w);
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    struct pos win_7x = editor_world_to_screen(sample_w);
    require(rect_contains(canvas, win_7x));
    locus_cleanup(image_free) struct image img_7x = engine_capture();
    struct rgba win_7x_px = light_test_sample(&img_7x, win_7x);
    expect_lt(light_test_luma(win_7x_px), 120U);
    expect_le(abs((int) light_test_luma(win_7x_px) - (int) light_test_luma(win_1x_px)), 12);

    // Multi-point zoom & pan invariance with both sun and an indoor local light active:
    // the same world points must keep consistent brightness across 0.75x, 1.0x, 2.0x, and pan.
    struct map_light indoor_l = map_light_default(map_light_point);
    indoor_l.pos = make_pt(44.0, 21.0);
    indoor_l.z = 2.0;
    indoor_l.radius.outer = 6.5;
    indoor_l.intensity = 1.4f;
    indoor_l.color.center = make_rgba(255, 200, 120, 255);
    map_id lid = session_add_light(lvl->id, &indoor_l);
    map_light_free(&indoor_l);
    require(expect_ne(lid, map_id_nil));

    static const struct pt probes[] = {
        { 37.5, 17.5 }, // sunlit outdoor grass (clear of west wall shadow)
        { 38.5, 22.0 }, // shadowed exterior outside west window (indoor light spill)
        { 43.5, 21.0 }, // bright indoor light center
        { 40.5, 18.5 }, // dim roofed interior corner
        { 44.5, 23.0 }, // mid indoor room falloff
    };
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(41.0, 20.5));
    engine_step();
    locus_cleanup(image_free) struct image ref_1x = engine_capture();
    uint32_t ref_luma[array_len(probes)] = {0};
    for (size_t pi = 0; pi < array_len(probes); ++pi) {
        struct pos sp = editor_world_to_screen(probes[pi]);
        require(rect_contains(canvas, sp));
        ref_luma[pi] = light_test_luma(light_test_sample(&ref_1x, sp));
    }

    static const struct { double zoom; struct pt cam; } views[] = {
        { 0.75, { 41.0, 20.5 } },
        { 2.0,  { 41.0, 20.5 } },
        { 1.25, { 42.5, 19.5 } },
    };
    for (size_t vi = 0; vi < array_len(views); ++vi) {
        session_set_zoom(views[vi].zoom);
        session_set_cam_center(views[vi].cam);
        engine_step();
        expect_eq(glad_glGetError(), editor_gl_no_error);
        locus_cleanup(image_free) struct image vimg = engine_capture();
        for (size_t pi = 0; pi < array_len(probes); ++pi) {
            struct pos sp = editor_world_to_screen(probes[pi]);
            if (!rect_contains(canvas, sp)) continue;
            uint32_t got = light_test_luma(light_test_sample(&vimg, sp));
            test_scope_push(
                    test_loc_here(), "view=%zu zoom=%.2f probe=%zu ref=%u got=%u",
                    vi, views[vi].zoom, pi, ref_luma[pi], got);
            expect_le(abs((int) got - (int) ref_luma[pi]), 24);
            test_scope_pop();
        }
    }
    expect(session_del_entities(&lid, 1));
    session_set_zoom(7.0);
    session_set_cam_center(sample_w);

    // Sanity control: unroofing the building disables roof blocking so dusk sun shoots through.
    expect(session_set_area_props(roof_area, str_lit("Building"), false));
    engine_step();
    expect_eq(glad_glGetError(), editor_gl_no_error);
    locus_cleanup(image_free) struct image img_unroofed = engine_capture();
    struct rgba unroofed_px = light_test_sample(&img_unroofed, win_7x);
    expect_gt(light_test_luma(unroofed_px), 400U);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_light_perf_cache_isolation(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    struct map_level *lvl0 = map_active_level(m);
    require_not_null(lvl0);

    map_id lyr0 = lvl0->active_layer;
    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(2.0, 2.0));
    map_curve_push(&w.curve, make_pt(10.0, 2.0));
    map_id wid = session_add_wall(lyr0, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));

    struct map_portal ptl = map_portal_default();
    ptl.host.id = wid;
    ptl.host.seg = (struct map_seg_pos) { .ix = 0, .t = 0.5 };
    map_id pid = session_add_portal(lyr0, &ptl);
    map_portal_free(&ptl);
    require(expect_ne(pid, map_id_nil));

    struct map_light ls = map_light_default(map_light_point);
    ls.pos = make_pt(6.0, 6.0);
    ls.radius.outer = 4.0f;
    map_id lid = session_add_light(lvl0->id, &ls);
    map_light_free(&ls);
    require(expect_ne(lid, map_id_nil));

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(6.0, 6.0));
    session_set_lighting(true);
    chrome_workspace_set_tool(session_tool_select, false);
    engine_step();

    // 1. Retained albedo stays cached across idle hover frames.
    uint64_t alb0 = ed->light.alb.render_count;
    expect_eq(alb0, 1ULL);
    struct pos center_px = editor_world_to_screen(make_pt(6.0, 6.0));
    ev_inject_mouse(make_pos(center_px.x + 12, center_px.y + 8), true);
    engine_step();
    ev_inject_mouse(make_pos(center_px.x + 24, center_px.y + 12), true);
    engine_step();
    expect_eq(ed->light.alb.render_count, alb0);

    // 2. Portal light-only toggle does not re-render albedo.
    struct map_portal p_mut = map_portal_clone(map_portal_get_c(m, pid));
    p_mut.light.state = map_portal_open;
    expect(session_set_portals_props(&pid, 1, &p_mut, str_lit("Portal Open"), 0));
    map_portal_free(&p_mut);
    engine_step();
    expect_eq(ed->light.alb.render_count, alb0);

    // 3. Sun change does not re-render albedo.
    struct map_light_env env = lvl0->lighting;
    env.sun.azimuth += 0.3f;
    expect(session_set_level_lighting(lvl0->id, &env, str_lit("Sun"), 0));
    engine_step();
    expect_eq(ed->light.alb.render_count, alb0);

    // 4. Select drag on single light sets dyn_light_id (no statics dirty / albedo re-render) and clears on up.
    struct pos lpos = editor_world_to_screen(make_pt(6.0, 6.0));
    ev_inject_mouse(lpos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(lpos.x + 20, lpos.y), true);
    engine_step();
    expect_eq(editor_dyn_light(), lid);
    expect(!ed->light.dirty.statics);
    expect_eq(ed->light.alb.render_count, alb0);

    ev_inject_mouse(make_pos(lpos.x + 40, lpos.y), true);
    engine_step();
    expect_eq(editor_dyn_light(), lid);
    expect(!ed->light.dirty.statics);
    expect_eq(ed->light.alb.render_count, alb0);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(editor_dyn_light(), map_id_nil);

    // 5. Blur-below isolation: editing upper level does not invalidate blur cache.
    map_id lvl1 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl1, map_id_nil));
    expect(session_set_level_bg(lvl1, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));
    engine_step();
    uint64_t blur0 = ed->blur.render_count;
    expect_ge(blur0, 1ULL);

    struct map_object up_obj = map_object_default();
    up_obj.pos = make_pt(4.0, 4.0);
    map_id up_oid = session_add_object(map_active_level_c(m)->active_layer, &up_obj);
    map_object_free(&up_obj);
    require(expect_ne(up_oid, map_id_nil));
    engine_step();
    expect_eq(ed->blur.render_count, blur0);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_light_tiled_pan_edit_and_dyn_isolation(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    require_not_null(m);
    if (m->grid.w < 16 || m->grid.h < 12)
        require(session_resize_map(0, 0, 16 - m->grid.w, 12 - m->grid.h));
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_light_env env = map_light_env_default();
    env.sun.enabled = false;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Local"), 0));

    struct map_wall w = map_wall_default();
    map_curve_push(&w.curve, make_pt(0.5, 2.5));
    map_curve_push(&w.curve, make_pt(1.5, 2.5));
    require(expect_ne(session_add_wall(lvl->active_layer, &w), map_id_nil));
    map_wall_free(&w);

    struct map_light la = map_light_default(map_light_point);
    la.pos = make_pt(1.5, 1.5);
    la.radius.outer = 1.0f;
    la.radius.core = 0.3f;
    la.intensity = 1.4f;
    map_id lid_a = session_add_light(lvl->id, &la);
    map_light_free(&la);
    require(expect_ne(lid_a, map_id_nil));

    struct map_light lb = map_light_default(map_light_point);
    lb.pos = make_pt(9.5, 1.5);
    lb.radius.outer = 1.0f;
    lb.radius.core = 0.3f;
    lb.intensity = 1.6f;
    map_id lid_b = session_add_light(lvl->id, &lb);
    map_light_free(&lb);
    require(expect_ne(lid_b, map_id_nil));

    session_set_zoom(1.0);
    session_set_cam_center(make_pt(5.8, 2.5));
    session_set_lighting(true);
    chrome_workspace_set_tool(session_tool_select, false);
    engine_step();

    require_not_null(ed->light.cache);
    uint64_t baked0 = render_light_cache_baked_count(ed->light.cache);
    expect_ge(baked0, 4ULL);
    expect_eq(render_light_cache_pending(ed->light.cache), 0U);

    // 1. Pan slightly inside already-cached tiles -> 0 tile bakes.
    session_set_cam_center(make_pt(5.9, 2.6));
    engine_step();
    expect_eq(render_light_cache_baked_count(ed->light.cache), baked0);

    // 2. Regional edit on light A (radius=1.0 inside tile (0, 0)) rebakes ONLY 1 tile.
    struct map_light la_mut = map_light_clone(map_light_get_c(m, lid_a));
    la_mut.intensity = 2.0f;
    expect(session_set_lights_props(&lid_a, 1, &la_mut, str_lit("Edit A"), 0));
    map_light_free(&la_mut);
    engine_step();
    uint64_t baked1 = render_light_cache_baked_count(ed->light.cache);
    expect_eq(baked1, baked0 + 1ULL);

    // 3. Dragging light B isolates ONLY tile(s) overlapping B (<= 2) and runs 0 static bakes during drag.
    struct pos b_px = editor_world_to_screen(make_pt(9.5, 1.5));
    ev_inject_mouse(b_px, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(b_px.x + 12, b_px.y), true);
    engine_step();
    expect_eq(editor_dyn_light(), lid_b);
    uint64_t baked_drag = render_light_cache_baked_count(ed->light.cache);
    expect_le(baked_drag - baked1, 2ULL);

    ev_inject_mouse(make_pos(b_px.x + 24, b_px.y + 8), true);
    engine_step();
    expect_eq(render_light_cache_baked_count(ed->light.cache), baked_drag);

    ev_inject_mouse(make_pos(b_px.x + 32, b_px.y + 12), true);
    engine_step();
    expect_eq(render_light_cache_baked_count(ed->light.cache), baked_drag);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(editor_dyn_light(), map_id_nil);
    uint64_t baked_end = render_light_cache_baked_count(ed->light.cache);
    expect_gt(baked_end, baked_drag);
    expect_le(baked_end - baked_drag, 2ULL);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_blur_overscan_zoom_hysteresis(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    require_not_null(m);
    if (m->grid.w < 16 || m->grid.h < 12)
        require(session_resize_map(0, 0, 16 - m->grid.w, 12 - m->grid.h));
    struct map_level *lvl1 = map_active_level(m);
    require_not_null(lvl1);

    struct map_light pt = map_light_default(map_light_point);
    pt.pos = make_pt(6.0, 6.0);
    pt.radius.outer = 4.0f;
    pt.intensity = 1.6f;
    require(expect_ne(session_add_light(lvl1->id, &pt), map_id_nil));
    map_light_free(&pt);

    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect(session_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));
    expect(session_set_active_level(lvl2));

    session_set_lighting(true);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 6.0));
    engine_step();
    uint64_t blur0 = ed->blur.render_count;
    expect_ge(blur0, 1ULL);
    require_not_null(ed->blur.light.cache);

    // Small pan inside 25% overscan safe rect hits cache (0 re-renders).
    session_set_cam_center(make_pt(8.4, 6.0));
    engine_step();
    expect_eq(ed->blur.render_count, blur0);

    // Zoom within +-20% (+10%) hits cache immediately and schedules 120 ms idle crisp-refresh.
    session_set_zoom(1.10);
    engine_step();
    expect_eq(ed->blur.render_count, blur0);

    sys_sleep_until(sys_now() + 135U * sys_msec);
    engine_step();
    expect_eq(ed->blur.render_count, blur0 + 1U);

    // Zoom exceeding +-20% (+32% from 1.10 -> 1.45) re-anchors immediately.
    session_set_zoom(1.45);
    engine_step();
    expect_eq(ed->blur.render_count, blur0 + 2U);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_light_draft_state_machine(void)
{
    // 1. Tier defaults & draft overlay matrix (never disables shadows/AO).
    struct editor_light_tier_params high = editor_light_tier_defaults(engine_gpu_tier_high);
    expect_near(high.scale, 1.0f, 1e-6f);
    expect(high.allow_denoise);
    expect(!high.force_hard_walls);
    expect(high.allow_soft_objs);
    expect_eq(high.max_march_steps, 64U);
    expect(!high.fast_ao);
    expect_eq(high.roof_sun_taps, 32U);
    expect_eq(high.max_transit_steps, 128U);
    expect(!high.draft);

    struct editor_light_tier_params med = editor_light_tier_defaults(engine_gpu_tier_medium);
    expect_near(med.scale, 0.5f, 1e-6f);
    expect(!med.allow_denoise);
    expect(!med.force_hard_walls);
    expect(!med.allow_soft_objs);
    expect_eq(med.max_march_steps, 32U);
    expect(!med.fast_ao);
    expect_eq(med.roof_sun_taps, 16U);
    expect_eq(med.max_transit_steps, 64U);
    expect(!med.draft);

    struct editor_light_tier_params low = editor_light_tier_defaults(engine_gpu_tier_low);
    expect_near(low.scale, 0.25f, 1e-6f);
    expect(!low.allow_denoise);
    expect(low.force_hard_walls);
    expect(!low.allow_soft_objs);
    expect_eq(low.max_march_steps, 24U);
    expect(low.fast_ao);
    expect_eq(low.roof_sun_taps, 8U);
    expect_eq(low.max_transit_steps, 32U);
    expect(!low.draft);

    struct editor_light_tier_params high_d = editor_light_apply_draft(high);
    expect(high_d.draft);
    expect_near(high_d.scale, 0.5f, 1e-6f);
    expect(!high_d.allow_denoise);
    expect(high_d.force_hard_walls);
    expect(!high_d.allow_soft_objs);
    expect_eq(high_d.max_march_steps, 24U);
    expect(high_d.fast_ao);
    expect_eq(high_d.roof_sun_taps, 8U);
    expect_eq(high_d.max_transit_steps, 32U);

    struct editor_light_tier_params med_d = editor_light_apply_draft(med);
    expect(med_d.draft);
    expect_near(med_d.scale, 0.25f, 1e-6f);

    // 2. Auto sticky activation: 3x >25 ms, ignores pre-gesture frames, zero oscillation.
    struct editor_draft_state st = {0};
    sys_ts t0 = 1000ULL * sys_msec;
    (void) engine_test_take_wake();
    // false -> true !hold transitions (On and Auto) arm engine_wake_pending().
    expect(editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_on, .base_tier = engine_gpu_tier_high,
        .hold = false, .cam_impulse = true, .now = t0, .cur_seq = 1ULL,
    }));
    expect_eq(engine_test_take_wake(), t0 + 200ULL * sys_msec);

    st = (struct editor_draft_state) {0};
    expect(editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_high,
        .hold = false, .cam_impulse = true, .now = t0, .cur_seq = 2ULL,
        .ready = { .has = true, .seq = 2ULL, .frame_ns = 70ULL * sys_msec },
    }));
    expect_eq(engine_test_take_wake(), t0 + 200ULL * sys_msec);

    st = (struct editor_draft_state) {0};
    // Gesture opens at seq=10; stale slow frame seq=9 (<10) MUST be ignored.
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_high,
        .hold = true, .now = t0, .cur_seq = 10ULL,
        .ready = { .has = true, .seq = 9ULL, .frame_ns = 80ULL * sys_msec },
    }));
    // 1st in-gesture slow frame (28 ms > 25 ms): still false, slow_streak=1.
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_high,
        .hold = true, .now = t0 + 28ULL * sys_msec, .cur_seq = 11ULL,
        .ready = { .has = true, .seq = 10ULL, .frame_ns = 28ULL * sys_msec },
    }));
    // Repeated evaluation of same ready_seq=10 does not double-count.
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_high,
        .hold = true, .now = t0 + 30ULL * sys_msec, .cur_seq = 11ULL,
        .ready = { .has = true, .seq = 10ULL, .frame_ns = 28ULL * sys_msec },
    }));
    // 2nd consecutive slow frame (seq=11, 27 ms): still false, slow_streak=2.
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_high,
        .hold = true, .now = t0 + 56ULL * sys_msec, .cur_seq = 12ULL,
        .ready = { .has = true, .seq = 11ULL, .frame_ns = 27ULL * sys_msec },
    }));
    // 3rd consecutive in-gesture slow frame (seq=12, 26 ms): activates draft!
    expect(editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_high,
        .hold = true, .now = t0 + 82ULL * sys_msec, .cur_seq = 13ULL,
        .ready = { .has = true, .seq = 12ULL, .frame_ns = 26ULL * sys_msec },
    }));
    // Subsequent fast 2 ms frames while dragging MUST stay draft (zero oscillation).
    for (uint64_t s = 13ULL; s <= 15ULL; ++s) {
        expect(editor_draft_step(&st, (struct editor_draft_step_in) {
            .mode = map_draft_auto, .base_tier = engine_gpu_tier_high,
            .hold = true, .now = t0 + (85ULL + s) * sys_msec, .cur_seq = s + 1ULL,
            .ready = { .has = true, .seq = s, .frame_ns = 2ULL * sys_msec },
        }));
    }
    // Release hold -> stays active during 200 ms cooldown, settles at >= 200 ms.
    sys_ts rel_ts = t0 + 100ULL * sys_msec;
    expect(editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_high,
        .hold = false, .now = rel_ts + 100ULL * sys_msec, .cur_seq = 16ULL,
        .ready = { .has = true, .seq = 15ULL, .frame_ns = 2ULL * sys_msec },
    }));
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_high,
        .hold = false, .now = rel_ts + 200ULL * sys_msec, .cur_seq = 17ULL,
        .ready = { .has = true, .seq = 16ULL, .frame_ns = 2ULL * sys_msec },
    }));

    // 3. Single >=66.7 ms severe spike triggers immediately; slow-fast-slow resets streak.
    st = (struct editor_draft_state) {0};
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_medium,
        .hold = true, .now = t0, .cur_seq = 20ULL,
        .ready = { .has = true, .seq = 20ULL, .frame_ns = 28ULL * sys_msec },
    }));
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_medium,
        .hold = true, .now = t0 + 10ULL * sys_msec, .cur_seq = 21ULL,
        .ready = { .has = true, .seq = 21ULL, .frame_ns = 15ULL * sys_msec },
    }));
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_medium,
        .hold = true, .now = t0 + 20ULL * sys_msec, .cur_seq = 22ULL,
        .ready = { .has = true, .seq = 22ULL, .frame_ns = 35ULL * sys_msec },
    }));
    expect(editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_auto, .base_tier = engine_gpu_tier_medium,
        .hold = true, .now = t0 + 30ULL * sys_msec, .cur_seq = 23ULL,
        .ready = { .has = true, .seq = 23ULL, .frame_ns = 70ULL * sys_msec },
    }));

    // 4. Low tier no-op floor & Off mode never activate draft.
    st = (struct editor_draft_state) {0};
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_on, .base_tier = engine_gpu_tier_low,
        .hold = true, .now = t0, .cur_seq = 30ULL,
        .ready = { .has = true, .seq = 30ULL, .frame_ns = 100ULL * sys_msec },
    }));
    expect(!editor_draft_step(&st, (struct editor_draft_step_in) {
        .mode = map_draft_off, .base_tier = engine_gpu_tier_high,
        .hold = true, .now = t0, .cur_seq = 31ULL,
        .ready = { .has = true, .seq = 31ULL, .frame_ns = 100ULL * sys_msec },
    }));

    // 5. Live headless integration: High + Draft On triggers during pan, Low stays no-op,
    //    and chrome_drain_assets() settles immediately.
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map_prefs_cfg prefs = *session_prefs();
    prefs.light_quality = map_light_quality_high;
    prefs.draft_mode = map_draft_on;
    require(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));
    session_set_lighting(true);
    engine_step();
    engine_perf_flush();

    const struct engine_perf_frame *f = engine_perf_latest_ready();
    require_not_null(f);
    expect_near(f->counts.light.scale, 1.0f, 1e-6f);
    expect(!f->counts.light.draft);

    // Pure camera pan/zoom is served by cached world-space light tiles and must NOT
    // engage Draft (which would invalidate the entire tile pool twice).
    session_set_cam_center(make_pt(10.0, 9.0));
    engine_step();
    engine_perf_flush();
    f = engine_perf_latest_ready();
    require_not_null(f);
    expect_near(f->counts.light.scale, 1.0f, 1e-6f);
    expect(!f->counts.light.draft);

    // Active light edit drag engages Draft on High (0.5x + draft = true), then settles.
    struct map_level *lvl = map_active_level(session_map());
    require_not_null(lvl);
    struct map_light lt = map_light_default(map_light_point);
    lt.pos = make_pt(10.0, 9.0);
    lt.radius.outer = 4.0f;
    map_id lid = session_add_light(lvl->id, &lt);
    map_light_free(&lt);
    require(lid != map_id_nil);
    editor_set_dyn_light(lid);
    engine_step();
    engine_perf_flush();
    f = engine_perf_latest_ready();
    require_not_null(f);
    expect_near(f->counts.light.scale, 0.5f, 1e-6f);
    expect(f->counts.light.draft);

    editor_set_dyn_light(map_id_nil);
    chrome_drain_assets();
    engine_perf_flush();
    f = engine_perf_latest_ready();
    require_not_null(f);
    expect_near(f->counts.light.scale, 1.0f, 1e-6f);
    expect(!f->counts.light.draft);

    // Low quality ignores Draft even during active edit drag.
    prefs.light_quality = map_light_quality_low;
    prefs.draft_mode = map_draft_on;
    require(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));
    editor_set_dyn_light(lid);
    engine_step();
    engine_perf_flush();
    f = engine_perf_latest_ready();
    require_not_null(f);
    expect_near(f->counts.light.scale, 0.25f, 1e-6f);
    expect(!f->counts.light.draft);
    editor_set_dyn_light(map_id_nil);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_light_catalog_refresh_invalidation(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    struct map_level *lvl1 = map_active_level(m);
    require_not_null(lvl1);

    map_id floor_area = area_test_add_rect(lvl1->id, make_pt(1.0, 1.0), make_pt(10.0, 8.0));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.floor.tint = make_rgba(120, 160, 100, 255);
    require(expect_ne(session_add_area_op(floor_area, lvl1->active_layer, &fop), map_id_nil));
    map_area_op_free(&fop);

    struct map_light pt = map_light_default(map_light_point);
    pt.pos = make_pt(5.0, 5.0);
    pt.radius.outer = 4.0f;
    pt.intensity = 1.5f;
    require(expect_ne(session_add_light(lvl1->id, &pt), map_id_nil));
    map_light_free(&pt);

    map_id lvl2 = session_add_level(str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));
    expect(session_set_level_bg(lvl2, str_nil(), 0, 0, 1.0, rgba_white(), true, 0));
    expect(session_set_active_level(lvl2));

    session_set_lighting(true);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(5.0, 5.0));
    engine_step();

    require_not_null(ed->blur.light.cache);
    uint64_t cache_gen0 = ed->cache.gen;
    uint64_t blur_cnt0 = ed->blur.render_count;
    uint64_t blur_baked0 = render_light_cache_baked_count(ed->blur.light.cache);
    expect_ge(blur_cnt0, 1ULL);
    expect_ge(blur_baked0, 1ULL);

    // 1. session_topic_catalog invalidates mesh cache, blur light cache, and active light cache.
    session_emit(session_topic_catalog);
    engine_step();
    expect_gt(ed->cache.gen, cache_gen0);
    expect_gt(ed->blur.render_count, blur_cnt0);
    expect_gt(render_light_cache_baked_count(ed->blur.light.cache), blur_baked0);

    expect(session_set_active_level(lvl1->id));
    engine_step();
    require_not_null(ed->light.cache);
    uint64_t alb0 = ed->light.alb.render_count;
    uint64_t baked0 = render_light_cache_baked_count(ed->light.cache);
    uint64_t gen1 = ed->cache.gen;
    session_emit(session_topic_catalog);
    engine_step();
    expect_gt(ed->cache.gen, gen1);
    expect_gt(ed->light.alb.render_count, alb0);
    expect_gt(render_light_cache_baked_count(ed->light.cache), baked0);

    // 2. Hidden-view fallback: edit_len == 0 with entities/lights/layers/pick topics
    //    invalidates both ed->light and ed->blur.
    expect(session_set_active_level(lvl2));
    engine_step();
    uint64_t blur_hid0 = ed->blur.render_count;
    chrome_hide(chrome_view_editor);
    session_emit(session_topic_entities);
    engine_step();
    chrome_show(chrome_view_editor);
    engine_step();
    expect_gt(ed->blur.render_count, blur_hid0);

    expect(session_set_active_level(lvl1->id));
    engine_step();
    uint64_t alb_hid0 = ed->light.alb.render_count;
    uint64_t baked_hid0 = render_light_cache_baked_count(ed->light.cache);
    session_emit(session_topic_lights);
    engine_step();
    expect_eq(ed->light.alb.render_count, alb_hid0);
    expect_gt(render_light_cache_baked_count(ed->light.cache), baked_hid0);

    uint64_t alb_hid1 = ed->light.alb.render_count;
    uint64_t baked_hid1 = render_light_cache_baked_count(ed->light.cache);
    session_emit(session_topic_layers);
    engine_step();
    expect_gt(ed->light.alb.render_count, alb_hid1);
    expect_gt(render_light_cache_baked_count(ed->light.cache), baked_hid1);

    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_light_roof_height_and_lights_banding(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    if (m->grid.w < 20 || m->grid.h < 14)
        require(session_resize_map(0, 0, 20 - m->grid.w, 14 - m->grid.h));
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    // Pin High quality so 1.0x lighting and bands render deterministically.
    struct map_prefs_cfg prefs = *session_prefs();
    prefs.light_quality = map_light_quality_high;
    require(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));

    map_id wall_lyr = lvl->active_layer;
    expect(session_set_layer_height(wall_lyr, 3.0, 0));

    struct map_layer_def fl_def = {
        .name = strbuf_from(str_lit("Ground")),
        .shadow_h = 0.0,
        .visible = true,
        .printable = true,
    };
    map_id floor_lyr = session_add_layer(lvl->id, &fl_def, 0);
    map_layer_def_free(&fl_def);
    require(expect_ne(floor_lyr, map_id_nil));

    map_id floor_area = area_test_add_rect(lvl->id, make_pt(0.5, 0.5), make_pt(19.5, 13.5));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.floor.tint = make_rgba(220, 220, 220, 255);
    require(expect_ne(session_add_area_op(floor_area, floor_lyr, &fop), map_id_nil));
    map_area_op_free(&fop);

    // 1. roof_height tracking: oblique Dusk sun (az=152 deg, el=17 deg) casts WSW roof shadow
    //    from roofed area [8, 15] x [4, 10] with wall op on wall_lyr (h = 3.0 -> sweep ~9.8).
    struct map_light_env env = map_light_env_default();
    env.ambient.out = (struct map_light_amb) {
        .enabled = true, .color = make_rgba(20, 24, 32, 255), .intensity = 0.05f,
    };
    env.ambient.in = env.ambient.out;
    env.sun = (typeof(env.sun)) {
        .enabled = true,
        .color = rgba_white(),
        .intensity = 1.6f,
        .azimuth = (float) (152.0 * M_PI / 180.0),
        .elevation = (float) (17.0 * M_PI / 180.0),
        .softness = 0.02f,
    };
    env.shadows = (typeof(env.shadows)) { .obj_shadows = false };
    env.ao.strength = 0.0f;
    env.grade = (typeof(env.grade)) { .exposure = 1.0f, .knee = 1.0f };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Dusk"), 0));

    map_id roof_area = area_test_add_rect(lvl->id, make_pt(8.0, 4.0), make_pt(15.0, 10.0));
    require(expect_ne(roof_area, map_id_nil));
    expect(session_set_area_props(roof_area, str_lit("House"), true));
    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.wall.light.mode = map_wall_light_opaque;
    wop.wall.light.height = map_wall_height_layer;
    require(expect_ne(session_add_area_op(roof_area, wall_lyr, &wop), map_id_nil));
    map_area_op_free(&wop);

    session_set_lighting(true);
    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(8.0, 7.0));
    engine_step();

    expect_near(ed->light.last.roof_height, 3.0f, 1e-4f);
    // Probe at (5.5, 7.5): 2.5 cells west of x=8.0 -> blocked when roof_height=3.0 (reach 9.81).
    struct pos probe_px = editor_world_to_screen(make_pt(5.5, 7.5));
    {
        locus_cleanup(image_free) struct image img_tall = engine_capture();
        expect_lt(light_test_luma(light_test_sample(&img_tall, probe_px)), 120U);
    }

    // Lowering wall_lyr shadow_h to 0.5 updates roof_height to 0.5 and re-syncs env,
    // shrinking the roof sun reach to 1.63 cells so (5.5, 7.5) becomes sunlit.
    expect(session_set_layer_height(wall_lyr, 0.5, 0));
    engine_step();
    expect_near(ed->light.last.roof_height, 0.5f, 1e-4f);
    {
        locus_cleanup(image_free) struct image img_low = engine_capture();
        expect_gt(light_test_luma(light_test_sample(&img_low, probe_px)), 400U);
    }

    // 2. lights-scoped banding invalidation: changing grade.bands / scope / band_soft
    //    must invalidate static tiles & push updated local-light banding params.
    env.sun.enabled = false;
    env.grade.scope = map_light_bands_lights;
    env.grade.bands = 0U;
    env.grade.band_soft = 0.0f;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("SmoothLights"), 0));

    struct map_light pt = map_light_default(map_light_point);
    pt.pos = make_pt(8.0, 7.0);
    pt.z = 1.5f;
    pt.radius.outer = 5.0f;
    pt.radius.core = 0.5f;
    pt.intensity = 1.8f;
    pt.style_bands = 0U;
    pt.color.center = rgba_white();
    pt.color.edge = rgba_white();
    require(expect_ne(session_add_light(lvl->id, &pt), map_id_nil));
    map_light_free(&pt);
    engine_step();

    require_not_null(ed->light.cache);
    uint64_t baked_smooth = render_light_cache_baked_count(ed->light.cache);
    locus_cleanup(image_free) struct image img_smooth = engine_capture();

    env.grade.bands = 3U;
    env.grade.band_soft = 0.0f;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("BandedLights"), 0));
    engine_step();
    uint64_t baked_banded = render_light_cache_baked_count(ed->light.cache);
    expect_gt(baked_banded, baked_smooth);
    locus_cleanup(image_free) struct image img_banded = engine_capture();
    expect(editor_rects_differ(&img_smooth, &img_banded,
            chrome_elem_rect(chrome_view_editor, str_lit("canvas"))));

    env.grade.band_soft = 0.9f;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("SoftBandedLights"), 0));
    engine_step();
    expect_gt(render_light_cache_baked_count(ed->light.cache), baked_banded);
    locus_cleanup(image_free) struct image img_soft = engine_capture();
    expect(editor_rects_differ(&img_banded, &img_soft,
            chrome_elem_rect(chrome_view_editor, str_lit("canvas"))));

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_light_wall_drag_and_roofed_union(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    if (m->grid.w < 20 || m->grid.h < 14)
        require(session_resize_map(0, 0, 20 - m->grid.w, 14 - m->grid.h));
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_prefs_cfg prefs = *session_prefs();
    prefs.light_quality = map_light_quality_high;
    require(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));

    map_id floor_area = area_test_add_rect(lvl->id, make_pt(0.5, 0.5), make_pt(19.5, 13.5));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.floor.tint = make_rgba(220, 220, 220, 255);
    require(expect_ne(session_add_area_op(floor_area, lvl->active_layer, &fop), map_id_nil));
    map_area_op_free(&fop);

    // 1. Cross-tile wall vertex drag invalidation:
    //    At 1.0x (64 ppc), tiles are 4x4 cells. Light at (6, 2) casts downward shadow
    //    across wall [(2, 3.5) -> (6, 3.5)] spanning tiles (0, 0) & (1, 0).
    //    Dragging the right endpoint across tile boundary into (10, 5.5) [tile (2, 1)]
    //    must invalidate & cast shadow onto (8.0, 5.5).
    struct map_light_env env = map_light_env_default();
    env.sun.enabled = false;
    env.ambient.out = (struct map_light_amb) {
        .enabled = true, .color = make_rgba(12, 14, 20, 255), .intensity = 0.04f,
    };
    env.ambient.in = env.ambient.out;
    env.shadows = (typeof(env.shadows)) { .obj_shadows = false };
    env.ao.strength = 0.0f;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Local"), 0));

    struct map_light pt = map_light_default(map_light_point);
    pt.pos = make_pt(6.0, 2.0);
    pt.z = 1.5f;
    pt.radius.outer = 7.0f;
    pt.radius.core = 0.5f;
    pt.intensity = 2.0f;
    pt.color.center = rgba_white();
    pt.color.edge = rgba_white();
    map_id pt_id = session_add_light(lvl->id, &pt);
    require(expect_ne(pt_id, map_id_nil));
    map_light_free(&pt);

    struct map_wall w = map_wall_default();
    w.style.light.height = map_wall_height_infinite;
    map_curve_push(&w.curve, make_pt(2.0, 3.5));
    map_curve_push(&w.curve, make_pt(6.0, 3.5));
    map_id wid = session_add_wall(lvl->active_layer, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));

    session_set_lighting(true);
    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(7.0, 4.5));
    chrome_workspace_set_tool(session_tool_select, false);
    engine_step();

    // Sample at (8.0, 5.5) in tile (2, 1): initially unoccluded by the wall.
    struct pos p_shadow_new = editor_world_to_screen(make_pt(8.0, 5.5));
    {
        locus_cleanup(image_free) struct image img0 = engine_capture();
        expect_gt(light_test_luma(light_test_sample(&img0, p_shadow_new)), 180U);
    }

    uint64_t baked0 = render_light_cache_baked_count(ed->light.cache);
    // Drag wall endpoint (6.0, 3.5) -> (10.0, 5.5) across tile boundary into tile (2, 1).
    locus_cleanup(map_curve_free) struct map_curve moved_w = {0};
    map_curve_push(&moved_w, make_pt(2.0, 3.5));
    map_curve_push(&moved_w, make_pt(10.0, 5.5));
    expect(session_set_entity_curve(wid, &moved_w, str_lit("Drag Wall"), 0));
    engine_step();
    expect_gt(render_light_cache_baked_count(ed->light.cache), baked0);

    {
        locus_cleanup(image_free) struct image img1 = engine_capture();
        expect_lt(light_test_luma(light_test_sample(&img1, p_shadow_new)), 80U);
    }

    // 2. Roofed area boolean union & unroofing sun-sweep invalidation.
    map_id del_ids[2] = { wid, pt_id };
    expect(session_del_entities(del_ids, 2));
    expect(session_set_layer_height(lvl->active_layer, 3.0, 0));
    env.sun = (typeof(env.sun)) {
        .enabled = true,
        .color = rgba_white(),
        .intensity = 1.6f,
        .azimuth = (float) (152.0 * M_PI / 180.0),
        .elevation = (float) (17.0 * M_PI / 180.0),
        .softness = 0.02f,
    };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Dusk"), 0));

    map_id roof_area = area_test_add_rect(lvl->id, make_pt(8.0, 2.0), make_pt(13.0, 7.0));
    require(expect_ne(roof_area, map_id_nil));
    expect(session_set_area_props(roof_area, str_lit("Roof"), true));
    engine_step();

    // Point at (5.5, 4.5) in tile (1, 1) is west of roof [8..13] and roof-blocked.
    struct pos p_roof_sweep = editor_world_to_screen(make_pt(5.5, 4.5));
    {
        locus_cleanup(image_free) struct image img_roofed = engine_capture();
        expect_lt(light_test_luma(light_test_sample(&img_roofed, p_roof_sweep)), 120U);
    }

    uint64_t baked_roof0 = render_light_cache_baked_count(ed->light.cache);
    expect(session_set_area_props(roof_area, str_lit("Roof"), false));
    engine_step();
    expect_gt(render_light_cache_baked_count(ed->light.cache), baked_roof0);
    {
        locus_cleanup(image_free) struct image img_unroofed = engine_capture();
        expect_gt(light_test_luma(light_test_sample(&img_unroofed, p_roof_sweep)), 400U);
    }

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_light_live_budget_zoom_and_telemetry(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_light_env env = map_light_env_default();
    env.sun.enabled = true;
    env.sun.intensity = 1.2f;
    env.shadows.obj_shadows = true;
    env.shadows.smooth_obj_edges = true;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Live"), 0));
    expect(session_set_layer_height(lvl->active_layer, 1.5, 0));

    struct map_object obj = map_object_default();
    obj.pos = make_pt(6.0, 4.0);
    (void) session_add_object(lvl->active_layer, &obj);
    map_object_free(&obj);

    struct map_prefs_cfg prefs = *session_prefs();
    prefs.light_quality = map_light_quality_high;
    prefs.draft_mode = map_draft_auto;
    require(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));

    // Exercise the real live-budget path (non-zero budgets, defer_lod, idle prefetch,
    // GPU perf stage scoping) headlessly so live-only regressions cannot slip past CI.
    ed->light.force_live_budget = true;
    engine_perf_set_detailed(engine_perf_src_hud, true);
    session_set_lighting(true);
    session_set_cam_center(make_pt(8.0, 6.0));
    session_set_zoom(1.0);
    engine_step();
    engine_perf_flush();

    const double zooms[] = { 0.6, 0.85, 1.2, 1.7, 2.3, 1.4, 0.75 };
    for (size_t i = 0; i < array_len(zooms); ++i) {
        session_set_zoom(zooms[i]);
        session_set_cam_center(make_pt(8.0 + (double) i * 0.4, 6.0 + (double) i * 0.3));
        engine_step();
        engine_perf_flush();

        const struct engine_perf_frame *f = engine_perf_latest_ready();
        require_not_null(f);
        // Pure camera pan/zoom must never trigger Auto-Draft cache thrashing.
        expect(!f->counts.light.draft);

        // Verify GPU work on heavy lighting frames is attributed to named stages
        // (no giant unscoped "grey" bar hiding height-blur or tile-copy work).
        if (f->detailed && f->gpu_ready && f->total.gpu_ns >= 2ULL * sys_msec) {
            uint64_t stage_sum = 0;
            for (size_t s = 0; s < engine_perf_stage_len; ++s)
                stage_sum += f->stage.gpu_ns[s];
            expect_ge(stage_sum * 100ULL, f->total.gpu_ns * 70ULL);
        }
    }

    // Lighting RTs VRAM must stay well below runaway 600 MB bloat.
    uint64_t rt_bytes = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];
    expect_lt(rt_bytes, 300ULL * 1024ULL * 1024ULL);

    engine_perf_set_detailed(engine_perf_src_hud, false);
    ed->light.force_live_budget = false;
    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void check_light_cache_cold_parity(
        struct editor *ed,
        struct rect canvas,
        const struct image *before,
        const char *label)
{
    test_scope("%s", label) {
        locus_cleanup(image_free) struct image img_inc = engine_capture();

        uint32_t max_change = 0;
        for (unit y = canvas.y; y < canvas.y + canvas.h; ++y) {
            for (unit x = canvas.x; x < canvas.x + canvas.w; ++x) {
                size_t ix = (size_t) y * (size_t) before->w + (size_t) x;
                struct rgba a = before->px[ix];
                struct rgba b = img_inc.px[ix];
                uint32_t dr = (uint32_t) abs((int) a.r - (int) b.r);
                uint32_t dg = (uint32_t) abs((int) a.g - (int) b.g);
                uint32_t db = (uint32_t) abs((int) a.b - (int) b.b);
                max_change = locus_max(max_change, locus_max(dr, locus_max(dg, db)));
            }
        }
        expect_ge(max_change, 20U);

        render_light_cache_invalidate_all(ed->light.cache, true);
        engine_step();
        locus_cleanup(image_free) struct image img_cold = engine_capture();

        uint32_t max_diff = 0;
        unit bad_x = 0, bad_y = 0;
        struct rgba bad_inc = {0}, bad_cold = {0};
        for (unit y = canvas.y; y < canvas.y + canvas.h; ++y) {
            for (unit x = canvas.x; x < canvas.x + canvas.w; ++x) {
                size_t ix = (size_t) y * (size_t) img_inc.w + (size_t) x;
                struct rgba a = img_inc.px[ix];
                struct rgba b = img_cold.px[ix];
                uint32_t dr = (uint32_t) abs((int) a.r - (int) b.r);
                uint32_t dg = (uint32_t) abs((int) a.g - (int) b.g);
                uint32_t db = (uint32_t) abs((int) a.b - (int) b.b);
                uint32_t d = locus_max(dr, locus_max(dg, db));
                if (d > max_diff) {
                    max_diff = d;
                    bad_x = x;
                    bad_y = y;
                    bad_inc = a;
                    bad_cold = b;
                }
            }
        }
        test_scope("at (%ld,%ld) inc=(%u,%u,%u) cold=(%u,%u,%u)",
                (long) bad_x, (long) bad_y,
                bad_inc.r, bad_inc.g, bad_inc.b,
                bad_cold.r, bad_cold.g, bad_cold.b)
        {
            expect_le(max_diff, 1U);
        }
    }
}

static void t_editor_light_regional_invalidation_parity(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1024, 768),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    require_not_null(m);
    if (m->grid.w < 24 || m->grid.h < 18)
        require(session_resize_map(0, 0, 24 - m->grid.w, 18 - m->grid.h));
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_prefs_cfg prefs = *session_prefs();
    prefs.light_quality = map_light_quality_high;
    require(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));

    map_id floor_area = area_test_add_rect(lvl->id, make_pt(0.5, 0.5), make_pt(23.5, 17.5));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.floor.tint = make_rgba(220, 220, 220, 255);
    require(expect_ne(session_add_area_op(floor_area, lvl->active_layer, &fop), map_id_nil));
    map_area_op_free(&fop);

    // Separate caster layer with finite height so walls/objects cast long shadows.
    struct map_layer_def cdef = {
        .name = strbuf_from(str_lit("Casters")),
        .shadow_h = 2.4,
        .visible = true,
        .printable = true,
    };
    map_id caster_lyr = session_add_layer(lvl->id, &cdef, lvl->layers.len);
    map_layer_def_free(&cdef);
    require(expect_ne(caster_lyr, map_id_nil));

    // Diagonal soft sun + local point light spanning multiple 4x4 tiles at 1.0x zoom.
    struct map_light_env env = map_light_env_default();
    env.ambient.out = (struct map_light_amb) {
        .enabled = true, .color = make_rgba(40, 48, 64, 255), .intensity = 0.20f,
    };
    env.ambient.in = env.ambient.out;
    env.sun = (typeof(env.sun)) {
        .enabled = true,
        .color = rgba_white(),
        .intensity = 1.4f,
        .azimuth = 2.50f,
        .elevation = 0.28f,
        .softness = 0.08f,
    };
    env.shadows = (typeof(env.shadows)) {
        .hard_walls = false,
        .obj_shadows = true,
        .smooth_obj_edges = true,
        .soft_obj_shadows = true,
    };
    env.ao = (typeof(env.ao)) { .enabled = true, .radius = 0.85f, .strength = 0.45f };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Parity"), 0));

    struct map_light pt = map_light_default(map_light_point);
    pt.pos = make_pt(14.5, 9.0);
    pt.z = 1.5f;
    pt.radius.outer = 7.5f;
    pt.radius.core = 0.5f;
    pt.radius.source = 0.35f;
    pt.intensity = 1.6f;
    pt.color.center = make_rgba(255, 220, 160, 255);
    pt.color.edge = make_rgba(255, 180, 100, 255);
    require(expect_ne(session_add_light(lvl->id, &pt), map_id_nil));
    map_light_free(&pt);

    session_set_lighting(true);
    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(11.0, 9.0));
    chrome_workspace_set_tool(session_tool_select, false);
    engine_step();
    require_not_null(ed->light.cache);
    struct rect canvas = editor_canvas_rect();

    // 1. Infinite-height wall moved & deleted under diagonal soft sun + local light.
    struct map_wall inf_w = map_wall_default();
    inf_w.style.light.height = map_wall_height_infinite;
    map_curve_push(&inf_w.curve, make_pt(12.0, 6.5));
    map_curve_push(&inf_w.curve, make_pt(12.0, 10.5));
    map_id inf_wid = session_add_wall(caster_lyr, &inf_w);
    map_wall_free(&inf_w);
    require(expect_ne(inf_wid, map_id_nil));
    engine_step();

    {
        locus_cleanup(image_free) struct image before = engine_capture();
        expect(session_move_entities(&inf_wid, 1, 1.5, -1.0, 0));
        engine_step();
        check_light_cache_cold_parity(
                ed, canvas, &before, "inf wall move");
    }
    {
        locus_cleanup(image_free) struct image before = engine_capture();
        expect(session_del_entities(&inf_wid, 1));
        engine_step();
        check_light_cache_cold_parity(
                ed, canvas, &before, "inf wall delete");
    }

    // 2. Finite-height wall moved & deleted under low sun (editor_light_sun_sweep).
    struct map_wall fin_w = map_wall_default();
    fin_w.style.light.height = map_wall_height_layer;
    map_curve_push(&fin_w.curve, make_pt(13.0, 7.0));
    map_curve_push(&fin_w.curve, make_pt(13.0, 10.5));
    map_id fin_wid = session_add_wall(caster_lyr, &fin_w);
    map_wall_free(&fin_w);
    require(expect_ne(fin_wid, map_id_nil));
    engine_step();

    {
        locus_cleanup(image_free) struct image before = engine_capture();
        expect(session_move_entities(&fin_wid, 1, -1.5, 1.2, 0));
        engine_step();
        check_light_cache_cold_parity(
                ed, canvas, &before, "finite wall move");
    }
    {
        locus_cleanup(image_free) struct image before = engine_capture();
        expect(session_del_entities(&fin_wid, 1));
        engine_step();
        check_light_cache_cold_parity(
                ed, canvas, &before, "finite wall delete");
    }

    // 3. Shadow-casting object moved & deleted under local light + low sun.
    struct map_object obj = map_object_default();
    obj.pos = make_pt(13.0, 8.5);
    obj.scale = 1.5;
    map_id oid = session_add_object(caster_lyr, &obj);
    map_object_free(&obj);
    require(expect_ne(oid, map_id_nil));
    engine_step();

    {
        locus_cleanup(image_free) struct image before = engine_capture();
        expect(session_move_entities(&oid, 1, -2.0, 1.5, 0));
        engine_step();
        check_light_cache_cold_parity(
                ed, canvas, &before, "height object move");
    }
    {
        locus_cleanup(image_free) struct image before = engine_capture();
        expect(session_del_entities(&oid, 1));
        engine_step();
        check_light_cache_cold_parity(
                ed, canvas, &before, "height object delete");
    }

    // 4. Local-light shadow wedge for height casters (sun off, large radius spanning
    //    multiple tiles beyond overscan): moving/deleting the object must clear far shadows.
    env.sun.enabled = false;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("NoSun"), 0));
    struct map_light wide_pt = map_light_default(map_light_point);
    wide_pt.pos = make_pt(2.0, 9.0);
    wide_pt.z = 1.6f;
    wide_pt.radius.outer = 15.0f;
    wide_pt.radius.core = 0.5f;
    wide_pt.radius.source = 0.25f;
    wide_pt.intensity = 2.0f;
    wide_pt.color.center = make_rgba(255, 240, 200, 255);
    wide_pt.color.edge = make_rgba(255, 200, 140, 255);
    require(expect_ne(session_add_light(lvl->id, &wide_pt), map_id_nil));
    map_light_free(&wide_pt);

    struct map_object far_obj = map_object_default();
    far_obj.pos = make_pt(3.5, 9.0);
    far_obj.scale = 1.2;
    map_id far_oid = session_add_object(caster_lyr, &far_obj);
    map_object_free(&far_obj);
    require(expect_ne(far_oid, map_id_nil));
    session_set_cam_center(make_pt(10.0, 9.0));
    engine_step();

    {
        locus_cleanup(image_free) struct image before = engine_capture();
        expect(session_del_entities(&far_oid, 1));
        engine_step();
        check_light_cache_cold_parity(
                ed, canvas, &before, "wide local light height object delete");
    }

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void t_editor_light_portal_preview_albedo_cache(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    require_not_null(m);
    require(session_resize_map(0, 0, 16 - m->grid.w, 16 - m->grid.h));
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    map_id wall_lyr = lvl->active_layer;
    struct map_wall w = map_wall_default();
    w.style.scale = 0.6;
    w.style.tint = make_rgba(235, 50, 40, 255);
    map_curve_push(&w.curve, make_pt(4.0, 8.0));
    map_curve_push(&w.curve, make_pt(12.0, 8.0));
    map_id wid = session_add_wall(wall_lyr, &w);
    map_wall_free(&w);
    require(expect_ne(wid, map_id_nil));

    struct map_light_env env = map_light_env_default();
    env.ambient.out.enabled = true;
    env.ambient.out.color = rgba_white();
    env.ambient.out.intensity = 1.0f;
    env.sun.enabled = false;
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Flat"), 0));

    session_set_lighting(true);
    session_set_grid(false);
    session_set_zoom(2.0);
    session_set_cam_center(make_pt(8.0, 8.0));
    chrome_workspace_set_tool(session_tool_select, false);

    // Warm rt->alb.cache with the solid wall.
    engine_step();
    engine_step();
    struct pos mid = editor_world_to_screen(make_pt(8.0, 8.0));
    locus_cleanup(image_free) struct image solid_img = engine_capture();
    struct rgba px_solid = *image_at(&solid_img, (uint32_t) mid.x, (uint32_t) mid.y);
    expect_gt(px_solid.r, 150);

    // Activate an in-place wall-cut portal preview without emitting session topics:
    // rt->alb.cache must miss and split the wall at (8, 8).
    locus_cleanup(map_portal_free) struct map_portal prev = map_portal_default();
    prev.host.id = wid;
    prev.host.seg.ix = 0;
    prev.host.seg.t = 0.5;
    prev.scale = 1.5;
    prev.cut.enabled = true;
    editor_set_portal_preview(&prev);
    engine_step();

    locus_cleanup(image_free) struct image cut_img = engine_capture();
    struct rgba px_cut = *image_at(&cut_img, (uint32_t) mid.x, (uint32_t) mid.y);
    expect_lt(px_cut.r, 90);

    // Moving the preview along the same wall must also bust rt->alb.cache.
    prev.host.seg.t = 0.25;
    editor_set_portal_preview(&prev);
    engine_step();

    struct pos qtr = editor_world_to_screen(make_pt(6.0, 8.0));
    locus_cleanup(image_free) struct image moved_img = engine_capture();
    struct rgba px_old = *image_at(&moved_img, (uint32_t) mid.x, (uint32_t) mid.y);
    struct rgba px_new = *image_at(&moved_img, (uint32_t) qtr.x, (uint32_t) qtr.y);
    expect_gt(px_old.r, 150);
    expect_lt(px_new.r, 90);

    // Clearing preview must restore the solid wall immediately.
    editor_set_portal_preview(nullptr);
    engine_step();

    locus_cleanup(image_free) struct image restored_img = engine_capture();
    struct rgba px_restored = *image_at(&restored_img, (uint32_t) mid.x, (uint32_t) mid.y);
    expect_gt(px_restored.r, 150);

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}

static void check_oracle_live_vs_cold(
        struct editor *ed, struct rect canvas, const char *step_label)
{
    locus_cleanup(image_free) struct image live = engine_capture();

    render_light_cache_invalidate_all(ed->light.cache, true);
    ed->light.dirty.albedo = true;
    engine_step();
    locus_cleanup(image_free) struct image cold = engine_capture();

    uint32_t max_diff = 0;
    uint32_t diff_gt1 = 0;
    unit bad_x = 0, bad_y = 0;
    struct rgba a_bad = {0}, b_bad = {0};
    for (unit y = canvas.y; y < canvas.y + canvas.h; ++y) {
        for (unit x = canvas.x; x < canvas.x + canvas.w; ++x) {
            size_t ix = (size_t) y * (size_t) live.w + (size_t) x;
            struct rgba a = live.px[ix];
            struct rgba b = cold.px[ix];
            uint32_t dr = (uint32_t) abs((int) a.r - (int) b.r);
            uint32_t dg = (uint32_t) abs((int) a.g - (int) b.g);
            uint32_t db = (uint32_t) abs((int) a.b - (int) b.b);
            uint32_t d = locus_max(dr, locus_max(dg, db));
            if (d > 1U) diff_gt1++;
            if (d > max_diff) {
                max_diff = d;
                bad_x = x;
                bad_y = y;
                a_bad = a;
                b_bad = b;
            }
        }
    }
    // Sub-batch vs full-viewport batch bakes subtract different `world_area`
    // origins before `float32` wall/height packing, which can straddle a
    // denoised 32-column emitter bin by <= 3 LSB on isolated pixels; any missed
    // invalidation produces a large (>= 20 LSB) region error.
    test_scope("%s at (%ld,%ld) live=(%u,%u,%u) cold=(%u,%u,%u) gt1=%u",
            step_label, (long) bad_x, (long) bad_y,
            a_bad.r, a_bad.g, a_bad.b, b_bad.r, b_bad.g, b_bad.b, diff_gt1)
    {
        expect_le(max_diff, 3U);
        expect_le(diff_gt1, 8U);
    }
}

static void t_editor_light_wave1a_regressions(void);

static void t_editor_light_invalidation_oracle(void)
{
    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(640, 480),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    require_not_null(m);
    if (m->grid.w < 20 || m->grid.h < 20)
        require(session_resize_map(0, 0, 20 - m->grid.w, 20 - m->grid.h));
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_prefs_cfg prefs = *session_prefs();
    prefs.light_quality = map_light_quality_high;
    require(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));

    map_id floor_area = area_test_add_rect(lvl->id, make_pt(0.5, 0.5), make_pt(19.5, 19.5));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.floor.tint = make_rgba(215, 215, 215, 255);
    require(expect_ne(session_add_area_op(floor_area, lvl->active_layer, &fop), map_id_nil));
    map_area_op_free(&fop);

    map_id roof_area = area_test_add_rect(lvl->id, make_pt(5.0, 5.0), make_pt(11.0, 10.0));
    require(expect_ne(roof_area, map_id_nil));
    expect(session_set_area_props(roof_area, str_lit("Roof"), true));

    struct map_layer_def cdef = {
        .name = strbuf_from(str_lit("OracleCasters")),
        .shadow_h = 2.0,
        .visible = true,
        .printable = true,
    };
    map_id caster_lyr = session_add_layer(lvl->id, &cdef, lvl->layers.len);
    map_layer_def_free(&cdef);
    require(expect_ne(caster_lyr, map_id_nil));

    struct map_light_env env = map_light_env_default();
    env.ambient.out = (struct map_light_amb) {
        .enabled = true, .color = make_rgba(45, 55, 75, 255), .intensity = 0.25f,
    };
    env.ambient.in = (struct map_light_amb) {
        .enabled = true, .color = make_rgba(25, 25, 35, 255), .intensity = 0.12f,
    };
    env.sun = (typeof(env.sun)) {
        .enabled = true, .color = rgba_white(), .intensity = 1.3f,
        .azimuth = 1.1f, .elevation = 0.35f, .softness = 0.06f,
    };
    env.shadows = (typeof(env.shadows)) {
        .obj_shadows = true, .smooth_obj_edges = true, .soft_obj_shadows = true,
    };
    env.ao = (typeof(env.ao)) { .enabled = true, .radius = 0.8f, .strength = 0.4f };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("Oracle"), 0));

    locus_cleanup(arr_cleanup) map_id_arr walls = {0};
    locus_cleanup(arr_cleanup) map_id_arr objs = {0};
    locus_cleanup(arr_cleanup) map_id_arr lights = {0};

    // Seed initial wall, object, and wide local light.
    struct map_wall w0 = map_wall_default();
    w0.style.scale = 0.5;
    w0.style.tint = make_rgba(200, 70, 50, 255);
    map_curve_push(&w0.curve, make_pt(6.0, 8.0));
    map_curve_push(&w0.curve, make_pt(13.0, 8.0));
    map_id wid0 = session_add_wall(caster_lyr, &w0);
    map_wall_free(&w0);
    require(expect_ne(wid0, map_id_nil));
    arr_push(&walls, wid0);

    struct map_object o0 = map_object_default();
    o0.pos = make_pt(9.0, 11.0);
    o0.scale = 1.2;
    map_id oid0 = session_add_object(caster_lyr, &o0);
    map_object_free(&o0);
    require(expect_ne(oid0, map_id_nil));
    arr_push(&objs, oid0);

    struct map_light l0 = map_light_default(map_light_point);
    l0.pos = make_pt(4.0, 10.0);
    l0.z = 1.8f;
    l0.radius.outer = 14.0f;
    l0.radius.core = 0.8f;
    l0.radius.source = 0.3f;
    l0.intensity = 1.8f;
    l0.color.center = make_rgba(255, 225, 165, 255);
    l0.color.edge = make_rgba(255, 175, 95, 255);
    map_id lid0 = session_add_light(lvl->id, &l0);
    map_light_free(&l0);
    require(expect_ne(lid0, map_id_nil));
    arr_push(&lights, lid0);

    session_set_lighting(true);
    session_set_grid(false);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(10.0, 10.0));
    chrome_workspace_set_tool(session_tool_select, false);
    engine_step();
    require_not_null(ed->light.cache);
    struct rect canvas = editor_canvas_rect();

    locus_cleanup(map_portal_free) struct map_portal prev_ptl = map_portal_default();
    bool prev_active = false;
    bool roof_on = true;
    struct rng rng = make_rng(0x70C05A11ULL);

    // Deterministic 20-step randomized mutation sequence covering every invalidation domain.
    for (uint32_t step = 0; step < 20U; ++step) {
        uint32_t op = (uint32_t) (rng_step(&rng) % 10U);
        const char *label = "op";
        if (op == 0U && walls.len < 4U) {
            label = "add_wall";
            struct map_wall nw = map_wall_default();
            nw.style.light.height = (step & 1U) ? map_wall_height_infinite : map_wall_height_layer;
            double x = 4.0 + (double) (rng_step(&rng) % 10U);
            double y = 4.0 + (double) (rng_step(&rng) % 10U);
            map_curve_push(&nw.curve, make_pt(x, y));
            map_curve_push(&nw.curve, make_pt(x + 3.0, y + 1.5));
            map_id id = session_add_wall(caster_lyr, &nw);
            map_wall_free(&nw);
            if (id != map_id_nil) arr_push(&walls, id);
        }
        else if (op == 1U && walls.len > 0U) {
            label = "move_wall";
            map_id wid = walls.v[rng_step(&rng) % walls.len];
            if (map_wall_get_c(session_map(), wid)) {
                double dx = ((double) (rng_step(&rng) % 5U) - 2.0) * 0.6;
                double dy = ((double) (rng_step(&rng) % 5U) - 2.0) * 0.6;
                (void) session_move_entities(&wid, 1, dx, dy, 0);
            }
        }
        else if (op == 2U && objs.len < 4U) {
            label = "add_obj";
            struct map_object no = map_object_default();
            no.pos = make_pt(
                    4.0 + (double) (rng_step(&rng) % 12U),
                    4.0 + (double) (rng_step(&rng) % 12U));
            no.scale = 1.1;
            map_id id = session_add_object(caster_lyr, &no);
            map_object_free(&no);
            if (id != map_id_nil) arr_push(&objs, id);
        }
        else if (op == 3U && objs.len > 0U) {
            label = "move_or_del_obj";
            size_t ix = (size_t) (rng_step(&rng) % objs.len);
            map_id oid = objs.v[ix];
            if (map_object_get_c(session_map(), oid)) {
                if (objs.len > 1U && (step & 1U))
                    (void) session_del_entities(&oid, 1);
                else
                    (void) session_move_entities(&oid, 1, 1.2, -0.9, 0);
            }
        }
        else if (op == 4U) {
            label = "toggle_roof";
            roof_on = !roof_on;
            (void) session_set_area_props(roof_area, str_lit("Roof"), roof_on);
        }
        else if (op == 5U && lights.len > 0U) {
            label = "dyn_light_move";
            map_id lid = lights.v[0];
            if (map_light_get_c(session_map(), lid)) {
                editor_set_dyn_light(lid);
                (void) session_move_entities(&lid, 1, 1.1, 0.7, 0);
                engine_step();
                editor_set_dyn_light(map_id_nil);
            }
        }
        else if (op == 6U) {
            label = "portal_preview";
            prev_active = !prev_active;
            if (prev_active && walls.len > 0U && map_wall_get_c(session_map(), walls.v[0])) {
                prev_ptl.host.id = walls.v[0];
                prev_ptl.host.seg.ix = 0;
                prev_ptl.host.seg.t = 0.25 + 0.5 * (double) (step & 1U);
                prev_ptl.scale = 1.3;
                prev_ptl.cut.enabled = true;
                editor_set_portal_preview(&prev_ptl);
            }
            else {
                prev_active = false;
                editor_set_portal_preview(nullptr);
            }
        }
        else if (op == 7U) {
            label = "sun_update";
            env.sun.enabled = (step % 3U != 0U);
            env.sun.azimuth = 0.4f + 0.7f * (float) (step % 5U);
            (void) session_set_level_lighting(lvl->id, &env, str_lit("SunStep"), 0);
        }
        else if (op == 8U) {
            label = "layer_shadow_h";
            double next_h = (step & 1U) ? 0.8 : 2.8;
            (void) session_set_layer_height(caster_lyr, next_h, 0);
        }
        else {
            label = "undo_redo";
            if (step & 1U) (void) session_undo();
            else           (void) session_redo();
        }

        engine_step();
        check_oracle_live_vs_cold(ed, canvas, label);
    }

    editor_set_portal_preview(nullptr);
    editor_set_dyn_light(map_id_nil);
    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
    t_editor_light_wave1a_regressions();
}

static void t_editor_light_wave1a_regressions(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_light_w1a_XXXXXX");
    require(tmp.ok);

    char root[PATH_MAX] = {0}, cfg[PATH_MAX] = {0}, cache[PATH_MAX] = {0};
    test_join_path(root, sizeof(root), tmp.path, "root");
    test_join_path(cfg, sizeof(cfg), tmp.path, "assets.cfg");
    test_join_path(cache, sizeof(cache), tmp.path, "cache");
    area_test_write_tex(root, "textures/lights/cookie.png", 64, make_rgba(255, 255, 255, 255));
    area_test_write_tex(root, "objects/props/caster.png", 64, make_rgba(200, 160, 100, 255));

    editor_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(800, 600),
        .no_msaa = true,
    });
    test_stderr_clear();

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = make_str_cstr(cfg),
        .cache_dir = make_str_cstr(cache),
        .default_root = make_str_cstr(root),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);
    editor_test_drain_tex(db, "fs:default/textures/lights/cookie.png");
    editor_test_drain_tex(db, "fs:default/objects/props/caster.png");

    struct editor *ed = chrome_state(chrome_view_editor);
    require_not_null(ed);
    struct map *m = session_map();
    require_not_null(m);
    if (m->grid.w < 24 || m->grid.h < 24)
        require(session_resize_map(0, 0, 24 - m->grid.w, 24 - m->grid.h));
    struct map_level *lvl = map_active_level(m);
    require_not_null(lvl);

    struct map_prefs_cfg prefs = *session_prefs();
    prefs.light_quality = map_light_quality_high;
    require(session_apply_prefs((struct session_prefs_update) { .prefs = &prefs }));

    map_id floor_area = area_test_add_rect(lvl->id, make_pt(0.5, 0.5), make_pt(23.5, 23.5));
    require(expect_ne(floor_area, map_id_nil));
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.floor.tint = make_rgba(210, 210, 210, 255);
    require(expect_ne(session_add_area_op(floor_area, lvl->active_layer, &fop), map_id_nil));
    map_area_op_free(&fop);

    struct map_light_env env = map_light_env_default();
    env.ambient.out = (struct map_light_amb) {
        .enabled = true, .color = make_rgba(40, 48, 64, 255), .intensity = 0.20f,
    };
    env.ambient.in = env.ambient.out;
    env.sun = (typeof(env.sun)) {
        .enabled = true,
        .color = rgba_white(),
        .intensity = 1.5f,
        .azimuth = 0.0f,
        .elevation = 0.25f,
        .softness = 0.04f,
    };
    env.shadows = (typeof(env.shadows)) {
        .obj_shadows = true,
        .smooth_obj_edges = true,
        .soft_obj_shadows = true,
    };
    expect(session_set_level_lighting(lvl->id, &env, str_lit("W1A"), 0));

    // 1. Finding 1: editor_light_sync_sources_to idle early-out & cookie_dirty bounds.
    struct map_light la = map_light_default(map_light_point);
    la.pos = make_pt(2.0, 2.0);
    la.radius.outer = 1.0f;
    la.radius.core = 0.2f;
    la.intensity = 1.2f;
    require(expect_ne(session_add_light(lvl->id, &la), map_id_nil));
    map_light_free(&la);

    struct map_light lb = map_light_default(map_light_point);
    lb.pos = make_pt(18.0, 18.0);
    lb.radius.outer = 1.0f;
    lb.radius.core = 0.2f;
    lb.intensity = 1.2f;
    map_id lb_id = session_add_light(lvl->id, &lb);
    map_light_free(&lb);
    require(expect_ne(lb_id, map_id_nil));

    session_set_lighting(true);
    session_set_grid(false);
    session_set_zoom(0.5);
    session_set_cam_center(make_pt(12.0, 12.0));
    chrome_workspace_set_tool(session_tool_select, false);
    engine_step();
    require_not_null(ed->light.cache);

    // On idle step with no cookies, pending_light.box == bbox_nil() must NOT block early-out.
    expect(!ed->light.last.src.cookie.has);
    ed->light.last.src.cookie.poll = map_bbox_invalid();
    engine_step();
    expect(!bbox_valid(ed->light.last.src.cookie.poll));

    // Live-picking a cookie on light lb at (18,18) radius 1.0 must invalidate ONLY
    // lb's tile(s) (<= 2), never polluting dirty bounds back to (0,0).
    uint64_t baked0 = render_light_cache_baked_count(ed->light.cache);
    asset_id cookie_aid = assets_uri_id(str_lit("fs:default/textures/lights/cookie.png"));
    require(session_pick_begin_entities(&lb_id, 1, asset_kind_light));
    expect(session_pick_preview_asset(cookie_aid));
    engine_step();
    uint64_t baked1 = render_light_cache_baked_count(ed->light.cache);
    expect_ge(baked1, baked0 + 1ULL);
    expect_le(baked1 - baked0, 2ULL);
    session_pick_cancel();
    engine_step();

    // 2. Finding 2: Area-hosted portal sun-shadow reach & invalidation parity.
    struct map_layer_def cdef = {
        .name = strbuf_from(str_lit("AreaPortals")),
        .shadow_h = 2.0,
        .visible = true,
        .printable = true,
    };
    map_id caster_lyr = session_add_layer(lvl->id, &cdef, lvl->layers.len);
    map_layer_def_free(&cdef);
    require(expect_ne(caster_lyr, map_id_nil));

    map_id wall_area = area_test_add_rect(lvl->id, make_pt(4.0, 6.0), make_pt(6.0, 12.0));
    require(expect_ne(wall_area, map_id_nil));
    uint32_t wall_ring = map_area_get_c(m, wall_area)->rings.v[0].id;

    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.wall.light.mode = map_wall_light_none;
    wop.wall.light.height = map_wall_height_infinite;
    map_id wop_id = session_add_area_op(wall_area, caster_lyr, &wop);
    map_area_op_free(&wop);
    require(expect_ne(wop_id, map_id_nil));

    // Segment 1 of [4,6]..[6,12] rect is the right vertical edge (6,6)->(6,12);
    // keep an open portal on the opposite left edge (seg 3) so horizontal sun rays reach seg 1.
    struct map_portal ptl_in = map_portal_default();
    ptl_in.host.id = wop_id;
    ptl_in.host.ring = wall_ring;
    ptl_in.host.seg = (struct map_seg_pos) { .ix = 3, .t = 0.5 };
    ptl_in.scale = 2.5;
    ptl_in.light.state = map_portal_open;
    require(expect_ne(session_add_portal(caster_lyr, &ptl_in), map_id_nil));
    map_portal_free(&ptl_in);

    struct map_portal ptl = map_portal_default();
    ptl.host.id = wop_id;
    ptl.host.ring = wall_ring;
    ptl.host.seg = (struct map_seg_pos) { .ix = 1, .t = 0.5 };
    ptl.scale = 2.0;
    ptl.light.state = map_portal_closed;
    map_id pid = session_add_portal(caster_lyr, &ptl);
    map_portal_free(&ptl);
    require(expect_ne(pid, map_id_nil));

    const struct map_portal *ptl_c = map_portal_get_c(m, pid);
    require_not_null(ptl_c);
    struct map_wall host_tmp = {0};
    const struct map_wall *host = nullptr;
    require(map_resolve_portal_host(m, ptl_c, &host_tmp, &host));
    struct bbox pbox = map_portal_bounds(ptl_c, host);

    // With op->wall.light.mode == map_wall_light_none, only editor_light_portal_wall_reach
    // resolves the Area-hosted portal's height (infinite first, then finite 2.0).
    float reach_h = 0.0f;
    expect(editor_light_wall_reach_height(m, lvl, pbox, &reach_h));

    struct map_area_op wop_fin = map_area_op_clone(map_area_op_get_c(m, wop_id, nullptr));
    wop_fin.wall.light.height = map_wall_height_layer;
    expect(session_set_area_op_props(wop_id, &wop_fin, str_lit("Finite"), 0));
    map_area_op_free(&wop_fin);
    reach_h = 0.0f;
    expect(!editor_light_wall_reach_height(m, lvl, pbox, &reach_h));
    expect_near(reach_h, 2.0f, 1e-4);

    // Turn wall light on with infinite height, bake shadow, then open portal and verify parity.
    struct map_area_op wop_on = map_area_op_clone(map_area_op_get_c(m, wop_id, nullptr));
    wop_on.wall.light.mode = map_wall_light_opaque;
    wop_on.wall.light.height = map_wall_height_infinite;
    expect(session_set_area_op_props(wop_id, &wop_on, str_lit("Solid"), 0));
    map_area_op_free(&wop_on);
    session_set_zoom(1.0);
    session_set_cam_center(make_pt(11.0, 9.0));
    engine_step();

    struct rect canvas = editor_canvas_rect();
    struct map_portal p_open = map_portal_clone(map_portal_get_c(m, pid));
    p_open.light.state = map_portal_open;
    {
        locus_cleanup(image_free) struct image before = engine_capture();
        expect(session_set_portals_props(&pid, 1, &p_open, str_lit("Open Area Portal"), 0));
        engine_step();
        check_light_cache_cold_parity(ed, canvas, &before, "area portal sun reach open");
    }
    map_portal_free(&p_open);

    // 3. Finding 7: BVH height-caster culling & texture hashing across spatial types.
    struct map_layer_def hdef = {
        .name = strbuf_from(str_lit("HeightBVH")),
        .shadow_h = 2.0,
        .visible = true,
        .printable = true,
    };
    map_id h_lyr = session_add_layer(lvl->id, &hdef, lvl->layers.len);
    map_layer_def_free(&hdef);
    require(expect_ne(h_lyr, map_id_nil));
    const struct map_layer *hl = map_layer_c(m, h_lyr, nullptr);
    require_not_null(hl);

    // Non-casters: wall, unhosted portal, text, and a group spanning [1..10].
    struct map_wall nw = map_wall_default();
    map_curve_push(&nw.curve, make_pt(2.0, 2.0));
    map_curve_push(&nw.curve, make_pt(4.0, 2.0));
    map_id nwid = session_add_wall(h_lyr, &nw);
    map_wall_free(&nw);
    require(expect_ne(nwid, map_id_nil));

    struct map_portal np = map_portal_default();
    np.pos = make_pt(3.0, 3.0);
    require(expect_ne(session_add_portal(h_lyr, &np), map_id_nil));
    map_portal_free(&np);

    struct map_text nt = map_text_default();
    nt.pos = make_pt(2.0, 4.0);
    strbuf_set_cstr(&nt.text, "Note");
    require(expect_ne(session_add_text(h_lyr, &nt), map_id_nil));
    map_text_free(&nt);

    struct map_object grp_obj = map_object_default();
    grp_obj.pos = make_pt(1.0, 1.0);
    grp_obj.scale = 0.5;
    map_id grp_oid = session_add_object(h_lyr, &grp_obj);
    map_object_free(&grp_obj);
    require(expect_ne(grp_oid, map_id_nil));

    struct map_wall grp_w = map_wall_default();
    map_curve_push(&grp_w.curve, make_pt(9.5, 9.5));
    map_curve_push(&grp_w.curve, make_pt(10.5, 9.5));
    map_id grp_wid = session_add_wall(h_lyr, &grp_w);
    map_wall_free(&grp_w);
    require(expect_ne(grp_wid, map_id_nil));

    map_id members[2] = { grp_oid, grp_wid };
    session_select_set(members, 2);
    require(expect_ne(session_group_selection(str_lit("G"), map_id_nil), map_id_nil));
    session_select_clear();

    // Casters: object at (14, 14), path at (16..18, 2), area floor at [14..16]x[6..8], brush at (2..4, 14..16).
    struct map_object cobj = map_object_default();
    cobj.pos = make_pt(14.0, 14.0);
    cobj.scale = 0.8;
    map_asset_ref_set(&cobj.asset, str_lit("fs:default/objects/props/caster.png"), 64, 64);
    require(expect_ne(session_add_object(h_lyr, &cobj), map_id_nil));
    map_object_free(&cobj);

    struct map_path cpath = map_path_default();
    map_curve_push(&cpath.curve, make_pt(16.0, 2.0));
    map_curve_push(&cpath.curve, make_pt(18.0, 2.0));
    require(expect_ne(session_add_path(h_lyr, &cpath), map_id_nil));
    map_path_free(&cpath);

    map_id carea = area_test_add_rect(lvl->id, make_pt(14.0, 6.0), make_pt(16.0, 8.0));
    require(expect_ne(carea, map_id_nil));
    struct map_area_op cfop = map_area_op_default(map_area_op_floor);
    require(expect_ne(session_add_area_op(carea, h_lyr, &cfop), map_id_nil));
    map_area_op_free(&cfop);

    struct map_brush cbr = map_brush_default();
    map_id br_id = session_brush_stroke_begin(h_lyr, map_id_nil, &cbr, false);
    map_brush_free(&cbr);
    require(expect_ne(br_id, map_id_nil));
    struct map_brush_dab bdab = {
        .mode = map_brush_paint, .radius = 0.6, .softness = 0.2, .strength = 1.0,
    };
    require(session_brush_stroke_dab(make_pt(3.0, 15.0), &bdab));
    require(expect_ne(session_brush_stroke_commit(str_lit("BrushCaster")), hist_id_nil));

    // Re-fetch lvl/hl after session mutations.
    lvl = map_active_level(m);
    hl = map_layer_c(m, h_lyr, nullptr);
    require_not_null(hl);

    // Non-casters & group span interior must report false.
    expect(!editor_light_layer_has_casters(m, lvl, hl, make_bbox(1.5, 1.5, 4.5, 4.5)));
    expect(!editor_light_layer_has_casters(m, lvl, hl, make_bbox(4.5, 4.5, 6.5, 6.5)));
    expect(!editor_light_layer_has_casters(m, lvl, hl, make_bbox(19.0, 19.0, 21.0, 21.0)));

    // Each caster type inside pad_bbox reports true.
    expect(editor_light_layer_has_casters(m, lvl, hl, make_bbox(13.5, 13.5, 14.5, 14.5)));
    expect(editor_light_layer_has_casters(m, lvl, hl, make_bbox(15.5, 1.5, 18.5, 2.5)));
    expect(editor_light_layer_has_casters(m, lvl, hl, make_bbox(14.5, 6.5, 15.5, 7.5)));
    expect(editor_light_layer_has_casters(m, lvl, hl, make_bbox(2.5, 14.5, 3.5, 15.5)));

    // Height texture hash check ignores empty/non-caster regions and detects textured caster.
    struct editor_light_rt hrt = {0};
    hrt.last.heights.tex_gen = 999ULL;
    expect(!editor_light_check_heights_tex(&hrt, m, lvl, make_bbox(4.5, 4.5, 6.5, 6.5), false));
    hrt.last.heights.tex_gen = 999ULL;
    expect(editor_light_check_heights_tex(&hrt, m, lvl, make_bbox(13.5, 13.5, 14.5, 14.5), false));
    expect(hrt.dirty.heights);

    expect_eq(glad_glGetError(), editor_gl_no_error);
    editor_test_check_stderr(test_loc_here());
    editor_test_headless_end();
}
