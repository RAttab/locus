/* cpu_geom.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"
#include "geom.h"


// -----------------------------------------------------------------------------
// bvh benchmarks
// -----------------------------------------------------------------------------

static void geom_fill_bvh(struct bvh *b, struct rng *rng, size_t count, bvh_node *out_nodes)
{
    bvh_init(b);
    for (size_t i = 0; i < count; ++i) {
        double px = rng_f64(rng) * 200.0;
        double py = rng_f64(rng) * 200.0;
        double hw = 0.2 + rng_f64(rng) * 2.5;
        double hh = 0.2 + rng_f64(rng) * 2.5;
        bvh_node n = bvh_insert(b, make_bbox(px, py, px + hw, py + hh), (uint64_t) (i + 1U));
        if (out_nodes) out_nodes[i] = n;
    }
}

static bool bench_bvh_build_10k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 10000;
    arr(struct bbox) boxes = {0};
    arr_reserve(&boxes, count);
    struct rng rng = make_rng(ctx->seed);
    for (size_t i = 0; i < count; ++i) {
        double px = rng_f64(&rng) * 200.0;
        double py = rng_f64(&rng) * 200.0;
        double hw = 0.2 + rng_f64(&rng) * 2.5;
        double hh = 0.2 + rng_f64(&rng) * 2.5;
        arr_push(&boxes, make_bbox(px, py, px + hw, py + hh));
    }

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        struct bvh b = {0};
        bvh_init(&b);
        for (size_t i = 0; i < count; ++i)
            bench_sink_u64(bvh_insert(&b, boxes.v[i], (uint64_t) (i + 1U)));
        bvh_free(&b);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        struct bvh b = {0};
        sys_ts t0 = sys_now();
        bvh_init(&b);
        for (size_t i = 0; i < count; ++i)
            (void) bvh_insert(&b, boxes.v[i], (uint64_t) (i + 1U));
        sys_ts t1 = sys_now();
        bench_sink_u64(bvh_len(&b));
        bvh_free(&b);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    arr_free(&boxes);
    return true;
}

static bool bench_bvh_update_churn(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 10000;
    constexpr size_t updates = 1000;
    struct rng rng = make_rng(ctx->seed ^ 0x1111ULL);
    bvh_node *nodes = mem_array_alloc_t(*nodes, count);
    struct bvh b = {0};
    geom_fill_bvh(&b, &rng, count, nodes);

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        for (size_t u = 0; u < updates; ++u) {
            size_t ix = (size_t) rng_uni(&rng, 0, count);
            struct bbox cur = bvh_bbox(&b, nodes[ix]);
            double dx = (rng_f64(&rng) - 0.5) * (u % 8U == 0U ? 3.0 : 0.15);
            double dy = (rng_f64(&rng) - 0.5) * (u % 8U == 0U ? 3.0 : 0.15);
            (void) bvh_update(&b, nodes[ix], make_bbox(cur.x0 + dx, cur.y0 + dy, cur.x1 + dx, cur.y1 + dy));
        }
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        uint64_t reinserts = 0;
        sys_ts t0 = sys_now();
        for (size_t u = 0; u < updates; ++u) {
            size_t ix = (u * 997U + it * 31U) % count;
            struct bbox cur = bvh_bbox(&b, nodes[ix]);
            double dx = ((u & 1U) ? 0.12 : -0.12) * ((u % 8U == 0U) ? 12.0 : 1.0);
            double dy = ((u & 2U) ? 0.12 : -0.12) * ((u % 8U == 0U) ? 12.0 : 1.0);
            if (bvh_update(&b, nodes[ix], make_bbox(cur.x0 + dx, cur.y0 + dy, cur.x1 + dx, cur.y1 + dy)))
                reinserts++;
        }
        sys_ts t1 = sys_now();
        bench_sink_u64(reinserts);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    bvh_free(&b);
    mem_free(nodes);
    return true;
}

static bool geom_count_cb(bvh_node, struct bbox, uint64_t val, void *raw)
{
    uint64_t *acc = raw;
    *acc += val;
    return true;
}

static bool bench_bvh_query_bbox_10k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 10000;
    constexpr size_t queries = 200;
    struct rng rng = make_rng(ctx->seed ^ 0x2222ULL);
    struct bvh b = {0};
    geom_fill_bvh(&b, &rng, count, nullptr);

    struct bbox qboxes[queries] = {0};
    for (size_t i = 0; i < queries; ++i) {
        double px = rng_f64(&rng) * 180.0;
        double py = rng_f64(&rng) * 180.0;
        qboxes[i] = make_bbox(px, py, px + 22.0, py + 16.0);
    }

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        uint64_t acc = 0;
        for (size_t i = 0; i < queries; ++i)
            acc += bvh_query_bbox(&b, qboxes[i], geom_count_cb, &acc);
        bench_sink_u64(acc);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        uint64_t acc = 0;
        sys_ts t0 = sys_now();
        for (size_t i = 0; i < queries; ++i)
            acc += bvh_query_bbox(&b, qboxes[i], geom_count_cb, &acc);
        sys_ts t1 = sys_now();
        bench_sink_u64(acc);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    bvh_free(&b);
    return true;
}

static bool bench_bvh_query_nearest_10k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 10000;
    constexpr size_t queries = 200;
    struct rng rng = make_rng(ctx->seed ^ 0x3333ULL);
    struct bvh b = {0};
    geom_fill_bvh(&b, &rng, count, nullptr);

    struct pt qpts[queries] = {0};
    for (size_t i = 0; i < queries; ++i)
        qpts[i] = make_pt(rng_f64(&rng) * 200.0, rng_f64(&rng) * 200.0);

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        struct bvh_hit hit = {0};
        for (size_t i = 0; i < queries; ++i) {
            if (bvh_query_nearest(&b, qpts[i], 25.0, &hit))
                bench_sink_f64(hit.dist2);
        }
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        double sum_d2 = 0.0;
        struct bvh_hit hit = {0};
        sys_ts t0 = sys_now();
        for (size_t i = 0; i < queries; ++i) {
            if (bvh_query_nearest(&b, qpts[i], 25.0, &hit))
                sum_d2 += hit.dist2;
        }
        sys_ts t1 = sys_now();
        bench_sink_f64(sum_d2);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    bvh_free(&b);
    return true;
}


// -----------------------------------------------------------------------------
// polygon, boolean, sweep, roughen & visibility benchmarks
// -----------------------------------------------------------------------------

static bool bench_poly_bool_union_rooms(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t room_n = 16;
    struct poly rooms[room_n] = {0};
    struct rng rng = make_rng(ctx->seed ^ 0x4444ULL);
    for (size_t i = 0; i < room_n; ++i) {
        double rx = 2.0 + (double) (i % 4U) * 3.5 + rng_f64(&rng) * 0.5;
        double ry = 2.0 + (double) (i / 4U) * 3.5 + rng_f64(&rng) * 0.5;
        poly_add_rect(&rooms[i], rx, ry, 4.5, 4.5, poly_ring_outer);
    }

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        struct poly acc = poly_clone(&rooms[0]);
        for (size_t i = 1; i < room_n; ++i)
            (void) poly_bool(&acc, &rooms[i], poly_bool_union, &acc);
        bench_sink_u64(acc.verts.len);
        poly_free(&acc);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        struct poly acc = poly_clone(&rooms[0]);
        sys_ts t0 = sys_now();
        for (size_t i = 1; i < room_n; ++i)
            (void) poly_bool(&acc, &rooms[i], poly_bool_union, &acc);
        sys_ts t1 = sys_now();
        bench_sink_u64(acc.verts.len);
        poly_free(&acc);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    for (size_t i = 0; i < room_n; ++i)
        poly_free(&rooms[i]);
    return true;
}

static bool bench_poly_sweep_disk_250(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t pts_n = 250;
    struct pt spine[pts_n] = {0};
    for (size_t i = 0; i < pts_n; ++i) {
        double t = (double) i * 0.22;
        spine[i] = make_pt(t, sin(t * 0.7) * 3.0 + cos(t * 0.25) * 1.5);
    }

    struct poly res = {0};
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        (void) poly_sweep_disk(spine, pts_n, 0.75, &res);
        bench_sink_u64(res.verts.len);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        bool ok = poly_sweep_disk(spine, pts_n, 0.75, &res);
        sys_ts t1 = sys_now();
        bench_sink_u64(ok ? res.verts.len : 0U);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    poly_free(&res);
    return true;
}

static bool bench_poly_roughen_1k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct poly src = {0};
    uint32_t ring = poly_begin_ring(&src, poly_ring_outer);
    (void) ring;
    constexpr size_t vcount = 1000;
    for (size_t i = 0; i < vcount; ++i) {
        double a = (2.0 * M_PI * (double) i) / (double) vcount;
        double r = 12.0 + 3.0 * cos(a * 5.0);
        poly_push(&src, make_pt(r * cos(a), r * sin(a)));
    }

    struct poly_roughen_opts opts = { .step = 0.25, .freq = 1.4, .amp = 0.45 };
    struct poly res = {0};
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        (void) poly_roughen(&src, opts, &res);
        bench_sink_u64(res.verts.len);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        bool ok = poly_roughen(&src, opts, &res);
        sys_ts t1 = sys_now();
        bench_sink_u64(ok ? res.verts.len : 0U);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    poly_free(&res);
    poly_free(&src);
    return true;
}

static bool bench_poly_triangulate_holed(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct poly poly = {0};
    (void) poly_begin_ring(&poly, poly_ring_outer);
    constexpr size_t outer_n = 256;
    for (size_t i = 0; i < outer_n; ++i) {
        double a = (2.0 * M_PI * (double) i) / (double) outer_n;
        double r = 20.0 + 4.0 * sin(a * 7.0);
        poly_push(&poly, make_pt(25.0 + r * cos(a), 25.0 + r * sin(a)));
    }

    for (size_t h = 0; h < 8; ++h) {
        double ha = (2.0 * M_PI * (double) h) / 8.0;
        double cx = 25.0 + 10.0 * cos(ha);
        double cy = 25.0 + 10.0 * sin(ha);
        (void) poly_begin_ring(&poly, poly_ring_hole);
        constexpr size_t hole_n = 32;
        for (size_t i = hole_n; i > 0; --i) {
            double a = (2.0 * M_PI * (double) (i - 1U)) / (double) hole_n;
            poly_push(&poly, make_pt(cx + 2.2 * cos(a), cy + 2.2 * sin(a)));
        }
    }

    struct mesh mesh = {0};
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        (void) poly_triangulate(&poly, &mesh);
        bench_sink_u64(mesh.elems.len);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        bool ok = poly_triangulate(&poly, &mesh);
        sys_ts t1 = sys_now();
        bench_sink_u64(ok ? mesh.elems.len : 0U);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    mesh_free(&mesh);
    poly_free(&poly);
    return true;
}

static bool bench_vis_poly_512_walls(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t seg_n = 512;
    struct rng rng = make_rng(ctx->seed ^ 0x5555ULL);
    vis_seg_arr segs = {0};
    arr_reserve(&segs, seg_n);

    for (size_t i = 0; i < seg_n; ++i) {
        double a = rng_f64(&rng) * 2.0 * M_PI;
        double dist = 2.0 + rng_f64(&rng) * 16.0;
        double cx = dist * cos(a);
        double cy = dist * sin(a);
        double ang = rng_f64(&rng) * 2.0 * M_PI;
        double half_len = 0.3 + rng_f64(&rng) * 1.2;
        vis_seg_add(&segs,
                make_pt(cx - half_len * cos(ang), cy - half_len * sin(ang)),
                make_pt(cx + half_len * cos(ang), cy + half_len * sin(ang)));
    }

    struct vis_opts opts = { .max_radius = 22.0, .tol = 0.1 };
    struct poly vis = {0};
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        (void) vis_poly(make_pt(0.0, 0.0), segs.v, segs.len, opts, &vis);
        bench_sink_u64(vis.verts.len);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        bool ok = vis_poly(make_pt(0.0, 0.0), segs.v, segs.len, opts, &vis);
        sys_ts t1 = sys_now();
        bench_sink_u64(ok ? vis.verts.len : 0U);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    poly_free(&vis);
    arr_free(&segs);
    return true;
}

static bool bench_curve_cubic_simplify_path(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t segs_n = 64;
    struct rng rng = make_rng(ctx->seed ^ 0x6666ULL);
    pt_arr knots = {0};
    for (size_t i = 0; i <= segs_n; ++i) {
        double px = (double) i * 1.5;
        double py = sin((double) i * 0.4) * 3.0 + (rng_f64(&rng) - 0.5) * 0.6;
        arr_push(&knots, make_pt(px, py));
    }

    pt_arr flat = {0};
    pt_arr simp = {0};
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        arr_clear(&flat);
        for (size_t i = 0; i < segs_n; ++i) {
            struct pt p0 = knots.v[i];
            struct pt p3 = knots.v[i + 1U];
            struct pt c1 = make_pt(p0.x + 0.5, p0.y + 0.7);
            struct pt c2 = make_pt(p3.x - 0.5, p3.y - 0.7);
            if (i == 0) arr_push(&flat, p0);
            curve_cubic_to(&flat, p0, c1, c2, p3, 0.005);
        }
        (void) curve_simplify_open(flat.v, flat.len, 0.02, &simp);
        bench_sink_u64(simp.len);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        arr_clear(&flat);
        for (size_t i = 0; i < segs_n; ++i) {
            struct pt p0 = knots.v[i];
            struct pt p3 = knots.v[i + 1U];
            struct pt c1 = make_pt(p0.x + 0.5, p0.y + 0.7);
            struct pt c2 = make_pt(p3.x - 0.5, p3.y - 0.7);
            if (i == 0) arr_push(&flat, p0);
            curve_cubic_to(&flat, p0, c1, c2, p3, 0.005);
        }
        bool ok = curve_simplify_open(flat.v, flat.len, 0.02, &simp);
        sys_ts t1 = sys_now();
        bench_sink_u64(ok ? simp.len : 0U);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    arr_free(&simp);
    arr_free(&flat);
    arr_free(&knots);
    return true;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

static const struct bench_case cpu_geom_cases[] = {
    { "bvh_build_10k",             "geom", "ns", false, bench_bvh_build_10k },
    { "bvh_update_churn",          "geom", "ns", false, bench_bvh_update_churn },
    { "bvh_query_bbox_10k",        "geom", "ns", false, bench_bvh_query_bbox_10k },
    { "bvh_query_nearest_10k",     "geom", "ns", false, bench_bvh_query_nearest_10k },
    { "poly_bool_union_rooms",     "geom", "ns", false, bench_poly_bool_union_rooms },
    { "poly_sweep_disk_250",       "geom", "ns", false, bench_poly_sweep_disk_250 },
    { "poly_roughen_1k",           "geom", "ns", false, bench_poly_roughen_1k },
    { "poly_triangulate_holed",    "geom", "ns", false, bench_poly_triangulate_holed },
    { "vis_poly_512_walls",        "geom", "ns", false, bench_vis_poly_512_walls },
    { "curve_cubic_simplify_path", "geom", "ns", false, bench_curve_cubic_simplify_path },
};

int main(int argc, char *const argv[])
{
    return bench_main("cpu_geom", cpu_geom_cases, array_len(cpu_geom_cases), argc, argv);
}
