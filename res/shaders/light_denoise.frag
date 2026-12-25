#version 450 core

// Fragment shader for optional separable 2-pass joint bilateral lightmap
// denoise filter (horizontal then vertical over GL_RGBA16F HDR lightmap),
// paired with light_fs.vert (light_gl_run_denoise() in src/engine/light_gl.c).
// Smooths 5-ray IGN dither and wide soft-penumbra grain while stopping across
// sharp luminance jumps (opaque walls), height discontinuities (objects), and
// indoor/outdoor roof boundaries.
// Coordinate spaces: fragment [px] in [0, u_light_vp), world [world] (Y-down),
// auxiliary textures [uv] (bottom-up FBO). Radiance output: [linear HDR].
// See algos/lighting.html (Section 5.2).
//
// References:
//   - Tomasi & Manduchi, "Bilateral Filtering for Gray and Color Images"
//     (IEEE ICCV 1998) for joint spatial-range bilateral weighting.
//   - Petschnigg et al., "Digital Photography with Flash and No-Flash Image
//     Pairs" (ACM SIGGRAPH 2004) for cross-buffer edge-stopping weights.
//   - ITU-R BT.709-6 luminance weights (0.2126, 0.7152, 0.0722).

layout(binding = 0) uniform sampler2D u_src_tex;    // [linear HDR] GL_RGBA16F source lightmap
layout(binding = 1) uniform sampler2D u_height_tex; // GL_RG16F height mip 0 (height [world], opacity)
layout(binding = 2) uniform sampler2D u_roof_tex;   // GL_R8 optional roof mask [0..1]

uniform vec2 u_light_vp;   // [px] lightmap FBO dimensions
uniform vec2 u_dir;        // [px] filter step axis: (1, 0) horizontal, (0, 1) vertical
uniform vec4 u_world_rect; // [world] (0, 0, world_w, world_h) visible world rect
uniform vec4 u_pad_rect;   // [world] (pad_x0, pad_y0, pad_w, pad_h) padded height buffer rect
uniform vec4 u_roof_rect;  // [world] (roof_x0, roof_y0, roof_w, roof_h) roof mask rect
uniform uint u_flags;      // bitmask matching light_accum_flag_* in src/engine/light.c
uniform int  u_radius;     // [px] half-width of separable (2*u_radius + 1)-tap kernel

out vec4 fs_hdr;           // [linear HDR] GL_RGBA16F denoised radiance

// Bitflags in u_flags (must match light_accum_flag_* in src/engine/light.c).
const uint flag_roof_mask = 1u; // light_accum_flag_roof
const uint flag_no_objs   = 2u; // light_accum_flag_no_objs

// ITU-R BT.709 linear RGB -> relative luminance weights.
const vec3 rec709_luma = vec3(0.2126, 0.7152, 0.0722);


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// Clamps [linear HDR] RGB into finite non-negative half-float bounds [0, 65504],
// mapping NaN -> 0.0 and +Inf -> 65504.0 so HDR overflows never poison the filter.
vec3 sanitize_hdr(vec3 c)
{
    vec3 inf_val = mix(vec3(0.0), vec3(65504.0), greaterThan(c, vec3(0.0)));
    vec3 safe = mix(c, inf_val, isinf(c));
    safe = mix(safe, vec3(0.0), isnan(safe));
    return clamp(safe, vec3(0.0), vec3(65504.0));
}

// Maps integer lightmap pixel `px` [px] (bottom-up FBO) to [world] (Y-down).
vec2 world_pos(ivec2 px)
{
    vec2 fbo_uv = (vec2(px) + 0.5) / u_light_vp;        // [uv] bottom-up texel center
    vec2 t_world = vec2(fbo_uv.x, 1.0 - fbo_uv.y);      // [0..1] Y-down
    return u_world_rect.xy + t_world * u_world_rect.zw; // [world] Y-down
}

