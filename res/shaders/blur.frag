#version 450 core

// Two-pass separable Gaussian blur fragment shader paired with light_fs.vert.
// Reads [linear premul] RGBA from u_src (sRGB textures are hardware-decoded on
// fetch and re-encoded when GL_FRAMEBUFFER_SRGB is enabled on the target FBO).
//
// References:
//   - IEC 61966-2-1:1999 (sRGB linear-space premultiplied filtering avoids dark
//     halos when blurring bright regions against dark/transparent backgrounds).

layout(binding = 0) uniform sampler2D u_src; // [linear premul] source texture

uniform vec2 u_inv_dst;  // [1/px] 1.0 / dst viewport size
uniform vec2 u_dir_step; // [uv/px] single-pixel step along blur axis (X or Y)
uniform float u_radius;  // [px] blur kernel support radius (<= 0 -> center tap)

out vec4 fs_rgba;        // [linear premul]

// Maximum symmetric tap count per side; radii > 16 stretch step_px smoothly
// across GL_LINEAR-filtered texels so large radii stay bounded in cost.
const int blur_max_taps = 16;


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    vec2 uv = gl_FragCoord.xy * u_inv_dst; // [uv] centered in target texel
    vec4 center = texture(u_src, uv);      // [linear premul]

    if (u_radius <= 0.0) {
        fs_rgba = center;
        return;
    }

    int taps = int(clamp(ceil(u_radius), 1.0, float(blur_max_taps)));
    float step_px = u_radius / float(taps);         // [px/tap]
    float sigma = max(u_radius / 2.5, 0.35);        // [px] Gaussian std dev
    float inv_2sigma2 = 0.5 / (sigma * sigma);

    vec4 acc = center;
    float w_sum = 1.0;

    for (int i = 1; i <= taps; ++i) {
        float d = float(i) * step_px;               // [px] offset from center
        float w = exp(-(d * d) * inv_2sigma2);
        vec2 off = u_dir_step * d;                  // [uv] symmetric axis offset

        acc += (texture(u_src, uv + off) + texture(u_src, uv - off)) * w;
        w_sum += 2.0 * w;
    }

    fs_rgba = acc / w_sum;
}
