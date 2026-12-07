#version 450 core

// Pass 4 fragment shader: HDR scene compositing and soft-shoulder tone mapping.
// Driven by the shared quad.vert pipeline (render_light_composite() in
// src/engine/light.c). Un-premultiplies scene albedo, multiplies by
// (exposure * E_HDR), compresses highlights via a max-channel identity-knee
// rational soft-shoulder curve, and re-premultiplies by albedo alpha into
// [linear premul] RGBA (subsequently encoded to sRGB by GL_FRAMEBUFFER_SRGB).
// See algos/lighting.html (Section 5.2).
//
// References:
//   - Reinhard, Stark, Shirley & Ferwerda, "Photographic Tone Reproduction for
//     Digital Images" (ACM SIGGRAPH 2002) for rational highlight compression.
//   - Lottes, "Advanced Techniques and Optimization of HDR Color Pipelines"
//     (GDC 2016) for hue-preserving max-channel HDR tone mapping.

in vec2 v_local;        // [px, rel center] unused here
in vec2 v_uv;           // [uv] bottom-up FBO texture coordinate in [0..1]
in vec4 v_col0;         // [linear premul] unused here (white from render_light_composite)
in vec4 v_col1;         // [linear premul] unused here
flat in vec4 v_rect;    // [px] (cx, cy, half_w, half_h) unused here
flat in vec4 v_aux0;    // [uv] (u0, v0, u1, v1) unused here
flat in vec4 v_aux1;    // (cos_a, sin_a, exposure, shoulder_knee [1e-4..1])
                        // packed by render_light_composite() in src/engine/light.c
flat in uvec4 v_meta;   // (rgba0, rgba1, kind, flags) unused here

layout(binding = 0) uniform sampler2D u_albedo; // [linear premul] offscreen scene albedo FBO
layout(binding = 1) uniform sampler2D u_light;  // [linear HDR] GL_RGBA16F lightmap E_HDR

out vec4 fs_rgba;       // [linear premul] tone-mapped scene color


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
    vec3 c_albedo = max(albedo.rgb, vec3(0.0)) / a;                       // [0..1] straight linear
    vec3 e_hdr = clamp(texture(u_light, v_uv).rgb, vec3(0.0), vec3(65504.0)); // [linear HDR]
    float exposure = clamp(v_aux1.z, 0.0, 65504.0);
    float k = clamp(v_aux1.w, 1e-4, 1.0);  // [0..1] identity knee (k = 1 -> raw clamp)
    float s_k = 1.0 - k;                   // remaining [k, 1] shoulder headroom

    // Compute linear HDR output before tone mapping and extract peak channel m_c.
    vec3 c_lin = c_albedo * (exposure * e_hdr); // [linear HDR]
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
    fs_rgba = vec4(clamp(c_out, vec3(0.0), vec3(1.0)) * a, a);
}
