/* path.h
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// path
// -----------------------------------------------------------------------------

struct map_path
{
    map_id id;
    map_id layer_id;
    bvh_node spatial_node;
    locus_pad(4);

    struct strbuf name;
    struct map_asset_ref asset;
    struct map_curve curve;

    double scale;               // Default 1.0 multiplier on natural asset size (h/256 cells); > 0
    double miter_limit;         // Default 4.0
    bool flip;                  // Default false; mirrors texture v across centerline
    enum path_join join;        // Default path_join_round
    struct rgba tint;           // Default rgba_white()
    struct { struct path_end_opts start, end; } ends;
};
typedef arr(struct map_path) map_path_arr;

[[nodiscard]] static inline double map_join_miter_pad(enum path_join join, double miter_limit)
{
    return (join == path_join_miter) ? fmax(1.0, miter_limit) : 1.0;
}

[[nodiscard]] static inline double map_path_width(const struct map_path *p)
{
    assert(p);
    return map_asset_natural_dim(p->asset.h, map_path_fallback_width) * p->scale;
}

[[nodiscard]] struct map_path map_path_default(void);
void map_path_free(struct map_path *);
[[nodiscard]] struct map_path map_path_clone(const struct map_path *);
// Compares value fields (name, asset, curve, style/ends), ignoring id/layer_id/spatial_node.
[[nodiscard]] bool map_path_eq(const struct map_path *, const struct map_path *);
[[nodiscard]] bool map_path_valid(const struct map_path *);
[[nodiscard]] struct bbox map_path_bounds(const struct map_path *);
[[nodiscard]] bool map_path_build_mesh(
        const struct map_path *, double tol,
        struct mesh *out_mesh, struct map_curve_flat *opt_flat);
