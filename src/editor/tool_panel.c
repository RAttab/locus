/* tool_panel.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tool subtree prefixes
// -----------------------------------------------------------------------------

constexpr unit editor_tool_default_w = 250;
constexpr unit editor_tool_min_w     = 200;
constexpr unit editor_tool_max_w     = 420;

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
    ui_node scroll_node;
    struct ui_scroll scroll;
    enum session_tool last_active;
    enum session_tool last_inspect_sub;
};


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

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

static void editor_tool_panel_sync(void *state, uint32_t dirty);

static void editor_tool_panel_rebuild_slot(struct editor *ed, enum session_tool tool)
{
    assert(tool < session_tool_len);
    if (!ed->tool_panel || ed->tool_nodes[tool] == ui_node_nil) return;

    struct editor_tool_slot *slot = &ed->tools[tool];
    ui_layout_rebuild(&ed->tool_panel->layout, ed->tool_nodes[tool]) {
        if (slot->ops && slot->ops->build)
            slot->ops->build(slot->state, &ed->tool_panel->layout, ed->tool_panel);
    }
    if (chrome_view_exists(chrome_view_tool)) {
        struct editor_tool_panel *tl = chrome_state(chrome_view_tool);
        if (tl) {
            if (tl->last_inspect_sub == tool) tl->last_inspect_sub = session_tool_select;
            editor_tool_panel_sync(tl, 0);
        }
    }
    ui_layout_tree_dirty(&ed->tool_panel->layout);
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
        ui_scroll_to(&tl->scroll, 0, 0);
        tl->last_inspect_sub = sub;
    }

    ui_node_visible(&tl->panel->layout, ed->tool_nodes[session_tool_select], true);
    if (sub == session_tool_select) {
        ui_node_set_h(&tl->panel->layout, ed->tool_nodes[session_tool_select], ui_grow(1));
        ui_node_visible(&tl->panel->layout, tl->scroll_node, false);
        for (size_t i = session_tool_area; i < session_tool_len; ++i)
            ui_node_visible(&tl->panel->layout, ed->tool_nodes[i], false);
        ui_layout_tree_dirty(&tl->panel->layout);
        return;
    }

    ui_node_set_h(&tl->panel->layout, ed->tool_nodes[session_tool_select], ui_fit());
    ui_node_visible(&tl->panel->layout, tl->scroll_node, true);
    for (size_t i = session_tool_area; i < session_tool_len; ++i)
        ui_node_visible(&tl->panel->layout, ed->tool_nodes[i], i == sub);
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
        ui_scroll_to(&tl->scroll, 0, 0);
        tl->last_active = active;
    }

    if (tool_changed || (dirty & (session_topic_tool | chrome_topic_cmds))) {
        const struct chrome_tool_ui_info *info = chrome_tool_ui_info(active);
        ui_panel_set_title(tl->panel, ui_str_c(info->title));
    }

    if (active == session_tool_select) {
        editor_tool_panel_sync_select(tl, dirty, tool_changed);
        return;
    }

    if (tl->last_inspect_sub != session_tool_select) {
        editor_tool_panel_clear_inspect(tl);
        ui_scroll_to(&tl->scroll, 0, 0);
    }

    ui_node_visible(&tl->panel->layout, tl->ed->tool_nodes[session_tool_select], false);
    ui_node_visible(&tl->panel->layout, tl->scroll_node, true);
    for (size_t i = session_tool_area; i < session_tool_len; ++i)
        ui_node_visible(&tl->panel->layout, tl->ed->tool_nodes[i], i == active);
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
    struct editor_tool_slot *slot = &tl->ed->tools[active];
    if (slot->ops && slot->ops->panel_event)
        slot->ops->panel_event(slot->state);

    if (active != session_tool_select) return;

    enum session_tool sub = editor_tool_panel_sub(tl);
    if (sub != tl->last_inspect_sub) {
        editor_tool_panel_sync(tl, 0);
        sub = editor_tool_panel_sub(tl);
    }
    if (sub != session_tool_select) {
        struct editor_tool_slot *sub_slot = &tl->ed->tools[sub];
        if (sub_slot->ops && sub_slot->ops->panel_event)
            sub_slot->ops->panel_event(sub_slot->state);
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
    if (slot->ops && slot->ops->panel_elem) {
        struct rect r = slot->ops->panel_elem(slot->state, elem);
        if (!rect_is_nil(r)) return r;
    }
    if (sub != session_tool_select) {
        struct editor_tool_slot *sub_slot = &tl->ed->tools[sub];
        if (sub_slot->ops && sub_slot->ops->panel_elem)
            return sub_slot->ops->panel_elem(sub_slot->state, elem);
    }
    return rect_nil();
}

static void editor_tool_panel_elem_list(void *state, ui_id_arr *out)
{
    struct editor_tool_panel *tl = state;
    enum session_tool active = session_tool();
    struct editor_tool_slot *slot = &tl->ed->tools[active];
    if (slot->ops && slot->ops->panel_elem_list)
        slot->ops->panel_elem_list(slot->state, out);

    enum session_tool sub = editor_tool_panel_sub(tl);
    if (sub != session_tool_select) {
        struct editor_tool_slot *sub_slot = &tl->ed->tools[sub];
        if (sub_slot->ops && sub_slot->ops->panel_elem_list)
            sub_slot->ops->panel_elem_list(sub_slot->state, out);
    }
}

static void editor_tool_panel_show(void *state)
{
    editor_tool_panel_sync(state, 0);
}

static void editor_tool_panel_hide(void *state)
{
    editor_tool_panel_clear_inspect(state);
}

static void editor_tool_panel_free(void *state)
{
    struct editor_tool_panel *tl = state;
    tl->ed->tool_panel = nullptr;
    for (size_t i = 0; i < session_tool_len; ++i)
        tl->ed->tool_nodes[i] = ui_node_nil;
    ui_panel_free(tl->panel);
    editor_release(tl->ed);
    mem_free(tl);
}

static void editor_tool_panel_init(struct chrome_view_state *state, struct editor *ed)
{
    struct ui_panel *panel = chrome_drawer_alloc(
            "Select", ui_panel_edge_right,
            editor_tool_default_w, editor_tool_min_w, editor_tool_max_w);

    enum session_tool active = session_tool();
    struct editor_tool_panel *tl = mem_alloc_t(tl);
    tl->ed = ed;
    tl->panel = panel;
    tl->scroll_node = ui_node_nil;
    tl->scroll = ui_scroll_new(ui_scroll_vert);
    tl->last_active = active;
    tl->last_inspect_sub = session_tool_select;
    ed->tool_panel = panel;

    ui_layout_build(panel) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
               .hidden = (active != session_tool_select),
               .id_prefix = editor_tool_prefixes[session_tool_select].str,
               .handle = &ed->tool_nodes[session_tool_select])
        {
            struct editor_tool_slot *slot = &ed->tools[session_tool_select];
            if (slot->ops && slot->ops->build)
                slot->ops->build(slot->state, &panel->layout, panel);
        }

        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
               .hidden = (active == session_tool_select),
               .scroll = &tl->scroll,
               .handle = &tl->scroll_node)
        {
            for (size_t i = session_tool_area; i < session_tool_len; ++i) {
                ui_col(.w = ui_grow(1), .gap = ui_gap_sm,
                       .hidden = (i != active),
                       .id_prefix = editor_tool_prefixes[i].str,
                       .handle = &ed->tool_nodes[i])
                {
                    struct editor_tool_slot *slot = &ed->tools[i];
                    if (slot->ops && slot->ops->build)
                        slot->ops->build(slot->state, &panel->layout, panel);
                }
            }
        }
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
        .topics = session_topic_all | chrome_topic_cmds,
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