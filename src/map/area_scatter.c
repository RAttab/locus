/* area_scatter.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static inline uint64_t map_scatter_grid_key(
        int64_t cx, int64_t cy, int64_t cx0, int64_t cy0)
{
    uint64_t ux = (uint64_t) (uint32_t) (cx - cx0 + 1);
    uint64_t uy = (uint64_t) (uint32_t) (cy - cy0 + 1);
    return (ux << 32) | uy;
}

static double map_scatter_poly_dist(
        const struct poly *poly, const struct bbox *ring_bbs, struct pt query)
{
    double best = INFINITY;
    for (size_t r = 0; r < poly->rings.len; ++r) {
        struct poly_ring ring = poly->rings.v[r];
        if (ring.len < 2) continue;
        if (bbox_dist(ring_bbs[r], query) >= best) continue;

        const struct pt *pts = poly->verts.v + ring.off;
        for (uint32_t i = 0; i < ring.len; ++i) {
            struct pt a = pts[i];
            struct pt b = pts[(i + 1 == ring.len) ? 0 : (i + 1)];
            double d = geom_pt_seg_dist(query, a, b);
            if (d < best) best = d;
        }
    }
    return best;
}

static uint32_t map_scatter_pick_asset(
        const map_scatter_entry_arr *palette, double total_w, struct rng *r)
{
    double target = rng_f64(r) * total_w;
    double acc = 0.0;
    uint32_t last_pos = 0;
    for (size_t i = 0; i < palette->len; ++i) {
        double w = palette->v[i].weight;
        if (!(w > 0.0)) continue;
        last_pos = (uint32_t) i;
        acc += w;
        if (acc >= target) return (uint32_t) i;
    }
    return last_pos;
}

static bool map_scatter_accept_margin(
        const struct poly *poly, const struct bbox *ring_bbs,
        struct pt pos, double margin)
{
    bool inside = poly_contains(poly, pos);
    if (margin == 0.0) return inside;
    if (margin > 0.0) {
        if (!inside) return false;
        return map_scatter_poly_dist(poly, ring_bbs, pos) >= margin;
    }
    if (inside) return true;
    return map_scatter_poly_dist(poly, ring_bbs, pos) <= fabs(margin);
}

static bool map_scatter_obb_contains_pt(
        struct pt pos, struct pt ux, struct pt uy,
        double ehw, double ehh, struct pt p)
{
    struct pt d = pt_sub(p, pos);
    if (!pt_finite(d)) return false;
    return fabs(pt_dot(d, ux)) <= ehw && fabs(pt_dot(d, uy)) <= ehh;
}

static bool map_scatter_seg_clear(
        const struct poly *poly, const struct bbox *ring_bbs,
        struct pt p0, struct pt p1)
{
    struct bbox sbb = bbox_from_pts((struct pt[]) { p0, p1 }, 2);
    for (size_t r = 0; r < poly->rings.len; ++r) {
        struct poly_ring ring = poly->rings.v[r];
        if (ring.len < 2 || !bbox_intersects(ring_bbs[r], sbb)) continue;
        const struct pt *pts = poly->verts.v + ring.off;
        for (uint32_t i = 0; i < ring.len; ++i) {
            struct pt a = pts[i];
            struct pt b = pts[(i + 1 == ring.len) ? 0 : (i + 1)];
            if (geom_segs_intersect(p0, p1, a, b)) return false;
        }
    }
    return true;
}

static bool map_scatter_edge_hits_quad(
        const struct pt *corners, size_t n, struct bbox obb_bb, struct pt a, struct pt b)
{
    struct bbox ebb = make_bbox(
            locus_min(a.x, b.x), locus_min(a.y, b.y),
            locus_max(a.x, b.x), locus_max(a.y, b.y));
    if (!bbox_intersects(ebb, obb_bb)) return false;
    for (size_t k = 0; k < n; ++k) {
        if (geom_segs_intersect(corners[k], corners[(k + 1) % n], a, b))
            return true;
    }
    return false;
}

static bool map_scatter_accept_contain(
        const struct poly *poly, const struct bbox *ring_bbs,
        struct pt pos, double hw, double hh, double angle, double margin)
{
    double ehw = fmax(0.0, hw + margin);
    double ehh = fmax(0.0, hh + margin);
    if (!f64_all_finite(ehw, ehh)) return false;
    if (ehw == 0.0 && ehh == 0.0) return true;

    double c = cos(angle);
    double s = sin(angle);
    struct pt ux = make_pt(c, s);
    struct pt uy = make_pt(-s, c);
    struct pt ax = pt_scale(ux, ehw);
    struct pt ay = pt_scale(uy, ehh);

    // One axis collapsed to zero under negative margin: test the remaining centerline segment.
    if (ehw == 0.0 || ehh == 0.0) {
        struct pt v = (ehw > 0.0) ? ax : ay;
        struct pt p0 = pt_sub(pos, v);
        struct pt p1 = pt_add(pos, v);
        if (!pt_finite(p0) || !pt_finite(p1)) return false;
        if (!poly_contains(poly, p0) || !poly_contains(poly, p1)) return false;
        return map_scatter_seg_clear(poly, ring_bbs, p0, p1);
    }

    struct pt corners[4] = {
        pt_sub(pt_sub(pos, ax), ay),
        pt_sub(pt_add(pos, ax), ay),
        pt_add(pt_add(pos, ax), ay),
        pt_add(pt_sub(pos, ax), ay),
    };
    for (size_t k = 0; k < array_len(corners); ++k) {
        if (!pt_finite(corners[k]) || !poly_contains(poly, corners[k]))
            return false;
    }

    struct bbox obb_bb = bbox_from_pts(corners, array_len(corners));
    for (size_t r = 0; r < poly->rings.len; ++r) {
        struct poly_ring ring = poly->rings.v[r];
        if (ring.len < 2 || !bbox_intersects(ring_bbs[r], obb_bb)) continue;

        const struct pt *pts = poly->verts.v + ring.off;
        // Catches any hole (or ring) sitting completely inside the OBB without crossing its edges.
        if (bbox_contains(obb_bb, pts[0]) &&
            map_scatter_obb_contains_pt(pos, ux, uy, ehw, ehh, pts[0]))
            return false;

        for (uint32_t i = 0; i < ring.len; ++i) {
            struct pt a = pts[i];
            struct pt b = pts[(i + 1 == ring.len) ? 0 : (i + 1)];
            if (map_scatter_edge_hits_quad(corners, array_len(corners), obb_bb, a, b))
                return false;
        }
    }
    return true;
}

struct map_scatter_grid
{
    double step;
    struct { int64_t min, max; } cx, cy;
};

struct map_scatter_ctx
{
    struct pt origin;
    struct map_scatter_grid grid;
    const struct poly *tpoly;
    const struct bbox *ring_bbs;
    const struct map_area_scatter_op *sc;
    double total_w;
    double min_dist;
    double min_d2;
    double half_spread;
    struct htable *cells;
    map_area_scatter_item_arr *out;
};

static bool map_scatter_neighbor_clear(
        const struct map_scatter_ctx *ctx, int64_t cx, int64_t cy, struct pt pos)
{
    static const int64_t offs[4][2] = {
        { -1, -1 }, { 0, -1 }, { 1, -1 }, { -1, 0 },
    };
    int64_t cx0 = ctx->grid.cx.min;
    int64_t cy0 = ctx->grid.cy.min;
    for (size_t k = 0; k < 4; ++k) {
        int64_t nx = cx + offs[k][0];
        int64_t ny = cy + offs[k][1];
        if (nx < cx0 || ny < cy0) continue;
        struct htable_ret hr = htable_get(
                ctx->cells, map_scatter_grid_key(nx, ny, cx0, cy0));
        if (!hr.ok) continue;
        struct pt prev = ctx->out->v[hr.value].pos;
        double d2 = pt_dist2(prev, pos);
        bool too_close = f64_all_finite(ctx->min_d2, d2)
            ? (d2 < ctx->min_d2)
            : (pt_dist(prev, pos) < ctx->min_dist);
        if (too_close) return false;
    }
    return true;
}

static bool map_scatter_grid_plan(
        struct bbox tbb, struct pt origin, double density, double margin,
        struct map_scatter_grid *out)
{
    double step = 1.0 / sqrt(density);
    double pad = fmax(0.0, -margin);
    struct bbox qbb = bbox_pad(tbb, pad);
    if (!bbox_valid(qbb)) return false;

    double span_x = qbb.x1 - qbb.x0;
    double span_y = qbb.y1 - qbb.y0;
    if (!f64_all_finite(span_x, span_y)) return false;

    double max_cells = (double) map_area_scatter_max_cells;
    double approx = (span_x / step + 4.0) * (span_y / step + 4.0);
    if (!isfinite(approx))
        step = fmax(step, fmax(span_x, span_y) / sqrt(max_cells));

    for (;;) {
        double cur = ((span_x / step) + 4.0) * ((span_y / step) + 4.0);
        if (cur <= max_cells) break;
        double next_step = isfinite(cur)
            ? step * fmax(1.25, sqrt(cur / max_cells))
            : step * 2.0;
        if (!(next_step > step) || !isfinite(next_step)) return false;
        step = next_step;
    }

    double fx0 = floor((qbb.x0 - origin.x) / step);
    double fx1 = floor((qbb.x1 - origin.x) / step);
    double fy0 = floor((qbb.y0 - origin.y) / step);
    double fy1 = floor((qbb.y1 - origin.y) / step);
    if (!f64_all_finite(fx0, fx1, fy0, fy1)) return false;

    // 2^62 keeps +-1 padding and key deltas strictly within int64_t without float-cast UB.
    constexpr double cell_limit = 0x1.0p62;
    if (fx0 < -cell_limit || fx1 > cell_limit ||
        fy0 < -cell_limit || fy1 > cell_limit)
        return false;

    int64_t cx0 = (int64_t) fx0 - 1;
    int64_t cx1 = (int64_t) fx1 + 1;
    int64_t cy0 = (int64_t) fy0 - 1;
    int64_t cy1 = (int64_t) fy1 + 1;
    if (cx1 < cx0 || cy1 < cy0) return false;
    if (cx1 - cx0 > (int64_t) UINT32_MAX - 2 ||
        cy1 - cy0 > (int64_t) UINT32_MAX - 2)
        return false;

    *out = (struct map_scatter_grid) {
        .step = step,
        .cx = { .min = cx0, .max = cx1 },
        .cy = { .min = cy0, .max = cy1 },
    };
    return true;
}

static void map_scatter_try_cell(
        const struct map_scatter_ctx *ctx, int64_t cx, int64_t cy)
{
    const struct map_area_scatter_op *sc = ctx->sc;
    struct { uint64_t seed; int64_t cx, cy; } key = { sc->seed, cx, cy };
    uint64_t h = hash_bytes(hash_init(), &key, sizeof(key));
    struct rng r = make_rng(h ? h : 1ULL);

    double jx = (rng_f64(&r) * 2.0 - 1.0) * ctx->half_spread;
    double jy = (rng_f64(&r) * 2.0 - 1.0) * ctx->half_spread;
    struct pt pos = make_pt(
            ctx->origin.x + ((double) cx + 0.5 + jx) * ctx->grid.step,
            ctx->origin.y + ((double) cy + 0.5 + jy) * ctx->grid.step);
    if (!pt_finite(pos)) return;

    if (!sc->contain) {
        if (!map_scatter_accept_margin(ctx->tpoly, ctx->ring_bbs, pos, sc->margin))
            return;
    }
    else if (!poly_contains(ctx->tpoly, pos)) {
        return;
    }
    if (!map_scatter_neighbor_clear(ctx, cx, cy, pos)) return;

    uint32_t asset_ix = map_scatter_pick_asset(&sc->palette, ctx->total_w, &r);
    double scale = sc->scale.min + rng_f64(&r) * (sc->scale.max - sc->scale.min);
    double angle = sc->rot.min + rng_f64(&r) * (sc->rot.max - sc->rot.min);
    bool flip_x = sc->flip.h ? (rng_f64(&r) < 0.5) : false;
    bool flip_y = sc->flip.v ? (rng_f64(&r) < 0.5) : false;

    if (sc->contain) {
        const struct map_asset_ref *a = &sc->palette.v[asset_ix].asset;
        double hw = 0.5 * map_asset_natural_dim(a->w, 1.0) * scale;
        double hh = 0.5 * map_asset_natural_dim(a->h, 1.0) * scale;
        if (!map_scatter_accept_contain(
                ctx->tpoly, ctx->ring_bbs, pos, hw, hh, angle, sc->margin))
            return;
    }

    size_t item_ix = ctx->out->len;
    arr_push(ctx->out, ((struct map_area_scatter_item) {
        .asset_ix = asset_ix,
        .pos = pos,
        .angle = angle,
        .scale = scale,
        .flip = { .x = flip_x, .y = flip_y },
    }));
    (void) htable_put(
            ctx->cells, map_scatter_grid_key(cx, cy, ctx->grid.cx.min, ctx->grid.cy.min),
            (uint64_t) item_ix);
}


// -----------------------------------------------------------------------------
// map_area_build_scatter
// -----------------------------------------------------------------------------

bool map_area_build_scatter(
        const struct map_area *area, const struct map_area_geom *geom,
        const struct map_area_op *op, map_area_scatter_item_arr *out)
{
    if (!out) return false;
    arr_clear(out);

    if (!area || !geom || !op || op->kind != map_area_op_scatter ||
        !map_area_valid(area) || !map_area_op_valid(op))
        return false;

    if (!op->scatter.palette.len || !(op->scatter.density > 0.0))
        return true;

    double total_w = 0.0;
    for (size_t i = 0; i < op->scatter.palette.len; ++i)
        total_w += op->scatter.palette.v[i].weight;
    if (!(total_w > 0.0) || !isfinite(total_w)) return true;

    locus_cleanup(poly_free) struct poly tpoly = {0};
    if (!map_area_target_poly(geom, op, &tpoly)) return false;
    if (!tpoly.rings.len) return true;

    struct bbox tbb = poly_bounds(&tpoly);
    if (!bbox_valid(tbb) || bbox_empty(tbb)) return true;

    struct map_scatter_grid grid = {0};
    double grid_margin = op->scatter.contain ? 0.0 : op->scatter.margin;
    if (!map_scatter_grid_plan(
            tbb, area->origin, op->scatter.density, grid_margin, &grid))
        return true;

    locus_cleanup(arr_cleanup) arr(struct bbox) ring_bbs = {0};
    arr_resize(&ring_bbs, tpoly.rings.len);
    for (size_t r = 0; r < tpoly.rings.len; ++r) {
        struct poly_ring ring = tpoly.rings.v[r];
        ring_bbs.v[r] = (ring.len >= 2)
            ? bbox_from_pts(tpoly.verts.v + ring.off, ring.len)
            : bbox_nil();
    }

    double min_dist = grid.step * 0.45 * (1.0 - 0.5 * (1.0 - op->scatter.spread));
    locus_cleanup(htable_free) struct htable cells = {0};
    struct map_scatter_ctx ctx = {
        .origin = area->origin,
        .grid = grid,
        .tpoly = &tpoly,
        .ring_bbs = ring_bbs.v,
        .sc = &op->scatter,
        .total_w = total_w,
        .min_dist = min_dist,
        .min_d2 = min_dist * min_dist,
        .half_spread = 0.5 * op->scatter.spread,
        .cells = &cells,
        .out = out,
    };

    size_t visited = 0;
    for (int64_t cy = grid.cy.min; cy <= grid.cy.max && visited < map_area_scatter_max_cells; ++cy) {
        for (int64_t cx = grid.cx.min; cx <= grid.cx.max && visited < map_area_scatter_max_cells; ++cx) {
            if (out->len >= map_area_scatter_max_items) return true;
            visited++;
            map_scatter_try_cell(&ctx, cx, cy);
        }
    }
    return true;
}

bool map_area_bake_scatter(
        const struct map_area *area, const struct map_area_geom *geom,
        const struct map_area_op *op, map_object_arr *out)
{
    if (!out) return false;
    for (size_t i = 0; i < out->len; ++i)
        map_object_free(&out->v[i]);
    arr_clear(out);

    locus_cleanup(arr_cleanup) map_area_scatter_item_arr items = {0};
    if (!map_area_build_scatter(area, geom, op, &items)) return false;

    arr_reserve(out, items.len);
    for (size_t i = 0; i < items.len; ++i) {
        const struct map_area_scatter_item *it = &items.v[i];
        struct map_object obj = map_object_default();
        obj.layer_id = op->layer_id;
        map_asset_ref_copy(&obj.asset, &op->scatter.palette.v[it->asset_ix].asset);
        obj.pos = it->pos;
        obj.angle = it->angle;
        obj.scale = it->scale;
        obj.flip.x = it->flip.x;
        obj.flip.y = it->flip.y;
        obj.tint = op->scatter.tint;
        obj.custom_color = op->scatter.custom_color;
        arr_push(out, obj);
    }
    return true;
}
