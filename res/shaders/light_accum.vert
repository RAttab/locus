#version 450 core

// Vertex shader for Pass 3 HDR lightmap accumulation (GL_RGBA16F).
// Supports fullscreen passes (ambient*AO seed, directional sun) and instanced
// world-clipped bounding quads for local point/cone lights.
// All world coordinates are relative to world_area origin [world units, Y-down].

// matches struct gpu_light in src/engine/light_gl.c
struct gpu_light
{
    vec4 pos_z_rs;        // (rel_x, rel_y, z, source_radius)
    vec4 rad_core_k;      // (radius, core_radius, falloff, halo_falloff)
    vec4 dir_spread_soft; // (cos_angle, sin_angle, spread, cone_soft)
    vec4 col_center;      // (r, g, b, 0) linear radiance * intensity
    vec4 col_edge;        // (r, g, b, 0) linear radiance * intensity
    uvec4 wall_slice;     // (wall_offset, wall_count, 0, 0)
};

layout(std430, binding = 3) readonly buffer light_buf
{
    gpu_light lights[];
};

uniform int u_pass_mode;   // matches enum light_pass_mode in src/engine/light_gl.c
uniform uint u_light_base; // starting index in lights[] for instanced draw
uniform vec4 u_world_rect; // (0, 0, world_w, world_h) [world rel]

flat out uint v_light_idx;

const int pass_local = 2; // light_pass_local

const vec2 fs_tri[3] = vec2[3](
    vec2(-1.0, -1.0),
    vec2( 3.0, -1.0),
    vec2(-1.0,  3.0)
);

const vec2 quad_uv[6] = vec2[6](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(1.0, 1.0),
    vec2(0.0, 0.0),
    vec2(1.0, 1.0),
    vec2(0.0, 1.0)
);

void main()
{
    if (u_pass_mode != pass_local) {
        v_light_idx = 0u;
        gl_Position = vec4(fs_tri[gl_VertexID], 0.0, 1.0);
        return;
    }

    uint idx = u_light_base + uint(gl_InstanceID);
    v_light_idx = idx;

    gpu_light l = lights[idx];
    vec2 center = l.pos_z_rs.xy;
    float r_out = l.rad_core_k.x;

    vec2 bmin = max(center - r_out, u_world_rect.xy);
    vec2 bmax = min(center + r_out, u_world_rect.xy + u_world_rect.zw);

    if (bmin.x >= bmax.x || bmin.y >= bmax.y) {
        gl_Position = vec4(-2.0, -2.0, 0.0, 1.0);
        return;
    }

    vec2 world_p = mix(bmin, bmax, quad_uv[gl_VertexID]);
    vec2 t = (world_p - u_world_rect.xy) / u_world_rect.zw; // [0..1] Y-down
    vec2 ndc = t * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);           // [NDC] Y-up
}
