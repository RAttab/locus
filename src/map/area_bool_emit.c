/* area_bool_emit.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared boolean types & small id-set helpers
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

static constexpr double map_area_bool_match_eps = 1e-4;

static inline struct poly_ring_view map_area_flat_ring_view(
        const struct map_curve_flat *f)
{
    return make_poly_ring_view(f->pts.v, f->edge.seg.len, f->bounds);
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

static struct pt map_area_src_ring_sample_pt(
        const struct map_area_geom *src_geom, size_t rx)
{
    if (rx < src_geom->meta.len && src_geom->meta.v[rx].valid)
        return src_geom->meta.v[rx].interior;
    const struct map_area_ring_geom *rg = &src_geom->rings.v[rx];
    return rg->flat.pts.len ? rg->flat.pts.v[0] : pt_nil();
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


// -----------------------------------------------------------------------------
// 3-pass ring preservation & geometric lineage
// -----------------------------------------------------------------------------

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
    if (poly_ring_intersects_poly(map_area_flat_ring_view(&rg->flat), op_poly, op_meta))
        return false;
    bool in_op = poly_contains(op_poly, rg->flat.pts.v[0]);
    return (bool_op == map_area_bool_intersect) ? in_op : !in_op;
}

static void map_area_bool_preserve_match(
        struct map_area_bool_emit_ctx *ec, size_t out_ix, size_t rx,
        uint32_t *kept_id, size_t *ln_ix)
{
    const struct map_area_bool_ctx *bctx = ec->bctx;
    const struct map_area_ring *sr = &bctx->src.area->rings.v[rx];
    bits_set(&ec->kept.src, rx);
    bits_set(&ec->matched_src, rx);

    if (*kept_id == map_area_ring_nil) {
        arr_push(&bctx->dst->rings, ((struct map_area_ring) {
            .id = sr->id,
            .curve = map_curve_clone(&sr->curve),
        }));
        bits_set(&ec->kept.out, out_ix);
        *kept_id = sr->id;
        return;
    }

    if (*ln_ix == SIZE_MAX) {
        *ln_ix = bctx->lineage->len;
        arr_push(bctx->lineage, ((struct map_area_bool_lineage) {
            .new_id = *kept_id,
            .is_hole = ec->meta->v[out_ix].is_hole,
        }));
    }
    struct map_area_bool_lineage *ln = &bctx->lineage->v[*ln_ix];
    map_area_u32_push_uniq(&ln->src.perim, sr->id);
    if (!ln->is_hole)
        map_area_u32_push_uniq(&ln->src.surf, sr->id);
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
        struct poly_ring_view cand = make_poly_ring_view(
                r_pts, r.len, ec->meta->v[i].bounds);

        uint32_t kept_id = map_area_ring_nil;
        size_t ln_ix = SIZE_MAX;

        for (size_t c = 0; c < ec->touched.len; ++c) {
            const struct map_area_bool_comp *comp = ec->touched.v[c];
            for (size_t k = 0; k < comp->ring_ixs.len; ++k) {
                size_t rx = comp->ring_ixs.v[k];
                if (bits_has(&ec->kept.src, rx)) continue;
                const struct map_area_ring_geom *rg = &bctx->src.geom->rings.v[rx];
                if (ec->meta->v[i].is_hole != rg->is_hole) continue;
                if (!map_area_bool_ring_untouched(
                        rg, bctx->op.poly, bctx->op.meta, bctx->op.kind))
                    continue;
                struct poly_ring_view src_rv = make_poly_ring_view(
                        rg->flat.pts.v, rg->flat.pts.len, rg->flat.bounds);
                if (!poly_rings_match(cand, src_rv, map_area_bool_match_eps))
                    continue;

                map_area_bool_preserve_match(ec, i, rx, &kept_id, &ln_ix);
            }
        }
    }
}

static bool map_area_bool_link_comp(
        struct map_area_bool_emit_ctx *ec, const struct map_area_bool_comp *comp,
        struct poly_ring_view rv, struct pt interior,
        const struct poly *out_ring_poly, struct map_area_bool_lineage *ln)
{
    const struct map_area_bool_ctx *bctx = ec->bctx;

    for (size_t k = 0; k < comp->ring_ixs.len; ++k) {
        size_t rx = comp->ring_ixs.v[k];
        if (bits_has(&ec->kept.src, rx)) continue;
        const struct map_area_ring_geom *rg = &bctx->src.geom->rings.v[rx];
        struct poly_ring_view src_rv = make_poly_ring_view(
                rg->flat.pts.v, rg->flat.pts.len, rg->flat.bounds);
        if (poly_rings_share_edge(rv, src_rv, map_area_bool_match_eps)) {
            map_area_u32_push_uniq(&ln->src.perim, rg->ring_id);
            bits_set(&ec->matched_src, rx);
        }
    }

    if (ln->is_hole) return true;

    const struct map_area_ring_geom *og = &bctx->src.geom->rings.v[comp->outer_ix];
    struct pt comp_int = map_area_src_ring_sample_pt(bctx->src.geom, comp->outer_ix);
    struct poly_ring_view og_rv = make_poly_ring_view(
            og->flat.pts.v, og->flat.pts.len, og->flat.bounds);
    bool surf_hit = poly_rings_share_edge(rv, og_rv, map_area_bool_match_eps) ||
        poly_contains(&comp->poly, interior);
    if (!surf_hit && comp->poly.rings.len > 1) {
        locus_cleanup(poly_free) struct poly tmp = {0};
        if (!poly_bool(&comp->poly, out_ring_poly, poly_bool_intersect, &tmp))
            return false;
        surf_hit = (tmp.rings.len > 0);
    }
    else if (!surf_hit && poly_contains(&comp->poly, comp_int)) {
        surf_hit = poly_contains(out_ring_poly, comp_int);
    }
    if (surf_hit)
        map_area_u32_push_uniq(&ln->src.surf, og->ring_id);
    return true;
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
        struct poly_ring_view rv = make_poly_ring_view(
                r_pts, r.len, ec->meta->v[i].bounds);
        poly_clear(&out_ring_poly);
        poly_add_ring(&out_ring_poly, r_pts, r.len, poly_ring_outer);

        size_t ln_ix = bctx->lineage->len;
        arr_push(bctx->lineage, ((struct map_area_bool_lineage) {
            .new_id = new_id,
            .is_hole = ec->meta->v[i].is_hole,
        }));

        for (size_t c = 0; c < ec->touched.len; ++c) {
            if (!map_area_bool_link_comp(
                    ec, ec->touched.v[c], rv, ec->meta->v[i].interior,
                    &out_ring_poly, &bctx->lineage->v[ln_ix]))
            {
                return false;
            }
        }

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


// -----------------------------------------------------------------------------
// pick target inheritance & hosted portal remapping
// -----------------------------------------------------------------------------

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
