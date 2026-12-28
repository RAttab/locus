/* grid_test.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void grid_check_pt_near(
        struct test_loc loc, struct pt got, struct pt exp, double eps)
{
    test_scope_push(loc, "got=(%.12g,%.12g) exp=(%.12g,%.12g)",
            got.x, got.y, exp.x, exp.y);
    expect_near(got.x, exp.x, eps);
    expect_near(got.y, exp.y, eps);
    test_scope_pop();
}

static void grid_check_preset_case(
        struct test_loc loc, enum map_preset_id id, const char *key,
        uint32_t w, uint32_t h, uint32_t ppi)
{
    test_scope_push(loc, "preset=%s", key);
    const struct map_preset *p = map_preset_get(id);
    if (p) {
        expect_eq(p->id, id);
        expect(str_eq(p->key, make_str_cstr(key)));
        expect(p->label.len > 0);
        expect_eq(p->w, w);
        expect_eq(p->h, h);
        expect_eq(p->ppi, ppi);

        const struct map_preset *by_key = map_preset_find(make_str_cstr(key));
        expect(by_key == p);

        struct map_grid g = map_grid_from_preset(id);
        expect(map_grid_valid(&g));
        expect_eq(g.w, w);
        expect_eq(g.h, h);
        expect_eq(g.ppi, ppi);
    }
    else {
        expect_not_null(p);
    }
    test_scope_pop();
}

static void grid_check_hex_cell_roundtrip(
        struct test_loc loc, const struct map_grid *g, struct map_cell cell)
{
    test_scope_push(loc, "kind=%u col=%d row=%d", g->kind, cell.col, cell.row);
    struct map_axial ax = map_cell_to_axial(g->kind, cell);
    struct map_cell back = map_axial_to_cell(g->kind, ax);
    expect_eq(back.col, cell.col);
    expect_eq(back.row, cell.row);

    struct pt center = map_grid_cell_center(g, cell);
    struct pt ax_center = map_grid_axial_center(g, ax);
    grid_check_pt_near(loc, center, ax_center, 1e-12);

    struct map_cell hit = map_grid_pt_to_cell(g, center);
    expect_eq(hit.col, cell.col);
    expect_eq(hit.row, cell.row);
    test_scope_pop();
}

// 7-cell 1-ring brute-force oracle for hex snap: checks center + 6 neighbors.
static struct pt grid_hex_snap_oracle(const struct map_grid *g, struct pt world)
{
    static const struct map_axial dirs[7] = {
        {  0,  0 },
        {  1,  0 }, { -1,  0 },
        {  0,  1 }, {  0, -1 },
        {  1, -1 }, { -1,  1 },
    };

    struct map_axial base = map_grid_pt_to_axial(g, world);
    struct pt best = world;
    double best_d2 = INFINITY;
    bool have = false;

    for (size_t d = 0; d < array_len(dirs); ++d) {
        struct map_axial ax = make_map_axial(base.q + dirs[d].q, base.r + dirs[d].r);
        struct map_cell cell = map_axial_to_cell(g->kind, ax);

        if (g->snap.hex & map_hex_snap_center) {
            struct pt c = map_grid_cell_center(g, cell);
            double d2 = pt_dist2(world, c);
            if (!have || d2 < best_d2) { best = c; best_d2 = d2; have = true; }
        }
        if (g->snap.hex & map_hex_snap_vertex) {
            struct pt v[6] = {0};
            map_grid_hex_vertices(g, cell, v);
            for (size_t i = 0; i < 6; ++i) {
                double d2 = pt_dist2(world, v[i]);
                if (!have || d2 < best_d2) { best = v[i]; best_d2 = d2; have = true; }
            }
        }
        if (g->snap.hex & map_hex_snap_edge) {
            struct pt e[6] = {0};
            map_grid_hex_edges(g, cell, e);
            for (size_t i = 0; i < 6; ++i) {
                double d2 = pt_dist2(world, e[i]);
                if (!have || d2 < best_d2) { best = e[i]; best_d2 = d2; have = true; }
            }
        }
    }

    return have ? best : world;
}


// -----------------------------------------------------------------------------
// deterministic tests
// -----------------------------------------------------------------------------

static void t_grid_presets(void)
{
    expect_eq(map_preset_count(), 13UL);
    expect_null(map_preset_get(map_preset_nil));
    expect_null(map_preset_get(map_preset_len));
    expect_null(map_preset_at(13));
    expect_null(map_preset_find(str_nil()));
    expect_null(map_preset_find(str_lit("nonexistent")));

    grid_check_preset_case(test_loc_here(), map_preset_a4,          "a4",           8, 11, 300);
    grid_check_preset_case(test_loc_here(), map_preset_a3,          "a3",          11, 16, 300);
    grid_check_preset_case(test_loc_here(), map_preset_a2,          "a2",          16, 23, 300);
    grid_check_preset_case(test_loc_here(), map_preset_a1,          "a1",          23, 33, 300);
    grid_check_preset_case(test_loc_here(), map_preset_letter,      "letter",       8, 10, 300);
    grid_check_preset_case(test_loc_here(), map_preset_tabloid,     "tabloid",     11, 17, 300);
    grid_check_preset_case(test_loc_here(), map_preset_ansi_c,      "ansi_c",      18, 24, 300);
    grid_check_preset_case(test_loc_here(), map_preset_ansi_d,      "ansi_d",      24, 36, 300);
    grid_check_preset_case(test_loc_here(), map_preset_ansi_e,      "ansi_e",      36, 48, 300);
    grid_check_preset_case(test_loc_here(), map_preset_vtt_small,   "vtt_small",   20, 20,  70);
    grid_check_preset_case(test_loc_here(), map_preset_vtt_medium,  "vtt_medium",  30, 30, 100);
    grid_check_preset_case(test_loc_here(), map_preset_vtt_large,   "vtt_large",   40, 40, 140);
    grid_check_preset_case(test_loc_here(), map_preset_vtt_dungeon, "vtt_dungeon", 48, 32, 100);

    expect(map_preset_find(str_lit("ANSI_C")) == map_preset_get(map_preset_ansi_c));
    expect(map_preset_at(0) == map_preset_get(map_preset_a4));
    expect(map_preset_at(12) == map_preset_get(map_preset_vtt_dungeon));
}

static void t_grid_default_and_valid(void)
{
    struct map_grid g = map_grid_default();
    expect(map_grid_valid(&g));
    expect_eq(g.kind, map_grid_square);
    expect_eq(g.line, map_grid_line_solid);
    expect_eq(g.unit, map_unit_ft);
    expect_eq(g.snap.div, map_snap_full);
    expect_eq(g.snap.hex, map_hex_snap_all);
    expect(g.visible);
    expect_eq(g.ppi, map_grid_default_ppi);
    expect_near(g.cell.in, map_grid_default_cell_in, 0.0);
    expect_near(g.cell.scale, map_grid_default_cell_scale, 0.0);

    expect_near(map_unit_convert(5.0, map_unit_ft, map_unit_m), 1.524, 1e-12);
    expect_near(map_unit_convert(1.524, map_unit_m, map_unit_ft), 5.0, 1e-12);
    expect_near(map_unit_convert(5280.0, map_unit_ft, map_unit_mi), 1.0, 1e-12);
    expect_near(map_unit_convert(1.0, map_unit_mi, map_unit_km), 1.609344, 1e-12);
    expect_near(map_unit_convert(1000.0, map_unit_m, map_unit_km), 1.0, 1e-12);
    expect_near(map_unit_convert(5.0, map_unit_ft, map_unit_cells), 5.0, 0.0);
    expect_near(map_unit_convert(5.0, map_unit_cells, map_unit_m), 5.0, 0.0);
    expect(isnan(map_unit_convert(NAN, map_unit_ft, map_unit_m)));

    struct bbox bounds = map_grid_bounds(&g);
    expect_near(bounds.x0, 0.0, 0.0);
    expect_near(bounds.y0, 0.0, 0.0);
    expect_near(bounds.x1, (double) g.w, 0.0);
    expect_near(bounds.y1, (double) g.h, 0.0);

    expect(!map_grid_valid(nullptr));

    struct map_grid bad = g;
    bad.kind = map_grid_kind_len;
    expect(!map_grid_valid(&bad));

    bad = g; bad.line = map_grid_line_len;
    expect(!map_grid_valid(&bad));

    bad = g; bad.unit = map_unit_len;
    expect(!map_grid_valid(&bad));

    bad = g; bad.snap.div = 3;
    expect(!map_grid_valid(&bad));

    bad = g; bad.snap.hex = 1U << 3;
    expect(!map_grid_valid(&bad));

    bad = g; bad.w = 0;
    expect(!map_grid_valid(&bad));

    bad = g; bad.w = map_grid_max_dim + 1;
    expect(!map_grid_valid(&bad));

    bad = g; bad.h = 0;
    expect(!map_grid_valid(&bad));

    bad = g; bad.h = map_grid_max_dim + 1;
    expect(!map_grid_valid(&bad));

    bad = g; bad.ppi = map_grid_min_ppi - 1;
    expect(!map_grid_valid(&bad));

    bad = g; bad.ppi = map_grid_max_ppi + 1;
    expect(!map_grid_valid(&bad));

    bad = g; bad.cell.in = 0.0;
    expect(!map_grid_valid(&bad));

    bad = g; bad.cell.in = -0.5;
    expect(!map_grid_valid(&bad));

    bad = g; bad.cell.in = NAN;
    expect(!map_grid_valid(&bad));

    bad = g; bad.cell.in = INFINITY;
    expect(!map_grid_valid(&bad));

    bad = g; bad.cell.scale = 0.0;
    expect(!map_grid_valid(&bad));

    bad = g; bad.cell.scale = NAN;
    expect(!map_grid_valid(&bad));

    bad = g; bad.cell.scale = INFINITY;
    expect(!map_grid_valid(&bad));

    expect_eq(map_grid_kind_parse(str_lit("HEX_POINTY")), map_grid_hex_pointy);
    expect_eq(map_grid_kind_parse(str_lit("hex_flat")), map_grid_hex_flat);
    expect_eq(map_grid_kind_parse(str_lit("unknown")), map_grid_square);
    expect(str_eq(map_grid_kind_str(map_grid_hex_pointy), str_lit("hex_pointy")));

    expect_eq(map_grid_line_parse(str_lit("DASHED")), map_grid_line_dashed);
    expect_eq(map_grid_line_parse(str_lit("crosshair")), map_grid_line_crosshair);
    expect_eq(map_grid_line_parse(str_lit("dots")), map_grid_line_dots);
    expect_eq(map_grid_line_parse(str_nil()), map_grid_line_solid);
    expect(str_eq(map_grid_line_str(map_grid_line_crosshair), str_lit("crosshair")));

    expect_eq(map_unit_parse(str_lit("M")), map_unit_m);
    expect_eq(map_unit_parse(str_lit("mi")), map_unit_mi);
    expect_eq(map_unit_parse(str_lit("KM")), map_unit_km);
    expect_eq(map_unit_parse(str_lit("cells")), map_unit_cells);
    expect_eq(map_unit_parse(str_lit("unknown")), map_unit_ft);
    expect_eq(map_unit_parse(str_nil()), map_unit_ft);
    expect(str_eq(map_unit_str(map_unit_m), str_lit("m")));
    expect(str_eq(map_unit_str(map_unit_len), str_lit("?")));
}

static void t_grid_pixel_dim(void)
{
    struct map_grid g = map_grid_from_preset(map_preset_ansi_c);
    uint32_t pw = 0, ph = 0;
    expect(map_grid_pixel_dim(&g, &pw, &ph));
    expect_eq(pw, 18U * 300U);
    expect_eq(ph, 24U * 300U);

    // Exact image_dim_max (32768) boundary.
    g.w = 32;
    g.h = 32;
    g.ppi = 1024;
    expect(map_grid_pixel_dim(&g, &pw, &ph));
    expect_eq(pw, image_dim_max);
    expect_eq(ph, image_dim_max);

    // Exceeds image_dim_max.
    g.w = 33;
    expect(!map_grid_pixel_dim(&g, &pw, &ph));
    expect_eq(pw, 0U);
    expect_eq(ph, 0U);

    // uint32_t multiplication overflow.
    g.w = UINT32_MAX;
    g.h = 10;
    g.ppi = 2;
    expect(!map_grid_pixel_dim(&g, &pw, &ph));
    expect_eq(pw, 0U);
    expect_eq(ph, 0U);

    // Half-scale (0.5" cells) and 0.75" cells scale pixel dimensions cleanly.
    g = map_grid_from_preset(map_preset_ansi_c);
    g.cell.in = 0.5;
    expect(map_grid_pixel_dim(&g, &pw, &ph));
    expect_eq(pw, 18U * 150U);
    expect_eq(ph, 24U * 150U);

    g.w = 10;
    g.h = 10;
    g.ppi = 300;
    g.cell.in = 0.75;
    expect(map_grid_pixel_dim(&g, &pw, &ph));
    expect_eq(pw, 2250U);
    expect_eq(ph, 2250U);

    // Invalid, subnormal (rounds to < 1 px), or overflowing cell_in fail cleanly.
    g.cell.in = 0.0;
    expect(!map_grid_pixel_dim(&g, &pw, &ph));
    expect_eq(pw, 0U);
    expect_eq(ph, 0U);

    g.cell.in = -1.0;
    expect(!map_grid_pixel_dim(&g, &pw, &ph));
    g.cell.in = NAN;
    expect(!map_grid_pixel_dim(&g, &pw, &ph));
    g.cell.in = 1e-320;
    expect(!map_grid_pixel_dim(&g, &pw, &ph));
    g.cell.in = 1e308;
    expect(!map_grid_pixel_dim(&g, &pw, &ph));

    // Zero dims fail cleanly even with nullptr outs; single nullptr out param works.
    expect(!map_grid_pixel_dim(&g, &pw, nullptr));
    expect_eq(pw, 0U);
    g = map_grid_from_preset(map_preset_a4);
    expect(map_grid_pixel_dim(&g, &pw, nullptr));
    expect_eq(pw, 8U * 300U);
    expect(map_grid_pixel_dim(&g, nullptr, &ph));
    expect_eq(ph, 11U * 300U);

    g.w = 0;
    expect(!map_grid_pixel_dim(&g, nullptr, nullptr));
}

static void t_grid_square_transforms(void)
{
    struct map_grid g = map_grid_default();
    struct map_cell c = make_map_cell(-3, 7);
    struct map_axial ax = map_cell_to_axial(g.kind, c);
    expect_eq(ax.q, -3);
    expect_eq(ax.r, 7);
    expect(map_cell_eq(map_axial_to_cell(g.kind, ax), c));

    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&g, make_map_cell(0, 0)), make_pt(0.5, 0.5), 1e-12);
    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&g, make_map_cell(-1, -2)), make_pt(-0.5, -1.5), 1e-12);

    expect(map_cell_eq(map_grid_pt_to_cell(&g, make_pt(0.0, 0.0)), make_map_cell(0, 0)));
    expect(map_cell_eq(map_grid_pt_to_cell(&g, make_pt(-0.1, -0.1)), make_map_cell(-1, -1)));
    expect(map_cell_eq(map_grid_pt_to_cell(&g, make_pt(19.99, 19.99)), make_map_cell(19, 19)));

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    map_grid_fmt_cell(make_map_cell(-4, 12), &buf);
    expect_str_eq(strbuf_cstr(&buf), "-4, 12");

    map_grid_fmt_pt(&g, make_pt(3.75, -1.25), &buf);
    expect_str_eq(strbuf_cstr(&buf), "3, -2");
}

static void t_grid_hex_transforms(void)
{
    const double r = 1.0 / sqrt(3.0);

    // Pointy-top hex (odd-r).
    struct map_grid gp = map_grid_default();
    gp.kind = map_grid_hex_pointy;
    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&gp, make_map_cell(0, 0)), make_pt(0.5, r), 1e-12);
    // Odd row 1 shifts +0.5 in X; negative odd row -1 ALSO shifts +0.5 in X.
    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&gp, make_map_cell(0, 1)), make_pt(1.0, 2.5 * r), 1e-12);
    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&gp, make_map_cell(0, -1)), make_pt(1.0, -0.5 * r), 1e-12);
    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&gp, make_map_cell(0, -2)), make_pt(0.5, -2.0 * r), 1e-12);

    // Flat-top hex (odd-q).
    struct map_grid gf = map_grid_default();
    gf.kind = map_grid_hex_flat;
    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&gf, make_map_cell(0, 0)), make_pt(r, 0.5), 1e-12);
    // Odd col 1 shifts +0.5 in Y; negative odd col -1 ALSO shifts +0.5 in Y.
    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&gf, make_map_cell(1, 0)), make_pt(2.5 * r, 1.0), 1e-12);
    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&gf, make_map_cell(-1, 0)), make_pt(-0.5 * r, 1.0), 1e-12);
    grid_check_pt_near(test_loc_here(),
            map_grid_cell_center(&gf, make_map_cell(-2, 0)), make_pt(-2.0 * r, 0.5), 1e-12);

    // Round-trip sweeps including negative overhangs.
    for (int32_t row = -6; row <= 6; ++row) {
        for (int32_t col = -6; col <= 6; ++col) {
            grid_check_hex_cell_roundtrip(test_loc_here(), &gp, make_map_cell(col, row));
            grid_check_hex_cell_roundtrip(test_loc_here(), &gf, make_map_cell(col, row));
        }
    }

    // Verify 6 neighbors are at exact unit distance 1.0 and vertices/edges match geometry.
    const struct map_grid *hex_grids[2] = { &gp, &gf };
    for (size_t gi = 0; gi < 2; ++gi) {
        const struct map_grid *g = hex_grids[gi];
        struct map_cell c = make_map_cell(-2, -3);
        struct map_axial ax = map_cell_to_axial(g->kind, c);
        struct pt center = map_grid_cell_center(g, c);

        static const struct map_axial dirs[6] = {
            { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, -1 }, { -1, 1 }
        };
        for (size_t d = 0; d < 6; ++d) {
            struct pt nc = map_grid_axial_center(
                    g, make_map_axial(ax.q + dirs[d].q, ax.r + dirs[d].r));
            expect_near(pt_dist(center, nc), 1.0, 1e-12);
        }

        struct pt verts[6] = {0}, edges[6] = {0};
        map_grid_hex_vertices(g, c, verts);
        map_grid_hex_edges(g, c, edges);
        for (size_t i = 0; i < 6; ++i) {
            size_t next = (i + 1) % 6;
            expect_near(pt_dist(center, verts[i]), r, 1e-12);
            expect_near(pt_dist(verts[i], verts[next]), r, 1e-12);
            expect_near(pt_dist(center, edges[i]), 0.5, 1e-12);
            grid_check_pt_near(test_loc_here(), edges[i], pt_mid(verts[i], verts[next]), 1e-12);
        }
    }
}

static void t_grid_extreme_and_nonfinite(void)
{
    const enum map_grid_kind kinds[3] = {
        map_grid_square, map_grid_hex_pointy, map_grid_hex_flat
    };

    for (size_t ki = 0; ki < 3; ++ki) {
        struct map_grid g = map_grid_default();
        g.kind = kinds[ki];

        struct pt bad_pts[] = {
            make_pt(NAN, 0.0),
            make_pt(0.0, NAN),
            make_pt(0.0, INFINITY),
            make_pt(-INFINITY, 1.0),
            make_pt(1.0, -INFINITY),
        };
        for (size_t i = 0; i < array_len(bad_pts); ++i) {
            struct map_axial ax = map_grid_pt_to_axial(&g, bad_pts[i]);
            expect_eq(ax.q, 0);
            expect_eq(ax.r, 0);
            struct map_cell cell = map_grid_pt_to_cell(&g, bad_pts[i]);
            expect_eq(cell.col, 0);
            expect_eq(cell.row, 0);
            struct pt sn = map_grid_snap(&g, bad_pts[i]);
            expect(isnan(bad_pts[i].x) ? isnan(sn.x) : sn.x == bad_pts[i].x);
            expect(isnan(bad_pts[i].y) ? isnan(sn.y) : sn.y == bad_pts[i].y);
        }

        struct map_cell hi = map_grid_pt_to_cell(&g, make_pt(1e18, -1e18));
        if (g.kind == map_grid_square) {
            expect_eq(hi.col, INT32_MAX);
            expect_eq(hi.row, INT32_MIN);
        }
        else {
            expect(hi.col > 0);
            expect(hi.row < 0);
            expect(pt_finite(map_grid_cell_center(&g, hi)));
        }

        struct map_cell huge = map_grid_pt_to_cell(&g, make_pt(1e308, -1e308));
        expect(pt_finite(map_grid_cell_center(&g, huge)));
        if (g.kind == map_grid_square) {
            expect_eq(huge.col, INT32_MAX);
            expect_eq(huge.row, INT32_MIN);
        }
        struct strbuf fmt = {0};
        map_grid_fmt_pt(&g, make_pt(1e18, -1e18), &fmt);
        expect(fmt.len > 0);
        strbuf_free(&fmt);
    }

    // Exact INT32_MIN / INT32_MAX clamping in axial/offset shifts and square coords.
    expect_eq(map_axial_to_cell(map_grid_hex_pointy, make_map_axial(INT32_MAX, 10)).col, INT32_MAX);
    expect_eq(map_axial_to_cell(map_grid_hex_pointy, make_map_axial(INT32_MIN, -10)).col, INT32_MIN);
    expect_eq(map_cell_to_axial(map_grid_hex_flat, make_map_cell(10, INT32_MIN)).r, INT32_MIN);
    expect_eq(map_cell_to_axial(map_grid_hex_flat, make_map_cell(-10, INT32_MAX)).r, INT32_MAX);
}

static void t_grid_snap_square_and_hex(void)
{
    struct map_grid gs = map_grid_default();
    gs.snap.div = map_snap_full;
    grid_check_pt_near(test_loc_here(),
            map_grid_snap(&gs, make_pt(2.3, -1.6)), make_pt(2.0, -2.0), 1e-12);

    gs.snap.div = map_snap_half;
    grid_check_pt_near(test_loc_here(),
            map_grid_snap(&gs, make_pt(2.3, -1.6)), make_pt(2.5, -1.5), 1e-12);

    gs.snap.div = map_snap_quarter;
    grid_check_pt_near(test_loc_here(),
            map_grid_snap(&gs, make_pt(2.14, -1.62)), make_pt(2.25, -1.5), 1e-12);
    grid_check_pt_near(test_loc_here(),
            map_grid_snap(&gs, make_pt(1e308, -1e308)), make_pt(1e308, -1e308), 0.0);

    gs.snap.div = 0;
    grid_check_pt_near(test_loc_here(),
            map_grid_snap(&gs, make_pt(2.3, -1.6)), make_pt(2.0, -2.0), 1e-12);
    struct pt sq_neg0 = map_grid_snap(&gs, make_pt(-0.0, -0.0));
    expect(sq_neg0.x == 0.0 && !signbit(sq_neg0.x));
    expect(sq_neg0.y == 0.0 && !signbit(sq_neg0.y));
    struct pt sq_round_neg0 = map_grid_snap(&gs, make_pt(-0.1, -0.1));
    expect(sq_round_neg0.x == 0.0 && !signbit(sq_round_neg0.x));
    expect(sq_round_neg0.y == 0.0 && !signbit(sq_round_neg0.y));

    struct map_grid gp = map_grid_default();
    gp.kind = map_grid_hex_pointy;
    gp.snap.hex = map_hex_snap_nil;
    struct pt raw = make_pt(1.234, 2.567);
    grid_check_pt_near(test_loc_here(), map_grid_snap(&gp, raw), raw, 0.0);

    // Center snap inside cell (0,0).
    gp.snap.hex = map_hex_snap_center;
    struct pt c00 = map_grid_cell_center(&gp, make_map_cell(0, 0));
    grid_check_pt_near(test_loc_here(),
            map_grid_snap(&gp, make_pt(c00.x + 0.12, c00.y - 0.15)), c00, 1e-12);

    // Vertex snap near vertex 1 of (0, 0).
    gp.snap.hex = map_hex_snap_vertex;
    struct pt verts[6] = {0};
    map_grid_hex_vertices(&gp, make_map_cell(0, 0), verts);
    grid_check_pt_near(test_loc_here(),
            map_grid_snap(&gp, make_pt(verts[1].x + 0.02, verts[1].y - 0.04)),
            verts[1], 1e-12);

    // Edge snap near edge 5 of (0, 0).
    gp.snap.hex = map_hex_snap_edge;
    struct pt edges[6] = {0};
    map_grid_hex_edges(&gp, make_map_cell(0, 0), edges);
    grid_check_pt_near(test_loc_here(),
            map_grid_snap(&gp, make_pt(edges[5].x - 0.03, edges[5].y + 0.02)),
            edges[5], 1e-12);

    // Extreme (1e308, -1e308) and subnormal (0.5, 1e-320) hex snapping.
    struct map_grid gf = map_grid_default();
    gf.kind = map_grid_hex_flat;
    gp.snap.hex = map_hex_snap_all;
    gf.snap.hex = map_hex_snap_all;

    expect(pt_finite(map_grid_snap(&gp, make_pt(1e308, -1e308))));
    expect(pt_finite(map_grid_snap(&gf, make_pt(1e308, -1e308))));

    struct pt sub_pt = make_pt(0.5, 1e-320);
    grid_check_pt_near(test_loc_here(),
            map_grid_snap(&gp, sub_pt), make_pt(0.5, 0.0), 1e-12);
    struct pt sub_gf = map_grid_snap(&gf, sub_pt);
    expect(pt_finite(sub_gf));
    grid_check_pt_near(test_loc_here(),
            sub_gf, grid_hex_snap_oracle(&gf, sub_pt), 1e-12);
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void grid_fuzz_check_bounds_and_enums(struct test_fuzz *fz)
{
    static const enum map_grid_kind kinds[3] = {
        map_grid_square, map_grid_hex_pointy, map_grid_hex_flat
    };
    static const enum map_grid_line lines[4] = {
        map_grid_line_solid, map_grid_line_dashed,
        map_grid_line_crosshair, map_grid_line_dots
    };
    static const enum map_unit units[5] = {
        map_unit_ft, map_unit_m, map_unit_mi, map_unit_km, map_unit_cells
    };
    enum map_grid_kind kind = kinds[test_fuzz_index(fz, 3)];
    enum map_grid_line line = lines[test_fuzz_index(fz, 4)];
    enum map_unit unit = units[test_fuzz_index(fz, 5)];
    expect_eq(map_grid_kind_parse(map_grid_kind_str(kind)), kind);
    expect_eq(map_grid_line_parse(map_grid_line_str(line)), line);
    expect_eq(map_unit_parse(map_unit_str(unit)), unit);

    struct map_grid g = map_grid_default();
    g.kind = kind;
    g.line = line;
    g.unit = unit;
    static const double cell_ins[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 };
    g.w = (uint32_t) test_fuzz_range(fz, 1, map_grid_max_dim);
    g.h = (uint32_t) test_fuzz_range(fz, 1, map_grid_max_dim);
    g.ppi = (uint32_t) test_fuzz_range(fz, map_grid_min_ppi, map_grid_max_ppi);
    g.cell.in = cell_ins[test_fuzz_index(fz, array_len(cell_ins))];

    uint32_t pw = 0, ph = 0;
    bool dim_ok = map_grid_pixel_dim(&g, &pw, &ph);
    double exp_dw = round(((double) g.w * (double) g.ppi) * g.cell.in);
    double exp_dh = round(((double) g.h * (double) g.ppi) * g.cell.in);
    bool exp_ok = exp_dw >= 1.0 && exp_dh >= 1.0 &&
                  exp_dw <= (double) image_dim_max &&
                  exp_dh <= (double) image_dim_max;
    expect_eq(dim_ok, exp_ok);
    if (dim_ok) {
        expect_eq(pw, (uint32_t) exp_dw);
        expect_eq(ph, (uint32_t) exp_dh);
    }

    static const double bad_coords[] = { NAN, INFINITY, -INFINITY };
    struct pt bad = make_pt(
            bad_coords[test_fuzz_index(fz, 3)],
            bad_coords[test_fuzz_index(fz, 3)]);
    struct map_cell bad_c = map_grid_pt_to_cell(&g, bad);
    expect_eq(bad_c.col, 0);
    expect_eq(bad_c.row, 0);

    static const int32_t edge_i32[] = { INT32_MIN, INT32_MIN + 1, -1000000, 1000000, INT32_MAX - 1, INT32_MAX };
    struct map_cell big_c = make_map_cell(
            edge_i32[test_fuzz_index(fz, array_len(edge_i32))],
            edge_i32[test_fuzz_index(fz, array_len(edge_i32))]);
    struct map_axial big_ax = map_cell_to_axial(g.kind, big_c);
    struct map_cell back_c = map_axial_to_cell(g.kind, big_ax);
    expect(pt_finite(map_grid_cell_center(&g, big_c)));
    expect(pt_finite(map_grid_cell_center(&g, back_c)));

    static const double edge_f64[] = {
        NAN, INFINITY, -INFINITY, -1.0, -0.0, 0.0,
        1e-320, 1e-12, 0.5, 1.0, 24.0, 1e6, 1e308,
    };
    double fw = edge_f64[test_fuzz_index(fz, array_len(edge_f64))];
    double fh = edge_f64[test_fuzz_index(fz, array_len(edge_f64))];
    double fm = edge_f64[test_fuzz_index(fz, array_len(edge_f64))];
    double fc = edge_f64[test_fuzz_index(fz, array_len(edge_f64))];
    uint32_t out_w = 0, out_h = 0;
    if (map_paper_fit_cells(fw, fh, fm, fc, &out_w, &out_h)) {
        expect_ge(out_w, 1U);
        expect_le(out_w, map_grid_max_dim);
        expect_ge(out_h, 1U);
        expect_le(out_h, map_grid_max_dim);
    }

    locus_cleanup(map_preset_def_free) struct map_preset_def pd = {
        .name = strbuf_from(str_lit("FuzzPreset")),
        .mode = test_fuzz_bool(fz) ? map_size_print : map_size_grid,
        .w = g.w,
        .h = g.h,
        .paper = {
            .id = map_paper_custom,
            .unit = test_fuzz_bool(fz) ? map_paper_mm : map_paper_in,
            .w_in = fw,
            .h_in = fh,
            .margin_in = fm,
        },
        .kind = g.kind,
        .unit = g.unit,
        .cell = { .in = fc, .scale = fc },
        .ppi = g.ppi,
    };
    struct map_grid pg = {0};
    if (map_preset_def_valid(&pd, &pg)) {
        expect(map_grid_valid(&pg));
        expect(map_preset_def_eq(&pd, &pd));
    }
}

static void grid_fuzz_one(struct test_fuzz *fz)
{
    static const enum map_grid_kind kinds[3] = {
        map_grid_square, map_grid_hex_pointy, map_grid_hex_flat
    };
    static const enum map_snap_div divs[3] = {
        map_snap_full, map_snap_half, map_snap_quarter
    };

    struct map_grid g = map_grid_default();
    g.kind = kinds[test_fuzz_index(fz, 3)];
    g.snap.div = divs[test_fuzz_index(fz, 3)];
    g.snap.hex = (enum map_hex_snap) test_fuzz_range(fz, 0, map_hex_snap_all);

    double wx = test_fuzz_f64(fz, -20.0, 20.0);
    double wy = test_fuzz_f64(fz, -20.0, 20.0);
    struct pt world = make_pt(wx, wy);

    struct map_axial ax = map_grid_pt_to_axial(&g, world);
    struct map_cell cell = map_grid_pt_to_cell(&g, world);
    struct map_cell from_ax = map_axial_to_cell(g.kind, ax);
    expect_eq(cell.col, from_ax.col);
    expect_eq(cell.row, from_ax.row);

    struct map_axial back_ax = map_cell_to_axial(g.kind, cell);
    expect_eq(back_ax.q, ax.q);
    expect_eq(back_ax.r, ax.r);

    struct pt center = map_grid_cell_center(&g, cell);
    struct map_cell round_cell = map_grid_pt_to_cell(&g, center);
    expect_eq(round_cell.col, cell.col);
    expect_eq(round_cell.row, cell.row);

    if (g.kind != map_grid_square) {
        const double r = 1.0 / sqrt(3.0);
        struct pt verts[6] = {0}, edges[6] = {0};
        map_grid_hex_vertices(&g, cell, verts);
        map_grid_hex_edges(&g, cell, edges);
        for (size_t i = 0; i < 6; ++i) {
            size_t next = (i + 1) % 6;
            expect_near(pt_dist(center, verts[i]), r, 1e-12);
            expect_near(pt_dist(center, edges[i]), 0.5, 1e-12);
            grid_check_pt_near(test_loc_here(), edges[i], pt_mid(verts[i], verts[next]), 1e-12);
        }
    }

    struct pt snapped = map_grid_snap(&g, world);
    if (g.kind == map_grid_square) {
        double step = 1.0 / (double) g.snap.div;
        expect_le(pt_dist(world, snapped), 0.5 * sqrt(2.0) * step + 1e-12);
    }
    else if (g.snap.hex == map_hex_snap_nil) {
        grid_check_pt_near(test_loc_here(), snapped, world, 0.0);
    }
    else {
        struct pt oracle = grid_hex_snap_oracle(&g, world);
        expect_near(pt_dist2(world, snapped), pt_dist2(world, oracle), 1e-12);
    }

    grid_fuzz_check_bounds_and_enums(fz);
}

static void t_grid_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(512);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        grid_fuzz_one(&fz);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case grid_tests[] = {
    test_case(grid_presets),
    test_case(grid_default_and_valid),
    test_case(grid_pixel_dim),
    test_case(grid_square_transforms),
    test_case(grid_hex_transforms),
    test_case(grid_extreme_and_nonfinite),
    test_case(grid_snap_square_and_hex),
    test_fuzz_case(grid_fuzz),
};
