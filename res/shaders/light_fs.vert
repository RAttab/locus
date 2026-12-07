#version 450 core

// Fullscreen triangle vertex shader (no VBO, glDrawArrays(GL_TRIANGLES, 0, 3)).

const vec2 fs_tri[3] = vec2[3](
    vec2(-1.0, -1.0),
    vec2( 3.0, -1.0),
    vec2(-1.0,  3.0)
);

void main()
{
    gl_Position = vec4(fs_tri[gl_VertexID], 0.0, 1.0);
}
