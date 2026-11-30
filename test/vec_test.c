/* vec_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"
#include "utils/vec.h"
#include "utils/save.h"
#include "utils/rng.h"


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
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_case tests[] = {
        test_case(check_vec16_empty_and_zero_cap),
        test_case(check_vec16_grow_and_append),
        test_case(check_vec16_copy_and_eq),
        test_case(check_vec16_sort),
        test_case(check_vec32_empty_and_zero_cap),
        test_case(check_vec32_grow_and_append),
        test_case(check_vec32_copy_and_eq),
        test_case(check_vec32_sort),
        test_case(check_vec32_save_load),
        test_case(check_vec64_empty_and_zero_cap),
        test_case(check_vec64_grow_and_append),
        test_case(check_vec64_copy_and_eq),
        test_case(check_vec64_sort),
        test_case(check_vec64_save_load),
    };

    return test_main(argc, argv, tests, array_len(tests));
}
