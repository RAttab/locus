#version 450 core

// Fragment shader for Pass 3 HDR lightmap accumulation (GL_RGBA16F).
// Handles ambient*AO seeding with roof_mask, global directional sun, and local
// point/spotlight cones with 64-bit penumbra / single-ray walls and mip-accelerated
// heightfield raymarching. See algos/lighting.html (Sections 1, 3, 4).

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
    uvec4 wall_slice;     // (wall_offset, wall_count, flags, 0)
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

uniform int u_pass_mode;   // 0 = ambient seed, 1 = sun, 2 = local light
uniform vec2 u_light_vp;   // [px] lightmap dimensions
uniform vec4 u_world_rect; // (0, 0, world_w, world_h) [world rel]
uniform vec4 u_pad_rect;   // (pad_x0, pad_y0, pad_w, pad_h) [world rel]
uniform vec4 u_roof_rect;  // (roof_x0, roof_y0, roof_w, roof_h) [world rel]
uniform vec4 u_amb_out;    // linear RGB outdoor ambient
uniform vec4 u_amb_in;     // linear RGB indoor ambient
uniform vec4 u_sun_col;    // linear RGB sun radiance
uniform vec4 u_sun_dir;    // (-cos(az), -sin(az), tan(elev), tan(beta))
uniform uvec2 u_sun_slice; // (wall_offset, wall_count)
uniform uint u_flags;      // bit 0: roof_mask, bit 1: no_objs, bit 2: hard_walls
uniform ivec2 u_march_cfg; // (max_march_steps, max_mip_level)

flat in uint v_light_idx;

out vec4 fs_hdr;

const int pass_ambient = 0;
const int pass_sun     = 1;
const int pass_local   = 2;

const uint flag_roof_mask = 1u;
const uint flag_no_objs   = 2u;
const uint flag_hard_wall = 4u;
const uint wall_flag_inf  = 1u;

