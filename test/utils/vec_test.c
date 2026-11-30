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

static const struct test_case vec_tests[] = {
    test_case(vec16_empty_and_zero_cap),
    test_case(vec16_grow_and_append),
    test_case(vec16_clone_and_eq),
    test_case(vec16_sort_ops),
    test_case(vec32_empty_and_zero_cap),
    test_case(vec32_grow_and_append),
    test_case(vec32_clone_and_eq),
    test_case(vec32_sort_ops),
    test_case(vec32_save_load),
    test_case(vec64_empty_and_zero_cap),
    test_case(vec64_grow_and_append),
    test_case(vec64_clone_and_eq),
    test_case(vec64_sort_ops),
    test_case(vec64_save_load),
};
