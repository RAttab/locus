/* area_bool.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers: curve orientation & component partitioning
// -----------------------------------------------------------------------------

struct map_area_bool_comp
{
    size_t outer_ix;
    arr(size_t) ring_ixs;
    struct bbox bounds;
    struct poly poly;
    bool touches;
    bool touched;
};
typedef arr(struct map_area_bool_comp) map_area_bool_comp_arr;

typedef arr(uint32_t) map_area_bool_u32_arr;

struct map_area_bool_lineage
{
    uint32_t new_id;
    bool is_hole;
    struct { map_area_bool_u32_arr perim, surf; } src;
};
typedef arr(struct map_area_bool_lineage) map_area_bool_lineage_arr;

static void map_area_bool_comp_free(struct map_area_bool_comp *c)
{
    arr_free(&c->ring_ixs);
    poly_free(&c->poly);
}

static void map_area_bool_comps_free(map_area_bool_comp_arr *comps)
{
    for (size_t i = 0; i < comps->len; ++i)
        map_area_bool_comp_free(&comps->v[i]);
    arr_free(comps);
}

static void map_area_bool_lineage_free(map_area_bool_lineage_arr *lineage)
{
    for (size_t i = 0; i < lineage->len; ++i) {
        arr_free(&lineage->v[i].src.perim);
        arr_free(&lineage->v[i].src.surf);
    }
    arr_free(lineage);
}

static bool map_area_u32_in(const uint32_t *ids, size_t len, uint32_t id)
{
    for (size_t i = 0; i < len; ++i) {
        if (ids[i] == id) return true;
    }
    return false;
}

static bool map_area_any_u32_in(
        const uint32_t *a, size_t a_len,
        const uint32_t *b, size_t b_len)
{
    for (size_t i = 0; i < a_len; ++i) {
        if (map_area_u32_in(b, b_len, a[i])) return true;
    }
    return false;
}

static void map_area_u32_push_uniq(map_area_bool_u32_arr *dst, uint32_t id)
{
    if (!map_area_u32_in(dst->v, dst->len, id))
        arr_push(dst, id);
}

static struct map_curve map_area_curve_orient(const struct map_curve *src, bool want_cw, bool is_cw)
{
    if (is_cw == want_cw) return map_curve_clone(src);

    size_t n = src->pts.len;
    struct map_curve dst = {
        .closed = true,
        .catmull_rom = src->catmull_rom,
    };
    arr_resize(&dst.pts, n);
    arr_resize(&dst.segs, n);

    for (size_t k = 0; k < n; ++k) {
        dst.pts.v[k] = src->pts.v[n - 1 - k];
        size_t s = (n - 2 - k + n) % n;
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

static bool map_area_bool_build_comps(
        const struct map_area_geom *geom, map_area_bool_comp_arr *comps)
{
    for (size_t i = 0; i < geom->rings.len; ++i) {
        const struct map_area_ring_geom *rg = &geom->rings.v[i];
        if (rg->is_hole) continue;

        struct map_area_bool_comp c = {
            .outer_ix = i,
            .bounds = rg->flat.bounds,
        };
        arr_push(&c.ring_ixs, i);
        if (rg->flat.pts.len >= 3)
            poly_add_ring(&c.poly, rg->flat.pts.v, rg->flat.pts.len, poly_ring_outer);

        for (size_t h = 0; h < geom->rings.len; ++h) {
            const struct map_area_ring_geom *hg = &geom->rings.v[h];
            if (!hg->is_hole || hg->parent_ix != i) continue;
            arr_push(&c.ring_ixs, h);
            c.bounds = bbox_union(c.bounds, hg->flat.bounds);
            if (hg->flat.pts.len >= 3)
                poly_add_ring(&c.poly, hg->flat.pts.v, hg->flat.pts.len, poly_ring_hole);
        }
        arr_push(comps, c);
    }

    if (!comps->len) return false;

    for (size_t h = 0; h < geom->rings.len; ++h) {
        const struct map_area_ring_geom *hg = &geom->rings.v[h];
        if (!hg->is_hole || hg->parent_ix != poly_ring_nil) continue;
        struct map_area_bool_comp *c = &comps->v[0];
        arr_push(&c->ring_ixs, h);
        c->bounds = bbox_union(c->bounds, hg->flat.bounds);
        if (hg->flat.pts.len >= 3)
            poly_add_ring(&c->poly, hg->flat.pts.v, hg->flat.pts.len, poly_ring_hole);
    }
    return true;
}

static bool map_area_flat_intersects_poly(
        const struct map_curve_flat *fa,
        const struct poly *p,
        const poly_ring_meta_arr *meta)
{
    size_t na = fa->edge.seg.len;
    if (!na || !p->rings.len) return false;

    for (size_t r = 0; r < p->rings.len; ++r) {
        struct poly_ring ring = p->rings.v[r];
        if (ring.len < 3) continue;
        if (r < meta->len && meta->v[r].valid &&
            !bbox_intersects(fa->bounds, meta->v[r].bounds))
            continue;

        const struct pt *b_pts = p->verts.v + ring.off;
        for (size_t ea = 0; ea < na; ++ea) {
            struct pt a0 = fa->pts.v[ea];
            struct pt a1 = fa->pts.v[(ea + 1) % fa->pts.len];
            struct bbox ab = bbox_expand(bbox_from_pt(a0), a1);
            if (r < meta->len && meta->v[r].valid &&
                !bbox_intersects(ab, meta->v[r].bounds))
                continue;

            for (uint32_t eb = 0; eb < ring.len; ++eb) {
                struct pt b0 = b_pts[eb];
                struct pt b1 = b_pts[(eb + 1) % ring.len];
                if (!bbox_intersects(ab, bbox_expand(bbox_from_pt(b0), b1))) continue;
                if (geom_segs_intersect(a0, a1, b0, b1)) return true;
            }
        }
    }
    return false;
}

static bool map_area_bool_mark_touched(
        const struct map_area_geom *src_geom,
        const struct poly *op_poly,
        const poly_ring_meta_arr *op_meta,
        struct bbox op_bounds,
        map_area_bool_comp_arr *comps)
{
    locus_cleanup(poly_free) struct poly isect = {0};
    for (size_t i = 0; i < comps->len; ++i) {
        struct map_area_bool_comp *c = &comps->v[i];
        if (!bbox_intersects(c->bounds, op_bounds)) continue;

        for (size_t k = 0; k < c->ring_ixs.len; ++k) {
            const struct map_area_ring_geom *rg = &src_geom->rings.v[c->ring_ixs.v[k]];
            if (map_area_flat_intersects_poly(&rg->flat, op_poly, op_meta)) {
                c->touches = true;
                break;
            }
        }

        if (!poly_bool(&c->poly, op_poly, poly_bool_intersect, &isect))
            return false;
        c->touched = c->touches || (isect.rings.len > 0);
    }
    return true;
}


// -----------------------------------------------------------------------------
// ring emission, pick inheritance, & portal preservation
// -----------------------------------------------------------------------------

static constexpr double map_area_bool_match_eps = 1e-4;
static constexpr double map_area_bool_match_eps2 = map_area_bool_match_eps * map_area_bool_match_eps;

static double map_area_pts_boundary_dist2(const struct pt *pts, size_t n, struct pt p)
{
    double best = INFINITY;
    for (size_t i = 0; i < n; ++i) {
        double d2 = geom_pt_seg_dist2(p, pts[i], pts[(i + 1) % n]);
        if (d2 < best) best = d2;
        if (best <= 1e-18) return 0.0;
    }
    return best;
}

static bool map_area_ring_matches_src(
        const struct pt *cand_pts, size_t cand_n, bool cand_hole,
        struct bbox cand_bb, double cand_abs_area,
        const struct map_area_geom *src_geom, size_t src_rx)
{
    const struct map_area_ring_geom *rg = &src_geom->rings.v[src_rx];
    if (cand_hole != rg->is_hole || cand_n < 3 || rg->flat.pts.len < 3)
        return false;

    const struct bbox sb = rg->flat.bounds;
    if (fabs(cand_bb.x0 - sb.x0) > map_area_bool_match_eps ||
        fabs(cand_bb.y0 - sb.y0) > map_area_bool_match_eps ||
        fabs(cand_bb.x1 - sb.x1) > map_area_bool_match_eps ||
        fabs(cand_bb.y1 - sb.y1) > map_area_bool_match_eps)
    {
        return false;
    }

    double src_abs_area = (src_rx < src_geom->meta.len && src_geom->meta.v[src_rx].valid)
        ? fabs(src_geom->meta.v[src_rx].signed_area) : -1.0;
    if (src_abs_area >= 0.0) {
        double area_tol = 1e-3 * fmax(1.0, fmax(cand_abs_area, src_abs_area));
        if (fabs(cand_abs_area - src_abs_area) > area_tol)
            return false;
    }

    const struct pt *s_pts = rg->flat.pts.v;
    size_t s_n = rg->flat.pts.len;
    for (size_t i = 0; i < cand_n; ++i) {
        if (map_area_pts_boundary_dist2(s_pts, s_n, cand_pts[i]) > map_area_bool_match_eps2)
            return false;
        struct pt mid = pt_lerp(cand_pts[i], cand_pts[(i + 1) % cand_n], 0.5);
        if (map_area_pts_boundary_dist2(s_pts, s_n, mid) > map_area_bool_match_eps2)
            return false;
    }
    for (size_t i = 0; i < s_n; ++i) {
        if (map_area_pts_boundary_dist2(cand_pts, cand_n, s_pts[i]) > map_area_bool_match_eps2)
            return false;
    }
    return true;
}

static bool map_area_pts_edge_overlaps(
        const struct pt *a_pts, size_t a_n,
        const struct pt *b_pts, size_t b_n)
{
    for (size_t i = 0; i < a_n; ++i) {
        struct pt p0 = a_pts[i];
        struct pt p1 = a_pts[(i + 1) % a_n];
        if (pt_dist2(p0, p1) <= map_area_bool_match_eps2) continue;
        struct pt q1 = pt_lerp(p0, p1, 1.0 / 3.0);
        struct pt q2 = pt_lerp(p0, p1, 2.0 / 3.0);
        if (map_area_pts_boundary_dist2(b_pts, b_n, q1) <= map_area_bool_match_eps2 &&
            map_area_pts_boundary_dist2(b_pts, b_n, q2) <= map_area_bool_match_eps2)
        {
            return true;
        }
    }
    return false;
}

static bool map_area_rings_share_boundary(
        const struct pt *a_pts, size_t a_n, struct bbox a_bb,
        const struct pt *b_pts, size_t b_n, struct bbox b_bb)
{
    if (a_n < 3 || b_n < 3) return false;
    if (!bbox_intersects(bbox_pad(a_bb, map_area_bool_match_eps), b_bb))
        return false;
    return map_area_pts_edge_overlaps(a_pts, a_n, b_pts, b_n) ||
           map_area_pts_edge_overlaps(b_pts, b_n, a_pts, a_n);
}

static struct pt map_area_src_ring_sample_pt(
        const struct map_area_geom *src_geom, size_t rx)
{
    if (rx < src_geom->meta.len && src_geom->meta.v[rx].valid)
        return src_geom->meta.v[rx].interior;
    const struct map_area_ring_geom *rg = &src_geom->rings.v[rx];
    return rg->flat.pts.len ? rg->flat.pts.v[0] : pt_nil();
}

static void map_area_bool_copy_comp_verbatim(
        const struct map_area *src, const struct map_area_bool_comp *c,
        struct map_area *dst)
{
    for (size_t k = 0; k < c->ring_ixs.len; ++k) {
        const struct map_area_ring *sr = &src->rings.v[c->ring_ixs.v[k]];
        arr_push(&dst->rings, ((struct map_area_ring) {
            .id = sr->id,
            .curve = map_curve_clone(&sr->curve),
        }));
    }
}

struct map_area_bool_ctx
{
    struct { const struct map_area *area; const struct map_area_geom *geom; } src;
    struct
    {
        const struct map_curve *curves;
        size_t len;
        const struct poly *poly;
        const poly_ring_meta_arr *meta;
        const poly_ring_meta_arr *raw_meta;
        bool cleaned;
        enum map_area_bool_op kind;
    } op;
    const map_area_bool_comp_arr *comps;
    struct map_area *dst;
    map_area_bool_lineage_arr *lineage;
};

struct map_area_bool_emit_rec
{
    size_t lineage_ix;
    uint32_t poly_ring_ix;
    bool is_hole;
    struct pt interior;
};

struct map_area_bool_emit_ctx
{
    const struct map_area_bool_ctx *bctx;
    struct { const struct map_area_bool_comp *const *v; size_t len; } touched;
    const struct poly *poly;
    const poly_ring_meta_arr *meta;
    struct { struct bits src, out; } kept;
    struct bits matched_src;
    arr(struct map_area_bool_emit_rec) emitted;
};

static void map_area_bool_emit_ctx_free(struct map_area_bool_emit_ctx *ec)
{
    bits_free(&ec->kept.src);
    bits_free(&ec->kept.out);
    bits_free(&ec->matched_src);
    arr_free(&ec->emitted);
}

// A non-self-intersecting source ring is untouched by the boolean operand iff
// its boundary has no edge intersections with op_poly and lies strictly on the
// surviving side of op_poly (inside for Intersect, outside for Union/Subtract).
static bool map_area_bool_ring_untouched(
        const struct map_area_ring_geom *rg,
        const struct poly *op_poly,
        const poly_ring_meta_arr *op_meta,
        enum map_area_bool_op bool_op)
{
    if (!rg->flat.pts.len || rg->flat.self_hits.len > 0) return false;
    if (map_area_flat_intersects_poly(&rg->flat, op_poly, op_meta))
        return false;
    bool in_op = poly_contains(op_poly, rg->flat.pts.v[0]);
    return (bool_op == map_area_bool_intersect) ? in_op : !in_op;
}

// Pass 1: preserve untouched rings verbatim (keeping exact ring_id and curve).
// If duplicate coincident source rings match the same output ring (has_error
// area), keep the first verbatim and map duplicates -> kept_id in lineage.
static void map_area_bool_preserve_rings(struct map_area_bool_emit_ctx *ec)
{
    const struct map_area_bool_ctx *bctx = ec->bctx;

    for (size_t i = 0; i < ec->poly->rings.len; ++i) {
        struct poly_ring r = ec->poly->rings.v[i];
        if (r.len < 3 || !ec->meta->v[i].valid) continue;
        const struct pt *r_pts = ec->poly->verts.v + r.off;
        struct bbox r_bb = bbox_from_pts(r_pts, r.len);
        double r_area = fabs(ec->meta->v[i].signed_area);

        uint32_t kept_id = map_area_ring_nil;
        size_t ln_ix = SIZE_MAX;

        for (size_t c = 0; c < ec->touched.len; ++c) {
            for (size_t k = 0; k < ec->touched.v[c]->ring_ixs.len; ++k) {
                size_t rx = ec->touched.v[c]->ring_ixs.v[k];
                if (bits_has(&ec->kept.src, rx)) continue;
                const struct map_area_ring_geom *rg = &bctx->src.geom->rings.v[rx];
                if (!map_area_bool_ring_untouched(
                        rg, bctx->op.poly, bctx->op.meta, bctx->op.kind))
                    continue;
                if (!map_area_ring_matches_src(
                        r_pts, r.len, ec->meta->v[i].is_hole, r_bb, r_area,
                        bctx->src.geom, rx))
                    continue;

                const struct map_area_ring *sr = &bctx->src.area->rings.v[rx];
                bits_set(&ec->kept.src, rx);
                bits_set(&ec->matched_src, rx);

                if (kept_id == map_area_ring_nil) {
                    arr_push(&bctx->dst->rings, ((struct map_area_ring) {
                        .id = sr->id,
                        .curve = map_curve_clone(&sr->curve),
                    }));
                    bits_set(&ec->kept.out, i);
                    kept_id = sr->id;
                }
                else {
                    if (ln_ix == SIZE_MAX) {
                        ln_ix = bctx->lineage->len;
                        arr_push(bctx->lineage, ((struct map_area_bool_lineage) {
                            .new_id = kept_id,
                            .is_hole = ec->meta->v[i].is_hole,
                        }));
                    }
                    struct map_area_bool_lineage *ln = &bctx->lineage->v[ln_ix];
                    map_area_u32_push_uniq(&ln->src.perim, sr->id);
                    if (!ln->is_hole)
                        map_area_u32_push_uniq(&ln->src.surf, sr->id);
                }
            }
        }
    }
}

static bool map_area_poly_ring_to_curve(
        const struct poly *p, size_t ring_ix, bool is_hole, double signed_area,
        struct map_curve *out)
{
    struct poly_ring r = p->rings.v[ring_ix];
    bool want_flip = is_hole ? (signed_area > 0.0) : (signed_area < 0.0);

    map_curve_free(out);
    out->closed = true;
    for (uint32_t j = 0; j < r.len; ++j) {
        uint32_t ix = want_flip ? (r.off + r.len - 1 - j) : (r.off + j);
        struct pt pt = p->verts.v[ix];
        if (out->pts.len > 0 && pt_dist2(arr_last(&out->pts)->pos, pt) <= 1e-24)
            continue;
        map_curve_push(out, pt);
    }
    while (out->pts.len > 1 &&
           pt_dist2(arr_last(&out->pts)->pos, out->pts.v[0].pos) <= 1e-24)
    {
        out->pts.len--;
        out->segs.len--;
    }
    return out->pts.len >= 3;
}

// Pass 2: emit genuinely modified/new rings and compute per-ring geometric lineage.
static bool map_area_bool_emit_new_rings(struct map_area_bool_emit_ctx *ec)
{
    const struct map_area_bool_ctx *bctx = ec->bctx;
    locus_cleanup(map_curve_free) struct map_curve curve = {0};
    locus_cleanup(poly_free) struct poly out_ring_poly = {0};

    for (size_t i = 0; i < ec->poly->rings.len; ++i) {
        if (bits_has(&ec->kept.out, i)) continue;
        struct poly_ring r = ec->poly->rings.v[i];
        if (r.len < 3 || !ec->meta->v[i].valid) continue;

        if (!map_area_poly_ring_to_curve(
                ec->poly, i, ec->meta->v[i].is_hole, ec->meta->v[i].signed_area, &curve))
            continue;

        uint32_t new_id = map_area_add_ring(bctx->dst, &curve);
        if (new_id == map_area_ring_nil) return false;

        const struct pt *r_pts = ec->poly->verts.v + r.off;
        struct bbox r_bb = bbox_from_pts(r_pts, r.len);
        poly_clear(&out_ring_poly);
        poly_add_ring(&out_ring_poly, r_pts, r.len, poly_ring_outer);

        struct map_area_bool_lineage ln = {
            .new_id = new_id,
            .is_hole = ec->meta->v[i].is_hole,
        };

        for (size_t c = 0; c < ec->touched.len; ++c) {
            const struct map_area_bool_comp *comp = ec->touched.v[c];
            for (size_t k = 0; k < comp->ring_ixs.len; ++k) {
                size_t rx = comp->ring_ixs.v[k];
                if (bits_has(&ec->kept.src, rx)) continue;
                const struct map_area_ring_geom *rg = &bctx->src.geom->rings.v[rx];
                if (map_area_rings_share_boundary(
                        r_pts, r.len, r_bb,
                        rg->flat.pts.v, rg->flat.pts.len, rg->flat.bounds))
                {
                    map_area_u32_push_uniq(&ln.src.perim, rg->ring_id);
                    bits_set(&ec->matched_src, rx);
                }
            }

            if (!ln.is_hole) {
                const struct map_area_ring_geom *og = &bctx->src.geom->rings.v[comp->outer_ix];
                struct pt comp_int = map_area_src_ring_sample_pt(bctx->src.geom, comp->outer_ix);
                bool surf_hit = map_area_rings_share_boundary(
                        r_pts, r.len, r_bb,
                        og->flat.pts.v, og->flat.pts.len, og->flat.bounds) ||
                    poly_contains(&comp->poly, ec->meta->v[i].interior);
                if (!surf_hit) {
                    if (comp->poly.rings.len > 1) {
                        locus_cleanup(poly_free) struct poly tmp = {0};
                        if (!poly_bool(&comp->poly, &out_ring_poly, poly_bool_intersect, &tmp))
                            return false;
                        surf_hit = (tmp.rings.len > 0);
                    }
                    else if (poly_contains(&comp->poly, comp_int)) {
                        surf_hit = poly_contains(&out_ring_poly, comp_int);
                    }
                }
                if (surf_hit)
                    map_area_u32_push_uniq(&ln.src.surf, og->ring_id);
            }
        }

        size_t ln_ix = bctx->lineage->len;
        arr_push(bctx->lineage, ln);
        arr_push(&ec->emitted, ((struct map_area_bool_emit_rec) {
            .lineage_ix = ln_ix,
            .poly_ring_ix = (uint32_t) i,
            .is_hole = ec->meta->v[i].is_hole,
            .interior = ec->meta->v[i].interior,
        }));
    }
    return true;
}

// Pass 3: full-containment fallback ONLY for non-preserved source rings that
// shared boundary with no output ring (e.g., an outer ring swallowed by a larger
// Union or a hole swallowed by a larger Subtract, or Intersect strictly inside).
static void map_area_bool_fallback_lineage(struct map_area_bool_emit_ctx *ec)
{
    const struct map_area_bool_ctx *bctx = ec->bctx;
    locus_cleanup(poly_free) struct poly src_ring_poly = {0};
    locus_cleanup(poly_free) struct poly out_ring_poly = {0};

    for (size_t c = 0; c < ec->touched.len; ++c) {
        for (size_t k = 0; k < ec->touched.v[c]->ring_ixs.len; ++k) {
            size_t rx = ec->touched.v[c]->ring_ixs.v[k];
            if (bits_has(&ec->matched_src, rx)) continue;
            const struct map_area_ring_geom *rg = &bctx->src.geom->rings.v[rx];
            if (rg->flat.pts.len < 3) continue;

            struct pt src_int = map_area_src_ring_sample_pt(bctx->src.geom, rx);
            poly_clear(&src_ring_poly);
            poly_add_ring(&src_ring_poly, rg->flat.pts.v, rg->flat.pts.len, poly_ring_outer);

            for (size_t ei = 0; ei < ec->emitted.len; ++ei) {
                const struct map_area_bool_emit_rec *er = &ec->emitted.v[ei];
                if (er->is_hole != rg->is_hole) continue;
                struct poly_ring r = ec->poly->rings.v[er->poly_ring_ix];
                poly_clear(&out_ring_poly);
                poly_add_ring(&out_ring_poly, ec->poly->verts.v + r.off, r.len, poly_ring_outer);
                if (poly_contains(&out_ring_poly, src_int) ||
                    poly_contains(&src_ring_poly, er->interior))
                {
                    map_area_u32_push_uniq(
                            &bctx->lineage->v[er->lineage_ix].src.perim, rg->ring_id);
                }
            }
        }
    }
}

static bool map_area_bool_emit_poly(
        const struct map_area_bool_ctx *ctx,
        const struct map_area_bool_comp *const *touched, size_t touched_len,
        const struct poly *poly)
{
    if (!poly->rings.len) return true;

    locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
    poly_classify(poly, &meta);

    locus_cleanup(map_area_bool_emit_ctx_free) struct map_area_bool_emit_ctx ec = {
        .bctx = ctx,
        .touched = { .v = touched, .len = touched_len },
        .poly = poly,
        .meta = &meta,
    };
    bits_grow(&ec.kept.src, ctx->src.geom->rings.len);
    bits_grow(&ec.kept.out, poly->rings.len);
    bits_grow(&ec.matched_src, ctx->src.geom->rings.len);

    map_area_bool_preserve_rings(&ec);
    if (!map_area_bool_emit_new_rings(&ec)) return false;
    map_area_bool_fallback_lineage(&ec);
    return true;
}

static bool map_area_bool_sub_fast_hole_ok(
        const struct map_area_geom *src_geom,
        const struct map_area_bool_comp *c,
        const struct poly *op_poly,
        struct pt op_interior)
{
    if (src_geom->has_error || c->touches) return false;
    if (!bbox_contains_bbox(c->bounds, poly_bounds(op_poly))) return false;
    if (!poly_contains(&c->poly, op_interior)) return false;

    for (size_t k = 0; k < c->ring_ixs.len; ++k) {
        size_t rx = c->ring_ixs.v[k];
        if (!src_geom->rings.v[rx].is_hole) continue;
        if (rx < src_geom->meta.len && src_geom->meta.v[rx].valid &&
            poly_contains(op_poly, src_geom->meta.v[rx].interior))
            return false;
    }
    return true;
}

static bool map_area_bool_all_op_outers_contained(const struct map_area_bool_ctx *ctx)
{
    bool any_outer = false;
    for (size_t k = 0; k < ctx->op.meta->len; ++k) {
        const struct poly_ring_meta *om = &ctx->op.meta->v[k];
        if (!om->valid || om->is_hole) continue;
        any_outer = true;

        // Pick a vertex on the outer ring itself (never inside an inner hole)
        // and require bbox containment so a surrounding donut is never misread.
        struct poly_ring r = ctx->op.poly->rings.v[k];
        struct pt sample = (r.len > 0) ? ctx->op.poly->verts.v[r.off] : om->interior;
        bool inside = false;
        for (size_t i = 0; i < ctx->comps->len; ++i) {
            if (bbox_contains_bbox(ctx->comps->v[i].bounds, om->bounds) &&
                poly_contains(&ctx->comps->v[i].poly, sample))
            {
                inside = true;
                break;
            }
        }
        if (!inside) return false;
    }
    return any_outer;
}

static bool map_area_bool_add_disjoint_op(const struct map_area_bool_ctx *ctx)
{
    if (map_area_bool_all_op_outers_contained(ctx)) return true;

    if (!ctx->op.cleaned) {
        for (size_t k = 0; k < ctx->op.len; ++k) {
            const struct poly_ring_meta *rm = &ctx->op.raw_meta->v[k];
            bool want_cw = !rm->is_hole;
            bool is_cw = (rm->signed_area > 0.0);
            locus_cleanup(map_curve_free) struct map_curve oriented =
                map_area_curve_orient(&ctx->op.curves[k], want_cw, is_cw);
            if (map_area_add_ring(ctx->dst, &oriented) == map_area_ring_nil)
                return false;
        }
        return true;
    }

    locus_cleanup(map_curve_free) struct map_curve curve = {0};
    for (size_t k = 0; k < ctx->op.poly->rings.len; ++k) {
        const struct poly_ring_meta *om = &ctx->op.meta->v[k];
        if (!om->valid || fabs(om->signed_area) <= 1e-12) continue;
        if (!map_area_poly_ring_to_curve(
                ctx->op.poly, k, om->is_hole, om->signed_area, &curve))
            continue;
        if (map_area_add_ring(ctx->dst, &curve) == map_area_ring_nil)
            return false;
    }
    return true;
}

static enum map_area_bool_status map_area_bool_exec_merged(
        const struct map_area_bool_ctx *ctx)
{
    locus_cleanup(poly_free) struct poly touched_poly = {0};
    locus_cleanup(poly_free) struct poly res = {0};
    locus_cleanup(arr_cleanup) arr(const struct map_area_bool_comp *) touched_list = {0};

    for (size_t i = 0; i < ctx->comps->len; ++i) {
        const struct map_area_bool_comp *c = &ctx->comps->v[i];
        if (!c->touched) {
            if (ctx->op.kind != map_area_bool_intersect)
                map_area_bool_copy_comp_verbatim(ctx->src.area, c, ctx->dst);
            continue;
        }
        arr_push(&touched_list, c);
        for (size_t k = 0; k < c->poly.rings.len; ++k) {
            struct poly_ring r = c->poly.rings.v[k];
            poly_add_ring(&touched_poly, c->poly.verts.v + r.off, r.len, r.role);
        }
    }

    if (!touched_list.len) {
        if (ctx->op.kind == map_area_bool_union) {
            if (!map_area_bool_add_disjoint_op(ctx))
                return map_area_bool_overflow;
            return ctx->dst->rings.len ? map_area_bool_ok : map_area_bool_empty;
        }
        return ctx->dst->rings.len ? map_area_bool_ok : map_area_bool_empty;
    }

    enum poly_bool_op g_op = (ctx->op.kind == map_area_bool_union) ? poly_bool_union
        : (ctx->op.kind == map_area_bool_subtract) ? poly_bool_diff : poly_bool_intersect;
    if (!poly_bool(&touched_poly, ctx->op.poly, g_op, &res))
        return map_area_bool_overflow;
    if (!map_area_bool_emit_poly(ctx, touched_list.v, touched_list.len, &res))
        return map_area_bool_overflow;
    return ctx->dst->rings.len ? map_area_bool_ok : map_area_bool_empty;
}

static enum map_area_bool_status map_area_bool_exec(const struct map_area_bool_ctx *ctx)
{
    if (ctx->op.kind == map_area_bool_union || ctx->src.geom->has_error)
        return map_area_bool_exec_merged(ctx);

    locus_cleanup(poly_free) struct poly res = {0};
    for (size_t i = 0; i < ctx->comps->len; ++i) {
        const struct map_area_bool_comp *c = &ctx->comps->v[i];
        if (!c->touched) {
            if (ctx->op.kind == map_area_bool_subtract)
                map_area_bool_copy_comp_verbatim(ctx->src.area, c, ctx->dst);
            continue;
        }

        if (ctx->op.kind == map_area_bool_subtract && ctx->op.len == 1 &&
            map_area_bool_sub_fast_hole_ok(
                    ctx->src.geom, c, ctx->op.poly, ctx->op.meta->v[0].interior))
        {
            map_area_bool_copy_comp_verbatim(ctx->src.area, c, ctx->dst);
            // Brand-new hole: preserve all existing rings verbatim and do NOT add
            // the new hole to lineage so Pick-mode ops do not auto-pick it.
            bool is_cw = (ctx->op.raw_meta->v[0].signed_area > 0.0);
            locus_cleanup(map_curve_free) struct map_curve op_ccw =
                map_area_curve_orient(&ctx->op.curves[0], false, is_cw);
            if (map_area_add_ring(ctx->dst, &op_ccw) == map_area_ring_nil)
                return map_area_bool_overflow;
            continue;
        }

        enum poly_bool_op g_op = (ctx->op.kind == map_area_bool_subtract)
            ? poly_bool_diff : poly_bool_intersect;
        if (!poly_bool(&c->poly, ctx->op.poly, g_op, &res))
            return map_area_bool_overflow;
        if (!map_area_bool_emit_poly(ctx, &c, 1, &res))
            return map_area_bool_overflow;
    }

    return ctx->dst->rings.len ? map_area_bool_ok : map_area_bool_empty;
}

static void map_area_bool_inherit_targets(
        struct map_area *dst,
        const map_area_bool_lineage_arr *lineage)
{
    locus_cleanup(arr_cleanup) map_area_bool_u32_arr updated = {0};

    for (size_t i = 0; i < dst->ops.len; ++i) {
        struct map_area_op *op = &dst->ops.v[i];
        arr_clear(&updated);

        for (size_t k = 0; k < op->target.ring_ids.len; ++k) {
            uint32_t id = op->target.ring_ids.v[k];
            if (map_area_ring_find_c(dst, id))
                map_area_u32_push_uniq(&updated, id);
        }

        if (op->target.mode == map_area_target_pick) {
            bool is_surface = (op->kind == map_area_op_floor || op->kind == map_area_op_scatter);
            for (size_t k = 0; k < lineage->len; ++k) {
                const struct map_area_bool_lineage *ln = &lineage->v[k];
                if (is_surface && ln->is_hole) continue;
                const map_area_bool_u32_arr *src_ids =
                    is_surface ? &ln->src.surf : &ln->src.perim;
                if (map_area_any_u32_in(
                        op->target.ring_ids.v, op->target.ring_ids.len,
                        src_ids->v, src_ids->len))
                {
                    map_area_u32_push_uniq(&updated, ln->new_id);
                }
            }
        }

        arr_copy(&op->target.ring_ids, &updated);
    }
}

static const struct map_area_op *map_area_find_wall_op(
        const struct map_area *a, map_id op_id, size_t *out_ix)
{
    for (size_t i = 0; i < a->ops.len; ++i) {
        if (a->ops.v[i].id == op_id && a->ops.v[i].kind == map_area_op_wall) {
            if (out_ix) *out_ix = i;
            return &a->ops.v[i];
        }
    }
    return nullptr;
}

struct map_area_bool_remap_ctx
{
    const struct map_area *dst;
    double tol;
    arr(struct map_curve_flat) next_flats;
    struct bits flat_ready;
};

static void map_area_bool_remap_ctx_free(struct map_area_bool_remap_ctx *rc)
{
    for (size_t r = 0; r < rc->next_flats.len; ++r)
        map_curve_flat_free(&rc->next_flats.v[r]);
    arr_free(&rc->next_flats);
    bits_free(&rc->flat_ready);
}

static bool map_area_bool_find_closest_ring(
        struct map_area_bool_remap_ctx *rc,
        const struct map_area_op *dst_op,
        struct pt pos, double max_dist,
        uint32_t *out_ring_id, struct map_curve_sample *out_smp)
{
    double best_d = max_dist;
    uint32_t best_ring_id = map_area_ring_nil;
    struct map_curve_sample best_smp = {0};

    for (size_t r = 0; r < rc->dst->rings.len; ++r) {
        uint32_t rid = rc->dst->rings.v[r].id;
        if (!map_area_op_targets_ring(dst_op, rid)) continue;
        if (!bits_has(&rc->flat_ready, r)) {
            if (!map_curve_flatten(&rc->dst->rings.v[r].curve, rc->tol, &rc->next_flats.v[r]))
                continue;
            bits_set(&rc->flat_ready, r);
        }
        if (bbox_dist(rc->next_flats.v[r].bounds, pos) > best_d)
            continue;
        struct map_curve_sample smp = {0};
        if (map_curve_closest(&rc->next_flats.v[r], pos, &smp, nullptr)) {
            double d = pt_dist(smp.pos, pos);
            if (d <= best_d) {
                best_d = d;
                best_ring_id = rid;
                best_smp = smp;
            }
        }
    }

    if (best_ring_id == map_area_ring_nil) return false;
    *out_ring_id = best_ring_id;
    *out_smp = best_smp;
    return true;
}

static bool map_area_bool_remap_portals(
        const struct map_area *src,
        const struct map_area_geom *src_geom,
        const struct map_area *dst,
        const struct map_portal *const *hosted_portals, size_t hosted_len,
        double tol,
        map_area_portal_remap_arr *out)
{
    if (!hosted_portals || !hosted_len) return true;

    locus_cleanup(map_area_bool_remap_ctx_free) struct map_area_bool_remap_ctx rc = {
        .dst = dst,
        .tol = tol,
    };
    arr_resize(&rc.next_flats, dst->rings.len);
    bits_grow(&rc.flat_ready, dst->rings.len);

    for (size_t i = 0; i < hosted_len; ++i) {
        const struct map_portal *p = hosted_portals[i];
        if (!p || p->host.id == map_id_nil) continue;

        size_t op_ix = 0;
        const struct map_area_op *src_op = map_area_find_wall_op(src, p->host.id, &op_ix);
        size_t ring_ix = map_area_ring_index(src, p->host.ring);
        if (!src_op || ring_ix == SIZE_MAX) return false;

        struct map_wall tmp_wall = map_area_op_wall_view(src_op, &src->rings.v[ring_ix]);
        struct map_portal_pose pose = {0};
        if (!map_portal_pose_eval(p, &tmp_wall, &src_geom->rings.v[ring_ix].flat, &pose))
            return false;

        const struct map_area_op *dst_op = &dst->ops.v[op_ix];
        if (map_area_ring_find_c(dst, p->host.ring) &&
            map_area_op_targets_ring(dst_op, p->host.ring))
        {
            arr_push(out, ((struct map_area_portal_remap) {
                .portal_id = p->id,
                .detached = false,
                .host = {
                    .ring = p->host.ring,
                    .seg.ix = p->host.seg.ix,
                    .seg.t = p->host.seg.t,
                },
            }));
            continue;
        }

        double max_dist = fmax(0.25, map_wall_style_thickness(&src_op->wall));
        uint32_t best_ring_id = map_area_ring_nil;
        struct map_curve_sample best_smp = {0};
        if (map_area_bool_find_closest_ring(
                &rc, dst_op, pose.base_center, max_dist, &best_ring_id, &best_smp))
        {
            arr_push(out, ((struct map_area_portal_remap) {
                .portal_id = p->id,
                .detached = false,
                .host = {
                    .ring = best_ring_id,
                    .seg.ix = best_smp.seg.ix,
                    .seg.t = best_smp.seg.t,
                },
            }));
        }
        else {
            arr_push(out, ((struct map_area_portal_remap) {
                .portal_id = p->id,
                .detached = true,
                .detach = { .pos = pose.base_center, .angle = pose.angle },
            }));
        }
    }
    return true;
}


// -----------------------------------------------------------------------------
// map_area_apply_bool_curves & map_area_apply_bool
// -----------------------------------------------------------------------------

struct map_area_bool_op_data
{
    struct poly poly;
    poly_ring_meta_arr meta;
    poly_ring_meta_arr raw_meta;
    struct bbox bounds;
    bool cleaned;
};

static void map_area_bool_op_data_free(struct map_area_bool_op_data *d)
{
    poly_free(&d->poly);
    arr_free(&d->meta);
    arr_free(&d->raw_meta);
    *d = (struct map_area_bool_op_data) {0};
}

typedef arr(struct map_curve_flat) map_area_flat_arr;

static void map_area_flat_arr_free(map_area_flat_arr *fs)
{
    for (size_t i = 0; i < fs->len; ++i)
        map_curve_flat_free(&fs->v[i]);
    arr_free(fs);
}

static enum map_area_bool_status map_area_bool_prepare_op(
        const struct map_curve *operands, size_t operand_len, double tol,
        struct map_area_bool_op_data *out)
{
    locus_cleanup(map_area_flat_arr_free) map_area_flat_arr flats = {0};
    arr_resize(&flats, operand_len);

    locus_cleanup(poly_free) struct poly raw_poly = {0};
    for (size_t i = 0; i < operand_len; ++i) {
        if (!operands[i].closed || operands[i].pts.len < 3 || !map_curve_valid(&operands[i]))
            return map_area_bool_invalid;
        if (!map_curve_flatten(&operands[i], tol, &flats.v[i]) ||
            flats.v[i].pts.len < 3 || flats.v[i].self_hits.len > 0)
            return map_area_bool_invalid;
        poly_add_ring(&raw_poly, flats.v[i].pts.v, flats.v[i].pts.len, poly_ring_auto);
    }

    poly_classify(&raw_poly, &out->raw_meta);
    if (out->raw_meta.len != operand_len) return map_area_bool_invalid;
    for (size_t i = 0; i < operand_len; ++i) {
        if (!out->raw_meta.v[i].valid || fabs(out->raw_meta.v[i].signed_area) <= 1e-12)
            return map_area_bool_invalid;
    }

    bool any_cross = false;
    for (size_t i = 0; i < operand_len && !any_cross; ++i) {
        for (size_t j = i + 1; j < operand_len; ++j) {
            if (map_area_rings_intersect_edges(&flats.v[i], &flats.v[j], nullptr, nullptr)) {
                any_cross = true;
                break;
            }
        }
    }

    if (any_cross) {
        if (!poly_clean(&raw_poly, &out->poly)) return map_area_bool_overflow;
        out->cleaned = true;
    }
    else {
        for (size_t i = 0; i < operand_len; ++i) {
            enum poly_ring_role role = out->raw_meta.v[i].is_hole
                ? poly_ring_hole : poly_ring_outer;
            poly_add_ring(&out->poly, flats.v[i].pts.v, flats.v[i].pts.len, role);
        }
    }

    poly_classify(&out->poly, &out->meta);
    if (!out->poly.rings.len) return map_area_bool_invalid;

    bool any_bounds = false;
    bool has_outer = false;
    for (size_t i = 0; i < out->meta.len; ++i) {
        if (!out->meta.v[i].valid || fabs(out->meta.v[i].signed_area) <= 1e-12) continue;
        if (!out->meta.v[i].is_hole) has_outer = true;
        out->bounds = any_bounds
            ? bbox_union(out->bounds, out->meta.v[i].bounds)
            : out->meta.v[i].bounds;
        any_bounds = true;
    }
    return (any_bounds && has_outer) ? map_area_bool_ok : map_area_bool_invalid;
}

void map_area_bool_result_free(struct map_area_bool_result *r)
{
    if (!r) return;
    map_area_free(&r->next);
    arr_free(&r->portal_maps);
    *r = (struct map_area_bool_result) {0};
}

bool map_area_apply_bool_curves(
        const struct map_area *src,
        const struct map_curve *operands, size_t operand_len,
        enum map_area_bool_op op,
        const struct map_portal *const *hosted_portals, size_t hosted_len,
        double tol,
        struct map_area_bool_result *out)
{
    if (!out) return false;
    map_area_bool_result_free(out);

    if (!src || !operands || !operand_len || !map_area_valid(src) ||
        op > map_area_bool_intersect || !isfinite(tol))
    {
        out->status = map_area_bool_invalid;
        return false;
    }

    locus_cleanup(map_area_bool_op_data_free) struct map_area_bool_op_data op_data = {0};
    enum map_area_bool_status prep_st = map_area_bool_prepare_op(
            operands, operand_len, tol, &op_data);
    if (prep_st != map_area_bool_ok) {
        out->status = prep_st;
        return false;
    }

    locus_cleanup(map_area_geom_free) struct map_area_geom src_geom = {0};
    if (!map_area_eval_geom(src, tol, &src_geom)) {
        out->status = map_area_bool_invalid;
        return false;
    }

    locus_cleanup(map_area_bool_comps_free) map_area_bool_comp_arr comps = {0};
    if (!map_area_bool_build_comps(&src_geom, &comps)) {
        out->status = map_area_bool_invalid;
        return false;
    }
    if (!map_area_bool_mark_touched(
            &src_geom, &op_data.poly, &op_data.meta, op_data.bounds, &comps))
    {
        out->status = map_area_bool_overflow;
        return false;
    }

    out->next = (struct map_area) {
        .id = src->id,
        .spatial_node = src->spatial_node,
        .next_ring_id = src->next_ring_id,
        .roofed = src->roofed,
        .origin = src->origin,
        .name = strbuf_clone(&src->name),
    };
    arr_reserve(&out->next.ops, src->ops.len);
    for (size_t i = 0; i < src->ops.len; ++i)
        arr_push(&out->next.ops, map_area_op_clone(&src->ops.v[i]));

    locus_cleanup(map_area_bool_lineage_free) map_area_bool_lineage_arr lineage = {0};

    struct map_area_bool_ctx ctx = {
        .src = { .area = src, .geom = &src_geom },
        .op = {
            .curves = operands,
            .len = operand_len,
            .poly = &op_data.poly,
            .meta = &op_data.meta,
            .raw_meta = &op_data.raw_meta,
            .cleaned = op_data.cleaned,
            .kind = op,
        },
        .comps = &comps,
        .dst = &out->next,
        .lineage = &lineage,
    };
    enum map_area_bool_status st = map_area_bool_exec(&ctx);
    if (st != map_area_bool_ok) {
        map_area_bool_result_free(out);
        out->status = st;
        return false;
    }

    map_area_bool_inherit_targets(&out->next, &lineage);
    if (!map_area_bool_remap_portals(
            src, &src_geom, &out->next, hosted_portals, hosted_len, tol, &out->portal_maps))
    {
        map_area_bool_result_free(out);
        out->status = map_area_bool_invalid;
        return false;
    }
    out->status = map_area_bool_ok;
    return true;
}

bool map_area_apply_bool(
        const struct map_area *src,
        const struct map_curve *operand,
        enum map_area_bool_op op,
        const struct map_portal *const *hosted_portals, size_t hosted_len,
        double tol,
        struct map_area_bool_result *out)
{
    return map_area_apply_bool_curves(
            src, operand, operand ? 1 : 0, op, hosted_portals, hosted_len, tol, out);
}
