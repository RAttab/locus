/* light.h
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants & enums
// -----------------------------------------------------------------------------

constexpr float map_light_falloff       = 1.1f;
constexpr float map_light_halo_falloff  = 2.0f;
constexpr float map_light_min_radius    = 0.1f;
constexpr float map_light_max_radius    = 64.0f;
constexpr float map_light_max_z         = 32.0f;
constexpr float map_light_max_intensity = 8.0f;
constexpr double map_light_marker_r     = 0.4;

enum map_light_kind : uint8_t
{
    map_light_point = 0,
    map_light_cone = 1,
    map_light_len,
};
static_assert(sizeof(enum map_light_kind) == 1);


// -----------------------------------------------------------------------------
// environment & light entities
// -----------------------------------------------------------------------------

struct map_light_amb
{
    bool enabled;
    locus_pad(3);
    struct rgba color;
    float intensity;
};

struct map_light_env
{
    struct { struct map_light_amb out, in; } ambient;
    struct {
        bool enabled;
        locus_pad(3);
        struct rgba color;
        float intensity, azimuth, elevation, softness;
    } sun;
    struct { bool hard_walls, obj_shadows; } shadows;
    struct {
        bool enabled;
        locus_pad(3);
        float radius, strength;
    } ao;
};

struct map_light
{
    map_id id, group_id;
    bvh_node spatial_node;
    enum map_light_kind kind;
    bool enabled;
    locus_pad(2);

    struct strbuf name;
    struct map_asset_ref cookie;

    struct pt pos;
    float z;
    struct { float outer, core, source; } radius;
    float intensity;
    struct { struct rgba center, edge; } color;
    float angle;
    struct { float spread, soft; } cone;
    locus_pad(4);
};
typedef arr(struct map_light) map_light_arr;


// -----------------------------------------------------------------------------
// light API
// -----------------------------------------------------------------------------

[[nodiscard]] struct str map_light_kind_str(enum map_light_kind);
[[nodiscard]] bool map_light_kind_parse(struct str, enum map_light_kind *out);

[[nodiscard]] struct map_light_env map_light_env_default(void);
[[nodiscard]] bool map_light_env_eq(
        const struct map_light_env *, const struct map_light_env *);
[[nodiscard]] bool map_light_env_valid(const struct map_light_env *);

[[nodiscard]] struct map_light map_light_default(enum map_light_kind);
void map_light_free(struct map_light *);
[[nodiscard]] struct map_light map_light_clone(const struct map_light *);
// Compares value fields (including group_id), ignoring id/spatial_node.
[[nodiscard]] bool map_light_eq(const struct map_light *, const struct map_light *);
[[nodiscard]] bool map_light_valid(const struct map_light *);
[[nodiscard]] struct bbox map_light_bounds(const struct map_light *);
[[nodiscard]] bool map_light_contains(
        const struct map_light *, struct pt world, double tol);
[[nodiscard]] bool map_light_transform(
        struct map_light *, struct pt pivot, double d_angle, double scale_factor);
