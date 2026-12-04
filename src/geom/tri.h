/* tri.h
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tri
// -----------------------------------------------------------------------------

// Clears out and triangulates all outer/island components with holes.
// Returns true iff at least one valid triangle was produced.
[[nodiscard]] bool poly_triangulate(const struct poly *, struct poly_mesh *out);
