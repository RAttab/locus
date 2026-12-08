#version 450 core

// Analytic SDF fragment shader for vector primitives (rects, rounded rects,
// variable-width lines with caps, circles, ellipses, rings, and spotlight cones).
// All geometry coordinates are [px, rel center], all SDF distances are
// [px, signed] (< 0 inside, > 0 outside), and output is [linear premul] RGBA.
//
// References:
//   - Inigo Quilez, "2D Distance Functions" (analytic box, rounded box,
//     capsule/segment, and symmetric cone/wedge SDF primitives).
//   - David Eberly, "Distance from a Point to an Ellipse, an Ellipsoid, or a
//     Hyperellipsoid" (Geometric Tools) for safeguarded tau-root sd_ellipse.
//   - Porter & Duff, "Compositing Digital Images" (ACM SIGGRAPH 1984) for
//     premultiplied source-over stroke compositing.
//   - IEC 61966-2-1:1999 (sRGB transfer function decode in unpack_srgb_premul).

in vec2 v_local;        // [px, rel center] unrotated offset from shape center
in vec2 v_uv;           // [uv] unused here
in vec4 v_col0;         // [linear premul] meta.x color
in vec4 v_col1;         // [linear premul] meta.y color
flat in vec4 v_rect;    // [px] (cx, cy, half_w, half_h)
flat in vec4 v_aux0;    // kind-specific (see per-shape functions below)
flat in vec4 v_aux1;    // (cos_a, sin_a, 0, 0)
flat in uvec4 v_meta;   // (rgba0, rgba1, kind, flags_or_rgba2)

out vec4 fs_rgba;       // [linear premul]

// Shape kinds in v_meta.z (must match enum render_quad_kind in render_prim.c).
const uint quad_kind_rect    = 1u;
const uint quad_kind_line    = 2u;
const uint quad_kind_circle  = 3u;
const uint quad_kind_ellipse = 4u;

// Line cap styles in v_meta.w (must match enum render_cap in render.h).
const uint cap_round  = 0u;
const uint cap_butt   = 1u;
const uint cap_square = 2u;


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// IEC 61966-2-1 sRGB [0..1] -> linear [0..1] decode (matches utils/color.c LUT).
vec3 srgb_to_linear(vec3 c)
{
    bvec3 lo = lessThanEqual(c, vec3(0.04045));
    vec3 linear_lo = c / 12.92;
    vec3 linear_hi = pow((c + 0.055) / 1.055, vec3(2.4));
    return mix(linear_hi, linear_lo, lo);
}

// Unpacks little-endian sRGB RGBA8 (rgba_pack) into [linear premul] vec4.
vec4 unpack_srgb_premul(uint rgba_u)
{
    vec4 c = unpackUnorm4x8(rgba_u); // [0..1] straight sRGB
    return vec4(srgb_to_linear(c.rgb) * c.a, c.a);
}

// Converts `d` [px, signed] into [0..1] alpha across a 1 [px] AA ramp [-0.5, +0.5].
float coverage_aa(float d)
{
    return clamp(0.5 - d, 0.0, 1.0);
}

// Signed distance [px, signed] to an axis-aligned box with half-size `b` [px].
float sd_box(vec2 p, vec2 b)
{
    // Fold all 4 quadrants into (+, +) and measure signed overhang past edges [px].
    vec2 q = abs(p) - b;

    // Inside (both q.x, q.y < 0): negative distance [px, signed] to closest wall.
    float inside_dist = min(max(q.x, q.y), 0.0);

    // Outside (at least one > 0): Euclidean distance [px] to nearest edge/corner.
    float outside_dist = length(max(q, 0.0));

    return inside_dist + outside_dist;
}

// Signed distance [px, signed] to a rounded box (`b` [px], corner radius `r` [px]).
// Shrinks the sharp box by `r` on every side, then puffs the boundary back out
// by `r` in all directions so flat edges stay at `b` while corners become arcs.
float sd_round_box(vec2 p, vec2 b, float r)
{
    return sd_box(p, b - r) - r;
}

