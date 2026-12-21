#version 450 core

// Vertex shader for indexed triangle meshes (render_mesh: triangles, complex
// polygons with holes, and extruded curve ribbons).
// Vertex attributes match struct gpu_mesh_vert (28 bytes) in render.c.
//
// References:
//   - algos/shaders.html for pipeline layout, packing, and projective v/edge.
//   - IEC 61966-2-1:1999 for sRGB -> linear color decode in srgb_to_linear().

layout(location = 0) in vec2 vs_pos;   // [px] pass-relative physical pixels (top-down)
layout(location = 1) in vec2 vs_uv;    // [uv] world-tiled or curve arc-length UV (arrives pre-multiplied: v * q when proj_v)
layout(location = 2) in float vs_edge; // [-1..+1] ribbon cross-width coord (arrives pre-multiplied: edge * q when proj_v)
layout(location = 3) in uint vs_rgba;  // packed sRGB RGBA8 (rgba_pack)
layout(location = 4) in float vs_q;    // [0..1] projective v/edge weight (1 = affine)

uniform vec2 u_viewport;               // [px] active render target or window size

out vec2 v_uv;                         // [uv]
out float v_edge;                      // [-1..+1]
out float v_q;                         // [0..1]
out vec4 v_col;                        // [linear premul]

// IEC 61966-2-1 sRGB [0..1] -> linear [0..1] decode (matches utils/color.c LUT).
vec3 srgb_to_linear(vec3 c)
{
    bvec3 lo = lessThanEqual(c, vec3(0.04045));
    vec3 linear_lo = c / 12.92;
    vec3 linear_hi = pow((c + 0.055) / 1.055, vec3(2.4));
    return mix(linear_hi, linear_lo, lo);
}

// Unpacks little-endian sRGB RGBA8 (rgba_pack) into [linear premul] vec4.
vec4 unpack_srgb_premul(uint rgba_u)
{
    vec4 c = unpackUnorm4x8(rgba_u); // [0..1] straight sRGB
    return vec4(srgb_to_linear(c.rgb) * c.a, c.a);
}

void main()
{
    // Map top-down [px] in [0, u_viewport] to bottom-up [NDC] in [-1, +1].
    vec2 ndc = (vs_pos / u_viewport) * 2.0 - 1.0; // [NDC] (Y still down)
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);  // [NDC] (Y flipped up)

    v_uv = vs_uv;
    v_edge = vs_edge;
    v_q = vs_q;
    v_col = unpack_srgb_premul(vs_rgba);
}
