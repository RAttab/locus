/* curve_query.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct pt map_curve_edge_tan(const struct map_curve_flat *f, size_t edge_ix)
{
    size_t n = f->edge_seg.len;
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
        .seg_ix = f->edge_seg.v[edge_ix],
        .seg_t = f->edge_t0.v[edge_ix] +
            frac * (f->edge_t1.v[edge_ix] - f->edge_t0.v[edge_ix]),
    };
}


// -----------------------------------------------------------------------------
// bounds & parametric / arc-length queries
// -----------------------------------------------------------------------------

struct bbox map_curve_bounds(const struct map_curve *c, double pad)
{
    if (!map_curve_valid(c)) return bbox_nil();

    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(c, 0.0, &flat)) return bbox_nil();

    double p = f64_is_pos(pad) ? pad : 0.0;
    return bbox_pad(flat.bounds, p);
}

bool map_curve_seg_to_arc(
        const struct map_curve_flat *flat, uint32_t seg_ix,
        double seg_t, double *out_s)
{
    if (!flat || !flat->seg_s0.len || seg_ix >= flat->seg_s0.len || !isfinite(seg_t))
        return false;

    double t = locus_bound(seg_t, 0.0, 1.0);
    double s_lo = flat->seg_s0.v[seg_ix];
    double s_hi = flat->seg_s1.v[seg_ix];
    if (t <= 0.0 || s_hi <= s_lo) {
        if (out_s) *out_s = s_lo;
        return true;
    }
    if (t >= 1.0) {
        if (out_s) *out_s = s_hi;
        return true;
    }

    size_t n = flat->edge_seg.len;
    size_t lo = 0;
    size_t hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (flat->edge_seg.v[mid] < seg_ix) lo = mid + 1;
        else hi = mid;
    }

    double found_s = s_hi;
    for (size_t e = lo; e < n && flat->edge_seg.v[e] == seg_ix; ++e) {
        double t0 = flat->edge_t0.v[e];
        double t1 = flat->edge_t1.v[e];
        if (t <= t1 || e + 1 == n || flat->edge_seg.v[e + 1] != seg_ix) {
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
    size_t edge_count = flat->edge_seg.len;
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

bool map_curve_closest(
        const struct map_curve_flat *flat, struct pt query,
        struct map_curve_sample *out, double *out_dist_sq)
{
    if (!flat || !flat->pts.len || !pt_finite(query)) return false;

    size_t edge_count = flat->edge_seg.len;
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
        double len = pt_dist(a, b);
        double frac = 0.0;
        if (len > 1e-12) {
            struct pt sa = a, sb = b, sq = query;
            double slen = len;
            if (!isfinite(slen) || !isfinite(sq.x - sa.x) || !isfinite(sq.y - sa.y)) {
                sa = pt_scale(a, 0.25);
                sb = pt_scale(b, 0.25);
                sq = pt_scale(query, 0.25);
                slen = pt_dist(sa, sb);
            }
            if (slen > 0.0 && isfinite(slen)) {
                double ux = (sb.x - sa.x) / slen;
                double uy = (sb.y - sa.y) / slen;
                double dot = (sq.x - sa.x) * ux + (sq.y - sa.y) * uy;
                if (isnan(dot)) {
                    sa = pt_scale(sa, 0.5);
                    sb = pt_scale(sb, 0.5);
                    sq = pt_scale(sq, 0.5);
                    slen = pt_dist(sa, sb);
                    ux = (sb.x - sa.x) / slen;
                    uy = (sb.y - sa.y) / slen;
                    dot = (sq.x - sa.x) * ux + (sq.y - sa.y) * uy;
                }
                frac = locus_bound(dot / slen, 0.0, 1.0);
            }
        }
        struct pt proj = make_pt(
                (1.0 - frac) * a.x + frac * b.x,
                (1.0 - frac) * a.y + frac * b.y);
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
