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

struct map_wall_style
{
    struct map_asset_ref asset;
    double scale;        // Default 1.0 multiplier on natural asset size (h/256 cells); > 0
    double miter_limit;  // Default 4.0
    enum path_join join; // Default path_join_miter
    bool flip;           // Mirrors texture V across centered wall & end caps
    struct rgba tint;    // Default rgba_white()

    struct {
        struct map_asset_ref asset; // Auto-resolved asset_link_wall_end companion
        bool enabled;               // Default true
    } end_cap;

    struct {
        enum map_wall_height height;
        enum map_wall_light mode;
        struct rgba tint; // Used when mode == map_wall_light_translucent
        double opacity;   // [0..1], default 0.5
    } light;
};

struct map_wall
{
    map_id id;
    map_id layer_id;
    map_id group_id;
    bvh_node spatial_node;
    locus_pad(4);
    uint64_t gen;
    uint64_t cut_gen;

    struct strbuf name;
    struct map_curve curve;
    struct map_wall_style style;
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

[[nodiscard]] static inline bool map_light_resolve_height(
        double layer_shadow_h, float *out_h)
{
    if (isnan(layer_shadow_h) || layer_shadow_h <= 0.0) return false;
    float h = (float) layer_shadow_h;
    if (!f32_is_pos(h) && !isinf(h)) return false;
    *out_h = h;
    return true;
}

[[nodiscard]] static inline bool map_light_resolve_style(
        bool translucent, struct rgba src_tint, double src_opacity,
        struct rgba *out_tint, float *out_opacity)
{
    if (!translucent) {
        *out_tint = make_rgba(0, 0, 0, 255);
        *out_opacity = 1.0f;
        return true;
    }
    float op = (float) locus_bound(src_opacity, 0.0, 1.0);
    if (!(op > 0.0f)) return false;
    *out_tint = src_tint;
    *out_opacity = op;
    return true;
}

[[nodiscard]] static inline double map_wall_style_thickness(const struct map_wall_style *s)
{
    assert(s);
    return map_asset_natural_dim(s->asset.h, map_wall_fallback_thickness) * s->scale;
}

[[nodiscard]] static inline double map_wall_thickness(const struct map_wall *w)
{
    assert(w);
    return map_wall_style_thickness(&w->style);
}

[[nodiscard]] struct map_wall_style map_wall_style_default(void);
void map_wall_style_free(struct map_wall_style *);
[[nodiscard]] struct map_wall_style map_wall_style_clone(const struct map_wall_style *);
[[nodiscard]] bool map_wall_style_eq(
        const struct map_wall_style *, const struct map_wall_style *);
[[nodiscard]] bool map_wall_style_valid(const struct map_wall_style *);

[[nodiscard]] struct map_wall map_wall_default(void);
void map_wall_free(struct map_wall *);
[[nodiscard]] struct map_wall map_wall_clone(const struct map_wall *);
// Compares value fields (group_id, name, curve, style), ignoring id/layer_id/spatial_node.
[[nodiscard]] bool map_wall_eq(const struct map_wall *, const struct map_wall *);
[[nodiscard]] bool map_wall_valid(const struct map_wall *);
[[nodiscard]] struct bbox map_wall_bounds(const struct map_wall *);

struct map_wall_out
{
    struct mesh *mesh;
    map_wall_cap_arr *caps;
    struct map_curve_flat *flat;
};

[[nodiscard]] bool map_wall_build_split(
        const struct map_wall *,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        struct map_wall_out out);

void map_wall_extract_lights(
        const struct map_wall *,
        double layer_shadow_h,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        map_light_wall_arr *out);
