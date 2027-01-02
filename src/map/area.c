/* area.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// area op lifecycle & validation
// -----------------------------------------------------------------------------

static struct map_area_floor_op map_area_floor_op_default(void)
{
    return (struct map_area_floor_op) {
        .scale = 1.0,
        .tint = rgba_white(),
        .border = { .enabled = true, .scale = 1.0 },
    };
}

static struct map_area_scatter_op map_area_scatter_op_default(void)
{
    return (struct map_area_scatter_op) {
        .seed = 0x9E3779B97F4A7C15ULL,
        .density = 0.5,
        .spread = 0.85,
        .scale = { .min = 0.85, .max = 1.15 },
        .rot = { .min = -M_PI, .max = M_PI },
        .contain = true,
        .tint = rgba_white(),
    };
}

static void map_area_floor_op_free(struct map_area_floor_op *f)
{
    map_asset_ref_free(&f->asset);
    map_asset_ref_free(&f->border.asset);
}

static void map_area_scatter_op_free(struct map_area_scatter_op *s)
{
    for (size_t i = 0; i < s->palette.len; ++i)
        map_asset_ref_free(&s->palette.v[i].asset);
    arr_free(&s->palette);
}

static struct map_area_floor_op map_area_floor_op_clone(const struct map_area_floor_op *src)
{
    struct map_area_floor_op dst = {
        .scale = src->scale,
        .rotation = src->rotation,
        .tint = src->tint,
        .border = {
            .enabled = src->border.enabled,
            .flip = src->border.flip,
            .scale = src->border.scale,
        },
    };
    map_asset_ref_copy(&dst.asset, &src->asset);
    map_asset_ref_copy(&dst.border.asset, &src->border.asset);
    return dst;
}

static struct map_area_scatter_op map_area_scatter_op_clone(const struct map_area_scatter_op *src)
{
    struct map_area_scatter_op dst = {
        .seed = src->seed,
        .density = src->density,
        .spread = src->spread,
        .scale = src->scale,
        .rot = src->rot,
        .flip = src->flip,
        .contain = src->contain,
        .tint = src->tint,
        .custom_color = src->custom_color,
        .margin = src->margin,
    };
    arr_reserve(&dst.palette, src->palette.len);
    for (size_t i = 0; i < src->palette.len; ++i) {
        struct map_scatter_entry e = { .weight = src->palette.v[i].weight };
        map_asset_ref_copy(&e.asset, &src->palette.v[i].asset);
        arr_push(&dst.palette, e);
    }
    return dst;
}

static bool map_area_floor_op_eq(
        const struct map_area_floor_op *a, const struct map_area_floor_op *b)
{
    return map_asset_ref_eq(&a->asset, &b->asset)
        && a->scale == b->scale && a->rotation == b->rotation
        && rgba_eq(a->tint, b->tint)
        && map_asset_ref_eq(&a->border.asset, &b->border.asset)
        && a->border.enabled == b->border.enabled
        && a->border.flip == b->border.flip
        && a->border.scale == b->border.scale;
}

static bool map_area_scatter_op_eq(
        const struct map_area_scatter_op *a, const struct map_area_scatter_op *b)
{
    if (a->seed != b->seed || a->density != b->density || a->spread != b->spread ||
        a->scale.min != b->scale.min || a->scale.max != b->scale.max ||
        a->rot.min != b->rot.min || a->rot.max != b->rot.max ||
        a->flip.h != b->flip.h || a->flip.v != b->flip.v ||
        a->contain != b->contain ||
        !rgba_eq(a->tint, b->tint) || !rgba_eq(a->custom_color, b->custom_color) ||
        a->margin != b->margin || a->palette.len != b->palette.len)
        return false;

    for (size_t i = 0; i < a->palette.len; ++i) {
        if (a->palette.v[i].weight != b->palette.v[i].weight ||
            !map_asset_ref_eq(&a->palette.v[i].asset, &b->palette.v[i].asset))
            return false;
    }
    return true;
}

static bool map_area_floor_op_valid(const struct map_area_floor_op *f)
{
    if (!map_asset_ref_valid(&f->asset) || !f64_is_pos(f->scale) || !isfinite(f->rotation))
        return false;
    if (!f64_is_pos(map_asset_natural_dim(f->asset.w, 1.0) * f->scale) ||
        !f64_is_pos(map_asset_natural_dim(f->asset.h, 1.0) * f->scale))
        return false;
    if (!map_asset_ref_valid(&f->border.asset) || !f64_is_pos(f->border.scale))
        return false;
    double bw = map_area_floor_border_width(f);
    return f64_is_pos(bw) && f64_is_pos(map_asset_tile_len(&f->border.asset, bw, f->border.scale));
}

static bool map_area_scatter_op_valid(const struct map_area_scatter_op *s)
{
    if (!s->seed) return false;
    if (!isfinite(s->density) || s->density < map_area_scatter_min_density ||
        s->density > map_area_scatter_max_density)
        return false;
    if (!isfinite(s->spread) || s->spread < 0.0 || s->spread > 1.0) return false;
    if (!f64_is_pos(s->scale.min) || !f64_is_pos(s->scale.max) || s->scale.max < s->scale.min)
        return false;
    if (!isfinite(s->rot.min) || !isfinite(s->rot.max) ||
        s->rot.max < s->rot.min || !isfinite(s->rot.max - s->rot.min))
        return false;
    if (!isfinite(s->margin)) return false;

    for (size_t i = 0; i < s->palette.len; ++i) {
        const struct map_scatter_entry *e = &s->palette.v[i];
        if (!map_asset_ref_valid(&e->asset) || !isfinite(e->weight) || e->weight < 0.0)
            return false;
        double min_hw = 0.5 * map_asset_natural_dim(e->asset.w, 1.0) * s->scale.min;
        double min_hh = 0.5 * map_asset_natural_dim(e->asset.h, 1.0) * s->scale.min;
        double w = map_asset_natural_dim(e->asset.w, 1.0) * s->scale.max;
        double h = map_asset_natural_dim(e->asset.h, 1.0) * s->scale.max;
        if (!f64_is_pos(min_hw) || !f64_is_pos(min_hh) ||
            !f64_is_pos(w) || !f64_is_pos(h) || !isfinite(hypot(w, h)))
            return false;
    }
    return true;
}

struct map_area_op map_area_op_default(enum map_area_op_kind kind)
{
    struct map_area_op op = {
        .kind = kind,
        .target = { .mode = map_area_target_all },
    };
    switch (kind)
    {
    case map_area_op_floor: { op.floor = map_area_floor_op_default(); break; }
    case map_area_op_wall: { op.wall = map_wall_style_default(); break; }
    case map_area_op_path: { op.path = map_path_style_default(); break; }
    case map_area_op_scatter: { op.scatter = map_area_scatter_op_default(); break; }
    default: { assert(false); }
    }
    return op;
}

void map_area_op_free(struct map_area_op *op)
{
    if (!op) return;
    strbuf_free(&op->name);
    arr_free(&op->target.ring_ids);
    switch (op->kind)
    {
    case map_area_op_floor: { map_area_floor_op_free(&op->floor); break; }
    case map_area_op_wall: { map_wall_style_free(&op->wall); break; }
    case map_area_op_path: { map_path_style_free(&op->path); break; }
    case map_area_op_scatter: { map_area_scatter_op_free(&op->scatter); break; }
    default: { break; }
    }
    *op = (struct map_area_op) {0};
}

struct map_area_op map_area_op_clone(const struct map_area_op *src)
{
    assert(src);
    struct map_area_op dst = {
        .id = src->id,
        .layer_id = src->layer_id,
        .spatial_node = src->spatial_node,
        .kind = src->kind,
        .gen = src->gen,
        .cut_gen = src->cut_gen,
        .name = strbuf_clone(&src->name),
        .target = { .mode = src->target.mode },
    };
    arr_copy(&dst.target.ring_ids, &src->target.ring_ids);

    switch (src->kind)
    {
    case map_area_op_floor: { dst.floor = map_area_floor_op_clone(&src->floor); break; }
    case map_area_op_wall: { dst.wall = map_wall_style_clone(&src->wall); break; }
    case map_area_op_path: { dst.path = map_path_style_clone(&src->path); break; }
    case map_area_op_scatter: { dst.scatter = map_area_scatter_op_clone(&src->scatter); break; }
    default: { assert(false); }
    }
    return dst;
}

bool map_area_op_eq(const struct map_area_op *a, const struct map_area_op *b)
{
    assert(a && b);
    if (a->kind != b->kind || a->target.mode != b->target.mode) return false;
    if (!str_eq(strbuf_str(&a->name), strbuf_str(&b->name))) return false;
    if (a->target.ring_ids.len != b->target.ring_ids.len) return false;
    for (size_t i = 0; i < a->target.ring_ids.len; ++i) {
        if (a->target.ring_ids.v[i] != b->target.ring_ids.v[i]) return false;
    }

    switch (a->kind)
    {
    case map_area_op_floor: { return map_area_floor_op_eq(&a->floor, &b->floor); }
    case map_area_op_wall: { return map_wall_style_eq(&a->wall, &b->wall); }
    case map_area_op_path: { return map_path_style_eq(&a->path, &b->path); }
    case map_area_op_scatter: { return map_area_scatter_op_eq(&a->scatter, &b->scatter); }
    default: { return false; }
    }
}

bool map_area_op_valid(const struct map_area_op *op)
{
    if (!op || op->kind >= map_area_op_len || op->target.mode > map_area_target_pick)
        return false;
    if (!map_valid_opt_name(strbuf_str(&op->name))) return false;
    for (size_t i = 0; i < op->target.ring_ids.len; ++i) {
        if (op->target.ring_ids.v[i] == map_area_ring_nil) return false;
    }

    switch (op->kind)
    {
    case map_area_op_floor: { return map_area_floor_op_valid(&op->floor); }
    case map_area_op_wall: { return map_wall_style_valid(&op->wall); }
    case map_area_op_path: { return map_path_style_valid(&op->path); }
    case map_area_op_scatter: { return map_area_scatter_op_valid(&op->scatter); }
    default: { return false; }
    }
}

static double map_area_op_pad(const struct map_area_op *op)
{
    switch (op->kind)
    {
    case map_area_op_floor: {
        if (!op->floor.border.enabled || strbuf_empty(&op->floor.border.asset.uri))
            return 0.0;
        return 0.5 * map_area_floor_border_width(&op->floor);
    }
    case map_area_op_wall: {
        return 0.5 * map_wall_style_thickness(&op->wall) *
            map_join_miter_pad(op->wall.join, op->wall.miter_limit);
    }
    case map_area_op_path: {
        return 0.5 * map_path_style_width(&op->path) *
            map_join_miter_pad(op->path.join, op->path.miter_limit);
    }
    case map_area_op_scatter: {
        double max_hd = 1.0;
        if (op->scatter.palette.len > 0) {
            max_hd = 0.0;
            for (size_t i = 0; i < op->scatter.palette.len; ++i) {
                const struct map_asset_ref *a = &op->scatter.palette.v[i].asset;
                double w = map_asset_natural_dim(a->w, 1.0) * op->scatter.scale.max;
                double h = map_asset_natural_dim(a->h, 1.0) * op->scatter.scale.max;
                double hd = 0.5 * hypot(w, h);
                if (!isfinite(hd)) return INFINITY;
                if (hd > max_hd) max_hd = hd;
            }
            if (!f64_is_pos(max_hd)) max_hd = 1.0;
        }
        if (op->scatter.contain) {
            if (op->scatter.margin >= 0.0) return 0.0;
            return fmin(max_hd, -op->scatter.margin * M_SQRT2);
        }
        return fmax(0.0, -op->scatter.margin) + max_hd;
    }
    default: { return 0.0; }
    }
}

static inline struct bbox map_area_bbox_invalid(void)
{
    return make_bbox(NAN, NAN, NAN, NAN);
}

struct bbox map_area_op_bounds(
        const struct map_area *area, const struct map_area_op *op)
{
    if (!area || !op || !map_area_valid(area) || !map_area_op_valid(op))
        return map_area_bbox_invalid();

    double pad = map_area_op_pad(op);
    if (!isfinite(pad)) return map_area_bbox_invalid();

    // Floor/Scatter Pick ops conservatively union all area rings so has_error
    // protruding holes never extend outside the BVH bbox.
    bool per_ring = (op->kind == map_area_op_wall || op->kind == map_area_op_path) &&
        op->target.mode == map_area_target_pick;
    if (per_ring) {
        bool any = false;
        struct bbox bb = bbox_nil();
        for (size_t i = 0; i < area->rings.len; ++i) {
            const struct map_area_ring *ring = &area->rings.v[i];
            if (!map_area_op_targets_ring(op, ring->id)) continue;
            struct bbox rb = map_curve_bounds(&ring->curve, pad);
            if (!bbox_valid(rb)) return map_area_bbox_invalid();
            bb = any ? bbox_union(bb, rb) : rb;
            any = true;
        }
        if (any) return bb;
    }

    struct bbox abb = map_area_bounds(area);
    if (!bbox_valid(abb)) return map_area_bbox_invalid();
    struct bbox pbb = bbox_pad(abb, pad);
    return bbox_valid(pbb) ? pbb : map_area_bbox_invalid();
}


// -----------------------------------------------------------------------------
// area lifecycle, validation, & lookup
// -----------------------------------------------------------------------------

struct map_area map_area_default(void)
{
    return (struct map_area) {
        .next_ring_id = 1,
    };
}

void map_area_free(struct map_area *a)
{
    if (!a) return;
    strbuf_free(&a->name);
    for (size_t i = 0; i < a->rings.len; ++i)
        map_curve_free(&a->rings.v[i].curve);
    arr_free(&a->rings);
    for (size_t i = 0; i < a->ops.len; ++i)
        map_area_op_free(&a->ops.v[i]);
    arr_free(&a->ops);
    *a = (struct map_area) {0};
}

struct map_area map_area_clone(const struct map_area *src)
{
    assert(src);
    struct map_area dst = {
        .id = src->id,
        .spatial_node = src->spatial_node,
        .next_ring_id = src->next_ring_id,
        .roofed = src->roofed,
        .gen = src->gen,
        .origin = src->origin,
        .name = strbuf_clone(&src->name),
    };
    arr_reserve(&dst.rings, src->rings.len);
    for (size_t i = 0; i < src->rings.len; ++i) {
        arr_push(&dst.rings, ((struct map_area_ring) {
            .id = src->rings.v[i].id,
            .curve = map_curve_clone(&src->rings.v[i].curve),
        }));
    }
    arr_reserve(&dst.ops, src->ops.len);
    for (size_t i = 0; i < src->ops.len; ++i)
        arr_push(&dst.ops, map_area_op_clone(&src->ops.v[i]));
    return dst;
}

bool map_area_eq(const struct map_area *a, const struct map_area *b)
{
    assert(a && b);
    if (a->next_ring_id != b->next_ring_id || a->roofed != b->roofed ||
        !pt_eq(a->origin, b->origin) ||
        !str_eq(strbuf_str(&a->name), strbuf_str(&b->name)) ||
        a->rings.len != b->rings.len || a->ops.len != b->ops.len)
        return false;

    for (size_t i = 0; i < a->rings.len; ++i) {
        if (a->rings.v[i].id != b->rings.v[i].id ||
            !map_curve_eq(&a->rings.v[i].curve, &b->rings.v[i].curve))
            return false;
    }
    for (size_t i = 0; i < a->ops.len; ++i) {
        if (!map_area_op_eq(&a->ops.v[i], &b->ops.v[i])) return false;
    }
    return true;
}

static bool map_area_rings_valid(const struct map_area *a)
{
    if (a->next_ring_id == 0 || !a->rings.len) return false;
    for (size_t i = 0; i < a->rings.len; ++i) {
        const struct map_area_ring *r = &a->rings.v[i];
        if (r->id == map_area_ring_nil || r->id >= a->next_ring_id) return false;
        if (!r->curve.closed || r->curve.pts.len < 3 || !map_curve_valid(&r->curve))
            return false;
        for (size_t j = 0; j < i; ++j) {
            if (a->rings.v[j].id == r->id) return false;
        }
    }
    return true;
}

bool map_area_valid(const struct map_area *a)
{
    if (!a || !pt_finite(a->origin) || !map_valid_opt_name(strbuf_str(&a->name)))
        return false;
    if (!map_area_rings_valid(a)) return false;

    for (size_t i = 0; i < a->ops.len; ++i) {
        if (!map_area_op_valid(&a->ops.v[i])) return false;
    }
    return true;
}

struct bbox map_area_bounds(const struct map_area *a)
{
    if (!map_area_valid(a)) return map_area_bbox_invalid();

    bool any = false;
    struct bbox bb = bbox_nil();
    for (size_t i = 0; i < a->rings.len; ++i) {
        struct bbox rb = map_curve_bounds(&a->rings.v[i].curve, 0.0);
        if (!bbox_valid(rb)) return map_area_bbox_invalid();
        bb = any ? bbox_union(bb, rb) : rb;
        any = true;
    }
    return any ? bb : map_area_bbox_invalid();
}

static bool map_area_curve_can_shift(const struct map_curve *c, struct pt delta)
{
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
    return true;
}

bool map_area_shift(struct map_area *a, double dx, double dy)
{
    if (!a || !f64_all_finite(dx, dy)) return false;
    struct pt delta = make_pt(dx, dy);
    struct pt next_origin = pt_add(a->origin, delta);
    if (!pt_finite(next_origin)) return false;

    for (size_t i = 0; i < a->rings.len; ++i) {
        if (!map_area_curve_can_shift(&a->rings.v[i].curve, delta))
            return false;
    }
    for (size_t i = 0; i < a->rings.len; ++i) {
        bool ok = map_curve_shift(&a->rings.v[i].curve, dx, dy);
        assert(ok);
    }
    a->origin = next_origin;
    return true;
}

size_t map_area_ring_index(const struct map_area *a, uint32_t ring_id)
{
    if (!a || ring_id == map_area_ring_nil) return SIZE_MAX;
    for (size_t i = 0; i < a->rings.len; ++i) {
        if (a->rings.v[i].id == ring_id) return i;
    }
    return SIZE_MAX;
}

struct map_area_ring *map_area_ring_find(struct map_area *a, uint32_t ring_id)
{
    return (struct map_area_ring *) map_area_ring_find_c(a, ring_id);
}

const struct map_area_ring *map_area_ring_find_c(const struct map_area *a, uint32_t ring_id)
{
    size_t ix = map_area_ring_index(a, ring_id);
    return (ix != SIZE_MAX) ? &a->rings.v[ix] : nullptr;
}

uint32_t map_area_add_ring(struct map_area *a, const struct map_curve *curve)
{
    if (!a || !curve || !curve->closed || curve->pts.len < 3 || !map_curve_valid(curve))
        return map_area_ring_nil;
    if (a->next_ring_id == 0) a->next_ring_id = 1;
    if (a->next_ring_id == UINT32_MAX) return map_area_ring_nil;

    uint32_t id = a->next_ring_id++;
    arr_push(&a->rings, ((struct map_area_ring) {
        .id = id,
        .curve = map_curve_clone(curve),
    }));
    return id;
}

bool map_area_op_targets_ring(const struct map_area_op *op, uint32_t ring_id)
{
    if (!op || ring_id == map_area_ring_nil) return false;
    if (op->target.mode == map_area_target_all) return true;
    for (size_t i = 0; i < op->target.ring_ids.len; ++i) {
        if (op->target.ring_ids.v[i] == ring_id) return true;
    }
    return false;
}

void map_area_op_toggle_target(struct map_area_op *op, uint32_t ring_id)
{
    if (!op || ring_id == map_area_ring_nil) return;
    for (size_t i = 0; i < op->target.ring_ids.len; ++i) {
        if (op->target.ring_ids.v[i] == ring_id) {
            arr_erase(&op->target.ring_ids, i);
            return;
        }
    }
    arr_push(&op->target.ring_ids, ring_id);
}


// -----------------------------------------------------------------------------
// geometry evaluation & target polygons
// -----------------------------------------------------------------------------

void map_area_geom_free(struct map_area_geom *g)
{
    if (!g) return;
    poly_free(&g->poly);
    arr_free(&g->meta);
    for (size_t i = 0; i < g->rings.len; ++i) {
        map_curve_flat_free(&g->rings.v[i].flat);
        arr_free(&g->rings.v[i].cross_hits);
    }
    arr_free(&g->rings);
    *g = (struct map_area_geom) {0};
}

struct map_area_cross_ctx
{
    const struct map_curve_flat *fa, *fb;
    struct map_area_ring_geom *ra, *rb;
};

static void map_area_record_cross_hit(size_t ea, size_t eb, void *ctx)
{
    struct map_area_cross_ctx *c = ctx;
    if (c->ra && ea < c->fa->edge.seg.len)
        arr_push(&c->ra->cross_hits, c->fa->edge.seg.v[ea]);
    if (c->rb && eb < c->fb->edge.seg.len)
        arr_push(&c->rb->cross_hits, c->fb->edge.seg.v[eb]);
}

static bool map_area_rings_intersect_edges(
        const struct map_curve_flat *fa, const struct map_curve_flat *fb,
        struct map_area_ring_geom *opt_ra, struct map_area_ring_geom *opt_rb)
{
    if (!fa->edge.seg.len || !fb->edge.seg.len) return false;
    struct poly_ring_view va = make_poly_ring_view(fa->pts.v, fa->edge.seg.len, fa->bounds);
    struct poly_ring_view vb = make_poly_ring_view(fb->pts.v, fb->edge.seg.len, fb->bounds);
    if (!opt_ra && !opt_rb)
        return poly_rings_intersect(va, vb, nullptr, nullptr);

    struct map_area_cross_ctx ctx = { .fa = fa, .fb = fb, .ra = opt_ra, .rb = opt_rb };
    return poly_rings_intersect(va, vb, map_area_record_cross_hit, &ctx);
}

bool map_area_eval_geom(
        const struct map_area *a, double tol, struct map_area_geom *out)
{
    if (!out) return false;
    map_area_geom_free(out);
    if (!a || !map_area_valid(a) || !isfinite(tol)) return false;

    arr_reserve(&out->rings, a->rings.len);
    for (size_t i = 0; i < a->rings.len; ++i) {
        struct map_area_ring_geom rg = {
            .ring_id = a->rings.v[i].id,
            .parent_ix = UINT32_MAX,
        };
        if (!map_curve_flatten(&a->rings.v[i].curve, tol, &rg.flat)) {
            map_area_geom_free(out);
            return false;
        }
        (void) poly_begin_ring(&out->poly, poly_ring_auto);
        for (size_t k = 0; k < rg.flat.pts.len; ++k)
            poly_push(&out->poly, rg.flat.pts.v[k]);
        out->bounds = (i == 0) ? rg.flat.bounds : bbox_union(out->bounds, rg.flat.bounds);
        arr_push(&out->rings, rg);
    }

    poly_classify(&out->poly, &out->meta);
    assert(out->meta.len == out->rings.len);

    for (size_t i = 0; i < out->rings.len; ++i) {
        struct map_area_ring_geom *rg = &out->rings.v[i];
        const struct poly_ring_meta *m = &out->meta.v[i];
        rg->parent_ix = m->parent;
        rg->depth = m->depth;
        rg->is_hole = m->is_hole;
        rg->island_id = !m->is_hole ? rg->ring_id
            : (m->parent < out->rings.len ? out->rings.v[m->parent].ring_id : map_area_ring_nil);
    }

    for (size_t i = 0; i < out->rings.len; ++i) {
        for (size_t j = i + 1; j < out->rings.len; ++j) {
            (void) map_area_rings_intersect_edges(
                    &out->rings.v[i].flat, &out->rings.v[j].flat,
                    &out->rings.v[i], &out->rings.v[j]);
        }
    }

    for (size_t i = 0; i < out->rings.len; ++i) {
        struct map_area_ring_geom *rg = &out->rings.v[i];
        arr_sort(&rg->cross_hits, map_curve_cmp_u32);
        arr_unique(&rg->cross_hits, map_curve_cmp_u32);
        rg->has_error = (rg->flat.self_hits.len > 0 || rg->cross_hits.len > 0);
        out->has_error |= rg->has_error;
    }
    return true;
}

static bool map_area_ring_included(
        const struct map_area_geom *geom, size_t ix, const struct map_area_op *op)
{
    if (!op || op->target.mode == map_area_target_all) return true;
    const struct map_area_ring_geom *rg = &geom->rings.v[ix];
    if (op->kind == map_area_op_floor || op->kind == map_area_op_scatter)
        return map_area_op_targets_ring(op, rg->island_id);
    return map_area_op_targets_ring(op, rg->ring_id);
}

static bool map_area_extract_poly(
        const struct map_area_geom *geom, const struct map_area_op *op, struct poly *out)
{
    if (!out) return false;
    poly_clear(out);
    if (!geom || !geom->rings.len) return false;

    for (size_t i = 0; i < geom->rings.len; ++i) {
        if (!map_area_ring_included(geom, i, op)) continue;
        const struct map_area_ring_geom *rg = &geom->rings.v[i];
        if (rg->flat.pts.len < 3) continue;
        enum poly_ring_role role = rg->is_hole ? poly_ring_hole : poly_ring_outer;
        poly_add_ring(out, rg->flat.pts.v, rg->flat.pts.len, role);
    }

    if (out->rings.len > 0 && geom->has_error) {
        if (!poly_clean(out, out)) return false;
    }
    return true;
}

bool map_area_target_poly(
        const struct map_area_geom *geom, const struct map_area_op *op, struct poly *out)
{
    if (!op) return false;
    return map_area_extract_poly(geom, op, out);
}

bool map_area_roof_poly(const struct map_area_geom *geom, struct poly *out)
{
    return map_area_extract_poly(geom, nullptr, out);
}
