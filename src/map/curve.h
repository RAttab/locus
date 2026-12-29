/* curve.h
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// types
// -----------------------------------------------------------------------------

enum map_seg_kind : uint8_t
{
    map_seg_line = 0,
    map_seg_bulge,
    map_seg_quad,
    map_seg_cubic,
};
static_assert(sizeof(enum map_seg_kind) == 1);

struct map_curve_pt
{
    struct pt pos;
    double fillet; // >= 0 corner radius (valid only between two map_seg_line edges when !catmull_rom)
    bool smooth;   // true -> auto-collinear C1 cubic tangents across vertex
    locus_pad(7);
};

struct map_curve_seg
{
    enum map_seg_kind kind;
    locus_pad(7);
    double bulge;      // tan(theta / 4), active when kind == map_seg_bulge
    struct pt c1, c2;  // c1 for quad; (c1, c2) for cubic
};

struct map_curve
{
    arr(struct map_curve_pt) pts;   // pts.len >= 2 when valid
    arr(struct map_curve_seg) segs; // segs.len == pts.len (seg i connects i -> next(i); seg[last] unused if !closed)
    bool closed;
    bool catmull_rom;
};
typedef arr(struct map_curve) map_curve_arr;

struct map_curve_flat
{
    bool closed;
    double total_len;
    struct bbox bounds;
    pt_arr pts;               // Deduplicated world vertices
    arr(double) arc_s;        // len == pts.len + (closed ? 1 : 0); monotonic [0 .. total_len]
    arr(uint32_t) self_hits;  // Sorted unique crossing/self-intersecting logical segment indices

    struct {
        arr(uint32_t) seg;                // Logical seg_ix for edge i -> next(i)
        arr(double) t0, t1;               // Start/end seg_t in [0, 1] for edge i
        arr(enum path_limit_level) limit; // Per flattened edge level (len == seg.len when extruded)
    } edge;

    struct {
        arr(double) s0, s1; // Cumulative arc start/end per logical segment (len == seg_count)
    } seg;

    struct {
        enum path_limit_level level; // Worst ribbon geometry limit across path/wall (ok/warn/over)
        enum path_limit_flags flags; // Bitmask of triggered ribbon limit causes
    } limit;
};

struct map_seg_pos
{
    uint32_t ix;
    double t;
};

struct map_curve_sample
{
    struct pt pos;
    struct pt tan;     // Unit forward tangent
    double arc_s;
    struct map_seg_pos seg;
};


// -----------------------------------------------------------------------------
// lifecycle & bounds
// -----------------------------------------------------------------------------

void map_curve_free(struct map_curve *);
void map_curve_arr_free(map_curve_arr *);
[[nodiscard]] struct map_curve map_curve_clone(const struct map_curve *);
[[nodiscard]] bool map_curve_eq(const struct map_curve *, const struct map_curve *);
[[nodiscard]] bool map_curve_valid(const struct map_curve *);
[[nodiscard]] size_t map_curve_seg_count(const struct map_curve *);
[[nodiscard]] bool map_curve_shift(struct map_curve *, double dx, double dy);
[[nodiscard]] bool map_curve_transform(
        struct map_curve *, struct pt pivot, double d_angle, double scale_factor);
[[nodiscard]] bool map_curve_flip(
        struct map_curve *, struct pt origin, bool flip_x, bool flip_y);
[[nodiscard]] struct map_curve map_curve_reverse(const struct map_curve *);
[[nodiscard]] struct bbox map_curve_ctrl_bounds(const struct map_curve *);


// -----------------------------------------------------------------------------
// flattening & queries
// -----------------------------------------------------------------------------

void map_curve_flat_free(struct map_curve_flat *);
[[nodiscard]] bool map_curve_flatten(
        const struct map_curve *, double tol, struct map_curve_flat *out);
[[nodiscard]] struct bbox map_curve_bounds(const struct map_curve *, double pad);

[[nodiscard]] bool map_curve_fillet_max(
        const struct map_curve *, size_t vert_ix, double *out_r_max, struct pt *out_bisector);

[[nodiscard]] bool map_curve_seg_to_arc(
        const struct map_curve_flat *, uint32_t seg_ix, double seg_t, double *out_s);
[[nodiscard]] bool map_curve_eval_arc(
        const struct map_curve_flat *, double s, struct map_curve_sample *out);
[[nodiscard]] bool map_curve_closest(
        const struct map_curve_flat *, struct pt query,
        struct map_curve_sample *out, double *out_dist_sq);


// -----------------------------------------------------------------------------
// editing
// -----------------------------------------------------------------------------

void map_curve_push(struct map_curve *, struct pt pos);
[[nodiscard]] bool map_curve_set_closed(struct map_curve *, bool closed);
[[nodiscard]] bool map_curve_set_catmull(struct map_curve *, bool catmull_rom);
[[nodiscard]] bool map_curve_insert_vert(
        struct map_curve *, uint32_t seg_ix, double seg_t, size_t *out_vert_ix);
[[nodiscard]] bool map_curve_del_vert(struct map_curve *, size_t vert_ix);
[[nodiscard]] bool map_curve_toggle_smooth(struct map_curve *, size_t vert_ix);
void map_curve_move_vert(struct map_curve *, size_t vert_ix, struct pt pos);
void map_curve_move_handle(
        struct map_curve *, uint32_t seg_ix, uint8_t handle_ix /* 1 or 2 */,
        struct pt pos, bool keep_smooth);
void map_curve_set_fillet(struct map_curve *, size_t vert_ix, double r);
void map_curve_set_bulge(struct map_curve *, uint32_t seg_ix, double bulge);
void map_curve_bend_cubic(
        struct map_curve *, uint32_t seg_ix, double t, struct pt target);
void map_curve_reset_seg(struct map_curve *, uint32_t seg_ix);
