/* export.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// modal events & preset actions
// -----------------------------------------------------------------------------

static void panels_export_apply_selected_preset(struct panels_export *ex)
{
    struct str name = str_nil();
    struct io_print_opts opts = {0};
    if (!panels_export_selected_preset(ex, &name, &opts)) return;
    strbuf_set(&ex->sel_preset_name, name);
    panels_print_form_load(&ex->form.ui, &opts);
    panels_export_recompute(ex);
    if (!ex->form.err)
        session_set_map_export_opts(&ex->opts, strbuf_str(&ex->sel_preset_name));
}

static void panels_export_save_user_preset(struct panels_export *ex, struct str name)
{
    ex->save_as.err = nullptr;
    struct str trimmed = str_trim(name);
    if (!map_valid_name(trimmed)) {
        ex->save_as.err = "Preset name required (1..128)";
        return;
    }
    if (io_export_preset_is_builtin_name(trimmed)) {
        ex->save_as.err = "Cannot overwrite built-in preset";
        return;
    }

    struct io_print_opts cur = io_print_opts_default();
    const char *err = nullptr;
    if (!panels_print_form_read(&ex->form.ui,
            (struct panels_print_form_out) { .opts = &cur, .err = &err }))
    {
        ex->save_as.err = err ? err : "Invalid export settings";
        return;
    }

    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def def = {
        .name = strbuf_from(trimmed),
        .opts = cur,
    };
    bool existed = io_export_preset_cfg_find_user_c(session_export_presets(), trimmed) != nullptr;
    if (!session_upsert_export_preset(&def)) {
        ex->save_as.err = "Unable to save preset (limit reached)";
        return;
    }

    panels_export_rebuild_presets(ex, trimmed, false);
    panels_export_set_save_as_open(ex, false);
    session_set_map_export_opts(&cur, trimmed);
    chrome_log(st_info, "%s export preset '%.*s'",
            existed ? "Updated" : "Saved", str_fmt_n(trimmed, 48));
}

static void panels_export_apply_recommended(struct panels_export *ex)
{
    if (!ex->plan.ok || !ex->rec.over_cap) return;
    ex->opts.format = ex->rec.format;
    ex->opts.quality = ex->rec.quality ? ex->rec.quality : io_print_def_quality;
    ex->opts.lossless = false;
    ex->opts.ppi = ex->rec.ppi;

    panels_print_form_load(&ex->form.ui, &ex->opts);
    panels_export_sync_preset_match(ex);
    panels_export_recompute(ex);
    if (!ex->form.err)
        session_set_map_export_opts(&ex->opts, strbuf_str(&ex->sel_preset_name));
}

static void panels_export_poll_file_dialog(struct panels_export *ex)
{
    if (!ex->fd.dlg || ex->fd.mode == panels_export_dlg_nil) return;
    enum ui_dialog_res res = ui_file_dialog_event(ex->fd.dlg);
    if (res == ui_dialog_none) return;

    enum panels_export_dlg_mode mode = ex->fd.mode;
    ex->fd.mode = panels_export_dlg_nil;
    if (res != ui_dialog_ok) return;

    struct str path = ui_file_dialog_path(ex->fd.dlg);
    if (!path_is_valid(path)) return;

    struct str parent = path_parent(path);
    if (path_is_dir(parent)) strbuf_set(&ex->fd.dir, parent);

    if (mode == panels_export_dlg_print)
        panels_export_start_job(ex, path);
    else if (mode == panels_export_dlg_portable)
        panels_export_run_portable(path);
    else if (mode == panels_export_dlg_dd)
        panels_export_run_dd(path);
}

static void panels_export_event_print(struct panels_export *ex)
{
    if (ui_dropdown_event(&ex->ui.print.preset.dd)) {
        panels_export_apply_selected_preset(ex);
        panels_export_set_save_as_open(ex, false);
    }

    if (ui_button_event(&ex->ui.print.preset.manage)) {
        chrome_hide(chrome_view_export);
        chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_export);
        return;
    }

    if (ui_button_event(&ex->ui.print.preset.open))
        panels_export_set_save_as_open(ex, !ex->save_as.open);

    if (ex->save_as.open) {
        enum ui_input_ev pev = ui_input_poll(&ex->ui.print.preset.save.name);
        if (pev & ui_input_ev_changed) ex->save_as.err = nullptr;
        bool cancel_p = ui_button_event(&ex->ui.print.preset.save.cancel);
        bool save_p = ui_button_event(&ex->ui.print.preset.save.ok);
        bool esc_p = ev_key_press(ev_key_escape, ev_mods_nil);
        if (cancel_p || esc_p || (pev & ui_input_ev_cancelled))
            panels_export_set_save_as_open(ex, false);
        else if (save_p || (pev & ui_input_ev_submitted))
            panels_export_save_user_preset(ex, ui_input_str(&ex->ui.print.preset.save.name));
    }

    if (ui_button_event(&ex->ui.print.rec.apply))
        panels_export_apply_recommended(ex);

    uint32_t fev = panels_print_form_event(&ex->form.ui);
    if (fev & panels_print_ev_changed) {
        ex->save_as.err = nullptr;
        panels_export_recompute(ex);
        panels_export_sync_preset_match(ex);
        if (!ex->form.err)
            session_set_map_export_opts(&ex->opts, strbuf_str(&ex->sel_preset_name));
    }

    if ((ui_button_event(&ex->ui.go) || (fev & panels_print_ev_submitted)) && ex->plan.ok) {
        if (panels_export_check_renderer())
            panels_export_open_file_dialog(ex, panels_export_dlg_print);
    }
}

static void panels_export_modal_event(struct ui_modal *m)
{
    struct panels_export *ex = chrome_state(chrome_view_export);
    assert(ex && &ex->modal == m);

    bool was_active = ex->job.active;
    panels_export_poll_file_dialog(ex);
    if (ex->job.active) {
        if (was_active) panels_export_step_job(ex);
        return;
    }

    if (ui_button_event(&ex->ui.close)) {
        chrome_hide(chrome_view_export);
        return;
    }

    if (ui_tabs_event(&ex->ui.tabs) == ui_tabs_ev_select) {
        ex->save_as.err = nullptr;
        if (ui_tabs_selected(&ex->ui.tabs) == panels_export_tab_files)
            panels_export_sync_portable_info(ex);
    }

    uint64_t tab = ui_tabs_selected(&ex->ui.tabs);
    if (tab == panels_export_tab_print) {
        panels_export_event_print(ex);
    }
    else if (tab == panels_export_tab_files) {
        if (ui_button_event(&ex->ui.portable.go))
            panels_export_open_file_dialog(ex, panels_export_dlg_portable);
        else if (ui_button_event(&ex->ui.dd.go))
            panels_export_open_file_dialog(ex, panels_export_dlg_dd);
    }

    panels_export_sync_ui(ex);
}

static void panels_export_modal_dismiss(struct ui_modal *m)
{
    struct panels_export *ex = chrome_state(chrome_view_export);
    if (!ex || &ex->modal != m) return;
    if (ex->job.active) {
        chrome_log(st_warn, "Export cancelled (%zu/%zu written)",
                ex->job.ok_count, ex->job.items.len);
    }
    panels_export_job_clear(ex);
    if (ex->fd.dlg) ui_file_dialog_close(ex->fd.dlg);
    ex->fd.mode = panels_export_dlg_nil;
}

static const struct ui_modal_ops panels_export_modal_ops = {
    .event = panels_export_modal_event,
    .dismiss = panels_export_modal_dismiss,
};


// -----------------------------------------------------------------------------
// lifecycle, sync & elem
// -----------------------------------------------------------------------------

static void panels_export_free(void *);
static void panels_export_show(void *);
static void panels_export_hide(void *);
static void panels_export_sync(void *, uint32_t dirty);
static struct rect panels_export_elem(void *, struct str elem);
static void panels_export_elem_list(void *, ui_id_arr *out);

static void panels_export_init(struct chrome_view_state *state)
{
    struct panels_export *ex = mem_alloc_t(ex);
    *ex = (struct panels_export) {
        .save_as = { .node = ui_node_nil },
        .node = {
            .print = ui_node_nil,
            .files = ui_node_nil,
            .go = ui_node_nil,
            .rec = { .box = ui_node_nil, .apply = ui_node_nil },
            .progress = ui_node_nil,
            .missing = ui_node_nil,
        },
        .modal = ui_modal(
                .title = "Export",
                .id = "export",
                .size = panels_st.export.modal.size,
                .min_size = panels_st.export.modal.min,
                .closable = true,
                .resizable = true,
                .ops = &panels_export_modal_ops),
        .ui = {
            .tabs = ui_tabs(.id = "tabs"),
            .print = {
                .scroll = ui_scroll_new(ui_scroll_vert),
                .preset = {
                    .dd     = ui_dropdown(.id = "preset"),
                    .open   = ui_button(.text = "Save", .icon = icon_file_save, .id = "preset_save", .tooltip = "Save current settings as a preset"),
                    .manage = ui_button(.text = "Manage\xe2\x80\xa6", .icon = icon_settings, .id = "preset_manage", .tooltip = "Manage export presets"),
                    .save   = {
                        .name   = ui_input(.placeholder = "Preset name...", .max_len = map_name_max, .id = "preset_name"),
                        .ok     = ui_button(.text = "OK", .variant = ui_btn_primary, .id = "preset_save_ok"),
                        .cancel = ui_button(.icon = icon_close, .variant = ui_btn_ghost, .id = "preset_save_cancel", .tooltip = "Cancel"),
                    },
                },
                .preview = {
                    .w = make_ui_widget(
                            make_dim(panels_st.export.preview.w, panels_st.export.preview.min_h)),
                    .ex = ex,
                },
                .summary  = ui_label(.str = ui_str_buf_new(96), .variant = ui_label_mono_sm, .id = "summary"),
                .rec      = {
                    .cap   = ui_label(.str = ui_str_buf_new(64), .icon = icon_warn, .variant = ui_label_warn, .id = "rec_cap"),
                    .msg   = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_small, .id = "rec_try"),
                    .apply = ui_button(.text = "Apply Recommended", .id = "apply_rec"),
                },
                .progress = {
                    .bar    = ui_progress(.value = 0.0f, .id = "progress"),
                    .lbl    = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_mono_sm, .id = "progress_lbl"),
                    .cancel = ui_button(.text = "Cancel", .id = "progress_cancel"),
                },
            },
            .portable = {
                .summary = ui_label(.str = ui_str_buf_new(96), .variant = ui_label_mono_sm, .id = "portable_summary"),
                .missing = ui_label(.str = ui_str_buf_new(96), .icon = icon_warn, .variant = ui_label_warn, .id = "portable_missing"),
                .go      = ui_button(.text = "Export Portable .locus\xe2\x80\xa6", .variant = ui_btn_primary, .id = "portable_go"),
            },
            .dd = {
                .go = ui_button(.text = "Export .dungeondraft_map\xe2\x80\xa6", .variant = ui_btn_primary, .id = "dd_go"),
            },
            .error = ui_label(.str = ui_str_buf_new(80), .variant = ui_label_error, .id = "error"),
            .close = ui_button(.text = "Close", .id = "close"),
            .go    = ui_button(.text = "Export\xe2\x80\xa6", .variant = ui_btn_primary, .id = "go"),
        },
    };

    ex->ui.print.preview.w.ops = &panels_export_preview_ops;
    ex->ui.print.preview.w.id = "preview";
    panels_print_form_init(&ex->form.ui, session_unit_system());

    strbuf_set_cstr(ui_tabs_add(&ex->ui.tabs, panels_export_tab_print), "Print / Image");
    strbuf_set_cstr(ui_tabs_add(&ex->ui.tabs, panels_export_tab_files), "Map File");
    ui_tabs_select(&ex->ui.tabs, panels_export_tab_print);

    panels_export_build_layout(ex);

    *state = (struct chrome_view_state) {
        .state = ex,
        .view = chrome_view_export,
        .modal = &ex->modal,
        .topics = session_topic_map_meta | session_topic_levels | session_topic_presets,
        .fn = {
            .free = panels_export_free,
            .show = panels_export_show,
            .hide = panels_export_hide,
            .sync = panels_export_sync,
            .elem = panels_export_elem,
            .elem_list = panels_export_elem_list,
        },
    };
}

static void panels_export_free(void *state)
{
    struct panels_export *ex = state;
    panels_export_job_clear(ex);
    arr_free(&ex->job.items);
    io_print_plan_free(&ex->plan.v);
    ui_file_dialog_free(ex->fd.dlg);
    strbuf_free(&ex->fd.dir);
    strbuf_free(&ex->job.base_path);
    strbuf_free(&ex->sel_preset_name);
    ui_modal_free(&ex->modal);
    mem_free(ex);
}

static void panels_export_resolve_initial_preset(
        struct strbuf *out_name, struct io_print_opts *out_opts)
{
    struct str key = str_nil();
    if (io_export_preset_cfg_find_any(
            session_export_presets(), session_map_export_preset(), &key, out_opts))
    {
        strbuf_set(out_name, key);
        return;
    }

    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def def =
        io_export_preset_cfg_resolve_default(session_export_presets());
    strbuf_set(out_name, strbuf_str(&def.name));
    *out_opts = def.opts;
}

static bool panels_export_preset_matches(
        struct str name, const struct io_print_opts *opts)
{
    struct io_print_opts found = {0};
    return io_export_preset_cfg_find_any(session_export_presets(), name, nullptr, &found)
        && io_print_opts_eq(&found, opts);
}

static void panels_export_show(void *state)
{
    struct panels_export *ex = state;
    panels_export_job_clear(ex);
    ex->probe.valid = false;
    ex->save_as.err = nullptr;
    ui_scroll_to(&ex->ui.print.scroll, 0, 0);
    panels_print_form_set_units(&ex->form.ui, session_unit_system());
    const struct map *m = session_map();
    panels_print_form_set_map_scale(&ex->form.ui,
            m ? m->grid.ppi : 0U, m ? m->grid.cell.in : 0.0);

    locus_cleanup(strbuf_free) struct strbuf init_name = {0};
    struct io_print_opts init_opts = io_print_opts_default();
    struct str saved_preset = str_nil();
    bool select_custom = false;
    if (session_map_export_opts(&init_opts, &saved_preset)) {
        if (panels_export_preset_matches(saved_preset, &init_opts))
            strbuf_set(&init_name, saved_preset);
        else
            select_custom = true;
    }
    else {
        panels_export_resolve_initial_preset(&init_name, &init_opts);
    }
    panels_export_rebuild_presets(ex, strbuf_str(&init_name), select_custom);
    panels_print_form_load(&ex->form.ui, &init_opts);
    panels_export_set_save_as_open(ex, false);
    panels_export_recompute(ex);
    panels_export_sync_portable_info(ex);
    panels_export_sync_ui(ex);
    ui_modal_recenter(&ex->modal);
}

static void panels_export_hide(void *state)
{
    struct panels_export *ex = state;
    panels_export_job_clear(ex);
    ex->probe.valid = false;
    if (ex->fd.dlg) ui_file_dialog_close(ex->fd.dlg);
    ex->fd.mode = panels_export_dlg_nil;
    panels_export_set_save_as_open(ex, false);
    ui_scroll_to(&ex->ui.print.scroll, 0, 0);
}

static void panels_export_sync(void *state, uint32_t dirty)
{
    struct panels_export *ex = state;
    if (!ui_modal_is_open(&ex->modal)) return;

    if (dirty & (session_topic_map_meta | session_topic_levels)) {
        if (ex->job.active) {
            panels_export_job_clear(ex);
            chrome_log(st_warn, "Export cancelled: map or levels changed");
        }
        ex->probe.valid = false;
        const struct map *m = session_map();
        panels_print_form_set_map_scale(&ex->form.ui,
                m ? m->grid.ppi : 0U, m ? m->grid.cell.in : 0.0);
    }
    if (dirty & session_topic_presets) {
        panels_print_form_set_units(&ex->form.ui, session_unit_system());
        bool is_custom = strbuf_empty(&ex->sel_preset_name);
        locus_cleanup(strbuf_free) struct strbuf keep = strbuf_clone(&ex->sel_preset_name);
        panels_export_rebuild_presets(ex, strbuf_str(&keep), is_custom);
    }
    if (dirty & (session_topic_map_meta | session_topic_levels | session_topic_presets)) {
        panels_export_recompute(ex);
        if (dirty & session_topic_presets) panels_export_sync_preset_match(ex);
        panels_export_sync_portable_info(ex);
        panels_export_sync_ui(ex);
    }
}

static struct rect panels_export_elem(void *state, struct str elem)
{
    const struct panels_export *ex = state;
    if (str_eq(elem, str_lit("export_tab_print")))
        return ui_tabs_tab_rect(&ex->ui.tabs, panels_export_tab_print);
    if (str_eq(elem, str_lit("export_tab_files")))
        return ui_tabs_tab_rect(&ex->ui.tabs, panels_export_tab_files);
    if (str_eq(elem, str_lit("export_preview")))
        return ui_widget_visible_rect(&ex->ui.print.preview.w);
    if (ex->fd.dlg && ui_file_dialog_is_open(ex->fd.dlg)) {
        struct rect r = ui_file_dialog_elem_prefixed(ex->fd.dlg, elem);
        if (!rect_is_nil(r)) return r;
    }
    return rect_nil();
}

static void panels_export_elem_list(void *state, ui_id_arr *out)
{
    const struct panels_export *ex = state;
    static const struct
    {
        const char *id;
        enum panels_export_tab tab;
    } tabs[] = {
        { "export_tab_print", panels_export_tab_print },
        { "export_tab_files", panels_export_tab_files },
    };
    for (size_t i = 0; i < array_len(tabs); ++i) {
        struct rect r = ui_tabs_tab_rect(&ex->ui.tabs, tabs[i].tab);
        if (r.w > 0 && r.h > 0) arr_push(out, tabs[i].id);
    }
    if (ex->fd.dlg && ui_file_dialog_is_open(ex->fd.dlg))
        ui_file_dialog_list_ids(ex->fd.dlg, out);
}

