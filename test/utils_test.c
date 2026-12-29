/* utils_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "utils.h"

#include <fcntl.h>
#include <float.h>
#include <math.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void utils_check_rgba_eq(
        struct test_loc loc, struct rgba got, struct rgba exp)
{
    test_scope_push(loc, "got=(%u,%u,%u,%u) exp=(%u,%u,%u,%u)",
                    got.r, got.g, got.b, got.a, exp.r, exp.g, exp.b, exp.a);
    expect_eq(got.r, exp.r);
    expect_eq(got.g, exp.g);
    expect_eq(got.b, exp.b);
    expect_eq(got.a, exp.a);
    test_scope_pop();
}

static void utils_check_no_tmp(struct test_loc loc, const char *dir_path)
{
    test_scope_push(loc, "dir=%s", dir_path);
    locus_cleanup(dir_entry_arr_free) dir_entry_arr entries = {0};
    require(dir_list(make_str_cstr(dir_path),
            (struct dir_list_opts) { .show_hidden = true }, &entries));
    for (size_t i = 0; i < entries.len; ++i) {
        struct str name = strbuf_str(&entries.v[i].name);
        expect(!str_starts_with(name, str_lit(".tmp.")));
        expect(!str_starts_with(name, str_lit(".bak.")));
    }
    test_scope_pop();
}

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
#include "utils/b64_test.c"
#include "utils/bits_test.c"
#include "utils/color_test.c"
#include "utils/config_test.c"
#include "utils/fs_test.c"
#include "utils/hset_test.c"
#include "utils/htable_test.c"
#include "utils/image_test.c"
#include "utils/json_test.c"
#include "utils/rng_test.c"
#include "utils/str_test.c"
#include "utils/token_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(arr),
        test_suite(avl),
        test_suite(b64),
        test_suite(bits),
        test_suite(color),
        test_suite(config),
        test_suite(fs),
        test_suite(hset),
        test_suite(htable),
        test_suite(image),
        test_suite(json),
        test_suite(rng),
        test_suite(str),
        test_suite(token),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
