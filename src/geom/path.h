/* path.h
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// path
// -----------------------------------------------------------------------------

struct path
{
    pt_arr pts;
    bool closed;
};

void path_free(struct path *);
void path_clear(struct path *);
[[nodiscard]] struct path path_clone(const struct path *);

void path_push(struct path *, struct pt);
void path_add_pts(struct path *, const struct pt *pts, size_t len);
void path_bulge_to(struct path *, struct pt end, double bulge, double tol);
void path_quad_to(struct path *, struct pt p1, struct pt p2, double tol);
void path_cubic_to(struct path *, struct pt c1, struct pt c2, struct pt p3, double tol);

// Forwards to curve_catmull_rom(). When path was empty and points are emitted,
// sets path->closed = closed to match caller intent.
void path_catmull_rom(
        struct path *, const struct pt *pts, size_t len, bool closed, double tol);

double path_length(const struct path *);
struct bbox path_bounds(const struct path *);


// -----------------------------------------------------------------------------
// extrude
// -----------------------------------------------------------------------------

enum path_join : uint8_t
{
    path_join_miter = 0,
    path_join_bevel,
    path_join_round,
};

enum path_cap : uint8_t
{
    path_cap_butt = 0,
    path_cap_square,
    path_cap_round,
};

enum path_align : uint8_t
{
    path_align_center = 0,
    path_align_left,       // One-sided left (+n_left; outset on CW rings, rises above wall base)
    path_align_right,      // One-sided right (-n_left; inset on CW rings)
};

struct path_extrude_opts
{
    double width;
    double miter_limit;    // <= 0 -> 4.0
    double tol;            // <= 0 -> min(geom_default_tol, width * 0.05)
    double tile_len;       // <= 0 -> width (1:1 aspect ratio)
    enum path_join join;
    enum path_cap cap;
    enum path_align align;
};

void path_extrude(const struct path *, struct mesh *out, struct path_extrude_opts);
