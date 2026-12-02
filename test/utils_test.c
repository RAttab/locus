/* utils_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "utils.h"

#include <fcntl.h>
#include <float.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void utils_find_colliding_keys(
        uint64_t *out, size_t n, uint64_t mask, uint64_t match, uint64_t seed)
{
    size_t found = 0;
    for (uint64_t k = seed; found < n; ++k) {
        if (!k) continue;
        if ((hash_u64(k) & mask) == match)
            out[found++] = k;
    }
}

static void utils_join_path(
        char *dst, size_t cap, const char *base, const char *sub)
{
    size_t len = path_concat(dst, cap, base, sub);
    expect_eq(len, strlen(dst) + 1);
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "utils/arr_test.c"
#include "utils/bits_test.c"
#include "utils/color_test.c"
#include "utils/config_test.c"
#include "utils/heap_test.c"
#include "utils/hset_test.c"
#include "utils/htable_test.c"
#include "utils/image_test.c"
#include "utils/ring_test.c"
#include "utils/rng_test.c"
#include "utils/save_test.c"
#include "utils/str_test.c"
#include "utils/token_test.c"
#include "utils/vec_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(arr),
        test_suite(bits),
        test_suite(color),
        test_suite(config),
        test_suite(heap),
        test_suite(hset),
        test_suite(htable),
        test_suite(image),
        test_suite(ring),
        test_suite(rng),
        test_suite(save),
        test_suite(str),
        test_suite(token),
        test_suite(vec),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
