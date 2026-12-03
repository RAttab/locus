#version 450 core

struct gpu_quad
{
    vec4 rect;
    vec4 aux0;
    vec4 aux1;
    uvec4 meta;
};

layout(std430, binding = 0) readonly buffer quad_buf
{
    gpu_quad quads[];
};

uniform vec2 u_viewport;

out vec2 v_local;
out vec2 v_uv;
out vec4 v_col0;
out vec4 v_col1;
flat out vec4 v_rect;
flat out vec4 v_aux0;
flat out vec4 v_aux1;
flat out uvec4 v_meta;

const vec2 corners[6] = vec2[6](
    vec2(-1.0, -1.0),
    vec2( 1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0,  1.0)
);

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
    uint id = uint(gl_VertexID) / 6u;
    uint corner = uint(gl_VertexID) % 6u;
    gpu_quad q = quads[id];

    vec2 s = corners[corner];
    float pad = (q.meta.z != 0u) ? 1.0 : 0.0;
    vec2 local = s * (q.rect.zw + pad);

    float cos_a = q.aux1.x;
    float sin_a = q.aux1.y;
    vec2 rotated = vec2(
        local.x * cos_a - local.y * sin_a,
        local.x * sin_a + local.y * cos_a
    );
    vec2 screen_pos = q.rect.xy + rotated;
    vec2 ndc = (screen_pos / u_viewport) * 2.0 - 1.0;

    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    v_local = local;
    v_uv = mix(q.aux0.xy, q.aux0.zw, s * 0.5 + 0.5);
    v_col0 = unpack_srgb_premul(q.meta.x);
    v_col1 = unpack_srgb_premul(q.meta.y);
    v_rect = q.rect;
    v_aux0 = q.aux0;
    v_aux1 = q.aux1;
    v_meta = q.meta;
}
