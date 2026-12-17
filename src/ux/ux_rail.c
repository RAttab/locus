/* ux_rail.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_rail_free(void *);
static void ux_rail_hide(void *);
static void ux_rail_event(void *);
static void ux_rail_layout(void *, struct rect area);
static struct rect ux_rail_elem(void *, struct str elem);
static void ux_rail_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// constants & metadata
// -----------------------------------------------------------------------------

constexpr unit ux_rail_compact_h = 460;
constexpr unit ux_rail_min_btn_h = 20;
constexpr unit ux_rail_menu_w    = 220;

enum ux_rail_drawer : uint8_t
{
    ux_rail_drawer_map = 0,
    ux_rail_drawer_scene,
    ux_rail_drawer_history,
    ux_rail_drawer_assets,
    ux_rail_drawer_len,
};

struct ux_rail_tool_spec
{
    enum icon_id icon;
    ui_cmd_t cmd;
    const char *id;
    const char *tooltip;
};

static const struct ux_rail_tool_spec ux_rail_tool_specs[ux_tool_len] = {
    [ux_tool_select] = { icon_select,  ux_cmd_tool_select, "tool_select", "Select Tool" },
    [ux_tool_area]   = { icon_polygon, ux_cmd_tool_area,   "tool_area",   "Area Tool"   },
    [ux_tool_brush]  = { icon_brush,   ux_cmd_tool_brush,  "tool_brush",  "Brush Tool"  },
    [ux_tool_path]   = { icon_curve,   ux_cmd_tool_path,   "tool_path",   "Path Tool"   },
    [ux_tool_wall]   = { icon_wall,    ux_cmd_tool_wall,   "tool_wall",   "Wall Tool"   },
    [ux_tool_portal] = { icon_door,    ux_cmd_tool_portal, "tool_portal", "Portal Tool" },
    [ux_tool_object] = { icon_stamp,   ux_cmd_tool_object, "tool_object", "Object Tool" },
    [ux_tool_text]   = { icon_text,    ux_cmd_tool_text,   "tool_text",   "Text Tool"   },
    [ux_tool_light]  = { icon_light,   ux_cmd_tool_light,  "tool_light",  "Light Tool"  },
};

struct ux_rail_drawer_spec
{
    enum icon_id icon;
    ui_cmd_t cmd;
    enum ux_view view;
    const char *id;
    const char *tooltip;
};

static const struct ux_rail_drawer_spec ux_rail_drawer_specs[ux_rail_drawer_len] = {
    [ux_rail_drawer_map]     = { icon_map,     ux_cmd_view_map,     ux_view_map,     "drawer_map",     "Map Drawer"     },
    [ux_rail_drawer_scene]   = { icon_layers,  ux_cmd_view_scene,   ux_view_scene,   "drawer_scene",   "Scene Drawer"   },
    [ux_rail_drawer_history] = { icon_history, ux_cmd_view_history, ux_view_history, "drawer_history", "History Drawer" },
    [ux_rail_drawer_assets]  = { icon_assets,  ux_cmd_view_assets,  ux_view_assets,  "drawer_assets",  "Assets Drawer"  },
};

constexpr size_t ux_rail_btn_count = 1U + ux_tool_len + ux_rail_drawer_len;

struct ux_rail
{
    struct ui_panel_style style;
    ui_node col_node;
    ui_node btn_nodes[ux_rail_btn_count];
    unit cur_btn_h;
    unit cur_gap;

    struct
    {
        struct ui_panel *panel;
        struct ui_button menu;
        struct ui_sep sep_top;
        struct ui_button tools[ux_tool_len];
        struct ui_sep sep_bot;
        struct ui_button drawers[ux_rail_drawer_len];
    } ui;
};


// -----------------------------------------------------------------------------
// sync & menu
// -----------------------------------------------------------------------------

static void ux_rail_sync(struct ux_rail *rail)
{
    enum ux_tool active = ux_editor_tool();
    for (size_t i = 0; i < ux_tool_len; ++i)
        ui_button_set_checked(&rail->ui.tools[i], active == (enum ux_tool) i);

    enum ux_view left_v = ux_slot(ux_slot_left);
    enum ux_view right_v = ux_slot(ux_slot_right);
    for (size_t i = 0; i < ux_rail_drawer_len; ++i) {
        enum ux_view target = ux_rail_drawer_specs[i].view;
        bool on = (target == ux_view_assets) ? (right_v == target) : (left_v == target);
        ui_button_set_checked(&rail->ui.drawers[i], on);
    }
}

static void ux_rail_open_menu(struct ux_rail *rail)
{
    struct rect anchor = make_rect(
            rail->ui.panel->w.r.x, rail->ui.menu.w.r.y,
            rail->ui.panel->w.r.w, rail->ui.menu.w.r.h);
    ui_menu_begin_anchored(rail, anchor, ux_rail_menu_w, false);

    ui_menu_cmd(ux_cmd_file_new, .text = "New");
    ui_menu_cmd(ux_cmd_file_open, .disabled = true);
    ui_menu_cmd(ux_cmd_file_save, .disabled = true);
    ui_menu_cmd(ux_cmd_file_save_as, .disabled = true);
    ui_menu_sep();
    ui_menu_cmd(ux_cmd_file_export, .disabled = true);
    ui_menu_sep();
    ui_menu_cmd(ux_cmd_app_prefs, .text = "Preferences & Presets");
    ui_menu_cmd(ux_cmd_help_shortcuts);
    ui_menu_sep();
    ui_menu_cmd(ux_cmd_app_quit);

    ui_menu_open();
}

static void ux_rail_poll_menu(struct ux_rail *rail)
{
    uint64_t id = ui_menu_poll(rail);
    if (!id) return;

    switch ((ui_cmd_t) id)
    {
    case ux_cmd_file_new:       { ux_editor_open_new_map(); break; }
    case ux_cmd_app_prefs:      { ux_editor_open_prefs(); break; }
    case ux_cmd_help_shortcuts: { ux_show(ux_view_shortcuts); break; }
    case ux_cmd_app_quit:       { engine_quit(); break; }
    default:                    { break; }
    }
}


// -----------------------------------------------------------------------------
// init & layout
// -----------------------------------------------------------------------------

static void ux_rail_init_widgets(struct ux_rail *rail, struct ui_panel *panel)
{
    rail->ui.panel = panel;
    rail->ui.menu = ui_button(
            .icon = icon_menu, .variant = ui_btn_rail,
            .id = "menu", .tooltip = "Locus Menu");
    rail->ui.sep_top = ui_sep(.orient = ui_sep_hori);
    rail->ui.sep_bot = ui_sep(.orient = ui_sep_hori);

    for (size_t i = 0; i < ux_tool_len; ++i) {
        const struct ux_rail_tool_spec *sp = &ux_rail_tool_specs[i];
        rail->ui.tools[i] = ui_button(
                .icon = sp->icon, .variant = ui_btn_rail,
                .toggle = true, .badge_cmd = true,
                .id = sp->id, .tooltip = sp->tooltip, .cmd = sp->cmd);
    }

    for (size_t i = 0; i < ux_rail_drawer_len; ++i) {
        const struct ux_rail_drawer_spec *sp = &ux_rail_drawer_specs[i];
        rail->ui.drawers[i] = ui_button(
                .icon = sp->icon, .variant = ui_btn_rail,
                .toggle = true, .badge_cmd = true,
                .id = sp->id, .tooltip = sp->tooltip, .cmd = sp->cmd);
    }
}

static void ux_rail_build_layout(struct ux_rail *rail)
{
    size_t n = 0;
    ui_layout_build(rail->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1),
               .align = ui_align_center, .handle = &rail->col_node) {
            rail->btn_nodes[n++] = ui_item(
                    &rail->ui.menu, .w = ui_px(ui_rail_btn_sz), .h = ui_px(ui_rail_btn_sz));
            ui_item(&rail->ui.sep_top, .w = ui_grow(1));

            for (size_t i = 0; i < ux_tool_len; ++i) {
                rail->btn_nodes[n++] = ui_item(
                        &rail->ui.tools[i], .w = ui_px(ui_rail_btn_sz), .h = ui_px(ui_rail_btn_sz));
            }

            ui_spacer();
            ui_item(&rail->ui.sep_bot, .w = ui_grow(1));

            for (size_t i = 0; i < ux_rail_drawer_len; ++i) {
                rail->btn_nodes[n++] = ui_item(
                        &rail->ui.drawers[i], .w = ui_px(ui_rail_btn_sz), .h = ui_px(ui_rail_btn_sz));
            }
        }
    }
    assert(n == ux_rail_btn_count);
}

void ux_rail_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_menu(make_dim(ui_rail_w, 0));

    struct ux_rail *rail = mem_alloc_t(rail);
    rail->style = ui_st.panel.menu;
    rail->style.pad = make_dim(ui_gap_sm, ui_gap_sm);
    panel->s = &rail->style;
    rail->cur_btn_h = ui_rail_btn_sz;
    rail->cur_gap = ui_gap_sm;

    ux_rail_init_widgets(rail, panel);
    ux_rail_build_layout(rail);
    ux_rail_sync(rail);

    *state = (struct ux_view_state) {
        .state = rail,
        .view = ux_view_rail,
        .panel = panel,
        .fn = {
            .free = ux_rail_free,
            .hide = ux_rail_hide,
            .event = ux_rail_event,
            .layout = ux_rail_layout,
            .elem = ux_rail_elem,
            .elem_list = ux_rail_elem_list,
        },
    };
}

static void ux_rail_free(void *state)
{
    struct ux_rail *rail = state;
    if (ui_menu_is_open(rail)) ui_menu_close_popup();
    ui_panel_free(rail->ui.panel);
    mem_free(rail);
}

static void ux_rail_hide(void *state)
{
    struct ux_rail *rail = state;
    if (ui_menu_is_open(rail)) ui_menu_close_popup();
}

static void ux_rail_apply_compact(struct ux_rail *rail, unit btn_h, unit gap)
{
    if (btn_h == rail->cur_btn_h && gap == rail->cur_gap) return;

    struct ui_layout_tree *tree = &rail->ui.panel->layout;
    if (gap != rail->cur_gap && rail->col_node != ui_node_nil) {
        ui_node_set_gap(tree, rail->col_node, gap);
        rail->cur_gap = gap;
    }

    if (btn_h != rail->cur_btn_h) {
        unit icon_px = (btn_h < 24) ? ui_icon_sm : ui_icon_md;
        for (size_t i = 0; i < ux_rail_btn_count; ++i)
            ui_node_set_h(tree, rail->btn_nodes[i], ui_px(btn_h));
        rail->ui.menu.icon_px = icon_px;
        for (size_t i = 0; i < ux_tool_len; ++i)
            rail->ui.tools[i].icon_px = icon_px;
        for (size_t i = 0; i < ux_rail_drawer_len; ++i)
            rail->ui.drawers[i].icon_px = icon_px;
        rail->cur_btn_h = btn_h;
    }
}

static void ux_rail_layout(void *state, struct rect area)
{
    struct ux_rail *rail = state;
    ux_rail_sync(rail);

    unit gap = ui_gap_sm;
    unit btn_h = ui_rail_btn_sz;
    if (area.h < ux_rail_compact_h) {
        struct rect inner = ui_panel_content_rect(rail->ui.panel, area);
        gap = (inner.h < 330) ? 1 : ui_gap_xs;
        unit avail = locus_max(inner.h - (16 * gap + 2), (unit) 14);
        btn_h = locus_bound(avail / (unit) ux_rail_btn_count, ux_rail_min_btn_h, ui_rail_btn_sz);
    }

    ux_rail_apply_compact(rail, btn_h, gap);
}


// -----------------------------------------------------------------------------
// events & elem
// -----------------------------------------------------------------------------

static void ux_rail_event(void *state)
{
    struct ux_rail *rail = state;

    ux_rail_poll_menu(rail);
    if (ui_button_event(&rail->ui.menu))
        ux_rail_open_menu(rail);

    for (size_t i = 0; i < ux_tool_len; ++i) {
        if (ui_button_event(&rail->ui.tools[i]))
            ux_editor_set_tool((enum ux_tool) i, true);
    }

    for (size_t i = 0; i < ux_rail_drawer_len; ++i) {
        if (!ui_button_event(&rail->ui.drawers[i])) continue;
        enum ux_view target = ux_rail_drawer_specs[i].view;
        if (target == ux_view_assets) ux_toggle_assets();
        else ux_editor_toggle_left_drawer(target);
    }

    ux_rail_sync(rail);
}

static struct rect ux_rail_elem(void *state, struct str elem)
{
    const struct ux_rail *rail = state;
    if (str_eq(elem, str_lit("locus_menu")))
        return ui_menu_is_open(rail) ? ui_menu_rect(0) : rect_nil();
    return rect_nil();
}

static void ux_rail_elem_list(void *state, ui_id_arr *out)
{
    const struct ux_rail *rail = state;
    if (ui_menu_is_open(rail)) {
        struct rect r = ui_menu_rect(0);
        if (r.w > 0 && r.h > 0) arr_push(out, "locus_menu");
    }
}
