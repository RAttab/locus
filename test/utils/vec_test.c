/* vec_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct vec_sort_ctx
{
    uint64_t xor_mask;
    bool desc;
    size_t calls;
};


// -----------------------------------------------------------------------------
// typed suites
// -----------------------------------------------------------------------------

#define vecx_name vec16
#define vecx_type uint16_t
#define vecx_max  UINT16_MAX
#include "vecx_test.h"

#define vecx_name vec32
#define vecx_type uint32_t
#define vecx_max  UINT32_MAX
#define vecx_save
#include "vecx_test.h"

#define vecx_name vec64
#define vecx_type uint64_t
#define vecx_max  UINT64_MAX
#define vecx_save
#include "vecx_test.h"


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

#define vec_named_case(_vec, _op) { .name = #_vec "_" #_op, .fn = (_vec##_test_##_op) }

static const struct test_case vec_tests[] = {
    vec_named_case(vec16, alloc_empty),
    vec_named_case(vec16, grow),
    vec_named_case(vec16, append),
    vec_named_case(vec16, clone),
    vec_named_case(vec16, eq),
    vec_named_case(vec16, sort),
    vec_named_case(vec16, sort_fn),
    vec_named_case(vec32, alloc_empty),
    vec_named_case(vec32, grow),
    vec_named_case(vec32, append),
    vec_named_case(vec32, clone),
    vec_named_case(vec32, eq),
    vec_named_case(vec32, sort),
    vec_named_case(vec32, sort_fn),
    vec_named_case(vec32, save_load),
    vec_named_case(vec32, load_corruption),
    vec_named_case(vec64, alloc_empty),
    vec_named_case(vec64, grow),
    vec_named_case(vec64, append),
    vec_named_case(vec64, clone),
    vec_named_case(vec64, eq),
    vec_named_case(vec64, sort),
    vec_named_case(vec64, sort_fn),
    vec_named_case(vec64, save_load),
    vec_named_case(vec64, load_corruption),
};

#undef vec_named_case
