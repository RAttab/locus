/* prefs.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit ux_prefs_w     = 540;
constexpr unit ux_prefs_h     = 470;
constexpr unit ux_prefs_min_w = 440;
constexpr unit ux_prefs_min_h = 380;
constexpr unit ux_prefs_lbl_w = 112;

enum ux_prefs_tab : uint64_t
{
    ux_prefs_tab_defaults = 1,
    ux_prefs_tab_layers   = 2,
};

static const struct ui_dropdown_item ux_prefs_slot_items[map_layer_slots + 1U] = {
    { .id = 1,  .text = "None" },
    { .id = 2,  .text = "1"    },
    { .id = 3,  .text = "2"    },
    { .id = 4,  .text = "3"    },
    { .id = 5,  .text = "4"    },
    { .id = 6,  .text = "5"    },
    { .id = 7,  .text = "6"    },
    { .id = 8,  .text = "7"    },
    { .id = 9,  .text = "8"    },
    { .id = 10, .text = "9"    },
    { .id = 11, .text = "0"    },
};

struct ux_prefs
{
    struct ux_editor *ed;
    struct ui_modal modal;
    map_layer_def_arr draft_layers;
    size_t sel_ix;
    bool valid;

    ui_node node_defaults;
    ui_node node_layers;

    struct
    {
        struct ui_tabs tabs;
        struct ui_label lbl_kind, lbl_unit, lbl_scale, lbl_cell_in, lbl_ppi;
        struct ui_dropdown kind, unit;
        struct ui_input cell_scale, cell_in, ppi;

        struct ui_button add, del, up, down, reset;
        struct ui_list layers;
        struct ui_label lbl_lname, lbl_lh, lbl_lslot;
        struct ui_input layer_name, layer_h;
        struct ui_checkbox layer_inf, layer_print;
        struct ui_dropdown layer_slot;

        struct ui_sep sep;
        struct ui_label error;
        struct ui_button cancel, apply;
    } ui;
};

static void ux_prefs_modal_event(struct ui_modal *);

static const struct ui_modal_ops ux_prefs_modal_ops = {
    .event = ux_prefs_modal_event,
};


// -----------------------------------------------------------------------------
// draft sync & validation
// -----------------------------------------------------------------------------

static bool ux_prefs_owns_menu(const struct ux_prefs *pr)
{
    return ui_menu_is_open(&pr->ui.kind)
        || ui_menu_is_open(&pr->ui.unit)
        || ui_menu_is_open(&pr->ui.layer_slot);
}

static void ux_prefs_sync_layer_btns(struct ux_prefs *pr)
{
    size_t n = pr->draft_layers.len;
    ui_widget_disabled(&pr->ui.add, n >= map_max_layers);
    ui_widget_disabled(&pr->ui.del, n <= 1U);
    ui_widget_disabled(&pr->ui.up, pr->sel_ix + 1U >= n);
    ui_widget_disabled(&pr->ui.down, pr->sel_ix == 0);
}

static void ux_prefs_rebuild_list(struct ux_prefs *pr)
{
    unit prev_off = pr->ui.layers.scroll.y.off;
    ui_list_clear(&pr->ui.layers);

    for (size_t vis = 0; vis < pr->draft_layers.len; ++vis) {
        size_t ix = pr->draft_layers.len - 1U - vis;
        const struct map_layer_def *d = &pr->draft_layers.v[ix];
        struct strbuf *sb = ui_list_add(&pr->ui.layers, (uint64_t) (ix + 1U));

        if (d->slot > 0)
            strbuf_fmt(sb, "[%u] ", d->slot == 10 ? 0U : d->slot);
        else
            strbuf_append(sb, str_lit("[-] "));
        strbuf_append(sb, strbuf_str(&d->name));

        if (isinf(d->shadow_h))
            strbuf_append(sb, str_lit(" (\xe2\x88\x9e)"));
        else
            strbuf_fmt(sb, " (%.2g)", d->shadow_h);

        if (!d->printable) strbuf_append(sb, str_lit(" [no print]"));
    }

    if (pr->sel_ix >= pr->draft_layers.len)
        pr->sel_ix = pr->draft_layers.len ? (pr->draft_layers.len - 1U) : 0;
    if (pr->draft_layers.len)
        (void) ui_list_select(&pr->ui.layers, (uint64_t) (pr->sel_ix + 1U));
    ui_scroll_to(&pr->ui.layers.scroll, 0, prev_off);
    ux_prefs_sync_layer_btns(pr);
}

static void ux_prefs_load_layer_fields(struct ux_prefs *pr)
{
    if (pr->sel_ix >= pr->draft_layers.len) return;
    const struct map_layer_def *d = &pr->draft_layers.v[pr->sel_ix];

    ui_input_set_end_str(&pr->ui.layer_name, strbuf_str(&d->name));
    bool inf = isinf(d->shadow_h);
    ui_checkbox_set_checked(&pr->ui.layer_inf, inf);
    ui_widget_disabled(&pr->ui.layer_h, inf);

    if (inf) {
        ui_input_set_end(&pr->ui.layer_h, "");
    }
    else {
        char buf[32] = {0};
        snprintf(buf, sizeof(buf), "%.4g", d->shadow_h);
        ui_input_set_end(&pr->ui.layer_h, buf);
    }

    (void) ui_dropdown_select(&pr->ui.layer_slot, (uint64_t) d->slot + 1U);
    ui_checkbox_set_checked(&pr->ui.layer_print, d->printable);
    ux_prefs_sync_layer_btns(pr);
}

static bool ux_prefs_read_defaults(struct ux_prefs *pr, struct map_defaults_cfg *out)
{
    double scale = 0.0, cell_in = 0.0;
    uint64_t ppi = 0;
    if (!ui_input_get_f64(&pr->ui.cell_scale, &scale) || !f64_is_pos(scale) ||
        !ui_input_get_f64(&pr->ui.cell_in, &cell_in) || !f64_is_pos(cell_in) ||
        !ui_input_get_u64(&pr->ui.ppi, &ppi) ||
        ppi < map_grid_min_ppi || ppi > map_grid_max_ppi)
    {
        return false;
    }

    uint64_t kind_id = ui_dropdown_selected(&pr->ui.kind);
    uint64_t unit_id = ui_dropdown_selected(&pr->ui.unit);
    *out = (struct map_defaults_cfg) {
        .kind = (kind_id > 0 && kind_id <= map_grid_kind_len)
            ? (enum map_grid_kind) (kind_id - 1U) : map_grid_square,
        .unit = (unit_id > 0 && unit_id <= map_unit_len)
            ? (enum map_unit) (unit_id - 1U) : map_unit_ft,
        .cell_scale = scale,
        .cell_in = cell_in,
        .ppi = (uint32_t) ppi,
    };
    return true;
}

static void ux_prefs_validate(struct ux_prefs *pr)
{
    const char *err = nullptr;
    struct map_defaults_cfg defs = {0};
    if (!ux_prefs_read_defaults(pr, &defs))
        err = "Invalid map defaults (PPI 16..1200, scale/size > 0)";

    if (!err && !pr->draft_layers.len)
        err = "At least one default layer is required";

    for (size_t i = 0; !err && i < pr->draft_layers.len; ++i) {
        const struct map_layer_def *d = &pr->draft_layers.v[i];
        struct str nm = str_trim(strbuf_str(&d->name));
        if (!nm.len || nm.len > map_name_max || str_has_char(nm, '\0'))
            err = "Layer name required (1..64)";
        else if (isnan(d->shadow_h) || d->shadow_h < 0.0)
            err = "Layer height must be >= 0 or infinite";
    }

    if (!err && pr->sel_ix < pr->draft_layers.len && !ui_checkbox_checked(&pr->ui.layer_inf)) {
        double lh = 0.0;
        if (!ui_input_get_f64(&pr->ui.layer_h, &lh) || !isfinite(lh) || lh < 0.0)
            err = "Layer height must be >= 0";
    }

    pr->valid = (err == nullptr);
    strbuf_set_cstr(ui_set(&pr->ui.error), err ? err : "");
    ui_widget_disabled(&pr->ui.apply, !pr->valid);
}

static void ux_prefs_sync_tabs(struct ux_prefs *pr)
{
    uint64_t tab = ui_tabs_selected(&pr->ui.tabs);
    struct ui_layout_tree *tree = ui_modal_layout(&pr->modal);
    ui_node_visible(tree, pr->node_defaults, tab == ux_prefs_tab_defaults);
    ui_node_visible(tree, pr->node_layers, tab == ux_prefs_tab_layers);
}


// -----------------------------------------------------------------------------
// layer list actions & events
// -----------------------------------------------------------------------------

static void ux_prefs_add_layer(struct ux_prefs *pr)
{
    if (pr->draft_layers.len >= map_max_layers) return;
    size_t ins = pr->draft_layers.len ? (pr->sel_ix + 1U) : 0;

    struct map_layer_def added = {
        .name = strbuf_from(str_lit("New Layer")),
        .shadow_h = 0.0,
        .slot = 0,
        .visible = true,
        .locked = false,
        .printable = true,
    };
    arr_insert(&pr->draft_layers, ins, added);
    pr->sel_ix = ins;
    ux_prefs_rebuild_list(pr);
    ui_list_sync_scroll(&pr->ui.layers);
    ux_prefs_load_layer_fields(pr);
}

static void ux_prefs_del_layer(struct ux_prefs *pr)
{
    if (pr->draft_layers.len <= 1U || pr->sel_ix >= pr->draft_layers.len) return;
    map_layer_def_free(&pr->draft_layers.v[pr->sel_ix]);
    arr_erase(&pr->draft_layers, pr->sel_ix);
    if (pr->sel_ix >= pr->draft_layers.len) pr->sel_ix = pr->draft_layers.len - 1U;
    ux_prefs_rebuild_list(pr);
    ux_prefs_load_layer_fields(pr);
}

static void ux_prefs_move_layer(struct ux_prefs *pr, int dir)
{
    size_t n = pr->draft_layers.len;
    if (dir > 0 && pr->sel_ix + 1U < n) {
        struct map_layer_def tmp = pr->draft_layers.v[pr->sel_ix];
        pr->draft_layers.v[pr->sel_ix] = pr->draft_layers.v[pr->sel_ix + 1U];
        pr->draft_layers.v[pr->sel_ix + 1U] = tmp;
        pr->sel_ix++;
    }
    else if (dir < 0 && pr->sel_ix > 0) {
        struct map_layer_def tmp = pr->draft_layers.v[pr->sel_ix];
        pr->draft_layers.v[pr->sel_ix] = pr->draft_layers.v[pr->sel_ix - 1U];
        pr->draft_layers.v[pr->sel_ix - 1U] = tmp;
        pr->sel_ix--;
    }
    ux_prefs_rebuild_list(pr);
    ui_list_sync_scroll(&pr->ui.layers);
    ux_prefs_load_layer_fields(pr);
}

static void ux_prefs_event_layer_fields(struct ux_prefs *pr)
{
    if (pr->sel_ix >= pr->draft_layers.len) return;
    struct map_layer_def *d = &pr->draft_layers.v[pr->sel_ix];
    bool list_dirty = false;

    (void) ui_input_event(&pr->ui.layer_name);
    const char *nc = nullptr;
    size_t nl = ui_input_get_str(&pr->ui.layer_name, &nc);
    struct str nstr = str_trim(make_str(nc, nl));
    if (!str_eq(strbuf_str(&d->name), nstr)) {
        strbuf_set(&d->name, str_utf8_trunc(nstr, map_name_max));
        list_dirty = true;
    }

    if (ui_checkbox_event(&pr->ui.layer_inf)) {
        bool inf = ui_checkbox_checked(&pr->ui.layer_inf);
        ui_widget_disabled(&pr->ui.layer_h, inf);
        if (inf) {
            d->shadow_h = INFINITY;
        }
        else {
            double v = 0.0;
            d->shadow_h = (ui_input_get_f64(&pr->ui.layer_h, &v) && isfinite(v) && v >= 0.0)
                ? (v == 0.0 ? 0.0 : v) : 1.0;
            if (!ui_input_get_f64(&pr->ui.layer_h, &v))
                ui_input_set_end(&pr->ui.layer_h, "1");
        }
        list_dirty = true;
    }

    if (!ui_checkbox_checked(&pr->ui.layer_inf)) {
        (void) ui_input_event(&pr->ui.layer_h);
        double v = 0.0;
        if (ui_input_get_f64(&pr->ui.layer_h, &v) && isfinite(v) && v >= 0.0) {
            double norm = (v == 0.0) ? 0.0 : v;
            if (d->shadow_h != norm) {
                d->shadow_h = norm;
                list_dirty = true;
            }
        }
    }

    if (ui_dropdown_event(&pr->ui.layer_slot)) {
        uint64_t sid = ui_dropdown_selected(&pr->ui.layer_slot);
        uint8_t slot = (sid > 0 && sid <= map_layer_slots + 1U) ? (uint8_t) (sid - 1U) : 0;
        if (slot > 0) {
            for (size_t i = 0; i < pr->draft_layers.len; ++i)
                if (i != pr->sel_ix && pr->draft_layers.v[i].slot == slot)
                    pr->draft_layers.v[i].slot = 0;
        }
        d->slot = slot;
        list_dirty = true;
    }

    if (ui_checkbox_event(&pr->ui.layer_print)) {
        d->printable = ui_checkbox_checked(&pr->ui.layer_print);
        list_dirty = true;
    }

    if (list_dirty) ux_prefs_rebuild_list(pr);
}

static void ux_prefs_apply(struct ux_prefs *pr)
{
    ux_prefs_validate(pr);
    if (!pr->valid) return;

    struct map_defaults_cfg defs = {0};
    if (!ux_prefs_read_defaults(pr, &defs)) return;

    pr->ed->defaults = defs;
    map_layer_def_arr_copy(&pr->ed->default_layers, &pr->draft_layers);
    if (pr->ed->map)
        map_layer_def_arr_copy(&pr->ed->map->default_layers, &pr->ed->default_layers);

    (void) ux_editor_save_cfg(pr->ed);
    ui_modal_close(&pr->modal);
    ux_editor_bump_view(pr->ed);
}

static void ux_prefs_modal_event(struct ui_modal *m)
{
    struct ux_editor *ed = ux_editor();
    struct ux_prefs *pr = ed ? ed->prefs : nullptr;
    assert(pr && &pr->modal == m);

    if (ui_button_event(&pr->ui.cancel)) { ui_modal_close(&pr->modal); return; }
    if (ui_button_event(&pr->ui.apply)) { ux_prefs_apply(pr); return; }

    if (ui_tabs_event(&pr->ui.tabs) == ui_tabs_ev_select)
        ux_prefs_sync_tabs(pr);

    if (ui_tabs_selected(&pr->ui.tabs) == ux_prefs_tab_defaults) {
        (void) ui_dropdown_event(&pr->ui.kind);
        (void) ui_dropdown_event(&pr->ui.unit);
        (void) ui_input_event(&pr->ui.cell_scale);
        (void) ui_input_event(&pr->ui.cell_in);
        (void) ui_input_event(&pr->ui.ppi);
    }
    else {
        if (ui_button_event(&pr->ui.add)) ux_prefs_add_layer(pr);
        if (ui_button_event(&pr->ui.del)) ux_prefs_del_layer(pr);
        if (ui_button_event(&pr->ui.up)) ux_prefs_move_layer(pr, 1);
        if (ui_button_event(&pr->ui.down)) ux_prefs_move_layer(pr, -1);
        if (ui_button_event(&pr->ui.reset)) {
            map_layer_cfg_default(&pr->draft_layers);
            pr->sel_ix = pr->draft_layers.len ? (pr->draft_layers.len - 1U) : 0;
            ux_prefs_rebuild_list(pr);
            ux_prefs_load_layer_fields(pr);
        }

        uint64_t sel = ui_list_event(&pr->ui.layers);
        if (sel > 0 && sel <= pr->draft_layers.len) {
            pr->sel_ix = (size_t) (sel - 1U);
            ux_prefs_load_layer_fields(pr);
        }
        ux_prefs_event_layer_fields(pr);
    }

    ux_prefs_validate(pr);
}


// -----------------------------------------------------------------------------
// layout & lifecycle
// -----------------------------------------------------------------------------

static void ux_prefs_build_layout(struct ux_prefs *pr)
{
    ui_layout_build(ui_modal_panel(&pr->modal)) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&pr->ui.tabs, .w = ui_grow(1));

            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md,
                   .handle = &pr->node_defaults) {
                ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
                        .align = ui_align_center,
                        .cols = { ui_px(ux_prefs_lbl_w), ui_grow(1) }) {
                    ui_item(&pr->ui.lbl_kind);    ui_item(&pr->ui.kind,       .w = ui_grow(1));
                    ui_item(&pr->ui.lbl_unit);    ui_item(&pr->ui.unit,       .w = ui_grow(1));
                    ui_item(&pr->ui.lbl_scale);   ui_item(&pr->ui.cell_scale, .w = ui_grow(1));
                    ui_item(&pr->ui.lbl_cell_in); ui_item(&pr->ui.cell_in,    .w = ui_grow(1));
                    ui_item(&pr->ui.lbl_ppi);     ui_item(&pr->ui.ppi,        .w = ui_grow(1));
                }
                ui_spacer();
            }

            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
                   .hidden = true, .handle = &pr->node_layers) {
                ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                    ui_item(&pr->ui.add);
                    ui_item(&pr->ui.del);
                    ui_item(&pr->ui.up);
                    ui_item(&pr->ui.down);
                    ui_spacer();
                    ui_item(&pr->ui.reset);
                }
                ui_item(&pr->ui.layers, .w = ui_grow(1), .h = ui_grow(1));
                ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
                        .align = ui_align_center,
                        .cols = { ui_px(ux_prefs_lbl_w), ui_grow(1) }) {
                    ui_item(&pr->ui.lbl_lname);
                    ui_item(&pr->ui.layer_name, .w = ui_grow(1));
                    ui_item(&pr->ui.lbl_lh);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                        ui_item(&pr->ui.layer_h, .w = ui_grow(1));
                        ui_item(&pr->ui.layer_inf);
                    }
                    ui_item(&pr->ui.lbl_lslot);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                        ui_item(&pr->ui.layer_slot, .w = ui_px(96));
                        ui_item(&pr->ui.layer_print);
                    }
                }
            }

            ui_item(&pr->ui.sep, .w = ui_grow(1));
            ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&pr->ui.error);
                ui_spacer();
                ui_item(&pr->ui.cancel);
                ui_item(&pr->ui.apply);
            }
        }
    }
}

static struct ux_prefs *ux_prefs_alloc(struct ux_editor *ed)
{
    struct ux_prefs *pr = mem_alloc_t(pr);
    *pr = (struct ux_prefs) {
        .ed = ed,
        .modal = ui_modal(
                .title = "Preferences & Default Layers", .id = "prefs",
                .size = make_dim(ux_prefs_w, ux_prefs_h),
                .min_size = make_dim(ux_prefs_min_w, ux_prefs_min_h),
                .closable = true, .resizable = true, .ops = &ux_prefs_modal_ops),
        .ui = {
            .tabs        = ui_tabs(.id = "prefs_tabs"),
            .lbl_kind    = ui_label(.text = "Default Grid",   .variant = ui_label_small),
            .lbl_unit    = ui_label(.text = "Default Unit",   .variant = ui_label_small),
            .lbl_scale   = ui_label(.text = "Cell Scale",     .variant = ui_label_small),
            .lbl_cell_in = ui_label(.text = "Cell Size (in)", .variant = ui_label_small),
            .lbl_ppi     = ui_label(.text = "Default PPI",    .variant = ui_label_small),
            .kind        = ui_dropdown(.items = ux_editor_kind_items, .len = array_len(ux_editor_kind_items), .id = "prefs_kind"),
            .unit        = ui_dropdown(.items = ux_editor_unit_items, .len = array_len(ux_editor_unit_items), .id = "prefs_unit"),
            .cell_scale  = ui_input(.mono = true, .max_len = 16, .id = "prefs_cell_scale"),
            .cell_in     = ui_input(.mono = true, .max_len = 16, .id = "prefs_cell_in"),
            .ppi         = ui_input(.mono = true, .max_len = 8,  .id = "prefs_ppi"),
            .add         = ui_button(.text = "Add", .icon = icon_plus, .id = "prefs_layer_add", .tooltip = "Add default layer"),
            .del         = ui_button(.text = "Remove", .icon = icon_trash, .id = "prefs_layer_del", .tooltip = "Remove selected layer"),
            .up          = ui_button(.icon = icon_chevron_up, .id = "prefs_layer_up", .tooltip = "Move layer up"),
            .down        = ui_button(.icon = icon_chevron_down, .id = "prefs_layer_down", .tooltip = "Move layer down"),
            .reset       = ui_button(.text = "Reset Defaults", .icon = icon_refresh, .id = "prefs_layer_reset", .tooltip = "Reset to built-in default layers"),
            .layers      = ui_list(.id = "prefs_layers_list"),
            .lbl_lname   = ui_label(.text = "Layer Name",    .variant = ui_label_small),
            .lbl_lh      = ui_label(.text = "Shadow Height", .variant = ui_label_small),
            .lbl_lslot   = ui_label(.text = "Shortcut Slot", .variant = ui_label_small),
            .layer_name  = ui_input(.max_len = map_name_max, .id = "prefs_layer_name"),
            .layer_h     = ui_input(.mono = true, .max_len = 16, .id = "prefs_layer_height"),
            .layer_inf   = ui_checkbox(.text = "\xe2\x88\x9e (Infinite)", .id = "prefs_layer_inf"),
            .layer_slot  = ui_dropdown(.items = ux_prefs_slot_items, .len = array_len(ux_prefs_slot_items), .id = "prefs_layer_slot"),
            .layer_print = ui_checkbox(.text = "Printable", .id = "prefs_layer_printable"),
            .sep         = ui_sep(),
            .error       = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_error, .id = "prefs_error"),
            .cancel      = ui_button(.text = "Cancel", .id = "prefs_cancel"),
            .apply       = ui_button(.text = "Apply", .variant = ui_btn_primary, .id = "prefs_apply"),
        },
    };

    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, ux_prefs_tab_defaults), "Map Defaults");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, ux_prefs_tab_layers), "Default Layers");
    ui_tabs_select(&pr->ui.tabs, ux_prefs_tab_defaults);

    ux_prefs_build_layout(pr);
    return pr;
}


// -----------------------------------------------------------------------------
// editor hooks
// -----------------------------------------------------------------------------

static void ux_prefs_free(struct ux_editor *ed)
{
    if (!ed || !ed->prefs) return;
    ui_modal_free(&ed->prefs->modal);
    map_layer_def_arr_free(&ed->prefs->draft_layers);
    mem_free(ed->prefs);
    ed->prefs = nullptr;
}

static void ux_prefs_close(struct ux_editor *ed)
{
    if (ed && ed->prefs) ui_modal_close(&ed->prefs->modal);
}

static void ux_prefs_open(struct ux_editor *ed)
{
    if (!ed->prefs) ed->prefs = ux_prefs_alloc(ed);
    struct ux_prefs *pr = ed->prefs;
    if (ui_modal_is_open(&pr->modal)) return;

    ui_menu_close_popup();
    ui_color_close_popup();

    const struct map_defaults_cfg *d = &ed->defaults;
    (void) ui_dropdown_select(&pr->ui.kind, (uint64_t) d->kind + 1U);
    (void) ui_dropdown_select(&pr->ui.unit, (uint64_t) d->unit + 1U);
    char buf[32] = {0};
    snprintf(buf, sizeof(buf), "%.4g", d->cell_scale);
    ui_input_set_end(&pr->ui.cell_scale, buf);
    snprintf(buf, sizeof(buf), "%.4g", d->cell_in);
    ui_input_set_end(&pr->ui.cell_in, buf);
    snprintf(buf, sizeof(buf), "%u", d->ppi);
    ui_input_set_end(&pr->ui.ppi, buf);

    map_layer_def_arr_copy(&pr->draft_layers, &ed->default_layers);
    pr->sel_ix = pr->draft_layers.len ? (pr->draft_layers.len - 1U) : 0;
    ux_prefs_rebuild_list(pr);
    ux_prefs_load_layer_fields(pr);

    ui_tabs_select(&pr->ui.tabs, ux_prefs_tab_defaults);
    ux_prefs_sync_tabs(pr);
    ux_prefs_validate(pr);
    (void) ui_modal_open(&pr->modal);
}

static struct rect ux_prefs_elem(const struct ux_editor *ed, struct str elem)
{
    const struct ux_prefs *pr = ed ? ed->prefs : nullptr;
    if (!pr || !ui_modal_is_open(&pr->modal)) return rect_nil();
    if (str_eq(elem, str_lit("menu")) && ux_prefs_owns_menu(pr))
        return ui_menu_rect(0);
    if (str_eq(elem, str_lit("prefs_tab_defaults")))
        return ui_tabs_tab_rect(&pr->ui.tabs, ux_prefs_tab_defaults);
    if (str_eq(elem, str_lit("prefs_tab_layers")))
        return ui_tabs_tab_rect(&pr->ui.tabs, ux_prefs_tab_layers);
    return ui_modal_elem(&pr->modal, elem);
}

static void ux_prefs_elem_list(const struct ux_editor *ed, ui_id_arr *out)
{
    const struct ux_prefs *pr = ed ? ed->prefs : nullptr;
    if (!pr || !ui_modal_is_open(&pr->modal)) return;
    ui_modal_list_ids(&pr->modal, out);

    static const char *const extras[] = {
        "menu", "prefs_tab_defaults", "prefs_tab_layers",
    };
    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = ux_prefs_elem(ed, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
}
