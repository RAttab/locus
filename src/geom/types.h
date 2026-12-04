/* types.h
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

constexpr double geom_default_tol = 0.25;


// -----------------------------------------------------------------------------
// pt2
// -----------------------------------------------------------------------------

struct pt2 { double x, y; };

typedef arr(struct pt2) pt2_arr;

static inline struct pt2 make_pt2(double x, double y)
{
    return (struct pt2) { .x = x, .y = y };
}

static inline struct pt2 pt2_nil(void) { return make_pt2(0.0, 0.0); }
static inline bool pt2_is_nil(struct pt2 p) { return p.x == 0.0 && p.y == 0.0; }
static inline bool pt2_finite(struct pt2 p) { return isfinite(p.x) && isfinite(p.y); }
static inline bool pt2_eq(struct pt2 a, struct pt2 b) { return a.x == b.x && a.y == b.y; }

static inline struct pt2 pt2_add(struct pt2 a, struct pt2 b) { return make_pt2(a.x + b.x, a.y + b.y); }
static inline struct pt2 pt2_sub(struct pt2 a, struct pt2 b) { return make_pt2(a.x - b.x, a.y - b.y); }
static inline struct pt2 pt2_scale(struct pt2 a, double s) { return make_pt2(a.x * s, a.y * s); }

static inline struct pt2 pt2_lerp(struct pt2 a, struct pt2 b, double t)
{
    return make_pt2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
}

static inline double pt2_dot(struct pt2 a, struct pt2 b) { return a.x * b.x + a.y * b.y; }
static inline double pt2_cross(struct pt2 a, struct pt2 b) { return a.x * b.y - a.y * b.x; }
static inline double pt2_len2(struct pt2 a) { return a.x * a.x + a.y * a.y; }
static inline double pt2_len(struct pt2 a) { return hypot(a.x, a.y); }
static inline double pt2_dist2(struct pt2 a, struct pt2 b) { return pt2_len2(pt2_sub(b, a)); }
static inline double pt2_dist(struct pt2 a, struct pt2 b) { return hypot(b.x - a.x, b.y - a.y); }

static inline struct pt2 pt2_norm(struct pt2 a)
{
    double l = hypot(a.x, a.y);
    return (l > 0.0 && isfinite(l)) ? make_pt2(a.x / l, a.y / l) : pt2_nil();
}

// Y-down (+X right, +Y down): left normal is 90 deg CCW (outward on CW rings).
static inline struct pt2 pt2_perp_left(struct pt2 v) { return make_pt2(v.y, -v.x); }
static inline struct pt2 pt2_perp_right(struct pt2 v) { return make_pt2(-v.y, v.x); }

// > 0: CW right turn in Y-down; < 0: CCW left turn; 0: collinear.
static inline double pt2_orient(struct pt2 a, struct pt2 b, struct pt2 c)
{
    return pt2_cross(pt2_sub(b, a), pt2_sub(c, a));
}


// -----------------------------------------------------------------------------
// rect2
// -----------------------------------------------------------------------------

struct rect2 { double x0, y0, x1, y1; };

static inline struct rect2 make_rect2(double x0, double y0, double x1, double y1)
{
    return (struct rect2) { .x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1 };
}

static inline struct rect2 rect2_nil(void) { return make_rect2(0.0, 0.0, 0.0, 0.0); }
static inline bool rect2_is_nil(struct rect2 r)
{
    return r.x0 == 0.0 && r.y0 == 0.0 && r.x1 == 0.0 && r.y1 == 0.0;
}
static inline bool rect2_finite(struct rect2 r) { return f64_all_finite(r.x0, r.y0, r.x1, r.y1); }
static inline double rect2_w(struct rect2 r) { return r.x1 - r.x0; }
static inline double rect2_h(struct rect2 r) { return r.y1 - r.y0; }
static inline bool rect2_empty(struct rect2 r) { return !rect2_finite(r) || r.x1 <= r.x0 || r.y1 <= r.y0; }
static inline bool rect2_contains(struct rect2 r, struct pt2 p)
{
    return p.x >= r.x0 && p.x <= r.x1 && p.y >= r.y0 && p.y <= r.y1;
}
static inline bool rect2_intersects(struct rect2 a, struct rect2 b)
{
    return a.x0 <= b.x1 && b.x0 <= a.x1 && a.y0 <= b.y1 && b.y0 <= a.y1;
}
static inline struct rect2 rect2_expand(struct rect2 r, struct pt2 p)
{
    return make_rect2(
            locus_min(r.x0, p.x), locus_min(r.y0, p.y),
            locus_max(r.x1, p.x), locus_max(r.y1, p.y));
}
static inline struct rect2 rect2_union(struct rect2 a, struct rect2 b)
{
    return make_rect2(
            locus_min(a.x0, b.x0), locus_min(a.y0, b.y0),
            locus_max(a.x1, b.x1), locus_max(a.y1, b.y1));
}
static inline struct rect2 rect2_from_pts(const struct pt2 *pts, size_t len)
{
    if (!pts || !len) return rect2_nil();
    bool any = false;
    struct rect2 r = rect2_nil();
    for (size_t i = 0; i < len; ++i) {
        if (!pt2_finite(pts[i])) continue;
        if (!any) { r = make_rect2(pts[i].x, pts[i].y, pts[i].x, pts[i].y); any = true; }
        else r = rect2_expand(r, pts[i]);
    }
    return r;
}
