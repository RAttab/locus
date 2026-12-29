#version 450 core

// Fragment shader for masked-floor compositing quads (render_masked; see
// brush_mask.vert and render_prim.c). Emits [linear premul] RGBA modulated by
// the GL_R8 chunk mask coverage, or [linear premul] alpha-mask wash (bit 1).

in vec2 v_floor_uv;   // [uv] interpolated floor texture coordinate
in vec2 v_mask_uv;    // [uv] interpolated mask atlas coordinate
in vec4 v_col0;       // [linear premul] tint color
flat in uint v_flags; // bit 0: has_tex, bit 1: alpha_mask

layout(binding = 0) uniform sampler2D u_tex;  // [linear premul] sampled floor texture
layout(binding = 1) uniform sampler2D u_mask; // [0..1] GL_R8 chunk mask atlas

// Bitmask packed in gpu_quad.meta.w by render_masked() (render_prim.c).
const uint mask_flag_has_tex    = 1u;
const uint mask_flag_alpha_mask = 2u;

out vec4 fs_rgba;     // [linear premul]


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    // Hoist derivatives before discard so mipmapped floor lookups stay uniform across 2x2 quads.
    vec2 duv_dx = dFdx(v_floor_uv);
    vec2 duv_dy = dFdy(v_floor_uv);

    float m = texture(u_mask, v_mask_uv).r; // [0..1] coverage
    // Skip zero-coverage pixels so unmasked areas do not touch background targets.
    if (m <= 0.0) discard;

    vec4 tex_col = ((v_flags & mask_flag_has_tex) != 0u)
        ? textureGrad(u_tex, v_floor_uv, duv_dx, duv_dy)
        : vec4(1.0); // [linear premul]

    if ((v_flags & mask_flag_alpha_mask) != 0u) {
        // Scale premultiplied wash tint by floor alpha and coverage, discarding floor RGB.
        fs_rgba = v_col0 * (tex_col.a * m);
        return;
    }

    // Both tex_col and v_col0 are premultiplied; scaling by coverage m preserves premul.
    fs_rgba = tex_col * v_col0 * m;
}
