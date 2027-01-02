#version 450 core

// Fragment shader for Pass 2 height-aware contact Ambient Occlusion (GL_R8).
// Evaluates 8-direction jittered 2-ring HBAO over the Pass 1 object height
// buffer combined with analytic wall-segment contact AO, writing scalar [0..1]
// AO visibility into channel R (light_gl_run_ao_exec() in src/engine/light_gl_passes.c).
// Coordinate spaces: fragment [px] in [0, u_light_vp], receiver [world]
// relative to world_area origin (Y-down), height texture [uv] (bottom-up FBO).
// See algos/lighting.html (Section 5.1).
//
// References:
//   - Bavoil, Sainz & Dimitrov, "Image-Space Horizon-Based Ambient Occlusion"
//     (HBAO, ACM SIGGRAPH 2008) for horizon elevation angle blockage sin(psi).
//   - Jimenez, "Next Generation Post Processing in Call of Duty: Advanced
//     Warfare" (ACM SIGGRAPH 2014) for Interleaved Gradient Noise (IGN) jitter.

// Matches struct gpu_wall in src/engine/light.c (48 bytes, std430).
struct gpu_wall
{
    vec4 ab;         // [world] (ax, ay, bx, by) segment endpoints relative to world_area
    vec4 h_op_bleed; // (height [world], opacity [0..1], bleed [world], flags bitmask)
    vec4 tint;       // [linear RGB] wall glass transmittance (unused in AO pass)
};

layout(std430, binding = 1) readonly buffer wall_buf
{
    gpu_wall walls[];
};

layout(std430, binding = 2) readonly buffer wall_idx_buf
{
    uint wall_idx[];
};

layout(binding = 0) uniform sampler2D u_height_tex; // GL_RG16F: (height [world], opacity [0..1])

uniform vec2 u_light_vp;     // [px] AO / lightmap FBO dimensions
uniform vec4 u_world_rect;   // [world] (0, 0, world_w, world_h) visible world rect
uniform vec4 u_pad_rect;     // [world] (pad_x0, pad_y0, pad_w, pad_h) padded height buffer rect
uniform vec2 u_ao_params;    // (ao_radius [world], ao_strength [0..1])
uniform uint u_wall_count;   // number of active wall segments (0 = skip wall AO)
uniform uint u_ao_grid_base; // base index in wall_idx[] for 16x16 (off, cnt) AO grid
uniform int u_has_objs;      // [0|1] non-zero when Pass 1 stamped object heights
uniform int u_fast_ao;       // [0|1] non-zero for 4-dir 1-ring fast live AO
uniform vec2 u_noise_offset; // [px] screen-to-world IGN phase offset

out vec4 fs_ao;              // GL_R8: (ao [0..1], 0, 0, 1); 1.0 = unoccluded

// Wall flag bit in h_op_bleed.w (matches light_wall_flag_inf in src/engine/light.c).
const uint wall_flag_inf = 1u;
const uint ao_grid_stride = 2u;
const float two_pi = 6.28318530718; // [rad] full circle
const float rot45_cs = 0.7071067811865475; // cos(pi/4) = sin(pi/4)


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// Jimenez (SIGGRAPH 2014) Interleaved Gradient Noise in [0..1) from pixel
// coordinates `px` [px] shifted by `u_noise_offset`; decorrelates per-pixel
// sampling angles without world-grid tile seams. Marked `precise` so driver
// uniform-inlining variants cannot reassociate or FMA-contract differently.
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

// Maps [world] position `q` (Y-down) into height buffer [uv] (bottom-up FBO).
vec2 height_uv(vec2 q)
{
    vec2 t_pad = (q - u_pad_rect.xy) / u_pad_rect.zw; // [0..1] Y-down
    return vec2(t_pad.x, 1.0 - t_pad.y);              // [uv] FBO bottom-up
}

// Samples (height [world], opacity [0..1]) at [world] position `q`.
// Returns (0, 0) outside the padded height buffer so border lookups stay unoccluded.
vec2 sample_height(vec2 q)
{
    vec2 uv = height_uv(q);
    if (!(all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))) {
        return vec2(0.0);
    }
    return textureLod(u_height_tex, uv, 0.0).rg;
}

// HBAO horizon elevation sine sin(psi) = dh / sqrt(dh^2 + dist^2) in [0..1]
// (Bavoil et al., SIGGRAPH 2008). Returns 0 when blocker height <= receiver.
float horizon_sin(float dh, float dist)
{
    return (dh > 0.0) ? (dh / sqrt(dh * dh + dist * dist)) : 0.0;
}


// -----------------------------------------------------------------------------
// object contact ao (8-direction jittered 2-ring HBAO)
// -----------------------------------------------------------------------------

// Evaluates one height-buffer AO sample along unit ray `dir` at distance `r`
// [world] for receiver elevation `z_recv` [world], weighted by linear decay
// `(1 - r / (1.25 * r_ao))` so the outer ring retains gentle contact falloff.
float sample_obj_ring(vec2 p, float z_recv, vec2 dir, float r, float inv_decay)
{
    vec2 s = sample_height(p + dir * r);          // (height [world], opacity [0..1])
    float dh = max(s.x - z_recv, 0.0);            // [world] elevation above receiver
    return s.y * horizon_sin(dh, r) * (1.0 - r * inv_decay);
}

