/* area_bool.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// component partitioning & operand preparation
// -----------------------------------------------------------------------------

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

static struct map_curve map_area_curve_orient(
        const struct map_curve *src, bool want_cw, bool is_cw)
{
    return (is_cw == want_cw) ? map_curve_clone(src) : map_curve_reverse(src);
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
            if (poly_ring_intersects_poly(map_area_flat_ring_view(&rg->flat), op_poly, op_meta)) {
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


// -----------------------------------------------------------------------------
// boolean execution (curve-preserving fast paths & poly_bool dispatch)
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
        if (ctx->op.kind == map_area_bool_union && !map_area_bool_add_disjoint_op(ctx))
            return map_area_bool_overflow;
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


// -----------------------------------------------------------------------------
// public entrypoints
// -----------------------------------------------------------------------------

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
