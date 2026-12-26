/* presets.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// preset selection & default tracking
// -----------------------------------------------------------------------------

static struct map_preset_def *panels_prefs_selected_user(struct panels_prefs *pr)
{
    if (!pr->sel_preset.is_user || pr->sel_preset.user_ix >= pr->draft.presets.user.len)
        return nullptr;
    return &pr->draft.presets.user.v[pr->sel_preset.user_ix];
}

static enum map_preset_id panels_prefs_effective_def_builtin(const struct panels_prefs *pr)
{
    if (pr->def_preset.builtin_id > map_preset_nil &&
        pr->def_preset.builtin_id < map_preset_len)
    {
        return pr->def_preset.builtin_id;
    }
    return map_preset_default_for(pr->draft.presets.units);
}

static bool panels_prefs_is_default_user(const struct panels_prefs *pr, size_t ix)
{
    return pr->def_preset.is_user && pr->def_preset.user_ix == ix;
}

static bool panels_prefs_is_default_builtin(const struct panels_prefs *pr, enum map_preset_id id)
{
    return !pr->def_preset.is_user && panels_prefs_effective_def_builtin(pr) == id;
}

static void panels_prefs_sync_default_name(struct panels_prefs *pr)
{
    if (pr->def_preset.is_user && pr->def_preset.user_ix < pr->draft.presets.user.len) {
        struct str nm = str_trim(strbuf_str(
                &pr->draft.presets.user.v[pr->def_preset.user_ix].name));
        strbuf_set(&pr->draft.presets.default_name, nm);
        return;
    }
    if (pr->def_preset.builtin_id > map_preset_nil &&
        pr->def_preset.builtin_id < map_preset_len)
    {
        const struct map_preset *b = map_preset_get(pr->def_preset.builtin_id);
        if (b) {
            strbuf_set(&pr->draft.presets.default_name, b->label);
            return;
        }
    }
    strbuf_clear(&pr->draft.presets.default_name);
}

static void panels_prefs_sync_preset_btns(struct panels_prefs *pr)
{
    bool can_add = pr->draft.presets.user.len < map_max_user_presets;
    const struct map_preset_def *u = panels_prefs_selected_user(pr);
    bool is_def = u
        ? panels_prefs_is_default_user(pr, pr->sel_preset.user_ix)
        : panels_prefs_is_default_builtin(pr, pr->sel_preset.builtin_id);
    bool has_sel = u ? (str_trim(strbuf_str(&u->name)).len > 0)
                     : (map_preset_get(pr->sel_preset.builtin_id) != nullptr);

    ui_widget_disabled(&pr->ui.presets.add, !can_add);
    ui_widget_disabled(&pr->ui.presets.dup, !can_add);
    ui_widget_disabled(&pr->ui.presets.del, !u);
    ui_widget_disabled(&pr->ui.presets.def, !has_sel || is_def);
}

static void panels_prefs_rebuild_preset_list(struct panels_prefs *pr, bool keep_scroll)
{
    uint64_t sel_id = pr->sel_preset.is_user
        ? (uint64_t) (pr->sel_preset.user_ix + 1U)
        : (panels_prefs_builtin_base + (uint64_t) pr->sel_preset.builtin_id);

    ui_list_rebuild(&pr->ui.presets.list, sel_id, keep_scroll) {
        for (size_t i = 0; i < pr->draft.presets.user.len; ++i) {
            const struct map_preset_def *u = &pr->draft.presets.user.v[i];
            struct strbuf *sb = ui_list_add(&pr->ui.presets.list, (uint64_t) (i + 1U));
            if (panels_prefs_is_default_user(pr, i))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, strbuf_str(&u->name));
        }

        size_t n_builtin = map_preset_count();
        for (size_t i = 0; i < n_builtin; ++i) {
            const struct map_preset *b = map_preset_at(i);
            struct strbuf *sb = ui_list_add(
                    &pr->ui.presets.list, panels_prefs_builtin_base + (uint64_t) b->id);
            if (panels_prefs_is_default_builtin(pr, b->id))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, b->label);
        }
    }
    panels_prefs_sync_preset_btns(pr);
}

static void panels_prefs_update_preset_summary(struct panels_prefs *pr)
{
    struct map_grid g = {0};
    const char *err = nullptr;
    if (panels_grid_form_read_preset(
            &pr->form, (struct panels_grid_form_out) { .grid = &g, .err = &err })) {
        pr->ui.presets.summary.s = &ui_st.label.mono_sm;
        panels_grid_form_fmt_summary(
                &g, pr->form.mode, pr->form.paper.unit, ui_set(&pr->ui.presets.summary));
        if (!pr->sel_preset.is_user)
            strbuf_append(ui_set(&pr->ui.presets.summary), str_lit("  (Built-in)"));
    }
    else {
        pr->ui.presets.summary.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&pr->ui.presets.summary), err ? err : "Invalid settings");
    }
}

static void panels_prefs_sync_preset_export_dd(struct panels_prefs *pr)
{
    struct ui_dropdown *dd = &pr->ui.presets.exp_preset;
    ui_dropdown_clear(dd);
    ui_dropdown_add(dd, (struct ui_dropdown_item) {
        .id = panels_prefs_export_auto_id, .text = "Auto",
    });

    const struct io_export_preset_cfg *ecfg = &pr->draft.export_presets;
    for (size_t i = 0; i < ecfg->user.len; ++i) {
        ui_dropdown_add(dd, (struct ui_dropdown_item) {
            .id = panels_prefs_export_user_base + (uint64_t) i,
            .str = strbuf_str(&ecfg->user.v[i].name),
        });
    }

    size_t n_builtin = io_export_preset_count();
    for (size_t i = 0; i < n_builtin; ++i) {
        const struct io_export_preset *b = io_export_preset_at(i);
        ui_dropdown_add(dd, (struct ui_dropdown_item) {
            .id = panels_prefs_builtin_base + (uint64_t) b->id,
            .str = b->label,
        });
    }

    const struct map_preset_def *u = panels_prefs_selected_user(pr);
    uint64_t sel_id = panels_prefs_export_auto_id;
    if (u) {
        ui_widget_enable(dd);
        struct str ep = str_trim(strbuf_str(&u->export_preset));
        if (ep.len) {
            bool matched = false;
            for (size_t i = 0; i < ecfg->user.len; ++i) {
                if (str_eq_ci(strbuf_str(&ecfg->user.v[i].name), ep)) {
                    sel_id = panels_prefs_export_user_base + (uint64_t) i;
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                const struct io_export_preset *b = io_export_preset_find_any(ep);
                if (b) sel_id = panels_prefs_builtin_base + (uint64_t) b->id;
            }
        }
    }
    else {
        ui_widget_disable(dd);
        enum io_export_preset_id bid = (pr->form.mode == map_size_grid)
            ? io_export_preset_vtt_webp : io_export_preset_print_match;
        sel_id = panels_prefs_builtin_base + (uint64_t) bid;
    }
    (void) ui_dropdown_select(dd, sel_id);
}

static void panels_prefs_load_preset_fields(struct panels_prefs *pr)
{
    const struct map_preset_def *u = panels_prefs_selected_user(pr);
    if (u) {
        ui_input_set_str(&pr->ui.presets.name, strbuf_str(&u->name));
        ui_widget_enable(&pr->ui.presets.name);
        panels_grid_form_set_disabled(&pr->form, false);
        panels_grid_form_load_preset(&pr->form, u);
    }
    else {
        pr->sel_preset.is_user = false;
        if (pr->sel_preset.builtin_id <= map_preset_nil || pr->sel_preset.builtin_id >= map_preset_len)
            pr->sel_preset.builtin_id = map_preset_default_for(pr->draft.presets.units);
        locus_cleanup(map_preset_def_free) struct map_preset_def b =
            map_preset_def_from_builtin(pr->sel_preset.builtin_id, pr->draft.presets.units);
        ui_input_set_str(&pr->ui.presets.name, strbuf_str(&b.name));
        ui_widget_disable(&pr->ui.presets.name);
        panels_grid_form_load_preset(&pr->form, &b);
        panels_grid_form_set_disabled(&pr->form, true);
    }

    panels_prefs_sync_preset_export_dd(pr);
    panels_prefs_sync_preset_btns(pr);
    panels_prefs_update_preset_summary(pr);
}


// -----------------------------------------------------------------------------
// preset actions, events & validation
// -----------------------------------------------------------------------------

static void panels_prefs_make_unique_name(
        const struct panels_prefs *pr, struct str base, struct strbuf *out)
{
    strbuf_set(out, str_utf8_trunc(base, map_name_max));
    if (!map_preset_is_builtin_name(strbuf_str(out)) &&
        !map_preset_cfg_find_user_c(&pr->draft.presets, strbuf_str(out)))
    {
        return;
    }

    for (unsigned n = 2; n < 1000; ++n) {
        struct str prefix = str_utf8_trunc(base, map_name_max - 6U);
        strbuf_setf(out, "%.*s %u", str_fmt(prefix), n);
        if (!map_preset_is_builtin_name(strbuf_str(out)) &&
            !map_preset_cfg_find_user_c(&pr->draft.presets, strbuf_str(out)))
        {
            return;
        }
    }
}

static void panels_prefs_add_preset(struct panels_prefs *pr, bool duplicate_selected)
{
    if (pr->draft.presets.user.len >= map_max_user_presets) return;

    locus_cleanup(map_preset_def_free) struct map_preset_def copy = {0};
    locus_cleanup(strbuf_free) struct strbuf name = {0};

    if (duplicate_selected) {
        const struct map_preset_def *u = panels_prefs_selected_user(pr);
        copy = u ? map_preset_def_clone(u)
                 : map_preset_def_from_builtin(pr->sel_preset.builtin_id, pr->draft.presets.units);
        locus_cleanup(strbuf_free) struct strbuf base = {0};
        struct str prefix = str_utf8_trunc(strbuf_str(&copy.name), map_name_max - 8U);
        strbuf_setf(&base, "%.*s Copy", str_fmt(prefix));
        panels_prefs_make_unique_name(pr, strbuf_str(&base), &name);
    }
    else {
        panels_prefs_sync_default_name(pr);
        copy = map_preset_cfg_resolve_default(&pr->draft.presets);
        enum map_unit_system us = pr->draft.presets.units;
        copy.paper.unit = map_unit_system_paper_unit(us);
        copy.unit = map_unit_system_world_unit(us);
        copy.cell.scale = map_unit_system_cell_scale(us);
        if (copy.mode == map_size_print)
            copy.cell.in = map_unit_system_cell_in(us);
        panels_prefs_make_unique_name(pr, str_lit("Custom Preset"), &name);
    }

    strbuf_set(&copy.name, strbuf_str(&name));
    copy.builtin = false;
    arr_push(&pr->draft.presets.user, copy);
    copy = (struct map_preset_def) {0};

    pr->sel_preset.is_user = true;
    pr->sel_preset.user_ix = pr->draft.presets.user.len - 1U;
    panels_prefs_rebuild_preset_list(pr, false);
    panels_prefs_load_preset_fields(pr);
    ui_input_focus(&pr->ui.presets.name);
    ui_input_select_all(&pr->ui.presets.name);
}

static void panels_prefs_del_preset(struct panels_prefs *pr)
{
    if (!panels_prefs_selected_user(pr)) return;

    size_t ix = pr->sel_preset.user_ix;
    map_preset_def_free(&pr->draft.presets.user.v[ix]);
    arr_erase(&pr->draft.presets.user, ix);

    if (pr->def_preset.is_user) {
        if (pr->def_preset.user_ix == ix)
            pr->def_preset = (typeof(pr->def_preset)) {0};
        else if (pr->def_preset.user_ix > ix)
            pr->def_preset.user_ix--;
    }
    panels_prefs_sync_default_name(pr);

    if (pr->draft.presets.user.len > 0) {
        if (pr->sel_preset.user_ix >= pr->draft.presets.user.len)
            pr->sel_preset.user_ix = pr->draft.presets.user.len - 1U;
    }
    else {
        pr->sel_preset.is_user = false;
        pr->sel_preset.builtin_id = panels_prefs_effective_def_builtin(pr);
    }

    panels_prefs_rebuild_preset_list(pr, false);
    panels_prefs_load_preset_fields(pr);
}

static void panels_prefs_set_default_preset(struct panels_prefs *pr)
{
    const struct map_preset_def *u = panels_prefs_selected_user(pr);
    if (u) {
        if (!str_trim(strbuf_str(&u->name)).len) return;
        pr->def_preset = (typeof(pr->def_preset)) {
            .is_user = true,
            .user_ix = pr->sel_preset.user_ix,
        };
    }
    else {
        if (!map_preset_get(pr->sel_preset.builtin_id)) return;
        pr->def_preset = (typeof(pr->def_preset)) {
            .builtin_id = pr->sel_preset.builtin_id,
        };
    }
    panels_prefs_sync_default_name(pr);
    panels_prefs_rebuild_preset_list(pr, true);
}

static void panels_prefs_event_preset_fields(struct panels_prefs *pr)
{
    struct map_preset_def *u = panels_prefs_selected_user(pr);
    if (!u) return;

    bool list_dirty = false;
    enum ui_input_ev nev = ui_input_poll(&pr->ui.presets.name);
    if (nev & ui_input_ev_changed) pr->save_err = nullptr;
    struct str nstr = ui_input_str(&pr->ui.presets.name);
    if (!str_eq(strbuf_str(&u->name), nstr)) {
        strbuf_set(&u->name, str_utf8_trunc(nstr, map_name_max));
        if (panels_prefs_is_default_user(pr, pr->sel_preset.user_ix))
            panels_prefs_sync_default_name(pr);
        list_dirty = true;
    }

    uint32_t fev = panels_grid_form_event(&pr->form);
    if (fev & panels_grid_ev_changed) pr->save_err = nullptr;

    struct map_preset_def cur = {0};
    if (panels_grid_form_read_preset(
                &pr->form, (struct panels_grid_form_out) { .preset = &cur }))
    {
        cur.export_preset = u->export_preset;
        if (!map_preset_def_eq(&cur, u)) {
            cur.name = u->name;
            cur.builtin = false;
            *u = cur;
        }
    }

    if (ui_dropdown_event(&pr->ui.presets.exp_preset)) {
        pr->save_err = nullptr;
        uint64_t esel = ui_dropdown_selected(&pr->ui.presets.exp_preset);
        if (esel == panels_prefs_export_auto_id) {
            strbuf_clear(&u->export_preset);
        }
        else if (esel >= panels_prefs_builtin_base) {
            const struct io_export_preset *b = io_export_preset_get(
                    (enum io_export_preset_id) (esel - panels_prefs_builtin_base));
            if (b) strbuf_set(&u->export_preset, b->key);
        }
        else if (esel >= panels_prefs_export_user_base) {
            size_t eix = (size_t) (esel - panels_prefs_export_user_base);
            if (eix < pr->draft.export_presets.user.len) {
                strbuf_set(&u->export_preset,
                        str_trim(strbuf_str(&pr->draft.export_presets.user.v[eix].name)));
            }
        }
    }

    if (list_dirty) panels_prefs_rebuild_preset_list(pr, true);
    panels_prefs_update_preset_summary(pr);
}

static void panels_prefs_event_presets(struct panels_prefs *pr)
{
    if (ui_button_event(&pr->ui.presets.add)) { pr->save_err = nullptr; panels_prefs_add_preset(pr, false); }
    if (ui_button_event(&pr->ui.presets.dup)) { pr->save_err = nullptr; panels_prefs_add_preset(pr, true); }
    if (ui_button_event(&pr->ui.presets.del)) { pr->save_err = nullptr; panels_prefs_del_preset(pr); }
    if (ui_button_event(&pr->ui.presets.def)) { pr->save_err = nullptr; panels_prefs_set_default_preset(pr); }

    uint64_t sel = ui_list_event(&pr->ui.presets.list);
    if (sel > 0) {
        pr->save_err = nullptr;
        if (sel >= panels_prefs_builtin_base) {
            uint64_t bid = sel - panels_prefs_builtin_base;
            if (bid > map_preset_nil && bid < map_preset_len) {
                pr->sel_preset.is_user = false;
                pr->sel_preset.builtin_id = (enum map_preset_id) bid;
                panels_prefs_load_preset_fields(pr);
            }
        }
        else if (sel <= pr->draft.presets.user.len) {
            pr->sel_preset.is_user = true;
            pr->sel_preset.user_ix = (size_t) (sel - 1U);
            panels_prefs_load_preset_fields(pr);
        }
    }
    panels_prefs_event_preset_fields(pr);
}

static const char *panels_prefs_validate_presets(struct panels_prefs *pr)
{
    if (panels_prefs_selected_user(pr)) {
        const char *ferr = nullptr;
        if (!panels_grid_form_read_preset(
                &pr->form, (struct panels_grid_form_out) { .err = &ferr }))
            return ferr ? ferr : "Invalid preset settings";
    }

    for (size_t i = 0; i < pr->draft.presets.user.len; ++i) {
        const struct map_preset_def *u = &pr->draft.presets.user.v[i];
        struct str nm = str_trim(strbuf_str(&u->name));
        if (!map_valid_name(nm)) return "Preset name required (1..128)";
        if (map_preset_is_builtin_name(nm)) return "Preset name conflicts with built-in";
        if (!map_preset_def_valid(u, nullptr)) return "Invalid map preset parameters";
        for (size_t j = 0; j < i; ++j) {
            if (str_eq_ci(nm, str_trim(strbuf_str(&pr->draft.presets.user.v[j].name))))
                return "Duplicate preset name";
        }
    }
    return nullptr;
}

static void panels_prefs_on_units_changed(struct panels_prefs *pr)
{
    bool sel_changed = false;
    if (!pr->sel_preset.is_user && !pr->def_preset.is_user &&
        pr->def_preset.builtin_id == map_preset_nil)
    {
        enum map_preset_id next = map_preset_default_for(pr->draft.presets.units);
        sel_changed = (next != pr->sel_preset.builtin_id);
        pr->sel_preset.builtin_id = next;
    }
    panels_prefs_rebuild_preset_list(pr, !sel_changed);
    if (!pr->sel_preset.is_user) panels_prefs_load_preset_fields(pr);
}

static void panels_prefs_open_presets(struct panels_prefs *pr)
{
    pr->def_preset = (typeof(pr->def_preset)) {0};

    struct str def = str_trim(strbuf_str(&pr->draft.presets.default_name));
    if (def.len) {
        bool matched_user = false;
        for (size_t i = 0; i < pr->draft.presets.user.len; ++i) {
            if (str_eq_ci(strbuf_str(&pr->draft.presets.user.v[i].name), def)) {
                pr->def_preset.is_user = true;
                pr->def_preset.user_ix = i;
                matched_user = true;
                break;
            }
        }
        if (!matched_user) {
            const struct map_preset *b = map_preset_find_any(def);
            if (b) pr->def_preset.builtin_id = b->id;
        }
    }

    if (pr->def_preset.is_user) {
        pr->sel_preset = pr->def_preset;
    }
    else {
        pr->sel_preset = (typeof(pr->sel_preset)) {
            .builtin_id = panels_prefs_effective_def_builtin(pr),
        };
    }

    panels_prefs_rebuild_preset_list(pr, false);
    panels_prefs_load_preset_fields(pr);
}

static void panels_prefs_build_presets_tab(struct panels_prefs *pr, struct ui_panel *panel)
{
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node.presets) {
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&pr->ui.presets.add);
            ui_item(&pr->ui.presets.dup);
            ui_item(&pr->ui.presets.del);
            ui_spacer();
            ui_item(&pr->ui.presets.def);
        }
        ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&pr->ui.presets.list, .w = ui_px(panels_prefs_list_w), .h = ui_grow(1));
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
                   .scroll = &pr->ui.presets.scroll) {
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Preset Name", &pr->ui.presets.name);
                }
                panels_grid_form_build(&pr->form, &panel->layout, panels_prefs_lbl_w);
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Default Export", &pr->ui.presets.exp_preset);
                }
                ui_spacer();
                ui_item(&pr->ui.presets.summary, .w = ui_grow(1));
            }
        }
    }
}
