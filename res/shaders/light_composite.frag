#version 450 core

// Pass 4 fragment shader: HDR scene compositing, mood grading, and soft-shoulder
// tone mapping. Driven by the shared quad.vert pipeline (render_light_composite()
// in src/engine/light.c). Un-premultiplies scene albedo, lifts deep unlit areas
// by shadow_floor, applies exposure and optional style_bands irradiance stepping,
// multiplies by albedo, compresses highlights via a max-channel identity-knee
// rational soft-shoulder curve, applies shadow_desat (Purkinje cool shift) in
// dark shadows, and re-premultiplies by albedo alpha into [linear premul] RGBA
// (subsequently encoded to sRGB by GL_FRAMEBUFFER_SRGB).
// See algos/lighting.html (Section 5.2).
//
// References:
//   - Reinhard, Stark, Shirley & Ferwerda, "Photographic Tone Reproduction for
//     Digital Images" (ACM SIGGRAPH 2002) for rational highlight compression.
//   - Lottes, "Advanced Techniques and Optimization of HDR Color Pipelines"
//     (GDC 2016) for hue-preserving max-channel HDR tone mapping.
//   - ITU-R BT.709-6 luminance weights (0.2126, 0.7152, 0.0722).

in vec2 v_local;        // [px, rel center] unused here
in vec2 v_uv;           // [uv] bottom-up FBO texture coordinate in [0..1]
in vec4 v_col0;         // [linear premul] unused here (white from render_light_composite)
in vec4 v_col1;         // [linear premul] unused here
flat in vec4 v_rect;    // [px] (cx, cy, half_w, half_h) unused here
flat in vec4 v_aux0;    // [uv] (u0, v0, u1, v1) unused here
flat in vec4 v_aux1;    // (cos_a, sin_a, exposure, shoulder_knee [1e-4..1])
                        // packed by render_light_composite() in src/engine/light.c
flat in uvec4 v_meta;   // (floatBits(shadow_desat), floatBits(shadow_floor), kind,
                        //  bands | (scope << 8) | (soft_u8 << 16))
                        // v_aux1.xy remains (1, 0) for quad.vert vertex rotation

layout(binding = 0) uniform sampler2D u_albedo; // [linear premul] offscreen scene albedo FBO
layout(binding = 1) uniform sampler2D u_light;  // [linear HDR] GL_RGBA16F lightmap E_HDR

out vec4 fs_rgba;       // [linear premul] tone-mapped scene color

