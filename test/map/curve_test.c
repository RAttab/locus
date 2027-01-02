/* curve_test.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct pt mcurve_eval_cubic(
        struct pt p0, struct pt c1, struct pt c2, struct pt p3, double t)
{
    double u = 1.0 - t;
    double u2 = u * u;
    double t2 = t * t;
    return make_pt(
            u2 * u * p0.x + 3.0 * u2 * t * c1.x +
                3.0 * u * t2 * c2.x + t2 * t * p3.x,
            u2 * u * p0.y + 3.0 * u2 * t * c1.y +
                3.0 * u * t2 * c2.y + t2 * t * p3.y);
}

static struct pt mcurve_eval_quad(struct pt p0, struct pt p1, struct pt p2, double t)
{
    double u = 1.0 - t;
    return make_pt(
            u * u * p0.x + 2.0 * u * t * p1.x + t * t * p2.x,
            u * u * p0.y + 2.0 * u * t * p1.y + t * t * p2.y);
}

static struct map_curve mcurve_make_poly(
        const struct pt *pts, size_t len, bool closed)
{
    struct map_curve c = { .closed = closed };
    for (size_t i = 0; i < len; ++i)
        map_curve_push(&c, pts[i]);
    return c;
}

static void mcurve_check_flat_invariants(
        struct test_loc loc, const struct map_curve *c,
        const struct map_curve_flat *f)
{
    test_scope_push(loc, "pts=%zu closed=%d", f->pts.len, f->closed);
    size_t seg_count = map_curve_seg_count(c);
    require(expect_ge(f->pts.len, 1UL));
    expect_eq(f->closed, c->closed);
    expect_eq(f->arc_s.len, f->pts.len + (f->closed ? 1UL : 0UL));
    expect_eq(f->edge.seg.len, f->pts.len - (!f->closed ? 1UL : 0UL));
    expect_eq(f->edge.t0.len, f->edge.seg.len);
    expect_eq(f->edge.t1.len, f->edge.seg.len);
    expect_eq(f->seg.s0.len, seg_count);
    expect_eq(f->seg.s1.len, seg_count);
    expect(isfinite(f->total_len) && f->total_len >= 0.0);
    expect(bbox_valid(f->bounds));

    for (size_t i = 0; i < f->pts.len; ++i) {
        expect(pt_finite(f->pts.v[i]));
        expect(bbox_contains(f->bounds, f->pts.v[i]));
    }

    expect_near(f->arc_s.v[0], 0.0, 0.0);
    expect_near(f->arc_s.v[f->arc_s.len - 1], f->total_len, 1e-12);
    double sum = 0.0;
    uint32_t prev_seg = 0;
    for (size_t e = 0; e < f->edge.seg.len; ++e) {
        struct pt a = f->pts.v[e];
        struct pt b = f->pts.v[(e + 1) % f->pts.len];
        sum += pt_dist(a, b);
        expect_near(f->arc_s.v[e + 1], sum, 1e-9 * locus_max(1.0, sum));
        expect_ge(f->arc_s.v[e + 1], f->arc_s.v[e]);
        expect_lt(f->edge.seg.v[e], (uint32_t) seg_count);
        expect_ge(f->edge.seg.v[e], prev_seg);
        prev_seg = f->edge.seg.v[e];
        expect_ge(f->edge.t0.v[e], 0.0);
        expect_le(f->edge.t0.v[e], f->edge.t1.v[e]);
        expect_le(f->edge.t1.v[e], 1.0);
        bool same_seg = (e > 0 && f->edge.seg.v[e] == f->edge.seg.v[e - 1]);
        if (!same_seg) expect_near(f->edge.t0.v[e], 0.0, 0.0);
        else expect_near(f->edge.t0.v[e], f->edge.t1.v[e - 1], 0.0);
        if (e + 1 == f->edge.seg.len || f->edge.seg.v[e + 1] != f->edge.seg.v[e])
            expect_near(f->edge.t1.v[e], 1.0, 0.0);
    }

    for (size_t s = 0; s < seg_count; ++s) {
        expect_le(f->seg.s0.v[s], f->seg.s1.v[s]);
        if (s == 0) expect_near(f->seg.s0.v[s], 0.0, 0.0);
        if (s + 1 < seg_count) expect_near(f->seg.s1.v[s], f->seg.s0.v[s + 1], 1e-12);
        else expect_near(f->seg.s1.v[s], f->total_len, 1e-12);
    }

    for (size_t i = 0; i < f->self_hits.len; ++i) {
        expect_lt(f->self_hits.v[i], (uint32_t) seg_count);
        if (i > 0) expect_gt(f->self_hits.v[i], f->self_hits.v[i - 1]);
    }
    test_scope_pop();
}

static void mcurve_check_roundtrip_t(
        const struct map_curve_flat *f, const struct map_curve_sample *samp,
        uint32_t seg_ix, double seg_t)
{
    double seg_len = f->seg.s1.v[seg_ix] - f->seg.s0.v[seg_ix];
    double s_ulp = DBL_EPSILON * locus_max(1.0, fabs(f->seg.s1.v[seg_ix]));
    if (seg_len <= fmax(1e-9, 16.0 * s_ulp)) return;

    double bt = locus_bound(seg_t, 0.0, 1.0);
    if (bt == 0.0) {
        expect((samp->seg.ix == seg_ix && fabs(samp->seg.t) <= 1e-9) ||
               (seg_ix > 0 && samp->seg.ix == seg_ix - 1 &&
                fabs(samp->seg.t - 1.0) <= 1e-9));
        return;
    }
    if (bt == 1.0) {
        expect((samp->seg.ix == seg_ix && fabs(samp->seg.t - 1.0) <= 1e-9) ||
               (samp->seg.ix == seg_ix + 1 && fabs(samp->seg.t) <= 1e-9));
        return;
    }
    if (fmin(bt, 1.0 - bt) * seg_len <= 4.0 * s_ulp) return;

    expect_eq(samp->seg.ix, seg_ix);
    // seg_to_arc -> eval_arc passes a single cumulative double s, so
    // an edge of arc length edge_ds and span edge_dt incurs up to
    // 0.5 * ulp(s) * (edge_dt / edge_ds) quantization error.
    double edge_ds = seg_len;
    double edge_dt = 1.0;
    for (size_t e = 0; e < f->edge.seg.len; ++e) {
        if (f->edge.seg.v[e] == seg_ix && bt <= f->edge.t1.v[e]) {
            edge_ds = f->arc_s.v[e + 1] - f->arc_s.v[e];
            edge_dt = f->edge.t1.v[e] - f->edge.t0.v[e];
            break;
        }
    }
    double t_eps = (edge_ds > 0.0)
        ? (1e-7 + 4.0 * s_ulp * (edge_dt / edge_ds))
        : (1e-7 + edge_dt);
    expect_near(samp->seg.t, bt, t_eps);
}

static void mcurve_check_roundtrip(
        struct test_loc loc, const struct map_curve_flat *f,
        uint32_t seg_ix, double seg_t)
{
    test_scope_push(loc, "seg=%u t=%g", seg_ix, seg_t);
    double s = -1.0;
    require(map_curve_seg_to_arc(f, seg_ix, seg_t, &s));
    expect_ge(s, f->seg.s0.v[seg_ix] - 1e-12);
    expect_le(s, f->seg.s1.v[seg_ix] + 1e-12);

    struct map_curve_sample samp = {0};
    require(map_curve_eval_arc(f, s, &samp));
    expect(pt_finite(samp.pos));
    expect(pt_finite(samp.tan));
    if (f->total_len > 1e-12)
        expect_near(pt_len(samp.tan), 1.0, 1e-9);
    expect_near(samp.arc_s, s, 1e-12);

    mcurve_check_roundtrip_t(f, &samp, seg_ix, seg_t);

    struct map_curve_sample hit = {0};
    double d2 = -1.0;
    require(map_curve_closest(f, samp.pos, &hit, &d2));
    expect_le(d2, 1e-12 * locus_max(1.0, bbox_max_abs(f->bounds)));
    map_test_check_pt_near(loc, hit.pos, samp.pos, 1e-6);
    test_scope_pop();
}

static bool mcurve_has_hit(const struct map_curve_flat *f, uint32_t seg_ix)
{
    for (size_t i = 0; i < f->self_hits.len; ++i)
        if (f->self_hits.v[i] == seg_ix) return true;
    return false;
}


// -----------------------------------------------------------------------------
// lifecycle, validation & bounds
// -----------------------------------------------------------------------------

static void t_map_curve_lifecycle(void)
{
    struct map_curve empty = {0};
    expect(!map_curve_valid(nullptr));
    expect(!map_curve_valid(&empty));
    expect_eq(map_curve_seg_count(&empty), 0UL);

    map_curve_push(&empty, make_pt(1.0, 2.0));
    expect(!map_curve_valid(&empty));
    map_curve_push(&empty, make_pt(5.0, 6.0));
    expect(map_curve_valid(&empty));
    expect_eq(map_curve_seg_count(&empty), 1UL);

    // 2-point closed loop is valid and has 2 logical segments.
    expect(map_curve_set_closed(&empty, true));
    expect(map_curve_valid(&empty));
    expect_eq(map_curve_seg_count(&empty), 2UL);

    // Invalid pos, negative/NaN fillet, bad kind, non-finite bulge/handles.
    struct map_curve bad = map_curve_clone(&empty);
    bad.pts.v[0].pos.x = NAN;
    expect(!map_curve_valid(&bad));
    bad.pts.v[0].pos.x = 1.0;
    bad.pts.v[0].fillet = -0.1;
    expect(!map_curve_valid(&bad));
    bad.pts.v[0].fillet = NAN;
    expect(!map_curve_valid(&bad));
    bad.pts.v[0].fillet = 0.0;
    bad.segs.v[0].kind = (enum map_seg_kind) 99;
    expect(!map_curve_valid(&bad));
    bad.segs.v[0].kind = map_seg_bulge;
    bad.segs.v[0].bulge = INFINITY;
    expect(!map_curve_valid(&bad));
    bad.segs.v[0] = (struct map_curve_seg) { .kind = map_seg_quad, .c1 = make_pt(NAN, 0.0) };
    expect(!map_curve_valid(&bad));
    bad.segs.v[0] = (struct map_curve_seg) {
        .kind = map_seg_cubic, .c1 = make_pt(2.0, 3.0), .c2 = make_pt(0.0, -INFINITY),
    };
    expect(!map_curve_valid(&bad));
    bad.segs.len = 1;
    expect(!map_curve_valid(&bad));
    map_curve_free(&bad);
    map_curve_free(&bad); // double free safe

    // Shift & bounds.
    struct map_curve c = map_curve_clone(&empty);
    expect(map_curve_set_closed(&c, false));
    map_curve_bend_cubic(&c, 0, 0.5, make_pt(3.0, 10.0));
    struct bbox ctrl = map_curve_ctrl_bounds(&c);
    struct bbox bb = map_curve_bounds(&c, 1.5);
    expect(bbox_valid(ctrl));
    expect(bbox_contains_bbox(ctrl, make_bbox(1.0, 2.0, 5.0, 6.0)));
    expect(bbox_contains_bbox(bb, make_bbox(-0.5, 0.5, 6.5, 11.5)));

    expect(map_curve_shift(&c, 10.0, -20.0));
    struct bbox shifted = map_curve_ctrl_bounds(&c);
    expect_near(shifted.x0, ctrl.x0 + 10.0, 1e-12);
    expect_near(shifted.y0, ctrl.y0 - 20.0, 1e-12);
    expect_near(shifted.x1, ctrl.x1 + 10.0, 1e-12);
    expect_near(shifted.y1, ctrl.y1 - 20.0, 1e-12);

    // Invalid/empty curve bounds and overflowing pad return invalid bbox (not bbox_nil()).
    locus_cleanup(map_curve_free) struct map_curve nil_c = {0};
    expect(!bbox_valid(map_curve_ctrl_bounds(&nil_c)));
    expect(!bbox_valid(map_curve_bounds(&nil_c, 0.0)));
    locus_cleanup(map_curve_free) struct map_curve nonfinite_c = {0};
    map_curve_push(&nonfinite_c, make_pt(NAN, 0.0));
    expect(!bbox_valid(map_curve_ctrl_bounds(&nonfinite_c)));
    locus_cleanup(map_curve_free) struct map_curve ovf_c = {0};
    map_curve_push(&ovf_c, make_pt(1e308, 0.0));
    map_curve_push(&ovf_c, make_pt(1.1e308, 0.0));
    expect(!bbox_valid(map_curve_bounds(&ovf_c, 1e308)));

    map_curve_free(&c);
    map_curve_free(&empty);
}


// -----------------------------------------------------------------------------
// flattening across segment kinds
// -----------------------------------------------------------------------------

static void t_map_curve_flatten_kinds(void)
{
    static const struct pt sq[] = {
        { 0.0, 0.0 },
        { 10.0, 0.0 },
        { 10.0, 10.0 },
        { 0.0, 10.0 },
    };

    // Open & closed straight polylines.
    {
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(sq, 4, false);
        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 0.05, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
        expect_eq(f.pts.len, 4UL);
        expect_near(f.total_len, 30.0, 1e-12);
        expect(bbox_eq(f.bounds, make_bbox(0.0, 0.0, 10.0, 10.0)));

        expect(map_curve_set_closed(&c, true));
        require(map_curve_flatten(&c, 0.05, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
        expect_eq(f.pts.len, 4UL);
        expect_near(f.total_len, 40.0, 1e-12);
    }

    // Semicircle bulge (bulge = 1.0, chord 10 -> radius 5, arc = 5 * pi) & Y-down bow.
    {
        static const struct pt line[] = { { 0.0, 0.0 }, { 10.0, 0.0 } };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(line, 2, false);
        map_curve_set_bulge(&c, 0, 1.0);
        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 1e-3, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
        expect_near(f.total_len, 5.0 * M_PI, 0.02);
        expect_lt(f.bounds.y0, -4.9);

        map_curve_set_bulge(&c, 0, -1.0);
        require(map_curve_flatten(&c, 1e-3, &f));
        expect_gt(f.bounds.y1, 4.9);
    }

    // Quadratic & cubic flattening.
    {
        static const struct pt line[] = { { 0.0, 0.0 }, { 20.0, 0.0 } };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(line, 2, false);
        c.segs.v[0] = (struct map_curve_seg) {
            .kind = map_seg_quad, .c1 = make_pt(10.0, -12.0),
        };
        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 0.01, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
        expect_gt(f.pts.len, 4UL);
        expect_gt(f.total_len, 20.0);
        struct map_curve_sample qmid = {0};
        double qs = 0.0;
        require(map_curve_seg_to_arc(&f, 0, 0.5, &qs));
        require(map_curve_eval_arc(&f, qs, &qmid));
        struct pt qexp = mcurve_eval_quad(line[0], make_pt(10.0, -12.0), line[1], 0.5);
        map_test_check_pt_near(test_loc_here(), qmid.pos, qexp, 0.25);

        // S-curve cubic.
        c.segs.v[0] = (struct map_curve_seg) {
            .kind = map_seg_cubic,
            .c1 = make_pt(5.0, -15.0),
            .c2 = make_pt(15.0, 15.0),
        };
        require(map_curve_flatten(&c, 0.01, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
        expect_gt(f.pts.len, 8UL);
        expect_lt(f.bounds.y0, -3.0);
        expect_gt(f.bounds.y1, 3.0);
    }

    // Centripetal Catmull-Rom matches geom/curve & ignores fillets/handles.
    {
        static const struct pt knots[] = {
            { 0.0, 10.0 }, { 8.0, 0.0 }, { 12.0, 2.0 }, { 22.0, 14.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(knots, 4, false);
        map_curve_set_fillet(&c, 1, 2.0);
        map_curve_set_bulge(&c, 0, 0.8);
        expect(map_curve_set_catmull(&c, true));

        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 0.05, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);

        locus_cleanup(arr_cleanup) pt_arr ref = {0};
        curve_catmull_rom(&ref, knots, 4, false, 0.05);
        require(expect_eq(f.pts.len, ref.len));
        for (size_t i = 0; i < ref.len; ++i)
            map_test_check_pt_near(test_loc_here(), f.pts.v[i], ref.v[i], 1e-12);
    }

    // Invalid input leaves output cleanly zeroed.
    {
        struct map_curve bad = {0};
        struct map_curve_flat f = { .total_len = 99.0 };
        expect(!map_curve_flatten(&bad, 0.1, &f));
        expect_eq(f.pts.len, 0UL);
        expect_near(f.total_len, 0.0, 0.0);

        locus_cleanup(map_curve_free) struct map_curve ok = mcurve_make_poly(sq, 2, false);
        expect(!map_curve_flatten(&ok, NAN, &f));
        expect(!map_curve_flatten(&ok, 0.1, nullptr));
    }
}


// -----------------------------------------------------------------------------
// fillets & budget clamping
// -----------------------------------------------------------------------------

static void t_map_curve_fillets(void)
{
    // Exact 90-deg corner fillet radius check.
    {
        static const struct pt corner[] = {
            { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(corner, 3, false);
        map_curve_set_fillet(&c, 1, 3.0);

        double r_max = 0.0;
        struct pt bis = {0};
        expect(!map_curve_fillet_max(&c, 0, &r_max, &bis));
        expect(!map_curve_fillet_max(&c, 2, &r_max, &bis));
        require(map_curve_fillet_max(&c, 1, &r_max, &bis));
        expect_near(r_max, 10.0, 1e-12);
        map_test_check_pt_near(
                test_loc_here(), bis, make_pt(-M_SQRT1_2, M_SQRT1_2), 1e-12);

        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 1e-3, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
        expect_near(f.total_len, 7.0 + 7.0 + 1.5 * M_PI, 0.02);

        // Arc vertices sit at distance 3.0 from (7.0, 3.0).
        struct pt center = make_pt(7.0, 3.0);
        for (size_t i = 1; i + 1 < f.pts.len; ++i)
            expect_near(pt_dist(f.pts.v[i], center), 3.0, 1e-9);
    }

    // Symmetric edge-budget clamping on adjacent 90-deg corners.
    {
        static const struct pt u_shape[] = {
            { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 }, { 0.0, 10.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(u_shape, 4, false);
        map_curve_set_fillet(&c, 1, 8.0);
        map_curve_set_fillet(&c, 2, 8.0);

        double r_max = 0.0;
        require(map_curve_fillet_max(&c, 1, &r_max, nullptr));
        expect_near(r_max, 2.0, 1e-12); // Edge 1->2 has len 10 and vert 2 wants 8

        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 1e-3, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
        // Clamped to 5.0 each: two straight stubs (5 + 5) + two quarter circles (2 * 2.5 * pi).
        expect_near(f.total_len, 10.0 + 5.0 * M_PI, 0.02);
        // Center of vert 1's fillet must be (5.0, 5.0), NOT (2.0, 8.0).
        struct pt mid_s = {0};
        struct map_curve_sample samp = {0};
        require(map_curve_seg_to_arc(&f, 0, 1.0, &mid_s.x));
        require(map_curve_eval_arc(&f, mid_s.x, &samp));
        expect_near(pt_dist(samp.pos, make_pt(5.0, 5.0)), 5.0, 1e-9);
    }

    // Closed square with fillet on vertex 0 stays contiguous in segs 0..3.
    {
        static const struct pt sq[] = {
            { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 }, { 0.0, 10.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(sq, 4, true);
        for (size_t i = 0; i < 4; ++i) map_curve_set_fillet(&c, i, 2.0);
        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 1e-3, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
        expect_near(f.total_len, 24.0 + 4.0 * M_PI, 0.03);
        for (uint32_t s = 0; s < 4; ++s)
            mcurve_check_roundtrip(test_loc_here(), &f, s, 0.5);
    }

    // Collinear, hairpin, & curved-neighbor corners ignore fillets safely.
    {
        static const struct pt col[] = { { 0.0, 0.0 }, { 5.0, 0.0 }, { 10.0, 0.0 } };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(col, 3, false);
        map_curve_set_fillet(&c, 1, 2.0);
        expect(!map_curve_fillet_max(&c, 1, nullptr, nullptr));
        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 0.05, &f));
        expect_eq(f.pts.len, 3UL);
        expect_near(f.total_len, 10.0, 1e-12);

        // Hairpin reversal.
        c.pts.v[2].pos = make_pt(0.0, 0.0);
        expect(!map_curve_fillet_max(&c, 1, nullptr, nullptr));
        require(map_curve_flatten(&c, 0.05, &f));
        expect_near(f.total_len, 10.0, 1e-12);

        // Curved neighbor clears/ignores fillet.
        c.pts.v[2].pos = make_pt(5.0, 5.0);
        map_curve_set_bulge(&c, 0, 0.5);
        c.pts.v[1].fillet = 2.0;
        expect(!map_curve_fillet_max(&c, 1, nullptr, nullptr));
    }

    // Closed triangle with collapsed leading fillet subspan (d <= 1e-12) still
    // emits contiguous [0.0, 1.0] edge_t0/t1 on seg 2 and seg 0 (AFL Signature 1).
    {
        static const struct pt tri[] = {
            { -139.91068221840101, -172.12962259309342 },
            { -139.91068221957713, -172.12962259309339 },
            { -139.91068222713216, -172.12962259309342 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(tri, 3, true);
        map_curve_set_fillet(&c, 2, 23.0);

        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 0.05, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
        mcurve_check_roundtrip(test_loc_here(), &f, 0, 0.5);
        mcurve_check_roundtrip(test_loc_here(), &f, 2, 0.25);

        // Leading vertex-0 fillet collapsing to <= 1e-12 must start seg 0 at t0 = 0.0.
        static const struct pt loop0[] = {
            { -184.31372549019608, -184.31372548824734 },
            { -184.31372549019608, -184.31372566190868 },
            { -184.31372549019608, -184.31372549019608 },
            { -184.31372549019628, -184.31372558698058 },
        };
        locus_cleanup(map_curve_free) struct map_curve c0 = mcurve_make_poly(loop0, 4, true);
        map_curve_set_fillet(&c0, 0, 7.5);
        map_curve_set_fillet(&c0, 1, 3.1);
        require(map_curve_flatten(&c0, 0.05, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c0, &f);
        mcurve_check_roundtrip(test_loc_here(), &f, 0, 0.5);
    }
}


// -----------------------------------------------------------------------------
// parametric <-> arc-length <-> closest queries
// -----------------------------------------------------------------------------

static void t_map_curve_queries(void)
{
    static const struct pt pts[] = {
        { 0.0, 0.0 },
        { 12.0, 0.0 },
        { 22.0, 10.0 },
        { 12.0, 20.0 },
        { 0.0, 15.0 },
    };
    locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(pts, 5, true);
    map_curve_set_bulge(&c, 1, 0.6);
    c.segs.v[2] = (struct map_curve_seg) {
        .kind = map_seg_quad, .c1 = make_pt(20.0, 24.0),
    };
    c.segs.v[3] = (struct map_curve_seg) {
        .kind = map_seg_cubic,
        .c1 = make_pt(8.0, 25.0),
        .c2 = make_pt(2.0, 18.0),
    };

    locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
    require(map_curve_flatten(&c, 0.005, &f));
    mcurve_check_flat_invariants(test_loc_here(), &c, &f);

    static constexpr double ts[] = { 0.0, 0.15, 0.5, 0.85, 1.0 };
    for (uint32_t s = 0; s < 5; ++s) {
        for (size_t ti = 0; ti < array_len(ts); ++ti)
            mcurve_check_roundtrip(test_loc_here(), &f, s, ts[ti]);
    }

    // Closest point query off-curve onto straight segment 0.
    struct map_curve_sample hit = {0};
    double d2 = 0.0;
    require(map_curve_closest(&f, make_pt(6.0, -4.0), &hit, &d2));
    expect_near(d2, 16.0, 1e-12);
    map_test_check_pt_near(test_loc_here(), hit.pos, make_pt(6.0, 0.0), 1e-12);
    map_test_check_pt_near(test_loc_here(), hit.tan, make_pt(1.0, 0.0), 1e-12);
    expect_eq(hit.seg.ix, 0U);
    expect_near(hit.seg.t, 0.5, 1e-12);

    // Invalid inputs & clamping.
    double out_s = 0.0;
    expect(!map_curve_seg_to_arc(&f, 5, 0.5, &out_s));
    expect(!map_curve_seg_to_arc(&f, 0, NAN, &out_s));
    expect(!map_curve_eval_arc(&f, INFINITY, &hit));
    expect(!map_curve_closest(&f, make_pt(NAN, 0.0), &hit, &d2));
    expect(map_curve_eval_arc(&f, -10.0, &hit));
    expect_near(hit.arc_s, 0.0, 0.0);
    expect(map_curve_eval_arc(&f, f.total_len + 100.0, &hit));
    expect_near(hit.arc_s, f.total_len, 1e-12);

    // Long arc prefix followed by a tiny trailing segment (AFL Signature 2):
    // single-double arc_s quantization induces O(ulp(s) / ds), handled cleanly.
    {
        static const struct pt long_short[] = {
            { -48.926208167140992, -149.12097436405332 },
            { -25.778260166801537, -24.018297790227429 },
            { 191.91620840254987, -101.28086460528107 },
            { 222.88287921984616, 25.365834249628342 },
            { -200.0, -199.9999999500171 },
            { -200.0, -200.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve ls =
            mcurve_make_poly(long_short, array_len(long_short), false);
        locus_cleanup(map_curve_flat_free) struct map_curve_flat lf = {0};
        require(map_curve_flatten(&ls, 0.05, &lf));
        mcurve_check_flat_invariants(test_loc_here(), &ls, &lf);
        mcurve_check_roundtrip(test_loc_here(), &lf, 0, 0.5);
        mcurve_check_roundtrip(test_loc_here(), &lf, 4, 0.25);
    }
}


// -----------------------------------------------------------------------------
// self-intersection detection
// -----------------------------------------------------------------------------

static void t_map_curve_self_hits(void)
{
    // Closed non-crossing square -> 0 hits (adjacent vertices must not false-positive).
    {
        static const struct pt sq[] = {
            { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 }, { 0.0, 10.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(sq, 4, true);
        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 0.02, &f));
        expect_eq(f.self_hits.len, 0UL);
    }

    // Closed figure-8 (bowtie): segments 1 and 3 cross.
    {
        static const struct pt bow[] = {
            { 0.0, 0.0 }, { 10.0, 0.0 }, { 0.0, 10.0 }, { 10.0, 10.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(bow, 4, true);
        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 0.02, &f));
        expect_eq(f.self_hits.len, 2UL);
        expect(mcurve_has_hit(&f, 1));
        expect(mcurve_has_hit(&f, 3));
    }

    // Open self-crossing Z-back: segments 0 and 2 cross.
    {
        static const struct pt cross[] = {
            { 0.0, 0.0 }, { 10.0, 10.0 }, { 10.0, 0.0 }, { 0.0, 10.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(cross, 4, false);
        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 0.02, &f));
        expect_eq(f.self_hits.len, 2UL);
        expect(mcurve_has_hit(&f, 0));
        expect(mcurve_has_hit(&f, 2));
    }

    // Non-adjacent endpoint touch (P-shape ending at interior vertex 1).
    {
        static const struct pt p_shape[] = {
            { 0.0, 0.0 }, { 5.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 5.0 }, { 5.0, 0.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(p_shape, 5, false);
        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 0.02, &f));
        expect_ge(f.self_hits.len, 2UL);
        expect(mcurve_has_hit(&f, 0));
        expect(mcurve_has_hit(&f, 3));
    }
}


// -----------------------------------------------------------------------------
// edit operations
// -----------------------------------------------------------------------------

static void mcurve_check_insert_preserves(
        struct test_loc loc, const struct map_curve *orig, uint32_t seg_ix, double seg_t)
{
    test_scope_push(loc, "seg=%u t=%g", seg_ix, seg_t);
    locus_cleanup(map_curve_free) struct map_curve split = map_curve_clone(orig);
    size_t ins_ix = SIZE_MAX;
    require(map_curve_insert_vert(&split, seg_ix, seg_t, &ins_ix));
    expect_eq(ins_ix, (size_t) seg_ix + 1);
    expect(map_curve_valid(&split));
    expect_near(split.pts.v[ins_ix].fillet, 0.0, 0.0);

    const struct map_curve_seg *orig_s = &orig->segs.v[seg_ix];
    struct pt p0 = orig->pts.v[seg_ix].pos;
    struct pt p1 = orig->pts.v[(seg_ix + 1) % orig->pts.len].pos;
    if (orig_s->kind == map_seg_quad) {
        map_test_check_pt_near(loc, split.pts.v[ins_ix].pos,
                mcurve_eval_quad(p0, orig_s->c1, p1, seg_t), 1e-11);
    }
    else if (orig_s->kind == map_seg_cubic) {
        map_test_check_pt_near(loc, split.pts.v[ins_ix].pos,
                mcurve_eval_cubic(p0, orig_s->c1, orig_s->c2, p1, seg_t), 1e-11);
    }

    locus_cleanup(map_curve_flat_free) struct map_curve_flat f0 = {0};
    locus_cleanup(map_curve_flat_free) struct map_curve_flat f1 = {0};
    require(map_curve_flatten(orig, 0.01, &f0));
    require(map_curve_flatten(&split, 0.01, &f1));
    expect_near(f1.total_len, f0.total_len, 0.05);

    for (size_t k = 1; k < 10; ++k) {
        double s = f1.total_len * ((double) k / 10.0);
        struct map_curve_sample samp = {0}, hit = {0};
        double d2 = 0.0;
        require(map_curve_eval_arc(&f1, s, &samp));
        require(map_curve_closest(&f0, samp.pos, &hit, &d2));
        expect_le(d2, 0.04);
    }
    test_scope_pop();
}

static void t_map_curve_edits(void)
{
    static const struct pt line[] = { { 0.0, 0.0 }, { 20.0, 0.0 } };

    // insert_vert preserves line, bulge, quad, and cubic geometry.
    {
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(line, 2, false);
        mcurve_check_insert_preserves(test_loc_here(), &c, 0, 0.35);

        map_curve_set_bulge(&c, 0, 0.7);
        mcurve_check_insert_preserves(test_loc_here(), &c, 0, 0.4);

        c.segs.v[0] = (struct map_curve_seg) {
            .kind = map_seg_quad, .c1 = make_pt(8.0, -12.0),
        };
        mcurve_check_insert_preserves(test_loc_here(), &c, 0, 0.6);

        c.segs.v[0] = (struct map_curve_seg) {
            .kind = map_seg_cubic,
            .c1 = make_pt(4.0, -14.0),
            .c2 = make_pt(16.0, 12.0),
        };
        mcurve_check_insert_preserves(test_loc_here(), &c, 0, 0.25);
    }

    // del_vert respects min 2 pts & handles open/closed deletion cleanly.
    {
        static const struct pt tri[] = { { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 } };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(tri, 3, false);
        expect(map_curve_del_vert(&c, 1));
        expect_eq(c.pts.len, 2UL);
        expect(map_curve_valid(&c));
        expect(!map_curve_del_vert(&c, 0));

        locus_cleanup(map_curve_free) struct map_curve cl = mcurve_make_poly(tri, 3, true);
        map_curve_set_bulge(&cl, 0, 0.5);
        expect(map_curve_del_vert(&cl, 0));
        expect_eq(cl.pts.len, 2UL);
        expect(map_curve_valid(&cl));
    }

    // toggle_smooth, move_vert, & move_handle with keep_smooth.
    {
        static const struct pt corner[] = {
            { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(corner, 3, false);
        map_curve_set_fillet(&c, 1, 2.0);
        require(map_curve_toggle_smooth(&c, 1));
        expect(c.pts.v[1].smooth);
        expect_near(c.pts.v[1].fillet, 0.0, 0.0);
        expect_eq(c.segs.v[0].kind, map_seg_cubic);
        expect_eq(c.segs.v[1].kind, map_seg_cubic);

        struct pt din = pt_norm(pt_sub(c.pts.v[1].pos, c.segs.v[0].c2));
        struct pt dout = pt_norm(pt_sub(c.segs.v[1].c1, c.pts.v[1].pos));
        expect_gt(pt_dot(din, dout), 0.999999);

        // move_vert translates attached handles identically.
        struct pt old_c2 = c.segs.v[0].c2;
        struct pt old_c1 = c.segs.v[1].c1;
        map_curve_move_vert(&c, 1, make_pt(13.0, -2.0));
        map_test_check_pt_near(test_loc_here(), c.segs.v[0].c2,
                pt_add(old_c2, make_pt(3.0, -2.0)), 1e-12);
        map_test_check_pt_near(test_loc_here(), c.segs.v[1].c1,
                pt_add(old_c1, make_pt(3.0, -2.0)), 1e-12);

        // move_handle with keep_smooth rotates opposite handle & preserves its length.
        double opp_len = pt_dist(c.pts.v[1].pos, c.segs.v[0].c2);
        map_curve_move_handle(&c, 1, 1, make_pt(18.0, -2.0), true);
        expect_near(pt_dist(c.pts.v[1].pos, c.segs.v[0].c2), opp_len, 1e-12);
        din = pt_norm(pt_sub(c.pts.v[1].pos, c.segs.v[0].c2));
        dout = pt_norm(pt_sub(c.segs.v[1].c1, c.pts.v[1].pos));
        expect_gt(pt_dot(din, dout), 0.999999);

        // toggle_smooth OFF snaps back to sharp line segments.
        require(map_curve_toggle_smooth(&c, 1));
        expect(!c.pts.v[1].smooth);
        expect_eq(c.segs.v[0].kind, map_seg_line);
        expect_eq(c.segs.v[1].kind, map_seg_line);
    }

    // move_handle on quad (1 stays quad, 2 promotes to cubic) + move_vert half delta.
    {
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(line, 2, false);
        c.segs.v[0] = (struct map_curve_seg) {
            .kind = map_seg_quad, .c1 = make_pt(10.0, -8.0),
        };
        map_curve_move_vert(&c, 1, make_pt(24.0, 0.0));
        map_test_check_pt_near(test_loc_here(), c.segs.v[0].c1, make_pt(12.0, -8.0), 1e-12);

        map_curve_move_handle(&c, 0, 1, make_pt(11.0, -10.0), false);
        expect_eq(c.segs.v[0].kind, map_seg_quad);
        map_test_check_pt_near(test_loc_here(), c.segs.v[0].c1, make_pt(11.0, -10.0), 1e-12);

        map_curve_move_handle(&c, 0, 2, make_pt(19.0, 6.0), false);
        expect_eq(c.segs.v[0].kind, map_seg_cubic);
        map_test_check_pt_near(test_loc_here(), c.segs.v[0].c2, make_pt(19.0, 6.0), 1e-12);
    }

    // bend_cubic passes through target at parameter t.
    {
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(line, 2, false);
        struct pt target = make_pt(7.5, -9.0);
        map_curve_bend_cubic(&c, 0, 0.3, target);
        expect_eq(c.segs.v[0].kind, map_seg_cubic);
        struct pt eval = mcurve_eval_cubic(
                c.pts.v[0].pos, c.segs.v[0].c1, c.segs.v[0].c2, c.pts.v[1].pos, 0.3);
        map_test_check_pt_near(test_loc_here(), eval, target, 1e-11);

        struct pt target2 = make_pt(14.0, 5.5);
        map_curve_bend_cubic(&c, 0, 0.75, target2);
        eval = mcurve_eval_cubic(
                c.pts.v[0].pos, c.segs.v[0].c1, c.segs.v[0].c2, c.pts.v[1].pos, 0.75);
        map_test_check_pt_near(test_loc_here(), eval, target2, 1e-11);
    }

    // set_closed unconditionally resets segs[last] to map_seg_line on toggle.
    {
        static const struct pt tri[] = { { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 } };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(tri, 3, false);
        c.segs.v[2] = (struct map_curve_seg) { .kind = map_seg_bulge, .bulge = 0.5 };
        expect(map_curve_set_closed(&c, true));
        expect_eq(c.segs.v[2].kind, map_seg_line);

        c.segs.v[2] = (struct map_curve_seg) {
            .kind = map_seg_quad, .c1 = make_pt(5.0, 5.0),
        };
        expect(map_curve_set_closed(&c, false));
        expect_eq(c.segs.v[2].kind, map_seg_line);
    }
}

static void t_map_curve_overflow_and_eq(void)
{
    // map_curve_eq checks topology, points, and segment attributes.
    {
        static const struct pt pts[] = { { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 } };
        locus_cleanup(map_curve_free) struct map_curve a = mcurve_make_poly(pts, 3, false);
        locus_cleanup(map_curve_free) struct map_curve b = map_curve_clone(&a);
        expect(map_curve_eq(&a, &a));
        expect(map_curve_eq(&a, &b));
        expect(!map_curve_eq(&a, nullptr));

        b.pts.v[1].fillet = 1.0;
        expect(!map_curve_eq(&a, &b));
        b.pts.v[1].fillet = 0.0;
        b.segs.v[0].bulge = 0.25;
        expect(!map_curve_eq(&a, &b));
        b.segs.v[0].bulge = 0.0;
        expect(map_curve_set_closed(&b, true));
        expect(!map_curve_eq(&a, &b));
    }

    // 1e155 fillets & flattening avoid pt_dist2 and d0 + d1 overflows.
    {
        const struct pt big_sq[] = {
            { 0.0, 0.0 }, { 1e155, 0.0 }, { 1e155, 1e155 }, { 0.0, 1e155 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(big_sq, 4, true);
        map_curve_set_fillet(&c, 1, 1e155);
        map_curve_set_fillet(&c, 2, 1e155);

        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 1e150, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);

        struct map_curve_sample hit = {0};
        double d2 = -1.0;
        require(map_curve_closest(&f, make_pt(0.5e155, -1e154), &hit, &d2));
        expect(pt_finite(hit.pos));
        expect_near(hit.pos.x, 0.5e155, 1e143);
        expect_near(hit.pos.y, 0.0, 1e143);
        expect_near(d2, 1e308, 1e296);

        require(map_curve_closest(&f, make_pt(0.5e155, -1e155), &hit, &d2));
        expect(isinf(d2));
    }

    // 1e155 Catmull-Rom handles avoid d_prev^2 overflow.
    {
        const struct pt cr[] = {
            { 0.0, 0.0 }, { 1e155, 0.0 }, { 2e155, 1e155 }, { 3e155, 0.0 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(cr, 4, false);
        expect(map_curve_set_catmull(&c, true));

        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        require(map_curve_flatten(&c, 1e152, &f));
        mcurve_check_flat_invariants(test_loc_here(), &c, &f);
    }

    // 1e308 total_len / l_in overflow fails cleanly with empty flat and false fillet_max.
    {
        const struct pt huge[] = {
            { -1e308, 0.0 }, { 1e308, 0.0 }, { 1e308, 1e308 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(huge, 3, false);
        map_curve_set_fillet(&c, 1, 1e307);
        expect(!map_curve_fillet_max(&c, 1, nullptr, nullptr));

        locus_cleanup(map_curve_flat_free) struct map_curve_flat f = {0};
        expect(!map_curve_flatten(&c, 1e305, &f));
        expect_eq(f.pts.len, 0UL);
        expect_near(f.total_len, 0.0, 0.0);

        // Synthetic 1e308 edge tests quarter-scaled map_curve_closest() projection.
        struct map_curve_flat synth = { .total_len = 1.0 };
        arr_push(&synth.pts, make_pt(-1e308, 0.0));
        arr_push(&synth.pts, make_pt(1e308, 0.0));
        arr_push(&synth.arc_s, 0.0);
        arr_push(&synth.arc_s, 1.0);
        arr_push(&synth.edge.seg, 0U);
        arr_push(&synth.edge.t0, 0.0);
        arr_push(&synth.edge.t1, 1.0);
        struct map_curve_sample hit = {0};
        require(map_curve_closest(&synth, make_pt(0.0, 1e307), &hit, nullptr));
        expect_near(hit.pos.x, 0.0, 1e295);
        expect_near(hit.pos.y, 0.0, 1.0);
        map_curve_flat_free(&synth);
    }

    // 1e308 edit overflows are atomic no-ops / false returns leaving curve valid.
    {
        const struct pt ext[] = {
            { -1e308, 0.0 }, { 1e308, 0.0 }, { 1e308, 1e308 },
        };
        locus_cleanup(map_curve_free) struct map_curve c = mcurve_make_poly(ext, 3, false);
        locus_cleanup(map_curve_free) struct map_curve snap = map_curve_clone(&c);

        expect(!map_curve_shift(&c, 1e308, 0.0));
        expect(map_curve_eq(&c, &snap));

        expect(!map_curve_toggle_smooth(&c, 1));
        expect(map_curve_eq(&c, &snap));

        // 2-point cubic/quad overflow guards on move_vert, move_handle, insert_vert, bend_cubic.
        const struct pt p2[] = { { 1e308, 0.0 }, { 1e308, 1e307 } };
        locus_cleanup(map_curve_free) struct map_curve c2 = mcurve_make_poly(p2, 2, false);
        c2.segs.v[0] = (struct map_curve_seg) {
            .kind = map_seg_cubic,
            .c1 = make_pt(1e308, 0.25e307),
            .c2 = make_pt(1e308, 0.75e307),
        };
        locus_cleanup(map_curve_free) struct map_curve snap2 = map_curve_clone(&c2);
        map_curve_move_vert(&c2, 0, make_pt(-1e308, 0.0)); // delta = -2e308 -> -Inf -> no-op
        expect(map_curve_eq(&c2, &snap2));

        map_curve_bend_cubic(&c2, 0, 0.5, make_pt(-1.7e308, 0.0));
        expect(map_curve_valid(&c2));

        // Quad handle overflow on move_vert.
        locus_cleanup(map_curve_free) struct map_curve cq = mcurve_make_poly(p2, 2, false);
        cq.segs.v[0] = (struct map_curve_seg) {
            .kind = map_seg_quad, .c1 = make_pt(1.5e308, 0.5e307),
        };
        locus_cleanup(map_curve_free) struct map_curve snap_q = map_curve_clone(&cq);
        map_curve_move_vert(&cq, 0, make_pt(1.7e308, 0.0)); // half = 0.35e308 -> 1.85e308 Inf
        expect(map_curve_eq(&cq, &snap_q));

        // Cubic insert_vert near ±1e308 now stays finite via overflow-safe pt_lerp.
        const struct pt p_span[] = { { -1e308, 0.0 }, { 1e308, 0.0 } };
        locus_cleanup(map_curve_free) struct map_curve cs = mcurve_make_poly(p_span, 2, false);
        cs.segs.v[0] = (struct map_curve_seg) {
            .kind = map_seg_cubic,
            .c1 = make_pt(1e308, 1e307),
            .c2 = make_pt(-1e308, 1e307),
        };
        expect(map_curve_insert_vert(&cs, 0, 0.5, nullptr));
        expect(map_curve_valid(&cs));
    }
}

static void t_map_curve_reverse(void)
{
    // Open curve with line, bulge, quad, and cubic segments: double reverse is identity.
    const struct pt open_pts[] = {
        { 0.0, 0.0 }, { 4.0, 0.0 }, { 8.0, 2.0 }, { 12.0, 0.0 }, { 16.0, 4.0 },
    };
    locus_cleanup(map_curve_free) struct map_curve open = mcurve_make_poly(open_pts, 5, false);
    open.segs.v[1] = (struct map_curve_seg) { .kind = map_seg_bulge, .bulge = 0.4 };
    open.segs.v[2] = (struct map_curve_seg) {
        .kind = map_seg_quad, .c1 = make_pt(10.0, -3.0),
    };
    open.segs.v[3] = (struct map_curve_seg) {
        .kind = map_seg_cubic, .c1 = make_pt(13.0, 1.0), .c2 = make_pt(15.0, 3.0),
    };

    locus_cleanup(map_curve_free) struct map_curve open_rev = map_curve_reverse(&open);
    expect(map_curve_valid(&open_rev));
    expect_eq(open_rev.segs.v[0].kind, map_seg_cubic);
    expect(pt_eq(open_rev.segs.v[0].c1, open.segs.v[3].c2));
    expect(pt_eq(open_rev.segs.v[0].c2, open.segs.v[3].c1));
    expect_eq(open_rev.segs.v[2].kind, map_seg_bulge);
    expect_near(open_rev.segs.v[2].bulge, -0.4, 1e-12);

    locus_cleanup(map_curve_free) struct map_curve open_rt = map_curve_reverse(&open_rev);
    expect(map_curve_eq(&open_rt, &open));

    // Closed curve reverses signed area and double reverse restores exact curve.
    const struct pt ring_pts[] = {
        { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 }, { 0.0, 10.0 },
    };
    locus_cleanup(map_curve_free) struct map_curve closed = mcurve_make_poly(ring_pts, 4, true);
    closed.segs.v[0] = (struct map_curve_seg) { .kind = map_seg_bulge, .bulge = 0.25 };
    closed.segs.v[2] = (struct map_curve_seg) {
        .kind = map_seg_cubic, .c1 = make_pt(7.0, 12.0), .c2 = make_pt(3.0, 12.0),
    };

    locus_cleanup(map_curve_free) struct map_curve closed_rev = map_curve_reverse(&closed);
    expect(map_curve_valid(&closed_rev));
    locus_cleanup(map_curve_flat_free) struct map_curve_flat f0 = {0}, f1 = {0};
    require(map_curve_flatten(&closed, 0.1, &f0));
    require(map_curve_flatten(&closed_rev, 0.1, &f1));
    locus_cleanup(poly_free) struct poly p0 = {0}, p1 = {0};
    poly_add_ring(&p0, f0.pts.v, f0.pts.len, poly_ring_outer);
    poly_add_ring(&p1, f1.pts.v, f1.pts.len, poly_ring_outer);
    expect_near(poly_ring_signed_area(&p1, 0), -poly_ring_signed_area(&p0, 0), 1e-6);

    locus_cleanup(map_curve_free) struct map_curve closed_rt = map_curve_reverse(&closed_rev);
    expect(map_curve_eq(&closed_rt, &closed));

    // n == 2 closed curve + vertex fillet/smooth preservation + n <= 1 trivial curve.
    const struct pt two_pts[] = { { 0.0, 0.0 }, { 6.0, 0.0 } };
    locus_cleanup(map_curve_free) struct map_curve c2 = mcurve_make_poly(two_pts, 2, true);
    c2.pts.v[0].fillet = 0.5;
    c2.pts.v[1].smooth = true;
    c2.segs.v[0] = (struct map_curve_seg) { .kind = map_seg_bulge, .bulge = 0.6 };
    c2.segs.v[1] = (struct map_curve_seg) { .kind = map_seg_bulge, .bulge = -0.2 };
    locus_cleanup(map_curve_free) struct map_curve c2_rev = map_curve_reverse(&c2);
    expect(map_curve_valid(&c2_rev));
    expect(c2_rev.pts.v[0].smooth);
    expect_near(c2_rev.pts.v[1].fillet, 0.5, 1e-12);
    expect_near(c2_rev.segs.v[0].bulge, -0.6, 1e-12);
    expect_near(c2_rev.segs.v[1].bulge, 0.2, 1e-12);
    locus_cleanup(map_curve_free) struct map_curve c2_rt = map_curve_reverse(&c2_rev);
    expect(map_curve_eq(&c2_rt, &c2));

    locus_cleanup(map_curve_free) struct map_curve c1 = {0};
    map_curve_push(&c1, make_pt(1.0, 2.0));
    locus_cleanup(map_curve_free) struct map_curve c1_rev = map_curve_reverse(&c1);
    expect_eq(c1_rev.pts.len, 1U);
    expect(pt_eq(c1_rev.pts.v[0].pos, make_pt(1.0, 2.0)));
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

struct mcurve_fuzz_state
{
    struct map_curve c;
};

static struct pt mcurve_fuzz_pt(struct test_fuzz *fz)
{
    return make_pt(
            test_fuzz_f64(fz, -200.0, 200.0),
            test_fuzz_f64(fz, -200.0, 200.0));
}

static void mcurve_fuzz_check(struct test_loc loc, struct mcurve_fuzz_state *s)
{
    test_scope_push(loc, "pts=%zu closed=%d cr=%d",
            s->c.pts.len, s->c.closed, s->c.catmull_rom);
    require(map_curve_valid(&s->c));

    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    require(map_curve_flatten(&s->c, 0.05, &flat));
    mcurve_check_flat_invariants(test_loc_here(), &s->c, &flat);

    struct bbox bb = map_curve_bounds(&s->c, 1.0);
    expect(bbox_valid(bb));
    expect(bbox_contains_bbox(bb, flat.bounds));

    size_t seg_count = map_curve_seg_count(&s->c);
    if (seg_count > 0) {
        mcurve_check_roundtrip(test_loc_here(), &flat, 0, 0.5);
        mcurve_check_roundtrip(test_loc_here(), &flat, (uint32_t) (seg_count - 1), 0.25);
    }

    for (size_t i = 0; i < s->c.pts.len; ++i) {
        double r_max = -1.0;
        struct pt bis = {0};
        if (map_curve_fillet_max(&s->c, i, &r_max, &bis)) {
            expect(isfinite(r_max) && r_max >= 0.0);
            expect_near(pt_len(bis), 1.0, 1e-9);
        }
    }
    test_scope_pop();
}

static void mcurve_fuzz_op_push(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    if (s->c.pts.len >= 24) return;
    map_curve_push(&s->c, mcurve_fuzz_pt(fz));
}

static void mcurve_fuzz_op_closed(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    (void) map_curve_set_closed(&s->c, test_fuzz_bool(fz));
}

static void mcurve_fuzz_op_catmull(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    (void) map_curve_set_catmull(&s->c, test_fuzz_bool(fz));
}

static void mcurve_fuzz_op_fillet(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    size_t ix = test_fuzz_index(fz, s->c.pts.len);
    double r = test_fuzz_chance(fz, 1, 4) ? 0.0 : test_fuzz_f64(fz, 0.0, 80.0);
    map_curve_set_fillet(&s->c, ix, r);
}

static void mcurve_fuzz_op_bulge(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    size_t n = map_curve_seg_count(&s->c);
    if (!n) return;
    uint32_t seg = (uint32_t) test_fuzz_index(fz, n);
    map_curve_set_bulge(&s->c, seg, test_fuzz_f64(fz, -2.5, 2.5));
}

static void mcurve_fuzz_op_bend(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    size_t n = map_curve_seg_count(&s->c);
    if (!n) return;
    uint32_t seg = (uint32_t) test_fuzz_index(fz, n);
    map_curve_bend_cubic(&s->c, seg, test_fuzz_f64(fz, 0.0, 1.0), mcurve_fuzz_pt(fz));
}

static void mcurve_fuzz_op_smooth(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    (void) map_curve_toggle_smooth(&s->c, test_fuzz_index(fz, s->c.pts.len));
}

static void mcurve_fuzz_op_move_vert(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    map_curve_move_vert(&s->c, test_fuzz_index(fz, s->c.pts.len), mcurve_fuzz_pt(fz));
}

static void mcurve_fuzz_op_move_handle(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    size_t n = map_curve_seg_count(&s->c);
    if (!n) return;
    uint32_t seg = (uint32_t) test_fuzz_index(fz, n);
    uint8_t h = test_fuzz_bool(fz) ? 1 : 2;
    map_curve_move_handle(&s->c, seg, h, mcurve_fuzz_pt(fz), test_fuzz_bool(fz));
}

static void mcurve_fuzz_op_insert(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    size_t n = map_curve_seg_count(&s->c);
    if (!n || s->c.pts.len >= 24) return;
    uint32_t seg = (uint32_t) test_fuzz_index(fz, n);
    (void) map_curve_insert_vert(&s->c, seg, test_fuzz_f64(fz, 0.05, 0.95), nullptr);
}

static void mcurve_fuzz_op_del(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    if (s->c.pts.len <= 2) return;
    (void) map_curve_del_vert(&s->c, test_fuzz_index(fz, s->c.pts.len));
}

static void mcurve_fuzz_op_reset(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    size_t n = map_curve_seg_count(&s->c);
    if (!n) return;
    map_curve_reset_seg(&s->c, (uint32_t) test_fuzz_index(fz, n));
}

static void mcurve_fuzz_op_shift(struct test_fuzz *fz, struct mcurve_fuzz_state *s)
{
    (void) map_curve_shift(&s->c,
            test_fuzz_f64(fz, -50.0, 50.0),
            test_fuzz_f64(fz, -50.0, 50.0));
}

static void t_map_curve_fuzz(void)
{
    static const test_fuzz_op_t(struct mcurve_fuzz_state) ops[] = {
        { 3, "push",        mcurve_fuzz_op_push },
        { 2, "closed",      mcurve_fuzz_op_closed },
        { 1, "catmull",     mcurve_fuzz_op_catmull },
        { 3, "fillet",      mcurve_fuzz_op_fillet },
        { 3, "bulge",       mcurve_fuzz_op_bulge },
        { 3, "bend",        mcurve_fuzz_op_bend },
        { 2, "smooth",      mcurve_fuzz_op_smooth },
        { 3, "move_vert",   mcurve_fuzz_op_move_vert },
        { 3, "move_handle", mcurve_fuzz_op_move_handle },
        { 2, "insert",      mcurve_fuzz_op_insert },
        { 2, "del",         mcurve_fuzz_op_del },
        { 1, "reset",       mcurve_fuzz_op_reset },
        { 1, "shift",       mcurve_fuzz_op_shift },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        struct mcurve_fuzz_state s = {0};
        size_t init_pts = (size_t) test_fuzz_range(&fz, 2, 5);
        for (size_t i = 0; i < init_pts; ++i)
            map_curve_push(&s.c, mcurve_fuzz_pt(&fz));

        test_fuzz_steps(&fz, &s, ops, 12, 48, mcurve_fuzz_check);
        map_curve_free(&s.c);

        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case curve_tests[] = {
    test_case(map_curve_lifecycle),
    test_case(map_curve_flatten_kinds),
    test_case(map_curve_fillets),
    test_case(map_curve_queries),
    test_case(map_curve_self_hits),
    test_case(map_curve_edits),
    test_case(map_curve_overflow_and_eq),
    test_case(map_curve_reverse),
    test_fuzz_case(map_curve_fuzz),
};
