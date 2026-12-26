/* palettes.c
   Rémi Attab (remi.attab@gmail.com), 26 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// color palette selection & default tracking
// -----------------------------------------------------------------------------

static struct map_palette *panels_prefs_selected_user_pal(struct panels_prefs *pr)
{
    if (!pr->pal.sel.is_user || pr->pal.sel.user_ix >= pr->draft.palettes.user.len)
        return nullptr;
    return &pr->draft.palettes.user.v[pr->pal.sel.user_ix];
}

static enum map_palette_preset_id panels_prefs_effective_def_pal_builtin(
        const struct panels_prefs *pr)
{
    if (pr->pal.def.builtin_id > map_palette_preset_nil &&
        pr->pal.def.builtin_id < map_palette_preset_len)
    {
        return pr->pal.def.builtin_id;
    }
    return map_palette_preset_default_id;
}

static bool panels_prefs_is_default_user_pal(const struct panels_prefs *pr, size_t ix)
{
    return pr->pal.def.is_user && pr->pal.def.user_ix == ix;
}

static bool panels_prefs_is_default_builtin_pal(
        const struct panels_prefs *pr, enum map_palette_preset_id id)
{
    return !pr->pal.def.is_user && panels_prefs_effective_def_pal_builtin(pr) == id;
}

static void panels_prefs_sync_pal_default_name(struct panels_prefs *pr)
{
    if (pr->pal.def.is_user && pr->pal.def.user_ix < pr->draft.palettes.user.len) {
        struct str nm = str_trim(strbuf_str(
                &pr->draft.palettes.user.v[pr->pal.def.user_ix].name));
        strbuf_set(&pr->draft.palettes.default_name, nm);
        return;
    }
    if (pr->pal.def.builtin_id > map_palette_preset_nil &&
        pr->pal.def.builtin_id < map_palette_preset_len)
    {
        const struct map_palette_preset *b = map_palette_preset_get(pr->pal.def.builtin_id);
        if (b) {
            strbuf_set(&pr->draft.palettes.default_name, b->label);
            return;
        }
    }
    strbuf_clear(&pr->draft.palettes.default_name);
}

static void panels_prefs_sync_pal_btns(struct panels_prefs *pr)
{
    bool can_add_preset = pr->draft.palettes.user.len < map_max_user_palettes;
    const struct map_palette *u = panels_prefs_selected_user_pal(pr);
    bool is_def = u
        ? panels_prefs_is_default_user_pal(pr, pr->pal.sel.user_ix)
        : panels_prefs_is_default_builtin_pal(pr, pr->pal.sel.builtin_id);
    bool has_sel = u ? (str_trim(strbuf_str(&u->name)).len > 0)
                     : (map_palette_preset_get(pr->pal.sel.builtin_id) != nullptr);

    ui_widget_disabled(&pr->ui.pal.add, !can_add_preset);
    ui_widget_disabled(&pr->ui.pal.dup, !can_add_preset);
    ui_widget_disabled(&pr->ui.pal.del, !u);
    ui_widget_disabled(&pr->ui.pal.def, !has_sel || is_def);

    size_t n_col = u ? u->colors.len : 0;
    size_t cix = pr->ui.pal.grid.selected;
    ui_widget_disabled(&pr->ui.pal.col.add, !u || n_col >= map_palette_max_colors);
    ui_widget_disabled(&pr->ui.pal.col.del, !u || n_col <= 1);
    ui_widget_disabled(&pr->ui.pal.col.left, !u || n_col <= 1 || cix == 0);
    ui_widget_disabled(&pr->ui.pal.col.right, !u || n_col <= 1 || cix + 1 >= n_col);
    ui_widget_disabled(&pr->ui.pal.color, !u || n_col == 0);
}

static void panels_prefs_rebuild_pal_list(struct panels_prefs *pr, bool keep_scroll)
{
    uint64_t sel_id = pr->pal.sel.is_user
        ? (uint64_t) (pr->pal.sel.user_ix + 1U)
        : (panels_prefs_builtin_base + (uint64_t) pr->pal.sel.builtin_id);

    ui_list_rebuild(&pr->ui.pal.list, sel_id, keep_scroll) {
        for (size_t i = 0; i < pr->draft.palettes.user.len; ++i) {
            const struct map_palette *u = &pr->draft.palettes.user.v[i];
            struct strbuf *sb = ui_list_add(&pr->ui.pal.list, (uint64_t) (i + 1U));
            if (panels_prefs_is_default_user_pal(pr, i))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, strbuf_str(&u->name));
        }

        size_t n_builtin = map_palette_preset_count();
        for (size_t i = 0; i < n_builtin; ++i) {
            const struct map_palette_preset *b = map_palette_preset_at(i);
            struct strbuf *sb = ui_list_add(
                    &pr->ui.pal.list, panels_prefs_builtin_base + (uint64_t) b->id);
            if (panels_prefs_is_default_builtin_pal(pr, b->id))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, b->label);
        }
    }
    panels_prefs_sync_pal_btns(pr);
}

static void panels_prefs_load_pal_fields(struct panels_prefs *pr)
{
    const struct map_palette *u = panels_prefs_selected_user_pal(pr);
    if (u) {
        ui_input_set_str(&pr->ui.pal.name, strbuf_str(&u->name));
        ui_widget_enable(&pr->ui.pal.name);
        panels_palette_grid_set(&pr->ui.pal.grid, u->colors.v, u->colors.len, pr->pal.color_ix);
        pr->pal.color_ix = pr->ui.pal.grid.selected;
        if (u->colors.len > 0 && !ui_color_is_open(&pr->ui.pal.color))
            ui_color_set(&pr->ui.pal.color, u->colors.v[pr->pal.color_ix]);
    }
    else {
        pr->pal.sel.is_user = false;
        if (pr->pal.sel.builtin_id <= map_palette_preset_nil ||
            pr->pal.sel.builtin_id >= map_palette_preset_len)
        {
            pr->pal.sel.builtin_id = map_palette_preset_default_id;
        }
        const struct map_palette_preset *b = map_palette_preset_get(pr->pal.sel.builtin_id);
        assert(b);
        ui_input_set_str(&pr->ui.pal.name, b->label);
        ui_widget_disable(&pr->ui.pal.name);
        panels_palette_grid_set(&pr->ui.pal.grid, b->colors, b->len, pr->pal.color_ix);
        pr->pal.color_ix = pr->ui.pal.grid.selected;
        if (b->len > 0 && !ui_color_is_open(&pr->ui.pal.color))
            ui_color_set(&pr->ui.pal.color, b->colors[pr->pal.color_ix]);
    }
    strbuf_setf(ui_set(&pr->ui.pal.count), "%zu / %zu swatches",
            pr->ui.pal.grid.len, map_palette_max_colors);
    panels_prefs_sync_pal_btns(pr);
}


// -----------------------------------------------------------------------------
// color palette actions, events & validation
// -----------------------------------------------------------------------------

static void panels_prefs_make_unique_pal_name(
        const struct panels_prefs *pr, struct str base, struct strbuf *out)
{
    strbuf_set(out, str_utf8_trunc(base, map_name_max));
    if (!map_palette_is_builtin_name(strbuf_str(out)) &&
        !map_palette_cfg_find_user_c(&pr->draft.palettes, strbuf_str(out)))
    {
        return;
    }

    for (unsigned n = 2; n < 1000; ++n) {
        struct str prefix = str_utf8_trunc(base, map_name_max - 6U);
        strbuf_setf(out, "%.*s %u", str_fmt(prefix), n);
        if (!map_palette_is_builtin_name(strbuf_str(out)) &&
            !map_palette_cfg_find_user_c(&pr->draft.palettes, strbuf_str(out)))
        {
            return;
        }
    }
}

static void panels_prefs_add_pal_preset(struct panels_prefs *pr, bool duplicate)
{
    if (pr->draft.palettes.user.len >= map_max_user_palettes) return;

    struct map_palette pal = {0};
    locus_cleanup(strbuf_free) struct strbuf base = {0};
    const struct map_palette *src_u = duplicate ? panels_prefs_selected_user_pal(pr) : nullptr;
    if (src_u) {
        pal = map_palette_clone(src_u);
        strbuf_setf(&base, "%.*s Copy", str_fmt(strbuf_str(&src_u->name)));
    }
    else if (duplicate) {
        const struct map_palette_preset *b = map_palette_preset_get(pr->pal.sel.builtin_id);
        if (!b) b = map_palette_preset_get(map_palette_preset_default_id);
        pal = map_palette_from_builtin(b->id);
        strbuf_setf(&base, "%.*s Copy", str_fmt(b->label));
    }
    else {
        pal = map_palette_default();
        strbuf_set_cstr(&base, "Custom Palette");
    }

    panels_prefs_make_unique_pal_name(pr, strbuf_str(&base), &pal.name);
    pal.builtin = false;

    arr_push(&pr->draft.palettes.user, pal);
    pr->pal.sel.is_user = true;
    pr->pal.sel.user_ix = pr->draft.palettes.user.len - 1;
    pr->pal.color_ix = 0;

    panels_prefs_rebuild_pal_list(pr, false);
    panels_prefs_load_pal_fields(pr);
    ui_input_focus(&pr->ui.pal.name);
    ui_input_select_all(&pr->ui.pal.name);
}

static void panels_prefs_del_pal_preset(struct panels_prefs *pr)
{
    if (!pr->pal.sel.is_user || pr->pal.sel.user_ix >= pr->draft.palettes.user.len)
        return;

    size_t ix = pr->pal.sel.user_ix;
    map_palette_free(&pr->draft.palettes.user.v[ix]);
    arr_erase(&pr->draft.palettes.user, ix);

    if (pr->pal.def.is_user) {
        if (pr->pal.def.user_ix == ix) {
            pr->pal.def.is_user = false;
            pr->pal.def.builtin_id = map_palette_preset_default_id;
        }
        else if (pr->pal.def.user_ix > ix) {
            pr->pal.def.user_ix--;
        }
    }

    if (pr->draft.palettes.user.len > 0) {
        pr->pal.sel.is_user = true;
        pr->pal.sel.user_ix = locus_min(ix, pr->draft.palettes.user.len - 1);
    }
    else {
        pr->pal.sel.is_user = false;
        pr->pal.sel.builtin_id = panels_prefs_effective_def_pal_builtin(pr);
    }
    pr->pal.color_ix = 0;

    panels_prefs_sync_pal_default_name(pr);
    panels_prefs_rebuild_pal_list(pr, false);
    panels_prefs_load_pal_fields(pr);
}

static void panels_prefs_set_default_pal(struct panels_prefs *pr)
{
    if (pr->pal.sel.is_user && pr->pal.sel.user_ix < pr->draft.palettes.user.len) {
        pr->pal.def.is_user = true;
        pr->pal.def.user_ix = pr->pal.sel.user_ix;
    }
    else if (pr->pal.sel.builtin_id > map_palette_preset_nil &&
             pr->pal.sel.builtin_id < map_palette_preset_len)
    {
        pr->pal.def.is_user = false;
        pr->pal.def.builtin_id = pr->pal.sel.builtin_id;
    }
    panels_prefs_sync_pal_default_name(pr);
    panels_prefs_rebuild_pal_list(pr, true);
}

static const char *panels_prefs_validate_palettes(const struct panels_prefs *pr)
{
    for (size_t i = 0; i < pr->draft.palettes.user.len; ++i) {
        const struct map_palette *p = &pr->draft.palettes.user.v[i];
        struct str nm = str_trim(strbuf_str(&p->name));
        if (!map_valid_name(nm)) return "Color palette name required (1..128)";
        if (map_palette_is_builtin_name(nm)) return "Palette name matches built-in";
        if (p->colors.len == 0 || p->colors.len > map_palette_max_colors)
            return "Palette must have 1..32 swatches";
        for (size_t j = 0; j < i; ++j) {
            if (str_eq_ci(nm, str_trim(strbuf_str(&pr->draft.palettes.user.v[j].name))))
                return "Duplicate color palette name";
        }
    }
    return nullptr;
}

static void panels_prefs_open_palettes(struct panels_prefs *pr)
{
    pr->pal.def.is_user = false;
    pr->pal.def.user_ix = 0;
    pr->pal.def.builtin_id = map_palette_preset_default_id;
    pr->pal.color_ix = 0;

    if (!strbuf_empty(&pr->draft.palettes.default_name)) {
        struct str dn = strbuf_str(&pr->draft.palettes.default_name);
        bool matched = false;
        for (size_t i = 0; i < pr->draft.palettes.user.len; ++i) {
            if (str_eq_ci(strbuf_str(&pr->draft.palettes.user.v[i].name), dn)) {
                pr->pal.def.is_user = true;
                pr->pal.def.user_ix = i;
                matched = true;
                break;
            }
        }
        if (!matched) {
            const struct map_palette_preset *b = map_palette_preset_find_any(dn);
            if (b) pr->pal.def.builtin_id = b->id;
        }
    }

    pr->pal.sel = pr->pal.def;
    panels_prefs_rebuild_pal_list(pr, false);
    panels_prefs_load_pal_fields(pr);
}

static void panels_prefs_event_palettes(struct panels_prefs *pr)
{
    if (ui_button_event(&pr->ui.pal.add)) {
        pr->save_err = nullptr;
        panels_prefs_add_pal_preset(pr, false);
        return;
    }
    if (ui_button_event(&pr->ui.pal.dup)) {
        pr->save_err = nullptr;
        panels_prefs_add_pal_preset(pr, true);
        return;
    }
    if (ui_button_event(&pr->ui.pal.del)) {
        pr->save_err = nullptr;
        panels_prefs_del_pal_preset(pr);
        return;
    }
    if (ui_button_event(&pr->ui.pal.def)) {
        pr->save_err = nullptr;
        panels_prefs_set_default_pal(pr);
        return;
    }

    if (ui_list_event(&pr->ui.pal.list)) {
        pr->save_err = nullptr;
        uint64_t id = ui_list_selected(&pr->ui.pal.list);
        if (id >= panels_prefs_builtin_base) {
            pr->pal.sel.is_user = false;
            pr->pal.sel.builtin_id =
                (enum map_palette_preset_id) (id - panels_prefs_builtin_base);
        }
        else if (id > 0 && (size_t) (id - 1U) < pr->draft.palettes.user.len) {
            pr->pal.sel.is_user = true;
            pr->pal.sel.user_ix = (size_t) (id - 1U);
        }
        pr->pal.color_ix = 0;
        panels_prefs_load_pal_fields(pr);
        return;
    }

    if (panels_palette_grid_event(&pr->ui.pal.grid)) {
        pr->pal.color_ix = pr->ui.pal.grid.selected;
        if (pr->pal.color_ix < pr->ui.pal.grid.len)
            ui_color_set(&pr->ui.pal.color, pr->ui.pal.grid.colors[pr->pal.color_ix]);
        panels_prefs_sync_pal_btns(pr);
    }

    struct map_palette *u = panels_prefs_selected_user_pal(pr);
    if (!u) return;

    enum ui_input_ev nev = ui_input_poll(&pr->ui.pal.name);
    if (nev & (ui_input_ev_changed | ui_input_ev_submitted | ui_input_ev_blurred)) {
        pr->save_err = nullptr;
        strbuf_set(&u->name, ui_input_str(&pr->ui.pal.name));
        if (panels_prefs_is_default_user_pal(pr, pr->pal.sel.user_ix))
            panels_prefs_sync_pal_default_name(pr);
        panels_prefs_rebuild_pal_list(pr, true);
    }

    if (ui_color_event(&pr->ui.pal.color) && pr->pal.color_ix < u->colors.len) {
        pr->save_err = nullptr;
        u->colors.v[pr->pal.color_ix] = ui_color_value(&pr->ui.pal.color);
    }

    if (ui_button_event(&pr->ui.pal.col.add) && u->colors.len < map_palette_max_colors) {
        pr->save_err = nullptr;
        struct rgba col = ui_color_value(&pr->ui.pal.color);
        arr_push(&u->colors, col);
        pr->pal.color_ix = u->colors.len - 1;
        panels_prefs_load_pal_fields(pr);
    }
    if (ui_button_event(&pr->ui.pal.col.del) && u->colors.len > 1 &&
        pr->pal.color_ix < u->colors.len)
    {
        pr->save_err = nullptr;
        arr_erase(&u->colors, pr->pal.color_ix);
        if (pr->pal.color_ix >= u->colors.len) pr->pal.color_ix = u->colors.len - 1;
        panels_prefs_load_pal_fields(pr);
    }
    if (ui_button_event(&pr->ui.pal.col.left) &&
        pr->pal.color_ix > 0 && pr->pal.color_ix < u->colors.len)
    {
        pr->save_err = nullptr;
        struct rgba tmp = u->colors.v[pr->pal.color_ix - 1];
        u->colors.v[pr->pal.color_ix - 1] = u->colors.v[pr->pal.color_ix];
        u->colors.v[pr->pal.color_ix] = tmp;
        pr->pal.color_ix--;
        panels_prefs_load_pal_fields(pr);
    }
    if (ui_button_event(&pr->ui.pal.col.right) && pr->pal.color_ix + 1 < u->colors.len) {
        pr->save_err = nullptr;
        struct rgba tmp = u->colors.v[pr->pal.color_ix + 1];
        u->colors.v[pr->pal.color_ix + 1] = u->colors.v[pr->pal.color_ix];
        u->colors.v[pr->pal.color_ix] = tmp;
        pr->pal.color_ix++;
        panels_prefs_load_pal_fields(pr);
    }
}

static void panels_prefs_build_palettes_tab(struct panels_prefs *pr)
{
    auto ui = &pr->ui.pal;
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node.pal)
    {
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&ui->add);
            ui_item(&ui->dup);
            ui_item(&ui->del);
            ui_spacer();
            ui_item(&ui->def);
        }
        ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&ui->list, .w = ui_px(panels_prefs_list_w), .h = ui_grow(1));
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md, .id_prefix = "pal_") {
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Palette Name", &ui->name);
                }
                ui_rule();
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_header("Swatches");
                    ui_spacer();
                    ui_item(&ui->count);
                }
                ui_item(&ui->grid);
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Selected Color", &ui->color);
                }
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&ui->col.add);
                    ui_item(&ui->col.del);
                    ui_spacer();
                    ui_item(&ui->col.left, .w = ui_px(ui_ctrl_h));
                    ui_item(&ui->col.right, .w = ui_px(ui_ctrl_h));
                }
                ui_text("Built-in palettes are read-only. Click Duplicate to customize.",
                        .variant = ui_label_muted);
                ui_spacer();
            }
        }
    }
}
