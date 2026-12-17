/* ux_tool.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_tool_free(void *);
static void ux_tool_show(void *);
static void ux_tool_event(void *);


// -----------------------------------------------------------------------------
// state & metadata
// -----------------------------------------------------------------------------

constexpr unit ux_tool_default_w = 250;
constexpr unit ux_tool_min_w     = 200;
constexpr unit ux_tool_max_w     = 420;

struct ux_tool_info
{
    enum icon_id icon;
    ui_cmd_t cmd;
    const char *title;
    const char *desc;
};

static const struct ux_tool_info ux_tool_table[ux_tool_len] = {
    [ux_tool_select] = {
        .icon = icon_select,
        .cmd = ux_cmd_tool_select,
        .title = "Select",
        .desc = "Select, move, or inspect items.\n"
                "Drag on canvas to box-select\n"
                "in upcoming drawing stages.",
    },
    [ux_tool_area] = {
        .icon = icon_polygon,
        .cmd = ux_cmd_tool_area,
        .title = "Area",
        .desc = "Parametric floor areas and\n"
                "boolean unions arrive in the\n"
                "Areas milestone.",
    },
    [ux_tool_brush] = {
        .icon = icon_brush,
        .cmd = ux_cmd_tool_brush,
        .title = "Brush",
        .desc = "Terrain texture painting and\n"
                "blending arrive in the\n"
                "Brush milestone.",
    },
    [ux_tool_path] = {
        .icon = icon_curve,
        .cmd = ux_cmd_tool_path,
        .title = "Path",
        .desc = "Variable-width paths and\n"
                "curves arrive in the\n"
                "Curves milestone.",
    },
    [ux_tool_wall] = {
        .icon = icon_wall,
        .cmd = ux_cmd_tool_wall,
        .title = "Wall",
        .desc = "Wall chains and shadow\n"
                "blockers arrive in the\n"
                "Curves milestone.",
    },
    [ux_tool_portal] = {
        .icon = icon_door,
        .cmd = ux_cmd_tool_portal,
        .title = "Portal",
        .desc = "Doors, windows, and wall\n"
                "openings arrive in the\n"
                "Props milestone.",
    },
    [ux_tool_object] = {
        .icon = icon_stamp,
        .cmd = ux_cmd_tool_object,
        .title = "Object",
        .desc = "Stamp objects and prefabs\n"
                "arrive in the Props\n"
                "milestone.",
    },
    [ux_tool_text] = {
        .icon = icon_text,
        .cmd = ux_cmd_tool_text,
        .title = "Text",
        .desc = "Map annotations and labels\n"
                "arrive in the Text\n"
                "milestone.",
    },
    [ux_tool_light] = {
        .icon = icon_light,
        .cmd = ux_cmd_tool_light,
        .title = "Light",
        .desc = "Point and directional lights\n"
                "arrive in the Lighting\n"
                "milestone.",
    },
};

struct ux_tool_view
{
    uint32_t last_view_gen;
    uint32_t last_cmd_gen;

    struct
    {
        struct ui_panel *panel;
        struct ui_label name;
        struct ui_label shortcut;
        struct ui_sep sep;
        struct ui_label desc;
    } ui;
};


// -----------------------------------------------------------------------------
// sync & lifecycle
// -----------------------------------------------------------------------------

static void ux_tool_sync(struct ux_tool_view *tl)
{
    enum ux_tool tool = ux_editor_tool();
    assert(tool < ux_tool_len);
    const struct ux_tool_info *info = &ux_tool_table[tool];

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

    strbuf_set_cstr(ui_set(&tl->ui.desc), info->desc);
    ui_layout_tree_dirty(&tl->ui.panel->layout);

    tl->last_view_gen = ux_editor_view_gen();
    tl->last_cmd_gen = ui_cmd_gen();
}

void ux_tool_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(ux_tool_default_w, 0), "Select");
    ui_panel_set_resizable(panel, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_right,
        .min = make_dim(ux_tool_min_w, 0),
        .max = make_dim(ux_tool_max_w, 0),
    });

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
            .sep = ui_sep_section(),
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
            ui_item(&tl->ui.sep, .w = ui_grow(1));
            ui_item(&tl->ui.desc, .w = ui_grow(1));
        }
    }

    ux_tool_sync(tl);

    *state = (struct ux_view_state) {
        .state = tl,
        .view = ux_view_tool,
        .slots = ux_slot_left,
        .panel = panel,
        .fn = {
            .free = ux_tool_free,
            .show = ux_tool_show,
            .event = ux_tool_event,
        },
    };
}

static void ux_tool_free(void *state)
{
    struct ux_tool_view *tl = state;
    ui_panel_free(tl->ui.panel);
    mem_free(tl);
}

static void ux_tool_show(void *state)
{
    ux_tool_sync((struct ux_tool_view *) state);
}

static void ux_tool_event(void *state)
{
    struct ux_tool_view *tl = state;
    if (tl->last_view_gen != ux_editor_view_gen() ||
        tl->last_cmd_gen != ui_cmd_gen())
    {
        ux_tool_sync(tl);
    }
}
