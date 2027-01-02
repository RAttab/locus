#version 450 core

// Fragment shader for Pass 3 HDR lightmap accumulation (GL_RGBA16F).
// Executes three pass modes into the linear HDR lightmap FBO:
//   - pass_ambient (overwrite): seeds ambient * cached_AO, mixing outdoor and
//     indoor ambient colors via optional u_roof_tex.
//   - pass_sun (additive): global directional sunlight modulated by (1 - roof),
//     roof-plane blocking (eval_roof_sun_vis / u_roof_h), 32-column / single-ray
//     wall transmittance, and heightfield raymarching (single-ray or 5-ray
//     IGN-jittered horizontal object penumbra via flag_soft_objs).
//   - pass_local (additive): instanced point/spotlight cones with dual-zone
//     TTRPG radial falloff, rotated RGB cookie modulation (sample_cookie),
//     angular cone feather, 32-column wall shadows, per-light stylized
//     banding (apply_local_bands), and single/5-ray heightfield raymarching.
// Coordinate spaces: fragment [px] in [0, u_light_vp], receiver [world]
// relative to world_area origin (Y-down), textures [uv] (bottom-up FBO).
// Radiance output: [linear HDR] GL_RGBA16F (alpha = roof ambient, 0.0 additive).
// See algos/lighting.html (Sections 1.2, 3.1-3.3, 4.2-4.5, 6.2.1, 6.4, 7.1-7.3).
//
// References:
//   - Jimenez, "Next Generation Post Processing in Call of Duty: Advanced
//     Warfare" (ACM SIGGRAPH 2014) for Interleaved Gradient Noise (IGN).
//   - Tevs, Ihrke & Seidel, "Maximum Mipmaps for Fast, Accurate, and Scalable
//     Dynamic Height Field Rendering" (ACM I3D 2008) for max-mip leaping.
//   - Amanatides & Woo, "A Fast Voxel Traversal Algorithm for Ray Tracing"
//     (Eurographics 1987) for ray/AABB grid-cell exit DDA.

// Matches struct gpu_wall in src/engine/light.c (48 bytes, std430).
struct gpu_wall
{
    vec4 ab;         // [world] (ax, ay, bx, by) segment endpoints relative to world_area
    vec4 h_op_bleed; // (height [world], opacity [0..1], bleed [world], flags bitmask)
    vec4 tint;       // [linear RGB] wall glass transmittance (0 = solid opaque)
};

// Matches struct gpu_light in src/engine/light.c (112 bytes, std430).
struct gpu_light
{
    vec4 pos_z_rs;        // (rel_x [world], rel_y [world], z [world], source_radius [world])
    vec4 rad_core_k;      // (radius [world], core_radius [world], falloff, halo_falloff)
    vec4 dir_spread_soft; // (cos_angle, sin_angle, spread [rad], cone_soft [rad])
    vec4 col_center;      // [linear HDR] (r, g, b, 0) center radiance * intensity
    vec4 col_edge;        // [linear HDR] (r, g, b, 0) rim/halo radiance * intensity
    vec4 cookie_uv;       // [uv] (u0, v0, u1, v1) sub-rect in u_cookie_tex
    uvec4 wall_slice;     // (wall_offset, wall_count, style_bands, floatBits(band_soft))
};

layout(std430, binding = 1) readonly buffer wall_buf
{
    gpu_wall walls[];
};

layout(std430, binding = 2) readonly buffer wall_idx_buf
{
    uint wall_idx[];
};

layout(std430, binding = 3) readonly buffer light_buf
{
    gpu_light lights[];
};

layout(binding = 0) uniform sampler2D u_height_tex; // GL_RG16F: mip pyramid (height [world], opacity [0..1])
layout(binding = 4) uniform sampler2D u_ao_tex;     // GL_R8: Pass 2 contact AO [0..1]
layout(binding = 5) uniform sampler2D u_roof_tex;   // GL_R8: optional roof mask [0..1] (0 = outdoors, 1 = indoors)
layout(binding = 6) uniform sampler2D u_cookie_tex; // optional RGB cookie texture for local lights
layout(binding = 7) uniform sampler2D u_roof_mip;   // GL_RG8: optional (min_roof, max_roof) mip pyramid

uniform int u_pass_mode;     // matches enum light_pass_mode in src/engine/light.c
uniform vec2 u_light_vp;     // [px] lightmap FBO dimensions
uniform ivec2 u_height_vp;   // [px] mip-0 height buffer dimensions
uniform ivec2 u_roof_vp;     // [px] mip-0 roof mask dimensions
uniform int u_roof_max_mip;  // max mip level in u_roof_mip
uniform vec4 u_world_rect;   // [world] (0, 0, world_w, world_h) visible world rect
uniform vec4 u_pad_rect;     // [world] (pad_x0, pad_y0, pad_w, pad_h) padded height buffer rect
uniform vec4 u_roof_rect;    // [world] (roof_x0, roof_y0, roof_w, roof_h) roof mask rect
uniform float u_roof_h;      // [world] > 0: flat roof-plane height for sun blocking (0 = mask-only)
uniform vec4 u_amb_out;      // [linear HDR] outdoor ambient RGB * intensity
uniform vec4 u_amb_in;       // [linear HDR] indoor ambient RGB * intensity
uniform vec4 u_sun_col;      // [linear HDR] (r, g, b, indoor_scale [0..1]) sun RGB * intensity + indoor multiplier
uniform vec4 u_sun_dir;      // (-cos(az), -sin(az), tan(elev), tan(ang_rad)) toward sun
uniform uvec2 u_sun_slice;   // (wall_offset, wall_count) slice into wall_idx[] for sun pass
uniform uint u_flags;        // bitmask matching light_accum_flag_* in src/engine/light.c
uniform ivec4 u_march_cfg;   // (max_march_steps, max_mip_level, roof_sun_taps, max_transit_steps)
uniform vec2 u_noise_offset; // [px] screen-to-world IGN phase offset

flat in uint v_light_idx; // index into lights[] (valid when u_pass_mode == pass_local)

out vec4 fs_hdr;           // [linear HDR] GL_RGBA16F output radiance

// Pass modes in u_pass_mode (must match enum light_pass_mode in src/engine/light.c).
const int pass_ambient = 0; // light_pass_ambient
const int pass_sun     = 1; // light_pass_sun
const int pass_local   = 2; // light_pass_local

// Bitflags in u_flags and wall flags (must match src/engine/light.c).
const uint flag_roof_mask = 1u;  // light_accum_flag_roof
const uint flag_no_objs   = 2u;  // light_accum_flag_no_objs
const uint flag_hard_wall = 4u;  // light_accum_flag_hard_wall
const uint flag_cookie    = 8u;  // light_accum_flag_cookie
const uint flag_soft_objs = 16u; // light_accum_flag_soft_objs
const uint wall_flag_inf  = 1u;  // light_wall_flag_inf


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// Jimenez (SIGGRAPH 2014) Interleaved Gradient Noise in [0..1) from pixel
// coordinates `px` [px]; converts penumbra and raymarch quantization into fine
// high-frequency dither that hides banding (Section 4.4). Marked `precise` so
// async driver uniform-inlining variants cannot reassociate `u_noise_offset`
// or fuse `gx + gy` into FMA differently across bakes (which `52.9829189 *`
// would amplify by 53x across integer column thresholds).
float ign(vec2 px)
{
    precise vec2 q = px + u_noise_offset;
    precise float gx = 0.06711056 * q.x;
    precise float gy = 0.00583715 * q.y;
    precise float g = fract(gx + gy);
    precise float s = 52.9829189 * g;
    precise float res = fract(s);
    return res;
}

const int roof_vogel_taps = 8;
// Golden angle pi * (3 - sqrt(5)) = 2.3999632297286533 rad.
const float golden_cos = -0.73736887807832;
const float golden_sin =  0.675490294261524;

void golden_step(inout vec2 cs)
{
    cs = vec2(cs.x * golden_cos - cs.y * golden_sin, cs.x * golden_sin + cs.y * golden_cos);
}

// Queries u_roof_mip (min_r, max_r) across world AABB [wmin, wmax] (+1 bilinear texel).
void roof_cone_minmax(
        vec2 wmin, vec2 wmax, out float out_min, out float out_max, out bool strictly_in)
{
    vec2 r_max = u_roof_rect.xy + u_roof_rect.zw;
    if (wmax.x < u_roof_rect.x || wmin.x > r_max.x ||
        wmax.y < u_roof_rect.y || wmin.y > r_max.y)
    {
        out_min = 0.0;
        out_max = 0.0;
        strictly_in = false;
        return;
    }

    strictly_in = all(greaterThanEqual(wmin, u_roof_rect.xy))
        && all(lessThanEqual(wmax, r_max));

    vec2 cmin = max(wmin, u_roof_rect.xy);
    vec2 cmax = min(wmax, r_max);
    vec2 t0 = (cmin - u_roof_rect.xy) / u_roof_rect.zw;
    vec2 t1 = (cmax - u_roof_rect.xy) / u_roof_rect.zw;
    vec2 uv_min = vec2(t0.x, 1.0 - t1.y);
    vec2 uv_max = vec2(t1.x, 1.0 - t0.y);

    ivec2 sz = max(u_roof_vp, ivec2(1));
    ivec2 p0_min = clamp(ivec2(floor(uv_min * vec2(sz))) - 1, ivec2(0), sz - 1);
    ivec2 p0_max = clamp(ivec2(ceil(uv_max * vec2(sz))) + 1, ivec2(0), sz - 1);
    ivec2 span = p0_max - p0_min + 1;
    int m = (span.x <= 1 && span.y <= 1)
        ? 0 : clamp(findMSB(max(span.x, span.y) - 1) + 1, 0, u_roof_max_mip);
    ivec2 mip_sz = max(sz >> m, ivec2(1));
    ivec2 c0 = min(p0_min >> m, mip_sz - 1);
    ivec2 c1 = min(p0_max >> m, mip_sz - 1);

    vec2 s00 = texelFetch(u_roof_mip, ivec2(c0.x, c0.y), m).rg;
    vec2 s10 = texelFetch(u_roof_mip, ivec2(c1.x, c0.y), m).rg;
    vec2 s01 = texelFetch(u_roof_mip, ivec2(c0.x, c1.y), m).rg;
    vec2 s11 = texelFetch(u_roof_mip, ivec2(c1.x, c1.y), m).rg;
    out_min = min(min(s00.r, s10.r), min(s01.r, s11.r));
    out_max = max(max(s00.g, s10.g), max(s01.g, s11.g));
}

// Maximum scalar component across RGB channels.
float max3(vec3 v)
{
    return max(v.r, max(v.g, v.b));
}

