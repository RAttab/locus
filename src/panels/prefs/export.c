/* export.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// export preset spec & field loading
// -----------------------------------------------------------------------------

static const struct panels_prefs_tab_spec panels_prefs_exp_spec;

static void panels_prefs_retarget_exp_links(
        struct panels_prefs *pr, struct str old_name, struct str new_name)
{
    struct str old_t = str_trim(old_name);
    if (!old_t.len) return;
    struct str new_t = str_trim(new_name);
    for (size_t i = 0; i < pr->draft.presets.user.len; ++i) {
        struct strbuf *ep = &pr->draft.presets.user.v[i].export_preset;
        if (!str_eq_ci(str_trim(strbuf_str(ep)), old_t)) continue;
        if (new_t.len) strbuf_set(ep, new_t);
        else strbuf_clear(ep);
    }
}

static size_t panels_prefs_exp_user_len(const struct panels_prefs *pr)
{
    return pr->draft.export_presets.user.len;
}

static void *panels_prefs_exp_user_at(struct panels_prefs *pr, size_t ix)
{
    return &pr->draft.export_presets.user.v[ix];
}

static void panels_prefs_exp_user_erase(struct panels_prefs *pr, size_t ix)
{
    locus_cleanup(strbuf_free) struct strbuf old_name =
        strbuf_clone(!strbuf_empty(&pr->exp.link_src)
                ? &pr->exp.link_src : &pr->draft.export_presets.user.v[ix].name);
    io_export_preset_def_free(&pr->draft.export_presets.user.v[ix]);
    arr_erase(&pr->draft.export_presets.user, ix);
    panels_prefs_retarget_exp_links(pr, strbuf_str(&old_name), str_nil());
}

static bool panels_prefs_exp_user_valid(const void *p)
{
    return io_export_preset_def_valid(p);
}

static struct panels_prefs_builtin panels_prefs_exp_builtin_at(size_t ix)
{
    const struct io_export_preset *b = io_export_preset_at(ix);
    return b ? (struct panels_prefs_builtin) { .id = b->id, .label = b->label }
             : (struct panels_prefs_builtin) {0};
}

static struct str panels_prefs_exp_builtin_label(uint8_t id)
{
    const struct io_export_preset *b = io_export_preset_get(
            (enum io_export_preset_id) id);
    return b ? b->label : str_nil();
}

static uint8_t panels_prefs_exp_builtin_find(struct str name)
{
    const struct io_export_preset *b = io_export_preset_find_any(name);
    return b ? (uint8_t) b->id : 0;
}

static void panels_prefs_load_exp_fields(struct panels_prefs *pr)
{
    const struct io_export_preset_def *u = panels_prefs_tab_selected_user(
            &panels_prefs_exp_spec, pr);
    if (u) {
        strbuf_set(&pr->exp.link_src, str_trim(strbuf_str(&u->name)));
        ui_input_set_str(&pr->ui.exp.name, strbuf_str(&u->name));
        ui_widget_enable(&pr->ui.exp.name);
        panels_print_form_set_disabled(&pr->exp.form, false);
        panels_print_form_load(&pr->exp.form, &u->opts);
    }
    else {
        strbuf_clear(&pr->exp.link_src);
        pr->exp.tab.sel.is_user = false;
        if (pr->exp.tab.sel.builtin_id <= io_export_preset_nil ||
            pr->exp.tab.sel.builtin_id >= io_export_preset_len)
        {
            pr->exp.tab.sel.builtin_id = io_export_preset_default_id;
        }
        const struct io_export_preset *b =
            io_export_preset_get((enum io_export_preset_id) pr->exp.tab.sel.builtin_id);
        assert(b);
        ui_input_set_str(&pr->ui.exp.name, b->label);
        ui_widget_disable(&pr->ui.exp.name);
        panels_print_form_load(&pr->exp.form, &b->opts);
        panels_print_form_set_disabled(&pr->exp.form, true);
    }
    panels_prefs_tab_sync_btns(&panels_prefs_exp_spec, pr);
}


// -----------------------------------------------------------------------------
// export preset actions, events & validation
// -----------------------------------------------------------------------------

static void panels_prefs_add_exp_preset(
        struct panels_prefs *pr, bool duplicate_selected)
{
    if (pr->draft.export_presets.user.len >= io_max_user_export_presets) return;

    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def copy = {0};
    locus_cleanup(strbuf_free) struct strbuf name = {0};

    if (duplicate_selected) {
        const struct io_export_preset_def *u = panels_prefs_tab_selected_user(
                &panels_prefs_exp_spec, pr);
        copy = u ? io_export_preset_def_clone(u)
                 : io_export_preset_def_from_builtin(
                         (enum io_export_preset_id) pr->exp.tab.sel.builtin_id);
        panels_prefs_tab_make_copy_name(
                &panels_prefs_exp_spec, pr, strbuf_str(&copy.name), &name);
    }
    else {
        panels_prefs_tab_sync_default_name(&panels_prefs_exp_spec, pr);
        copy = io_export_preset_cfg_resolve_default(&pr->draft.export_presets);
        panels_prefs_make_unique_name(
                &panels_prefs_exp_spec, pr, str_lit("Custom Export"), &name);
    }

    strbuf_set(&copy.name, strbuf_str(&name));
    copy.builtin = false;
    arr_push(&pr->draft.export_presets.user, copy);
    copy = (struct io_export_preset_def) {0};

    ui_scroll_to(&pr->ui.exp.scroll, 0, 0);
    panels_prefs_tab_finish_add(&panels_prefs_exp_spec, pr);
}

static_assert(offsetof(struct io_export_preset_def, name) == 0);
static const struct panels_prefs_tab_spec panels_prefs_exp_spec = {
    .off = {
        .state      = offsetof(struct panels_prefs, exp.tab),
        .ui         = offsetof(struct panels_prefs, ui.exp.tab),
        .def_name   = offsetof(struct panels_prefs, draft.export_presets.default_name),
        .name_input = offsetof(struct panels_prefs, ui.exp.name),
    },
    .user = {
        .max   = io_max_user_export_presets,
        .len   = panels_prefs_exp_user_len,
        .at    = panels_prefs_exp_user_at,
        .erase = panels_prefs_exp_user_erase,
        .valid = panels_prefs_exp_user_valid,
    },
    .builtin = {
        .len         = io_export_preset_len,
        .fallback_id = io_export_preset_default_id,
        .count       = io_export_preset_count,
        .at          = panels_prefs_exp_builtin_at,
        .label       = panels_prefs_exp_builtin_label,
        .find        = panels_prefs_exp_builtin_find,
        .is_name     = io_export_preset_is_builtin_name,
    },
    .err = {
        .req     = "Export preset name required (1..128)",
        .builtin = "Export preset name conflicts with built-in",
        .invalid = "Invalid export preset parameters",
        .dup     = "Duplicate export preset name",
    },
    .fn = {
        .add         = panels_prefs_add_exp_preset,
        .load_fields = panels_prefs_load_exp_fields,
    },
};

static bool panels_prefs_exp_name_collides(
        const struct panels_prefs *pr, struct str name, size_t skip_user_ix)
{
    if (io_export_preset_is_builtin_name(name)) return true;
    for (size_t j = 0; j < pr->draft.export_presets.user.len; ++j) {
        if (j == skip_user_ix) continue;
        if (str_eq_ci(name, str_trim(strbuf_str(&pr->draft.export_presets.user.v[j].name))))
            return true;
    }
    return false;
}

static bool panels_prefs_event_exp_fields(struct panels_prefs *pr)
{
    struct io_export_preset_def *u = panels_prefs_tab_selected_user(
            &panels_prefs_exp_spec, pr);
    if (!u) return false;

    bool changed = false;
    enum ui_input_ev nev = ui_input_poll(&pr->ui.exp.name);
    if (nev & ui_input_ev_changed) changed = true;
    struct str nstr = ui_input_str(&pr->ui.exp.name);
    if (!str_eq(strbuf_str(&u->name), nstr)) {
        strbuf_set(&u->name, str_utf8_trunc(nstr, map_name_max));
        struct str trimmed = str_trim(strbuf_str(&u->name));
        if (trimmed.len && !panels_prefs_exp_name_collides(pr, trimmed, pr->exp.tab.sel.user_ix)) {
            if (!strbuf_empty(&pr->exp.link_src))
                panels_prefs_retarget_exp_links(pr, strbuf_str(&pr->exp.link_src), trimmed);
            strbuf_set(&pr->exp.link_src, trimmed);
        }
        if (panels_prefs_tab_is_default_user(
                &panels_prefs_exp_spec, pr, pr->exp.tab.sel.user_ix))
        {
            panels_prefs_tab_sync_default_name(&panels_prefs_exp_spec, pr);
        }
        panels_prefs_tab_rebuild_list(&panels_prefs_exp_spec, pr, true);
    }

    uint32_t fev = panels_print_form_event(&pr->exp.form);
    if (fev & panels_print_ev_changed) {
        changed = true;
        struct io_print_opts cur = io_print_opts_default();
        if (panels_print_form_read(&pr->exp.form, (struct panels_print_form_out) { .opts = &cur }))
            u->opts = cur;
    }
    return changed;
}

static void panels_prefs_event_export(struct panels_prefs *pr)
{
    bool changed = panels_prefs_tab_handle_events(&panels_prefs_exp_spec, pr);
    if (panels_prefs_event_exp_fields(pr)) changed = true;
    if (changed) pr->save_err = nullptr;
}

static const char *panels_prefs_validate_export(struct panels_prefs *pr)
{
    if (panels_prefs_tab_selected_user(&panels_prefs_exp_spec, pr)) {
        struct io_print_opts tmp = io_print_opts_default();
        const char *ferr = nullptr;
        if (!panels_print_form_read(
                &pr->exp.form, (struct panels_print_form_out) { .opts = &tmp, .err = &ferr }))
        {
            return ferr ? ferr : "Invalid export preset parameters";
        }
    }
    return panels_prefs_tab_validate(&panels_prefs_exp_spec, pr);
}

static void panels_prefs_open_export(struct panels_prefs *pr)
{
    panels_print_form_set_units(&pr->exp.form, pr->draft.presets.units);
    ui_scroll_to(&pr->ui.exp.scroll, 0, 0);
    panels_prefs_tab_open(&panels_prefs_exp_spec, pr);
}


// -----------------------------------------------------------------------------
// layout build
// -----------------------------------------------------------------------------

static void panels_prefs_build_export_tab(
        struct panels_prefs *pr, struct ui_panel *panel)
{
    auto ui = &pr->ui.exp;
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node.exp) {
        panels_prefs_tab_build_toolbar(&ui->tab);
        ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&ui->tab.list, .w = ui_px(panels_st.prefs.list_w), .h = ui_grow(1));
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
                   .scroll = &ui->scroll, .id_prefix = "exp_") {
                ui_form(panels_st.prefs.lbl_w) {
                    ui_field("Preset Name", &ui->name);
                }
                ui_rule();
                panels_print_form_build(
                        &pr->exp.form, ui_panel_layout(panel), panels_st.prefs.lbl_w);
            }
        }
    }
}
