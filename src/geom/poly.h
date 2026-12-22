/* poly.h
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// poly
// -----------------------------------------------------------------------------

enum poly_ring_role : uint8_t
{
    poly_ring_auto = 0,    // Resolved via even-odd nesting depth
    poly_ring_outer,
    poly_ring_hole,
};

struct poly_ring
{
    uint32_t off, len;
    enum poly_ring_role role;
};

struct poly
{
    pt_arr verts;
    arr(struct poly_ring) rings;
};

constexpr uint32_t poly_ring_nil = UINT32_MAX;

struct poly_ring_meta
{
    struct bbox bounds;
    struct pt interior;
    double signed_area; // > 0 CW (outer), < 0 CCW (hole) in Y-down
    uint32_t parent;    // Smallest-area enclosing outer ring index, or poly_ring_nil
    uint32_t depth;     // Even-odd nesting depth (0 = outer, 1 = hole, 2 = island-in-hole)
    bool valid;
    bool is_hole;
};
typedef arr(struct poly_ring_meta) poly_ring_meta_arr;

void poly_free(struct poly *);
void poly_clear(struct poly *);
[[nodiscard]] struct poly poly_clone(const struct poly *);
void poly_classify(const struct poly *, poly_ring_meta_arr *out);


// -----------------------------------------------------------------------------
// builders
// -----------------------------------------------------------------------------

uint32_t poly_begin_ring(struct poly *, enum poly_ring_role);
void poly_push(struct poly *, struct pt);
void poly_bulge_to(struct poly *, struct pt end, double bulge, double tol);
void poly_quad_to(struct poly *, struct pt p1, struct pt p2, double tol);
void poly_cubic_to(struct poly *, struct pt c1, struct pt c2, struct pt p3, double tol);
void poly_catmull_rom(
        struct poly *, const struct pt *pts, size_t len, bool closed, double tol);

void poly_add_ring(
        struct poly *, const struct pt *pts, size_t len, enum poly_ring_role);
void poly_add_path(struct poly *, const struct path *, enum poly_ring_role);
void poly_add_rect(
        struct poly *, double x, double y, double w, double h, enum poly_ring_role);
void poly_add_ellipse(
        struct poly *,
        struct pt center, double rx, double ry, double angle, double tol,
        enum poly_ring_role);


// -----------------------------------------------------------------------------
// queries
// -----------------------------------------------------------------------------

double poly_ring_signed_area(const struct poly *, uint32_t ring_idx); // > 0 CW in Y-down
double poly_signed_area(const struct poly *);
// Positive filled area with holes subtracted. Explicit outer/hole roles run in
// O(V); poly_ring_auto rings run uncached O(R^2) nesting classification.
double poly_area(const struct poly *);
struct bbox poly_bounds(const struct poly *);
bool poly_contains(const struct poly *, struct pt);

// Strokes all resolved outer (CW) & hole (CCW) rings as closed loops into out.
void poly_extrude_rings(
        const struct poly *, struct path_extrude_opts, struct mesh *out);

// Clears out and triangulates all outer/island components with holes.
// Returns true iff at least one valid triangle was produced.
[[nodiscard]] bool poly_triangulate(const struct poly *, struct mesh *out);