// Safe vertical occlusion step: guards against GLSL 4.50 smoothstep(e0, e1, h)
// UB when z_ray is large enough that float32 ULP collapses z_ray - dz == z_ray + dz,
// and takes an exact binary step when dz <= 0 (crisp zero-radius sun).
float smooth_occ(float z_ray, float dz, float h)
{
    if (dz <= 0.0) return (h >= z_ray) ? 1.0 : 0.0;
    float e0 = z_ray - dz, e1 = z_ray + dz;
    return (e1 > e0) ? smoothstep(e0, e1, h) : ((h >= z_ray) ? 1.0 : 0.0);
}

// Vertical penumbra half-width at distance `dist`: exact 0 for crisp zero-radius
// lights/suns so flat shadow edges stay binary instead of softening by +/-1e-4.
float pen_dz(float dist, float pen_slope)
{
    return (pen_slope > 0.0) ? max(dist * pen_slope, 1e-4) : 0.0;
}

// Maps [world] position `q` (Y-down) into height buffer [uv] (bottom-up FBO).
vec2 height_uv(vec2 q)
{
    vec2 t_pad = (q - u_pad_rect.xy) / u_pad_rect.zw; // [0..1] Y-down
    return vec2(t_pad.x, 1.0 - t_pad.y);              // [uv] FBO bottom-up
}

// Samples [0..1] indoor roof coverage at [world] position `p`.
// Returns 0 (outdoors) when no roof mask is bound or `p` lies outside u_roof_rect.
float sample_roof(vec2 p)
{
    if ((u_flags & flag_roof_mask) == 0u) return 0.0;
    vec2 t = (p - u_roof_rect.xy) / u_roof_rect.zw; // [0..1] Y-down
    if (!(all(greaterThanEqual(t, vec2(0.0))) && all(lessThanEqual(t, vec2(1.0))))) return 0.0;
    return textureLod(u_roof_tex, vec2(t.x, 1.0 - t.y), 0.0).r;
}

// Samples binary {0, 1} roof coverage via nearest-texel fetch thresholded at 0.5.
// Used for vertical under-roof transit so GL_LINEAR edge blur never turns solid
// roof edges or 90-degree corners into translucent 1-2 texel light leaks.
float sample_roof_hard(vec2 p)
{
    if ((u_flags & flag_roof_mask) == 0u) return 0.0;
    vec2 t = (p - u_roof_rect.xy) / u_roof_rect.zw; // [0..1] Y-down
    if (!(all(greaterThanEqual(t, vec2(0.0))) && all(lessThanEqual(t, vec2(1.0))))) return 0.0;
    ivec2 sz = max(u_roof_vp, ivec2(1));
    ivec2 tc = clamp(ivec2(vec2(t.x, 1.0 - t.y) * vec2(sz)), ivec2(0), sz - 1);
    return (texelFetch(u_roof_tex, tc, 0).r > 0.5) ? 1.0 : 0.0;
}

// Samples receiver surface elevation [world] at `p` [world] from height mip 0.
// Returns 0 when object shadows are disabled or `p` lies outside u_pad_rect.
float sample_z_recv(vec2 p)
{
    if ((u_flags & flag_no_objs) != 0u) return 0.0;
    vec2 huv = height_uv(p);
    if (!(all(greaterThanEqual(huv, vec2(0.0))) && all(lessThanEqual(huv, vec2(1.0))))) return 0.0;
    return textureLod(u_height_tex, huv, 0.0).r;
}


// -----------------------------------------------------------------------------
// wall occlusion (32-column emitter occlusion, finite height, glass tint)
// -----------------------------------------------------------------------------

const int wall_occ_bins = 32;
const int obj_vis_bins  = 5;

// Transforms wall segment (wa, wb) [world] into P's light-aligned local frame
// (+X along unit direction `d_hat` toward light, +Y perpendicular) and clips
// against X in [x_min, d_limit] (Section 3.1-3.2).
//   - `x_min = max(bleed, 1e-4)` prevents y/x blow-up near P and skips `bleed`
//     [world] units of wall thickness so thick wall sprites stay lit in front.
//   - `has_upper` enforces x <= d_limit for local lights (segments beyond the
//     light cannot shadow P); sun pass sets has_upper = false.
bool clip_wall_local(
        vec2 p, vec2 d_hat, float d_limit, bool has_upper,
        vec2 wa, vec2 wb, float bleed, out vec2 out_a, out vec2 out_b)
{
    // Rotate (wa - p), (wb - p) into light-aligned frame: x = along d_hat, y = perp.
    vec2 ra = wa - p;
    vec2 rb = wb - p;
    vec2 a = vec2(dot(ra, d_hat), d_hat.x * ra.y - d_hat.y * ra.x);
    vec2 b = vec2(dot(rb, d_hat), d_hat.x * rb.y - d_hat.y * rb.x);

    // Reject walls wholly behind P/bleed or wholly beyond the local light source.
    float x_min = max(bleed, 1e-4); // [world]
    if (has_upper && d_limit <= x_min) return false;
    if (a.x < x_min && b.x < x_min) return false;
    if (has_upper && a.x > d_limit && b.x > d_limit) return false;

    // Clip against near plane x == x_min.
    if (a.x < x_min) {
        a = mix(a, b, (x_min - a.x) / max(b.x - a.x, 1e-8));
    }
    else if (b.x < x_min) {
        b = mix(b, a, (x_min - b.x) / max(a.x - b.x, 1e-8));
    }

    // Clip against far plane x == d_limit for finite-distance local lights.
    if (has_upper) {
        if (a.x > d_limit) {
            a = mix(b, a, (d_limit - b.x) / max(a.x - b.x, 1e-8));
        }
        else if (b.x > d_limit) {
            b = mix(a, b, (d_limit - a.x) / max(b.x - a.x, 1e-8));
        }
    }

    out_a = a;
    out_b = b;
    return true;
}

// Intersects clipped wall segment (a, b) with centerline ray y = 0, returning
// forward hit distance `x_hit` [world] (> 0) if the segment straddles y = 0.
bool ray_cross_wall_x(vec2 a, vec2 b, out float x_hit)
{
    bool cross = (a.y <= 0.0 && b.y >= 0.0) || (b.y <= 0.0 && a.y >= 0.0);
    if (!cross) return false;
    float dy = b.y - a.y;
    float t_ray = (abs(dy) > 1e-8) ? clamp(-a.y / dy, 0.0, 1.0) : 0.5;
    x_hit = mix(a.x, b.x, t_ray); // [world]
    return true;
}

// Projects clipped local wall segment (a, b) onto the normalized emitter bar
// [-1..+1] using `scale` (= d_l / r_eff for local lights, 1 / pen_slope for sun)
// (Section 3.1). Outputs normalized emitter interval [u_lo, u_hi].
bool wall_emitter_bounds(
        vec2 a, vec2 b, float scale, out float u_lo, out float u_hi)
{
    // Perspective projection of wall endpoints through P onto the emitter bar:
    // y / x = tan(offset_angle); multiplying by `scale` maps cone edges to +/-1.
    float u_a = (a.y / a.x) * scale;
    float u_b = (b.y / b.x) * scale;
    u_lo = min(u_a, u_b);
    u_hi = max(u_a, u_b);
    return u_hi > -1.0 && u_lo < 1.0;
}

// Clips ray segment `p + s * dir` (`s in [s_lo, s_hi]`) against axis-aligned box
// `[bmin, bmax]`. Returns true when a positive-length overlap remains.
bool clip_ray_box(
        vec2 p, vec2 dir, vec2 bmin, vec2 bmax, inout float s_lo, inout float s_hi)
{
    for (int axis = 0; axis < 2; ++axis) {
        if (abs(dir[axis]) > 1e-6) {
            float t0 = (bmin[axis] - p[axis]) / dir[axis];
            float t1 = (bmax[axis] - p[axis]) / dir[axis];
            s_lo = max(s_lo, min(t0, t1));
            s_hi = min(s_hi, max(t0, t1));
        }
        else if (p[axis] < bmin[axis] || p[axis] > bmax[axis]) {
            return false;
        }
    }
    return (s_hi - s_lo) > 1e-4;
}

// Per-receiver wall evaluation parameters shared by hard and soft wall passes.
struct wall_eval_ctx
{
    vec2 p;               // [world] receiver position (Y-down)
    vec2 d_hat;           // unit XY vector from receiver toward light/sun
    vec2 perp;            // unit XY vector perpendicular to d_hat
    float z_recv;         // [world] receiver elevation
    float d_l;            // [world] horizontal distance to light (0 for sun)
    float slope;          // dz/ds ray elevation slope
    float pen_slope;      // angular penumbra slope tan(alpha)
    float scale;          // lateral projection scale mapping y/x onto [-1, +1]
    float inv_scale;      // 1 / scale
    float j_u;            // [0..1] stratified IGN jitter for emitter columns
    bool is_sun;          // true for directional sun, false for local light
    bool has_roof_sun;    // true when 3D roof-plane sealing applies
    float roof_here;      // [0..1] roof coverage at receiver p
    float roof_back;      // [world] inward roof-mask clearance behind wall segment
    float s_roof;         // [world] distance along ray to roof plane z = u_roof_h
    bool roof_ceil_near;  // true when p + d_hat * s_roof is within padded roof AABB
    bool check_transit;   // true when outdoor sun rays may transit underneath a roof
    float transit_margin; // [world] roof-edge clearance before s_roof
    float transit_step;   // [world] roof-mask march step size
    float inv_sky_here;   // 1 / mix(1, u_sun_col.a, roof_here) to avoid double-attenuation
};

