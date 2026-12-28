/* light.h
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants & enums
// -----------------------------------------------------------------------------

constexpr float map_light_falloff          = 1.1f;
constexpr float map_light_halo_falloff     = 2.0f;
constexpr float map_light_min_radius       = 0.1f;
constexpr float map_light_max_radius       = 64.0f;
constexpr float map_light_max_ao_radius    = 16.0f;
constexpr float map_light_max_z            = 32.0f;
constexpr float map_light_max_intensity    = 8.0f;
constexpr float map_light_min_exposure     = 0.25f;
constexpr float map_light_max_exposure     = 2.50f;
constexpr float map_light_min_knee         = 0.20f;
constexpr float map_light_max_shadow_floor = 0.50f;
constexpr float map_light_default_band_soft = 0.20f;
constexpr uint8_t map_light_bands_inherit  = 0U;
constexpr uint8_t map_light_bands_off      = 1U;
constexpr uint8_t map_light_max_bands      = 6U;
constexpr double map_light_marker_r        = 0.4;

enum map_light_kind : uint8_t
{
    map_light_point = 0,
    map_light_cone = 1,
    map_light_len,
};
static_assert(sizeof(enum map_light_kind) == 1);

enum map_light_falloff : uint8_t
{
    map_light_falloff_smooth = 0,
    map_light_falloff_tabletop = 1,
    map_light_falloff_sharp = 2,
    map_light_falloff_len,
};
static_assert(sizeof(enum map_light_falloff) == 1);

enum map_light_band_scope : uint8_t
{
    map_light_bands_all     = 0,
    map_light_bands_indoors = 1,
    map_light_bands_lights  = 2,
    map_light_bands_scope_len,
};
static_assert(sizeof(enum map_light_band_scope) == 1);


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
        float intensity, indoor, azimuth, elevation, softness;
    } sun;
    struct
    {
        bool hard_walls;
        bool obj_shadows;
        bool smooth_obj_edges; // Default true (blur-then-threshold height silhouette)
        bool soft_obj_shadows; // Default true (5-ray stratified horizontal object penumbra)
        bool denoise_shadows;  // Default false (2-pass joint bilateral blur on HDR lightmap)
    } shadows;
    struct {
        bool enabled;
        locus_pad(3);
        float radius, strength;
    } ao;
    struct { // style: flat
        float exposure;                  // [0.25..2.50], default 1.0
        float knee;                      // [0.20..1.00], default 0.80
        float shadow_desat;              // [0.00..1.00], default 0.0
        float shadow_floor;              // [0.00..0.50], default 0.0
        float band_soft;                 // [0.00..1.00], default 0.20
        uint8_t bands;                   // 0 = off, 2..6 = stylized bands
        enum map_light_band_scope scope; // all / indoors / lights
        locus_pad(2);
    } grade;
};

struct map_light
{
    map_id id, group_id;
    bvh_node spatial_node;
    enum map_light_kind kind;
    enum map_light_falloff falloff;
    bool enabled;
    uint8_t style_bands; // 0 = default/inherit, 1 = force off, 2..6 = per-light bands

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
[[nodiscard]] struct str map_light_falloff_str(enum map_light_falloff);
[[nodiscard]] bool map_light_falloff_parse(struct str, enum map_light_falloff *out);
void map_light_falloff_params(enum map_light_falloff, float *out_core, float *out_halo);
[[nodiscard]] struct str map_light_band_scope_str(enum map_light_band_scope);
[[nodiscard]] bool map_light_band_scope_parse(struct str, enum map_light_band_scope *out);

[[nodiscard]] struct map_light_env map_light_env_default(void);
[[nodiscard]] bool map_light_env_eq(
        const struct map_light_env *, const struct map_light_env *);
[[nodiscard]] bool map_light_env_valid(const struct map_light_env *);
[[nodiscard]] bool map_light_env_read(
        struct reader *, bool strict, struct map_light_env *out);
void map_light_env_write_fields(
        struct writer *, const struct map_light_env *, bool compact);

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
