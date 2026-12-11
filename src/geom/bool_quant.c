/* bool_quant.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// types & exact arithmetic
// -----------------------------------------------------------------------------

// Coordinates are quantized into [-2^30, +2^30] (~31-bit signed span) so edge
// deltas fit in int32_t-like range and 3-way cross-multiplied sweep predicates
// (num * dx <= ~2^93) fit comfortably in signed __int128 without overflow.
typedef __int128 bool_i128;

constexpr int64_t bool_grid_max = (int64_t) (1LL << 30);

struct bool_pt
{
    int64_t x, y;
};
typedef arr(struct bool_pt) bool_pt_arr;

struct bool_seg
{
    struct bool_pt p0; // p0 < p1 in lexicographic (x, y) order
    struct bool_pt p1;
    int32_t da;        // +1 / -1 for poly A (0 for vertical or poly B)
    int32_t db;        // +1 / -1 for poly B (0 for vertical or poly A)
    uint32_t s_node;   // active AVL node handle (0 = bool_tree_nil)
    bool dead;
};
typedef arr(struct bool_seg) bool_seg_arr;
typedef arr(uint32_t) bool_u32_arr;

static inline bool bool_pt_eq(struct bool_pt a, struct bool_pt b)
{
    return a.x == b.x && a.y == b.y;
}

static inline int bool_pt_cmp(struct bool_pt a, struct bool_pt b)
{
    if (a.x != b.x) return (a.x < b.x) ? -1 : 1;
    if (a.y != b.y) return (a.y < b.y) ? -1 : 1;
    return 0;
}

static inline bool_i128 bool_cross_i128(
        int64_t ax, int64_t ay, int64_t bx, int64_t by)
{
    return (bool_i128) ax * by - (bool_i128) ay * bx;
}

static inline bool_i128 bool_dot_i128(
        int64_t ax, int64_t ay, int64_t bx, int64_t by)
{
    return (bool_i128) ax * bx + (bool_i128) ay * by;
}

static inline bool_i128 bool_orient_i128(
        struct bool_pt a, struct bool_pt b, struct bool_pt c)
{
    return bool_cross_i128(b.x - a.x, b.y - a.y, c.x - a.x, c.y - a.y);
}

static inline struct bool_pt bool_stride_pt(
        const void *base, size_t stride, size_t i)
{
    struct bool_pt p;
    memcpy(&p, (const uint8_t *) base + i * stride, sizeof(p));
    return p;
}

static bool_i128 bool_qring_area2_stride(
        const void *base, size_t stride, size_t len)
{
    if (!base || len < 3) return 0;

    struct bool_pt o = bool_stride_pt(base, stride, 0);
    struct bool_pt prev = bool_stride_pt(base, stride, 1);
    bool_i128 sum = 0;
    for (size_t i = 1; i + 1 < len; ++i) {
        struct bool_pt cur = bool_stride_pt(base, stride, i + 1);
        sum += bool_cross_i128(prev.x - o.x, prev.y - o.y, cur.x - o.x, cur.y - o.y);
        prev = cur;
    }
    return sum;
}

// Canonicalizes segment endpoints so p0 < p1 (strictly left-to-right when dx > 0).
// Vertical segments carry da = db = 0 because they never cross an interior
// scanline x_s; their left/right windings are probed directly in Phase 2.
static struct bool_seg bool_make_canon_seg(
        struct bool_pt u, struct bool_pt v, int32_t da, int32_t db)
{
    if (bool_pt_cmp(u, v) > 0) {
        struct bool_pt tmp = u;
        u = v;
        v = tmp;
    }
    if (u.x == v.x) { da = 0; db = 0; }
    return (struct bool_seg) {
        .p0 = u,
        .p1 = v,
        .da = da,
        .db = db,
        .s_node = 0,
    };
}


// -----------------------------------------------------------------------------
// phase 0: quantization & ring normalization
// -----------------------------------------------------------------------------

struct bool_ring_tmp
{
    uint32_t off, len;
    enum poly_ring_role role;
    int64_t min_x, min_y, max_x, max_y;
    bool_i128 area2;
    bool_i128 abs_area2;
    struct pt interior;
    bool valid;
    bool is_hole;
};
typedef arr(struct bool_ring_tmp) bool_ring_tmp_arr;

struct bool_grid
{
    struct pt center;
    double step;
    double inv_step;
};

static inline double bool_grid_scale(double v, struct bool_grid g)
{
    return (g.inv_step > 0.0) ? (v * g.inv_step) : (v / g.step);
}

static bool bool_grid_from_bbox(
        struct bbox bb, bool any, struct bool_grid *out)
{
    if (!any || !out || !bbox_finite(bb)) return false;

    struct pt mid = bbox_center(bb);
    struct pt half = bbox_half(bb);
    double half_span = fmax(half.x, half.y);
    if (!f64_is_pos(half_span) || !pt_finite(mid) || !pt_finite(half))
        return false;

    double max_abs = fmax(
            fmax(fabs(bb.x0), fabs(bb.x1)),
            fmax(fabs(bb.y0), fabs(bb.y1)));

    int span_exp = ilogb(half_span);
    int step_exp = span_exp - 29;
    if (half_span > ldexp((double) (bool_grid_max - 4), step_exp))
        step_exp++;

    // Keep grid step a power of two >= 4*ULP at max_abs so unquantizing
    // center + q * step is exact in binary64 (0-ULP rounding) and distinct
    // grid vertices never collapse or flip orientation in world coordinates.
    if (max_abs > 0.0) {
        int max_exp = ilogb(max_abs);
        int ulp_exp = max_exp - 50;
        if (half_span < ldexp(16.0, ulp_exp))
            ulp_exp = max_exp - 51;
        if (step_exp < ulp_exp) step_exp = ulp_exp;
    }

    double step = ldexp(1.0, step_exp);
    if (!f64_is_pos(step)) return false;
    double inv_step = (step_exp >= -1020) ? ldexp(1.0, -step_exp) : 0.0;
    if (inv_step > 0.0 && !isfinite(inv_step)) return false;

    struct bool_grid g = { .step = step, .inv_step = inv_step };
    double cx = nearbyint(bool_grid_scale(mid.x, g)) * step;
    double cy = nearbyint(bool_grid_scale(mid.y, g)) * step;
    if (!f64_all_finite(cx, cy)) return false;

    g.center = make_pt(cx, cy);
    *out = g;
    return true;
}

static inline struct bool_pt bool_quantize_pt(struct pt p, struct bool_grid grid)
{
    double sx = bool_grid_scale(p.x - grid.center.x, grid);
    double sy = bool_grid_scale(p.y - grid.center.y, grid);
    return (struct bool_pt) {
        .x = i64_clamp(llround(sx), -bool_grid_max, bool_grid_max),
        .y = i64_clamp(llround(sy), -bool_grid_max, bool_grid_max),
    };
}

static inline struct pt bool_unquantize_pt(struct bool_pt p, struct bool_grid grid)
{
    return make_pt(
            grid.center.x + (double) p.x * grid.step,
            grid.center.y + (double) p.y * grid.step);
}

static struct pt bool_qring_interior_pt(const struct bool_pt *pts, uint32_t len)
{
    if (!pts || !len) return pt_nil();
    locus_cleanup(arr_cleanup) pt_arr dpts = {0};
    arr_reserve(&dpts, len);
    for (uint32_t i = 0; i < len; ++i)
        arr_push(&dpts, make_pt((double) pts[i].x, (double) pts[i].y));

    // half_int_y keeps probe lines at .5 grid coordinates away from integer vertices.
    return geom_ring_interior_pt_stride(dpts.v, sizeof(dpts.v[0]), dpts.len, true);
}

static bool bool_qring_ray_contains(
        const struct bool_pt *pts, uint32_t len, struct pt p)
{
    bool inside = false;
    for (uint32_t j = 0, k = len - 1; j < len; k = j++) {
        struct pt a = make_pt((double) pts[k].x, (double) pts[k].y);
        struct pt b = make_pt((double) pts[j].x, (double) pts[j].y);
        double x_int = 0.0;
        if (geom_ray_cross_x(a, b, p.y, &x_int) && p.x < x_int)
            inside = !inside;
    }
    return inside;
}

static void bool_quantize_ring(
        const struct poly *poly,
        struct poly_ring r,
        struct bool_grid grid,
        bool_pt_arr *qpts,
        bool_ring_tmp_arr *meta)
{
    if (r.len < 3) return;

    size_t off = qpts->len;
    for (uint32_t j = 0; j < r.len; ++j) {
        struct bool_pt qp = bool_quantize_pt(poly->verts.v[r.off + j], grid);
        if (qpts->len > off && bool_pt_eq(qpts->v[qpts->len - 1], qp)) continue;
        arr_push(qpts, qp);
    }
    while (qpts->len > off + 1 && bool_pt_eq(qpts->v[qpts->len - 1], qpts->v[off]))
        qpts->len--;

    uint32_t len = (uint32_t) (qpts->len - off);
    bool_i128 area2 = bool_qring_area2_stride(qpts->v + off, sizeof(qpts->v[0]), len);
    if (len < 3 || area2 == 0) { qpts->len = off; return; }

    int64_t rx0 = qpts->v[off].x, rx1 = rx0;
    int64_t ry0 = qpts->v[off].y, ry1 = ry0;
    for (uint32_t j = 1; j < len; ++j) {
        struct bool_pt p = qpts->v[off + j];
        rx0 = locus_min(rx0, p.x);
        rx1 = locus_max(rx1, p.x);
        ry0 = locus_min(ry0, p.y);
        ry1 = locus_max(ry1, p.y);
    }

    arr_push(meta, ((struct bool_ring_tmp) {
        .off = (uint32_t) off,
        .len = len,
        .role = r.role,
        .min_x = rx0,
        .min_y = ry0,
        .max_x = rx1,
        .max_y = ry1,
        .area2 = area2,
        .abs_area2 = (area2 < 0) ? -area2 : area2,
        .interior = (r.role == poly_ring_auto) ? bool_qring_interior_pt(qpts->v + off, len) : pt_nil(),
        .valid = true,
    }));
}

// Keep exact bool_i128 abs_area2 comparison so 1-grid-unit diffs at 2^30 scale stay exact.
static void bool_resolve_qring_holes(
        const struct bool_pt *qpts, struct bool_ring_tmp *meta, size_t len)
{
    for (size_t i = 0; i < len; ++i) {
        if (!meta[i].valid) continue;
        if (meta[i].role == poly_ring_outer) { meta[i].is_hole = false; continue; }
        if (meta[i].role == poly_ring_hole) { meta[i].is_hole = true; continue; }

        size_t depth = 0;
        for (size_t j = 0; j < len; ++j) {
            if (j == i || !meta[j].valid) continue;
            if (meta[j].abs_area2 <= meta[i].abs_area2) continue;
            if (meta[i].interior.x < (double) meta[j].min_x ||
                meta[i].interior.x > (double) meta[j].max_x ||
                meta[i].interior.y < (double) meta[j].min_y ||
                meta[i].interior.y > (double) meta[j].max_y)
                continue;
            if (bool_qring_ray_contains(qpts + meta[j].off, meta[j].len, meta[i].interior))
                depth++;
        }
        meta[i].is_hole = (depth % 2) != 0;
    }
}

static void bool_emit_poly_segs(
        const struct poly *poly,
        int poly_idx,
        struct bool_grid grid,
        bool_seg_arr *segs)
{
    if (!poly || !poly->rings.len) return;

    locus_cleanup(arr_cleanup) bool_pt_arr qpts = {0};
    locus_cleanup(arr_cleanup) bool_ring_tmp_arr meta = {0};
    arr_reserve(&meta, poly->rings.len);

    for (size_t i = 0; i < poly->rings.len; ++i)
        bool_quantize_ring(poly, poly->rings.v[i], grid, &qpts, &meta);

    bool_resolve_qring_holes(qpts.v, meta.v, meta.len);

    for (size_t i = 0; i < meta.len; ++i) {
        struct bool_ring_tmp *rm = &meta.v[i];
        if (!rm->valid) continue;

        // Orient outer CW (area2 > 0) and holes CCW (area2 < 0).
        bool want_flip = rm->is_hole ? (rm->area2 > 0) : (rm->area2 < 0);
        if (want_flip)
            arr_reverse_slice(&qpts, rm->off, rm->len);

        const struct bool_pt *rp = qpts.v + rm->off;
        for (uint32_t j = 0; j < rm->len; ++j) {
            struct bool_pt u = rp[j];
            struct bool_pt v = rp[(j + 1 == rm->len) ? 0 : (j + 1)];
            if (bool_pt_eq(u, v)) continue;

            int32_t delta = (u.x == v.x) ? 0 : ((u.x < v.x) ? 1 : -1);
            int32_t da = (poly_idx == 0) ? delta : 0;
            int32_t db = (poly_idx == 1) ? delta : 0;
            arr_push(segs, bool_make_canon_seg(u, v, da, db));
        }
    }
}

static int bool_cmp_seg_lex(const void *pa, const void *pb)
{
    const struct bool_seg *a = pa;
    const struct bool_seg *b = pb;
    int c0 = bool_pt_cmp(a->p0, b->p0);
    if (c0 != 0) return c0;
    return bool_pt_cmp(a->p1, b->p1);
}

// Compacts dead/zero-length segments, sorts lexicographically by (p0, p1), and
// merges coincident edges by summing (da, db) so opposite-winding overlaps
// cancel out cleanly.
static void bool_compact_dedup_segs(bool_seg_arr *segs)
{
    size_t keep = 0;
    for (size_t i = 0; i < segs->len; ++i) {
        struct bool_seg s = segs->v[i];
        if (s.dead || bool_pt_eq(s.p0, s.p1)) continue;
        s.s_node = 0;
        segs->v[keep++] = s;
    }
    segs->len = keep;
    if (!segs->len) return;

    arr_sort(segs, bool_cmp_seg_lex);

    size_t write = 0;
    for (size_t i = 0; i < segs->len; ) {
        struct bool_seg merged = segs->v[i];
        size_t j = i + 1;
        while (j < segs->len &&
               bool_pt_eq(merged.p0, segs->v[j].p0) &&
               bool_pt_eq(merged.p1, segs->v[j].p1)) {
            merged.da += segs->v[j].da;
            merged.db += segs->v[j].db;
            j++;
        }
        bool is_vert = (merged.p0.x == merged.p1.x);
        if (is_vert || merged.da != 0 || merged.db != 0)
            segs->v[write++] = merged;
        i = j;
    }
    segs->len = write;
}
