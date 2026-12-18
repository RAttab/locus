/* curve_edit.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void map_curve_promote_cubic(struct map_curve *c, size_t seg_ix)
{
    size_t n = c->pts.len;
    struct pt p0 = c->pts.v[seg_ix].pos;
    struct pt p3 = c->pts.v[(seg_ix + 1) % n].pos;
    struct map_curve_seg *seg = &c->segs.v[seg_ix];

    if (seg->kind == map_seg_cubic) return;
    if (seg->kind == map_seg_quad) {
        struct pt q1 = seg->c1;
        *seg = (struct map_curve_seg) {
            .kind = map_seg_cubic,
            .c1 = pt_lerp(p0, q1, 2.0 / 3.0),
            .c2 = pt_lerp(p3, q1, 2.0 / 3.0),
        };
        return;
    }

    *seg = (struct map_curve_seg) {
        .kind = map_seg_cubic,
        .c1 = pt_lerp(p0, p3, 1.0 / 3.0),
        .c2 = pt_lerp(p0, p3, 2.0 / 3.0),
    };
}

static void map_curve_clear_seg_fillets(struct map_curve *c, size_t seg_ix)
{
    size_t n = c->pts.len;
    c->pts.v[seg_ix].fillet = 0.0;
    c->pts.v[(seg_ix + 1) % n].fillet = 0.0;
}

static void map_curve_smooth_enable(struct map_curve *c, size_t vert_ix)
{
    size_t n = c->pts.len;
    bool has_prev = c->closed || vert_ix > 0;
    bool has_next = c->closed || vert_ix + 1 < n;
    size_t prev_seg = (vert_ix + n - 1) % n;
    size_t next_seg = vert_ix;
    struct map_curve_pt *pt = &c->pts.v[vert_ix];

    pt->smooth = true;
    pt->fillet = 0.0;

    if (has_prev && has_next) {
        struct pt p_prev = c->pts.v[prev_seg].pos;
        struct pt p_next = c->pts.v[(vert_ix + 1) % n].pos;
        struct pt dir = pt_norm(pt_sub(p_next, p_prev));
        if (pt_is_nil(dir)) dir = pt_norm(pt_sub(pt->pos, p_prev));
        if (pt_is_nil(dir)) dir = make_pt(1.0, 0.0);

        double l_in = pt_dist(p_prev, pt->pos);
        double l_out = pt_dist(pt->pos, p_next);
        map_curve_promote_cubic(c, prev_seg);
        map_curve_promote_cubic(c, next_seg);
        c->segs.v[prev_seg].c2 = pt_madd(pt->pos, dir, -l_in / 3.0);
        c->segs.v[next_seg].c1 = pt_madd(pt->pos, dir, l_out / 3.0);
        return;
    }

    if (has_next) map_curve_promote_cubic(c, next_seg);
    if (has_prev) map_curve_promote_cubic(c, prev_seg);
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
    if (!closed || c->segs.v[last].kind > map_seg_cubic)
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
    struct pt mid = pt_lerp(p0, p1, t);
    struct map_curve_seg left = { .kind = map_seg_line };
    struct map_curve_seg right = { .kind = map_seg_line };

    if (!c->catmull_rom) {
        switch (seg.kind)
        {
        case map_seg_line: { break; }
        case map_seg_bulge: {
            double ba = 0.0, bb = 0.0;
            curve_bulge_split(p0, p1, seg.bulge, t, &mid, &ba, &bb);
            left = (fabs(ba) < 1e-6)
                ? (struct map_curve_seg) { .kind = map_seg_line }
                : (struct map_curve_seg) { .kind = map_seg_bulge, .bulge = ba };
            right = (fabs(bb) < 1e-6)
                ? (struct map_curve_seg) { .kind = map_seg_line }
                : (struct map_curve_seg) { .kind = map_seg_bulge, .bulge = bb };
            break;
        }
        case map_seg_quad: {
            struct pt a1 = {0}, b1 = {0};
            curve_quad_split(p0, seg.c1, p1, t, &a1, &mid, &b1);
            left = (struct map_curve_seg) { .kind = map_seg_quad, .c1 = a1 };
            right = (struct map_curve_seg) { .kind = map_seg_quad, .c1 = b1 };
            break;
        }
        case map_seg_cubic: {
            struct pt a1 = {0}, a2 = {0}, b1 = {0}, b2 = {0};
            curve_cubic_split(p0, seg.c1, seg.c2, p1, t, &a1, &a2, &mid, &b1, &b2);
            left = (struct map_curve_seg) { .kind = map_seg_cubic, .c1 = a1, .c2 = a2 };
            right = (struct map_curve_seg) { .kind = map_seg_cubic, .c1 = b1, .c2 = b2 };
            break;
        }
        default: { assert(false); }
        }
    }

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
    if (c->pts.v[vert_ix].smooth) map_curve_smooth_disable(c, vert_ix);
    else map_curve_smooth_enable(c, vert_ix);
    return true;
}

void map_curve_move_vert(struct map_curve *c, size_t vert_ix, struct pt pos)
{
    if (!map_curve_valid(c) || vert_ix >= c->pts.len || !pt_finite(pos))
        return;

    struct pt delta = pt_sub(pos, c->pts.v[vert_ix].pos);
    struct pt half = pt_scale(delta, 0.5);
    c->pts.v[vert_ix].pos = pos;

    size_t n = c->pts.len;
    if (c->closed || vert_ix + 1 < n) {
        struct map_curve_seg *out_s = &c->segs.v[vert_ix];
        if (out_s->kind == map_seg_cubic) out_s->c1 = pt_add(out_s->c1, delta);
        else if (out_s->kind == map_seg_quad) out_s->c1 = pt_add(out_s->c1, half);
    }

    if (c->closed || vert_ix > 0) {
        struct map_curve_seg *in_s = &c->segs.v[(vert_ix + n - 1) % n];
        if (in_s->kind == map_seg_cubic) in_s->c2 = pt_add(in_s->c2, delta);
        else if (in_s->kind == map_seg_quad) in_s->c1 = pt_add(in_s->c1, half);
    }
}

void map_curve_move_handle(
        struct map_curve *c, uint32_t seg_ix, uint8_t handle_ix,
        struct pt pos, bool keep_smooth)
{
    if (!map_curve_valid(c) || !pt_finite(pos)) return;
    if (seg_ix >= map_curve_seg_count(c) || (handle_ix != 1 && handle_ix != 2))
        return;

    size_t n = c->pts.len;
    struct map_curve_seg *seg = &c->segs.v[seg_ix];
    if (handle_ix == 1) {
        if (seg->kind != map_seg_quad) map_curve_promote_cubic(c, seg_ix);
        seg->c1 = pos;
    }
    else {
        map_curve_promote_cubic(c, seg_ix);
        seg->c2 = pos;
    }
    map_curve_clear_seg_fillets(c, seg_ix);

    size_t v_ix = (handle_ix == 1) ? seg_ix : ((seg_ix + 1) % n);
    if (!keep_smooth) {
        c->pts.v[v_ix].smooth = false;
        return;
    }
    if (!c->pts.v[v_ix].smooth) return;

    bool has_opp = (handle_ix == 1) ? (c->closed || v_ix > 0) : (c->closed || v_ix + 1 < n);
    if (!has_opp) return;

    size_t opp_ix = (handle_ix == 1) ? ((v_ix + n - 1) % n) : v_ix;
    struct map_curve_seg *opp = &c->segs.v[opp_ix];
    if (opp->kind != map_seg_cubic) return;

    struct pt anchor = c->pts.v[v_ix].pos;
    struct pt dir = pt_norm(pt_sub(pos, anchor));
    if (pt_is_nil(dir)) return;

    struct pt *opp_h = (handle_ix == 1) ? &opp->c2 : &opp->c1;
    double opp_len = pt_dist(anchor, *opp_h);
    if (opp_len > 1e-12) *opp_h = pt_madd(anchor, dir, -opp_len);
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

    map_curve_promote_cubic(c, seg_ix);
    struct map_curve_seg *seg = &c->segs.v[seg_ix];
    double u = 1.0 - tc;
    double u2 = u * u;
    double t2 = tc * tc;
    struct pt cur = make_pt(
            u2 * u * p0.x + 3.0 * u2 * tc * seg->c1.x +
                3.0 * u * t2 * seg->c2.x + t2 * tc * p3.x,
            u2 * u * p0.y + 3.0 * u2 * tc * seg->c1.y +
                3.0 * u * t2 * seg->c2.y + t2 * tc * p3.y);

    // Proportional Bernstein solve: C1' = C1 + alpha*(1-t)*delta, C2' = C2 + alpha*t*delta
    // guarantees B'(t) == target while pulling the nearer handle harder off-center.
    struct pt delta = pt_sub(target, cur);
    double denom = 3.0 * tc * u * (u2 + t2);
    double alpha = 1.0 / denom;
    seg->c1 = pt_madd(seg->c1, delta, alpha * u);
    seg->c2 = pt_madd(seg->c2, delta, alpha * tc);
    map_curve_clear_seg_fillets(c, seg_ix);
}

void map_curve_reset_seg(struct map_curve *c, uint32_t seg_ix)
{
    if (!c || seg_ix >= map_curve_seg_count(c)) return;
    c->segs.v[seg_ix] = (struct map_curve_seg) { .kind = map_seg_line };
}
