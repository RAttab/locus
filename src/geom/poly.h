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
    pt2_arr verts;
    arr(struct poly_ring) rings;
};

struct poly_mesh
{
    pt2_arr verts;
    arr(uint32_t) elems;
};

void poly_free(struct poly *);
void poly_clear(struct poly *);
[[nodiscard]] struct poly poly_clone(const struct poly *);

void poly_mesh_free(struct poly_mesh *);
void poly_mesh_clear(struct poly_mesh *);


// -----------------------------------------------------------------------------
// builders
// -----------------------------------------------------------------------------

uint32_t poly_begin_ring(struct poly *, enum poly_ring_role);
void poly_push(struct poly *, struct pt2);
void poly_bulge_to(struct poly *, struct pt2 end, double bulge, double tol);
void poly_quad_to(struct poly *, struct pt2 p1, struct pt2 p2, double tol);
void poly_cubic_to(struct poly *, struct pt2 c1, struct pt2 c2, struct pt2 p3, double tol);
void poly_catmull_rom(
        struct poly *, const struct pt2 *pts, size_t len, bool closed, double tol);

void poly_add_ring(
        struct poly *, const struct pt2 *pts, size_t len, enum poly_ring_role);
void poly_add_path(struct poly *, const struct path *, enum poly_ring_role);
void poly_add_rect(
        struct poly *, double x, double y, double w, double h, enum poly_ring_role);
void poly_add_ellipse(
        struct poly *,
        struct pt2 center, double rx, double ry, double angle, double tol,
        enum poly_ring_role);


// -----------------------------------------------------------------------------
// queries
// -----------------------------------------------------------------------------

double poly_ring_signed_area(const struct poly *, uint32_t ring_idx); // > 0 CW in Y-down
double poly_signed_area(const struct poly *);
double poly_area(const struct poly *); // Positive filled area with holes subtracted
struct rect2 poly_bounds(const struct poly *);
bool poly_contains(const struct poly *, struct pt2);

// Strokes all resolved outer (CW) & hole (CCW) rings as closed loops into out.
void poly_extrude_rings(
        const struct poly *, struct path_mesh *out, struct path_extrude_opts);
