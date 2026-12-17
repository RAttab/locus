/* ux_grid_form.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared dropdown tables & id specs
// -----------------------------------------------------------------------------

static const struct ui_dropdown_item ux_grid_kind_items[map_grid_kind_len] = {
    [map_grid_square]     = { .id = map_grid_square + 1U,     .text = "Square"       },
    [map_grid_hex_pointy] = { .id = map_grid_hex_pointy + 1U, .text = "Hex (Pointy)" },
    [map_grid_hex_flat]   = { .id = map_grid_hex_flat + 1U,   .text = "Hex (Flat)"   },
};

static const struct ui_dropdown_item ux_grid_unit_items[map_unit_len] = {
    [map_unit_ft]    = { .id = map_unit_ft + 1U,    .text = "ft"    },
    [map_unit_m]     = { .id = map_unit_m + 1U,     .text = "m"     },
    [map_unit_mi]    = { .id = map_unit_mi + 1U,    .text = "mi"    },
    [map_unit_km]    = { .id = map_unit_km + 1U,    .text = "km"    },
    [map_unit_cells] = { .id = map_unit_cells + 1U, .text = "cells" },
};

static const struct ui_dropdown_item ux_grid_paper_unit_items[map_paper_unit_len] = {
    [map_paper_in] = { .id = map_paper_in + 1U, .text = "in" },
    [map_paper_mm] = { .id = map_paper_mm + 1U, .text = "mm" },
};

constexpr uint64_t ux_grid_paper_id_custom = 1U;

struct ux_grid_form_ids
{
    const char *mode_grid, *mode_print;
    const char *w, *h, *swap;
    const char *paper, *paper_unit, *paper_w, *paper_h, *paper_swap, *margin;
    const char *kind, *cell_scale, *unit;
    const char *cell_in_1, *cell_in_half, *cell_in;
    const char *ppi_70, *ppi_100, *ppi_140, *ppi_150, *ppi_300, *ppi;
};

struct ux_grid_form_opts
{
    bool has_sizing; // True in New Map & Map Presets; false in Map & Grid panel
    bool live_edit;  // True in Map & Grid panel (dirty-gated live commit + blur revert)
    unit unit_w;     // Width of the Cell Scale unit dropdown (default 76)
};

enum ux_grid_form_ev : uint32_t
{
    ux_grid_ev_none       = 0U,
    ux_grid_ev_changed    = 1U << 0,
    ux_grid_ev_submitted  = 1U << 1,
    ux_grid_ev_kind       = 1U << 2,
    ux_grid_ev_unit       = 1U << 3,
    ux_grid_ev_scale      = 1U << 4,
    ux_grid_ev_cell_in    = 1U << 5,
    ux_grid_ev_ppi        = 1U << 6,
    ux_grid_ev_discrete   = 1U << 7,
    ux_grid_ev_break_coal = 1U << 8,
    ux_grid_ev_blur_scale = 1U << 9,
    ux_grid_ev_blur_in    = 1U << 10,
    ux_grid_ev_blur_ppi   = 1U << 11,
};

struct ux_grid_form
{
    struct ux_grid_form_opts opts;
    struct ui_layout_tree *tree;
    enum map_size_mode mode;
    enum map_paper_unit paper_unit;
    double paper_w_in, paper_h_in, margin_in;
    bool disabled;

    bool prev_foc_scale, prev_foc_cell_in, prev_foc_ppi;
    struct strbuf last_scale, last_cell_in, last_ppi;

    ui_node node_grid;
    ui_node node_print;
    ui_node node_cell_in;
    ui_node node_ppi_grid;
    ui_node node_ppi_print;

    struct
    {
        struct ui_label lbl_mode, lbl_dim, lbl_w, lbl_h;
        struct ui_label lbl_paper, lbl_pdim, lbl_pw, lbl_ph, lbl_margin;
        struct ui_label lbl_kind, lbl_scale, lbl_cell_in, lbl_ppi;

        struct ui_button mode_grid, mode_print;
        struct ui_input w, h;
        struct ui_button swap;

        struct ui_dropdown paper, paper_unit;
        struct ui_input paper_w, paper_h, margin;
        struct ui_button paper_swap;

        struct ui_dropdown kind, unit;
        struct ui_input cell_scale, cell_in, ppi;
        struct ui_button cell_in_1, cell_in_half;
        struct ui_button ppi_70, ppi_100, ppi_140, ppi_150, ppi_300;
    } ui;
};


// -----------------------------------------------------------------------------
// unit formatting & paper helpers
// -----------------------------------------------------------------------------

static double ux_grid_in_to_unit(double inches, enum map_paper_unit u)
{
    double v = (u == map_paper_mm) ? (inches * map_mm_per_in) : inches;
    double r = round(v * 1000.0) / 1000.0;
    if (fabs(v - r) < 1e-6) v = r;
    return (v == 0.0) ? 0.0 : v;
}

static double ux_grid_unit_to_in(double val, enum map_paper_unit u)
{
    double v = (u == map_paper_mm) ? (val / map_mm_per_in) : val;
    return (v == 0.0) ? 0.0 : v;
}

static bool ux_grid_paper_matches(
        enum map_paper_id pid, double w_in, double h_in)
{
    const struct map_paper *p = map_paper_get(pid);
    if (!p) return false;
    bool port = fabs(w_in - p->w_in) < 1e-3 && fabs(h_in - p->h_in) < 1e-3;
    bool land = fabs(w_in - p->h_in) < 1e-3 && fabs(h_in - p->w_in) < 1e-3;
    return port || land;
}

static enum map_paper_id ux_grid_selected_paper(const struct ux_grid_form *f)
{
    uint64_t id = ui_dropdown_selected(&f->ui.paper);
    if (id <= ux_grid_paper_id_custom) return map_paper_custom;
    uint64_t pid = id - ux_grid_paper_id_custom;
    return (pid < map_paper_len) ? (enum map_paper_id) pid : map_paper_custom;
}

static bool ux_grid_form_get_cell_in(struct ux_grid_form *f, double *out_in)
{
    double v = 0.0;
    if (!ui_input_get_f64(&f->ui.cell_in, &v) || !f64_is_pos(v)) return false;
    *out_in = ux_grid_unit_to_in(v, f->paper_unit);
    return f64_is_pos(*out_in);
}

static void ux_grid_form_set_cell_in(struct ux_grid_form *f, double cell_in)
{
    ui_input_setf(&f->ui.cell_in, "%.9g", ux_grid_in_to_unit(cell_in, f->paper_unit));
}

static void ux_grid_form_sync_chips(struct ux_grid_form *f)
{
    double val = 0.0;
    bool ok_in = ui_input_get_f64(&f->ui.cell_in, &val) && f64_is_pos(val);
    if (f->paper_unit == map_paper_mm) {
        ui_button_set_checked(&f->ui.cell_in_1,    ok_in && fabs(val - 25.0) < 1e-4);
        ui_button_set_checked(&f->ui.cell_in_half, ok_in && fabs(val - 12.5) < 1e-4);
    }
    else {
        ui_button_set_checked(&f->ui.cell_in_1,    ok_in && fabs(val - 1.0) < 1e-6);
        ui_button_set_checked(&f->ui.cell_in_half, ok_in && fabs(val - 0.5) < 1e-6);
    }

    uint64_t ppi = 0;
    bool ok_ppi = ui_input_get_u64(&f->ui.ppi, &ppi);
    if (f->opts.has_sizing) {
        ui_button_set_checked(&f->ui.ppi_70,  ok_ppi && ppi == 70U);
        ui_button_set_checked(&f->ui.ppi_100, ok_ppi && ppi == 100U);
        ui_button_set_checked(&f->ui.ppi_140, ok_ppi && ppi == 140U);
    }
    ui_button_set_checked(&f->ui.ppi_150, ok_ppi && ppi == 150U);
    ui_button_set_checked(&f->ui.ppi_300, ok_ppi && ppi == 300U);
}

static void ux_grid_form_sync_unit_ui(struct ux_grid_form *f)
{
    bool is_print = (!f->opts.has_sizing) || (f->mode == map_size_print);
    bool is_mm = (f->paper_unit == map_paper_mm);
    const char *len_u = is_mm ? "mm" : "in";

    if (f->opts.has_sizing) {
        ui_input_set_suffix(&f->ui.paper_w, len_u);
        ui_input_set_suffix(&f->ui.paper_h, len_u);
        ui_input_set_suffix(&f->ui.margin,  len_u);
    }
    ui_input_set_suffix(&f->ui.cell_in, len_u);
    ui_input_set_suffix(&f->ui.ppi, is_print ? "PPI" : "px");

    strbuf_set_cstr(ui_set(&f->ui.cell_in_1),    is_mm ? "25mm"   : "1.0\"");
    strbuf_set_cstr(ui_set(&f->ui.cell_in_half), is_mm ? "12.5mm" : "0.5\"");
    if (f->tree) ui_layout_tree_dirty(f->tree);
}

static void ux_grid_form_sync_mode_ui(struct ux_grid_form *f)
{
    bool is_print = (!f->opts.has_sizing) || (f->mode == map_size_print);

    if (f->opts.has_sizing) {
        ui_button_set_checked(&f->ui.mode_grid,  f->mode == map_size_grid);
        ui_button_set_checked(&f->ui.mode_print, f->mode == map_size_print);
        if (f->tree) {
            ui_node_visible(f->tree, f->node_grid,  !is_print);
            ui_node_visible(f->tree, f->node_print, is_print);
            ui_node_visible(f->tree, f->node_cell_in, is_print);
            ui_node_visible(f->tree, f->node_ppi_grid,  !is_print);
            ui_node_visible(f->tree, f->node_ppi_print, is_print);
        }
    }
    ux_grid_form_sync_unit_ui(f);
    ux_grid_form_sync_chips(f);
}

static void ux_grid_form_set_phys_unit(struct ux_grid_form *f, enum map_paper_unit u)
{
    if (f->paper_unit == u) return;
    f->paper_unit = u;
    ux_grid_form_sync_unit_ui(f);
}

static void ux_grid_form_write_paper_inputs(struct ux_grid_form *f)
{
    ui_input_setf(&f->ui.paper_w, "%.9g", ux_grid_in_to_unit(f->paper_w_in, f->paper_unit));
    ui_input_setf(&f->ui.paper_h, "%.9g", ux_grid_in_to_unit(f->paper_h_in, f->paper_unit));
    ui_input_setf(&f->ui.margin,  "%.9g", ux_grid_in_to_unit(f->margin_in, f->paper_unit));
}

static void ux_grid_form_read_paper_inputs(struct ux_grid_form *f)
{
    double pw = 0.0, ph = 0.0, m = 0.0;
    if (ui_input_get_f64(&f->ui.paper_w, &pw) && f64_is_pos(pw))
        f->paper_w_in = ux_grid_unit_to_in(pw, f->paper_unit);
    if (ui_input_get_f64(&f->ui.paper_h, &ph) && f64_is_pos(ph))
        f->paper_h_in = ux_grid_unit_to_in(ph, f->paper_unit);
    if (ui_input_get_f64(&f->ui.margin, &m) && isfinite(m) && m >= 0.0)
        f->margin_in = ux_grid_unit_to_in(m, f->paper_unit);
}


// -----------------------------------------------------------------------------
// lifecycle & layout build
// -----------------------------------------------------------------------------

static void ux_grid_form_init(
        struct ux_grid_form *f,
        const struct ux_grid_form_ids *ids,
        struct ux_grid_form_opts opts)
{
    assert(f && ids);
    if (!opts.unit_w) opts.unit_w = 76;

    *f = (struct ux_grid_form) {
        .opts = opts,
        .mode = map_size_print,
        .paper_unit = map_paper_in,
        .paper_w_in = 24.0,
        .paper_h_in = 36.0,
        .margin_in = 0.0,
        .node_grid = ui_node_nil,
        .node_print = ui_node_nil,
        .node_cell_in = ui_node_nil,
        .node_ppi_grid = ui_node_nil,
        .node_ppi_print = ui_node_nil,
        .ui = {
            .lbl_kind     = ui_label(.text = "Grid Type",  .variant = ui_label_small),
            .lbl_scale    = ui_label(.text = "Cell Scale", .variant = ui_label_small),
            .lbl_cell_in  = ui_label(.text = "Cell Size",  .variant = ui_label_small),
            .lbl_ppi      = ui_label(.text = "Resolution", .variant = ui_label_small),

            .kind         = ui_dropdown(.items = ux_grid_kind_items, .len = array_len(ux_grid_kind_items), .id = ids->kind),
            .cell_scale   = ui_input(.mono = true, .max_len = 24, .id = ids->cell_scale),
            .unit         = ui_dropdown(.items = ux_grid_unit_items, .len = array_len(ux_grid_unit_items), .id = ids->unit),
            .cell_in_1    = ui_button(.str = ui_str_buf_new(8), .toggle = true, .id = ids->cell_in_1),
            .cell_in_half = ui_button(.str = ui_str_buf_new(8), .toggle = true, .id = ids->cell_in_half),
            .cell_in      = ui_input(.mono = true, .max_len = 24, .suffix = "in", .id = ids->cell_in),

            .ppi_150      = ui_button(.text = "150", .toggle = true, .id = ids->ppi_150, .tooltip = "150 PPI"),
            .ppi_300      = ui_button(.text = "300", .toggle = true, .id = ids->ppi_300, .tooltip = "300 PPI"),
            .ppi          = ui_input(.mono = true, .max_len = 8, .suffix = "PPI", .id = ids->ppi),
        },
    };

    if (opts.has_sizing) {
        f->ui.lbl_mode   = ui_label(.text = "Sizing",          .variant = ui_label_small);
        f->ui.lbl_dim    = ui_label(.text = "Width \xc3\x97 Height", .variant = ui_label_small);
        f->ui.lbl_w      = ui_label(.text = "W",               .variant = ui_label_muted);
        f->ui.lbl_h      = ui_label(.text = "H",               .variant = ui_label_muted);
        f->ui.lbl_paper  = ui_label(.text = "Paper",           .variant = ui_label_small);
        f->ui.lbl_pdim   = ui_label(.text = "Paper Size",      .variant = ui_label_small);
        f->ui.lbl_pw     = ui_label(.text = "W",               .variant = ui_label_muted);
        f->ui.lbl_ph     = ui_label(.text = "H",               .variant = ui_label_muted);
        f->ui.lbl_margin = ui_label(.text = "Margin",          .variant = ui_label_small);

        f->ui.mode_grid  = ui_button(.text = "Grid / VTT",    .icon = icon_grid,    .toggle = true, .id = ids->mode_grid);
        f->ui.mode_print = ui_button(.text = "Print / Paper", .icon = icon_printer, .toggle = true, .id = ids->mode_print);
        f->ui.w          = ui_input(.mono = true, .max_len = 8,  .id = ids->w);
        f->ui.h          = ui_input(.mono = true, .max_len = 8,  .id = ids->h);
        f->ui.swap       = ui_button(.icon = icon_swap, .variant = ui_btn_ghost, .id = ids->swap, .tooltip = "Swap width and height");

        f->ui.paper      = ui_dropdown(.id = ids->paper);
        f->ui.paper_unit = ui_dropdown(.items = ux_grid_paper_unit_items, .len = array_len(ux_grid_paper_unit_items), .id = ids->paper_unit);
        f->ui.paper_w    = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = ids->paper_w);
        f->ui.paper_h    = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = ids->paper_h);
        f->ui.paper_swap = ui_button(.icon = icon_swap, .variant = ui_btn_ghost, .id = ids->paper_swap, .tooltip = "Swap portrait and landscape");
        f->ui.margin     = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = ids->margin);

        f->ui.ppi_70     = ui_button(.text = "70",  .toggle = true, .id = ids->ppi_70,  .tooltip = "70 px/cell");
        f->ui.ppi_100    = ui_button(.text = "100", .toggle = true, .id = ids->ppi_100, .tooltip = "100 px/cell");
        f->ui.ppi_140    = ui_button(.text = "140", .toggle = true, .id = ids->ppi_140, .tooltip = "140 px/cell");

        size_t n_papers = map_paper_count();
        for (size_t i = 0; i < n_papers; ++i) {
            const struct map_paper *p = map_paper_at(i);
            ui_dropdown_add(&f->ui.paper, (struct ui_dropdown_item) {
                .id = ux_grid_paper_id_custom + (uint64_t) p->id,
                .str = p->label,
            });
        }
        ui_dropdown_add(&f->ui.paper, (struct ui_dropdown_item) {
            .id = ux_grid_paper_id_custom, .text = "Custom",
        });
    }
}

static void ux_grid_form_free(struct ux_grid_form *f)
{
    if (!f) return;
    strbuf_free(&f->last_scale);
    strbuf_free(&f->last_cell_in);
    strbuf_free(&f->last_ppi);
}

static void ux_grid_form_build(
        struct ux_grid_form *f, struct ui_layout_tree *tree, unit lbl_w)
{
    assert(f && tree);
    f->tree = tree;

    if (f->opts.has_sizing) {
        ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
                .align = ui_align_center, .cols = { ui_px(lbl_w), ui_grow(1) }) {
            ui_item(&f->ui.lbl_mode);
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&f->ui.mode_grid,  .w = ui_grow(1));
                ui_item(&f->ui.mode_print, .w = ui_grow(1));
            }
        }

        ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
                .align = ui_align_center, .cols = { ui_px(lbl_w), ui_grow(1) },
                .handle = &f->node_grid) {
            ui_item(&f->ui.lbl_dim);
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&f->ui.lbl_w);
                ui_item(&f->ui.w, .w = ui_grow(1));
                ui_item(&f->ui.swap, .w = ui_px(ui_ctrl_h));
                ui_item(&f->ui.lbl_h);
                ui_item(&f->ui.h, .w = ui_grow(1));
            }
        }

        ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
                .align = ui_align_center, .cols = { ui_px(lbl_w), ui_grow(1) },
                .handle = &f->node_print) {
            ui_item(&f->ui.lbl_paper);
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&f->ui.paper, .w = ui_grow(1));
                ui_item(&f->ui.paper_unit, .w = ui_px(58));
            }
            ui_item(&f->ui.lbl_pdim);
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&f->ui.lbl_pw);
                ui_item(&f->ui.paper_w, .w = ui_grow(1));
                ui_item(&f->ui.paper_swap, .w = ui_px(ui_ctrl_h));
                ui_item(&f->ui.lbl_ph);
                ui_item(&f->ui.paper_h, .w = ui_grow(1));
            }
            ui_item(&f->ui.lbl_margin);
            ui_item(&f->ui.margin, .w = ui_grow(1));
        }
    }

    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
            .align = ui_align_center, .cols = { ui_px(lbl_w), ui_grow(1) }) {
        ui_item(&f->ui.lbl_kind);
        ui_item(&f->ui.kind, .w = ui_grow(1));
        ui_item(&f->ui.lbl_scale);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&f->ui.cell_scale, .w = ui_grow(1));
            ui_item(&f->ui.unit, .w = ui_px(f->opts.unit_w));
        }
    }

    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
            .align = ui_align_center, .cols = { ui_px(lbl_w), ui_grow(1) },
            .handle = &f->node_cell_in) {
        ui_item(&f->ui.lbl_cell_in);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&f->ui.cell_in_1);
            ui_item(&f->ui.cell_in_half);
            ui_item(&f->ui.cell_in, .w = ui_grow(1));
        }
    }

    ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
            .align = ui_align_center, .cols = { ui_px(lbl_w), ui_grow(1) }) {
        ui_item(&f->ui.lbl_ppi);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            if (f->opts.has_sizing) {
                ui_row(.gap = ui_gap_xs, .align = ui_align_center,
                       .handle = &f->node_ppi_grid) {
                    ui_item(&f->ui.ppi_70);
                    ui_item(&f->ui.ppi_100);
                    ui_item(&f->ui.ppi_140);
                }
            }
            ui_row(.gap = ui_gap_xs, .align = ui_align_center,
                   .handle = &f->node_ppi_print) {
                ui_item(&f->ui.ppi_150);
                ui_item(&f->ui.ppi_300);
            }
            ui_item(&f->ui.ppi, .w = ui_grow(1));
        }
    }

    ux_grid_form_sync_mode_ui(f);
}

static bool ux_grid_form_owns_menu(const struct ux_grid_form *f)
{
    if (!f) return false;
    return ui_menu_is_open(&f->ui.kind)
        || ui_menu_is_open(&f->ui.unit)
        || (f->opts.has_sizing && ui_menu_is_open(&f->ui.paper))
        || (f->opts.has_sizing && ui_menu_is_open(&f->ui.paper_unit));
}

static void ux_grid_form_set_disabled(struct ux_grid_form *f, bool disabled)
{
    f->disabled = disabled;
    if (f->opts.has_sizing) {
        ui_widget_disabled(&f->ui.mode_grid,  disabled);
        ui_widget_disabled(&f->ui.mode_print, disabled);
        ui_widget_disabled(&f->ui.w,          disabled);
        ui_widget_disabled(&f->ui.h,          disabled);
        ui_widget_disabled(&f->ui.swap,       disabled);
        ui_widget_disabled(&f->ui.paper,      disabled);
        ui_widget_disabled(&f->ui.paper_unit, disabled);
        ui_widget_disabled(&f->ui.paper_w,    disabled);
        ui_widget_disabled(&f->ui.paper_h,    disabled);
        ui_widget_disabled(&f->ui.paper_swap, disabled);
        ui_widget_disabled(&f->ui.margin,     disabled);
        ui_widget_disabled(&f->ui.ppi_70,     disabled);
        ui_widget_disabled(&f->ui.ppi_100,    disabled);
        ui_widget_disabled(&f->ui.ppi_140,    disabled);
    }
    ui_widget_disabled(&f->ui.kind,         disabled);
    ui_widget_disabled(&f->ui.cell_scale,   disabled);
    ui_widget_disabled(&f->ui.unit,         disabled);
    ui_widget_disabled(&f->ui.cell_in_1,    disabled);
    ui_widget_disabled(&f->ui.cell_in_half, disabled);
    ui_widget_disabled(&f->ui.cell_in,      disabled);
    ui_widget_disabled(&f->ui.ppi_150,      disabled);
    ui_widget_disabled(&f->ui.ppi_300,      disabled);
    ui_widget_disabled(&f->ui.ppi,          disabled);
}


// -----------------------------------------------------------------------------
// load, read & formatting
// -----------------------------------------------------------------------------

static void ux_grid_form_load_preset(
        struct ux_grid_form *f, const struct map_preset_def *p)
{
    assert(f && p);
    f->mode = p->mode;
    f->paper_unit = p->paper_unit;
    f->paper_w_in = p->paper_w_in;
    f->paper_h_in = p->paper_h_in;
    f->margin_in = p->margin_in;

    if (f->opts.has_sizing) {
        ui_input_setf(&f->ui.w, "%u", p->w);
        ui_input_setf(&f->ui.h, "%u", p->h);
        uint64_t pid = (p->paper == map_paper_custom)
            ? ux_grid_paper_id_custom
            : (ux_grid_paper_id_custom + (uint64_t) p->paper);
        (void) ui_dropdown_select(&f->ui.paper, pid);
        (void) ui_dropdown_select(&f->ui.paper_unit, (uint64_t) p->paper_unit + 1U);
        ux_grid_form_write_paper_inputs(f);
    }

    (void) ui_dropdown_select(&f->ui.kind, (uint64_t) p->kind + 1U);
    (void) ui_dropdown_select(&f->ui.unit, (uint64_t) p->unit + 1U);
    ui_input_setf(&f->ui.cell_scale, "%.9g", p->cell_scale);
    ux_grid_form_set_cell_in(f, p->cell_in);
    ui_input_setf(&f->ui.ppi,        "%u",   p->ppi);
    strbuf_set(&f->last_scale,   ui_input_str(&f->ui.cell_scale));
    strbuf_set(&f->last_cell_in, ui_input_str(&f->ui.cell_in));
    strbuf_set(&f->last_ppi,     ui_input_str(&f->ui.ppi));

    ux_grid_form_sync_mode_ui(f);
}

static void ux_grid_form_sync_grid(
        struct ux_grid_form *f, const struct map_grid *g, bool force_inputs)
{
    assert(f && g);
    (void) ui_dropdown_select(&f->ui.kind, (uint64_t) g->kind + 1U);
    (void) ui_dropdown_select(&f->ui.unit, (uint64_t) g->unit + 1U);

    if (force_inputs)
        f->prev_foc_scale = f->prev_foc_cell_in = f->prev_foc_ppi = false;

    if (force_inputs || ui_focus_element() != &f->ui.cell_scale.w) {
        ui_input_setf(&f->ui.cell_scale, "%.9g", g->cell_scale);
        strbuf_set(&f->last_scale, ui_input_str(&f->ui.cell_scale));
    }
    if (force_inputs || ui_focus_element() != &f->ui.cell_in.w) {
        ux_grid_form_set_cell_in(f, g->cell_in);
        strbuf_set(&f->last_cell_in, ui_input_str(&f->ui.cell_in));
    }
    if (force_inputs || ui_focus_element() != &f->ui.ppi.w) {
        ui_input_setf(&f->ui.ppi, "%u", g->ppi);
        strbuf_set(&f->last_ppi, ui_input_str(&f->ui.ppi));
    }
    ux_grid_form_sync_chips(f);
}

static void ux_grid_form_commit_field(struct ux_grid_form *f, uint32_t field)
{
    if (field & ux_grid_ev_scale)
        strbuf_set(&f->last_scale, ui_input_str(&f->ui.cell_scale));
    if (field & ux_grid_ev_cell_in)
        strbuf_set(&f->last_cell_in, ui_input_str(&f->ui.cell_in));
    if (field & ux_grid_ev_ppi)
        strbuf_set(&f->last_ppi, ui_input_str(&f->ui.ppi));
}

static void ux_grid_form_revert(
        struct ux_grid_form *f, const struct map_grid *g, uint32_t mask)
{
    if (mask & ux_grid_ev_scale) {
        ui_input_setf(&f->ui.cell_scale, "%.9g", g->cell_scale);
        strbuf_set(&f->last_scale, ui_input_str(&f->ui.cell_scale));
    }
    if (mask & ux_grid_ev_cell_in) {
        ux_grid_form_set_cell_in(f, g->cell_in);
        strbuf_set(&f->last_cell_in, ui_input_str(&f->ui.cell_in));
    }
    if (mask & ux_grid_ev_ppi) {
        ui_input_setf(&f->ui.ppi, "%u", g->ppi);
        strbuf_set(&f->last_ppi, ui_input_str(&f->ui.ppi));
    }
    if (mask & (ux_grid_ev_cell_in | ux_grid_ev_ppi))
        ux_grid_form_sync_chips(f);
}

static bool ux_grid_form_read_print(
        struct ux_grid_form *f, struct map_preset_def *p, const char **err_out)
{
    double pw = 0.0, ph = 0.0, margin = 0.0, cell_in = 0.0;
    if (!ui_input_get_f64(&f->ui.paper_w, &pw) || !f64_is_pos(pw) ||
        !ui_input_get_f64(&f->ui.paper_h, &ph) || !f64_is_pos(ph))
    {
        if (err_out) *err_out = "Paper size must be > 0";
        return false;
    }
    if (!ui_input_get_f64(&f->ui.margin, &margin) || !isfinite(margin) || margin < 0.0) {
        if (err_out) *err_out = "Margin must be >= 0";
        return false;
    }
    if (!ux_grid_form_get_cell_in(f, &cell_in)) {
        if (err_out) *err_out = "Cell size must be > 0";
        return false;
    }

    double pw_in = ux_grid_unit_to_in(pw, f->paper_unit);
    double ph_in = ux_grid_unit_to_in(ph, f->paper_unit);
    double m_in  = ux_grid_unit_to_in(margin, f->paper_unit);
    if (ux_grid_paper_matches(p->paper, f->paper_w_in, f->paper_h_in) &&
        fabs(pw_in - f->paper_w_in) < 1e-3 && fabs(ph_in - f->paper_h_in) < 1e-3)
    {
        pw_in = f->paper_w_in;
        ph_in = f->paper_h_in;
    }

    uint32_t cw = 0, ch = 0;
    if (!map_paper_fit_cells(pw_in, ph_in, m_in, cell_in, &cw, &ch)) {
        if (err_out) *err_out = "Paper/margin must fit 1..4096 cells";
        return false;
    }
    p->paper_w_in = pw_in;
    p->paper_h_in = ph_in;
    p->margin_in = m_in;
    p->cell_in = cell_in;
    p->w = cw;
    p->h = ch;
    return true;
}

static bool ux_grid_form_read_preset(
        struct ux_grid_form *f,
        struct map_preset_def *out, struct map_grid *grid_out,
        const char **err_out)
{
    assert(f);
    if (err_out) *err_out = nullptr;

    uint64_t ppi = 0;
    double scale = 0.0;
    if (!ui_input_get_u64(&f->ui.ppi, &ppi) ||
        ppi < map_grid_min_ppi || ppi > map_grid_max_ppi)
    {
        if (err_out) *err_out = "Resolution must be 16..1200";
        return false;
    }
    if (!ui_input_get_f64(&f->ui.cell_scale, &scale) || !f64_is_pos(scale)) {
        if (err_out) *err_out = "Cell scale must be > 0";
        return false;
    }

    uint64_t kind_id = ui_dropdown_selected(&f->ui.kind);
    uint64_t unit_id = ui_dropdown_selected(&f->ui.unit);
    enum map_grid_kind kind = (kind_id > 0 && kind_id <= map_grid_kind_len)
        ? (enum map_grid_kind) (kind_id - 1U) : map_grid_square;
    enum map_unit munit = (unit_id > 0 && unit_id <= map_unit_len)
        ? (enum map_unit) (unit_id - 1U) : map_unit_ft;

    struct map_preset_def p = {
        .mode = f->mode,
        .paper = ux_grid_selected_paper(f),
        .paper_unit = f->paper_unit,
        .paper_w_in = f->paper_w_in,
        .paper_h_in = f->paper_h_in,
        .margin_in = f->margin_in,
        .kind = kind,
        .unit = munit,
        .cell_scale = scale,
        .cell_in = map_grid_default_cell_in,
        .ppi = (uint32_t) ppi,
    };

    if (f->mode == map_size_grid) {
        uint64_t w = 0, h = 0;
        if (!ui_input_get_u64(&f->ui.w, &w) || w < 1 || w > map_grid_max_dim ||
            !ui_input_get_u64(&f->ui.h, &h) || h < 1 || h > map_grid_max_dim)
        {
            if (err_out) *err_out = "Size must be 1..4096 cells";
            return false;
        }
        p.w = (uint32_t) w;
        p.h = (uint32_t) h;
        p.paper = map_paper_custom;
        p.paper_w_in = (double) p.w;
        p.paper_h_in = (double) p.h;
        p.margin_in = 0.0;
    }
    else if (!ux_grid_form_read_print(f, &p, err_out)) {
        return false;
    }

    struct map_grid g = map_grid_default();
    g.kind = p.kind;
    g.unit = p.unit;
    g.w = p.w;
    g.h = p.h;
    g.ppi = p.ppi;
    g.cell_scale = p.cell_scale;
    g.cell_in = p.cell_in;

    uint32_t px_w = 0, px_h = 0;
    if (!map_grid_valid(&g) || !map_grid_pixel_dim(&g, &px_w, &px_h)) {
        if (err_out) *err_out = "Pixel size exceeds 32768";
        return false;
    }

    if (out) *out = p;
    if (grid_out) *grid_out = g;
    return true;
}

static void ux_grid_form_fmt_summary(
        const struct map_grid *g, enum map_size_mode mode,
        enum map_paper_unit paper_unit, struct strbuf *out)
{
    assert(g && out);
    uint32_t px_w = 0, px_h = 0;
    bool ok_px = map_grid_pixel_dim(g, &px_w, &px_h);

    strbuf_setf(out, "W %u\xc3\x97H %u", g->w, g->h);
    if (mode != map_size_grid) {
        double phys_w = (double) g->w * g->cell_in;
        double phys_h = (double) g->h * g->cell_in;
        const char *u = (paper_unit == map_paper_mm) ? "mm" : "in";
        double dw = ux_grid_in_to_unit(phys_w, paper_unit);
        double dh = ux_grid_in_to_unit(phys_h, paper_unit);
        if (paper_unit == map_paper_mm) {
            dw = round(dw);
            dh = round(dh);
        }
        strbuf_fmt(out, " \xc2\xb7 %.4g\xc3\x97%.4g %s", dw, dh, u);
    }
    if (ok_px)
        strbuf_fmt(out, " \xc2\xb7 %u\xc3\x97%u px", px_w, px_h);
}
