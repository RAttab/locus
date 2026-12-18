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

    double width;               // Default 0.5 world cells; > 0
    double tex_scale;           // Default 1.0 multiplier on natural aspect tile_len
    double miter_limit;         // Default 4.0
    enum path_align align;
    enum path_join join;        // Default path_join_round
    struct rgba tint;           // Default rgba_white()
    struct path_end_opts start_end;
    struct path_end_opts finish_end;
};
typedef arr(struct map_path) map_path_arr;

[[nodiscard]] struct map_path map_path_default(void);
void map_path_free(struct map_path *);
[[nodiscard]] struct map_path map_path_clone(const struct map_path *);
[[nodiscard]] bool map_path_valid(const struct map_path *);
[[nodiscard]] struct bbox map_path_bounds(const struct map_path *);
[[nodiscard]] bool map_path_build_mesh(
        const struct map_path *, double tol,
        struct mesh *out_mesh, struct map_curve_flat *opt_flat);
