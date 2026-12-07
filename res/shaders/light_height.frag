#version 450 core

// Fragment shader for Pass 1 object height buffer (GL_RG16F with GL_MAX blend).
// Stores (height, shadow_opacity) in RG channels and discards fragments below
// alpha_cut so anti-aliased sprite fringes do not stamp full-height spikes.

in vec2 v_uv;

layout(binding = 0) uniform sampler2D u_tex;

uniform int u_mode;    // matches enum light_height_mode in src/engine/light_gl.c
uniform vec4 u_params; // (height [world], opacity [0..1], alpha_cut [0..1], 0)

out vec4 fs_rg;

const int height_mode_tex = 0; // light_height_tex

void main()
{
    float alpha = 1.0;
    if (u_mode == height_mode_tex) {
        alpha = texture(u_tex, v_uv).a;
        if (alpha < u_params.z) discard;
    }

    fs_rg = vec4(u_params.x, alpha * u_params.y, 0.0, 1.0);
}
