/* prefs_presets.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// preset selection & default tracking
// -----------------------------------------------------------------------------

static struct map_preset_def *ux_prefs_selected_user(struct ux_prefs *pr)
{
    if (!pr->sel_preset_is_user || pr->sel_preset_ix >= pr->draft_presets.user.len)
        return nullptr;
    return &pr->draft_presets.user.v[pr->sel_preset_ix];
}

static enum map_preset_id ux_prefs_effective_def_builtin(const struct ux_prefs *pr)
{
    if (pr->def_preset_builtin_id > map_preset_nil &&
        pr->def_preset_builtin_id < map_preset_len)
    {
        return pr->def_preset_builtin_id;
    }
    return map_preset_default_for(pr->draft_presets.units);
}

static bool ux_prefs_is_default_user(const struct ux_prefs *pr, size_t ix)
{
    return pr->def_preset_is_user && pr->def_preset_user_ix == ix;
}

static bool ux_prefs_is_default_builtin(const struct ux_prefs *pr, enum map_preset_id id)
{
    return !pr->def_preset_is_user && ux_prefs_effective_def_builtin(pr) == id;
}

static void ux_prefs_sync_default_name(struct ux_prefs *pr)
{
    if (pr->def_preset_is_user && pr->def_preset_user_ix < pr->draft_presets.user.len) {
        struct str nm = str_trim(strbuf_str(
                &pr->draft_presets.user.v[pr->def_preset_user_ix].name));
        strbuf_set(&pr->draft_presets.default_name, nm);
        return;
    }
    if (pr->def_preset_builtin_id > map_preset_nil &&
        pr->def_preset_builtin_id < map_preset_len)
    {
        const struct map_preset *b = map_preset_get(pr->def_preset_builtin_id);
        if (b) {
            strbuf_set(&pr->draft_presets.default_name, b->label);
            return;
        }
    }
    strbuf_clear(&pr->draft_presets.default_name);
}

static void ux_prefs_sync_preset_btns(struct ux_prefs *pr)
{
    bool can_add = pr->draft_presets.user.len < map_max_user_presets;
    const struct map_preset_def *u = ux_prefs_selected_user(pr);
    bool is_def = u
        ? ux_prefs_is_default_user(pr, pr->sel_preset_ix)
        : ux_prefs_is_default_builtin(pr, pr->sel_builtin_id);
    bool has_sel = u ? (str_trim(strbuf_str(&u->name)).len > 0)
                     : (map_preset_get(pr->sel_builtin_id) != nullptr);

    ui_widget_disabled(&pr->ui.p_add, !can_add);
    ui_widget_disabled(&pr->ui.p_dup, !can_add);
    ui_widget_disabled(&pr->ui.p_del, !u);
    ui_widget_disabled(&pr->ui.p_def, !has_sel || is_def);
}

static void ux_prefs_rebuild_preset_list(struct ux_prefs *pr)
{
    unit prev_off = pr->ui.presets.scroll.y.off;
    ui_list_clear(&pr->ui.presets);

    for (size_t i = 0; i < pr->draft_presets.user.len; ++i) {
        const struct map_preset_def *u = &pr->draft_presets.user.v[i];
        struct strbuf *sb = ui_list_add(&pr->ui.presets, (uint64_t) (i + 1U));
        if (ux_prefs_is_default_user(pr, i))
            strbuf_append(sb, str_lit("[*] "));
        strbuf_append(sb, strbuf_str(&u->name));
    }

    size_t n_builtin = map_preset_count();
    for (size_t i = 0; i < n_builtin; ++i) {
        const struct map_preset *b = map_preset_at(i);
        struct strbuf *sb = ui_list_add(
                &pr->ui.presets, ux_prefs_builtin_base + (uint64_t) b->id);
        if (ux_prefs_is_default_builtin(pr, b->id))
            strbuf_append(sb, str_lit("[*] "));
        strbuf_append(sb, b->label);
    }

    uint64_t sel_id = pr->sel_preset_is_user
        ? (uint64_t) (pr->sel_preset_ix + 1U)
        : (ux_prefs_builtin_base + (uint64_t) pr->sel_builtin_id);
    (void) ui_list_select(&pr->ui.presets, sel_id);
    ui_scroll_to(&pr->ui.presets.scroll, 0, prev_off);
    ux_prefs_sync_preset_btns(pr);
}

static void ux_prefs_update_preset_summary(struct ux_prefs *pr)
{
    struct map_grid g = {0};
    const char *err = nullptr;
    if (ux_grid_form_read_preset(&pr->form, nullptr, &g, &err)) {
        pr->ui.p_summary.s = &ui_st.label.mono_sm;
        ux_grid_form_fmt_summary(
                &g, pr->form.mode, pr->form.paper_unit, ui_set(&pr->ui.p_summary));
        if (!pr->sel_preset_is_user)
            strbuf_append(ui_set(&pr->ui.p_summary), str_lit("  (Built-in)"));
    }
    else {
        pr->ui.p_summary.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&pr->ui.p_summary), err ? err : "Invalid settings");
    }
}

static void ux_prefs_load_preset_fields(struct ux_prefs *pr)
{
    const struct map_preset_def *u = ux_prefs_selected_user(pr);
    if (u) {
        ui_input_set_str(&pr->ui.preset_name, strbuf_str(&u->name));
        ui_widget_enable(&pr->ui.preset_name);
        ux_grid_form_set_disabled(&pr->form, false);
        ux_grid_form_load_preset(&pr->form, u);
    }
    else {
        pr->sel_preset_is_user = false;
        if (pr->sel_builtin_id <= map_preset_nil || pr->sel_builtin_id >= map_preset_len)
            pr->sel_builtin_id = map_preset_default_for(pr->draft_presets.units);
        locus_cleanup(map_preset_def_free) struct map_preset_def b =
            map_preset_def_from_builtin(pr->sel_builtin_id, pr->draft_presets.units);
        ui_input_set_str(&pr->ui.preset_name, strbuf_str(&b.name));
        ui_widget_disable(&pr->ui.preset_name);
        ux_grid_form_load_preset(&pr->form, &b);
        ux_grid_form_set_disabled(&pr->form, true);
    }

    ux_prefs_sync_preset_btns(pr);
    ux_prefs_update_preset_summary(pr);
}


// -----------------------------------------------------------------------------
// preset actions, events & validation
// -----------------------------------------------------------------------------

static void ux_prefs_make_unique_name(
        const struct ux_prefs *pr, struct str base, struct strbuf *out)
{
    strbuf_set(out, str_utf8_trunc(base, map_name_max));
    if (!map_preset_is_builtin_name(strbuf_str(out)) &&
        !map_preset_cfg_find_user_c(&pr->draft_presets, strbuf_str(out)))
    {
        return;
    }

    for (unsigned n = 2; n < 1000; ++n) {
        strbuf_setf(out, "%.*s %u", str_fmt_n(base, map_name_max - 6U), n);
        if (!map_preset_is_builtin_name(strbuf_str(out)) &&
            !map_preset_cfg_find_user_c(&pr->draft_presets, strbuf_str(out)))
        {
            return;
        }
    }
}

static void ux_prefs_add_preset(struct ux_prefs *pr, bool duplicate_selected)
{
    if (pr->draft_presets.user.len >= map_max_user_presets) return;

    locus_cleanup(map_preset_def_free) struct map_preset_def copy = {0};
    locus_cleanup(strbuf_free) struct strbuf name = {0};

    if (duplicate_selected) {
        const struct map_preset_def *u = ux_prefs_selected_user(pr);
        copy = u ? map_preset_def_clone(u)
                 : map_preset_def_from_builtin(pr->sel_builtin_id, pr->draft_presets.units);
        locus_cleanup(strbuf_free) struct strbuf base = {0};
        strbuf_setf(&base, "%.*s Copy", str_fmt_n(strbuf_str(&copy.name), map_name_max - 8U));
        ux_prefs_make_unique_name(pr, strbuf_str(&base), &name);
    }
    else {
        ux_prefs_sync_default_name(pr);
        copy = map_preset_cfg_resolve_default(&pr->draft_presets);
        enum map_unit_system us = pr->draft_presets.units;
        copy.paper_unit = map_unit_system_paper_unit(us);
        copy.unit = map_unit_system_world_unit(us);
        copy.cell_scale = map_unit_system_cell_scale(us);
        if (copy.mode == map_size_print)
            copy.cell_in = map_unit_system_cell_in(us);
        ux_prefs_make_unique_name(pr, str_lit("Custom Preset"), &name);
    }

    strbuf_set(&copy.name, strbuf_str(&name));
    copy.builtin = false;
    arr_push(&pr->draft_presets.user, copy);
    copy = (struct map_preset_def) {0};

    pr->sel_preset_is_user = true;
    pr->sel_preset_ix = pr->draft_presets.user.len - 1U;
    ux_prefs_rebuild_preset_list(pr);
    ui_list_sync_scroll(&pr->ui.presets);
    ux_prefs_load_preset_fields(pr);
    ui_input_focus(&pr->ui.preset_name);
    ui_input_select_all(&pr->ui.preset_name);
}

static void ux_prefs_del_preset(struct ux_prefs *pr)
{
    if (!ux_prefs_selected_user(pr)) return;

    size_t ix = pr->sel_preset_ix;
    map_preset_def_free(&pr->draft_presets.user.v[ix]);
    arr_erase(&pr->draft_presets.user, ix);

    if (pr->def_preset_is_user) {
        if (pr->def_preset_user_ix == ix) {
            pr->def_preset_is_user = false;
            pr->def_preset_builtin_id = map_preset_nil;
        }
        else if (pr->def_preset_user_ix > ix) {
            pr->def_preset_user_ix--;
        }
    }
    ux_prefs_sync_default_name(pr);

    if (pr->draft_presets.user.len > 0) {
        if (pr->sel_preset_ix >= pr->draft_presets.user.len)
            pr->sel_preset_ix = pr->draft_presets.user.len - 1U;
    }
    else {
        pr->sel_preset_is_user = false;
        pr->sel_builtin_id = ux_prefs_effective_def_builtin(pr);
    }

    ux_prefs_rebuild_preset_list(pr);
    ux_prefs_load_preset_fields(pr);
}

static void ux_prefs_set_default_preset(struct ux_prefs *pr)
{
    const struct map_preset_def *u = ux_prefs_selected_user(pr);
    if (u) {
        if (!str_trim(strbuf_str(&u->name)).len) return;
        pr->def_preset_is_user = true;
        pr->def_preset_user_ix = pr->sel_preset_ix;
        pr->def_preset_builtin_id = map_preset_nil;
    }
    else {
        if (!map_preset_get(pr->sel_builtin_id)) return;
        pr->def_preset_is_user = false;
        pr->def_preset_builtin_id = pr->sel_builtin_id;
    }
    ux_prefs_sync_default_name(pr);
    ux_prefs_rebuild_preset_list(pr);
}

static void ux_prefs_event_preset_fields(struct ux_prefs *pr)
{
    struct map_preset_def *u = ux_prefs_selected_user(pr);
    if (!u) return;

    bool list_dirty = false;
    (void) ui_input_event(&pr->ui.preset_name);
    struct str nstr = ui_input_str(&pr->ui.preset_name);
    if (!str_eq(strbuf_str(&u->name), nstr)) {
        strbuf_set(&u->name, str_utf8_trunc(nstr, map_name_max));
        if (ux_prefs_is_default_user(pr, pr->sel_preset_ix))
            ux_prefs_sync_default_name(pr);
        list_dirty = true;
    }

    (void) ux_grid_form_event(&pr->form);

    struct map_preset_def cur = {0};
    if (ux_grid_form_read_preset(&pr->form, &cur, nullptr, nullptr) &&
        !map_preset_def_eq(&cur, u))
    {
        cur.name = u->name;
        cur.builtin = false;
        *u = cur;
    }

    if (list_dirty) ux_prefs_rebuild_preset_list(pr);
    ux_prefs_update_preset_summary(pr);
}

static void ux_prefs_event_presets(struct ux_prefs *pr)
{
    if (ui_button_event(&pr->ui.p_add)) ux_prefs_add_preset(pr, false);
    if (ui_button_event(&pr->ui.p_dup)) ux_prefs_add_preset(pr, true);
    if (ui_button_event(&pr->ui.p_del)) ux_prefs_del_preset(pr);
    if (ui_button_event(&pr->ui.p_def)) ux_prefs_set_default_preset(pr);

    uint64_t sel = ui_list_event(&pr->ui.presets);
    if (sel > 0) {
        if (sel >= ux_prefs_builtin_base) {
            uint64_t bid = sel - ux_prefs_builtin_base;
            if (bid > map_preset_nil && bid < map_preset_len) {
                pr->sel_preset_is_user = false;
                pr->sel_builtin_id = (enum map_preset_id) bid;
                ux_prefs_load_preset_fields(pr);
            }
        }
        else if (sel <= pr->draft_presets.user.len) {
            pr->sel_preset_is_user = true;
            pr->sel_preset_ix = (size_t) (sel - 1U);
            ux_prefs_load_preset_fields(pr);
        }
    }
    ux_prefs_event_preset_fields(pr);
}

static const char *ux_prefs_validate_presets(struct ux_prefs *pr)
{
    if (ux_prefs_selected_user(pr)) {
        const char *ferr = nullptr;
        if (!ux_grid_form_read_preset(&pr->form, nullptr, nullptr, &ferr))
            return ferr ? ferr : "Invalid preset settings";
    }

    for (size_t i = 0; i < pr->draft_presets.user.len; ++i) {
        const struct map_preset_def *u = &pr->draft_presets.user.v[i];
        struct str nm = str_trim(strbuf_str(&u->name));
        if (!map_valid_name(nm)) return "Preset name required (1..128)";
        if (map_preset_is_builtin_name(nm)) return "Preset name conflicts with built-in";
        if (!map_preset_def_valid(u, nullptr)) return "Invalid map preset parameters";
        for (size_t j = 0; j < i; ++j) {
            if (str_eq_ci(nm, str_trim(strbuf_str(&pr->draft_presets.user.v[j].name))))
                return "Duplicate preset name";
        }
    }
    return nullptr;
}

static void ux_prefs_on_units_changed(struct ux_prefs *pr)
{
    if (!pr->sel_preset_is_user && !pr->def_preset_is_user &&
        pr->def_preset_builtin_id == map_preset_nil)
    {
        pr->sel_builtin_id = map_preset_default_for(pr->draft_presets.units);
    }
    ux_prefs_rebuild_preset_list(pr);
    if (!pr->sel_preset_is_user) ux_prefs_load_preset_fields(pr);
}

static void ux_prefs_open_presets(struct ux_prefs *pr)
{
    pr->def_preset_is_user = false;
    pr->def_preset_user_ix = 0;
    pr->def_preset_builtin_id = map_preset_nil;

    struct str def = str_trim(strbuf_str(&pr->draft_presets.default_name));
    if (def.len) {
        bool matched_user = false;
        for (size_t i = 0; i < pr->draft_presets.user.len; ++i) {
            if (str_eq_ci(strbuf_str(&pr->draft_presets.user.v[i].name), def)) {
                pr->def_preset_is_user = true;
                pr->def_preset_user_ix = i;
                matched_user = true;
                break;
            }
        }
        if (!matched_user) {
            const struct map_preset *b = map_preset_find_any(def);
            if (b) pr->def_preset_builtin_id = b->id;
        }
    }

    if (pr->def_preset_is_user) {
        pr->sel_preset_is_user = true;
        pr->sel_preset_ix = pr->def_preset_user_ix;
    }
    else {
        pr->sel_preset_is_user = false;
        pr->sel_builtin_id = ux_prefs_effective_def_builtin(pr);
    }

    ux_prefs_rebuild_preset_list(pr);
    ux_prefs_load_preset_fields(pr);
}

static void ux_prefs_build_presets_tab(struct ux_prefs *pr, struct ui_panel *panel)
{
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node_presets) {
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&pr->ui.p_add);
            ui_item(&pr->ui.p_dup);
            ui_item(&pr->ui.p_del);
            ui_spacer();
            ui_item(&pr->ui.p_def);
        }
        ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&pr->ui.presets, .w = ui_px(ux_prefs_list_w), .h = ui_grow(1));
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm) {
                ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm,
                        .align = ui_align_center,
                        .cols = { ui_px(ux_prefs_lbl_w), ui_grow(1) }) {
                    ui_item(&pr->ui.lbl_pname);
                    ui_item(&pr->ui.preset_name, .w = ui_grow(1));
                }
                ux_grid_form_build(&pr->form, &panel->layout, ux_prefs_lbl_w);
                ui_spacer();
                ui_item(&pr->ui.p_summary, .w = ui_grow(1));
            }
        }
    }
}
