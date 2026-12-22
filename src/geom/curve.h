/* curve.h
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

constexpr size_t curve_max_depth = 10;
constexpr size_t curve_ellipse_min = 8;
constexpr size_t curve_ellipse_max = 512;

// Segment flatteners append vertices along (0, 1] (omitting p0, ending at p_end).
// tol <= 0 defaults to geom_default_tol.
void curve_bulge_to(pt_arr *out, struct pt p0, struct pt p1, double bulge, double tol);
void curve_quad_to(pt_arr *out, struct pt p0, struct pt p1, struct pt p2, double tol);
void curve_cubic_to(
        pt_arr *out,
        struct pt p0, struct pt c1, struct pt c2, struct pt p3,
        double tol);

// Appends full spline sequence (deduplicating pts[0] if matching out's tail;
// when closed == true, omits trailing duplicate of pts[0]).
void curve_catmull_rom(
        pt_arr *out, const struct pt *pts, size_t len, bool closed, double tol);

// Emits N in [8, 512] CW Y-down vertices around center with sagitta error <= tol.
void curve_ellipse(
        pt_arr *out, struct pt center, double rx, double ry, double angle, double tol);

// Exact splitters at arbitrary t in (0, 1) for interactive mid-curve editing.
struct curve_bulge_parts { struct pt mid; double a, b; };
struct curve_quad_parts { struct pt a1, mid, b1; };
struct curve_cubic_parts { struct pt a1, a2, mid, b1, b2; };

void curve_bulge_split(
        struct pt p0, struct pt p1, double bulge, double t,
        struct curve_bulge_parts *out);
void curve_quad_split(
        struct pt p0, struct pt p1, struct pt p2, double t,
        struct curve_quad_parts *out);
void curve_cubic_split(
        struct pt p0, struct pt c1, struct pt c2, struct pt p3, double t,
        struct curve_cubic_parts *out);

// Computes quadratic off-curve control P1 from an on-curve midpoint drag B(0.5) = mid.
static inline struct pt curve_quad_from_midpoint(
        struct pt p0, struct pt mid, struct pt p2)
{
    return make_pt(
            2.0 * mid.x - 0.5 * (p0.x + p2.x),
            2.0 * mid.y - 0.5 * (p0.y + p2.y));
}
