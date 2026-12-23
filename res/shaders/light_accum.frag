#version 450 core

// Fragment shader for Pass 3 HDR lightmap accumulation (GL_RGBA16F).
// Executes three pass modes into the linear HDR lightmap FBO:
//   - pass_ambient (overwrite): seeds ambient * cached_AO, mixing outdoor and
//     indoor ambient colors via optional u_roof_tex.
//   - pass_sun (additive): global directional sunlight modulated by (1 - roof),
//     64-bit / single-ray wall transmittance, and heightfield raymarching.
//   - pass_local (additive): instanced point/spotlight cones with dual-zone
//     TTRPG radial falloff, angular cone feather, wall shadows, and heightfield
//     raymarching.
// Coordinate spaces: fragment [px] in [0, u_light_vp], receiver [world]
// relative to world_area origin (Y-down), textures [uv] (bottom-up FBO).
// Radiance output: [linear HDR] GL_RGBA16F (alpha = 1.0 ambient, 0.0 additive).
// See algos/lighting.html (Sections 1.2, 3.1-3.3, 4.2-4.4, 6.2.1, 6.4).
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
    uvec4 wall_slice;     // (wall_offset, wall_count, 0, 0) slice into wall_idx[]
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

uniform int u_pass_mode;   // matches enum light_pass_mode in src/engine/light.c
uniform vec2 u_light_vp;   // [px] lightmap FBO dimensions
uniform vec4 u_world_rect; // [world] (0, 0, world_w, world_h) visible world rect
uniform vec4 u_pad_rect;   // [world] (pad_x0, pad_y0, pad_w, pad_h) padded height buffer rect
uniform vec4 u_roof_rect;  // [world] (roof_x0, roof_y0, roof_w, roof_h) roof mask rect
uniform vec4 u_amb_out;    // [linear HDR] outdoor ambient RGB * intensity
uniform vec4 u_amb_in;     // [linear HDR] indoor ambient RGB * intensity
uniform vec4 u_sun_col;    // [linear HDR] directional sun RGB * intensity
uniform vec4 u_sun_dir;    // (-cos(az), -sin(az), tan(elev), tan(ang_rad)) toward sun
uniform uvec2 u_sun_slice; // (wall_offset, wall_count) slice into wall_idx[] for sun pass
uniform uint u_flags;      // bitmask matching light_accum_flag_* in src/engine/light.c
uniform ivec2 u_march_cfg; // (max_march_steps, max_mip_level)

flat in uint v_light_idx; // index into lights[] (valid when u_pass_mode == pass_local)

out vec4 fs_hdr;           // [linear HDR] GL_RGBA16F output radiance

// Pass modes in u_pass_mode (must match enum light_pass_mode in src/engine/light.c).
const int pass_ambient = 0; // light_pass_ambient
const int pass_sun     = 1; // light_pass_sun
const int pass_local   = 2; // light_pass_local

// Bitflags in u_flags and wall flags (must match src/engine/light.c).
const uint flag_roof_mask = 1u; // light_accum_flag_roof
const uint flag_no_objs   = 2u; // light_accum_flag_no_objs
const uint flag_hard_wall = 4u; // light_accum_flag_hard_wall
const uint flag_cookie    = 8u; // light_accum_flag_cookie
const uint wall_flag_inf  = 1u; // light_wall_flag_inf


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// Jimenez (SIGGRAPH 2014) Interleaved Gradient Noise in [0..1) from pixel
// coordinates `px` [px]; converts penumbra and raymarch quantization into fine
// high-frequency dither that hides banding (Section 4.4).
float ign(vec2 px)
{
    return fract(52.9829189 * fract(0.06711056 * px.x + 0.00583715 * px.y));
}

// Maximum scalar component across RGB channels.
float max3(vec3 v)
{
    return max(v.r, max(v.g, v.b));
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
    if (any(lessThan(t, vec2(0.0))) || any(greaterThan(t, vec2(1.0)))) return 0.0;
    return textureLod(u_roof_tex, vec2(t.x, 1.0 - t.y), 0.0).r;
}

