/* palettes.c
   Rémi Attab (remi.attab@gmail.com), 26 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// color palette spec & field loading
// -----------------------------------------------------------------------------

static const struct panels_prefs_tab_spec panels_prefs_pal_spec;

static size_t panels_prefs_pal_user_len(const struct panels_prefs *pr)
{
    return pr->draft.palettes.user.len;
}

static void *panels_prefs_pal_user_at(struct panels_prefs *pr, size_t ix)
{
    return &pr->draft.palettes.user.v[ix];
}

static void panels_prefs_pal_user_erase(struct panels_prefs *pr, size_t ix)
{
    map_palette_free(&pr->draft.palettes.user.v[ix]);
    arr_erase(&pr->draft.palettes.user, ix);
}

static bool panels_prefs_pal_user_valid(const void *p)
{
    const struct map_palette *pal = p;
    return pal->colors.len > 0 && pal->colors.len <= map_palette_max_colors;
}

static struct panels_prefs_builtin panels_prefs_pal_builtin_at(size_t ix)
{
    const struct map_palette_preset *b = map_palette_preset_at(ix);
    return b ? (struct panels_prefs_builtin) { .id = b->id, .label = b->label }
             : (struct panels_prefs_builtin) {0};
}

static struct str panels_prefs_pal_builtin_label(uint8_t id)
{
    const struct map_palette_preset *b = map_palette_preset_get(
            (enum map_palette_preset_id) id);
    return b ? b->label : str_nil();
}

static uint8_t panels_prefs_pal_builtin_find(struct str name)
{
    const struct map_palette_preset *b = map_palette_preset_find_any(name);
    return b ? (uint8_t) b->id : 0;
}

static void panels_prefs_pal_on_select(struct panels_prefs *pr)
{
    pr->pal.color_ix = 0;
}

static void panels_prefs_sync_pal_col_btns(struct panels_prefs *pr)
{
    const struct map_palette *u = panels_prefs_tab_selected_user(
            &panels_prefs_pal_spec, pr);
    size_t n_col = u ? u->colors.len : 0;
    size_t cix = pr->ui.pal.grid.selected;
    ui_widget_disabled(&pr->ui.pal.col.add, !u || n_col >= map_palette_max_colors);
    ui_widget_disabled(&pr->ui.pal.col.del, !u || n_col <= 1);
    ui_widget_disabled(&pr->ui.pal.col.left, !u || n_col <= 1 || cix == 0);
    ui_widget_disabled(&pr->ui.pal.col.right, !u || n_col <= 1 || cix + 1 >= n_col);
    ui_widget_disabled(&pr->ui.pal.color, !u || n_col == 0);
}

static void panels_prefs_load_pal_fields(struct panels_prefs *pr)
{
    const struct map_palette *u = panels_prefs_tab_selected_user(
            &panels_prefs_pal_spec, pr);
    if (u) {
        ui_input_set_str(&pr->ui.pal.name, strbuf_str(&u->name));
        ui_widget_enable(&pr->ui.pal.name);
        panels_palette_grid_set(&pr->ui.pal.grid, u->colors.v, u->colors.len, pr->pal.color_ix);
        pr->pal.color_ix = pr->ui.pal.grid.selected;
        if (u->colors.len > 0 && !ui_color_is_open(&pr->ui.pal.color))
            ui_color_set(&pr->ui.pal.color, u->colors.v[pr->pal.color_ix]);
    }
    else {
        pr->pal.tab.sel.is_user = false;
        if (pr->pal.tab.sel.builtin_id <= map_palette_preset_nil ||
            pr->pal.tab.sel.builtin_id >= map_palette_preset_len)
        {
            pr->pal.tab.sel.builtin_id = map_palette_preset_default_id;
        }
        const struct map_palette_preset *b = map_palette_preset_get(
                (enum map_palette_preset_id) pr->pal.tab.sel.builtin_id);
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
    panels_prefs_tab_sync_btns(&panels_prefs_pal_spec, pr);
}


// -----------------------------------------------------------------------------
// color palette actions, events & validation
// -----------------------------------------------------------------------------

static void panels_prefs_add_pal_preset(struct panels_prefs *pr, bool duplicate)
{
    if (pr->draft.palettes.user.len >= map_max_user_palettes) return;

    struct map_palette pal = {0};
    locus_cleanup(strbuf_free) struct strbuf name = {0};
    const struct map_palette *src_u = duplicate
        ? panels_prefs_tab_selected_user(&panels_prefs_pal_spec, pr) : nullptr;
    if (src_u) {
        pal = map_palette_clone(src_u);
        panels_prefs_tab_make_copy_name(
                &panels_prefs_pal_spec, pr, strbuf_str(&src_u->name), &name);
    }
    else if (duplicate) {
        const struct map_palette_preset *b = map_palette_preset_get(
                (enum map_palette_preset_id) pr->pal.tab.sel.builtin_id);
        if (!b) b = map_palette_preset_get(map_palette_preset_default_id);
        pal = map_palette_from_builtin(b->id);
        panels_prefs_tab_make_copy_name(&panels_prefs_pal_spec, pr, b->label, &name);
    }
    else {
        pal = map_palette_default();
        panels_prefs_make_unique_name(
                &panels_prefs_pal_spec, pr, str_lit("Custom Palette"), &name);
    }

    strbuf_set(&pal.name, strbuf_str(&name));
    pal.builtin = false;
    arr_push(&pr->draft.palettes.user, pal);
    panels_prefs_tab_finish_add(&panels_prefs_pal_spec, pr);
}

static_assert(offsetof(struct map_palette, name) == 0);
static const struct panels_prefs_tab_spec panels_prefs_pal_spec = {
    .off = {
        .state      = offsetof(struct panels_prefs, pal.tab),
        .ui         = offsetof(struct panels_prefs, ui.pal.tab),
        .def_name   = offsetof(struct panels_prefs, draft.palettes.default_name),
        .name_input = offsetof(struct panels_prefs, ui.pal.name),
    },
    .user = {
        .max   = map_max_user_palettes,
        .len   = panels_prefs_pal_user_len,
        .at    = panels_prefs_pal_user_at,
        .erase = panels_prefs_pal_user_erase,
        .valid = panels_prefs_pal_user_valid,
    },
    .builtin = {
        .len            = map_palette_preset_len,
        .fallback_id    = map_palette_preset_default_id,
        .pin_def_on_del = true,
        .count          = map_palette_preset_count,
        .at             = panels_prefs_pal_builtin_at,
        .label          = panels_prefs_pal_builtin_label,
        .find           = panels_prefs_pal_builtin_find,
        .is_name        = map_palette_is_builtin_name,
    },
    .err = {
        .req     = "Color palette name required (1..128)",
        .builtin = "Palette name matches built-in",
        .invalid = "Palette must have 1..32 swatches",
        .dup     = "Duplicate color palette name",
    },
    .fn = {
        .add         = panels_prefs_add_pal_preset,
        .on_select   = panels_prefs_pal_on_select,
        .load_fields = panels_prefs_load_pal_fields,
        .sync_btns   = panels_prefs_sync_pal_col_btns,
    },
};

static const char *panels_prefs_validate_palettes(struct panels_prefs *pr)
{
    return panels_prefs_tab_validate(&panels_prefs_pal_spec, pr);
}

static void panels_prefs_event_palettes(struct panels_prefs *pr)
{
    if (panels_prefs_tab_handle_events(&panels_prefs_pal_spec, pr)) return;

    bool changed = false;
    if (panels_palette_grid_event(&pr->ui.pal.grid)) {
        pr->pal.color_ix = pr->ui.pal.grid.selected;
        if (pr->pal.color_ix < pr->ui.pal.grid.len)
            ui_color_set(&pr->ui.pal.color, pr->ui.pal.grid.colors[pr->pal.color_ix]);
        panels_prefs_tab_sync_btns(&panels_prefs_pal_spec, pr);
    }

    struct map_palette *u = panels_prefs_tab_selected_user(
            &panels_prefs_pal_spec, pr);
    if (!u) return;

    enum ui_input_ev nev = ui_input_poll(&pr->ui.pal.name);
    if (nev & (ui_input_ev_changed | ui_input_ev_submitted | ui_input_ev_blurred)) {
        strbuf_set(&u->name, ui_input_str(&pr->ui.pal.name));
        if (panels_prefs_tab_is_default_user(
                &panels_prefs_pal_spec, pr, pr->pal.tab.sel.user_ix))
        {
            panels_prefs_tab_sync_default_name(&panels_prefs_pal_spec, pr);
        }
        panels_prefs_tab_rebuild_list(&panels_prefs_pal_spec, pr, true);
        changed = true;
    }

    if (ui_color_event(&pr->ui.pal.color) && pr->pal.color_ix < u->colors.len) {
        u->colors.v[pr->pal.color_ix] = ui_color_value(&pr->ui.pal.color);
        changed = true;
    }

    if (ui_button_event(&pr->ui.pal.col.add) && u->colors.len < map_palette_max_colors) {
        struct rgba col = ui_color_value(&pr->ui.pal.color);
        arr_push(&u->colors, col);
        pr->pal.color_ix = u->colors.len - 1;
        panels_prefs_load_pal_fields(pr);
        changed = true;
    }
    if (ui_button_event(&pr->ui.pal.col.del) && u->colors.len > 1 &&
        pr->pal.color_ix < u->colors.len)
    {
        arr_erase(&u->colors, pr->pal.color_ix);
        if (pr->pal.color_ix >= u->colors.len) pr->pal.color_ix = u->colors.len - 1;
        panels_prefs_load_pal_fields(pr);
        changed = true;
    }
    if (ui_button_event(&pr->ui.pal.col.left) &&
        pr->pal.color_ix > 0 && pr->pal.color_ix < u->colors.len)
    {
        struct rgba tmp = u->colors.v[pr->pal.color_ix - 1];
        u->colors.v[pr->pal.color_ix - 1] = u->colors.v[pr->pal.color_ix];
        u->colors.v[pr->pal.color_ix] = tmp;
        pr->pal.color_ix--;
        panels_prefs_load_pal_fields(pr);
        changed = true;
    }
    if (ui_button_event(&pr->ui.pal.col.right) && pr->pal.color_ix + 1 < u->colors.len) {
        struct rgba tmp = u->colors.v[pr->pal.color_ix + 1];
        u->colors.v[pr->pal.color_ix + 1] = u->colors.v[pr->pal.color_ix];
        u->colors.v[pr->pal.color_ix] = tmp;
        pr->pal.color_ix++;
        panels_prefs_load_pal_fields(pr);
        changed = true;
    }
    if (changed) pr->save_err = nullptr;
}

static void panels_prefs_build_palettes_tab(struct panels_prefs *pr)
{
    auto ui = &pr->ui.pal;
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node.pal)
    {
        panels_prefs_tab_build_toolbar(&ui->tab);
        ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&ui->tab.list, .w = ui_px(panels_st.prefs.list_w), .h = ui_grow(1));
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md, .id_prefix = "pal_") {
                ui_form(panels_st.prefs.lbl_w) {
                    ui_field("Palette Name", &ui->name);
                }
                ui_rule();
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_header("Swatches");
                    ui_spacer();
                    ui_item(&ui->count);
                }
                ui_item(&ui->grid);
                ui_form(panels_st.prefs.lbl_w) {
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
