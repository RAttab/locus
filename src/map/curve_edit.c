/* curve_edit.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static bool map_curve_promote_cubic_into(
        const struct map_curve *c, size_t seg_ix, struct map_curve_seg *out)
{
    size_t n = c->pts.len;
    struct pt p0 = c->pts.v[seg_ix].pos;
    struct pt p3 = c->pts.v[(seg_ix + 1) % n].pos;
    struct map_curve_seg seg = c->segs.v[seg_ix];

    if (seg.kind == map_seg_cubic) {
        *out = seg;
        return pt_finite(out->c1) && pt_finite(out->c2);
    }
    if (seg.kind == map_seg_quad) {
        struct pt q1 = seg.c1;
        *out = (struct map_curve_seg) {
            .kind = map_seg_cubic,
            .c1 = map_curve_lerp_safe(p0, q1, 2.0 / 3.0),
            .c2 = map_curve_lerp_safe(p3, q1, 2.0 / 3.0),
        };
        return pt_finite(out->c1) && pt_finite(out->c2);
    }

    *out = (struct map_curve_seg) {
        .kind = map_seg_cubic,
        .c1 = map_curve_lerp_safe(p0, p3, 1.0 / 3.0),
        .c2 = map_curve_lerp_safe(p0, p3, 2.0 / 3.0),
    };
    return pt_finite(out->c1) && pt_finite(out->c2);
}

static void map_curve_clear_seg_fillets(struct map_curve *c, size_t seg_ix)
{
    size_t n = c->pts.len;
    c->pts.v[seg_ix].fillet = 0.0;
    c->pts.v[(seg_ix + 1) % n].fillet = 0.0;
}

static bool map_curve_smooth_enable(struct map_curve *c, size_t vert_ix)
{
    size_t n = c->pts.len;
    bool has_prev = c->closed || vert_ix > 0;
    bool has_next = c->closed || vert_ix + 1 < n;
    size_t prev_seg = (vert_ix + n - 1) % n;
    size_t next_seg = vert_ix;
    struct map_curve_pt *pt = &c->pts.v[vert_ix];

    if (has_prev && has_next) {
        struct pt p_prev = c->pts.v[prev_seg].pos;
        struct pt p_next = c->pts.v[(vert_ix + 1) % n].pos;
        struct pt dir = pt_norm(pt_sub(pt_scale(p_next, 0.5), pt_scale(p_prev, 0.5)));
        if (pt_is_nil(dir)) dir = pt_norm(pt_sub(pt_scale(pt->pos, 0.5), pt_scale(p_prev, 0.5)));
        if (pt_is_nil(dir)) dir = make_pt(1.0, 0.0);

        double l_in = pt_dist(p_prev, pt->pos);
        double l_out = pt_dist(pt->pos, p_next);
        if (!isfinite(l_in) || !isfinite(l_out)) return false;

        struct map_curve_seg next_prev = {0};
        struct map_curve_seg next_curr = {0};
        if (!map_curve_promote_cubic_into(c, prev_seg, &next_prev) ||
            !map_curve_promote_cubic_into(c, next_seg, &next_curr))
            return false;

        next_prev.c2 = pt_madd(pt->pos, dir, -l_in / 3.0);
        next_curr.c1 = pt_madd(pt->pos, dir, l_out / 3.0);
        if (!pt_finite(next_prev.c2) || !pt_finite(next_curr.c1)) return false;

        pt->smooth = true;
        pt->fillet = 0.0;
        c->segs.v[prev_seg] = next_prev;
        c->segs.v[next_seg] = next_curr;
        return true;
    }

    struct map_curve_seg promoted = {0};
    if (has_next) {
        if (!map_curve_promote_cubic_into(c, next_seg, &promoted)) return false;
        c->segs.v[next_seg] = promoted;
    }
    if (has_prev) {
        if (!map_curve_promote_cubic_into(c, prev_seg, &promoted)) return false;
        c->segs.v[prev_seg] = promoted;
    }
    pt->smooth = true;
    pt->fillet = 0.0;
    return true;
}

static void map_curve_smooth_disable(struct map_curve *c, size_t vert_ix)
{
    size_t n = c->pts.len;
    bool has_prev = c->closed || vert_ix > 0;
    bool has_next = c->closed || vert_ix + 1 < n;
    size_t prev_seg = (vert_ix + n - 1) % n;
    size_t next_seg = vert_ix;
    struct map_curve_pt *pt = &c->pts.v[vert_ix];

    pt->smooth = false;
    if (has_prev) {
        if (c->segs.v[prev_seg].kind == map_seg_cubic && c->pts.v[prev_seg].smooth)
            c->segs.v[prev_seg].c2 = pt->pos;
        else
            c->segs.v[prev_seg] = (struct map_curve_seg) { .kind = map_seg_line };
    }
    if (has_next) {
        size_t next_v = (vert_ix + 1) % n;
        if (c->segs.v[next_seg].kind == map_seg_cubic && c->pts.v[next_v].smooth)
            c->segs.v[next_seg].c1 = pt->pos;
        else
            c->segs.v[next_seg] = (struct map_curve_seg) { .kind = map_seg_line };
    }
}


// -----------------------------------------------------------------------------
// topology & mode
// -----------------------------------------------------------------------------

void map_curve_push(struct map_curve *c, struct pt pos)
{
    if (!c || !pt_finite(pos)) return;
    arr_push(&c->pts, ((struct map_curve_pt) { .pos = pos }));
    arr_push(&c->segs, ((struct map_curve_seg) { .kind = map_seg_line }));
}

bool map_curve_set_closed(struct map_curve *c, bool closed)
{
    if (!c || c->pts.len < 2 || c->segs.len != c->pts.len) return false;
    if (c->closed == closed) return true;

    c->closed = closed;
    size_t last = c->pts.len - 1;
    c->segs.v[last] = (struct map_curve_seg) { .kind = map_seg_line };
    return true;
}

bool map_curve_set_catmull(struct map_curve *c, bool catmull_rom)
{
    if (!map_curve_valid(c)) return false;
    c->catmull_rom = catmull_rom;
    return true;
}


// -----------------------------------------------------------------------------
// vertex & segment editing
// -----------------------------------------------------------------------------

bool map_curve_insert_vert(
        struct map_curve *c, uint32_t seg_ix, double seg_t, size_t *out_vert_ix)
{
    if (!map_curve_valid(c) || !isfinite(seg_t)) return false;
    size_t seg_count = map_curve_seg_count(c);
    if (seg_ix >= seg_count) return false;

    double t = locus_bound(seg_t, 0.0, 1.0);
    size_t n = c->pts.len;
    struct pt p0 = c->pts.v[seg_ix].pos;
    struct pt p1 = c->pts.v[(seg_ix + 1) % n].pos;
    struct map_curve_seg seg = c->segs.v[seg_ix];
    struct pt mid = map_curve_lerp_safe(p0, p1, t);
    struct map_curve_seg left = { .kind = map_seg_line };
    struct map_curve_seg right = { .kind = map_seg_line };

    if (!c->catmull_rom) {
        switch (seg.kind)
        {
        case map_seg_line: { break; }
        case map_seg_bulge: {
            struct curve_bulge_parts sp = {0};
            curve_bulge_split(p0, p1, seg.bulge, t, &sp);
            mid = sp.mid;
            if (!pt_finite(mid) || !isfinite(sp.a) || !isfinite(sp.b)) return false;
            left = (fabs(sp.a) < 1e-6)
                ? (struct map_curve_seg) { .kind = map_seg_line }
                : (struct map_curve_seg) { .kind = map_seg_bulge, .bulge = sp.a };
            right = (fabs(sp.b) < 1e-6)
                ? (struct map_curve_seg) { .kind = map_seg_line }
                : (struct map_curve_seg) { .kind = map_seg_bulge, .bulge = sp.b };
            break;
        }
        case map_seg_quad: {
            struct curve_quad_parts sp = {0};
            curve_quad_split(p0, seg.c1, p1, t, &sp);
            mid = sp.mid;
            if (!pt_finite(sp.a1) || !pt_finite(mid) || !pt_finite(sp.b1)) return false;
            left = (struct map_curve_seg) { .kind = map_seg_quad, .c1 = sp.a1 };
            right = (struct map_curve_seg) { .kind = map_seg_quad, .c1 = sp.b1 };
            break;
        }
        case map_seg_cubic: {
            struct curve_cubic_parts sp = {0};
            curve_cubic_split(p0, seg.c1, seg.c2, p1, t, &sp);
            mid = sp.mid;
            if (!pt_finite(sp.a1) || !pt_finite(sp.a2) || !pt_finite(mid) ||
                !pt_finite(sp.b1) || !pt_finite(sp.b2))
                return false;
            left = (struct map_curve_seg) { .kind = map_seg_cubic, .c1 = sp.a1, .c2 = sp.a2 };
            right = (struct map_curve_seg) { .kind = map_seg_cubic, .c1 = sp.b1, .c2 = sp.b2 };
            break;
        }
        default: { assert(false); }
        }
    }
    if (!pt_finite(mid)) return false;

    size_t ins_ix = (size_t) seg_ix + 1;
    c->segs.v[seg_ix] = left;
    arr_insert(&c->pts, ins_ix, ((struct map_curve_pt) { .pos = mid }));
    arr_insert(&c->segs, ins_ix, right);
    if (out_vert_ix) *out_vert_ix = ins_ix;
    return true;
}

bool map_curve_del_vert(struct map_curve *c, size_t vert_ix)
{
    if (!map_curve_valid(c) || vert_ix >= c->pts.len || c->pts.len <= 2)
        return false;

    size_t old_n = c->pts.len;
    bool open_first = !c->closed && vert_ix == 0;
    bool open_last = !c->closed && vert_ix + 1 == old_n;

    arr_erase(&c->pts, vert_ix);
    arr_erase(&c->segs, vert_ix);

    if (open_first) return true;
    if (open_last) {
        c->segs.v[c->segs.len - 1] = (struct map_curve_seg) { .kind = map_seg_line };
        return true;
    }

    size_t merged_ix = (vert_ix > 0) ? (vert_ix - 1) : (c->segs.len - 1);
    c->segs.v[merged_ix] = (struct map_curve_seg) { .kind = map_seg_line };
    return true;
}

bool map_curve_toggle_smooth(struct map_curve *c, size_t vert_ix)
{
    if (!map_curve_valid(c) || vert_ix >= c->pts.len) return false;
    if (c->pts.v[vert_ix].smooth) {
        map_curve_smooth_disable(c, vert_ix);
        return true;
    }
    return map_curve_smooth_enable(c, vert_ix);
}

void map_curve_move_vert(struct map_curve *c, size_t vert_ix, struct pt pos)
{
    if (!map_curve_valid(c) || vert_ix >= c->pts.len || !pt_finite(pos))
        return;

    struct pt delta = pt_sub(pos, c->pts.v[vert_ix].pos);
    struct pt half = pt_scale(delta, 0.5);
    if (!pt_finite(delta) || !pt_finite(half)) return;

    size_t n = c->pts.len;
    bool has_out = c->closed || vert_ix + 1 < n;
    bool has_in = c->closed || vert_ix > 0;
    struct pt new_out = {0};
    struct pt new_in = {0};

    if (has_out) {
        const struct map_curve_seg *out_s = &c->segs.v[vert_ix];
        if (out_s->kind == map_seg_cubic) {
            new_out = pt_add(out_s->c1, delta);
            if (!pt_finite(new_out)) return;
        }
        else if (out_s->kind == map_seg_quad) {
            new_out = pt_add(out_s->c1, half);
            if (!pt_finite(new_out)) return;
        }
    }

    if (has_in) {
        const struct map_curve_seg *in_s = &c->segs.v[(vert_ix + n - 1) % n];
        if (in_s->kind == map_seg_cubic) {
            new_in = pt_add(in_s->c2, delta);
            if (!pt_finite(new_in)) return;
        }
        else if (in_s->kind == map_seg_quad) {
            new_in = pt_add(in_s->c1, half);
            if (!pt_finite(new_in)) return;
        }
    }

    c->pts.v[vert_ix].pos = pos;
    if (has_out) {
        struct map_curve_seg *out_s = &c->segs.v[vert_ix];
        if (out_s->kind == map_seg_cubic) out_s->c1 = new_out;
        else if (out_s->kind == map_seg_quad) out_s->c1 = new_out;
    }
    if (has_in) {
        struct map_curve_seg *in_s = &c->segs.v[(vert_ix + n - 1) % n];
        if (in_s->kind == map_seg_cubic) in_s->c2 = new_in;
        else if (in_s->kind == map_seg_quad) in_s->c1 = new_in;
    }
}

struct map_curve_opp_handle {
    bool ok;
    bool update;
    size_t ix;
    struct pt pos;
};

static struct map_curve_opp_handle map_curve_calc_opp_handle(
        const struct map_curve *c, size_t v_ix, uint8_t handle_ix, struct pt pos)
{
    struct map_curve_opp_handle r = { .ok = true };
    if (!c->pts.v[v_ix].smooth) return r;

    size_t n = c->pts.len;
    bool has_opp = (handle_ix == 1)
        ? (c->closed || v_ix > 0) : (c->closed || v_ix + 1 < n);
    if (!has_opp) return r;

    size_t opp_ix = (handle_ix == 1) ? ((v_ix + n - 1) % n) : v_ix;
    const struct map_curve_seg *opp = &c->segs.v[opp_ix];
    if (opp->kind != map_seg_cubic) return r;

    struct pt anchor = c->pts.v[v_ix].pos;
    struct pt dir = pt_norm(pt_sub(pt_scale(pos, 0.5), pt_scale(anchor, 0.5)));
    struct pt opp_h = (handle_ix == 1) ? opp->c2 : opp->c1;
    double opp_len = pt_dist(anchor, opp_h);
    if (pt_is_nil(dir) || !isfinite(opp_len) || opp_len <= 1e-12) return r;

    struct pt opp_pos = pt_madd(anchor, dir, -opp_len);
    if (!pt_finite(opp_pos)) return (struct map_curve_opp_handle) { .ok = false };

    return (struct map_curve_opp_handle) {
        .ok = true, .update = true, .ix = opp_ix, .pos = opp_pos,
    };
}

void map_curve_move_handle(
        struct map_curve *c, uint32_t seg_ix, uint8_t handle_ix,
        struct pt pos, bool keep_smooth)
{
    if (!map_curve_valid(c) || !pt_finite(pos)) return;
    if (seg_ix >= map_curve_seg_count(c) || (handle_ix != 1 && handle_ix != 2))
        return;

    size_t n = c->pts.len;
    struct map_curve_seg next_seg = c->segs.v[seg_ix];
    if (handle_ix == 1) {
        if (next_seg.kind != map_seg_quad &&
            !map_curve_promote_cubic_into(c, seg_ix, &next_seg))
            return;
        next_seg.c1 = pos;
    }
    else {
        if (!map_curve_promote_cubic_into(c, seg_ix, &next_seg)) return;
        next_seg.c2 = pos;
    }

    size_t v_ix = (handle_ix == 1) ? seg_ix : ((seg_ix + 1) % n);
    struct map_curve_opp_handle opp = { .ok = true };
    if (keep_smooth) {
        opp = map_curve_calc_opp_handle(c, v_ix, handle_ix, pos);
        if (!opp.ok) return;
    }

    c->segs.v[seg_ix] = next_seg;
    map_curve_clear_seg_fillets(c, seg_ix);
    if (!keep_smooth) c->pts.v[v_ix].smooth = false;
    else if (opp.update) {
        if (handle_ix == 1) c->segs.v[opp.ix].c2 = opp.pos;
        else c->segs.v[opp.ix].c1 = opp.pos;
    }
}

void map_curve_set_fillet(struct map_curve *c, size_t vert_ix, double r)
{
    if (!c || vert_ix >= c->pts.len || !isfinite(r)) return;
    c->pts.v[vert_ix].fillet = fmax(0.0, r);
}

void map_curve_set_bulge(struct map_curve *c, uint32_t seg_ix, double bulge)
{
    if (!c || seg_ix >= map_curve_seg_count(c) || !isfinite(bulge)) return;
    if (fabs(bulge) < 1e-6) {
        map_curve_reset_seg(c, seg_ix);
        return;
    }

    c->segs.v[seg_ix] = (struct map_curve_seg) {
        .kind = map_seg_bulge,
        .bulge = bulge,
    };
    map_curve_clear_seg_fillets(c, seg_ix);
}

void map_curve_bend_cubic(
        struct map_curve *c, uint32_t seg_ix, double t, struct pt target)
{
    if (!map_curve_valid(c) || !isfinite(t) || !pt_finite(target)) return;
    if (seg_ix >= map_curve_seg_count(c)) return;

    double tc = locus_bound(t, 0.15, 0.85);
    size_t n = c->pts.len;
    struct pt p0 = c->pts.v[seg_ix].pos;
    struct pt p3 = c->pts.v[(seg_ix + 1) % n].pos;

    struct map_curve_seg next_seg = {0};
    if (!map_curve_promote_cubic_into(c, seg_ix, &next_seg)) return;

    double u = 1.0 - tc;
    double u2 = u * u;
    double t2 = tc * tc;
    struct pt cur = make_pt(
            u2 * u * p0.x + 3.0 * u2 * tc * next_seg.c1.x +
                3.0 * u * t2 * next_seg.c2.x + t2 * tc * p3.x,
            u2 * u * p0.y + 3.0 * u2 * tc * next_seg.c1.y +
                3.0 * u * t2 * next_seg.c2.y + t2 * tc * p3.y);
    if (!pt_finite(cur)) return;

    // Proportional Bernstein solve: C1' = C1 + alpha*(1-t)*delta, C2' = C2 + alpha*t*delta
    // guarantees B'(t) == target while pulling the nearer handle harder off-center.
    struct pt delta = pt_sub(target, cur);
    if (!pt_finite(delta)) return;
    double denom = 3.0 * tc * u * (u2 + t2);
    double alpha = 1.0 / denom;
    struct pt c1 = pt_madd(next_seg.c1, delta, alpha * u);
    struct pt c2 = pt_madd(next_seg.c2, delta, alpha * tc);
    if (!pt_finite(c1) || !pt_finite(c2)) return;

    next_seg.c1 = c1;
    next_seg.c2 = c2;
    c->segs.v[seg_ix] = next_seg;
    map_curve_clear_seg_fillets(c, seg_ix);
}

void map_curve_reset_seg(struct map_curve *c, uint32_t seg_ix)
{
    if (!c || seg_ix >= map_curve_seg_count(c)) return;
    c->segs.v[seg_ix] = (struct map_curve_seg) { .kind = map_seg_line };
}

static bool map_curve_pt_transform(
        struct pt *p, struct pt pivot, double ca, double sa, bool rot, double scale)
{
    struct pt rel = pt_sub(*p, pivot);
    if (!pt_finite(rel)) return false;
    if (rot) rel = pt_rot(rel, ca, sa);
    struct pt next = pt_madd(pivot, rel, scale);
    if (!pt_finite(next)) return false;
    *p = next;
    return true;
}

bool map_curve_transform(
        struct map_curve *c, struct pt pivot, double d_angle, double scale_factor)
{
    if (!map_curve_valid(c) || !pt_finite(pivot) ||
        !isfinite(d_angle) || !f64_is_pos(scale_factor))
        return false;
    if (d_angle == 0.0 && scale_factor == 1.0) return true;

    bool rot = (d_angle != 0.0);
    double ca = rot ? cos(d_angle) : 1.0;
    double sa = rot ? sin(d_angle) : 0.0;

    locus_cleanup(map_curve_free) struct map_curve copy = map_curve_clone(c);
    for (size_t i = 0; i < copy.pts.len; ++i) {
        if (!map_curve_pt_transform(&copy.pts.v[i].pos, pivot, ca, sa, rot, scale_factor))
            return false;
        if (copy.pts.v[i].fillet > 0.0) {
            double nf = copy.pts.v[i].fillet * scale_factor;
            if (!isfinite(nf) || nf < 0.0) return false;
            copy.pts.v[i].fillet = nf;
        }
    }

    size_t seg_count = map_curve_seg_count(&copy);
    for (size_t i = 0; i < seg_count; ++i) {
        struct map_curve_seg *s = &copy.segs.v[i];
        if ((s->kind == map_seg_quad || s->kind == map_seg_cubic) &&
            !map_curve_pt_transform(&s->c1, pivot, ca, sa, rot, scale_factor))
            return false;
        if (s->kind == map_seg_cubic &&
            !map_curve_pt_transform(&s->c2, pivot, ca, sa, rot, scale_factor))
            return false;
    }

    map_curve_free(c);
    *c = copy;
    copy = (struct map_curve) {0};
    return true;
}

static struct pt map_curve_flip_pt(
        struct pt p, struct pt origin, bool flip_x, bool flip_y)
{
    double x = p.x;
    if (flip_x) {
        double dx = p.x - origin.x;
        x = isfinite(dx) ? (origin.x - dx) : NAN;
    }
    double y = p.y;
    if (flip_y) {
        double dy = p.y - origin.y;
        y = isfinite(dy) ? (origin.y - dy) : NAN;
    }
    return make_pt(x, y);
}

bool map_curve_flip(
        struct map_curve *c, struct pt origin, bool flip_x, bool flip_y)
{
    if (!map_curve_valid(c) || !pt_finite(origin)) return false;
    if (!flip_x && !flip_y) return true;

    locus_cleanup(map_curve_free) struct map_curve copy = map_curve_clone(c);
    for (size_t i = 0; i < copy.pts.len; ++i) {
        struct pt p = map_curve_flip_pt(copy.pts.v[i].pos, origin, flip_x, flip_y);
        if (!pt_finite(p)) return false;
        copy.pts.v[i].pos = p;
    }

    bool flip_odd = (flip_x != flip_y);
    size_t seg_count = map_curve_seg_count(&copy);
    for (size_t i = 0; i < seg_count; ++i) {
        struct map_curve_seg *s = &copy.segs.v[i];
        if (s->kind == map_seg_bulge && flip_odd)
            s->bulge = -s->bulge;
        if (s->kind == map_seg_quad || s->kind == map_seg_cubic) {
            struct pt c1 = map_curve_flip_pt(s->c1, origin, flip_x, flip_y);
            if (!pt_finite(c1)) return false;
            s->c1 = c1;
        }
        if (s->kind == map_seg_cubic) {
            struct pt c2 = map_curve_flip_pt(s->c2, origin, flip_x, flip_y);
            if (!pt_finite(c2)) return false;
            s->c2 = c2;
        }
    }

    map_curve_free(c);
    *c = copy;
    copy = (struct map_curve) {0};
    return true;
}

struct map_curve map_curve_reverse(const struct map_curve *src)
{
    assert(src);
    size_t n = src->pts.len;
    if (n <= 1) return map_curve_clone(src);

    size_t seg_n = map_curve_seg_count(src);
    struct map_curve dst = {
        .closed = src->closed,
        .catmull_rom = src->catmull_rom,
    };
    arr_resize(&dst.pts, n);
    arr_resize(&dst.segs, n);

    for (size_t k = 0; k < n; ++k)
        dst.pts.v[k] = src->pts.v[n - 1 - k];

    for (size_t k = 0; k < seg_n; ++k) {
        size_t s = src->closed ? ((n - 2 - k + n) % n) : (seg_n - 1 - k);
        struct map_curve_seg seg = src->segs.v[s];
        if (seg.kind == map_seg_bulge) {
            seg.bulge = -seg.bulge;
        }
        else if (seg.kind == map_seg_cubic) {
            struct pt tmp = seg.c1;
            seg.c1 = seg.c2;
            seg.c2 = tmp;
        }
        dst.segs.v[k] = seg;
    }
    return dst;
}
