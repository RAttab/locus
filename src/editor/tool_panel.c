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
};


// -----------------------------------------------------------------------------
// sync & callbacks
// -----------------------------------------------------------------------------

static void editor_tool_panel_rebuild_slot(struct editor *ed, enum session_tool tool)
{
    assert(tool < session_tool_len);
    if (!ed->tool_panel || ed->tool_nodes[tool] == ui_node_nil) return;

    struct editor_tool_slot *slot = &ed->tools[tool];
    ui_layout_rebuild(&ed->tool_panel->layout, ed->tool_nodes[tool]) {
        if (slot->ops && slot->ops->build)
            slot->ops->build(slot->state, &ed->tool_panel->layout, ed->tool_panel);
    }
    ui_layout_tree_dirty(&ed->tool_panel->layout);
}

static void editor_tool_panel_sync(void *state, uint32_t dirty)
{
    struct editor_tool_panel *tl = state;
    if (dirty & session_topic_tool)
        editor_sync_active_tool(tl->ed);

    enum session_tool active = session_tool();
    const struct chrome_tool_ui_info *info = chrome_tool_ui_info(active);

    if (dirty & (session_topic_tool | chrome_topic_cmds)) {
        ui_panel_set_title(tl->panel, ui_str_c(info->title));
        for (size_t i = 0; i < session_tool_len; ++i)
            ui_node_visible(&tl->panel->layout, tl->ed->tool_nodes[i], i == active);
        ui_layout_tree_dirty(&tl->panel->layout);
    }

    struct editor_tool_slot *slot = &tl->ed->tools[active];
    if (slot->ops && slot->ops->sync) {
        uint32_t pass = (dirty & session_topic_tool)
            ? (dirty | slot->ops->topics | chrome_topic_cmds)
            : (dirty & (slot->ops->topics | chrome_topic_cmds));
        if (pass) slot->ops->sync(slot->state, pass);
    }
}

static void editor_tool_panel_event(void *state)
{
    struct editor_tool_panel *tl = state;
    struct editor_tool_slot *slot = editor_active_slot(tl->ed);
    if (slot->ops && slot->ops->panel_event)
        slot->ops->panel_event(slot->state);
}

static struct rect editor_tool_panel_elem(void *state, struct str elem)
{
    struct editor_tool_panel *tl = state;
    enum session_tool active = session_tool();

    if (!str_has_char(elem, '.')) {
        char buf[128] = {0};
        struct str pfx = editor_tool_prefixes[active];
        if (elem.len <= sizeof(buf) - pfx.len) {
            memcpy(buf, pfx.str, pfx.len);
            memcpy(buf + pfx.len, elem.str, elem.len);
            struct rect r = ui_layout_elem_rect(
                    &tl->panel->layout, make_str(buf, pfx.len + elem.len));
            if (!rect_is_nil(r)) return r;
        }
    }

    struct editor_tool_slot *slot = &tl->ed->tools[active];
    if (slot->ops && slot->ops->panel_elem)
        return slot->ops->panel_elem(slot->state, elem);
    return rect_nil();
}

static void editor_tool_panel_elem_list(void *state, ui_id_arr *out)
{
    struct editor_tool_panel *tl = state;
    struct editor_tool_slot *slot = editor_active_slot(tl->ed);
    if (slot->ops && slot->ops->panel_elem_list)
        slot->ops->panel_elem_list(slot->state, out);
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

    struct editor_tool_panel *tl = mem_alloc_t(tl);
    tl->ed = ed;
    tl->panel = panel;
    ed->tool_panel = panel;

    enum session_tool active = session_tool();
    ui_layout_build(panel) {
        for (size_t i = 0; i < session_tool_len; ++i) {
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
            .sync = editor_tool_panel_sync,
            .event = editor_tool_panel_event,
            .elem = editor_tool_panel_elem,
            .elem_list = editor_tool_panel_elem_list,
        },
    };
}
