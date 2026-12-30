#version 450 core

// Vertex shader for Pass 1 object height buffer (GL_RG16F).
// Transforms world-space sprite quads and object polygons into the
// overscan-padded height FBO (light_gl_flush_heights_exec() in src/engine/light_gl.c).
// Input coordinates are [world] relative to world_area origin (Y-down), mapped
// to bottom-up [NDC] matching OpenGL FBO texture orientation.
// See algos/lighting.html (Section 4.1).

layout(location = 0) in vec2 vs_pos;  // [world] relative to world_area origin, Y-down
layout(location = 1) in vec2 vs_uv;   // [uv] sprite texture coordinate in [0..1]
layout(location = 2) in vec2 vs_h_op; // (height [world], opacity [0..1])
layout(location = 3) in int  vs_mode; // matches enum light_height_mode in src/engine/light.c

uniform vec4 u_pad_rect;              // [world] (pad_x0, pad_y0, pad_w, pad_h) padded rect

out vec2 v_uv;                        // [uv] interpolated sprite texture coordinate
flat out vec2 v_h_op;                 // (height [world], opacity [0..1])
flat out int v_mode;                  // matches enum light_height_mode in src/engine/light.c


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    // Normalize [world] Y-down position across the overscan-padded bounds [0..1].
    vec2 t = (vs_pos - u_pad_rect.xy) / u_pad_rect.zw; // [0..1] Y-down

    // Map [0..1] Y-down to bottom-up [NDC] in [-1, +1] (Y flipped for FBO).
    vec2 ndc = t * 2.0 - 1.0;                           // [NDC] Y-down
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);        // [NDC] Y-up
    v_uv = vs_uv;
    v_h_op = vs_h_op;
    v_mode = vs_mode;
}
