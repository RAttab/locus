/* ux_tool.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_tool_free(void *);
static void ux_tool_sync(void *, uint32_t dirty);


// -----------------------------------------------------------------------------
// state & metadata
// -----------------------------------------------------------------------------

constexpr unit ux_tool_default_w = 250;
constexpr unit ux_tool_min_w     = 200;
constexpr unit ux_tool_max_w     = 420;

static const char *const ux_tool_descs[session_tool_len] = {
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
        "Props milestone.",
    [session_tool_object] =
        "Stamp objects and prefabs\n"
        "arrive in the Props\n"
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

struct ux_tool_view
{
    struct
    {
        struct ui_panel *panel;
        struct ui_label name;
        struct ui_label shortcut;
        struct ui_label desc;
    } ui;
};


// -----------------------------------------------------------------------------
// sync & lifecycle
// -----------------------------------------------------------------------------

static void ux_tool_sync(void *state, uint32_t)
{
    struct ux_tool_view *tl = state;
    enum session_tool tool = session_tool();
    const struct ux_tool_ui_info *info = ux_tool_ui_info(tool);

    ui_panel_set_title(tl->ui.panel, ui_str_c(info->title));
    tl->ui.name.icon = info->icon;
    strbuf_set_cstr(ui_set(&tl->ui.name), info->title);

    struct ui_shortcut sc = ui_cmd_shortcut(info->cmd);
    if (ui_shortcut_is_nil(sc)) {
        strbuf_set_cstr(ui_set(&tl->ui.shortcut), "Unbound");
    }
    else {
        struct ui_shortcut_str sc_str = ui_shortcut_fmt(sc);
        strbuf_set(ui_set(&tl->ui.shortcut), ui_shortcut_str(&sc_str));
    }

    strbuf_set_cstr(ui_set(&tl->ui.desc), ux_tool_descs[tool]);
    ui_layout_tree_dirty(&tl->ui.panel->layout);
}

void ux_tool_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ux_drawer_alloc(
            "Select", ui_panel_edge_right, ux_tool_default_w, ux_tool_min_w, ux_tool_max_w);

    struct ux_tool_view *tl = mem_alloc_t(tl);
    *tl = (struct ux_tool_view) {
        .ui = {
            .panel = panel,
            .name = ui_label(
                    .str = ui_str_buf_new(24),
                    .icon = icon_select,
                    .variant = ui_label_bold,
                    .id = "tool_name"),
            .shortcut = ui_label(
                    .str = ui_str_buf_new(24),
                    .variant = ui_label_mono_sm,
                    .id = "tool_shortcut"),
            .desc = ui_label(
                    .str = ui_str_buf_new(160),
                    .variant = ui_label_muted,
                    .id = "tool_desc"),
        },
    };

    ui_layout_build(panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_item(&tl->ui.name);
                ui_spacer();
                ui_item(&tl->ui.shortcut);
            }
            ui_rule();
            ui_item(&tl->ui.desc, .w = ui_grow(1));
        }
    }

    ux_tool_sync(tl, session_topic_tool | ux_topic_cmds);

    *state = (struct ux_view_state) {
        .state = tl,
        .view = ux_view_tool,
        .slots = ux_slot_left,
        .topics = session_topic_tool | ux_topic_cmds,
        .panel = panel,
        .fn = {
            .free = ux_tool_free,
            .sync = ux_tool_sync,
        },
    };
}

static void ux_tool_free(void *state)
{
    struct ux_tool_view *tl = state;
    ui_panel_free(tl->ui.panel);
    mem_free(tl);
}
