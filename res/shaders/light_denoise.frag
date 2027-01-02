#version 450 core

// Fragment shader for optional separable 2-pass joint bilateral lightmap
// denoise filter (horizontal then vertical over GL_RGBA16F HDR lightmap),
// paired with light_fs.vert (light_gl_run_denoise_exec() in src/engine/light_gl_passes.c).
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
layout(binding = 1) uniform sampler2D u_height_tex; // GL_RG16F height mip pyramid (height [world], opacity)
layout(binding = 2) uniform sampler2D u_roof_tex;   // GL_R8 optional roof mask [0..1]
layout(binding = 3) uniform sampler2D u_roof_mip;   // GL_RG8 optional (min_roof, max_roof) mip pyramid

uniform vec2 u_light_vp;   // [px] lightmap FBO dimensions
uniform vec2 u_dir;        // [px] filter step axis: (1, 0) horizontal, (0, 1) vertical
uniform vec4 u_world_rect; // [world] (0, 0, world_w, world_h) visible world rect
uniform vec4 u_roof_rect;  // [world] (roof_x0, roof_y0, roof_w, roof_h) roof mask rect
uniform uint u_flags;      // bitmask matching light_accum_flag_* in src/engine/light.c
uniform int  u_radius;     // [px] half-width of separable (2*u_radius + 1)-tap kernel
uniform vec4 u_spatial_w;  // precomputed spatial Gaussian weights for offsets 1..4
uniform ivec2 u_pad_off;   // [px] integer offset from lightmap px to height mip-0 texel
uniform ivec2 u_height_vp; // [px] mip-0 height buffer dimensions
uniform ivec2 u_roof_vp;   // [px] mip-0 roof mask dimensions
uniform ivec2 u_mip_cfg;   // (height_max_mip, roof_max_mip)

out vec4 fs_hdr;           // [linear HDR] GL_RGBA16F denoised radiance

// Bitflags in u_flags (must match light_accum_flag_* in src/engine/light.c).
const uint flag_roof_mask = 1u; // light_accum_flag_roof
const uint flag_no_objs   = 2u; // light_accum_flag_no_objs

// ITU-R BT.709 linear RGB -> relative luminance weights.
const vec3 rec709_luma = vec3(0.2126, 0.7152, 0.0722);
const float sigma_r    = 0.28;  // relative-luminance range sigma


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

// Maps integer lightmap pixel `px` [px] (bottom-up FBO) to [world] (Y-down)
// via dyadic `px_world` so single-tile and multi-tile bakes match bit-for-bit.
vec2 world_pos(ivec2 px)
{
    precise vec2 px_world = u_world_rect.zw / u_light_vp;
    precise vec2 px_td = vec2(float(px.x) + 0.5, u_light_vp.y - (float(px.y) + 0.5));
    precise vec2 p = u_world_rect.xy + px_td * px_world;
    return p;
}

// Samples [0..1] indoor roof coverage at [world] position `p`.
// Returns 0 when roof mask is inactive or `p` lies outside u_roof_rect.
float sample_roof(vec2 p)
{
    vec2 t = (p - u_roof_rect.xy) / u_roof_rect.zw;   // [0..1] Y-down
    if (!(all(greaterThanEqual(t, vec2(0.0))) && all(lessThanEqual(t, vec2(1.0))))) return 0.0;
    return textureLod(u_roof_tex, vec2(t.x, 1.0 - t.y), 0.0).r;
}

// Returns true when all height texels across `[px0 - step_dir * u_radius,
// px0 + step_dir * u_radius]` are guaranteed 0.0 via the mip-3 8x8 max-height pyramid.
bool height_span_zero(ivec2 px0, ivec2 step_dir)
{
    int h_mip = min(3, u_mip_cfg.x);
    ivec2 hm_sz = max(u_height_vp >> h_mip, ivec2(1));
    ivec2 hp_lo = clamp(px0 + u_pad_off - step_dir * u_radius, ivec2(0), u_height_vp - 1);
    ivec2 hp_hi = clamp(px0 + u_pad_off + step_dir * u_radius, ivec2(0), u_height_vp - 1);
    ivec2 c0 = min(hp_lo >> h_mip, hm_sz - 1);
    ivec2 c1 = min(hp_hi >> h_mip, hm_sz - 1);
    float h0 = texelFetch(u_height_tex, c0, h_mip).r;
    float h1 = texelFetch(u_height_tex, c1, h_mip).r;
    return max(h0, h1) <= 0.0;
}

