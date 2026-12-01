#version 430 core

layout (location = 0) in vec4 vs_pos;
layout (location = 1) in vec2 vs_uv;
layout (location = 2) in vec4 vs_fg;
layout (location = 3) in vec4 vs_halo;
layout (location = 4) in vec2 vs_sdf;

out VS_OUT
{
    vec2 uv;
    vec4 fg;
    vec4 halo;
    vec2 sdf;
} vs_out;

void main()
{
    gl_Position = vs_pos;
    vs_out.uv = vs_uv;
    vs_out.fg = vs_fg;
    vs_out.halo = vs_halo;
    vs_out.sdf = vs_sdf;
}
