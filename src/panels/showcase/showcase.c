/* showcase.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void panels_showcase_free(void *);
static void panels_showcase_show(void *);
static void panels_showcase_hide(void *);
static void panels_showcase_event(void *);
static struct rect panels_showcase_elem(void *, struct str elem);
static void panels_showcase_elem_list(void *, ui_id_arr *out);
static void panels_showcase_update(struct panels_showcase *);


// -----------------------------------------------------------------------------
// init / free
// -----------------------------------------------------------------------------

static void panels_showcase_init(struct chrome_view_state *state)
{
    struct ui_panel *panel = chrome_drawer_alloc(
            "Showcase", ui_panel_edge_right,
            panels_st.showcase.drawer.w, panels_st.showcase.drawer.min_w, panels_st.showcase.drawer.max_w);

    struct panels_showcase *sc = mem_alloc_t(sc);
    panels_showcase_init_widgets(sc, panel);
    panels_showcase_build_layout(sc);
    panels_showcase_update(sc);

    *state = (struct chrome_view_state) {
        .state = sc, .view = chrome_view_showcase, .slots = chrome_slot_left, .panel = panel,
        .fn = {
            .free = panels_showcase_free, .show = panels_showcase_show,
            .hide = panels_showcase_hide, .event = panels_showcase_event,
            .elem = panels_showcase_elem, .elem_list = panels_showcase_elem_list,
        },
    };
}

static void panels_showcase_free(void *state)
{
    struct panels_showcase *sc = state;
    ui_dialog_free(sc->ui.confirm);
    ui_dialog_free(sc->ui.alert);
    ui_file_dialog_free(sc->ui.file.open);
    ui_file_dialog_free(sc->ui.file.save);
    ui_file_dialog_free(sc->ui.file.folder);
    ui_panel_free(sc->ui.panel);
    mem_free(sc);
}


// -----------------------------------------------------------------------------
// show / hide
// -----------------------------------------------------------------------------

static void panels_showcase_show(void *state)
{
    struct panels_showcase *sc = state;
    panels_showcase_update(sc);
    if (!ui_overlay_blocks_panel(sc->ui.panel) &&
        ui_tabs_selected(&sc->ui.tabs) == panels_showcase_tab_inspector &&
        sc->ui.sec.light.open)
    {
        ui_input_focus(&sc->ui.name);
    }
}

static void panels_showcase_set_palette_h(struct panels_showcase *sc, unit h)
{
    sc->palette_h = h;
    ui_node_set_h(&sc->ui.panel->layout, sc->node.palette, ui_px(h));
}

static void panels_showcase_hide(void *state)
{
    struct panels_showcase *sc = state;
    ui_dialog_close(sc->ui.confirm);
    ui_dialog_close(sc->ui.alert);
    ui_file_dialog_close(sc->ui.file.open);
    ui_file_dialog_close(sc->ui.file.save);
    ui_file_dialog_close(sc->ui.file.folder);
    ui_scroll_to(&sc->ui.scroll_inspector, 0, 0);
    panels_showcase_set_palette_h(sc, panels_st.showcase.palette.init);
    ui_panel_resize(sc->ui.panel, make_dim(panels_st.showcase.drawer.w, 0));
    ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// update
// -----------------------------------------------------------------------------

static void panels_showcase_update_visibility(struct panels_showcase *sc)
{
    uint64_t tab = ui_tabs_selected(&sc->ui.tabs);
    ui_node_visible(&sc->ui.panel->layout, sc->node.inspector, tab == panels_showcase_tab_inspector);
    ui_node_visible(&sc->ui.panel->layout, sc->node.lists, tab == panels_showcase_tab_lists);
    ui_node_visible(&sc->ui.panel->layout, sc->node.dialogs, tab == panels_showcase_tab_dialogs);
}

static void panels_showcase_update(struct panels_showcase *sc)
{
    strbuf_utoa(strbuf_clear(ui_set(&sc->ui.count)), sc->clicks, panels_showcase_count_width);
    panels_showcase_update_visibility(sc);
}

[[gnu::format(printf, 2, 3)]]
static void panels_showcase_set_status(struct panels_showcase *sc, const char *fmt, ...)
{
    va_list args = {0};
    va_start(args, fmt);
    const char *msg = strbuf_vsetf(ui_set(&sc->ui.dialog_status), fmt, args);
    va_end(args);

    chrome_log(st_info, "showcase %s", msg);
}

static void panels_showcase_reset_inspector(struct panels_showcase *sc)
{
    ui_input_set(&sc->ui.name, "Tavern Hearth");
    (void) ui_dropdown_select(&sc->ui.falloff, 1);
    ui_slider_set(&sc->ui.radius, 15.0);
    ui_slider_set(&sc->ui.offset, 0.0);
    ui_color_set(&sc->ui.color, panels_showcase_presets[0]);
    ui_checkbox_set_checked(&sc->ui.shadows, true);
    ui_checkbox_set_checked(&sc->ui.hard_edges, false);
    chrome_log(st_info, "showcase reset defaults");
}


// -----------------------------------------------------------------------------
// context menu & dialogs
// -----------------------------------------------------------------------------

static void panels_showcase_open_menu(
        struct panels_showcase *sc, const struct rect *anchor, struct pos pos)
{
    if (anchor) ui_menu_begin_anchored(sc->ui.panel, sc, *anchor, 0, true);
    else ui_menu_begin(sc->ui.panel, sc, pos);

    ui_menu_cmd(chrome_cmd_showcase_dup);
    ui_menu_cmd(chrome_cmd_showcase_snap, .checked = sc->snap_grid);
    ui_menu_sep();

    if (ui_menu_sub_begin("Arrange", icon_layers)) {
        ui_menu_cmd(chrome_cmd_showcase_fwd);
        ui_menu_cmd(chrome_cmd_showcase_back);
        ui_menu_sub_end();
    }

    ui_menu_cmd(chrome_cmd_showcase_group, .disabled = true);
    ui_menu_sep();
    ui_menu_cmd(chrome_cmd_showcase_delete, .danger = true);

    ui_menu_open();
}

static void panels_showcase_poll_menu(struct panels_showcase *sc)
{
    ui_cmd_t picked = (ui_cmd_t) ui_menu_poll(sc);
    if (!picked) picked = ui_cmd_poll_scope(chrome_scope_showcase);
    if (!picked) return;

    switch (picked)
    {
    case chrome_cmd_showcase_dup:    { panels_showcase_set_status(sc, "Menu: Duplicate"); break; }
    case chrome_cmd_showcase_snap: {
        sc->snap_grid = !sc->snap_grid;
        panels_showcase_set_status(sc, "Menu: Snap %s", sc->snap_grid ? "On" : "Off");
        break;
    }
    case chrome_cmd_showcase_fwd:    { panels_showcase_set_status(sc, "Menu: Bring Forward"); break; }
    case chrome_cmd_showcase_back:   { panels_showcase_set_status(sc, "Menu: Send Backward"); break; }
    case chrome_cmd_showcase_delete: { panels_showcase_set_status(sc, "Menu: Delete"); break; }
    default:                     { break; }
    }
}

static void panels_showcase_poll_file_dialog(
        struct panels_showcase *sc, struct ui_file_dialog *fd, const char *verb)
{
    enum ui_dialog_res res = ui_file_dialog_event(fd);
    if (res == ui_dialog_none) return;
    if (res == ui_dialog_cancel) {
        panels_showcase_set_status(sc, "%s: Cancelled", verb);
        return;
    }

    struct str name = path_base(ui_file_dialog_path(fd));
    panels_showcase_set_status(sc, "%s: %.*s", verb, str_fmt_n(name, 40));
}

static void panels_showcase_poll_modals(struct panels_showcase *sc)
{
    enum ui_dialog_res confirm_res = ui_dialog_event(sc->ui.confirm);
    if (confirm_res == ui_dialog_ok) panels_showcase_set_status(sc, "Confirm: Delete");
    else if (confirm_res == ui_dialog_cancel) panels_showcase_set_status(sc, "Confirm: Cancelled");

    enum ui_dialog_res alert_res = ui_dialog_event(sc->ui.alert);
    if (alert_res == ui_dialog_ok) panels_showcase_set_status(sc, "Alert: OK");
    else if (alert_res == ui_dialog_cancel) panels_showcase_set_status(sc, "Alert: Dismissed");

    panels_showcase_poll_file_dialog(sc, sc->ui.file.open, "Open");
    panels_showcase_poll_file_dialog(sc, sc->ui.file.save, "Save");
    panels_showcase_poll_file_dialog(sc, sc->ui.file.folder, "Folder");
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static void panels_showcase_event_inspector(struct panels_showcase *sc)
{
    if (ui_input_event(&sc->ui.name))
        chrome_log(st_info, "showcase input: %s", strbuf_cstr(&sc->ui.name.buf));

    (void) ui_dropdown_event(&sc->ui.falloff);
    (void) ui_slider_event(&sc->ui.radius);
    (void) ui_slider_event(&sc->ui.offset);
    (void) ui_color_event(&sc->ui.color);
    (void) ui_checkbox_event(&sc->ui.shadows);
    (void) ui_checkbox_event(&sc->ui.hard_edges);

    if (ui_button_event(&sc->ui.apply)) {
        sc->clicks++;
        panels_showcase_update(sc);
        chrome_log(st_info, "showcase apply (%lu)", sc->clicks);
    }
    if (ui_button_event(&sc->ui.reset)) panels_showcase_reset_inspector(sc);
    (void) ui_button_event(&sc->ui.bake);

    if (ui_button_event(&sc->ui.busy)) {
        if (ui_button_checked(&sc->ui.busy)) ui_progress_set_indeterminate(&sc->ui.progress, true);
        else ui_progress_set(&sc->ui.progress, 0.64f);
    }

    if (ui_link_event(&sc->ui.link_reset)) {
        sc->clicks = 0;
        panels_showcase_update(sc);
        chrome_log(st_info, "showcase reset");
    }

    if (ui_button_event(&sc->ui.menu_btn))
        panels_showcase_open_menu(sc, &sc->ui.menu_btn.w.r, pos_nil());
}

static void panels_showcase_event_lists(struct panels_showcase *sc)
{
    if (ui_splitter_event(&sc->ui.split))
        panels_showcase_set_palette_h(sc, sc->palette_h);

    (void) ui_list_event(&sc->ui.list);
    (void) ui_tree_event(&sc->ui.tree);
}

static void panels_showcase_event_dialogs(struct panels_showcase *sc)
{
    if (ui_button_event(&sc->ui.open_menu))    panels_showcase_open_menu(sc, &sc->ui.open_menu.w.r, pos_nil());
    if (ui_button_event(&sc->ui.open_confirm)) ui_dialog_open(sc->ui.confirm);
    if (ui_button_event(&sc->ui.open_alert))   ui_dialog_open(sc->ui.alert);
    if (ui_button_event(&sc->ui.open_file))    ui_file_dialog_open(sc->ui.file.open, nullptr, nullptr);
    if (ui_button_event(&sc->ui.save_file))    ui_file_dialog_open(sc->ui.file.save, nullptr, "tavern.locus");
    if (ui_button_event(&sc->ui.pick_folder))  ui_file_dialog_open(sc->ui.file.folder, nullptr, nullptr);
}

static void panels_showcase_event(void *state)
{
    struct panels_showcase *sc = state;

    panels_showcase_poll_modals(sc);
    panels_showcase_poll_menu(sc);

    if (ui_tabs_event(&sc->ui.tabs) == ui_tabs_ev_select)
        panels_showcase_update(sc);

    switch (ui_tabs_selected(&sc->ui.tabs))
    {
    case panels_showcase_tab_inspector: { panels_showcase_event_inspector(sc); break; }
    case panels_showcase_tab_lists:     { panels_showcase_event_lists(sc); break; }
    case panels_showcase_tab_dialogs:   { panels_showcase_event_dialogs(sc); break; }
    default:                            { break; }
    }

    if (!ui_overlay_blocks_panel(sc->ui.panel) && !ui_capture_any() &&
        ev_click(sc->ui.panel->w.r, ev_button_right)) {
        panels_showcase_open_menu(sc, nullptr, ev_mouse_pos());
    }
}


// -----------------------------------------------------------------------------
// elem
// -----------------------------------------------------------------------------

static const struct ui_file_dialog *panels_showcase_active_fd(const struct panels_showcase *sc)
{
    const struct ui_file_dialog *const fds[] = {
        sc->ui.file.open, sc->ui.file.save, sc->ui.file.folder,
    };
    for (size_t i = 0; i < array_len(fds); ++i) {
        if (ui_file_dialog_is_open(fds[i])) return fds[i];
    }
    return nullptr;
}

static struct rect panels_showcase_elem_modal(const struct panels_showcase *sc, struct str elem)
{
    const struct ui_file_dialog *fd = panels_showcase_active_fd(sc);
    const struct ui_dialog *d = nullptr;
    if (fd && fd->overwrite.dlg && ui_dialog_is_open(fd->overwrite.dlg)) d = fd->overwrite.dlg;
    else if (ui_dialog_is_open(sc->ui.confirm)) d = sc->ui.confirm;
    else if (ui_dialog_is_open(sc->ui.alert))   d = sc->ui.alert;

    if (d) {
        if (str_eq(elem, str_lit("modal")))        return ui_dialog_rect(d);
        if (str_eq(elem, str_lit("modal_ok")))     return ui_dialog_btn_rect(d, ui_dialog_ok);
        if (str_eq(elem, str_lit("modal_cancel"))) return ui_dialog_btn_rect(d, ui_dialog_cancel);
    }

    return ui_file_dialog_elem_prefixed(fd, elem);
}

static struct rect panels_showcase_elem(void *state, struct str elem)
{
    struct panels_showcase *sc = state;
    static const struct { struct str id; enum panels_showcase_tab tab; } tabs[] = {
        { str_lit("tab_inspector"), panels_showcase_tab_inspector },
        { str_lit("tab_lists"),     panels_showcase_tab_lists },
        { str_lit("tab_dialogs"),   panels_showcase_tab_dialogs },
    };
    for (size_t i = 0; i < array_len(tabs); ++i) {
        if (str_eq(elem, tabs[i].id))
            return ui_tabs_tab_rect(&sc->ui.tabs, tabs[i].tab);
    }

    const struct ui_file_dialog *fd = panels_showcase_active_fd(sc);
    if (str_eq(elem, str_lit("menu")) && fd && ui_menu_is_open(&fd->filter))
        return ui_menu_rect(0);
    if (str_eq(elem, str_lit("submenu"))) {
        bool own = ui_menu_is_open(sc) || ui_menu_is_open(&sc->ui.falloff) ||
            (fd && ui_menu_is_open(&fd->filter));
        return own ? ui_menu_rect(1) : rect_nil();
    }
    return panels_showcase_elem_modal(sc, elem);
}

static void panels_showcase_elem_list(void *state, ui_id_arr *out)
{
    static const char *const extras[] = {
        "tab_inspector", "tab_lists", "tab_dialogs",
        "menu", "submenu", "modal", "modal_ok", "modal_cancel",
    };

    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = panels_showcase_elem(state, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
    ui_file_dialog_list_ids(panels_showcase_active_fd(state), out);
}
