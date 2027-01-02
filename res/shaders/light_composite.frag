#version 450 core

// Pass 4 unified HDR scene compositing fragment shader (direct and tiled):
// samples scene albedo (`u_albedo`), optional cached static lightmap tile array
// (`u_tile_arr`), and either the direct single-pass lightmap or dynamic light
// overlay (`u_light`), applying shadow_floor, exposure, style_bands irradiance
// stepping, max-channel soft-shoulder tonemap, and Purkinje shadow_desat grading
// in a single draw call.
// Driven by quad.vert via render_light_composite() (src/engine/light.c) and
// render_light_cache_composite() (src/engine/light_cache_gl.c).
// Coordinate spaces: fragment [px] in [0, u_viewport], tile [uv] in
// [0.5/272 .. 271.5/272], radiance [linear HDR] -> [linear premul] RGBA
// (subsequently encoded to sRGB by GL_FRAMEBUFFER_SRGB).
// See algos/lighting_cache.html and algos/lighting.html (Section 5.3).
//
// References:
//   - Reinhard, Stark, Shirley & Ferwerda, "Photographic Tone Reproduction for
//     Digital Images" (ACM SIGGRAPH 2002) for rational highlight compression.
//   - Lottes, "Advanced Techniques and Optimization of HDR Color Pipelines"
//     (GDC 2016) for hue-preserving max-channel HDR tone mapping.
//   - ITU-R BT.709-6 luminance weights (0.2126, 0.7152, 0.0722).

// Matches struct gpu_quad in src/engine/render.c (64 bytes, std430).
// Holds a leading header quad (grading options) followed by 1 direct quad or N tile quads.
struct gpu_quad
{
    vec4 rect;  // [px] header: (dst_x0, dst_y0, 1/dst_w, 1/dst_h); quad: (cx, cy, half_w, half_h)
    vec4 aux0;  // tile: [uv] (u0, v0, u1, v1) or [linear HDR] fallback ambient RGBA
    vec4 aux1;  // header: (cos_a, sin_a, exposure, shoulder_knee [1e-4..1]); quad: (1, 0, 0, 0)
    uvec4 meta; // header: (floatBits(shadow_desat), floatBits(shadow_floor), kind, bands|(scope<<8)|(soft<<16))
                // quad: (layer_or_sentinel, hdr_rel_offset, quad_kind, 0)
};

layout(std430, binding = 0) readonly buffer quad_buf
{
    gpu_quad quads[];
};

in vec2 v_local;         // [px, rel center] unused here
in vec2 v_uv;            // [uv] bottom-up tile array coordinate inside [8/272 .. 264/272]
in vec4 v_col0;          // [linear premul] unused here
in vec4 v_col1;          // [linear premul] unused here
flat in vec4 v_rect;     // [px] (cx, cy, half_w, half_h) unused here
flat in vec4 v_aux0;     // [linear HDR] fallback ambient RGBA when v_meta.x == tile_layer_fallback
flat in vec4 v_aux1;     // (cos_a, sin_a, 0, 0) unused here
flat in uvec4 v_meta;    // (layer_or_sentinel, hdr_rel_offset, quad_kind, 0)
flat in uint v_quad_id;  // SSBO quad index of this tile/direct quad

uniform vec2 u_viewport; // [px] active render target or window size

layout(binding = 0) uniform sampler2D u_albedo;        // [linear premul] offscreen scene albedo FBO
layout(binding = 1) uniform sampler2DArray u_tile_arr; // [linear HDR] GL_RGBA16F tiled static lightmaps
layout(binding = 2) uniform sampler2D u_light;         // [linear HDR] direct lightmap or dynamic overlay

out vec4 fs_rgba;        // [linear premul] tone-mapped scene color

// Sentinels in v_meta.x distinguishing tiled cache layers from fallback/direct modes.
const uint tile_layer_fallback = 0xFFFFFFFFu;
const uint tile_layer_direct   = 0xFFFFFFFEu;
// Band scope in (hdr.meta.w >> 8) & 0xFF (matches enum render_light_band_scope in src/engine/light.h).
const uint band_scope_indoors  = 1u;

// ITU-R BT.709-6 linear RGB -> relative luminance weights.
const vec3 rec709_luma = vec3(0.2126, 0.7152, 0.0722);
// Purkinje scotopic cool-blue tint applied in deep shadow regions.
const vec3 purkinje_tint = vec3(0.90, 0.98, 1.24);


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// Clamps [linear HDR] RGB into finite non-negative half-float bounds [0, 65504],
// mapping NaN -> 0.0 and +Inf -> 65504.0 so HDR overflows never poison grading.
vec3 sanitize_hdr(vec3 c)
{
    vec3 inf_val = mix(vec3(0.0), vec3(65504.0), greaterThan(c, vec3(0.0)));
    vec3 safe = mix(c, inf_val, isinf(c));
    safe = mix(safe, vec3(0.0), isnan(safe));
    return clamp(safe, vec3(0.0), vec3(65504.0));
}

