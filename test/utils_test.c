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
// avl instantiations
// -----------------------------------------------------------------------------

struct avl_u64_ctx
{
    bool desc;
};

static inline int avl_u64_cmp(
        const uint64_t *a, const uint64_t *b, const struct avl_u64_ctx *ctx)
{
    int c = (*a < *b) ? -1 : ((*a > *b) ? 1 : 0);
    return (ctx && ctx->desc) ? -c : c;
}

#define avlx_name avl_u64
#define avlx_type uint64_t
#define avlx_ctx const struct avl_u64_ctx *
#define avlx_cmp(a, b, ctx) avl_u64_cmp((a), (b), (ctx))
#include "utils/avlx.h"

struct avl_aug_val
{
    int64_t key;
    int64_t weight;
    int64_t sub_sum;
    uint32_t sub_count;
    uint32_t seq;
};

static inline int avl_aug_cmp(
        const struct avl_aug_val *a, const struct avl_aug_val *b, int64_t)
{
    if (a->key != b->key) return (a->key < b->key) ? -1 : 1;
    return 0;
}

#define avlx_name avl_aug
#define avlx_type struct avl_aug_val
#define avlx_ctx int64_t
#define avlx_cmp(a, b, ctx) avl_aug_cmp((a), (b), (ctx))
#define avlx_aug(n, l, r)                                                    \
    do {                                                                     \
        (n)->val.sub_sum = (n)->val.weight                                   \
            + ((l) ? (l)->val.sub_sum : 0)                                   \
            + ((r) ? (r)->val.sub_sum : 0);                                  \
        (n)->val.sub_count = 1u                                              \
            + ((l) ? (l)->val.sub_count : 0u)                                \
            + ((r) ? (r)->val.sub_count : 0u);                               \
    } while (false)
#include "utils/avlx.h"


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "utils/arr_test.c"
#include "utils/avl_test.c"
#include "utils/bits_test.c"
#include "utils/color_test.c"
#include "utils/config_test.c"
#include "utils/heap_test.c"
#include "utils/hset_test.c"
#include "utils/htable_test.c"
#include "utils/image_test.c"
#include "utils/ring_test.c"
#include "utils/rng_test.c"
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
        test_suite(avl),
        test_suite(bits),
        test_suite(color),
        test_suite(config),
        test_suite(heap),
        test_suite(hset),
        test_suite(htable),
        test_suite(image),
        test_suite(ring),
        test_suite(rng),
        test_suite(str),
        test_suite(token),
        test_suite(vec),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
