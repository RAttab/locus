/* new_map.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & shared tables
// -----------------------------------------------------------------------------

constexpr unit panels_new_map_w          = 480;
constexpr unit panels_new_map_grid_h     = 346;
constexpr unit panels_new_map_print_h    = 442;
constexpr unit panels_new_map_save_row_h = 34;
constexpr unit panels_new_map_min_w      = 400;
constexpr unit panels_new_map_min_h      = 300;
constexpr unit panels_new_map_lbl_w      = 104;
constexpr uint64_t panels_new_map_user_base = 1000U;

struct panels_new_map
{
    struct ui_modal modal;
    struct panels_grid_form form;
    struct { bool all, form; } valid;
    struct { bool open; const char *err; ui_node node; } save_as;

    struct
    {
        struct ui_scroll scroll;
        struct ui_input name;

        struct
        {
            struct ui_dropdown dd;
            struct ui_button update, manage;
            struct
            {
                struct ui_button open, save, cancel;
                struct ui_input name;
            } save_as;
        } preset;

        struct ui_dropdown palette;
        struct ui_label summary;
        struct ui_button cancel, create;
    } ui;
};

static void panels_new_map_modal_event(struct ui_modal *);
static void panels_new_map_modal_dismiss(struct ui_modal *);

static const struct ui_modal_ops panels_new_map_modal_ops = {
    .event = panels_new_map_modal_event,
    .dismiss = panels_new_map_modal_dismiss,
};


// -----------------------------------------------------------------------------
// preset dropdown & validation
// -----------------------------------------------------------------------------

static const struct map_preset_def *panels_new_map_selected_user(
        const struct panels_new_map *nm)
{
    uint64_t sel = ui_dropdown_selected(&nm->ui.preset.dd);
    if (sel < panels_new_map_user_base) return nullptr;
    size_t ix = (size_t) (sel - panels_new_map_user_base);
    const struct map_preset_cfg *cfg = session_presets();
    if (ix >= cfg->user.len) return nullptr;
    return &cfg->user.v[ix];
}

static void panels_new_map_rebuild_presets(
        struct panels_new_map *nm, struct str select_name)
{
    ui_dropdown_clear(&nm->ui.preset.dd);

    uint64_t sel_id = 0;
    const struct map_preset_cfg *cfg = session_presets();
    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct map_preset_def *u = &cfg->user.v[i];
        uint64_t id = panels_new_map_user_base + (uint64_t) i;
        ui_dropdown_add(&nm->ui.preset.dd, (struct ui_dropdown_item) {
            .id = id, .str = strbuf_str(&u->name),
        });
        if (select_name.len && str_eq_ci(strbuf_str(&u->name), select_name))
            sel_id = id;
    }

    const struct map_preset *def_b = (!sel_id && select_name.len)
        ? map_preset_find_any(select_name) : nullptr;
    size_t n_builtin = map_preset_count();
    for (size_t i = 0; i < n_builtin; ++i) {
        const struct map_preset *p = map_preset_at(i);
        ui_dropdown_add(&nm->ui.preset.dd, (struct ui_dropdown_item) {
            .id = (uint64_t) p->id, .str = p->label,
        });
        if (!sel_id && def_b == p) sel_id = (uint64_t) p->id;
    }

    if (!sel_id) sel_id = (uint64_t) map_preset_default_for(cfg->units);
    (void) ui_dropdown_select(&nm->ui.preset.dd, sel_id);
}

static void panels_new_map_rebuild_palettes(struct panels_new_map *nm)
{
    ui_dropdown_clear(&nm->ui.palette);

    const struct map_palette_cfg *cfg = session_palettes();
    struct str def_name = strbuf_str(&cfg->default_name);
    uint64_t sel_id = 0;

    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct map_palette *u = &cfg->user.v[i];
        uint64_t id = panels_new_map_user_base + (uint64_t) i;
        ui_dropdown_add(&nm->ui.palette, (struct ui_dropdown_item) {
            .id = id, .str = strbuf_str(&u->name),
        });
        if (def_name.len && str_eq_ci(strbuf_str(&u->name), def_name))
            sel_id = id;
    }

    const struct map_palette_preset *def_b = (!sel_id && def_name.len)
        ? map_palette_preset_find_any(def_name) : nullptr;
    size_t n_builtin = map_palette_preset_count();
    for (size_t i = 0; i < n_builtin; ++i) {
        const struct map_palette_preset *p = map_palette_preset_at(i);
        ui_dropdown_add(&nm->ui.palette, (struct ui_dropdown_item) {
            .id = (uint64_t) p->id, .str = p->label,
        });
        if (!sel_id && def_b == p) sel_id = (uint64_t) p->id;
    }

    if (!sel_id) sel_id = (uint64_t) map_palette_preset_default_id;
    (void) ui_dropdown_select(&nm->ui.palette, sel_id);
}

static struct map_palette panels_new_map_selected_palette(const struct panels_new_map *nm)
{
    uint64_t sel = ui_dropdown_selected(&nm->ui.palette);
    if (sel >= panels_new_map_user_base) {
        size_t ix = (size_t) (sel - panels_new_map_user_base);
        const struct map_palette_cfg *cfg = session_palettes();
        if (ix < cfg->user.len) return map_palette_clone(&cfg->user.v[ix]);
    }
    if (sel > map_palette_preset_nil && sel < map_palette_preset_len)
        return map_palette_from_builtin((enum map_palette_preset_id) sel);
    return map_palette_cfg_resolve_default(session_palettes());
}

static void panels_new_map_apply_selected_preset(struct panels_new_map *nm)
{
    uint64_t sel = ui_dropdown_selected(&nm->ui.preset.dd);
    const struct map_preset_def *u = panels_new_map_selected_user(nm);
    if (u) {
        panels_grid_form_load_preset(&nm->form, u);
        return;
    }

    if (sel > map_preset_nil && sel < map_preset_len) {
        locus_cleanup(map_preset_def_free) struct map_preset_def b =
            map_preset_def_from_builtin((enum map_preset_id) sel, session_unit_system());
        panels_grid_form_load_preset(&nm->form, &b);
    }
}

static void panels_new_map_fit_height(struct panels_new_map *nm)
{
    unit h = (nm->form.mode == map_size_print) ? panels_new_map_print_h : panels_new_map_grid_h;
    if (nm->save_as.open) h += panels_new_map_save_row_h;

    struct rect area = engine_area();
    unit max_h = area.h - ui_st.modal.max_margin * 2;
    if (max_h > 0) h = locus_min(h, max_h);
    h = locus_max(h, panels_new_map_min_h);

    struct ui_panel *panel = ui_modal_panel(&nm->modal);
    if (panel->w.size.h != h || panel->w.r.h != h) {
        ui_panel_resize(panel, make_dim(0, h));
        if (panel->w.r.h > 0 && area.h > 0 &&
            panel->w.r.y + panel->w.r.h > area.y + area.h)
        {
            panel->w.r.y = locus_max(area.y, area.y + area.h - panel->w.r.h);
        }
    }
}

static void panels_new_map_set_save_as_open(struct panels_new_map *nm, bool open)
{
    nm->save_as.open = open;
    nm->save_as.err = nullptr;
    ui_node_visible(ui_modal_layout(&nm->modal), nm->save_as.node, open);
    panels_new_map_fit_height(nm);
    if (open) {
        ui_input_set_end(&nm->ui.preset.save_as.name, "");
        ui_input_focus(&nm->ui.preset.save_as.name);
    }
}

static void panels_new_map_set_err(struct panels_new_map *nm, const char *msg)
{
    nm->valid.all = false;
    nm->ui.summary.s = &ui_st.label.error;
    strbuf_set_cstr(ui_set(&nm->ui.summary), msg);
    ui_widget_disable(&nm->ui.create);
}

static void panels_new_map_validate(struct panels_new_map *nm, struct map_grid *grid_out)
{
    struct map_preset_def cur = {0};
    struct map_grid g = {0};
    const char *form_err = nullptr;
    nm->valid.form = panels_grid_form_read_preset(
            &nm->form, (struct panels_grid_form_out) { .preset = &cur, .grid = &g, .err = &form_err });

    const struct map_preset_def *sel_u = panels_new_map_selected_user(nm);
    if (sel_u) cur.export_preset = sel_u->export_preset;
    bool can_update = nm->valid.form && sel_u && !map_preset_def_eq(&cur, sel_u);
    bool can_save_as = nm->valid.form && session_presets()->user.len < map_max_user_presets;
    ui_widget_disabled(&nm->ui.preset.update, !can_update);
    ui_widget_disabled(&nm->ui.preset.save_as.open, !can_save_as);

    if (nm->save_as.open) {
        struct str pnm = ui_input_str(&nm->ui.preset.save_as.name);
        bool pnm_ok = nm->valid.form
            && map_valid_name(pnm)
            && !map_preset_is_builtin_name(pnm);
        ui_widget_disabled(&nm->ui.preset.save_as.save, !pnm_ok);
    }

    struct str name = ui_input_str(&nm->ui.name);
    if (!map_valid_name(name)) {
        panels_new_map_set_err(nm, "Map name required (1..128)");
        return;
    }
    if (!nm->valid.form) {
        panels_new_map_set_err(nm, form_err ? form_err : "Invalid grid settings");
        return;
    }

    nm->valid.all = true;
    ui_widget_enable(&nm->ui.create);
    if (nm->save_as.err) {
        nm->ui.summary.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&nm->ui.summary), nm->save_as.err);
    }
    else {
        nm->ui.summary.s = &ui_st.label.mono_sm;
        panels_grid_form_fmt_summary(&g, nm->form.mode, nm->form.paper.unit, ui_set(&nm->ui.summary));
    }
    if (grid_out) *grid_out = g;
}

static void panels_new_map_save_user_preset(struct panels_new_map *nm, struct str name)
{
    nm->save_as.err = nullptr;
    struct str trimmed = str_trim(name);
    if (!map_valid_name(trimmed)) {
        nm->save_as.err = "Preset name required (1..128)";
        return;
    }
    if (map_preset_is_builtin_name(trimmed)) {
        nm->save_as.err = "Cannot overwrite built-in preset";
        return;
    }

    locus_cleanup(map_preset_def_free) struct map_preset_def cur = {0};
    const char *err = nullptr;
    if (!panels_grid_form_read_preset(
            &nm->form, (struct panels_grid_form_out) { .preset = &cur, .err = &err }))
    {
        nm->save_as.err = err ? err : "Invalid preset settings";
        return;
    }
    cur.name = strbuf_from(trimmed);

    const struct map_preset_def *existing =
        map_preset_cfg_find_user_c(session_presets(), trimmed);
    bool existed = existing != nullptr;
    if (existing && !strbuf_empty(&existing->export_preset))
        strbuf_set(&cur.export_preset, strbuf_str(&existing->export_preset));
    if (!session_upsert_preset(&cur)) {
        nm->save_as.err = "Unable to save preset (limit reached)";
        return;
    }

    panels_new_map_rebuild_presets(nm, trimmed);
    panels_new_map_set_save_as_open(nm, false);
    chrome_log(st_info, "%s preset '%.*s'",
            existed ? "Updated" : "Saved", str_fmt_n(trimmed, 48));
}

static void panels_new_map_commit(struct panels_new_map *nm)
{
    struct map_grid g = {0};
    panels_new_map_validate(nm, &g);
    if (!nm->valid.all) return;

    struct str name = ui_input_str(&nm->ui.name);
    const struct map_preset_def *sel_u = panels_new_map_selected_user(nm);
    locus_cleanup(strbuf_free) struct strbuf linked_ep = strbuf_from(
            (sel_u && !strbuf_empty(&sel_u->export_preset))
                ? strbuf_str(&sel_u->export_preset)
                : ((nm->form.mode == map_size_grid)
                    ? str_lit("vtt-webp")
                    : str_lit("print-match")));

    const map_layer_def_arr *def_layers = session_default_layers();
    locus_cleanup(map_palette_free) struct map_palette pal = panels_new_map_selected_palette(nm);
    struct map *m = map_alloc((struct map_opts) {
        .name = name,
        .grid = g,
        .default_layers = def_layers->v,
        .default_layers_len = def_layers->len,
        .palette = &pal,
    });
    nm->modal.prev_focus = (struct ui_focus_saved) {0};
    chrome_hide(chrome_view_new_map);
    ui_focus_reset();
    session_reset_map(m);
    session_set_map_export_preset(strbuf_str(&linked_ep));
    engine_redraw();
    if (chrome_slot(chrome_slot_back) != chrome_view_editor)
        chrome_show(chrome_view_editor);
}


// -----------------------------------------------------------------------------
// modal events & layout
// -----------------------------------------------------------------------------

static void panels_new_map_reset_ui(struct panels_new_map *nm)
{
    nm->save_as.err = nullptr;
    ui_scroll_to(&nm->ui.scroll, 0, 0);
    ui_panel_resize(ui_modal_panel(&nm->modal),
            make_dim(panels_new_map_w, panels_new_map_print_h));
}

static void panels_new_map_modal_dismiss(struct ui_modal *m)
{
    struct panels_new_map *nm = chrome_state(chrome_view_new_map);
    if (nm && &nm->modal == m)
        panels_new_map_reset_ui(nm);
}

static void panels_new_map_modal_event(struct ui_modal *m)
{
    struct panels_new_map *nm = chrome_state(chrome_view_new_map);
    assert(nm && &nm->modal == m);

    if (ui_button_event(&nm->ui.cancel)) {
        chrome_hide(chrome_view_new_map);
        return;
    }
    if (ui_button_event(&nm->ui.create)) {
        panels_new_map_commit(nm);
        return;
    }
    if (ui_button_event(&nm->ui.preset.manage)) {
        chrome_hide(chrome_view_new_map);
        chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_presets);
        return;
    }

    if (ui_dropdown_event(&nm->ui.preset.dd)) {
        panels_new_map_apply_selected_preset(nm);
        panels_new_map_set_save_as_open(nm, false);
    }
    (void) ui_dropdown_event(&nm->ui.palette);

    if (ui_button_event(&nm->ui.preset.update)) {
        const struct map_preset_def *sel_u = panels_new_map_selected_user(nm);
        if (sel_u) {
            locus_cleanup(strbuf_free) struct strbuf pname = strbuf_clone(&sel_u->name);
            panels_new_map_save_user_preset(nm, strbuf_str(&pname));
        }
    }

    if (ui_button_event(&nm->ui.preset.save_as.open))
        panels_new_map_set_save_as_open(nm, !nm->save_as.open);

    if (nm->save_as.open) {
        enum ui_input_ev pev = ui_input_poll(&nm->ui.preset.save_as.name);
        if (pev & ui_input_ev_changed)
            nm->save_as.err = nullptr;
        bool cancel_pnm = ui_button_event(&nm->ui.preset.save_as.cancel);
        bool save_pnm = ui_button_event(&nm->ui.preset.save_as.save);
        if (cancel_pnm)
            panels_new_map_set_save_as_open(nm, false);
        else if (save_pnm || (pev & ui_input_ev_submitted))
            panels_new_map_save_user_preset(nm, ui_input_str(&nm->ui.preset.save_as.name));
    }

    bool sub = ui_input_event(&nm->ui.name);
    enum map_size_mode prev_mode = nm->form.mode;
    uint32_t fev = panels_grid_form_event(&nm->form);
    if (fev & panels_grid_ev_submitted) sub = true;
    if (fev & panels_grid_ev_changed) nm->save_as.err = nullptr;
    if (nm->form.mode != prev_mode)
        panels_new_map_fit_height(nm);

    panels_new_map_validate(nm, nullptr);

    if (sub && nm->valid.all)
        panels_new_map_commit(nm);
}

static void panels_new_map_build_layout(struct panels_new_map *nm)
{
    struct ui_panel *panel = ui_modal_panel(&nm->modal);
    ui_layout_build(panel) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm, .id_prefix = "new_map_") {
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm, .scroll = &nm->ui.scroll) {
                ui_form(panels_new_map_lbl_w) {
                    ui_field("Map Name", &nm->ui.name);
                    ui_text("Preset", .variant = ui_label_small);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&nm->ui.preset.dd,           .w = ui_grow(1));
                        ui_item(&nm->ui.preset.update,       .w = ui_px(ui_ctrl_h));
                        ui_item(&nm->ui.preset.save_as.open, .w = ui_px(ui_ctrl_h));
                        ui_item(&nm->ui.preset.manage,       .w = ui_px(ui_ctrl_h));
                    }
                    ui_field("Color Palette", &nm->ui.palette);
                }

                ui_form(panels_new_map_lbl_w, .hidden = true, .handle = &nm->save_as.node) {
                    ui_text("Save Preset", .variant = ui_label_small);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&nm->ui.preset.save_as.name,   .w = ui_grow(1));
                        ui_item(&nm->ui.preset.save_as.save);
                        ui_item(&nm->ui.preset.save_as.cancel, .w = ui_px(ui_ctrl_h));
                    }
                }

                ui_rule();
                panels_grid_form_build(&nm->form, &panel->layout, panels_new_map_lbl_w);
            }

            ui_rule();
            ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&nm->ui.summary);
                ui_spacer();
                ui_item(&nm->ui.cancel);
                ui_item(&nm->ui.create);
            }
        }
    }
}

static void panels_new_map_free(void *state)
{
    struct panels_new_map *nm = state;
    ui_modal_free(&nm->modal);
    mem_free(nm);
}

static void panels_new_map_show(void *state)
{
    struct panels_new_map *nm = state;
    panels_new_map_reset_ui(nm);

    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_cfg_resolve_default(session_presets());
    panels_new_map_rebuild_presets(nm, strbuf_str(&def.name));
    panels_new_map_rebuild_palettes(nm);
    panels_grid_form_load_preset(&nm->form, &def);
    panels_new_map_set_save_as_open(nm, false);
    ui_modal_recenter(&nm->modal);

    ui_input_set_end(&nm->ui.name, "Untitled");
    panels_new_map_validate(nm, nullptr);
    ui_input_focus(&nm->ui.name);
    ui_input_select_all(&nm->ui.name);
}

static void panels_new_map_hide(void *state)
{
    panels_new_map_reset_ui((struct panels_new_map *) state);
}

static void panels_new_map_init(struct chrome_view_state *state)
{
    struct panels_new_map *nm = mem_alloc_t(nm);
    *nm = (struct panels_new_map) {
        .save_as = { .node = ui_node_nil },
        .modal = ui_modal(
                .title = "New Map", .id = "new_map",
                .size = make_dim(panels_new_map_w, panels_new_map_print_h),
                .min_size = make_dim(panels_new_map_min_w, panels_new_map_min_h),
                .closable = true, .resizable = true, .ops = &panels_new_map_modal_ops),
        .ui = {
            .scroll  = ui_scroll_new(ui_scroll_vert),
            .name    = ui_input(.placeholder = "Map name...", .max_len = map_name_max, .id = "name"),
            .preset = {
                .dd      = ui_dropdown(.id = "preset"),
                .update  = ui_button(.icon = icon_file_save, .variant = ui_btn_ghost, .id = "preset_update", .tooltip = "Update selected user preset"),
                .manage  = ui_button(.icon = icon_settings,  .variant = ui_btn_ghost, .id = "preset_manage", .tooltip = "Manage presets"),
                .save_as = {
                    .open   = ui_button(.icon = icon_plus,  .variant = ui_btn_ghost, .id = "preset_save_as", .tooltip = "Save as new user preset"),
                    .name   = ui_input(.placeholder = "Preset name...", .max_len = map_name_max, .id = "preset_name"),
                    .save   = ui_button(.text = "Save", .variant = ui_btn_primary, .id = "preset_save"),
                    .cancel = ui_button(.icon = icon_close, .variant = ui_btn_ghost, .id = "preset_cancel", .tooltip = "Cancel"),
                },
            },
            .palette = ui_dropdown(.id = "palette"),
            .summary = ui_label(.str = ui_str_buf_new(80), .variant = ui_label_mono_sm, .id = "summary"),
            .cancel  = ui_button(.text = "Cancel", .id = "cancel"),
            .create  = ui_button(.text = "Create", .variant = ui_btn_primary, .id = "create"),
        },
    };

    panels_grid_form_init(&nm->form, (struct panels_grid_form_opts) {
        .has_sizing = true,
        .live_edit = false,
        .unit_w = 88,
    });
    panels_new_map_build_layout(nm);

    *state = (struct chrome_view_state) {
        .state = nm,
        .view = chrome_view_new_map,
        .modal = &nm->modal,
        .fn = {
            .free = panels_new_map_free,
            .show = panels_new_map_show,
            .hide = panels_new_map_hide,
        },
    };
}
