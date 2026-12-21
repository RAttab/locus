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

struct map_area_bool_group
{
    map_area_bool_u32_arr outer_ids;
    map_area_bool_u32_arr all_ids;
};
typedef arr(struct map_area_bool_group) map_area_bool_group_arr;

struct map_area_bool_lineage
{
    uint32_t new_id;
    bool is_hole;
    uint32_t group_ix;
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

static void map_area_bool_groups_free(map_area_bool_group_arr *groups)
{
    for (size_t i = 0; i < groups->len; ++i) {
        arr_free(&groups->v[i].outer_ids);
        arr_free(&groups->v[i].all_ids);
    }
    arr_free(groups);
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

static bool map_area_bool_mark_touched(
        const struct map_area_geom *src_geom,
        const struct map_curve_flat *op_flat,
        const struct poly *op_poly,
        map_area_bool_comp_arr *comps)
{
    locus_cleanup(poly_free) struct poly isect = {0};
    for (size_t i = 0; i < comps->len; ++i) {
        struct map_area_bool_comp *c = &comps->v[i];
        if (!bbox_intersects(c->bounds, op_flat->bounds)) continue;

        for (size_t k = 0; k < c->ring_ixs.len; ++k) {
            const struct map_area_ring_geom *rg = &src_geom->rings.v[c->ring_ixs.v[k]];
            if (map_area_rings_intersect_edges(&rg->flat, op_flat, nullptr, nullptr)) {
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

static uint32_t map_area_bool_push_group(
        const struct map_area_geom *src_geom,
        const struct map_area_bool_comp *const *comps, size_t count,
        map_area_bool_group_arr *groups)
{
    uint32_t g_ix = (uint32_t) groups->len;
    struct map_area_bool_group g = {0};
    for (size_t c = 0; c < count; ++c) {
        for (size_t k = 0; k < comps[c]->ring_ixs.len; ++k) {
            const struct map_area_ring_geom *rg = &src_geom->rings.v[comps[c]->ring_ixs.v[k]];
            if (!rg->is_hole) arr_push(&g.outer_ids, rg->ring_id);
            arr_push(&g.all_ids, rg->ring_id);
        }
    }
    arr_push(groups, g);
    return g_ix;
}

static bool map_area_bool_emit_poly(
        const struct poly *poly, uint32_t group_ix,
        struct map_area *dst, map_area_bool_lineage_arr *lineage)
{
    if (!poly->rings.len) return true;

    locus_cleanup(arr_cleanup) poly_ring_meta_arr meta = {0};
    poly_classify(poly, &meta);

    locus_cleanup(map_curve_free) struct map_curve curve = {0};
    for (size_t i = 0; i < poly->rings.len; ++i) {
        struct poly_ring r = poly->rings.v[i];
        if (r.len < 3 || !meta.v[i].valid) continue;

        double area = meta.v[i].signed_area;
        bool want_flip = meta.v[i].is_hole ? (area > 0.0) : (area < 0.0);

        map_curve_free(&curve);
        curve.closed = true;
        for (uint32_t j = 0; j < r.len; ++j) {
            uint32_t ix = want_flip ? (r.off + r.len - 1 - j) : (r.off + j);
            struct pt pt = poly->verts.v[ix];
            if (curve.pts.len > 0 && pt_dist2(arr_last(&curve.pts)->pos, pt) <= 1e-24)
                continue;
            map_curve_push(&curve, pt);
        }
        while (curve.pts.len > 1 &&
               pt_dist2(arr_last(&curve.pts)->pos, curve.pts.v[0].pos) <= 1e-24)
        {
            curve.pts.len--;
            curve.segs.len--;
        }
        if (curve.pts.len < 3) continue;

        uint32_t new_id = map_area_add_ring(dst, &curve);
        if (new_id == map_area_ring_nil) return false;
        arr_push(lineage, ((struct map_area_bool_lineage) {
            .new_id = new_id,
            .is_hole = meta.v[i].is_hole,
            .group_ix = group_ix,
        }));
    }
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

struct map_area_bool_ctx
{
    const struct map_area *src;
    const struct map_area_geom *src_geom;
    const struct map_curve *op_cw;
    const struct map_curve *op_ccw;
    const struct poly *op_poly;
    struct pt op_interior;
    enum map_area_bool_op bool_op;
    const map_area_bool_comp_arr *comps;
    struct map_area *dst;
    map_area_bool_group_arr *groups;
    map_area_bool_lineage_arr *lineage;
};

static enum map_area_bool_status map_area_bool_exec(const struct map_area_bool_ctx *ctx)
{
    locus_cleanup(poly_free) struct poly res = {0};

    if (ctx->bool_op == map_area_bool_union || ctx->src_geom->has_error) {
        locus_cleanup(poly_free) struct poly touched_poly = {0};
        locus_cleanup(arr_cleanup) arr(const struct map_area_bool_comp *) touched_list = {0};

        for (size_t i = 0; i < ctx->comps->len; ++i) {
            const struct map_area_bool_comp *c = &ctx->comps->v[i];
            if (!c->touched) {
                if (ctx->bool_op != map_area_bool_intersect)
                    map_area_bool_copy_comp_verbatim(ctx->src, c, ctx->dst);
                continue;
            }
            arr_push(&touched_list, c);
            for (size_t k = 0; k < c->poly.rings.len; ++k) {
                struct poly_ring r = c->poly.rings.v[k];
                poly_add_ring(&touched_poly, c->poly.verts.v + r.off, r.len, r.role);
            }
        }

        if (!touched_list.len) {
            if (ctx->bool_op == map_area_bool_union) {
                for (size_t i = 0; i < ctx->comps->len; ++i) {
                    if (poly_contains(&ctx->comps->v[i].poly, ctx->op_interior))
                        return map_area_bool_ok;
                }
                if (map_area_add_ring(ctx->dst, ctx->op_cw) == map_area_ring_nil)
                    return map_area_bool_overflow;
                return map_area_bool_ok;
            }
            return ctx->dst->rings.len ? map_area_bool_ok : map_area_bool_empty;
        }

        enum poly_bool_op g_op = (ctx->bool_op == map_area_bool_union) ? poly_bool_union
            : (ctx->bool_op == map_area_bool_subtract) ? poly_bool_diff : poly_bool_intersect;
        if (!poly_bool(&touched_poly, ctx->op_poly, g_op, &res))
            return map_area_bool_overflow;
        uint32_t g_ix = map_area_bool_push_group(
                ctx->src_geom, touched_list.v, touched_list.len, ctx->groups);
        if (!map_area_bool_emit_poly(&res, g_ix, ctx->dst, ctx->lineage))
            return map_area_bool_overflow;
        return ctx->dst->rings.len ? map_area_bool_ok : map_area_bool_empty;
    }

    for (size_t i = 0; i < ctx->comps->len; ++i) {
        const struct map_area_bool_comp *c = &ctx->comps->v[i];
        if (!c->touched) {
            if (ctx->bool_op == map_area_bool_subtract)
                map_area_bool_copy_comp_verbatim(ctx->src, c, ctx->dst);
            continue;
        }

        if (ctx->bool_op == map_area_bool_subtract &&
            map_area_bool_sub_fast_hole_ok(ctx->src_geom, c, ctx->op_poly, ctx->op_interior))
        {
            map_area_bool_copy_comp_verbatim(ctx->src, c, ctx->dst);
            uint32_t hole_id = map_area_add_ring(ctx->dst, ctx->op_ccw);
            if (hole_id == map_area_ring_nil) return map_area_bool_overflow;
            uint32_t g_ix = map_area_bool_push_group(ctx->src_geom, &c, 1, ctx->groups);
            arr_push(ctx->lineage, ((struct map_area_bool_lineage) {
                .new_id = hole_id,
                .is_hole = true,
                .group_ix = g_ix,
            }));
            continue;
        }

        enum poly_bool_op g_op = (ctx->bool_op == map_area_bool_subtract)
            ? poly_bool_diff : poly_bool_intersect;
        if (!poly_bool(&c->poly, ctx->op_poly, g_op, &res))
            return map_area_bool_overflow;
        uint32_t g_ix = map_area_bool_push_group(ctx->src_geom, &c, 1, ctx->groups);
        if (!map_area_bool_emit_poly(&res, g_ix, ctx->dst, ctx->lineage))
            return map_area_bool_overflow;
    }

    return ctx->dst->rings.len ? map_area_bool_ok : map_area_bool_empty;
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

static void map_area_bool_inherit_targets(
        struct map_area *dst,
        const map_area_bool_group_arr *groups,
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
                const struct map_area_bool_group *g = &groups->v[ln->group_ix];
                const map_area_bool_u32_arr *src_ids =
                    is_surface ? &g->outer_ids : &g->all_ids;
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

static bool map_area_bool_remap_portals(
        const struct map_area *src,
        const struct map_area_geom *src_geom,
        const struct map_area *dst,
        const struct map_portal *const *hosted_portals, size_t hosted_len,
        double tol,
        map_area_portal_remap_arr *out)
{
    if (!hosted_portals || !hosted_len) return true;

    locus_cleanup(arr_cleanup) arr(struct map_curve_flat) next_flats = {0};
    locus_cleanup(bits_free) struct bits flat_ready = {0};
    arr_resize(&next_flats, dst->rings.len);
    bits_grow(&flat_ready, dst->rings.len);

    bool ok = true;
    for (size_t i = 0; i < hosted_len; ++i) {
        const struct map_portal *p = hosted_portals[i];
        if (!p || p->host.id == map_id_nil) continue;

        size_t op_ix = 0;
        const struct map_area_op *src_op = map_area_find_wall_op(src, p->host.id, &op_ix);
        size_t ring_ix = map_area_ring_index(src, p->host.ring);
        if (!src_op || ring_ix == SIZE_MAX) { ok = false; break; }

        struct map_wall tmp_wall = {
            .id = src_op->id,
            .layer_id = src_op->layer_id,
            .curve = src->rings.v[ring_ix].curve,
            .style = src_op->wall,
        };
        struct map_portal_pose pose = {0};
        if (!map_portal_pose_eval(p, &tmp_wall, &src_geom->rings.v[ring_ix].flat, &pose)) {
            ok = false;
            break;
        }

        const struct map_area_op *dst_op = &dst->ops.v[op_ix];
        if (map_area_ring_find_c(dst, p->host.ring) &&
            map_area_op_targets_ring(dst_op, p->host.ring))
        {
            arr_push(out, ((struct map_area_portal_remap) {
                .portal_id = p->id,
                .detached = false,
                .ring_id = p->host.ring,
                .seg_ix = p->host.seg_ix,
                .seg_t = p->host.seg_t,
            }));
            continue;
        }

        double max_dist = fmax(0.25, map_wall_style_thickness(&src_op->wall));
        double best_d = max_dist;
        uint32_t best_ring_id = map_area_ring_nil;
        struct map_curve_sample best_smp = {0};

        for (size_t r = 0; r < dst->rings.len; ++r) {
            uint32_t rid = dst->rings.v[r].id;
            if (!map_area_op_targets_ring(dst_op, rid)) continue;
            if (!bits_has(&flat_ready, r)) {
                if (!map_curve_flatten(&dst->rings.v[r].curve, tol, &next_flats.v[r]))
                    continue;
                bits_set(&flat_ready, r);
            }
            if (bbox_dist(next_flats.v[r].bounds, pose.base_center) > best_d)
                continue;
            struct map_curve_sample smp = {0};
            double d2 = INFINITY;
            if (map_curve_closest(&next_flats.v[r], pose.base_center, &smp, &d2)) {
                double d = sqrt(d2);
                if (d <= best_d) {
                    best_d = d;
                    best_ring_id = rid;
                    best_smp = smp;
                }
            }
        }

        if (best_ring_id != map_area_ring_nil) {
            arr_push(out, ((struct map_area_portal_remap) {
                .portal_id = p->id,
                .detached = false,
                .ring_id = best_ring_id,
                .seg_ix = best_smp.seg_ix,
                .seg_t = best_smp.seg_t,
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

    for (size_t r = 0; r < next_flats.len; ++r)
        map_curve_flat_free(&next_flats.v[r]);
    return ok;
}


// -----------------------------------------------------------------------------
// map_area_apply_bool
// -----------------------------------------------------------------------------

void map_area_bool_result_free(struct map_area_bool_result *r)
{
    if (!r) return;
    map_area_free(&r->next);
    arr_free(&r->portal_maps);
    *r = (struct map_area_bool_result) {0};
}

bool map_area_apply_bool(
        const struct map_area *src,
        const struct map_curve *operand,
        enum map_area_bool_op op,
        const struct map_portal *const *hosted_portals, size_t hosted_len,
        double tol,
        struct map_area_bool_result *out)
{
    if (!out) return false;
    map_area_bool_result_free(out);

    if (!src || !operand || !map_area_valid(src) ||
        !operand->closed || operand->pts.len < 3 || !map_curve_valid(operand) ||
        op > map_area_bool_intersect || !isfinite(tol))
    {
        out->status = map_area_bool_invalid;
        return false;
    }

    locus_cleanup(map_curve_flat_free) struct map_curve_flat op_flat = {0};
    if (!map_curve_flatten(operand, tol, &op_flat) ||
        op_flat.pts.len < 3 || op_flat.self_hits.len > 0)
    {
        out->status = map_area_bool_invalid;
        return false;
    }

    locus_cleanup(poly_free) struct poly op_poly = {0};
    poly_add_ring(&op_poly, op_flat.pts.v, op_flat.pts.len, poly_ring_outer);

    locus_cleanup(arr_cleanup) poly_ring_meta_arr op_meta = {0};
    poly_classify(&op_poly, &op_meta);
    if (!op_meta.len || !op_meta.v[0].valid || fabs(op_meta.v[0].signed_area) <= 1e-12) {
        out->status = map_area_bool_invalid;
        return false;
    }

    bool op_is_cw = (op_meta.v[0].signed_area > 0.0);
    locus_cleanup(map_curve_free) struct map_curve op_cw =
        map_area_curve_orient(operand, true, op_is_cw);
    locus_cleanup(map_curve_free) struct map_curve op_ccw =
        map_area_curve_orient(operand, false, op_is_cw);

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
    if (!map_area_bool_mark_touched(&src_geom, &op_flat, &op_poly, &comps)) {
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

    locus_cleanup(map_area_bool_groups_free) map_area_bool_group_arr groups = {0};
    locus_cleanup(arr_cleanup) map_area_bool_lineage_arr lineage = {0};

    struct map_area_bool_ctx ctx = {
        .src = src,
        .src_geom = &src_geom,
        .op_cw = &op_cw,
        .op_ccw = &op_ccw,
        .op_poly = &op_poly,
        .op_interior = op_meta.v[0].interior,
        .bool_op = op,
        .comps = &comps,
        .dst = &out->next,
        .groups = &groups,
        .lineage = &lineage,
    };
    enum map_area_bool_status st = map_area_bool_exec(&ctx);
    if (st != map_area_bool_ok) {
        map_area_bool_result_free(out);
        out->status = st;
        return false;
    }

    map_area_bool_inherit_targets(&out->next, &groups, &lineage);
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