// Populates per-receiver constants and 3D roof-seam / transit metadata for eval_walls*().
wall_eval_ctx make_wall_eval_ctx(
        vec2 p, float z_recv, vec2 d_hat, float d_l, bool is_sun,
        float slope, float pen_slope, float r_eff, float roof_here)
{
    wall_eval_ctx ctx;
    ctx.p = p;
    ctx.d_hat = d_hat;
    ctx.perp = vec2(-d_hat.y, d_hat.x);
    ctx.z_recv = z_recv;
    ctx.d_l = d_l;
    ctx.slope = slope;
    ctx.pen_slope = pen_slope;
    // Emitter projection scale: maps lateral angle (y/x) onto [-1, +1] emitter cone.
    ctx.scale = is_sun ? (1.0 / max(pen_slope, 1e-8)) : (d_l / max(r_eff, 1e-8));
    ctx.inv_scale = 1.0 / max(ctx.scale, 1e-8);
    // Stratified sub-bin jitter in (0, 1) keeps penumbras unbiased without boundary leaks.
    ctx.j_u = clamp(ign(gl_FragCoord.xy), 1e-4, 0.9999);
    ctx.is_sun = is_sun;
    ctx.has_roof_sun = is_sun && (u_flags & flag_roof_mask) != 0u
        && u_roof_h > 0.0 && z_recv < u_roof_h;
    ctx.roof_here = roof_here;
    ctx.roof_back = 0.0;
    ctx.s_roof = 0.0;
    ctx.roof_ceil_near = false;
    ctx.check_transit = false;
    ctx.transit_margin = 0.0;
    ctx.transit_step = 0.0;
    ctx.inv_sky_here = 1.0;
    if (!ctx.has_roof_sun) return ctx;

    vec2 r_tex = u_roof_rect.zw / vec2(max(u_roof_vp, ivec2(1)));
    float r_tex_max = max(r_tex.x, r_tex.y);
    ctx.roof_back = 3.0 * r_tex_max;
    ctx.s_roof = (u_roof_h - z_recv) / max(slope, 1e-4);
    float r_pad = ctx.s_roof * pen_slope + ctx.roof_back;
    vec2 q_roof = p + d_hat * ctx.s_roof;
    ctx.roof_ceil_near = all(greaterThanEqual(q_roof, u_roof_rect.xy - vec2(r_pad)))
        && all(lessThanEqual(q_roof, u_roof_rect.xy + u_roof_rect.zw + vec2(r_pad)));

    if (roof_here >= 0.99 || u_sun_col.a >= 0.999) return ctx;

    float r_tex_min = min(r_tex.x, r_tex.y);
    ctx.transit_margin = max(ctx.s_roof * pen_slope, ctx.roof_back);
    ctx.transit_step = max(0.5 * r_tex_min, 1e-3);
    float s_hi_chk = ctx.s_roof - ctx.roof_back;
    float s_lo_chk = 0.0;
    if (s_hi_chk <= 1e-4 || !clip_ray_box(
            p, d_hat, u_roof_rect.xy - vec2(r_pad),
            u_roof_rect.xy + u_roof_rect.zw + vec2(r_pad), s_lo_chk, s_hi_chk))
    {
        return ctx;
    }

    float s_cone_hi = max((u_roof_h - z_recv) / max(slope - pen_slope, 1e-4) - ctx.roof_back, 0.0);
    vec2 q_end = p + d_hat * s_cone_hi;
    float tr_pad = s_cone_hi * pen_slope;
    float r_min, r_max;
    bool strictly_in;
    roof_cone_minmax(
            min(p, q_end) - vec2(tr_pad), max(p, q_end) + vec2(tr_pad),
            r_min, r_max, strictly_in);
    if (r_max <= 0.001) return ctx;

    ctx.check_transit = true;
    ctx.inv_sky_here = 1.0 / max(mix(1.0, u_sun_col.a, roof_here), 1e-4);
    return ctx;
}

// Evaluates [0..1] under-roof transit fraction along unit ray `ray_dir` for the
// vertical solar-disc slice above opaque wall occlusion `col_occ` and below
// `u_roof_h`. Running per unblocked ray column ensures solid building corners
// never darken outdoor penumbra rays with blocked centerline transit, and IGN
// jitter + smooth roof-edge fade prevent stair-stepping or hard cliffs.
float eval_roof_transit_ray(
        wall_eval_ctx ctx, vec2 ray_dir, float col_occ, float j_step)
{
    if (!ctx.check_transit || col_occ >= 0.999) return 0.0;

    float s_lo = 0.0;
    float s_hi = ctx.s_roof - ctx.roof_back;
    if (s_hi <= 1e-4) return 0.0;
    if (!clip_ray_box(
            ctx.p, ray_dir, u_roof_rect.xy, u_roof_rect.xy + u_roof_rect.zw, s_lo, s_hi))
    {
        return 0.0;
    }

    // Early out if opaque walls already cover everything below u_roof_h at s_lo.
    float b_lo = smooth_occ(
            ctx.z_recv + s_lo * ctx.slope, pen_dz(s_lo, ctx.pen_slope), u_roof_h);
    if (b_lo <= col_occ + 1e-4) return 0.0;

    float s_fade0 = max(ctx.s_roof - ctx.transit_margin, 0.0);
    bool has_fade = (s_hi > s_fade0 + 1e-4);
    float span = s_hi - s_lo;
    int steps = int(clamp(ceil(span / ctx.transit_step), 1.0, float(u_march_cfg.w)));
    float ds = span / float(steps);
    float open_span = max(1.0 - col_occ, 1e-4);
    float under_max = 0.0;

    for (int i = 0; i < steps; ++i) {
        float s = s_lo + (float(i) + j_step) * ds;
        float r = sample_roof_hard(ctx.p + ray_dir * s);
        if (r <= 0.0) continue;
        float b_s = smooth_occ(
                ctx.z_recv + s * ctx.slope, pen_dz(s, ctx.pen_slope), u_roof_h);
        float overlap = max(b_s - col_occ, 0.0);
        if (overlap <= 0.0) break;
        float fade = has_fade ? (1.0 - smoothstep(s_fade0, s_hi, s)) : 1.0;
        under_max = max(under_max, r * overlap * fade);
        if (under_max >= open_span - 1e-3) break;
    }
    return clamp(under_max / open_span, 0.0, 1.0);
}

// Converts per-ray transit fraction `tr` into the incremental indoor-sun multiplier
// relative to `sky = mix(1, u_sun_col.a, ctx.roof_here)` already applied at `p`.
float transit_atten_scale(wall_eval_ctx ctx, float tr)
{
    if (tr <= ctx.roof_here) return 1.0;
    return mix(1.0, u_sun_col.a, tr) * ctx.inv_sky_here;
}

// Evaluates [0..1] vertical occlusion at horizontal distance `x_hit` along `ray_dir`,
// sealing full-height walls and stained-glass windows watertight against the roof
// plane z = u_roof_h when approached from under a roof (indoor or through-window).
// When `chord_w > 0`, models the uniform vertical chord [-dz*chord_w, +dz*chord_w]
// of a circular emitter disc at horizontal slice u_k (exact disc CDF after weighting
// by chord_w); otherwise uses smooth_occ() for single-ray hard walls.
float wall_vertical_occ(
        wall_eval_ctx ctx, vec2 ray_dir, float x_hit, float w_h, bool roof_seal,
        float chord_w)
{
    float z_ray = ctx.z_recv + x_hit * ctx.slope;
    float s_z;
    if (chord_w > 0.0) {
        float dz = pen_dz(x_hit, ctx.pen_slope * chord_w);
        float e0 = z_ray - dz, e1 = z_ray + dz;
        s_z = (dz > 0.0 && e1 > e0) ? clamp((w_h - e0) / (e1 - e0), 0.0, 1.0)
                                    : ((w_h >= z_ray) ? 1.0 : 0.0);
    }
    else {
        float dz = pen_dz(x_hit, ctx.pen_slope);
        s_z = smooth_occ(z_ray, dz, w_h);
    }
    if (roof_seal && s_z < 1.0 && x_hit <= ctx.s_roof + ctx.roof_back) {
        float s_test = max(x_hit - ctx.roof_back, 0.0);
        if (sample_roof(ctx.p + ray_dir * s_test) > 0.5) s_z = 1.0;
    }
    return s_z;
}

// Maps emitter interval [u_lo, u_hi] in [-1, +1] to covered jittered column
// indices k where u_k = ((k + j_u) / N) * 2 - 1 lies inside [u_lo, u_hi].
bool wall_emitter_bins(float u_lo, float u_hi, float j_u, out int k_lo, out int k_hi)
{
    float f_lo = (u_lo * 0.5 + 0.5) * float(wall_occ_bins) - j_u;
    float f_hi = (u_hi * 0.5 + 0.5) * float(wall_occ_bins) - j_u;
    k_lo = (u_lo <= -1.0) ? 0 : max(0, int(ceil(f_lo)));
    k_hi = (u_hi >=  1.0) ? (wall_occ_bins - 1) : min(wall_occ_bins - 1, int(floor(f_hi)));
    return k_hi >= k_lo;
}

// Evaluates single-ray opaque/tinted wall transmittance WITHOUT under-roof transit,
// returning `occ_max` so transit can be deferred until after object visibility early-out.
vec3 eval_walls_hard_base(
        wall_eval_ctx ctx, uint wall_off, uint wall_cnt, out float out_occ_max)
{
    vec3 tint = vec3(1.0); // [linear RGB] accumulated transmittance
    float occ_max = 0.0;   // [0..1] max opaque vertical wall occlusion along ray
    for (uint i = 0u; i < wall_cnt; ++i) {
        gpu_wall w = walls[wall_idx[wall_off + i]];
        vec2 a, b;
        if (!clip_wall_local(
                ctx.p, ctx.d_hat, ctx.d_l, !ctx.is_sun, w.ab.xy, w.ab.zw, w.h_op_bleed.z, a, b))
        {
            continue;
        }

        float x_hit = 0.0;
        if (!ray_cross_wall_x(a, b, x_hit)) continue;

        bool is_inf = (uint(w.h_op_bleed.w) & wall_flag_inf) != 0u;
        float w_h = w.h_op_bleed.x;
        float op = w.h_op_bleed.y;
        bool is_opaque = (max3(w.tint.rgb) <= 1e-5) && (op >= 0.999);
        bool roof_seal = ctx.has_roof_sun && !is_inf && w_h >= u_roof_h - 1e-3;
        float s_z = is_inf ? 1.0 : wall_vertical_occ(ctx, ctx.d_hat, x_hit, w_h, roof_seal, 0.0);
        if (s_z <= 0.0) continue;

        if (is_opaque) occ_max = max(occ_max, s_z);
        tint *= mix(vec3(1.0), w.tint.rgb, s_z * op);
        if (max3(tint) <= 1e-5) {
            out_occ_max = occ_max;
            return vec3(0.0);
        }
    }
    out_occ_max = occ_max;
    return tint;
}

float eval_walls_hard_transit(wall_eval_ctx ctx, float occ_max)
{
    if (!ctx.check_transit) return 1.0;
    if (ctx.pen_slope <= 1e-5) {
        float tr = eval_roof_transit_ray(ctx, ctx.d_hat, occ_max, ctx.j_u);
        return transit_atten_scale(ctx, tr);
    }

    // Hard-wall mode still renders soft roof shadows over the solar disc;
    // integrate under-roof transit across the same 8-tap Vogel disc so roof
    // corner shadows never snap to a razor-sharp centerline seam.
    float j_ang = ign(gl_FragCoord.xy + vec2(43.0, 19.0)) * 6.2831853; // [rad]
    float j_rad = ign(gl_FragCoord.xy + vec2(11.0, 67.0));             // [0..1)
    vec2 cs = vec2(cos(j_ang), sin(j_ang));
    float scale_sum = 0.0;
    for (int k = 0; k < roof_vogel_taps; ++k) {
        float r = sqrt((float(k) + j_rad) / float(roof_vogel_taps));
        vec2 uv = r * cs;
        golden_step(cs);
        vec2 ray_dir = normalize(ctx.d_hat + ctx.perp * (uv.x * ctx.pen_slope));
        float slope_k = max(ctx.slope + uv.y * ctx.pen_slope, 1e-4);
        wall_eval_ctx ctx_k = ctx;
        ctx_k.slope = slope_k;
        ctx_k.s_roof = (u_roof_h - ctx.z_recv) / slope_k;
        ctx_k.transit_margin = max(ctx_k.s_roof * ctx.pen_slope, ctx.roof_back);
        float j_k = ign(gl_FragCoord.xy + vec2(float(k) * 7.0 + 13.0, 29.0));
        float tr = eval_roof_transit_ray(ctx_k, ray_dir, occ_max, j_k);
        scale_sum += transit_atten_scale(ctx, tr);
    }
    return scale_sum / float(roof_vogel_taps);
}

