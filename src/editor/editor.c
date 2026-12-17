/* editor.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// forward declarations & shared state
// -----------------------------------------------------------------------------

struct editor;

static void editor_view_free(void *);
static void editor_view_show(void *);
static void editor_view_hide(void *);
static void editor_view_sync(void *, uint32_t dirty);
static void editor_view_event(void *);
static void editor_view_render(void *, struct rect area);
static struct rect editor_view_elem(void *, struct str elem);
static void editor_view_elem_list(void *, ui_id_arr *out);

static void editor_canvas_event(struct editor *);
static void editor_canvas_render(struct editor *, struct rect area);
static void editor_blur_free(struct editor *);
static struct rect editor_canvas_rect(const struct editor *);

static void editor_tool_panel_init(struct ux_view_state *, struct editor *);
static void editor_tool_panel_rebuild_slot(struct editor *, enum session_tool);
static const struct editor_tool_ops editor_stub_tool_ops;

struct editor_tool_slot
{
    const struct editor_tool_ops *ops;
    void *state;
};

struct editor
{
    uint8_t refs;
    enum session_tool active_tool;
    bool tool_entered;
    struct editor_tool_slot tools[session_tool_len];
    struct ui_panel *tool_panel;
    ui_node tool_nodes[session_tool_len];

    struct
    {
        bool pending;
        bool active;
        enum ev_button_code btn;
        struct pos start_px;
        struct pt start_center;
    } pan;

    struct
    {
        bool active;
        bool has_measure;
        struct pt start, end;
    } ruler_drag;

    struct
    {
        struct render_target *dst;
        struct render_target *scratch;
        struct dim vp;
    } blur;
};

static const struct editor_tool_ops *editor_tool_ops_table[session_tool_len] = {0};
static struct editor *editor_active = nullptr;

static const struct editor_tool_ops *editor_ops_for(enum session_tool tool)
{
    assert(tool < session_tool_len);
    return editor_tool_ops_table[tool] ? editor_tool_ops_table[tool] : &editor_stub_tool_ops;
}

static struct editor_tool_slot *editor_active_slot(struct editor *ed)
{
    assert(ed->active_tool < session_tool_len);
    return &ed->tools[ed->active_tool];
}

static void editor_release(struct editor *ed)
{
    if (!ed) return;
    assert(ed->refs > 0);
    if (--ed->refs > 0) return;

    for (size_t i = 0; i < session_tool_len; ++i) {
        const struct editor_tool_ops *ops = ed->tools[i].ops;
        if (ops && ops->free && ed->tools[i].state)
            ops->free(ed->tools[i].state);
    }
    mem_free(ed);
}

static void editor_sync_active_tool(struct editor *ed)
{
    enum session_tool next = session_tool();
    if (ed->active_tool == next) return;

    struct editor_tool_slot *old_slot = editor_active_slot(ed);
    if (ed->tool_entered && old_slot->ops && old_slot->ops->exit)
        old_slot->ops->exit(old_slot->state);

    ed->ruler_drag.active = false;
    ed->active_tool = next;

    struct editor_tool_slot *new_slot = editor_active_slot(ed);
    if (ed->tool_entered && new_slot->ops && new_slot->ops->enter)
        new_slot->ops->enter(new_slot->state);
}


// -----------------------------------------------------------------------------
// view callbacks & registration
// -----------------------------------------------------------------------------

static void editor_view_free(void *state)
{
    struct editor *ed = state;
    if (ed->tool_entered) {
        struct editor_tool_slot *slot = editor_active_slot(ed);
        if (slot->ops && slot->ops->exit) slot->ops->exit(slot->state);
        ed->tool_entered = false;
    }
    if (editor_active == ed) editor_active = nullptr;
    memset(editor_tool_ops_table, 0, sizeof(editor_tool_ops_table));
    editor_blur_free(ed);
    editor_release(ed);
}

static void editor_view_show(void *state)
{
    struct editor *ed = state;
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
    editor_sync_active_tool(ed);
    if (!ed->tool_entered) {
        ed->tool_entered = true;
        struct editor_tool_slot *slot = editor_active_slot(ed);
        if (slot->ops && slot->ops->enter) slot->ops->enter(slot->state);
    }
    engine_redraw();
}

static void editor_view_hide(void *state)
{
    struct editor *ed = state;
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
    if (ed->tool_entered) {
        struct editor_tool_slot *slot = editor_active_slot(ed);
        if (slot->ops && slot->ops->exit) slot->ops->exit(slot->state);
        ed->tool_entered = false;
    }
}

static void editor_view_sync(void *state, uint32_t dirty)
{
    struct editor *ed = state;
    if (dirty & session_topic_tool)
        editor_sync_active_tool(ed);
    if ((dirty & session_topic_viewport) && !session_ruler())
        ed->ruler_drag.active = false;
}

static void editor_view_event(void *state)
{
    editor_canvas_event(state);
}

static void editor_view_render(void *state, struct rect area)
{
    struct editor *ed = state;
    session_set_canvas_rect(area);
    editor_canvas_render(ed, area);
}

static struct rect editor_view_elem(void *state, struct str elem)
{
    const struct editor *ed = state;
    if (str_eq(elem, str_lit("canvas")) || str_eq(elem, str_lit("panel")))
        return editor_canvas_rect(ed);
    return rect_nil();
}

static void editor_view_elem_list(void *state, ui_id_arr *out)
{
    const struct editor *ed = state;
    struct rect r = editor_canvas_rect(ed);
    if (r.w > 0 && r.h > 0) arr_push(out, "canvas");
}

static struct editor *editor_alloc(void)
{
    struct editor *ed = mem_alloc_t(ed);
    ed->refs = 2;
    ed->active_tool = session_tool();
    for (size_t i = 0; i < session_tool_len; ++i)
        ed->tool_nodes[i] = ui_node_nil;

    for (enum session_tool t = 0; t < session_tool_len; ++t) {
        const struct editor_tool_ops *ops = editor_ops_for(t);
        ed->tools[t] = (struct editor_tool_slot) {
            .ops = ops,
            .state = ops->init ? ops->init(t) : nullptr,
        };
    }
    return ed;
}

void editor_register(void)
{
    struct editor *ed = editor_alloc();
    editor_active = ed;

    struct ux_view_state editor_vs = {
        .state = ed,
        .view = ux_view_editor,
        .slots = ux_slot_back,
        .topics = session_topic_tool
            | session_topic_viewport
            | session_topic_pick
            | session_topic_map_meta
            | session_topic_levels
            | session_topic_layers
            | session_topic_assets,
        .default_back = true,
        .fn = {
            .free = editor_view_free,
            .show = editor_view_show,
            .hide = editor_view_hide,
            .sync = editor_view_sync,
            .event = editor_view_event,
            .render = editor_view_render,
            .elem = editor_view_elem,
            .elem_list = editor_view_elem_list,
        },
    };
    ux_register(&editor_vs);

    struct ux_view_state tool_vs = {0};
    editor_tool_panel_init(&tool_vs, ed);
    ux_register(&tool_vs);
}

void editor_set_tool_ops(enum session_tool tool, const struct editor_tool_ops *ops)
{
    assert(tool < session_tool_len);
    editor_tool_ops_table[tool] = ops;
    if (!editor_active) return;

    struct editor *ed = editor_active;
    struct editor_tool_slot *slot = &ed->tools[tool];
    const struct editor_tool_ops *next_ops = editor_ops_for(tool);

    if (ed->tool_entered && ed->active_tool == tool && slot->ops && slot->ops->exit)
        slot->ops->exit(slot->state);

    if (ed->tool_panel && ed->tool_nodes[tool] != ui_node_nil) {
        ui_layout_rebuild(&ed->tool_panel->layout, ed->tool_nodes[tool]) {}
    }

    if (slot->ops && slot->ops->free && slot->state)
        slot->ops->free(slot->state);

    slot->ops = next_ops;
    slot->state = next_ops->init ? next_ops->init(tool) : nullptr;
    editor_tool_panel_rebuild_slot(ed, tool);

    if (next_ops->sync)
        next_ops->sync(slot->state, session_topic_all | ux_topic_cmds);
    if (ed->tool_entered && ed->active_tool == tool && next_ops->enter)
        next_ops->enter(slot->state);
}