// Integrates heightfield contact occlusion in [0..1] around receiver `p` [world]
// over 8 IGN-rotated azimuths x 2 radial rings (or 4 x 1 in fast_ao mode).
float eval_obj_ao(vec2 p, float z_recv, float r_ao)
{
    if (u_has_objs == 0) return 0.0;

    // Jitter base azimuth per pixel with IGN to turn ring aliasing into fine grain.
    float base_ang = two_pi * ign(gl_FragCoord.xy); // [rad]
    vec2 dir = vec2(cos(base_ang), sin(base_ang));
    float sum = 0.0;
    float inv_decay = 1.0 / (1.25 * r_ao);          // 1 / (1.25 * r_ao) decay slope

    if (u_fast_ao != 0) {
        float r_mid = 0.6 * r_ao;
        for (int n = 0; n < 4; ++n) {
            sum += sample_obj_ring(p, z_recv, dir, r_mid, inv_decay);
            dir = vec2(-dir.y, dir.x);
        }
        return sum * 0.25;
    }

    float r_inner = 0.4 * r_ao;                     // [world] tight crease ring
    for (int n = 0; n < 8; ++n) {
        float occ0 = sample_obj_ring(p, z_recv, dir, r_inner, inv_decay);
        float occ1 = sample_obj_ring(p, z_recv, dir, r_ao, inv_decay);
        // Take the max horizon blockage along each ray direction (HBAO max-horizon).
        sum += max(occ0, occ1);
        dir = vec2(dir.x * rot45_cs - dir.y * rot45_cs, dir.x * rot45_cs + dir.y * rot45_cs);
    }
    return sum * 0.125;
}


// -----------------------------------------------------------------------------
// wall contact ao
// -----------------------------------------------------------------------------

// Computes maximum contact occlusion in [0..1] at `p` [world] from walls
// binned into the 16x16 uniform grid cell covering `t_world`.
float eval_wall_ao(vec2 p, float z_recv, float r_ao, vec2 t_world)
{
    if (u_wall_count == 0u) return 0.0;

    ivec2 cell = clamp(ivec2(t_world * 16.0), ivec2(0), ivec2(15));
    uint c = uint(cell.y * 16 + cell.x);
    uint off = wall_idx[u_ao_grid_base + c * ao_grid_stride];
    uint cnt = wall_idx[u_ao_grid_base + c * ao_grid_stride + 1u];

    float occ_wall = 0.0;
    for (uint i = 0u; i < cnt; ++i) {
        gpu_wall w = walls[wall_idx[off + i]];
        vec2 a = w.ab.xy;                           // [world]
        vec2 b = w.ab.zw;                           // [world]

        // Cheap AABB rejection expanded by `r_ao` before segment projection.
        vec2 bmin = min(a, b) - r_ao;
        vec2 bmax = max(a, b) + r_ao;
        if (p.x < bmin.x || p.x > bmax.x || p.y < bmin.y || p.y > bmax.y) continue;

        // Closest point on finite wall segment AB and unsigned Euclidean distance.
        vec2 ab = b - a;
        float len2 = dot(ab, ab);
        if (isinf(len2)) continue;
        float proj = (len2 > 1e-8) ? clamp(dot(p - a, ab) / len2, 0.0, 1.0) : 0.0;
        float d_seg = length(p - (a + ab * proj));  // [world]
        if (d_seg >= r_ao) continue;

        // Infinite walls have no upper lip, so horizon elevation saturates to 1.0.
        bool is_inf = (uint(w.h_op_bleed.w) & wall_flag_inf) != 0u;
        float horiz = is_inf ? 1.0 : horizon_sin(max(w.h_op_bleed.x - z_recv, 0.0), d_seg);
        float fall = 1.0 - d_seg / r_ao;            // [0..1] quadratic contact ramp
        occ_wall = max(occ_wall, w.h_op_bleed.y * fall * fall * horiz);

        // Early-out once wall occlusion saturates; max() cannot exceed 1.0.
        if (occ_wall >= 0.999) break;
    }
    return occ_wall;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    if (!(u_ao_params.x > 0.0 && u_ao_params.y > 0.0)) {
        fs_ao = vec4(1.0, 0.0, 0.0, 1.0);
        return;
    }
    float r_ao = max(u_ao_params.x, 1e-4);          // [world] guard tiny positive radius
    float k_ao = clamp(u_ao_params.y, 0.0, 1.0);    // [0..1] AO darkening strength

    // Map fragment [px] center -> top-down [px] -> [world] (Y-down) via dyadic
    // `px_world` so all tile batch sizes evaluate identical receiver coordinates.
    precise vec2 px_world = u_world_rect.zw / u_light_vp;
    precise vec2 px_td = vec2(gl_FragCoord.x, u_light_vp.y - gl_FragCoord.y);
    precise vec2 p = u_world_rect.xy + px_td * px_world; // [world] Y-down
    vec2 t_world = px_td / u_light_vp;                   // [0..1] Y-down

    // Receiver elevation `z_recv` ensures elevated roofs/tops are not occluded by
    // shorter neighbors; combine object and wall contact occlusion via max().
    float z_recv = (u_has_objs != 0) ? sample_height(p).x : 0.0; // [world]
    float occ = max(eval_obj_ao(p, z_recv, r_ao), eval_wall_ao(p, z_recv, r_ao, t_world));
    float ao = clamp(1.0 - k_ao * occ, 0.0, 1.0);   // [0..1] final AO visibility
    fs_ao = vec4(ao, 0.0, 0.0, 1.0);
}
