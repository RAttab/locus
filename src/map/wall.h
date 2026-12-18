/* wall.h
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// wall & light occluder types
// -----------------------------------------------------------------------------

enum map_wall_height : uint8_t
{
    map_wall_height_infinite = 0, // Blocks light at all elevations
    map_wall_height_layer,        // Uses owning map_layer.shadow_h
};
static_assert(sizeof(enum map_wall_height) == 1);

enum map_wall_light : uint8_t
{
    map_wall_light_opaque = 0,
    map_wall_light_translucent,
    map_wall_light_none,
};
static_assert(sizeof(enum map_wall_light) == 1);

// Headless counterpart matching engine/light.h struct render_light_wall.
struct map_light_wall
{
    struct pt a, b;
    float height;      // INFINITY or layer shadow_h
    struct rgba tint;
    float opacity;     // (0 .. 1]
    float bleed;
};
typedef arr(struct map_light_wall) map_light_wall_arr;

struct map_wall
{
    map_id id;
    map_id layer_id;
    bvh_node spatial_node;
    locus_pad(4);

    struct strbuf name;
    struct map_asset_ref asset;
    struct map_asset_ref end_cap; // Auto-resolved asset_link_wall_end companion (empty if none)
    struct map_curve curve;

    double thickness;             // Default 0.25 world cells
    double tex_scale;             // Default 1.0
    double miter_limit;           // Default 4.0
    enum path_align align;        // Center (top-down) | Left / Right (perspective)
    enum path_join join;          // Default path_join_miter
    enum map_wall_height height_mode;
    enum map_wall_light light_mode;
    bool flip;                    // Swaps Left <-> Right; mirrors V on Center
    bool end_caps;                // Default true
    struct rgba tint;             // Default rgba_white()
    struct rgba light_tint;       // Used when light_mode == map_wall_light_translucent
    double light_opacity;         // [0..1], default 0.5
};
typedef arr(struct map_wall) map_wall_arr;

struct map_wall_cap
{
    struct pt pos;   // Centered across wall cross-section at endpoint
    double angle;    // Outward tangent angle [rad]
    bool start_cap;  // true = start endpoint (-tan); false = end endpoint (+tan)
};
typedef arr(struct map_wall_cap) map_wall_cap_arr;

struct map_portal;


// -----------------------------------------------------------------------------
// wall API
// -----------------------------------------------------------------------------

[[nodiscard]] struct map_wall map_wall_default(void);
void map_wall_free(struct map_wall *);
[[nodiscard]] struct map_wall map_wall_clone(const struct map_wall *);
[[nodiscard]] bool map_wall_valid(const struct map_wall *);
[[nodiscard]] struct bbox map_wall_bounds(const struct map_wall *);
[[nodiscard]] enum path_align map_wall_effective_align(const struct map_wall *);

[[nodiscard]] bool map_wall_build_split(
        const struct map_wall *,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        struct mesh *out_mesh,
        map_wall_cap_arr *out_caps,
        struct map_curve_flat *opt_flat);

void map_wall_extract_lights(
        const struct map_wall *,
        double layer_shadow_h,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        map_light_wall_arr *out);