// Samples object elevation [world] at [world] position `p` from height mip 0.
// Returns 0 when object heights are disabled or `p` lies outside u_pad_rect.
float sample_height(vec2 p)
{
    if ((u_flags & flag_no_objs) != 0u) return 0.0;
    vec2 t_pad = (p - u_pad_rect.xy) / u_pad_rect.zw; // [0..1] Y-down
    vec2 huv = vec2(t_pad.x, 1.0 - t_pad.y);            // [uv] FBO bottom-up
    if (!(all(greaterThanEqual(huv, vec2(0.0))) && all(lessThanEqual(huv, vec2(1.0))))) return 0.0;
    return textureLod(u_height_tex, huv, 0.0).r;
}

// Samples [0..1] indoor roof coverage at [world] position `p`.
// Returns 0 when roof mask is inactive or `p` lies outside u_roof_rect.
float sample_roof(vec2 p)
{
    if ((u_flags & flag_roof_mask) == 0u) return 0.0;
    vec2 t = (p - u_roof_rect.xy) / u_roof_rect.zw;   // [0..1] Y-down
    if (!(all(greaterThanEqual(t, vec2(0.0))) && all(lessThanEqual(t, vec2(1.0))))) return 0.0;
    return textureLod(u_roof_tex, vec2(t.x, 1.0 - t.y), 0.0).r;
}


// Evaluates one 1D separable joint bilateral pass along `u_dir` over [-u_radius, +u_radius],
// stopping across height discontinuities, roof seams, and sharp luminance edges.
vec3 eval_bilateral_pass(ivec2 px0, ivec2 vp, vec3 rgb0)
{
    vec2 p0 = world_pos(px0);                           // [world]
    float h0 = sample_height(p0);                       // [world]
    float r0 = sample_roof(p0);                         // [0..1]
    float lum0 = dot(rgb0, rec709_luma);

    bool has_objs = (u_flags & flag_no_objs) == 0u;
    bool has_roof = (u_flags & flag_roof_mask) != 0u;
    float sigma_s = max(float(u_radius) * 0.55, 1.0);   // [px] spatial Gaussian std dev
    const float sigma_r = 0.28;                         // relative-luminance range sigma

    ivec2 step_dir = ivec2(u_dir);
    vec3 sum = vec3(0.0);
    float w_sum = 0.0;

    for (int i = -u_radius; i <= u_radius; ++i) {
        ivec2 px_i = px0 + step_dir * i;
        if (any(lessThan(px_i, ivec2(0))) || any(greaterThanEqual(px_i, vp))) continue;
        vec2 p_i = world_pos(px_i);                     // [world]

        // Stop across object height boundaries and indoor/outdoor roof seams.
        if (has_objs && abs(sample_height(p_i) - h0) > 0.15) continue;
        if (has_roof && abs(sample_roof(p_i) - r0) > 0.25) continue;

        vec3 rgb_i = sanitize_hdr(texelFetch(u_src_tex, px_i, 0).rgb); // [linear HDR]
        float lum_i = dot(rgb_i, rec709_luma);

        // Relative luminance jump stops sharp closed-wall shadow edges while
        // smoothly blending 5-ray IGN dither and wide penumbra grain.
        float dl = abs(lum_i - lum0) / max(lum0 + lum_i, 0.15);
        float ws = exp(-0.5 * float(i * i) / (sigma_s * sigma_s));
        float wr = exp(-0.5 * (dl / sigma_r) * (dl / sigma_r));
        float w = ws * wr;

        sum += rgb_i * w;
        w_sum += w;
    }

    return sum / max(w_sum, 1e-6);
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    ivec2 vp = max(ivec2(u_light_vp), ivec2(1));
    ivec2 px0 = clamp(ivec2(gl_FragCoord.xy), ivec2(0), vp - 1);
    vec4 c0 = texelFetch(u_src_tex, px0, 0);            // [linear HDR]
    c0.rgb = sanitize_hdr(c0.rgb);
    if (u_radius <= 0) {
        fs_hdr = c0;
        return;
    }
    fs_hdr = vec4(eval_bilateral_pass(px0, vp, c0.rgb), c0.a);
}
