#version 450 core

// Fragment shader for Pass 1 object height buffer (GL_RG16F with GL_MAX blend).
// Stamps (height [world], opacity [0..1]) into RG channels so overlapping
// objects combine order-independently via GL_MAX (light_gl_flush_heights_exec() in
// src/engine/light_gl.c). In sprite-texture mode, discards texels below
// alpha_cut so transparent or anti-aliased fringes never stamp full-height spikes.
// See algos/lighting.html (Section 4.1).

in vec2 v_uv;                            // [uv] sprite texture coordinate in [0..1]
flat in vec2 v_h_op;                     // (height [world], opacity [0..1])
flat in int v_mode;                      // matches enum light_height_mode in src/engine/light.c

layout(binding = 0) uniform sampler2D u_tex; // [linear premul] sprite silhouette texture

uniform vec2 u_alpha_cfg;                // (alpha_cut [0..1], crisp_alpha (> 0.5))

out vec4 fs_rg;                          // GL_RG16F: (height [world], opacity [0..1], 0, 1)

// Height stamping modes in v_mode (must match enum light_height_mode in src/engine/light.c).
const int height_mode_tex = 0;           // light_height_tex (alpha-tested sprite quad)


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    float alpha = 1.0; // [0..1] solid silhouette coverage by default (poly mode)
    if (v_mode == height_mode_tex) {
        // Discard sub-threshold fringe texels so anti-aliased edges do not stamp
        // solid object elevation into the GL_MAX height buffer.
        alpha = texture(u_tex, v_uv).a;
        if (u_alpha_cfg.y > 0.5) {
            if (u_alpha_cfg.x >= 1.0) {
                if (alpha < 1.0) discard;
            }
            else {
                // Ramp blurred alpha across [alpha_cut, min(alpha_cut + 0.18, 1.0)] to solidify soft sprites.
                float hi = min(u_alpha_cfg.x + 0.18, 1.0);
                float cov = smoothstep(u_alpha_cfg.x, hi, alpha);
                if (cov <= 0.0) discard;
                alpha = cov;
            }
        }
        else if (alpha < u_alpha_cfg.x) {
            discard;
        }
    }

    // Scale object opacity by sprite alpha so semi-transparent fringes cast softer
    // shadows while preserving the object's elevation in channel R.
    fs_rg = vec4(v_h_op.x, alpha * v_h_op.y, 0.0, 1.0);
}
