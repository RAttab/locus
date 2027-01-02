/* object.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// object API
// -----------------------------------------------------------------------------

struct map_object map_object_default(void)
{
    return (struct map_object) {
        .scale = 1.0,
        .tint = rgba_white(),
    };
}

void map_object_free(struct map_object *o)
{
    if (!o) return;
    strbuf_free(&o->name);
    map_asset_ref_free(&o->asset);
    *o = (struct map_object) {0};
}

struct map_object map_object_clone(const struct map_object *src)
{
    assert(src);
    struct map_object dst = {
        .id = src->id,
        .layer_id = src->layer_id,
        .group_id = src->group_id,
        .spatial_node = src->spatial_node,
        .name = strbuf_clone(&src->name),
        .pos = src->pos,
        .angle = src->angle,
        .scale = src->scale,
        .flip = src->flip,
        .tint = src->tint,
        .custom_color = src->custom_color,
    };
    map_asset_ref_copy(&dst.asset, &src->asset);
    return dst;
}

bool map_object_eq(const struct map_object *a, const struct map_object *b)
{
    assert(a && b);
    return a->layer_id == b->layer_id
        && a->group_id == b->group_id
        && str_eq(strbuf_str(&a->name), strbuf_str(&b->name))
        && map_asset_ref_eq(&a->asset, &b->asset)
        && pt_eq(a->pos, b->pos)
        && a->angle == b->angle
        && a->scale == b->scale
        && a->flip.x == b->flip.x
        && a->flip.y == b->flip.y
        && rgba_eq(a->tint, b->tint)
        && rgba_eq(a->custom_color, b->custom_color);
}

bool map_object_valid(const struct map_object *o)
{
    if (!o) return false;
    if (!map_valid_opt_name(strbuf_str(&o->name))) return false;
    if (!map_asset_ref_valid(&o->asset)) return false;
    if (!pt_finite(o->pos) || !isfinite(o->angle) || !f64_is_pos(o->scale))
        return false;
    double w = map_object_width(o);
    double h = map_object_height(o);
    if (!f64_is_pos(w) || !f64_is_pos(h)) return false;
    return bbox_valid(map_obb_bounds(o->pos, w, h, o->angle));
}

struct bbox map_object_bounds(const struct map_object *o)
{
    if (!map_object_valid(o)) return map_bbox_invalid();
    return map_obb_bounds(
            o->pos, map_object_width(o), map_object_height(o), o->angle);
}

bool map_object_contains(const struct map_object *o, struct pt world, double tol)
{
    if (!map_object_valid(o)) return false;
    return map_obb_contains(
            o->pos, map_object_width(o), map_object_height(o), o->angle, world, tol);
}

bool map_object_transform(
        struct map_object *o, struct pt pivot, double d_angle, double scale_factor)
{
    if (!map_object_valid(o)) return false;
    if (!f64_is_pos(scale_factor)) return false;

    struct pt next_pos = o->pos;
    double next_angle = o->angle;
    if (!geom_transform_pose(pivot, d_angle, scale_factor, &next_pos, &next_angle))
        return false;

    double next_scale = o->scale * scale_factor;
    if (!f64_is_pos(next_scale)) return false;

    struct map_object cand = *o;
    cand.pos = next_pos;
    cand.angle = next_angle;
    cand.scale = next_scale;
    if (!map_object_valid(&cand)) return false;

    o->pos = next_pos;
    o->angle = next_angle;
    o->scale = next_scale;
    return true;
}
