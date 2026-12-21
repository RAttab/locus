/* area_scatter.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static inline double map_scatter_rand01(struct rng *r)
{
    return (double) (rng_step(r) >> 11) * 0x1.0p-53;
}

static inline uint64_t map_scatter_grid_key(
        int64_t cx, int64_t cy, int64_t cx0, int64_t cy0)
{
    uint64_t ux = (uint64_t) (uint32_t) (cx - cx0 + 1);
    uint64_t uy = (uint64_t) (uint32_t) (cy - cy0 + 1);
    return (ux << 32) | uy;
}

static double map_scatter_poly_dist2(const struct poly *poly, struct pt query)
{
    double best = INFINITY;
    for (size_t r = 0; r < poly->rings.len; ++r) {
        struct poly_ring ring = poly->rings.v[r];
        if (ring.len < 2) continue;
        const struct pt *pts = poly->verts.v + ring.off;
        struct bbox rb = bbox_from_pts(pts, ring.len);
        if (bbox_dist2(rb, query) >= best) continue;

        for (uint32_t i = 0; i < ring.len; ++i) {
            struct pt a = pts[i];
            struct pt b = pts[(i + 1 == ring.len) ? 0 : (i + 1)];
            double d2 = geom_pt_seg_dist2(query, a, b);
            if (d2 < best) best = d2;
        }
    }
    return best;
}

static uint32_t map_scatter_pick_asset(
        const map_scatter_entry_arr *palette, double total_w, struct rng *r)
{
    double target = map_scatter_rand01(r) * total_w;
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
        const struct poly *poly, struct pt pos, double margin)
{
    bool inside = poly_contains(poly, pos);
    if (margin == 0.0) return inside;
    double margin2 = margin * margin;
    if (margin > 0.0) {
        if (!inside) return false;
        double d2 = map_scatter_poly_dist2(poly, pos);
        return isfinite(margin2) ? (d2 >= margin2) : (sqrt(d2) >= margin);
    }
    if (inside) return true;
    double d2 = map_scatter_poly_dist2(poly, pos);
    return isfinite(margin2) ? (d2 <= margin2) : (sqrt(d2) <= -margin);
}

static bool map_scatter_neighbor_clear(
        const struct htable *cells, const map_area_scatter_item_arr *items,
        int64_t cx, int64_t cy, int64_t cx0, int64_t cy0,
        struct pt pos, double min_dist, double min_d2)
{
    static const int64_t offs[4][2] = {
        { -1, -1 }, { 0, -1 }, { 1, -1 }, { -1, 0 },
    };
    for (size_t k = 0; k < 4; ++k) {
        int64_t nx = cx + offs[k][0];
        int64_t ny = cy + offs[k][1];
        if (nx < cx0 || ny < cy0) continue;
        struct htable_ret hr = htable_get(
                cells, map_scatter_grid_key(nx, ny, cx0, cy0));
        if (!hr.ok) continue;
        struct pt prev = items->v[hr.value].pos;
        double d2 = pt_dist2(prev, pos);
        bool too_close = (isfinite(min_d2) && isfinite(d2))
            ? (d2 < min_d2)
            : (pt_dist(prev, pos) < min_dist);
        if (too_close) return false;
    }
    return true;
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

    double step = 1.0 / sqrt(op->scatter.density);
    double pad = fmax(0.0, -op->scatter.margin);
    struct bbox qbb = bbox_pad(tbb, pad);
    if (!bbox_valid(qbb)) return true;

    double span_x = qbb.x1 - qbb.x0;
    double span_y = qbb.y1 - qbb.y0;
    if (!f64_all_finite(span_x, span_y)) return true;

    double max_cells = (double) map_area_scatter_max_cells;
    double approx = (span_x / step + 3.0) * (span_y / step + 3.0);
    if (!isfinite(approx))
        step = fmax(step, fmax(span_x, span_y) / sqrt(max_cells));

    for (;;) {
        double cur = ((span_x / step) + 3.0) * ((span_y / step) + 3.0);
        if (cur <= max_cells) break;
        double next_step = isfinite(cur)
            ? step * fmax(1.25, sqrt(cur / max_cells))
            : step * 2.0;
        if (!(next_step > step) || !isfinite(next_step)) return true;
        step = next_step;
    }

    double fx0 = floor((qbb.x0 - area->origin.x) / step);
    double fx1 = floor((qbb.x1 - area->origin.x) / step);
    double fy0 = floor((qbb.y0 - area->origin.y) / step);
    double fy1 = floor((qbb.y1 - area->origin.y) / step);
    if (!f64_all_finite(fx0, fx1, fy0, fy1)) return true;

    // 2^62 keeps +-1 padding and key deltas strictly within int64_t without float-cast UB.
    constexpr double cell_limit = 0x1.0p62;
    if (fx0 < -cell_limit || fx1 > cell_limit ||
        fy0 < -cell_limit || fy1 > cell_limit)
        return true;

    int64_t cx0 = (int64_t) fx0 - 1;
    int64_t cx1 = (int64_t) fx1 + 1;
    int64_t cy0 = (int64_t) fy0 - 1;
    int64_t cy1 = (int64_t) fy1 + 1;
    if (cx1 < cx0 || cy1 < cy0) return true;
    if ((fx1 - fx0) > (double) (UINT32_MAX - 4) ||
        (fy1 - fy0) > (double) (UINT32_MAX - 4))
        return true;
    if (cx1 - cx0 > (int64_t) UINT32_MAX - 2 ||
        cy1 - cy0 > (int64_t) UINT32_MAX - 2)
        return true;

    double min_dist = step * 0.45 * (1.0 - 0.5 * (1.0 - op->scatter.spread));
    double min_d2 = min_dist * min_dist;
    double half_spread = 0.5 * op->scatter.spread;

    locus_cleanup(htable_free) struct htable cells = {0};
    size_t visited = 0;

    for (int64_t cy = cy0; cy <= cy1 && visited < map_area_scatter_max_cells; ++cy) {
        for (int64_t cx = cx0; cx <= cx1 && visited < map_area_scatter_max_cells; ++cx) {
            if (out->len >= map_area_scatter_max_items) return true;
            visited++;

            struct { uint64_t seed; int64_t cx, cy; } key = { op->scatter.seed, cx, cy };
            uint64_t h = hash_bytes(hash_init(), &key, sizeof(key));
            struct rng r = make_rng(h ? h : 1ULL);

            double jx = (map_scatter_rand01(&r) * 2.0 - 1.0) * half_spread;
            double jy = (map_scatter_rand01(&r) * 2.0 - 1.0) * half_spread;
            struct pt pos = make_pt(
                    area->origin.x + ((double) cx + 0.5 + jx) * step,
                    area->origin.y + ((double) cy + 0.5 + jy) * step);
            if (!pt_finite(pos)) continue;

            if (!map_scatter_accept_margin(&tpoly, pos, op->scatter.margin))
                continue;
            if (!map_scatter_neighbor_clear(
                    &cells, out, cx, cy, cx0, cy0, pos, min_dist, min_d2))
                continue;

            uint32_t asset_ix = map_scatter_pick_asset(
                    &op->scatter.palette, total_w, &r);
            double scale = op->scatter.scale.min +
                map_scatter_rand01(&r) * (op->scatter.scale.max - op->scatter.scale.min);
            double angle = op->scatter.rot.min +
                map_scatter_rand01(&r) * (op->scatter.rot.max - op->scatter.rot.min);
            bool flip_x = op->scatter.flip.h ? (map_scatter_rand01(&r) < 0.5) : false;
            bool flip_y = op->scatter.flip.v ? (map_scatter_rand01(&r) < 0.5) : false;

            size_t item_ix = out->len;
            arr_push(out, ((struct map_area_scatter_item) {
                .asset_ix = asset_ix,
                .pos = pos,
                .angle = angle,
                .scale = scale,
                .flip = { .x = flip_x, .y = flip_y },
            }));
            (void) htable_put(
                    &cells, map_scatter_grid_key(cx, cy, cx0, cy0), (uint64_t) item_ix);
        }
    }
    return true;
}