float ign(vec2 px)
{
    return fract(52.9829189 * fract(0.06711056 * px.x + 0.00583715 * px.y));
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

bool clip_wall_local(
        vec2 p, vec2 d_hat, float d_limit, bool has_upper,
        vec2 wa, vec2 wb, float bleed, out vec2 out_a, out vec2 out_b)
{
    vec2 ra = wa - p;
    vec2 rb = wb - p;
    vec2 a = vec2(dot(ra, d_hat), d_hat.x * ra.y - d_hat.y * ra.x);
    vec2 b = vec2(dot(rb, d_hat), d_hat.x * rb.y - d_hat.y * rb.x);

    float x_min = max(bleed, 1e-4);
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

vec3 eval_walls(
        vec2 p, float z_recv, vec2 d_hat, float d_l, bool is_sun,
        float slope, float pen_slope, float r_eff,
        uint wall_off, uint wall_cnt, bool use_idx)
{
    if (wall_cnt == 0u) return vec3(1.0);

    bool hard = (u_flags & flag_hard_wall) != 0u || (is_sun && pen_slope <= 0.0);
    float j_bias = ign(gl_FragCoord.xy) - 0.5;
    uvec2 vis_bits = uvec2(0xFFFFFFFFu, 0xFFFFFFFFu);
    vec3 t_tint = vec3(1.0);

    for (uint i = 0u; i < wall_cnt; ++i) {
        uint wid = use_idx ? wall_idx[wall_off + i] : (wall_off + i);
        gpu_wall w = walls[wid];

        vec2 a, b;
        if (!clip_wall_local(p, d_hat, d_l, !is_sun, w.ab.xy, w.ab.zw, w.h_op_bleed.z, a, b)) {
            continue;
        }

        float x_hit;
        float cov_w = 1.0;
        float u_lo = 0.0;
        float u_hi = 0.0;

        if (hard) {
            bool cross = (a.y <= 0.0 && b.y >= 0.0) || (b.y <= 0.0 && a.y >= 0.0);
            if (!cross) continue;
            float dy = b.y - a.y;
            float t_ray = abs(dy) > 1e-8 ? clamp(-a.y / dy, 0.0, 1.0) : 0.5;
            x_hit = mix(a.x, b.x, t_ray);
        }
        else {
            float u_a = is_sun
                ? (a.y / (a.x * pen_slope))
                : ((a.y * d_l) / (a.x * r_eff));
            float u_b = is_sun
                ? (b.y / (b.x * pen_slope))
                : ((b.y * d_l) / (b.x * r_eff));
            u_lo = min(u_a, u_b);
            u_hi = max(u_a, u_b);
            if (u_hi <= -1.0 || u_lo >= 1.0) continue;

            cov_w = max(min(u_hi, 1.0) - max(u_lo, -1.0), 0.0) * 0.5;
            if ((a.y <= 0.0 && b.y >= 0.0) || (b.y <= 0.0 && a.y >= 0.0)) {
                float dy = b.y - a.y;
                float t_ray = abs(dy) > 1e-8 ? clamp(-a.y / dy, 0.0, 1.0) : 0.5;
                x_hit = mix(a.x, b.x, t_ray);
            }
            else {
                x_hit = (abs(a.y) < abs(b.y)) ? a.x : b.x;
            }
        }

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
        bool is_opaque = (max(glass.r, max(glass.g, glass.b)) <= 1e-5) && (op >= 0.999);

        if (hard) {
            t_tint *= mix(vec3(1.0), glass, s_z * op);
            if (max(t_tint.r, max(t_tint.g, t_tint.b)) <= 1e-5) return vec3(0.0);
        }
        else if (is_opaque && s_z >= 0.999) {
            int b_lo = emitter_bit(u_lo, j_bias);
            int b_hi = emitter_bit(u_hi, j_bias);
            vis_bits &= ~mask_range64(b_lo, b_hi);
            if ((vis_bits.x | vis_bits.y) == 0u) return vec3(0.0);
        }
        else {
            t_tint *= mix(vec3(1.0), glass, cov_w * s_z * op);
        }
    }

    float vis = float(bitCount(vis_bits.x) + bitCount(vis_bits.y)) / 64.0;
    return vis * t_tint;
}

float pad_exit_dist(vec2 p, vec2 d_hat)
{
    vec2 pmax = u_pad_rect.xy + u_pad_rect.zw;
    float tx = (d_hat.x > 1e-8)
        ? ((pmax.x - p.x) / d_hat.x)
        : ((d_hat.x < -1e-8) ? ((u_pad_rect.x - p.x) / d_hat.x) : 1e30);
    float ty = (d_hat.y > 1e-8)
        ? ((pmax.y - p.y) / d_hat.y)
        : ((d_hat.y < -1e-8) ? ((u_pad_rect.y - p.y) / d_hat.y) : 1e30);
    return max(min(tx, ty), 0.0);
}

float cell_exit_step(vec2 pos_tex0, vec2 v_tex0, ivec2 lo, ivec2 hi, float eps)
{
    float tx = (v_tex0.x > 1e-8)
        ? ((float(hi.x) - pos_tex0.x) / v_tex0.x)
        : ((v_tex0.x < -1e-8) ? ((float(lo.x) - pos_tex0.x) / v_tex0.x) : 1e30);
    float ty = (v_tex0.y > 1e-8)
        ? ((float(hi.y) - pos_tex0.y) / v_tex0.y)
        : ((v_tex0.y < -1e-8) ? ((float(lo.y) - pos_tex0.y) / v_tex0.y) : 1e30);
    return max(min(tx, ty), 0.0) + eps;
}

float march_height_field(
        vec2 p, float z_recv, vec2 d_hat, float s_limit,
        float slope, float pen_slope, float delta_s, float eps_z)
{
    if ((u_flags & flag_no_objs) != 0u) return 1.0;

    ivec2 size0 = textureSize(u_height_tex, 0);
    float h_max = texelFetch(u_height_tex, ivec2(0, 0), u_march_cfg.y).r;
    if (h_max <= 0.0) return 1.0;

    if (slope > pen_slope) {
        if (h_max <= z_recv + eps_z) return 1.0;
        float s_cap = max((h_max - z_recv - eps_z) / (slope - pen_slope), 0.0);
        s_limit = min(s_limit, s_cap);
    }
    s_limit = min(s_limit, pad_exit_dist(p, d_hat));

    float s = delta_s + ign(gl_FragCoord.xy) * delta_s;
    if (s >= s_limit) return 1.0;

    vec2 texel_world = u_pad_rect.zw / vec2(size0);
    vec2 v_tex0 = vec2(d_hat.x / texel_world.x, -d_hat.y / texel_world.y);

    int max_m = min(3, u_march_cfg.y);
    int m = max_m;
    float occ_max = 0.0;
    float net_slope = slope - pen_slope;
    bool on_self = (z_recv > 0.0);

    for (int step = 0; step < u_march_cfg.x; ++step) {
        if (s >= s_limit || occ_max >= 0.99) break;

        vec2 huv = height_uv(p + d_hat * s);
        if (any(lessThan(huv, vec2(0.0))) || any(greaterThanEqual(huv, vec2(1.0)))) break;

        vec2 pos_tex0 = huv * vec2(size0);
        ivec2 p0 = clamp(ivec2(pos_tex0), ivec2(0), size0 - 1);

        bool leaped = false;
        while (m > 0) {
            ivec2 mip_sz = textureSize(u_height_tex, m);
            ivec2 cell = min(p0 >> m, mip_sz - 1);
            float h_mip = texelFetch(u_height_tex, cell, m).r;

            ivec2 lo = cell << m;
            ivec2 hi = mix((cell + 1) << m, size0, equal(cell, mip_sz - 1));
            float ds_exit = cell_exit_step(pos_tex0, v_tex0, lo, hi, 0.05 * delta_s);
            float s_next = min(s + ds_exit, s_limit);

            float z_lo_min = z_recv + min(s * net_slope, s_next * net_slope) + eps_z;
            if (h_mip <= z_lo_min) {
                if (h_mip < z_recv - eps_z) on_self = false;
                s = s_next;
                m = min(m + 1, max_m);
                leaped = true;
                break;
            }
            m--;
        }

        if (leaped) continue;

        vec2 hs = texelFetch(u_height_tex, p0, 0).rg;
        if (on_self) {
            if (hs.x < z_recv - eps_z) {
                on_self = false;
            }
            else if (hs.x <= z_recv + eps_z) {
                s += delta_s;
                m = min(m + 1, max_m);
                continue;
            }
        }

        if (hs.y > 0.0 && hs.x > 0.0) {
            float z_ray = z_recv + s * slope + eps_z;
            float dz = max(s * pen_slope, 1e-4);
            float occ = hs.y * smoothstep(z_ray - dz, z_ray + dz, hs.x);
            occ_max = max(occ_max, occ);
        }

        s += delta_s;
        m = min(m + 1, max_m);
    }

    return 1.0 - occ_max;
}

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

void main()
{
    vec2 fbo_uv = gl_FragCoord.xy / u_light_vp;
    vec2 t_world = vec2(fbo_uv.x, 1.0 - fbo_uv.y);
    vec2 p = u_world_rect.xy + t_world * u_world_rect.zw;

    if (u_pass_mode == pass_ambient) {
        float ao = textureLod(u_ao_tex, fbo_uv, 0.0).r;
        float roof = sample_roof(p);
        vec3 amb = mix(u_amb_out.rgb, u_amb_in.rgb, roof);
        fs_hdr = vec4(amb * ao, 1.0);
        return;
    }

    vec2 px_world = u_world_rect.zw / u_light_vp;
    float delta_px = min(px_world.x, px_world.y);
    ivec2 h_sz = textureSize(u_height_tex, 0);
    vec2 h_texel = u_pad_rect.zw / vec2(h_sz);
    float delta_s = min(h_texel.x, h_texel.y);

    if (u_pass_mode == pass_sun) {
        float roof = sample_roof(p);
        float sky = 1.0 - roof;
        if (sky <= 1e-4) {
            fs_hdr = vec4(0.0);
            return;
        }

        float z_recv = sample_z_recv(p);
        vec2 d_hat = u_sun_dir.xy;
        float slope = u_sun_dir.z;
        float pen_slope = u_sun_dir.w;
        float eps_z = 1e-3 + 1e-3 * z_recv;

        vec3 t_wall = eval_walls(
            p, z_recv, d_hat, 0.0, true, slope, pen_slope, 0.0,
            u_sun_slice.x, u_sun_slice.y, true);
        if (max(t_wall.r, max(t_wall.g, t_wall.b)) <= 1e-5) {
            fs_hdr = vec4(0.0);
            return;
        }

        float v_obj = march_height_field(
            p, z_recv, d_hat, 1e30, slope, pen_slope, delta_s, eps_z);
        fs_hdr = vec4(u_sun_col.rgb * sky * t_wall * v_obj, 0.0);
        return;
    }

    gpu_light l = lights[v_light_idx];
    vec2 to_light = l.pos_z_rs.xy - p;
    float d = length(to_light);
    float r_out = l.rad_core_k.x;
    if (d > r_out) {
        fs_hdr = vec4(0.0);
        return;
    }

    vec3 i_rad = eval_radial_intensity(l, d);
    if (d <= 1e-4) {
        fs_hdr = vec4(i_rad, 0.0);
        return;
    }

    vec2 d_hat = to_light / d;
    i_rad *= eval_cone_mask(l, -d_hat);
    if (max(i_rad.r, max(i_rad.g, i_rad.b)) <= 1e-6) {
        fs_hdr = vec4(0.0);
        return;
    }

    float z_recv = sample_z_recv(p);
    float r_eff = max(l.pos_z_rs.w, 0.5 * delta_px);
    float slope = (l.pos_z_rs.z - z_recv) / d;
    float pen_slope = r_eff / d;
    float eps_z = 1e-3 + 1e-3 * z_recv;

    vec3 t_wall = eval_walls(
        p, z_recv, d_hat, d, false, slope, pen_slope, r_eff,
        l.wall_slice.x, l.wall_slice.y, true);
    if (max(t_wall.r, max(t_wall.g, t_wall.b)) <= 1e-5) {
        fs_hdr = vec4(0.0);
        return;
    }

    float v_obj = march_height_field(
        p, z_recv, d_hat, d, slope, pen_slope, delta_s, eps_z);
    fs_hdr = vec4(i_rad * t_wall * v_obj, 0.0);
}