// Classifies wall vertical span across [x_min_ab, x_max_ab] relative to the
// ray's penumbra cone. Returns false when the wall lies completely below the
// ray and cannot trigger roof-seam sealing; sets `full_h = true` when the wall
// covers the entire vertical penumbra span.
bool wall_classify_height(
        wall_eval_ctx ctx, float x_min_ab, float x_max_ab,
        float w_h, bool is_inf, bool roof_seal, out bool full_h)
{
    full_h = is_inf;
    if (is_inf) return true;
    float z0 = ctx.z_recv + x_min_ab * ctx.slope;
    float z1 = ctx.z_recv + x_max_ab * ctx.slope;
    float dz0 = pen_dz(x_min_ab, ctx.pen_slope);
    float dz1 = pen_dz(x_max_ab, ctx.pen_slope);
    if (w_h >= max(z0 + dz0, z1 + dz1)) {
        full_h = true;
        return true;
    }
    return (w_h > min(z0 - dz0, z1 - dz1))
        || (roof_seal && ctx.roof_ceil_near && x_min_ab <= ctx.s_roof + ctx.roof_back);
}

// Soft 32-column wall occlusion and stained-glass tint evaluation. Kept scoped
// inside one function so the 32-entry column arrays die before heightfield
// raymarching (preventing VGPR spills on low-CU iGPUs).
vec3 eval_walls_soft(
        wall_eval_ctx ctx, uint wall_off, uint wall_cnt,
        bool use_obj_vis, float obj_vis[obj_vis_bins], float obj_j, float obj_horiz_slope)
{
    float col_occ[wall_occ_bins];
    vec3 col_tint[wall_occ_bins];
    bool has_opaque = false;
    bool has_tint = false;

    for (uint i = 0u; i < wall_cnt; ++i) {
        gpu_wall w = walls[wall_idx[wall_off + i]];
        vec2 a, b;
        if (!clip_wall_local(
                ctx.p, ctx.d_hat, ctx.d_l, !ctx.is_sun, w.ab.xy, w.ab.zw, w.h_op_bleed.z, a, b))
        {
            continue;
        }

        float u_lo = 0.0, u_hi = 0.0;
        if (!wall_emitter_bounds(a, b, ctx.scale, u_lo, u_hi)) continue;

        bool is_inf = (uint(w.h_op_bleed.w) & wall_flag_inf) != 0u;
        float w_h = w.h_op_bleed.x;
        float op = w.h_op_bleed.y;
        vec3 glass = w.tint.rgb; // [linear RGB] transmittance
        bool is_opaque = (max3(glass) <= 1e-5) && (op >= 0.999);
        bool roof_seal = ctx.has_roof_sun && !is_inf && w_h >= u_roof_h - 1e-3;

        float x_min_ab = min(a.x, b.x);
        float x_max_ab = max(a.x, b.x);
        bool full_h;
        if (!wall_classify_height(ctx, x_min_ab, x_max_ab, w_h, is_inf, roof_seal, full_h))
            continue;

        if (is_opaque && full_h && u_lo <= -1.0 && u_hi >= 1.0) return vec3(0.0);

        int k_lo, k_hi;
        if (!wall_emitter_bins(u_lo, u_hi, ctx.j_u, k_lo, k_hi)) continue;

        if (is_opaque) {
            if (!has_opaque) {
                for (int k = 0; k < wall_occ_bins; ++k) col_occ[k] = 0.0;
                has_opaque = true;
            }
            if (full_h) {
                for (int k = k_lo; k <= k_hi; ++k) col_occ[k] = 1.0;
                continue;
            }
        }
        else {
            if (!has_tint) {
                for (int k = 0; k < wall_occ_bins; ++k) col_tint[k] = vec3(1.0);
                has_tint = true;
            }
            if (full_h) {
                vec3 t_w = mix(vec3(1.0), glass, op);
                for (int k = k_lo; k <= k_hi; ++k) col_tint[k] *= t_w;
                continue;
            }
        }

        vec2 d_ab = b - a;
        float c_ab = a.x * d_ab.y - a.y * d_ab.x;
        for (int k = k_lo; k <= k_hi; ++k) {
            float u_k = ((float(k) + ctx.j_u) / float(wall_occ_bins)) * 2.0 - 1.0;
            float w_k = sqrt(max(1.0 - u_k * u_k, 0.0));
            float m_k = u_k * ctx.inv_scale;
            float denom = d_ab.y - m_k * d_ab.x;
            float x_k = (abs(denom) > 1e-8)
                ? clamp(c_ab / denom, x_min_ab, x_max_ab)
                : x_min_ab;
            float s_z = wall_vertical_occ(
                    ctx, ctx.d_hat + ctx.perp * m_k, x_k, w_h, roof_seal, w_k);
            if (is_opaque) {
                col_occ[k] = max(col_occ[k], s_z);
            }
            else if (s_z > 0.0) {
                col_tint[k] *= mix(vec3(1.0), glass, s_z * op);
            }
        }
    }

    if (!has_opaque && !has_tint && !ctx.check_transit && !use_obj_vis) return vec3(1.0);

    vec3 sum = vec3(0.0);
    float w_sum = 0.0;
    for (int k = 0; k < wall_occ_bins; ++k) {
        float u_k = ((float(k) + ctx.j_u) / float(wall_occ_bins)) * 2.0 - 1.0;
        float w_k = sqrt(max(1.0 - u_k * u_k, 0.0));
        w_sum += w_k;
        float occ = has_opaque ? col_occ[k] : 0.0;
        float vis = max(1.0 - occ, 0.0);
        if (vis <= 0.0) continue;
        if (use_obj_vis) {
            float obj_v = obj_vis[0];
            if ((u_flags & flag_soft_objs) != 0u && obj_horiz_slope > 1e-4) {
                float u_obj = u_k * (ctx.inv_scale / obj_horiz_slope);
                float t_u = clamp(u_obj * 0.5 + 0.5, 0.0, 1.0);
                int m = clamp(int(floor(t_u * float(obj_vis_bins) - obj_j + 0.5)), 0, obj_vis_bins - 1);
                obj_v = obj_vis[m];
            }
            vis = min(vis, obj_v);
            occ = max(occ, 1.0 - obj_v);
            if (vis <= 0.0) continue;
        }
        if (ctx.check_transit) {
            vec2 ray_k = normalize(ctx.d_hat + ctx.perp * (u_k * ctx.inv_scale));
            float j_k = ign(gl_FragCoord.xy + vec2(float(k) * 7.0 + 13.0, 29.0));
            float tr = eval_roof_transit_ray(ctx, ray_k, occ, j_k);
            vis *= transit_atten_scale(ctx, tr);
        }
        sum += w_k * (has_tint ? (vis * col_tint[k]) : vec3(vis));
    }
    return sum / max(w_sum, 1e-6);
}


// -----------------------------------------------------------------------------
// heightfield raymarch (Tevs max-mip pyramid + Amanatides-Woo DDA exit)
// -----------------------------------------------------------------------------

// Computes forward exit distance `t >= 0` for ray `p + t * v` leaving axis-aligned
// box `[bmin, bmax]` using precomputed reciprocal `inv_v` (zero inner-loop divisions).
float box_exit_dist_fast(
        vec2 p, vec2 v, vec2 inv_v, float v_eps, vec2 bmin, vec2 bmax, vec2 min_adv)
{
    float tx = (v.x > v_eps)
        ? max((bmax.x - p.x) * inv_v.x, min_adv.x * inv_v.x)
        : ((v.x < -v_eps) ? max((bmin.x - p.x) * inv_v.x, min_adv.x * -inv_v.x) : 1e30);
    float ty = (v.y > v_eps)
        ? max((bmax.y - p.y) * inv_v.y, min_adv.y * inv_v.y)
        : ((v.y < -v_eps) ? max((bmin.y - p.y) * inv_v.y, min_adv.y * -inv_v.y) : 1e30);
    return max(min(tx, ty), 0.0);
}

float box_exit_dist(vec2 p, vec2 v, vec2 bmin, vec2 bmax, vec2 min_adv)
{
    float v_eps = 1e-6 * max(abs(v.x), abs(v.y));
    vec2 inv_v = vec2(
            (abs(v.x) > v_eps) ? (1.0 / v.x) : 0.0,
            (abs(v.y) > v_eps) ? (1.0 / v.y) : 0.0);
    return box_exit_dist_fast(p, v, inv_v, v_eps, bmin, bmax, min_adv);
}

// Tevs, Ihrke & Seidel (I3D 2008) conservative max-height mip pyramid leap
// (Section 4.3). Descends `mip` from current level toward 0 until the mip cell's
// conservative `h_mip` [world] lies at or below the ray's minimum penumbra-lower
// elevation across `[s, s_next]`. On clear cell: leaps `s` past the cell exit,
// promotes `mip = min(mip + 1, max_mip)`, and returns true. Returns false if
// `mip == 0` is reached (caller must evaluate level-0 texel `p0`).
bool leap_mip_cell(
        vec2 pos_tex0, vec2 v_tex0, vec2 inv_v_tex0, float v_eps,
        ivec2 size0, ivec2 p0,
        float z_recv, float net_slope, float eps_z, float delta_s,
        float s_limit, int max_mip,
        inout float s, inout int mip, inout bool on_self)
{
    // Minimum texel-space escape prevents floating-point stall right on cell borders.
    vec2 min_adv = 4e-6 * max(abs(pos_tex0), vec2(1.0));
    while (mip > 0) {
        ivec2 mip_sz = max(size0 >> mip, ivec2(1));
        ivec2 cell = min(p0 >> mip, mip_sz - 1);
        float h_mip = texelFetch(u_height_tex, cell, mip).r; // [world] max height in cell

        // Level-0 texel span covered by `cell`; edge cells absorb odd-dimension
        // overhang (matching light_mip.frag) up to `size0`.
        ivec2 lo = cell << mip;
        ivec2 hi = mix((cell + 1) << mip, size0, equal(cell, mip_sz - 1));

        // Distance [world] to exit this mip cell plus small texel nudge so the
        // next iteration lands cleanly inside the adjacent cell without skipping corners.
        float ds_exit = box_exit_dist_fast(
                pos_tex0, v_tex0, inv_v_tex0, v_eps, vec2(lo), vec2(hi), min_adv)
            + 0.005 * delta_s;
        float s_next = min(s + ds_exit, s_limit);

        // Minimum lower-penumbra ray height across [s, s_next] (handles negative net_slope).
        float z_lo_min = z_recv + min(s * net_slope, s_next * net_slope) + eps_z;
        if (h_mip <= max(z_lo_min, 0.0)) {
            if (h_mip < z_recv - eps_z) on_self = false;
            s = s_next;
            mip = min(mip + 1, max_mip);
            return true;
        }
        mip--;
    }
    return false;
}

