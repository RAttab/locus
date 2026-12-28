#version 450 core

// Vertex shader for SSBO-pulled masked-floor compositing quads (render_masked).
// Drawn with glDrawArrays(GL_TRIANGLES, first * 6, count * 6) on an empty VAO;
// each quad is 64 bytes matching struct gpu_quad in render.c.
//
// References:
//   - IEC 61966-2-1:1999 for sRGB -> linear color decode in srgb_to_linear().
//
// Field packing (meta.z == quad_kind_masked):
//   rect = (cx [px], cy [px], half_w [px], half_h [px])
//   aux0 = (uv_center.x [uv], uv_center.y [uv], uv_half_dx.x [uv], uv_half_dx.y [uv])
//   aux1 = (uv_half_dy.x [uv], uv_half_dy.y [uv], mask_w [px], mask_h [px])
//   meta = (tint_rgba8, mask_x | (mask_y << 16), quad_kind_masked, flags)
//          flags: bit 0 = has_tex, bit 1 = alpha_mask
struct gpu_quad
{
    vec4 rect;
    vec4 aux0;
    vec4 aux1;
    uvec4 meta;
};

layout(std430, binding = 0) readonly buffer quad_buf
{
    gpu_quad quads[];
};

uniform vec2 u_viewport;                      // [px] active render target or window size
layout(binding = 1) uniform sampler2D u_mask; // [0..1] GL_R8 chunk mask atlas

out vec2 v_floor_uv;                          // [uv] interpolated floor texture coordinate
out vec2 v_mask_uv;                           // [uv] interpolated mask atlas coordinate
out vec4 v_col0;                              // [linear premul] tint color
flat out uint v_flags;                        // bit 0: has_tex, bit 1: alpha_mask

// Must match render_quad_masked in render_prim.c.
const uint quad_kind_masked = 7u;

// Two triangles forming a unit quad in top-down screen space ([-1..+1]).
const vec2 corners[6] = vec2[6](
    vec2(-1.0, -1.0),
    vec2( 1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0,  1.0)
);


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

// Unpacks little-endian sRGB RGBA8 (rgba_pack) into [linear premul] vec4.
vec4 unpack_srgb_premul(uint rgba_u)
{
    vec4 c = unpackUnorm4x8(rgba_u); // [0..1] straight sRGB
    return vec4(srgb_to_linear(c.rgb) * c.a, c.a);
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    uint quad_id = uint(gl_VertexID) / 6u;
    uint corner_idx = uint(gl_VertexID) % 6u;
    gpu_quad q = quads[quad_id];

    vec2 corner_sign = corners[corner_idx]; // [-1..+1] corner direction
    vec2 screen_pos = q.rect.xy + corner_sign * q.rect.zw; // [px] top-down

    // Map top-down [px] in [0, u_viewport] to bottom-up [NDC] in [-1, +1].
    vec2 ndc = (screen_pos / u_viewport) * 2.0 - 1.0;        // [NDC] (Y still down)
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);             // [NDC] (Y flipped up)

    // Evaluate affine floor texture UVs around quad center across half-extents.
    v_floor_uv = q.aux0.xy + corner_sign.x * q.aux0.zw + corner_sign.y * q.aux1.xy;

    // Normalize chunk mask sub-rectangle texel coordinates to [0..1] atlas UVs.
    vec2 mask_sz = max(vec2(textureSize(u_mask, 0)), vec2(1.0));
    vec2 mask_org = vec2(float(q.meta.y & 0xFFFFu), float(q.meta.y >> 16u));
    vec2 uv_t = corner_sign * 0.5 + 0.5;
    v_mask_uv = (mask_org + uv_t * q.aux1.zw) / mask_sz;

    v_col0 = unpack_srgb_premul(q.meta.x);
    v_flags = q.meta.w;
}