// Composites an inset border occupying d in [-stroke_px, 0] [px, signed] over
// `fill` [linear premul] using premultiplied source-over.
vec4 apply_inset_stroke(vec4 fill, vec4 stroke, float d, float stroke_px)
{
    if (stroke_px <= 0.0 || stroke.a <= 0.0) return fill;

    // [0..1] blend across inner border edge (d == -stroke_px):
    //   d <= -stroke_px - 0.5 -> 0.0 (fill), d >= -stroke_px + 0.5 -> 1.0 (stroke).
    float border_t = clamp(0.5 + d + stroke_px, 0.0, 1.0);
    vec4 stroke_over_fill = stroke + fill * (1.0 - stroke.a);
    return mix(fill, stroke_over_fill, border_t);
}


// -----------------------------------------------------------------------------
// rect
//   v_rect.zw = (half_w [px], half_h [px])
//   v_aux0    = (radius [px], stroke_px [px], 0, 0)
//   v_col0    = fill [linear premul], v_col1 = stroke [linear premul]
// -----------------------------------------------------------------------------

vec4 eval_rect()
{
    vec2 half_size = v_rect.zw;                             // [px]
    float r = min(v_aux0.x, min(half_size.x, half_size.y)); // [px]
    float stroke_px = v_aux0.y;                             // [px]

    float d = sd_round_box(v_local, half_size, r);          // [px, signed]
    vec4 col = apply_inset_stroke(v_col0, v_col1, d, stroke_px);
    return col * coverage_aa(d);
}


// -----------------------------------------------------------------------------
// line / capsule (rotated into horizontal local space by quad.vert)
//   v_aux0   = (half_len [px], half_w [px], 0, 0)
//   v_col0   = a_fg [linear premul], v_col1 = b_fg [linear premul]
//   v_meta.w = cap_round | cap_butt | cap_square
// -----------------------------------------------------------------------------

vec4 eval_line()
{
    float half_len = v_aux0.x;                              // [px]
    float half_w = v_aux0.y;                                // [px]
    uint cap = v_meta.w;

    // Gradient position [0..1] along horizontal segment [-half_len, +half_len].
    float t = half_len > 0.0
        ? clamp((v_local.x + half_len) / (2.0 * half_len), 0.0, 1.0)
        : 0.0;
    vec4 col = mix(v_col0, v_col1, t);

    float d;                                                // [px, signed]
    if (cap == cap_round) {
        // Capsule: closest point on centerline [-half_len, +half_len] has
        // horizontal overhang `dx_past_end` [px]; puff outward by `half_w`.
        float dx_past_end = max(abs(v_local.x) - half_len, 0.0); // [px]
        vec2 to_segment = vec2(dx_past_end, v_local.y);          // [px]
        d = length(to_segment) - half_w;
    }
    else if (cap == cap_butt) {
        // Flat cap flush with segment endpoints A and B.
        d = sd_box(v_local, vec2(half_len, half_w));
    }
    else {
        // cap_square: extends `half_w` [px] past both endpoints.
        d = sd_box(v_local, vec2(half_len + half_w, half_w));
    }
    return col * coverage_aa(d);
}


// -----------------------------------------------------------------------------
// circle / ring / spotlight cone with optional dual-zone light halo & stroke
//   v_rect.z = outer_r [px]
//   v_aux0   = (inner_r [px], stroke_px [px], spread [rad], falloff)
//   v_aux1   = (cos_a, sin_a, core_r [px], halo_falloff)
//   v_col0   = center [linear premul], v_col1 = edge / halo [linear premul]
//   v_meta.w = packed stroke RGBA8
// -----------------------------------------------------------------------------

