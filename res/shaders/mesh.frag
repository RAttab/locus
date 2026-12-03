#version 450 core

in vec2 v_uv;
in float v_edge;
in vec4 v_col;

layout(binding = 0) uniform sampler2D u_tex;
uniform uint u_flags;

out vec4 fs_rgba;

void main()
{
    vec4 col = v_col;
    if ((u_flags & 1u) != 0u) col *= texture(u_tex, v_uv);
    if ((u_flags & 2u) != 0u) {
        float w = max(fwidth(v_edge), 1e-4);
        col *= clamp((1.0 - abs(v_edge)) / w, 0.0, 1.0);
    }
    fs_rgba = col;
}
