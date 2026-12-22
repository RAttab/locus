/* object.h
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// object
// -----------------------------------------------------------------------------

constexpr double map_object_fallback_dim = 1.0;

struct map_object
{
    map_id id, layer_id, group_id;
    bvh_node spatial_node;
    locus_pad(4);

    struct strbuf name;
    struct map_asset_ref asset;

    struct pt pos;
    double angle;
    double scale;
    struct { bool x, y; } flip;
    locus_pad(2);
    struct rgba tint;
    struct rgba custom_color;
};
typedef arr(struct map_object) map_object_arr;

[[nodiscard]] static inline double map_object_width(const struct map_object *o)
{
    assert(o);
    return map_asset_natural_dim(o->asset.w, map_object_fallback_dim) * o->scale;
}

[[nodiscard]] static inline double map_object_height(const struct map_object *o)
{
    assert(o);
    return map_asset_natural_dim(o->asset.h, map_object_fallback_dim) * o->scale;
}

[[nodiscard]] struct map_object map_object_default(void);
void map_object_free(struct map_object *);
[[nodiscard]] struct map_object map_object_clone(const struct map_object *);
// Compares value fields (including layer_id and group_id), ignoring id/spatial_node.
[[nodiscard]] bool map_object_eq(const struct map_object *, const struct map_object *);
[[nodiscard]] bool map_object_valid(const struct map_object *);
[[nodiscard]] struct bbox map_object_bounds(const struct map_object *);
[[nodiscard]] bool map_object_contains(
        const struct map_object *, struct pt world, double tol);
[[nodiscard]] bool map_object_transform(
        struct map_object *, struct pt pivot, double d_angle, double scale_factor);
