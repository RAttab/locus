#version 450 core

layout(location = 0) in vec2 vs_pos;
layout(location = 1) in vec2 vs_uv;
layout(location = 2) in float vs_edge;
layout(location = 3) in uint vs_rgba;

uniform vec2 u_viewport;

out vec2 v_uv;
out float v_edge;
out vec4 v_col;

vec3 srgb_to_linear(vec3 c)
{
    bvec3 lo = lessThanEqual(c, vec3(0.04045));
    return mix(pow((c + 0.055) / 1.055, vec3(2.4)), c / 12.92, lo);
}

vec4 unpack_srgb_premul(uint rgba_u)
{
    vec4 c = unpackUnorm4x8(rgba_u);
    return vec4(srgb_to_linear(c.rgb) * c.a, c.a);
}

void main()
{
    vec2 ndc = (vs_pos / u_viewport) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    v_uv = vs_uv;
    v_edge = vs_edge;
    v_col = unpack_srgb_premul(vs_rgba);
}
