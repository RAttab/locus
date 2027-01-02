/* curve_query.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct pt map_curve_edge_tan(const struct map_curve_flat *f, size_t edge_ix)
{
    size_t n = f->edge.seg.len;
    if (!n || !f->pts.len) return make_pt(1.0, 0.0);

    for (size_t off = 0; off < n; ++off) {
        if (edge_ix + off < n) {
            size_t e = edge_ix + off;
            struct pt t = pt_norm(pt_sub(f->pts.v[(e + 1) % f->pts.len], f->pts.v[e]));
            if (!pt_is_nil(t)) return t;
        }
        if (off > 0 && edge_ix >= off) {
            size_t e = edge_ix - off;
            struct pt t = pt_norm(pt_sub(f->pts.v[(e + 1) % f->pts.len], f->pts.v[e]));
            if (!pt_is_nil(t)) return t;
        }
    }
    return make_pt(1.0, 0.0);
}

static struct map_curve_sample map_curve_sample_edge(
        const struct map_curve_flat *f, size_t edge_ix,
        double frac, struct pt pos, double arc_s)
{
    struct pt a = f->pts.v[edge_ix];
    struct pt b = f->pts.v[(edge_ix + 1) % f->pts.len];
    struct pt tan = pt_norm(pt_sub(b, a));
    if (pt_is_nil(tan)) tan = map_curve_edge_tan(f, edge_ix);

    return (struct map_curve_sample) {
        .pos = pos,
        .tan = tan,
        .arc_s = arc_s,
        .seg.ix = f->edge.seg.v[edge_ix],
        .seg.t = f->edge.t0.v[edge_ix] +
            frac * (f->edge.t1.v[edge_ix] - f->edge.t0.v[edge_ix]),
    };
}


// -----------------------------------------------------------------------------
// bounds & parametric / arc-length queries
// -----------------------------------------------------------------------------

struct bbox map_curve_bounds(const struct map_curve *c, double pad)
{
    if (!map_curve_valid(c)) return map_bbox_invalid();

    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(c, 0.0, &flat)) return map_bbox_invalid();

    double p = f64_is_pos(pad) ? pad : 0.0;
    struct bbox res = bbox_pad(flat.bounds, p);
    return bbox_valid(res) ? res : map_bbox_invalid();
}

bool map_curve_seg_to_arc(
        const struct map_curve_flat *flat, uint32_t seg_ix,
        double seg_t, double *out_s)
{
    if (!flat || !flat->seg.s0.len || seg_ix >= flat->seg.s0.len || !isfinite(seg_t))
        return false;

    double t = locus_bound(seg_t, 0.0, 1.0);
    double s_lo = flat->seg.s0.v[seg_ix];
    double s_hi = flat->seg.s1.v[seg_ix];
    if (t <= 0.0 || s_hi <= s_lo) {
        if (out_s) *out_s = s_lo;
        return true;
    }
    if (t >= 1.0) {
        if (out_s) *out_s = s_hi;
        return true;
    }

    size_t n = flat->edge.seg.len;
    size_t lo = 0;
    size_t hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (flat->edge.seg.v[mid] < seg_ix) lo = mid + 1;
        else hi = mid;
    }

    double found_s = s_hi;
    for (size_t e = lo; e < n && flat->edge.seg.v[e] == seg_ix; ++e) {
        double t0 = flat->edge.t0.v[e];
        double t1 = flat->edge.t1.v[e];
        if (t <= t1 || e + 1 == n || flat->edge.seg.v[e + 1] != seg_ix) {
            double denom = t1 - t0;
            double frac = (denom > 1e-15) ? locus_bound((t - t0) / denom, 0.0, 1.0) : 0.0;
            found_s = flat->arc_s.v[e] + frac * (flat->arc_s.v[e + 1] - flat->arc_s.v[e]);
            break;
        }
    }

    if (out_s) *out_s = found_s;
    return true;
}

bool map_curve_eval_arc(
        const struct map_curve_flat *flat, double s, struct map_curve_sample *out)
{
    if (!flat || !flat->pts.len || !flat->arc_s.len || !isfinite(s))
        return false;

    double cs = locus_bound(s, 0.0, flat->total_len);
    size_t edge_count = flat->edge.seg.len;
    if (!edge_count) {
        if (out) {
            *out = (struct map_curve_sample) {
                .pos = flat->pts.v[0],
                .tan = make_pt(1.0, 0.0),
            };
        }
        return true;
    }

    size_t lo = 0;
    size_t hi = edge_count - 1;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (flat->arc_s.v[mid + 1] < cs) lo = mid + 1;
        else hi = mid;
    }
    while (lo + 1 < edge_count &&
           flat->arc_s.v[lo + 1] <= cs &&
           flat->arc_s.v[lo + 1] == flat->arc_s.v[lo])
    {
        lo++;
    }

    double s0 = flat->arc_s.v[lo];
    double s1 = flat->arc_s.v[lo + 1];
    double ds = s1 - s0;
    double frac = (ds > 1e-15) ? locus_bound((cs - s0) / ds, 0.0, 1.0) : 0.0;

    if (out) {
        struct pt pos = pt_lerp(
                flat->pts.v[lo], flat->pts.v[(lo + 1) % flat->pts.len], frac);
        *out = map_curve_sample_edge(flat, lo, frac, pos, cs);
    }
    return true;
}

static double map_curve_proj_frac(struct pt a, struct pt b, struct pt query)
{
    double slen = pt_dist(a, b);
    if (!(slen > 1e-12)) return 0.0;

    if (!isfinite(slen) || !isfinite(query.x - a.x) || !isfinite(query.y - a.y)) {
        a = pt_scale(a, 0.25);
        b = pt_scale(b, 0.25);
        query = pt_scale(query, 0.25);
        slen = pt_dist(a, b);
    }
    if (!f64_is_pos(slen)) return 0.0;

    double ux = (b.x - a.x) / slen;
    double uy = (b.y - a.y) / slen;
    double dot = (query.x - a.x) * ux + (query.y - a.y) * uy;
    if (isnan(dot)) {
        a = pt_scale(a, 0.5);
        b = pt_scale(b, 0.5);
        query = pt_scale(query, 0.5);
        slen = pt_dist(a, b);
        if (!f64_is_pos(slen)) return 0.0;
        ux = (b.x - a.x) / slen;
        uy = (b.y - a.y) / slen;
        dot = (query.x - a.x) * ux + (query.y - a.y) * uy;
    }
    return locus_bound(dot / slen, 0.0, 1.0);
}

bool map_curve_closest(
        const struct map_curve_flat *flat, struct pt query,
        struct map_curve_sample *out, double *out_dist_sq)
{
    if (!flat || !flat->pts.len || !pt_finite(query)) return false;

    size_t edge_count = flat->edge.seg.len;
    if (!edge_count) {
        if (out_dist_sq) {
            double d = pt_dist(query, flat->pts.v[0]);
            *out_dist_sq = d * d;
        }
        if (out) {
            *out = (struct map_curve_sample) {
                .pos = flat->pts.v[0],
                .tan = make_pt(1.0, 0.0),
            };
        }
        return true;
    }

    size_t best_e = 0;
    bool best_found = false;
    double best_frac = 0.0;
    double best_d = INFINITY;
    double best_d_q = INFINITY;
    struct pt best_pos = flat->pts.v[0];

    for (size_t e = 0; e < edge_count; ++e) {
        struct pt a = flat->pts.v[e];
        struct pt b = flat->pts.v[(e + 1) % flat->pts.len];
        double frac = map_curve_proj_frac(a, b, query);
        struct pt proj = map_curve_lerp_safe(a, b, frac);
        double d = pt_dist(query, proj);
        double d_q = isfinite(d) ? d : pt_dist(pt_scale(query, 0.25), pt_scale(proj, 0.25));
        bool better = !best_found;
        if (!better) {
            if (isfinite(d) != isfinite(best_d)) better = isfinite(d);
            else if (isfinite(d)) better = (d < best_d);
            else better = (d_q < best_d_q);
        }
        if (better) {
            best_found = true;
            best_d = d;
            best_d_q = d_q;
            best_e = e;
            best_frac = frac;
            best_pos = proj;
        }
    }

    if (out_dist_sq) *out_dist_sq = best_d * best_d;
    if (out) {
        double arc_s = flat->arc_s.v[best_e] +
            best_frac * (flat->arc_s.v[best_e + 1] - flat->arc_s.v[best_e]);
        *out = map_curve_sample_edge(flat, best_e, best_frac, best_pos, arc_s);
    }
    return true;
}
