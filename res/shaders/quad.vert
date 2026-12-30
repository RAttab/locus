#version 450 core

// Shared vertex shader for all SSBO-pulled 2D quads (quad_prim, quad_tex,
// quad_font). Drawn with glDrawArrays(GL_TRIANGLES, first * 6, count * 6) on
// an empty VAO; each quad is 64 bytes matching struct gpu_quad in render.c.
//
// References:
//   - IEC 61966-2-1:1999 for sRGB -> linear color decode in srgb_to_linear().
//
// Field packing by quad kind (meta.z):
//   0 = tex / font (unpadded; aux0 = [uv] bounds)
//   1 = rect       (aux0 = [px] radius, stroke_px, dash_len, dash_gap;
//                   aux1.z = [px] dash_phase)
//   2 = line       (aux0 = [px] half_len, half_w, dash_len, dash_gap;
//                   aux1.z = [px] dash_phase; meta.w = cap enum)
//   3 = circle     (aux0 = [px] inner_r, stroke_px, [rad] spread, [px] dash_len;
//                   aux1.zw = [px] dash_gap, dash_phase; meta.w = stroke RGBA8)
//   4 = ellipse    (rect.zw = [px] (rx, ry);
//                   aux0 = [px] inner_rx, inner_ry, stroke_px, 0;
//                   meta.w = stroke RGBA8)
//   5 = checker    (aux0 = [px] radius, stroke_px, cell_px, 0;
//                   meta.w = stroke RGBA8)
//   6 = grid       (aux0 = [px] origin_rel.xy, step_px, half_w_px;
//                   aux1.z = mark_px_or_duty; meta.w = grid_style enum)
//
// Common fields:
//   rect = (cx [px], cy [px], half_w [px], half_h [px])
//   aux1 = (cos_a, sin_a, kind-specific z, kind-specific w):
//          font=(font_sdf_mode, font_halo_norm), rect/line=(dash_phase, 0),
//          circle=(dash_gap, dash_phase), grid=(mark_px_or_duty, 0)
//   meta = (rgba0_packed, rgba1_packed, kind, flags_or_rgba2)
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

uniform vec2 u_viewport; // [px] active render target or window size

out vec2 v_local;        // [px, rel center] unrotated offset from (cx, cy)
out vec2 v_uv;           // [uv] interpolated texture or font atlas coordinate
out vec4 v_col0;         // [linear premul] unpacked meta.x color
out vec4 v_col1;         // [linear premul] unpacked meta.y color
flat out vec4 v_rect;    // [px] (cx, cy, half_w, half_h)
flat out vec4 v_aux0;    // kind-specific (see header)
flat out vec4 v_aux1;    // (cos_a, sin_a, kind-specific; see header)
flat out uvec4 v_meta;   // (rgba0, rgba1, kind, flags_or_rgba2)
flat out uint v_quad_id; // index into quads[] SSBO

// Must match enum render_quad_kind in render_prim.c.
const uint quad_kind_tex = 0u;

// Two triangles forming a unit quad in top-down screen space ([-1..+1]).
const vec2 corners[6] = vec2[6](
    vec2(-1.0, -1.0),
    vec2( 1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0,  1.0)
);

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
    uint quad_id = uint(gl_VertexID) / 6u;
    uint corner_idx = uint(gl_VertexID) % 6u;
    gpu_quad q = quads[quad_id];

    vec2 corner_sign = corners[corner_idx]; // [-1..+1] corner direction
    vec2 center = q.rect.xy;                // [px] quad center (top-down)
    vec2 half_size = q.rect.zw;             // [px] quad half-extents

    // SDF primitives (meta.z != 0) expand by 1 [px] on each side so the outer
    // [0, +0.5] AA transition band has fragments to rasterize.
    // Textured & font quads (meta.z == 0) stay unpadded so UVs never bleed
    // outside their sprite or glyph atlas sub-rectangle.
    float aa_pad = (q.meta.z != quad_kind_tex) ? 1.0 : 0.0; // [px]
    vec2 local = corner_sign * (half_size + aa_pad);         // [px, rel center]

    // 2D rotation matrix around (0, 0); only applied to screen placement so the
    // fragment shader receives unrotated `v_local` for simple axis-aligned SDFs.
    float cos_a = q.aux1.x;
    float sin_a = q.aux1.y;
    vec2 rotated = vec2(                                     // [px, rel center]
        local.x * cos_a - local.y * sin_a,
        local.x * sin_a + local.y * cos_a
    );
    vec2 screen_pos = center + rotated;                      // [px] top-down

    // Map top-down [px] in [0, u_viewport] to bottom-up [NDC] in [-1, +1].
    vec2 ndc = (screen_pos / u_viewport) * 2.0 - 1.0;        // [NDC] (Y still down)
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);             // [NDC] (Y flipped up)

    // Map corner_sign [-1..+1] -> [0..1] to interpolate between uv_min and uv_max.
    vec2 uv_t = corner_sign * 0.5 + 0.5;                     // [0..1]
    vec2 uv_min = q.aux0.xy;                                 // [uv]
    vec2 uv_max = q.aux0.zw;                                 // [uv]

    v_local = local;
    v_uv = mix(uv_min, uv_max, uv_t);
    v_col0 = unpack_srgb_premul(q.meta.x);
    v_col1 = unpack_srgb_premul(q.meta.y);
    v_rect = q.rect;
    v_aux0 = q.aux0;
    v_aux1 = q.aux1;
    v_meta = q.meta;
    v_quad_id = quad_id;
}