// Evaluates [0..1] shadow occlusion at a single mip-0 height texel `hs = (h, op)`
// at march distance `s` [world], smoothly blending across vertical penumbra span `dz`.
float eval_height_occ(
        vec2 hs, float s, float z_recv, float slope, float pen_slope, float eps_z)
{
    if (hs.y <= 0.0 || hs.x <= 0.0) return 0.0;
    float z_ray = z_recv + s * slope + eps_z;    // [world] ray centerline + bias
    float dz = pen_dz(s, pen_slope);             // [world] vertical penumbra half-width
    return hs.y * smooth_occ(z_ray, dz, hs.x);
}

// Traces ray `(p, z_recv)` toward light along `d_hat` up to `s_limit` [world]
// through the mip-accelerated object height buffer, returning visibility in [0..1]
// (1.0 = unoccluded, 0.0 = full shadow) (Section 4.2-4.4).
float march_height_field(
        vec2 p, float z_recv, vec2 d_hat, float s_limit,
        float slope, float pen_slope, float delta_s, float eps_z, float h_max)
{
    if (h_max <= 0.0) return 1.0;

    // When ray climbs faster than penumbra widens, truncate march once lower
    // penumbra edge exceeds `h_max` (guaranteed no taller blockers exist).
    if (slope > pen_slope) {
        if (h_max <= z_recv + eps_z) return 1.0;
        s_limit = min(s_limit, max((h_max - z_recv - eps_z) / (slope - pen_slope), 0.0));
    }

    // Clip ray horizon to the overscan-padded height buffer bounds u_pad_rect.
    s_limit = min(s_limit, box_exit_dist(p, d_hat, u_pad_rect.xy, u_pad_rect.xy + u_pad_rect.zw, vec2(0.0)));

    ivec2 size0 = max(u_height_vp, ivec2(1));
    int max_mip = u_march_cfg.y;

    // Ray velocity in bottom-up mip-0 texel space (note Y flip from Y-down world).
    vec2 texel_world = u_pad_rect.zw / vec2(size0); // [world/texel]
    vec2 v_tex0 = vec2(d_hat.x / texel_world.x, -d_hat.y / texel_world.y);
    float v_eps = 1e-6 * max(abs(v_tex0.x), abs(v_tex0.y));
    vec2 inv_v_tex0 = vec2(
            (abs(v_tex0.x) > v_eps) ? (1.0 / v_tex0.x) : 0.0,
            (abs(v_tex0.y) > v_eps) ? (1.0 / v_tex0.y) : 0.0);

    // Start right after leaving the receiver's own mip-0 texel so self-texel
    // skipping never jumps over adjacent blocker texels or narrow corner chords.
    vec2 huv0 = height_uv(p);
    if (!(all(greaterThanEqual(huv0, vec2(0.0))) && all(lessThan(huv0, vec2(1.0))))) return 1.0;
    vec2 pos0 = huv0 * vec2(size0);
    ivec2 cell0 = clamp(ivec2(pos0), ivec2(0), size0 - 1);
    vec2 min_adv0 = 4e-6 * max(abs(pos0), vec2(1.0));
    float s = box_exit_dist_fast(
            pos0, v_tex0, inv_v_tex0, v_eps, vec2(cell0), vec2(cell0 + 1), min_adv0)
        + 0.005 * delta_s;
    if (s >= s_limit) return 1.0;

    int mip = min(3, max_mip);                      // current height-pyramid mip level (starts at 8x8)
    float occ_max = 0.0;                            // [0..1] max blocker prevents double-darkening
    float net_slope = slope - pen_slope;
    bool on_self = (z_recv > 0.0);                  // receiver clearance while still on own top

    for (int step = 0; step < u_march_cfg.x; ++step) {
        if (s >= s_limit || occ_max >= 0.9999) break;

        vec2 huv = height_uv(p + d_hat * s);        // [uv] bottom-up
        if (!(all(greaterThanEqual(huv, vec2(0.0))) && all(lessThan(huv, vec2(1.0))))) break;

        vec2 pos_tex0 = huv * vec2(size0);          // [texel] continuous mip-0 coord
        ivec2 p0 = clamp(ivec2(pos_tex0), ivec2(0), size0 - 1);
        if (leap_mip_cell(pos_tex0, v_tex0, inv_v_tex0, v_eps, size0, p0,
                          z_recv, net_slope, eps_z, delta_s, s_limit, max_mip,
                          s, mip, on_self))
        {
            continue;
        }

        // Level-0 evaluation: suppress self-shadowing while ray remains on the
        // receiver's own surface (`on_self`), unless a strictly taller blocker
        // (`hs.x > z_recv + eps_z`) is encountered; clear `on_self` once ground
        // or a lower surface is crossed. Advance via exact Amanatides-Woo DDA
        // exit so thin diagonal corners and grazing object top caps are never skipped.
        vec2 hs = texelFetch(u_height_tex, p0, 0).rg;
        if (on_self && hs.x < z_recv - eps_z) on_self = false;
        if (!on_self || hs.x > z_recv + eps_z) {
            occ_max = max(occ_max, eval_height_occ(hs, s, z_recv, slope, pen_slope, eps_z));
        }

        vec2 min_adv = 4e-6 * max(abs(pos_tex0), vec2(1.0));
        float ds_exit = box_exit_dist_fast(
                pos_tex0, v_tex0, inv_v_tex0, v_eps, vec2(p0), vec2(p0 + 1), min_adv)
            + 0.005 * delta_s;
        s += ds_exit;
        mip = min(mip + 1, max_mip);
    }

    return 1.0 - occ_max;
}

// Five stratified horizontal object-visibility samples for joint wall/roof correlation.
struct obj_vis_res
{
    float v[obj_vis_bins]; // [0..1] per-stratum horizontal visibility (1 = unoccluded)
    float avg;             // [0..1] mean visibility across all strata
    float j;               // [0..1) IGN stratum jitter offset (0.5 when sub-sampled or single-ray)
    bool partial;          // true when 0 < avg < 1 (partial penumbra overlap)
};

// Evaluates heightfield object visibility in [0..1] along unit direction `d_hat`,
// returning 5 stratified horizontal bucket averages for joint wall/roof correlation.
// Performs a 1..4 texel regional max-mip pre-check over conv(p, p_L, p_R) clipped
// to u_pad_rect to skip empty space and tighten s_limit before marching.
obj_vis_res eval_obj_visibility_rays(
        vec2 p, float z_recv, vec2 d_hat, float s_limit,
        float slope, float pen_slope, float horiz_slope,
        float delta_s, float eps_z, bool is_sun)
{
    obj_vis_res res;
    for (int k = 0; k < obj_vis_bins; ++k) res.v[k] = 1.0;
    res.avg = 1.0;
    res.j = 0.5;
    res.partial = false;
    if ((u_flags & flag_no_objs) != 0u) return res;

    int max_mip = u_march_cfg.y;
    float h_global = texelFetch(u_height_tex, ivec2(0, 0), max_mip).r;
    if (h_global <= 0.0) return res;

    bool soft_fan = ((u_flags & flag_soft_objs) != 0u) && (horiz_slope > 1e-5);
    vec2 perp = vec2(-d_hat.y, d_hat.x);
    vec2 pad_max = u_pad_rect.xy + u_pad_rect.zw;
    if (!(all(greaterThanEqual(p, u_pad_rect.xy)) && all(lessThanEqual(p, pad_max))))
        return res;

    float max_pad_dist = length(max(abs(p - u_pad_rect.xy), abs(p - pad_max)));
    float s_use = min(s_limit, max_pad_dist);
    vec2 wmin, wmax;
    if (soft_fan) {
        vec2 p_l = p + (d_hat - perp * horiz_slope) * s_use;
        vec2 p_r = p + (d_hat + perp * horiz_slope) * s_use;
        wmin = max(min(p, min(p_l, p_r)), u_pad_rect.xy);
        wmax = min(max(p, max(p_l, p_r)), pad_max);
    }
    else {
        vec2 p_end = p + d_hat * s_use;
        wmin = max(min(p, p_end), u_pad_rect.xy);
        wmax = min(max(p, p_end), pad_max);
    }

    ivec2 size0 = max(u_height_vp, ivec2(1));
    vec2 uv_min = height_uv(vec2(wmin.x, wmax.y));
    vec2 uv_max = height_uv(vec2(wmax.x, wmin.y));
    ivec2 p0_min = clamp(ivec2(floor(uv_min * vec2(size0))), ivec2(0), size0 - 1);
    ivec2 p0_max = clamp(ivec2(floor(uv_max * vec2(size0))), ivec2(0), size0 - 1);
    ivec2 span = p0_max - p0_min + 1;
    int m = (span.x <= 1 && span.y <= 1)
        ? 0 : clamp(findMSB(max(span.x, span.y) - 1) + 1, 0, max_mip);
    ivec2 mip_sz = max(size0 >> m, ivec2(1));
    ivec2 c0 = min(p0_min >> m, mip_sz - 1);
    ivec2 c1 = min(p0_max >> m, mip_sz - 1);
    float h00 = texelFetch(u_height_tex, ivec2(c0.x, c0.y), m).r;
    float h10 = texelFetch(u_height_tex, ivec2(c1.x, c0.y), m).r;
    float h01 = texelFetch(u_height_tex, ivec2(c0.x, c1.y), m).r;
    float h11 = texelFetch(u_height_tex, ivec2(c1.x, c1.y), m).r;
    float h_fan_max = max(max(h00, h10), max(h01, h11));
    if (h_fan_max <= 0.0) return res;

    float min_ray_slope = (is_sun || !soft_fan || slope < 0.0)
        ? slope : (slope * inversesqrt(1.0 + horiz_slope * horiz_slope));
    float s_cap = 1e30;
    if (min_ray_slope > pen_slope) {
        if (h_fan_max <= z_recv + eps_z) return res;
        float s_fan_lim = max((h_fan_max - z_recv - eps_z) / (min_ray_slope - pen_slope), 0.0);
        if (is_sun || !soft_fan) s_limit = min(s_limit, s_fan_lim);
        else s_cap = s_fan_lim;
    }

    if (!soft_fan) {
        float v = march_height_field(
                p, z_recv, d_hat, s_limit, slope, pen_slope, delta_s, eps_z, h_fan_max);
        for (int k = 0; k < obj_vis_bins; ++k) res.v[k] = v;
        res.avg = v;
        res.partial = (v > 1e-4 && v < 0.9999);
        return res;
    }

    float j = ign(gl_FragCoord.xy + vec2(17.0, 31.0)); // [0..1) decorrelated from step jitter
    int sub = clamp(int(ceil(horiz_slope / 0.25)), 1, 3);
    float inv_total = 1.0 / float(obj_vis_bins * sub);
    float inv_sub = 1.0 / float(sub);
    res.j = (sub == 1) ? j : 0.5;

    float sum = 0.0;
    for (int b = 0; b < obj_vis_bins; ++b) {
        float bsum = 0.0;
        for (int s = 0; s < sub; ++s) {
            int k = b * sub + s;
            float u = -1.0 + 2.0 * (float(k) + j) * inv_total; // stratified in [-1, +1]
            float lat = u * horiz_slope;                       // lateral tangent offset tan(theta_lat)
            float inv_sec = inversesqrt(1.0 + lat * lat);        // cos(theta_lat)
            vec2 ray_dir = (d_hat + perp * lat) * inv_sec;
            // Scale local-light reach and dz/ds slope by sec(theta_lat) = 1 / inv_sec
            // so angled fan rays reach the same perpendicular emitter plane and height l_z.
            float ray_lim = is_sun ? s_limit : min(s_limit / inv_sec, s_cap);
            float ray_slope = is_sun ? slope : (slope * inv_sec);
            bsum += march_height_field(
                    p, z_recv, ray_dir, ray_lim, ray_slope, pen_slope, delta_s, eps_z, h_fan_max);
        }
        res.v[b] = bsum * inv_sub;
        sum += bsum;
    }
    res.avg = sum * inv_total;
    res.partial = (res.avg > 1e-4 && res.avg < 0.9999);
    return res;
}


