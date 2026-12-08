#version 450 core

// Fullscreen triangle vertex shader for lighting passes (Pass 1b mip build,
// Pass 2 contact AO, and Pass 3 fullscreen ambient/sun passes).
// Emits a single oversized triangle in [NDC] ([-1, +1] visible viewport) with no
// VBO via glDrawArrays(GL_TRIANGLES, 0, 3), avoiding quad-diagonal overdraw.
// See algos/lighting.html (Sections 1.5, 6.4).

// Oversized clip-space triangle vertices [NDC] covering [-1..+1] x [-1..+1].
const vec2 fs_tri[3] = vec2[3](
    vec2(-1.0, -1.0),
    vec2( 3.0, -1.0),
    vec2(-1.0,  3.0)
);


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    gl_Position = vec4(fs_tri[gl_VertexID], 0.0, 1.0); // [NDC]
}
