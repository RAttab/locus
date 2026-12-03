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
    fs_rgba = texture(u_tex, v_uv) * v_col0;
}
