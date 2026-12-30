/* workspace.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// tool metadata & workspace state
// -----------------------------------------------------------------------------

static const struct chrome_tool_ui_info chrome_workspace_tools[session_tool_len] = {
    [session_tool_select] = {
        icon_select,  chrome_cmd_tool_select, chrome_scope_editor_select, "tool_select", "Select",
    },
    [session_tool_area] = {
        icon_polygon, chrome_cmd_tool_area,   chrome_scope_editor_area,   "tool_area",   "Area",
    },
    [session_tool_brush] = {
        icon_paint,   chrome_cmd_tool_brush,  chrome_scope_editor_brush,  "tool_brush",  "Brush",
    },
    [session_tool_path] = {
        icon_curve,   chrome_cmd_tool_path,   chrome_scope_editor_path,   "tool_path",   "Path",
    },
    [session_tool_wall] = {
        icon_wall,    chrome_cmd_tool_wall,   chrome_scope_editor_wall,   "tool_wall",   "Wall",
    },
    [session_tool_portal] = {
        icon_door,    chrome_cmd_tool_portal, chrome_scope_editor_portal, "tool_portal", "Portal",
    },
    [session_tool_object] = {
        icon_stamp,   chrome_cmd_tool_object, chrome_scope_editor_object, "tool_object", "Object",
    },
    [session_tool_text] = {
        icon_text,    chrome_cmd_tool_text,   chrome_scope_editor_text,   "tool_text",   "Text",
    },
    [session_tool_light] = {
        icon_light,   chrome_cmd_tool_light,  chrome_scope_editor_light,  "tool_light",  "Light",
    },
};

static struct
{
    enum chrome_assets_pin assets_pin;
    bool restore_tool_drawer;
    bool picking;
    bool curve_edit;
    bool group_edit;
    bool text_edit;
    struct { bool pick, bool_mode, inspect, brush; } area;
    struct
    {
        struct strbuf cache;
        bool init;
    } title;
    struct
    {
        const struct map *map;
        size_t budget;
        uint32_t max_px;
        uint8_t over_frames;
        bool warned;
    } vram_notice;
    strbuf_arr recent;
} chrome_ws = {0};

const struct chrome_tool_ui_info *chrome_tool_ui_info(enum session_tool tool)
{
    assert(tool < session_tool_len);
    return &chrome_workspace_tools[tool];
}


// -----------------------------------------------------------------------------
// internal sync helpers
// -----------------------------------------------------------------------------

static void chrome_workspace_sync_scopes(void)
{
    if (chrome_slot(chrome_slot_back) != chrome_view_editor || !ui_scope_is_active(chrome_scope_editor))
        return;

    ui_scope_set_mode(session_ruler()
            ? chrome_scope_editor_ruler
            : chrome_workspace_tools[session_tool()].scope);
    if (!session_ruler() && (chrome_ws.area.bool_mode || chrome_ws.area.inspect) &&
        !chrome_ws.area.pick && !session_pick_active())
    {
        ui_scope_push(chrome_scope_editor_area);
    }
    if (!session_ruler() && chrome_ws.area.brush &&
        (session_tool() == session_tool_area || chrome_ws.area.bool_mode) &&
        !chrome_ws.area.pick && !session_pick_active())
    {
        ui_scope_push(chrome_scope_editor_area_brush);
    }
    if (!session_ruler() && chrome_ws.group_edit && !chrome_ws.area.pick &&
        !chrome_ws.area.bool_mode && !session_pick_active())
    {
        ui_scope_push(chrome_scope_editor_group_edit);
    }
    if (!session_ruler() && chrome_ws.text_edit && !chrome_ws.area.pick &&
        !chrome_ws.area.bool_mode && !session_pick_active())
    {
        ui_scope_push(chrome_scope_editor_text_edit);
    }
    if (!session_ruler() && chrome_ws.curve_edit && !chrome_ws.area.pick &&
        !chrome_ws.area.bool_mode && !session_pick_active())
    {
        ui_scope_push(chrome_scope_editor_curve_edit);
    }
    if (!session_ruler() && chrome_ws.area.pick)
        ui_scope_push(chrome_scope_editor_area_pick);
    if (session_pick_active()) ui_scope_push(chrome_scope_editor_pick);
}

static void chrome_workspace_sync_palette(void)
{
    const struct map *m = session_map();
    if (!m) return;
    ui_color_set_palette(
            ui_color_palette_generic, m->palette.colors.v, m->palette.colors.len);
}

static void chrome_workspace_sync_title(void)
{
    const struct map *m = session_map();
    if (!m) return;

    const struct map_level *lvl = map_active_level_c(m);
    struct str map_name = strbuf_str(&m->name);
    struct str lvl_name = lvl ? strbuf_str(&lvl->name) : str_lit("Level 1");
    const char *dirty_mark = session_dirty() ? " *" : "";

    locus_cleanup(strbuf_free) struct strbuf next = {0};
    strbuf_setf(&next, "%.*s%s \xe2\x80\x94 %.*s \xe2\x80\x94 Locus",
            str_fmt(map_name), dirty_mark, str_fmt(lvl_name));

    if (!chrome_ws.title.init || !str_eq(strbuf_str(&next), strbuf_str(&chrome_ws.title.cache))) {
        strbuf_set(&chrome_ws.title.cache, strbuf_str(&next));
        chrome_ws.title.init = true;
        engine_set_title(strbuf_cstr(&chrome_ws.title.cache));
    }
}

static bool chrome_workspace_tool_auto_opens_assets(enum session_tool tool)
{
    const struct session_tool_info *meta = session_tool_info(tool);
    return meta->assets_kind != asset_kind_nil && meta->auto_open_assets;
}

static void chrome_workspace_sync_assets(void)
{
    if (session_pick_active()) {
        if (chrome_slot(chrome_slot_right) != chrome_view_assets && chrome_view_exists(chrome_view_assets))
            chrome_show_slot(chrome_view_assets, chrome_slot_right);
        else if (chrome_view_exists(chrome_view_assets))
            chrome_sync_view(chrome_view_assets);
        return;
    }

    enum session_tool tool = session_tool();
    const struct session_tool_info *meta = session_tool_info(tool);
    bool backed = session_tool_is_asset_backed(tool);
    bool auto_open = chrome_workspace_tool_auto_opens_assets(tool);
    bool want_open = auto_open
        ? (chrome_ws.assets_pin != chrome_assets_pin_closed)
        : (chrome_ws.assets_pin == chrome_assets_pin_open);

    if (chrome_view_exists(chrome_view_assets)) {
        if (backed) session_set_assets_ctx(meta->assets_ctx, meta->assets_kind);
        else if (want_open) session_set_assets_ctx(session_assets_ctx_nil, asset_kind_nil);
    }

    bool is_open = (chrome_slot(chrome_slot_right) == chrome_view_assets);
    if (want_open && !is_open && chrome_view_exists(chrome_view_assets))
        chrome_show_slot(chrome_view_assets, chrome_slot_right);
    else if (!want_open && is_open)
        chrome_hide(chrome_view_assets);
    else if (want_open && is_open && chrome_view_exists(chrome_view_assets))
        chrome_sync_view(chrome_view_assets);
}


// -----------------------------------------------------------------------------
// lifecycle & frame dispatch
// -----------------------------------------------------------------------------

void chrome_workspace_init(void)
{
    chrome_ws = (typeof(chrome_ws)) { .assets_pin = chrome_assets_pin_auto };
}

void chrome_workspace_reset(void)
{
    chrome_ws.assets_pin = chrome_assets_pin_auto;
    chrome_ws.restore_tool_drawer = false;
    chrome_ws.picking = false;
    chrome_ws.curve_edit = false;
    chrome_ws.group_edit = false;
    chrome_ws.text_edit = false;
    chrome_ws.vram_notice = (typeof(chrome_ws.vram_notice)) {0};
    session_pick_cancel();
    chrome_workspace_clear_area_modes();
    chrome_file_ops_reset();
    chrome_autosave_reset_ui();
    chrome_workspace_sync_title();
    chrome_workspace_sync_palette();
}

void chrome_workspace_close(void)
{
    chrome_file_ops_close();
    chrome_autosave_close();
    strbuf_arr_free(&chrome_ws.recent);
    strbuf_free(&chrome_ws.title.cache);
    chrome_ws = (typeof(chrome_ws)) {0};
}

void chrome_workspace_startup(struct str cli_map_path)
{
    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg cfg = {0};
    if (chrome_is_user_cfg()) {
        (void) chrome_session_cfg_load(&cfg, str_nil());
        strbuf_arr_copy(&chrome_ws.recent, &cfg.recent);
    }

    if (!str_empty(cli_map_path)) {
        chrome_session_cfg_apply(&cfg, false);
        (void) chrome_file_open_path_ex(cli_map_path, false, true);
    }
    else {
        chrome_session_cfg_apply(&cfg, chrome_is_user_cfg());
    }

    chrome_autosave_sync_baseline();
    if (chrome_autosave_has_recovery() && !engine_is_headless())
        chrome_autosave_prompt_recovery();
}

void chrome_workspace_shutdown(void)
{
    chrome_file_persist_session_cfg();
    if (!chrome_as.awaiting && !chrome_as.recover_failed)
        chrome_autosave_clear();
}

const strbuf_arr *chrome_recent_files(void)
{
    return &chrome_ws.recent;
}

void chrome_recent_push(struct str path)
{
    chrome_recent_list_push(&chrome_ws.recent, path);
}

void chrome_recent_clear(void)
{
    strbuf_arr_clear(&chrome_ws.recent);
    chrome_file_persist_session_cfg();
}

void chrome_workspace_poll_background(void)
{
    chrome_file_ops_poll();
    chrome_autosave_poll();
    chrome_autosave_tick();
}

void chrome_workspace_check_vram_notice(void)
{
    struct assets_db *db = session_assets_db();
    if (!db) return;

    struct assets_gpu_stats st = assets_db_gpu_stats(db);
    const struct map *m = session_map();
    if (chrome_ws.vram_notice.map != m ||
        chrome_ws.vram_notice.budget != st.canvas.budget ||
        chrome_ws.vram_notice.max_px != st.canvas_max_px)
    {
        chrome_ws.vram_notice = (typeof(chrome_ws.vram_notice)) {
            .map = m,
            .budget = st.canvas.budget,
            .max_px = st.canvas_max_px,
        };
    }

    if (!st.over_budget) {
        chrome_ws.vram_notice.over_frames = 0;
        return;
    }

    if (chrome_ws.vram_notice.over_frames < 2U)
        chrome_ws.vram_notice.over_frames++;

    if (chrome_ws.vram_notice.over_frames >= 2U && !chrome_ws.vram_notice.warned) {
        chrome_ws.vram_notice.warned = true;
        size_t used_mb = (st.canvas.working_set + (1ULL << 20) - 1ULL) >> 20;
        size_t budget_mb = st.canvas.budget >> 20;
        chrome_log(st_warn,
                "Visible textures (%zu MiB) exceed %zu MiB cache budget \xe2\x80\x94 "
                "adjust Texture Cache or Lighting Quality in Preferences",
                used_mb, budget_mb);
    }
}

void chrome_workspace_event(void)
{
    if (ui_cmd_poll(chrome_cmd_file_new))       chrome_file_request_new();
    if (ui_cmd_poll(chrome_cmd_file_open))      chrome_file_request_open();
    if (ui_cmd_poll(chrome_cmd_file_save))      (void) chrome_file_save_interactive(false);
    if (ui_cmd_poll(chrome_cmd_file_save_as))   (void) chrome_file_save_interactive(true);
    if (ui_cmd_poll(chrome_cmd_file_export) && chrome_view_exists(chrome_view_export))
        chrome_show(chrome_view_export);
    if (ui_cmd_poll(chrome_cmd_app_prefs))      chrome_show(chrome_view_prefs);
    if (ui_cmd_poll(chrome_cmd_app_quit))       chrome_file_request_quit();
    if (ui_cmd_poll(chrome_cmd_view_showcase))  chrome_toggle(chrome_view_showcase);
    if (ui_cmd_poll(chrome_cmd_view_assets))    chrome_workspace_toggle_assets();
    if (ui_cmd_poll(chrome_cmd_view_light)) {
        chrome_show(chrome_slot(chrome_slot_back) == chrome_view_light ? chrome_view_editor : chrome_view_light);
    }
    if (ui_cmd_poll(chrome_cmd_view_perf_hud))        chrome_toggle(chrome_view_perf_hud);
    if (ui_cmd_poll(chrome_cmd_view_perf_hud_pause))  chrome_perf_hud_toggle_pause();
    if (ui_cmd_poll(chrome_cmd_view_perf_hud_record)) chrome_perf_hud_toggle_record();
    if (ui_cmd_poll(chrome_cmd_help_shortcuts)) chrome_show(chrome_view_shortcuts);
}


// -----------------------------------------------------------------------------
// tool, drawer & pick orchestration
// -----------------------------------------------------------------------------

void chrome_workspace_set_tool(enum session_tool tool, bool from_rail_click)
{
    assert(tool < session_tool_len);

    enum session_tool prev = session_tool();
    if (prev != tool) {
        chrome_ws.area.pick = false;
        chrome_ws.group_edit = false;
        chrome_ws.text_edit = false;
    }
    session_set_tool(tool);

    if (from_rail_click && chrome_view_exists(chrome_view_tool)) {
        if (prev == tool) {
            if (chrome_slot(chrome_slot_left) == chrome_view_tool) chrome_hide(chrome_view_tool);
            else chrome_show_slot(chrome_view_tool, chrome_slot_left);
            chrome_ws.restore_tool_drawer = false;
            ui_focus_reset();
            chrome_workspace_sync_scopes();
            return;
        }

        chrome_show_slot(chrome_view_tool, chrome_slot_left);
        chrome_ws.restore_tool_drawer = false;
    }

    chrome_workspace_sync_scopes();
    chrome_workspace_sync_assets();
    ui_focus_reset();
}

void chrome_workspace_set_curve_edit(bool active)
{
    if (chrome_ws.curve_edit == active) return;
    chrome_ws.curve_edit = active;
    chrome_workspace_sync_scopes();
    engine_redraw();
}

bool chrome_workspace_group_edit(void)
{
    return chrome_ws.group_edit;
}

void chrome_workspace_set_group_edit(bool active)
{
    if (chrome_ws.group_edit == active) return;
    chrome_ws.group_edit = active;
    chrome_workspace_sync_scopes();
    engine_redraw();
}

bool chrome_workspace_text_edit(void)
{
    return chrome_ws.text_edit;
}

void chrome_workspace_set_text_edit(bool active)
{
    if (chrome_ws.text_edit == active) return;
    chrome_ws.text_edit = active;
    chrome_workspace_sync_scopes();
    engine_redraw();
}

bool chrome_workspace_area_pick(void)
{
    return chrome_ws.area.pick;
}

void chrome_workspace_set_area_pick(bool active)
{
    if (active) session_pick_cancel();
    if (chrome_ws.area.pick == active && (!active || !chrome_ws.area.bool_mode)) return;
    chrome_ws.area.pick = active;
    if (active) chrome_ws.area.bool_mode = false;
    chrome_workspace_sync_scopes();
    engine_redraw();
}

bool chrome_workspace_area_bool(void)
{
    return chrome_ws.area.bool_mode;
}

void chrome_workspace_set_area_bool(bool active)
{
    if (active) session_pick_cancel();
    if (chrome_ws.area.bool_mode == active && (!active || !chrome_ws.area.pick)) return;
    chrome_ws.area.bool_mode = active;
    if (active) chrome_ws.area.pick = false;
    chrome_workspace_sync_scopes();
    engine_redraw();
}

bool chrome_workspace_area_inspect(void)
{
    return chrome_ws.area.inspect;
}

void chrome_workspace_set_area_inspect(bool active)
{
    if (chrome_ws.area.inspect == active) return;
    chrome_ws.area.inspect = active;
    chrome_workspace_sync_scopes();
}

bool chrome_workspace_area_brush(void)
{
    return chrome_ws.area.brush;
}

void chrome_workspace_set_area_brush(bool active)
{
    if (chrome_ws.area.brush == active) return;
    chrome_ws.area.brush = active;
    chrome_workspace_sync_scopes();
    engine_redraw();
}

void chrome_workspace_clear_area_modes(void)
{
    bool had_visual = chrome_ws.area.pick || chrome_ws.area.bool_mode || chrome_ws.area.brush;
    chrome_ws.area.pick = false;
    chrome_ws.area.bool_mode = false;
    chrome_ws.area.inspect = false;
    chrome_ws.area.brush = false;
    chrome_workspace_sync_scopes();
    if (had_visual) engine_redraw();
}

void chrome_workspace_toggle_left(enum chrome_view drawer_view)
{
    if (!chrome_view_exists(drawer_view)) return;

    enum chrome_view cur = chrome_slot(chrome_slot_left);
    if (cur == drawer_view) {
        if (chrome_ws.restore_tool_drawer && chrome_view_exists(chrome_view_tool))
            chrome_show_slot(chrome_view_tool, chrome_slot_left);
        else
            chrome_hide(drawer_view);
        chrome_ws.restore_tool_drawer = false;
    }
    else {
        bool is_drawer = (cur == chrome_view_map || cur == chrome_view_scene || cur == chrome_view_history);
        bool next_restore = is_drawer ? chrome_ws.restore_tool_drawer : (cur == chrome_view_tool);
        chrome_show_slot(drawer_view, chrome_slot_left);
        chrome_ws.restore_tool_drawer = next_restore;
    }

    ui_focus_reset();
}

void chrome_workspace_toggle_assets(void)
{
    bool is_open = (chrome_slot(chrome_slot_right) == chrome_view_assets);
    bool auto_open = chrome_workspace_tool_auto_opens_assets(session_tool());
    if (session_pick_active()) {
        session_pick_cancel();
        chrome_workspace_sync_scopes();
    }

    if (is_open) {
        chrome_ws.assets_pin = auto_open ? chrome_assets_pin_closed : chrome_assets_pin_auto;
        chrome_hide(chrome_view_assets);
    }
    else {
        chrome_ws.assets_pin = auto_open ? chrome_assets_pin_auto : chrome_assets_pin_open;
        chrome_workspace_sync_assets();
    }
    ui_focus_reset();
}

enum chrome_assets_pin chrome_workspace_assets_pin(void)
{
    return chrome_ws.assets_pin;
}

static bool chrome_workspace_prepare_pick(void)
{
    if (chrome_slot(chrome_slot_back) != chrome_view_editor && chrome_view_exists(chrome_view_editor))
        chrome_show(chrome_view_editor);
    return chrome_ws.picking;
}

void chrome_workspace_begin_level_bg_pick(map_id level_id)
{
    bool was_picking = chrome_workspace_prepare_pick();
    if (session_pick_begin_level_bg(level_id) && was_picking)
        chrome_workspace_sync_assets();
}

void chrome_workspace_begin_entity_pick(
        const map_id *ids, size_t len, enum asset_kind kind)
{
    bool was_picking = chrome_workspace_prepare_pick();
    if (session_pick_begin_entities(ids, len, kind) && was_picking)
        chrome_workspace_sync_assets();
}

bool chrome_workspace_begin_area_op_pick(map_id op_id, enum asset_kind kind)
{
    bool was_picking = chrome_workspace_prepare_pick();
    if (!session_pick_begin_area_op(op_id, kind)) return false;
    chrome_workspace_set_area_pick(false);
    chrome_workspace_set_area_bool(false);
    if (was_picking) chrome_workspace_sync_assets();
    return true;
}

bool chrome_workspace_begin_scatter_palette_pick(map_id op_id)
{
    bool was_picking = chrome_workspace_prepare_pick();
    if (!session_pick_begin_scatter_palette(op_id)) return false;
    chrome_workspace_set_area_pick(false);
    chrome_workspace_set_area_bool(false);
    if (was_picking) chrome_workspace_sync_assets();
    return true;
}

bool chrome_workspace_begin_stamp_set_pick(void)
{
    bool was_picking = chrome_workspace_prepare_pick();
    if (!session_pick_begin_stamp_set()) return false;
    if (was_picking) chrome_workspace_sync_assets();
    return true;
}


// -----------------------------------------------------------------------------
// synchronous slot & session change handlers
// -----------------------------------------------------------------------------

void chrome_workspace_on_slot_change(
        enum chrome_slot slot, enum chrome_view old_view, enum chrome_view new_view)
{
    if (slot == chrome_slot_right && old_view == chrome_view_assets && new_view != chrome_view_assets) {
        chrome_ws.assets_pin = chrome_workspace_tool_auto_opens_assets(session_tool())
            ? chrome_assets_pin_closed
            : chrome_assets_pin_auto;
        chrome_ws.picking = false;
        session_pick_cancel();
        chrome_workspace_sync_scopes();
        return;
    }

    if (slot == chrome_slot_left) {
        if (new_view == chrome_view_nil || new_view == chrome_view_tool) {
            chrome_ws.restore_tool_drawer = false;
        }
        else if (old_view != chrome_view_nil && old_view != chrome_view_tool &&
                 old_view != chrome_view_map && old_view != chrome_view_scene &&
                 old_view != chrome_view_history)
        {
            chrome_ws.restore_tool_drawer = false;
        }
        return;
    }

    if (slot == chrome_slot_back) {
        if (old_view == chrome_view_editor) {
            chrome_ws.curve_edit = false;
            chrome_ws.group_edit = false;
            chrome_ws.text_edit = false;
            session_pick_cancel();
            chrome_workspace_clear_area_modes();
        }
        else {
            chrome_workspace_sync_scopes();
        }
        if (new_view == chrome_view_editor) {
            chrome_workspace_sync_title();
            chrome_workspace_sync_palette();
            if (old_view != chrome_view_nil) chrome_workspace_sync_assets();
        }
    }
}

void chrome_workspace_on_session_change(uint32_t topics)
{
    if ((topics & session_topic_presets) && session_autosave_sec() == 0 && !chrome_as.awaiting)
        chrome_autosave_clear();

    if ((topics & (session_topic_history | session_topic_map_meta)) && session_dirty())
        chrome_file.quit_confirmed = false;

    constexpr uint32_t title_mask = session_topic_map_meta
        | session_topic_levels
        | session_topic_history;
    if (topics & title_mask) {
        chrome_workspace_sync_title();
        chrome_workspace_sync_palette();
    }

    if (topics & (session_topic_tool | session_topic_levels |
                  session_topic_pick | session_topic_viewport))
    {
        if (topics & (session_topic_tool | session_topic_levels)) {
            chrome_ws.curve_edit = false;
            chrome_ws.group_edit = false;
            chrome_ws.text_edit = false;
            chrome_workspace_clear_area_modes();
        }
        bool now_picking = session_pick_active();
        bool pick_changed = (now_picking != chrome_ws.picking);
        chrome_ws.picking = now_picking;
        chrome_workspace_sync_scopes();
        if ((topics & session_topic_tool) ||
            ((topics & session_topic_pick) && pick_changed))
        {
            chrome_workspace_sync_assets();
        }
    }
}