vec4 eval_circle()
{
    float outer_r = v_rect.z;                               // [px]
    float inner_r = v_aux0.x;                               // [px]
    float stroke_px = v_aux0.y;                             // [px]
    float spread = v_aux0.z;                                // [rad]
    float falloff = v_aux0.w;                               // core/single exponent
    float core_r = v_aux1.z;                                // [px] halo start radius
    float halo_falloff = v_aux1.w;                          // outer halo exponent

    float r = length(v_local);                              // [px] dist from center
    float d = r - outer_r;                                  // [px, signed]
    // Hollow ring: intersect outer disc with outside of inner disc.
    if (inner_r > 0.0) d = max(d, inner_r - r);

    if (spread > 0.0) {
        // Clip to a symmetric spotlight cone pointing along +X (half-angle `spread`).
        // Fold bottom half onto top half (Y-symmetric, not X-symmetric) so we only
        // test against the single upper boundary ray `c`.
        vec2 pc = vec2(v_local.x, abs(v_local.y));          // [px, rel center]
        vec2 c = vec2(cos(spread), sin(spread));            // unit direction vector

        // Closest point on the finite cone edge segment [0, outer_r] * c.
        float proj = clamp(dot(pc, c), 0.0, outer_r);       // [px] along ray c
        vec2 closest = c * proj;                            // [px, rel center]
        float dist_to_edge = length(pc - closest);          // [px] unsigned

        // 2D cross product (c x pc): -1 inside cone (below ray c), +1 outside.
        float side = sign(c.x * pc.y - c.y * pc.x);
        float d_wedge = dist_to_edge * side;                // [px, signed]

        // SDF intersection: inside both the circle/ring AND the cone wedge.
        d = max(d, d_wedge);
    }

    float r_norm = clamp(r / max(outer_r, 1e-4), 0.0, 1.0); // [0..1] center->rim
    vec4 col;
    if (core_r > 0.0 && halo_falloff > 0.0) {
        // Two-zone light with continuous transition at `core_r`:
        //   r <= core_r: blend center -> edge using `falloff` (default 1.0)
        //   r >  core_r: fade edge -> 0 across [core_r, outer_r] using `halo_falloff`
        if (r <= core_r) {
            float t_core = clamp(1.0 - r / max(core_r, 1e-4), 0.0, 1.0); // [0..1]
            float core_k = pow(t_core, falloff > 0.0 ? falloff : 1.0);   // [0..1]
            col = mix(v_col1, v_col0, core_k);
        }
        else {
            float halo_span = max(outer_r - core_r, 1e-4);               // [px]
            float t_halo = clamp(1.0 - (r - core_r) / halo_span, 0.0, 1.0); // [0..1]
            col = v_col1 * pow(t_halo, halo_falloff);
        }
    }
    else if (falloff > 0.0) {
        // Single-zone radial attenuation [0..1]: 1 at center -> 0 at rim.
        float intensity = pow(1.0 - r_norm, falloff);
        col = v_col0 * intensity;
    }
    else {
        col = mix(v_col0, v_col1, r_norm);
    }

    if (stroke_px > 0.0) {
        vec4 stroke_col = unpack_srgb_premul(v_meta.w);
        col = apply_inset_stroke(col, stroke_col, d, stroke_px);
    }
    return col * coverage_aa(d);
}


// -----------------------------------------------------------------------------
// ellipse / hollow elliptical ring with radial gradient & inset stroke
//   v_rect.zw = (rx [px], ry [px])
//   v_aux0    = (inner_rx [px], inner_ry [px], stroke_px [px], 0)
//   v_col0    = fill [linear premul], v_col1 = edge [linear premul]
//   v_meta.w  = packed stroke RGBA8
// See algos/ellipses.html (2. Eberly's Safeguarded tau-Root Finder for Exact sd_ellipse()).
// -----------------------------------------------------------------------------

