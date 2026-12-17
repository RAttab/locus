/* common.c
   Rémi Attab (remi.attab@gmail.com), 17 Sep 2022
   FreeBSD-style copyright and disclaimer apply
*/

#include "common.h"


// -----------------------------------------------------------------------------
// endian
// -----------------------------------------------------------------------------

extern uint32_t read_u32_le(const void *);
extern uint64_t read_u64_le(const void *);
extern uint32_t read_u32_be(const void *);
extern uint64_t read_u64_be(const void *);


// -----------------------------------------------------------------------------
// float
// -----------------------------------------------------------------------------

extern bool f32_is_pos(float);
extern bool f64_is_pos(double);
extern float f32_finite_or(float, float);
extern double f64_finite_or(double, double);
extern float f32_pos_or(float, float);
extern double f64_pos_or(double, double);
extern bool f64_all_finite_n(const double *, size_t);


// -----------------------------------------------------------------------------
// alloc
// -----------------------------------------------------------------------------

extern void mem_free(void *);
extern void *mem_alloc(size_t);
extern void *mem_realloc(void *, size_t, size_t);
extern void *mem_array_alloc(size_t, size_t);
extern void *mem_array_realloc(void *, size_t, size_t, size_t);
extern void *mem_struct_alloc(size_t, size_t, size_t);
extern void *mem_struct_realloc(void *, size_t, size_t, size_t, size_t);
