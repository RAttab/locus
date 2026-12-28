/* test/io/print_test.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// mock tile renderer
// -----------------------------------------------------------------------------

struct io_print_mock_ctx
{
    uint32_t calls;
    uint32_t max_w, max_h;
    bool last_grid, last_lighting, last_non_print;
    bool fail;
    struct bbox seen_world;
    bool have_world;
};

static struct rgba io_print_mock_px_color(double wx, double wy)
{
    uint32_t hx = (uint32_t) floor(wx * 37.0 + 1000.0);
    uint32_t hy = (uint32_t) floor(wy * 53.0 + 1000.0);
    uint32_t mix = (hx * 2654435761U) ^ (hy * 2246822519U);
    return make_rgba(
            (uint8_t) (40U + (mix & 0x7FU)),
            (uint8_t) (60U + ((mix >> 8) & 0x7FU)),
            (uint8_t) (90U + ((mix >> 16) & 0x7FU)),
            0xFF);
}

static bool io_print_mock_render(
        void *ctx, const struct map *, map_id,
        struct bbox world_rect, struct dim px,
        bool show_grid, bool show_lighting, bool show_non_print,
        struct image *out)
{
    struct io_print_mock_ctx *mc = ctx;
    if (mc->fail) return false;

    mc->calls++;
    mc->max_w = locus_max(mc->max_w, (uint32_t) px.w);
    mc->max_h = locus_max(mc->max_h, (uint32_t) px.h);
    mc->last_grid = show_grid;
    mc->last_lighting = show_lighting;
    mc->last_non_print = show_non_print;
    mc->seen_world = mc->have_world ? bbox_union(mc->seen_world, world_rect) : world_rect;
    mc->have_world = true;

    struct image img = image_new((uint32_t) px.w, (uint32_t) px.h);
    if (image_is_nil(img)) return false;

    double ww = bbox_w(world_rect);
    double wh = bbox_h(world_rect);
    for (uint32_t y = 0; y < img.h; ++y) {
        double wy = world_rect.y0 + (((double) y + 0.5) / (double) img.h) * wh;
        for (uint32_t x = 0; x < img.w; ++x) {
            double wx = world_rect.x0 + (((double) x + 0.5) / (double) img.w) * ww;
            *image_at(&img, x, y) = io_print_mock_px_color(wx, wy);
        }
    }
    *out = img;
    return true;
}


// -----------------------------------------------------------------------------
// planning, size-cap recommendations, & sheet path tests
// -----------------------------------------------------------------------------

static void t_print_plan_single_and_tiled(void)
{
    struct io_print_opts def = io_print_opts_default();
    expect(io_print_opts_valid(&def));
    expect(io_print_opts_eq(&def, &def));

    // Invalid option checks.
    struct io_print_opts bad = def;
    bad.format = image_format_nil;
    expect(!io_print_opts_valid(&bad));
    bad = def; bad.quality = 101;
    expect(!io_print_opts_valid(&bad));
    bad = def; bad.ppi = 10;
    expect(!io_print_opts_valid(&bad));
    bad = def; bad.cell_in = -0.5;
    expect(!io_print_opts_valid(&bad));
    bad = def; bad.tile.enabled = true; bad.tile.margin_in = 2.5;
    expect(!io_print_opts_valid(&bad));
    bad = def; bad.tile.enabled = true; bad.tile.overlap_in = -0.1;
    expect(!io_print_opts_valid(&bad));
    bad = def; bad.tile.enabled = true; bad.tile.paper = map_paper_custom;
    bad.tile.custom.w_in = 1.0; bad.tile.custom.h_in = 1.0; bad.tile.margin_in = 0.4;
    expect(!io_print_opts_valid(&bad)); // 1.0 - 0.8 = 0.2 <= 0.5 trim rejection

    // Single image plan.
    struct map_grid g = map_grid_default();
    g.w = 20; g.h = 20; g.ppi = 150; g.cell.in = 1.0;
    struct io_print_plan plan = {0};
    expect(io_print_plan_build(&g, &def, &plan));
    expect_eq(plan.ppi, 150U);
    expect_near(plan.cell_in, 1.0, 1e-9);
    expect_eq(plan.map_px.w, 3000U);
    expect_eq(plan.map_px.h, 3000U);
    expect_eq(plan.grid.rows, 1U);
    expect_eq(plan.grid.cols, 1U);
    require(expect_eq(plan.sheets.len, 1U));
    expect_eq(plan.sheets.v[0].row, 1U);
    expect_eq(plan.sheets.v[0].col, 1U);
    expect_eq(plan.sheets.v[0].px.w, 3000U);
    expect_eq(plan.sheets.v[0].art_px.x, 0U);
    expect_eq(plan.sheets.v[0].art_px.w, 3000U);
    expect_eq(plan.sheets.v[0].trim_px.w, 3000U);
    expect(bbox_eq(plan.sheets.v[0].world, make_bbox(0.0, 0.0, 20.0, 20.0)));
    expect_gt(plan.est_bytes_per_sheet, 0ULL);

    // Non-tiled rejects > image_dim_max (32768) and > image_bytes_max (1 GiB RGBA).
    struct map_grid big = g;
    big.w = 40; big.h = 40; big.ppi = 1000;
    expect(!io_print_plan_build(&big, &def, &plan));

    struct map_grid over_mem = g;
    over_mem.w = 100; over_mem.h = 100; over_mem.ppi = 200; // 20000x20000 (> 1 GiB RGBA)
    expect(!io_print_plan_build(&over_mem, &def, &plan));

    // Tiled Letter portrait @ 300 PPI (8.5x11", 0.25" margin -> 8x10.5" trim):
    // 20x20" map -> cols = ceil(20/8) = 3, rows = ceil(20/10.5) = 2 -> 6 sheets.
    struct io_print_opts tiled = def;
    tiled.ppi = 300;
    tiled.tile.enabled = true;
    tiled.tile.paper = map_paper_letter;
    tiled.tile.orient = io_print_portrait;
    tiled.tile.margin_in = 0.25;
    tiled.tile.overlap_in = 0.25;
    expect(io_print_plan_build(&g, &tiled, &plan));
    expect_eq(plan.grid.cols, 3U);
    expect_eq(plan.grid.rows, 2U);
    require(expect_eq(plan.sheets.len, 6U));

    const struct io_print_sheet *s11 = &plan.sheets.v[0];
    const struct io_print_sheet *s12 = &plan.sheets.v[1];
    const struct io_print_sheet *s13 = &plan.sheets.v[2];
    expect_eq(s11->row, 1U); expect_eq(s11->col, 1U);
    expect_eq(s11->px.w, 2550U); expect_eq(s11->px.h, 3300U);
    expect_eq(s11->trim_px.x, 75U); expect_eq(s11->trim_px.w, 2400U);
    expect_eq(s11->art_px.x, 75U);  expect_eq(s11->art_px.w, 2475U); // right bleed only

    expect_eq(s12->row, 1U); expect_eq(s12->col, 2U);
    expect_eq(s12->art_px.x, 0U);  expect_eq(s12->art_px.w, 2550U); // both sides bleed

    expect_eq(s13->row, 1U); expect_eq(s13->col, 3U);
    expect_eq(s13->trim_px.x, 75U); // flush with left printable border (not centered)
    expect_eq(s13->trim_px.y, 75U);
    expect_eq(s13->trim_px.w, 1200U);
    expect_eq(s13->art_px.x, 0U);   // left bleed sits in left margin
    expect_eq(s13->art_px.w, 1275U); // left bleed only

    const struct io_print_sheet *s21 = &plan.sheets.v[3];
    expect_eq(s21->row, 2U); expect_eq(s21->col, 1U);
    expect_eq(s21->trim_px.x, 75U);
    expect_eq(s21->trim_px.y, 75U); // flush with top printable border (not centered)
    expect_eq(s21->art_px.y, 0U);   // top bleed sits in top margin

    // Verify exact world pixel scale (1 px = 1 / (300 * 1.0)) and shared trim boundary!
    double px_to_w = 1.0 / 300.0;
    for (size_t i = 0; i < plan.sheets.len; ++i) {
        const struct io_print_sheet *s = &plan.sheets.v[i];
        expect_near(bbox_w(s->world), (double) s->art_px.w * px_to_w, 1e-12);
        expect_near(bbox_h(s->world), (double) s->art_px.h * px_to_w, 1e-12);
    }
    double trim_right_11 = s11->world.x0 +
        (double) ((s11->trim_px.x + s11->trim_px.w) - s11->art_px.x) * px_to_w;
    double trim_left_12 = s12->world.x0 +
        (double) (s12->trim_px.x - s12->art_px.x) * px_to_w;
    expect_near(trim_right_11, trim_left_12, 1e-12);

    // Landscape orientation swaps ANSI D (24x36 -> 36x24).
    struct io_print_opts ansi = tiled;
    ansi.tile.paper = map_paper_ansi_d;
    ansi.tile.orient = io_print_landscape;
    expect(io_print_plan_build(&g, &ansi, &plan));
    expect_eq(plan.grid.cols, 1U);
    expect_eq(plan.grid.rows, 1U);
    expect_eq(plan.sheets.v[0].px.w, 10800U);
    expect_eq(plan.sheets.v[0].px.h, 7200U);

    // Large map (> 32768 px) succeeds when tiled across sheets.
    struct map_grid huge = g;
    huge.w = 120; huge.h = 120; huge.ppi = 300;
    expect(io_print_plan_build(&huge, &ansi, &plan));
    expect_gt(plan.map_px.w, image_dim_max);
    expect_gt(plan.sheets.len, 1U);

    // > 256 sheets rejected cleanly.
    struct io_print_opts tiny_paper = tiled;
    tiny_paper.tile.paper = map_paper_custom;
    tiny_paper.tile.custom.w_in = 1.5;
    tiny_paper.tile.custom.h_in = 1.5;
    tiny_paper.tile.margin_in = 0.25;
    expect(!io_print_plan_build(&g, &tiny_paper, &plan)); // 20x20 = 400 sheets > 256

    // Inch/pixel rounding edge cases must never underflow tile_w or produce 0-width tiles.
    static const double edge_cells[2] = { 0.999175, 0.4996 };
    for (size_t k = 0; k < array_len(edge_cells); ++k) {
        struct map_grid eg = map_grid_default();
        eg.w = 16; eg.h = 16; eg.ppi = 72; eg.cell.in = edge_cells[k];
        struct io_print_opts eo = def;
        eo.ppi = 72;
        eo.cell_in = edge_cells[k];
        eo.tile.enabled = true;
        eo.tile.paper = map_paper_letter;
        eo.tile.orient = io_print_portrait;
        eo.tile.margin_in = 0.2534;
        eo.tile.overlap_in = 0.0;
        require(io_print_plan_build(&eg, &eo, &plan));
        require(expect_gt(plan.sheets.len, 0U));
        uint32_t row0_w = 0;
        for (size_t i = 0; i < plan.sheets.len; ++i) {
            const struct io_print_sheet *s = &plan.sheets.v[i];
            expect_ge(s->trim_px.w, 1U);
            expect_le(s->trim_px.w, s->px.w);
            expect_ge(s->trim_px.h, 1U);
            expect_le(s->trim_px.h, s->px.h);
            expect_ge(s->art_px.w, 1U);
            expect_ge(s->art_px.h, 1U);
            if (s->row == 1U) row0_w += s->trim_px.w;
        }
        expect_eq(row0_w, plan.map_px.w);
    }

    io_print_plan_free(&plan);
}

static void t_print_recommend_and_paths(void)
{
    struct map_grid g = map_grid_default();
    g.w = 24; g.h = 18; g.ppi = 300;

    struct io_print_opts opts = io_print_opts_default();
    opts.format = image_format_png;
    opts.ppi = 300;

    struct io_print_plan plan = {0};
    expect(io_print_plan_build(&g, &opts, &plan));

    // Unlimited or under cap -> over_cap = false.
    struct io_print_rec r0 = io_print_recommend(&plan, &opts);
    expect(!r0.over_cap);

    opts.size_cap_bytes = plan.est_bytes_per_sheet + 1024ULL;
    struct io_print_rec r1 = io_print_recommend(&plan, &opts);
    expect(!r1.over_cap);

    // Cap tighter than PNG (~41 MiB) but reachable via WebP q85 (~3.2 MiB).
    opts.size_cap_bytes = 4ULL << 20;
    struct io_print_rec r2 = io_print_recommend(&plan, &opts);
    expect(r2.over_cap);
    expect_eq(r2.format, image_format_webp);
    expect_eq(r2.quality, 85);
    expect_eq(r2.ppi, 300U);
    expect(r2.est_bytes <= opts.size_cap_bytes);

    // Tighter cap (~2.0 MiB, below WebP q85 & JPEG q80) steps WebP quality down at 300 PPI.
    opts.size_cap_bytes = 2000ULL << 10;
    struct io_print_rec r2b = io_print_recommend(&plan, &opts);
    expect(r2b.over_cap);
    expect_eq(r2b.format, image_format_webp);
    expect_lt(r2b.quality, 85);
    expect(r2b.quality >= 60);
    expect_eq(r2b.ppi, 300U);
    expect(r2b.est_bytes <= opts.size_cap_bytes);

    // Tighter cap forces lower PPI.
    opts.size_cap_bytes = 512ULL << 10;
    struct io_print_rec r3 = io_print_recommend(&plan, &opts);
    expect(r3.over_cap);
    expect_lt(r3.ppi, 300U);
    expect(r3.est_bytes <= opts.size_cap_bytes);

    io_print_plan_free(&plan);

    // Impossible cap on low-quality low-PPI JPEG never recommends a larger estimate.
    struct map_grid g_low = map_grid_default();
    g_low.w = 8; g_low.h = 8; g_low.ppi = 72;
    struct io_print_opts jlow = io_print_opts_default();
    jlow.format = image_format_jpeg;
    jlow.quality = 40;
    jlow.ppi = 72;
    jlow.size_cap_bytes = 1000ULL;
    expect(io_print_plan_build(&g_low, &jlow, &plan));
    struct io_print_rec r4 = io_print_recommend(&plan, &jlow);
    expect(r4.over_cap);
    expect_le(r4.est_bytes, plan.est_bytes_per_sheet);
    expect_eq(r4.format, image_format_jpeg);
    expect_eq(r4.quality, 40);
    expect_eq(r4.ppi, 72U);

    io_print_plan_free(&plan);

    // PPI-aware BPP curve: higher PPI compresses to fewer bytes/pixel.
    expect_gt(io_print_estimate_bpp(image_format_jpeg, 90, false, 100),
              io_print_estimate_bpp(image_format_jpeg, 90, false, 300));
    expect_gt(io_print_estimate_bpp(image_format_webp, 80, false, 100),
              io_print_estimate_bpp(image_format_webp, 80, false, 300));
    expect_gt(io_print_estimate_bpp(image_format_png, 90, false, 100),
              io_print_estimate_bpp(image_format_png, 90, false, 300));

    // Empirical BPP scale multiplier adjusts sheet estimate and recommendations (clamped [0.2, 4.0]).
    struct map_grid g_sc = map_grid_default();
    g_sc.w = 24; g_sc.h = 18; g_sc.ppi = 300;
    struct io_print_opts j_sc = io_print_opts_default();
    j_sc.format = image_format_jpeg;
    j_sc.quality = 90;
    j_sc.ppi = 300;
    expect(io_print_plan_build(&g_sc, &j_sc, &plan));
    uint64_t base_est = plan.est_bytes_per_sheet;
    expect_near(plan.bpp_scale, 1.0, 1e-9);

    io_print_plan_set_bpp_scale(&plan, &j_sc, 0.5);
    expect_near(plan.bpp_scale, 0.5, 1e-9);
    expect_lt(plan.est_bytes_per_sheet, base_est);

    // Tight cap that fits only after 0.5x probe scaling -> no longer over_cap.
    j_sc.size_cap_bytes = plan.est_bytes_per_sheet + 1024ULL;
    expect(!io_print_recommend(&plan, &j_sc).over_cap);

    // Scaling back up to 2.0x pushes over_cap and recommends lower quality.
    io_print_plan_set_bpp_scale(&plan, &j_sc, 2.0);
    expect_gt(plan.est_bytes_per_sheet, base_est);
    struct io_print_rec r_sc = io_print_recommend(&plan, &j_sc);
    expect(r_sc.over_cap);
    expect_lt(r_sc.quality, 90);

    // Extreme values clamp cleanly to [0.2, 4.0].
    io_print_plan_set_bpp_scale(&plan, &j_sc, 0.01);
    expect_near(plan.bpp_scale, 0.2, 1e-9);
    io_print_plan_set_bpp_scale(&plan, &j_sc, 99.0);
    expect_near(plan.bpp_scale, 4.0, 1e-9);
    io_print_plan_free(&plan);

    // WebP enforces the 16383px bitstream limit in plan build and recommendations.
    struct map_grid g_big = map_grid_default();
    g_big.w = 66; g_big.h = 44; g_big.ppi = 300; // 19800x13200 px
    struct io_print_opts big_webp = io_print_opts_default();
    big_webp.format = image_format_webp;
    big_webp.ppi = 300;
    expect(!io_print_plan_build(&g_big, &big_webp, &plan));

    // Tiled WebP with sheets <= 16383px succeeds.
    big_webp.tile.enabled = true;
    big_webp.tile.paper = map_paper_letter;
    expect(io_print_plan_build(&g_big, &big_webp, &plan));
    expect_gt(plan.sheets.len, 1U);
    io_print_plan_free(&plan);

    // PNG single sheet 19800x13200 succeeds, and size-cap recommendation picks JPEG (not WebP) at 300 PPI.
    struct io_print_opts big_png = io_print_opts_default();
    big_png.format = image_format_png;
    big_png.ppi = 300;
    big_png.size_cap_bytes = 30ULL << 20;
    expect(io_print_plan_build(&g_big, &big_png, &plan));
    struct io_print_rec r_big = io_print_recommend(&plan, &big_png);
    expect(r_big.over_cap);
    expect_eq(r_big.format, image_format_jpeg);
    expect_eq(r_big.ppi, 300U);
    io_print_plan_free(&plan);

    // Recommendation skips 20000x20000 (> 1 GiB RGBA) even for JPEG (where dim <= 32768).
    struct io_print_plan plan_20k = {
        .ppi = 300,
        .cell_in = 1.0,
        .bpp_scale = 1.0,
        .map_px = { .w = 20000, .h = 20000 },
        .est_bytes_per_sheet = 500ULL << 20,
    };
    struct io_print_opts opts_20k = io_print_opts_default();
    opts_20k.format = image_format_jpeg;
    opts_20k.quality = 90;
    opts_20k.ppi = 300;
    opts_20k.size_cap_bytes = 100ULL << 20;
    struct io_print_rec r_20k = io_print_recommend(&plan_20k, &opts_20k);
    expect(r_20k.over_cap);
    expect_lt(r_20k.ppi, 300U);
    expect_le(r_20k.est_bytes, opts_20k.size_cap_bytes);

    // Path formatting checks.
    locus_cleanup(strbuf_free) struct strbuf p = {0};
    struct io_print_sheet sh = { .row = 2, .col = 3 };

    expect(io_print_sheet_path(
            str_lit("/tmp/Dungeon.PNG"), str_lit("Level 1: Crypt!"),
            true, &sh, true, image_format_webp, &p));
    expect_str_eq(strbuf_cstr(&p), "/tmp/Dungeon_level_1_crypt_r2c3.webp");

    expect(io_print_sheet_path(
            str_lit("/tmp/out.v1"), str_lit("---"),
            false, nullptr, false, image_format_jpeg, &p));
    expect_str_eq(strbuf_cstr(&p), "/tmp/out.v1.jpg");

    expect(io_print_sheet_path(
            str_lit("/tmp/keep.jpg"), str_lit("   "),
            true, &sh, false, image_format_png, &p));
    expect_str_eq(strbuf_cstr(&p), "/tmp/keep_level.png");

    expect(!io_print_sheet_path(
            str_nil(), str_lit("L1"), false, nullptr, false, image_format_png, &p));
}

static void t_print_export_sheet_chunks_marks_and_cap(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
            test_tmp_dir_open("/tmp/locus_print_XXXXXX");
    require(tmp.ok);

    struct map_grid g = map_grid_default();
    g.w = 11; g.h = 11; g.ppi = 200; g.cell.in = 1.0;
    struct map *m = map_alloc((struct map_opts) { .name = str_lit("PrintMap"), .grid = g });
    require_not_null(m);
    const struct map_level *lvl = map_active_level_c(m);
    require_not_null(lvl);

    // 1. Tiled 2300x2300 sheet (art_px = 2200x2200 > 2048 -> 4 chunks) with crop marks + label.
    struct io_print_opts tiled = io_print_opts_default();
    tiled.format = image_format_png;
    tiled.ppi = 200;
    tiled.show = (typeof(tiled.show)) { .grid = false, .lighting = true, .non_print = true };
    tiled.tile = (typeof(tiled.tile)) {
        .enabled = true,
        .paper = map_paper_custom,
        .orient = io_print_portrait,
        .custom = { .w_in = 11.5, .h_in = 11.5 },
        .margin_in = 0.25,
        .overlap_in = 0.0,
        .crop_marks = true,
    };

    struct io_print_plan plan = {0};
    expect(io_print_plan_build(&g, &tiled, &plan));
    require(expect_eq(plan.sheets.len, 1U));
    struct io_print_sheet sheet = plan.sheets.v[0];
    sheet.row = 1; sheet.col = 2; // verify label renders R1C2
    expect_eq(sheet.px.w, 2300U);
    expect_eq(sheet.art_px.w, 2200U);

    locus_cleanup(strbuf_free) struct strbuf png_path = {0};
    path_join(&png_path, make_str_cstr(tmp.path), str_lit("sub/tiled.png"));
    struct io_print_mock_ctx mc = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};
    expect(io_print_export_sheet(
            m, lvl->id, &tiled, &sheet, strbuf_str(&png_path),
            io_print_mock_render, &mc, &rep));
    expect_eq(mc.calls, 4U);
    expect(mc.max_w <= io_print_chunk_max_px);
    expect(mc.max_h <= io_print_chunk_max_px);
    expect(!mc.last_grid && mc.last_lighting && mc.last_non_print);
    expect(bbox_eq(mc.seen_world, sheet.world));

    locus_cleanup(image_free) struct image dec = image_load(strbuf_str(&png_path));
    require(!image_is_nil(dec));
    expect_eq(dec.w, 2300U);
    expect_eq(dec.h, 2300U);
    expect_eq(dec.dpi.x, 200U);

    // Corner pixel is white margin; margin has dark #222222FF crop mark/label pixels.
    expect(rgba_eq(*image_at(&dec, 0, 0), rgba_white()));
    struct rgba dark = make_rgba(0x22, 0x22, 0x22, 0xFF);
    size_t margin_dark_top = 0, margin_dark_other = 0;
    for (uint32_t y = 0; y < dec.h; ++y) {
        for (uint32_t x = 0; x < dec.w; ++x) {
            bool in_trim = x >= sheet.trim_px.x && x < sheet.trim_px.x + sheet.trim_px.w
                && y >= sheet.trim_px.y && y < sheet.trim_px.y + sheet.trim_px.h;
            if (in_trim) continue;
            if (rgba_eq(*image_at(&dec, x, y), dark)) {
                if (y < sheet.trim_px.y) margin_dark_top++;
                else margin_dark_other++;
            }
        }
    }
    expect_gt(margin_dark_top, 20U);   // crop marks + top bitmap label
    expect_gt(margin_dark_other, 20U); // bottom/side crop marks + ticks

    // Trim interior artwork matches mock gradient pixel-for-pixel (marks never enter trim).
    uint32_t cx_mid = sheet.trim_px.x + sheet.trim_px.w / 2U;
    uint32_t cy_mid = sheet.trim_px.y + sheet.trim_px.h / 2U;
    double wx = sheet.world.x0 +
        (((double) (cx_mid - sheet.art_px.x) + 0.5) / (double) sheet.art_px.w) * bbox_w(sheet.world);
    double wy = sheet.world.y0 +
        (((double) (cy_mid - sheet.art_px.y) + 0.5) / (double) sheet.art_px.h) * bbox_h(sheet.world);
    expect(rgba_eq(*image_at(&dec, cx_mid, cy_mid), io_print_mock_px_color(wx, wy)));
    io_print_plan_free(&plan);

    // 2. JPEG & WebP size-cap quality auto-tuning + impossible-cap warning.
    struct map_grid g2 = map_grid_default();
    g2.w = 8; g2.h = 8; g2.ppi = 96;
    for (int f = 0; f < 2; ++f) {
        enum image_format fmt = (f == 0) ? image_format_jpeg : image_format_webp;
        struct io_print_opts lo = io_print_opts_default();
        lo.format = fmt;
        lo.quality = 95;
        lo.ppi = 96;

        struct io_print_plan p2 = {0};
        expect(io_print_plan_build(&g2, &lo, &p2));

        locus_cleanup(strbuf_free) struct strbuf hi_path = {0};
        locus_cleanup(strbuf_free) struct strbuf min_path = {0};
        locus_cleanup(strbuf_free) struct strbuf cap_path = {0};
        locus_cleanup(strbuf_free) struct strbuf imp_path = {0};
        path_join(&hi_path, make_str_cstr(tmp.path), f == 0 ? str_lit("hi.jpg") : str_lit("hi.webp"));
        path_join(&min_path, make_str_cstr(tmp.path), f == 0 ? str_lit("min.jpg") : str_lit("min.webp"));
        path_join(&cap_path, make_str_cstr(tmp.path), f == 0 ? str_lit("cap.jpg") : str_lit("cap.webp"));
        path_join(&imp_path, make_str_cstr(tmp.path), f == 0 ? str_lit("imp.jpg") : str_lit("imp.webp"));

        mc = (struct io_print_mock_ctx) {0};
        expect(io_print_export_sheet(
                m, lvl->id, &lo, &p2.sheets.v[0], strbuf_str(&hi_path),
                io_print_mock_render, &mc, nullptr));
        struct file_info fi_hi = {0};
        require(file_stat(strbuf_str(&hi_path), &fi_hi));

        lo.quality = io_print_min_quality;
        expect(io_print_export_sheet(
                m, lvl->id, &lo, &p2.sheets.v[0], strbuf_str(&min_path),
                io_print_mock_render, &mc, nullptr));
        struct file_info fi_min = {0};
        require(file_stat(strbuf_str(&min_path), &fi_min));
        require(fi_hi.size > fi_min.size + 64ULL);

        lo.quality = 95;
        lo.size_cap_bytes = (fi_hi.size + fi_min.size) / 2ULL;
        locus_cleanup(io_report_free) struct io_report cap_rep = {0};
        expect(io_print_export_sheet(
                m, lvl->id, &lo, &p2.sheets.v[0], strbuf_str(&cap_path),
                io_print_mock_render, &mc, &cap_rep));
        struct file_info fi_cap = {0};
        require(file_stat(strbuf_str(&cap_path), &fi_cap));
        expect(fi_cap.size <= lo.size_cap_bytes);
        expect_eq(io_report_warn_count(&cap_rep), 0U);

        // Impossible cap emits io_warn_general while writing smallest encoding.
        lo.size_cap_bytes = 64;
        expect(io_print_export_sheet(
                m, lvl->id, &lo, &p2.sheets.v[0], strbuf_str(&imp_path),
                io_print_mock_render, &mc, &cap_rep));
        struct file_info fi_imp = {0};
        require(file_stat(strbuf_str(&imp_path), &fi_imp));
        expect_eq(fi_imp.size, fi_min.size);
        expect_eq(io_report_warn_count(&cap_rep), 1U);
        expect_eq(cap_rep.warns.v[0].kind, io_warn_general);

        io_print_plan_free(&p2);
    }

    // Lossless PNG over cap warns without failing.
    struct io_print_opts png_cap = io_print_opts_default();
    png_cap.ppi = 96;
    png_cap.size_cap_bytes = 64;
    struct io_print_plan p3 = {0};
    expect(io_print_plan_build(&g2, &png_cap, &p3));
    locus_cleanup(strbuf_free) struct strbuf pcap = {0};
    path_join(&pcap, make_str_cstr(tmp.path), str_lit("png_cap.png"));
    locus_cleanup(io_report_free) struct io_report png_rep = {0};
    expect(io_print_export_sheet(
            m, lvl->id, &png_cap, &p3.sheets.v[0], strbuf_str(&pcap),
            io_print_mock_render, &mc, &png_rep));
    expect_eq(io_report_warn_count(&png_rep), 1U);
    expect_eq(png_rep.warns.v[0].kind, io_warn_general);
    io_print_plan_free(&p3);

    // 20000x20000 PNG (> 1 GiB RGBA image_bytes_max) fails export sheet validation.
    struct io_print_opts png_20k = io_print_opts_default();
    png_20k.ppi = 200;
    struct io_print_sheet sh_20k = {
        .row = 1, .col = 1,
        .world = make_bbox(0.0, 0.0, 100.0, 100.0),
        .px = { .w = 20000, .h = 20000 },
        .art_px = { .w = 20000, .h = 20000 },
        .trim_px = { .w = 20000, .h = 20000 },
    };
    locus_cleanup(strbuf_free) struct strbuf p20k = {0};
    path_join(&p20k, make_str_cstr(tmp.path), str_lit("too_big.png"));
    locus_cleanup(io_report_free) struct io_report rep_20k = {0};
    expect(!io_print_export_sheet(
            m, lvl->id, &png_20k, &sh_20k, strbuf_str(&p20k),
            io_print_mock_render, &mc, &rep_20k));
    expect(!strbuf_empty(&rep_20k.err));

    map_free(m);
}


// -----------------------------------------------------------------------------
// export presets & (export-presets ...) persistence tests
// -----------------------------------------------------------------------------

static void t_export_preset_cfg(void)
{
    expect_eq(io_export_preset_count(), 5U);
    const struct io_export_preset *pm = io_export_preset_get(io_export_preset_print_match);
    require_not_null(pm);
    expect_str_eq(pm->key.str, "print-match");
    expect(!pm->opts.tile.enabled);
    expect_eq(pm->opts.ppi, 0U);
    expect_near(pm->opts.cell_in, 0.0, 1e-9);
    expect(io_print_opts_valid(&pm->opts));

    const struct io_export_preset *handout = io_export_preset_find(str_lit("handout"));
    require_not_null(handout);
    expect_eq(handout->opts.format, image_format_jpeg);
    expect_eq(handout->opts.size_cap_bytes, 10ULL << 20);
    expect(!handout->opts.tile.enabled);

    // Legacy ANSI D / A1 preset keys & labels resolve cleanly to Print (Match Map).
    const struct io_export_preset *leg1 = io_export_preset_find_any(str_lit("ansi-d-300"));
    const struct io_export_preset *leg2 = io_export_preset_find_any(str_lit("A1 (300 PPI)"));
    require_not_null(leg1);
    require_not_null(leg2);
    expect_eq(leg1->id, io_export_preset_print_match);
    expect_eq(leg2->id, io_export_preset_print_match);

    const struct io_export_preset *lt = io_export_preset_get(io_export_preset_letter_tiled);
    const struct io_export_preset *a4 = io_export_preset_get(io_export_preset_a4_tiled);
    require_not_null(lt);
    require_not_null(a4);
    expect(lt->opts.tile.enabled);
    expect_near(lt->opts.cell_in, 0.0, 1e-9);
    expect(a4->opts.tile.enabled);
    expect_near(a4->opts.cell_in, 0.0, 1e-9);
    expect(io_export_preset_is_builtin_name(str_lit("  VTT-WebP ")));

    locus_cleanup(io_export_preset_cfg_free) struct io_export_preset_cfg cfg = {0};
    io_export_preset_cfg_default(&cfg);

    // Built-in collision rejected.
    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def d =
        io_export_preset_def_from_builtin(io_export_preset_vtt_webp);
    expect(io_export_preset_def_valid(&d));
    expect(!io_export_preset_cfg_upsert(&cfg, &d));

    // Upsert user preset and set as default.
    strbuf_set_cstr(&d.name, "  Tabletop Custom  ");
    d.opts.format = image_format_webp;
    d.opts.quality = 78;
    d.opts.ppi = 200;
    d.opts.tile.enabled = true;
    d.opts.tile.paper = map_paper_custom;
    d.opts.tile.custom.w_in = 12.0;
    d.opts.tile.custom.h_in = 18.0;
    d.opts.size_cap_bytes = 4ULL << 20;
    expect(io_export_preset_cfg_upsert(&cfg, &d));
    expect_eq(cfg.user.len, 1U);
    expect_not_null(io_export_preset_cfg_find_user_c(&cfg, str_lit("  Tabletop Custom  ")));
    struct str found_key = str_nil();
    struct io_print_opts found_opts = {0};
    expect(io_export_preset_cfg_find_any(&cfg, str_lit("  tabletop custom  "), &found_key, &found_opts));
    expect(str_eq(found_key, str_lit("Tabletop Custom")));
    expect(io_print_opts_eq(&found_opts, &d.opts));
    expect(io_export_preset_cfg_find_any(&cfg, str_lit("  vtt-webp  "), &found_key, &found_opts));
    expect(str_eq(found_key, str_lit("vtt-webp")));
    strbuf_set_cstr(&cfg.default_name, "Tabletop Custom");

    locus_cleanup(io_export_preset_def_free) struct io_export_preset_def res =
        io_export_preset_cfg_resolve_default(&cfg);
    expect(io_export_preset_def_eq(&res, &d));

    // Config splice round-trip preserving unrelated forms.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
            test_tmp_dir_open("/tmp/locus_export_cfg_XXXXXX");
    require(tmp.ok);
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    path_join(&cfg_path, make_str_cstr(tmp.path), str_lit("locus.cfg"));
    const char *seed = "; keep comment\n(prefs (gpu-cache-mb 512))\n";
    test_write_file(test_loc_here(), strbuf_cstr(&cfg_path), seed, strlen(seed));

    expect(io_export_preset_cfg_save(&cfg, strbuf_str(&cfg_path)));

    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    expect(file_read_all(strbuf_str(&cfg_path), 1 << 20, &raw));
    expect(str_contains(strbuf_str(&raw), str_lit("; keep comment")));
    expect(str_contains(strbuf_str(&raw), str_lit("(prefs (gpu-cache-mb 512))")));
    expect(str_contains(strbuf_str(&raw), str_lit("(export-presets")));

    locus_cleanup(io_export_preset_cfg_free) struct io_export_preset_cfg loaded = {0};
    expect(io_export_preset_cfg_load(&loaded, strbuf_str(&cfg_path)));
    expect_str_eq(strbuf_cstr(&loaded.default_name), "Tabletop Custom");
    require(expect_eq(loaded.user.len, 1U));
    expect(io_export_preset_def_eq(&loaded.user.v[0], &d));

    // Remove clears default_name when matching (trimming surrounding whitespace).
    expect(io_export_preset_cfg_remove(&loaded, str_lit("  tabletop custom  ")));
    expect_eq(loaded.user.len, 0U);
    expect(strbuf_empty(&loaded.default_name));

    // Enforce max 64 user presets.
    for (size_t i = 0; i < io_max_user_export_presets; ++i) {
        strbuf_setf(&d.name, "User %zu", i);
        expect(io_export_preset_cfg_upsert(&loaded, &d));
    }
    strbuf_set_cstr(&d.name, "User 64");
    expect(!io_export_preset_cfg_upsert(&loaded, &d));

    // Malformed rejections.
    static const struct str bad_cfgs[] = {
        str_lit("(export-presets (preset (name \"A\") (quality 150)))"),
        str_lit("(export-presets (preset (name \"A\") (ppi 9999)))"),
        str_lit("(export-presets (preset (name \"A\") (tile (enabled true) (margin -1))))"),
        str_lit("(export-presets (preset (name \"handout\")))"),
        str_lit("(export-presets (preset (name \"Dup\")) (preset (name \"dup\")))"),
    };
    for (size_t i = 0; i < array_len(bad_cfgs); ++i) {
        test_stderr_clear();
        expect(!io_export_preset_cfg_load_mem(&cfg, str_lit("<bad>"), bad_cfgs[i]));
    }
    test_stderr_clear();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case print_tests[] = {
    test_case(print_plan_single_and_tiled),
    test_case(print_recommend_and_paths),
    test_case(print_export_sheet_chunks_marks_and_cap),
    test_case(export_preset_cfg),
};