// Exact signed Euclidean distance [px, signed] to an axis-aligned ellipse
// centered at (0, 0) with semi-axes `r = (rx, ry)` [px].
float sd_ellipse(vec2 p, vec2 r)
{
    p = abs(p);                             // [px, rel center] fold into Quadrant I

    // Uniform (flat) axis swap so mixed hollow rings with inner_ry > inner_rx
    // keep zero warp divergence while orienting major axis along +X.
    if (r.y > r.x) {
        p = p.yx;
        r = r.yx;
    }

    float e0 = r.x;                         // [px] major semi-axis (> 0)
    if (e0 <= 1e-4) return length(p) - e0;
    if (abs(r.x - r.y) <= 1e-4 * e0) {
        return length(p) - e0;
    }

    vec2 pn = p / e0;                       // normalized coords (major axis == 1)
    float e1 = r.y / e0;                    // normalized minor axis in (0, 1]
    if (e1 <= 1e-5) {
        return length(vec2(max(pn.x - 1.0, 0.0), pn.y)) * e0;
    }

    // Minor axis (pn.x == 0): closest rim point is always (0, e1) since e1 <= 1.
    if (pn.x <= 0.0) {
        return (pn.y - e1) * e0;
    }

    float e1_sq = e1 * e1;
    float d2 = 1.0 - e1_sq;                 // normalized evolute cusp x-coord in (0, 1)
    float nx = pn.x;
    float ny = e1 * pn.y;

    // Major axis (pn.y == 0): resolve evolute cusp analytically to avoid 0/0.
    if (ny <= 0.0) {
        if (pn.x < d2) {
            float qx = pn.x / d2;
            float qy = e1 * sqrt(max(1.0 - qx * qx, 0.0));
            return -length(pn - vec2(qx, qy)) * e0;
        }
        return (pn.x - 1.0) * e0;
    }

    // Implicit ellipse value (< 1 inside, >= 1 outside) and guaranteed root bracket [lo, hi].
    float u = pn.x * pn.x + (pn.y / e1) * (pn.y / e1);
    float lo = max(ny, length(vec2(nx, ny)) - d2);
    float hi = (u < 1.0) ? e1_sq : length(vec2(nx, ny));
    if (u >= 1.0) {
        lo = max(lo, e1_sq);
    }
    lo = min(lo, hi);

    // Start at the convex-side lower bound so safeguarded Newton marches monotonically
    // toward tau* and never overshoots into slow bisection across 1:1 .. 1000:1 aspects.
    float tau = lo;
    for (int i = 0; i < 6; ++i) {
        float t1 = tau + d2;
        float rx_t = nx / t1;
        float ry_t = ny / tau;
        float g = rx_t * rx_t + ry_t * ry_t - 1.0;

        if (g > 0.0) lo = max(lo, tau);
        else         hi = min(hi, tau);

        float gp = -2.0 * (rx_t * rx_t / t1 + ry_t * ry_t / tau);
        float tau_new = (gp != 0.0) ? (tau - g / gp) : 0.5 * (lo + hi);
        tau = (tau_new > lo && tau_new < hi) ? tau_new : 0.5 * (lo + hi);
    }

    vec2 q = vec2(pn.x / (tau + d2), (e1_sq * pn.y) / tau); // closest point on normalized rim
    float dist = length(pn - q) * e0;       // [px] unsigned Euclidean distance
    return (u < 1.0) ? -dist : dist;        // [px, signed]
}

vec4 eval_ellipse()
{
    vec2 outer_r = v_rect.zw;               // [px] (rx, ry)
    vec2 inner_r = v_aux0.xy;               // [px] (inner_rx, inner_ry)
    float stroke_px = v_aux0.z;             // [px]

    float d = sd_ellipse(v_local, outer_r); // [px, signed]
    if (inner_r.x > 0.0 && inner_r.y > 0.0) {
        d = max(d, -sd_ellipse(v_local, inner_r));
    }

    float r_norm = clamp(length(v_local / max(outer_r, vec2(1e-4))), 0.0, 1.0); // [0..1]
    vec4 col = mix(v_col0, v_col1, r_norm); // [linear premul]

    if (stroke_px > 0.0) {
        vec4 stroke_col = unpack_srgb_premul(v_meta.w);
        col = apply_inset_stroke(col, stroke_col, d, stroke_px);
    }
    return col * coverage_aa(d);
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    uint kind = v_meta.z;
    if (kind == quad_kind_rect)         fs_rgba = eval_rect();
    else if (kind == quad_kind_line)    fs_rgba = eval_line();
    else if (kind == quad_kind_circle)  fs_rgba = eval_circle();
    else if (kind == quad_kind_ellipse) fs_rgba = eval_ellipse();
    else                                fs_rgba = vec4(0.0);
}
