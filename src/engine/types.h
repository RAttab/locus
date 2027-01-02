/* types.h
   Remi Attab (remi.attab@gmail.com), 07 Oct 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// unit
// -----------------------------------------------------------------------------

typedef int64_t unit;
constexpr unit unit_min = INT64_MIN;
constexpr unit unit_max = INT64_MAX;

static inline unit unit_saturate_add(unit a, unit b)
{
    unit out = 0;
    if (!ckd_add(&out, a, b)) return out;
    return (b >= 0) ? unit_max : unit_min;
}

static inline unit unit_saturate_sub(unit a, unit b)
{
    unit out = 0;
    if (!ckd_sub(&out, a, b)) return out;
    return (b >= 0) ? unit_min : unit_max;
}


// -----------------------------------------------------------------------------
// point
// -----------------------------------------------------------------------------

struct pos { unit x, y; };

static inline struct pos make_pos(unit x, unit y)
{
    return (struct pos) { .x = x, .y = y };
}

static inline struct pos pos_nil(void) { return make_pos(0, 0); }
static inline bool pos_is_nil(struct pos p) { return !p.x && !p.y; }
static inline bool pos_eq(struct pos a, struct pos b) { return a.x == b.x && a.y == b.y; }

static inline struct pos pos_add(struct pos p, unit x, unit y)
{
    return make_pos(unit_saturate_add(p.x, x), unit_saturate_add(p.y, y));
}


// -----------------------------------------------------------------------------
// dim
// -----------------------------------------------------------------------------

struct dim { unit w, h; };


static inline struct dim make_dim(unit w, unit h)
{
    return (struct dim) { .w = w, .h = h };
}

static inline struct dim dim_nil(void) { return make_dim(0, 0); }
static inline bool dim_is_nil(struct dim d) { return !d.w && !d.h; }


// -----------------------------------------------------------------------------
// rect
// -----------------------------------------------------------------------------

struct rect { unit x, y, w, h; };

static inline struct rect make_rect(unit x, unit y, unit w, unit h)
{
    return (struct rect) { .x = x, .y = y, .w = w, .h = h };
}

static inline struct rect make_rect_parts(struct pos p, struct dim d)
{
    return (struct rect) { .x = p.x, .y = p.y, .w = d.w, .h = d.h };
}

static inline struct rect rect_nil(void) { return make_rect(0, 0, 0, 0); }
static inline bool rect_is_nil(struct rect r) { return !r.x && !r.y && !r.w && !r.h; }
static inline bool rect_eq(struct rect a, struct rect b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static inline struct dim rect_dim(struct rect r) { return make_dim(r.w, r.h); }
static inline struct pos rect_pos(struct rect r) { return make_pos(r.x, r.y); }

static inline struct rect rect_set_pos(struct rect r, struct pos p)
{
    return make_rect(p.x, p.y, r.w, r.h);
}

static inline struct rect rect_set_dim(struct rect r, struct dim d)
{
    return make_rect(r.x, r.y, d.w, d.h);
}

static inline bool rect_span_contains(unit origin, unit len, unit v)
{
    if (len < 0 || v < origin) return false;
    unit end = 0;
    if (ckd_add(&end, origin, len)) return true;
    return v <= end;
}

static inline bool rect_span_intersect(
        unit a0, unit aw, unit b0, unit bw, unit *out0, unit *outw)
{
    if (aw <= 0 || bw <= 0) return false;
    if (a0 > b0) {
        unit t0 = a0; a0 = b0; b0 = t0;
        unit tw = aw; aw = bw; bw = tw;
    }
    uint64_t dx = (uint64_t) b0 - (uint64_t) a0;
    if (dx >= (uint64_t) aw) return false;
    unit rem = (unit) ((uint64_t) aw - dx);
    if (out0) *out0 = b0;
    if (outw) *outw = locus_min(rem, bw);
    return true;
}

static inline bool rect_contains(struct rect r, struct pos p)
{
    return rect_span_contains(r.x, r.w, p.x) && rect_span_contains(r.y, r.h, p.y);
}

static inline bool rect_intersects(struct rect a, struct rect b)
{
    return rect_span_intersect(a.x, a.w, b.x, b.w, nullptr, nullptr)
        && rect_span_intersect(a.y, a.h, b.y, b.h, nullptr, nullptr);
}

static inline struct rect rect_intersect(struct rect a, struct rect b)
{
    unit x0 = 0, w = 0, y0 = 0, h = 0;
    if (!rect_span_intersect(a.x, a.w, b.x, b.w, &x0, &w) ||
        !rect_span_intersect(a.y, a.h, b.y, b.h, &y0, &h))
    {
        return rect_nil();
    }
    return make_rect(x0, y0, w, h);
}

static inline struct pos rect_clamp(struct rect r, struct pos p)
{
    unit x1 = unit_saturate_add(r.x, locus_max(r.w, (unit) 0));
    unit y1 = unit_saturate_add(r.y, locus_max(r.h, (unit) 0));
    return make_pos(locus_bound(p.x, r.x, x1), locus_bound(p.y, r.y, y1));
}


// -----------------------------------------------------------------------------
// uv
// -----------------------------------------------------------------------------

struct uv { float u0, v0, u1, v1; };

static inline struct uv make_uv(float u0, float v0, float u1, float v1)
{
    return (struct uv) { .u0 = u0, .v0 = v0, .u1 = u1, .v1 = v1 };
}

static inline struct uv uv_nil(void)      { return make_uv(0.0f, 0.0f, 0.0f, 0.0f); }
static inline struct uv uv_top_down(void) { return make_uv(0.0f, 0.0f, 1.0f, 1.0f); }
static inline struct uv uv_fbo(void)      { return make_uv(0.0f, 1.0f, 1.0f, 0.0f); }

static inline bool uv_is_nil(struct uv uv)
{
    return uv.u0 == 0.0f && uv.v0 == 0.0f && uv.u1 == 0.0f && uv.v1 == 0.0f;
}


// -----------------------------------------------------------------------------
// render_proj
// -----------------------------------------------------------------------------

struct render_proj { double x, y, w, h; };

static inline struct render_proj make_render_proj(double x, double y, double w, double h)
{
    return (struct render_proj) { .x = x, .y = y, .w = w, .h = h };
}

static inline struct render_proj render_proj_rect(struct rect r)
{
    return make_render_proj((double) r.x, (double) r.y, (double) r.w, (double) r.h);
}

static inline struct render_proj render_proj_nil(void)
{
    return make_render_proj(0.0, 0.0, 0.0, 0.0);
}

static inline bool render_proj_is_nil(struct render_proj p)
{
    return p.x == 0.0 && p.y == 0.0 && p.w == 0.0 && p.h == 0.0;
}

static inline bool render_proj_dim_eq(struct render_proj a, struct render_proj b)
{
    return fabs(a.w - b.w) <= 1e-9 * fmax(fabs(a.w), fabs(b.w))
        && fabs(a.h - b.h) <= 1e-9 * fmax(fabs(a.h), fabs(b.h));
}

static inline bool render_proj_eq(struct render_proj a, struct render_proj b)
{
    if (!render_proj_dim_eq(a, b)) return false;
    double tol_x = fmax(
            1e-9 * fmax(fabs(a.w), fabs(b.w)),
            16.0 * DBL_EPSILON * fmax(fabs(a.x), fabs(b.x)));
    double tol_y = fmax(
            1e-9 * fmax(fabs(a.h), fabs(b.h)),
            16.0 * DBL_EPSILON * fmax(fabs(a.y), fabs(b.y)));
    return fabs(a.x - b.x) <= tol_x && fabs(a.y - b.y) <= tol_y;
}
