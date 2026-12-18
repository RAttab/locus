/* poly_tri.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Polygon triangulation with holes via Eberly rightmost-first hole bridging,
// Morton Z-order spatial indexing (n > 64), and 3-pass iterative earcut recovery.
// Output vertices retain untouched world coordinates while geometry predicates
// run in normalized [-1, +1]^2 coordinates (CW outer > 0, CCW hole < 0 in Y-down).
//
// References:
// - Eberly (2002/2008), "Triangulation by Ear Clipping", Geometric Tools.
// - Morton (1966), "A Computer Oriented Geodetic Data Base and a New Technique
//   in File Sequencing", IBM (Morton Z-order curve).
// - Meisters (1975), "Polygons Have Ears", Am. Math. Monthly 82(6).
// - Held (2001), "FIST: Fast Industrial-Strength Triangulation of Polygons",
//   Algorithmica 30(4); Agafonkin, Mapbox earcut (Morton Z + 3-pass recovery).
//
// See algos/polygons.html (2. Triangulation with Holes (Eberly Bridging + Ear-Clipping + Morton Z)).


// -----------------------------------------------------------------------------
// helpers: sanitize & normalization
// -----------------------------------------------------------------------------

// Tolerances in normalized [-1, +1]^2 space. Keep tri_dup_eps (~2 ULPs) strictly
// below tri_area_eps so valid hairline corridors do not collapse during cleanup.
constexpr double tri_dup_eps = 0x1p-51;   // ~2 ULPs near-duplicate vertex collapse
constexpr double tri_area_eps = 1e-15;    // min ring area relative to ring_span^2
constexpr double tri_sin2_eps = 1e-24;    // collinearity: sin^2(theta) <= (1e-12)^2

struct tri_vref
{
    struct pt pt;
    uint32_t idx;
};
typedef arr(struct tri_vref) tri_vref_arr;

static inline bool tri_pt_near(struct pt a, struct pt b)
{
    return fabs(a.x - b.x) <= tri_dup_eps && fabs(a.y - b.y) <= tri_dup_eps;
}

// Scale-free sin^2 <= 10^-24 threshold rejects near-collinear vertices without
// dropping sharp corners; 180-deg spikes (dot > 0) collapse even when pinned.
static inline bool tri_is_collinear(struct pt a, struct pt b, struct pt c)
{
    double o = tri_turn_orient(a, b, c);
    if (fabs(o) > tri_area_eps) return false;
    double d2 = pt_dist2(a, b) * pt_dist2(b, c);
    return (o * o) <= (tri_sin2_eps * d2);
}

// True when vertex b can be dropped during ring sanitization: collinear smooth
// vertices drop unless pinned (preserving touching-hole pinch points), while
// 180-deg spikes (outgoing vectors (a - b) and (c - b) pointing the same way)
// always collapse even when pinned.
static inline bool tri_can_strip_vert(
        struct pt a, struct tri_pt b, struct pt c)
{
    if (!tri_is_collinear(a, b.norm, c)) return false;
    return !b.pinned || pt_dot(pt_sub(a, b.norm), pt_sub(c, b.norm)) > 0.0;
}

static int tri_cmp_vref(const void *pa, const void *pb)
{
    const struct tri_vref *a = pa;
    const struct tri_vref *b = pb;
    int cmp = geom_cmp_pt(a->pt, b->pt);
    if (cmp != 0) return cmp;
    return (a->idx > b->idx) - (a->idx < b->idx);
}

static bool tri_collect_bounds_and_refs(
        const struct poly *poly, tri_vref_arr *refs, struct bbox *out_bb)
{
    bool any = false;
    struct bbox bb = bbox_nil();
    arr_reserve(refs, poly->verts.len);

    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring r = geom_poly_ring(poly, (uint32_t) i);
        for (uint32_t j = 0; j < r.len; ++j) {
            uint32_t v_idx = r.off + j;
            struct pt p = poly->verts.v[v_idx];
            if (!pt_finite(p)) return false;
            arr_push(refs, ((struct tri_vref) { .pt = p, .idx = v_idx }));
            bb = any ? bbox_expand(bb, p) : bbox_from_pt(p);
            any = true;
        }
    }

    *out_bb = bb;
    return any;
}

static void tri_mark_shared_verts(
        tri_vref_arr *refs, size_t vert_len, double half_span,
        struct bits *shared)
{
    if (refs->len <= 1) return;

    arr_sort(refs, tri_cmp_vref);
    double tol = tri_shared_eps * half_span;
    for (size_t i = 0; i < refs->len; ++i) {
        for (size_t j = i + 1; j < refs->len; ++j) {
            if (fabs(refs->v[j].pt.x - refs->v[i].pt.x) > tol) break;
            if (fabs(refs->v[j].pt.y - refs->v[i].pt.y) <= tol) {
                if (!shared->len) bits_grow(shared, vert_len);
                bits_set(shared, refs->v[i].idx);
                bits_set(shared, refs->v[j].idx);
            }
        }
    }
}

static void tri_push_norm_pt(
        tri_pt_arr *pts, size_t ring_off, struct pt n, struct pt w, bool pinned)
{
    while (pts->len > ring_off) {
        struct tri_pt *prev = &pts->v[pts->len - 1];
        if (tri_pt_near(prev->norm, n)) {
            prev->pinned |= pinned;
            return;
        }
        if (pts->len - ring_off < 2) break;
        struct pt a = pts->v[pts->len - 2].norm;
        if (!tri_can_strip_vert(a, *prev, n)) break;
        pts->len--;
    }
    arr_push(pts, ((struct tri_pt) { .norm = n, .world = w, .pinned = pinned }));
}

static size_t tri_trim_ring_wrap(tri_pt_arr *pts, size_t ring_off)
{
    size_t head = ring_off;
    while (pts->len - head >= 3) {
        struct tri_pt *first = &pts->v[head];
        struct tri_pt *last = &pts->v[pts->len - 1];
        if (tri_pt_near(last->norm, first->norm)) {
            first->pinned |= last->pinned;
            pts->len--;
            continue;
        }
        struct pt p2 = pts->v[pts->len - 2].norm;
        if (tri_can_strip_vert(p2, *last, first->norm)) {
            pts->len--;
            continue;
        }
        struct pt s2 = pts->v[head + 1].norm;
        if (tri_can_strip_vert(last->norm, *first, s2)) {
            head++;
            continue;
        }
        break;
    }

    size_t len = pts->len - head;
    if (len < 3) { pts->len = ring_off; return 0; }
    if (head > ring_off) arr_erase_slice(pts, ring_off, head - ring_off);
    return len;
}

static bool tri_push_cleaned_ring(
        const struct poly *poly, size_t ring_idx, struct geom_norm norm,
        const struct bits *shared, tri_pt_arr *pts, tri_ring_arr *rings)
{
    struct poly_ring r = poly->rings.v[ring_idx];
    if (r.len < 3) return true;

    size_t ring_off = pts->len;
    for (uint32_t j = 0; j < r.len; ++j) {
        uint32_t v_idx = r.off + j;
        struct pt w = poly->verts.v[v_idx];
        struct pt n = geom_norm_pt(norm, w);
        if (!pt_finite(n)) return false;
        tri_push_norm_pt(pts, ring_off, n, w, bits_has(shared, v_idx));
    }

    size_t len = tri_trim_ring_wrap(pts, ring_off);
    if (!len) return true;

    const struct tri_pt *rp = pts->v + ring_off;
    struct bbox bb = bbox_from_pts_stride(&rp[0].norm, sizeof(rp[0]), len, nullptr);

    // Scale the degenerate-area threshold by each ring's own normalized span^2 so
    // tiny valid islands far apart inside a large bbox are not pruned.
    double ring_span = locus_max(bbox_w(bb), bbox_h(bb));
    double area = geom_ring_area_stride(&rp[0].norm, sizeof(rp[0]), len);
    if (!isfinite(area) || area == 0.0 ||
        !f64_is_pos(ring_span) || fabs(area) <= tri_area_eps * ring_span * ring_span) {
        pts->len = ring_off;
        return true;
    }

    // Keep computing .interior for poly_ring_hole as well as poly_ring_auto
    // because hole parent attachment needs an interior point even for explicit holes.
    struct pt interior = (r.role == poly_ring_auto || r.role == poly_ring_hole)
        ? geom_ring_interior_pt_stride(&rp[0].norm, sizeof(rp[0]), len, false)
        : pt_nil();

    bool has_pinned = false;
    for (size_t j = 0; j < len; ++j) {
        if (rp[j].pinned) { has_pinned = true; break; }
    }

    arr_push(rings, (struct tri_ring) {
        .off = (uint32_t) ring_off,
        .len = (uint32_t) len,
        .norm_area = area,
        .abs_area = fabs(area),
        .interior = interior,
        .bounds = bb,
        .role = r.role,
        .has_pinned = has_pinned,
        .parent = tri_nil,
    });
    return true;
}

// Normalizes all rings into [-1, +1]^2 (preventing orient/area overflow at large
// world coordinates and aligning directly to the 15-bit Morton Z grid) while
// preserving original world coordinates for output. Marks vertices shared across
// touching rings/loops as pinned so collinear cleanup never opens cracks or erases
// shared hole-to-outer touch points.
static bool tri_sanitize_rings(
        const struct poly *poly, tri_pt_arr *pts, tri_ring_arr *rings)
{
    locus_cleanup(arr_cleanup) tri_vref_arr refs = {0};
    struct bbox bb = bbox_nil();
    if (!tri_collect_bounds_and_refs(poly, &refs, &bb)) return false;

    struct geom_norm norm = {0};
    if (!geom_norm_from_bbox(bb, true, &norm)) return false;

    locus_cleanup(bits_free) struct bits shared = {0};
    tri_mark_shared_verts(&refs, poly->verts.len, norm.half_span, &shared);

    for (size_t i = 0; i < poly->rings.len; ++i) {
        if (!tri_push_cleaned_ring(poly, i, norm, &shared, pts, rings))
            return false;
    }
    return rings->len > 0;
}


// -----------------------------------------------------------------------------
// helpers: convex fast-path
// -----------------------------------------------------------------------------

// O(n) simple convex fast-path test in Y-down: every turn must be strictly CW
// (> 0 and non-collinear so pinned edge-touch points fall through to earcut
// instead of creating T-junctions or zero-area fan triangles), every fan
// triangle must keep orient > 0, and edge Y directions may reverse at most twice.
// The Y-monotone reversal check rejects self-intersecting star polygons (e.g. a
// CW pentagram has all turns > 0 yet winds 4*pi with > 2 Y reversals).
static bool tri_is_simple_convex(const struct tri_pt *pts, uint32_t n)
{
    if (n < 3) return false;

    uint32_t first_nz = tri_nil;

    for (uint32_t i = 0; i < n; ++i) {
        struct pt a = pts[(i + n - 1) % n].norm;
        struct pt b = pts[i].norm;
        struct pt c = pts[(i + 1) % n].norm;
        double o = tri_turn_orient(a, b, c);
        if (o <= 0.0 || tri_is_collinear(a, b, c)) return false;
        if (i >= 2 && tri_orient(pts[0].norm, a, b) <= 0.0) return false;

        if (first_nz == tri_nil && pts[(i + 1) % n].norm.y != pts[i].norm.y)
            first_nz = i;
    }
    if (first_nz == tri_nil) return false;

    int prev_dir = (pts[(first_nz + 1) % n].norm.y > pts[first_nz].norm.y) ? 1 : -1;
    uint32_t reversals = 0;
    for (uint32_t step = 1; step <= n; ++step) {
        uint32_t i = (first_nz + step) % n;
        double dy = pts[(i + 1) % n].norm.y - pts[i].norm.y;
        if (dy == 0.0) continue;
        int cur_dir = (dy > 0.0) ? 1 : -1;
        if (cur_dir != prev_dir) {
            reversals++;
            if (reversals > 2) return false;
            prev_dir = cur_dir;
        }
    }
    return true;
}


// -----------------------------------------------------------------------------
// helpers: ring roles & orientation
// -----------------------------------------------------------------------------

static void tri_resolve_roles_and_parents(
        const tri_pt_arr *pts, tri_ring_arr *rings)
{
    static_assert(tri_nil == geom_ring_nil);

    locus_cleanup(geom_ring_buf_free) struct geom_ring_buf descs = {0};
    geom_ring_buf_init(&descs, rings->len);

    for (size_t i = 0; i < rings->len; ++i) {
        const struct tri_ring *r = &rings->v[i];
        descs.v[i] = (struct geom_ring_desc) {
            .bounds = r->bounds,
            .interior = r->interior,
            .abs_area = r->abs_area,
            .pts = &pts->v[r->off].norm,
            .stride = sizeof(pts->v[0]),
            .len = r->len,
            .role = r->role,
            .valid = true,
        };
    }

    geom_ring_classify(descs.v, descs.len, true);
    for (size_t i = 0; i < rings->len; ++i) {
        rings->v[i].is_hole = descs.v[i].is_hole;
        rings->v[i].parent = descs.v[i].parent;
    }
}

static void tri_orient_and_mark_holes(tri_pt_arr *pts, tri_ring_arr *rings)
{
    for (size_t i = 0; i < rings->len; ++i) {
        struct tri_ring *r = &rings->v[i];
        bool want_flip = r->is_hole ? (r->norm_area > 0.0) : (r->norm_area < 0.0);
        if (want_flip) {
            arr_reverse_slice(pts, r->off, r->len);
            r->norm_area = -r->norm_area;
        }
        if (!r->is_hole) continue;

        uint32_t k_idx = 0;
        struct pt best = pts->v[r->off].norm;
        for (uint32_t j = 1; j < r->len; ++j) {
            struct pt cand = pts->v[r->off + j].norm;
            if (cand.x > best.x || (cand.x == best.x && cand.y < best.y)) {
                best = cand;
                k_idx = j;
            }
        }
        r->max_x = best.x;
        r->max_x_y = best.y;
        r->max_x_idx = k_idx;
    }
}


// -----------------------------------------------------------------------------
// poly_triangulate
// -----------------------------------------------------------------------------

bool poly_triangulate(const struct poly *poly, struct mesh *out)
{
    if (!out) return false;
    mesh_clear(out);
    if (!poly || !poly->rings.len || !poly->verts.len) return false;

    locus_cleanup(arr_cleanup) tri_pt_arr pts = {0};
    locus_cleanup(arr_cleanup) tri_ring_arr rings = {0};
    if (!tri_sanitize_rings(poly, &pts, &rings)) return false;

    tri_resolve_roles_and_parents(&pts, &rings);
    tri_orient_and_mark_holes(&pts, &rings);

    locus_cleanup(arr_cleanup) tri_u32_arr comp_holes = {0};
    locus_cleanup(arr_cleanup) tri_node_arr pool = {0};

    for (size_t i = 0; i < rings.len; ++i) {
        if (rings.v[i].is_hole) continue;

        arr_clear(&comp_holes);
        for (size_t h = 0; h < rings.len; ++h)
            if (rings.v[h].is_hole && rings.v[h].parent == (uint32_t) i)
                arr_push(&comp_holes, (uint32_t) h);

        const struct tri_ring *outer = &rings.v[i];
        uint32_t outer_orig_base = tri_push_mesh_ring(pts.v, outer, out);

        if (comp_holes.len == 0 && tri_is_simple_convex(pts.v + outer->off, outer->len)) {
            arr_reserve(&out->elems, out->elems.len + (outer->len - 2) * 3);
            for (uint32_t j = 1; j + 1 < outer->len; ++j) {
                arr_push(&out->elems, outer_orig_base);
                arr_push(&out->elems, outer_orig_base + j);
                arr_push(&out->elems, outer_orig_base + j + 1);
            }
            continue;
        }

        arr_clear(&pool);
        uint32_t outer_head = tri_build_ring_nodes(
                &pool, pts.v, outer->off, outer->len, outer_orig_base);
        tri_bridge_component_holes(
                pts.v, rings.v, &comp_holes, outer_head, &pool, out);

        uint32_t ring_count = 0;
        outer_head = tri_filter_ring_dups(pool.v, outer_head, &ring_count);
        tri_earcut_component(&pool, outer_head, ring_count, out);
    }

    if (!out->elems.len) { mesh_clear(out); return false; }
    out->edge_aa = false;
    return true;
}
