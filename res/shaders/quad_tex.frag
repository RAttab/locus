#version 450 core

// Fragment shader for textured quads (stamps, sprites, and offscreen FBO blits).
// Supports alpha-mask washes (bit 0) and Dungeondraft red-channel custom-color
// replacement in sRGB space (bit 1) before multiplicative linear tinting (v_col0).
//
// References:
//   - IEC 61966-2-1:1999 (sRGB transfer function encode/decode).

in vec2 v_local;        // [px, rel center] unused here
in vec2 v_uv;           // [uv] interpolated texture coordinate
in vec4 v_col0;         // [linear premul] tint color
in vec4 v_col1;         // [linear premul] custom recolor target (a == 0 unused)
flat in vec4 v_rect;    // [px] (cx, cy, half_w, half_h) unused here
flat in vec4 v_aux0;    // [uv] (u0, v0, u1, v1) unused here
flat in vec4 v_aux1;    // (cos_a, sin_a, 0, 0) unused here
flat in uvec4 v_meta;   // (tint_rgba, recolor_rgba, render_quad_tex, tex_flags)

layout(binding = 0) uniform sampler2D u_tex; // [linear premul] sampled sprite/FBO texture

// Bitmask packed in v_meta.w in render_prim.c:
//   bit 0: tint * tex.a wash (ignores tex.rgb)
//   bit 1: Dungeondraft red-channel replacement using v_col1 and packed unorms in bits 8..31
const uint tex_flag_alpha_mask = 1u;
const uint tex_flag_recolor    = 2u;

out vec4 fs_rgba;       // [linear premul]


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// IEC 61966-2-1 sRGB [0..1] -> linear [0..1] decode (matches utils/color.c LUT).
vec3 srgb_to_linear(vec3 c)
{
    bvec3 lo = lessThanEqual(c, vec3(0.04045));
    vec3 linear_lo = c / 12.92;
    vec3 linear_hi = pow((c + 0.055) / 1.055, vec3(2.4));
    return mix(linear_hi, linear_lo, lo);
}

// IEC 61966-2-1 linear [0..1] -> sRGB [0..1] encode (matches utils/color.c).
vec3 linear_to_srgb(vec3 c)
{
    vec3 clamped = clamp(c, 0.0, 1.0);
    bvec3 lo = lessThanEqual(clamped, vec3(0.0031308));
    vec3 srgb_lo = clamped * 12.92;
    vec3 srgb_hi = 1.055 * pow(clamped, vec3(1.0 / 2.4)) - 0.055;
    return mix(srgb_hi, srgb_lo, lo);
}


// Dungeondraft-compatible sRGB red-channel replacement.
// Un-premultiplies `tex_col` [linear premul] to straight sRGB, detects red-dominant
// pixels using packed unorm8 thresholds in `flags` bits 8..31 (min_red, red_tol, min_sat),
// lifts neutral luminance toward `recolor` [linear premul], and re-premultiplies to linear.
vec4 apply_red_recolor(vec4 tex_col, vec4 recolor, uint flags)
{
    vec3 straight_lin = clamp(tex_col.rgb / tex_col.a, 0.0, 1.0); // [linear]
    vec3 s = linear_to_srgb(straight_lin);                        // [sRGB, 0..1]

    // Unpack [0..1] thresholds packed in render_tex() (render_prim.c) at shifts 8u/16u/24u.
    float min_red = float((flags >> 8u) & 0xFFu) / 255.0;         // [0..1]
    float red_tol = float((flags >> 16u) & 0xFFu) / 255.0;        // [0..1]
    float min_sat = float((flags >> 24u) & 0xFFu) / 255.0;        // [0..1]

    float gb_max = max(s.g, s.b);                                 // [sRGB, 0..1]
    float gb_min = min(s.g, s.b);                                 // [sRGB, 0..1]
    float redness = s.r - gb_max;                                 // [0..1]
    float sat = (s.r > 1e-4) ? ((s.r - gb_min) / s.r) : 0.0;      // [0..1]

    // Uniform [t, t + 0.02] feathering avoids hard chroma banding while keeping <= t un-recolored.
    float m_red = smoothstep(min_red, min_red + 0.02, redness);                    // [0..1]
    float m_tol = 1.0 - smoothstep(red_tol, red_tol + 0.02, abs(s.g - s.b));       // [0..1]
    float m_sat = (min_sat > 0.0) ? smoothstep(min_sat, min_sat + 0.02, sat) : 1.0; // [0..1]
    float m = m_red * m_tol * m_sat;                                               // [0..1]

    vec3 custom_lin = (recolor.a > 1e-4) ? clamp(recolor.rgb / recolor.a, 0.0, 1.0) : vec3(0.0); // [linear]
    vec3 custom_srgb = linear_to_srgb(custom_lin);                                                // [sRGB, 0..1]

    // Preserve neutral gray luminance floor while scaling target color by excess red lift.
    float neutral = 0.5 * (s.g + s.b);                                                           // [sRGB, 0..1]
    vec3 recolored_srgb = clamp(custom_srgb * max(s.r - neutral, 0.0) + vec3(neutral), 0.0, 1.0); // [sRGB, 0..1]
    vec3 out_srgb = mix(s, recolored_srgb, m * recolor.a);                                       // [sRGB, 0..1]

    return vec4(srgb_to_linear(out_srgb) * tex_col.a, tex_col.a); // [linear premul]
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    vec4 tex_col = texture(u_tex, v_uv); // [linear premul]
    vec4 tint = v_col0;                  // [linear premul]

    if ((v_meta.w & tex_flag_alpha_mask) != 0u) {
        fs_rgba = tint * tex_col.a;
        return;
    }

    if ((v_meta.w & tex_flag_recolor) != 0u && tex_col.a > 1e-4) {
        fs_rgba = apply_red_recolor(tex_col, v_col1, v_meta.w) * tint;
        return;
    }

    fs_rgba = tex_col * tint;
}
