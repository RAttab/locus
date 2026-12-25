#version 450 core

// Fragment shader for hybrid FreeType font atlas quads (single-channel GL_R8).
// Outputs [linear premul] RGBA.
//
// References:
//   - Chris Green (Valve), "Improved Alpha-Tested Magnification for Vector
//     Textures and Special Effects" (ACM SIGGRAPH 2007) for SDF glyph edges
//     and outer halos.
//   - Porter & Duff, "Compositing Digital Images" (ACM SIGGRAPH 1984) for
//     premultiplied source-over fg-over-halo compositing.
//
// Packed parameters from quad.vert:
//   v_col0   = foreground color [linear premul]
//   v_col1   = optional SDF halo color [linear premul]
//   v_aux1.z = mode flag [0|1]: 0.0 = hinted raster bitmap, 1.0 = FreeType SDF
//   v_aux1.w = normalized outer halo width [0..0.45] (SDF mode only)

in vec2 v_local;        // [px, rel center] unused here
in vec2 v_uv;           // [uv] glyph atlas coordinate in [0..1]
in vec4 v_col0;         // [linear premul] foreground color
in vec4 v_col1;         // [linear premul] halo color
flat in vec4 v_rect;    // [px] (cx, cy, half_w, half_h) unused here
flat in vec4 v_aux0;    // [uv] (u0, v0, u1, v1) unused here
flat in vec4 v_aux1;    // (cos_a, sin_a, sdf_mode, halo_norm)
flat in uvec4 v_meta;   // (fg_rgba, halo_rgba, render_quad_tex, 0) unused here

layout(binding = 0) uniform sampler2D u_tex; // [0..1] single-channel GL_R8 glyph atlas

out vec4 fs_rgba;       // [linear premul]

void main()
{
    vec4 fg = v_col0;               // [linear premul]
    vec4 halo = v_col1;             // [linear premul]
    bool is_sdf = v_aux1.z >= 0.5;
    float halo_dist = v_aux1.w;     // [0..0.45] normalized SDF distance

    // Single-channel GL_R8 atlas [0..1]: coverage alpha in raster mode, or
    // normalized SDF distance in SDF mode (0.5 = outline, > 0.5 inside).
    float sample_r = texture(u_tex, v_uv).r; // [0..1]

    // Hinted raster mode: scale premultiplied foreground by glyph coverage alpha.
    if (!is_sdf) {
        fs_rgba = fg * sample_r;
        return;
    }

    // SDF mode: fwidth(sample_r) is the [0..1] SDF delta across 1 screen [px];
    // half of that forms a symmetric 1 [px] AA band around the 0.5 outline
    // (clamped <= 0.49 so 0.5 - aa_half stays positive under heavy minification).
    float aa_half = clamp(fwidth(sample_r) * 0.5, 0.001, 0.49); // [0..0.49]
    float fg_alpha = smoothstep(0.5 - aa_half, 0.5 + aa_half, sample_r); // [0..1]
    vec4 fg_out = fg * fg_alpha;                                // [linear premul]

    // Optional outer halo extends `halo_dist` outward from 0.5 toward 0.0.
    // Composite premultiplied fg over halo (Porter-Duff source-over).
    if (halo_dist > 0.0 && halo.a > 0.0) {
        float halo_edge = max(0.5 - halo_dist, aa_half);        // [0..0.5]
        float halo_alpha = smoothstep(halo_edge - aa_half, halo_edge + aa_half, sample_r);
        vec4 halo_out = halo * halo_alpha;                      // [linear premul]
        fs_rgba = fg_out + halo_out * (1.0 - fg_out.a);
    }
    else {
        fs_rgba = fg_out;
    }
}
