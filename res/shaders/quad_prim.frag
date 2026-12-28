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
const uint quad_kind_checker = 5u;
const uint quad_kind_grid    = 6u;

// Line cap styles in v_meta.w (must match enum render_cap in render.h).
const uint cap_round  = 0u;
const uint cap_butt   = 1u;
const uint cap_square = 2u;

// Grid styles in v_meta.w (must match enum render_grid_style in render.h).
const uint grid_solid     = 0u;
const uint grid_dashed    = 1u;
const uint grid_dots      = 2u;
const uint grid_crosshair = 3u;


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

// Signed 1D periodic dash distance [px, signed] along coordinate `coord` [px]:
// negative inside [0, dash_len], positive inside the gap (dash_len, dash_len + dash_gap).
float sd_dash_1d(float coord, float dash_len, float dash_gap, float phase)
{
    float period = dash_len + dash_gap;
    float x = coord + phase + 0.5 * dash_gap;
    if (isinf(period) || isnan(period) || period <= 0.0 || isinf(x) || isnan(x))
        return -1e4;
    float u_c = mod(x, period) - 0.5 * period;
    return abs(u_c) - 0.5 * dash_len;
}

// Signed 1D periodic dash distance [px, signed] snapped to an integer count
// around a closed loop of length `perim` [px] so the seam closes cleanly.
float sd_dash_closed_1d(
        float coord, float perim, float dash_len, float dash_gap, float phase)
{
    float period = dash_len + dash_gap;
    float min_perim = 2.0 * period;
    if (isinf(perim) || isnan(perim) || isinf(min_perim) || isnan(min_perim)
        || period <= 0.0 || perim < min_perim)
    {
        return -1e4;
    }

    float n = max(1.0, floor(perim / period + 0.5));
    float p_arc = perim / n;
    float eff_len = p_arc * (dash_len / period);
    float eff_gap = p_arc - eff_len;
    float eff_phase = phase * (p_arc / period);
    return sd_dash_1d(coord, eff_len, eff_gap, eff_phase);
}

// Composites an inset border occupying d in [-stroke_px, 0] [px, signed] over
// `fill` [linear premul] using premultiplied source-over, optionally modulated
// by `mask` in [0..1] (e.g. dashed stroke coverage).
vec4 apply_inset_stroke(vec4 fill, vec4 stroke, float d, float stroke_px, float mask)
{
    if (stroke_px <= 0.0 || stroke.a <= 0.0 || mask <= 0.0) return fill;

    // [0..1] blend across inner border edge (d == -stroke_px):
    //   d <= -stroke_px - 0.5 -> 0.0 (fill), d >= -stroke_px + 0.5 -> 1.0 (stroke).
    float border_t = clamp(0.5 + d + stroke_px, 0.0, 1.0) * mask;
    vec4 stroke_over_fill = stroke + fill * (1.0 - stroke.a);
    return mix(fill, stroke_over_fill, border_t);
}


// -----------------------------------------------------------------------------
// rect
//   v_rect.zw = (half_w [px], half_h [px])
//   v_aux0    = (radius [px], stroke_px [px], dash_len [px], dash_gap [px])
//   v_aux1.z  = dash_phase [px]
//   v_col0    = fill [linear premul], v_col1 = stroke [linear premul]
// -----------------------------------------------------------------------------

// Evaluates [px, signed] perimeter arc-length dash distance around a (possibly
// rounded) rect border. Snaps the dash count to an integer around the stroke
// centerline perimeter so all 4 corners and the top-left seam close cleanly.
float sd_rect_dash(
        vec2 half_size, float r, float stroke_px,
        float dash_len, float dash_gap, float dash_phase)
{
    vec2 b = max(half_size - 0.5 * stroke_px, vec2(0.5));
    float rc = max(r - 0.5 * stroke_px, 0.0);
    vec2 h = max(b - rc, vec2(0.0));
    float l_top = 2.0 * h.x;
    float l_side = 2.0 * h.y;
    float l_arc = 1.5707963 * rc;
    float perim = 2.0 * (l_top + l_side) + 4.0 * l_arc;
    if (isinf(perim) || isnan(perim)) return -1e4;

    vec2 p = v_local;
    vec2 ap = abs(p);
    float s = 0.0;
    float scale = 1.0;

    if (rc > 0.0 && ap.x > h.x && ap.y > h.y) {
        vec2 cv = ap - h;
        float r_loc = length(cv);
        if (p.x >= 0.0 && p.y < 0.0) {
            s = l_top + atan(cv.x, cv.y) * rc; // style: ignore (ap > h => cv > 0)
        }
        else if (p.x >= 0.0 && p.y >= 0.0) {
            s = l_top + l_arc + l_side + atan(cv.y, cv.x) * rc; // style: ignore (ap > h => cv > 0)
        }
        else if (p.x < 0.0 && p.y >= 0.0) {
            s = 2.0 * l_top + 2.0 * l_arc + l_side + atan(cv.x, cv.y) * rc; // style: ignore (ap > h => cv > 0)
        }
        else {
            s = 2.0 * l_top + 3.0 * l_arc + 2.0 * l_side + atan(cv.y, cv.x) * rc; // style: ignore (ap > h => cv > 0)
        }
        scale = r_loc / max(rc, 1e-4);
    }
    else if ((ap.x - b.x) > (ap.y - b.y)) {
        if (p.x >= 0.0) {
            s = l_top + l_arc + clamp(p.y + h.y, 0.0, l_side);
        }
        else {
            s = 2.0 * l_top + 3.0 * l_arc + l_side + clamp(h.y - p.y, 0.0, l_side);
        }
    }
    else {
        if (p.y <= 0.0) {
            s = clamp(p.x + h.x, 0.0, l_top);
        }
        else {
            s = l_top + 2.0 * l_arc + l_side + clamp(h.x - p.x, 0.0, l_top);
        }
    }

    float d_arc = sd_dash_closed_1d(s, perim, dash_len, dash_gap, dash_phase);
    return (d_arc <= -1e3) ? d_arc : (d_arc * scale);
}

