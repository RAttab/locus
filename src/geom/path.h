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

enum path_end_style : uint8_t
{
    path_end_none = 0,     // Full width & alpha (uses path_extrude_opts.cap)
    path_end_fade,         // Linear alpha ramp 0 -> 1 over taper length (forced butt cap)
    path_end_triangle,     // Linear width pinch 0 -> 1 over taper length (forced butt cap)
};
static_assert(sizeof(enum path_end_style) == 1);

enum path_taper_mode : uint8_t
{
    path_taper_len = 0,    // Explicit world length `len` (<= 0 -> 0.5 * width, i.e., half-width)
    path_taper_last_seg,   // Polyline: first/last chord; map_path resolves logical curve segment arc len
};
static_assert(sizeof(enum path_taper_mode) == 1);

struct path_end_opts
{
    enum path_end_style style;
    enum path_taper_mode mode;
    double len; // Used when mode == path_taper_len; <= 0 -> 0.5 * opts.width
};

enum path_limit_level : uint8_t
{
    path_limit_ok = 0,
    path_limit_warn,       // Near geometric limit (tight bend / approaching miter or overlap limit)
    path_limit_over,       // Over geometric limit (inner clip, miter fallback, or ribbon self-overlap)
};
static_assert(sizeof(enum path_limit_level) == 1);

enum path_limit_flags : uint8_t
{
    path_limit_flag_none        = 0,
    path_limit_flag_tight_inner = 1U << 0, // Inner rail near/over segment budget (R < hw)
    path_limit_flag_miter_limit = 1U << 1, // Miter ratio near/over miter_limit (bevel fallback)
    path_limit_flag_overlap     = 1U << 2, // Non-adjacent ribbon segments overlap or reverse 180 deg
};
static_assert(sizeof(enum path_limit_flags) == 1);

struct path_extrude_diag
{
    enum path_limit_level worst;
    enum path_limit_flags flags;
    // Per input polyline chord enum path_limit_level (cleared & resized by path_extrude).
    // Non-adjacent ribbon overlap check runs for polylines up to 512 segments.
    arr(enum path_limit_level) seg_level;
};

static inline void path_extrude_diag_free(struct path_extrude_diag *d)
{
    if (!d) return;
    arr_free(&d->seg_level);
    *d = (struct path_extrude_diag) {0};
}

struct path_extrude_opts
{
    double width;
    double miter_limit;    // <= 0 -> 4.0
    double tol;            // <= 0 -> min(geom_default_tol, width * 0.05)
    double tile_len;       // <= 0 -> width (1:1 aspect ratio)
    enum path_join join;
    enum path_cap cap;
    enum path_align align;
    bool flip_v;           // Mirrors v in [0, 1] -> [1, 0] across ribbon width (Wall Flip)
    struct path_end_opts start;
    struct path_end_opts end;
    struct path_extrude_diag *diag; // Optional limit diagnostics output (nullptr = disabled)
};

void path_extrude(const struct path *, struct path_extrude_opts, struct mesh *out);