// Samples receiver surface elevation [world] at `p` [world] from height mip 0.
// Returns 0 when object shadows are disabled or `p` lies outside u_pad_rect.
float sample_z_recv(vec2 p)
{
    if ((u_flags & flag_no_objs) != 0u) return 0.0;
    vec2 huv = height_uv(p);
    if (any(lessThan(huv, vec2(0.0))) || any(greaterThan(huv, vec2(1.0)))) return 0.0;
    return textureLod(u_height_tex, huv, 0.0).r;
}


// -----------------------------------------------------------------------------
// wall occlusion (64-bit penumbra emitter mask, finite height, glass tint)
// -----------------------------------------------------------------------------

// Returns a 32-bit bitmask with bits [lo, hi) set (clamped to [0, 32]).
// Explicit lo == 32 and hi == 32 guards avoid undefined shift widths in GLSL.
uint mask_range32(int lo, int hi)
{
    int c_lo = clamp(lo, 0, 32);
    int c_hi = clamp(hi, 0, 32);
    if (c_hi <= c_lo) return 0u;
    uint m_lo = (c_lo == 32) ? 0u : (0xFFFFFFFFu << uint(c_lo));
    uint m_hi = (c_hi == 32) ? 0xFFFFFFFFu : ((1u << uint(c_hi)) - 1u);
    return m_lo & m_hi;
}

// Returns a 64-bit uvec2 bitmask with bits [lo, hi) set across [0, 64).
uvec2 mask_range64(int lo, int hi)
{
    return uvec2(mask_range32(lo, hi), mask_range32(lo - 32, hi - 32));
}

// Maps normalized emitter coordinate `u` in [-1..+1] (dithered by `j_bias` in
// [-0.5..+0.5)) into a discrete bit boundary [0..64]. Exact +/-1 bounds skip
// jitter so walls covering an entire edge never leak a single boundary bit.
int emitter_bit(float u, float j_bias)
{
    if (u <= -1.0) return 0;
    if (u >=  1.0) return 64;
    return clamp(int(round((u * 0.5 + 0.5) * 64.0 + j_bias)), 0, 64);
}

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
// (Section 3.1). Outputs centerline hit `x_hit` [world], clamped fractional
// emitter coverage `cov_w` [0..1] (for translucent/soft-tip walls), and interval
// [u_lo, u_hi]. In `hard` mode, skips emitter projection for a single-ray check.
bool wall_emitter_bounds(
        vec2 a, vec2 b, bool hard, float scale,
        out float x_hit, out float cov_w, out float u_lo, out float u_hi)
{
    cov_w = 1.0;
    u_lo = 0.0;
    u_hi = 0.0;
    if (hard) return ray_cross_wall_x(a, b, x_hit);

    // Perspective projection of wall endpoints through P onto the emitter bar:
    // y / x = tan(offset_angle); multiplying by `scale` maps cone edges to +/-1.
    float u_a = (a.y / a.x) * scale;
    float u_b = (b.y / b.x) * scale;
    u_lo = min(u_a, u_b);
    u_hi = max(u_a, u_b);
    if (u_hi <= -1.0 || u_lo >= 1.0) return false;

    // Clamped overlap fraction [0..1] with [-1, +1] emitter bar (used for glass/soft tip).
    cov_w = max(min(u_hi, 1.0) - max(u_lo, -1.0), 0.0) * 0.5;

    // If the wall enters the penumbra wedge without crossing y = 0, estimate
    // wall distance from whichever endpoint sits closer to the centerline.
    if (!ray_cross_wall_x(a, b, x_hit)) x_hit = (abs(a.y) < abs(b.y)) ? a.x : b.x;
    return true;
}

