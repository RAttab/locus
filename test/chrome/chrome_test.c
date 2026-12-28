/* chrome_test.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// parse & lookup (pure ux)
// -----------------------------------------------------------------------------

static void t_chrome_slot_and_view_parse(void)
{
    expect_eq(chrome_slot_parse(str_lit("back")), chrome_slot_back);
    expect_eq(chrome_slot_parse(str_lit("right")), chrome_slot_right);
    expect_eq(chrome_slot_parse(str_lit("left")), chrome_slot_left);
    expect_eq(chrome_slot_parse(str_lit("nil")), chrome_slot_nil);
    expect_eq(chrome_slot_parse(str_lit("")), chrome_slot_nil);
    expect_eq(chrome_slot_parse(str_lit("unknown")), chrome_slot_nil);

    static const enum chrome_slot slots[] = { chrome_slot_back, chrome_slot_right, chrome_slot_left };
    for (size_t i = 0; i < array_len(slots); ++i)
        expect_eq(chrome_slot_parse(make_str_cstr(chrome_slot_str(slots[i]))), slots[i]);

    expect_eq(chrome_view_parse(str_lit("rail")), chrome_view_rail);
    expect_eq(chrome_view_parse(str_lit("status")), chrome_view_status);
    expect_eq(chrome_view_parse(str_lit("editor")), chrome_view_editor);
    expect_eq(chrome_view_parse(str_lit("showcase")), chrome_view_showcase);
    expect_eq(chrome_view_parse(str_lit("assets")), chrome_view_assets);
    expect_eq(chrome_view_parse(str_lit("light")), chrome_view_light);
    expect_eq(chrome_view_parse(str_lit("shortcuts")), chrome_view_shortcuts);
    expect_eq(chrome_view_parse(str_lit("export")), chrome_view_export);
    expect_eq(chrome_view_parse(str_lit("nil")), chrome_view_nil);
    expect_eq(chrome_view_parse(str_lit("")), chrome_view_nil);
    expect_eq(chrome_view_parse(str_lit("unknown")), chrome_view_nil);

    for (enum chrome_view v = 1; v < chrome_view_len; ++v)
        expect_eq(chrome_view_parse(make_str_cstr(chrome_view_str(v))), v);
}

static void t_chrome_fixed_chrome_visibility(void)
{
    chrome_test_begin();
    engine_step();

    struct pos p = {0};
    expect(chrome_elem_pos(chrome_view_rail, str_lit("panel"), &p));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("panel"))));
    expect(chrome_elem_pos(chrome_view_status, str_lit("panel"), &p));

    chrome_hide(chrome_view_rail);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("panel"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("menu_btn"))));
    expect(!chrome_elem_pos(chrome_view_rail, str_lit("menu_btn"), &p));

    chrome_hide(chrome_view_rail);
    expect(!chrome_elem_pos(chrome_view_rail, str_lit("panel"), &p));

    chrome_show(chrome_view_rail);
    chrome_show(chrome_view_rail);
    engine_step();
    expect(chrome_elem_pos(chrome_view_rail, str_lit("menu_btn"), &p));

    chrome_toggle(chrome_view_rail);
    expect(!chrome_elem_pos(chrome_view_rail, str_lit("panel"), &p));
    chrome_toggle(chrome_view_rail);
    engine_step();
    expect(chrome_elem_pos(chrome_view_rail, str_lit("panel"), &p));

    chrome_hide(chrome_view_rail);
    chrome_reset();
    expect_null(chrome_cursor_panel());
    engine_step();
    expect(chrome_elem_pos(chrome_view_rail, str_lit("panel"), &p));

    chrome_test_end();
}

static void t_chrome_elem_lookup(void)
{
    chrome_ws_test_begin();
    engine_step();

    struct rect panel = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    struct rect panel_empty = chrome_elem_rect(chrome_view_rail, str_lit(""));
    struct rect r_menu = chrome_elem_rect(chrome_view_rail, str_lit("menu_btn"));
    struct rect r_sel = chrome_elem_rect(chrome_view_rail, str_lit("tool_select"));
    struct rect r_wall = chrome_elem_rect(chrome_view_rail, str_lit("tool_wall"));
    struct rect r_map = chrome_elem_rect(chrome_view_rail, str_lit("drawer_map"));
    struct rect r_assets = chrome_elem_rect(chrome_view_rail, str_lit("drawer_assets"));

    expect(rect_eq(panel, panel_empty));
    expect_eq(panel.w, ui_rail_w);
    expect_eq(panel.h, 800 - ui_status_h);

    expect_gt(r_menu.w, 0);
    expect_gt(r_sel.w, 0);
    expect_gt(r_wall.w, 0);
    expect_gt(r_map.w, 0);
    expect_gt(r_assets.w, 0);
    expect_lt(r_menu.y, r_sel.y);
    expect_lt(r_sel.y, r_wall.y);
    expect_lt(r_wall.y, r_map.y);
    expect_lt(r_map.y, r_assets.y);
    expect(rect_contains(panel, rect_pos(r_menu)));
    expect(rect_contains(panel, rect_pos(r_sel)));
    expect(rect_contains(panel, rect_pos(r_wall)));
    expect(rect_contains(panel, rect_pos(r_map)));
    expect(rect_contains(panel, rect_pos(r_assets)));

    struct pos p_menu = {0};
    expect(chrome_elem_pos(chrome_view_rail, str_lit("menu_btn"), &p_menu));
    expect_eq(p_menu.x, r_menu.x + r_menu.w / 2);
    expect_eq(p_menu.y, r_menu.y + r_menu.h / 2);

    ui_id_arr rail_ids = {0};
    chrome_elem_list(chrome_view_rail, &rail_ids);
    expect_eq(rail_ids.len, 14U);
    for (size_t i = 0; i < rail_ids.len; ++i)
        expect(!rect_is_nil(chrome_elem_rect(chrome_view_rail, make_str_cstr(rail_ids.v[i]))));
    arr_clear(&rail_ids);
    chrome_elem_list(chrome_view_nil, &rail_ids);
    chrome_elem_list(chrome_view_map, &rail_ids);
    expect_eq(rail_ids.len, 0U);
    chrome_elem_list(chrome_view_editor, &rail_ids);
    expect_eq(rail_ids.len, 1U);
    expect_str_eq(rail_ids.v[0], "canvas");
    arr_free(&rail_ids);

    struct rect st_panel = chrome_elem_rect(chrome_view_status, str_lit("panel"));
    expect_eq(st_panel.y, 800 - ui_status_h);
    expect_eq(st_panel.h, ui_status_h);
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("status_level"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("status_layer"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("status_zoom"))));

    expect(rect_is_nil(chrome_elem_rect(chrome_view_nil, str_lit("menu"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_len, str_lit("menu"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_map, str_lit("panel"))));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_editor, str_lit("panel"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_rail, str_lit("bogus"))));
    expect(!chrome_elem_pos(chrome_view_rail, str_lit("bogus"), &p_menu));

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// registration, dirty topics, show_arg & chrome_asset_slot
// -----------------------------------------------------------------------------

struct chrome_sync_spy
{
    struct ui_panel *panel;
    uint32_t sync_count;
    uint32_t last_dirty;
};

static void chrome_sync_spy_free(void *state)
{
    struct chrome_sync_spy *spy = state;
    ui_panel_free(spy->panel);
    mem_free(spy);
}

static void chrome_sync_spy_sync(void *state, uint32_t dirty)
{
    struct chrome_sync_spy *spy = state;
    spy->sync_count++;
    spy->last_dirty = dirty;
}

static void chrome_stub_panel_free(void *state)
{
    ui_panel_free((struct ui_panel *) state);
}

static void t_chrome_register_and_dirty_sync(void)
{
    chrome_test_begin();
    engine_step();

    struct ui_panel *tool_p = chrome_drawer_alloc("ToolStub", ui_panel_edge_right, 240, 200, 320);
    chrome_register(&(struct chrome_view_state) {
        .state = tool_p,
        .view = chrome_view_tool,
        .slots = chrome_slot_left,
        .panel = tool_p,
        .fn = { .free = chrome_stub_panel_free },
    });

    struct chrome_sync_spy *spy = mem_alloc_t(spy);
    spy->panel = chrome_drawer_alloc("Spy", ui_panel_edge_right, 260, 200, 360);
    chrome_register(&(struct chrome_view_state) {
        .state = spy,
        .view = chrome_view_map,
        .slots = chrome_slot_left,
        .topics = session_topic_tool | chrome_topic_slots | chrome_topic_cmds,
        .panel = spy->panel,
        .fn = { .free = chrome_sync_spy_free, .sync = chrome_sync_spy_sync },
    });

    // Hidden views accumulate dirty topics without running fn.sync until shown.
    expect_eq(spy->sync_count, 0U);
    expect_eq(spy->panel->w.size.w, 260);

    session_set_tool(session_tool_wall);
    chrome_show(chrome_view_tool);
    chrome_hide(chrome_view_tool);
    expect(ui_cmd_bind(chrome_cmd_tool_wall, (struct ui_shortcut) { .key = 'q' }));
    engine_step();
    expect_eq(spy->sync_count, 0U);

    // First chrome_show flushes all accumulated topics at once.
    chrome_show(chrome_view_map);
    expect_eq(spy->sync_count, 1U);
    expect_eq(spy->last_dirty, session_topic_tool | chrome_topic_slots | chrome_topic_cmds);

    // While visible, topic changes flush on next engine_step() and via chrome_sync_view().
    session_set_tool(session_tool_select);
    engine_step();
    expect_eq(spy->sync_count, 2U);
    expect(spy->last_dirty & session_topic_tool);

    session_set_tool(session_tool_wall);
    chrome_sync_view(chrome_view_map);
    expect_eq(spy->sync_count, 3U);
    expect(spy->last_dirty & session_topic_tool);

    chrome_test_end();
}

struct chrome_mock_drawer
{
    struct ui_panel *panel;
    struct ui_input input;
    uint64_t show_arg_cnt;
    uint64_t last_arg;
};

static void chrome_mock_drawer_free(void *state)
{
    struct chrome_mock_drawer *d = state;
    ui_panel_free(d->panel);
    mem_free(d);
}

static void chrome_mock_drawer_show_arg(void *state, uint64_t arg)
{
    struct chrome_mock_drawer *d = state;
    d->show_arg_cnt++;
    d->last_arg = arg;
    if (arg == 1) ui_input_focus(&d->input);
}

struct chrome_mock_modal
{
    struct ui_modal modal;
    uint64_t show_arg_cnt;
    uint64_t last_arg;
};

static void chrome_mock_modal_free(void *state)
{
    struct chrome_mock_modal *m = state;
    ui_modal_free(&m->modal);
    mem_free(m);
}

static void chrome_mock_modal_show_arg(void *state, uint64_t arg)
{
    struct chrome_mock_modal *m = state;
    m->show_arg_cnt++;
    m->last_arg = arg;
}

static const struct ui_modal_ops chrome_mock_modal_ops = {0};

static void t_chrome_modal_show_arg_and_focus_restore(void)
{
    chrome_test_begin();
    engine_step();

    struct chrome_mock_drawer *d = mem_alloc_t(d);
    d->panel = chrome_drawer_alloc("Drawer", ui_panel_edge_right, 260, 200, 360);
    d->input = ui_input(.id = "drawer_in");
    ui_layout_build(d->panel) { ui_item(&d->input); }
    chrome_register(&(struct chrome_view_state) {
        .state = d,
        .view = chrome_view_map,
        .slots = chrome_slot_left,
        .panel = d->panel,
        .fn = { .free = chrome_mock_drawer_free, .show_arg = chrome_mock_drawer_show_arg },
    });

    struct chrome_mock_modal *m = mem_alloc_t(m);
    m->modal = ui_modal(
            .title = "Modal", .id = "modal", .size = make_dim(240, 140),
            .closable = true, .ops = &chrome_mock_modal_ops);
    chrome_register(&(struct chrome_view_state) {
        .state = m,
        .view = chrome_view_prefs,
        .modal = &m->modal,
        .fn = { .free = chrome_mock_modal_free, .show_arg = chrome_mock_modal_show_arg },
    });

    // chrome_show_arg while drawer is closed opens & delivers arg; calling again while already visible
    // still forwards show_arg so shortcuts like Ctrl+B can focus an input cleanly!
    chrome_show_arg(chrome_view_map, 2);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_map);
    expect_eq(d->show_arg_cnt, 1U);
    expect_eq(d->last_arg, 2U);

    chrome_show_arg(chrome_view_map, 1);
    engine_step();
    expect_eq(d->show_arg_cnt, 2U);
    expect_eq(d->last_arg, 1U);
    expect_eq(ui_focus_panel(), d->panel);
    expect_eq(ui_focus_element(), &d->input.w);

    // Opening modal preserves pre-modal focus and Esc restores it cleanly.
    chrome_show_arg(chrome_view_prefs, 42);
    engine_step();
    expect_eq(m->show_arg_cnt, 1U);
    expect_eq(m->last_arg, 42U);
    expect_ne(ui_focus_panel(), d->panel);
    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect_eq(ui_focus_panel(), d->panel);
    expect_eq(ui_focus_element(), &d->input.w);

    chrome_test_end();
}

struct chrome_lifecycle_spy
{
    struct ui_panel *panel;
    uint32_t show_cnt;
    uint32_t hide_cnt;
    uint32_t sync_cnt;
};

static void chrome_lifecycle_spy_free(void *state)
{
    struct chrome_lifecycle_spy *s = state;
    ui_panel_free(s->panel);
    mem_free(s);
}

static void chrome_lifecycle_spy_show(void *state)
{
    struct chrome_lifecycle_spy *s = state;
    s->show_cnt++;
}

static void chrome_lifecycle_spy_hide(void *state)
{
    struct chrome_lifecycle_spy *s = state;
    s->hide_cnt++;
}

static void chrome_lifecycle_spy_sync(void *state, uint32_t)
{
    struct chrome_lifecycle_spy *s = state;
    s->sync_cnt++;
}

static void t_chrome_no_auto_show_panel_lifecycle(void)
{
    chrome_test_begin();
    engine_step();

    struct chrome_lifecycle_spy *s = mem_alloc_t(s);
    s->panel = ui_panel_alloc_title(make_dim(220, 120), "Floating");
    chrome_register(&(struct chrome_view_state) {
        .state = s,
        .view = chrome_view_tool,
        .no_auto_show = true,
        .panel = s->panel,
        .fn = {
            .free = chrome_lifecycle_spy_free,
            .show = chrome_lifecycle_spy_show,
            .hide = chrome_lifecycle_spy_hide,
        },
    });

    expect(!s->panel->visible);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("panel"))));

    chrome_reset();
    engine_step();
    expect(!s->panel->visible);
    expect_eq(s->show_cnt, 0U);

    chrome_show(chrome_view_tool);
    engine_step();
    expect(s->panel->visible);
    expect_eq(s->show_cnt, 1U);

    chrome_reset();
    engine_step();
    expect(!s->panel->visible);
    expect_eq(s->hide_cnt, 1U);

    chrome_toggle(chrome_view_tool);
    expect(s->panel->visible);
    expect_eq(s->show_cnt, 2U);
    chrome_toggle(chrome_view_tool);
    expect(!s->panel->visible);
    expect_eq(s->hide_cnt, 2U);

    chrome_test_end();
}

static void t_chrome_show_modal_dismisses_status_popover(void)
{
    chrome_ws_test_begin();
    engine_step();

    chrome_test_click_elem(test_loc_here(), chrome_view_status, "status_level");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("level_popover"))));
    expect(ui_overlay_active());
    expect_eq(ui_overlay_count(), 1U);

    chrome_show(chrome_view_shortcuts);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_status, str_lit("level_popover"))));
    expect(chrome_shortcuts_is_open());
    expect(ui_overlay_has_modal());
    expect_eq(ui_overlay_count(), 1U);

    chrome_test_end();
}

static void t_chrome_multislot_show_slot_transitions(void)
{
    chrome_test_begin();
    engine_step();

    struct chrome_lifecycle_spy *s = mem_alloc_t(s);
    s->panel = chrome_drawer_alloc("MultiSlot", ui_panel_edge_right, 240, 200, 340);
    chrome_register(&(struct chrome_view_state) {
        .state = s,
        .view = chrome_view_showcase,
        .slots = chrome_slot_left | chrome_slot_right,
        .topics = session_topic_tool,
        .panel = s->panel,
        .fn = {
            .free = chrome_lifecycle_spy_free,
            .show = chrome_lifecycle_spy_show,
            .hide = chrome_lifecycle_spy_hide,
            .sync = chrome_lifecycle_spy_sync,
        },
    });

    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_showcase);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect(s->panel->visible);
    expect_eq(s->show_cnt, 1U);
    expect_eq(s->sync_cnt, 1U);

    // Same-slot chrome_show_slot flushes pending sync without re-showing or hiding.
    session_set_tool(session_tool_wall);
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_showcase);
    expect_eq(s->sync_cnt, 2U);
    expect_eq(s->show_cnt, 1U);
    expect_eq(s->hide_cnt, 0U);

    // Moving across slots hides old slot cleanly before placing into new slot.
    chrome_show_slot(chrome_view_showcase, chrome_slot_right);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_showcase);
    expect(s->panel->visible);
    expect_eq(s->hide_cnt, 1U);
    expect_eq(s->show_cnt, 2U);

    chrome_test_end();
}

struct chrome_slot_test_view
{
    struct ui_panel *panel;
    struct chrome_asset_slot slot;
    uint32_t clicks;
};

static void chrome_slot_test_free(void *state)
{
    struct chrome_slot_test_view *v = state;
    ui_panel_free(v->panel);
    mem_free(v);
}

static void chrome_slot_test_event(void *state)
{
    struct chrome_slot_test_view *v = state;
    if (chrome_asset_slot_event(&v->slot)) v->clicks++;
}

static void t_chrome_asset_slot(void)
{
    chrome_test_begin();

    struct chrome_slot_test_view *v = mem_alloc_t(v);
    v->panel = chrome_drawer_alloc("Slot", ui_panel_edge_right, 260, 200, 340);
    v->slot = chrome_asset_slot_new((struct chrome_asset_slot_opts) {
        .kind = asset_kind_floor,
        .empty_checker = true,
        .id = "bg_slot",
        .tooltip = "Pick background",
    });

    ui_layout_build(v->panel) {
        ui_col(.w = ui_grow(1), .gap = ui_gap_sm) {
            ui_item(&v->slot, .w = ui_grow(1));
        }
    }

    chrome_asset_slot_set(&v->slot, asset_id_nil, str_lit("None"), str_lit("Click to pick"), chrome_asset_slot_idle);
    chrome_register(&(struct chrome_view_state) {
        .state = v,
        .view = chrome_view_map,
        .slots = chrome_slot_left,
        .panel = v->panel,
        .fn = { .free = chrome_slot_test_free, .event = chrome_slot_test_event },
    });
    chrome_show(chrome_view_map);
    engine_step();

    struct rect r = chrome_elem_rect(chrome_view_map, str_lit("bg_slot"));
    expect_gt(r.w, 0);
    expect_eq(r.h, chrome_asset_slot_h);

    // Click triggers chrome_asset_slot_event and acquires focus; Space/Return also activate.
    struct pos mid = make_pos(r.x + r.w / 2, r.y + r.h / 2);
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    expect(ui_capture_is(&v->slot.w));
    expect_eq(v->clicks, 0U);

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(v->clicks, 1U);
    expect_eq(ui_focus_element(), &v->slot.w);

    chrome_test_press_key(ev_key_space, ev_mods_nil);
    expect_eq(v->clicks, 2U);

    chrome_asset_slot_set(&v->slot, 42, str_lit("Stone"), str_lit("Auditioning"), chrome_asset_slot_picking);
    expect_eq(v->slot.mode, chrome_asset_slot_picking);
    expect_eq(v->slot.asset, 42U);
    engine_step();

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// workspace integration
// -----------------------------------------------------------------------------

static void t_chrome_workspace_slot_transitions(void)
{
    chrome_ws_test_begin();
    engine_step();

    chrome_workspace_set_tool(session_tool_wall, false);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_eq(chrome_workspace_assets_pin(), chrome_assets_pin_auto);

    chrome_workspace_begin_level_bg_pick(session_map()->active_level);
    engine_step();
    require(session_picking_level_bg() != map_id_nil);
    expect(ui_scope_is_active(chrome_scope_editor_pick));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_pick_cancel"))));

    chrome_test_click_elem(test_loc_here(), chrome_view_assets, "close");
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect_eq(session_picking_level_bg(), map_id_nil);
    expect(!ui_scope_is_active(chrome_scope_editor_pick));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_pick_cancel"))));
    expect_eq(chrome_workspace_assets_pin(), chrome_assets_pin_closed);

    chrome_test_click_elem(test_loc_here(), chrome_view_rail, "tool_wall");
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);
    chrome_workspace_toggle_left(chrome_view_map);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_map);
    chrome_workspace_toggle_left(chrome_view_map);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);

    chrome_workspace_toggle_left(chrome_view_map);
    chrome_show(chrome_view_showcase);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_showcase);
    chrome_hide(chrome_view_showcase);
    chrome_workspace_toggle_left(chrome_view_map);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_map);
    chrome_workspace_toggle_left(chrome_view_map);
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_nil);

    chrome_test_end();
}

static void t_chrome_reset_clears_overlays_and_state(void)
{
    chrome_ws_test_begin();
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();

    static constexpr char tab_lists[] = "(click left (pos showcase.tab_lists))\n";
    expect(chrome_script_run_mem("tab_lists", tab_lists, sizeof(tab_lists) - 1, 0));
    struct rect init_list = chrome_elem_rect(chrome_view_showcase, str_lit("list"));
    expect_gt(init_list.h, 0);

    static constexpr char drag_split[] =
            "(drag left (pos showcase.split) (pos showcase.split (0 80)) 2)\n";
    expect(chrome_script_run_mem("drag_split", drag_split, sizeof(drag_split) - 1, 0));
    struct rect grown_list = chrome_elem_rect(chrome_view_showcase, str_lit("list"));
    expect_gt(grown_list.h, init_list.h);

    static constexpr char open_cp[] =
            "(click left (pos showcase.tab_inspector))\n"
            "(click left (pos showcase.color.swatch))\n";
    expect(chrome_script_run_mem("open_cp", open_cp, sizeof(open_cp) - 1, 0));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("color.popover"))));
    expect(ui_overlay_active());

    struct ui_dialog *modal = ui_dialog_alloc_alert("Alert", "Active modal");
    ui_dialog_open(modal);
    expect(ui_dialog_is_open(modal));
    expect(ui_overlay_has_modal());

    ui_tooltip_set(make_rect(0, 0, 100, 100), ui_str_c("stale tooltip"));
    expect(ui_tooltip_active());

    struct ui_widget cap_w = make_ui_widget(make_dim(10, 10));
    ui_capture_set(&cap_w, ev_button_left);
    expect(ui_capture_any());

    chrome_reset();
    expect(!ui_overlay_active());
    expect(!ui_overlay_has_modal());
    expect(!ui_dialog_is_open(modal));
    expect(!ui_tooltip_active());
    expect(!ui_capture_any());
    expect(!ui_color_is_open(nullptr));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("color.popover"))));

    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();
    expect(chrome_script_run_mem("tab_lists2", tab_lists, sizeof(tab_lists) - 1, 0));
    struct rect reset_list = chrome_elem_rect(chrome_view_showcase, str_lit("list"));
    expect_eq(reset_list.h, init_list.h);

    ui_dialog_free(modal);
    chrome_test_end();
}

static void t_chrome_side_dock_reserves_back_width(void)
{
    chrome_ws_test_begin_rect(make_rect(0, 0, 640, 400));
    engine_step();

    struct rect canvas0 = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    expect_eq(canvas0.x, ui_rail_w);
    expect_eq(canvas0.y, 0);
    expect_eq(canvas0.w, 640 - ui_rail_w);
    expect_eq(canvas0.h, 400 - ui_status_h);

    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();

    struct rect sc = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    expect_eq(sc.x, ui_rail_w);
    expect_gt(sc.w, 0);
    expect(rect_eq(chrome_elem_rect(chrome_view_editor, str_lit("canvas")), canvas0));

    ev_inject_mouse(make_pos(sc.x + sc.w, sc.y + sc.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(635, sc.y + sc.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    struct rect sc_after = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    expect_le(sc_after.w, 640 - ui_rail_w);
    expect(rect_eq(chrome_elem_rect(chrome_view_editor, str_lit("canvas")), canvas0));

    chrome_show_slot(chrome_view_assets, chrome_slot_right);
    engine_step();

    struct rect sc_narrow = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    struct rect ax_narrow = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    expect_gt(sc_narrow.w, 0);
    expect_gt(ax_narrow.w, 0);
    expect_eq(sc_narrow.x, ui_rail_w);
    expect_le(sc_narrow.x + sc_narrow.w, ax_narrow.x);
    expect_eq(ax_narrow.x + ax_narrow.w, 640);
    expect(rect_eq(chrome_elem_rect(chrome_view_editor, str_lit("canvas")), canvas0));

    engine_test_resize(make_rect(0, 0, 1280, 800));
    engine_step();
    struct rect sc_wide = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    struct rect ax_wide = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    expect_eq(sc_wide.w, sc_after.w);
    expect_gt(ax_wide.w, ax_narrow.w);
    struct rect canvas_wide = chrome_elem_rect(chrome_view_editor, str_lit("canvas"));
    expect_eq(canvas_wide.x, ui_rail_w);
    expect_eq(canvas_wide.w, 1280 - ui_rail_w);
    expect_eq(canvas_wide.h, 800 - ui_status_h);

    chrome_test_end();
}

static void t_chrome_outside_right_click_dismisses_menu(void)
{
    chrome_ws_test_begin();
    chrome_show_slot(chrome_view_showcase, chrome_slot_left);
    engine_step();

    struct rect panel = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    require(expect_gt(panel.w, 0));
    require(expect_gt(panel.h, 0));

    struct pos p1 = make_pos(panel.x + 20, panel.y + panel.h - 20);
    ev_inject_mouse(p1, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect menu_r = chrome_elem_rect(chrome_view_showcase, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));

    struct pos p2 = make_pos(panel.x + 12, panel.y + 40);
    if (rect_contains(menu_r, p2))
        p2 = make_pos(panel.x + panel.w - 12, panel.y + panel.h - 12);
    require(expect(!rect_contains(menu_r, p2)));

    ev_inject_mouse(p2, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("menu"))));

    chrome_test_end();
}

static void chrome_fuzz_check_focus_and_overlays(
        struct test_loc loc, struct rect rail_panel, struct rect st_panel, struct rect sc_panel);

static void t_chrome_modal_popup_overlay_and_reset(void)
{
    chrome_ws_test_begin_rect(make_rect(0, 0, 640, 400));
    engine_step();

    struct rect rail_r = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    struct rect st_r = chrome_elem_rect(chrome_view_status, str_lit("panel"));
    struct rect sc_r = rect_nil();

    // Opening New Map at 640x400 centers the height-fitted modal cleanly.
    chrome_show(chrome_view_new_map);
    engine_step();
    struct rect nm_r0 = chrome_elem_rect(chrome_view_new_map, str_lit("modal"));
    require(!rect_is_nil(nm_r0));
    expect_eq(nm_r0.w, 480);
    expect_eq(nm_r0.x, (640 - nm_r0.w) / 2);
    expect_eq(nm_r0.y, (400 - nm_r0.h) / 2);
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, sc_r);

    struct rect paper_r0 = chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper"));
    struct rect grid_r0 = chrome_elem_rect(chrome_view_new_map, str_lit("new_map_mode_grid"));
    require(!rect_is_nil(paper_r0));
    require(!rect_is_nil(grid_r0));

    // Dropdown popups inside New Map stack over the modal and block the modal panel.
    chrome_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_paper");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("menu"))));
    expect(ui_overlay_has_modal());
    expect_ge(ui_overlay_count(), 2U);
    expect(ui_overlay_blocks_panel(ui_focus_panel()));
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, sc_r);

    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("menu"))));
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, sc_r);

    chrome_test_click_elem(test_loc_here(), chrome_view_new_map, "new_map_paper_unit");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("menu"))));
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, sc_r);
    chrome_test_press_key(ev_key_escape, ev_mods_nil);

    // Resize, scroll, and switch mode, then dismiss -> reopening resets scroll, size, and center.
    ev_inject_mouse(make_pos(nm_r0.x + nm_r0.w, nm_r0.y + nm_r0.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(nm_r0.x + nm_r0.w - 40, nm_r0.y + nm_r0.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect nm_resized = chrome_elem_rect(chrome_view_new_map, str_lit("modal"));
    expect_lt(nm_resized.w, nm_r0.w);

    ev_inject_mouse(make_pos(nm_resized.x + nm_resized.w / 2, nm_resized.y + nm_resized.h / 2), true);
    ev_inject_scroll(0.0, -4.0);
    engine_step();
    struct rect paper_scrolled = chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper"));
    expect_lt(paper_scrolled.y, paper_r0.y);

    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_new_map, str_lit("modal"))));

    chrome_show(chrome_view_new_map);
    engine_step();
    struct rect nm_reopen = chrome_elem_rect(chrome_view_new_map, str_lit("modal"));
    struct rect paper_reopen = chrome_elem_rect(chrome_view_new_map, str_lit("new_map_paper"));
    struct rect grid_reopen = chrome_elem_rect(chrome_view_new_map, str_lit("new_map_mode_grid"));
    expect(rect_eq(nm_reopen, nm_r0));
    expect(rect_eq(paper_reopen, paper_r0));
    expect(rect_eq(grid_reopen, grid_r0));
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, sc_r);
    chrome_hide(chrome_view_new_map);

    // Dropdown popups inside Preferences also satisfy the overlay stack invariants.
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_layers);
    engine_step();
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, sc_r);
    chrome_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_layer_slot");
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("menu"))));
    expect(ui_overlay_blocks_panel(ui_focus_panel()));
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, sc_r);
    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("menu"))));
    chrome_hide(chrome_view_prefs);

    chrome_test_end();
}

static void chrome_test_click_tool_color(
        struct test_loc loc,
        enum session_tool tool,
        const char *swatch_id,
        const char *unprefixed_pop,
        const char *prefixed_pop,
        struct rect rail_r,
        struct rect st_r)
{
    test_scope_push(loc, "tool=%d swatch=%s", tool, swatch_id);
    if (session_tool() != tool || chrome_slot(chrome_slot_left) != chrome_view_tool)
        chrome_workspace_set_tool(tool, true);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_left), chrome_view_tool);
    chrome_fuzz_check_focus_and_overlays(loc, rail_r, st_r, rect_nil());

    chrome_test_click_elem(loc, chrome_view_tool, swatch_id);
    struct rect pop_u = chrome_elem_rect(chrome_view_tool, make_str_cstr(unprefixed_pop));
    struct rect pop_p = chrome_elem_rect(chrome_view_tool, make_str_cstr(prefixed_pop));
    expect(ui_color_is_open(nullptr));
    expect(!rect_is_nil(pop_u));
    expect(rect_eq(pop_u, ui_color_popover_rect()));
    expect(rect_eq(pop_u, pop_p));
    chrome_fuzz_check_focus_and_overlays(loc, rail_r, st_r, rect_nil());

    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_color_is_open(nullptr));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_tool, make_str_cstr(unprefixed_pop))));
    chrome_fuzz_check_focus_and_overlays(loc, rail_r, st_r, rect_nil());
    test_scope_pop();
}

static void t_chrome_color_popover_modal_and_tool_elem(void)
{
    chrome_ws_test_begin_rect(make_rect(0, 0, 640, 400));
    engine_step();

    struct rect rail_r = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    struct rect st_r = chrome_elem_rect(chrome_view_status, str_lit("panel"));

    // Exact prefs + highlight tint popover stacking over modal at 640x400 (chrome_fuzz repro).
    chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_general);
    engine_step();
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, rect_nil());

    chrome_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_hi_tint.swatch");
    struct rect pop = chrome_elem_rect(chrome_view_prefs, str_lit("prefs_hi_tint.popover"));
    expect(!rect_is_nil(pop));
    expect(rect_eq(pop, ui_color_popover_rect()));
    expect(ui_overlay_has_modal());
    expect_eq(ui_overlay_count(), 2U);
    expect(ui_overlay_blocks_panel(ui_focus_panel()));
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, rect_nil());

    // Clicking hex input inside the color popover focuses popover input, edits tint, and restores modal on Escape.
    const struct ui_color_style *cs = &ui_st.color;
    unit row_y = pop.y + cs->pop.pad.h + cs->pop.sv.h + ui_gap_md
        + cs->pop.bar_h + ui_gap_md + cs->pop.bar_h + ui_gap_md;
    unit hex_x = pop.x + cs->pop.pad.w + cs->swatch_sz + ui_gap_md + 20;
    ev_inject_mouse(make_pos(hex_x, row_y + cs->swatch_sz / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(ui_focus_is_text_input());
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, rect_nil());

    chrome_test_press_key('a', ev_mods_ctrl);
    static constexpr char hex_str[] = "#11223344";
    for (size_t i = 0; i < sizeof(hex_str) - 1; ++i)
        ev_inject_text((uint32_t) (unsigned char) hex_str[i]);
    engine_step();
    chrome_test_press_key(ev_key_return, ev_mods_nil);
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, rect_nil());

    chrome_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_color_is_open(nullptr));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_prefs, str_lit("prefs_hi_tint.popover"))));
    expect(ui_overlay_has_modal());
    expect_eq(ui_overlay_count(), 1U);
    expect(!ui_overlay_blocks_panel(ui_focus_panel()));
    chrome_fuzz_check_focus_and_overlays(test_loc_here(), rail_r, st_r, rect_nil());

    chrome_test_click_elem(test_loc_here(), chrome_view_prefs, "prefs_apply");
    expect(!ui_overlay_active());
    expect(rgba_eq(session_highlight_tint(), make_rgba(0x11, 0x22, 0x33, 0x44)));

    // Unprefixed tool color .swatch / .popover lookup resolves for active tool subtrees.
    engine_test_resize(make_rect(0, 0, 1280, 800));
    engine_step();
    rail_r = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    st_r = chrome_elem_rect(chrome_view_status, str_lit("panel"));
    chrome_test_click_tool_color(
            test_loc_here(), session_tool_path, "tint.swatch",
            "tint.popover", "path.tint.popover", rail_r, st_r);
    chrome_test_click_tool_color(
            test_loc_here(), session_tool_wall, "tint.swatch",
            "tint.popover", "wall.tint.popover", rail_r, st_r);

    chrome_workspace_set_tool(session_tool_portal, true);
    engine_step();
    chrome_test_click_elem(test_loc_here(), chrome_view_tool, "light");
    struct rect menu_r = chrome_elem_rect(chrome_view_tool, str_lit("menu"));
    require(!rect_is_nil(menu_r));
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, menu_r.y + (menu_r.h * 5) / 6), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_tool, str_lit("window_tint.swatch"))));
    chrome_test_click_tool_color(
            test_loc_here(), session_tool_portal, "window_tint.swatch",
            "window_tint.popover", "portal.window_tint.popover", rail_r, st_r);

    chrome_test_end();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

struct chrome_fuzz_state
{
    struct strbuf cmd;
    struct config cfg;
    struct writer *w;
    ui_id_arr ids;
    bool rail_visible;
    bool status_visible;
};

static void chrome_fuzz_step_begin(struct chrome_fuzz_state *s)
{
    strbuf_clear(&s->cmd);
    s->w = config_write_mem(&s->cfg, &s->cmd);
    require_not_null(s->w);
}

static void chrome_fuzz_write_xy(struct test_fuzz *fz, struct writer *w)
{
    unit x = 0, y = 0;
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: { x = test_fuzz_irange(fz, 0, 639); y = test_fuzz_irange(fz, 0, 39); break; }
    case 1: { x = test_fuzz_irange(fz, 0, 639); y = test_fuzz_irange(fz, 40, 399); break; }
    case 2:
    {
        static constexpr unit edge_x[] = { 0, 1, 638, 639, 640, -1 };
        static constexpr unit edge_y[] = { 0, 1, 398, 399, 400, -1 };
        x = edge_x[test_fuzz_index(fz, array_len(edge_x))];
        y = edge_y[test_fuzz_index(fz, array_len(edge_y))];
        break;
    }
    default: { x = test_fuzz_irange(fz, -64, 704); y = test_fuzz_irange(fz, -64, 464); break; }
    }

    writer_open(w);
    writer_i64(w, x);
    writer_i64(w, y);
    writer_close(w);
}

static bool chrome_fuzz_write_elem_pos(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    static constexpr enum chrome_view views[] = {
        chrome_view_rail, chrome_view_status, chrome_view_editor, chrome_view_tool,
        chrome_view_map, chrome_view_scene, chrome_view_history, chrome_view_showcase,
        chrome_view_assets, chrome_view_light, chrome_view_shortcuts,
    };

    arr(struct { enum chrome_view view; const char *id; }) targets = {0};

    for (size_t vi = 0; vi < array_len(views); ++vi) {
        enum chrome_view v = views[vi];
        arr_clear(&s->ids);
        chrome_elem_list(v, &s->ids);
        for (size_t i = 0; i < s->ids.len; ++i) {
            auto slot = arr_add(&targets);
            slot->view = v;
            slot->id = s->ids.v[i];
        }
    }
    if (!targets.len) {
        arr_free(&targets);
        return false;
    }

    size_t pick = test_fuzz_index(fz, targets.len);
    char full[96];
    snprintf(full, sizeof(full), "%s.%s",
            chrome_view_str(targets.v[pick].view), targets.v[pick].id);
    arr_free(&targets);

    writer_open(s->w);
    writer_sym_cstr(s->w, "pos");
    if (test_fuzz_bool(fz)) writer_sym_cstr(s->w, full);
    else writer_str(s->w, make_str_cstr(full));

    if (test_fuzz_bool(fz)) {
        writer_open(s->w);
        writer_i64(s->w, test_fuzz_irange(fz, -8, 8));
        writer_i64(s->w, test_fuzz_irange(fz, -8, 8));
        writer_close(s->w);
    }
    writer_close(s->w);
    return true;
}

static void chrome_fuzz_write_pos(
        struct test_fuzz *fz, struct chrome_fuzz_state *s, bool allow_elem)
{
    if (!allow_elem || !chrome_fuzz_write_elem_pos(fz, s))
        chrome_fuzz_write_xy(fz, s->w);
}

static void chrome_fuzz_write_button(struct test_fuzz *fz, struct writer *w)
{
    static const char *const btns[] = { "left", "right", "middle" };
    writer_sym_cstr(w, btns[test_fuzz_index(fz, array_len(btns))]);
}

static void chrome_fuzz_write_mods(struct test_fuzz *fz, struct writer *w)
{
    static const char *const mods[] = { "alt", "ctrl", "shift" };
    uint64_t mask = test_fuzz_range(fz, 0, 7);
    for (size_t i = 0; i < array_len(mods); ++i) {
        if (mask & (1ULL << i)) writer_sym_cstr(w, mods[i]);
    }
}

static void chrome_fuzz_write_key(struct test_fuzz *fz, struct writer *w)
{
    static const char *const specials[] = {
        "space", "escape", "return", "tab", "backspace", "insert", "delete",
        "right", "left", "down", "up", "page_up", "page_down", "home", "end",
        "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11", "f12",
    };

    if (test_fuzz_bool(fz)) {
        writer_sym_cstr(w, specials[test_fuzz_index(fz, array_len(specials))]);
        return;
    }

    char c = (char) test_fuzz_range(fz, 32, 126);
    struct str s = make_str(&c, 1);
    if (test_fuzz_bool(fz) && token_is_symbol(s)) writer_sym(w, s);
    else writer_str(w, s);
}

static const char *chrome_fuzz_pick_view(
        struct test_fuzz *fz, bool *is_rail, bool *is_status)
{
    static const char *const views[] = {
        "rail", "status", "editor", "tool", "map", "scene", "history",
        "showcase", "assets", "light", "shortcuts", "new_map", "prefs", "export",
    };
    size_t idx = test_fuzz_index(fz, array_len(views));
    *is_rail = (idx == 0);
    *is_status = (idx == 1);
    return views[idx];
}

static void chrome_fuzz_op_chrome_show(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    bool is_rail = false, is_status = false;
    const char *view = chrome_fuzz_pick_view(fz, &is_rail, &is_status);
    writer_open_form(s->w, "chrome.show");
    writer_sym_cstr(s->w, view);
    writer_close(s->w);
    if (is_rail) s->rail_visible = true;
    if (is_status) s->status_visible = true;
}

static void chrome_fuzz_op_chrome_hide(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    bool is_rail = false, is_status = false;
    const char *view = chrome_fuzz_pick_view(fz, &is_rail, &is_status);
    writer_open_form(s->w, "chrome.hide");
    writer_sym_cstr(s->w, view);
    writer_close(s->w);
    if (is_rail) s->rail_visible = false;
    if (is_status) s->status_visible = false;
}

static void chrome_fuzz_op_chrome_toggle(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    bool is_rail = false, is_status = false;
    const char *view = chrome_fuzz_pick_view(fz, &is_rail, &is_status);
    writer_open_form(s->w, "chrome.toggle");
    writer_sym_cstr(s->w, view);
    writer_close(s->w);
    if (is_rail) s->rail_visible = !s->rail_visible;
    if (is_status) s->status_visible = !s->status_visible;
}

static void chrome_fuzz_op_chrome_reset(struct test_fuzz *, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "chrome.reset");
    writer_close(s->w);
    s->rail_visible = true;
    s->status_visible = true;
}

static void chrome_fuzz_op_mouse_xy(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "mouse");
    chrome_fuzz_write_xy(fz, s->w);
    writer_close(s->w);
}

static void chrome_fuzz_op_mouse_elem(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "mouse");
    chrome_fuzz_write_pos(fz, s, true);
    writer_close(s->w);
}

static void chrome_fuzz_op_mouse_leave(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "mouse.leave");
    chrome_fuzz_write_xy(fz, s->w);
    writer_close(s->w);
}

static void chrome_fuzz_op_click_xy(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "click");
    chrome_fuzz_write_button(fz, s->w);
    chrome_fuzz_write_xy(fz, s->w);
    chrome_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void chrome_fuzz_op_click_elem(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "click");
    chrome_fuzz_write_button(fz, s->w);
    chrome_fuzz_write_pos(fz, s, true);
    chrome_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void chrome_fuzz_op_button(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "button");
    writer_sym_cstr(s->w, test_fuzz_bool(fz) ? "down" : "up");
    chrome_fuzz_write_button(fz, s->w);
    chrome_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void chrome_fuzz_op_key(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    static const char *const states[] = { "down", "up", "repeat" };
    writer_open_form(s->w, "key");
    writer_sym_cstr(s->w, states[test_fuzz_index(fz, array_len(states))]);
    chrome_fuzz_write_key(fz, s->w);
    chrome_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void chrome_fuzz_op_press(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "press");
    chrome_fuzz_write_key(fz, s->w);
    chrome_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void chrome_fuzz_op_text(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    static const struct str unicode_samples[] = {
        str_lit("\xc3\xa9"), str_lit("\xc3\xa8"), str_lit("\xc3\xa0"),
        str_lit("\xc3\xa7"), str_lit("\xc3\xbc"), str_lit("\xc3\xb6"),
        str_lit("\xc3\xa4"), str_lit("\xc3\x9f"), str_lit("\xc3\xb1"),
        str_lit("\xc3\xb8"), str_lit("\xc3\xa5"), str_lit("\xc3\xa6"),
        str_lit("\xc5\x93"), str_lit("\xe2\x82\xac"), str_lit("\xc2\xa3"),
        str_lit("\xc2\xa5"), str_lit("\xc2\xb0"), str_lit("\xc2\xb1"),
        str_lit("\xc3\x97"), str_lit("\xc3\xb7"), str_lit("\xe2\x80\x94"),
        str_lit("\xe2\x80\x93"), str_lit("\xe2\x80\xa6"), str_lit("\xe2\x80\xa2"),
        str_lit("\xe2\x86\x92"), str_lit("\xe2\x86\x90"), str_lit("\xe2\x86\x91"),
        str_lit("\xe2\x86\x93"), str_lit("\xe2\x98\x85"), str_lit("\xe2\x9c\x93"),
        str_lit("\xf0\x9f\x94\xa5"), str_lit("\xf0\x9f\x90\x89"),
    };

    char buf[64] = {0};
    size_t len = 0;
    if (test_fuzz_bool(fz)) {
        len = test_fuzz_ascii(fz, buf, sizeof(buf));
    }
    else {
        size_t count = test_fuzz_len(fz, 0, 12);
        for (size_t i = 0; i < count; ++i) {
            if (test_fuzz_chance(fz, 1, 16)) {
                if (len + 1 >= sizeof(buf)) break;
                buf[len++] = (char) 0xff;
                continue;
            }
            struct str u = unicode_samples[test_fuzz_index(fz, array_len(unicode_samples))];
            if (len + u.len >= sizeof(buf)) break;
            memcpy(buf + len, u.str, u.len);
            len += u.len;
        }
        buf[len] = '\0';
    }

    writer_open_form(s->w, "text");
    writer_str(s->w, make_str(buf, len));
    writer_close(s->w);
}

static void chrome_fuzz_op_scroll(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "scroll");
    writer_open(s->w);
    writer_f64(s->w, test_fuzz_f64(fz, -4.0, 4.0));
    writer_f64(s->w, test_fuzz_f64(fz, -4.0, 4.0));
    writer_close(s->w);
    writer_close(s->w);
}

static void chrome_fuzz_op_drag(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "drag");
    chrome_fuzz_write_button(fz, s->w);
    chrome_fuzz_write_pos(fz, s, test_fuzz_bool(fz));
    chrome_fuzz_write_pos(fz, s, test_fuzz_bool(fz));
    if (test_fuzz_bool(fz))
        writer_i64(s->w, test_fuzz_irange(fz, 1, 4));
    writer_close(s->w);
}

static void chrome_fuzz_write_light_pos(
        struct test_fuzz *fz, struct writer *w, const char *target, unit range)
{
    writer_open(w);
    writer_sym_cstr(w, "pos");
    writer_sym_cstr(w, target);
    if (test_fuzz_bool(fz)) {
        writer_open(w);
        writer_i64(w, test_fuzz_irange(fz, -range, range));
        writer_i64(w, test_fuzz_irange(fz, -range, range));
        writer_close(w);
    }
    writer_close(w);
}

static void chrome_fuzz_op_light_click(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    static const char *const always_fit[] = { "light.sun", "light.ao", "light.canvas" };
    static const char *const full_fit[] = {
        "light.sun", "light.ao", "light.objs", "light.hard",
        "light.roof", "light.scale", "light.vis", "light.canvas",
    };

    bool hide_sides = test_fuzz_bool(fz);
    if (hide_sides) {
        writer_open_form(s->w, "chrome.hide");
        writer_sym_cstr(s->w, "showcase");
        writer_close(s->w);
        writer_open_form(s->w, "chrome.hide");
        writer_sym_cstr(s->w, "assets");
        writer_close(s->w);
    }
    writer_open_form(s->w, "chrome.show");
    writer_sym_cstr(s->w, "light");
    writer_close(s->w);

    const char *target = hide_sides
        ? full_fit[test_fuzz_index(fz, array_len(full_fit))]
        : always_fit[test_fuzz_index(fz, array_len(always_fit))];

    writer_open_form(s->w, "click");
    chrome_fuzz_write_button(fz, s->w);
    chrome_fuzz_write_light_pos(fz, s->w, target, 8);
    chrome_fuzz_write_mods(fz, s->w);
    writer_close(s->w);
}

static void chrome_fuzz_op_light_drag(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "chrome.show");
    writer_sym_cstr(s->w, "light");
    writer_close(s->w);

    writer_open_form(s->w, "drag");
    chrome_fuzz_write_button(fz, s->w);
    chrome_fuzz_write_light_pos(fz, s->w, "light.canvas", 60);
    chrome_fuzz_write_light_pos(fz, s->w, "light.canvas", 60);
    if (test_fuzz_bool(fz))
        writer_i64(s->w, test_fuzz_irange(fz, 1, 4));
    writer_close(s->w);
}

static void chrome_fuzz_op_frame(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    writer_open_form(s->w, "frame");
    if (test_fuzz_bool(fz))
        writer_i64(s->w, test_fuzz_irange(fz, 1, 3));
    writer_close(s->w);
}

static void chrome_fuzz_op_burst(struct test_fuzz *fz, struct chrome_fuzz_state *s)
{
    size_t count = (size_t) test_fuzz_range(fz, 2, 6);
    bool used_text = false;

    for (size_t i = 0; i < count; ++i) {
        switch (test_fuzz_range(fz, 0, 6))
        {
        case 0: { chrome_fuzz_op_mouse_xy(fz, s); break; }
        case 1:
        {
            if (i == 0) chrome_fuzz_op_mouse_elem(fz, s);
            else chrome_fuzz_op_mouse_xy(fz, s);
            break;
        }
        case 2: { chrome_fuzz_op_mouse_leave(fz, s); break; }
        case 3: { chrome_fuzz_op_button(fz, s); break; }
        case 4: { chrome_fuzz_op_key(fz, s); break; }
        case 5: { chrome_fuzz_op_scroll(fz, s); break; }
        default:
        {
            if (!used_text) {
                chrome_fuzz_op_text(fz, s);
                used_text = true;
            }
            else {
                chrome_fuzz_op_key(fz, s);
            }
            break;
        }
        }
    }

    if (test_fuzz_chance(fz, 1, 3)) {
        chrome_fuzz_op_frame(fz, s);
        chrome_fuzz_op_mouse_xy(fz, s);
        chrome_fuzz_op_button(fz, s);
    }
}

static void chrome_fuzz_check_box_in_panel(
        struct test_loc loc, struct rect panel, struct rect r)
{
    test_scope_push(loc, "panel=(%ld,%ld,%ld,%ld) elem=(%ld,%ld,%ld,%ld)",
            panel.x, panel.y, panel.w, panel.h, r.x, r.y, r.w, r.h);
    expect_gt(r.w, 0);
    expect_gt(r.h, 0);
    expect_ge(r.x, panel.x);
    expect_ge(r.y, panel.y);
    expect_le(r.x + r.w, panel.x + panel.w);
    expect_le(r.y + r.h, panel.y + panel.h);
    test_scope_pop();
}

static void chrome_fuzz_check_focus_and_overlays(
        struct test_loc loc, struct rect rail_panel, struct rect st_panel, struct rect sc_panel)
{
    test_scope_push(loc, "focus_overlays");

    expect_eq(ui_overlay_blocks_panel(nullptr), ui_overlay_active());

    struct rect modal_r = chrome_elem_rect(chrome_view_showcase, str_lit("modal"));
    struct rect fd_r = chrome_elem_rect(chrome_view_showcase, str_lit("file_dialog"));
    struct rect sc_modal_r = chrome_elem_rect(chrome_view_shortcuts, str_lit("modal"));
    struct rect nm_modal_r = chrome_elem_rect(chrome_view_new_map, str_lit("modal"));
    struct rect pr_modal_r = chrome_elem_rect(chrome_view_prefs, str_lit("modal"));
    struct rect ex_modal_r = chrome_elem_rect(chrome_view_export, str_lit("modal"));
    struct rect ex_fd_r = chrome_elem_rect(chrome_view_export, str_lit("file_dialog"));
    struct rect ax_tags_r = chrome_elem_rect(chrome_view_assets, str_lit("tags_modal"));
    struct rect ax_libs_r = chrome_elem_rect(chrome_view_assets, str_lit("libs_modal"));
    struct rect ax_fd_r = chrome_elem_rect(chrome_view_assets, str_lit("file_dialog"));
    struct rect st_lvl_r = chrome_elem_rect(chrome_view_status, str_lit("level_popover"));
    struct rect st_lay_r = chrome_elem_rect(chrome_view_status, str_lit("layer_popover"));
    struct rect file_modal_r = chrome_file_modal_rect();

    bool any_menu =
        !rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("file_dialog.menu"))) ||
        !rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("file_dialog.menu"))) ||
        !rect_is_nil(chrome_elem_rect(chrome_view_export, str_lit("file_dialog.menu"))) ||
        chrome_file_menu_is_open();
    for (enum chrome_view v = 1; !any_menu && v < chrome_view_len; ++v)
        any_menu = !rect_is_nil(chrome_elem_rect(v, str_lit("menu")));

    bool any_color_popover = false;
    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    for (enum chrome_view v = 1; v < chrome_view_len; ++v) {
        arr_clear(&ids);
        chrome_elem_list(v, &ids);
        for (size_t i = 0; i < ids.len; ++i) {
            struct str id = make_str_cstr(ids.v[i]);
            if (!str_ends_with(id, str_lit(".popover"))) continue;
            struct rect r = chrome_elem_rect(v, id);
            if (rect_is_nil(r)) continue;
            expect(rect_eq(r, ui_color_popover_rect()));
            any_color_popover = true;
        }
    }

    bool any_popup = any_menu || any_color_popover ||
        !rect_is_nil(st_lvl_r) || !rect_is_nil(st_lay_r);

    if (!rect_is_nil(modal_r) || !rect_is_nil(fd_r) || !rect_is_nil(sc_modal_r) ||
        !rect_is_nil(nm_modal_r) || !rect_is_nil(pr_modal_r) ||
        !rect_is_nil(ex_modal_r) || !rect_is_nil(ex_fd_r) ||
        !rect_is_nil(ax_tags_r) || !rect_is_nil(ax_libs_r) || !rect_is_nil(ax_fd_r) ||
        !rect_is_nil(file_modal_r)) {
        expect(ui_overlay_has_modal());
        expect(ui_overlay_active());
    }
    expect_eq(ui_overlay_active(), (bool) (ui_overlay_has_modal() || any_popup));
    if (ui_color_is_open(nullptr) || ui_menu_is_open(nullptr))
        expect(any_popup);

    const struct ui_panel *fp = ui_focus_panel();
    if (ui_overlay_has_modal()) expect_not_null(fp);
    if (fp) {
        bool popup_focus = (fp->kind == ui_panel_menu) && !ui_overlay_blocks_panel(fp) &&
            (ui_color_is_open(nullptr) || ui_menu_is_open(nullptr));
        if (!popup_focus) expect_ne(fp->kind, ui_panel_menu);
        if (!ui_overlay_active())
            expect(!ui_overlay_blocks_panel(fp));
        if (ui_overlay_has_modal()) {
            if (any_popup) {
                expect_ge(ui_overlay_count(), 2U);
                if (!popup_focus) expect(ui_overlay_blocks_panel(fp));
            }
            else {
                expect(!ui_overlay_blocks_panel(fp));
            }
            if (!popup_focus) {
                expect((!rect_is_nil(modal_r) && rect_eq(fp->w.r, modal_r)) ||
                       (!rect_is_nil(fd_r) && rect_eq(fp->w.r, fd_r)) ||
                       (!rect_is_nil(sc_modal_r) && rect_eq(fp->w.r, sc_modal_r)) ||
                       (!rect_is_nil(nm_modal_r) && rect_eq(fp->w.r, nm_modal_r)) ||
                       (!rect_is_nil(pr_modal_r) && rect_eq(fp->w.r, pr_modal_r)) ||
                       (!rect_is_nil(ex_modal_r) && rect_eq(fp->w.r, ex_modal_r)) ||
                       (!rect_is_nil(ex_fd_r) && rect_eq(fp->w.r, ex_fd_r)) ||
                       (!rect_is_nil(ax_tags_r) && rect_eq(fp->w.r, ax_tags_r)) ||
                       (!rect_is_nil(ax_libs_r) && rect_eq(fp->w.r, ax_libs_r)) ||
                       (!rect_is_nil(ax_fd_r) && rect_eq(fp->w.r, ax_fd_r)) ||
                       (!rect_is_nil(file_modal_r) && rect_eq(fp->w.r, file_modal_r)));
            }
        }
    }

    struct rect ax_panel = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    struct rect tl_panel = chrome_elem_rect(chrome_view_tool, str_lit("panel"));
    struct rect map_panel = chrome_elem_rect(chrome_view_map, str_lit("panel"));
    struct rect scn_panel = chrome_elem_rect(chrome_view_scene, str_lit("panel"));
    struct rect hist_panel = chrome_elem_rect(chrome_view_history, str_lit("panel"));
    const struct ui_panel *cp = chrome_cursor_panel();
    if (cp) {
        expect(ui_widget_valid(&cp->w));
        expect(cp->visible);
        expect(rect_contains(cp->w.r, ev_mouse_pos()));
        expect(rect_eq(cp->w.r, rail_panel) || rect_eq(cp->w.r, st_panel) ||
               rect_eq(cp->w.r, sc_panel) || rect_eq(cp->w.r, ax_panel) ||
               rect_eq(cp->w.r, tl_panel) || rect_eq(cp->w.r, map_panel) ||
               rect_eq(cp->w.r, scn_panel) || rect_eq(cp->w.r, hist_panel));
    }
    else {
        if (!rect_is_nil(rail_panel)) expect(!rect_contains(rail_panel, ev_mouse_pos()));
        if (!rect_is_nil(st_panel)) expect(!rect_contains(st_panel, ev_mouse_pos()));
        if (!rect_is_nil(sc_panel)) expect(!rect_contains(sc_panel, ev_mouse_pos()));
        if (!rect_is_nil(ax_panel)) expect(!rect_contains(ax_panel, ev_mouse_pos()));
        if (!rect_is_nil(tl_panel)) expect(!rect_contains(tl_panel, ev_mouse_pos()));
        if (!rect_is_nil(map_panel)) expect(!rect_contains(map_panel, ev_mouse_pos()));
        if (!rect_is_nil(scn_panel)) expect(!rect_contains(scn_panel, ev_mouse_pos()));
        if (!rect_is_nil(hist_panel)) expect(!rect_contains(hist_panel, ev_mouse_pos()));
    }

    test_scope_pop();
}

static void chrome_fuzz_check_showcase_layout(
        struct test_loc loc, struct chrome_fuzz_state *s, enum chrome_view left, struct rect sc_panel)
{
    if (left != chrome_view_showcase) {
        expect(rect_is_nil(sc_panel));
        arr_clear(&s->ids);
        chrome_elem_list(chrome_view_showcase, &s->ids);
        expect_eq(s->ids.len, 0U);
        return;
    }

    expect_eq(left, chrome_view_showcase);
    expect(!rect_is_nil(sc_panel));
    expect_gt(sc_panel.w, 0);
    expect_gt(sc_panel.h, 0);
    chrome_fuzz_check_box_in_panel(loc, sc_panel, chrome_elem_rect(chrome_view_showcase, str_lit("tabs")));

    struct rect open_menu = chrome_elem_rect(chrome_view_showcase, str_lit("open_menu"));
    struct rect list = chrome_elem_rect(chrome_view_showcase, str_lit("list"));
    struct rect split = chrome_elem_rect(chrome_view_showcase, str_lit("split"));
    if (!rect_is_nil(open_menu)) {
        static const char *const dlg_elems[] = {
            "open_menu", "open_confirm", "open_alert",
            "open_file", "save_file", "pick_folder", "dialog_status",
        };
        for (size_t i = 0; i < array_len(dlg_elems); ++i) {
            chrome_fuzz_check_box_in_panel(
                    loc, sc_panel, chrome_elem_rect(chrome_view_showcase, make_str_cstr(dlg_elems[i])));
        }
        expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("apply"))));
    }
    else if (!rect_is_nil(list) || !rect_is_nil(split)) {
        chrome_fuzz_check_box_in_panel(loc, sc_panel, split);
        static const char *const list_elems[] = { "list", "tree" };
        for (size_t i = 0; i < array_len(list_elems); ++i) {
            struct rect r = chrome_elem_rect(chrome_view_showcase, make_str_cstr(list_elems[i]));
            if (!rect_is_nil(r)) chrome_fuzz_check_box_in_panel(loc, sc_panel, r);
        }
        expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("apply"))));
    }
    else {
        struct rect sec_light = chrome_elem_rect(chrome_view_showcase, str_lit("sec_light"));
        if (!rect_is_nil(sec_light))
            chrome_fuzz_check_box_in_panel(loc, sc_panel, sec_light);
        expect(rect_is_nil(chrome_elem_rect(chrome_view_showcase, str_lit("list"))));
    }
}

static void chrome_fuzz_check_light_layout(
        struct test_loc loc,
        struct chrome_fuzz_state *s,
        struct rect rail_panel,
        struct rect st_panel)
{
    static const char *const lx_bar[] = {
        "sun", "ao", "objs", "hard", "roof", "scale", "vis", "status",
    };
    enum chrome_view back = chrome_slot(chrome_slot_back);
    if (back != chrome_view_light) {
        arr_clear(&s->ids);
        chrome_elem_list(chrome_view_light, &s->ids);
        expect_eq(s->ids.len, 0U);
        return;
    }

    expect_eq(back, chrome_view_light);
    struct rect area = make_rect(0, 0, 640, 400);
    if (s->rail_visible) {
        area.x = rail_panel.x + rail_panel.w;
        area.w = 640 - area.x;
    }
    if (s->status_visible)
        area.h = locus_max(st_panel.y - area.y, (unit) 0);

    struct rect canvas = chrome_elem_rect(chrome_view_light, str_lit("canvas"));
    chrome_fuzz_check_box_in_panel(loc, area, canvas);

    struct rect sun = chrome_elem_rect(chrome_view_light, str_lit("sun"));
    chrome_fuzz_check_box_in_panel(loc, area, sun);
    expect_le(sun.y + sun.h, canvas.y);

    for (size_t i = 0; i < array_len(lx_bar); ++i) {
        struct rect r = chrome_elem_rect(chrome_view_light, make_str_cstr(lx_bar[i]));
        if (rect_is_nil(r)) continue;
        chrome_fuzz_check_box_in_panel(loc, area, r);
        expect_le(r.y + r.h, canvas.y);
    }
}

static void chrome_fuzz_check_invariants(struct test_loc loc, struct chrome_fuzz_state *s)
{
    expect(config_commit(&s->cfg));
    config_close(&s->cfg);
    s->w = nullptr;

    expect(chrome_script_run_mem("chrome_fuzz", strbuf_cstr(&s->cmd), s->cmd.len, 0));
    engine_step();

    chrome_test_check_state(loc);

    static const char *const btns[] = {
        "menu_btn", "tool_select", "tool_area", "tool_brush", "tool_path",
        "tool_wall", "tool_portal", "tool_object", "tool_text", "tool_light",
        "drawer_map", "drawer_scene", "drawer_history", "drawer_assets",
    };
    struct rect rail_panel = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    struct rect st_panel = chrome_elem_rect(chrome_view_status, str_lit("panel"));

    if (!s->rail_visible) {
        expect(rect_is_nil(rail_panel));
        arr_clear(&s->ids);
        chrome_elem_list(chrome_view_rail, &s->ids);
        expect_eq(s->ids.len, 0U);
    }
    else {
        expect(!rect_is_nil(rail_panel));
        expect_eq(rail_panel.w, ui_rail_w);
        expect_gt(rail_panel.h, 0);
        for (size_t i = 0; i < array_len(btns); ++i) {
            chrome_fuzz_check_box_in_panel(
                    loc, rail_panel,
                    chrome_elem_rect(chrome_view_rail, make_str_cstr(btns[i])));
        }
    }

    enum chrome_view left = chrome_slot(chrome_slot_left);
    struct rect sc_panel = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    chrome_fuzz_check_focus_and_overlays(loc, rail_panel, st_panel, sc_panel);
    chrome_fuzz_check_showcase_layout(loc, s, left, sc_panel);
    chrome_fuzz_check_light_layout(loc, s, rail_panel, st_panel);

    chrome_fuzz_step_begin(s);
}

static void chrome_fuzz_check_double_step(struct test_loc loc)
{
    test_scope_push(loc, "double_step");
    enum chrome_view left0 = chrome_slot(chrome_slot_left);
    enum chrome_view right0 = chrome_slot(chrome_slot_right);
    enum chrome_view back0 = chrome_slot(chrome_slot_back);
    struct rect rail0 = chrome_elem_rect(chrome_view_rail, str_lit("panel"));
    struct rect st0 = chrome_elem_rect(chrome_view_status, str_lit("panel"));
    struct rect sc0 = chrome_elem_rect(chrome_view_showcase, str_lit("panel"));
    struct rect lx0 = chrome_elem_rect(chrome_view_light, str_lit("canvas"));

    engine_step();

    expect_eq(chrome_slot(chrome_slot_left), left0);
    expect_eq(chrome_slot(chrome_slot_right), right0);
    expect_eq(chrome_slot(chrome_slot_back), back0);
    expect(rect_eq(chrome_elem_rect(chrome_view_rail, str_lit("panel")), rail0));
    expect(rect_eq(chrome_elem_rect(chrome_view_status, str_lit("panel")), st0));
    expect(rect_eq(chrome_elem_rect(chrome_view_showcase, str_lit("panel")), sc0));
    expect(rect_eq(chrome_elem_rect(chrome_view_light, str_lit("canvas")), lx0));
    test_scope_pop();
}

static void t_chrome_fuzz(void)
{
    static const test_fuzz_op_t(struct chrome_fuzz_state) ops[] = {
        { 2, "chrome_show",     chrome_fuzz_op_chrome_show },
        { 2, "chrome_hide",     chrome_fuzz_op_chrome_hide },
        { 2, "chrome_toggle",   chrome_fuzz_op_chrome_toggle },
        { 1, "chrome_reset",    chrome_fuzz_op_chrome_reset },
        { 4, "mouse_xy",    chrome_fuzz_op_mouse_xy },
        { 4, "mouse_elem",  chrome_fuzz_op_mouse_elem },
        { 2, "mouse_leave", chrome_fuzz_op_mouse_leave },
        { 3, "click_xy",    chrome_fuzz_op_click_xy },
        { 4, "click_elem",  chrome_fuzz_op_click_elem },
        { 2, "button",      chrome_fuzz_op_button },
        { 3, "key",         chrome_fuzz_op_key },
        { 3, "press",       chrome_fuzz_op_press },
        { 3, "text",        chrome_fuzz_op_text },
        { 2, "scroll",      chrome_fuzz_op_scroll },
        { 3, "drag",        chrome_fuzz_op_drag },
        { 3, "light_click", chrome_fuzz_op_light_click },
        { 2, "light_drag",  chrome_fuzz_op_light_drag },
        { 3, "frame",       chrome_fuzz_op_frame },
        { 4, "burst",       chrome_fuzz_op_burst },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(16);
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir fuzz_tmp =
            test_tmp_dir_open("/tmp/locus_chrome_fuzz_XXXXXX");
    require(fuzz_tmp.ok);
    locus_cleanup(chrome_ws_asset_fixture_close) struct chrome_ws_asset_fixture ff = {0};

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(640, 400),
        .no_msaa = true,
    })));

    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        chrome_init((struct chrome_opts) {0});
        chrome_file_set_default_dir(make_str_cstr(fuzz_tmp.path));
        panels_register();
        editor_register();
        chrome_set_level_renderer(editor_render_level_image, nullptr);
        chrome_reset();
        engine_set_host(chrome_test_host());
        chrome_ws_asset_fixture_reset(&ff, false);
        chrome_test_check_reset(test_loc_here());
        engine_step();

        struct chrome_fuzz_state s = { .rail_visible = true, .status_visible = true };
        chrome_fuzz_step_begin(&s);
        test_fuzz_steps(&fz, &s, ops, 8, 32, chrome_fuzz_check_invariants);
        config_close(&s.cfg);
        strbuf_free(&s.cmd);
        arr_free(&s.ids);

        chrome_fuzz_check_double_step(test_loc_here());
        expect_eq(glad_glGetError(), chrome_gl_no_error);
        chrome_test_check_stderr(test_loc_here(), true);

        if (fz.mode == test_fuzz_mode_prng
                && ((fz.iter % 4) == 0 || fz.iter + 1 == fz.iters))
        {
            locus_cleanup(image_free) struct image img = engine_capture();
            expect(!image_is_nil(img));
            expect_eq(img.w, 640U);
            expect_eq(img.h, 400U);
            expect_eq(glad_glGetError(), chrome_gl_no_error);
        }

        engine_set_host((struct engine_host) {0});
        chrome_close();
        ev_inject_reset();
    }

    expect_eq(glad_glGetError(), chrome_gl_no_error);
    engine_close();
    expect(!engine_initialized());
    expect(!engine_has_gl());
    expect(!engine_is_headless());
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case chrome_tests[] = {
    test_case(chrome_slot_and_view_parse),
    test_case(chrome_fixed_chrome_visibility),
    test_case(chrome_elem_lookup),
    test_case(chrome_register_and_dirty_sync),
    test_case(chrome_modal_show_arg_and_focus_restore),
    test_case(chrome_no_auto_show_panel_lifecycle),
    test_case(chrome_show_modal_dismisses_status_popover),
    test_case(chrome_multislot_show_slot_transitions),
    test_case(chrome_asset_slot),
    test_case(chrome_workspace_slot_transitions),
    test_case(chrome_reset_clears_overlays_and_state),
    test_case(chrome_side_dock_reserves_back_width),
    test_case(chrome_outside_right_click_dismisses_menu),
    test_case(chrome_modal_popup_overlay_and_reset),
    test_case(chrome_color_popover_modal_and_tool_elem),
    test_fuzz_case(chrome_fuzz),
};