// Step B — Stylized Banding: compresses HDR luminance into perceptual [0, 1)
// via sqrt(L / (L + 1)), steps across `bands` soft-edged tiers (scoped globally
// or to roofed interiors via `roof`), inverts back to [linear HDR], and rescales
// `e_exp` uniformly so floor/wall artwork stays sharp.
vec3 apply_style_bands(vec3 e_exp, float roof, uint meta_w, inout float l_light)
{
    uint bands = meta_w & 0xFFu;
    uint band_scope = (meta_w >> 8u) & 0xFFu;
    float band_soft = float((meta_w >> 16u) & 0xFFu) / 255.0; // [0..1]
    float scope_w = (band_scope == band_scope_indoors) ? roof : 1.0; // [0..1]
    if (bands < 2u || scope_w <= 1e-4 || l_light <= 1e-6) return e_exp;

    float t = sqrt(clamp(l_light / (l_light + 1.0), 0.0, 0.9999)); // [0..1) perceptual ramp
    float n = float(bands);
    float u = clamp(t * n - 0.5, 0.0, n - 1.0);
    float hw = mix(0.02, 0.48, band_soft);                         // [0..0.5] transition half-width
    float band_f = floor(u) + smoothstep(0.5 - hw, 0.5 + hw, fract(u));
    float t_q = (band_f + 0.5) / n;
    float t_new = mix(t, t_q, smoothstep(0.0, 0.12, t));           // fade banding near black
    float norm_new = clamp(t_new * t_new, 0.0, 0.999);
    float l_new = norm_new / (1.0 - norm_new);                     // [linear HDR] quantized luma
    float scale = mix(1.0, l_new / l_light, scope_w);
    l_light *= scale;
    return e_exp * scale;
}

// Step C — Identity-knee rational soft shoulder on peak channel m_c (Reinhard 2002 /
// Lottes 2016): exact identity for m_c <= k, rational rolloff into [k, 1) above k,
// scaling RGB uniformly by (mapped / m_c) to preserve hue/saturation.
vec3 tonemap_soft_shoulder(vec3 c_lin, float k)
{
    float m_c = max(c_lin.r, max(c_lin.g, c_lin.b)); // [linear HDR] peak channel
    float s_k = 1.0 - k;                             // [0..1] remaining shoulder headroom

    float mapped; // [0..1] compressed peak luminance
    if (m_c <= k) {
        mapped = m_c;
    }
    else if (s_k <= 1e-6 || isinf(m_c)) {
        mapped = 1.0;
    }
    else {
        float over = m_c - k;
        mapped = k + s_k * (over / (over + s_k));
    }

    // Guard Inf channels (Inf * 0 == NaN) and near-zero black.
    if (isinf(m_c)) return mix(vec3(0.0), vec3(1.0), isinf(c_lin));
    return (m_c > 1e-6) ? (c_lin * (mapped / m_c)) : vec3(0.0);
}

// Step D — Shadow Desaturation / Purkinje Cool Shift: blends low-irradiance
// shadows (l_light < 0.35 [linear HDR]) toward BT.709 luminance * purkinje_tint
// while leaving brightly lit regions vivid.
vec3 apply_shadow_desat(vec3 c_out, float l_light, float shadow_desat)
{
    if (shadow_desat <= 0.0) return c_out;
    float dark_w = (1.0 - smoothstep(0.02, 0.35, l_light)) * shadow_desat; // [0..1]
    float luma = dot(c_out, rec709_luma);                                  // [0..1]
    return mix(c_out, vec3(luma) * purkinje_tint, dark_w);
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    gpu_quad hdr = quads[v_quad_id - v_meta.y];
    vec2 px_td = vec2(gl_FragCoord.x, u_viewport.y - gl_FragCoord.y); // [px] top-down
    vec2 t_dst = clamp((px_td - hdr.rect.xy) * hdr.rect.zw, vec2(0.0), vec2(1.0));
    vec2 fbo_uv = vec2(t_dst.x, 1.0 - t_dst.y);                       // [uv] bottom-up FBO

    // Sample scene albedo and early-out transparent background texels to avoid
    // dividing by zero during un-premultiplication.
    vec4 albedo = textureLod(u_albedo, fbo_uv, 0.0);                  // [linear premul]
    float a = albedo.a;                                               // [0..1]
    if (a <= 1e-5) {
        fs_rgba = vec4(0.0);
        return;
    }

    vec3 c_albedo = max(albedo.rgb, vec3(0.0)) / a;                   // [0..1] straight linear
    vec4 lm = textureLod(u_light, fbo_uv, 0.0);                       // [linear HDR] direct or dyn
    float roof = lm.a;
    if (v_meta.x != tile_layer_direct) {
        vec4 tile_lm = (v_meta.x == tile_layer_fallback)
            ? v_aux0
            : textureLod(u_tile_arr, vec3(v_uv, float(v_meta.x)), 0.0);
        lm.rgb += tile_lm.rgb;
        roof = tile_lm.a;
    }

    vec3 e_hdr = sanitize_hdr(lm.rgb);                                // [linear HDR]
    roof = isnan(roof) ? 0.0 : clamp(roof, 0.0, 1.0);                 // [0..1] indoor coverage
    float exposure = clamp(hdr.aux1.z, 0.0, 65504.0);
    float k = clamp(hdr.aux1.w, 1e-4, 1.0);                           // [0..1] identity knee
    float shadow_desat = clamp(uintBitsToFloat(hdr.meta.x), 0.0, 1.0);
    float shadow_floor = clamp(uintBitsToFloat(hdr.meta.y), 0.0, 0.5);

    // Step A — Shadow Floor: lift deep unlit areas before exposure.
    if (shadow_floor > 0.0) e_hdr = max(e_hdr, vec3(shadow_floor));

    // Step B — Exposure & Stylized Banding.
    vec3 e_exp = exposure * e_hdr;                                    // [linear HDR]
    float l_light = dot(e_exp, rec709_luma);                          // [linear HDR]
    e_exp = apply_style_bands(e_exp, roof, hdr.meta.w, l_light);

    // Step C & D — Albedo multiply, soft-shoulder tone map, and Purkinje desat.
    vec3 c_out = tonemap_soft_shoulder(c_albedo * e_exp, k);
    c_out = apply_shadow_desat(c_out, l_light, shadow_desat);

    fs_rgba = vec4(clamp(c_out, vec3(0.0), vec3(1.0)) * a, a);
}
