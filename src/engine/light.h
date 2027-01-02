/* light.h
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// config & types
// -----------------------------------------------------------------------------

struct render_light;

struct render_light_opts
{
    struct dim viewport;          // Output physical pixel dimensions (> 0)
    struct render_proj world_area; // Visible camera world rect [x0, y0, w, h]
    float scale;                  // 0 -> 1.0f (e.g. 1.0f crisp, 0.5f fast, 0.25f software GL)
    float overscan;               // World-space margin M_pad around world_area for off-screen props
    float alpha_cut;              // 0 -> 0.2f silhouette alpha cutoff (applied during Pass 1 obj_* stamping)
    bool disable_obj_shadows;     // Quality knob: skip Pass 1 height-buffer raymarching
    bool disable_contact_ao;      // Quality knob: skip Pass 2 contact AO (clear to ambient)
    bool hard_wall_shadows;       // Quality knob: single-ray wall check instead of 32-column penumbra
    bool crisp_obj_alpha;         // Quality knob: smoothstep-ramp blurred sprite alpha to solid (Pass 1 stamp time)
    bool soft_obj_shadows;        // Quality knob: 5-ray IGN-jittered horizontal object penumbra
    bool denoise_shadows;         // Quality knob: 2-pass joint bilateral blur on HDR lightmap
    bool fast_ao;                 // Quality knob: 4-dir 1-ring HBAO + binned wall AO
    uint16_t max_march_steps;     // 0 -> 64 (caps mip-accelerated raymarch iterations)
    uint8_t roof_sun_taps;        // 0 -> 32 (8/16 for fast live tiers)
    uint8_t max_transit_steps;    // 0 -> 128 (32/64 for fast live tiers)
    struct { float x, y; } noise_offset; // World-grid IGN phase alignment (default {0, 0})
};

struct render_light_amb
{
    struct rgba color;
    float intensity;
};

struct render_light_env // style: flat
{
    struct
    {
        struct render_light_amb out; // Linearized outdoor ambient (used everywhere if roof_mask == nullptr)
        struct render_light_amb in;  // Linearized indoor ambient (where roof_mask == 1)
    } ambient;

    const struct render_target *roof_mask; // Optional R8 target: 0 = outdoors, 1 = indoors
    uint64_t roof_gen;                     // Monotonic version of roof_mask contents (0 if unused)
    struct render_proj roof_area;          // World rect for roof_mask (nil -> render_target_area)
    float roof_height;                     // > 0 (clamped <= 65000): casts roof-plane sun shadow at z = roof_height (0 = mask-only)

    struct
    {
        bool on;
        struct rgba color;
        float intensity;      // Radiance multiplier (>= 0; 0 = off)
        float indoor_atten;   // [0..1] indoor attenuation under roof_mask (0 = full pass-through, 1 = blocked)
        float azimuth;        // Radians in Y-down XY plane (direction sunlight travels)
        float elevation;      // Radians in (0, pi/2] above floor
        float angular_radius; // Radians (0 -> crisp sun; ~0.02..0.07 soft outdoor shadows)
    } sun;

    struct
    {
        float radius;   // World-space contact AO reach R_ao in [0, 65000] (0 = off)
        float strength; // Max ambient darkening k_ao in [0, 1] (0 = off)
    } ao;
};

struct render_light_wall
{
    struct pt a, b;
    float height;      // <= 0 or INFINITY -> full-height infinite wall
    struct rgba tint;  // RGB transmission color T_glass (default black = solid opaque)
    float opacity;     // <= 0 -> 1.0f (alpha_w; < 1 for foliage/translucent barriers)
    float bleed;       // Per-wall light-bleed bias b_wall in world units
};

enum render_light_band_scope : uint8_t
{
    render_light_bands_all     = 0,
    render_light_bands_indoors = 1,
    render_light_bands_lights  = 2,
};

struct render_light_src
{
    struct pt pos;
    float z;                  // Light elevation l_z in XY world units
    float radius;             // Outer 2D horizontal cutoff R_out
    float core_radius;        // > 0 (< radius): TTRPG dual-zone bright core R_core
    float source_radius;      // Emitter radius r_s (0 -> 1 px AA hard shadows)
    float falloff;            // Core/single exponent k_core (0 -> 1.0f)
    float halo_falloff;       // Outer dim halo exponent k_halo (0 -> 2.0f)
    float angle, spread;      // spread > 0: spotlight cone aim & half-angle (radians)
    float cone_soft;          // Angular edge feather gamma_soft (radians)
    struct rgba center, edge; // Center & bright-rim colors (nil edge -> matches center)
    float intensity;          // Radiance multiplier (0 -> 1.0f)
    uint8_t style_bands;      // 0 = off, 2..6 = per-light stylized light bands
    float band_soft;          // [0..1] transition softness between bands
    struct { uint32_t tex; struct uv uv; } cookie; // Optional RGB cookie texture (0 = none)
};

struct render_light_composite_opts // style: flat
{
    float exposure;                      // 0 -> 1.0f
    float shoulder_knee;                 // 0 -> 0.80f (1.0f = raw clamp / exact identity on [0, 1])
    float shadow_desat;                  // [0..1], default 0.0f (Purkinje cool desaturation in shadows)
    float shadow_floor;                  // [0..0.5], default 0.0f (minimum irradiance floor in shadows)
    float band_soft;                     // [0..1], default 0.0f (crisp) .. 1.0f (soft watercolor)
    uint8_t style_bands;                 // 0 = off, 2..6 = soft-stepped cel/watercolor light bands
    enum render_light_band_scope scope;  // all / indoors / lights
};


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

void render_light_free(struct render_light *);
locus_alloc(render_light_free)
struct render_light *render_light_alloc(struct render_light_opts);
void render_light_resize(struct render_light *, struct dim viewport, struct render_proj world_area);
void render_light_set_quality(struct render_light *, struct render_light_opts);
struct dim render_light_height_viewport(const struct render_light *);
struct render_proj render_light_pad_area(const struct render_light *);


// -----------------------------------------------------------------------------
// scene submission & solve
// -----------------------------------------------------------------------------

// Granular domain resets (only dirty downstream passes so unchanged work stays cached!)
void render_light_clear(struct render_light *);
void render_light_set_env(struct render_light *, struct render_light_env);

void render_light_walls_clear(struct render_light *);
void render_light_wall(struct render_light *, struct render_light_wall);
void render_light_wall_path(
        struct render_light *, const struct path *, struct render_light_wall style);
void render_light_wall_poly(
        struct render_light *, const struct poly *, struct render_light_wall style);

// Pass 1 object height stamping (order-independent GL_MAX)
void render_light_objs_clear(struct render_light *);
void render_light_obj_tex(
        struct render_light *, uint32_t tex, struct render_proj dst,
        struct render_tex_opts tex_opts, float height, float opacity);
void render_light_obj_poly(
        struct render_light *, const struct poly *, float height, float opacity);
void render_light_obj_layer(
        struct render_light *, const struct render_target *rgba_layer,
        struct render_proj dst, float height, float opacity);

// Static lights (baked into static_lightmap) vs. dynamic lights (e.g. dragged torch)
void render_light_srcs_clear(struct render_light *);
void render_light_add(struct render_light *, struct render_light_src);

void render_light_dyn_clear(struct render_light *);
void render_light_dyn_add(struct render_light *, struct render_light_src);

// Runs ONLY the passes whose dirty bits are set (no-op if nothing changed since last solve)
void render_light_solve(struct render_light *);
uint32_t render_light_tex(const struct render_light *);

// Pass 4: composites albedo * exposed HDR lightmap with soft-shoulder tone mapping
void render_light_composite(
        render_layer, const struct render_light *,
        const struct render_target *albedo, struct rect dst,
        struct render_light_composite_opts);


// -----------------------------------------------------------------------------
// world-space tiled static lightmap cache
// -----------------------------------------------------------------------------

constexpr uint32_t render_light_tile_inner_px  = 256U;
constexpr uint32_t render_light_tile_gutter_px = 8U;
constexpr uint32_t render_light_tile_full_px   =
    render_light_tile_inner_px + 2U * render_light_tile_gutter_px;
constexpr float render_light_tile_base_ppc     = 64.0f;

struct render_light_cache;

typedef void (*render_light_stamp_fn)(
        struct render_light *baker, struct render_proj pad_area, void *ctx);

struct render_light_cache_opts
{
    uint32_t max_layers;
    float base_ppc;
    float overscan;
    sys_ts cpu_budget;
    sys_ts gpu_budget;
    struct render_light_opts quality;
};

struct render_light_cache_view
{
    struct dim viewport;
    struct render_proj world_area;
    struct pt focus_world;
    struct
    {
        struct bbox bounds; // Optional world bounds clamping idle prefetch (empty = unbounded)
        bool idle;
    } prefetch;
    float target_ppc;
    bool defer_lod;
};

void render_light_cache_free(struct render_light_cache *);
locus_alloc(render_light_cache_free)
struct render_light_cache *render_light_cache_alloc(struct render_light_cache_opts);
void render_light_cache_set_quality(
        struct render_light_cache *, struct render_light_cache_opts);
void render_light_cache_set_env(struct render_light_cache *, struct render_light_env);
void render_light_cache_set_budget(
        struct render_light_cache *, sys_ts cpu_budget, sys_ts gpu_budget);

void render_light_cache_walls_clear(struct render_light_cache *);
void render_light_cache_wall(struct render_light_cache *, struct render_light_wall);
void render_light_cache_srcs_clear(struct render_light_cache *);
void render_light_cache_add(struct render_light_cache *, struct render_light_src);
void render_light_cache_dyn_clear(struct render_light_cache *);
void render_light_cache_dyn_add(struct render_light_cache *, struct render_light_src);

void render_light_cache_invalidate_all(
        struct render_light_cache *, bool dirty_dyn_heights);
void render_light_cache_invalidate_box(
        struct render_light_cache *, struct bbox world_box, bool dirty_dyn_heights);
void render_light_cache_invalidate_ray_corridor(
        struct render_light_cache *,
        struct bbox origin_box, struct pt dir_unit, double pen_slope,
        struct bbox clip_bounds);

void render_light_cache_solve(
        struct render_light_cache *, struct render_light_cache_view,
        render_light_stamp_fn, void *stamp_ctx);
void render_light_cache_composite(
        render_layer, const struct render_light_cache *,
        const struct render_target *albedo, struct rect dst,
        struct render_light_composite_opts);

size_t render_light_cache_pending(const struct render_light_cache *);
uint64_t render_light_cache_baked_count(const struct render_light_cache *);
int32_t render_light_cache_lod(const struct render_light_cache *);
uint32_t render_light_cache_resident_count(const struct render_light_cache *);
