/* rail.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void chrome_rail_free(void *);
static void chrome_rail_event(void *);
static void chrome_rail_layout(void *, struct rect area);


// -----------------------------------------------------------------------------
// constants & metadata
// -----------------------------------------------------------------------------

enum chrome_rail_menu_id : uint64_t
{
    chrome_rail_menu_no_recent = (uint64_t) UINT32_MAX + 1ULL,
    chrome_rail_menu_clear_recent,
    chrome_rail_menu_recent_base,
};

enum chrome_rail_drawer : uint8_t
{
    chrome_rail_drawer_map = 0,
    chrome_rail_drawer_scene,
    chrome_rail_drawer_history,
    chrome_rail_drawer_assets,
    chrome_rail_drawer_len,
};

struct chrome_rail_drawer_spec
{
    enum icon_id icon;
    ui_cmd_t cmd;
    enum chrome_view view;
    const char *id;
    const char *tooltip;
};

static const struct chrome_rail_drawer_spec chrome_rail_drawer_specs[chrome_rail_drawer_len] = {
    [chrome_rail_drawer_map]     = { icon_map,     chrome_cmd_view_map,     chrome_view_map,     "drawer_map",     "Map"     },
    [chrome_rail_drawer_scene]   = { icon_layers,  chrome_cmd_view_scene,   chrome_view_scene,   "drawer_scene",   "Scene"   },
    [chrome_rail_drawer_history] = { icon_history, chrome_cmd_view_history, chrome_view_history, "drawer_history", "History" },
    [chrome_rail_drawer_assets]  = { icon_assets,  chrome_cmd_view_assets,  chrome_view_assets,  "drawer_assets",  "Assets"  },
};

constexpr size_t chrome_rail_btn_count = 1U + session_tool_len + chrome_rail_drawer_len;

struct chrome_rail
{
    struct ui_panel_style style;

    struct
    {
        ui_node col;
        ui_node btns[chrome_rail_btn_count];
    } nodes;

    struct { unit btn_h, gap; } cur;

    struct
    {
        struct ui_panel *panel;
        struct ui_button menu;
        struct { struct ui_sep top, bot; } sep;
        struct ui_button tools[session_tool_len];
        struct ui_button drawers[chrome_rail_drawer_len];
    } ui;
};


// -----------------------------------------------------------------------------
// sync & menu
// -----------------------------------------------------------------------------

static void chrome_rail_sync(void *state, uint32_t dirty)
{
    struct chrome_rail *rail = state;

    if (dirty & session_topic_tool) {
        enum session_tool active = session_tool();
        for (size_t i = 0; i < session_tool_len; ++i)
            ui_button_set_checked(&rail->ui.tools[i], active == (enum session_tool) i);
    }

    if (dirty & chrome_topic_slots) {
        enum chrome_view left_v = chrome_slot(chrome_slot_left);
        enum chrome_view right_v = chrome_slot(chrome_slot_right);
        for (size_t i = 0; i < chrome_rail_drawer_len; ++i) {
            enum chrome_view target = chrome_rail_drawer_specs[i].view;
            bool on = (target == chrome_view_assets) ? (right_v == target) : (left_v == target);
            ui_button_set_checked(&rail->ui.drawers[i], on);
        }
    }
}

static void chrome_rail_open_menu(struct chrome_rail *rail)
{
    struct rect anchor = make_rect(
            rail->ui.panel->w.r.x, rail->ui.menu.w.r.y,
            rail->ui.panel->w.r.w, rail->ui.menu.w.r.h);
    ui_menu_begin_anchored(rail->ui.panel, rail, anchor, chrome_st.rail.menu_w, false);

    ui_menu_cmd(chrome_cmd_file_new, .text = "New");
    ui_menu_cmd(chrome_cmd_file_open);
    if (ui_menu_sub_begin("Recent Files", icon_history)) {
        const strbuf_arr *recent = chrome_recent_files();
        if (!recent || !recent->len) {
            ui_menu_item(chrome_rail_menu_no_recent, .text = "No recent maps", .disabled = true);
        }
        else {
            for (size_t i = 0; i < recent->len && i < chrome_recent_max; ++i) {
                struct str p = strbuf_str(&recent->v[i]);
                struct str base = path_base(p);
                ui_menu_item(
                        chrome_rail_menu_recent_base + (uint64_t) i,
                        .str = base.len ? base : p,
                        .tooltip_str = p);
            }
            ui_menu_sep();
            ui_menu_item(
                    chrome_rail_menu_clear_recent, .text = "Clear Recent", .icon = icon_trash);
        }
        ui_menu_sub_end();
    }
    ui_menu_cmd(chrome_cmd_file_save);
    ui_menu_cmd(chrome_cmd_file_save_as);
    ui_menu_sep();
    ui_menu_cmd(chrome_cmd_file_export);
    ui_menu_sep();
    ui_menu_cmd(chrome_cmd_app_prefs, .text = "Preferences & Presets");
    ui_menu_cmd(chrome_cmd_help_shortcuts);
    ui_menu_cmd(chrome_cmd_view_perf_hud, .checked = chrome_visible(chrome_view_perf_hud));
    ui_menu_sep();
    ui_menu_cmd(chrome_cmd_app_quit);

    ui_menu_open();
}

static void chrome_rail_poll_menu(struct chrome_rail *rail)
{
    uint64_t id = ui_menu_poll(rail);
    if (!id) return;

    if (id == chrome_rail_menu_clear_recent) {
        chrome_recent_clear();
        return;
    }
    if (id >= chrome_rail_menu_recent_base &&
        id < chrome_rail_menu_recent_base + chrome_recent_max)
    {
        const strbuf_arr *recent = chrome_recent_files();
        size_t ix = (size_t) (id - chrome_rail_menu_recent_base);
        if (recent && ix < recent->len) {
            locus_cleanup(strbuf_free) struct strbuf p = strbuf_clone(&recent->v[ix]);
            chrome_file_request_open_recent(strbuf_str(&p));
        }
        return;
    }

    switch ((ui_cmd_t) id)
    {
    case chrome_cmd_file_new:       { chrome_file_request_new(); break; }
    case chrome_cmd_file_open:      { chrome_file_request_open(); break; }
    case chrome_cmd_file_save:      { (void) chrome_file_save_interactive(false); break; }
    case chrome_cmd_file_save_as:   { (void) chrome_file_save_interactive(true); break; }
    case chrome_cmd_file_export: {
        if (chrome_view_exists(chrome_view_export)) chrome_show(chrome_view_export);
        break;
    }
    case chrome_cmd_app_prefs:      { chrome_show(chrome_view_prefs); break; }
    case chrome_cmd_help_shortcuts: { chrome_show(chrome_view_shortcuts); break; }
    case chrome_cmd_view_perf_hud:  { chrome_toggle(chrome_view_perf_hud); break; }
    case chrome_cmd_app_quit:       { chrome_file_request_quit(); break; }
    default:                        { break; }
    }
}


// -----------------------------------------------------------------------------
// init & layout
// -----------------------------------------------------------------------------

static void chrome_rail_init_widgets(struct chrome_rail *rail, struct ui_panel *panel)
{
    rail->ui.panel = panel;
    rail->ui.menu = ui_button(
            .icon = icon_menu, .variant = ui_btn_rail,
            .id = "menu_btn", .tooltip = "Locus Menu");
    rail->ui.sep.top = ui_sep();
    rail->ui.sep.bot = ui_sep();

    for (size_t i = 0; i < session_tool_len; ++i) {
        const struct chrome_tool_ui_info *sp = chrome_tool_ui_info((enum session_tool) i);
        rail->ui.tools[i] = ui_button(
                .icon = sp->icon, .variant = ui_btn_rail,
                .toggle = true, .badge_cmd = true,
                .id = sp->rail_id, .tooltip = sp->title, .cmd = sp->cmd);
    }

    for (size_t i = 0; i < chrome_rail_drawer_len; ++i) {
        const struct chrome_rail_drawer_spec *sp = &chrome_rail_drawer_specs[i];
        rail->ui.drawers[i] = ui_button(
                .icon = sp->icon, .variant = ui_btn_rail,
                .toggle = true, .badge_cmd = true,
                .id = sp->id, .tooltip = sp->tooltip, .cmd = sp->cmd);
    }
}

static void chrome_rail_build_layout(struct chrome_rail *rail)
{
    size_t n = 0;
    ui_layout_build(rail->ui.panel) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1),
               .align = ui_align_center, .handle = &rail->nodes.col) {
            unit bsz = chrome_st.rail.btn.base;
            rail->nodes.btns[n++] = ui_item(
                    &rail->ui.menu, .w = ui_px(bsz), .h = ui_px(bsz));
            ui_item(&rail->ui.sep.top, .w = ui_grow(1));

            for (size_t i = 0; i < session_tool_len; ++i) {
                rail->nodes.btns[n++] = ui_item(
                        &rail->ui.tools[i], .w = ui_px(bsz), .h = ui_px(bsz));
            }

            ui_spacer();
            ui_item(&rail->ui.sep.bot, .w = ui_grow(1));

            for (size_t i = 0; i < chrome_rail_drawer_len; ++i) {
                rail->nodes.btns[n++] = ui_item(
                        &rail->ui.drawers[i], .w = ui_px(bsz), .h = ui_px(bsz));
            }
        }
    }
    assert(n == chrome_rail_btn_count);
}

void chrome_rail_init(struct chrome_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_menu(make_dim(chrome_st.rail.w, 0));

    struct chrome_rail *rail = mem_alloc_t(rail);
    rail->style = ui_st.panel.menu;
    rail->style.pad = make_dim(ui_gap_sm, ui_gap_sm);
    panel->s = &rail->style;
    rail->cur.btn_h = chrome_st.rail.btn.base;
    rail->cur.gap = ui_gap_sm;

    chrome_rail_init_widgets(rail, panel);
    chrome_rail_build_layout(rail);
    chrome_rail_sync(rail, session_topic_tool | chrome_topic_slots);

    *state = (struct chrome_view_state) {
        .state = rail,
        .view = chrome_view_rail,
        .topics = session_topic_tool | chrome_topic_slots,
        .panel = panel,
        .fn = {
            .free = chrome_rail_free,
            .sync = chrome_rail_sync,
            .event = chrome_rail_event,
            .layout = chrome_rail_layout,
        },
    };
}

static void chrome_rail_free(void *state)
{
    struct chrome_rail *rail = state;
    ui_panel_free(rail->ui.panel);
    mem_free(rail);
}

static void chrome_rail_apply_compact(struct chrome_rail *rail, unit btn_h, unit gap)
{
    if (btn_h == rail->cur.btn_h && gap == rail->cur.gap) return;

    struct ui_layout_tree *tree = &rail->ui.panel->layout;
    if (gap != rail->cur.gap && rail->nodes.col != ui_node_nil) {
        ui_node_set_gap(tree, rail->nodes.col, gap);
        rail->cur.gap = gap;
    }

    if (btn_h != rail->cur.btn_h) {
        unit icon_px = (btn_h < 24) ? ui_icon_sm : ui_icon_md;
        for (size_t i = 0; i < chrome_rail_btn_count; ++i)
            ui_node_set_h(tree, rail->nodes.btns[i], ui_px(btn_h));
        rail->ui.menu.icon.px = icon_px;
        for (size_t i = 0; i < session_tool_len; ++i)
            rail->ui.tools[i].icon.px = icon_px;
        for (size_t i = 0; i < chrome_rail_drawer_len; ++i)
            rail->ui.drawers[i].icon.px = icon_px;
        rail->cur.btn_h = btn_h;
    }
}

static void chrome_rail_layout(void *state, struct rect area)
{
    struct chrome_rail *rail = state;
    unit gap = ui_gap_sm;
    unit btn_h = chrome_st.rail.btn.base;
    if (area.h < chrome_st.rail.compact_h) {
        struct rect inner = ui_panel_content_rect(rail->ui.panel, area);
        gap = (inner.h < 330) ? 1 : ui_gap_xs;
        unit avail = locus_max(inner.h - (16 * gap + 2), (unit) 14);
        btn_h = locus_bound(
                avail / (unit) chrome_rail_btn_count,
                chrome_st.rail.btn.min, chrome_st.rail.btn.base);
    }

    chrome_rail_apply_compact(rail, btn_h, gap);
}


// -----------------------------------------------------------------------------
// events
// -----------------------------------------------------------------------------

static void chrome_rail_event(void *state)
{
    struct chrome_rail *rail = state;

    chrome_rail_poll_menu(rail);
    if (ui_button_event(&rail->ui.menu))
        chrome_rail_open_menu(rail);

    bool resync = false;
    for (size_t i = 0; i < session_tool_len; ++i) {
        if (ui_button_event(&rail->ui.tools[i])) {
            chrome_workspace_set_tool((enum session_tool) i, true);
            resync = true;
        }
    }

    for (size_t i = 0; i < chrome_rail_drawer_len; ++i) {
        if (!ui_button_event(&rail->ui.drawers[i])) continue;
        enum chrome_view target = chrome_rail_drawer_specs[i].view;
        if (target == chrome_view_assets) chrome_workspace_toggle_assets();
        else chrome_workspace_toggle_left(target);
        resync = true;
    }

    if (resync)
        chrome_rail_sync(rail, session_topic_tool | chrome_topic_slots);
}