vec4 eval_rect()
{
    vec2 half_size = v_rect.zw;                             // [px]
    float r = min(v_aux0.x, min(half_size.x, half_size.y)); // [px]
    float stroke_px = v_aux0.y;                             // [px]
    float dash_len = v_aux0.z;                              // [px]
    float dash_gap = v_aux0.w;                              // [px]
    float dash_phase = v_aux1.z;                            // [px]

    float d = sd_round_box(v_local, half_size, r);          // [px, signed]
    float dash_mask = 1.0;
    if (stroke_px > 0.0 && dash_len > 0.0 && dash_gap > 0.0) {
        dash_mask = coverage_aa(sd_rect_dash(
                half_size, r, stroke_px, dash_len, dash_gap, dash_phase));
    }
    vec4 col = apply_inset_stroke(v_col0, v_col1, d, stroke_px, dash_mask);
    return col * coverage_aa(d);
}


// -----------------------------------------------------------------------------
// line / capsule (rotated into horizontal local space by quad.vert)
//   v_aux0   = (half_len [px], half_w [px], dash_len [px], dash_gap [px])
//   v_aux1   = (cos_a, sin_a, dash_phase [px], 0)
//   v_col0   = a_fg [linear premul], v_col1 = b_fg [linear premul]
//   v_meta.w = cap_round | cap_butt | cap_square
// -----------------------------------------------------------------------------

vec4 eval_line()
{
    float half_len = v_aux0.x;                              // [px]
    float half_w = v_aux0.y;                                // [px]
    float dash_len = v_aux0.z;                              // [px]
    float dash_gap = v_aux0.w;                              // [px]
    float dash_phase = v_aux1.z;                            // [px]
    uint cap = v_meta.w;

    // Gradient position [0..1] along horizontal segment [-half_len, +half_len].
    float t = half_len > 0.0
        ? clamp(0.5 * (v_local.x / half_len + 1.0), 0.0, 1.0)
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

    if (dash_len > 0.0 && dash_gap > 0.0) {
        float d_dash = sd_dash_1d(v_local.x + half_len, dash_len, dash_gap, dash_phase);
        d = max(d, max(d_dash, abs(v_local.x) - half_len));
    }
    return col * coverage_aa(d);
}


// -----------------------------------------------------------------------------
// circle / ring / spotlight cone with optional dashed stroke or ring
//   v_rect.z = outer_r [px]
//   v_aux0   = (inner_r [px], stroke_px [px], spread [rad], dash_len [px])
//   v_aux1   = (cos_a, sin_a, dash_gap [px], dash_phase [px])
//   v_col0   = center [linear premul], v_col1 = edge [linear premul]
//   v_meta.w = packed stroke RGBA8
// -----------------------------------------------------------------------------

// Evaluates [px, signed] arc-length dash distance around a circle/ring/cone.
// Full 360-deg circles snap the dash count to an integer around the reference
// circumference `2*pi*r_ref` so the pattern closes with zero seam at +/-pi.
float sd_circle_dash(
        float r, float outer_r, float inner_r, float stroke_px,
        float spread, float dash_len, float dash_gap, float dash_phase)
{
    float r_ref = (stroke_px > 0.0)
        ? max(outer_r - 0.5 * stroke_px, 1.0)
        : ((inner_r > 0.0) ? (0.5 * (outer_r + inner_r)) : outer_r);
    float ang = (r > 1e-6) ? atan(v_local.y, v_local.x) : 0.0; // [-pi, +pi]
    if (ang < 0.0) ang += 6.2831853;                           // [0, 2*pi)
    float coord = ang * r_ref;
    if (isinf(coord) || isnan(coord)) return -1e4;

    float d_arc;
    if (spread <= 0.0) {
        float circ = 6.2831853 * r_ref;
        if (isinf(circ) || isnan(circ)) return -1e4;
        d_arc = sd_dash_closed_1d(coord, circ, dash_len, dash_gap, dash_phase);
    }
    else {
        d_arc = sd_dash_1d(coord, dash_len, dash_gap, dash_phase);
    }
    return (d_arc <= -1e3) ? d_arc : (d_arc * (r / max(r_ref, 1e-4))); // [px] at pixel radius r
}

