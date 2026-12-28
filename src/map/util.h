/* util.h
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// kind & asset ref helpers
// -----------------------------------------------------------------------------

struct str map_kind_str(enum map_kind);
enum map_kind map_kind_parse(struct str);

void map_asset_ref_set(struct map_asset_ref *, struct str uri, uint32_t w, uint32_t h);
void map_asset_ref_copy(struct map_asset_ref *dst, const struct map_asset_ref *src);
void map_asset_ref_clear(struct map_asset_ref *);
void map_asset_ref_free(struct map_asset_ref *);
[[nodiscard]] bool map_asset_ref_eq(
        const struct map_asset_ref *, const struct map_asset_ref *);


// -----------------------------------------------------------------------------
// deterministic procedural noise
// -----------------------------------------------------------------------------

// World-space 2-octave value noise in [-1.0, 1.0].
[[nodiscard]] double map_noise_fbm2(double x, double y);


// -----------------------------------------------------------------------------
// shared OBB & pose transform helpers
// -----------------------------------------------------------------------------

[[nodiscard]] static inline struct bbox map_bbox_invalid(void)
{
    return make_bbox(1.0, 1.0, -1.0, -1.0);
}

[[nodiscard]] static inline struct bbox map_obb_bounds(
        struct pt center, double w, double h, double angle)
{
    if (!pt_finite(center) || !f64_is_pos(w) || !f64_is_pos(h) || !isfinite(angle))
        return map_bbox_invalid();
    double hw = 0.5 * w;
    double hh = 0.5 * h;
    if (!f64_is_pos(hw) || !f64_is_pos(hh)) return map_bbox_invalid();
    double ca = fabs(cos(angle));
    double sa = fabs(sin(angle));
    double rx = hw * ca + hh * sa;
    double ry = hw * sa + hh * ca;
    struct bbox bb = make_bbox(center.x - rx, center.y - ry, center.x + rx, center.y + ry);
    return bbox_valid(bb) ? bb : map_bbox_invalid();
}

[[nodiscard]] static inline bool map_obb_contains(
        struct pt center, double w, double h, double angle, struct pt world, double tol)
{
    if (!pt_finite(center) || !f64_is_pos(w) || !f64_is_pos(h) || !isfinite(angle) ||
        !pt_finite(world) || !isfinite(tol) || tol < 0.0)
        return false;
    struct pt d = pt_sub(world, center);
    if (!pt_finite(d)) return false;
    double ca = cos(angle);
    double sa = sin(angle);
    struct pt ux = make_pt(ca, sa);
    struct pt uy = make_pt(-sa, ca);
    return fabs(pt_dot(d, ux)) <= 0.5 * w + tol && fabs(pt_dot(d, uy)) <= 0.5 * h + tol;
}

[[nodiscard]] static inline bool map_transform_pose(
        struct pt *pos, double *angle, struct pt pivot,
        double d_angle, double scale_factor)
{
    if (!pos || !angle || !pt_finite(*pos) || !isfinite(*angle) ||
        !pt_finite(pivot) || !isfinite(d_angle) || !f64_is_pos(scale_factor))
        return false;
    if (d_angle == 0.0 && scale_factor == 1.0) return true;

    struct pt rel = pt_sub(*pos, pivot);
    if (!pt_finite(rel)) return false;
    if (d_angle != 0.0) rel = pt_rot(rel, cos(d_angle), sin(d_angle));
    struct pt next_pos = pt_madd(pivot, rel, scale_factor);
    double next_angle = *angle + d_angle;
    if (!pt_finite(next_pos) || !isfinite(next_angle)) return false;

    *pos = next_pos;
    *angle = next_angle;
    return true;
}
