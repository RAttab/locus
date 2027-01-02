/* presets.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// preset spec & form sync
// -----------------------------------------------------------------------------

static const struct panels_prefs_tab_spec panels_prefs_presets_spec;

static size_t panels_prefs_preset_user_len(const struct panels_prefs *pr)
{
    return pr->draft.presets.user.len;
}

static void *panels_prefs_preset_user_at(struct panels_prefs *pr, size_t ix)
{
    return &pr->draft.presets.user.v[ix];
}

static void panels_prefs_preset_user_erase(struct panels_prefs *pr, size_t ix)
{
    map_preset_def_free(&pr->draft.presets.user.v[ix]);
    arr_erase(&pr->draft.presets.user, ix);
}

static bool panels_prefs_preset_user_valid(const void *p)
{
    return map_preset_def_valid(p, nullptr);
}

static struct panels_prefs_builtin panels_prefs_preset_builtin_at(size_t ix)
{
    const struct map_preset *b = map_preset_at(ix);
    return b ? (struct panels_prefs_builtin) { .id = b->id, .label = b->label }
             : (struct panels_prefs_builtin) {0};
}

static struct str panels_prefs_preset_builtin_label(uint8_t id)
{
    const struct map_preset *b = map_preset_get((enum map_preset_id) id);
    return b ? b->label : str_nil();
}

static uint8_t panels_prefs_preset_builtin_find(struct str name)
{
    const struct map_preset *b = map_preset_find_any(name);
    return b ? (uint8_t) b->id : 0;
}

static uint8_t panels_prefs_preset_builtin_default(const struct panels_prefs *pr)
{
    return (uint8_t) map_preset_default_for(pr->draft.presets.units);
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
        if (!pr->presets.sel.is_user)
            strbuf_append(ui_set(&pr->ui.presets.summary), str_lit("  (Built-in)"));
    }
    else {
        pr->ui.presets.summary.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&pr->ui.presets.summary), err ? err : "Invalid settings");
    }
}

static uint64_t panels_prefs_find_export_dd_id(
        const struct io_export_preset_cfg *ecfg, struct str ep)
{
    if (!ep.len) return panels_prefs_export_auto_id;
    for (size_t i = 0; i < ecfg->user.len; ++i) {
        if (str_eq_ci(strbuf_str(&ecfg->user.v[i].name), ep))
            return panels_prefs_export_user_base + (uint64_t) i;
    }
    const struct io_export_preset *b = io_export_preset_find_any(ep);
    return b ? (panels_prefs_builtin_base + (uint64_t) b->id) : panels_prefs_export_auto_id;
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

    const struct map_preset_def *u = panels_prefs_tab_selected_user(
            &panels_prefs_presets_spec, pr);
    uint64_t sel_id = panels_prefs_export_auto_id;
    if (u) {
        ui_widget_enable(dd);
        sel_id = panels_prefs_find_export_dd_id(
                ecfg, str_trim(strbuf_str(&u->export_preset)));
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
    const struct map_preset_def *u = panels_prefs_tab_selected_user(
            &panels_prefs_presets_spec, pr);
    if (u) {
        ui_input_set_str(&pr->ui.presets.name, strbuf_str(&u->name));
        ui_widget_enable(&pr->ui.presets.name);
        panels_grid_form_set_disabled(&pr->form, false);
        panels_grid_form_load_preset(&pr->form, u);
    }
    else {
        pr->presets.sel.is_user = false;
        if (pr->presets.sel.builtin_id <= map_preset_nil ||
            pr->presets.sel.builtin_id >= map_preset_len)
        {
            pr->presets.sel.builtin_id = (uint8_t) map_preset_default_for(
                    pr->draft.presets.units);
        }
        locus_cleanup(map_preset_def_free) struct map_preset_def b =
            map_preset_def_from_builtin(
                    (enum map_preset_id) pr->presets.sel.builtin_id, pr->draft.presets.units);
        ui_input_set_str(&pr->ui.presets.name, strbuf_str(&b.name));
        ui_widget_disable(&pr->ui.presets.name);
        panels_grid_form_load_preset(&pr->form, &b);
        panels_grid_form_set_disabled(&pr->form, true);
    }

    panels_prefs_sync_preset_export_dd(pr);
    panels_prefs_tab_sync_btns(&panels_prefs_presets_spec, pr);
    panels_prefs_update_preset_summary(pr);
}


// -----------------------------------------------------------------------------
// preset actions, events & validation
// -----------------------------------------------------------------------------

static void panels_prefs_add_preset(struct panels_prefs *pr, bool duplicate_selected)
{
    if (pr->draft.presets.user.len >= map_max_user_presets) return;

    locus_cleanup(map_preset_def_free) struct map_preset_def copy = {0};
    locus_cleanup(strbuf_free) struct strbuf name = {0};

    if (duplicate_selected) {
        const struct map_preset_def *u = panels_prefs_tab_selected_user(
                &panels_prefs_presets_spec, pr);
        copy = u ? map_preset_def_clone(u)
                 : map_preset_def_from_builtin(
                         (enum map_preset_id) pr->presets.sel.builtin_id, pr->draft.presets.units);
        panels_prefs_tab_make_copy_name(
                &panels_prefs_presets_spec, pr, strbuf_str(&copy.name), &name);
    }
    else {
        panels_prefs_tab_sync_default_name(&panels_prefs_presets_spec, pr);
        copy = map_preset_cfg_resolve_default(&pr->draft.presets);
        enum map_unit_system us = pr->draft.presets.units;
        copy.paper.unit = map_unit_system_paper_unit(us);
        copy.unit = map_unit_system_world_unit(us);
        copy.cell.scale = map_unit_system_cell_scale(us);
        if (copy.mode == map_size_print)
            copy.cell.in = map_unit_system_cell_in(us);
        panels_prefs_make_unique_name(
                &panels_prefs_presets_spec, pr, str_lit("Custom Preset"), &name);
    }

    strbuf_set(&copy.name, strbuf_str(&name));
    copy.builtin = false;
    arr_push(&pr->draft.presets.user, copy);
    copy = (struct map_preset_def) {0};

    panels_prefs_tab_finish_add(&panels_prefs_presets_spec, pr);
}

static_assert(offsetof(struct map_preset_def, name) == 0);
static const struct panels_prefs_tab_spec panels_prefs_presets_spec = {
    .off = {
        .state      = offsetof(struct panels_prefs, presets),
        .ui         = offsetof(struct panels_prefs, ui.presets.tab),
        .def_name   = offsetof(struct panels_prefs, draft.presets.default_name),
        .name_input = offsetof(struct panels_prefs, ui.presets.name),
    },
    .user = {
        .max   = map_max_user_presets,
        .len   = panels_prefs_preset_user_len,
        .at    = panels_prefs_preset_user_at,
        .erase = panels_prefs_preset_user_erase,
        .valid = panels_prefs_preset_user_valid,
    },
    .builtin = {
        .len        = map_preset_len,
        .count      = map_preset_count,
        .at         = panels_prefs_preset_builtin_at,
        .label      = panels_prefs_preset_builtin_label,
        .find       = panels_prefs_preset_builtin_find,
        .default_id = panels_prefs_preset_builtin_default,
        .is_name    = map_preset_is_builtin_name,
    },
    .err = {
        .req     = "Preset name required (1..128)",
        .builtin = "Preset name conflicts with built-in",
        .invalid = "Invalid map preset parameters",
        .dup     = "Duplicate preset name",
    },
    .fn = {
        .add         = panels_prefs_add_preset,
        .load_fields = panels_prefs_load_preset_fields,
    },
};

static void panels_prefs_event_preset_fields(struct panels_prefs *pr)
{
    struct map_preset_def *u = panels_prefs_tab_selected_user(
            &panels_prefs_presets_spec, pr);
    if (!u) return;

    bool list_dirty = false;
    enum ui_input_ev nev = ui_input_poll(&pr->ui.presets.name);
    if (nev & ui_input_ev_changed) pr->save_err = nullptr;
    struct str nstr = ui_input_str(&pr->ui.presets.name);
    if (!str_eq(strbuf_str(&u->name), nstr)) {
        strbuf_set(&u->name, str_utf8_trunc(nstr, map_name_max));
        if (panels_prefs_tab_is_default_user(
                &panels_prefs_presets_spec, pr, pr->presets.sel.user_ix))
        {
            panels_prefs_tab_sync_default_name(&panels_prefs_presets_spec, pr);
        }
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

    if (list_dirty) panels_prefs_tab_rebuild_list(&panels_prefs_presets_spec, pr, true);
    panels_prefs_update_preset_summary(pr);
}

static void panels_prefs_event_presets(struct panels_prefs *pr)
{
    (void) panels_prefs_tab_handle_events(&panels_prefs_presets_spec, pr);
    panels_prefs_event_preset_fields(pr);
}

static const char *panels_prefs_validate_presets(struct panels_prefs *pr)
{
    if (panels_prefs_tab_selected_user(&panels_prefs_presets_spec, pr)) {
        const char *ferr = nullptr;
        if (!panels_grid_form_read_preset(
                &pr->form, (struct panels_grid_form_out) { .err = &ferr }))
            return ferr ? ferr : "Invalid preset settings";
    }
    return panels_prefs_tab_validate(&panels_prefs_presets_spec, pr);
}

static void panels_prefs_on_units_changed(struct panels_prefs *pr)
{
    bool sel_changed = false;
    if (!pr->presets.sel.is_user && !pr->presets.def.is_user &&
        pr->presets.def.builtin_id == map_preset_nil)
    {
        uint8_t next = (uint8_t) map_preset_default_for(pr->draft.presets.units);
        sel_changed = (next != pr->presets.sel.builtin_id);
        pr->presets.sel.builtin_id = next;
    }
    panels_prefs_tab_rebuild_list(&panels_prefs_presets_spec, pr, !sel_changed);
    if (!pr->presets.sel.is_user) panels_prefs_load_preset_fields(pr);
}

static void panels_prefs_build_presets_tab(struct panels_prefs *pr, struct ui_panel *panel)
{
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node.presets) {
        panels_prefs_tab_build_toolbar(&pr->ui.presets.tab);
        ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&pr->ui.presets.tab.list,
                    .w = ui_px(panels_st.prefs.list_w), .h = ui_grow(1));
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
                   .scroll = &pr->ui.presets.scroll) {
                ui_form(panels_st.prefs.lbl_w) {
                    ui_field("Preset Name", &pr->ui.presets.name);
                }
                panels_grid_form_build(&pr->form, &panel->layout, panels_st.prefs.lbl_w);
                ui_form(panels_st.prefs.lbl_w) {
                    ui_field("Default Export", &pr->ui.presets.exp_preset);
                }
                ui_spacer();
                ui_item(&pr->ui.presets.summary, .w = ui_grow(1));
            }
        }
    }
}