// -----------------------------------------------------------------------------
// light attenuation & cone mask
// -----------------------------------------------------------------------------

// Evaluates unoccluded 2D radial radiance [linear HDR] at distance `d` [world]
// (Section 1.2):
//   - Dual-zone TTRPG (`r_core > 0`): bright core [0, r_core] blends col_center
//     -> col_edge with exponent k_core; outer halo (r_core, r_out] fades
//     col_edge -> 0 with exponent k_halo.
//   - Single-zone (`r_core <= 0`): power falloff col_center * (1 - d / r_out)^k_core.
vec3 eval_radial_intensity(gpu_light l, float d)
{
    float r_out = l.rad_core_k.x;  // [world]
    float r_core = l.rad_core_k.y; // [world]
    float k_core = l.rad_core_k.z;
    float k_halo = l.rad_core_k.w;

    if (r_core > 0.0) {
        if (d <= r_core) {
            float t = pow(clamp(1.0 - d / r_core, 0.0, 1.0), k_core);
            return mix(l.col_edge.rgb, l.col_center.rgb, t);
        }
        float span = max(r_out - r_core, 1e-4);     // [world]
        float t = pow(clamp(1.0 - (d - r_core) / span, 0.0, 1.0), k_halo);
        return l.col_edge.rgb * t;
    }

    float t = pow(clamp(1.0 - d / max(r_out, 1e-4), 0.0, 1.0), k_core);
    return l.col_center.rgb * t;
}

// Evaluates rotated, bounds-clipped RGB cookie texture modulation [linear premul]
// at [world] position `p`. Uses analytic `textureGrad()` so mipmapped cookies
// remain well-defined inside non-uniform light-radius / bounds branches (GLSL 4.50 §8.9).
vec3 sample_cookie(gpu_light l, vec2 p, vec2 px_world)
{
    if ((u_flags & flag_cookie) == 0u) return vec3(1.0);
    vec2 rel = p - l.pos_z_rs.xy;    // [world] offset from light center (Y-down)
    vec2 dir = l.dir_spread_soft.xy; // unit (cos(angle), sin(angle))
    // Inverse rotation into light-local frame (Y-down).
    vec2 local = vec2(dot(rel, dir), -dir.y * rel.x + dir.x * rel.y); // [world]
    float inv_d = 0.5 / max(l.rad_core_k.x, 1e-4); // [1/world] avoids 2*r overflow
    vec2 t = local * inv_d + 0.5;                  // [0..1] normalized cookie square
    // Return 0 outside [0, 1]^2 so non-black border texels never smear under CLAMP_TO_EDGE.
    if (!(all(greaterThanEqual(t, vec2(0.0))) && all(lessThanEqual(t, vec2(1.0))))) return vec3(0.0);
    vec2 uv_span = l.cookie_uv.zw - l.cookie_uv.xy; // [uv]
    vec2 cuv = l.cookie_uv.xy + t * uv_span;        // [uv]
    // Analytic screen-space UV Jacobian (d/dx_px -> +px_world.x, d/dy_px -> -px_world.y).
    vec2 grad_x = vec2(dir.x, -dir.y) * (px_world.x * inv_d) * uv_span;
    vec2 grad_y = vec2(dir.y,  dir.x) * (-px_world.y * inv_d) * uv_span;
    return textureGrad(u_cookie_tex, cuv, grad_x, grad_y).rgb;
}

// Evaluates [0..1] spotlight angular beam feather mask for unit vector
// `d_from_light` pointing from light center toward P (Section 3.3).
// Returns 1.0 for omnidirectional point lights (spread <= 0).
float eval_cone_mask(gpu_light l, vec2 d_from_light)
{
    float spread = l.dir_spread_soft.z;             // [rad] cone half-angle
    if (spread <= 0.0) return 1.0;

    float dot_v = clamp(dot(d_from_light, l.dir_spread_soft.xy), -1.0, 1.0);
    float soft = l.dir_spread_soft.w;               // [rad] edge feather width
    // Hard cone uses dot_v >= cos(spread) directly (monotone on spread in (0, pi))
    // to avoid degree-3 GPU acos() polynomial bias (~1.6e-5 rad) clipping pixels
    // inside the beam boundary.
    if (soft <= 1e-5) {
        return (dot_v >= cos(spread)) ? 1.0 : 0.0;
    }
    float gamma = acos(dot_v);                      // [rad]
    return 1.0 - smoothstep(max(spread - soft, 0.0), spread, gamma);
}


// ITU-R BT.709-6 linear RGB -> relative luminance weights.
const vec3 rec709_luma = vec3(0.2126, 0.7152, 0.0722);

// Quantizes a single local light's radial/wall radiance [linear HDR] into
// `bands` (2..6) perceptual tiers normalized to the light's peak center/edge
// luminance, leaving object shadows smooth so 5-ray IGN jitter is never amplified.
vec3 apply_local_bands(vec3 c, gpu_light l)
{
    uint bands = l.wall_slice.z;
    if (bands < 2u) return c;
    float l_val = dot(c, rec709_luma);              // [linear HDR] input luminance
    if (l_val <= 1e-6) return c;

    float l_peak = max(max(dot(l.col_center.rgb, rec709_luma),
                           dot(l.col_edge.rgb, rec709_luma)), 1e-4); // [linear HDR]
    float t = sqrt(clamp(l_val / l_peak, 0.0, 1.0)); // [0..1] perceptual ramp
    float n = float(bands);
    float u = clamp(t * n - 0.5, 0.0, n - 1.0);
    float band_soft = clamp(uintBitsToFloat(l.wall_slice.w), 0.0, 1.0); // [0..1]
    float hw = mix(0.02, 0.48, band_soft);          // [0..0.5] step half-width
    float band_f = floor(u) + smoothstep(0.5 - hw, 0.5 + hw, fract(u));
    float t_q = (band_f + 0.5) / n;                 // [0..1] quantized ramp
    float t_new = mix(t, t_q, smoothstep(0.0, 0.12, t)); // fade banding near black
    float l_new = l_peak * (t_new * t_new);         // [linear HDR] quantized luma
    return c * (l_new / l_val);
}


// -----------------------------------------------------------------------------
// pass entrypoints
// -----------------------------------------------------------------------------

// Pass 3a (overwrite): seeds lightmap with AO-modulated outdoor/indoor ambient
// and stores [0..1] roof coverage in alpha for Pass 4 indoor-only style banding.
vec4 eval_ambient_pass(vec2 p, vec2 fbo_uv)
{
    float ao = textureLod(u_ao_tex, fbo_uv, 0.0).r; // [0..1]
    float roof = sample_roof(p);                    // [0..1] 0=outdoors, 1=indoors
    vec3 amb = mix(u_amb_out.rgb, u_amb_in.rgb, roof); // [linear HDR]
    return vec4(amb * ao, roof);
}

// Evaluates [0..1] sunlight visibility past horizontal roofs at elevation `u_roof_h`.
// Uses u_roof_mip for fast uniform open/roofed classification before falling back
// to the stratified IGN-rotated Vogel disc over `u_march_cfg.z` taps.
float eval_roof_sun_vis(
        vec2 p, float z_recv, vec2 d_hat, float slope, float pen_slope, out bool out_uniform)
{
    out_uniform = false;
    if ((u_flags & flag_roof_mask) == 0u || u_roof_h <= 0.0 || z_recv >= u_roof_h) {
        out_uniform = true;
        return 1.0;
    }

    float s_roof = (u_roof_h - z_recv) / max(slope, 1e-4);
    vec2 q_center = p + d_hat * s_roof;
    if (pen_slope <= 1e-5) {
        out_uniform = true;
        return 1.0 - sample_roof(q_center);
    }

    float s_lo = (u_roof_h - z_recv) / max(slope + pen_slope, 1e-4);
    float s_hi = (u_roof_h - z_recv) / max(slope - pen_slope, 1e-4);
    vec2 q_lo = p + d_hat * s_lo;
    vec2 q_hi = p + d_hat * s_hi;
    float pad = s_hi * pen_slope;
    float r_min = 0.0, r_max = 1.0;
    bool strictly_in = false;
    roof_cone_minmax(
            min(q_lo, q_hi) - vec2(pad), max(q_lo, q_hi) + vec2(pad),
            r_min, r_max, strictly_in);
    if (r_max <= 0.001) {
        out_uniform = true;
        return 1.0;
    }
    if (strictly_in && r_min >= 0.999) {
        out_uniform = true;
        return 0.0;
    }

    vec2 perp = vec2(-d_hat.y, d_hat.x);
    float j_ang = ign(gl_FragCoord.xy + vec2(43.0, 19.0)) * 6.2831853; // [rad]
    float j_rad = ign(gl_FragCoord.xy + vec2(11.0, 67.0));             // [0..1)
    vec2 cs = vec2(cos(j_ang), sin(j_ang));
    int taps = max(u_march_cfg.z, 1);
    float inv_taps = 1.0 / float(taps);
    float occ = 0.0;
    for (int k = 0; k < taps; ++k) {
        float r = sqrt((float(k) + j_rad) * inv_taps);
        vec2 uv = r * cs;
        golden_step(cs);
        vec2 ray_dir = normalize(d_hat + perp * (uv.x * pen_slope));
        float slope_k = max(slope + uv.y * pen_slope, 1e-4);
        float s_r = (u_roof_h - z_recv) / slope_k;
        occ += sample_roof(p + ray_dir * s_r);
    }
    return 1.0 - occ * inv_taps;
}