vec4 eval_circle()
{
    float outer_r = v_rect.z;                               // [px]
    float inner_r = v_aux0.x;                               // [px]
    float stroke_px = v_aux0.y;                             // [px]
    float spread = v_aux0.z;                                // [rad]
    float dash_len = v_aux0.w;                              // [px]
    float dash_gap = v_aux1.z;                              // [px]
    float dash_phase = v_aux1.w;                            // [px]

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
    vec4 col = mix(v_col0, v_col1, r_norm);

    bool has_dash = (dash_len > 0.0 && dash_gap > 0.0);
    float dash_mask = 1.0;
    if (has_dash) {
        float d_dash = sd_circle_dash(
                r, outer_r, inner_r, stroke_px, spread, dash_len, dash_gap, dash_phase);
        if (stroke_px > 0.0) {
            dash_mask = coverage_aa(d_dash);
        }
        else {
            d = max(d, d_dash);
        }
    }

    if (stroke_px > 0.0) {
        vec4 stroke_col = unpack_srgb_premul(v_meta.w);
        col = apply_inset_stroke(col, stroke_col, d, stroke_px, dash_mask);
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
        col = apply_inset_stroke(col, stroke_col, d, stroke_px, 1.0);
    }
    return col * coverage_aa(d);
}


// -----------------------------------------------------------------------------
// checker (rounded rect with procedural 2-color transparency checkerboard)
//   v_rect.zw = (half_w [px], half_h [px])
//   v_aux0    = (radius [px], stroke_px [px], cell_px [px], 0)
//   v_col0    = cell color A [linear premul], v_col1 = cell color B [linear premul]
//   v_meta.w  = packed stroke RGBA8
// -----------------------------------------------------------------------------

vec4 eval_checker()
{
    vec2 half_size = v_rect.zw;                             // [px]
    float r = min(v_aux0.x, min(half_size.x, half_size.y)); // [px]
    float stroke_px = v_aux0.y;                             // [px]
    float cell = max(v_aux0.z, 1.0);                        // [px]

    float d = sd_round_box(v_local, half_size, r);          // [px, signed]
    vec2 cell_idx = floor((v_local + half_size) / cell);
    float idx_sum = cell_idx.x + cell_idx.y;
    float odd = (isinf(cell_idx.x) || isinf(cell_idx.y) || isinf(idx_sum) || isnan(idx_sum))
        ? 0.0 : mod(idx_sum, 2.0);
    vec4 col = mix(v_col0, v_col1, odd);
    if (stroke_px > 0.0) {
        vec4 stroke_col = unpack_srgb_premul(v_meta.w);
        col = apply_inset_stroke(col, stroke_col, d, stroke_px, 1.0);
    }
    return col * coverage_aa(d);
}


// -----------------------------------------------------------------------------
// grid (single-quad analytic SDF square grid: solid, dashed, dots, crosshair)
//   v_rect.zw = (half_w [px], half_h [px])
//   v_aux0    = (origin_rel_x [px], origin_rel_y [px], step_px [px], half_w_px [px])
//   v_aux1.z  = arm_px (crosshair) or dash duty [0..1] (dashed)
//   v_col0    = grid color [linear premul]
//   v_meta.w  = grid_solid | grid_dashed | grid_dots | grid_crosshair
// -----------------------------------------------------------------------------

vec4 eval_grid()
{
    vec2 half_size = v_rect.zw;                             // [px]
    vec2 origin = v_aux0.xy;                                // [px] rel quad center
    float step_px = max(v_aux0.z, 1.0);                     // [px]
    float half_w = v_aux0.w;                                // [px]
    float mark = v_aux1.z;                                  // arm [px] or duty [0..1]
    uint style = v_meta.w;

    vec2 g_in = v_local - origin + 0.5 * step_px;
    if (any(isinf(g_in)) || any(isnan(g_in)) || isinf(step_px)) return vec4(0.0);
    vec2 c = mod(g_in, step_px) - 0.5 * step_px;
    float d;
    if (style == grid_solid) {
        d = min(abs(c.x), abs(c.y)) - half_w;
    }
    else if (style == grid_dashed) {
        float half_gap = 0.5 * (1.0 - clamp(mark, 0.05, 0.95)) * step_px;
        float dv = max(abs(c.x) - half_w, half_gap - abs(c.y));
        float dh = max(abs(c.y) - half_w, half_gap - abs(c.x));
        d = min(dv, dh);
    }
    else if (style == grid_dots) {
        d = sd_box(c, vec2(half_w));
    }
    else {
        d = min(sd_box(c, vec2(mark, half_w)), sd_box(c, vec2(half_w, mark)));
    }

    d = max(d, sd_box(v_local, half_size));
    return v_col0 * coverage_aa(d);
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
    else if (kind == quad_kind_checker) fs_rgba = eval_checker();
    else if (kind == quad_kind_grid)    fs_rgba = eval_grid();
    else                                fs_rgba = vec4(0.0);
}
