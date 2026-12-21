#version 450 core

// Fragment shader for textured quads (stamps, sprites, and offscreen FBO blits).
// Both the sampled texture (uploaded premultiplied in linear/sRGB) and tint
// (v_col0) are [linear premul], so component-wise multiplication preserves
// premultiplied alpha.

in vec2 v_local;        // [px, rel center] unused here
in vec2 v_uv;           // [uv] interpolated texture coordinate
in vec4 v_col0;         // [linear premul] tint color
in vec4 v_col1;         // unused here
flat in vec4 v_rect;    // [px] (cx, cy, half_w, half_h) unused here
flat in vec4 v_aux0;    // [uv] (u0, v0, u1, v1) unused here
flat in vec4 v_aux1;    // (cos_a, sin_a, 0, 0) unused here
flat in uvec4 v_meta;   // (tint_rgba, 0, render_quad_tex, tex_flags)

layout(binding = 0) uniform sampler2D u_tex; // [linear premul] sampled sprite/FBO texture

// Bitmask packed in v_meta.w in render_prim.c:
const uint tex_flag_alpha_mask = 1u; // Bit 0: tint * tex.a wash (ignores tex.rgb)

out vec4 fs_rgba;       // [linear premul]

void main()
{
    vec4 tex_col = texture(u_tex, v_uv); // [linear premul]
    vec4 tint = v_col0;                  // [linear premul]
    fs_rgba = ((v_meta.w & tex_flag_alpha_mask) != 0u)
        ? (tint * tex_col.a)
        : (tex_col * tint);
}
