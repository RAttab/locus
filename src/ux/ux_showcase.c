/* ux_showcase.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_showcase_free(void *);
static void ux_showcase_show(void *);
static void ux_showcase_hide(void *);
static void ux_showcase_event(void *);
static struct rect ux_showcase_elem(void *, struct str elem);
static void ux_showcase_elem_list(void *, ui_id_arr *out);
static void ux_showcase_update(struct ux_showcase *);


// -----------------------------------------------------------------------------
// init / free
// -----------------------------------------------------------------------------

void ux_showcase_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(ux_showcase_width, 0), "Showcase");
    ui_panel_set_resizable(panel, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_right,
        .min = make_dim(ux_showcase_min_width, 0),
        .max = make_dim(ux_showcase_max_width, 0),
    });

    struct ux_showcase *sc = mem_alloc_t(sc);
    ux_showcase_init_widgets(sc, panel);
    ux_showcase_build_layout(sc);
    ux_showcase_update(sc);

    *state = (struct ux_view_state) {
        .state = sc, .view = ux_view_showcase, .slots = ux_slot_left, .panel = panel,
        .fn = {
            .free = ux_showcase_free, .show = ux_showcase_show,
            .hide = ux_showcase_hide, .event = ux_showcase_event,
            .elem = ux_showcase_elem, .elem_list = ux_showcase_elem_list,
        },
    };
}

static void ux_showcase_free(void *state)
{
    struct ux_showcase *sc = state;
    ui_dialog_free(sc->ui.confirm);
    ui_dialog_free(sc->ui.alert);
    ui_file_dialog_free(sc->ui.file_open);
    ui_file_dialog_free(sc->ui.file_save);
    ui_file_dialog_free(sc->ui.file_folder);
    ui_panel_free(sc->ui.panel);
    mem_free(sc);
}


// -----------------------------------------------------------------------------
// show / hide
// -----------------------------------------------------------------------------

static void ux_showcase_show(void *state)
{
    struct ux_showcase *sc = state;
    ux_showcase_update(sc);
    if (ui_tabs_selected(&sc->ui.tabs) == ux_showcase_tab_inspector && sc->ui.sec_light.open)
        ui_input_focus(&sc->ui.name);
}

static void ux_showcase_set_palette_h(struct ux_showcase *sc, unit h)
{
    sc->palette_h = h;
    ui_node_set_h(&sc->ui.panel->layout, sc->pane_palette, ui_px(h));
}

static void ux_showcase_hide(void *state)
{
    struct ux_showcase *sc = state;
    if (ui_menu_is_open(sc) || ui_menu_is_open(&sc->ui.falloff))
        ui_menu_close_popup();
    ui_dialog_close(sc->ui.confirm);
    ui_dialog_close(sc->ui.alert);
    ui_file_dialog_close(sc->ui.file_open);
    ui_file_dialog_close(sc->ui.file_save);
    ui_file_dialog_close(sc->ui.file_folder);
    ui_scroll_to(&sc->ui.scroll_inspector, 0, 0);
    ux_showcase_set_palette_h(sc, ux_showcase_palette_init);
    ui_panel_resize(sc->ui.panel, make_dim(ux_showcase_width, 0));
    ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// update
// -----------------------------------------------------------------------------

static void ux_showcase_update_visibility(struct ux_showcase *sc)
{
    uint64_t tab = ui_tabs_selected(&sc->ui.tabs);
    ui_node_visible(&sc->ui.panel->layout, sc->body_inspector, tab == ux_showcase_tab_inspector);
    ui_node_visible(&sc->ui.panel->layout, sc->body_lists, tab == ux_showcase_tab_lists);
    ui_node_visible(&sc->ui.panel->layout, sc->body_dialogs, tab == ux_showcase_tab_dialogs);
}

static void ux_showcase_update(struct ux_showcase *sc)
{
    strbuf_utoa(strbuf_clear(ui_set(&sc->ui.count)), sc->clicks, ux_showcase_count_width);
    ux_showcase_update_visibility(sc);
}

[[gnu::format(printf, 2, 3)]]
static void ux_showcase_set_status(struct ux_showcase *sc, const char *fmt, ...)
{
    va_list args = {0};
    va_start(args, fmt);
    const char *msg = strbuf_vsetf(ui_set(&sc->ui.dialog_status), fmt, args);
    va_end(args);

    ux_log(st_info, "showcase %s", msg);
}

static void ux_showcase_reset_inspector(struct ux_showcase *sc)
{
    ui_input_set(&sc->ui.name, "Tavern Hearth");
    (void) ui_dropdown_select(&sc->ui.falloff, 1);
    ui_slider_set(&sc->ui.radius, 15.0);
    ui_slider_set(&sc->ui.offset, 0.0);
    ui_color_set(&sc->ui.color, ux_showcase_presets[0]);
    ui_checkbox_set_checked(&sc->ui.shadows, true);
    ui_checkbox_set_checked(&sc->ui.hard_edges, false);
    ux_log(st_info, "showcase reset defaults");
}


// -----------------------------------------------------------------------------
// context menu & dialogs
// -----------------------------------------------------------------------------

static void ux_showcase_open_menu(struct ux_showcase *sc, const struct rect *anchor, struct pos pos)
{
    if (anchor) ui_menu_begin_anchored(sc, *anchor, 0, true);
    else ui_menu_begin(sc, pos);

    ui_menu_item(ux_showcase_menu_dup,
            .text = "Duplicate", .icon = icon_copy, .shortcut = make_ui_shortcut('d', ev_mods_ctrl));
    ui_menu_item(ux_showcase_menu_snap,
            .text = "Snap to Grid", .icon = icon_snap, .shortcut = make_ui_shortcut('g', ev_mods_nil),
            .checked = sc->snap_grid);
    ui_menu_sep();

    if (ui_menu_sub_begin("Arrange", icon_layers)) {
        ui_menu_item(ux_showcase_menu_fwd, .text = "Bring Forward", .icon = icon_chevron_up);
        ui_menu_item(ux_showcase_menu_back, .text = "Send Backward", .icon = icon_chevron_down);
        ui_menu_sub_end();
    }

    ui_menu_item(ux_showcase_menu_group, .text = "Group", .icon = icon_folder, .disabled = true);
    ui_menu_sep();
    ui_menu_item(ux_showcase_menu_delete,
            .text = "Delete", .icon = icon_trash, .shortcut = make_ui_shortcut(ev_key_delete, ev_mods_nil),
            .danger = true);

    ui_menu_open();
}

static void ux_showcase_poll_menu(struct ux_showcase *sc)
{
    uint64_t picked = ui_menu_poll(sc);
    if (!picked) return;

    switch (picked)
    {
    case ux_showcase_menu_dup:    { ux_showcase_set_status(sc, "Menu: Duplicate"); break; }
    case ux_showcase_menu_snap: {
        sc->snap_grid = !sc->snap_grid;
        ux_showcase_set_status(sc, "Menu: Snap %s", sc->snap_grid ? "On" : "Off");
        break;
    }
    case ux_showcase_menu_fwd:    { ux_showcase_set_status(sc, "Menu: Bring Forward"); break; }
    case ux_showcase_menu_back:   { ux_showcase_set_status(sc, "Menu: Send Backward"); break; }
    case ux_showcase_menu_delete: { ux_showcase_set_status(sc, "Menu: Delete"); break; }
    default:                      { break; }
    }
}

static void ux_showcase_poll_file_dialog(
        struct ux_showcase *sc, struct ui_file_dialog *fd, const char *verb)
{
    enum ui_dialog_res res = ui_file_dialog_event(fd);
    if (res == ui_dialog_none) return;
    if (res == ui_dialog_cancel) {
        ux_showcase_set_status(sc, "%s: Cancelled", verb);
        return;
    }

    struct str name = path_base(ui_file_dialog_path(fd));
    ux_showcase_set_status(sc, "%s: %.*s", verb, str_fmt_n(name, 40));
}

static void ux_showcase_poll_modals(struct ux_showcase *sc)
{
    enum ui_dialog_res confirm_res = ui_dialog_event(sc->ui.confirm);
    if (confirm_res == ui_dialog_ok) ux_showcase_set_status(sc, "Confirm: Delete");
    else if (confirm_res == ui_dialog_cancel) ux_showcase_set_status(sc, "Confirm: Cancelled");

    enum ui_dialog_res alert_res = ui_dialog_event(sc->ui.alert);
    if (alert_res == ui_dialog_ok) ux_showcase_set_status(sc, "Alert: OK");
    else if (alert_res == ui_dialog_cancel) ux_showcase_set_status(sc, "Alert: Dismissed");

    ux_showcase_poll_file_dialog(sc, sc->ui.file_open, "Open");
    ux_showcase_poll_file_dialog(sc, sc->ui.file_save, "Save");
    ux_showcase_poll_file_dialog(sc, sc->ui.file_folder, "Folder");
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static void ux_showcase_event_inspector(struct ux_showcase *sc)
{
    if (ui_input_event(&sc->ui.name))
        ux_log(st_info, "showcase input: %s", strbuf_cstr(&sc->ui.name.buf));

    (void) ui_dropdown_event(&sc->ui.falloff);
    (void) ui_slider_event(&sc->ui.radius);
    (void) ui_slider_event(&sc->ui.offset);
    (void) ui_color_event(&sc->ui.color);
    (void) ui_checkbox_event(&sc->ui.shadows);
    (void) ui_checkbox_event(&sc->ui.hard_edges);

    if (ui_button_event(&sc->ui.apply)) {
        sc->clicks++;
        ux_showcase_update(sc);
        ux_log(st_info, "showcase apply (%lu)", sc->clicks);
    }
    if (ui_button_event(&sc->ui.reset)) ux_showcase_reset_inspector(sc);
    (void) ui_button_event(&sc->ui.bake);

    if (ui_button_event(&sc->ui.busy)) {
        if (ui_button_checked(&sc->ui.busy)) ui_progress_set_indeterminate(&sc->ui.progress, true);
        else ui_progress_set(&sc->ui.progress, 0.64f);
    }

    if (ui_link_event(&sc->ui.reset_link)) {
        sc->clicks = 0;
        ux_showcase_update(sc);
        ux_log(st_info, "showcase reset");
    }

    if (ui_button_event(&sc->ui.menu_btn))
        ux_showcase_open_menu(sc, &sc->ui.menu_btn.w.r, pos_nil());
}

static void ux_showcase_event_lists(struct ux_showcase *sc)
{
    if (ui_splitter_event(&sc->ui.split))
        ux_showcase_set_palette_h(sc, sc->palette_h);

    (void) ui_list_event(&sc->ui.list);
    (void) ui_tree_event(&sc->ui.tree);
}

static void ux_showcase_event_dialogs(struct ux_showcase *sc)
{
    if (ui_button_event(&sc->ui.open_menu))    ux_showcase_open_menu(sc, &sc->ui.open_menu.w.r, pos_nil());
    if (ui_button_event(&sc->ui.open_confirm)) ui_dialog_open(sc->ui.confirm);
    if (ui_button_event(&sc->ui.open_alert))   ui_dialog_open(sc->ui.alert);
    if (ui_button_event(&sc->ui.open_file))    ui_file_dialog_open(sc->ui.file_open, nullptr, nullptr);
    if (ui_button_event(&sc->ui.save_file))    ui_file_dialog_open(sc->ui.file_save, nullptr, "tavern.locus");
    if (ui_button_event(&sc->ui.pick_folder))  ui_file_dialog_open(sc->ui.file_folder, nullptr, nullptr);
}

static void ux_showcase_event(void *state)
{
    struct ux_showcase *sc = state;

    ux_showcase_poll_modals(sc);
    ux_showcase_poll_menu(sc);

    if (ui_tabs_event(&sc->ui.tabs) == ui_tabs_ev_select)
        ux_showcase_update(sc);

    switch (ui_tabs_selected(&sc->ui.tabs))
    {
    case ux_showcase_tab_inspector: { ux_showcase_event_inspector(sc); break; }
    case ux_showcase_tab_lists:     { ux_showcase_event_lists(sc); break; }
    case ux_showcase_tab_dialogs:   { ux_showcase_event_dialogs(sc); break; }
    default:                        { break; }
    }

    if (!ui_overlay_blocks_panel(sc->ui.panel) && !ui_capture_any() &&
        ev_click(sc->ui.panel->w.r, ev_button_right)) {
        ux_showcase_open_menu(sc, nullptr, ev_mouse_pos());
    }
}


// -----------------------------------------------------------------------------
// elem
// -----------------------------------------------------------------------------

static struct rect ux_showcase_color_swatch_rect(const struct ux_showcase *sc)
{
    const struct ui_color *c = &sc->ui.color;
    struct rect r = ui_color_swatch_rect(c);
    if (rect_is_nil(r)) return rect_nil();
    if (c->w.node != ui_node_nil)
        return ui_node_clip_rect(&sc->ui.panel->layout, c->w.node, r);
    return r;
}

static const struct ui_file_dialog *ux_showcase_active_fd(const struct ux_showcase *sc)
{
    const struct ui_file_dialog *const fds[] = {
        sc->ui.file_open, sc->ui.file_save, sc->ui.file_folder,
    };
    for (size_t i = 0; i < array_len(fds); ++i) {
        if (ui_file_dialog_is_open(fds[i])) return fds[i];
    }
    return nullptr;
}

static struct rect ux_showcase_elem_modal(const struct ux_showcase *sc, struct str elem)
{
    const struct ui_file_dialog *fd = ux_showcase_active_fd(sc);
    const struct ui_dialog *d = nullptr;
    if (fd && fd->overwrite && ui_dialog_is_open(fd->overwrite)) d = fd->overwrite;
    else if (ui_dialog_is_open(sc->ui.confirm)) d = sc->ui.confirm;
    else if (ui_dialog_is_open(sc->ui.alert))   d = sc->ui.alert;

    if (d) {
        if (str_eq(elem, str_lit("modal")))        return ui_dialog_rect(d);
        if (str_eq(elem, str_lit("modal_ok")))     return ui_dialog_btn_rect(d, ui_dialog_ok);
        if (str_eq(elem, str_lit("modal_cancel"))) return ui_dialog_btn_rect(d, ui_dialog_cancel);
    }

    if (!fd) return rect_nil();
    if (str_eq(elem, str_lit("file_dialog"))) return ui_file_dialog_rect(fd);
    if (str_starts_with(elem, str_lit("file_dialog."))) {
        return ui_file_dialog_elem(
                fd, str_strip_prefix(elem, str_lit("file_dialog.")));
    }
    return rect_nil();
}

static struct rect ux_showcase_elem(void *state, struct str elem)
{
    struct ux_showcase *sc = state;
    static const struct { struct str id; enum ux_showcase_tab tab; } tabs[] = {
        { str_lit("tab_inspector"), ux_showcase_tab_inspector },
        { str_lit("tab_lists"),     ux_showcase_tab_lists },
        { str_lit("tab_dialogs"),   ux_showcase_tab_dialogs },
    };
    for (size_t i = 0; i < array_len(tabs); ++i) {
        if (str_eq(elem, tabs[i].id))
            return ui_tabs_tab_rect(&sc->ui.tabs, tabs[i].tab);
    }

    if (str_eq(elem, str_lit("color_swatch")))
        return ux_showcase_color_swatch_rect(sc);
    if (str_eq(elem, str_lit("color_popover")))
        return ui_color_is_open(&sc->ui.color) ? ui_color_popover_rect() : rect_nil();
    if (str_eq(elem, str_lit("menu")) || str_eq(elem, str_lit("submenu"))) {
        const struct ui_file_dialog *fd = ux_showcase_active_fd(sc);
        bool own = ui_menu_is_open(sc) || ui_menu_is_open(&sc->ui.falloff) ||
            (fd && ui_menu_is_open(&fd->filter));
        return own ? ui_menu_rect(str_eq(elem, str_lit("submenu")) ? 1 : 0) : rect_nil();
    }
    return ux_showcase_elem_modal(sc, elem);
}

static void ux_showcase_elem_list(void *state, ui_id_arr *out)
{
    static const char *const extras[] = {
        "tab_inspector", "tab_lists", "tab_dialogs",
        "color_swatch", "color_popover", "menu", "submenu",
        "modal", "modal_ok", "modal_cancel",
        "file_dialog", "file_dialog.ok", "file_dialog.cancel",
        "file_dialog.up", "file_dialog.hidden",
    };

    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = ux_showcase_elem(state, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
}
