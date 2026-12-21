/* poly_tri_bridge.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Shared triangulation node-pool/ring data model, ring doubly-linked list
// construction, and Eberly rightmost-first hole bridging with visibility-
// triangle reflex scanning and edge tightening.
//
// References:
// - Eberly (2002/2008), "Triangulation by Ear Clipping", Geometric Tools
//   (rightmost-first hole bridging & visibility lemma).
// - Jeannerod, Louvet, Muller (2013), "Further analysis of Kahan's algorithm
//   for the accurate computation of 2x2 determinants", Math. Comp. 82(284).
//
// See algos/polygons.html (2. Triangulation with Holes (Eberly Bridging + Ear-Clipping + Morton Z)).


// -----------------------------------------------------------------------------
// shared tri types & node pool
// -----------------------------------------------------------------------------

constexpr uint32_t tri_nil = UINT32_MAX;
constexpr double tri_shared_eps = 1e-12; // cross-ring pinch-point pinning tolerance
// Normalized perpendicular distance (~1.4e-14, ~64 binary64 ULPs) for hole-on-edge touch.
constexpr double tri_edge_touch_eps = 0x1p-46;

struct tri_pt
{
    struct pt norm;
    struct pt world;
    bool pinned;
};
typedef arr(struct tri_pt) tri_pt_arr;

struct tri_ring
{
    uint32_t off, len;
    double norm_area;
    double abs_area;
    struct { struct pt pt; uint32_t idx; } max_x;
    struct pt interior;
    struct bbox bounds;
    enum poly_ring_role role;
    bool is_hole;
    bool has_pinned;
    uint32_t parent;
};
typedef arr(struct tri_ring) tri_ring_arr;
typedef arr(uint32_t) tri_u32_arr;

struct tri_node
{
    uint32_t orig_idx;
    double x, y;
    uint32_t prev, next;
    uint32_t prev_z, next_z;
    uint32_t z;
};
typedef arr(struct tri_node) tri_node_arr;

static inline struct pt tri_node_pt(const struct tri_node *pool, uint32_t idx)
{
    return make_pt(pool[idx].x, pool[idx].y);
}

static uint32_t tri_push_node(
        tri_node_arr *pool, uint32_t orig_idx, struct pt p)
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

static inline double tri_orient_eps(struct pt a, struct pt b, struct pt c)
{
    double s1 = fabs(b.x - a.x) + fabs(b.y - a.y);
    double s2 = fabs(c.x - a.x) + fabs(c.y - a.y);
    return 1e-12 * s1 * s2;
}

// Clamps orientation tolerance away from zero near endpoints (|c - a| -> 0) so
// ULP-perturbed collinear vertices near K do not slip under DBL_EPSILON.
static inline double tri_orient_tol(struct pt a, struct pt b, struct pt c)
{
    double s1 = fabs(b.x - a.x) + fabs(b.y - a.y);
    return locus_max(tri_orient_eps(a, b, c), 1e-13 * s1);
}

// Kahan's FMA 2x2 determinant (u.x * v.y - u.y * v.x): <= 2 ULP relative error
// and exact sign independent of compiler FMA contraction (Jeannerod et al. 2013).
static inline double tri_cross_exact(struct pt u, struct pt v)
{
    double w = u.y * v.x;
    return fma(u.x, v.y, -w) + fma(-u.y, v.x, w);
}

static inline double tri_orient(struct pt a, struct pt b, struct pt c)
{
    return tri_cross_exact(pt_sub(b, a), pt_sub(c, a));
}

// Vertex-anchored turn cross product (a - prev) x (next - a): mathematically equal
// to tri_orient(prev, a, next), avoiding catastrophic cancellation when one edge
// is ~1e-9 and the other is O(1), while Kahan's FMA determinant also preserves
// exact sign on O(1) antiparallel hairline spikes (~1e-9 chord).
static inline double tri_turn_orient(struct pt prev, struct pt a, struct pt next)
{
    return tri_cross_exact(pt_sub(a, prev), pt_sub(next, a));
}

// Returns true iff ray a -> b lies inside the interior sector at vertex a
// (CW winding in Y-down: convex sector uses AND, reflex sector uses OR).
static bool tri_locally_inside(const struct tri_node *pool, uint32_t a_idx, uint32_t b_idx)
{
    struct pt a = tri_node_pt(pool, a_idx);
    struct pt b = tri_node_pt(pool, b_idx);
    struct pt prev = tri_node_pt(pool, pool[a_idx].prev);
    struct pt next = tri_node_pt(pool, pool[a_idx].next);

    if (tri_turn_orient(prev, a, next) >= 0.0)
        return tri_orient(a, b, prev) >= 0.0 && tri_orient(a, next, b) >= 0.0;
    return tri_orient(a, b, prev) >= 0.0 || tri_orient(a, next, b) >= 0.0;
}


// -----------------------------------------------------------------------------
// helpers: ring node lists
// -----------------------------------------------------------------------------

static uint32_t tri_push_mesh_ring(
        const struct tri_pt *pts, const struct tri_ring *ring, struct mesh *out)
{
    uint32_t base = (uint32_t) out->verts.len;
    arr_reserve(&out->verts, out->verts.len + ring->len);
    for (uint32_t j = 0; j < ring->len; ++j) {
        struct pt wp = pts[ring->off + j].world;
        arr_push(&out->verts, ((struct mesh_vert) {
            .x = wp.x, .y = wp.y, .edge = 0.0f, .color = rgba_nil(),
        }));
    }
    return base;
}

static uint32_t tri_build_ring_nodes(
        tri_node_arr *pool,
        const struct tri_pt *pts, uint32_t off, uint32_t len,
        uint32_t orig_base)
{
    uint32_t first = (uint32_t) pool->len;
    arr_reserve(pool, pool->len + len);
    for (uint32_t i = 0; i < len; ++i) {
        uint32_t idx = tri_push_node(pool, orig_base + i, pts[off + i].norm);
        uint32_t prev = (i == 0) ? (first + len - 1) : (idx - 1);
        uint32_t next = (i + 1 == len) ? first : (idx + 1);
        pool->v[idx].prev = prev;
        pool->v[idx].next = next;
    }
    return first;
}

// Collapses adjacent exact-duplicate nodes (zero-length edges from bridging) in
// one O(n) pass; since pt_eq is transitive, unlinking p never creates a duplicate
// with p->prev, so we only advance head when head itself is removed.
static uint32_t tri_filter_ring_dups(
        struct tri_node *pool, uint32_t head, uint32_t *out_count)
{
    if (head == tri_nil) { *out_count = 0; return tri_nil; }

    uint32_t p = head;
    uint32_t count = 0;

    while (true) {
        uint32_t nxt = pool[p].next;
        if (nxt == p) { *out_count = 0; return tri_nil; }

        if (pt_eq(tri_node_pt(pool, p), tri_node_pt(pool, nxt))) {
            tri_unlink_node(pool, p, false);
            bool was_head = (p == head);
            if (was_head) head = nxt;
            p = nxt;
            if (!was_head && p == head) break;
            continue;
        }
        count++;
        p = nxt;
        if (p == head) break;
    }

    *out_count = count;
    return head;
}


// -----------------------------------------------------------------------------
// helpers: hole bridging (rightmost-first Eberly)
// -----------------------------------------------------------------------------

static double tri_sector_width(const struct tri_node *pool, uint32_t v_idx)
{
    struct pt a = tri_node_pt(pool, v_idx);
    struct pt u = pt_sub(tri_node_pt(pool, pool[v_idx].prev), a);
    struct pt w = pt_sub(tri_node_pt(pool, pool[v_idx].next), a);

    // Interior CW sweep in Y-down from outgoing edge (a -> next) to incoming (a -> prev).
    double cross = pt_cross(w, u);
    if (cross == 0.0) cross = 0.0;
    double ang = atan2(cross, pt_dot(w, u));
    if (ang < 0.0) ang += 2.0 * M_PI;
    return ang;
}

// Among all node copies sharing m_pt whose interior sector contains target1
// (and target2 when != tri_nil), select the narrowest sector so nested pinches
// and already-split bridges preserve strict angular order around m_pt.
static uint32_t tri_find_narrowest_copy(
        const struct tri_node *pool, uint32_t outer_head, struct pt m_pt,
        uint32_t target1, uint32_t target2, uint32_t seed)
{
    uint32_t best = tri_nil;
    double best_w = INFINITY;

    uint32_t p = outer_head;
    do {
        if (pt_eq(tri_node_pt(pool, p), m_pt) &&
            tri_locally_inside(pool, p, target1) &&
            (target2 == tri_nil || tri_locally_inside(pool, p, target2))) {
            double w = tri_sector_width(pool, p);
            if (w < best_w || (w == best_w && p == seed)) {
                best_w = w;
                best = p;
            }
        }
        p = pool[p].next;
    } while (p != outer_head);

    return best;
}

static uint32_t tri_pick_local_copy(
        const struct tri_node *pool, uint32_t outer_head,
        uint32_t m, uint32_t target)
{
    uint32_t best = tri_find_narrowest_copy(
            pool, outer_head, tri_node_pt(pool, m), target, tri_nil, m);
    return (best != tri_nil) ? best : m;
}

static double tri_ray_edge_x(struct pt p, struct pt q, struct pt k)
{
    if (!((p.y <= k.y && q.y >= k.y) || (q.y <= k.y && p.y >= k.y)))
        return INFINITY;
    if (p.y == q.y) {
        if (locus_max(p.x, q.x) >= k.x - tri_shared_eps)
            return locus_max(k.x, locus_min(p.x, q.x));
        return INFINITY;
    }
    if (p.y == k.y) return p.x;
    if (q.y == k.y) return q.x;
    if (fabs(k.y - p.y) <= fabs(k.y - q.y))
        return p.x + (k.y - p.y) * (q.x - p.x) / (q.y - p.y);
    return q.x + (k.y - q.y) * (p.x - q.x) / (p.y - q.y);
}

// Phase 1: cast +X ray from hole vertex K to find closest intersecting edge (P, Q)
// on the combined ring, preserving exact endpoint ties (p.y == k.y / q.y == k.y).
// Falls back to the closest sub-ULP graze in [k.x - tri_shared_eps, k.x) if
// floating-point evaluation of a touching/grazing boundary falls slightly left.
static uint32_t tri_bridge_ray_hit(
        const struct tri_node *pool, uint32_t hole_k, uint32_t outer_head,
        struct pt k, double *out_min_ix)
{
    double min_ix = INFINITY;
    double near_ix = -INFINITY;
    uint32_t m = tri_nil;
    uint32_t near_m = tri_nil;
    uint32_t p_idx = outer_head;

    do {
        uint32_t cur = p_idx;
        uint32_t q_idx = pool[cur].next;
        struct pt p = tri_node_pt(pool, cur);
        struct pt q = tri_node_pt(pool, q_idx);
        p_idx = q_idx;

        double ix = tri_ray_edge_x(p, q, k);
        if (!isfinite(ix)) continue;

        uint32_t cand = (ix == p.x && p.y == k.y) ? cur
            : (ix == q.x && q.y == k.y) ? q_idx
            : (p.x >= q.x ? cur : q_idx);

        if (ix >= k.x && ix <= min_ix) {
            if (ix < min_ix || tri_locally_inside(pool, cand, hole_k)) {
                min_ix = ix;
                m = cand;
            }
        }
        else if (ix >= k.x - tri_shared_eps && ix < k.x && ix >= near_ix) {
            if (ix > near_ix || tri_locally_inside(pool, cand, hole_k)) {
                near_ix = ix;
                near_m = cand;
            }
        }
    } while (p_idx != outer_head);

    if (m == tri_nil && near_m != tri_nil) {
        *out_min_ix = k.x;
        return near_m;
    }
    *out_min_ix = min_ix;
    return m;
}

// Phase 2: Eberly's visibility lemma over triangle(K, I, M_init). Any occluding
// reflex vertex inside the triangle is found by minimizing tan(angle) = |P.y - K.y|
// / (P.x - K.x) (closest dist2 on ties), yielding a mutually visible bridge vertex M.
// See algos/polygons.html (2. Triangulation with Holes (Eberly Bridging + Ear-Clipping + Morton Z)).
static uint32_t tri_bridge_reflex_scan(
        const struct tri_node *pool, uint32_t hole_k, uint32_t m,
        struct pt k, double min_ix)
{
    struct pt m_pt = tri_node_pt(pool, m);
    struct pt i_pt = make_pt(min_ix, k.y);
    struct pt m_init_pt = m_pt;
    double max_tri_x = locus_max(i_pt.x, m_init_pt.x);
    uint32_t stop = m;
    double tan_min = (m_pt.x > k.x) ? fabs(m_pt.y - k.y) / (m_pt.x - k.x) : INFINITY;
    double best_dist2 = pt_dist2(k, m_pt);

    for (uint32_t p_idx = pool[stop].next; p_idx != stop; p_idx = pool[p_idx].next) {
        struct pt p = tri_node_pt(pool, p_idx);
        if (p.x < k.x || p.x > max_tri_x) continue;
        if (!geom_pt_in_tri(k, i_pt, m_init_pt, p) ||
            !tri_locally_inside(pool, p_idx, hole_k))
            continue;

        struct pt prev = tri_node_pt(pool, pool[p_idx].prev);
        struct pt next = tri_node_pt(pool, pool[p_idx].next);
        if (tri_turn_orient(prev, p, next) > 0.0) continue;

        double tan_cur = (p.x > k.x)
            ? fabs(p.y - k.y) / (p.x - k.x)
            : (p.y == k.y ? 0.0 : INFINITY);
        double d2 = pt_dist2(k, p);

        if (tan_cur > tan_min) continue;
        if (tan_cur == tan_min && d2 >= best_dist2) {
            if (!pt_eq(p, m_pt) || tri_locally_inside(pool, m, hole_k))
                continue;
        }

        m = p_idx;
        m_pt = p;
        tan_min = tan_cur;
        best_dist2 = d2;
    }
    return m;
}

static inline bool tri_pt_hits_bridge(
        struct pt k, struct pt m_pt, struct pt d_km, struct pt p)
{
    if (pt_eq(p, k) || pt_eq(p, m_pt)) return false;
    if ((m_pt.x > k.x) ? (p.x <= k.x) : (p.x < k.x)) return false;
    return pt_dot(pt_sub(p, k), d_km) > 0.0 &&
           fabs(tri_orient(k, m_pt, p)) <= tri_orient_tol(k, m_pt, p);
}

static void tri_tighten_try_vert(
        const struct tri_node *pool, uint32_t hole_k,
        struct pt k, struct pt m_pt, uint32_t v_idx, struct pt v,
        uint32_t *best, double *best_d2)
{
    if (pt_eq(v, k) || pt_eq(v, m_pt)) return;
    double d2 = pt_dist2(k, v);
    if (d2 >= *best_d2) return;
    if (!tri_locally_inside(pool, v_idx, hole_k)) return;
    *best_d2 = d2;
    *best = v_idx;
}

static uint32_t tri_tighten_vis_step(
        const struct tri_node *pool, uint32_t hole_k, uint32_t outer_head,
        struct pt k, struct pt m_pt)
{
    uint32_t better = tri_nil;
    double better_d2 = pt_dist2(k, m_pt);
    bool strict_right = m_pt.x > k.x;
    struct pt d_km = pt_sub(m_pt, k);

    uint32_t e = outer_head;
    do {
        uint32_t e_next = pool[e].next;
        struct pt a = tri_node_pt(pool, e);
        struct pt b = tri_node_pt(pool, e_next);

        // Enforce Eberly's half-plane invariant (strictly x > k.x whenever
        // the bridge leaves x = k.x): hole K and unmerged holes share x <= k.x.
        // Ignore strict-cross sign flips when either endpoint already hits (k, m_pt).
        bool hits_a = tri_pt_hits_bridge(k, m_pt, d_km, a);
        bool hits_b = tri_pt_hits_bridge(k, m_pt, d_km, b);
        bool crosses = !hits_a && !hits_b &&
            geom_segs_strict_cross(k, m_pt, a, b);
        bool a_ok = strict_right ? (a.x > k.x) : (a.x >= k.x);
        bool b_ok = strict_right ? (b.x > k.x) : (b.x >= k.x);

        if (hits_a || (crosses && a_ok))
            tri_tighten_try_vert(pool, hole_k, k, m_pt, e, a, &better, &better_d2);
        if (crosses && b_ok)
            tri_tighten_try_vert(pool, hole_k, k, m_pt, e_next, b, &better, &better_d2);

        e = e_next;
    } while (e != outer_head);

    return better;
}

// Phase 3: tightens visibility along (K, M) against any crossing outer edge or
// near-collinear vertex lying on the candidate bridge so quantized walls do not
// produce overlapping collinear bridge edges.
// See algos/polygons.html (2. Triangulation with Holes (Eberly Bridging + Ear-Clipping + Morton Z)).
static uint32_t tri_bridge_tighten_vis(
        const struct tri_node *pool, uint32_t hole_k, uint32_t outer_head,
        uint32_t m, struct pt k)
{
    uint32_t max_nodes = 0;
    uint32_t p_idx = outer_head;
    do { max_nodes++; p_idx = pool[p_idx].next; } while (p_idx != outer_head);

    struct pt m_pt = tri_node_pt(pool, m);
    for (uint32_t iter = 0; iter < max_nodes; ++iter) {
        uint32_t better = tri_tighten_vis_step(pool, hole_k, outer_head, k, m_pt);
        if (better == tri_nil) break;
        m = better;
        m_pt = tri_node_pt(pool, m);
    }
    return m;
}

// Finds a mutually visible bridge vertex M on the combined outer ring for a
// hole's rightmost vertex K. Sorting holes by descending max_x ensures every
// unmerged hole lies strictly left of K, so the +X ray from K only meets outer
// or already-bridged edges.
// See algos/polygons.html (2. Triangulation with Holes (Eberly Bridging + Ear-Clipping + Morton Z)).
static uint32_t tri_find_hole_bridge(
        const struct tri_node *pool, uint32_t hole_k, uint32_t outer_head)
{
    struct pt k = tri_node_pt(pool, hole_k);
    double min_ix = INFINITY;
    uint32_t m = tri_bridge_ray_hit(pool, hole_k, outer_head, k, &min_ix);
    if (m == tri_nil) return tri_nil;

    struct pt m_pt = tri_node_pt(pool, m);
    if (pt_eq(k, m_pt))
        return tri_pick_local_copy(pool, outer_head, m, pool[hole_k].next);
    if (m_pt.y == k.y && m_pt.x == min_ix)
        return tri_pick_local_copy(pool, outer_head, m, hole_k);

    m = tri_bridge_reflex_scan(pool, hole_k, m, k, min_ix);
    m = tri_bridge_tighten_vis(pool, hole_k, outer_head, m, k);
    return tri_pick_local_copy(pool, outer_head, m, hole_k);
}

// Splices hole K into combined ring at M: if M == K (touching vertex), rewires
// pointers directly without zero-length edges; otherwise duplicates M and K to
// insert a zero-width bidirectional bridge preserving CW outer + CCW hole order.
static void tri_splice_bridge(
        tri_node_arr *pool, uint32_t m_idx, uint32_t k_idx)
{
    struct pt mp = tri_node_pt(pool->v, m_idx);
    struct pt kp = tri_node_pt(pool->v, k_idx);
    if (pt_eq(mp, kp)) {
        struct tri_node *v = pool->v;
        uint32_t m_next = v[m_idx].next;
        uint32_t k_next = v[k_idx].next;
        v[m_idx].next = k_next;
        v[k_next].prev = m_idx;
        v[k_idx].next = m_next;
        v[m_next].prev = k_idx;
        return;
    }

    uint32_t m2 = tri_push_node(pool, pool->v[m_idx].orig_idx, mp);
    uint32_t k2 = tri_push_node(pool, pool->v[k_idx].orig_idx, kp);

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

static int tri_cmp_hole_desc_x(const void *pa, const void *pb, void *ctx)
{
    const struct tri_ring *rings = ctx;
    uint32_t a = *(const uint32_t *) pa;
    uint32_t b = *(const uint32_t *) pb;
    if (rings[a].max_x.pt.x != rings[b].max_x.pt.x)
        return (rings[a].max_x.pt.x > rings[b].max_x.pt.x) ? -1 : 1;
    if (rings[a].max_x.pt.y != rings[b].max_x.pt.y)
        return (rings[a].max_x.pt.y < rings[b].max_x.pt.y) ? -1 : 1;
    return (a > b) - (a < b);
}

// Prefer an existing shared vertex so touching holes splice with zero bridge edge
// (requiring both incident hole edges to enter the outer interior sector at o_cur).
// Gated by pinned flags from tri_mark_shared_verts() so non-touching holes skip
// in O(1) and touching holes only scan outer_head for their pinned vertices.
static uint32_t tri_find_shared_hole_vertex(
        const struct tri_node *pool, const struct tri_pt *pts,
        const struct tri_ring *hr, uint32_t hole_head, uint32_t outer_head,
        uint32_t *out_hole_k)
{
    if (!hr->has_pinned) return tri_nil;

    for (uint32_t j = 0; j < hr->len; ++j) {
        if (!pts[hr->off + j].pinned) continue;
        uint32_t h_cur = hole_head + j;
        uint32_t best_o = tri_find_narrowest_copy(
                pool, outer_head, tri_node_pt(pool, h_cur),
                pool[h_cur].next, pool[h_cur].prev, tri_nil);
        if (best_o != tri_nil) {
            *out_hole_k = h_cur;
            return best_o;
        }
    }
    return tri_nil;
}

// If hole vertex K lies strictly on the interior of outer edge (P -> Q)
// within floating-point touch tolerance and the hole lies on (P -> Q)'s
// interior side, splice K directly into (P -> Q) without a 180-deg bridge.
static uint32_t tri_find_hole_edge_touch(
        const struct tri_node *pool, uint32_t outer_head, uint32_t hole_k)
{
    struct pt k = tri_node_pt(pool, hole_k);
    struct pt k_next = tri_node_pt(pool, pool[hole_k].next);
    struct pt k_prev = tri_node_pt(pool, pool[hole_k].prev);
    uint32_t best_p = tri_nil;
    double best_perp = INFINITY;

    uint32_t p_idx = outer_head;
    do {
        uint32_t cur = p_idx;
        uint32_t q_idx = pool[cur].next;
        struct pt p = tri_node_pt(pool, cur);
        struct pt q = tri_node_pt(pool, q_idx);
        p_idx = q_idx;

        if (pt_eq(p, k) || pt_eq(q, k)) continue;
        struct bbox edge_bb = make_bbox(
                locus_min(p.x, q.x) - tri_shared_eps,
                locus_min(p.y, q.y) - tri_shared_eps,
                locus_max(p.x, q.x) + tri_shared_eps,
                locus_max(p.y, q.y) + tri_shared_eps);
        if (!bbox_contains(edge_bb, k)) continue;

        struct pt d_pq = pt_sub(q, p);
        double len = pt_len(d_pq);
        if (!(len > 0.0) ||
            pt_dot(pt_sub(k, p), d_pq) <= 0.0 ||
            pt_dot(pt_sub(q, k), d_pq) <= 0.0)
            continue;

        double perp = fabs(tri_orient(p, q, k)) / len;
        if (perp > tri_edge_touch_eps || perp >= best_perp) continue;

        double on = tri_orient(p, q, k_next);
        double op = tri_orient(p, q, k_prev);
        if (on < -tri_orient_tol(p, q, k_next) ||
            op < -tri_orient_tol(p, q, k_prev) ||
            (on <= 0.0 && op <= 0.0))
            continue;

        best_perp = perp;
        best_p = cur;
    } while (p_idx != outer_head);

    return best_p;
}

static void tri_splice_edge_at_hole(
        tri_node_arr *pool, uint32_t p_idx, uint32_t k_idx)
{
    struct pt kp = tri_node_pt(pool->v, k_idx);
    uint32_t k2 = tri_push_node(pool, pool->v[k_idx].orig_idx, kp);
    struct tri_node *v = pool->v;
    uint32_t q_idx = v[p_idx].next;
    uint32_t k_prev = v[k_idx].prev;

    v[p_idx].next = k_idx;
    v[k_idx].prev = p_idx;

    v[k_prev].next = k2;
    v[k2].prev = k_prev;

    v[k2].next = q_idx;
    v[q_idx].prev = k2;
}

static void tri_bridge_component_holes(
        const struct tri_pt *pts, struct tri_ring *rings,
        tri_u32_arr *comp_holes, uint32_t outer_head,
        tri_node_arr *pool, struct mesh *out)
{
    arr_sort_r(comp_holes, tri_cmp_hole_desc_x, rings);

    for (size_t h = 0; h < comp_holes->len; ++h) {
        const struct tri_ring *hr = &rings[comp_holes->v[h]];
        uint32_t hole_orig_base = tri_push_mesh_ring(pts, hr, out);
        uint32_t hole_head = tri_build_ring_nodes(
                pool, pts, hr->off, hr->len, hole_orig_base);
        uint32_t hole_k = hole_head + hr->max_x.idx;
        uint32_t m_idx = tri_find_shared_hole_vertex(
                pool->v, pts, hr, hole_head, outer_head, &hole_k);

        if (m_idx == tri_nil) {
            uint32_t edge_p = tri_find_hole_edge_touch(pool->v, outer_head, hole_k);
            if (edge_p != tri_nil) {
                tri_splice_edge_at_hole(pool, edge_p, hole_k);
                continue;
            }
            m_idx = tri_find_hole_bridge(pool->v, hole_k, outer_head);
        }
        if (m_idx == tri_nil) continue;

        tri_splice_bridge(pool, m_idx, hole_k);
    }
}