// Returns true when roof coverage across the filter span is guaranteed constant,
// allowing neighbor roof fetches to be skipped losslessly.
bool roof_span_uniform(vec2 p_lo, vec2 p_hi)
{
    vec2 wmin = min(p_lo, p_hi);
    vec2 wmax = max(p_lo, p_hi);
    vec2 r_max = u_roof_rect.xy + u_roof_rect.zw;
    if (wmax.x < u_roof_rect.x || wmin.x > r_max.x ||
        wmax.y < u_roof_rect.y || wmin.y > r_max.y)
    {
        return true;
    }

    bool strictly_in = all(greaterThanEqual(wmin, u_roof_rect.xy))
        && all(lessThanEqual(wmax, r_max));
    if (!strictly_in) return false;

    vec2 t0 = (wmin - u_roof_rect.xy) / u_roof_rect.zw;
    vec2 t1 = (wmax - u_roof_rect.xy) / u_roof_rect.zw;
    vec2 uv_min = vec2(t0.x, 1.0 - t1.y);
    vec2 uv_max = vec2(t1.x, 1.0 - t0.y);

    ivec2 sz = max(u_roof_vp, ivec2(1));
    ivec2 p0_min = clamp(ivec2(floor(uv_min * vec2(sz))) - 1, ivec2(0), sz - 1);
    ivec2 p0_max = clamp(ivec2(ceil(uv_max * vec2(sz))) + 1, ivec2(0), sz - 1);
    ivec2 span = p0_max - p0_min + 1;
    int m = (span.x <= 1 && span.y <= 1)
        ? 0 : clamp(findMSB(max(span.x, span.y) - 1) + 1, 0, u_mip_cfg.y);
    ivec2 mip_sz = max(sz >> m, ivec2(1));
    ivec2 c0 = min(p0_min >> m, mip_sz - 1);
    ivec2 c1 = min(p0_max >> m, mip_sz - 1);

    vec2 s00 = texelFetch(u_roof_mip, ivec2(c0.x, c0.y), m).rg;
    vec2 s10 = texelFetch(u_roof_mip, ivec2(c1.x, c0.y), m).rg;
    vec2 s01 = texelFetch(u_roof_mip, ivec2(c0.x, c1.y), m).rg;
    vec2 s11 = texelFetch(u_roof_mip, ivec2(c1.x, c1.y), m).rg;
    float lo = min(min(s00.r, s10.r), min(s01.r, s11.r));
    float hi = max(max(s00.g, s10.g), max(s01.g, s11.g));
    return (hi - lo) <= 1e-4;
}

// Evaluates one neighbor tap `px_i` [px] with spatial weight `ws` into `sum`
// [linear HDR] and `w_sum`. Rejects out-of-bounds taps, height jumps (> 0.15
// [world]), and roof-mask boundaries (> 0.25), and applies relative-luminance
// bilateral weighting against center luma `lum0` [linear HDR].
void accum_denoise_tap(
        ivec2 px_i, ivec2 vp, float ws, bool is_h_pass,
        bool check_height, float h0, bool check_roof, float r0, float lum0,
        inout vec3 sum, inout float w_sum)
{
    if (any(lessThan(px_i, ivec2(0))) || any(greaterThanEqual(px_i, vp))) return;

    if (check_height) {
        float h_i = texelFetch(u_height_tex, px_i + u_pad_off, 0).r;
        if (abs(h_i - h0) > 0.15) return;
    }
    if (check_roof) {
        vec2 p_i = world_pos(px_i);
        if (abs(sample_roof(p_i) - r0) > 0.25) return;
    }

    vec3 rgb_i = texelFetch(u_src_tex, px_i, 0).rgb;    // [linear HDR]
    if (is_h_pass) rgb_i = sanitize_hdr(rgb_i);
    float lum_i = dot(rgb_i, rec709_luma);

    // Relative luminance jump stops sharp closed-wall shadow edges while
    // smoothly blending 5-ray IGN dither and wide penumbra grain.
    float dl = abs(lum_i - lum0) / max(lum0 + lum_i, 0.15);
    float wr = (dl <= 1e-5)
        ? 1.0 : ((dl >= 1.0) ? 0.0 : exp(-0.5 * (dl / sigma_r) * (dl / sigma_r)));
    float w = ws * wr;

    sum += rgb_i * w;
    w_sum += w;
}

// Evaluates one 1D separable joint bilateral pass along `u_dir` over [-u_radius, +u_radius],
// stopping across height discontinuities, roof seams, and sharp luminance edges.
vec3 eval_bilateral_pass(ivec2 px0, ivec2 vp, vec3 rgb0, bool is_h_pass)
{
    ivec2 step_dir = ivec2(u_dir);
    bool check_height = ((u_flags & flag_no_objs) == 0u) && !height_span_zero(px0, step_dir);
    float h0 = check_height ? texelFetch(u_height_tex, px0 + u_pad_off, 0).r : 0.0;

    bool check_roof = (u_flags & flag_roof_mask) != 0u;
    float r0 = 0.0;
    if (check_roof) {
        ivec2 px_lo = max(px0 - step_dir * u_radius, ivec2(0));
        ivec2 px_hi = min(px0 + step_dir * u_radius, vp - 1);
        if (roof_span_uniform(world_pos(px_lo), world_pos(px_hi))) {
            check_roof = false;
        }
        else {
            r0 = sample_roof(world_pos(px0));
        }
    }

    float lum0 = dot(rgb0, rec709_luma);
    vec3 sum = rgb0;
    float w_sum = 1.0;

    int r_max = min(u_radius, 4);
    for (int i = 1; i <= r_max; ++i) {
        float ws = u_spatial_w[i - 1];
        accum_denoise_tap(
                px0 - step_dir * i, vp, ws, is_h_pass,
                check_height, h0, check_roof, r0, lum0, sum, w_sum);
        accum_denoise_tap(
                px0 + step_dir * i, vp, ws, is_h_pass,
                check_height, h0, check_roof, r0, lum0, sum, w_sum);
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
    bool is_h_pass = (u_dir.x > 0.5);
    vec4 c0 = texelFetch(u_src_tex, px0, 0);            // [linear HDR]
    if (is_h_pass) c0.rgb = sanitize_hdr(c0.rgb);
    if (u_radius <= 0) {
        fs_hdr = c0;
        return;
    }
    fs_hdr = vec4(eval_bilateral_pass(px0, vp, c0.rgb, is_h_pass), c0.a);
}
