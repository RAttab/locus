/* path.h
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// path
// -----------------------------------------------------------------------------

struct map_path_style
{
    struct map_asset_ref asset;
    double scale;        // Default 1.0 multiplier on natural asset size (h/256 cells); > 0
    double miter_limit;  // Default 4.0
    bool flip;           // Mirrors texture v across centerline
    enum path_join join; // Default path_join_round
    struct rgba tint;    // Default rgba_white()
    struct { struct path_end_opts start, end; } ends;
};

struct map_path
{
    map_id id;
    map_id layer_id;
    map_id group_id;
    bvh_node spatial_node;
    locus_pad(4);
    uint64_t gen;

    struct strbuf name;
    struct map_curve curve;
    struct map_path_style style;
};
typedef arr(struct map_path) map_path_arr;

[[nodiscard]] static inline double map_join_miter_pad(enum path_join join, double miter_limit)
{
    return (join == path_join_miter) ? fmax(1.0, miter_limit) : 1.0;
}

[[nodiscard]] static inline double map_path_style_width(const struct map_path_style *s)
{
    assert(s);
    return map_asset_natural_dim(s->asset.h, map_path_fallback_width) * s->scale;
}

[[nodiscard]] static inline double map_path_width(const struct map_path *p)
{
    assert(p);
    return map_path_style_width(&p->style);
}

[[nodiscard]] struct map_path_style map_path_style_default(void);
void map_path_style_free(struct map_path_style *);
[[nodiscard]] struct map_path_style map_path_style_clone(const struct map_path_style *);
[[nodiscard]] bool map_path_style_eq(
        const struct map_path_style *, const struct map_path_style *);
[[nodiscard]] bool map_path_style_valid(const struct map_path_style *);

[[nodiscard]] struct map_path map_path_default(void);
void map_path_free(struct map_path *);
[[nodiscard]] struct map_path map_path_clone(const struct map_path *);
// Compares value fields (group_id, name, curve, style), ignoring id/layer_id/spatial_node.
[[nodiscard]] bool map_path_eq(const struct map_path *, const struct map_path *);
[[nodiscard]] bool map_path_valid(const struct map_path *);
[[nodiscard]] struct bbox map_path_bounds(const struct map_path *);
[[nodiscard]] bool map_path_build_mesh(
        const struct map_path *, double tol,
        struct mesh *out_mesh, struct map_curve_flat *opt_out_flat);
