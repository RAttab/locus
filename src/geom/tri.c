/* tri.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Polygon triangulation with holes via Eberly rightmost-first hole bridging,
// Morton Z-order spatial indexing (n > 64), and 3-pass iterative earcut recovery.
// Output vertices retain untouched world coordinates while geometry predicates
// run in normalized [-1, +1]^2 coordinates (CW outer > 0, CCW hole < 0 in Y-down).
// See algos/polygons.html (2. Triangulation with Holes (Eberly Bridging + Ear-Clipping + Morton Z)).


// -----------------------------------------------------------------------------
// helpers: sanitize & geometry
// -----------------------------------------------------------------------------

constexpr uint32_t tri_nil = UINT32_MAX;
constexpr size_t tri_morton_threshold = 64;
constexpr double tri_dup_eps = 1e-12;
constexpr double tri_area_eps = 1e-15;
constexpr double tri_sin2_eps = 1e-24;

struct tri_pt
{
    struct pt2 norm;
    struct pt2 world;
    bool pinned;
};
typedef arr(struct tri_pt) tri_pt_arr;

struct tri_vref
{
    struct pt2 pt;
    uint32_t idx;
};

struct tri_ring
{
    uint32_t off, len;
    double norm_area;
    double abs_area;
    double max_x;
    double max_x_y;
    uint32_t max_x_idx;
    struct pt2 rep;
    struct rect2 bounds;
    enum poly_ring_role role;
    bool is_hole;
    uint32_t parent;
};
typedef arr(struct tri_ring) tri_ring_arr;

struct tri_node
{
    uint32_t orig_idx;
    double x, y;
    uint32_t prev, next;
    uint32_t prev_z, next_z;
    uint32_t z;
};
typedef arr(struct tri_node) tri_node_arr;

struct tri_job
{
    uint32_t head;
    uint32_t count;
};
typedef arr(struct tri_job) tri_job_arr;

static inline bool tri_pt_near(struct pt2 a, struct pt2 b)
{
    return fabs(a.x - b.x) <= tri_dup_eps && fabs(a.y - b.y) <= tri_dup_eps;
}

// Normalized sin^2 threshold rejects near-collinear vertices without dropping
// sharp corners; 180-deg spikes (dot > 0) always collapse even when pinned.
static inline bool tri_is_collinear(struct pt2 a, struct pt2 b, struct pt2 c)
{
    double o = pt2_orient(a, b, c);
    if (fabs(o) > tri_area_eps) return false;
    double d2 = pt2_dist2(a, b) * pt2_dist2(b, c);
    return (o * o) <= (tri_sin2_eps * d2);
}

static inline bool tri_is_spike(struct pt2 a, struct pt2 b, struct pt2 c)
{
    return (a.x - b.x) * (c.x - b.x) + (a.y - b.y) * (c.y - b.y) > 0.0;
}

static int tri_cmp_vref(const void *pa, const void *pb)
{
    const struct tri_vref *a = pa;
    const struct tri_vref *b = pb;
    if (a->pt.x != b->pt.x) return (a->pt.x < b->pt.x) ? -1 : 1;
    if (a->pt.y != b->pt.y) return (a->pt.y < b->pt.y) ? -1 : 1;
    return (a->idx > b->idx) - (a->idx < b->idx);
}

static double tri_signed_area(const struct tri_pt *pts, uint32_t len)
{
    if (len < 3) return 0.0;
    struct pt2 o = pts[0].norm;
    double sum = 0.0;
    for (uint32_t i = 1; i + 1 < len; ++i)
        sum += pt2_cross(pt2_sub(pts[i].norm, o), pt2_sub(pts[i + 1].norm, o));
    return 0.5 * sum;
}

static bool tri_ring_ray_contains(const struct tri_pt *pts, uint32_t len, struct pt2 p)
{
    if (len < 3) return false;
    bool inside = false;
    for (uint32_t j = 0, k = len - 1; j < len; k = j++) {
        struct pt2 a = pts[k].norm;
        struct pt2 b = pts[j].norm;
        if ((a.y > p.y) != (b.y > p.y)) {
            double x_int = a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y);
            if (p.x < x_int) inside = !inside;
        }
    }
    return inside;
}

static struct pt2 tri_ring_interior_point(const struct tri_pt *pts, uint32_t len)
{
    if (!pts || !len) return pt2_nil();
    if (len < 3) return pts[0].norm;

    double y_min = pts[0].norm.y;
    for (uint32_t i = 1; i < len; ++i)
        if (pts[i].norm.y < y_min) y_min = pts[i].norm.y;

    double y_next = INFINITY;
    for (uint32_t i = 0; i < len; ++i)
        if (pts[i].norm.y > y_min && pts[i].norm.y < y_next) y_next = pts[i].norm.y;

    if (!isfinite(y_next)) return pts[0].norm;

    double y_mid = 0.5 * y_min + 0.5 * y_next;
    if (!(y_min < y_mid && y_mid < y_next)) return pts[0].norm;

    double stack_xs[poly_stack_rings] = {0};
    locus_cleanup(arr_cleanup) arr(double) heap_xs = {0};
    size_t count = 0;

    for (uint32_t j = 0, k = len - 1; j < len; k = j++) {
        struct pt2 a = pts[k].norm;
        struct pt2 b = pts[j].norm;
        if ((a.y > y_mid) != (b.y > y_mid)) {
            double x_int = a.x + (y_mid - a.y) * (b.x - a.x) / (b.y - a.y);
            if (!isfinite(x_int)) continue;
            if (heap_xs.len) {
                arr_push(&heap_xs, x_int);
            }
            else if (count < array_len(stack_xs)) {
                stack_xs[count++] = x_int;
            }
            else {
                arr_append(&heap_xs, stack_xs, count);
                arr_push(&heap_xs, x_int);
            }
        }
    }

    double *xs = heap_xs.len ? heap_xs.v : stack_xs;
    size_t n = heap_xs.len ? heap_xs.len : count;
    if (n < 2) return pts[0].norm;

    poly_sort_f64(xs, n);
    for (size_t i = 0; i + 1 < n; i += 2) {
        if (xs[i + 1] > xs[i]) {
            double x_mid = 0.5 * xs[i] + 0.5 * xs[i + 1];
            if (isfinite(x_mid)) return make_pt2(x_mid, y_mid);
        }
    }
    return pts[0].norm;
}

// Normalizes all rings into [-1, +1]^2 (preventing orient/area overflow at large
// world coordinates and aligning directly to the 15-bit Morton Z grid) while
// preserving original world coordinates for output. Marks vertices shared across
// touching rings/loops as pinned so collinear cleanup never opens cracks or erases
// shared hole-to-outer touch points.
static bool tri_sanitize_rings(
        const struct poly *poly,
        tri_pt_arr *pts,
        tri_ring_arr *rings)
{
    bool any = false;
    double min_x = 0.0, min_y = 0.0, max_x = 0.0, max_y = 0.0;

    locus_cleanup(arr_cleanup) arr(struct tri_vref) refs = {0};
    arr_reserve(&refs, poly->verts.len);

    for (size_t i = 0; i < poly->rings.len; ++i) {
        if (!poly_ring_valid(poly, (uint32_t) i)) return false;
        struct poly_ring r = poly->rings.v[i];
        for (uint32_t j = 0; j < r.len; ++j) {
            uint32_t v_idx = r.off + j;
            struct pt2 p = poly->verts.v[v_idx];
            if (!pt2_finite(p)) return false;
            arr_push(&refs, ((struct tri_vref) { .pt = p, .idx = v_idx }));
            if (!any) {
                min_x = max_x = p.x;
                min_y = max_y = p.y;
                any = true;
            }
            else {
                min_x = locus_min(min_x, p.x);
                min_y = locus_min(min_y, p.y);
                max_x = locus_max(max_x, p.x);
                max_y = locus_max(max_y, p.y);
            }
        }
    }
    if (!any) return false;

    double cx = 0.5 * min_x + 0.5 * max_x;
    double cy = 0.5 * min_y + 0.5 * max_y;
    double half_x = 0.5 * max_x - 0.5 * min_x;
    double half_y = 0.5 * max_y - 0.5 * min_y;
    double half_span = locus_max(half_x, half_y);
    if (!f64_is_pos(half_span) || !f64_all_finite(cx, cy, half_x, half_y))
        return false;

    locus_cleanup(arr_cleanup) arr(uint8_t) shared = {0};
    arr_reserve(&shared, poly->verts.len);
    shared.len = poly->verts.len;
    memset(shared.v, 0, shared.len);

    if (refs.len > 1) {
        qsort(refs.v, refs.len, sizeof(refs.v[0]), tri_cmp_vref);
        double tol = tri_dup_eps * half_span;
        for (size_t i = 0; i < refs.len; ++i) {
            size_t j = i + 1;
            while (j < refs.len && fabs(refs.v[j].pt.x - refs.v[i].pt.x) <= tol) {
                if (fabs(refs.v[j].pt.y - refs.v[i].pt.y) <= tol) {
                    shared.v[refs.v[i].idx] = 1;
                    shared.v[refs.v[j].idx] = 1;
                }
                j++;
            }
        }
    }

    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring r = poly->rings.v[i];
        if (r.len < 3) continue;

        size_t ring_off = pts->len;
        for (uint32_t j = 0; j < r.len; ++j) {
            uint32_t v_idx = r.off + j;
            struct pt2 w = poly->verts.v[v_idx];
            struct pt2 n = make_pt2((w.x - cx) / half_span, (w.y - cy) / half_span);
            if (!pt2_finite(n)) return false;

            bool pinned = shared.v[v_idx] != 0;
            bool skip = false;
            while (pts->len > ring_off) {
                struct tri_pt *prev = &pts->v[pts->len - 1];
                if (tri_pt_near(prev->norm, n)) {
                    prev->pinned |= pinned;
                    skip = true;
                    break;
                }
                if (pts->len - ring_off < 2) break;
                struct pt2 a = pts->v[pts->len - 2].norm;
                if (tri_is_collinear(a, prev->norm, n) &&
                    (!prev->pinned || tri_is_spike(a, prev->norm, n))) {
                    pts->len--;
                    continue;
                }
                break;
            }
            if (!skip) arr_push(pts, ((struct tri_pt) { .norm = n, .world = w, .pinned = pinned }));
        }

        size_t head = ring_off;
        while (pts->len - head >= 3) {
            struct tri_pt *first = &pts->v[head];
            struct tri_pt *last = &pts->v[pts->len - 1];
            if (tri_pt_near(last->norm, first->norm)) {
                first->pinned |= last->pinned;
                pts->len--;
                continue;
            }
            struct pt2 p2 = pts->v[pts->len - 2].norm;
            if (tri_is_collinear(p2, last->norm, first->norm) &&
                (!last->pinned || tri_is_spike(p2, last->norm, first->norm))) {
                pts->len--;
                continue;
            }
            struct pt2 s2 = pts->v[head + 1].norm;
            if (tri_is_collinear(last->norm, first->norm, s2) &&
                (!first->pinned || tri_is_spike(last->norm, first->norm, s2))) {
                head++;
                continue;
            }
            break;
        }

        size_t len = pts->len - head;
        if (len < 3) { pts->len = ring_off; continue; }
        if (head > ring_off) {
            memmove(&pts->v[ring_off], &pts->v[head], len * sizeof(pts->v[0]));
            pts->len = ring_off + len;
        }

        double area = tri_signed_area(pts->v + ring_off, (uint32_t) len);
        if (!isfinite(area) || fabs(area) <= tri_area_eps) {
            pts->len = ring_off;
            continue;
        }

        const struct tri_pt *rp = pts->v + ring_off;
        struct rect2 bb = make_rect2(rp[0].norm.x, rp[0].norm.y, rp[0].norm.x, rp[0].norm.y);
        for (size_t j = 1; j < len; ++j)
            bb = rect2_expand(bb, rp[j].norm);

        arr_push(rings, (struct tri_ring) {
            .off = (uint32_t) ring_off,
            .len = (uint32_t) len,
            .norm_area = area,
            .abs_area = fabs(area),
            .rep = tri_ring_interior_point(rp, (uint32_t) len),
            .bounds = bb,
            .role = r.role,
            .parent = tri_nil,
        });
    }

    return rings->len > 0;
}

static void tri_reverse_ring(struct tri_pt *pts, uint32_t len)
{
    for (uint32_t a = 0, b = len - 1; a < b; ++a, --b) {
        struct tri_pt tmp = pts[a];
        pts[a] = pts[b];
        pts[b] = tmp;
    }
}


// -----------------------------------------------------------------------------
// helpers: node predicates & Morton Z-order
// -----------------------------------------------------------------------------

static inline struct pt2 tri_node_pt(const struct tri_node *pool, uint32_t idx)
{
    return make_pt2(pool[idx].x, pool[idx].y);
}

static inline bool tri_node_eq(struct pt2 a, struct pt2 b)
{
    return a.x == b.x && a.y == b.y;
}

static bool tri_point_in_tri_cw(struct pt2 a, struct pt2 b, struct pt2 c, struct pt2 p)
{
    return pt2_orient(a, b, p) >= 0.0 &&
           pt2_orient(b, c, p) >= 0.0 &&
           pt2_orient(c, a, p) >= 0.0;
}

static bool tri_point_in_tri_any(struct pt2 a, struct pt2 b, struct pt2 c, struct pt2 p)
{
    if (pt2_orient(a, b, c) >= 0.0) return tri_point_in_tri_cw(a, b, c, p);
    return tri_point_in_tri_cw(a, c, b, p);
}

// Returns true iff ray a -> b lies inside the interior sector at vertex a
// (CW winding in Y-down: convex sector uses AND, reflex sector uses OR).
static bool tri_locally_inside(const struct tri_node *pool, uint32_t a_idx, uint32_t b_idx)
{
    struct pt2 a = tri_node_pt(pool, a_idx);
    struct pt2 b = tri_node_pt(pool, b_idx);
    struct pt2 prev = tri_node_pt(pool, pool[a_idx].prev);
    struct pt2 next = tri_node_pt(pool, pool[a_idx].next);

    if (pt2_orient(prev, a, next) >= 0.0)
        return pt2_orient(a, b, prev) >= 0.0 && pt2_orient(a, next, b) >= 0.0;
    return pt2_orient(a, b, prev) >= 0.0 || pt2_orient(a, next, b) >= 0.0;
}

static bool tri_on_seg(struct pt2 a, struct pt2 b, struct pt2 p)
{
    return p.x >= locus_min(a.x, b.x) && p.x <= locus_max(a.x, b.x) &&
           p.y >= locus_min(a.y, b.y) && p.y <= locus_max(a.y, b.y);
}

static bool tri_segs_intersect(struct pt2 a, struct pt2 b, struct pt2 c, struct pt2 d)
{
    if (locus_max(a.x, b.x) < locus_min(c.x, d.x) ||
        locus_max(c.x, d.x) < locus_min(a.x, b.x) ||
        locus_max(a.y, b.y) < locus_min(c.y, d.y) ||
        locus_max(c.y, d.y) < locus_min(a.y, b.y))
        return false;

    double o1 = pt2_orient(a, b, c);
    double o2 = pt2_orient(a, b, d);
    double o3 = pt2_orient(c, d, a);
    double o4 = pt2_orient(c, d, b);

    if (((o1 > 0.0 && o2 < 0.0) || (o1 < 0.0 && o2 > 0.0)) &&
        ((o3 > 0.0 && o4 < 0.0) || (o3 < 0.0 && o4 > 0.0)))
        return true;

    if (o1 == 0.0 && tri_on_seg(a, b, c)) return true;
    if (o2 == 0.0 && tri_on_seg(a, b, d)) return true;
    if (o3 == 0.0 && tri_on_seg(c, d, a)) return true;
    if (o4 == 0.0 && tri_on_seg(c, d, b)) return true;
    return false;
}

static bool tri_segs_strict_cross(struct pt2 a, struct pt2 b, struct pt2 c, struct pt2 d)
{
    double o1 = pt2_orient(a, b, c);
    double o2 = pt2_orient(a, b, d);
    double o3 = pt2_orient(c, d, a);
    double o4 = pt2_orient(c, d, b);

    return ((o1 > 0.0 && o2 < 0.0) || (o1 < 0.0 && o2 > 0.0)) &&
           ((o3 > 0.0 && o4 < 0.0) || (o3 < 0.0 && o4 > 0.0));
}

// Quantizes [-1, +1] to 15-bit [0, 32767] and interleaves X/Y bits into a
// 30-bit Morton Z-order code. Because bit-spreading preserves order on disjoint
// bit planes, any point inside an ear's AABB falls within [z_min, z_max].
// See algos/polygons.html (Morton Z-Order Bounding-Box Guarantee).
static uint32_t tri_z_order(double x, double y)
{
    uint32_t ix = (uint32_t) locus_bound((x + 1.0) * 16383.5, 0.0, 32767.0);
    uint32_t iy = (uint32_t) locus_bound((y + 1.0) * 16383.5, 0.0, 32767.0);

    ix = (ix | (ix << 8)) & 0x00FF00FFu;
    ix = (ix | (ix << 4)) & 0x0F0F0F0Fu;
    ix = (ix | (ix << 2)) & 0x33333333u;
    ix = (ix | (ix << 1)) & 0x55555555u;

    iy = (iy | (iy << 8)) & 0x00FF00FFu;
    iy = (iy | (iy << 4)) & 0x0F0F0F0Fu;
    iy = (iy | (iy << 2)) & 0x33333333u;
    iy = (iy | (iy << 1)) & 0x55555555u;

    return ix | (iy << 1);
}

// Bottom-up iterative merge sort along next_z/prev_z (O(n log n), zero stack recursion).
static uint32_t tri_sort_z(struct tri_node *pool, uint32_t head)
{
    if (head == tri_nil) return tri_nil;

    uint32_t list = head;
    uint32_t cur = head;
    do {
        uint32_t nxt = pool[cur].next;
        pool[cur].z = tri_z_order(pool[cur].x, pool[cur].y);
        pool[cur].next_z = (nxt == head) ? tri_nil : nxt;
        pool[cur].prev_z = tri_nil;
        cur = nxt;
    } while (cur != head);

    size_t in_size = 1;
    while (true) {
        uint32_t p = list;
        list = tri_nil;
        uint32_t tail = tri_nil;
        size_t num_merges = 0;

        while (p != tri_nil) {
            num_merges++;
            uint32_t q = p;
            size_t p_size = 0;
            for (size_t i = 0; i < in_size; ++i) {
                p_size++;
                q = pool[q].next_z;
                if (q == tri_nil) break;
            }

            size_t q_size = in_size;
            while (p_size > 0 || (q_size > 0 && q != tri_nil)) {
                uint32_t e = tri_nil;
                if (p_size != 0 && (q_size == 0 || q == tri_nil || pool[p].z <= pool[q].z)) {
                    e = p;
                    p = pool[p].next_z;
                    p_size--;
                }
                else {
                    e = q;
                    q = pool[q].next_z;
                    q_size--;
                }

                if (tail != tri_nil) pool[tail].next_z = e;
                else list = e;
                pool[e].prev_z = tail;
                tail = e;
            }
            p = q;
        }

        if (tail != tri_nil) pool[tail].next_z = tri_nil;
        if (num_merges <= 1) break;
        in_size *= 2;
    }

    return list;
}

static void tri_unlink_node(struct tri_node *pool, uint32_t idx, bool z_indexed)
{
    uint32_t p = pool[idx].prev;
    uint32_t n = pool[idx].next;
    pool[p].next = n;
    pool[n].prev = p;

    if (z_indexed) {
        uint32_t pz = pool[idx].prev_z;
        uint32_t nz = pool[idx].next_z;
        if (pz != tri_nil) pool[pz].next_z = nz;
        if (nz != tri_nil) pool[nz].prev_z = pz;
    }
}

static uint32_t tri_alloc_node(
        tri_node_arr *pool, uint32_t orig_idx, struct pt2 p)
{
    uint32_t idx = (uint32_t) pool->len;
    arr_push(pool, (struct tri_node) {
        .orig_idx = orig_idx,
        .x = p.x,
        .y = p.y,
        .prev = tri_nil,
        .next = tri_nil,
        .prev_z = tri_nil,
        .next_z = tri_nil,
    });
    return idx;
}

static uint32_t tri_build_ring_nodes(
        tri_node_arr *pool,
        const struct tri_pt *pts, uint32_t off, uint32_t len,
        uint32_t orig_base)
{
    uint32_t first = (uint32_t) pool->len;
    arr_reserve(pool, pool->len + len);
    for (uint32_t i = 0; i < len; ++i) {
        uint32_t idx = tri_alloc_node(pool, orig_base + i, pts[off + i].norm);
        uint32_t prev = (i == 0) ? (first + len - 1) : (idx - 1);
        uint32_t next = (i + 1 == len) ? first : (idx + 1);
        pool->v[idx].prev = prev;
        pool->v[idx].next = next;
    }
    return first;
}


// -----------------------------------------------------------------------------
// helpers: hole bridging (rightmost-first Eberly)
// -----------------------------------------------------------------------------

// Finds a mutually visible bridge vertex M on the combined outer ring for a
// hole's rightmost vertex K. Sorting holes by descending max_x ensures every
// unmerged hole lies strictly left of K, so the +X ray from K only meets outer
// or already-bridged edges.
// See algos/polygons.html (2. Triangulation with Holes (Eberly Bridging + Ear-Clipping + Morton Z)).
static uint32_t tri_find_hole_bridge(
        const struct tri_node *pool, uint32_t hole_k, uint32_t outer_head)
{
    struct pt2 k = tri_node_pt(pool, hole_k);
    double min_ix = INFINITY;
    uint32_t m = tri_nil;

    // 1. Cast +X ray from K to find closest intersecting edge (P, Q) on combined ring.
    uint32_t p_idx = outer_head;
    do {
        uint32_t q_idx = pool[p_idx].next;
        struct pt2 p = tri_node_pt(pool, p_idx);
        struct pt2 q = tri_node_pt(pool, q_idx);

        if ((p.y <= k.y && q.y >= k.y) || (q.y <= k.y && p.y >= k.y)) {
            double ix = INFINITY;
            if (p.y == q.y) {
                if (locus_max(p.x, q.x) >= k.x)
                    ix = locus_max(k.x, locus_min(p.x, q.x));
            }
            else {
                ix = p.x + (k.y - p.y) * (q.x - p.x) / (q.y - p.y);
            }

            if (isfinite(ix) && ix >= k.x && ix <= min_ix) {
                uint32_t cand = tri_nil;
                if (ix == p.x && p.y == k.y) cand = p_idx;
                else if (ix == q.x && q.y == k.y) cand = q_idx;
                else cand = (p.x >= q.x) ? p_idx : q_idx;

                if (ix < min_ix || (cand != tri_nil && tri_locally_inside(pool, cand, hole_k))) {
                    min_ix = ix;
                    m = cand;
                }
            }
        }
        p_idx = q_idx;
    } while (p_idx != outer_head);

    if (m == tri_nil) return tri_nil;

    struct pt2 m_pt = tri_node_pt(pool, m);
    if (tri_node_eq(k, m_pt)) {
        // Shared vertex: pick copy whose interior sector contains K's neighbor.
        uint32_t k_next = pool[hole_k].next;
        uint32_t best = m;
        if (!tri_locally_inside(pool, m, k_next)) {
            p_idx = outer_head;
            do {
                if (tri_node_eq(tri_node_pt(pool, p_idx), m_pt) &&
                    tri_locally_inside(pool, p_idx, k_next)) {
                    best = p_idx;
                    break;
                }
                p_idx = pool[p_idx].next;
            } while (p_idx != outer_head);
        }
        return best;
    }

    // Direct vertex hit on horizontal ray: disambiguate duplicate copies if needed.
    if (m_pt.y == k.y && m_pt.x == min_ix) {
        uint32_t best = m;
        if (!tri_locally_inside(pool, m, hole_k)) {
            p_idx = outer_head;
            do {
                if (tri_node_eq(tri_node_pt(pool, p_idx), m_pt) &&
                    tri_locally_inside(pool, p_idx, hole_k)) {
                    best = p_idx;
                    break;
                }
                p_idx = pool[p_idx].next;
            } while (p_idx != outer_head);
        }
        return best;
    }

    // 2. Scan reflex vertices inside triangle(K, I, M_init) to guarantee visibility.
    // Any invading reflex vertex occludes K->M_init; picking the one minimizing
    // tan(angle) = |P.y - K.y| / (P.x - K.x) (closest dist2 on ties) yields a
    // mutually visible bridge vertex M.
    struct pt2 i_pt = make_pt2(min_ix, k.y);
    struct pt2 m_init_pt = m_pt;
    double max_tri_x = locus_max(i_pt.x, m_init_pt.x);
    uint32_t stop = m;
    double tan_min = (m_pt.x > k.x) ? fabs(m_pt.y - k.y) / (m_pt.x - k.x) : INFINITY;
    double best_dist2 = pt2_dist2(k, m_pt);

    p_idx = pool[stop].next;
    while (p_idx != stop) {
        struct pt2 p = tri_node_pt(pool, p_idx);
        if (p.x >= k.x && p.x <= max_tri_x &&
            tri_point_in_tri_any(k, i_pt, m_init_pt, p) &&
            tri_locally_inside(pool, p_idx, hole_k)) {
            struct pt2 prev = tri_node_pt(pool, pool[p_idx].prev);
            struct pt2 next = tri_node_pt(pool, pool[p_idx].next);
            if (pt2_orient(prev, p, next) <= 0.0) {
                double tan_cur = (p.x > k.x)
                    ? fabs(p.y - k.y) / (p.x - k.x)
                    : (p.y == k.y ? 0.0 : INFINITY);
                double d2 = pt2_dist2(k, p);

                if (tan_cur < tan_min ||
                    (tan_cur == tan_min &&
                     (d2 < best_dist2 ||
                      (tri_node_eq(p, m_pt) && !tri_locally_inside(pool, m, hole_k))))) {
                    m = p_idx;
                    m_pt = p;
                    tan_min = tan_cur;
                    best_dist2 = d2;
                }
            }
        }
        p_idx = pool[p_idx].next;
    }

    // Final duplicate-vertex check on M in case another copy at M has locally_inside.
    if (!tri_locally_inside(pool, m, hole_k)) {
        p_idx = outer_head;
        do {
            if (tri_node_eq(tri_node_pt(pool, p_idx), m_pt) &&
                tri_locally_inside(pool, p_idx, hole_k)) {
                m = p_idx;
                break;
            }
            p_idx = pool[p_idx].next;
        } while (p_idx != outer_head);
    }

    return m;
}

// Splices hole K into combined ring at M: if M == K (touching vertex), rewires
// pointers directly without zero-length edges; otherwise duplicates M and K to
// insert a zero-width bidirectional bridge preserving CW outer + CCW hole order.
static void tri_splice_bridge(
        tri_node_arr *pool, uint32_t m_idx, uint32_t k_idx)
{
    struct pt2 mp = tri_node_pt(pool->v, m_idx);
    struct pt2 kp = tri_node_pt(pool->v, k_idx);
    if (tri_node_eq(mp, kp)) {
        struct tri_node *v = pool->v;
        uint32_t m_next = v[m_idx].next;
        uint32_t k_next = v[k_idx].next;
        v[m_idx].next = k_next;
        v[k_next].prev = m_idx;
        v[k_idx].next = m_next;
        v[m_next].prev = k_idx;
        return;
    }

    uint32_t m2 = tri_alloc_node(pool, pool->v[m_idx].orig_idx, mp);
    uint32_t k2 = tri_alloc_node(pool, pool->v[k_idx].orig_idx, kp);

    struct tri_node *v = pool->v;
    uint32_t m_next = v[m_idx].next;
    uint32_t k_prev = v[k_idx].prev;

    v[m_idx].next = k_idx;
    v[k_idx].prev = m_idx;

    v[k_prev].next = k2;
    v[k2].prev = k_prev;

    v[k2].next = m2;
    v[m2].prev = k2;

    v[m2].next = m_next;
    v[m_next].prev = m2;
}

static uint32_t tri_filter_ring_dups(
        struct tri_node *pool, uint32_t head, uint32_t *out_count)
{
    if (head == tri_nil) { *out_count = 0; return tri_nil; }

    uint32_t end = head;
    uint32_t p = head;
    uint32_t count = 0;

    while (true) {
        uint32_t nxt = pool[p].next;
        if (nxt == p) { *out_count = 0; return tri_nil; }

        if (tri_node_eq(tri_node_pt(pool, p), tri_node_pt(pool, nxt))) {
            tri_unlink_node(pool, p, false);
            if (p == head) head = nxt;
            p = end = nxt;
            if (pool[p].next == p) { *out_count = 0; return tri_nil; }
            continue;
        }
        p = nxt;
        if (p == end) break;
    }

    uint32_t cur = head;
    do {
        count++;
        cur = pool[cur].next;
    } while (cur != head);

    *out_count = count;
    return head;
}


// -----------------------------------------------------------------------------
// helpers: earcut + 3-pass recovery
// -----------------------------------------------------------------------------

static double tri_orient_eps(struct pt2 a, struct pt2 b, struct pt2 c)
{
    double s1 = fabs(b.x - a.x) + fabs(b.y - a.y);
    double s2 = fabs(c.x - a.x) + fabs(c.y - a.y);
    return 1e-12 * s1 * s2;
}

static bool tri_ray_in_open_wedge(
        struct pt2 v, struct pt2 r_cw, struct pt2 r_ccw, struct pt2 q)
{
    if (tri_node_eq(q, r_cw) || tri_node_eq(q, r_ccw)) return false;
    return pt2_orient(v, r_cw, q) > tri_orient_eps(v, r_cw, q) &&
           pt2_orient(v, q, r_ccw) > tri_orient_eps(v, q, r_ccw);
}

static bool tri_ray_along_dir(struct pt2 v, struct pt2 r, struct pt2 q)
{
    if (fabs(pt2_orient(v, r, q)) > tri_orient_eps(v, r, q)) return false;
    return (r.x - v.x) * (q.x - v.x) + (r.y - v.y) * (q.y - v.y) > 0.0;
}

// Pinch-vertex ear invasion test: when another loop vertex shares a corner
// of ear (a, b, c), a plain point-in-triangle check would report "on boundary"
// and block valid ears near bridges. Instead, reject only if either adjacent
// edge enters the open interior wedge (r_cw, v, r_ccw) or hugs both edges.
static bool tri_pinch_invades_corner(
        const struct tri_node *pool, uint32_t p_idx,
        struct pt2 v, struct pt2 r_cw, struct pt2 r_ccw)
{
    struct pt2 prev = tri_node_pt(pool, pool[p_idx].prev);
    struct pt2 next = tri_node_pt(pool, pool[p_idx].next);
    if (tri_ray_in_open_wedge(v, r_cw, r_ccw, prev) ||
        tri_ray_in_open_wedge(v, r_cw, r_ccw, next))
        return true;

    return tri_ray_along_dir(v, r_ccw, prev) && tri_ray_along_dir(v, r_cw, next);
}

// Checks whether any remaining reflex or pinch vertex invades candidate ear
// triangle (a, b, c) (with scale-aware -1e-12 edge tolerance for near-boundary hits).
static bool tri_invades_ear(
        const struct tri_node *pool, uint32_t p_idx,
        struct pt2 a, struct pt2 b, struct pt2 c)
{
    struct pt2 p = tri_node_pt(pool, p_idx);
    if (tri_node_eq(p, a)) return tri_pinch_invades_corner(pool, p_idx, a, b, c);
    if (tri_node_eq(p, b)) return tri_pinch_invades_corner(pool, p_idx, b, c, a);
    if (tri_node_eq(p, c)) return tri_pinch_invades_corner(pool, p_idx, c, a, b);

    struct pt2 prev = tri_node_pt(pool, pool[p_idx].prev);
    struct pt2 next = tri_node_pt(pool, pool[p_idx].next);
    if (pt2_orient(prev, p, next) > 0.0) return false;

    double eps_ab = -1e-12 * (fabs(b.x - a.x) + fabs(b.y - a.y));
    double eps_bc = -1e-12 * (fabs(c.x - b.x) + fabs(c.y - b.y));
    double eps_ca = -1e-12 * (fabs(a.x - c.x) + fabs(a.y - c.y));
    return pt2_orient(a, b, p) >= eps_ab &&
           pt2_orient(b, c, p) >= eps_bc &&
           pt2_orient(c, a, p) >= eps_ca;
}

// Ear validity test: b must be strictly convex (orient(a, b, c) > 0) and contain
// zero invading vertices. For n > 64, scans outward in both directions along the
// Morton Z-list bounded by the triangle AABB's [min_z, max_z] interval.
// See algos/polygons.html (Morton Z-Order Bounding-Box Guarantee).
static bool tri_is_ear(const struct tri_node *pool, uint32_t ear, bool z_indexed)
{
    uint32_t a_idx = pool[ear].prev;
    uint32_t c_idx = pool[ear].next;
    struct pt2 a = tri_node_pt(pool, a_idx);
    struct pt2 b = tri_node_pt(pool, ear);
    struct pt2 c = tri_node_pt(pool, c_idx);

    if (pt2_orient(a, b, c) <= 0.0) return false;

    double min_x = locus_min(a.x, locus_min(b.x, c.x));
    double max_x = locus_max(a.x, locus_max(b.x, c.x));
    double min_y = locus_min(a.y, locus_min(b.y, c.y));
    double max_y = locus_max(a.y, locus_max(b.y, c.y));

    if (!z_indexed) {
        uint32_t p = pool[c_idx].next;
        while (p != a_idx) {
            if (pool[p].x >= min_x && pool[p].x <= max_x &&
                pool[p].y >= min_y && pool[p].y <= max_y &&
                tri_invades_ear(pool, p, a, b, c))
                return false;
            p = pool[p].next;
        }
        return true;
    }

    uint32_t min_z = tri_z_order(min_x, min_y);
    uint32_t max_z = tri_z_order(max_x, max_y);
    uint32_t p = pool[ear].next_z;
    uint32_t n = pool[ear].prev_z;

    while (p != tri_nil && pool[p].z <= max_z &&
           n != tri_nil && pool[n].z >= min_z) {
        if (p != a_idx && p != c_idx &&
            pool[p].x >= min_x && pool[p].x <= max_x &&
            pool[p].y >= min_y && pool[p].y <= max_y &&
            tri_invades_ear(pool, p, a, b, c))
            return false;
        p = pool[p].next_z;

        if (n != a_idx && n != c_idx &&
            pool[n].x >= min_x && pool[n].x <= max_x &&
            pool[n].y >= min_y && pool[n].y <= max_y &&
            tri_invades_ear(pool, n, a, b, c))
            return false;
        n = pool[n].prev_z;
    }

    while (p != tri_nil && pool[p].z <= max_z) {
        if (p != a_idx && p != c_idx &&
            pool[p].x >= min_x && pool[p].x <= max_x &&
            pool[p].y >= min_y && pool[p].y <= max_y &&
            tri_invades_ear(pool, p, a, b, c))
            return false;
        p = pool[p].next_z;
    }

    while (n != tri_nil && pool[n].z >= min_z) {
        if (n != a_idx && n != c_idx &&
            pool[n].x >= min_x && pool[n].x <= max_x &&
            pool[n].y >= min_y && pool[n].y <= max_y &&
            tri_invades_ear(pool, n, a, b, c))
            return false;
        n = pool[n].prev_z;
    }

    return true;
}

static void tri_emit_cw(
        struct poly_mesh *out, const struct tri_node *pool,
        uint32_t a, uint32_t b, uint32_t c)
{
    double o = pt2_orient(
            tri_node_pt(pool, a), tri_node_pt(pool, b), tri_node_pt(pool, c));
    if (o < 0.0) { uint32_t t = b; b = c; c = t; }
    arr_push(&out->elems, pool[a].orig_idx);
    arr_push(&out->elems, pool[b].orig_idx);
    arr_push(&out->elems, pool[c].orig_idx);
}

// Pass 1 recovery: clips a 4-vertex local crossing (a->b x c->d) by emitting
// triangle (a, b, c) and unlinking b so Pass 0 can resume.
static bool tri_cure_local_intersections(
        struct tri_node *pool, uint32_t *head, uint32_t *count,
        bool z_indexed, struct poly_mesh *out)
{
    if (*count < 4) return false;

    uint32_t p = *head;
    for (uint32_t i = 0; i < *count; ++i) {
        uint32_t a = pool[p].prev;
        uint32_t b = p;
        uint32_t c = pool[p].next;
        uint32_t d = pool[c].next;

        if (a != d && tri_segs_strict_cross(
                tri_node_pt(pool, a), tri_node_pt(pool, b),
                tri_node_pt(pool, c), tri_node_pt(pool, d))) {
            tri_emit_cw(out, pool, a, b, c);
            tri_unlink_node(pool, b, z_indexed);
            if (*head == b) *head = c;
            (*count)--;
            return true;
        }
        p = c;
    }
    return false;
}

static bool tri_node_ring_contains(
        const struct tri_node *pool, uint32_t head, struct pt2 p)
{
    bool inside = false;
    uint32_t cur = head;
    do {
        uint32_t nxt = pool[cur].next;
        struct pt2 a = tri_node_pt(pool, cur);
        struct pt2 b = tri_node_pt(pool, nxt);
        if ((a.y > p.y) != (b.y > p.y)) {
            double x_int = a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y);
            if (p.x < x_int) inside = !inside;
        }
        cur = nxt;
    } while (cur != head);
    return inside;
}

static bool tri_diagonal_valid(
        const struct tri_node *pool, uint32_t head, uint32_t p_idx, uint32_t q_idx)
{
    struct pt2 p = tri_node_pt(pool, p_idx);
    struct pt2 q = tri_node_pt(pool, q_idx);
    if (tri_node_eq(p, q)) return false;

    if (!tri_locally_inside(pool, p_idx, q_idx) ||
        !tri_locally_inside(pool, q_idx, p_idx))
        return false;

    if (tri_ray_along_dir(p, tri_node_pt(pool, pool[p_idx].prev), q) ||
        tri_ray_along_dir(p, tri_node_pt(pool, pool[p_idx].next), q) ||
        tri_ray_along_dir(q, tri_node_pt(pool, pool[q_idx].prev), p) ||
        tri_ray_along_dir(q, tri_node_pt(pool, pool[q_idx].next), p))
        return false;

    struct pt2 mid = make_pt2(0.5 * p.x + 0.5 * q.x, 0.5 * p.y + 0.5 * q.y);
    if (!tri_node_ring_contains(pool, head, mid)) return false;

    uint32_t e = head;
    do {
        uint32_t e_next = pool[e].next;
        if (e != p_idx && e != q_idx && e_next != p_idx && e_next != q_idx) {
            struct pt2 a = tri_node_pt(pool, e);
            struct pt2 b = tri_node_pt(pool, e_next);
            bool touches_pq = tri_node_eq(a, p) || tri_node_eq(a, q) ||
                              tri_node_eq(b, p) || tri_node_eq(b, q);
            if (touches_pq) {
                if ((tri_node_eq(a, p) && tri_node_eq(b, q)) ||
                    (tri_node_eq(a, q) && tri_node_eq(b, p)) ||
                    (tri_node_eq(a, p) && tri_ray_along_dir(p, q, b)) ||
                    (tri_node_eq(b, p) && tri_ray_along_dir(p, q, a)) ||
                    (tri_node_eq(a, q) && tri_ray_along_dir(q, p, b)) ||
                    (tri_node_eq(b, q) && tri_ray_along_dir(q, p, a)) ||
                    tri_segs_strict_cross(p, q, a, b))
                    return false;
            }
            else if (tri_segs_intersect(p, q, a, b)) {
                return false;
            }
        }
        e = e_next;
    } while (e != head);

    return true;
}

// Pass 2 recovery: splits a stalled ring along an unobstructed interior diagonal
// (locally inside both endpoints, midpoint inside ring, zero crossings) and
// pushes both sub-rings onto the explicit work stack (zero C recursion).
static bool tri_split_diagonal(
        tri_node_arr *pool,
        uint32_t head, uint32_t count,
        tri_job_arr *stack)
{
    if (count < 4) return false;

    uint32_t p = head;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t q = pool->v[pool->v[p].next].next;
        for (uint32_t step = 2; step + 2 <= count; ++step) {
            if (tri_diagonal_valid(pool->v, head, p, q)) {
                uint32_t p2 = tri_alloc_node(
                        pool, pool->v[p].orig_idx, tri_node_pt(pool->v, p));
                uint32_t q2 = tri_alloc_node(
                        pool, pool->v[q].orig_idx, tri_node_pt(pool->v, q));

                struct tri_node *v = pool->v;
                uint32_t p_next = v[p].next;
                uint32_t q_prev = v[q].prev;

                v[p].next = q;
                v[q].prev = p;

                v[p2].next = p_next;
                v[p_next].prev = p2;

                v[q_prev].next = q2;
                v[q2].prev = q_prev;

                v[q2].next = p2;
                v[p2].prev = q2;

                uint32_t count2 = step + 1;
                uint32_t count1 = count - step + 1;
                arr_push(stack, (struct tri_job) { .head = p2, .count = count2 });
                arr_push(stack, (struct tri_job) { .head = p, .count = count1 });
                return true;
            }
            q = pool->v[q].next;
        }
        p = pool->v[p].next;
    }
    return false;
}

// Iterative earcut with 3-pass recovery:
//   Pass 0: clip strict ears (folding zero-length/spike pinch pairs as exposed).
//   Pass 1: cure adjacent 4-vertex self-crossings when a full lap finds 0 ears.
//   Pass 2: split along a valid interior diagonal onto the explicit work stack.
//   Safety net: drop one stuck vertex so n strictly decreases (AFL++ totality).
// See algos/polygons.html (Earcut 3-Pass Recovery (Live Editing & AFL++ Totality)).
static void tri_earcut_component(
        tri_node_arr *pool,
        uint32_t head, uint32_t count,
        struct poly_mesh *out)
{
    if (head == tri_nil || count < 3) return;

    locus_cleanup(arr_cleanup) tri_job_arr stack = {0};
    arr_push(&stack, (struct tri_job) { .head = head, .count = count });

    size_t max_steps = 4 * pool->len + 1024;
    size_t steps = 0;

    while (stack.len > 0 && steps < max_steps) {
        struct tri_job job = arr_pop(&stack);
        uint32_t ear = job.head;
        uint32_t n = job.count;
        if (n < 3) continue;

        if (n == 3) {
            tri_emit_cw(out, pool->v, ear, pool->v[ear].next, pool->v[pool->v[ear].next].next);
            steps++;
            continue;
        }

        bool z_indexed = (n > tri_morton_threshold);
        if (z_indexed) (void) tri_sort_z(pool->v, ear);

        uint32_t stop = ear;
        while (n > 3 && steps < max_steps) {
            uint32_t prev = pool->v[ear].prev;
            uint32_t next = pool->v[ear].next;
            uint32_t next2 = pool->v[next].next;
            uint32_t prev2 = pool->v[prev].prev;

            if (tri_node_eq(tri_node_pt(pool->v, prev), tri_node_pt(pool->v, next))) {
                uint32_t after = next2;
                tri_unlink_node(pool->v, ear, z_indexed);
                tri_unlink_node(pool->v, next, z_indexed);
                n -= 2;
                steps++;
                ear = after;
                stop = ear;
                continue;
            }
            if (tri_node_eq(tri_node_pt(pool->v, ear), tri_node_pt(pool->v, next2))) {
                tri_unlink_node(pool->v, next, z_indexed);
                tri_unlink_node(pool->v, next2, z_indexed);
                n -= 2;
                steps++;
                stop = ear;
                continue;
            }
            if (tri_node_eq(tri_node_pt(pool->v, ear), tri_node_pt(pool->v, prev2))) {
                tri_unlink_node(pool->v, prev, z_indexed);
                tri_unlink_node(pool->v, prev2, z_indexed);
                n -= 2;
                steps++;
                stop = ear;
                continue;
            }

            if (tri_is_ear(pool->v, ear, z_indexed)) {
                tri_emit_cw(out, pool->v, prev, ear, next);
                tri_unlink_node(pool->v, ear, z_indexed);
                n--;
                steps++;
                ear = pool->v[next].next;
                stop = ear;
                continue;
            }

            ear = next;
            if (ear != stop) continue;

            // Full lap with zero strict ears: escalate through 3-pass recovery.
            steps++;
            if (tri_cure_local_intersections(pool->v, &ear, &n, z_indexed, out)) {
                stop = ear;
                continue;
            }

            if (tri_split_diagonal(pool, ear, n, &stack)) {
                ear = tri_nil;
                break;
            }

            // Final safety net: drop stuck vertex so n strictly decreases.
            uint32_t nxt = pool->v[ear].next;
            tri_unlink_node(pool->v, ear, z_indexed);
            n--;
            ear = nxt;
            stop = ear;
        }

        if (ear != tri_nil && n == 3 && steps < max_steps) {
            tri_emit_cw(out, pool->v, ear, pool->v[ear].next, pool->v[pool->v[ear].next].next);
            steps++;
        }
    }
}


// -----------------------------------------------------------------------------
// helpers: convex fast-path & hole sorting
// -----------------------------------------------------------------------------

// O(n) simple convex fast-path test in Y-down: every turn must be CW (>= 0,
// with >= 3 strict corners) and edge Y directions may reverse at most twice.
// The Y-monotone reversal check rejects self-intersecting star polygons (e.g. a
// CW pentagram has all turns > 0 yet winds 4*pi with > 2 Y reversals).
static bool tri_is_simple_convex(const struct tri_pt *pts, uint32_t n)
{
    if (n < 3) return false;

    uint32_t strict_pos = 0;
    uint32_t first_nz = tri_nil;

    for (uint32_t i = 0; i < n; ++i) {
        struct pt2 a = pts[(i + n - 1) % n].norm;
        struct pt2 b = pts[i].norm;
        struct pt2 c = pts[(i + 1) % n].norm;
        double o = pt2_orient(a, b, c);
        if (o < 0.0) return false;
        if (o > 0.0) strict_pos++;

        if (first_nz == tri_nil && pts[(i + 1) % n].norm.y != pts[i].norm.y)
            first_nz = i;
    }
    if (strict_pos < 3 || first_nz == tri_nil) return false;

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

static void tri_sort_holes_desc_x(
        uint32_t *hole_indices, size_t count, const struct tri_ring *rings)
{
    for (size_t i = 1; i < count; ++i) {
        uint32_t key = hole_indices[i];
        double kx = rings[key].max_x;
        double ky = rings[key].max_x_y;
        size_t j = i;
        while (j > 0) {
            uint32_t prev = hole_indices[j - 1];
            if (rings[prev].max_x > kx ||
                (rings[prev].max_x == kx && rings[prev].max_x_y <= ky))
                break;
            hole_indices[j] = prev;
            j--;
        }
        hole_indices[j] = key;
    }
}


// -----------------------------------------------------------------------------
// poly_triangulate
// -----------------------------------------------------------------------------

bool poly_triangulate(const struct poly *poly, struct poly_mesh *out)
{
    if (!out) return false;
    poly_mesh_clear(out);
    if (!poly || !poly->rings.len || !poly->verts.len) return false;

    locus_cleanup(arr_cleanup) tri_pt_arr pts = {0};
    locus_cleanup(arr_cleanup) tri_ring_arr rings = {0};
    if (!tri_sanitize_rings(poly, &pts, &rings)) return false;

    // Resolve ring roles (auto via even-odd nesting depth).
    for (size_t i = 0; i < rings.len; ++i) {
        if (rings.v[i].role == poly_ring_outer) { rings.v[i].is_hole = false; continue; }
        if (rings.v[i].role == poly_ring_hole) { rings.v[i].is_hole = true; continue; }

        size_t depth = 0;
        for (size_t j = 0; j < rings.len; ++j) {
            if (j == i) continue;
            if (rings.v[j].abs_area <= rings.v[i].abs_area) continue;
            if (!rect2_contains(rings.v[j].bounds, rings.v[i].rep)) continue;
            if (tri_ring_ray_contains(pts.v + rings.v[j].off, rings.v[j].len, rings.v[i].rep))
                depth++;
        }
        rings.v[i].is_hole = (depth % 2) != 0;
    }

    // Attach each hole to its smallest-area enclosing outer/island ring.
    for (size_t i = 0; i < rings.len; ++i) {
        if (!rings.v[i].is_hole) continue;
        double best_area = INFINITY;
        uint32_t best_parent = tri_nil;

        for (size_t j = 0; j < rings.len; ++j) {
            if (rings.v[j].is_hole) continue;
            if (rings.v[j].abs_area <= rings.v[i].abs_area) continue;
            if (rings.v[j].abs_area >= best_area) continue;
            if (!rect2_contains(rings.v[j].bounds, rings.v[i].rep)) continue;
            if (tri_ring_ray_contains(pts.v + rings.v[j].off, rings.v[j].len, rings.v[i].rep)) {
                best_area = rings.v[j].abs_area;
                best_parent = (uint32_t) j;
            }
        }
        rings.v[i].parent = best_parent;
    }

    // Orient rings (outer CW > 0, hole CCW < 0) and locate hole rightmost vertex K.
    for (size_t i = 0; i < rings.len; ++i) {
        struct tri_ring *r = &rings.v[i];
        bool want_flip = r->is_hole ? (r->norm_area > 0.0) : (r->norm_area < 0.0);
        if (want_flip) {
            tri_reverse_ring(pts.v + r->off, r->len);
            r->norm_area = -r->norm_area;
        }
        if (r->is_hole) {
            uint32_t k_idx = 0;
            struct pt2 best = pts.v[r->off].norm;
            for (uint32_t j = 1; j < r->len; ++j) {
                struct pt2 cand = pts.v[r->off + j].norm;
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

    locus_cleanup(arr_cleanup) arr(uint32_t) comp_holes = {0};
    locus_cleanup(arr_cleanup) tri_node_arr pool = {0};

    for (size_t i = 0; i < rings.len; ++i) {
        if (rings.v[i].is_hole) continue;

        arr_clear(&comp_holes);
        for (size_t h = 0; h < rings.len; ++h) {
            if (rings.v[h].is_hole && rings.v[h].parent == (uint32_t) i)
                arr_push(&comp_holes, (uint32_t) h);
        }

        const struct tri_ring *outer = &rings.v[i];
        uint32_t outer_orig_base = (uint32_t) out->verts.len;
        arr_reserve(&out->verts, out->verts.len + outer->len);
        for (uint32_t j = 0; j < outer->len; ++j)
            arr_push(&out->verts, pts.v[outer->off + j].world);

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

        if (comp_holes.len > 1)
            tri_sort_holes_desc_x(comp_holes.v, comp_holes.len, rings.v);

        for (size_t h = 0; h < comp_holes.len; ++h) {
            const struct tri_ring *hr = &rings.v[comp_holes.v[h]];
            uint32_t hole_orig_base = (uint32_t) out->verts.len;
            arr_reserve(&out->verts, out->verts.len + hr->len);
            for (uint32_t j = 0; j < hr->len; ++j)
                arr_push(&out->verts, pts.v[hr->off + j].world);

            uint32_t hole_head = tri_build_ring_nodes(
                    &pool, pts.v, hr->off, hr->len, hole_orig_base);
            uint32_t hole_k = hole_head + hr->max_x_idx;
            uint32_t m_idx = tri_nil;

            // Prefer an existing shared vertex so touching holes splice with zero bridge edge
            // (requiring both incident hole edges to enter the outer interior sector at o_cur).
            uint32_t h_cur = hole_head;
            do {
                struct pt2 hp = tri_node_pt(pool.v, h_cur);
                uint32_t o_cur = outer_head;
                do {
                    if (tri_node_eq(hp, tri_node_pt(pool.v, o_cur)) &&
                        tri_locally_inside(pool.v, o_cur, pool.v[h_cur].next) &&
                        tri_locally_inside(pool.v, o_cur, pool.v[h_cur].prev)) {
                        hole_k = h_cur;
                        m_idx = o_cur;
                        break;
                    }
                    o_cur = pool.v[o_cur].next;
                } while (o_cur != outer_head);
                if (m_idx != tri_nil) break;
                h_cur = pool.v[h_cur].next;
            } while (h_cur != hole_head);

            if (m_idx == tri_nil)
                m_idx = tri_find_hole_bridge(pool.v, hole_k, outer_head);
            if (m_idx == tri_nil) continue;

            tri_splice_bridge(&pool, m_idx, hole_k);
        }

        uint32_t ring_count = 0;
        outer_head = tri_filter_ring_dups(pool.v, outer_head, &ring_count);
        tri_earcut_component(&pool, outer_head, ring_count, out);
    }

    if (!out->elems.len) {
        poly_mesh_clear(out);
        return false;
    }
    return true;
}
