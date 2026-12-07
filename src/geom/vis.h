/* vis.h
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// vis
// -----------------------------------------------------------------------------

struct vis_seg { struct pt a, b; };
typedef arr(struct vis_seg) vis_seg_arr;

struct vis_opts
{
    struct bbox bounds; // Required when max_radius <= 0; auto-sized when max_radius > 0
    double max_radius;  // > 0: regular CW polygon enclosure via geom_arc_steps()
    double dir, spread; // spread > 0: cone sweep [dir - spread, dir + spread] closed at origin
    double tol;         // <= 0 -> geom_default_tol (0.25) for max_radius arc steps
};

void vis_seg_add(vis_seg_arr *segs, struct pt a, struct pt b);
void vis_seg_add_path(vis_seg_arr *segs, const struct path *);
void vis_seg_add_poly(vis_seg_arr *segs, const struct poly *);

// Computes CW visibility polygon around origin in Y-down space.
// Handles crossing, shared-endpoint, and collinear segments.
// Returns false on non-finite input, invalid enclosure, or split-budget overflow.
// Produces an empty polygon (out->rings.len == 0, returning true) when the
// representable visibility region collapses to zero area in world coordinates.
[[nodiscard]] bool vis_poly(
        struct pt origin,
        const struct vis_seg *segs, size_t len,
        struct vis_opts opts,
        struct poly *out);
