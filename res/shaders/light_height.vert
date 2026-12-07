#version 450 core

// Vertex shader for Pass 1 object height buffer (GL_RG16F).
// Coordinates are relative to world_area origin [world units, Y-down], mapped
// into the padded height FBO [NDC, Y-up] matching Locus's FBO convention.

layout(location = 0) in vec2 vs_pos; // [world rel] Y-down
layout(location = 1) in vec2 vs_uv;  // [uv]

uniform vec4 u_pad_rect; // (pad_x0_rel, pad_y0_rel, pad_w, pad_h)

out vec2 v_uv;

void main()
{
    vec2 t = (vs_pos - u_pad_rect.xy) / u_pad_rect.zw; // [0..1] Y-down
    vec2 ndc = t * 2.0 - 1.0;                           // [NDC] Y-down
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);        // [NDC] Y-up
    v_uv = vs_uv;
}
