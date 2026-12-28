/* export.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// export preset selection & default tracking
// -----------------------------------------------------------------------------

static struct io_export_preset_def *panels_prefs_selected_user_exp(
        struct panels_prefs *pr)
{
    if (!pr->exp.sel.is_user ||
        pr->exp.sel.user_ix >= pr->draft.export_presets.user.len)
    {
        return nullptr;
    }
    return &pr->draft.export_presets.user.v[pr->exp.sel.user_ix];
}

static enum io_export_preset_id panels_prefs_effective_def_exp_builtin(
        const struct panels_prefs *pr)
{
    if (pr->exp.def.builtin_id > io_export_preset_nil &&
        pr->exp.def.builtin_id < io_export_preset_len)
    {
        return pr->exp.def.builtin_id;
    }
    return io_export_preset_default_id;
}

static bool panels_prefs_is_default_user_exp(
        const struct panels_prefs *pr, size_t ix)
{
    return pr->exp.def.is_user && pr->exp.def.user_ix == ix;
}

static bool panels_prefs_is_default_builtin_exp(
        const struct panels_prefs *pr, enum io_export_preset_id id)
{
    return !pr->exp.def.is_user &&
        panels_prefs_effective_def_exp_builtin(pr) == id;
}

static void panels_prefs_sync_exp_default_name(struct panels_prefs *pr)
{
    if (pr->exp.def.is_user &&
        pr->exp.def.user_ix < pr->draft.export_presets.user.len)
    {
        struct str nm = str_trim(strbuf_str(
                &pr->draft.export_presets.user.v[pr->exp.def.user_ix].name));
        strbuf_set(&pr->draft.export_presets.default_name, nm);
        return;
    }
    if (pr->exp.def.builtin_id > io_export_preset_nil &&
        pr->exp.def.builtin_id < io_export_preset_len)
    {
        const struct io_export_preset *b =
            io_export_preset_get(pr->exp.def.builtin_id);
        if (b) {
            strbuf_set(&pr->draft.export_presets.default_name, b->label);
            return;
        }
    }
    strbuf_clear(&pr->draft.export_presets.default_name);
}

static void panels_prefs_sync_exp_btns(struct panels_prefs *pr)
{
    bool can_add = pr->draft.export_presets.user.len < io_max_user_export_presets;
    const struct io_export_preset_def *u = panels_prefs_selected_user_exp(pr);
    bool is_def = u
        ? panels_prefs_is_default_user_exp(pr, pr->exp.sel.user_ix)
        : panels_prefs_is_default_builtin_exp(pr, pr->exp.sel.builtin_id);
    bool has_sel = u ? (str_trim(strbuf_str(&u->name)).len > 0)
                     : (io_export_preset_get(pr->exp.sel.builtin_id) != nullptr);

    ui_widget_disabled(&pr->ui.exp.add, !can_add);
    ui_widget_disabled(&pr->ui.exp.dup, !can_add);
    ui_widget_disabled(&pr->ui.exp.del, !u);
    ui_widget_disabled(&pr->ui.exp.def, !has_sel || is_def);
}

static void panels_prefs_rebuild_exp_list(
        struct panels_prefs *pr, bool keep_scroll)
{
    uint64_t sel_id = pr->exp.sel.is_user
        ? (uint64_t) (pr->exp.sel.user_ix + 1U)
        : (panels_prefs_builtin_base + (uint64_t) pr->exp.sel.builtin_id);

    ui_list_rebuild(&pr->ui.exp.list, sel_id, keep_scroll) {
        for (size_t i = 0; i < pr->draft.export_presets.user.len; ++i) {
            const struct io_export_preset_def *u = &pr->draft.export_presets.user.v[i];
            struct strbuf *sb = ui_list_add(&pr->ui.exp.list, (uint64_t) (i + 1U));
            if (panels_prefs_is_default_user_exp(pr, i))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, strbuf_str(&u->name));
        }

        size_t n_builtin = io_export_preset_count();
        for (size_t i = 0; i < n_builtin; ++i) {
            const struct io_export_preset *b = io_export_preset_at(i);
            struct strbuf *sb = ui_list_add(
                    &pr->ui.exp.list, panels_prefs_builtin_base + (uint64_t) b->id);
            if (panels_prefs_is_default_builtin_exp(pr, b->id))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, b->label);
        }
    }
    panels_prefs_sync_exp_btns(pr);
}

static void panels_prefs_load_exp_fields(struct panels_prefs *pr)
{
    const struct io_export_preset_def *u = panels_prefs_selected_user_exp(pr);
    if (u) {
        strbuf_set(&pr->exp.link_src, str_trim(strbuf_str(&u->name)));
        ui_input_set_str(&pr->ui.exp.name, strbuf_str(&u->name));
        ui_widget_enable(&pr->ui.exp.name);
        panels_print_form_set_disabled(&pr->exp.form, false);
        panels_print_form_load(&pr->exp.form, &u->opts);
    }
    else {
        strbuf_clear(&pr->exp.link_src);
        pr->exp.sel.is_user = false;
        if (pr->exp.sel.builtin_id <= io_export_preset_nil ||
            pr->exp.sel.builtin_id >= io_export_preset_len)
        {
            pr->exp.sel.builtin_id = io_export_preset_default_id;
        }
        const struct io_export_preset *b =
            io_export_preset_get(pr->exp.sel.builtin_id);
        assert(b);
        ui_input_set_str(&pr->ui.exp.name, b->label);
        ui_widget_disable(&pr->ui.exp.name);
        panels_print_form_load(&pr->exp.form, &b->opts);
        panels_print_form_set_disabled(&pr->exp.form, true);
    }
    panels_prefs_sync_exp_btns(pr);
}


// -----------------------------------------------------------------------------
// export preset actions, events & validation
// -----------------------------------------------------------------------------

static bool panels_prefs_exp_name_taken(
        const struct panels_prefs *pr, struct str name)
{
    return io_export_preset_is_builtin_name(name)
        || io_export_preset_cfg_find_user_c(&pr->draft.export_presets, name) != nullptr;
}

static void panels_prefs_add_exp_preset(
        struct panels_prefs *pr, bool duplicate_selected)
{
    if (pr->draft.export_presets.user.len >= io_max_user_export_presets) return;

    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def copy = {0};
    locus_cleanup(strbuf_free) struct strbuf name = {0};

    if (duplicate_selected) {
        const struct io_export_preset_def *u = panels_prefs_selected_user_exp(pr);
        copy = u ? io_export_preset_def_clone(u)
                 : io_export_preset_def_from_builtin(pr->exp.sel.builtin_id);
        locus_cleanup(strbuf_free) struct strbuf base = {0};
        struct str prefix = str_utf8_trunc(strbuf_str(&copy.name), map_name_max - 8U);
        strbuf_setf(&base, "%.*s Copy", str_fmt(prefix));
        panels_prefs_make_unique_name(
                pr, strbuf_str(&base), panels_prefs_exp_name_taken, &name);
    }
    else {
        panels_prefs_sync_exp_default_name(pr);
        copy = io_export_preset_cfg_resolve_default(&pr->draft.export_presets);
        panels_prefs_make_unique_name(
                pr, str_lit("Custom Export"), panels_prefs_exp_name_taken, &name);
    }

    strbuf_set(&copy.name, strbuf_str(&name));
    copy.builtin = false;
    arr_push(&pr->draft.export_presets.user, copy);
    copy = (struct io_export_preset_def) {0};

    pr->exp.sel.is_user = true;
    pr->exp.sel.user_ix = pr->draft.export_presets.user.len - 1U;
    ui_scroll_to(&pr->ui.exp.scroll, 0, 0);
    panels_prefs_rebuild_exp_list(pr, false);
    panels_prefs_load_exp_fields(pr);
    ui_input_focus(&pr->ui.exp.name);
    ui_input_select_all(&pr->ui.exp.name);
}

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

static void panels_prefs_del_exp_preset(struct panels_prefs *pr)
{
    if (!panels_prefs_selected_user_exp(pr)) return;

    size_t ix = pr->exp.sel.user_ix;
    locus_cleanup(strbuf_free) struct strbuf old_name =
        strbuf_clone(!strbuf_empty(&pr->exp.link_src)
                ? &pr->exp.link_src : &pr->draft.export_presets.user.v[ix].name);
    io_export_preset_def_free(&pr->draft.export_presets.user.v[ix]);
    arr_erase(&pr->draft.export_presets.user, ix);
    panels_prefs_retarget_exp_links(pr, strbuf_str(&old_name), str_nil());

    if (pr->exp.def.is_user) {
        if (pr->exp.def.user_ix == ix)
            pr->exp.def = (typeof(pr->exp.def)) {0};
        else if (pr->exp.def.user_ix > ix)
            pr->exp.def.user_ix--;
    }
    panels_prefs_sync_exp_default_name(pr);

    if (pr->draft.export_presets.user.len > 0) {
        if (pr->exp.sel.user_ix >= pr->draft.export_presets.user.len)
            pr->exp.sel.user_ix = pr->draft.export_presets.user.len - 1U;
    }
    else {
        pr->exp.sel.is_user = false;
        pr->exp.sel.builtin_id = panels_prefs_effective_def_exp_builtin(pr);
    }

    panels_prefs_rebuild_exp_list(pr, false);
    panels_prefs_load_exp_fields(pr);
}

static void panels_prefs_set_default_exp_preset(struct panels_prefs *pr)
{
    const struct io_export_preset_def *u = panels_prefs_selected_user_exp(pr);
    if (u) {
        if (!str_trim(strbuf_str(&u->name)).len) return;
        pr->exp.def = (typeof(pr->exp.def)) {
            .is_user = true,
            .user_ix = pr->exp.sel.user_ix,
        };
    }
    else {
        if (!io_export_preset_get(pr->exp.sel.builtin_id)) return;
        pr->exp.def = (typeof(pr->exp.def)) {
            .builtin_id = pr->exp.sel.builtin_id,
        };
    }
    panels_prefs_sync_exp_default_name(pr);
    panels_prefs_rebuild_exp_list(pr, true);
}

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
    struct io_export_preset_def *u = panels_prefs_selected_user_exp(pr);
    if (!u) return false;

    bool changed = false;
    enum ui_input_ev nev = ui_input_poll(&pr->ui.exp.name);
    if (nev & ui_input_ev_changed) changed = true;
    struct str nstr = ui_input_str(&pr->ui.exp.name);
    if (!str_eq(strbuf_str(&u->name), nstr)) {
        strbuf_set(&u->name, str_utf8_trunc(nstr, map_name_max));
        struct str trimmed = str_trim(strbuf_str(&u->name));
        if (trimmed.len && !panels_prefs_exp_name_collides(pr, trimmed, pr->exp.sel.user_ix)) {
            if (!strbuf_empty(&pr->exp.link_src))
                panels_prefs_retarget_exp_links(pr, strbuf_str(&pr->exp.link_src), trimmed);
            strbuf_set(&pr->exp.link_src, trimmed);
        }
        if (panels_prefs_is_default_user_exp(pr, pr->exp.sel.user_ix))
            panels_prefs_sync_exp_default_name(pr);
        panels_prefs_rebuild_exp_list(pr, true);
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
    bool changed = false;
    if (ui_button_event(&pr->ui.exp.add)) {
        panels_prefs_add_exp_preset(pr, false);
        changed = true;
    }
    if (ui_button_event(&pr->ui.exp.dup)) {
        panels_prefs_add_exp_preset(pr, true);
        changed = true;
    }
    if (ui_button_event(&pr->ui.exp.del)) {
        panels_prefs_del_exp_preset(pr);
        changed = true;
    }
    if (ui_button_event(&pr->ui.exp.def)) {
        panels_prefs_set_default_exp_preset(pr);
        changed = true;
    }

    uint64_t sel = ui_list_event(&pr->ui.exp.list);
    if (sel > 0) {
        changed = true;
        if (sel >= panels_prefs_builtin_base) {
            uint64_t bid = sel - panels_prefs_builtin_base;
            if (bid > io_export_preset_nil && bid < io_export_preset_len) {
                pr->exp.sel.is_user = false;
                pr->exp.sel.builtin_id = (enum io_export_preset_id) bid;
                panels_prefs_load_exp_fields(pr);
            }
        }
        else if (sel <= pr->draft.export_presets.user.len) {
            pr->exp.sel.is_user = true;
            pr->exp.sel.user_ix = (size_t) (sel - 1U);
            panels_prefs_load_exp_fields(pr);
        }
    }
    if (panels_prefs_event_exp_fields(pr)) changed = true;
    if (changed) pr->save_err = nullptr;
}

static const char *panels_prefs_validate_export(const struct panels_prefs *pr)
{
    if (pr->exp.sel.is_user &&
        pr->exp.sel.user_ix < pr->draft.export_presets.user.len)
    {
        struct io_print_opts tmp = io_print_opts_default();
        const char *ferr = nullptr;
        if (!panels_print_form_read(
                &pr->exp.form, (struct panels_print_form_out) { .opts = &tmp, .err = &ferr }))
        {
            return ferr ? ferr : "Invalid export preset parameters";
        }
    }

    for (size_t i = 0; i < pr->draft.export_presets.user.len; ++i) {
        const struct io_export_preset_def *u = &pr->draft.export_presets.user.v[i];
        struct str nm = str_trim(strbuf_str(&u->name));
        if (!map_valid_name(nm)) return "Export preset name required (1..128)";
        if (io_export_preset_is_builtin_name(nm))
            return "Export preset name conflicts with built-in";
        if (!io_export_preset_def_valid(u))
            return "Invalid export preset parameters";
        for (size_t j = 0; j < i; ++j) {
            if (str_eq_ci(nm, str_trim(strbuf_str(&pr->draft.export_presets.user.v[j].name))))
                return "Duplicate export preset name";
        }
    }
    return nullptr;
}

static void panels_prefs_open_export(struct panels_prefs *pr)
{
    pr->exp.def = (typeof(pr->exp.def)) {0};
    panels_print_form_set_units(&pr->exp.form, pr->draft.presets.units);

    struct str def = str_trim(strbuf_str(&pr->draft.export_presets.default_name));
    if (def.len) {
        bool matched_user = false;
        for (size_t i = 0; i < pr->draft.export_presets.user.len; ++i) {
            if (str_eq_ci(strbuf_str(&pr->draft.export_presets.user.v[i].name), def)) {
                pr->exp.def.is_user = true;
                pr->exp.def.user_ix = i;
                matched_user = true;
                break;
            }
        }
        if (!matched_user) {
            const struct io_export_preset *b = io_export_preset_find_any(def);
            if (b) pr->exp.def.builtin_id = b->id;
        }
    }

    if (pr->exp.def.is_user) {
        pr->exp.sel = pr->exp.def;
    }
    else {
        pr->exp.sel = (typeof(pr->exp.sel)) {
            .builtin_id = panels_prefs_effective_def_exp_builtin(pr),
        };
    }

    ui_scroll_to(&pr->ui.exp.scroll, 0, 0);
    panels_prefs_rebuild_exp_list(pr, false);
    panels_prefs_load_exp_fields(pr);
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
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&ui->add);
            ui_item(&ui->dup);
            ui_item(&ui->del);
            ui_spacer();
            ui_item(&ui->def);
        }
        ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&ui->list, .w = ui_px(panels_st.prefs.list_w), .h = ui_grow(1));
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
