/* ux_workspace.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// tool metadata & workspace state
// -----------------------------------------------------------------------------

static const struct ux_tool_ui_info ux_workspace_tools[session_tool_len] = {
    [session_tool_select] = {
        icon_select,  ux_cmd_tool_select, ux_scope_editor_select,
        "tool_select", "Select", "Select Tool",
    },
    [session_tool_area] = {
        icon_polygon, ux_cmd_tool_area, ux_scope_editor_area,
        "tool_area", "Area", "Area Tool",
    },
    [session_tool_brush] = {
        icon_brush,   ux_cmd_tool_brush, ux_scope_editor_brush,
        "tool_brush", "Brush", "Brush Tool",
    },
    [session_tool_path] = {
        icon_curve,   ux_cmd_tool_path, ux_scope_editor_path,
        "tool_path", "Path", "Path Tool",
    },
    [session_tool_wall] = {
        icon_wall,    ux_cmd_tool_wall, ux_scope_editor_wall,
        "tool_wall", "Wall", "Wall Tool",
    },
    [session_tool_portal] = {
        icon_door,    ux_cmd_tool_portal, ux_scope_editor_portal,
        "tool_portal", "Portal", "Portal Tool",
    },
    [session_tool_object] = {
        icon_stamp,   ux_cmd_tool_object, ux_scope_editor_object,
        "tool_object", "Object", "Object Tool",
    },
    [session_tool_text] = {
        icon_text,    ux_cmd_tool_text, ux_scope_editor_text,
        "tool_text", "Text", "Text Tool",
    },
    [session_tool_light] = {
        icon_light,   ux_cmd_tool_light, ux_scope_editor_light,
        "tool_light", "Light", "Light Tool",
    },
};

static struct
{
    enum ux_assets_pin assets_pin;
    bool restore_tool_drawer;
    bool picking;
    struct strbuf title_cache;
    bool title_init;
} ux_ws = {0};

const struct ux_tool_ui_info *ux_tool_ui_info(enum session_tool tool)
{
    assert(tool < session_tool_len);
    return &ux_workspace_tools[tool];
}


// -----------------------------------------------------------------------------
// internal sync helpers
// -----------------------------------------------------------------------------

static void ux_workspace_sync_scopes(void)
{
    if (ux_slot(ux_slot_back) != ux_view_editor || !ui_scope_is_active(ux_scope_editor))
        return;

    ui_scope_set_mode(ux_workspace_tools[session_tool()].scope);
    if (session_ruler()) ui_scope_push(ux_scope_editor_ruler);
    if (session_picking_level_bg()) ui_scope_push(ux_scope_editor_pick);
}

static void ux_workspace_sync_title(void)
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

    if (!ux_ws.title_init || !str_eq(strbuf_str(&next), strbuf_str(&ux_ws.title_cache))) {
        strbuf_set(&ux_ws.title_cache, strbuf_str(&next));
        ux_ws.title_init = true;
        engine_set_title(strbuf_cstr(&ux_ws.title_cache));
    }
}

static void ux_workspace_sync_assets(void)
{
    if (session_picking_level_bg()) {
        if (ux_slot(ux_slot_right) != ux_view_assets && ux_view_exists(ux_view_assets))
            ux_show_slot(ux_view_assets, ux_slot_right);
        return;
    }

    enum session_tool tool = session_tool();
    const struct session_tool_info *meta = session_tool_info(tool);
    bool backed = session_tool_is_asset_backed(tool);
    bool want_open = backed
        ? (ux_ws.assets_pin != ux_assets_pin_closed)
        : (ux_ws.assets_pin == ux_assets_pin_open);

    if (ux_view_exists(ux_view_assets)) {
        if (backed) ux_assets_set_context(meta->assets_ctx, meta->assets_kind);
        else if (want_open) ux_assets_set_context(str_nil(), asset_kind_nil);
    }

    bool is_open = (ux_slot(ux_slot_right) == ux_view_assets);
    if (want_open && !is_open && ux_view_exists(ux_view_assets))
        ux_show_slot(ux_view_assets, ux_slot_right);
    else if (!want_open && is_open)
        ux_hide(ux_view_assets);
}

static void ux_workspace_end_pick_ui(void)
{
    if (ux_view_exists(ux_view_assets) && ux_assets_is_picking())
        ux_assets_end_pick();
}


// -----------------------------------------------------------------------------
// lifecycle & frame dispatch
// -----------------------------------------------------------------------------

void ux_workspace_init(void)
{
    ux_ws = (typeof(ux_ws)) { .assets_pin = ux_assets_pin_auto };
}

void ux_workspace_reset(void)
{
    ux_ws.assets_pin = ux_assets_pin_auto;
    ux_ws.restore_tool_drawer = false;
    ux_ws.picking = false;
    if (session_picking_level_bg()) session_pick_cancel();
    ux_workspace_end_pick_ui();
    ux_workspace_sync_title();
}

void ux_workspace_close(void)
{
    strbuf_free(&ux_ws.title_cache);
    ux_ws = (typeof(ux_ws)) {0};
}

void ux_workspace_event(void)
{
    if (ui_cmd_poll(ux_cmd_file_new))       ux_show(ux_view_new_map);
    if (ui_cmd_poll(ux_cmd_app_prefs))      ux_show(ux_view_prefs);
    if (ui_cmd_poll(ux_cmd_app_quit))       engine_quit();
    if (ui_cmd_poll(ux_cmd_view_showcase))  ux_toggle(ux_view_showcase);
    if (ui_cmd_poll(ux_cmd_view_assets))    ux_workspace_toggle_assets();
    if (ui_cmd_poll(ux_cmd_view_light)) {
        ux_show(ux_slot(ux_slot_back) == ux_view_light ? ux_view_editor : ux_view_light);
    }
    if (ui_cmd_poll(ux_cmd_help_shortcuts)) ux_show(ux_view_shortcuts);
}


// -----------------------------------------------------------------------------
// tool, drawer & pick orchestration
// -----------------------------------------------------------------------------

void ux_workspace_set_tool(enum session_tool tool, bool from_rail_click)
{
    assert(tool < session_tool_len);

    enum session_tool prev = session_tool();
    session_set_tool(tool);

    if (from_rail_click) {
        if (prev == tool) {
            if (ux_slot(ux_slot_left) == ux_view_tool) ux_hide(ux_view_tool);
            else ux_show_slot(ux_view_tool, ux_slot_left);
            ux_ws.restore_tool_drawer = false;
            ui_focus_reset();
            ux_workspace_sync_scopes();
            return;
        }

        ux_show_slot(ux_view_tool, ux_slot_left);
        ux_ws.restore_tool_drawer = false;
    }

    ux_workspace_sync_scopes();
    ux_workspace_sync_assets();
    ui_focus_reset();
}

void ux_workspace_toggle_left(enum ux_view drawer_view)
{
    if (!ux_view_exists(drawer_view)) return;

    enum ux_view cur = ux_slot(ux_slot_left);
    if (cur == drawer_view) {
        if (ux_ws.restore_tool_drawer && ux_view_exists(ux_view_tool))
            ux_show_slot(ux_view_tool, ux_slot_left);
        else
            ux_hide(drawer_view);
        ux_ws.restore_tool_drawer = false;
    }
    else {
        bool is_drawer = (cur == ux_view_map || cur == ux_view_scene || cur == ux_view_history);
        bool next_restore = is_drawer ? ux_ws.restore_tool_drawer : (cur == ux_view_tool);
        ux_show_slot(drawer_view, ux_slot_left);
        ux_ws.restore_tool_drawer = next_restore;
    }

    ui_focus_reset();
}

void ux_workspace_toggle_assets(void)
{
    if (ux_slot(ux_slot_back) != ux_view_editor) {
        ux_toggle(ux_view_assets);
        return;
    }

    bool is_open = (ux_slot(ux_slot_right) == ux_view_assets);
    bool backed = session_tool_is_asset_backed(session_tool());
    if (session_picking_level_bg()) {
        session_pick_cancel();
        ux_workspace_end_pick_ui();
        ux_workspace_sync_scopes();
    }

    if (is_open) {
        ux_ws.assets_pin = backed ? ux_assets_pin_closed : ux_assets_pin_auto;
        ux_hide(ux_view_assets);
    }
    else {
        ux_ws.assets_pin = backed ? ux_assets_pin_auto : ux_assets_pin_open;
        ux_workspace_sync_assets();
    }
    ui_focus_reset();
}

enum ux_assets_pin ux_workspace_assets_pin(void)
{
    return ux_ws.assets_pin;
}

void ux_workspace_begin_level_bg_pick(map_id level_id)
{
    if (!session_pick_begin_level_bg(level_id)) return;

    struct session_pick_preview prev = {0};
    (void) session_pick_level_bg_preview(level_id, &prev);

    if (ux_slot(ux_slot_right) != ux_view_assets && ux_view_exists(ux_view_assets))
        ux_show_slot(ux_view_assets, ux_slot_right);
    if (ux_view_exists(ux_view_assets)) {
        ux_assets_begin_pick((struct ux_assets_pick_opts) {
            .context = str_lit("level_bg"),
            .default_kind = asset_kind_floor,
            .target_label = session_pick_target_label(),
            .initial_asset = prev.asset_id,
        });
        ux_assets_set_pick_can_apply(session_pick_can_apply());
    }
    ux_workspace_sync_scopes();
}

void ux_workspace_apply_level_bg_pick(void)
{
    if (!session_pick_apply()) return;
    ux_workspace_end_pick_ui();
    ux_workspace_sync_scopes();
    ux_workspace_sync_assets();
}

void ux_workspace_cancel_level_bg_pick(void)
{
    if (!session_picking_level_bg()) return;
    session_pick_cancel();
    ux_workspace_end_pick_ui();
    ux_workspace_sync_scopes();
    ux_workspace_sync_assets();
}


// -----------------------------------------------------------------------------
// synchronous slot & session change handlers
// -----------------------------------------------------------------------------

void ux_workspace_on_slot_change(
        enum ux_slot slot, enum ux_view old_view, enum ux_view new_view)
{
    if (slot == ux_slot_right && old_view == ux_view_assets && new_view != ux_view_assets) {
        ux_ws.assets_pin = session_tool_is_asset_backed(session_tool())
            ? ux_assets_pin_closed
            : ux_assets_pin_auto;
        ux_ws.picking = false;
        if (session_picking_level_bg()) {
            session_pick_cancel();
            ux_workspace_end_pick_ui();
        }
        ux_workspace_sync_scopes();
        return;
    }

    if (slot == ux_slot_left) {
        if (new_view == ux_view_nil || new_view == ux_view_tool) {
            ux_ws.restore_tool_drawer = false;
        }
        else if (old_view != ux_view_nil && old_view != ux_view_tool &&
                 old_view != ux_view_map && old_view != ux_view_scene &&
                 old_view != ux_view_history)
        {
            ux_ws.restore_tool_drawer = false;
        }
        return;
    }

    if (slot == ux_slot_back) {
        if (old_view == ux_view_editor && session_picking_level_bg()) {
            session_pick_cancel();
            ux_workspace_end_pick_ui();
        }
        ux_workspace_sync_scopes();
        if (new_view == ux_view_editor) ux_workspace_sync_title();
    }
}

void ux_workspace_on_session_change(uint32_t topics)
{
    constexpr uint32_t title_mask = session_topic_map_meta
        | session_topic_levels
        | session_topic_history;
    if (topics & title_mask)
        ux_workspace_sync_title();

    if (topics & (session_topic_tool | session_topic_pick | session_topic_viewport)) {
        bool now_picking = session_picking_level_bg();
        bool pick_changed = (now_picking != ux_ws.picking);
        ux_ws.picking = now_picking;
        if ((topics & session_topic_pick) && !now_picking)
            ux_workspace_end_pick_ui();
        ux_workspace_sync_scopes();
        if ((topics & session_topic_tool) ||
            ((topics & session_topic_pick) && pick_changed))
        {
            ux_workspace_sync_assets();
        }
    }
}
