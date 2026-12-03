#version 450 core

in vec2 v_local;
in vec2 v_uv;
in vec4 v_col0;
in vec4 v_col1;
flat in vec4 v_rect;
flat in vec4 v_aux0;
flat in vec4 v_aux1;
flat in uvec4 v_meta;

layout(binding = 0) uniform sampler2D u_tex;

out vec4 fs_rgba;

void main()
{
    float sample_r = texture(u_tex, v_uv).r;

    if (v_aux1.z < 0.5) {
        fs_rgba = v_col0 * sample_r;
        return;
    }

    float w = clamp(fwidth(sample_r) * 0.5, 0.001, 0.49);
    float fg_a = smoothstep(0.5 - w, 0.5 + w, sample_r);
    vec4 fg_col = v_col0 * fg_a;

    if (v_aux1.w > 0.0 && v_col1.a > 0.0) {
        float halo_edge = max(0.5 - v_aux1.w, w);
        float halo_a = smoothstep(halo_edge - w, halo_edge + w, sample_r);
        vec4 halo_col = v_col1 * halo_a;
        fs_rgba = fg_col + halo_col * (1.0 - fg_col.a);
    }
    else {
        fs_rgba = fg_col;
    }
}
