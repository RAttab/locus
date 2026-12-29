/* poly_tri_ear.c
   Rémi Attab (remi.attab@gmail.com), 05 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Morton Z-order spatial indexing and iterative 3-pass earcut triangulation
// on normalized [-1, +1]^2 CW rings.
//
// References:
// - Morton (1966), "A Computer Oriented Geodetic Data Base and a New Technique
//   in File Sequencing", IBM (Z-order spatial curve).
// - Meisters (1975), "Polygons Have Ears", Am. Math. Monthly 82(6).
// - Held (2001), "FIST: Fast Industrial-Strength Triangulation of Polygons",
//   Algorithmica 30(4); Agafonkin, Mapbox earcut (3-pass ear-clipping recovery).
//
// See algos/polygons.html (2. Triangulation with Holes (Eberly Bridging + Ear-Clipping + Morton Z)).


// -----------------------------------------------------------------------------
// helpers: Morton Z-order
// -----------------------------------------------------------------------------

constexpr size_t tri_morton_threshold = 64;

struct tri_job
{
    uint32_t head;
    uint32_t count;
};
typedef arr(struct tri_job) tri_job_arr;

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

static uint32_t tri_merge_z_runs(
        struct tri_node *pool, uint32_t p, size_t in_size,
        uint32_t *list, uint32_t *tail)
{
    uint32_t q = p;
    size_t p_size = 0;
    for (size_t i = 0; i < in_size; ++i) {
        p_size++;
        q = pool[q].next_z;
        if (q == tri_nil) break;
    }

    size_t q_size = in_size;
    while (p_size > 0 || (q_size > 0 && q != tri_nil)) {
        bool take_p = p_size != 0 &&
            (q_size == 0 || q == tri_nil || pool[p].z <= pool[q].z);
        uint32_t e = take_p ? p : q;
        if (take_p) { p = pool[p].next_z; p_size--; }
        else { q = pool[q].next_z; q_size--; }

        if (*tail != tri_nil) pool[*tail].next_z = e;
        else *list = e;
        pool[e].prev_z = *tail;
        *tail = e;
    }
    return q;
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

    for (size_t in_size = 1; ; in_size *= 2) {
        uint32_t p = list;
        list = tri_nil;
        uint32_t tail = tri_nil;
        size_t num_merges = 0;

        while (p != tri_nil) {
            num_merges++;
            p = tri_merge_z_runs(pool, p, in_size, &list, &tail);
        }

        if (tail != tri_nil) pool[tail].next_z = tri_nil;
        if (num_merges <= 1) break;
    }

    return list;
}


// -----------------------------------------------------------------------------
// helpers: ear predicates
// -----------------------------------------------------------------------------

static bool tri_ray_in_open_wedge(
        struct pt v, struct pt r_cw, struct pt r_ccw, struct pt q, bool strict)
{
    if (pt_eq(q, r_cw) || pt_eq(q, r_ccw)) return false;
    double tol_cw = strict ? 0.0 : tri_orient_eps(v, r_cw, q);
    double tol_ccw = strict ? 0.0 : tri_orient_eps(v, q, r_ccw);
    return tri_orient(v, r_cw, q) > tol_cw && tri_orient(v, q, r_ccw) > tol_ccw;
}

static bool tri_ray_along_dir(
        struct pt v, struct pt r, struct pt q, bool strict)
{
    double tol = strict ? 0.0 : tri_orient_eps(v, r, q);
    if (fabs(tri_orient(v, r, q)) > tol) return false;
    return pt_dot(pt_sub(r, v), pt_sub(q, v)) > 0.0;
}

// Pinch-vertex ear invasion test: when another loop vertex shares a corner
// of ear (a, b, c), a plain point-in-triangle check would report "on boundary"
// and block valid ears near bridges. Instead, reject if either adjacent edge
// enters the open interior wedge (r_cw, v, r_ccw), or if the pair hugs both
// ear edges in either winding (CW overlap or CCW reverse-wound empty corridor).
static bool tri_pinch_invades_corner(
        const struct tri_node *pool, uint32_t p_idx,
        struct pt v, struct pt r_cw, struct pt r_ccw, bool strict)
{
    struct pt prev = tri_node_pt(pool, pool[p_idx].prev);
    struct pt next = tri_node_pt(pool, pool[p_idx].next);
    if (tri_ray_in_open_wedge(v, r_cw, r_ccw, prev, strict) ||
        tri_ray_in_open_wedge(v, r_cw, r_ccw, next, strict))
        return true;

    return (tri_ray_along_dir(v, r_ccw, prev, strict) &&
            tri_ray_along_dir(v, r_cw, next, strict)) ||
           (tri_ray_along_dir(v, r_cw, prev, strict) &&
            tri_ray_along_dir(v, r_ccw, next, strict));
}

// Checks whether any remaining reflex, strictly-interior, or crossing-edge
// vertex invades candidate ear triangle (a, b, c).
static bool tri_invades_ear(
        const struct tri_node *pool, uint32_t p_idx,
        struct pt a, struct pt b, struct pt c, bool strict)
{
    struct pt p = tri_node_pt(pool, p_idx);
    if (pt_eq(p, a)) return tri_pinch_invades_corner(pool, p_idx, a, b, c, strict);
    if (pt_eq(p, b)) return tri_pinch_invades_corner(pool, p_idx, b, c, a, strict);
    if (pt_eq(p, c)) return tri_pinch_invades_corner(pool, p_idx, c, a, b, strict);

    double o_ab = tri_orient(a, b, p);
    double o_bc = tri_orient(b, c, p);
    double o_ca = tri_orient(c, a, p);

    // Any vertex strictly inside (a, b, c) invalidates the ear even if locally
    // convex (e.g. a narrow sliver turning back inside a triangle corner).
    if (o_ab > 0.0 && o_bc > 0.0 && o_ca > 0.0) return true;

    struct pt prev = tri_node_pt(pool, pool[p_idx].prev);
    struct pt next = tri_node_pt(pool, pool[p_idx].next);
    if (!pt_eq(prev, a) && !pt_eq(prev, c) && geom_segs_strict_cross(a, c, prev, p))
        return true;
    if (!pt_eq(next, a) && !pt_eq(next, c) && geom_segs_strict_cross(a, c, p, next))
        return true;

    if (tri_turn_orient(prev, p, next) > 0.0) return false;
    if (strict) return o_ab >= 0.0 && o_bc >= 0.0 && o_ca >= 0.0;

    // Negative reflex tolerance -max(tri_orient_eps, 1e-13 * L1) catches reflex
    // vertices grazing an ear edge up to floating-point rounding.
    return o_ab >= -tri_orient_tol(a, b, p) &&
           o_bc >= -tri_orient_tol(b, c, p) &&
           o_ca >= -tri_orient_tol(c, a, p);
}

struct tri_ear_box
{
    uint32_t a_idx;
    uint32_t c_idx;
    struct pt a, b, c;
    struct bbox bb;
    bool strict;
};

static inline bool tri_node_invades_ear_box(
        const struct tri_node *pool, uint32_t p, const struct tri_ear_box *eb)
{
    return p != eb->a_idx && p != eb->c_idx &&
           bbox_contains(eb->bb, tri_node_pt(pool, p)) &&
           tri_invades_ear(pool, p, eb->a, eb->b, eb->c, eb->strict);
}

// Ear validity test: b must be strictly convex (orient(a, b, c) > 0) and contain
// zero invading vertices. For n > 64, scans outward in both directions along the
// Morton Z-list bounded by the triangle AABB's [min_z, max_z] interval.
// See algos/polygons.html (Morton Z-Order Bounding-Box Guarantee).
static bool tri_is_ear(
        const struct tri_node *pool, uint32_t ear, bool z_indexed, bool strict)
{
    uint32_t a_idx = pool[ear].prev;
    uint32_t c_idx = pool[ear].next;
    struct pt a = tri_node_pt(pool, a_idx);
    struct pt b = tri_node_pt(pool, ear);
    struct pt c = tri_node_pt(pool, c_idx);

    if (tri_turn_orient(a, b, c) <= 0.0) return false;

    struct tri_ear_box eb = {
        .a_idx = a_idx, .c_idx = c_idx,
        .a = a, .b = b, .c = c,
        .bb = bbox_expand(bbox_expand(bbox_from_pt(a), b), c),
        .strict = strict,
    };
    if (!z_indexed) {
        for (uint32_t p = pool[c_idx].next; p != a_idx; p = pool[p].next) {
            if (tri_node_invades_ear_box(pool, p, &eb)) return false;
        }
        return true;
    }

    uint32_t min_z = tri_z_order(eb.bb.x0, eb.bb.y0);
    uint32_t max_z = tri_z_order(eb.bb.x1, eb.bb.y1);
    uint32_t p = pool[ear].next_z;
    uint32_t n = pool[ear].prev_z;

    while (p != tri_nil && pool[p].z <= max_z &&
           n != tri_nil && pool[n].z >= min_z) {
        if (tri_node_invades_ear_box(pool, p, &eb)) return false;
        p = pool[p].next_z;
        if (tri_node_invades_ear_box(pool, n, &eb)) return false;
        n = pool[n].prev_z;
    }
    while (p != tri_nil && pool[p].z <= max_z) {
        if (tri_node_invades_ear_box(pool, p, &eb)) return false;
        p = pool[p].next_z;
    }
    while (n != tri_nil && pool[n].z >= min_z) {
        if (tri_node_invades_ear_box(pool, n, &eb)) return false;
        n = pool[n].prev_z;
    }
    return true;
}


// -----------------------------------------------------------------------------
// helpers: earcut & 3-pass recovery
// -----------------------------------------------------------------------------

static void tri_emit_cw(
        struct mesh *out, const struct tri_node *pool,
        uint32_t a, uint32_t b, uint32_t c)
{
    double o = tri_turn_orient(
            tri_node_pt(pool, a), tri_node_pt(pool, b), tri_node_pt(pool, c));
    if (o == 0.0) return;
    if (o < 0.0) { uint32_t t = b; b = c; c = t; }
    arr_push(&out->elems, pool[a].orig_idx);
    arr_push(&out->elems, pool[b].orig_idx);
    arr_push(&out->elems, pool[c].orig_idx);
}

// Pass 1 recovery: clips a 4-vertex local crossing (a->b x c->d) by emitting
// triangle (a, b, c) and unlinking b so Pass 0 can resume.
static bool tri_cure_local_intersections(
        struct tri_node *pool, uint32_t *head, uint32_t *count,
        bool z_indexed, struct mesh *out)
{
    if (*count < 4) return false;

    uint32_t p = *head;
    for (uint32_t i = 0; i < *count; ++i) {
        uint32_t a = pool[p].prev;
        uint32_t b = p;
        uint32_t c = pool[p].next;
        uint32_t d = pool[c].next;

        if (a != d && geom_segs_strict_cross(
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
        const struct tri_node *pool, uint32_t head, struct pt p)
{
    bool inside = false;
    uint32_t cur = head;
    do {
        uint32_t nxt = pool[cur].next;
        double x_int = 0.0;
        if (geom_ray_cross_x(
                    tri_node_pt(pool, cur), tri_node_pt(pool, nxt), p.y, &x_int) &&
            p.x < x_int)
            inside = !inside;
        cur = nxt;
    } while (cur != head);
    return inside;
}

static bool tri_diagonal_valid(
        const struct tri_node *pool, uint32_t head,
        uint32_t p_idx, uint32_t q_idx, bool strict)
{
    struct pt p = tri_node_pt(pool, p_idx);
    struct pt q = tri_node_pt(pool, q_idx);
    if (pt_eq(p, q)) return false;

    if (!tri_locally_inside(pool, p_idx, q_idx) ||
        !tri_locally_inside(pool, q_idx, p_idx))
        return false;

    if (tri_ray_along_dir(p, tri_node_pt(pool, pool[p_idx].prev), q, strict) ||
        tri_ray_along_dir(p, tri_node_pt(pool, pool[p_idx].next), q, strict) ||
        tri_ray_along_dir(q, tri_node_pt(pool, pool[q_idx].prev), p, strict) ||
        tri_ray_along_dir(q, tri_node_pt(pool, pool[q_idx].next), p, strict))
        return false;

    if (!tri_node_ring_contains(pool, head, pt_mid(p, q))) return false;

    uint32_t e = head;
    do {
        uint32_t e_next = pool[e].next;
        if (!((e == p_idx && e_next == q_idx) || (e == q_idx && e_next == p_idx))) {
            struct pt a = tri_node_pt(pool, e);
            struct pt b = tri_node_pt(pool, e_next);
            bool touches_pq = pt_eq(a, p) || pt_eq(a, q) || pt_eq(b, p) || pt_eq(b, q);
            if (touches_pq) {
                if ((pt_eq(a, p) && pt_eq(b, q)) ||
                    (pt_eq(a, q) && pt_eq(b, p)) ||
                    (pt_eq(a, p) && tri_ray_along_dir(p, q, b, strict)) ||
                    (pt_eq(b, p) && tri_ray_along_dir(p, q, a, strict)) ||
                    (pt_eq(a, q) && tri_ray_along_dir(q, p, b, strict)) ||
                    (pt_eq(b, q) && tri_ray_along_dir(q, p, a, strict)) ||
                    geom_segs_strict_cross(p, q, a, b))
                    return false;
            }
            else if (geom_segs_intersect(p, q, a, b))
                return false;
        }
        e = e_next;
    } while (e != head);

    return true;
}

static double tri_subloop_signed_area(
        const struct tri_node *pool, uint32_t start, uint32_t stop)
{
    struct pt o = tri_node_pt(pool, start);
    double sum = 0.0;
    uint32_t cur = pool[start].next;
    while (cur != stop) {
        uint32_t nxt = pool[cur].next;
        sum += pt_cross(
                pt_sub(tri_node_pt(pool, cur), o),
                pt_sub(tri_node_pt(pool, nxt), o));
        if (nxt == stop) break;
        cur = nxt;
    }
    return 0.5 * sum;
}

static bool tri_split_diagonal_pass(
        tri_node_arr *pool,
        uint32_t head, uint32_t count,
        bool strict,
        tri_job_arr *stack)
{
    uint32_t p = head;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t q = pool->v[pool->v[p].next].next;
        for (uint32_t step = 2; step + 2 <= count; ++step) {
            if (tri_diagonal_valid(pool->v, head, p, q, strict) &&
                tri_subloop_signed_area(pool->v, p, q) > 0.0 &&
                tri_subloop_signed_area(pool->v, q, p) > 0.0) {
                uint32_t p2 = tri_push_node(
                        pool, pool->v[p].orig_idx, tri_node_pt(pool->v, p));
                uint32_t q2 = tri_push_node(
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

                arr_push(stack, (struct tri_job) { .head = p2, .count = step + 1 });
                arr_push(stack, (struct tri_job) { .head = p, .count = count - step + 1 });
                return true;
            }
            q = pool->v[q].next;
        }
        p = pool->v[p].next;
    }
    return false;
}

// Pass 2 recovery: splits a stalled ring along an unobstructed interior diagonal
// (locally inside both endpoints, midpoint inside ring, zero crossings, and
// strictly positive CW area on both sub-loops) onto the explicit work stack.
static bool tri_split_diagonal(
        tri_node_arr *pool,
        uint32_t head, uint32_t count,
        tri_job_arr *stack)
{
    if (count < 4) return false;
    return tri_split_diagonal_pass(pool, head, count, false, stack) ||
           tri_split_diagonal_pass(pool, head, count, true, stack);
}

static void tri_clip_ear_node(
        struct tri_node *pool, uint32_t ear, uint32_t *n, size_t *steps,
        bool z_indexed, struct mesh *out)
{
    tri_emit_cw(out, pool, pool[ear].prev, ear, pool[ear].next);
    tri_unlink_node(pool, ear, z_indexed);
    (*n)--;
    (*steps)++;
}

static bool tri_clip_strict_ear(
        struct tri_node *pool, uint32_t *ear, uint32_t *n, size_t *steps,
        bool z_indexed, struct mesh *out)
{
    uint32_t cur = *ear;
    for (uint32_t i = 0; i < *n; ++i) {
        uint32_t next = pool[cur].next;
        if (tri_is_ear(pool, cur, z_indexed, true)) {
            tri_clip_ear_node(pool, cur, n, steps, z_indexed, out);
            *ear = pool[next].next;
            return true;
        }
        cur = next;
    }
    return false;
}

static bool tri_collapse_pinch_pair(
        struct tri_node *pool, uint32_t *ear, uint32_t *n, size_t *steps,
        bool z_indexed)
{
    uint32_t e = *ear;
    uint32_t prev = pool[e].prev;
    uint32_t next = pool[e].next;
    uint32_t next2 = pool[next].next;
    uint32_t prev2 = pool[prev].prev;
    struct pt pe = tri_node_pt(pool, e);

    uint32_t u0 = tri_nil, u1 = tri_nil, next_ear = e;
    if (pt_eq(tri_node_pt(pool, prev), tri_node_pt(pool, next))) {
        u0 = e; u1 = next; next_ear = next2;
    }
    else if (pt_eq(pe, tri_node_pt(pool, next2))) {
        u0 = next; u1 = next2;
    }
    else if (pt_eq(pe, tri_node_pt(pool, prev2))) {
        u0 = prev; u1 = prev2;
    }
    else return false;

    tri_unlink_node(pool, u0, z_indexed);
    tri_unlink_node(pool, u1, z_indexed);
    *n -= 2;
    (*steps)++;
    *ear = next_ear;
    return true;
}

// Final safety net for a stalled ring: drops the vertex with minimum
// |tri_turn_orient(prev, v, next)| (preferring exact zero-turn 180-deg spikes,
// then exact smooth collinear vertices, else minimum area perturbation) so n
// strictly decreases without discarding a high-area reflex corner.
static void tri_drop_min_turn_vert(
        struct tri_node *pool, uint32_t *ear, uint32_t *n, bool z_indexed)
{
    uint32_t best = *ear;
    double best_abs = INFINITY;

    uint32_t cur = *ear;
    for (uint32_t i = 0; i < *n; ++i) {
        struct pt a = tri_node_pt(pool, pool[cur].prev);
        struct pt b = tri_node_pt(pool, cur);
        struct pt c = tri_node_pt(pool, pool[cur].next);
        double abs_o = fabs(tri_turn_orient(a, b, c));
        if (abs_o == 0.0) {
            if (pt_dot(pt_sub(a, b), pt_sub(c, b)) > 0.0) {
                best = cur;
                break;
            }
            if (best_abs > 0.0) {
                best_abs = 0.0;
                best = cur;
            }
        }
        else if (abs_o < best_abs) {
            best_abs = abs_o;
            best = cur;
        }
        cur = pool[cur].next;
    }

    uint32_t prev = pool[best].prev;
    uint32_t nxt = pool[best].next;
    tri_unlink_node(pool, best, z_indexed);
    (*n)--;
    if (*n > 1 && pt_eq(tri_node_pt(pool, prev), tri_node_pt(pool, nxt))) {
        uint32_t nxt2 = pool[nxt].next;
        tri_unlink_node(pool, nxt, z_indexed);
        (*n)--;
        nxt = nxt2;
    }
    *ear = nxt;
}

static void tri_earcut_loop(
        tri_node_arr *pool, uint32_t ear, uint32_t n,
        tri_job_arr *stack, size_t *steps, size_t max_steps, struct mesh *out)
{
    bool z_indexed = (n > tri_morton_threshold);
    if (z_indexed) (void) tri_sort_z(pool->v, ear);

    uint32_t stop = ear;
    while (n > 3 && *steps < max_steps) {
        if (tri_collapse_pinch_pair(pool->v, &ear, &n, steps, z_indexed)) {
            stop = ear;
            continue;
        }

        uint32_t next = pool->v[ear].next;
        if (tri_is_ear(pool->v, ear, z_indexed, false)) {
            tri_clip_ear_node(pool->v, ear, &n, steps, z_indexed, out);
            ear = pool->v[next].next;
            stop = ear;
            continue;
        }

        ear = next;
        if (ear != stop) continue;

        // Full lap with zero padded ears: escalate through exact zero-tolerance
        // ear pass (valid hairline slivers) before local crossing cure, diagonal
        // split, and final vertex-drop totality fallback.
        (*steps)++;
        if (tri_clip_strict_ear(pool->v, &ear, &n, steps, z_indexed, out) ||
            tri_cure_local_intersections(pool->v, &ear, &n, z_indexed, out)) {
            stop = ear;
            continue;
        }
        if (tri_split_diagonal(pool, ear, n, stack)) return;

        // Final safety net: drop minimum-turn vertex (zero-area collinear/spike
        // vertices first) so n strictly decreases with minimal area distortion.
        tri_drop_min_turn_vert(pool->v, &ear, &n, z_indexed);
        stop = ear;
    }

    if (n == 3 && *steps < max_steps) {
        uint32_t v1 = pool->v[ear].next;
        tri_emit_cw(out, pool->v, ear, v1, pool->v[v1].next);
        (*steps)++;
    }
}

// Iterative earcut with padded + exact recovery:
//   Pass 0: clip padded ears (folding zero-length/spike pinch pairs as exposed).
//   Pass 1: cure adjacent 4-vertex self-crossings, else try a strict zero-tol ear
//           (resolving valid sub-tol hairline slivers) when Pass 0 stalls.
//   Pass 2: split along a valid interior diagonal onto the explicit work stack.
//   Safety net: drop one stuck vertex so n strictly decreases (AFL++ totality).
// See algos/polygons.html (Earcut 3-Pass Recovery (Live Editing & AFL++ Totality)).
static void tri_earcut_component(
        tri_node_arr *pool,
        uint32_t head, uint32_t count,
        struct mesh *out)
{
    if (head == tri_nil || count < 3) return;

    locus_cleanup(arr_cleanup) tri_job_arr stack = {0};
    arr_push(&stack, (struct tri_job) { .head = head, .count = count });

    size_t max_steps = 4 * pool->len + 1024;
    size_t steps = 0;

    while (stack.len > 0 && steps < max_steps) {
        struct tri_job job = arr_pop(&stack);
        if (job.count < 3) continue;
        if (job.count == 3) {
            uint32_t v1 = pool->v[job.head].next;
            tri_emit_cw(out, pool->v, job.head, v1, pool->v[v1].next);
            steps++;
            continue;
        }
        tri_earcut_loop(pool, job.head, job.count, &stack, &steps, max_steps, out);
    }
}
