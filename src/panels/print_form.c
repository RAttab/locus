/* print_form.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared dropdown tables & unit helpers
// -----------------------------------------------------------------------------

static const struct ui_dropdown_item panels_print_scope_items[io_print_scope_len] = {
    { .id = io_print_active_level + 1U, .text = "Active Level" },
    { .id = io_print_all_levels + 1U,   .text = "All Levels"   },
};

static const struct ui_dropdown_item panels_print_format_items[] = {
    { .id = image_format_png,  .text = "PNG"  },
    { .id = image_format_webp, .text = "WebP" },
    { .id = image_format_jpeg, .text = "JPEG" },
};

static const struct ui_dropdown_item panels_print_paper_items[] = {
    { .id = map_paper_ansi_c + 1U,  .text = "ANSI C 18\xc3\x97" "24\"" },
    { .id = map_paper_ansi_d + 1U,  .text = "ANSI D 24\xc3\x97" "36\"" },
    { .id = map_paper_ansi_e + 1U,  .text = "ANSI E 36\xc3\x97" "48\"" },
    { .id = map_paper_a4 + 1U,      .text = "A4"                  },
    { .id = map_paper_a3 + 1U,      .text = "A3"                  },
    { .id = map_paper_a2 + 1U,      .text = "A2"                  },
    { .id = map_paper_a1 + 1U,      .text = "A1"                  },
    { .id = map_paper_letter + 1U,  .text = "Letter"              },
    { .id = map_paper_tabloid + 1U, .text = "Tabloid"             },
    { .id = map_paper_custom + 1U,  .text = "Custom"              },
};

static const struct ui_dropdown_item panels_print_orient_items[io_print_orient_len] = {
    { .id = io_print_portrait + 1U,  .text = "Portrait"  },
    { .id = io_print_landscape + 1U, .text = "Landscape" },
};

const char *panels_print_format_str(enum image_format fmt)
{
    switch (fmt)
    {
    case image_format_png:  { return "PNG";  }
    case image_format_webp: { return "WebP"; }
    case image_format_jpeg: { return "JPEG"; }
    default:                { return "PNG";  }
    }
}

static double panels_print_in_to_unit(double inches, enum map_unit_system sys)
{
    double v = (sys == map_units_metric) ? (inches * map_mm_per_in) : inches;
    double r = round(v * 1000.0) / 1000.0;
    if (fabs(v - r) < 1e-6) v = r;
    return (v == 0.0) ? 0.0 : v;
}

static double panels_print_unit_to_in(double val, enum map_unit_system sys)
{
    double v = (sys == map_units_metric) ? (val / map_mm_per_in) : val;
    return (v == 0.0) ? 0.0 : v;
}

static enum image_format panels_print_selected_format(const struct panels_print_form *f)
{
    uint64_t id = ui_dropdown_selected(&f->ui.format);
    if (id == image_format_webp || id == image_format_jpeg)
        return (enum image_format) id;
    return image_format_png;
}

static enum map_paper_id panels_print_selected_paper(const struct panels_print_form *f)
{
    uint64_t id = ui_dropdown_selected(&f->ui.tile.paper);
    if (id > 0 && id <= map_paper_len) return (enum map_paper_id) (id - 1U);
    return map_paper_letter;
}


// -----------------------------------------------------------------------------
// sync helpers
// -----------------------------------------------------------------------------

static void panels_print_form_write_len(
        struct ui_input *in, double inches, enum map_unit_system sys);

static void panels_print_form_sync_chips(struct panels_print_form *f)
{
    bool cell_match = ui_button_checked(&f->ui.cell.match);
    double val = 0.0;
    bool ok = !cell_match && ui_input_get_f64(&f->ui.cell.in, &val) && f64_is_pos(val);
    if (f->units == map_units_metric) {
        ui_button_set_checked(&f->ui.cell.in_1,    ok && fabs(val - 25.0) < 1e-4);
        ui_button_set_checked(&f->ui.cell.in_half, ok && fabs(val - 12.5) < 1e-4);
    }
    else {
        ui_button_set_checked(&f->ui.cell.in_1,    ok && fabs(val - 1.0) < 1e-6);
        ui_button_set_checked(&f->ui.cell.in_half, ok && fabs(val - 0.5) < 1e-6);
    }
}

static void panels_print_form_sync_scale_ui(struct panels_print_form *f)
{
    bool ppi_match = ui_button_checked(&f->ui.ppi.match);
    if (ppi_match) {
        if (f->map_scale.has && f->map_scale.ppi > 0)
            ui_input_setf(&f->ui.ppi.input, "%u", f->map_scale.ppi);
        else
            ui_input_clear(&f->ui.ppi.input);
    }
    ui_widget_disabled(&f->ui.ppi.input, f->disabled || ppi_match);

    bool cell_match = ui_button_checked(&f->ui.cell.match);
    if (cell_match) {
        if (f->map_scale.has && f64_is_pos(f->map_scale.cell_in))
            panels_print_form_write_len(&f->ui.cell.in, f->map_scale.cell_in, f->units);
        else
            ui_input_clear(&f->ui.cell.in);
    }
    ui_widget_disabled(&f->ui.cell.in, f->disabled || cell_match);
    panels_print_form_sync_chips(f);
}

static void panels_print_form_sync_unit_ui(struct panels_print_form *f)
{
    bool is_mm = (f->units == map_units_metric);
    const char *len_u = is_mm ? "mm" : "in";
    ui_input_set_suffix(&f->ui.cell.in,        len_u);
    ui_input_set_suffix(&f->ui.tile.custom.w, len_u);
    ui_input_set_suffix(&f->ui.tile.custom.h, len_u);
    ui_input_set_suffix(&f->ui.tile.margin,   len_u);
    ui_input_set_suffix(&f->ui.tile.overlap,  len_u);
    strbuf_set_cstr(ui_set(&f->ui.cell.in_1),    is_mm ? "25mm"   : "1.0\"");
    strbuf_set_cstr(ui_set(&f->ui.cell.in_half), is_mm ? "12.5mm" : "0.5\"");
    if (f->tree) ui_layout_tree_dirty(f->tree);
}

static void panels_print_form_sync_visibility(struct panels_print_form *f)
{
    enum image_format fmt = panels_print_selected_format(f);
    bool is_webp = (fmt == image_format_webp);
    bool show_quality = (fmt != image_format_png);
    bool lossless = is_webp && ui_button_checked(&f->ui.lossless);
    bool tiled = ui_checkbox_checked(&f->ui.tile.enabled);
    bool is_custom = tiled && (panels_print_selected_paper(f) == map_paper_custom);

    if (f->tree) {
        ui_node_visible(f->tree, f->node.quality,  show_quality);
        ui_node_visible(f->tree, f->node.lossless, is_webp);
        ui_node_visible(f->tree, f->node.tile,     tiled);
        ui_node_visible(f->tree, f->node.custom,   is_custom);
    }

    ui_widget_disabled(&f->ui.quality, f->disabled || !show_quality || lossless);
    ui_widget_disabled(&f->ui.lossless, f->disabled || !is_webp);
}

static void panels_print_form_write_len(
        struct ui_input *in, double inches, enum map_unit_system sys)
{
    ui_input_setf(in, "%.9g", panels_print_in_to_unit(inches, sys));
}

static bool panels_print_form_read_len(
        const struct ui_input *in, enum map_unit_system sys, double *out_in)
{
    double v = 0.0;
    if (!ui_input_get_f64(in, &v) || !isfinite(v)) return false;
    *out_in = panels_print_unit_to_in(v, sys);
    return isfinite(*out_in);
}


// -----------------------------------------------------------------------------
// init & layout build
// -----------------------------------------------------------------------------

void panels_print_form_init(struct panels_print_form *f, enum map_unit_system units)
{
    assert(f);
    *f = (struct panels_print_form) {
        .units = units,
        .prev_paper = map_paper_letter,
        .node = {
            .quality  = ui_node_nil,
            .lossless = ui_node_nil,
            .tile     = ui_node_nil,
            .custom   = ui_node_nil,
        },
        .ui = {
            .scope    = ui_dropdown(.items = panels_print_scope_items, .len = array_len(panels_print_scope_items), .selected = io_print_active_level + 1U, .id = "scope"),
            .format   = ui_dropdown(.items = panels_print_format_items, .len = array_len(panels_print_format_items), .selected = image_format_png, .id = "format"),
            .quality  = ui_slider(.value = (double) io_print_def_quality, .min = (double) io_print_min_quality, .max = 100.0, .step = 1.0, .precision = 0, .id = "quality"),
            .lossless = ui_button(.text = "Lossless", .toggle = true, .id = "lossless", .tooltip = "Lossless WebP compression"),
            .ppi = {
                .input = ui_input(.placeholder = "From map", .mono = true, .max_len = 8, .suffix = "PPI", .id = "ppi"),
                .match = ui_button(.text = "Match Map", .toggle = true, .id = "ppi_match", .tooltip = "Use active map's resolution"),
            },
            .cell = {
                .in      = ui_input(.placeholder = "From map", .mono = true, .max_len = 16, .suffix = "in", .id = "cell_in"),
                .match   = ui_button(.text = "Match Map", .toggle = true, .id = "cell_match", .tooltip = "Use active map's cell size"),
                .in_1    = ui_button(.str = ui_str_buf_new(8), .toggle = true, .id = "cell_1"),
                .in_half = ui_button(.str = ui_str_buf_new(8), .toggle = true, .id = "cell_half"),
            },
            .show = {
                .grid      = ui_checkbox(.text = "Grid",             .checked = true,  .id = "show_grid"),
                .lighting  = ui_checkbox(.text = "Lighting",         .checked = true,  .id = "show_lighting"),
                .non_print = ui_checkbox(.text = "Non-Print Layers", .checked = false, .id = "show_non_print"),
            },
            .tile = {
                .enabled    = ui_checkbox(.text = "Split into Print Sheets", .id = "tile_en"),
                .paper      = ui_dropdown(.items = panels_print_paper_items, .len = array_len(panels_print_paper_items), .selected = map_paper_letter + 1U, .id = "paper"),
                .orient     = ui_dropdown(.items = panels_print_orient_items, .len = array_len(panels_print_orient_items), .selected = io_print_portrait + 1U, .id = "orient"),
                .custom     = {
                    .w = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = "custom_w"),
                    .h = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = "custom_h"),
                },
                .margin     = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = "margin"),
                .overlap    = ui_input(.mono = true, .max_len = 16, .suffix = "in", .id = "overlap"),
                .crop_marks = ui_checkbox(.text = "Crop & Alignment Marks", .checked = true, .id = "crop_marks"),
            },
            .max_mb = ui_input(.placeholder = "0", .mono = true, .max_len = 16, .suffix = "MB", .id = "max_mb"),
        },
    };
    panels_print_form_sync_unit_ui(f);
}

void panels_print_form_build(
        struct panels_print_form *f, struct ui_layout_tree *tree, unit lbl_w)
{
    assert(f && tree);
    f->tree = tree;

    ui_header("Output");
    ui_form(lbl_w) {
        ui_field("Scope",  &f->ui.scope);
        ui_field("Format", &f->ui.format);
    }
    ui_form(lbl_w, .hidden = true, .handle = &f->node.quality) {
        ui_text("Quality", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_row(.hidden = true, .handle = &f->node.lossless) {
                ui_item(&f->ui.lossless);
            }
            ui_item(&f->ui.quality, .w = ui_grow(1));
        }
    }

    ui_rule();
    ui_header("Scale & Content");
    ui_form(lbl_w) {
        ui_text("Resolution", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&f->ui.ppi.match);
            ui_item(&f->ui.ppi.input, .w = ui_grow(1));
        }
        ui_text("Cell Size", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&f->ui.cell.match);
            ui_item(&f->ui.cell.in_1);
            ui_item(&f->ui.cell.in_half);
            ui_item(&f->ui.cell.in, .w = ui_grow(1));
        }
        ui_text("Include", .variant = ui_label_small);
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
            ui_item(&f->ui.show.grid);
            ui_item(&f->ui.show.lighting);
            ui_item(&f->ui.show.non_print);
        }
    }

    ui_rule();
    ui_header("Print Tiling");
    ui_item(&f->ui.tile.enabled);
    ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .hidden = true, .handle = &f->node.tile) {
        ui_form(lbl_w) {
            ui_field("Paper",       &f->ui.tile.paper);
            ui_field("Orientation", &f->ui.tile.orient);
        }
        ui_form(lbl_w, .hidden = true, .handle = &f->node.custom) {
            ui_text("Custom Size", .variant = ui_label_small);
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_text("W", .variant = ui_label_muted);
                ui_item(&f->ui.tile.custom.w, .w = ui_grow(1));
                ui_text("H", .variant = ui_label_muted);
                ui_item(&f->ui.tile.custom.h, .w = ui_grow(1));
            }
        }
        ui_form(lbl_w) {
            ui_field("Margin",  &f->ui.tile.margin);
            ui_field("Overlap", &f->ui.tile.overlap);
            ui_text("", .variant = ui_label_small);
            ui_item(&f->ui.tile.crop_marks);
        }
    }

    ui_rule();
    ui_header("File Size Cap");
    ui_form(lbl_w) {
        ui_field("Max Size", &f->ui.max_mb);
    }

    panels_print_form_sync_visibility(f);
    panels_print_form_sync_scale_ui(f);
}


// -----------------------------------------------------------------------------
// load, read, disable & events
// -----------------------------------------------------------------------------

void panels_print_form_set_disabled(struct panels_print_form *f, bool disabled)
{
    f->disabled = disabled;
    struct ui_widget *widgets[] = {
        &f->ui.scope.w,
        &f->ui.format.w,
        &f->ui.quality.w,
        &f->ui.lossless.w,
        &f->ui.ppi.input.w,
        &f->ui.ppi.match.w,
        &f->ui.cell.in.w,
        &f->ui.cell.match.w,
        &f->ui.cell.in_1.w,
        &f->ui.cell.in_half.w,
        &f->ui.show.grid.w,
        &f->ui.show.lighting.w,
        &f->ui.show.non_print.w,
        &f->ui.tile.enabled.w,
        &f->ui.tile.paper.w,
        &f->ui.tile.orient.w,
        &f->ui.tile.custom.w.w,
        &f->ui.tile.custom.h.w,
        &f->ui.tile.margin.w,
        &f->ui.tile.overlap.w,
        &f->ui.tile.crop_marks.w,
        &f->ui.max_mb.w,
    };
    for (size_t i = 0; i < array_len(widgets); ++i)
        ui_widget_disabled(widgets[i], disabled);
    panels_print_form_sync_visibility(f);
    panels_print_form_sync_scale_ui(f);
}

void panels_print_form_set_map_scale(
        struct panels_print_form *f, uint32_t ppi, double cell_in)
{
    assert(f);
    f->map_scale.ppi = ppi;
    f->map_scale.cell_in = cell_in;
    f->map_scale.has = (ppi > 0 && f64_is_pos(cell_in));
    panels_print_form_sync_scale_ui(f);
}

void panels_print_form_set_units(
        struct panels_print_form *f, enum map_unit_system units)
{
    if (f->units == units) return;
    enum map_unit_system old_units = f->units;
    struct ui_input *inputs[] = {
        &f->ui.tile.custom.w,
        &f->ui.tile.custom.h,
        &f->ui.tile.margin,
        &f->ui.tile.overlap,
    };

    f->units = units;
    panels_print_form_sync_unit_ui(f);

    if (!ui_button_checked(&f->ui.cell.match)) {
        struct str s = str_trim(ui_input_str(&f->ui.cell.in));
        double inches = 0.0;
        if (s.len && panels_print_form_read_len(&f->ui.cell.in, old_units, &inches))
            panels_print_form_write_len(&f->ui.cell.in, inches, units);
    }

    for (size_t i = 0; i < array_len(inputs); ++i) {
        struct str s = str_trim(ui_input_str(inputs[i]));
        double inches = 0.0;
        if (!s.len || !panels_print_form_read_len(inputs[i], old_units, &inches))
            continue;
        panels_print_form_write_len(inputs[i], inches, units);
    }
    panels_print_form_sync_scale_ui(f);
}

void panels_print_form_load(
        struct panels_print_form *f, const struct io_print_opts *opts)
{
    assert(f && opts);
    (void) ui_dropdown_select(&f->ui.scope, (uint64_t) opts->scope + 1U);
    (void) ui_dropdown_select(&f->ui.format, (uint64_t) opts->format);
    uint8_t q = opts->quality
        ? locus_bound(opts->quality, io_print_min_quality, (uint8_t) 100)
        : io_print_def_quality;
    ui_slider_set(&f->ui.quality, (double) q);
    ui_button_set_checked(&f->ui.lossless, opts->lossless);

    bool ppi_match = (opts->ppi == 0);
    ui_button_set_checked(&f->ui.ppi.match, ppi_match);
    if (!ppi_match) ui_input_setf(&f->ui.ppi.input, "%u", opts->ppi);

    bool cell_match = (opts->cell_in <= 0.0);
    ui_button_set_checked(&f->ui.cell.match, cell_match);
    if (!cell_match) panels_print_form_write_len(&f->ui.cell.in, opts->cell_in, f->units);

    ui_checkbox_set_checked(&f->ui.show.grid,      opts->show.grid);
    ui_checkbox_set_checked(&f->ui.show.lighting,  opts->show.lighting);
    ui_checkbox_set_checked(&f->ui.show.non_print, opts->show.non_print);

    ui_checkbox_set_checked(&f->ui.tile.enabled,    opts->tile.enabled);
    (void) ui_dropdown_select(&f->ui.tile.paper,  (uint64_t) opts->tile.paper + 1U);
    (void) ui_dropdown_select(&f->ui.tile.orient, (uint64_t) opts->tile.orient + 1U);
    f->prev_paper = opts->tile.paper;

    double cw = f64_is_pos(opts->tile.custom.w_in) ? opts->tile.custom.w_in : 8.5;
    double ch = f64_is_pos(opts->tile.custom.h_in) ? opts->tile.custom.h_in : 11.0;
    panels_print_form_write_len(&f->ui.tile.custom.w, cw, f->units);
    panels_print_form_write_len(&f->ui.tile.custom.h, ch, f->units);
    panels_print_form_write_len(&f->ui.tile.margin,  opts->tile.margin_in,  f->units);
    panels_print_form_write_len(&f->ui.tile.overlap, opts->tile.overlap_in, f->units);
    ui_checkbox_set_checked(&f->ui.tile.crop_marks, opts->tile.crop_marks);

    if (opts->size_cap_bytes > 0) {
        double mb = (double) opts->size_cap_bytes / (1024.0 * 1024.0);
        ui_input_setf(&f->ui.max_mb, "%.9g", mb);
    }
    else {
        ui_input_set(&f->ui.max_mb, "0");
    }

    panels_print_form_sync_visibility(f);
    panels_print_form_sync_scale_ui(f);
}

static bool panels_print_form_read_scale(
        const struct panels_print_form *f, struct panels_print_form_out out)
{
    if (ui_button_checked(&f->ui.ppi.match)) {
        out.opts->ppi = 0;
    }
    else {
        uint32_t ppi = 0;
        if (!ui_input_get_u32(&f->ui.ppi.input, &ppi) ||
            ppi < map_grid_min_ppi || ppi > map_grid_max_ppi)
        {
            if (out.err) *out.err = "PPI must be 16..1200";
            return false;
        }
        out.opts->ppi = ppi;
    }

    if (ui_button_checked(&f->ui.cell.match)) {
        out.opts->cell_in = 0.0;
    }
    else {
        double cin = 0.0;
        if (!panels_print_form_read_len(&f->ui.cell.in, f->units, &cin) ||
            !f64_is_pos(cin) || cin > 100.0)
        {
            if (out.err) *out.err = "Cell size must be positive";
            return false;
        }
        out.opts->cell_in = cin;
    }
    return true;
}

static bool panels_print_form_read_tile(
        const struct panels_print_form *f, struct panels_print_form_out out)
{
    out.opts->tile.enabled = ui_checkbox_checked(&f->ui.tile.enabled);
    out.opts->tile.paper = panels_print_selected_paper(f);
    uint64_t or_id = ui_dropdown_selected(&f->ui.tile.orient);
    out.opts->tile.orient = (or_id > 0 && or_id <= io_print_orient_len)
        ? (enum io_print_orient) (or_id - 1U) : io_print_portrait;
    out.opts->tile.crop_marks = ui_checkbox_checked(&f->ui.tile.crop_marks);

    double cw = 8.5, ch = 11.0;
    if (panels_print_form_read_len(&f->ui.tile.custom.w, f->units, &cw) &&
        f64_is_pos(cw) && cw <= 200.0)
    {
        out.opts->tile.custom.w_in = cw;
    }
    else if (out.opts->tile.enabled && out.opts->tile.paper == map_paper_custom) {
        if (out.err) *out.err = "Custom paper width must be 0..200 in";
        return false;
    }
    if (panels_print_form_read_len(&f->ui.tile.custom.h, f->units, &ch) &&
        f64_is_pos(ch) && ch <= 200.0)
    {
        out.opts->tile.custom.h_in = ch;
    }
    else if (out.opts->tile.enabled && out.opts->tile.paper == map_paper_custom) {
        if (out.err) *out.err = "Custom paper height must be 0..200 in";
        return false;
    }

    double margin = 0.25, overlap = 0.25;
    if (panels_print_form_read_len(&f->ui.tile.margin, f->units, &margin) &&
        margin >= 0.0 && margin <= io_print_max_margin_in)
    {
        out.opts->tile.margin_in = margin;
    }
    else if (out.opts->tile.enabled) {
        if (out.err) *out.err = (f->units == map_units_metric)
            ? "Margin must be 0..50.8 mm" : "Margin must be 0..2.0 in";
        return false;
    }

    if (panels_print_form_read_len(&f->ui.tile.overlap, f->units, &overlap) &&
        overlap >= 0.0 && overlap <= io_print_max_overlap_in)
    {
        out.opts->tile.overlap_in = overlap;
    }
    else if (out.opts->tile.enabled) {
        if (out.err) *out.err = (f->units == map_units_metric)
            ? "Overlap must be 0..50.8 mm" : "Overlap must be 0..2.0 in";
        return false;
    }

    return true;
}

bool panels_print_form_read(
        const struct panels_print_form *f, struct panels_print_form_out out)
{
    assert(f);
    if (out.err) *out.err = nullptr;
    struct io_print_opts res = io_print_opts_default();

    uint64_t sc_id = ui_dropdown_selected(&f->ui.scope);
    res.scope = (sc_id > 0 && sc_id <= io_print_scope_len)
        ? (enum io_print_scope) (sc_id - 1U) : io_print_active_level;
    res.format = panels_print_selected_format(f);
    res.quality = (uint8_t) locus_bound(
            ui_slider_u32(&f->ui.quality), (uint32_t) io_print_min_quality, 100U);
    res.lossless = (res.format == image_format_webp) && ui_button_checked(&f->ui.lossless);

    res.show.grid      = ui_checkbox_checked(&f->ui.show.grid);
    res.show.lighting  = ui_checkbox_checked(&f->ui.show.lighting);
    res.show.non_print = ui_checkbox_checked(&f->ui.show.non_print);

    struct panels_print_form_out tmp_out = { .opts = &res, .err = out.err };
    if (!panels_print_form_read_scale(f, tmp_out)) return false;
    if (!panels_print_form_read_tile(f, tmp_out))  return false;

    struct str cap_s = str_trim(ui_input_str(&f->ui.max_mb));
    if (!cap_s.len) {
        res.size_cap_bytes = 0;
    }
    else {
        double mb = 0.0;
        if (!ui_input_get_f64(&f->ui.max_mb, &mb) || !isfinite(mb) ||
            mb < 0.0 || mb > 1048576.0)
        {
            if (out.err) *out.err = "Max MB must be >= 0";
            return false;
        }
        res.size_cap_bytes = (mb > 0.0) ? (uint64_t) llround(mb * 1024.0 * 1024.0) : 0ULL;
    }

    if (!io_print_opts_valid(&res)) {
        if (out.err) *out.err = "Paper trim area too small for margin";
        return false;
    }

    if (out.opts) *out.opts = res;
    return true;
}

static uint32_t panels_print_form_poll_input(struct ui_input *in)
{
    enum ui_input_ev iev = ui_input_poll(in);
    uint32_t ev = panels_print_ev_none;
    if (iev & ui_input_ev_changed)   ev |= panels_print_ev_changed;
    if (iev & ui_input_ev_submitted) ev |= panels_print_ev_changed | panels_print_ev_submitted;
    return ev;
}

static void panels_print_form_focus_override(struct ui_input *in, bool match_on)
{
    if (match_on) {
        if (ui_focus_element() == &in->w) ui_widget_deactivate(&in->w);
        return;
    }
    ui_widget_enable(in);
    ui_input_focus(in);
    ui_input_select_all(in);
}

uint32_t panels_print_form_event(struct panels_print_form *f)
{
    assert(f);
    if (f->disabled) return panels_print_ev_none;

    uint32_t ev = panels_print_ev_none;
    bool vis_dirty = false;

    if (ui_dropdown_event(&f->ui.scope))  ev |= panels_print_ev_changed | panels_print_ev_discrete;
    if (ui_dropdown_event(&f->ui.format)) { ev |= panels_print_ev_changed | panels_print_ev_discrete; vis_dirty = true; }
    if (ui_slider_event(&f->ui.quality))  ev |= panels_print_ev_changed;
    if (ui_button_event(&f->ui.lossless)) { ev |= panels_print_ev_changed | panels_print_ev_discrete; vis_dirty = true; }

    bool scale_dirty = false;
    if (ui_button_event(&f->ui.ppi.match)) {
        bool on = ui_button_checked(&f->ui.ppi.match);
        if (!on && str_trim(ui_input_str(&f->ui.ppi.input)).len == 0) {
            uint32_t def_ppi = (f->map_scale.has && f->map_scale.ppi > 0)
                ? f->map_scale.ppi : map_grid_default_ppi;
            ui_input_setf(&f->ui.ppi.input, "%u", def_ppi);
        }
        panels_print_form_focus_override(&f->ui.ppi.input, on);
        scale_dirty = true;
        ev |= panels_print_ev_changed | panels_print_ev_discrete;
    }
    else if (!ui_button_checked(&f->ui.ppi.match)) {
        ev |= panels_print_form_poll_input(&f->ui.ppi.input);
    }

    bool cell_chip = false;
    if (ui_button_event(&f->ui.cell.match)) {
        bool on = ui_button_checked(&f->ui.cell.match);
        if (!on && str_trim(ui_input_str(&f->ui.cell.in)).len == 0) {
            double def_cin = (f->map_scale.has && f64_is_pos(f->map_scale.cell_in))
                ? f->map_scale.cell_in : map_unit_system_cell_in(f->units);
            panels_print_form_write_len(&f->ui.cell.in, def_cin, f->units);
        }
        panels_print_form_focus_override(&f->ui.cell.in, on);
        scale_dirty = true;
        ev |= panels_print_ev_changed | panels_print_ev_discrete;
    }
    if (ui_button_event(&f->ui.cell.in_1)) {
        ui_button_set_checked(&f->ui.cell.match, false);
        ui_widget_enable(&f->ui.cell.in);
        ui_input_set_end(&f->ui.cell.in, (f->units == map_units_metric) ? "25" : "1");
        cell_chip = true;
    }
    if (ui_button_event(&f->ui.cell.in_half)) {
        ui_button_set_checked(&f->ui.cell.match, false);
        ui_widget_enable(&f->ui.cell.in);
        ui_input_set_end(&f->ui.cell.in, (f->units == map_units_metric) ? "12.5" : "0.5");
        cell_chip = true;
    }
    if (cell_chip) {
        if (ui_focus_element() == &f->ui.cell.in.w)
            ui_widget_deactivate(&f->ui.cell.in.w);
        scale_dirty = true;
        ev |= panels_print_ev_changed | panels_print_ev_discrete;
    }
    else if (!ui_button_checked(&f->ui.cell.match)) {
        ev |= panels_print_form_poll_input(&f->ui.cell.in);
    }
    if (ui_checkbox_event(&f->ui.show.grid))      ev |= panels_print_ev_changed | panels_print_ev_discrete;
    if (ui_checkbox_event(&f->ui.show.lighting))  ev |= panels_print_ev_changed | panels_print_ev_discrete;
    if (ui_checkbox_event(&f->ui.show.non_print)) ev |= panels_print_ev_changed | panels_print_ev_discrete;

    if (ui_checkbox_event(&f->ui.tile.enabled)) {
        ev |= panels_print_ev_changed | panels_print_ev_discrete;
        vis_dirty = true;
    }
    if (ui_dropdown_event(&f->ui.tile.paper)) {
        enum map_paper_id next = panels_print_selected_paper(f);
        if (next == map_paper_custom && f->prev_paper != map_paper_custom) {
            const struct map_paper *p = map_paper_get(f->prev_paper);
            if (p) {
                panels_print_form_write_len(&f->ui.tile.custom.w, p->w_in, f->units);
                panels_print_form_write_len(&f->ui.tile.custom.h, p->h_in, f->units);
            }
        }
        f->prev_paper = next;
        ev |= panels_print_ev_changed | panels_print_ev_discrete;
        vis_dirty = true;
    }
    if (ui_dropdown_event(&f->ui.tile.orient))     ev |= panels_print_ev_changed | panels_print_ev_discrete;
    if (ui_checkbox_event(&f->ui.tile.crop_marks)) ev |= panels_print_ev_changed | panels_print_ev_discrete;

    ev |= panels_print_form_poll_input(&f->ui.tile.custom.w);
    ev |= panels_print_form_poll_input(&f->ui.tile.custom.h);
    ev |= panels_print_form_poll_input(&f->ui.tile.margin);
    ev |= panels_print_form_poll_input(&f->ui.tile.overlap);
    ev |= panels_print_form_poll_input(&f->ui.max_mb);

    if (vis_dirty) panels_print_form_sync_visibility(f);
    if (scale_dirty) panels_print_form_sync_scale_ui(f);
    else panels_print_form_sync_chips(f);
    return ev;
}