// Evaluates RGB wall transmittance [0..1] at receiver (p [world], z_recv [world])
// across the culled slice `wall_idx[wall_off .. wall_off + wall_cnt)` (Section 3.1-3.2).
// Solid full-height blockers clear bits in a shared 64-bit emitter visibility mask
// so adjacent wall corners merge without double-darkening or joint leaks; finite-height
// tips and tinted/translucent walls multiply RGB `t_tint`.
vec3 eval_walls(
        vec2 p, float z_recv, vec2 d_hat, float d_l, bool is_sun,
        float slope, float pen_slope, float r_eff, uint wall_off, uint wall_cnt)
{
    if (wall_cnt == 0u) return vec3(1.0);

    bool hard = (u_flags & flag_hard_wall) != 0u || (is_sun && pen_slope <= 0.0);
    // Emitter projection scale: maps lateral angle (y/x) onto [-1, +1] emitter cone.
    float scale = is_sun ? (1.0 / max(pen_slope, 1e-8)) : (d_l / r_eff);
    float j_bias = ign(gl_FragCoord.xy) - 0.5;        // [-0.5..+0.5) IGN bit dither
    uvec2 vis_bits = uvec2(0xFFFFFFFFu, 0xFFFFFFFFu); // 64-bit unoccluded emitter mask
    vec3 t_tint = vec3(1.0);                          // [linear RGB] glass/soft transmittance

    for (uint i = 0u; i < wall_cnt; ++i) {
        gpu_wall w = walls[wall_idx[wall_off + i]];
        vec2 a, b;
        if (!clip_wall_local(p, d_hat, d_l, !is_sun, w.ab.xy, w.ab.zw, w.h_op_bleed.z, a, b)) {
            continue;
        }

        float x_hit = 0.0, cov_w = 1.0, u_lo = 0.0, u_hi = 0.0;
        if (!wall_emitter_bounds(a, b, hard, scale, x_hit, cov_w, u_lo, u_hi)) continue;

        // Vertical finite-height test: compare wall top against ray elevation z_ray
        // widened by vertical penumbra half-width `dz = x_hit * pen_slope`.
        bool is_inf = (uint(w.h_op_bleed.w) & wall_flag_inf) != 0u;
        float s_z = 1.0; // [0..1] vertical occlusion factor
        if (!is_inf) {
            float z_ray = z_recv + x_hit * slope;     // [world]
            float dz = max(x_hit * pen_slope, 1e-4);  // [world] vertical penumbra half-span
            s_z = smoothstep(z_ray - dz, z_ray + dz, w.h_op_bleed.x);
            if (s_z <= 0.0) continue;
        }

        vec3 glass = w.tint.rgb;                      // [linear RGB] transmittance
        float op = w.h_op_bleed.y;                    // [0..1] wall opacity
        bool is_opaque = (max3(glass) <= 1e-5) && (op >= 0.999);
        if (hard) {
            t_tint *= mix(vec3(1.0), glass, s_z * op);
            if (max3(t_tint) <= 1e-5) return vec3(0.0);
        }
        else if (is_opaque && s_z >= 0.999) {
            // Clear covered emitter bits via bitmask AND so adjoining segments union cleanly.
            vis_bits &= ~mask_range64(emitter_bit(u_lo, j_bias), emitter_bit(u_hi, j_bias));
            if ((vis_bits.x | vis_bits.y) == 0u) return vec3(0.0);
        }
        else {
            // Translucent, stained-glass, or finite-height soft-tip wall attenuation.
            t_tint *= mix(vec3(1.0), glass, cov_w * s_z * op);
        }
    }

    return (float(bitCount(vis_bits.x) + bitCount(vis_bits.y)) / 64.0) * t_tint;
}


// -----------------------------------------------------------------------------
// heightfield raymarch (Tevs max-mip pyramid + Amanatides-Woo DDA exit)
// -----------------------------------------------------------------------------

