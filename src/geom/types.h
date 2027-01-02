/* types.h
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

constexpr double geom_default_tol = 0.25;


// -----------------------------------------------------------------------------
// pt
// -----------------------------------------------------------------------------

struct pt { double x, y; };

typedef arr(struct pt) pt_arr;

static inline struct pt make_pt(double x, double y)
{
    return (struct pt) { .x = x, .y = y };
}

static inline struct pt pt_nil(void) { return make_pt(0.0, 0.0); }
static inline bool pt_is_nil(struct pt p) { return p.x == 0.0 && p.y == 0.0; }
static inline bool pt_finite(struct pt p) { return isfinite(p.x) && isfinite(p.y); }
static inline bool pt_eq(struct pt a, struct pt b) { return a.x == b.x && a.y == b.y; }

static inline struct pt pt_add(struct pt a, struct pt b) { return make_pt(a.x + b.x, a.y + b.y); }
static inline struct pt pt_sub(struct pt a, struct pt b) { return make_pt(a.x - b.x, a.y - b.y); }
static inline struct pt pt_scale(struct pt a, double s) { return make_pt(a.x * s, a.y * s); }

static inline struct pt pt_lerp(struct pt a, struct pt b, double t)
{
    struct pt p = make_pt(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
    if (unlikely(!pt_finite(p)))
        return make_pt((1.0 - t) * a.x + t * b.x, (1.0 - t) * a.y + t * b.y);
    return p;
}

static inline struct pt pt_mid(struct pt a, struct pt b)
{
    return make_pt(0.5 * a.x + 0.5 * b.x, 0.5 * a.y + 0.5 * b.y);
}

static inline struct pt pt_madd(struct pt p, struct pt v, double s)
{
    return make_pt(p.x + v.x * s, p.y + v.y * s);
}

static inline struct pt pt_polar(struct pt c, double r, double a)
{
    return make_pt(c.x + r * cos(a), c.y + r * sin(a));
}

static inline double pt_dot(struct pt a, struct pt b) { return a.x * b.x + a.y * b.y; }
static inline double pt_cross(struct pt a, struct pt b) { return a.x * b.y - a.y * b.x; }
static inline double pt_len2(struct pt a) { return a.x * a.x + a.y * a.y; }
static inline double pt_len(struct pt a) { return hypot(a.x, a.y); }
static inline double pt_dist2(struct pt a, struct pt b) { return pt_len2(pt_sub(b, a)); }
static inline double pt_dist(struct pt a, struct pt b) { return hypot(b.x - a.x, b.y - a.y); }

static inline struct pt pt_norm(struct pt a)
{
    double l = hypot(a.x, a.y);
    return (l > 0.0 && isfinite(l)) ? make_pt(a.x / l, a.y / l) : pt_nil();
}

// Y-down (+X right, +Y down): left normal is 90 deg CCW (outward on CW rings).
static inline struct pt pt_perp_left(struct pt v) { return make_pt(v.y, -v.x); }
static inline struct pt pt_perp_right(struct pt v) { return make_pt(-v.y, v.x); }

// Y-down CW rotation matching pt_polar(): (cos_a, sin_a) = (cos(a), sin(a)).
static inline struct pt pt_rot(struct pt p, double cos_a, double sin_a)
{
    return make_pt(p.x * cos_a - p.y * sin_a, p.x * sin_a + p.y * cos_a);
}

static inline struct pt pt_rot_around(
        struct pt p, struct pt origin, double cos_a, double sin_a)
{
    return pt_add(origin, pt_rot(pt_sub(p, origin), cos_a, sin_a));
}

[[nodiscard]] static inline bool geom_transform_pose(
        struct pt pivot, double d_angle, double scale_factor,
        struct pt *io_pos, double *io_angle)
{
    if (!io_pos || !io_angle || !pt_finite(*io_pos) || !isfinite(*io_angle) ||
        !pt_finite(pivot) || !isfinite(d_angle) || !f64_is_pos(scale_factor))
        return false;
    if (d_angle == 0.0 && scale_factor == 1.0) return true;

    struct pt rel = pt_sub(*io_pos, pivot);
    if (!pt_finite(rel)) return false;
    if (d_angle != 0.0) rel = pt_rot(rel, cos(d_angle), sin(d_angle));
    struct pt next_pos = pt_madd(pivot, rel, scale_factor);
    double next_angle = *io_angle + d_angle;
    if (!pt_finite(next_pos) || !isfinite(next_angle)) return false;

    *io_pos = next_pos;
    *io_angle = next_angle;
    return true;
}

// > 0: CW right turn in Y-down; < 0: CCW left turn; 0: collinear.
static inline double pt_orient(struct pt a, struct pt b, struct pt c)
{
    return pt_cross(pt_sub(b, a), pt_sub(c, a));
}


// -----------------------------------------------------------------------------
// bbox
// -----------------------------------------------------------------------------

struct bbox { double x0, y0, x1, y1; };

static inline struct bbox make_bbox(double x0, double y0, double x1, double y1)
{
    return (struct bbox) { .x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1 };
}

static inline struct bbox bbox_nil(void) { return make_bbox(0.0, 0.0, 0.0, 0.0); }
static inline struct bbox bbox_from_pt(struct pt p) { return make_bbox(p.x, p.y, p.x, p.y); }
static inline struct bbox bbox_from_seg(struct pt a, struct pt b)
{
    return make_bbox(fmin(a.x, b.x), fmin(a.y, b.y), fmax(a.x, b.x), fmax(a.y, b.y));
}
static inline bool bbox_eq(struct bbox a, struct bbox b)
{
    return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1;
}
static inline bool bbox_is_nil(struct bbox r)
{
    return r.x0 == 0.0 && r.y0 == 0.0 && r.x1 == 0.0 && r.y1 == 0.0;
}
static inline bool bbox_finite(struct bbox r) { return f64_all_finite(r.x0, r.y0, r.x1, r.y1); }
static inline double bbox_w(struct bbox r) { return r.x1 - r.x0; }
static inline double bbox_h(struct bbox r) { return r.y1 - r.y0; }
static inline double bbox_max_abs(struct bbox bb)
{
    return fmax(fmax(fabs(bb.x0), fabs(bb.x1)), fmax(fabs(bb.y0), fabs(bb.y1)));
}
static inline struct pt bbox_center(struct bbox r)
{
    return pt_mid(make_pt(r.x0, r.y0), make_pt(r.x1, r.y1));
}
static inline struct pt bbox_half(struct bbox r)
{
    return make_pt(0.5 * r.x1 - 0.5 * r.x0, 0.5 * r.y1 - 0.5 * r.y0);
}
static inline bool bbox_empty(struct bbox r) { return !bbox_finite(r) || r.x1 <= r.x0 || r.y1 <= r.y0; }
static inline bool bbox_valid(struct bbox r)
{
    return bbox_finite(r) && r.x1 >= r.x0 && r.y1 >= r.y0;
}
static inline double bbox_perim(struct bbox r)
{
    return 2.0 * ((r.x1 - r.x0) + (r.y1 - r.y0));
}
static inline bool bbox_contains(struct bbox r, struct pt p)
{
    return p.x >= r.x0 && p.x <= r.x1 && p.y >= r.y0 && p.y <= r.y1;
}
static inline bool bbox_contains_bbox(struct bbox outer, struct bbox inner)
{
    return outer.x0 <= inner.x0 && inner.x1 <= outer.x1 &&
           outer.y0 <= inner.y0 && inner.y1 <= outer.y1;
}
static inline bool bbox_intersects(struct bbox a, struct bbox b)
{
    return a.x0 <= b.x1 && b.x0 <= a.x1 && a.y0 <= b.y1 && b.y0 <= a.y1;
}
static inline struct bbox bbox_pad(struct bbox r, double pad)
{
    return make_bbox(r.x0 - pad, r.y0 - pad, r.x1 + pad, r.y1 + pad);
}
static inline struct bbox bbox_shift(struct bbox r, double dx, double dy)
{
    return make_bbox(r.x0 + dx, r.y0 + dy, r.x1 + dx, r.y1 + dy);
}
static inline struct pt bbox_delta(struct bbox r, struct pt p)
{
    double dx = (isnan(p.x) || isnan(r.x0) || isnan(r.x1)) ? NAN
            : (p.x < r.x0 ? (r.x0 - p.x) : (p.x > r.x1 ? (p.x - r.x1) : 0.0));
    double dy = (isnan(p.y) || isnan(r.y0) || isnan(r.y1)) ? NAN
            : (p.y < r.y0 ? (r.y0 - p.y) : (p.y > r.y1 ? (p.y - r.y1) : 0.0));
    return make_pt(dx, dy);
}
static inline double bbox_dist2(struct bbox r, struct pt p)
{
    return pt_len2(bbox_delta(r, p));
}
static inline double bbox_dist(struct bbox r, struct pt p)
{
    return pt_len(bbox_delta(r, p));
}
static inline struct bbox bbox_expand(struct bbox r, struct pt p)
{
    return make_bbox(
            locus_min(r.x0, p.x), locus_min(r.y0, p.y),
            locus_max(r.x1, p.x), locus_max(r.y1, p.y));
}
static inline struct bbox bbox_union(struct bbox a, struct bbox b)
{
    return make_bbox(
            locus_min(a.x0, b.x0), locus_min(a.y0, b.y0),
            locus_max(a.x1, b.x1), locus_max(a.y1, b.y1));
}
static inline struct bbox bbox_from_pts_stride(
        const void *base, size_t stride, size_t len, bool *out_any)
{
    if (!base || !len) {
        if (out_any) *out_any = false;
        return bbox_nil();
    }

    bool any = false;
    struct bbox r = bbox_nil();
    for (size_t i = 0; i < len; ++i) {
        struct pt p;
        memcpy(&p, (const uint8_t *) base + i * stride, sizeof(p));
        if (!pt_finite(p)) continue;
        r = any ? bbox_expand(r, p) : bbox_from_pt(p);
        any = true;
    }
    if (out_any) *out_any = any;
    return r;
}

static inline struct bbox bbox_from_pts(const struct pt *pts, size_t len)
{
    return bbox_from_pts_stride(pts, sizeof(pts[0]), len, nullptr);
}


// -----------------------------------------------------------------------------
// segments
// -----------------------------------------------------------------------------

bool geom_segs_strict_cross(struct pt a, struct pt b, struct pt c, struct pt d);
bool geom_segs_intersect(struct pt a, struct pt b, struct pt c, struct pt d);
double geom_pt_seg_dist(struct pt p, struct pt a, struct pt b);
bool geom_clip_seg_bbox(
        struct pt a, struct pt b, struct bbox bounds,
        double *out_t0, double *out_t1);

struct geom_seg_frame
{
    struct pt ab, ap;
    int shift;
    double fallback;
    bool ok;
};

static inline struct geom_seg_frame geom_pt_seg_frame(
        struct pt p, struct pt a, struct pt b)
{
    if (!pt_finite(p) || !pt_finite(a) || !pt_finite(b))
        return (struct geom_seg_frame) { .fallback = NAN };

    int shift = 0;
    double abx = b.x - a.x;
    double aby = b.y - a.y;
    double apx = p.x - a.x;
    double apy = p.y - a.y;
    if (!f64_all_finite(abx, aby, apx, apy)) {
        shift = 1;
        abx = 0.5 * b.x - 0.5 * a.x;
        aby = 0.5 * b.y - 0.5 * a.y;
        apx = 0.5 * p.x - 0.5 * a.x;
        apy = 0.5 * p.y - 0.5 * a.y;
    }

    double m = fmax(fmax(fabs(abx), fabs(aby)), fmax(fabs(apx), fabs(apy)));
    if (!isfinite(m)) return (struct geom_seg_frame) { .fallback = INFINITY };
    if (m == 0.0) return (struct geom_seg_frame) { .fallback = 0.0 };

    int exp = 0;
    (void) frexp(m, &exp);
    return (struct geom_seg_frame) {
        .ab = make_pt(ldexp(abx, -exp), ldexp(aby, -exp)),
        .ap = make_pt(ldexp(apx, -exp), ldexp(apy, -exp)),
        .shift = exp + shift,
        .ok = true,
    };
}

static inline double geom_pt_seg_dist2(struct pt p, struct pt a, struct pt b)
{
    struct geom_seg_frame f = geom_pt_seg_frame(p, a, b);
    if (!f.ok) return f.fallback;

    double l2 = pt_dot(f.ab, f.ab);
    double t = (l2 > 0.0) ? locus_bound(pt_dot(f.ap, f.ab) / l2, 0.0, 1.0) : 0.0;
    struct pt d = pt_sub(f.ap, pt_scale(f.ab, t));
    return ldexp(pt_dot(d, d), 2 * f.shift);
}


// -----------------------------------------------------------------------------
// procedural noise
// -----------------------------------------------------------------------------

// Deterministic 2-octave Hermite value-noise fBm in [-1.0, 1.0] using Stafford
// Mix13 lattice hashing and cubic smoothstep interpolation (Perlin/Musgrave
// fractional Brownian motion; see algos/polygons.html#sweep-roughen).
[[nodiscard]] double geom_noise_fbm2(double x, double y);
