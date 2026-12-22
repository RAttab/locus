/* stub.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// stub metadata & per-tool UI state
// -----------------------------------------------------------------------------

static const char *const editor_stub_descs[session_tool_len] = {
    [session_tool_select] =
        "Select, move, or inspect items.\n"
        "Drag on canvas to box-select\n"
        "in upcoming drawing stages.",
    [session_tool_area] =
        "Parametric floor areas and\n"
        "boolean unions arrive in the\n"
        "Areas milestone.",
    [session_tool_brush] =
        "Terrain texture painting and\n"
        "blending arrive in the\n"
        "Brush milestone.",
    [session_tool_path] =
        "Variable-width paths and\n"
        "curves arrive in the\n"
        "Curves milestone.",
    [session_tool_wall] =
        "Wall chains and shadow\n"
        "blockers arrive in the\n"
        "Curves milestone.",
    [session_tool_portal] =
        "Doors, windows, and wall\n"
        "openings arrive in the\n"
        "Objects milestone.",
    [session_tool_object] =
        "Stamp objects and prefabs\n"
        "arrive in the Objects\n"
        "milestone.",
    [session_tool_text] =
        "Map annotations and labels\n"
        "arrive in the Text\n"
        "milestone.",
    [session_tool_light] =
        "Point and directional lights\n"
        "arrive in the Lighting\n"
        "milestone.",
};

struct editor_stub_tool
{
    enum session_tool tool;
    struct ui_layout_tree layout;
    struct
    {
        struct ui_label name;
        struct ui_label shortcut;
        struct ui_label desc;
    } ui;
};


// -----------------------------------------------------------------------------
// tool ops implementation
// -----------------------------------------------------------------------------

static void *editor_stub_init(enum session_tool tool)
{
    struct editor_stub_tool *st = mem_alloc_t(st);
    const struct chrome_tool_ui_info *info = chrome_tool_ui_info(tool);
    *st = (struct editor_stub_tool) {
        .tool = tool,
        .ui = {
            .name = ui_label(
                    .text = info->title,
                    .icon = info->icon,
                    .variant = ui_label_bold,
                    .id = "tool_name"),
            .shortcut = ui_label(
                    .str = ui_str_buf_new(24),
                    .variant = ui_label_mono_sm,
                    .id = "tool_shortcut"),
            .desc = ui_label(
                    .text = editor_stub_descs[tool],
                    .variant = ui_label_muted,
                    .id = "tool_desc"),
        },
    };
    ui_layout_tree_init(&st->layout, nullptr);
    ui_layout_build_tree(&st->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&st->ui.name);
                ui_spacer();
                ui_item(&st->ui.shortcut);
            }
            ui_rule();
            ui_item(&st->ui.desc, .w = ui_grow(1));
        }
    }
    return st;
}

static void editor_stub_free(void *ctx)
{
    struct editor_stub_tool *st = ctx;
    if (!st) return;
    ui_layout_free_widgets(&st->layout);
    ui_layout_tree_free(&st->layout);
    mem_free(st);
}

static struct ui_layout_tree *editor_stub_layout(void *ctx)
{
    return &((struct editor_stub_tool *) ctx)->layout;
}

static void editor_stub_sync(void *ctx, uint32_t dirty)
{
    struct editor_stub_tool *st = ctx;
    if (!(dirty & (session_topic_tool | chrome_topic_cmds))) return;

    const struct chrome_tool_ui_info *info = chrome_tool_ui_info(st->tool);
    struct ui_shortcut sc = ui_cmd_shortcut(info->cmd);
    if (ui_shortcut_is_nil(sc)) {
        strbuf_set_cstr(ui_set(&st->ui.shortcut), "Unbound");
    }
    else {
        struct ui_shortcut_str sc_str = ui_shortcut_fmt(sc);
        strbuf_set(ui_set(&st->ui.shortcut), ui_shortcut_str(&sc_str));
    }
    ui_layout_tree_dirty(&st->layout);
}

static const struct editor_tool_ops editor_stub_tool_ops = {
    .topics = chrome_topic_cmds,
    .init   = editor_stub_init,
    .free   = editor_stub_free,
    .layout = editor_stub_layout,
    .sync   = editor_stub_sync,
};
