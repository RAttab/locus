#version 430 core

in VS_OUT
{
    vec2 uv;
    vec4 fg;
    vec4 halo;
    vec2 sdf;
} fs_in;

uniform sampler2D fs_tex;
out vec4 fs_rgba;

void main()
{
    float sample_r = texture(fs_tex, fs_in.uv).r;

    if (fs_in.sdf.x < 0.5) {
        fs_rgba = vec4(fs_in.fg.rgb, fs_in.fg.a * sample_r);
        return;
    }

    float w = clamp(fwidth(sample_r) * 0.5, 0.001, 0.49);
    float fg_a = smoothstep(0.5 - w, 0.5 + w, sample_r);
    vec4 fg_col = vec4(fs_in.fg.rgb, fs_in.fg.a * fg_a);

    if (fs_in.sdf.y <= 0.0 || fs_in.halo.a <= 0.0) {
        fs_rgba = fg_col;
        return;
    }

    float halo_edge = max(0.5 - fs_in.sdf.y, w);
    float halo_a = smoothstep(halo_edge - w, halo_edge + w, sample_r);
    vec4 halo_col = vec4(fs_in.halo.rgb, fs_in.halo.a * halo_a);

    float out_a = fg_col.a + halo_col.a * (1.0 - fg_col.a);
    vec3 out_rgb = out_a > 0.0
        ? (fg_col.rgb * fg_col.a + halo_col.rgb * halo_col.a * (1.0 - fg_col.a)) / out_a
        : vec3(0.0);
    fs_rgba = vec4(out_rgb, out_a);
}
