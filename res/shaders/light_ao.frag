#version 450 core

// Pass 2: 8-direction jittered height-buffer + wall-base contact AO into GL_R8.
// See algos/lighting.html (5.1 Pass 2 - Height-Aware Contact Ambient Occlusion).

// matches struct gpu_wall in src/engine/light_gl.c
struct gpu_wall
{
    vec4 ab;         // (ax, ay, bx, by) [world rel]
    vec4 h_op_bleed; // (height, opacity, bleed, flags)
    vec4 tint;       // linear RGB transmittance
};

layout(std430, binding = 1) readonly buffer wall_buf
{
    gpu_wall walls[];
};

layout(binding = 0) uniform sampler2D u_height_tex;

uniform vec2 u_light_vp;   // [px] AO / lightmap resolution
uniform vec4 u_world_rect; // (0, 0, world_w, world_h) [world rel]
uniform vec4 u_pad_rect;   // (pad_x0, pad_y0, pad_w, pad_h) [world rel]
uniform vec2 u_ao_params;  // (ao_radius [world], ao_strength [0..1])
uniform uint u_wall_count;
uniform int u_has_objs;

out vec4 fs_ao;

const uint wall_flag_inf = 1u; // matches light_wall_flag_inf in src/engine/light_gl.c
const float two_pi = 6.28318530718;

float ign(vec2 px)
{
    return fract(52.9829189 * fract(0.06711056 * px.x + 0.00583715 * px.y));
}

vec2 height_uv(vec2 q)
{
    vec2 t_pad = (q - u_pad_rect.xy) / u_pad_rect.zw; // [0..1] Y-down
    return vec2(t_pad.x, 1.0 - t_pad.y);              // [uv] FBO bottom-up
}

vec2 sample_height(vec2 q)
{
    vec2 uv = height_uv(q);
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
        return vec2(0.0);
    }
    return textureLod(u_height_tex, uv, 0.0).rg;
}

// sin(psi) = dh / sqrt(dh^2 + dist^2) horizon angle blockage (Section 5.1).
float horizon_sin(float dh, float dist)
{
    return (dh > 0.0) ? (dh / sqrt(dh * dh + dist * dist)) : 0.0;
}

// Evaluates one sample ring at distance r using 1.25 * R_ao decay so the outer
// ring retains gentle weight (Section 5.1).
float sample_obj_ring(vec2 p, float z_recv, vec2 dir, float r, float inv_decay)
{
    vec2 s = sample_height(p + dir * r);
    float dh = max(s.x - z_recv, 0.0);
    return s.y * horizon_sin(dh, r) * (1.0 - r * inv_decay);
}

float eval_obj_ao(vec2 p, float z_recv, float r_ao)
{
    if (u_has_objs == 0) return 0.0;

    float base_ang = two_pi * ign(gl_FragCoord.xy);
    float sum = 0.0;
    float r_inner = 0.4 * r_ao;
    float inv_decay = 1.0 / (1.25 * r_ao);

    for (int n = 0; n < 8; ++n) {
        float ang = base_ang + float(n) * (two_pi / 8.0);
        vec2 dir = vec2(cos(ang), sin(ang));
        float occ0 = sample_obj_ring(p, z_recv, dir, r_inner, inv_decay);
        float occ1 = sample_obj_ring(p, z_recv, dir, r_ao, inv_decay);
        sum += max(occ0, occ1);
    }
    return sum * 0.125;
}

float eval_wall_ao(vec2 p, float z_recv, float r_ao)
{
    float occ_wall = 0.0;
    for (uint i = 0u; i < u_wall_count; ++i) {
        gpu_wall w = walls[i];
        vec2 a = w.ab.xy;
        vec2 b = w.ab.zw;

        vec2 bmin = min(a, b) - r_ao;
        vec2 bmax = max(a, b) + r_ao;
        if (p.x < bmin.x || p.x > bmax.x || p.y < bmin.y || p.y > bmax.y) continue;

        vec2 ab = b - a;
        float len2 = dot(ab, ab);
        float proj = (len2 > 1e-8) ? clamp(dot(p - a, ab) / len2, 0.0, 1.0) : 0.0;
        float d_seg = length(p - (a + ab * proj));
        if (d_seg >= r_ao) continue;

        bool is_inf = (uint(w.h_op_bleed.w) & wall_flag_inf) != 0u;
        float horiz = is_inf ? 1.0 : horizon_sin(max(w.h_op_bleed.x - z_recv, 0.0), d_seg);
        float fall = 1.0 - d_seg / r_ao;
        occ_wall = max(occ_wall, w.h_op_bleed.y * fall * fall * horiz);
        if (occ_wall >= 0.999) break;
    }
    return occ_wall;
}

void main()
{
    float r_ao = max(u_ao_params.x, 1e-4);
    float k_ao = clamp(u_ao_params.y, 0.0, 1.0);

    vec2 fbo_uv = gl_FragCoord.xy / u_light_vp;
    vec2 t_world = vec2(fbo_uv.x, 1.0 - fbo_uv.y);
    vec2 p = u_world_rect.xy + t_world * u_world_rect.zw;

    float z_recv = (u_has_objs != 0) ? sample_height(p).x : 0.0;
    float occ = max(eval_obj_ao(p, z_recv, r_ao), eval_wall_ao(p, z_recv, r_ao));
    float ao = clamp(1.0 - k_ao * occ, 0.0, 1.0);
    fs_ao = vec4(ao, 0.0, 0.0, 1.0);
}