// Evaluates RGB wall transmittance [0..1] along one 3D joint sun ray with wall
// direction `wall_dir` (equals `ray_dir` for soft walls, `ctx.d_hat` for hard walls)
// and elevation slope `slope_k`, honoring per-wall `bleed` along `ctx.d_hat`
// and sealing near-roof walls watertight against z = u_roof_h.
vec3 eval_joint_wall_tint(
        wall_eval_ctx ctx, vec2 ray_dir, vec2 wall_dir, float slope_k,
        uint wall_off, uint wall_cnt)
{
    bool split_dir = (wall_dir.x != ray_dir.x || wall_dir.y != ray_dir.y);
    float cos_ray = dot(wall_dir, ctx.d_hat);
    float s_r = (u_roof_h - ctx.z_recv) / slope_k;
    vec3 ray_tint = vec3(1.0);

    for (uint i = 0u; i < wall_cnt; ++i) {
        gpu_wall w = walls[wall_idx[wall_off + i]];
        vec2 wa = w.ab.xy - ctx.p;
        vec2 wb = w.ab.zw - ctx.p;
        vec2 e = wb - wa;
        float denom = wall_dir.x * e.y - wall_dir.y * e.x;
        if (abs(denom) <= 1e-8) continue;
        float s_w = (wa.x * e.y - wa.y * e.x) / denom;
        float t_seg = (wa.x * wall_dir.y - wa.y * wall_dir.x) / denom;
        float x_min = max(w.h_op_bleed.z, 1e-4);
        if (s_w * cos_ray <= x_min || t_seg < -1e-4 || t_seg > 1.0 + 1e-4) continue;

        bool is_inf = (uint(w.h_op_bleed.w) & wall_flag_inf) != 0u;
        if (!is_inf) {
            float w_h = w.h_op_bleed.x;
            float z_hit = ctx.z_recv + s_w * slope_k;
            if (z_hit > w_h) {
                // Keep roof-wall junctions watertight for split hard-wall rays (matching
                // light_oracle.c) and 1-texel bilinear roof edges approached from indoors,
                // while checking sample_roof on the wall's indoor side so distant outdoor
                // walls past a skylight never falsely seal overhead rays.
                bool at_roof = (w_h >= u_roof_h - 1e-3)
                    && (sample_roof(ctx.p + wall_dir * max(s_w - ctx.roof_back, 0.0)) > 0.5)
                    && ((split_dir && ctx.roof_here > 0.5)
                        || ((s_w <= s_r + ctx.roof_back)
                            && (z_hit <= w_h + ctx.roof_back * slope_k)));
                if (!at_roof) continue;
            }
        }

        float op = w.h_op_bleed.y;
        ray_tint *= mix(vec3(1.0), w.tint.rgb, op);
        if (max3(ray_tint) <= 1e-5) return vec3(0.0);
    }
    return ray_tint;
}

// Evaluates [0..1] incremental under-roof transit multiplier for one 3D joint
// sun ray strictly before its own roof-plane hit `s_r`, so rays passing above
// the roof rim never get falsely attenuated by roof transit.
float eval_joint_transit_vis(wall_eval_ctx ctx, vec2 ray_dir, float s_r, int k)
{
    if (!ctx.check_transit) return 1.0;
    float s_hi = s_r - max(s_r * ctx.pen_slope, ctx.roof_back);
    float s_lo = 0.0;
    if (s_hi <= 1e-4 || !clip_ray_box(
            ctx.p, ray_dir, u_roof_rect.xy, u_roof_rect.xy + u_roof_rect.zw, s_lo, s_hi))
    {
        return 1.0;
    }

    float span = s_hi - s_lo;
    int steps = int(clamp(ceil(span / ctx.transit_step), 1.0, float(u_march_cfg.w)));
    float ds = span / float(steps);
    float j_k = ign(gl_FragCoord.xy + vec2(float(k) * 7.0 + 13.0, 29.0));
    float under = 0.0;
    for (int si = 0; si < steps; ++si) {
        float s = s_lo + (float(si) + j_k) * ds;
        if (sample_roof_hard(ctx.p + ray_dir * s) > 0.5) {
            under = 1.0;
            break;
        }
    }
    return transit_atten_scale(ctx, under);
}

// Joint 32-ray 3D sun-disc integration over roof plane + culled walls.
// Runs on soft roof-shadow penumbra pixels with nearby walls or under-roof
// transit (`indoor_atten > 0`), replacing the factored `v_roof * eval_walls_soft()`
// product with exact correlated 3D ray visibility—eliminating double-darkened
// roof/wall or roof/transit shadow edges, outdoor stained-glass halos at roof
// rims, and indoor roof-wall corner leaks.
// When `use_obj_vis` is true, also weights each ray by the nearest horizontal object
// visibility sample `obj_vis[5]` so wall/object overlaps never leak ghost beams.
vec3 eval_sun_roof_walls_joint(
        vec2 p, float z_recv, vec2 d_hat, float slope, float pen_slope,
        uint wall_off, uint wall_cnt, float roof_here, bool hard_wall,
        bool use_obj_vis, float obj_vis[obj_vis_bins], float obj_j)
{
    wall_eval_ctx ctx = make_wall_eval_ctx(
            p, z_recv, d_hat, 0.0, true, slope, pen_slope, 0.0, roof_here);

    int joint_rays = max(u_march_cfg.z, 1);
    float inv_rays = 1.0 / float(joint_rays);
    float j_ang = ign(gl_FragCoord.xy + vec2(37.0, 17.0)) * 6.2831853; // [rad]
    float j_rad = ign(gl_FragCoord.xy + vec2(53.0, 71.0));             // [0..1)
    vec2 cs = vec2(cos(j_ang), sin(j_ang));
    vec3 sum = vec3(0.0);

    for (int k = 0; k < joint_rays; ++k) {
        // Stratified IGN-rotated Vogel disc point (u, v) on unit circle.
        float r = sqrt((float(k) + j_rad) * inv_rays);
        vec2 uv = r * cs;
        golden_step(cs);
        float u = uv.x;
        float v = uv.y;

        if (use_obj_vis) {
            int m = clamp(int(floor((u * 0.5 + 0.5) * float(obj_vis_bins) - obj_j + 0.5)), 0, obj_vis_bins - 1);
            float ov = obj_vis[m];
            // Grounded objects occlude the lower vertical slice (1 - ov) of the solar disc;
            // invert smooth_occ() via smoothstep(-1, 1, v) so elevated roofs and grounded
            // objects partition the solar disc without inclusion-exclusion light leaks.
            if (ov <= 1e-4 || (ov < 0.9999 && smoothstep(-1.0, 1.0, v) < (1.0 - ov))) continue;
        }

        vec2 ray_dir = normalize(ctx.d_hat + ctx.perp * (u * pen_slope));
        vec2 wall_dir = hard_wall ? ctx.d_hat : ray_dir;
        float slope_k = max(slope + v * pen_slope, 1e-4);

        // Exact roof-plane intersection for this 3D ray.
        float s_r = (u_roof_h - z_recv) / slope_k;
        float r_cov = sample_roof(p + ray_dir * s_r);
        if (r_cov >= 0.999) continue;

        vec3 ray_tint = eval_joint_wall_tint(ctx, ray_dir, wall_dir, slope_k, wall_off, wall_cnt);
        if (max3(ray_tint) <= 1e-5) continue;

        float vis = (1.0 - r_cov) * eval_joint_transit_vis(ctx, ray_dir, s_r, k);
        sum += ray_tint * vis;
    }

    return sum * inv_rays;
}

// Verifies whether a soft sun receiver near walls straddles the roof-plane
// penumbra boundary (testing the 4 outer sun-disc extremes once so the 8-tap
// `v_roof == 0/1` fast path never snaps across the 32-ray joint handoff).
bool sun_roof_needs_joint(
        vec2 p, float z_recv, vec2 d_hat, float slope, float pen_slope, float v_roof)
{
    if (v_roof > 1e-5 && v_roof < 0.9999) return true;

    vec2 perp = vec2(-d_hat.y, d_hat.x);
    float s_hi = (u_roof_h - z_recv) / max(slope - pen_slope, 1e-4);
    float s_lo = (u_roof_h - z_recv) / max(slope + pen_slope, 1e-4);
    float s_mid = (u_roof_h - z_recv) / max(slope, 1e-4);
    vec2 d_l = normalize(d_hat - perp * pen_slope);
    vec2 d_r = normalize(d_hat + perp * pen_slope);

    float r0 = sample_roof(p + d_hat * s_hi);
    float r1 = sample_roof(p + d_hat * s_lo);
    float r2 = sample_roof(p + d_l * s_mid);
    float r3 = sample_roof(p + d_r * s_mid);
    if (v_roof <= 1e-5) return min(min(r0, r1), min(r2, r3)) < 0.999;
    return max(max(r0, r1), max(r2, r3)) > 1e-4;
}

