#version 450 core

// Vertex shader for Pass 3 HDR lightmap accumulation (GL_RGBA16F).
// Drives two geometry modes on an empty VAO:
//   - Fullscreen passes (ambient*AO seed, directional sun): 3-vertex giant
//     triangle covering [-1, +1] [NDC] with no VBO or diagonal overdraw.
//   - Local light pass (pass_local): instanced 6-vertex bounding quads clipped
//     to u_world_rect [world] so each point/spotlight shades only its support.
// Coordinate spaces: [world] relative to world_area origin (Y-down) -> [NDC] (Y-up).
// See algos/lighting.html (Sections 1.5, 6.2.1, 6.4).

// Matches struct gpu_light in src/engine/light.c (112 bytes, std430).
struct gpu_light
{
    vec4 pos_z_rs;        // (rel_x [world], rel_y [world], z [world], source_radius [world])
    vec4 rad_core_k;      // (radius [world], core_radius [world], falloff, halo_falloff)
    vec4 dir_spread_soft; // (cos_angle, sin_angle, spread [rad], cone_soft [rad])
    vec4 col_center;      // [linear HDR] (r, g, b, 0) center radiance * intensity
    vec4 col_edge;        // [linear HDR] (r, g, b, 0) rim/halo radiance * intensity
    vec4 cookie_uv;       // [uv] (u0, v0, u1, v1) sub-rect in u_cookie_tex
    uvec4 wall_slice;     // (wall_offset, wall_count, style_bands, floatBits(band_soft))
};

layout(std430, binding = 3) readonly buffer light_buf
{
    gpu_light lights[];
};

uniform int u_pass_mode;   // matches enum light_pass_mode in src/engine/light.c
uniform uint u_light_base; // base index in lights[] (0 for static batch, static_cnt for dyn)
uniform vec4 u_world_rect; // [world] (0, 0, world_w, world_h) visible world bounds

flat out uint v_light_idx; // index into lights[] for pass_local fragment evaluation

// Pass mode constant in u_pass_mode (matches light_pass_local in src/engine/light.c).
const int pass_local = 2;

// Oversized fullscreen triangle in [NDC] for ambient and sun passes.
const vec2 fs_tri[3] = vec2[3](
    vec2(-1.0, -1.0),
    vec2( 3.0, -1.0),
    vec2(-1.0,  3.0)
);

// Unit quad corners in [0..1] x [0..1] (2 triangles) for instanced local lights.
const vec2 quad_uv[6] = vec2[6](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(1.0, 1.0),
    vec2(0.0, 0.0),
    vec2(1.0, 1.0),
    vec2(0.0, 1.0)
);


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    // Fullscreen modes (ambient*AO seed and directional sun): emit the 3-vertex
    // clip-space triangle directly without touching lights[].
    if (u_pass_mode != pass_local) {
        v_light_idx = 0u;
        gl_Position = vec4(fs_tri[gl_VertexID], 0.0, 1.0); // [NDC]
        return;
    }

    // Offset by u_light_base so static and dynamic batches share one SSBO.
    uint idx = u_light_base + uint(gl_InstanceID);
    v_light_idx = idx;

    gpu_light l = lights[idx];
    vec2 center = l.pos_z_rs.xy;  // [world] light XY relative to world_area
    float r_out = l.rad_core_k.x; // [world] outer cutoff radius

    // Clamp light bounding box to visible u_world_rect so off-screen lights or
    // oversized radii never shade fragments outside the lightmap FBO.
    vec2 bmin = max(center - r_out, u_world_rect.xy);                   // [world]
    vec2 bmax = min(center + r_out, u_world_rect.xy + u_world_rect.zw); // [world]

    // Emit degenerate vertex outside [-1, +1] clip volume to cull empty quads.
    if (bmin.x >= bmax.x || bmin.y >= bmax.y) {
        gl_Position = vec4(-2.0, -2.0, 0.0, 1.0); // [NDC] culled
        return;
    }

    // Map clamped [world] Y-down quad corner to [0..1] -> bottom-up [NDC].
    vec2 world_p = mix(bmin, bmax, quad_uv[gl_VertexID]);   // [world] Y-down
    vec2 t = (world_p - u_world_rect.xy) / u_world_rect.zw; // [0..1] Y-down
    vec2 ndc = t * 2.0 - 1.0;                               // [NDC] Y-down
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);            // [NDC] Y-up
}
