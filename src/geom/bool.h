/* bool.h
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// bool
// -----------------------------------------------------------------------------

enum poly_bool_op : uint8_t
{
    poly_bool_union = 0,
    poly_bool_intersect,
    poly_bool_diff,
    poly_bool_xor,
};

// Martinez-Rueda-Feito quantized sweep-line boolean (supports out == a or out == b).
// Returns false only on non-finite input or split-budget overflow; valid empty
// results (e.g. disjoint intersection) clear out and return true.
[[nodiscard]] bool poly_bool(
        const struct poly *a, const struct poly *b, enum poly_bool_op, struct poly *out);

// Resolves self-intersections and overlapping holes into clean non-crossing rings
// (supports out == in).
[[nodiscard]] bool poly_clean(const struct poly *in, struct poly *out);
