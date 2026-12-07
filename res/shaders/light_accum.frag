#version 450 core

// Fragment shader for Pass 3 HDR lightmap accumulation (GL_RGBA16F).
// Handles ambient*AO seeding with roof_mask, global directional sun, and local
// point/spotlight cones with 64-bit penumbra / single-ray walls and mip-accelerated
// heightfield raymarching. See algos/lighting.html (Sections 1, 3, 4).

// matches struct gpu_wall and struct gpu_light in src/engine/light_gl.c
struct gpu_wall
{
    vec4 ab;         // (ax, ay, bx, by) [world rel]
    vec4 h_op_bleed; // (height, opacity, bleed, flags)
    vec4 tint;       // linear RGB transmittance
};

struct gpu_light
{
    vec4 pos_z_rs;        // (rel_x, rel_y, z, source_radius)
    vec4 rad_core_k;      // (radius, core_radius, falloff, halo_falloff)
    vec4 dir_spread_soft; // (cos_angle, sin_angle, spread, cone_soft)
    vec4 col_center;      // (r, g, b, 0) linear radiance * intensity
    vec4 col_edge;        // (r, g, b, 0) linear radiance * intensity
    uvec4 wall_slice;     // (wall_offset, wall_count, 0, 0)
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

layout(binding = 0) uniform sampler2D u_height_tex;
layout(binding = 4) uniform sampler2D u_ao_tex;
layout(binding = 5) uniform sampler2D u_roof_tex;

uniform int u_pass_mode;   // matches enum light_pass_mode in src/engine/light_gl.c
uniform vec2 u_light_vp;   // [px] lightmap dimensions
uniform vec4 u_world_rect; // (0, 0, world_w, world_h) [world rel]
uniform vec4 u_pad_rect;   // (pad_x0, pad_y0, pad_w, pad_h) [world rel]
uniform vec4 u_roof_rect;  // (roof_x0, roof_y0, roof_w, roof_h) [world rel]
uniform vec4 u_amb_out;    // linear RGB outdoor ambient
uniform vec4 u_amb_in;     // linear RGB indoor ambient
uniform vec4 u_sun_col;    // linear RGB sun radiance
uniform vec4 u_sun_dir;    // (-cos(az), -sin(az), tan(elev), tan(beta))
uniform uvec2 u_sun_slice; // (wall_offset, wall_count)
uniform uint u_flags;      // matches light_accum_flag_* in src/engine/light_gl.c
uniform ivec2 u_march_cfg; // (max_march_steps, max_mip_level)

flat in uint v_light_idx;

out vec4 fs_hdr;

const int pass_ambient = 0; // light_pass_ambient
const int pass_sun     = 1; // light_pass_sun
const int pass_local   = 2; // light_pass_local

const uint flag_roof_mask = 1u; // light_accum_flag_roof
const uint flag_no_objs   = 2u; // light_accum_flag_no_objs
const uint flag_hard_wall = 4u; // light_accum_flag_hard_wall
const uint wall_flag_inf  = 1u; // light_wall_flag_inf

// Interleaved gradient noise in [0, 1) for banding-free dither & jitter (Section 4.4).
float ign(vec2 px)
{
    return fract(52.9829189 * fract(0.06711056 * px.x + 0.00583715 * px.y));
}

float max3(vec3 v)
{
    return max(v.r, max(v.g, v.b));
}

vec2 height_uv(vec2 q)
{
    vec2 t_pad = (q - u_pad_rect.xy) / u_pad_rect.zw;
    return vec2(t_pad.x, 1.0 - t_pad.y);
}

float sample_roof(vec2 p)
{
    if ((u_flags & flag_roof_mask) == 0u) return 0.0;
    vec2 t = (p - u_roof_rect.xy) / u_roof_rect.zw;
    if (any(lessThan(t, vec2(0.0))) || any(greaterThan(t, vec2(1.0)))) return 0.0;
    return textureLod(u_roof_tex, vec2(t.x, 1.0 - t.y), 0.0).r;
}

float sample_z_recv(vec2 p)
{
    if ((u_flags & flag_no_objs) != 0u) return 0.0;
    vec2 huv = height_uv(p);
    if (any(lessThan(huv, vec2(0.0))) || any(greaterThan(huv, vec2(1.0)))) return 0.0;
    return textureLod(u_height_tex, huv, 0.0).r;
}

uint mask_range32(int lo, int hi)
{
    int c_lo = clamp(lo, 0, 32);
    int c_hi = clamp(hi, 0, 32);
    if (c_hi <= c_lo) return 0u;
    uint m_lo = (c_lo == 32) ? 0u : (0xFFFFFFFFu << uint(c_lo));
    uint m_hi = (c_hi == 32) ? 0xFFFFFFFFu : ((1u << uint(c_hi)) - 1u);
    return m_lo & m_hi;
}

uvec2 mask_range64(int lo, int hi)
{
    return uvec2(mask_range32(lo, hi), mask_range32(lo - 32, hi - 32));
}

int emitter_bit(float u, float j_bias)
{
    if (u <= -1.0) return 0;
    if (u >=  1.0) return 64;
    return clamp(int(round((u * 0.5 + 0.5) * 64.0 + j_bias)), 0, 64);
}

// Transforms wall endpoints into P's light-aligned frame and clips to [x_min, d_limit]
// so bleed walls keep thick wall artwork lit without corrupting behind-light segments (Section 3.1-3.2).
bool clip_wall_local(
        vec2 p, vec2 d_hat, float d_limit, bool has_upper,
        vec2 wa, vec2 wb, float bleed, out vec2 out_a, out vec2 out_b)
{
    vec2 ra = wa - p;
    vec2 rb = wb - p;
    vec2 a = vec2(dot(ra, d_hat), d_hat.x * ra.y - d_hat.y * ra.x);
    vec2 b = vec2(dot(rb, d_hat), d_hat.x * rb.y - d_hat.y * rb.x);

    float x_min = max(bleed, 1e-4);
    if (has_upper && d_limit <= x_min) return false;
    if (a.x < x_min && b.x < x_min) return false;
    if (has_upper && a.x > d_limit && b.x > d_limit) return false;

    if (a.x < x_min) {
        a = mix(a, b, (x_min - a.x) / max(b.x - a.x, 1e-8));
    }
    else if (b.x < x_min) {
        b = mix(b, a, (x_min - b.x) / max(a.x - b.x, 1e-8));
    }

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

bool ray_cross_wall_x(vec2 a, vec2 b, out float x_hit)
{
    bool cross = (a.y <= 0.0 && b.y >= 0.0) || (b.y <= 0.0 && a.y >= 0.0);
    if (!cross) return false;
    float dy = b.y - a.y;
    float t_ray = (abs(dy) > 1e-8) ? clamp(-a.y / dy, 0.0, 1.0) : 0.5;
    x_hit = mix(a.x, b.x, t_ray);
    return true;
}

// Projects clipped wall segment onto normalized emitter bar [-1, +1] (Section 3.1).
bool wall_emitter_bounds(
        vec2 a, vec2 b, bool hard, float scale,
        out float x_hit, out float cov_w, out float u_lo, out float u_hi)
{
    cov_w = 1.0;
    u_lo = 0.0;
    u_hi = 0.0;
    if (hard) return ray_cross_wall_x(a, b, x_hit);

    float u_a = (a.y / a.x) * scale;
    float u_b = (b.y / b.x) * scale;
    u_lo = min(u_a, u_b);
    u_hi = max(u_a, u_b);
    if (u_hi <= -1.0 || u_lo >= 1.0) return false;

    cov_w = max(min(u_hi, 1.0) - max(u_lo, -1.0), 0.0) * 0.5;
    if (!ray_cross_wall_x(a, b, x_hit)) x_hit = (abs(a.y) < abs(b.y)) ? a.x : b.x;
    return true;
}

// Evaluates wall occlusion over culled wall_idx slice via 64-bit uvec2 bitmask
// (preventing joint leaks at shared corners) and RGB glass tinting (Section 3.1-3.2).
vec3 eval_walls(
        vec2 p, float z_recv, vec2 d_hat, float d_l, bool is_sun,
        float slope, float pen_slope, float r_eff, uint wall_off, uint wall_cnt)
{
    if (wall_cnt == 0u) return vec3(1.0);

    bool hard = (u_flags & flag_hard_wall) != 0u || (is_sun && pen_slope <= 0.0);
    float scale = is_sun ? (1.0 / max(pen_slope, 1e-8)) : (d_l / r_eff);
    float j_bias = ign(gl_FragCoord.xy) - 0.5;
    uvec2 vis_bits = uvec2(0xFFFFFFFFu, 0xFFFFFFFFu);
    vec3 t_tint = vec3(1.0);

    for (uint i = 0u; i < wall_cnt; ++i) {
        gpu_wall w = walls[wall_idx[wall_off + i]];
        vec2 a, b;
        if (!clip_wall_local(p, d_hat, d_l, !is_sun, w.ab.xy, w.ab.zw, w.h_op_bleed.z, a, b)) {
            continue;
        }

        float x_hit = 0.0, cov_w = 1.0, u_lo = 0.0, u_hi = 0.0;
        if (!wall_emitter_bounds(a, b, hard, scale, x_hit, cov_w, u_lo, u_hi)) continue;

        bool is_inf = (uint(w.h_op_bleed.w) & wall_flag_inf) != 0u;
        float s_z = 1.0;
        if (!is_inf) {
            float z_ray = z_recv + x_hit * slope;
            float dz = max(x_hit * pen_slope, 1e-4);
            s_z = smoothstep(z_ray - dz, z_ray + dz, w.h_op_bleed.x);
            if (s_z <= 0.0) continue;
        }

        vec3 glass = w.tint.rgb;
        float op = w.h_op_bleed.y;
        bool is_opaque = (max3(glass) <= 1e-5) && (op >= 0.999);
        if (hard) {
            t_tint *= mix(vec3(1.0), glass, s_z * op);
            if (max3(t_tint) <= 1e-5) return vec3(0.0);
        }
        else if (is_opaque && s_z >= 0.999) {
            vis_bits &= ~mask_range64(emitter_bit(u_lo, j_bias), emitter_bit(u_hi, j_bias));
            if ((vis_bits.x | vis_bits.y) == 0u) return vec3(0.0);
        }
        else {
            t_tint *= mix(vec3(1.0), glass, cov_w * s_z * op);
        }
    }

    return (float(bitCount(vis_bits.x) + bitCount(vis_bits.y)) / 64.0) * t_tint;
}

// Forward exit distance for ray p + t * v leaving box [bmin, bmax].
// min_adv prevents stalling on exact negative-facing boundaries when |v| is tiny.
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

// Descends mip pyramid until a cell's conservative max height is below the ray,
// then leaps across the cell and promotes m toward max_mip (Section 4.3).
bool leap_mip_cell(
        vec2 pos_tex0, vec2 v_tex0, ivec2 size0, ivec2 p0,
        float z_recv, float net_slope, float eps_z, float delta_s,
        float s_limit, int max_mip,
        inout float s, inout int m, inout bool on_self)
{
    vec2 min_adv = 4e-6 * max(abs(pos_tex0), vec2(1.0));
    while (m > 0) {
        ivec2 mip_sz = textureSize(u_height_tex, m);
        ivec2 cell = min(p0 >> m, mip_sz - 1);
        float h_mip = texelFetch(u_height_tex, cell, m).r;

        ivec2 lo = cell << m;
        ivec2 hi = mix((cell + 1) << m, size0, equal(cell, mip_sz - 1));
        float ds_exit = box_exit_dist(pos_tex0, v_tex0, vec2(lo), vec2(hi), min_adv)
            + 0.05 * delta_s;
        float s_next = min(s + ds_exit, s_limit);

        float z_lo_min = z_recv + min(s * net_slope, s_next * net_slope) + eps_z;
        if (h_mip <= max(z_lo_min, 0.0)) {
            if (h_mip < z_recv - eps_z) on_self = false;
            s = s_next;
            m = min(m + 1, max_mip);
            return true;
        }
        m--;
    }
    return false;
}

float eval_height_occ(
        vec2 hs, float s, float z_recv, float slope, float pen_slope, float eps_z)
{
    if (hs.y <= 0.0 || hs.x <= 0.0) return 0.0;
    float z_ray = z_recv + s * slope + eps_z;
    float dz = max(s * pen_slope, 1e-4);
    return hs.y * smoothstep(z_ray - dz, z_ray + dz, hs.x);
}

// Mip-accelerated 3D heightfield raymarch with IGN jitter and self-clearance (Section 4.2-4.4).
float march_height_field(
        vec2 p, float z_recv, vec2 d_hat, float s_limit,
        float slope, float pen_slope, float delta_s, float eps_z)
{
    if ((u_flags & flag_no_objs) != 0u) return 1.0;

    ivec2 size0 = textureSize(u_height_tex, 0);
    int max_mip = u_march_cfg.y;
    float h_max = texelFetch(u_height_tex, ivec2(0, 0), max_mip).r;
    if (h_max <= 0.0) return 1.0;

    if (slope > pen_slope) {
        if (h_max <= z_recv + eps_z) return 1.0;
        s_limit = min(s_limit, max((h_max - z_recv - eps_z) / (slope - pen_slope), 0.0));
    }
    s_limit = min(s_limit, box_exit_dist(p, d_hat, u_pad_rect.xy, u_pad_rect.xy + u_pad_rect.zw, vec2(0.0)));

    float s = delta_s + ign(gl_FragCoord.xy) * delta_s;
    if (s >= s_limit) return 1.0;

    vec2 texel_world = u_pad_rect.zw / vec2(size0);
    vec2 v_tex0 = vec2(d_hat.x / texel_world.x, -d_hat.y / texel_world.y);
    int m = min(3, max_mip);
    float occ_max = 0.0;
    float net_slope = slope - pen_slope;
    bool on_self = (z_recv > 0.0);

    for (int step = 0; step < u_march_cfg.x; ++step) {
        if (s >= s_limit || occ_max >= 0.99) break;

        vec2 huv = height_uv(p + d_hat * s);
        if (any(lessThan(huv, vec2(0.0))) || any(greaterThanEqual(huv, vec2(1.0)))) break;

        vec2 pos_tex0 = huv * vec2(size0);
        ivec2 p0 = clamp(ivec2(pos_tex0), ivec2(0), size0 - 1);
        if (leap_mip_cell(pos_tex0, v_tex0, size0, p0, z_recv, net_slope, eps_z,
                          delta_s, s_limit, max_mip, s, m, on_self))
        {
            continue;
        }

        vec2 hs = texelFetch(u_height_tex, p0, 0).rg;
        if (on_self && hs.x < z_recv - eps_z) on_self = false;
        if (!on_self || hs.x > z_recv + eps_z) {
            occ_max = max(occ_max, eval_height_occ(hs, s, z_recv, slope, pen_slope, eps_z));
        }

        s += delta_s;
        m = min(m + 1, max_mip);
    }

    return 1.0 - occ_max;
}

// Dual-zone TTRPG radial intensity or single-zone power falloff in 2D (Section 1.2).
vec3 eval_radial_intensity(gpu_light l, float d)
{
    float r_out = l.rad_core_k.x;
    float r_core = l.rad_core_k.y;
    float k_core = l.rad_core_k.z;
    float k_halo = l.rad_core_k.w;

    if (r_core > 0.0) {
        if (d <= r_core) {
            float t = pow(clamp(1.0 - d / r_core, 0.0, 1.0), k_core);
            return mix(l.col_edge.rgb, l.col_center.rgb, t);
        }
        float span = max(r_out - r_core, 1e-4);
        float t = pow(clamp(1.0 - (d - r_core) / span, 0.0, 1.0), k_halo);
        return l.col_edge.rgb * t;
    }

    float t = pow(clamp(1.0 - d / max(r_out, 1e-4), 0.0, 1.0), k_core);
    return l.col_center.rgb * t;
}

// Spotlight angular beam feather mask (Section 3.3).
float eval_cone_mask(gpu_light l, vec2 d_from_light)
{
    float spread = l.dir_spread_soft.z;
    if (spread <= 0.0) return 1.0;

    float gamma = acos(clamp(dot(d_from_light, l.dir_spread_soft.xy), -1.0, 1.0));
    float soft = l.dir_spread_soft.w;
    if (soft <= 1e-5) {
        return (gamma <= spread) ? 1.0 : 0.0;
    }
    return 1.0 - smoothstep(max(spread - soft, 0.0), spread, gamma);
}

vec4 eval_ambient_pass(vec2 p, vec2 fbo_uv)
{
    float ao = textureLod(u_ao_tex, fbo_uv, 0.0).r;
    float roof = sample_roof(p);
    vec3 amb = mix(u_amb_out.rgb, u_amb_in.rgb, roof);
    return vec4(amb * ao, 1.0);
}

vec4 eval_sun_pass(vec2 p, float delta_s)
{
    float sky = 1.0 - sample_roof(p);
    if (sky <= 1e-4) return vec4(0.0);

    float z_recv = sample_z_recv(p);
    vec2 d_hat = u_sun_dir.xy;
    float slope = u_sun_dir.z;
    float pen_slope = u_sun_dir.w;
    float eps_z = 1e-3 + 1e-3 * z_recv;

    vec3 t_wall = eval_walls(
            p, z_recv, d_hat, 0.0, true, slope, pen_slope, 0.0,
            u_sun_slice.x, u_sun_slice.y);
    if (max3(t_wall) <= 1e-5) return vec4(0.0);

    float v_obj = march_height_field(
            p, z_recv, d_hat, 1e30, slope, pen_slope, delta_s, eps_z);
    return vec4(u_sun_col.rgb * sky * t_wall * v_obj, 0.0);
}

vec4 eval_local_pass(vec2 p, float delta_px, float delta_s)
{
    gpu_light l = lights[v_light_idx];
    vec2 to_light = l.pos_z_rs.xy - p;
    float d = length(to_light);
    if (d > l.rad_core_k.x) return vec4(0.0);

    vec3 i_rad = eval_radial_intensity(l, d);
    if (d <= 1e-4) return vec4(i_rad, 0.0);

    vec2 d_hat = to_light / d;
    i_rad *= eval_cone_mask(l, -d_hat);
    if (max3(i_rad) <= 1e-6) return vec4(0.0);

    float z_recv = sample_z_recv(p);
    float r_eff = max(l.pos_z_rs.w, 0.5 * delta_px);
    float slope = (l.pos_z_rs.z - z_recv) / d;
    float pen_slope = r_eff / d;
    float eps_z = 1e-3 + 1e-3 * z_recv;

    vec3 t_wall = eval_walls(
            p, z_recv, d_hat, d, false, slope, pen_slope, r_eff,
            l.wall_slice.x, l.wall_slice.y);
    if (max3(t_wall) <= 1e-5) return vec4(0.0);

    float v_obj = march_height_field(
            p, z_recv, d_hat, d, slope, pen_slope, delta_s, eps_z);
    return vec4(i_rad * t_wall * v_obj, 0.0);
}

void main()
{
    vec2 fbo_uv = gl_FragCoord.xy / u_light_vp;
    vec2 t_world = vec2(fbo_uv.x, 1.0 - fbo_uv.y);
    vec2 p = u_world_rect.xy + t_world * u_world_rect.zw;

    if (u_pass_mode == pass_ambient) {
        fs_hdr = eval_ambient_pass(p, fbo_uv);
        return;
    }

    vec2 px_world = u_world_rect.zw / u_light_vp;
    float delta_px = min(px_world.x, px_world.y);
    vec2 h_texel = u_pad_rect.zw / vec2(textureSize(u_height_tex, 0));
    float delta_s = min(h_texel.x, h_texel.y);

    if (u_pass_mode == pass_sun) {
        fs_hdr = eval_sun_pass(p, delta_s);
        return;
    }

    fs_hdr = eval_local_pass(p, delta_px, delta_s);
}
