/* render.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// 5x7 ASCII bitmap font (columns, bit 0 = top row, bit 6 = bottom row)
// -----------------------------------------------------------------------------

static const uint8_t io_print_font_5x7[95][5] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00 }, // ' '
    { 0x00, 0x00, 0x5F, 0x00, 0x00 }, // '!'
    { 0x00, 0x07, 0x00, 0x07, 0x00 }, // '"'
    { 0x14, 0x7F, 0x14, 0x7F, 0x14 }, // '#'
    { 0x24, 0x2A, 0x7F, 0x2A, 0x12 }, // '$'
    { 0x23, 0x13, 0x08, 0x64, 0x62 }, // '%'
    { 0x36, 0x49, 0x55, 0x22, 0x50 }, // '&'
    { 0x00, 0x05, 0x03, 0x00, 0x00 }, // '\''
    { 0x00, 0x1C, 0x22, 0x41, 0x00 }, // '('
    { 0x00, 0x41, 0x22, 0x1C, 0x00 }, // ')'
    { 0x14, 0x08, 0x3E, 0x08, 0x14 }, // '*'
    { 0x08, 0x08, 0x3E, 0x08, 0x08 }, // '+'
    { 0x00, 0x50, 0x30, 0x00, 0x00 }, // ','
    { 0x08, 0x08, 0x08, 0x08, 0x08 }, // '-'
    { 0x00, 0x60, 0x60, 0x00, 0x00 }, // '.'
    { 0x20, 0x10, 0x08, 0x04, 0x02 }, // '/'
    { 0x3E, 0x51, 0x49, 0x45, 0x3E }, // '0'
    { 0x00, 0x42, 0x7F, 0x40, 0x00 }, // '1'
    { 0x42, 0x61, 0x51, 0x49, 0x46 }, // '2'
    { 0x21, 0x41, 0x45, 0x4B, 0x31 }, // '3'
    { 0x18, 0x14, 0x12, 0x7F, 0x10 }, // '4'
    { 0x27, 0x45, 0x45, 0x45, 0x39 }, // '5'
    { 0x3C, 0x4A, 0x49, 0x49, 0x30 }, // '6'
    { 0x01, 0x71, 0x09, 0x05, 0x03 }, // '7'
    { 0x36, 0x49, 0x49, 0x49, 0x36 }, // '8'
    { 0x06, 0x49, 0x49, 0x29, 0x1E }, // '9'
    { 0x00, 0x36, 0x36, 0x00, 0x00 }, // ':'
    { 0x00, 0x56, 0x36, 0x00, 0x00 }, // ';'
    { 0x08, 0x14, 0x22, 0x41, 0x00 }, // '<'
    { 0x14, 0x14, 0x14, 0x14, 0x14 }, // '='
    { 0x00, 0x41, 0x22, 0x14, 0x08 }, // '>'
    { 0x02, 0x01, 0x51, 0x09, 0x06 }, // '?'
    { 0x32, 0x49, 0x79, 0x41, 0x3E }, // '@'
    { 0x7E, 0x11, 0x11, 0x11, 0x7E }, // 'A'
    { 0x7F, 0x49, 0x49, 0x49, 0x36 }, // 'B'
    { 0x3E, 0x41, 0x41, 0x41, 0x22 }, // 'C'
    { 0x7F, 0x41, 0x41, 0x22, 0x1C }, // 'D'
    { 0x7F, 0x49, 0x49, 0x49, 0x41 }, // 'E'
    { 0x7F, 0x09, 0x09, 0x09, 0x01 }, // 'F'
    { 0x3E, 0x41, 0x49, 0x49, 0x7A }, // 'G'
    { 0x7F, 0x08, 0x08, 0x08, 0x7F }, // 'H'
    { 0x00, 0x41, 0x7F, 0x41, 0x00 }, // 'I'
    { 0x20, 0x40, 0x41, 0x3F, 0x01 }, // 'J'
    { 0x7F, 0x08, 0x14, 0x22, 0x41 }, // 'K'
    { 0x7F, 0x40, 0x40, 0x40, 0x40 }, // 'L'
    { 0x7F, 0x02, 0x0C, 0x02, 0x7F }, // 'M'
    { 0x7F, 0x04, 0x08, 0x10, 0x7F }, // 'N'
    { 0x3E, 0x41, 0x41, 0x41, 0x3E }, // 'O'
    { 0x7F, 0x09, 0x09, 0x09, 0x06 }, // 'P'
    { 0x3E, 0x41, 0x51, 0x21, 0x5E }, // 'Q'
    { 0x7F, 0x09, 0x19, 0x29, 0x46 }, // 'R'
    { 0x46, 0x49, 0x49, 0x49, 0x31 }, // 'S'
    { 0x01, 0x01, 0x7F, 0x01, 0x01 }, // 'T'
    { 0x3F, 0x40, 0x40, 0x40, 0x3F }, // 'U'
    { 0x1F, 0x20, 0x40, 0x20, 0x1F }, // 'V'
    { 0x3F, 0x40, 0x38, 0x40, 0x3F }, // 'W'
    { 0x63, 0x14, 0x08, 0x14, 0x63 }, // 'X'
    { 0x07, 0x08, 0x70, 0x08, 0x07 }, // 'Y'
    { 0x61, 0x51, 0x49, 0x45, 0x43 }, // 'Z'
    { 0x00, 0x7F, 0x41, 0x41, 0x00 }, // '['
    { 0x02, 0x04, 0x08, 0x10, 0x20 }, // '\\'
    { 0x00, 0x41, 0x41, 0x7F, 0x00 }, // ']'
    { 0x04, 0x02, 0x01, 0x02, 0x04 }, // '^'
    { 0x40, 0x40, 0x40, 0x40, 0x40 }, // '_'
    { 0x00, 0x01, 0x02, 0x04, 0x00 }, // '`'
    { 0x20, 0x54, 0x54, 0x54, 0x78 }, // 'a'
    { 0x7F, 0x48, 0x44, 0x44, 0x38 }, // 'b'
    { 0x38, 0x44, 0x44, 0x44, 0x20 }, // 'c'
    { 0x38, 0x44, 0x44, 0x48, 0x7F }, // 'd'
    { 0x38, 0x54, 0x54, 0x54, 0x18 }, // 'e'
    { 0x08, 0x7E, 0x09, 0x01, 0x02 }, // 'f'
    { 0x0C, 0x52, 0x52, 0x52, 0x3E }, // 'g'
    { 0x7F, 0x08, 0x04, 0x04, 0x78 }, // 'h'
    { 0x00, 0x44, 0x7D, 0x40, 0x00 }, // 'i'
    { 0x20, 0x40, 0x44, 0x3D, 0x00 }, // 'j'
    { 0x7F, 0x10, 0x28, 0x44, 0x00 }, // 'k'
    { 0x00, 0x41, 0x7F, 0x40, 0x00 }, // 'l'
    { 0x7C, 0x04, 0x18, 0x04, 0x78 }, // 'm'
    { 0x7C, 0x08, 0x04, 0x04, 0x78 }, // 'n'
    { 0x38, 0x44, 0x44, 0x44, 0x38 }, // 'o'
    { 0x7C, 0x14, 0x14, 0x14, 0x08 }, // 'p'
    { 0x08, 0x14, 0x14, 0x18, 0x7C }, // 'q'
    { 0x7C, 0x08, 0x04, 0x04, 0x08 }, // 'r'
    { 0x48, 0x54, 0x54, 0x54, 0x20 }, // 's'
    { 0x04, 0x3F, 0x44, 0x40, 0x20 }, // 't'
    { 0x3C, 0x40, 0x40, 0x20, 0x7C }, // 'u'
    { 0x1C, 0x20, 0x40, 0x20, 0x1C }, // 'v'
    { 0x3C, 0x40, 0x30, 0x40, 0x3C }, // 'w'
    { 0x44, 0x28, 0x10, 0x28, 0x44 }, // 'x'
    { 0x0C, 0x50, 0x50, 0x50, 0x3C }, // 'y'
    { 0x44, 0x64, 0x54, 0x4C, 0x44 }, // 'z'
    { 0x00, 0x08, 0x36, 0x41, 0x00 }, // '{'
    { 0x00, 0x00, 0x7F, 0x00, 0x00 }, // '|'
    { 0x00, 0x41, 0x36, 0x08, 0x00 }, // '}'
    { 0x08, 0x04, 0x08, 0x10, 0x08 }, // '~'
};


// -----------------------------------------------------------------------------
// margin drawing: crop marks, center alignment ticks & bitmap label
// -----------------------------------------------------------------------------

static void io_print_put_margin_px(
        struct image *img, const struct io_print_sheet *sheet,
        int64_t x, int64_t y, struct rgba col)
{
    if (x < 0 || y < 0 || x >= (int64_t) img->w || y >= (int64_t) img->h)
        return;

    int64_t tx0 = (int64_t) sheet->trim_px.x;
    int64_t ty0 = (int64_t) sheet->trim_px.y;
    int64_t tx1 = tx0 + (int64_t) sheet->trim_px.w;
    int64_t ty1 = ty0 + (int64_t) sheet->trim_px.h;
    if (x >= tx0 && x < tx1 && y >= ty0 && y < ty1) return;

    *image_at(img, (uint32_t) x, (uint32_t) y) = col;
}

static void io_print_fill_margin_rect(
        struct image *img, const struct io_print_sheet *sheet,
        int64_t x0, int64_t y0, int64_t x1, int64_t y1, struct rgba col)
{
    int64_t rx0 = locus_max(x0, (int64_t) 0);
    int64_t ry0 = locus_max(y0, (int64_t) 0);
    int64_t rx1 = locus_min(x1, (int64_t) img->w);
    int64_t ry1 = locus_min(y1, (int64_t) img->h);
    for (int64_t y = ry0; y < ry1; ++y) {
        for (int64_t x = rx0; x < rx1; ++x)
            io_print_put_margin_px(img, sheet, x, y, col);
    }
}

static void io_print_draw_crop_marks(
        struct image *img, const struct io_print_sheet *sheet,
        uint32_t eff_ppi, struct rgba col)
{
    int64_t tx0 = (int64_t) sheet->trim_px.x;
    int64_t ty0 = (int64_t) sheet->trim_px.y;
    int64_t tx1 = tx0 + (int64_t) sheet->trim_px.w;
    int64_t ty1 = ty0 + (int64_t) sheet->trim_px.h;

    int64_t stroke = (int64_t) locus_bound((eff_ppi + 149U) / 150U, 1U, 4U);
    int64_t gap = (int64_t) locus_max(2L, llround((double) eff_ppi * 0.03));
    int64_t arm = (int64_t) locus_max(6L, llround((double) eff_ppi * 0.12));
    int64_t tick = locus_max(4L, arm / 2L);

    // Corner L-marks outside trim corners
    io_print_fill_margin_rect(img, sheet, tx0 - gap - arm, ty0, tx0 - gap, ty0 + stroke, col);
    io_print_fill_margin_rect(img, sheet, tx0, ty0 - gap - arm, tx0 + stroke, ty0 - gap, col);

    io_print_fill_margin_rect(img, sheet, tx1 + gap, ty0, tx1 + gap + arm, ty0 + stroke, col);
    io_print_fill_margin_rect(img, sheet, tx1 - stroke, ty0 - gap - arm, tx1, ty0 - gap, col);

    io_print_fill_margin_rect(img, sheet, tx0 - gap - arm, ty1 - stroke, tx0 - gap, ty1, col);
    io_print_fill_margin_rect(img, sheet, tx0, ty1 + gap, tx0 + stroke, ty1 + gap + arm, col);

    io_print_fill_margin_rect(img, sheet, tx1 + gap, ty1 - stroke, tx1 + gap + arm, ty1, col);
    io_print_fill_margin_rect(img, sheet, tx1 - stroke, ty1 + gap, tx1, ty1 + gap + arm, col);

    // Center edge alignment ticks
    int64_t mx = tx0 + (tx1 - tx0) / 2 - stroke / 2;
    int64_t my = ty0 + (ty1 - ty0) / 2 - stroke / 2;
    io_print_fill_margin_rect(img, sheet, mx, ty0 - gap - tick, mx + stroke, ty0 - gap, col);
    io_print_fill_margin_rect(img, sheet, mx, ty1 + gap, mx + stroke, ty1 + gap + tick, col);
    io_print_fill_margin_rect(img, sheet, tx0 - gap - tick, my, tx0 - gap, my + stroke, col);
    io_print_fill_margin_rect(img, sheet, tx1 + gap, my, tx1 + gap + tick, my + stroke, col);
}

static void io_print_draw_glyph(
        struct image *img, const struct io_print_sheet *sheet,
        int64_t x0, int64_t y0, uint32_t scale, char ch, struct rgba col)
{
    unsigned char uc = (unsigned char) ch;
    if (uc < 0x20 || uc > 0x7E) uc = '?';
    const uint8_t *cols = io_print_font_5x7[uc - 0x20];

    for (uint32_t gx = 0; gx < 5U; ++gx) {
        uint8_t bits = cols[gx];
        for (uint32_t gy = 0; gy < 7U; ++gy) {
            if (!(bits & (1U << gy))) continue;
            int64_t px = x0 + (int64_t) (gx * scale);
            int64_t py = y0 + (int64_t) (gy * scale);
            io_print_fill_margin_rect(
                    img, sheet, px, py, px + (int64_t) scale, py + (int64_t) scale, col);
        }
    }
}

static void io_print_draw_label(
        struct image *img, const struct io_print_sheet *sheet,
        struct str level_name, uint32_t eff_ppi, struct rgba col)
{
    int64_t top_h = (int64_t) sheet->trim_px.y;
    int64_t bot_h = (int64_t) img->h - (int64_t) (sheet->trim_px.y + sheet->trim_px.h);
    int64_t band_y = 0, band_h = 0;
    if (top_h >= bot_h && top_h >= 7) {
        band_y = 0;
        band_h = top_h;
    }
    else if (bot_h >= 7) {
        band_y = (int64_t) (sheet->trim_px.y + sheet->trim_px.h);
        band_h = bot_h;
    }
    else {
        return;
    }

    uint32_t scale = locus_max(1U, eff_ppi / 150U);
    while (scale > 1U && (int64_t) (7U * scale + 2U) > band_h)
        scale--;
    if ((int64_t) (7U * scale) > band_h) return;

    locus_cleanup(strbuf_free) struct strbuf label = {0};
    strbuf_setf(&label, "R%uC%u - %.*s", sheet->row, sheet->col, str_fmt_n(level_name, 48));

    int64_t x = (int64_t) sheet->trim_px.x + (int64_t) (scale * 4U);
    int64_t max_x = (int64_t) (sheet->trim_px.x + sheet->trim_px.w) - (int64_t) (5U * scale);
    int64_t y = band_y + (band_h - (int64_t) (7U * scale)) / 2;
    int64_t adv = (int64_t) (6U * scale);

    for (size_t i = 0; i < label.len && x <= max_x; ++i) {
        io_print_draw_glyph(img, sheet, x, y, scale, label.str[i], col);
        x += adv;
    }
}


// -----------------------------------------------------------------------------
// chunked rendering & size-capped encoding
// -----------------------------------------------------------------------------

static bool io_print_sheet_valid(
        const struct io_print_sheet *sheet, enum image_format fmt)
{
    if (!sheet) return false;
    uint32_t max_dim = image_format_dim_max(fmt);
    if (!sheet->px.w || !sheet->px.h ||
        sheet->px.w > max_dim || sheet->px.h > max_dim)
    {
        return false;
    }
    if (!sheet->art_px.w || !sheet->art_px.h) return false;
    if ((uint64_t) sheet->art_px.x + sheet->art_px.w > sheet->px.w ||
        (uint64_t) sheet->art_px.y + sheet->art_px.h > sheet->px.h)
    {
        return false;
    }
    if ((uint64_t) sheet->trim_px.x + sheet->trim_px.w > sheet->px.w ||
        (uint64_t) sheet->trim_px.y + sheet->trim_px.h > sheet->px.h)
    {
        return false;
    }
    return bbox_valid(sheet->world) && !bbox_empty(sheet->world)
        && isfinite(bbox_w(sheet->world)) && isfinite(bbox_h(sheet->world));
}

static bool io_print_render_chunks(
        const struct map *m, map_id level_id,
        const struct io_print_opts *opts, const struct io_print_sheet *sheet,
        io_tile_render_fn render_fn, void *render_ctx,
        struct image *dst, struct io_report *opt_out_rep)
{
    uint32_t ax = sheet->art_px.x;
    uint32_t ay = sheet->art_px.y;
    uint32_t aw = sheet->art_px.w;
    uint32_t ah = sheet->art_px.h;
    double ww = bbox_w(sheet->world);
    double wh = bbox_h(sheet->world);

    for (uint32_t cy = 0; cy < ah; cy += io_print_chunk_max_px) {
        uint32_t ch = locus_min(io_print_chunk_max_px, ah - cy);
        double wy0 = sheet->world.y0 + ((double) cy / (double) ah) * wh;
        double wy1 = sheet->world.y0 + ((double) (cy + ch) / (double) ah) * wh;

        for (uint32_t cx = 0; cx < aw; cx += io_print_chunk_max_px) {
            uint32_t cw = locus_min(io_print_chunk_max_px, aw - cx);
            double wx0 = sheet->world.x0 + ((double) cx / (double) aw) * ww;
            double wx1 = sheet->world.x0 + ((double) (cx + cw) / (double) aw) * ww;

            locus_cleanup(image_free) struct image chunk = {0};
            if (!render_fn(
                    render_ctx, m, level_id, make_bbox(wx0, wy0, wx1, wy1),
                    make_dim((unit) cw, (unit) ch),
                    opts->show.grid, opts->show.lighting, opts->show.non_print, &chunk))
            {
                io_report_set_err(opt_out_rep, str_lit("tile render callback failed"));
                return false;
            }
            if (chunk.w != cw || chunk.h != ch || !chunk.px) {
                io_report_set_err(opt_out_rep, str_lit("tile render returned invalid image dimensions"));
                return false;
            }

            size_t row_bytes = (size_t) cw * sizeof(struct rgba);
            for (uint32_t row = 0; row < ch; ++row) {
                memcpy(image_at(dst, ax + cx, ay + cy + row),
                       image_at(&chunk, 0, row), row_bytes);
            }
        }
    }
    return true;
}

static bool io_print_tune_lossy_cap(
        const struct image *sheet_img, const struct io_print_opts *opts,
        uint32_t eff_ppi, uint8_t init_q, struct image_buf *enc_io,
        struct io_report *opt_out_rep)
{
    uint64_t cap = opts->size_cap_bytes;
    if (init_q <= io_print_min_quality) {
        io_report_warn(opt_out_rep, io_warn_general, 1,
                str_lit("Export exceeded target size cap even at minimum quality"));
        return true;
    }

    locus_cleanup(image_buf_free) struct image_buf min_enc = image_encode(
            sheet_img, (struct image_opts) {
                .format = opts->format,
                .dpi = eff_ppi,
                .quality = io_print_min_quality,
                .lossless = false,
            });
    if (!min_enc.data || !min_enc.len) {
        io_report_set_err(opt_out_rep, str_lit("image encode failed during size-cap tuning"));
        return false;
    }

    if (min_enc.len > cap) {
        if (min_enc.len < enc_io->len) {
            image_buf_free(enc_io);
            *enc_io = min_enc;
            min_enc = (struct image_buf) {0};
        }
        io_report_warn(opt_out_rep, io_warn_general, 1,
                str_lit("Export exceeded target size cap even at minimum quality"));
        return true;
    }

    struct image_buf best = min_enc;
    min_enc = (struct image_buf) {0};
    uint8_t lo = io_print_min_quality + 1U;
    uint8_t hi = init_q - 1U;

    while (lo <= hi) {
        uint8_t mid = (uint8_t) (lo + (hi - lo) / 2U);
        locus_cleanup(image_buf_free) struct image_buf cand = image_encode(
                sheet_img, (struct image_opts) {
                    .format = opts->format,
                    .dpi = eff_ppi,
                    .quality = mid,
                    .lossless = false,
                });
        if (!cand.data || !cand.len) {
            image_buf_free(&best);
            io_report_set_err(opt_out_rep, str_lit("image encode failed during size-cap tuning"));
            return false;
        }
        if (cand.len <= cap) {
            image_buf_free(&best);
            best = cand;
            cand = (struct image_buf) {0};
            lo = mid + 1U;
        }
        else {
            hi = mid - 1U;
        }
    }

    image_buf_free(enc_io);
    *enc_io = best;
    return true;
}

static bool io_print_encode_with_cap(
        const struct image *sheet_img, const struct io_print_opts *opts,
        uint32_t eff_ppi, struct image_buf *out_enc, struct io_report *opt_out_rep)
{
    uint8_t init_q = opts->quality ? opts->quality : io_print_def_quality;
    init_q = locus_bound(init_q, (uint8_t) 1, (uint8_t) 100);

    locus_cleanup(image_buf_free) struct image_buf enc = image_encode(
            sheet_img, (struct image_opts) {
                .format = opts->format,
                .dpi = eff_ppi,
                .quality = init_q,
                .lossless = opts->lossless,
            });
    if (!enc.data || !enc.len) {
        io_report_set_err(opt_out_rep, str_lit("failed to encode exported sheet"));
        return false;
    }

    if (opts->size_cap_bytes > 0 && enc.len > opts->size_cap_bytes) {
        bool is_lossy = (opts->format == image_format_jpeg) ||
            (opts->format == image_format_webp && !opts->lossless);
        if (!is_lossy) {
            io_report_warn(opt_out_rep, io_warn_general, 1,
                    str_lit("Lossless export exceeded target size cap"));
        }
        else if (!io_print_tune_lossy_cap(
                sheet_img, opts, eff_ppi, init_q, &enc, opt_out_rep))
        {
            return false;
        }
    }

    *out_enc = enc;
    enc = (struct image_buf) {0};
    return true;
}

bool io_print_export_sheet(
        const struct map *m, map_id level_id,
        const struct io_print_opts *opts, const struct io_print_sheet *sheet,
        struct str out_path, io_tile_render_fn render_fn, void *render_ctx,
        struct io_report *opt_out_rep)
{
    if (opt_out_rep) strbuf_clear(&opt_out_rep->err);
    if (!m || !opts || !render_fn || !path_is_valid(out_path)) {
        io_report_set_err(opt_out_rep, str_lit("invalid export parameters"));
        return false;
    }

    const struct map_level *lvl = map_level_c(m, level_id);
    if (!lvl || !io_print_opts_valid(opts)) {
        io_report_set_err(opt_out_rep, str_lit("invalid export sheet or level"));
        return false;
    }
    if (!io_print_sheet_valid(sheet, opts->format)) {
        if (opts->format == image_format_webp && sheet &&
            (sheet->px.w > image_webp_dim_max || sheet->px.h > image_webp_dim_max))
        {
            io_report_set_err(opt_out_rep,
                    str_lit("WebP sheet exceeds 16383px dimension limit"));
        }
        else {
            io_report_set_err(opt_out_rep, str_lit("invalid export sheet or level"));
        }
        return false;
    }

    uint32_t eff_ppi = opts->ppi ? opts->ppi : m->grid.ppi;
    eff_ppi = locus_bound(eff_ppi, map_grid_min_ppi, map_grid_max_ppi);

    locus_cleanup(image_free) struct image sheet_img = image_new(sheet->px.w, sheet->px.h);
    if (image_is_nil(sheet_img)) {
        io_report_set_err(opt_out_rep, str_lit("failed to allocate sheet image"));
        return false;
    }
    sheet_img.dpi.x = eff_ppi;
    sheet_img.dpi.y = eff_ppi;

    if (opts->tile.enabled) {
        size_t n_px = (size_t) sheet_img.w * sheet_img.h;
        struct rgba white = rgba_white();
        for (size_t i = 0; i < n_px; ++i) sheet_img.px[i] = white;
    }

    if (!io_print_render_chunks(
            m, level_id, opts, sheet, render_fn, render_ctx, &sheet_img, opt_out_rep))
    {
        return false;
    }

    if (opts->tile.enabled && opts->tile.crop_marks) {
        struct rgba mark_col = make_rgba(0x22, 0x22, 0x22, 0xFF);
        io_print_draw_crop_marks(&sheet_img, sheet, eff_ppi, mark_col);
        io_print_draw_label(&sheet_img, sheet, strbuf_str(&lvl->name), eff_ppi, mark_col);
    }

    locus_cleanup(image_buf_free) struct image_buf enc = {0};
    if (!io_print_encode_with_cap(&sheet_img, opts, eff_ppi, &enc, opt_out_rep))
        return false;

    struct str parent = path_parent(out_path);
    if (parent.len && !dir_create_all(parent)) {
        io_report_set_err(opt_out_rep, str_lit("failed to create export directory"));
        return false;
    }
    if (!file_write_atomic(out_path, enc.data, enc.len, false)) {
        io_report_set_err(opt_out_rep, str_lit("failed to write exported image"));
        return false;
    }
    return true;
}