// Computes forward exit distance `t >= 0` for ray `p + t * v` leaving axis-aligned
// box `[bmin, bmax]` (Amanatides & Woo, Eurographics 1987).
// `min_adv` ensures a minimum positive step when `p` sits directly on a
// negative-facing boundary and `|v|` is small, preventing zero-distance stalls.
float box_exit_dist(vec2 p, vec2 v, vec2 bmin, vec2 bmax, vec2 min_adv)
{
    float v_eps = 1e-6 * max(abs(v.x), abs(v.y));
    float tx = (v.x > v_eps)
        ? max((bmax.x - p.x) / v.x, min_adv.x / v.x)
        : ((v.x < -v_eps) ? max((bmin.x - p.x) / v.x, min_adv.x / -v.x) : 1e30);
    float ty = (v.y > v_eps)
        ? max((bmax.y - p.y) / v.y, min_adv.y / v.y)
        : ((v.y < -v_eps) ? max((bmin.y - p.y) / v.y, min_adv.y / -v.y) : 1e30);
    return max(min(tx, ty), 0.0);
}

// Tevs, Ihrke & Seidel (I3D 2008) conservative max-height mip pyramid leap
// (Section 4.3). Descends `mip` from current level toward 0 until the mip cell's
// conservative `h_mip` [world] lies at or below the ray's minimum penumbra-lower
// elevation across `[s, s_next]`. On clear cell: leaps `s` past the cell exit,
// promotes `mip = min(mip + 1, max_mip)`, and returns true. Returns false if
// `mip == 0` is reached (caller must evaluate level-0 texel `p0`).
bool leap_mip_cell(
        vec2 pos_tex0, vec2 v_tex0, ivec2 size0, ivec2 p0,
        float z_recv, float net_slope, float eps_z, float delta_s,
        float s_limit, int max_mip,
        inout float s, inout int mip, inout bool on_self)
{
    // Minimum texel-space escape prevents floating-point stall right on cell borders.
    vec2 min_adv = 4e-6 * max(abs(pos_tex0), vec2(1.0));
    while (mip > 0) {
        ivec2 mip_sz = textureSize(u_height_tex, mip);
        ivec2 cell = min(p0 >> mip, mip_sz - 1);
        float h_mip = texelFetch(u_height_tex, cell, mip).r; // [world] max height in cell

        // Level-0 texel span covered by `cell`; edge cells absorb odd-dimension
        // overhang (matching light_mip.frag) up to `size0`.
        ivec2 lo = cell << mip;
        ivec2 hi = mix((cell + 1) << mip, size0, equal(cell, mip_sz - 1));

        // Distance [world] to exit this mip cell plus tiny 0.05 texel nudge so the
        // next iteration lands cleanly inside the adjacent cell.
        float ds_exit = box_exit_dist(pos_tex0, v_tex0, vec2(lo), vec2(hi), min_adv)
            + 0.05 * delta_s;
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
    float dz = max(s * pen_slope, 1e-4);         // [world] vertical penumbra half-width
    return hs.y * smoothstep(z_ray - dz, z_ray + dz, hs.x);
}

// Traces ray `(p, z_recv)` toward light along `d_hat` up to `s_limit` [world]
// through the mip-accelerated object height buffer, returning visibility in [0..1]
// (1.0 = unoccluded, 0.0 = full shadow) (Section 4.2-4.4).
float march_height_field(
        vec2 p, float z_recv, vec2 d_hat, float s_limit,
        float slope, float pen_slope, float delta_s, float eps_z)
{
    if ((u_flags & flag_no_objs) != 0u) return 1.0;

    // Check 1x1 top mip global maximum `h_max` [world] for instant sky/roof escape.
    ivec2 size0 = textureSize(u_height_tex, 0);
    int max_mip = u_march_cfg.y;
    float h_max = texelFetch(u_height_tex, ivec2(0, 0), max_mip).r; // [world]
    if (h_max <= 0.0) return 1.0;

    // When ray climbs faster than penumbra widens, truncate march once lower
    // penumbra edge exceeds `h_max` (guaranteed no taller blockers exist).
    if (slope > pen_slope) {
        if (h_max <= z_recv + eps_z) return 1.0;
        s_limit = min(s_limit, max((h_max - z_recv - eps_z) / (slope - pen_slope), 0.0));
    }

    // Clip ray horizon to the overscan-padded height buffer bounds u_pad_rect.
    s_limit = min(s_limit, box_exit_dist(p, d_hat, u_pad_rect.xy, u_pad_rect.xy + u_pad_rect.zw, vec2(0.0)));

    // Start at [1, 2) * delta_s via IGN jitter: skips receiver's own texel and
    // breaks residual step-quantization banding along shadow edges (Section 4.4).
    float s = delta_s + ign(gl_FragCoord.xy) * delta_s; // [world]
    if (s >= s_limit) return 1.0;

    // Ray velocity in bottom-up mip-0 texel space (note Y flip from Y-down world).
    vec2 texel_world = u_pad_rect.zw / vec2(size0); // [world/texel]
    vec2 v_tex0 = vec2(d_hat.x / texel_world.x, -d_hat.y / texel_world.y);
    int mip = min(3, max_mip);                      // current height-pyramid mip level (starts at 8x8)
    float occ_max = 0.0;                            // [0..1] max blocker prevents double-darkening
    float net_slope = slope - pen_slope;
    bool on_self = (z_recv > 0.0);                  // receiver clearance while still on own top

    for (int step = 0; step < u_march_cfg.x; ++step) {
        if (s >= s_limit || occ_max >= 0.99) break;

        vec2 huv = height_uv(p + d_hat * s);        // [uv] bottom-up
        if (any(lessThan(huv, vec2(0.0))) || any(greaterThanEqual(huv, vec2(1.0)))) break;

        vec2 pos_tex0 = huv * vec2(size0);          // [texel] continuous mip-0 coord
        ivec2 p0 = clamp(ivec2(pos_tex0), ivec2(0), size0 - 1);
        if (leap_mip_cell(pos_tex0, v_tex0, size0, p0, z_recv, net_slope, eps_z,
                          delta_s, s_limit, max_mip, s, mip, on_self))
        {
            continue;
        }

        // Level-0 evaluation: suppress self-shadowing while ray remains on the
        // receiver's own surface (`on_self`), unless a strictly taller blocker
        // (`hs.x > z_recv + eps_z`) is encountered; clear `on_self` once ground
        // or a lower surface is crossed.
        vec2 hs = texelFetch(u_height_tex, p0, 0).rg;
        if (on_self && hs.x < z_recv - eps_z) on_self = false;
        if (!on_self || hs.x > z_recv + eps_z) {
            occ_max = max(occ_max, eval_height_occ(hs, s, z_recv, slope, pen_slope, eps_z));
        }

        s += delta_s;
        mip = min(mip + 1, max_mip);
    }

    return 1.0 - occ_max;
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
    if (any(lessThan(t, vec2(0.0))) || any(greaterThan(t, vec2(1.0)))) return vec3(0.0);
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

    float gamma = acos(clamp(dot(d_from_light, l.dir_spread_soft.xy), -1.0, 1.0)); // [rad]
    float soft = l.dir_spread_soft.w;               // [rad] edge feather width
    if (soft <= 1e-5) {
        return (gamma <= spread) ? 1.0 : 0.0;
    }
    return 1.0 - smoothstep(max(spread - soft, 0.0), spread, gamma);
}


// -----------------------------------------------------------------------------
// pass entrypoints
// -----------------------------------------------------------------------------

// Pass 3a (overwrite): seeds lightmap with AO-modulated outdoor/indoor ambient.
vec4 eval_ambient_pass(vec2 p, vec2 fbo_uv)
{
    float ao = textureLod(u_ao_tex, fbo_uv, 0.0).r; // [0..1]
    float roof = sample_roof(p);                    // [0..1] 0=outdoors, 1=indoors
    vec3 amb = mix(u_amb_out.rgb, u_amb_in.rgb, roof); // [linear HDR]
    return vec4(amb * ao, 1.0);
}

// Pass 3b (additive): evaluates global directional sun attenuated by roof mask,
// wall shadows, and heightfield object shadows.
vec4 eval_sun_pass(vec2 p, float delta_s)
{
    float sky = 1.0 - sample_roof(p);               // [0..1] exposed sky fraction
    if (sky <= 1e-4) return vec4(0.0);

    float z_recv = sample_z_recv(p);                // [world]
    vec2 d_hat = u_sun_dir.xy;                      // unit XY vector toward sun
    float slope = u_sun_dir.z;                      // tan(elevation)
    float pen_slope = u_sun_dir.w;                  // tan(angular_radius)
    float eps_z = 1e-3 + 1e-3 * z_recv;             // [world] self-shadow bias

    vec3 t_wall = eval_walls(
            p, z_recv, d_hat, 0.0, true, slope, pen_slope, 0.0,
            u_sun_slice.x, u_sun_slice.y);
    if (max3(t_wall) <= 1e-5) return vec4(0.0);

    float v_obj = march_height_field(
            p, z_recv, d_hat, 1e30, slope, pen_slope, delta_s, eps_z);
    return vec4(u_sun_col.rgb * sky * t_wall * v_obj, 0.0);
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
    if (d <= 1e-4) return vec4(i_rad, 0.0);

    vec2 d_hat = to_light / d;                      // unit vector toward light
    i_rad *= eval_cone_mask(l, -d_hat);
    if (max3(i_rad) <= 1e-6) return vec4(0.0);

    float z_recv = sample_z_recv(p);                // [world]
    // Floor emitter radius at half a lightmap pixel for crisp 1 [px] AA edges.
    float r_eff = max(l.pos_z_rs.w, 0.5 * delta_px); // [world]
    float slope = (l.pos_z_rs.z - z_recv) / d;      // dz / d toward light elevation
    float pen_slope = r_eff / d;                    // angular penumbra slope
    float eps_z = 1e-3 + 1e-3 * z_recv;             // [world] self-shadow bias

    vec3 t_wall = eval_walls(
            p, z_recv, d_hat, d, false, slope, pen_slope, r_eff,
            l.wall_slice.x, l.wall_slice.y);
    if (max3(t_wall) <= 1e-5) return vec4(0.0);

    float v_obj = march_height_field(
            p, z_recv, d_hat, d, slope, pen_slope, delta_s, eps_z);
    return vec4(i_rad * t_wall * v_obj, 0.0);
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    // Map fragment [px] center -> FBO [uv] (bottom-up) -> [world] (Y-down).
    vec2 fbo_uv = gl_FragCoord.xy / u_light_vp;     // [uv] bottom-up
    vec2 t_world = vec2(fbo_uv.x, 1.0 - fbo_uv.y);  // [0..1] Y-down
    vec2 p = u_world_rect.xy + t_world * u_world_rect.zw; // [world] Y-down

    if (u_pass_mode == pass_ambient) {
        fs_hdr = eval_ambient_pass(p, fbo_uv);
        return;
    }

    // Lightmap pixel size (`delta_px`) and height-buffer mip-0 texel size (`delta_s`).
    vec2 px_world = u_world_rect.zw / u_light_vp;   // [world/px]
    float delta_px = min(px_world.x, px_world.y);   // [world]
    vec2 h_texel = u_pad_rect.zw / vec2(textureSize(u_height_tex, 0)); // [world/texel]
    float delta_s = min(h_texel.x, h_texel.y);      // [world] uniform raymarch step

    if (u_pass_mode == pass_sun) {
        fs_hdr = eval_sun_pass(p, delta_s);
        return;
    }

    fs_hdr = eval_local_pass(p, px_world, delta_px, delta_s);
}
