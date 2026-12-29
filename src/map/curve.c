/* curve.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & helpers
// -----------------------------------------------------------------------------

constexpr double map_curve_default_tol = 0.02;
constexpr double map_curve_min_tol = 1e-4;
constexpr size_t map_curve_flat_max_pts = 65536;
constexpr double map_curve_dedup_eps2 = 1e-24;
constexpr double map_curve_knot_eps = 1e-12;
constexpr double map_curve_sweep_eps = 1e-9;

typedef arr(double) map_curve_f64_arr;

static int map_curve_cmp_u32(const void *pa, const void *pb)
{
    uint32_t a = *(const uint32_t *) pa;
    uint32_t b = *(const uint32_t *) pb;
    return (a > b) - (a < b);
}

static void map_curve_flat_clear(struct map_curve_flat *f)
{
    f->closed = false;
    f->total_len = 0.0;
    f->bounds = bbox_nil();
    arr_clear(&f->pts);
    arr_clear(&f->arc_s);
    arr_clear(&f->edge.seg);
    arr_clear(&f->edge.t0);
    arr_clear(&f->edge.t1);
    arr_clear(&f->seg.s0);
    arr_clear(&f->seg.s1);
    arr_clear(&f->self_hits);
    f->limit.level = path_limit_ok;
    f->limit.flags = path_limit_flag_none;
    arr_clear(&f->edge.limit);
}

static bool map_curve_self_hit_contains(const struct map_curve_flat *f, uint32_t seg_ix)
{
    for (size_t i = 0; i < f->self_hits.len; ++i) {
        if (f->self_hits.v[i] == seg_ix) return true;
    }
    return false;
}

static void map_curve_flat_ensure_edge_limit(struct map_curve_flat *f)
{
    size_t n = f->edge.seg.len;
    if (f->edge.limit.len == n) return;
    arr_clear(&f->edge.limit);
    if (!n) return;
    arr_resize(&f->edge.limit, n);
    if (f->self_hits.len) {
        for (size_t e = 0; e < n; ++e) {
            if (map_curve_self_hit_contains(f, f->edge.seg.v[e]))
                f->edge.limit.v[e] = path_limit_over;
        }
    }
}

static void map_curve_flat_merge_diag(
        struct map_curve_flat *f, const struct path *sub,
        const struct path_extrude_diag *diag)
{
    if (!f || !diag) return;
    map_curve_flat_ensure_edge_limit(f);
    if (diag->worst > f->limit.level) f->limit.level = diag->worst;
    f->limit.flags |= diag->flags;
    if (!diag->seg_level.len || !f->edge.limit.len) return;

    if (!sub || (sub->pts.len == f->pts.len && sub->closed == f->closed)) {
        size_t n = locus_min(diag->seg_level.len, f->edge.limit.len);
        for (size_t e = 0; e < n; ++e) {
            if (diag->seg_level.v[e] > f->edge.limit.v[e])
                f->edge.limit.v[e] = diag->seg_level.v[e];
        }
        return;
    }

    if (sub->pts.len < 2 || f->pts.len < 2) return;

    // Portal-split wall run: project each flagged run chord midpoint back to the
    // nearest flattened edge on f.
    size_t n_sub = locus_min(diag->seg_level.len, sub->closed ? sub->pts.len : (sub->pts.len - 1));
    for (size_t k = 0; k < n_sub; ++k) {
        enum path_limit_level lvl = diag->seg_level.v[k];
        if (lvl <= path_limit_ok) continue;
        struct pt a = sub->pts.v[k];
        struct pt b = sub->pts.v[(k + 1) % sub->pts.len];
        struct pt mid = pt_mid(a, b);
        size_t best_e = 0;
        double best_d2 = INFINITY;
        for (size_t e = 0; e < f->edge.seg.len; ++e) {
            struct pt ea = f->pts.v[e];
            struct pt eb = f->pts.v[(e + 1) % f->pts.len];
            double d2 = geom_pt_seg_dist2(mid, ea, eb);
            if (d2 < best_d2) { best_d2 = d2; best_e = e; }
        }
        if (lvl > f->edge.limit.v[best_e]) f->edge.limit.v[best_e] = lvl;
    }
}


// -----------------------------------------------------------------------------
// lifecycle & bounds
// -----------------------------------------------------------------------------

void map_curve_free(struct map_curve *c)
{
    if (!c) return;
    arr_free(&c->pts);
    arr_free(&c->segs);
    *c = (struct map_curve) {0};
}

void map_curve_arr_free(map_curve_arr *a)
{
    if (!a) return;
    for (size_t i = 0; i < a->len; ++i)
        map_curve_free(&a->v[i]);
    arr_free(a);
}

struct map_curve map_curve_clone(const struct map_curve *src)
{
    struct map_curve dst = {0};
    if (!src) return dst;
    arr_copy(&dst.pts, &src->pts);
    arr_copy(&dst.segs, &src->segs);
    dst.closed = src->closed;
    dst.catmull_rom = src->catmull_rom;
    return dst;
}

bool map_curve_eq(const struct map_curve *a, const struct map_curve *b)
{
    if (a == b) return true;
    if (!a || !b) return false;
    if (a->closed != b->closed || a->catmull_rom != b->catmull_rom) return false;
    if (a->pts.len != b->pts.len || a->segs.len != b->segs.len) return false;
    for (size_t i = 0; i < a->pts.len; ++i) {
        const struct map_curve_pt *pa = &a->pts.v[i];
        const struct map_curve_pt *pb = &b->pts.v[i];
        if (!pt_eq(pa->pos, pb->pos) || pa->fillet != pb->fillet || pa->smooth != pb->smooth)
            return false;
    }
    for (size_t i = 0; i < a->segs.len; ++i) {
        const struct map_curve_seg *sa = &a->segs.v[i];
        const struct map_curve_seg *sb = &b->segs.v[i];
        if (sa->kind != sb->kind || sa->bulge != sb->bulge) return false;
        if (!pt_eq(sa->c1, sb->c1) || !pt_eq(sa->c2, sb->c2)) return false;
    }
    return true;
}

size_t map_curve_seg_count(const struct map_curve *c)
{
    if (!c || c->pts.len < 2) return 0;
    return c->closed ? c->pts.len : (c->pts.len - 1);
}

bool map_curve_valid(const struct map_curve *c)
{
    if (!c || c->pts.len < 2 || c->segs.len != c->pts.len) return false;

    for (size_t i = 0; i < c->pts.len; ++i) {
        const struct map_curve_pt *p = &c->pts.v[i];
        if (!pt_finite(p->pos) || !isfinite(p->fillet) || p->fillet < 0.0)
            return false;
    }

    size_t seg_count = map_curve_seg_count(c);
    for (size_t i = 0; i < seg_count; ++i) {
        const struct map_curve_seg *s = &c->segs.v[i];
        switch (s->kind)
        {
        case map_seg_line: { break; }
        case map_seg_bulge: { if (!isfinite(s->bulge)) return false; break; }
        case map_seg_quad: { if (!pt_finite(s->c1)) return false; break; }
        case map_seg_cubic: {
            if (!pt_finite(s->c1) || !pt_finite(s->c2)) return false;
            break;
        }
        default: { return false; }
        }
    }
    return true;
}

bool map_curve_shift(struct map_curve *c, double dx, double dy)
{
    if (!c || !f64_all_finite(dx, dy)) return false;
    struct pt delta = make_pt(dx, dy);

    for (size_t i = 0; i < c->pts.len; ++i) {
        if (!pt_finite(pt_add(c->pts.v[i].pos, delta))) return false;
    }
    size_t seg_count = map_curve_seg_count(c);
    for (size_t i = 0; i < seg_count; ++i) {
        const struct map_curve_seg *s = &c->segs.v[i];
        if (s->kind == map_seg_quad && !pt_finite(pt_add(s->c1, delta))) return false;
        if (s->kind == map_seg_cubic &&
            (!pt_finite(pt_add(s->c1, delta)) || !pt_finite(pt_add(s->c2, delta))))
            return false;
    }

    for (size_t i = 0; i < c->pts.len; ++i)
        c->pts.v[i].pos = pt_add(c->pts.v[i].pos, delta);

    for (size_t i = 0; i < seg_count; ++i) {
        struct map_curve_seg *s = &c->segs.v[i];
        if (s->kind == map_seg_quad) {
            s->c1 = pt_add(s->c1, delta);
        }
        else if (s->kind == map_seg_cubic) {
            s->c1 = pt_add(s->c1, delta);
            s->c2 = pt_add(s->c2, delta);
        }
    }
    return true;
}

struct bbox map_curve_ctrl_bounds(const struct map_curve *c)
{
    if (!c || !c->pts.len) return bbox_nil();

    bool any = false;
    struct bbox bb = bbox_nil();
    for (size_t i = 0; i < c->pts.len; ++i) {
        if (!pt_finite(c->pts.v[i].pos)) continue;
        bb = any ? bbox_expand(bb, c->pts.v[i].pos) : bbox_from_pt(c->pts.v[i].pos);
        any = true;
    }

    if (!c->catmull_rom && c->segs.len == c->pts.len) {
        size_t seg_count = map_curve_seg_count(c);
        for (size_t i = 0; i < seg_count; ++i) {
            const struct map_curve_seg *s = &c->segs.v[i];
            if ((s->kind == map_seg_quad || s->kind == map_seg_cubic) && pt_finite(s->c1)) {
                bb = any ? bbox_expand(bb, s->c1) : bbox_from_pt(s->c1);
                any = true;
            }
            if (s->kind == map_seg_cubic && pt_finite(s->c2)) {
                bb = any ? bbox_expand(bb, s->c2) : bbox_from_pt(s->c2);
                any = true;
            }
        }
    }

    return any ? bb : bbox_nil();
}


// -----------------------------------------------------------------------------
// fillets
// -----------------------------------------------------------------------------

struct map_curve_fillet_vert
{
    bool active;
    double tan_half;
    struct { double want, eff; } d;
    struct { double a, b; } bulge;
    struct { double len; struct pt dir, t; } in, out;
    struct pt t_mid;
};

static bool map_curve_corner_geom(
        const struct map_curve *c, size_t v_ix,
        struct map_curve_fillet_vert *out)
{
    if (!c || c->catmull_rom || v_ix >= c->pts.len || c->pts.len < 2)
        return false;
    if (!c->closed && (v_ix == 0 || v_ix + 1 >= c->pts.len))
        return false;

    size_t n = c->pts.len;
    size_t prev_ix = (v_ix + n - 1) % n;
    size_t next_ix = (v_ix + 1) % n;
    if (c->segs.v[prev_ix].kind != map_seg_line || c->segs.v[v_ix].kind != map_seg_line)
        return false;

    struct pt a = c->pts.v[prev_ix].pos;
    struct pt b = c->pts.v[v_ix].pos;
    struct pt d = c->pts.v[next_ix].pos;
    double l_in = pt_dist(a, b);
    double l_out = pt_dist(b, d);
    if (!isfinite(l_in) || !isfinite(l_out) || l_in <= 1e-9 || l_out <= 1e-9)
        return false;

    struct pt u = pt_norm(pt_sub(a, b));
    struct pt v = pt_norm(pt_sub(d, b));
    double cross = fabs(pt_cross(u, v));
    double one_plus_dot = 1.0 + pt_dot(u, v);
    if (cross <= 1e-6 || one_plus_dot <= 1e-9) return false;

    out->in.len = l_in;
    out->out.len = l_out;
    out->in.dir = u;
    out->out.dir = v;
    out->tan_half = cross / one_plus_dot;
    return true;
}

static void map_curve_init_fillet_arc(
        struct pt corner, struct map_curve_fillet_vert *fv)
{
    fv->in.t = pt_madd(corner, fv->in.dir, fv->d.eff);
    fv->out.t = pt_madd(corner, fv->out.dir, fv->d.eff);
    struct pt dir_in = pt_scale(fv->in.dir, -1.0);
    double sweep = atan2(pt_cross(dir_in, fv->out.dir), pt_dot(dir_in, fv->out.dir));
    double bulge = tan(sweep * 0.25);
    struct curve_bulge_parts split = {0};
    curve_bulge_split(fv->in.t, fv->out.t, bulge, 0.5, &split);
    fv->t_mid = split.mid;
    fv->bulge.a = split.a;
    fv->bulge.b = split.b;
}

static void map_curve_solve_fillets(
        const struct map_curve *c, size_t skip_vert,
        struct map_curve_fillet_vert *verts, double *sigma)
{
    size_t n = c->pts.len;
    size_t seg_count = map_curve_seg_count(c);
    memset(verts, 0, n * sizeof(verts[0]));

    for (size_t i = 0; i < n; ++i) {
        if (i == skip_vert || c->pts.v[i].fillet <= 0.0) continue;
        struct map_curve_fillet_vert *fv = &verts[i];
        if (!map_curve_corner_geom(c, i, fv)) continue;
        fv->active = true;
        fv->d.want = locus_min(
                c->pts.v[i].fillet / fv->tan_half,
                locus_min(fv->in.len, fv->out.len));
    }

    for (size_t e = 0; e < seg_count; ++e) {
        if (c->segs.v[e].kind != map_seg_line) { sigma[e] = 1.0; continue; }
        double l_e = pt_dist(c->pts.v[e].pos, c->pts.v[(e + 1) % n].pos);
        if (!f64_is_pos(l_e)) { sigma[e] = 1.0; continue; }
        double d0 = verts[e].d.want;
        double d1 = verts[(e + 1) % n].d.want;
        double sum = d0 + d1;
        sigma[e] = !isfinite(sum)
            ? ((0.5 * l_e) / (0.5 * d0 + 0.5 * d1))
            : ((sum > l_e) ? (l_e / sum) : 1.0);
    }

    for (size_t i = 0; i < n; ++i) {
        struct map_curve_fillet_vert *fv = &verts[i];
        if (!fv->active) continue;
        double s_in = sigma[(i + n - 1) % n];
        double s_out = sigma[i];
        double d = fv->d.want * locus_min(s_in, s_out);
        if (d <= 1e-12) { fv->active = false; continue; }
        fv->d.eff = d;
        if (skip_vert == SIZE_MAX)
            map_curve_init_fillet_arc(c->pts.v[i].pos, fv);
    }
}

bool map_curve_fillet_max(
        const struct map_curve *c, size_t vert_ix,
        double *out_r_max, struct pt *out_bisector)
{
    if (out_r_max) *out_r_max = 0.0;
    if (out_bisector) *out_bisector = pt_nil();
    if (!map_curve_valid(c)) return false;

    struct map_curve_fillet_vert corner = {0};
    if (!map_curve_corner_geom(c, vert_ix, &corner)) return false;

    size_t n = c->pts.len;
    locus_cleanup(arr_cleanup) arr(struct map_curve_fillet_vert) verts = {0};
    locus_cleanup(arr_cleanup) map_curve_f64_arr sigma = {0};
    arr_resize(&verts, n);
    arr_resize(&sigma, map_curve_seg_count(c));
    map_curve_solve_fillets(c, vert_ix, verts.v, sigma.v);

    double d_other_in = (c->closed || vert_ix > 0)
        ? verts.v[(vert_ix + n - 1) % n].d.eff : 0.0;
    double d_other_out = (c->closed || vert_ix + 1 < n)
        ? verts.v[(vert_ix + 1) % n].d.eff : 0.0;
    double max_d = fmax(
            0.0, locus_min(corner.in.len - d_other_in, corner.out.len - d_other_out));

    if (out_r_max) *out_r_max = max_d * corner.tan_half;
    if (out_bisector) *out_bisector = pt_norm(pt_add(corner.in.dir, corner.out.dir));
    return true;
}


// -----------------------------------------------------------------------------
// flattening & self-intersection
// -----------------------------------------------------------------------------

static bool map_curve_push_subspan(
        struct map_curve_flat *out, struct pt p_start,
        const struct pt *pts, size_t len,
        uint32_t seg_ix, double t0, double t1,
        map_curve_f64_arr *cum)
{
    if (!len) return true;
    if (!pt_finite(p_start)) return false;
    arr_resize(cum, len);

    bool has_seg = (out->edge.seg.len > 0 &&
                    out->edge.seg.v[out->edge.seg.len - 1] == seg_ix);
    if (!has_seg) {
        // Any leading subspan(s) of seg_ix produced zero emitted edges, so the
        // first emitted edge of seg_ix must cover from t = 0.0 without a gap.
        t0 = 0.0;
    }
    else {
        double prev_t1 = out->edge.t1.v[out->edge.t1.len - 1];
        t0 = locus_bound(t0, prev_t1, 1.0);
    }
    t1 = locus_max(t1, t0);

    double run = 0.0;
    struct pt prev_c = p_start;
    for (size_t i = 0; i < len; ++i) {
        if (!pt_finite(pts[i])) return false;
        double seg_d = pt_dist(prev_c, pts[i]);
        if (!isfinite(seg_d)) return false;
        run += seg_d;
        if (!isfinite(run)) return false;
        cum->v[i] = run;
        prev_c = pts[i];
    }
    if (run <= 0.0) {
        if (out->edge.seg.len && out->edge.seg.v[out->edge.seg.len - 1] == seg_ix)
            out->edge.t1.v[out->edge.t1.len - 1] = t1;
        return true;
    }

    double cur_t = t0;
    for (size_t i = 0; i < len; ++i) {
        if (out->pts.len >= map_curve_flat_max_pts && i + 1 < len)
            continue;

        double t_i = (i + 1 == len) ? t1
            : locus_bound(t0 + (t1 - t0) * (cum->v[i] / run), cur_t, t1);
        assert(out->pts.len > 0);
        struct pt prev = out->pts.v[out->pts.len - 1];
        double d = pt_dist(prev, pts[i]);
        if (!isfinite(d)) return false;
        if (d <= 1e-12) {
            if (i + 1 == len && out->edge.seg.len &&
                out->edge.seg.v[out->edge.seg.len - 1] == seg_ix)
            {
                out->edge.t1.v[out->edge.t1.len - 1] = t1;
            }
            continue;
        }

        out->total_len += d;
        if (!isfinite(out->total_len)) return false;
        arr_push(&out->pts, pts[i]);
        arr_push(&out->arc_s, out->total_len);
        arr_push(&out->edge.seg, seg_ix);
        arr_push(&out->edge.t0, cur_t);
        arr_push(&out->edge.t1, t_i);
        cur_t = t_i;
    }
    return true;
}

static inline struct pt map_curve_lerp_safe(struct pt a, struct pt b, double t)
{
    double u = 1.0 - t;
    return make_pt(u * a.x + t * b.x, u * a.y + t * b.y);
}

static struct pt map_curve_catmull_handle(
        struct pt prev, struct pt curr, struct pt next,
        double d_prev, double d_next)
{
    struct pt fb = map_curve_lerp_safe(curr, next, 1.0 / 3.0);
    double sum_d = d_prev + d_next;
    if (d_prev <= map_curve_knot_eps || !isfinite(d_prev) ||
        !isfinite(d_next) || !f64_is_pos(sum_d))
    {
        return fb;
    }

    double w_next = d_prev / (3.0 * sum_d);
    double w_prev = (d_next / (3.0 * d_prev)) * (d_next / sum_d);

    struct pt h = make_pt(
            curr.x + w_next * (next.x - curr.x) + w_prev * (curr.x - prev.x),
            curr.y + w_next * (next.y - curr.y) + w_prev * (curr.y - prev.y));
    return pt_finite(h) ? h : fb;
}

static bool map_curve_flatten_catmull(
        const struct map_curve *c, double tol,
        pt_arr *tmp, map_curve_f64_arr *cum, struct map_curve_flat *out)
{
    size_t n = c->pts.len;
    size_t seg_count = map_curve_seg_count(c);
    arr_push(&out->pts, c->pts.v[0].pos);
    arr_push(&out->arc_s, 0.0);

    for (size_t i = 0; i < seg_count; ++i) {
        out->seg.s0.v[i] = out->total_len;
        struct pt p1 = c->pts.v[i].pos;
        struct pt p2 = c->pts.v[(i + 1) % n].pos;

        if (n == 2) {
            if (!map_curve_push_subspan(out, p1, &p2, 1, (uint32_t) i, 0.0, 1.0, cum))
                return false;
            out->seg.s1.v[i] = out->total_len;
            continue;
        }

        struct pt p0 = (i > 0) ? c->pts.v[i - 1].pos
            : (c->closed ? c->pts.v[n - 1].pos
                : make_pt(2.0 * p1.x - p2.x, 2.0 * p1.y - p2.y));
        struct pt p3 = (i + 2 < n) ? c->pts.v[i + 2].pos
            : (c->closed ? c->pts.v[(i + 2) % n].pos
                : make_pt(2.0 * p2.x - p1.x, 2.0 * p2.y - p1.y));

        double dist12 = pt_dist(p1, p2);
        if (!isfinite(dist12)) return false;
        double d1 = sqrt(pt_dist(p0, p1));
        double d2 = sqrt(dist12);
        double d3 = sqrt(pt_dist(p2, p3));
        if (d2 > map_curve_knot_eps) {
            struct pt c1 = map_curve_catmull_handle(p0, p1, p2, d1, d2);
            struct pt c2 = map_curve_catmull_handle(p3, p2, p1, d3, d2);
            arr_clear(tmp);
            curve_cubic_to(tmp, p1, c1, c2, p2, tol);
            if (!map_curve_push_subspan(out, p1, tmp->v, tmp->len, (uint32_t) i, 0.0, 1.0, cum))
                return false;
        }
        out->seg.s1.v[i] = out->total_len;
    }
    return true;
}

static bool map_curve_flatten_seg(
        const struct map_curve *c, size_t seg_ix, double tol,
        const struct map_curve_fillet_vert *verts,
        pt_arr *tmp, map_curve_f64_arr *cum, struct map_curve_flat *out)
{
    size_t n = c->pts.len;
    size_t a = seg_ix;
    size_t b = (seg_ix + 1) % n;
    const struct map_curve_fillet_vert *fa = &verts[a];
    const struct map_curve_fillet_vert *fb = &verts[b];

    out->seg.s0.v[seg_ix] = out->total_len;
    if (fa->active) {
        arr_clear(tmp);
        curve_bulge_to(tmp, fa->t_mid, fa->out.t, fa->bulge.b, tol);
        double t_end = locus_bound(fa->d.eff / fa->out.len, 0.0, 1.0);
        if (!map_curve_push_subspan(
                out, fa->t_mid, tmp->v, tmp->len, (uint32_t) seg_ix, 0.0, t_end, cum))
            return false;
    }

    struct pt p_a = fa->active ? fa->out.t : c->pts.v[a].pos;
    struct pt p_b = fb->active ? fb->in.t : c->pts.v[b].pos;
    const struct map_curve_seg *seg = &c->segs.v[seg_ix];

    switch (seg->kind)
    {
    case map_seg_line: {
        double t0 = fa->active ? locus_bound(fa->d.eff / fa->out.len, 0.0, 1.0) : 0.0;
        double t1 = fb->active ? locus_bound(1.0 - fb->d.eff / fb->in.len, t0, 1.0) : 1.0;
        if (!map_curve_push_subspan(out, p_a, &p_b, 1, (uint32_t) seg_ix, t0, t1, cum))
            return false;
        break;
    }
    case map_seg_bulge: {
        arr_clear(tmp);
        curve_bulge_to(tmp, p_a, p_b, seg->bulge, tol);
        if (!map_curve_push_subspan(
                out, p_a, tmp->v, tmp->len, (uint32_t) seg_ix, 0.0, 1.0, cum))
            return false;
        break;
    }
    case map_seg_quad: {
        arr_clear(tmp);
        curve_quad_to(tmp, p_a, seg->c1, p_b, tol);
        if (!map_curve_push_subspan(
                out, p_a, tmp->v, tmp->len, (uint32_t) seg_ix, 0.0, 1.0, cum))
            return false;
        break;
    }
    case map_seg_cubic: {
        arr_clear(tmp);
        curve_cubic_to(tmp, p_a, seg->c1, seg->c2, p_b, tol);
        if (!map_curve_push_subspan(
                out, p_a, tmp->v, tmp->len, (uint32_t) seg_ix, 0.0, 1.0, cum))
            return false;
        break;
    }
    default: { assert(false); }
    }

    if (fb->active) {
        arr_clear(tmp);
        curve_bulge_to(tmp, fb->in.t, fb->t_mid, fb->bulge.a, tol);
        double t_start = locus_bound(1.0 - fb->d.eff / fb->in.len, 0.0, 1.0);
        if (!map_curve_push_subspan(
                out, fb->in.t, tmp->v, tmp->len, (uint32_t) seg_ix, t_start, 1.0, cum))
            return false;
    }
    out->seg.s1.v[seg_ix] = out->total_len;
    return true;
}

static bool map_curve_close_flat(struct map_curve_flat *out, size_t seg_count)
{
    if (!out->closed || !out->pts.len) return true;

    if (out->pts.len > 1 &&
        pt_dist(out->pts.v[out->pts.len - 1], out->pts.v[0]) <= 1e-12)
    {
        out->pts.len--;
        return true;
    }

    if (out->pts.len > 1) {
        double d = pt_dist(out->pts.v[out->pts.len - 1], out->pts.v[0]);
        if (!isfinite(d)) return false;
        out->total_len += d;
        if (!isfinite(out->total_len)) return false;
        arr_push(&out->arc_s, out->total_len);
        uint32_t last_seg = (uint32_t) (seg_count - 1);
        double t0 = (out->edge.seg.len && out->edge.seg.v[out->edge.seg.len - 1] == last_seg)
            ? out->edge.t1.v[out->edge.t1.len - 1] : 0.0;
        arr_push(&out->edge.seg, last_seg);
        arr_push(&out->edge.t0, t0);
        arr_push(&out->edge.t1, 1.0);
        out->seg.s1.v[seg_count - 1] = out->total_len;
        return true;
    }

    arr_push(&out->arc_s, 0.0);
    arr_push(&out->edge.seg, 0U);
    arr_push(&out->edge.t0, 0.0);
    arr_push(&out->edge.t1, 1.0);
    return true;
}

struct map_curve_sweep_edge
{
    uint32_t edge_ix;
    struct bbox box;
};

static int map_curve_cmp_sweep_x(const void *pa, const void *pb)
{
    const struct map_curve_sweep_edge *a = pa;
    const struct map_curve_sweep_edge *b = pb;
    if (a->box.x0 != b->box.x0) return (a->box.x0 > b->box.x0) - (a->box.x0 < b->box.x0);
    return (a->edge_ix > b->edge_ix) - (a->edge_ix < b->edge_ix);
}

static void map_curve_detect_self_hits(struct map_curve_flat *out)
{
    size_t edge_count = out->edge.seg.len;
    if (edge_count < 2) return;

    locus_cleanup(arr_cleanup) arr(struct map_curve_sweep_edge) sweep = {0};
    arr_reserve(&sweep, edge_count);
    for (size_t e = 0; e < edge_count; ++e) {
        struct pt p0 = out->pts.v[e];
        struct pt p1 = out->pts.v[(e + 1) % out->pts.len];
        arr_push(&sweep, ((struct map_curve_sweep_edge) {
            .edge_ix = (uint32_t) e,
            .box = make_bbox(
                    locus_min(p0.x, p1.x), locus_min(p0.y, p1.y),
                    locus_max(p0.x, p1.x), locus_max(p0.y, p1.y)),
        }));
    }
    arr_sort(&sweep, map_curve_cmp_sweep_x);

    for (size_t ia = 0; ia < edge_count; ++ia) {
        const struct map_curve_sweep_edge *ea = &sweep.v[ia];
        for (size_t ib = ia + 1; ib < edge_count; ++ib) {
            const struct map_curve_sweep_edge *eb = &sweep.v[ib];
            if (eb->box.x0 > ea->box.x1 + map_curve_sweep_eps) break;
            if (eb->box.y0 > ea->box.y1 + map_curve_sweep_eps ||
                ea->box.y0 > eb->box.y1 + map_curve_sweep_eps)
                continue;

            uint32_t i = locus_min(ea->edge_ix, eb->edge_ix);
            uint32_t j = locus_max(ea->edge_ix, eb->edge_ix);
            if (j == i + 1 || (out->closed && i == 0 && j == edge_count - 1))
                continue;

            struct pt a0 = out->pts.v[i];
            struct pt a1 = out->pts.v[(i + 1) % out->pts.len];
            struct pt b0 = out->pts.v[j];
            struct pt b1 = out->pts.v[(j + 1) % out->pts.len];
            if (geom_segs_intersect(a0, a1, b0, b1)) {
                arr_push(&out->self_hits, out->edge.seg.v[i]);
                arr_push(&out->self_hits, out->edge.seg.v[j]);
            }
        }
    }

    arr_sort(&out->self_hits, map_curve_cmp_u32);
    arr_unique(&out->self_hits, map_curve_cmp_u32);
    if (out->self_hits.len) {
        out->limit.level = path_limit_over;
        out->limit.flags |= path_limit_flag_overlap;
    }
}

void map_curve_flat_free(struct map_curve_flat *f)
{
    if (!f) return;
    arr_free(&f->pts);
    arr_free(&f->arc_s);
    arr_free(&f->edge.seg);
    arr_free(&f->edge.t0);
    arr_free(&f->edge.t1);
    arr_free(&f->seg.s0);
    arr_free(&f->seg.s1);
    arr_free(&f->self_hits);
    arr_free(&f->edge.limit);
    *f = (struct map_curve_flat) {0};
}

bool map_curve_flatten(
        const struct map_curve *c, double tol, struct map_curve_flat *out)
{
    if (!out) return false;
    map_curve_flat_clear(out);

    if (!map_curve_valid(c) || !isfinite(tol)) {
        map_curve_flat_free(out);
        return false;
    }

    tol = locus_max(tol <= 0.0 ? map_curve_default_tol : tol, map_curve_min_tol);
    size_t n = c->pts.len;
    size_t seg_count = map_curve_seg_count(c);
    out->closed = c->closed;
    arr_resize(&out->seg.s0, seg_count);
    arr_resize(&out->seg.s1, seg_count);

    locus_cleanup(arr_cleanup) pt_arr tmp = {0};
    locus_cleanup(arr_cleanup) map_curve_f64_arr cum = {0};

    bool ok = true;
    if (c->catmull_rom) {
        ok = map_curve_flatten_catmull(c, tol, &tmp, &cum, out);
    }
    else {
        locus_cleanup(arr_cleanup) arr(struct map_curve_fillet_vert) verts = {0};
        locus_cleanup(arr_cleanup) map_curve_f64_arr sigma = {0};
        arr_resize(&verts, n);
        arr_resize(&sigma, seg_count);
        map_curve_solve_fillets(c, SIZE_MAX, verts.v, sigma.v);

        struct pt start_pt = verts.v[0].active ? verts.v[0].t_mid : c->pts.v[0].pos;
        arr_push(&out->pts, start_pt);
        arr_push(&out->arc_s, 0.0);

        for (size_t i = 0; i < seg_count && ok; ++i)
            ok = map_curve_flatten_seg(c, i, tol, verts.v, &tmp, &cum, out);
    }

    if (ok) ok = map_curve_close_flat(out, seg_count);
    if (!ok || !isfinite(out->total_len)) {
        map_curve_flat_free(out);
        return false;
    }
    out->bounds = bbox_from_pts(out->pts.v, out->pts.len);
    map_curve_detect_self_hits(out);
    return true;
}
