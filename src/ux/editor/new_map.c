/* new_map.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & shared tables
// -----------------------------------------------------------------------------

constexpr unit ux_new_map_w          = 480;
constexpr unit ux_new_map_grid_h     = 312;
constexpr unit ux_new_map_print_h    = 408;
constexpr unit ux_new_map_save_row_h = 34;
constexpr unit ux_new_map_min_w      = 400;
constexpr unit ux_new_map_min_h      = 300;
constexpr unit ux_new_map_lbl_w      = 104;
constexpr uint64_t ux_new_map_user_base = 1000U;

static const struct ux_grid_form_ids ux_new_map_form_ids = {
    .mode_grid    = "new_map_mode_grid",
    .mode_print   = "new_map_mode_print",
    .w            = "new_map_w",
    .h            = "new_map_h",
    .swap         = "new_map_swap",
    .paper        = "new_map_paper",
    .paper_unit   = "new_map_paper_unit",
    .paper_w      = "new_map_paper_w",
    .paper_h      = "new_map_paper_h",
    .paper_swap   = "new_map_paper_swap",
    .margin       = "new_map_margin",
    .kind         = "new_map_kind",
    .cell_scale   = "new_map_cell_scale",
    .unit         = "new_map_unit",
    .cell_in_1    = "new_map_cell_in_1",
    .cell_in_half = "new_map_cell_in_half",
    .cell_in      = "new_map_cell_in",
    .ppi_70       = "new_map_ppi_70",
    .ppi_100      = "new_map_ppi_100",
    .ppi_140      = "new_map_ppi_140",
    .ppi_150      = "new_map_ppi_150",
    .ppi_300      = "new_map_ppi_300",
    .ppi          = "new_map_ppi",
};

struct ux_new_map
{
    struct ux_editor *ed;
    struct ui_modal modal;
    struct ux_grid_form form;
    bool valid;
    bool form_valid;
    bool save_as_open;
    const char *save_err;
    struct strbuf last_pnm;

    ui_node node_save_as;

    struct
    {
        struct ui_scroll scroll;
        struct ui_label lbl_name, lbl_preset, lbl_pname;
        struct ui_input name, preset_name;
        struct ui_dropdown preset;
        struct ui_button preset_update, preset_save_as, preset_manage;
        struct ui_button preset_save, preset_cancel;
        struct ui_sep sep_top, sep;
        struct ui_label summary;
        struct ui_button cancel, create;
    } ui;
};

static void ux_new_map_modal_event(struct ui_modal *);
static void ux_new_map_modal_dismiss(struct ui_modal *);

static const struct ui_modal_ops ux_new_map_modal_ops = {
    .event = ux_new_map_modal_event,
    .dismiss = ux_new_map_modal_dismiss,
};


// -----------------------------------------------------------------------------
// preset dropdown & validation
// -----------------------------------------------------------------------------

static bool ux_new_map_owns_menu(const struct ux_new_map *nm)
{
    return ui_menu_is_open(&nm->ui.preset)
        || ux_grid_form_owns_menu(&nm->form);
}

static const struct map_preset_def *ux_new_map_selected_user(
        const struct ux_new_map *nm)
{
    uint64_t sel = ui_dropdown_selected(&nm->ui.preset);
    if (sel < ux_new_map_user_base) return nullptr;
    size_t ix = (size_t) (sel - ux_new_map_user_base);
    const struct map_preset_cfg *cfg = session_presets();
    if (ix >= cfg->user.len) return nullptr;
    return &cfg->user.v[ix];
}

static void ux_new_map_rebuild_presets(
        struct ux_new_map *nm, struct str select_name)
{
    ui_dropdown_clear(&nm->ui.preset);

    uint64_t sel_id = 0;
    const struct map_preset_cfg *cfg = session_presets();
    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct map_preset_def *u = &cfg->user.v[i];
        uint64_t id = ux_new_map_user_base + (uint64_t) i;
        ui_dropdown_add(&nm->ui.preset, (struct ui_dropdown_item) {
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
        ui_dropdown_add(&nm->ui.preset, (struct ui_dropdown_item) {
            .id = (uint64_t) p->id, .str = p->label,
        });
        if (!sel_id && def_b == p) sel_id = (uint64_t) p->id;
    }

    if (!sel_id) sel_id = (uint64_t) map_preset_default_for(cfg->units);
    (void) ui_dropdown_select(&nm->ui.preset, sel_id);
}

static void ux_new_map_apply_selected_preset(struct ux_new_map *nm)
{
    uint64_t sel = ui_dropdown_selected(&nm->ui.preset);
    const struct map_preset_def *u = ux_new_map_selected_user(nm);
    if (u) {
        ux_grid_form_load_preset(&nm->form, u);
        return;
    }

    if (sel > map_preset_nil && sel < map_preset_len) {
        locus_cleanup(map_preset_def_free) struct map_preset_def b =
            map_preset_def_from_builtin((enum map_preset_id) sel, session_unit_system());
        ux_grid_form_load_preset(&nm->form, &b);
    }
}

static void ux_new_map_fit_height(struct ux_new_map *nm)
{
    unit h = (nm->form.mode == map_size_print) ? ux_new_map_print_h : ux_new_map_grid_h;
    if (nm->save_as_open) h += ux_new_map_save_row_h;

    struct rect area = engine_area();
    unit max_h = area.h - ui_st.modal.max_margin * 2;
    if (max_h > 0) h = locus_min(h, max_h);
    h = locus_max(h, ux_new_map_min_h);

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

static void ux_new_map_set_save_as_open(struct ux_new_map *nm, bool open)
{
    nm->save_as_open = open;
    nm->save_err = nullptr;
    ui_node_visible(ui_modal_layout(&nm->modal), nm->node_save_as, open);
    ux_new_map_fit_height(nm);
    if (open) {
        ui_input_set_end(&nm->ui.preset_name, "");
        strbuf_clear(&nm->last_pnm);
        ui_input_focus(&nm->ui.preset_name);
    }
}

static void ux_new_map_set_err(struct ux_new_map *nm, const char *msg)
{
    nm->valid = false;
    nm->ui.summary.s = &ui_st.label.error;
    strbuf_set_cstr(ui_set(&nm->ui.summary), msg);
    ui_widget_disable(&nm->ui.create);
}

static void ux_new_map_validate(struct ux_new_map *nm, struct map_grid *grid_out)
{
    struct map_preset_def cur = {0};
    struct map_grid g = {0};
    const char *form_err = nullptr;
    nm->form_valid = ux_grid_form_read_preset(&nm->form, &cur, &g, &form_err);

    const struct map_preset_def *sel_u = ux_new_map_selected_user(nm);
    bool can_update = nm->form_valid && sel_u && !map_preset_def_eq(&cur, sel_u);
    bool can_save_as = nm->form_valid && session_presets()->user.len < map_max_user_presets;
    ui_widget_disabled(&nm->ui.preset_update, !can_update);
    ui_widget_disabled(&nm->ui.preset_save_as, !can_save_as);

    if (nm->save_as_open) {
        struct str pnm = ui_input_str(&nm->ui.preset_name);
        bool pnm_ok = nm->form_valid
            && map_valid_name(pnm)
            && !map_preset_is_builtin_name(pnm);
        ui_widget_disabled(&nm->ui.preset_save, !pnm_ok);
    }

    struct str name = ui_input_str(&nm->ui.name);
    if (!map_valid_name(name)) {
        ux_new_map_set_err(nm, "Map name required (1..128)");
        return;
    }
    if (!nm->form_valid) {
        ux_new_map_set_err(nm, form_err ? form_err : "Invalid grid settings");
        return;
    }

    nm->valid = true;
    ui_widget_enable(&nm->ui.create);
    if (nm->save_err) {
        nm->ui.summary.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&nm->ui.summary), nm->save_err);
    }
    else {
        nm->ui.summary.s = &ui_st.label.mono_sm;
        ux_grid_form_fmt_summary(&g, nm->form.mode, nm->form.paper_unit, ui_set(&nm->ui.summary));
    }
    if (grid_out) *grid_out = g;
}

static void ux_new_map_save_user_preset(struct ux_new_map *nm, struct str name)
{
    nm->save_err = nullptr;
    struct str trimmed = str_trim(name);
    if (!map_valid_name(trimmed)) {
        nm->save_err = "Preset name required (1..128)";
        return;
    }
    if (map_preset_is_builtin_name(trimmed)) {
        nm->save_err = "Cannot overwrite built-in preset";
        return;
    }

    locus_cleanup(map_preset_def_free) struct map_preset_def cur = {0};
    const char *err = nullptr;
    if (!ux_grid_form_read_preset(&nm->form, &cur, nullptr, &err)) {
        nm->save_err = err ? err : "Invalid preset settings";
        return;
    }
    cur.name = strbuf_from(trimmed);

    bool existed = map_preset_cfg_find_user_c(session_presets(), trimmed) != nullptr;
    if (!ux_editor_upsert_preset(&cur)) {
        nm->save_err = "Unable to save preset (limit reached)";
        return;
    }

    ux_new_map_rebuild_presets(nm, trimmed);
    ux_new_map_set_save_as_open(nm, false);
    ux_log(st_info, "%s preset '%.*s'",
            existed ? "Updated" : "Saved", str_fmt_n(trimmed, 48));
}

static void ux_new_map_commit(struct ux_new_map *nm)
{
    struct map_grid g = {0};
    ux_new_map_validate(nm, &g);
    if (!nm->valid) return;

    struct str name = ui_input_str(&nm->ui.name);

    const map_layer_def_arr *def_layers = session_default_layers();
    struct map *m = map_alloc((struct map_opts) {
        .name = name,
        .grid = g,
        .default_layers = def_layers->v,
        .default_layers_len = def_layers->len,
    });
    ui_modal_close(&nm->modal);
    ux_editor_reset_map(m);
}


// -----------------------------------------------------------------------------
// modal events & layout
// -----------------------------------------------------------------------------

static void ux_new_map_modal_dismiss(struct ui_modal *m)
{
    struct ux_new_map *nm = ux_editor()->new_map;
    if (nm && &nm->modal == m && ux_new_map_owns_menu(nm))
        ui_menu_close_popup();
}

static void ux_new_map_modal_event(struct ui_modal *m)
{
    struct ux_editor *ed = ux_editor();
    struct ux_new_map *nm = ed->new_map;
    assert(nm && &nm->modal == m);

    if (ui_button_event(&nm->ui.cancel)) {
        ui_modal_close(&nm->modal);
        return;
    }
    if (ui_button_event(&nm->ui.create)) {
        ux_new_map_commit(nm);
        return;
    }
    if (ui_button_event(&nm->ui.preset_manage)) {
        ui_modal_close(&nm->modal);
        ux_editor_open_prefs_presets();
        return;
    }

    if (ui_dropdown_event(&nm->ui.preset)) {
        ux_new_map_apply_selected_preset(nm);
        ux_new_map_set_save_as_open(nm, false);
    }

    if (ui_button_event(&nm->ui.preset_update)) {
        const struct map_preset_def *sel_u = ux_new_map_selected_user(nm);
        if (sel_u) {
            locus_cleanup(strbuf_free) struct strbuf pname = strbuf_clone(&sel_u->name);
            ux_new_map_save_user_preset(nm, strbuf_str(&pname));
        }
    }

    if (ui_button_event(&nm->ui.preset_save_as))
        ux_new_map_set_save_as_open(nm, !nm->save_as_open);

    if (nm->save_as_open) {
        bool sub_pnm = ui_input_event(&nm->ui.preset_name);
        struct str cur_pnm = strbuf_str(&nm->ui.preset_name.buf);
        if (!str_eq(cur_pnm, strbuf_str(&nm->last_pnm))) {
            strbuf_set(&nm->last_pnm, cur_pnm);
            nm->save_err = nullptr;
        }
        bool cancel_pnm = ui_button_event(&nm->ui.preset_cancel);
        bool save_pnm = ui_button_event(&nm->ui.preset_save);
        if (cancel_pnm)
            ux_new_map_set_save_as_open(nm, false);
        else if (save_pnm || sub_pnm)
            ux_new_map_save_user_preset(nm, ui_input_str(&nm->ui.preset_name));
    }

    bool sub = ui_input_event(&nm->ui.name);
    enum map_size_mode prev_mode = nm->form.mode;
    uint32_t fev = ux_grid_form_event(&nm->form);
    if (fev & ux_grid_ev_submitted) sub = true;
    if (fev & ux_grid_ev_changed) nm->save_err = nullptr;
    if (nm->form.mode != prev_mode)
        ux_new_map_fit_height(nm);

    ux_new_map_validate(nm, nullptr);

    if (sub && nm->valid)
        ux_new_map_commit(nm);
}

static void ux_new_map_build_layout(struct ux_new_map *nm)
{
    struct ui_panel *panel = ui_modal_panel(&nm->modal);
    ui_layout_build(panel) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm) {
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm, .scroll = &nm->ui.scroll) {
                ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
                        .align = ui_align_center,
                        .cols = { ui_px(ux_new_map_lbl_w), ui_grow(1) }) {
                    ui_item(&nm->ui.lbl_name);
                    ui_item(&nm->ui.name, .w = ui_grow(1));
                    ui_item(&nm->ui.lbl_preset);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&nm->ui.preset, .w = ui_grow(1));
                        ui_item(&nm->ui.preset_update,  .w = ui_px(ui_ctrl_h));
                        ui_item(&nm->ui.preset_save_as, .w = ui_px(ui_ctrl_h));
                        ui_item(&nm->ui.preset_manage,  .w = ui_px(ui_ctrl_h));
                    }
                }

                ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center,
                        .cols = { ui_px(ux_new_map_lbl_w), ui_grow(1) },
                        .hidden = true, .handle = &nm->node_save_as) {
                    ui_item(&nm->ui.lbl_pname);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&nm->ui.preset_name, .w = ui_grow(1));
                        ui_item(&nm->ui.preset_save);
                        ui_item(&nm->ui.preset_cancel, .w = ui_px(ui_ctrl_h));
                    }
                }

                ui_item(&nm->ui.sep_top, .w = ui_grow(1));
                ux_grid_form_build(&nm->form, &panel->layout, ux_new_map_lbl_w);
            }

            ui_item(&nm->ui.sep, .w = ui_grow(1));
            ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&nm->ui.summary);
                ui_spacer();
                ui_item(&nm->ui.cancel);
                ui_item(&nm->ui.create);
            }
        }
    }
}

static struct ux_new_map *ux_new_map_alloc(struct ux_editor *ed)
{
    struct ux_new_map *nm = mem_alloc_t(nm);
    *nm = (struct ux_new_map) {
        .ed = ed,
        .node_save_as = ui_node_nil,
        .modal = ui_modal(
                .title = "New Map", .id = "new_map",
                .size = make_dim(ux_new_map_w, ux_new_map_print_h),
                .min_size = make_dim(ux_new_map_min_w, ux_new_map_min_h),
                .closable = true, .resizable = true, .ops = &ux_new_map_modal_ops),
        .ui = {
            .scroll         = ui_scroll_new(ui_scroll_vert),
            .lbl_name       = ui_label(.text = "Map Name",    .variant = ui_label_small),
            .lbl_preset     = ui_label(.text = "Preset",      .variant = ui_label_small),
            .lbl_pname      = ui_label(.text = "Save Preset", .variant = ui_label_small),
            .name           = ui_input(.placeholder = "Map name...", .max_len = map_name_max, .id = "new_map_name"),
            .preset         = ui_dropdown(.id = "new_map_preset"),
            .preset_update  = ui_button(.icon = icon_file_save, .variant = ui_btn_ghost, .id = "new_map_preset_update", .tooltip = "Update selected user preset"),
            .preset_save_as = ui_button(.icon = icon_plus,      .variant = ui_btn_ghost, .id = "new_map_preset_save_as", .tooltip = "Save as new user preset"),
            .preset_manage  = ui_button(.icon = icon_settings,  .variant = ui_btn_ghost, .id = "new_map_preset_manage", .tooltip = "Manage presets"),
            .preset_name    = ui_input(.placeholder = "Preset name...", .max_len = map_name_max, .id = "new_map_preset_name"),
            .preset_save    = ui_button(.text = "Save", .variant = ui_btn_primary, .id = "new_map_preset_save"),
            .preset_cancel  = ui_button(.icon = icon_close, .variant = ui_btn_ghost, .id = "new_map_preset_cancel", .tooltip = "Cancel"),
            .sep_top        = ui_sep(),
            .sep            = ui_sep(),
            .summary        = ui_label(.str = ui_str_buf_new(80), .variant = ui_label_mono_sm, .id = "new_map_summary"),
            .cancel         = ui_button(.text = "Cancel", .id = "new_map_cancel"),
            .create         = ui_button(.text = "Create", .variant = ui_btn_primary, .id = "new_map_create"),
        },
    };

    ux_grid_form_init(&nm->form, &ux_new_map_form_ids, (struct ux_grid_form_opts) {
        .has_sizing = true,
        .live_edit = false,
        .unit_w = 88,
    });
    ux_new_map_build_layout(nm);
    return nm;
}


// -----------------------------------------------------------------------------
// editor hooks
// -----------------------------------------------------------------------------

static void ux_new_map_free(struct ux_editor *ed)
{
    if (!ed || !ed->new_map) return;
    if (ux_new_map_owns_menu(ed->new_map)) ui_menu_close_popup();
    strbuf_free(&ed->new_map->last_pnm);
    ux_grid_form_free(&ed->new_map->form);
    ui_modal_free(&ed->new_map->modal);
    mem_free(ed->new_map);
    ed->new_map = nullptr;
}

static void ux_new_map_close(struct ux_editor *ed)
{
    if (!ed || !ed->new_map) return;
    if (ux_new_map_owns_menu(ed->new_map)) ui_menu_close_popup();
    ui_modal_close(&ed->new_map->modal);
}

static void ux_new_map_open(struct ux_editor *ed)
{
    if (!ed->new_map) ed->new_map = ux_new_map_alloc(ed);
    struct ux_new_map *nm = ed->new_map;
    if (ui_modal_is_open(&nm->modal)) return;

    ui_menu_close_popup();
    ui_color_close_popup();

    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_cfg_resolve_default(session_presets());
    ux_new_map_rebuild_presets(nm, strbuf_str(&def.name));
    ux_grid_form_load_preset(&nm->form, &def);
    ux_new_map_set_save_as_open(nm, false);

    ui_input_set_end(&nm->ui.name, "Untitled");
    ux_new_map_validate(nm, nullptr);

    if (ui_modal_open(&nm->modal)) {
        ui_input_focus(&nm->ui.name);
        ui_input_select_all(&nm->ui.name);
    }
}

static struct rect ux_new_map_elem(const struct ux_editor *ed, struct str elem)
{
    const struct ux_new_map *nm = ed ? ed->new_map : nullptr;
    if (!nm || !ui_modal_is_open(&nm->modal)) return rect_nil();
    if (str_eq(elem, str_lit("menu")) && ux_new_map_owns_menu(nm))
        return ui_menu_rect(0);
    return ui_modal_elem(&nm->modal, elem);
}

static void ux_new_map_elem_list(const struct ux_editor *ed, ui_id_arr *out)
{
    const struct ux_new_map *nm = ed ? ed->new_map : nullptr;
    if (!nm || !ui_modal_is_open(&nm->modal)) return;
    ui_modal_list_ids(&nm->modal, out);
    if (ux_new_map_owns_menu(nm)) {
        struct rect mr = ui_menu_rect(0);
        if (mr.w > 0 && mr.h > 0) arr_push(out, "menu");
    }
}
