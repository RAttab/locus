/* poly_sweep.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Polyline-disk Minkowski sum and fBm normal-displaced boundary roughening.
//
// References:
//   - Mark de Berg, Otfried Cheong, Marc van Kreveld & Mark Overmars,
//     "Computational Geometry: Algorithms and Applications" (3rd ed., Ch. 13):
//     Minkowski sum distributivity S (+) D_r = U_i (e_i (+) D_r).
//   - Ken Perlin (1985) & Ebert/Musgrave/Peachey/Perlin/Worley (2003):
//     2-octave value-noise fractional Brownian motion (geom_noise_fbm2).
//   - See algos/polygons.html#sweep-roughen for derivations and diagrams.
//
// Key invariants:
//   - Each segment Minkowski sum e_i (+) D_r is a convex CW capsule (stadium)
//     in Y-down coordinates (+X right, +Y down, +angle = CW).
//   - Merging k capsules in a balanced binary tree of poly_bool_union() runs
//     ceil(log2 k) rounds in O(k log^2 k) instead of O(k^2 log k) sequential
//     accumulation, and automatically produces CW outer + CCW hole rings when
//     a stroke loops around an interior pillar or crosses itself.
//   - poly_roughen() enforces canonical ring winding before computing averaged
//     pt_perp_left() normals so both outer rings and CCW holes perturb cleanly,
//     drops any inverted ring whose signed area flipped sign, and finishes with
//     poly_clean() to resolve noisy self-intersections.


// -----------------------------------------------------------------------------
// disk sweep (Minkowski sum of polyline + disk)
// -----------------------------------------------------------------------------

constexpr size_t poly_roughen_max_ring_pts = 16384;
constexpr size_t poly_roughen_max_edge_sub = 4096;

typedef arr(struct poly) poly_sweep_arr;

static void poly_sweep_arr_free(poly_sweep_arr *ps)
{
    if (!ps) return;
    for (size_t i = 0; i < ps->len; ++i)
        poly_free(&ps->v[i]);
    arr_free(ps);
}

static bool poly_sweep_add_circle(
        struct pt c, double radius, size_t n, struct poly *out)
{
    (void) poly_begin_ring(out, poly_ring_outer);
    for (size_t i = 0; i < n; ++i) {
        double a = ((double) i * (2.0 * M_PI)) / (double) n;
        struct pt p = pt_polar(c, radius, a);
        if (!pt_finite(p)) { poly_clear(out); return false; }
        poly_push(out, p);
    }
    if (fabs(poly_ring_signed_area(out, 0)) <= 0.0) {
        poly_clear(out);
        return false;
    }
    return true;
}

// Emits the convex capsule (segment AB (+) disk of radius r) as a CW Y-down
// polygon: half_n+1 points along the semicircle around B from theta-pi/2 to
// theta+pi/2, followed by half_n+1 points around A from theta+pi/2 to theta+3pi/2.
static bool poly_sweep_add_capsule(
        struct pt a, struct pt b, double radius, size_t half_n, struct poly *out)
{
    struct pt d = pt_sub(b, a);
    if (!pt_finite(d)) return false;
    double theta = atan2(d.y, d.x);

    (void) poly_begin_ring(out, poly_ring_outer);
    for (size_t k = 0; k <= half_n; ++k) {
        double ang = (theta - 0.5 * M_PI) + (M_PI * (double) k) / (double) half_n;
        struct pt p = pt_polar(b, radius, ang);
        if (!pt_finite(p)) { poly_clear(out); return false; }
        poly_push(out, p);
    }
    for (size_t k = 0; k <= half_n; ++k) {
        double ang = (theta + 0.5 * M_PI) + (M_PI * (double) k) / (double) half_n;
        struct pt p = pt_polar(a, radius, ang);
        if (!pt_finite(p)) { poly_clear(out); return false; }
        poly_push(out, p);
    }
    if (fabs(poly_ring_signed_area(out, 0)) <= 0.0) {
        poly_clear(out);
        return false;
    }
    return true;
}

// In-place balanced binary-tree reduction via poly_bool_union(). Each round
// halves the polygon count by uniting adjacent pairs (2j, 2j+1) and moving any
// odd trailing polygon forward without copying its vertex buffers.
static bool poly_sweep_reduce_union(poly_sweep_arr *polys, struct poly *out)
{
    size_t count = polys->len;
    while (count > 1) {
        size_t next_count = 0;
        for (size_t i = 0; i + 1 < count; i += 2) {
            if (!poly_bool(&polys->v[i], &polys->v[i + 1], poly_bool_union, &polys->v[next_count]))
                return false;
            next_count++;
        }
        if (count & 1) {
            size_t tail = count - 1;
            if (next_count != tail) {
                poly_free(&polys->v[next_count]);
                polys->v[next_count] = polys->v[tail];
                polys->v[tail] = (struct poly) {0};
            }
            next_count++;
        }
        count = next_count;
    }

    poly_free(out);
    *out = polys->v[0];
    polys->v[0] = (struct poly) {0};
    return out->rings.len > 0;
}

bool poly_sweep_disk(
        const struct pt *pts, size_t len, double radius, struct poly *out)
{
    if (!out) return false;
    poly_clear(out);
    if (!pts || !len || !f64_is_pos(radius)) return false;

    // Pre-simplify the raw spine within 0.08 * radius so dense cursor samples
    // collapse into minimal chords before constructing capsules.
    locus_cleanup(arr_cleanup) pt_arr spine = {0};
    if (!curve_simplify_open(pts, len, 0.08 * radius, &spine))
        return false;

    // Adaptive cap tessellation: chord in [0.05, 0.4], n in [16, 48] (sagitta <= 0.02*r).
    double chord = locus_bound(0.25 * radius, 0.05, 0.4);
    double n_raw = ceil((2.0 * M_PI * radius) / chord);
    size_t n = (!isfinite(n_raw) || n_raw >= 48.0) ? 48U
        : (size_t) locus_bound((int) n_raw, 16, 48);
    size_t half_n = locus_bound(n / 2U, (size_t) 8, (size_t) 24);

    if (spine.len == 1)
        return poly_sweep_add_circle(spine.v[0], radius, n, out);

    locus_cleanup(poly_sweep_arr_free) poly_sweep_arr polys = {0};
    arr_reserve(&polys, spine.len - 1);

    for (size_t i = 0; i + 1 < spine.len; ++i) {
        if (pt_dist2(spine.v[i], spine.v[i + 1]) <= 1e-18) continue;
        struct poly cap = {0};
        if (!poly_sweep_add_capsule(spine.v[i], spine.v[i + 1], radius, half_n, &cap)) {
            poly_free(&cap);
            return false;
        }
        arr_push(&polys, cap);
    }

    if (!polys.len)
        return poly_sweep_add_circle(spine.v[0], radius, n, out);

    return poly_sweep_reduce_union(&polys, out);
}


// -----------------------------------------------------------------------------
// fBm normal-displaced polygon roughening
// -----------------------------------------------------------------------------

static void poly_roughen_subdivide_ring(
        const struct pt *pts, size_t len, bool flip, double step, pt_arr *out)
{
    arr_clear(out);
    arr_reserve(out, len);
    for (size_t k = 0; k < len; ++k) {
        size_t i0 = flip ? (len - 1 - k) : k;
        size_t i1 = flip ? (len - 1 - ((k + 1) % len)) : ((k + 1) % len);
        struct pt p0 = pts[i0];
        struct pt p1 = pts[i1];
        double elen = pt_dist(p0, p1);
        size_t sub = 1;
        if (isfinite(elen) && elen > step && out->len < poly_roughen_max_ring_pts) {
            size_t cap_rem = poly_roughen_max_ring_pts - out->len;
            double dsub = ceil(elen / step);
            double max_sub = (double) locus_min(cap_rem, poly_roughen_max_edge_sub);
            sub = (!isfinite(dsub) || dsub >= max_sub) ? (size_t) max_sub : (size_t) dsub;
            if (sub < 1) sub = 1;
        }
        for (size_t s = 0; s < sub; ++s)
            arr_push(out, pt_lerp(p0, p1, (double) s / (double) sub));
    }
}

static void poly_roughen_displace_ring(
        const pt_arr *sub, struct poly_roughen_opts opts, pt_arr *out)
{
    arr_clear(out);
    arr_reserve(out, sub->len);
    size_t n = sub->len;
    for (size_t k = 0; k < n; ++k) {
        struct pt p = sub->v[k];
        struct pt prev = sub->v[(k + n - 1) % n];
        struct pt next = sub->v[(k + 1) % n];
        // Y-down CW outer normal (e.y, -e.x) / |e| also points into CCW holes.
        struct pt n0 = pt_norm(pt_perp_left(pt_sub(p, prev)));
        struct pt n1 = pt_norm(pt_perp_left(pt_sub(next, p)));
        struct pt nsum = pt_add(n0, n1);
        struct pt n_out = (pt_len2(nsum) > 1e-12) ? pt_norm(nsum)
            : ((pt_len2(n0) > 1e-12) ? n0 : n1);
        struct pt dp = pt_madd(p, n_out, opts.amp * geom_noise_fbm2(p.x * opts.freq, p.y * opts.freq));
        arr_push(out, pt_finite(dp) ? dp : p);
    }
}

bool poly_roughen(
        const struct poly *src, struct poly_roughen_opts opts, struct poly *out)
{
    if (!src || !out || !geom_poly_validate(src) ||
        !f64_is_pos(opts.step) || !f64_is_pos(opts.freq) ||
        !isfinite(opts.amp) || opts.amp < 0.0)
    {
        if (out && out != src) poly_clear(out);
        return false;
    }

    if (!src->rings.len) {
        poly_clear(out);
        return true;
    }
    if (opts.amp == 0.0) return poly_clean(src, out);

    locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
    poly_classify(src, &meta);

    locus_cleanup(poly_free) struct poly displaced = {0};
    locus_cleanup(arr_cleanup) pt_arr sub = {0};
    locus_cleanup(arr_cleanup) pt_arr disp = {0};

    for (size_t r = 0; r < src->rings.len; ++r) {
        struct poly_ring ring = src->rings.v[r];
        if (ring.len < 3 || !meta.v[r].valid || fabs(meta.v[r].signed_area) <= 1e-12)
            continue;

        bool is_hole = meta.v[r].is_hole;
        bool flip = is_hole ? (meta.v[r].signed_area > 0.0) : (meta.v[r].signed_area < 0.0);
        poly_roughen_subdivide_ring(src->verts.v + ring.off, ring.len, flip, opts.step, &sub);
        if (sub.len < 3) continue;

        poly_roughen_displace_ring(&sub, opts, &disp);

        double disp_area = geom_ring_area_stride(disp.v, sizeof(disp.v[0]), disp.len);
        if (!isfinite(disp_area)) continue;
        if (is_hole ? (disp_area >= -1e-12) : (disp_area <= 1e-12)) continue;

        poly_add_ring(
                &displaced, disp.v, disp.len,
                is_hole ? poly_ring_hole : poly_ring_outer);
    }

    if (!displaced.rings.len) {
        poly_clear(out);
        return false;
    }
    return poly_clean(&displaced, out);
}
