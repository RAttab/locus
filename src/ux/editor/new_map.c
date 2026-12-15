/* new_map.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & shared tables
// -----------------------------------------------------------------------------

constexpr unit ux_new_map_w     = 440;
constexpr unit ux_new_map_h     = 360;
constexpr unit ux_new_map_min_w = 360;
constexpr unit ux_new_map_min_h = 310;
constexpr unit ux_new_map_lbl_w = 112;
constexpr uint64_t ux_new_map_preset_custom = map_preset_len;

static const struct ui_dropdown_item ux_editor_kind_items[map_grid_kind_len] = {
    [map_grid_square]     = { .id = map_grid_square + 1U,     .text = "Square"       },
    [map_grid_hex_pointy] = { .id = map_grid_hex_pointy + 1U, .text = "Hex (Pointy)" },
    [map_grid_hex_flat]   = { .id = map_grid_hex_flat + 1U,   .text = "Hex (Flat)"   },
};

static const struct ui_dropdown_item ux_editor_unit_items[map_unit_len] = {
    [map_unit_ft]    = { .id = map_unit_ft + 1U,    .text = "ft"    },
    [map_unit_m]     = { .id = map_unit_m + 1U,     .text = "m"     },
    [map_unit_mi]    = { .id = map_unit_mi + 1U,    .text = "mi"    },
    [map_unit_km]    = { .id = map_unit_km + 1U,    .text = "km"    },
    [map_unit_cells] = { .id = map_unit_cells + 1U, .text = "cells" },
};

struct ux_new_map
{
    struct ux_editor *ed;
    struct ui_modal modal;
    bool valid;

    struct
    {
        struct ui_label lbl_name, lbl_preset, lbl_kind, lbl_dim, lbl_x;
        struct ui_label lbl_ppi, lbl_scale, lbl_cell_in;
        struct ui_input name, w, h, ppi, cell_scale, cell_in;
        struct ui_dropdown preset, kind, unit;
        struct ui_sep sep;
        struct ui_label summary;
        struct ui_button cancel, create;
    } ui;
};

static void ux_new_map_modal_event(struct ui_modal *);

static const struct ui_modal_ops ux_new_map_modal_ops = {
    .event = ux_new_map_modal_event,
};


// -----------------------------------------------------------------------------
// validation & sync
// -----------------------------------------------------------------------------

static bool ux_new_map_owns_menu(const struct ux_new_map *nm)
{
    return ui_menu_is_open(&nm->ui.preset)
        || ui_menu_is_open(&nm->ui.kind)
        || ui_menu_is_open(&nm->ui.unit);
}

static void ux_new_map_set_err(struct ux_new_map *nm, const char *msg)
{
    nm->valid = false;
    nm->ui.summary.s = &ui_st.label.error;
    strbuf_set_cstr(ui_set(&nm->ui.summary), msg);
    ui_widget_disable(&nm->ui.create);
}

static bool ux_new_map_parse_grid(struct ux_new_map *nm, struct map_grid *out)
{
    uint64_t w = 0, h = 0, ppi = 0;
    double scale = 0.0, cell_in = 0.0;

    if (!ui_input_get_u64(&nm->ui.w, &w) || w < 1 || w > map_grid_max_dim ||
        !ui_input_get_u64(&nm->ui.h, &h) || h < 1 || h > map_grid_max_dim)
    {
        ux_new_map_set_err(nm, "Size must be 1..4096 cells");
        return false;
    }
    if (!ui_input_get_u64(&nm->ui.ppi, &ppi) ||
        ppi < map_grid_min_ppi || ppi > map_grid_max_ppi)
    {
        ux_new_map_set_err(nm, "PPI must be 16..1200");
        return false;
    }
    if (!ui_input_get_f64(&nm->ui.cell_scale, &scale) || !f64_is_pos(scale) ||
        !ui_input_get_f64(&nm->ui.cell_in, &cell_in) || !f64_is_pos(cell_in))
    {
        ux_new_map_set_err(nm, "Scale & cell size must be > 0");
        return false;
    }

    struct map_grid g = map_grid_default();
    uint64_t kind_id = ui_dropdown_selected(&nm->ui.kind);
    uint64_t unit_id = ui_dropdown_selected(&nm->ui.unit);
    g.kind = (kind_id > 0 && kind_id <= map_grid_kind_len)
        ? (enum map_grid_kind) (kind_id - 1U) : map_grid_square;
    g.unit = (unit_id > 0 && unit_id <= map_unit_len)
        ? (enum map_unit) (unit_id - 1U) : map_unit_ft;
    g.w = (uint32_t) w;
    g.h = (uint32_t) h;
    g.ppi = (uint32_t) ppi;
    g.cell_scale = scale;
    g.cell_in = cell_in;

    uint32_t px_w = 0, px_h = 0;
    if (!map_grid_valid(&g) || !map_grid_pixel_dim(&g, &px_w, &px_h)) {
        ux_new_map_set_err(nm, "Pixel size exceeds 32768");
        return false;
    }

    *out = g;
    return true;
}

static void ux_new_map_validate(struct ux_new_map *nm, struct map_grid *grid_out)
{
    const char *name_c = nullptr;
    size_t name_len = ui_input_get_str(&nm->ui.name, &name_c);
    struct str name = str_trim(make_str(name_c, name_len));
    if (!name.len || name.len > map_name_max || str_has_char(name, '\0')) {
        ux_new_map_set_err(nm, "Map name required (1..64)");
        return;
    }

    struct map_grid g = {0};
    if (!ux_new_map_parse_grid(nm, &g)) return;

    uint32_t px_w = 0, px_h = 0;
    (void) map_grid_pixel_dim(&g, &px_w, &px_h);
    nm->valid = true;
    nm->ui.summary.s = &ui_st.label.mono_sm;
    strbuf_setf(ui_set(&nm->ui.summary), "%u \xc3\x97 %u px", px_w, px_h);
    ui_widget_enable(&nm->ui.create);
    if (grid_out) *grid_out = g;
}

static void ux_new_map_apply_preset(struct ux_new_map *nm, uint64_t id)
{
    if (id == ux_new_map_preset_custom) return;
    const struct map_preset *p = map_preset_get((enum map_preset_id) id);
    if (!p) return;

    char buf[32] = {0};
    snprintf(buf, sizeof(buf), "%u", p->w);
    ui_input_set_end(&nm->ui.w, buf);
    snprintf(buf, sizeof(buf), "%u", p->h);
    ui_input_set_end(&nm->ui.h, buf);
    snprintf(buf, sizeof(buf), "%u", p->ppi);
    ui_input_set_end(&nm->ui.ppi, buf);
}

static void ux_new_map_sync_preset_from_fields(struct ux_new_map *nm)
{
    uint64_t sel = ui_dropdown_selected(&nm->ui.preset);
    if (sel == ux_new_map_preset_custom) return;

    const struct map_preset *p = map_preset_get((enum map_preset_id) sel);
    uint64_t w = 0, h = 0, ppi = 0;
    if (!p || !ui_input_get_u64(&nm->ui.w, &w) || !ui_input_get_u64(&nm->ui.h, &h) ||
        !ui_input_get_u64(&nm->ui.ppi, &ppi) || w != p->w || h != p->h || ppi != p->ppi)
    {
        (void) ui_dropdown_select(&nm->ui.preset, ux_new_map_preset_custom);
    }
}

static void ux_new_map_commit(struct ux_new_map *nm)
{
    struct map_grid g = {0};
    ux_new_map_validate(nm, &g);
    if (!nm->valid) return;

    const char *name_c = nullptr;
    size_t name_len = ui_input_get_str(&nm->ui.name, &name_c);
    struct str name = str_trim(make_str(name_c, name_len));

    struct map *m = map_alloc((struct map_opts) {
        .name = name,
        .grid = g,
        .default_layers = nm->ed->default_layers.v,
        .default_layers_len = nm->ed->default_layers.len,
    });
    ui_modal_close(&nm->modal);
    ux_editor_reset_map(m);
}


// -----------------------------------------------------------------------------
// modal events & layout
// -----------------------------------------------------------------------------

static void ux_new_map_modal_event(struct ui_modal *m)
{
    struct ux_editor *ed = ux_editor();
    struct ux_new_map *nm = ed ? ed->new_map : nullptr;
    assert(nm && &nm->modal == m);

    if (ui_button_event(&nm->ui.cancel)) {
        ui_modal_close(&nm->modal);
        return;
    }
    if (ui_button_event(&nm->ui.create)) {
        ux_new_map_commit(nm);
        return;
    }

    if (ui_dropdown_event(&nm->ui.preset))
        ux_new_map_apply_preset(nm, ui_dropdown_selected(&nm->ui.preset));
    (void) ui_dropdown_event(&nm->ui.kind);
    (void) ui_dropdown_event(&nm->ui.unit);

    bool sub = false;
    sub |= ui_input_event(&nm->ui.name);
    if (ui_input_event(&nm->ui.w)) sub = true;
    if (ui_input_event(&nm->ui.h)) sub = true;
    if (ui_input_event(&nm->ui.ppi)) sub = true;
    sub |= ui_input_event(&nm->ui.cell_scale);
    sub |= ui_input_event(&nm->ui.cell_in);

    ux_new_map_sync_preset_from_fields(nm);
    ux_new_map_validate(nm, nullptr);

    if (sub && nm->valid)
        ux_new_map_commit(nm);
}

static void ux_new_map_build_layout(struct ux_new_map *nm)
{
    ui_layout_build(ui_modal_panel(&nm->modal)) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
                    .align = ui_align_center,
                    .cols = { ui_px(ux_new_map_lbl_w), ui_grow(1) }) {
                ui_item(&nm->ui.lbl_name);
                ui_item(&nm->ui.name, .w = ui_grow(1));
                ui_item(&nm->ui.lbl_preset);
                ui_item(&nm->ui.preset, .w = ui_grow(1));
                ui_item(&nm->ui.lbl_kind);
                ui_item(&nm->ui.kind, .w = ui_grow(1));
                ui_item(&nm->ui.lbl_dim);
                ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                    ui_item(&nm->ui.w, .w = ui_grow(1));
                    ui_item(&nm->ui.lbl_x);
                    ui_item(&nm->ui.h, .w = ui_grow(1));
                }
                ui_item(&nm->ui.lbl_ppi);
                ui_item(&nm->ui.ppi, .w = ui_grow(1));
                ui_item(&nm->ui.lbl_scale);
                ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                    ui_item(&nm->ui.cell_scale, .w = ui_grow(1));
                    ui_item(&nm->ui.unit, .w = ui_px(88));
                }
                ui_item(&nm->ui.lbl_cell_in);
                ui_item(&nm->ui.cell_in, .w = ui_grow(1));
            }
            ui_spacer();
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
        .modal = ui_modal(
                .title = "New Map", .id = "new_map",
                .size = make_dim(ux_new_map_w, ux_new_map_h),
                .min_size = make_dim(ux_new_map_min_w, ux_new_map_min_h),
                .closable = true, .ops = &ux_new_map_modal_ops),
        .ui = {
            .lbl_name    = ui_label(.text = "Map Name",       .variant = ui_label_small),
            .lbl_preset  = ui_label(.text = "Preset",         .variant = ui_label_small),
            .lbl_kind    = ui_label(.text = "Grid Type",      .variant = ui_label_small),
            .lbl_dim     = ui_label(.text = "Dimensions",     .variant = ui_label_small),
            .lbl_x       = ui_label(.text = "\xc3\x97",       .variant = ui_label_muted),
            .lbl_ppi     = ui_label(.text = "PPI",            .variant = ui_label_small),
            .lbl_scale   = ui_label(.text = "Cell Scale",     .variant = ui_label_small),
            .lbl_cell_in = ui_label(.text = "Cell Size (in)", .variant = ui_label_small),
            .name       = ui_input(.placeholder = "Map name...", .max_len = map_name_max, .id = "new_map_name"),
            .preset     = ui_dropdown(.id = "new_map_preset"),
            .kind       = ui_dropdown(.items = ux_editor_kind_items, .len = array_len(ux_editor_kind_items), .id = "new_map_kind"),
            .w          = ui_input(.mono = true, .max_len = 8,  .id = "new_map_w"),
            .h          = ui_input(.mono = true, .max_len = 8,  .id = "new_map_h"),
            .ppi        = ui_input(.mono = true, .max_len = 8,  .id = "new_map_ppi"),
            .cell_scale = ui_input(.mono = true, .max_len = 16, .id = "new_map_cell_scale"),
            .unit       = ui_dropdown(.items = ux_editor_unit_items, .len = array_len(ux_editor_unit_items), .id = "new_map_unit"),
            .cell_in    = ui_input(.mono = true, .max_len = 16, .id = "new_map_cell_in"),
            .sep        = ui_sep(),
            .summary    = ui_label(.str = ui_str_buf_new(48), .variant = ui_label_mono_sm, .id = "new_map_summary"),
            .cancel     = ui_button(.text = "Cancel", .id = "new_map_cancel"),
            .create     = ui_button(.text = "Create", .variant = ui_btn_primary, .id = "new_map_create"),
        },
    };

    size_t n_presets = map_preset_count();
    for (size_t i = 0; i < n_presets; ++i) {
        const struct map_preset *p = map_preset_at(i);
        ui_dropdown_add(&nm->ui.preset, (struct ui_dropdown_item) { .id = p->id, .str = p->label });
    }
    ui_dropdown_add(&nm->ui.preset, (struct ui_dropdown_item) {
        .id = ux_new_map_preset_custom, .text = "Custom",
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
    ui_modal_free(&ed->new_map->modal);
    mem_free(ed->new_map);
    ed->new_map = nullptr;
}

static void ux_new_map_close(struct ux_editor *ed)
{
    if (ed && ed->new_map) ui_modal_close(&ed->new_map->modal);
}

static void ux_new_map_open(struct ux_editor *ed)
{
    if (!ed->new_map) ed->new_map = ux_new_map_alloc(ed);
    struct ux_new_map *nm = ed->new_map;
    if (ui_modal_is_open(&nm->modal)) return;

    ui_menu_close_popup();
    ui_color_close_popup();

    struct map_grid g = map_grid_from_defaults(&ed->defaults);
    char buf[32] = {0};
    ui_input_set_end(&nm->ui.name, "Untitled");
    snprintf(buf, sizeof(buf), "%u", g.w);
    ui_input_set_end(&nm->ui.w, buf);
    snprintf(buf, sizeof(buf), "%u", g.h);
    ui_input_set_end(&nm->ui.h, buf);
    snprintf(buf, sizeof(buf), "%u", g.ppi);
    ui_input_set_end(&nm->ui.ppi, buf);
    snprintf(buf, sizeof(buf), "%.4g", g.cell_scale);
    ui_input_set_end(&nm->ui.cell_scale, buf);
    snprintf(buf, sizeof(buf), "%.4g", g.cell_in);
    ui_input_set_end(&nm->ui.cell_in, buf);

    (void) ui_dropdown_select(&nm->ui.kind, g.kind + 1U);
    (void) ui_dropdown_select(&nm->ui.unit, g.unit + 1U);
    (void) ui_dropdown_select(&nm->ui.preset, ux_new_map_preset_custom);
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
