/* grid_form.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared dropdown tables
// -----------------------------------------------------------------------------

static const struct ui_dropdown_item panels_grid_kind_items[map_grid_kind_len] = {
    [map_grid_square]     = { .id = map_grid_square + 1U,     .text = "Square"       },
    [map_grid_hex_pointy] = { .id = map_grid_hex_pointy + 1U, .text = "Hex (Pointy)" },
    [map_grid_hex_flat]   = { .id = map_grid_hex_flat + 1U,   .text = "Hex (Flat)"   },
};

static const struct ui_dropdown_item panels_grid_unit_items[map_unit_len] = {
    [map_unit_ft]    = { .id = map_unit_ft + 1U,    .text = "ft"    },
    [map_unit_m]     = { .id = map_unit_m + 1U,     .text = "m"     },
    [map_unit_mi]    = { .id = map_unit_mi + 1U,    .text = "mi"    },
    [map_unit_km]    = { .id = map_unit_km + 1U,    .text = "km"    },
    [map_unit_cells] = { .id = map_unit_cells + 1U, .text = "cells" },
};

static const struct ui_dropdown_item panels_grid_paper_unit_items[map_paper_unit_len] = {
    [map_paper_in] = { .id = map_paper_in + 1U, .text = "in" },
    [map_paper_mm] = { .id = map_paper_mm + 1U, .text = "mm" },
};

constexpr uint64_t panels_grid_paper_id_custom = 1U;


// -----------------------------------------------------------------------------
// unit formatting & paper helpers
// -----------------------------------------------------------------------------

static double panels_grid_in_to_unit(double inches, enum map_paper_unit u)
{
    double v = (u == map_paper_mm) ? (inches * map_mm_per_in) : inches;
    double r = round(v * 1000.0) / 1000.0;
    if (fabs(v - r) < 1e-6) v = r;
    return (v == 0.0) ? 0.0 : v;
}

static double panels_grid_unit_to_in(double val, enum map_paper_unit u)
{
    double v = (u == map_paper_mm) ? (val / map_mm_per_in) : val;
    return (v == 0.0) ? 0.0 : v;
}

static bool panels_grid_paper_matches(
        enum map_paper_id pid, double w_in, double h_in)
{
    const struct map_paper *p = map_paper_get(pid);
    if (!p) return false;
    bool port = fabs(w_in - p->w_in) < 1e-3 && fabs(h_in - p->h_in) < 1e-3;
    bool land = fabs(w_in - p->h_in) < 1e-3 && fabs(h_in - p->w_in) < 1e-3;
    return port || land;
}

static enum map_paper_id panels_grid_selected_paper(const struct panels_grid_form *f)
{
    uint64_t id = ui_dropdown_selected(&f->ui.paper.preset);
    if (id <= panels_grid_paper_id_custom) return map_paper_custom;
    uint64_t pid = id - panels_grid_paper_id_custom;
    return (pid < map_paper_len) ? (enum map_paper_id) pid : map_paper_custom;
}

bool panels_grid_form_get_cell_in(struct panels_grid_form *f, double *out_in)
{
    double v = 0.0;
    if (!ui_input_get_f64(&f->ui.cell.in, &v) || !f64_is_pos(v)) return false;
    *out_in = panels_grid_unit_to_in(v, f->paper.unit);
    return f64_is_pos(*out_in);
}

static void panels_grid_form_set_cell_in(struct panels_grid_form *f, double cell_in)
{
    ui_input_setf(&f->ui.cell.in, "%.9g", panels_grid_in_to_unit(cell_in, f->paper.unit));
}

static void panels_grid_form_sync_chips(struct panels_grid_form *f)
{
    double val = 0.0;
    bool ok_in = ui_input_get_f64(&f->ui.cell.in, &val) && f64_is_pos(val);
    if (f->paper.unit == map_paper_mm) {
        ui_button_set_checked(&f->ui.cell.in_1,    ok_in && fabs(val - 25.0) < 1e-4);
        ui_button_set_checked(&f->ui.cell.in_half, ok_in && fabs(val - 12.5) < 1e-4);
    }
    else {
        ui_button_set_checked(&f->ui.cell.in_1,    ok_in && fabs(val - 1.0) < 1e-6);
        ui_button_set_checked(&f->ui.cell.in_half, ok_in && fabs(val - 0.5) < 1e-6);
    }

    uint32_t ppi = 0;
    bool ok_ppi = ui_input_get_u32(&f->ui.ppi.input, &ppi);
    if (f->opts.has_sizing) {
        ui_button_set_checked(&f->ui.ppi.p70,  ok_ppi && ppi == 70U);
        ui_button_set_checked(&f->ui.ppi.p100, ok_ppi && ppi == 100U);
        ui_button_set_checked(&f->ui.ppi.p140, ok_ppi && ppi == 140U);
    }
    ui_button_set_checked(&f->ui.ppi.p150, ok_ppi && ppi == 150U);
    ui_button_set_checked(&f->ui.ppi.p300, ok_ppi && ppi == 300U);
}

static void panels_grid_form_sync_unit_ui(struct panels_grid_form *f)
{
    bool is_print = (!f->opts.has_sizing) || (f->mode == map_size_print);
    bool is_mm = (f->paper.unit == map_paper_mm);
    const char *len_u = is_mm ? "mm" : "in";

    if (f->opts.has_sizing) {
        ui_input_set_suffix(&f->ui.paper.w,      len_u);
        ui_input_set_suffix(&f->ui.paper.h,      len_u);
        ui_input_set_suffix(&f->ui.paper.margin, len_u);
    }
    ui_input_set_suffix(&f->ui.cell.in, len_u);
    ui_input_set_suffix(&f->ui.ppi.input, is_print ? "PPI" : "px");

    strbuf_set_cstr(ui_set(&f->ui.cell.in_1),    is_mm ? "25mm"   : "1.0\"");
    strbuf_set_cstr(ui_set(&f->ui.cell.in_half), is_mm ? "12.5mm" : "0.5\"");
    if (f->tree) ui_layout_tree_dirty(f->tree);
}

static void panels_grid_form_sync_mode_ui(struct panels_grid_form *f)
{
    bool is_print = (!f->opts.has_sizing) || (f->mode == map_size_print);

    if (f->opts.has_sizing) {
        ui_button_set_checked(&f->ui.mode.grid,  f->mode == map_size_grid);
        ui_button_set_checked(&f->ui.mode.print, f->mode == map_size_print);
        if (f->tree) {
            ui_node_visible(f->tree, f->node.grid,      !is_print);
            ui_node_visible(f->tree, f->node.print,     is_print);
            ui_node_visible(f->tree, f->node.cell_in,   is_print);
            ui_node_visible(f->tree, f->node.ppi.grid,  !is_print);
            ui_node_visible(f->tree, f->node.ppi.print, is_print);
        }
    }
    panels_grid_form_sync_unit_ui(f);
    panels_grid_form_sync_chips(f);
}

void panels_grid_form_set_phys_unit(struct panels_grid_form *f, enum map_paper_unit u)
{
    if (f->paper.unit == u) return;
    f->paper.unit = u;
    panels_grid_form_sync_unit_ui(f);
}

static void panels_grid_form_write_paper_inputs(struct panels_grid_form *f)
{
    ui_input_setf(&f->ui.paper.w,      "%.9g", panels_grid_in_to_unit(f->paper.w_in,      f->paper.unit));
    ui_input_setf(&f->ui.paper.h,      "%.9g", panels_grid_in_to_unit(f->paper.h_in,      f->paper.unit));
    ui_input_setf(&f->ui.paper.margin, "%.9g", panels_grid_in_to_unit(f->paper.margin_in, f->paper.unit));
}

static void panels_grid_form_read_paper_inputs(struct panels_grid_form *f)
{
    double pw = 0.0, ph = 0.0, m = 0.0;
    if (ui_input_get_f64(&f->ui.paper.w, &pw) && f64_is_pos(pw))
        f->paper.w_in = panels_grid_unit_to_in(pw, f->paper.unit);
    if (ui_input_get_f64(&f->ui.paper.h, &ph) && f64_is_pos(ph))
        f->paper.h_in = panels_grid_unit_to_in(ph, f->paper.unit);
    if (ui_input_get_f64(&f->ui.paper.margin, &m) && isfinite(m) && m >= 0.0)
        f->paper.margin_in = panels_grid_unit_to_in(m, f->paper.unit);
}


// -----------------------------------------------------------------------------
// lifecycle & layout build
// -----------------------------------------------------------------------------

void panels_grid_form_init(struct panels_grid_form *f, struct panels_grid_form_opts opts)
{
    assert(f);
    if (!opts.unit_w) opts.unit_w = 76;

    *f = (struct panels_grid_form) {
        .opts = opts,
        .mode = map_size_print,
        .unit = map_unit_ft,
        .paper = {
            .unit = map_paper_in,
            .w_in = 24.0,
            .h_in = 36.0,
            .margin_in = 0.0,
        },
        .node = {
            .grid = ui_node_nil,
            .print = ui_node_nil,
            .cell_in = ui_node_nil,
            .ppi = { .grid = ui_node_nil, .print = ui_node_nil },
        },
        .ui = {
            .kind = ui_dropdown(.items = panels_grid_kind_items, .len = array_len(panels_grid_kind_items), .id = "grid_kind"),
            .unit = ui_dropdown(.items = panels_grid_unit_items, .len = array_len(panels_grid_unit_items), .id = "unit"),
            .cell = {
                .scale   = ui_input(.mono = true, .max_len = 24, .id = "cell_scale"),
                .in      = ui_input(.mono = true, .max_len = 24, .suffix = "in", .id = "cell_in"),
                .in_1    = ui_button(.str = ui_str_buf_new(8), .toggle = true, .id = "cell_in_1"),
                .in_half = ui_button(.str = ui_str_buf_new(8), .toggle = true, .id = "cell_in_half"),
            },
            .ppi = {
                .input = ui_input(.mono = true, .max_len = 8, .suffix = "PPI", .id = "ppi"),
                .p150  = ui_button(.text = "150", .toggle = true, .id = "ppi_150", .tooltip = "150 PPI"),
                .p300  = ui_button(.text = "300", .toggle = true, .id = "ppi_300", .tooltip = "300 PPI"),
            },
        },
    };

    if (!opts.has_sizing) return;

    f->ui.mode.grid    = ui_button(.text = "Grid / VTT",    .icon = icon_grid,    .toggle = true, .id = "mode_grid");
    f->ui.mode.print   = ui_button(.text = "Print / Paper", .icon = icon_printer, .toggle = true, .id = "mode_print");
    f->ui.grid.w       = ui_input(.mono = true, .max_len = 8,  .id = "w");
    f->ui.grid.h       = ui_input(.mono = true, .max_len = 8,  .id = "h");
    f->ui.grid.swap    = ui_button(.icon = icon_swap, .variant = ui_btn_ghost, .id = "swap", .tooltip = "Swap width and height");

    f->ui.paper.preset = ui_dropdown(.id = "paper");
    f->ui.paper.unit   = ui_dropdown(.items = panels_grid_paper_unit_items, .len = array_len(panels_grid_paper_unit_items), .id = "paper_unit");
    f->ui.paper.w      = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = "paper_w");
    f->ui.paper.h      = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = "paper_h");
    f->ui.paper.swap   = ui_button(.icon = icon_swap, .variant = ui_btn_ghost, .id = "paper_swap", .tooltip = "Swap portrait and landscape");
    f->ui.paper.margin = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = "margin");

    f->ui.ppi.p70      = ui_button(.text = "70",  .toggle = true, .id = "ppi_70",  .tooltip = "70 px/cell");
    f->ui.ppi.p100     = ui_button(.text = "100", .toggle = true, .id = "ppi_100", .tooltip = "100 px/cell");
    f->ui.ppi.p140     = ui_button(.text = "140", .toggle = true, .id = "ppi_140", .tooltip = "140 px/cell");

    size_t n_papers = map_paper_count();
    for (size_t i = 0; i < n_papers; ++i) {
        const struct map_paper *p = map_paper_at(i);
        ui_dropdown_add(&f->ui.paper.preset, (struct ui_dropdown_item) {
            .id = panels_grid_paper_id_custom + (uint64_t) p->id,
            .str = p->label,
        });
    }
    ui_dropdown_add(&f->ui.paper.preset, (struct ui_dropdown_item) {
        .id = panels_grid_paper_id_custom, .text = "Custom",
    });
}

static void panels_grid_form_build_sizing(struct panels_grid_form *f, unit lbl_w)
{
    ui_form(lbl_w) {
        ui_text("Sizing", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&f->ui.mode.grid,  .w = ui_grow(1));
            ui_item(&f->ui.mode.print, .w = ui_grow(1));
        }
    }

    ui_form(lbl_w, .handle = &f->node.grid) {
        ui_text("Width \xc3\x97 Height", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_text("W", .variant = ui_label_muted);
            ui_item(&f->ui.grid.w, .w = ui_grow(1));
            ui_item(&f->ui.grid.swap, .w = ui_px(ui_ctrl_h));
            ui_text("H", .variant = ui_label_muted);
            ui_item(&f->ui.grid.h, .w = ui_grow(1));
        }
    }

    ui_form(lbl_w, .handle = &f->node.print) {
        ui_text("Paper", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&f->ui.paper.preset, .w = ui_grow(1));
            ui_item(&f->ui.paper.unit, .w = ui_px(58));
        }
        ui_text("Paper Size", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_text("W", .variant = ui_label_muted);
            ui_item(&f->ui.paper.w, .w = ui_grow(1));
            ui_item(&f->ui.paper.swap, .w = ui_px(ui_ctrl_h));
            ui_text("H", .variant = ui_label_muted);
            ui_item(&f->ui.paper.h, .w = ui_grow(1));
        }
        ui_field("Margin", &f->ui.paper.margin);
    }
}

void panels_grid_form_build(
        struct panels_grid_form *f, struct ui_layout_tree *tree, unit lbl_w)
{
    assert(f && tree);
    f->tree = tree;

    if (f->opts.has_sizing) panels_grid_form_build_sizing(f, lbl_w);

    ui_form(lbl_w) {
        ui_field("Grid Type", &f->ui.kind);
        ui_text("Cell Scale", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&f->ui.cell.scale, .w = ui_grow(1));
            ui_item(&f->ui.unit, .w = ui_px(f->opts.unit_w));
        }
    }

    ui_form(lbl_w, .handle = &f->node.cell_in) {
        ui_text("Cell Size", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&f->ui.cell.in_1);
            ui_item(&f->ui.cell.in_half);
            ui_item(&f->ui.cell.in, .w = ui_grow(1));
        }
    }

    ui_form(lbl_w) {
        ui_text("Resolution", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            if (f->opts.has_sizing) {
                ui_row(.gap = ui_gap_xs, .align = ui_align_center, .handle = &f->node.ppi.grid) {
                    ui_item(&f->ui.ppi.p70);
                    ui_item(&f->ui.ppi.p100);
                    ui_item(&f->ui.ppi.p140);
                }
            }
            ui_row(.gap = ui_gap_xs, .align = ui_align_center, .handle = &f->node.ppi.print) {
                ui_item(&f->ui.ppi.p150);
                ui_item(&f->ui.ppi.p300);
            }
            ui_item(&f->ui.ppi.input, .w = ui_grow(1));
        }
    }

    panels_grid_form_sync_mode_ui(f);
}

void panels_grid_form_set_disabled(struct panels_grid_form *f, bool disabled)
{
    f->disabled = disabled;
    if (f->opts.has_sizing) {
        ui_widget_disabled(&f->ui.mode.grid,    disabled);
        ui_widget_disabled(&f->ui.mode.print,   disabled);
        ui_widget_disabled(&f->ui.grid.w,       disabled);
        ui_widget_disabled(&f->ui.grid.h,       disabled);
        ui_widget_disabled(&f->ui.grid.swap,    disabled);
        ui_widget_disabled(&f->ui.paper.preset, disabled);
        ui_widget_disabled(&f->ui.paper.unit,   disabled);
        ui_widget_disabled(&f->ui.paper.w,      disabled);
        ui_widget_disabled(&f->ui.paper.h,      disabled);
        ui_widget_disabled(&f->ui.paper.swap,   disabled);
        ui_widget_disabled(&f->ui.paper.margin, disabled);
        ui_widget_disabled(&f->ui.ppi.p70,      disabled);
        ui_widget_disabled(&f->ui.ppi.p100,     disabled);
        ui_widget_disabled(&f->ui.ppi.p140,     disabled);
    }
    ui_widget_disabled(&f->ui.kind,         disabled);
    ui_widget_disabled(&f->ui.cell.scale,   disabled);
    ui_widget_disabled(&f->ui.unit,         disabled);
    ui_widget_disabled(&f->ui.cell.in_1,    disabled);
    ui_widget_disabled(&f->ui.cell.in_half, disabled);
    ui_widget_disabled(&f->ui.cell.in,      disabled);
    ui_widget_disabled(&f->ui.ppi.p150,     disabled);
    ui_widget_disabled(&f->ui.ppi.p300,     disabled);
    ui_widget_disabled(&f->ui.ppi.input,    disabled);
}


// -----------------------------------------------------------------------------
// load, read & formatting
// -----------------------------------------------------------------------------

void panels_grid_form_load_preset(
        struct panels_grid_form *f, const struct map_preset_def *p)
{
    assert(f && p);
    f->mode = p->mode;
    f->paper.unit = p->paper.unit;
    f->paper.w_in = p->paper.w_in;
    f->paper.h_in = p->paper.h_in;
    f->paper.margin_in = p->paper.margin_in;

    if (f->opts.has_sizing) {
        ui_input_setf(&f->ui.grid.w, "%u", p->w);
        ui_input_setf(&f->ui.grid.h, "%u", p->h);
        uint64_t pid = (p->paper.id == map_paper_custom)
            ? panels_grid_paper_id_custom
            : (panels_grid_paper_id_custom + (uint64_t) p->paper.id);
        (void) ui_dropdown_select(&f->ui.paper.preset, pid);
        (void) ui_dropdown_select(&f->ui.paper.unit, (uint64_t) p->paper.unit + 1U);
        panels_grid_form_write_paper_inputs(f);
    }

    (void) ui_dropdown_select(&f->ui.kind, (uint64_t) p->kind + 1U);
    (void) ui_dropdown_select(&f->ui.unit, (uint64_t) p->unit + 1U);
    f->unit = p->unit;
    ui_input_setf(&f->ui.cell.scale, "%.9g", p->cell.scale);
    panels_grid_form_set_cell_in(f, p->cell.in);
    ui_input_setf(&f->ui.ppi.input, "%u", p->ppi);

    panels_grid_form_sync_mode_ui(f);
}

void panels_grid_form_sync_grid(
        struct panels_grid_form *f, const struct map_grid *g, bool force_inputs)
{
    assert(f && g);
    (void) ui_dropdown_select(&f->ui.kind, (uint64_t) g->kind + 1U);
    (void) ui_dropdown_select(&f->ui.unit, (uint64_t) g->unit + 1U);
    f->unit = g->unit;

    if (force_inputs) {
        ui_input_setf(&f->ui.cell.scale, "%.9g", g->cell.scale);
        panels_grid_form_set_cell_in(f, g->cell.in);
        ui_input_setf(&f->ui.ppi.input, "%u", g->ppi);
    }
    else {
        (void) ui_input_syncf(&f->ui.cell.scale, "%.9g", g->cell.scale);
        (void) ui_input_syncf(&f->ui.cell.in, "%.9g",
                panels_grid_in_to_unit(g->cell.in, f->paper.unit));
        (void) ui_input_syncf(&f->ui.ppi.input, "%u", g->ppi);
    }
    panels_grid_form_sync_chips(f);
}

void panels_grid_form_revert(
        struct panels_grid_form *f, const struct map_grid *g, uint32_t mask)
{
    if (mask & panels_grid_ev_scale)
        ui_input_setf(&f->ui.cell.scale, "%.9g", g->cell.scale);
    if (mask & panels_grid_ev_cell_in)
        panels_grid_form_set_cell_in(f, g->cell.in);
    if (mask & panels_grid_ev_ppi)
        ui_input_setf(&f->ui.ppi.input, "%u", g->ppi);
    if (mask & (panels_grid_ev_cell_in | panels_grid_ev_ppi))
        panels_grid_form_sync_chips(f);
}

static bool panels_grid_form_read_print(
        struct panels_grid_form *f, struct map_preset_def *p, const char **err_out)
{
    double pw = 0.0, ph = 0.0, margin = 0.0, cell_in = 0.0;
    if (!ui_input_get_f64(&f->ui.paper.w, &pw) || !f64_is_pos(pw) ||
        !ui_input_get_f64(&f->ui.paper.h, &ph) || !f64_is_pos(ph))
    {
        if (err_out) *err_out = "Paper size must be > 0";
        return false;
    }
    if (!ui_input_get_f64(&f->ui.paper.margin, &margin) || !isfinite(margin) || margin < 0.0) {
        if (err_out) *err_out = "Margin must be >= 0";
        return false;
    }
    if (!panels_grid_form_get_cell_in(f, &cell_in)) {
        if (err_out) *err_out = "Cell size must be > 0";
        return false;
    }

    double pw_in = panels_grid_unit_to_in(pw, f->paper.unit);
    double ph_in = panels_grid_unit_to_in(ph, f->paper.unit);
    double m_in  = panels_grid_unit_to_in(margin, f->paper.unit);
    if (panels_grid_paper_matches(p->paper.id, f->paper.w_in, f->paper.h_in) &&
        fabs(pw_in - f->paper.w_in) < 1e-3 && fabs(ph_in - f->paper.h_in) < 1e-3)
    {
        pw_in = f->paper.w_in;
        ph_in = f->paper.h_in;
    }

    uint32_t cw = 0, ch = 0;
    if (!map_paper_fit_cells(pw_in, ph_in, m_in, cell_in, &cw, &ch)) {
        if (err_out) *err_out = "Paper/margin must fit 1..4096 cells";
        return false;
    }
    p->paper.w_in = pw_in;
    p->paper.h_in = ph_in;
    p->paper.margin_in = m_in;
    p->cell.in = cell_in;
    p->w = cw;
    p->h = ch;
    return true;
}

bool panels_grid_form_read_preset(
        struct panels_grid_form *f, struct panels_grid_form_out out)
{
    assert(f);
    if (out.err) *out.err = nullptr;

    uint32_t ppi = 0;
    double scale = 0.0;
    if (!ui_input_get_u32(&f->ui.ppi.input, &ppi) ||
        ppi < map_grid_min_ppi || ppi > map_grid_max_ppi)
    {
        if (out.err) *out.err = "Resolution must be 16..1200";
        return false;
    }
    if (!ui_input_get_f64(&f->ui.cell.scale, &scale) || !f64_is_pos(scale)) {
        if (out.err) *out.err = "Cell scale must be > 0";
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
        .paper = {
            .id = panels_grid_selected_paper(f),
            .unit = f->paper.unit,
            .w_in = f->paper.w_in,
            .h_in = f->paper.h_in,
            .margin_in = f->paper.margin_in,
        },
        .kind = kind,
        .unit = munit,
        .cell = { .in = map_grid_default_cell_in, .scale = scale },
        .ppi = ppi,
    };

    if (f->mode == map_size_grid) {
        uint32_t w = 0, h = 0;
        if (!ui_input_get_u32(&f->ui.grid.w, &w) || w < 1 || w > map_grid_max_dim ||
            !ui_input_get_u32(&f->ui.grid.h, &h) || h < 1 || h > map_grid_max_dim)
        {
            if (out.err) *out.err = "Size must be 1..4096 cells";
            return false;
        }
        p.w = w;
        p.h = h;
        p.paper.id = map_paper_custom;
        p.paper.w_in = (double) p.w;
        p.paper.h_in = (double) p.h;
        p.paper.margin_in = 0.0;
    }
    else if (!panels_grid_form_read_print(f, &p, out.err)) {
        return false;
    }

    struct map_grid g = map_grid_default();
    g.kind = p.kind;
    g.unit = p.unit;
    g.w = p.w;
    g.h = p.h;
    g.ppi = p.ppi;
    g.cell.scale = p.cell.scale;
    g.cell.in = p.cell.in;

    uint32_t px_w = 0, px_h = 0;
    if (!map_grid_valid(&g) || !map_grid_pixel_dim(&g, &px_w, &px_h)) {
        if (out.err) *out.err = "Pixel size exceeds 32768";
        return false;
    }

    if (out.preset) *out.preset = p;
    if (out.grid) *out.grid = g;
    return true;
}

void panels_grid_form_fmt_summary(
        const struct map_grid *g, enum map_size_mode mode,
        enum map_paper_unit paper_unit, struct strbuf *out)
{
    assert(g && out);
    uint32_t px_w = 0, px_h = 0;
    bool ok_px = map_grid_pixel_dim(g, &px_w, &px_h);

    strbuf_setf(out, "%u\xc3\x97%u cells", g->w, g->h);
    if (mode != map_size_grid) {
        double phys_w = (double) g->w * g->cell.in;
        double phys_h = (double) g->h * g->cell.in;
        const char *u = (paper_unit == map_paper_mm) ? "mm" : "in";
        double dw = panels_grid_in_to_unit(phys_w, paper_unit);
        double dh = panels_grid_in_to_unit(phys_h, paper_unit);
        if (paper_unit == map_paper_mm) {
            dw = round(dw);
            dh = round(dh);
        }
        strbuf_fmt(out, " \xc2\xb7 %.4g\xc3\x97%.4g %s", dw, dh, u);
    }
    if (ok_px)
        strbuf_fmt(out, " \xc2\xb7 %u\xc3\x97%u px", px_w, px_h);
}


// -----------------------------------------------------------------------------
// mode switching & input helpers
// -----------------------------------------------------------------------------

static void panels_grid_swap_inputs(struct ui_input *a, struct ui_input *b)
{
    locus_cleanup(strbuf_free) struct strbuf tmp = strbuf_clone(&a->buf);
    ui_input_set_end_str(a, strbuf_str(&b->buf));
    ui_input_set_end_str(b, strbuf_str(&tmp));
}

static uint32_t panels_grid_form_poll_plain(struct ui_input *in)
{
    enum ui_input_ev iev = ui_input_poll(in);
    uint32_t ev = panels_grid_ev_none;
    if (iev & ui_input_ev_changed)   ev |= panels_grid_ev_changed;
    if (iev & ui_input_ev_submitted) ev |= panels_grid_ev_submitted;
    return ev;
}

static uint32_t panels_grid_form_poll_input(
        struct ui_input *in, uint32_t ev_field, uint32_t ev_blur)
{
    enum ui_input_ev iev = ui_input_poll(in);
    uint32_t ev = panels_grid_ev_none;
    if (iev & ui_input_ev_changed)
        ev |= panels_grid_ev_changed | ev_field;
    if (iev & ui_input_ev_submitted)
        ev |= panels_grid_ev_changed | ev_field | panels_grid_ev_submitted | panels_grid_ev_break_coal | ev_blur;
    if (iev & (ui_input_ev_blurred | ui_input_ev_cancelled))
        ev |= panels_grid_ev_break_coal | ev_blur;
    return ev;
}

static void panels_grid_form_switch_mode(
        struct panels_grid_form *f, enum map_size_mode next)
{
    if (f->mode == next) {
        panels_grid_form_sync_mode_ui(f);
        return;
    }

    if (next == map_size_grid) {
        panels_grid_form_read_paper_inputs(f);
        double cin = map_grid_default_cell_in;
        (void) panels_grid_form_get_cell_in(f, &cin);
        uint32_t w = 0, h = 0;
        if (map_paper_fit_cells(f->paper.w_in, f->paper.h_in, f->paper.margin_in, cin, &w, &h)) {
            ui_input_setf(&f->ui.grid.w, "%u", w);
            ui_input_setf(&f->ui.grid.h, "%u", h);
        }
    }
    else {
        uint32_t w = 0, h = 0;
        double cin = map_grid_default_cell_in;
        if (!panels_grid_form_get_cell_in(f, &cin)) {
            cin = map_grid_default_cell_in;
            panels_grid_form_set_cell_in(f, cin);
        }
        if (ui_input_get_u32(&f->ui.grid.w, &w) && w >= 1 && w <= map_grid_max_dim &&
            ui_input_get_u32(&f->ui.grid.h, &h) && h >= 1 && h <= map_grid_max_dim)
        {
            f->paper.w_in = (double) w * cin;
            f->paper.h_in = (double) h * cin;
            f->paper.margin_in = 0.0;
            (void) ui_dropdown_select(&f->ui.paper.preset, panels_grid_paper_id_custom);
            panels_grid_form_write_paper_inputs(f);
        }
    }

    f->mode = next;
    panels_grid_form_sync_mode_ui(f);
}


// -----------------------------------------------------------------------------
// sizing & grid events
// -----------------------------------------------------------------------------

static uint32_t panels_grid_form_event_print(struct panels_grid_form *f)
{
    uint32_t ev = panels_grid_ev_none;

    if (ui_dropdown_event(&f->ui.paper.preset)) {
        panels_grid_form_read_paper_inputs(f);
        enum map_paper_id pid = panels_grid_selected_paper(f);
        const struct map_paper *p = map_paper_get(pid);
        if (p) {
            double cin = map_grid_default_cell_in;
            bool had_cin = panels_grid_form_get_cell_in(f, &cin);
            bool unit_changed = (f->paper.unit != p->unit);
            f->paper.unit = p->unit;
            f->paper.w_in = p->w_in;
            f->paper.h_in = p->h_in;
            (void) ui_dropdown_select(&f->ui.paper.unit, (uint64_t) p->unit + 1U);
            panels_grid_form_write_paper_inputs(f);
            if (unit_changed) {
                panels_grid_form_sync_unit_ui(f);
                if (had_cin) panels_grid_form_set_cell_in(f, cin);
            }
        }
        ev |= panels_grid_ev_changed;
    }

    if (ui_dropdown_event(&f->ui.paper.unit)) {
        panels_grid_form_read_paper_inputs(f);
        double cin = map_grid_default_cell_in;
        bool had_cin = panels_grid_form_get_cell_in(f, &cin);
        uint64_t uid = ui_dropdown_selected(&f->ui.paper.unit);
        enum map_paper_unit next = (uid > 0 && uid <= map_paper_unit_len)
            ? (enum map_paper_unit) (uid - 1U) : map_paper_in;
        if (next != f->paper.unit) {
            f->paper.unit = next;
            panels_grid_form_sync_unit_ui(f);
            panels_grid_form_write_paper_inputs(f);
            if (had_cin) panels_grid_form_set_cell_in(f, cin);
            ev |= panels_grid_ev_changed;
        }
    }

    if (ui_button_event(&f->ui.paper.swap)) {
        panels_grid_form_read_paper_inputs(f);
        f->paper.h_in = locus_xchg(&f->paper.w_in, f->paper.h_in);
        panels_grid_swap_inputs(&f->ui.paper.w, &f->ui.paper.h);
        ev |= panels_grid_ev_changed;
    }

    ev |= panels_grid_form_poll_plain(&f->ui.paper.w);
    ev |= panels_grid_form_poll_plain(&f->ui.paper.h);
    ev |= panels_grid_form_poll_plain(&f->ui.paper.margin);

    double pw = 0.0, ph = 0.0;
    if (ui_input_get_f64(&f->ui.paper.w, &pw) && f64_is_pos(pw) &&
        ui_input_get_f64(&f->ui.paper.h, &ph) && f64_is_pos(ph))
    {
        double pw_in = panels_grid_unit_to_in(pw, f->paper.unit);
        double ph_in = panels_grid_unit_to_in(ph, f->paper.unit);
        enum map_paper_id pid = panels_grid_selected_paper(f);
        if (pid != map_paper_custom && !panels_grid_paper_matches(pid, pw_in, ph_in)) {
            f->paper.w_in = pw_in;
            f->paper.h_in = ph_in;
            (void) ui_dropdown_select(&f->ui.paper.preset, panels_grid_paper_id_custom);
        }
    }
    return ev;
}

static uint32_t panels_grid_form_event_sizing(struct panels_grid_form *f)
{
    uint32_t ev = panels_grid_ev_none;

    if (ui_button_event(&f->ui.mode.grid)) {
        panels_grid_form_switch_mode(f, map_size_grid);
        ev |= panels_grid_ev_changed;
    }
    if (ui_button_event(&f->ui.mode.print)) {
        panels_grid_form_switch_mode(f, map_size_print);
        ev |= panels_grid_ev_changed;
    }

    if (f->mode == map_size_grid) {
        if (ui_button_event(&f->ui.grid.swap)) {
            panels_grid_swap_inputs(&f->ui.grid.w, &f->ui.grid.h);
            ev |= panels_grid_ev_changed;
        }
        ev |= panels_grid_form_poll_plain(&f->ui.grid.w);
        ev |= panels_grid_form_poll_plain(&f->ui.grid.h);
        return ev;
    }

    return ev | panels_grid_form_event_print(f);
}

static bool panels_grid_form_event_cell_chips(struct panels_grid_form *f)
{
    bool chip = false;
    if (ui_button_event(&f->ui.cell.in_1)) {
        ui_input_set_end(&f->ui.cell.in, (f->paper.unit == map_paper_mm) ? "25" : "1");
        chip = true;
    }
    if (ui_button_event(&f->ui.cell.in_half)) {
        ui_input_set_end(&f->ui.cell.in, (f->paper.unit == map_paper_mm) ? "12.5" : "0.5");
        chip = true;
    }
    if (chip && ui_focus_element() == &f->ui.cell.in.w)
        ui_widget_deactivate(&f->ui.cell.in.w);
    return chip;
}

static bool panels_grid_form_event_ppi_chips(struct panels_grid_form *f, bool is_print)
{
    bool chip = false;
    if (f->opts.has_sizing && !is_print) {
        if (ui_button_event(&f->ui.ppi.p70))  { ui_input_set_end(&f->ui.ppi.input, "70");  chip = true; }
        if (ui_button_event(&f->ui.ppi.p100)) { ui_input_set_end(&f->ui.ppi.input, "100"); chip = true; }
        if (ui_button_event(&f->ui.ppi.p140)) { ui_input_set_end(&f->ui.ppi.input, "140"); chip = true; }
    }
    else {
        if (ui_button_event(&f->ui.ppi.p150)) { ui_input_set_end(&f->ui.ppi.input, "150"); chip = true; }
        if (ui_button_event(&f->ui.ppi.p300)) { ui_input_set_end(&f->ui.ppi.input, "300"); chip = true; }
    }
    if (chip && ui_focus_element() == &f->ui.ppi.input.w)
        ui_widget_deactivate(&f->ui.ppi.input.w);
    return chip;
}

uint32_t panels_grid_form_event(struct panels_grid_form *f)
{
    assert(f);
    if (f->disabled) return panels_grid_ev_none;

    uint32_t ev = f->opts.has_sizing ? panels_grid_form_event_sizing(f) : panels_grid_ev_none;

    if (ui_dropdown_event(&f->ui.kind))
        ev |= panels_grid_ev_changed | panels_grid_ev_kind | panels_grid_ev_discrete;
    if (ui_dropdown_event(&f->ui.unit)) {
        uint64_t uid = ui_dropdown_selected(&f->ui.unit);
        enum map_unit next = (uid > 0 && uid <= map_unit_len)
            ? (enum map_unit) (uid - 1U) : map_unit_ft;
        if (next != f->unit) {
            double scale = 0.0;
            if (ui_input_get_f64(&f->ui.cell.scale, &scale) && f64_is_pos(scale)) {
                double conv = map_unit_convert(scale, f->unit, next);
                double r = round(conv * 1000.0) / 1000.0;
                if (fabs(conv - r) <= 1e-6 * locus_max(1.0, fabs(conv))) conv = r;
                if (f64_is_pos(conv)) ui_input_setf(&f->ui.cell.scale, "%.6g", conv);
            }
            f->unit = next;
        }
        ev |= panels_grid_ev_changed | panels_grid_ev_unit | panels_grid_ev_discrete;
    }

    bool is_print = (!f->opts.has_sizing) || (f->mode == map_size_print);
    bool cell_chip = is_print && panels_grid_form_event_cell_chips(f);
    if (cell_chip)
        ev |= panels_grid_ev_changed | panels_grid_ev_cell_in | panels_grid_ev_discrete | panels_grid_ev_break_coal;

    bool ppi_chip = panels_grid_form_event_ppi_chips(f, is_print);
    if (ppi_chip)
        ev |= panels_grid_ev_changed | panels_grid_ev_ppi | panels_grid_ev_discrete | panels_grid_ev_break_coal;

    ev |= panels_grid_form_poll_input(&f->ui.cell.scale, panels_grid_ev_scale, panels_grid_ev_blur_scale);
    if (is_print && !cell_chip)
        ev |= panels_grid_form_poll_input(&f->ui.cell.in, panels_grid_ev_cell_in, panels_grid_ev_blur_in);
    if (!ppi_chip)
        ev |= panels_grid_form_poll_input(&f->ui.ppi.input, panels_grid_ev_ppi, panels_grid_ev_blur_ppi);

    panels_grid_form_sync_chips(f);
    return ev;
}
