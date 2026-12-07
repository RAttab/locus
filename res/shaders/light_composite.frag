#version 450 core

// Pass 4 fragment shader: multiplies linear premultiplied scene albedo by
// (exposure * E_HDR) and applies max-channel identity-knee rational soft-shoulder
// tone mapping while preserving premultiplied alpha.
// See algos/lighting.html (5.2 HDR Compositing & Identity-Knee Soft Shoulder).

in vec2 v_local;
in vec2 v_uv;
in vec4 v_col0;
in vec4 v_col1;
flat in vec4 v_rect;
flat in vec4 v_aux0;
flat in vec4 v_aux1; // (cos_a, sin_a, exposure, shoulder_knee) from render_light_composite() in src/engine/light.c
flat in uvec4 v_meta;

layout(binding = 0) uniform sampler2D u_albedo;
layout(binding = 1) uniform sampler2D u_light;

out vec4 fs_rgba;

void main()
{
    vec4 albedo = texture(u_albedo, v_uv);
    float a = albedo.a;
    if (a <= 1e-5) {
        fs_rgba = vec4(0.0);
        return;
    }

    vec3 c_albedo = max(albedo.rgb, vec3(0.0)) / a;
    vec3 e_hdr = clamp(texture(u_light, v_uv).rgb, vec3(0.0), vec3(65504.0));
    float exposure = clamp(v_aux1.z, 0.0, 65504.0);
    float k = clamp(v_aux1.w, 1e-4, 1.0);
    float s_k = 1.0 - k;

    vec3 c_lin = c_albedo * (exposure * e_hdr);
    float m_c = max(c_lin.r, max(c_lin.g, c_lin.b));

    float mapped;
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

    vec3 c_out = isinf(m_c)
        ? mix(vec3(0.0), vec3(1.0), isinf(c_lin))
        : ((m_c > 1e-6) ? (c_lin * (mapped / m_c)) : vec3(0.0));
    fs_rgba = vec4(clamp(c_out, vec3(0.0), vec3(1.0)) * a, a);
}
