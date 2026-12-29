/* path_prep.c
   Rémi Attab (remi.attab@gmail.com), 20 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Phase 1 preparation for triangle-ribbon stroke extrusion: polyline
// deduplication, taper splitting, initial segment quad construction, and
// square end-cap extension. Core types and shared emitters live in path.c.
//
// See algos/paths.html & algos/ribbon_uv.html.


// -----------------------------------------------------------------------------
// deduplication & tapering
// -----------------------------------------------------------------------------

static void path_extrude_dedup_pts(
        const struct pt *pts, size_t len, bool closed, double dup_eps,
        pt_arr *clean, path_u32_arr *src_ix)
{
    arr_reserve(clean, len);
    if (src_ix) arr_reserve(src_ix, len);
    for (size_t i = 0; i < len; ++i) {
        if (!clean->len) {
            arr_push(clean, pts[i]);
            if (src_ix) arr_push(src_ix, (uint32_t) i);
            continue;
        }
        struct pt prev = *arr_last(clean);
        if (!pt_eq(prev, pts[i]) && pt_dist(prev, pts[i]) > dup_eps) {
            arr_push(clean, pts[i]);
            if (src_ix) arr_push(src_ix, (uint32_t) i);
        }
    }
    if (!closed) return;
    while (clean->len > 1) {
        struct pt last = *arr_last(clean);
        if (!pt_eq(last, clean->v[0]) && pt_dist(last, clean->v[0]) > dup_eps)
            break;
        clean->len--;
        if (src_ix) src_ix->len--;
    }
}

static double path_taper_resolve_len(
        struct path_end_opts end_opts, double width, struct pt a, struct pt b)
{
    if (end_opts.style == path_end_none) return 0.0;
    if (end_opts.mode == path_taper_last_seg) return pt_dist(a, b);
    return f64_is_pos(end_opts.len) ? end_opts.len : 0.5 * width;
}

static double path_taper_factor(
        enum path_end_style style, double dist, double taper_len,
        double dup_eps, bool is_endpoint)
{
    if (style == path_end_none || taper_len <= 0.0) return 1.0;
    if (is_endpoint) return 0.0;
    if (dist >= taper_len || fabs(dist - taper_len) <= dup_eps) return 1.0;
    return locus_bound(dist / taper_len, 0.0, 1.0);
}

static void path_suffix_lens(const pt_arr *pts, geom_f64_arr *suf)
{
    arr_resize(suf, pts->len);
    suf->v[pts->len - 1] = 0.0;
    for (size_t i = pts->len - 1; i-- > 0;)
        suf->v[i] = suf->v[i + 1] + pt_dist(pts->v[i], pts->v[i + 1]);
}

struct path_taper_split_ctx
{
    pt_arr split;
    path_u32_arr split_ix;
    struct pt prev;
    struct { double len; bool has; } start, end;
    double dup_eps;
    bool has_ix;
};

static void path_taper_push_interior(
        struct path_taper_split_ctx *st, struct pt q, struct pt b, uint32_t seg_src)
{
    if (pt_dist(st->prev, q) <= st->dup_eps || pt_dist(q, b) <= st->dup_eps)
        return;
    arr_push(&st->split, q);
    if (st->has_ix) arr_push(&st->split_ix, seg_src);
    st->prev = q;
}

static void path_taper_split_seg(
        struct path_taper_split_ctx *st,
        struct pt a, struct pt b, uint32_t seg_src,
        double s_acc, double e_acc, double e_next)
{
    double seg_len = pt_dist(a, b);
    if (seg_len <= st->dup_eps) return;

    double s_next = s_acc + seg_len;
    bool do_s = st->start.has && st->start.len > s_acc && st->start.len < s_next;
    bool do_e = st->end.has && st->end.len > e_next && st->end.len < e_acc;
    double t_s = do_s ? ((st->start.len - s_acc) / seg_len) : 0.0;

    if (do_s)
        path_taper_push_interior(st, pt_lerp(a, b, t_s), b, seg_src);

    if (do_e && (!st->start.has || s_next > st->start.len)) {
        double u_e = (st->end.len - e_next) / seg_len;
        if (!do_s || t_s + u_e < 1.0)
            path_taper_push_interior(st, pt_lerp(b, a, u_e), b, seg_src);
    }
}

static void path_taper_split_pts(
        pt_arr *clean, path_u32_arr *src_ix,
        double len_s, double len_e, double total_len, double dup_eps)
{
    bool has_s = (len_s > 0.0 && len_s < total_len);
    bool has_e = (len_e > 0.0 && len_e < total_len);
    if (!has_s && !has_e) return;

    locus_cleanup(arr_cleanup) geom_f64_arr suf = {0};
    path_suffix_lens(clean, &suf);

    struct path_taper_split_ctx st = {
        .prev = clean->v[0],
        .start = { .len = len_s, .has = has_s },
        .end = { .len = len_e, .has = has_e },
        .dup_eps = dup_eps,
        .has_ix = (src_ix != nullptr),
    };
    arr_reserve(&st.split, clean->len + 2);
    arr_push(&st.split, st.prev);
    if (src_ix) {
        arr_reserve(&st.split_ix, clean->len + 2);
        arr_push(&st.split_ix, src_ix->v[0]);
    }

    double s_acc = 0.0;
    for (size_t i = 0; i + 1 < clean->len; ++i) {
        struct pt a = clean->v[i];
        struct pt b = clean->v[i + 1];
        uint32_t seg_src = src_ix ? src_ix->v[i] : 0U;
        path_taper_split_seg(&st, a, b, seg_src, s_acc, suf.v[i], suf.v[i + 1]);

        if (pt_dist(st.prev, b) > dup_eps) {
            arr_push(&st.split, b);
            if (src_ix) arr_push(&st.split_ix, src_ix->v[i + 1]);
            st.prev = b;
        }
        s_acc += pt_dist(a, b);
    }

    if (clean->len == 2 && st.split.len == 2 && len_s > 0.0 && len_e > 0.0) {
        struct pt a = clean->v[0];
        struct pt b = clean->v[1];
        struct pt mid = pt_mid(a, b);
        if (f64_is_pos(pt_dist(a, mid)) && f64_is_pos(pt_dist(mid, b))) {
            st.split.len = 0;
            arr_push(&st.split, a);
            arr_push(&st.split, mid);
            arr_push(&st.split, b);
            if (src_ix) {
                uint32_t s0 = src_ix->v[0], s1 = src_ix->v[1];
                st.split_ix.len = 0;
                arr_push(&st.split_ix, s0);
                arr_push(&st.split_ix, s0);
                arr_push(&st.split_ix, s1);
            }
        }
    }

    arr_free(clean);
    *clean = st.split;
    if (src_ix) {
        arr_free(src_ix);
        *src_ix = st.split_ix;
    }
}

static void path_taper_clamp_dual_seg(
        const pt_arr *clean, double dup_eps, double total_len,
        double *len_s, double *len_e)
{
    struct bbox bb = bbox_from_pts(clean->v, clean->len);
    double min_step = fmax(
            2.0 * dup_eps, 8.0 * DBL_EPSILON * fmax(1.0, bbox_max_abs(bb)));
    if (total_len > 2.0 * min_step) {
        if (*len_s < min_step) *len_s = min_step;
        if (*len_e < min_step) *len_e = min_step;
        if (*len_s > total_len - *len_e) {
            if (*len_s > *len_e) *len_s = total_len - *len_e;
            else *len_e = total_len - *len_s;
        }
    }
    if (*len_s <= 0.0 || *len_e <= 0.0 || *len_s >= total_len || *len_e >= total_len) {
        *len_s = 0.5 * total_len;
        *len_e = total_len - *len_s;
    }
}

static bool path_extrude_prepare_taper(
        pt_arr *clean, path_u32_arr *src_ix,
        struct path_extrude_opts opts, double dup_eps, path_attr_arr *attrs)
{
    double total_len = 0.0;
    for (size_t i = 1; i < clean->len; ++i)
        total_len += pt_dist(clean->v[i - 1], clean->v[i]);
    if (!f64_is_pos(total_len)) return false;

    double len_s = path_taper_resolve_len(
            opts.start, opts.width, clean->v[0], clean->v[1]);
    double len_e = path_taper_resolve_len(
            opts.end, opts.width, clean->v[clean->len - 2], clean->v[clean->len - 1]);

    bool both_active = (len_s > 0.0 && len_e > 0.0);
    if (both_active && (len_s >= total_len || len_e > total_len - len_s)) {
        double max_l = fmax(len_s, len_e);
        double rs = len_s / max_l;
        double re = len_e / max_l;
        double inv = 1.0 / (rs + re);
        len_s = total_len * (rs * inv);
        len_e = fmax(0.0, total_len - len_s);
    }
    else {
        if (len_s > total_len) len_s = total_len;
        if (len_e > total_len) len_e = total_len;
    }

    // Keep overlapping or tiny dual tapers on a single segment splittable so the
    // interior peak vertex survives deduplication and triangle+triangle never
    // collapses to zero area.
    if (clean->len == 2 && both_active)
        path_taper_clamp_dual_seg(clean, dup_eps, total_len, &len_s, &len_e);

    path_taper_split_pts(clean, src_ix, len_s, len_e, total_len, dup_eps);

    locus_cleanup(arr_cleanup) geom_f64_arr suf = {0};
    path_suffix_lens(clean, &suf);

    arr_reserve(attrs, clean->len);
    double s = 0.0;
    for (size_t k = 0; k < clean->len; ++k) {
        if (k > 0) s += pt_dist(clean->v[k - 1], clean->v[k]);
        double fs = path_taper_factor(opts.start.style, s, len_s, dup_eps, k == 0);
        double fe = path_taper_factor(
                opts.end.style, suf.v[k], len_e, dup_eps, k + 1 == clean->len);

        double w = 1.0;
        if (opts.start.style == path_end_triangle) w *= fs;
        if (opts.end.style == path_end_triangle) w *= fe;

        double af = 1.0;
        if (opts.start.style == path_end_fade) af *= fs;
        if (opts.end.style == path_end_fade) af *= fe;
        struct rgba col = (af < 1.0)
            ? make_rgba(255, 255, 255, (uint8_t) llround(af * 255.0))
            : rgba_nil();

        arr_push(attrs, (struct path_taper_attr) { .w = w, .col = col });
    }
    return true;
}


// -----------------------------------------------------------------------------
// segment quad setup & square caps
// -----------------------------------------------------------------------------

// Builds initial unjoined per-segment quads with left normal n_left = (dy, -dx)/len
// and cumulative arc-length repeating UVs (u = s / tile_len along centerline).
// See algos/paths.html (3. End Caps, Closed Loops & Arc-Length Repeating UVs).
static bool path_extrude_build_segs(
        struct path_extrude_ctx *ctx,
        const struct pt *pts, const uint32_t *src_ix, size_t n, bool closed,
        const struct path_taper_attr *attrs,
        path_seg_arr *segs)
{
    size_t seg_count = closed ? n : n - 1;
    arr_reserve(segs, seg_count);

    double s_acc = 0.0;
    for (size_t i = 0; i < seg_count; ++i) {
        size_t j = (i + 1) % n;
        struct pt a = pts[i];
        struct pt b = pts[j];
        double seg_len = pt_dist(a, b);
        if (!f64_is_pos(seg_len)) return false;

        double s_next = s_acc + seg_len;
        if (!isfinite(s_next)) return false;

        struct pt dir = pt_norm(pt_sub(b, a));
        struct pt norm = pt_perp_left(dir);
        double u0 = s_acc / ctx->tile_len;
        double u1 = s_next / ctx->tile_len;
        if (!isfinite((float) u0) || !isfinite((float) u1)) return false;

        struct path_taper_attr a0 = attrs
            ? attrs[i] : (struct path_taper_attr) { .w = 1.0, .col = rgba_nil() };
        struct path_taper_attr a1 = attrs
            ? attrs[j] : (struct path_taper_attr) { .w = 1.0, .col = rgba_nil() };

        struct pt sl = (a0.w == 0.0) ? a : pt_madd(a, norm, ctx->off.l * a0.w);
        struct pt sr = (a0.w == 0.0) ? a : pt_madd(a, norm, ctx->off.r * a0.w);
        struct pt el = (a1.w == 0.0) ? b : pt_madd(b, norm, ctx->off.l * a1.w);
        struct pt er = (a1.w == 0.0) ? b : pt_madd(b, norm, ctx->off.r * a1.w);

        arr_push(segs, (struct path_seg) {
            .dir = dir, .norm = norm,
            .len = seg_len,
            .src_seg = src_ix ? src_ix[i] : (uint32_t) i,
            .start = {
                .p = a, .u = u0, .w = a0.w, .col = a0.col,
                .l = { .p = sl, .budget = seg_len, .v = 0.0f, .edge = -1.0f },
                .r = { .p = sr, .budget = seg_len, .v = 1.0f, .edge = +1.0f },
            },
            .end = {
                .p = b, .u = u1, .w = a1.w, .col = a1.col,
                .l = { .p = el, .budget = seg_len, .v = 0.0f, .edge = -1.0f },
                .r = { .p = er, .budget = seg_len, .v = 1.0f, .edge = +1.0f },
            },
        });
        s_acc = s_next;
    }
    return true;
}

static void path_extrude_apply_square_caps(
        const struct path_extrude_ctx *ctx, struct path_seg *segs, size_t seg_len)
{
    struct path_seg *first = &segs[0];
    struct path_seg *last = &segs[seg_len - 1];
    enum path_cap cap_s = (ctx->style.start != path_end_none) ? path_cap_butt : ctx->cap;
    enum path_cap cap_e = (ctx->style.end != path_end_none) ? path_cap_butt : ctx->cap;

    double hw = 0.5 * ctx->width;
    double du = hw / ctx->tile_len;
    if (cap_s == path_cap_square) {
        first->start.l.p = pt_madd(first->start.l.p, first->dir, -hw);
        first->start.r.p = pt_madd(first->start.r.p, first->dir, -hw);
        first->start.u -= du;
    }
    if (cap_e == path_cap_square) {
        last->end.l.p = pt_madd(last->end.l.p, last->dir, +hw);
        last->end.r.p = pt_madd(last->end.r.p, last->dir, +hw);
        last->end.u += du;
    }
}