// ITU-R BT.709-6 linear RGB -> relative luminance weights.
const vec3 rec709_luma = vec3(0.2126, 0.7152, 0.0722);
// Purkinje scotopic cool-blue tint applied in deep shadow regions.
const vec3 purkinje_tint = vec3(0.90, 0.98, 1.24);


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    // Sample scene albedo and early-out transparent background texels to avoid
    // dividing by zero during un-premultiplication.
    vec4 albedo = texture(u_albedo, v_uv); // [linear premul]
    float a = albedo.a;                    // [0..1]
    if (a <= 1e-5) {
        fs_rgba = vec4(0.0);
        return;
    }

    // Recover straight albedo [0..1] and clamp HDR irradiance / parameters to
    // finite half-float bounds [0, 65504] to guard against NaN/negative inputs.
    // Use explicit textureLod() because the early return above makes control flow non-uniform.
    vec3 c_albedo = max(albedo.rgb, vec3(0.0)) / a;                          // [0..1] straight linear
    vec4 lm = textureLod(u_light, v_uv, 0.0);
    vec3 e_hdr = clamp(lm.rgb, vec3(0.0), vec3(65504.0));                    // [linear HDR]
    float roof = clamp(lm.a, 0.0, 1.0);                                      // [0..1] indoor coverage
    float exposure = clamp(v_aux1.z, 0.0, 65504.0);
    float k = clamp(v_aux1.w, 1e-4, 1.0);  // [0..1] identity knee (k = 1 -> raw clamp)
    float s_k = 1.0 - k;                   // remaining [k, 1] shoulder headroom
    float shadow_desat = clamp(uintBitsToFloat(v_meta.x), 0.0, 1.0);
    float shadow_floor = clamp(uintBitsToFloat(v_meta.y), 0.0, 0.5);

    // Step A — Shadow Floor: lift deep unlit regions before exposure so floor
    // textures and grid lines remain legible without washing out bright pools.
    if (shadow_floor > 0.0) {
        e_hdr = max(e_hdr, vec3(shadow_floor));
    }

    // Step B — Exposed Irradiance & Stylized Banding: compress HDR luminance into
    // perceptual [0, 1) via sqrt(L / (L + 1)), step across `bands` soft-edged
    // tiers (scoped globally or to roofed interiors via `lm.a`), invert back to
    // [linear HDR], and rescale e_exp uniformly so floor/wall art stays sharp.
    vec3 e_exp = exposure * e_hdr; // [linear HDR]
    float l_light = dot(e_exp, rec709_luma); // [linear HDR] relative luminance
    uint bands = v_meta.w & 0xFFu;
    uint band_scope = (v_meta.w >> 8u) & 0xFFu;
    float band_soft = float((v_meta.w >> 16u) & 0xFFu) / 255.0;
    float scope_w = (band_scope == 1u) ? roof : 1.0;
    if (bands >= 2u && scope_w > 1e-4 && l_light > 1e-6) {
        float t = sqrt(clamp(l_light / (l_light + 1.0), 0.0, 0.9999)); // [0..1) perceptual ramp
        float n = float(bands);
        float u = clamp(t * n - 0.5, 0.0, n - 1.0);
        float hw = mix(0.02, 0.48, band_soft);
        float band_f = floor(u) + smoothstep(0.5 - hw, 0.5 + hw, fract(u));
        float t_q = (band_f + 0.5) / n;
        float t_new = mix(t, t_q, smoothstep(0.0, 0.12, t)); // fade banding near black
        float norm_new = clamp(t_new * t_new, 0.0, 0.999);
        float l_new = norm_new / (1.0 - norm_new);           // [linear HDR] quantized luma
        float scale = mix(1.0, l_new / l_light, scope_w);
        e_exp *= scale;
        l_light *= scale;
    }

    // Step C — Compute linear HDR output before tone mapping and extract peak channel m_c.
    vec3 c_lin = c_albedo * e_exp; // [linear HDR]
    float m_c = max(c_lin.r, max(c_lin.g, c_lin.b));

    // Identity-knee rational soft shoulder on peak channel m_c:
    //   m_c <= k : exact identity (preserves midtones & unlit colors 1:1)
    //   m_c >  k : Reinhard rational curve k + s_k * over / (over + s_k) -> [k, 1)
    //   s_k ~ 0 or Inf: saturates cleanly to 1.0.
    float mapped;                          // [0..1] compressed peak luminance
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

    // Scale RGB uniformly by (mapped / m_c) to preserve hue/saturation (Lottes 2016);
    // guard Inf channels (Inf * 0 == NaN) and near-zero black, then re-premultiply.
    vec3 c_out = isinf(m_c)
        ? mix(vec3(0.0), vec3(1.0), isinf(c_lin))
        : ((m_c > 1e-6) ? (c_lin * (mapped / m_c)) : vec3(0.0));

    // Step D — Shadow Desaturation / Purkinje Cool Shift: blend low-irradiance
    // shadows (l_light < 0.35 [linear HDR]) toward BT.709 luminance * purkinje_tint
    // while leaving brightly lit regions vivid.
    if (shadow_desat > 0.0) {
        float dark_w = (1.0 - smoothstep(0.02, 0.35, l_light)) * shadow_desat; // [0..1]
        float luma = dot(c_out, rec709_luma);                                   // [0..1]
        vec3 cool_gray = vec3(luma) * purkinje_tint;                             // [0..1]
        c_out = mix(c_out, cool_gray, dark_w);
    }

    fs_rgba = vec4(clamp(c_out, vec3(0.0), vec3(1.0)) * a, a);
}
