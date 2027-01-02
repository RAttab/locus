/* tool_panel.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tool subtree prefixes
// -----------------------------------------------------------------------------


static const struct str editor_tool_prefixes[session_tool_len] = {
    [session_tool_select] = str_lit("select."),
    [session_tool_area]   = str_lit("area."),
    [session_tool_brush]  = str_lit("brush."),
    [session_tool_path]   = str_lit("path."),
    [session_tool_wall]   = str_lit("wall."),
    [session_tool_portal] = str_lit("portal."),
    [session_tool_object] = str_lit("object."),
    [session_tool_text]   = str_lit("text."),
    [session_tool_light]  = str_lit("light."),
};

struct editor_tool_panel
{
    struct editor *ed;
    struct ui_panel *panel;
    struct
    {
        ui_node node;
        struct ui_dropdown dd;
    } layer;
    struct
    {
        ui_node node;
        struct ui_scroll ui;
    } scroll;
    enum session_tool last_active;
    enum session_tool last_inspect_sub;
};


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static bool editor_tool_has_layer_bar(enum session_tool tool)
{
    return tool == session_tool_brush || tool == session_tool_path ||
           tool == session_tool_wall  || tool == session_tool_portal ||
           tool == session_tool_object || tool == session_tool_text;
}

static map_id editor_tool_panel_curve_entity(
        enum session_tool active, const struct map *m)
{
    if (active != session_tool_path && active != session_tool_wall)
        return map_id_nil;
    map_id eid = editor_curve_edit_entity();
    if (!m || !eid || map_entity_level_id(m, eid) != m->active_level)
        return map_id_nil;
    enum map_kind k = map_id_kind(eid);
    if ((active == session_tool_path && k != map_kind_path) ||
        (active == session_tool_wall && k != map_kind_wall))
        return map_id_nil;
    return eid;
}

constexpr uint32_t editor_tool_layer_topics =
    session_topic_tool | session_topic_levels | session_topic_layers |
    session_topic_entities | session_topic_selection;

static void editor_tool_panel_sync_layer(
        struct editor_tool_panel *tl, enum session_tool active,
        uint32_t dirty, bool tool_changed)
{
    if (!tool_changed && dirty && !(dirty & editor_tool_layer_topics)) return;

    bool show = editor_tool_has_layer_bar(active);
    ui_node_visible(&tl->panel->layout, tl->layer.node, show);
    if (!show) return;

    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    editor_populate_layer_dropdown(&tl->layer.dd, lvl, false, true);

    map_id sel_lyr = lvl ? lvl->active_layer : map_id_nil;
    map_id eid = editor_tool_panel_curve_entity(active, m);
    if (eid != map_id_nil) sel_lyr = map_entity_layer_id(m, eid);
    (void) ui_dropdown_select(&tl->layer.dd, sel_lyr);
}

static enum session_tool editor_tool_panel_sub(const struct editor_tool_panel *tl)
{
    if (session_tool() != session_tool_select) return session_tool_select;
    const struct editor_tool_slot *sel = &tl->ed->tools[session_tool_select];
    if (!sel->ops || !sel->ops->inspect_tool) return session_tool_select;
    enum session_tool sub = sel->ops->inspect_tool(sel->state);
    return (sub > session_tool_select && sub < session_tool_len) ? sub : session_tool_select;
}

static void editor_tool_panel_clear_inspect(struct editor_tool_panel *tl)
{
    enum session_tool prev = tl->last_inspect_sub;
    if (prev <= session_tool_select || prev >= session_tool_len) return;
    if (prev == session_tool_area)
        chrome_workspace_clear_area_modes();
    struct editor_tool_slot *slot = &tl->ed->tools[prev];
    if (slot->ops && slot->ops->set_inspect)
        slot->ops->set_inspect(slot->state, nullptr, 0);
    tl->last_inspect_sub = session_tool_select;
}

static struct rect editor_tool_panel_lookup_prefixed(
        const struct ui_layout_tree *tree, enum session_tool tool, struct str elem)
{
    char buf[128] = {0};
    struct str pfx = editor_tool_prefixes[tool];
    if (elem.len > sizeof(buf) - pfx.len) return rect_nil();
    memcpy(buf, pfx.str, pfx.len);
    memcpy(buf + pfx.len, elem.str, elem.len);
    return ui_layout_elem_rect(tree, make_str(buf, pfx.len + elem.len));
}

static void editor_tool_panel_sync_slot(
        struct editor_tool_slot *slot, uint32_t dirty, bool force_all)
{
    if (!slot->ops || !slot->ops->sync) return;
    uint32_t pass = force_all
        ? (dirty | slot->ops->topics | chrome_topic_cmds)
        : (dirty & (slot->ops->topics | chrome_topic_cmds));
    if (pass) slot->ops->sync(slot->state, pass);
}


// -----------------------------------------------------------------------------
// sync & callbacks
// -----------------------------------------------------------------------------

static struct ui_layout_tree *editor_tool_slot_layout(const struct editor_tool_slot *slot)
{
    return (slot->ops && slot->ops->layout && slot->state)
        ? slot->ops->layout(slot->state)
        : nullptr;
}

static void editor_tool_panel_sync(void *state, uint32_t dirty);

static void editor_tool_panel_mount_slot(struct editor *ed, enum session_tool tool)
{
    assert(tool < session_tool_len);
    if (!ed->tool.panel || ed->tool.nodes[tool] == ui_node_nil) return;

    struct ui_layout_tree *sub = editor_tool_slot_layout(&ed->tools[tool]);
    ui_layout_set_sublayout(&ed->tool.panel->layout, ed->tool.nodes[tool], sub);
    if (chrome_view_exists(chrome_view_tool)) {
        struct editor_tool_panel *tl = chrome_state(chrome_view_tool);
        if (tl) {
            if (tl->last_inspect_sub == tool) tl->last_inspect_sub = session_tool_select;
            editor_tool_panel_sync(tl, 0);
        }
    }
    ui_layout_tree_dirty(&ed->tool.panel->layout);
}

static void editor_tool_panel_sync_select(
        struct editor_tool_panel *tl, uint32_t dirty, bool tool_changed)
{
    struct editor *ed = tl->ed;
    struct editor_tool_slot *sel = &ed->tools[session_tool_select];
    if (dirty || tool_changed)
        editor_tool_panel_sync_slot(sel, dirty, tool_changed || (dirty & session_topic_tool));

    enum session_tool sub = editor_tool_panel_sub(tl);
    bool sub_changed = (sub != tl->last_inspect_sub);
    if (sub_changed) {
        editor_tool_panel_clear_inspect(tl);
        ui_color_close_for_panel(tl->panel);
        ui_scroll_to(&tl->scroll.ui, 0, 0);
        tl->last_inspect_sub = sub;
    }

    ui_node_visible(&tl->panel->layout, ed->tool.nodes[session_tool_select], true);
    if (sub == session_tool_select) {
        ui_node_set_h(&tl->panel->layout, ed->tool.nodes[session_tool_select], ui_grow(1));
        ui_node_visible(&tl->panel->layout, tl->scroll.node, false);
        for (size_t i = session_tool_area; i < session_tool_len; ++i)
            ui_node_visible(&tl->panel->layout, ed->tool.nodes[i], false);
        ui_layout_tree_dirty(&tl->panel->layout);
        return;
    }

    ui_node_set_h(&tl->panel->layout, ed->tool.nodes[session_tool_select], ui_fit());
    ui_node_visible(&tl->panel->layout, tl->scroll.node, sub != session_tool_light);
    for (size_t i = session_tool_area; i < session_tool_len; ++i)
        ui_node_visible(&tl->panel->layout, ed->tool.nodes[i], i == sub);
    ui_layout_tree_dirty(&tl->panel->layout);

    struct editor_tool_slot *sub_slot = &ed->tools[sub];
    if (sub_slot->ops && sub_slot->ops->set_inspect)
        sub_slot->ops->set_inspect(sub_slot->state, session_select_ids(), session_select_count());

    bool force = tool_changed || sub_changed ||
        (dirty & (session_topic_tool | session_topic_selection |
                  session_topic_entities | session_topic_pick));
    editor_tool_panel_sync_slot(sub_slot, dirty, force);
}

static void editor_tool_panel_sync(void *state, uint32_t dirty)
{
    struct editor_tool_panel *tl = state;
    if (dirty & session_topic_tool)
        editor_sync_active_tool(tl->ed);

    enum session_tool active = session_tool();
    bool tool_changed = (active != tl->last_active);
    if (tool_changed) {
        ui_color_close_for_panel(tl->panel);
        ui_scroll_to(&tl->scroll.ui, 0, 0);
        tl->last_active = active;
    }

    if (tool_changed || (dirty & (session_topic_tool | chrome_topic_cmds))) {
        const struct chrome_tool_ui_info *info = chrome_tool_ui_info(active);
        ui_panel_set_title(tl->panel, ui_str_c(info->title));
    }

    if (active == session_tool_select) {
        editor_tool_panel_sync_layer(tl, active, dirty, tool_changed);
        editor_tool_panel_sync_select(tl, dirty, tool_changed);
        return;
    }

    if (tl->last_inspect_sub != session_tool_select) {
        editor_tool_panel_clear_inspect(tl);
        ui_scroll_to(&tl->scroll.ui, 0, 0);
    }

    editor_tool_panel_sync_layer(tl, active, dirty, tool_changed);
    ui_node_visible(&tl->panel->layout, tl->ed->tool.nodes[session_tool_select], false);
    ui_node_visible(&tl->panel->layout, tl->scroll.node, active != session_tool_light);
    for (size_t i = session_tool_area; i < session_tool_len; ++i)
        ui_node_visible(&tl->panel->layout, tl->ed->tool.nodes[i], i == active);
    ui_layout_tree_dirty(&tl->panel->layout);

    struct editor_tool_slot *slot = &tl->ed->tools[active];
    if (slot->ops && slot->ops->set_inspect)
        slot->ops->set_inspect(slot->state, nullptr, 0);
    editor_tool_panel_sync_slot(slot, dirty, tool_changed || (dirty & session_topic_tool));
}

static void editor_tool_panel_event(void *state)
{
    struct editor_tool_panel *tl = state;
    enum session_tool active = session_tool();

    if (editor_tool_has_layer_bar(active) && ui_dropdown_event(&tl->layer.dd)) {
        const struct map *m = session_map();
        map_id lid = (map_id) ui_dropdown_selected(&tl->layer.dd);
        if (m && lid) {
            (void) session_set_active_layer(lid);
            map_id eid = editor_tool_panel_curve_entity(active, m);
            if (eid != map_id_nil &&
                editor_entity_unlocked(m, eid) &&
                editor_layer_unlocked_visible(m, lid, false))
            {
                (void) session_set_entities_layer(&eid, 1, lid);
            }
        }
    }

    struct editor_tool_slot *slot = &tl->ed->tools[active];
    if (slot->ops && slot->ops->panel.event)
        slot->ops->panel.event(slot->state);

    if (active != session_tool_select) return;

    enum session_tool sub = editor_tool_panel_sub(tl);
    if (sub != tl->last_inspect_sub) {
        editor_tool_panel_sync(tl, 0);
        sub = editor_tool_panel_sub(tl);
    }
    if (sub != session_tool_select) {
        struct editor_tool_slot *sub_slot = &tl->ed->tools[sub];
        if (sub_slot->ops && sub_slot->ops->panel.event)
            sub_slot->ops->panel.event(sub_slot->state);
    }
}

static bool editor_tool_has_prefix(struct str elem)
{
    for (size_t i = 0; i < array_len(editor_tool_prefixes); ++i) {
        if (str_starts_with(elem, editor_tool_prefixes[i]))
            return true;
    }
    return false;
}

static struct rect editor_tool_panel_elem(void *state, struct str elem)
{
    struct editor_tool_panel *tl = state;
    enum session_tool active = session_tool();
    enum session_tool sub = editor_tool_panel_sub(tl);

    if (!editor_tool_has_prefix(elem)) {
        struct rect r = editor_tool_panel_lookup_prefixed(&tl->panel->layout, active, elem);
        if (!rect_is_nil(r)) return r;
        if (sub != session_tool_select) {
            r = editor_tool_panel_lookup_prefixed(&tl->panel->layout, sub, elem);
            if (!rect_is_nil(r)) return r;
        }
    }

    struct editor_tool_slot *slot = &tl->ed->tools[active];
    if (slot->ops && slot->ops->panel.elem) {
        struct rect r = slot->ops->panel.elem(slot->state, elem);
        if (!rect_is_nil(r)) return r;
    }
    if (sub != session_tool_select) {
        struct editor_tool_slot *sub_slot = &tl->ed->tools[sub];
        if (sub_slot->ops && sub_slot->ops->panel.elem)
            return sub_slot->ops->panel.elem(sub_slot->state, elem);
    }
    return rect_nil();
}

static void editor_tool_panel_elem_list(void *state, ui_id_arr *out)
{
    struct editor_tool_panel *tl = state;
    enum session_tool active = session_tool();
    struct editor_tool_slot *slot = &tl->ed->tools[active];
    if (slot->ops && slot->ops->panel.elem_list)
        slot->ops->panel.elem_list(slot->state, out);

    enum session_tool sub = editor_tool_panel_sub(tl);
    if (sub != session_tool_select) {
        struct editor_tool_slot *sub_slot = &tl->ed->tools[sub];
        if (sub_slot->ops && sub_slot->ops->panel.elem_list)
            sub_slot->ops->panel.elem_list(sub_slot->state, out);
    }
}

static void editor_tool_panel_show(void *state)
{
    struct editor_tool_panel *tl = state;
    uint32_t dirty = (session_tool() == session_tool_select) ? session_topic_selection : 0;
    editor_tool_panel_sync(tl, dirty);
}

static void editor_tool_panel_hide(void *state)
{
    editor_set_dyn_light(map_id_nil);
    editor_tool_panel_clear_inspect(state);
}

static void editor_tool_panel_free(void *state)
{
    struct editor_tool_panel *tl = state;
    tl->ed->tool.panel = nullptr;
    for (size_t i = 0; i < session_tool_len; ++i)
        tl->ed->tool.nodes[i] = ui_node_nil;
    ui_panel_free(tl->panel);
    editor_release(tl->ed);
    mem_free(tl);
}

static void editor_tool_panel_init(struct chrome_view_state *state, struct editor *ed)
{
    struct ui_panel *panel = chrome_drawer_alloc(
            "Select", ui_panel_edge_right,
            editor_st.panel.drawer.w, editor_st.panel.drawer.min_w, editor_st.panel.drawer.max_w);

    enum session_tool active = session_tool();
    struct editor_tool_panel *tl = mem_alloc_t(tl);
    tl->ed = ed;
    tl->panel = panel;
    tl->layer.node = ui_node_nil;
    tl->layer.dd = ui_dropdown(.id = "tool_layer", .tooltip = "Active target layer for new items");
    tl->scroll.node = ui_node_nil;
    tl->scroll.ui = ui_scroll_new(ui_scroll_vert);
    tl->last_active = active;
    tl->last_inspect_sub = session_tool_select;
    ed->tool.panel = panel;

    ui_layout_build(panel) {
        ui_col(.w = ui_grow(1), .gap = ui_gap_sm,
               .hidden = !editor_tool_has_layer_bar(active),
               .handle = &tl->layer.node)
        {
            ui_form(editor_st.panel.lbl_w.layer, .gap_y = ui_gap_xs) {
                ui_field("Layer", &tl->layer.dd);
            }
            ui_rule();
        }

        ui_sublayout(editor_tool_slot_layout(&ed->tools[session_tool_select]),
                .w = ui_grow(1), .h = ui_grow(1),
                .hidden = (active != session_tool_select),
                .id_prefix = editor_tool_prefixes[session_tool_select].str,
                .handle = &ed->tool.nodes[session_tool_select]);

        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
               .hidden = (active == session_tool_select || active == session_tool_light),
               .scroll = &tl->scroll.ui,
               .handle = &tl->scroll.node)
        {
            for (size_t i = session_tool_area; i < session_tool_len; ++i) {
                if (i == session_tool_light) continue;
                ui_sublayout(editor_tool_slot_layout(&ed->tools[i]),
                        .w = ui_grow(1),
                        .hidden = (i != active),
                        .id_prefix = editor_tool_prefixes[i].str,
                        .handle = &ed->tool.nodes[i]);
            }
        }

        // Light manages per-tab scrolling so its tab bar stays pinned full-width.
        ui_sublayout(editor_tool_slot_layout(&ed->tools[session_tool_light]),
                .w = ui_grow(1), .h = ui_grow(1),
                .hidden = (active != session_tool_light),
                .id_prefix = editor_tool_prefixes[session_tool_light].str,
                .handle = &ed->tool.nodes[session_tool_light]);
    }

    for (size_t i = 0; i < session_tool_len; ++i) {
        struct editor_tool_slot *slot = &ed->tools[i];
        if (slot->ops && slot->ops->sync)
            slot->ops->sync(slot->state, session_topic_all | chrome_topic_cmds);
    }
    editor_tool_panel_sync(tl, session_topic_tool | chrome_topic_cmds);

    *state = (struct chrome_view_state) {
        .state = tl,
        .view = chrome_view_tool,
        .slots = chrome_slot_left,
        .topics = (session_topic_all & ~(session_topic_cursor | session_topic_viewport))
            | chrome_topic_cmds,
        .panel = panel,
        .fn = {
            .free = editor_tool_panel_free,
            .show = editor_tool_panel_show,
            .hide = editor_tool_panel_hide,
            .sync = editor_tool_panel_sync,
            .event = editor_tool_panel_event,
            .elem = editor_tool_panel_elem,
            .elem_list = editor_tool_panel_elem_list,
        },
    };
}