// Pass 3b (additive): evaluates global directional sun attenuated by roof mask
// (mask-only when u_roof_h <= 0), 3D roof-plane shadow (u_roof_h > 0, allowing
// low-angle sunlight to enter indoors through windows/open doors scaled by
// u_sun_col.a), wall shadows + under-roof transit, and heightfield object shadows.
vec4 eval_sun_pass(vec2 p, float delta_s)
{
    float roof_here = sample_roof(p);
    float sky = (u_roof_h > 0.0)
        ? mix(1.0, u_sun_col.a, roof_here)
        : (1.0 - roof_here);
    if (sky <= 1e-4) return vec4(0.0);

    float z_recv = sample_z_recv(p);                // [world]
    vec2 d_hat = u_sun_dir.xy;                      // unit XY vector toward sun
    float slope = u_sun_dir.z;                      // tan(elevation)
    // Snap sub-threshold penumbra slopes (<= 1e-5) to exact 0 to match CPU oracle binary ray.
    float pen_slope = (u_sun_dir.w > 1e-5) ? u_sun_dir.w : 0.0; // tan(angular_radius)
    float eps_z = 1e-3 + 1e-3 * z_recv;             // [world] self-shadow bias

    bool roof_uniform = false;
    float v_roof = eval_roof_sun_vis(p, z_recv, d_hat, slope, pen_slope, roof_uniform);
    bool hard = (u_flags & flag_hard_wall) != 0u || pen_slope <= 0.0;
    bool roof_3d = (u_flags & flag_roof_mask) != 0u && u_roof_h > 0.0 && z_recv < u_roof_h;

    bool roof_transit = roof_3d && roof_here < 0.99 && u_sun_col.a < 0.999;
    bool use_joint = !roof_uniform && roof_3d && pen_slope > 0.0 && (u_sun_slice.y > 0u || roof_transit)
        && sun_roof_needs_joint(p, z_recv, d_hat, slope, pen_slope, v_roof);
    if (!use_joint && v_roof <= 1e-5) return vec4(0.0);

    if (use_joint) {
        obj_vis_res ov = eval_obj_visibility_rays(
                p, z_recv, d_hat, 1e30, slope, pen_slope, pen_slope, delta_s, eps_z, true);
        if (ov.avg <= 1e-5) return vec4(0.0);

        vec3 t_sun = eval_sun_roof_walls_joint(
                p, z_recv, d_hat, slope, pen_slope,
                u_sun_slice.x, u_sun_slice.y, roof_here, hard, ov.partial, ov.v, ov.j);
        return vec4(u_sun_col.rgb * sky * (ov.partial ? t_sun : (t_sun * ov.avg)), 0.0);
    }

    wall_eval_ctx ctx = make_wall_eval_ctx(
            p, z_recv, d_hat, 0.0, true, slope, pen_slope, 0.0, roof_here);

    if (hard) {
        float occ_max = 0.0;
        vec3 t_base = (u_sun_slice.y > 0u)
            ? eval_walls_hard_base(ctx, u_sun_slice.x, u_sun_slice.y, occ_max)
            : vec3(1.0);
        if (max3(t_base) <= 1e-5) return vec4(0.0);

        obj_vis_res ov = eval_obj_visibility_rays(
                p, z_recv, d_hat, 1e30, slope, pen_slope, pen_slope, delta_s, eps_z, true);
        if (ov.avg <= 1e-5) return vec4(0.0);

        if (ov.partial && roof_3d && pen_slope > 0.0 && v_roof < 0.9999) {
            vec3 t_sun = eval_sun_roof_walls_joint(
                    p, z_recv, d_hat, slope, pen_slope,
                    u_sun_slice.x, u_sun_slice.y, roof_here, true, true, ov.v, ov.j);
            return vec4(u_sun_col.rgb * sky * t_sun, 0.0);
        }

        float tr_scale = eval_walls_hard_transit(ctx, occ_max);
        vec3 t_sun = v_roof * t_base * tr_scale;
        return vec4(u_sun_col.rgb * sky * t_sun * ov.avg, 0.0);
    }

    float dummy_ov[obj_vis_bins] = float[obj_vis_bins](1.0, 1.0, 1.0, 1.0, 1.0);
    vec3 t_wall = (u_sun_slice.y > 0u || ctx.check_transit)
        ? eval_walls_soft(ctx, u_sun_slice.x, u_sun_slice.y, false, dummy_ov, 0.0, 0.0)
        : vec3(1.0);
    if (max3(t_wall) <= 1e-5) return vec4(0.0);

    obj_vis_res ov = eval_obj_visibility_rays(
            p, z_recv, d_hat, 1e30, slope, pen_slope, pen_slope, delta_s, eps_z, true);
    if (ov.avg <= 1e-5) return vec4(0.0);

    if (ov.partial && roof_3d && pen_slope > 0.0 && v_roof < 0.9999) {
        vec3 t_sun = eval_sun_roof_walls_joint(
                p, z_recv, d_hat, slope, pen_slope,
                u_sun_slice.x, u_sun_slice.y, roof_here, false, true, ov.v, ov.j);
        return vec4(u_sun_col.rgb * sky * t_sun, 0.0);
    }

    float min_tw = min(t_wall.r, min(t_wall.g, t_wall.b));
    if (ov.partial && min_tw < 0.999 && (u_sun_slice.y > 0u || ctx.check_transit)) {
        vec3 t_joint = eval_walls_soft(
                ctx, u_sun_slice.x, u_sun_slice.y, true, ov.v, ov.j, pen_slope);
        return vec4(u_sun_col.rgb * sky * v_roof * t_joint, 0.0);
    }

    return vec4(u_sun_col.rgb * sky * v_roof * t_wall * ov.avg, 0.0);
}

// Pass 3c (additive): evaluates one instanced local point/spotlight `v_light_idx`.
vec4 eval_local_pass(vec2 p, vec2 px_world, float delta_px, float delta_s)
{
    gpu_light l = lights[v_light_idx];
    vec2 to_light = l.pos_z_rs.xy - p;              // [world]
    float d = length(to_light);                     // [world] horizontal distance
    if (d > l.rad_core_k.x) return vec4(0.0);

    // Light center itself (d ~ 0) receives full unoccluded core radiance modulated by cookie.
    vec3 i_rad = eval_radial_intensity(l, d);       // [linear HDR]
    i_rad *= sample_cookie(l, p, px_world);
    if (d <= 1e-4) return vec4(apply_local_bands(i_rad, l), 0.0);

    vec2 d_hat = to_light / d;                      // unit vector toward light
    i_rad *= eval_cone_mask(l, -d_hat);
    if (max3(i_rad) <= 1e-6) return vec4(0.0);

    bool hard = (u_flags & flag_hard_wall) != 0u;
    float z_recv = sample_z_recv(p);                // [world]
    // Floor emitter radius at half a lightmap pixel for crisp 1 [px] AA edges in soft
    // mode; honor raw source_radius in hard-wall mode (matches CPU oracle 1e-5 cutoff).
    float r_eff = hard ? l.pos_z_rs.w : max(l.pos_z_rs.w, 0.5 * delta_px); // [world]
    if (r_eff <= 1e-5) r_eff = 0.0;
    float slope = (l.pos_z_rs.z - z_recv) / d;      // dz / d toward light elevation
    float pen_slope = r_eff / d;                    // angular penumbra slope
    if (pen_slope <= 1e-5) pen_slope = 0.0;
    hard = hard || (pen_slope <= 0.0);
    // Cap horizontal soft-ray fan so large emitters (r_s > d) never stretch ray_lim
    // sideways past the light center into unrelated surrounding props.
    float horiz_slope = min(l.pos_z_rs.w / d, 0.70);
    float eps_z = 1e-3 + 1e-3 * z_recv;             // [world] self-shadow bias

    if (hard || l.wall_slice.y == 0u) {
        vec3 t_wall = vec3(1.0);
        if (l.wall_slice.y > 0u) {
            wall_eval_ctx ctx = make_wall_eval_ctx(
                    p, z_recv, d_hat, d, false, slope, pen_slope, r_eff, 0.0);
            float occ_max = 0.0;
            t_wall = eval_walls_hard_base(ctx, l.wall_slice.x, l.wall_slice.y, occ_max);
            if (max3(t_wall) <= 1e-5) return vec4(0.0);
        }

        obj_vis_res ov = eval_obj_visibility_rays(
                p, z_recv, d_hat, d, slope, pen_slope, horiz_slope, delta_s, eps_z, false);
        if (ov.avg <= 1e-5) return vec4(0.0);

        vec3 lit = apply_local_bands(i_rad * t_wall, l);
        return vec4(lit * ov.avg, 0.0);
    }

    wall_eval_ctx ctx = make_wall_eval_ctx(
            p, z_recv, d_hat, d, false, slope, pen_slope, r_eff, 0.0);
    float dummy_ov[obj_vis_bins] = float[obj_vis_bins](1.0, 1.0, 1.0, 1.0, 1.0);
    vec3 t_wall = eval_walls_soft(
            ctx, l.wall_slice.x, l.wall_slice.y, false, dummy_ov, 0.0, 0.0);
    if (max3(t_wall) <= 1e-5) return vec4(0.0);

    obj_vis_res ov = eval_obj_visibility_rays(
            p, z_recv, d_hat, d, slope, pen_slope, horiz_slope, delta_s, eps_z, false);
    if (ov.avg <= 1e-5) return vec4(0.0);

    float min_tw = min(t_wall.r, min(t_wall.g, t_wall.b));
    if (!ov.partial || min_tw >= 0.999) {
        vec3 lit = apply_local_bands(i_rad * t_wall, l);
        return vec4(lit * ov.avg, 0.0);
    }

    vec3 t_joint = eval_walls_soft(
            ctx, l.wall_slice.x, l.wall_slice.y, true, ov.v, ov.j, horiz_slope);
    if (max3(t_joint) <= 1e-5) return vec4(0.0);
    if (l.wall_slice.z < 2u) return vec4(i_rad * t_joint, 0.0);

    vec3 wall_lit = apply_local_bands(i_rad * t_wall, l);
    vec3 corr = mix(vec3(0.0), t_joint / max(t_wall, vec3(1e-6)), greaterThan(t_wall, vec3(1e-5)));
    return vec4(wall_lit * corr, 0.0);
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    // Compute world-space pixel step first (`u_world_rect.zw / u_light_vp` is an
    // exact dyadic power of two for every tiled cache batch size) and multiply by
    // exact top-down half-integer pixel coordinates so single-tile, sub-batch,
    // and full-batch bakes evaluate identical receiver positions `p`.
    precise vec2 px_world = u_world_rect.zw / u_light_vp;   // [world/px]
    precise vec2 px_td = vec2(gl_FragCoord.x, u_light_vp.y - gl_FragCoord.y);
    precise vec2 p = u_world_rect.xy + px_td * px_world;    // [world] Y-down

    if (u_pass_mode == pass_ambient) {
        vec2 fbo_uv = gl_FragCoord.xy / u_light_vp;         // [uv] bottom-up
        fs_hdr = eval_ambient_pass(p, fbo_uv);
        return;
    }

    // Lightmap pixel size (`delta_px`) and height-buffer mip-0 texel size (`delta_s`).
    float delta_px = min(px_world.x, px_world.y);           // [world]
    vec2 h_texel = u_pad_rect.zw / vec2(max(u_height_vp, ivec2(1))); // [world/texel]
    float delta_s = min(h_texel.x, h_texel.y);              // [world] uniform raymarch step

    if (u_pass_mode == pass_sun) {
        fs_hdr = eval_sun_pass(p, delta_s);
        return;
    }

    fs_hdr = eval_local_pass(p, px_world, delta_px, delta_s);
}
