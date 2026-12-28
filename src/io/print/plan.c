/* plan.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// options & paper helpers
// -----------------------------------------------------------------------------

static bool io_print_f64_near(double a, double b)
{
    return fabs(a - b) <= 1e-6 * fmax(1.0, fmax(fabs(a), fabs(b)));
}

static bool io_print_paper_dim(
        const struct io_print_opts *opts, double *out_w_in, double *out_h_in)
{
    double pw = 0.0, ph = 0.0;
    if (opts->tile.paper == map_paper_custom) {
        pw = opts->tile.custom.w_in;
        ph = opts->tile.custom.h_in;
    }
    else {
        const struct map_paper *p = map_paper_get(opts->tile.paper);
        if (!p) return false;
        pw = p->w_in;
        ph = p->h_in;
    }
    if (!f64_is_pos(pw) || !f64_is_pos(ph)) return false;

    if (opts->tile.orient == io_print_landscape && pw < ph) {
        double tmp = pw;
        pw = ph;
        ph = tmp;
    }
    *out_w_in = pw;
    *out_h_in = ph;
    return true;
}

struct io_print_opts io_print_opts_default(void)
{
    return (struct io_print_opts) {
        .format = image_format_png,
        .quality = io_print_def_quality,
        .lossless = false,
        .scope = io_print_active_level,
        .ppi = 0,
        .cell_in = 0.0,
        .show = { .grid = true, .lighting = true, .non_print = false },
        .tile = {
            .enabled = false,
            .paper = map_paper_letter,
            .orient = io_print_portrait,
            .custom = { .w_in = 8.5, .h_in = 11.0 },
            .margin_in = 0.25,
            .overlap_in = 0.25,
            .crop_marks = true,
        },
        .size_cap_bytes = 0,
    };
}

bool io_print_opts_valid(const struct io_print_opts *opts)
{
    if (!opts) return false;
    if (opts->format != image_format_png &&
        opts->format != image_format_webp &&
        opts->format != image_format_jpeg)
    {
        return false;
    }
    if (opts->quality > 100) return false;
    if (opts->scope >= io_print_scope_len) return false;
    if (opts->ppi != 0 &&
        (opts->ppi < map_grid_min_ppi || opts->ppi > map_grid_max_ppi))
    {
        return false;
    }
    if (!isfinite(opts->cell_in) || opts->cell_in < 0.0) return false;
    if (opts->tile.paper >= map_paper_len) return false;
    if (opts->tile.orient >= io_print_orient_len) return false;
    if (!isfinite(opts->tile.margin_in) || opts->tile.margin_in < 0.0 ||
        opts->tile.margin_in > io_print_max_margin_in)
    {
        return false;
    }
    if (!isfinite(opts->tile.overlap_in) || opts->tile.overlap_in < 0.0 ||
        opts->tile.overlap_in > io_print_max_overlap_in)
    {
        return false;
    }
    if (!isfinite(opts->tile.custom.w_in) || opts->tile.custom.w_in < 0.0 ||
        !isfinite(opts->tile.custom.h_in) || opts->tile.custom.h_in < 0.0)
    {
        return false;
    }
    if (!opts->tile.enabled) return true;

    double pw = 0.0, ph = 0.0;
    if (!io_print_paper_dim(opts, &pw, &ph)) return false;
    double trim_w = pw - 2.0 * opts->tile.margin_in;
    double trim_h = ph - 2.0 * opts->tile.margin_in;
    return isfinite(trim_w) && isfinite(trim_h)
        && trim_w > io_print_min_trim_in && trim_h > io_print_min_trim_in;
}

bool io_print_opts_eq(
        const struct io_print_opts *a, const struct io_print_opts *b)
{
    if (!a || !b) return false;
    if (a->format != b->format) return false;

    bool lossless_a = (a->format == image_format_webp) && a->lossless;
    bool lossless_b = (b->format == image_format_webp) && b->lossless;
    if (lossless_a != lossless_b) return false;

    if (io_print_format_is_lossy(a->format, lossless_a)) {
        uint8_t qa = a->quality ? a->quality : io_print_def_quality;
        uint8_t qb = b->quality ? b->quality : io_print_def_quality;
        if (qa != qb) return false;
    }

    if (a->scope != b->scope || a->ppi != b->ppi ||
        !io_print_f64_near(a->cell_in, b->cell_in) ||
        a->show.grid != b->show.grid ||
        a->show.lighting != b->show.lighting ||
        a->show.non_print != b->show.non_print ||
        a->size_cap_bytes != b->size_cap_bytes ||
        a->tile.enabled != b->tile.enabled)
    {
        return false;
    }
    if (!a->tile.enabled) return true;

    if (a->tile.paper != b->tile.paper ||
        a->tile.orient != b->tile.orient ||
        !io_print_f64_near(a->tile.margin_in, b->tile.margin_in) ||
        !io_print_f64_near(a->tile.overlap_in, b->tile.overlap_in) ||
        a->tile.crop_marks != b->tile.crop_marks)
    {
        return false;
    }
    if (a->tile.paper == map_paper_custom) {
        return io_print_f64_near(a->tile.custom.w_in, b->tile.custom.w_in)
            && io_print_f64_near(a->tile.custom.h_in, b->tile.custom.h_in);
    }
    return true;
}


// -----------------------------------------------------------------------------
// byte estimation & plan builder
// -----------------------------------------------------------------------------

// Estimate encoded bytes per pixel (B/px, not bits/px) at `eff_ppi = 256`
// reference authoring density, scaled by a PPI detail factor. These empirical
// curves seed pre-export size estimates and size-cap recommendations; callers
// may further calibrate them per map via io_print_plan_set_bpp_scale().
double io_print_estimate_bpp(
        enum image_format fmt, uint8_t quality, bool lossless, uint32_t ppi)
{
    uint8_t q = quality ? locus_bound(quality, (uint8_t) 1, (uint8_t) 100)
                        : io_print_def_quality;
    double t = (double) (q - 1U) / 99.0; // Normalized quality in [0, 1].
    double eff_ppi = ppi ? (double) ppi : (double) map_grid_default_ppi;
    // Lower PPI packs more high-frequency detail per pixel; higher PPI oversamples ~256px assets.
    double ppi_mul = locus_bound(pow(256.0 / eff_ppi, 0.35), 0.75, 1.45);

    double base = 1.05;
    switch (fmt)
    {
    case image_format_png: {
        // Lossless RGBA deflate (~26% of raw 4 B/px on textured TTRPG maps).
        base = 1.05;
        break;
    }
    case image_format_webp: {
        // Lossless VP8L (~30% smaller than PNG via spatial/color transforms);
        // lossy VP8: 0.02 B/px minimum block/DC floor + steep t^4.5 knee above
        // q ~ 80 (~0.067 B/px @ q80, ~0.101 @ q90, 0.150 @ q100).
        base = lossless ? 0.72 : (0.02 + 0.13 * pow(t, 4.5));
        break;
    }
    case image_format_jpeg: {
        // Lossy DCT: 0.022 B/px quantization floor + steeper t^5.5 curve
        // tracking libjpeg's (200 - 2*q) table scaling (~0.068 B/px @ q80,
        // ~0.140 @ q90, ~0.228 @ q100).
        // Matches image_encode_jpeg(): q >= 90 switches from 4:2:0 to 4:4:4 chroma.
        base = 0.022 + 0.16 * pow(t, 5.5);
        if (q >= 90) base *= 1.25;
        break;
    }
    default: { base = 1.05; break; }
    }
    return base * ppi_mul;
}

static uint64_t io_print_estimate_sheet_bytes(
        uint32_t w, uint32_t h, enum image_format fmt,
        uint8_t quality, bool lossless, uint32_t ppi, double bpp_scale)
{
    double px = (double) w * (double) h;
    double sc = (isfinite(bpp_scale) && bpp_scale > 0.0) ? bpp_scale : 1.0;
    double bytes = ceil(px * io_print_estimate_bpp(fmt, quality, lossless, ppi) * sc);
    if (!isfinite(bytes) || bytes < 1.0) return 1ULL;
    if (bytes >= (double) UINT64_MAX) return UINT64_MAX;
    return (uint64_t) bytes;
}

void io_print_plan_set_bpp_scale(
        struct io_print_plan *plan, const struct io_print_opts *opts, double scale)
{
    assert(plan && opts);
    plan->bpp_scale = (isfinite(scale) && scale > 0.0)
        ? locus_bound(scale, 0.2, 4.0) : 1.0;
    uint32_t sw = plan->sheets.len ? plan->sheets.v[0].px.w : plan->map_px.w;
    uint32_t sh = plan->sheets.len ? plan->sheets.v[0].px.h : plan->map_px.h;
    plan->est_bytes_per_sheet = io_print_estimate_sheet_bytes(
            sw, sh, opts->format, opts->quality, opts->lossless, plan->ppi, plan->bpp_scale);
}

void io_print_plan_free(struct io_print_plan *plan)
{
    if (!plan) return;
    arr_free(&plan->sheets);
    *plan = (struct io_print_plan) {0};
}

static bool io_print_plan_single(
        const struct map_grid *grid, const struct io_print_opts *opts,
        struct io_print_plan *plan)
{
    if (!image_format_dims_valid(plan->map_px.w, plan->map_px.h, opts->format))
        return false;

    plan->grid.rows = 1;
    plan->grid.cols = 1;
    arr_push(&plan->sheets, ((struct io_print_sheet) {
        .row = 1,
        .col = 1,
        .world = map_grid_bounds(grid),
        .px = { .w = plan->map_px.w, .h = plan->map_px.h },
        .art_px = { .x = 0, .y = 0, .w = plan->map_px.w, .h = plan->map_px.h },
        .trim_px = { .x = 0, .y = 0, .w = plan->map_px.w, .h = plan->map_px.h },
    }));
    plan->est_bytes_per_sheet = io_print_estimate_sheet_bytes(
            plan->map_px.w, plan->map_px.h,
            opts->format, opts->quality, opts->lossless, plan->ppi, plan->bpp_scale);
    return true;
}

struct io_print_tile_ctx
{
    struct { uint32_t w, h; } sheet;
    struct { uint32_t w, h; } trim;
    struct { uint32_t x, y; } margin;
    struct { uint32_t w, h; } map;
    struct { uint32_t rows, cols; } grid;
    uint32_t overlap_px;
    double px_to_world;
};

static struct io_print_sheet io_print_make_tile(
        const struct io_print_tile_ctx *tc, uint32_t r, uint32_t c)
{
    uint32_t src_x0 = c * tc->trim.w;
    uint32_t src_y0 = r * tc->trim.h;
    assert(src_x0 < tc->map.w && src_y0 < tc->map.h);

    uint32_t src_x1 = (c + 1U == tc->grid.cols)
        ? tc->map.w : locus_min((c + 1U) * tc->trim.w, tc->map.w);
    uint32_t src_y1 = (r + 1U == tc->grid.rows)
        ? tc->map.h : locus_min((r + 1U) * tc->trim.h, tc->map.h);

    uint32_t tile_w = src_x1 - src_x0;
    uint32_t tile_h = src_y1 - src_y0;
    assert(tile_w >= 1U && tile_w <= tc->sheet.w);
    assert(tile_h >= 1U && tile_h <= tc->sheet.h);

    // Align every tile (including partial remainder edges) flush with the
    // sheet's top-left printable border so interior seams stay uniform and
    // cutting requires only a single straight trim on the outer remainder edge.
    uint32_t trim_x = locus_min(tc->margin.x, tc->sheet.w - tile_w);
    uint32_t trim_y = locus_min(tc->margin.y, tc->sheet.h - tile_h);

    uint32_t bleed_l = (c > 0) ? locus_min(tc->overlap_px, locus_min(trim_x, src_x0)) : 0U;
    uint32_t bleed_r = (c + 1U < tc->grid.cols)
        ? locus_min(tc->overlap_px, locus_min(tc->sheet.w - (trim_x + tile_w), tc->map.w - src_x1))
        : 0U;
    uint32_t bleed_t = (r > 0) ? locus_min(tc->overlap_px, locus_min(trim_y, src_y0)) : 0U;
    uint32_t bleed_b = (r + 1U < tc->grid.rows)
        ? locus_min(tc->overlap_px, locus_min(tc->sheet.h - (trim_y + tile_h), tc->map.h - src_y1))
        : 0U;

    uint32_t ax0 = src_x0 - bleed_l;
    uint32_t ay0 = src_y0 - bleed_t;
    uint32_t ax1 = src_x1 + bleed_r;
    uint32_t ay1 = src_y1 + bleed_b;

    return (struct io_print_sheet) {
        .row = r + 1U,
        .col = c + 1U,
        .world = make_bbox(
                (double) ax0 * tc->px_to_world, (double) ay0 * tc->px_to_world,
                (double) ax1 * tc->px_to_world, (double) ay1 * tc->px_to_world),
        .px = { .w = tc->sheet.w, .h = tc->sheet.h },
        .art_px = {
            .x = trim_x - bleed_l,
            .y = trim_y - bleed_t,
            .w = tile_w + bleed_l + bleed_r,
            .h = tile_h + bleed_t + bleed_b,
        },
        .trim_px = { .x = trim_x, .y = trim_y, .w = tile_w, .h = tile_h },
    };
}

static bool io_print_plan_tiled(
        const struct io_print_opts *opts, struct io_print_plan *plan)
{
    double pw_in = 0.0, ph_in = 0.0;
    if (!io_print_paper_dim(opts, &pw_in, &ph_in)) return false;

    double trim_w_in = pw_in - 2.0 * opts->tile.margin_in;
    double trim_h_in = ph_in - 2.0 * opts->tile.margin_in;
    if (trim_w_in <= io_print_min_trim_in || trim_h_in <= io_print_min_trim_in)
        return false;

    double sw_f = round(pw_in * (double) plan->ppi);
    double sh_f = round(ph_in * (double) plan->ppi);
    if (!isfinite(sw_f) || !isfinite(sh_f) ||
        sw_f < 1.0 || sh_f < 1.0 ||
        sw_f > (double) UINT32_MAX || sh_f > (double) UINT32_MAX ||
        !image_format_dims_valid((uint32_t) sw_f, (uint32_t) sh_f, opts->format))
    {
        return false;
    }

    uint32_t sheet_w = (uint32_t) sw_f;
    uint32_t sheet_h = (uint32_t) sh_f;
    uint32_t trim_w_px = locus_min((uint32_t) llround(trim_w_in * (double) plan->ppi), sheet_w);
    uint32_t trim_h_px = locus_min((uint32_t) llround(trim_h_in * (double) plan->ppi), sheet_h);
    if (!trim_w_px || !trim_h_px) return false;

    uint64_t cols64 = u64_ceil_div((uint64_t) plan->map_px.w, (uint64_t) trim_w_px);
    uint64_t rows64 = u64_ceil_div((uint64_t) plan->map_px.h, (uint64_t) trim_h_px);
    if (cols64 == 0) cols64 = 1;
    if (rows64 == 0) rows64 = 1;
    if (cols64 > io_print_max_sheets || rows64 > io_print_max_sheets ||
        cols64 * rows64 > io_print_max_sheets)
    {
        return false;
    }

    uint32_t cols = (uint32_t) cols64;
    uint32_t rows = (uint32_t) rows64;

    struct io_print_tile_ctx tc = {
        .sheet = { .w = sheet_w, .h = sheet_h },
        .trim = { .w = trim_w_px, .h = trim_h_px },
        .margin = { .x = (sheet_w - trim_w_px) / 2U, .y = (sheet_h - trim_h_px) / 2U },
        .map = { .w = plan->map_px.w, .h = plan->map_px.h },
        .grid = { .rows = rows, .cols = cols },
        .overlap_px = (uint32_t) llround(opts->tile.overlap_in * (double) plan->ppi),
        .px_to_world = 1.0 / ((double) plan->ppi * plan->cell_in),
    };

    plan->grid.rows = rows;
    plan->grid.cols = cols;
    arr_reserve(&plan->sheets, (size_t) rows * cols);
    for (uint32_t r = 0; r < rows; ++r) {
        for (uint32_t c = 0; c < cols; ++c)
            arr_push(&plan->sheets, io_print_make_tile(&tc, r, c));
    }
    plan->est_bytes_per_sheet = io_print_estimate_sheet_bytes(
            sheet_w, sheet_h, opts->format, opts->quality, opts->lossless,
            plan->ppi, plan->bpp_scale);
    return true;
}

bool io_print_plan_build(
        const struct map_grid *grid, const struct io_print_opts *opts,
        struct io_print_plan *out)
{
    assert(out);
    io_print_plan_free(out);
    if (!grid || !map_grid_valid(grid) || !io_print_opts_valid(opts))
        return false;

    uint32_t eff_ppi = opts->ppi ? opts->ppi : grid->ppi;
    eff_ppi = locus_bound(eff_ppi, map_grid_min_ppi, map_grid_max_ppi);
    double eff_cell_in = (opts->cell_in > 0.0) ? opts->cell_in : grid->cell.in;
    if (!f64_is_pos(eff_cell_in)) return false;

    double mw_f = round((double) grid->w * (double) eff_ppi * eff_cell_in);
    double mh_f = round((double) grid->h * (double) eff_ppi * eff_cell_in);
    if (!isfinite(mw_f) || !isfinite(mh_f) ||
        mw_f < 1.0 || mh_f < 1.0 ||
        mw_f > (double) UINT32_MAX || mh_f > (double) UINT32_MAX)
    {
        return false;
    }

    struct io_print_plan plan = {
        .ppi = eff_ppi,
        .cell_in = eff_cell_in,
        .bpp_scale = 1.0,
        .map_px = { .w = (uint32_t) mw_f, .h = (uint32_t) mh_f },
    };

    bool ok = opts->tile.enabled
        ? io_print_plan_tiled(opts, &plan)
        : io_print_plan_single(grid, opts, &plan);
    if (!ok) {
        io_print_plan_free(&plan);
        return false;
    }

    *out = plan;
    return true;
}


// -----------------------------------------------------------------------------
// size-cap recommendation & output paths
// -----------------------------------------------------------------------------

static bool io_print_rec_dims(
        const struct io_print_plan *plan, enum image_format fmt, uint32_t ppi,
        uint32_t *out_w, uint32_t *out_h)
{
    uint32_t w = plan->sheets.len ? plan->sheets.v[0].px.w : plan->map_px.w;
    uint32_t h = plan->sheets.len ? plan->sheets.v[0].px.h : plan->map_px.h;
    double scale = (double) ppi / (double) plan->ppi;
    uint32_t sw = (uint32_t) locus_max(1.0, round((double) w * scale));
    uint32_t sh = (uint32_t) locus_max(1.0, round((double) h * scale));
    if (!image_format_dims_valid(sw, sh, fmt)) return false;
    if (out_w) *out_w = sw;
    if (out_h) *out_h = sh;
    return true;
}

static bool io_print_try_rec_step(
        const struct io_print_plan *plan, uint64_t cap,
        enum image_format fmt, uint8_t q, uint32_t ppi,
        struct io_print_rec *out)
{
    uint32_t sw = 0, sh = 0;
    if (!io_print_rec_dims(plan, fmt, ppi, &sw, &sh)) return false;

    uint64_t est = io_print_estimate_sheet_bytes(
            sw, sh, fmt, q, false, ppi, plan->bpp_scale);
    if (est <= cap || est < out->est_bytes) {
        out->format = fmt;
        out->quality = q;
        out->ppi = ppi;
        out->est_bytes = est;
    }
    return est <= cap;
}

static bool io_print_try_at_ppi(
        const struct io_print_plan *plan, const struct io_print_opts *opts,
        uint32_t ppi, struct io_print_rec *out)
{
    uint64_t cap = opts->size_cap_bytes;
    bool is_lossless = !io_print_format_is_lossy(opts->format, opts->lossless);

    if (is_lossless) {
        if (io_print_try_rec_step(plan, cap, image_format_webp, 85, ppi, out))
            return true;
        if (io_print_try_rec_step(plan, cap, image_format_jpeg, 80, ppi, out))
            return true;
    }

    bool webp_ok = io_print_rec_dims(plan, image_format_webp, ppi, nullptr, nullptr);
    enum image_format fmt = is_lossless
        ? (webp_ok ? image_format_webp : image_format_jpeg)
        : opts->format;
    static const uint8_t qs[] = { 85, 80, 75, 70, 65, 60 };
    uint8_t cur_q = opts->quality ? opts->quality : io_print_def_quality;

    for (size_t i = 0; i < array_len(qs); ++i) {
        if (ppi == plan->ppi && !is_lossless && qs[i] >= cur_q) continue;
        if (io_print_try_rec_step(plan, cap, fmt, qs[i], ppi, out))
            return true;
    }
    if (fmt == image_format_jpeg &&
        io_print_try_rec_step(plan, cap, image_format_webp, 60, ppi, out))
    {
        return true;
    }
    return false;
}

struct io_print_rec io_print_recommend(
        const struct io_print_plan *plan, const struct io_print_opts *opts)
{
    assert(plan && opts);
    uint8_t cur_q = opts->quality ? opts->quality : io_print_def_quality;
    struct io_print_rec rec = {
        .over_cap = false,
        .format = opts->format,
        .quality = cur_q,
        .ppi = plan->ppi,
        .est_bytes = plan->est_bytes_per_sheet,
    };
    if (!opts->size_cap_bytes || plan->est_bytes_per_sheet <= opts->size_cap_bytes)
        return rec;

    rec.over_cap = true;
    if (io_print_try_at_ppi(plan, opts, plan->ppi, &rec)) return rec;

    static const uint32_t ppis[] = { 300, 200, 150, 100, 72 };
    for (size_t i = 0; i < array_len(ppis); ++i) {
        if (ppis[i] >= plan->ppi) continue;
        if (io_print_try_at_ppi(plan, opts, ppis[i], &rec)) return rec;
    }
    return rec;
}

static void io_print_append_slug(struct str level_name, struct strbuf *out)
{
    size_t start_len = out->len;
    bool prev_us = false;
    for (size_t i = 0; i < level_name.len; ++i) {
        char c = level_name.str[i];
        if (str_is_alnum(c)) {
            strbuf_push(out, str_lower_case(c));
            prev_us = false;
        }
        else if (!prev_us && out->len > start_len) {
            strbuf_push(out, '_');
            prev_us = true;
        }
    }
    while (out->len > start_len && out->str[out->len - 1U] == '_')
        strbuf_trunc(out, out->len - 1U);
    if (out->len == start_len) strbuf_append_cstr(out, "level");
}

bool io_print_sheet_path(
        struct str base_path, struct str level_name, bool multi_level,
        const struct io_print_sheet *opt_sheet, bool multi_sheet,
        enum image_format fmt, struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);
    if (!path_is_valid(base_path)) return false;

    struct str stem = base_path;
    if (image_detect_ext(base_path) != image_format_nil) {
        struct str ext = path_ext(base_path);
        stem = str_drop_tail(base_path, ext.len);
    }
    strbuf_set(out, stem);

    if (multi_level) {
        strbuf_push(out, '_');
        io_print_append_slug(level_name, out);
    }
    if (multi_sheet && opt_sheet)
        strbuf_fmt(out, "_r%uc%u", opt_sheet->row, opt_sheet->col);

    switch (fmt)
    {
    case image_format_webp: { strbuf_append_cstr(out, ".webp"); break; }
    case image_format_jpeg: { strbuf_append_cstr(out, ".jpg");  break; }
    default:                { strbuf_append_cstr(out, ".png");  break; }
    }
    return true;
}
