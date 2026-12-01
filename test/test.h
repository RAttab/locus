/* test.h
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

#include "common.h"
#include <limits.h>


// -----------------------------------------------------------------------------
// location & scope
// -----------------------------------------------------------------------------

struct test_loc
{
    const char *file;
    uint32_t line;
    const char *func;
};

#define test_loc_here() ((struct test_loc) { __FILE__, __LINE__, __func__ })

[[gnu::format(printf, 2, 3)]]
void test_scope_push(struct test_loc loc, const char *fmt, ...);
void test_scope_pop(void);

#define test_scope_impl(once, fmt, ...)                                 \
    for (bool once = (test_scope_push(test_loc_here(), fmt __VA_OPT__(,) __VA_ARGS__), true); \
         once;                                                          \
         once = false, test_scope_pop())

#define test_scope(fmt, ...) \
    test_scope_impl(locus_unique(scope), fmt __VA_OPT__(,) __VA_ARGS__)


// -----------------------------------------------------------------------------
// values & comparisons
// -----------------------------------------------------------------------------

enum test_val_kind : uint8_t
{
    test_val_nil = 0,
    test_val_i64,
    test_val_u64,
    test_val_f64,
    test_val_ptr,
    test_val_bool,
};

struct test_val
{
    enum test_val_kind kind;
    union
    {
        int64_t i64;
        uint64_t u64;
        double f64;
        const void *ptr;
        bool b;
    };
};

static inline struct test_val test_val_make_i64(int64_t v)
{
    return (struct test_val) { .kind = test_val_i64, .i64 = v };
}

static inline struct test_val test_val_make_u64(uint64_t v)
{
    return (struct test_val) { .kind = test_val_u64, .u64 = v };
}

static inline struct test_val test_val_make_f64(double v)
{
    return (struct test_val) { .kind = test_val_f64, .f64 = v };
}

static inline struct test_val test_val_make_ptr(const void *v)
{
    return (struct test_val) { .kind = test_val_ptr, .ptr = v };
}

static inline struct test_val test_val_make_bool(bool v)
{
    return (struct test_val) { .kind = test_val_bool, .b = v };
}

#define test_val_norm(x)                                \
    _Generic((x),                                       \
        typeof(nullptr): (const void *) 1,              \
        void *: (void *) 1,                             \
        const void *: (const void *) 1,                 \
        char *: (char *) 1,                             \
        const char *: (const char *) 1,                 \
        char: (char) 1,                                 \
        signed char: (signed char) 1,                   \
        short: (short) 1,                               \
        int: (int) 1,                                   \
        long: (long) 1,                                 \
        long long: (long long) 1,                       \
        unsigned char: (unsigned char) 1,               \
        unsigned short: (unsigned short) 1,             \
        unsigned int: (unsigned int) 1,                 \
        unsigned long: (unsigned long) 1,               \
        unsigned long long: (unsigned long long) 1,     \
        float: (float) 1,                               \
        double: (double) 1,                             \
        long double: (long double) 1,                   \
        default: (x))

#define test_val_from(x)                                        \
    _Generic((x),                                               \
        bool: test_val_make_bool,                               \
        typeof(nullptr): test_val_make_ptr,                     \
        default: _Generic((0 ? test_val_norm(x) : (1 - 1)),     \
            char: test_val_make_i64,                            \
            signed char: test_val_make_i64,                     \
            short: test_val_make_i64,                           \
            int: test_val_make_i64,                             \
            long: test_val_make_i64,                            \
            long long: test_val_make_i64,                       \
            unsigned char: test_val_make_u64,                   \
            unsigned short: test_val_make_u64,                  \
            unsigned int: test_val_make_u64,                    \
            unsigned long: test_val_make_u64,                   \
            unsigned long long: test_val_make_u64,              \
            float: test_val_make_f64,                           \
            double: test_val_make_f64,                          \
            long double: test_val_make_f64,                     \
            default: test_val_make_ptr))(x)

enum test_cmp_op : uint8_t
{
    test_op_eq = 0,
    test_op_ne,
    test_op_lt,
    test_op_le,
    test_op_gt,
    test_op_ge,
};


// -----------------------------------------------------------------------------
// assertions
// -----------------------------------------------------------------------------

bool test_record_bool(struct test_loc loc, bool cond, const char *expr);

[[gnu::format(printf, 4, 5)]]
bool test_record_bool_f(
        struct test_loc loc,
        bool cond,
        const char *expr,
        const char *fmt, ...);

bool test_record_cmp(
        struct test_loc loc,
        enum test_cmp_op op,
        struct test_val got,
        struct test_val exp,
        const char *got_expr,
        const char *exp_expr);

[[gnu::format(printf, 7, 8)]]
bool test_record_cmp_f(
        struct test_loc loc,
        enum test_cmp_op op,
        struct test_val got,
        struct test_val exp,
        const char *got_expr,
        const char *exp_expr,
        const char *fmt, ...);

bool test_record_near(
        struct test_loc loc,
        double got,
        double exp,
        double eps,
        const char *got_expr,
        const char *exp_expr);

[[gnu::format(printf, 7, 8)]]
bool test_record_near_f(
        struct test_loc loc,
        double got,
        double exp,
        double eps,
        const char *got_expr,
        const char *exp_expr,
        const char *fmt, ...);

bool test_record_null(
        struct test_loc loc,
        const void *ptr,
        const char *expr,
        bool want_null);

bool test_record_str_eq(
        struct test_loc loc,
        const char *got,
        const char *exp,
        const char *got_expr,
        const char *exp_expr);

[[gnu::format(printf, 6, 7)]]
bool test_record_str_eq_f(
        struct test_loc loc,
        const char *got,
        const char *exp,
        const char *got_expr,
        const char *exp_expr,
        const char *fmt, ...);

bool test_record_mem_eq(
        struct test_loc loc,
        const void *got,
        const void *exp,
        size_t len,
        const char *got_expr,
        const char *exp_expr);

[[gnu::format(printf, 7, 8)]]
bool test_record_mem_eq_f(
        struct test_loc loc,
        const void *got,
        const void *exp,
        size_t len,
        const char *got_expr,
        const char *exp_expr,
        const char *fmt, ...);

[[gnu::format(printf, 2, 3)]]
bool test_record_fail(struct test_loc loc, const char *fmt, ...);

#define expect(cond) \
    test_record_bool(test_loc_here(), (bool) (cond), #cond)

#define expect_f(cond, fmt, ...)                                        \
    test_record_bool_f(test_loc_here(), (bool) (cond), #cond,           \
                       fmt __VA_OPT__(,) __VA_ARGS__)

#define test_cmp_m(op, got, exp)                                        \
    test_record_cmp(test_loc_here(), (op),                              \
                    test_val_from(got), test_val_from(exp), #got, #exp)

#define test_cmp_mf(op, got, exp, fmt, ...)                             \
    test_record_cmp_f(test_loc_here(), (op),                            \
                      test_val_from(got), test_val_from(exp),           \
                      #got, #exp, fmt __VA_OPT__(,) __VA_ARGS__)

#define expect_eq(got, exp) test_cmp_m(test_op_eq, (got), (exp))
#define expect_ne(got, exp) test_cmp_m(test_op_ne, (got), (exp))
#define expect_lt(got, exp) test_cmp_m(test_op_lt, (got), (exp))
#define expect_le(got, exp) test_cmp_m(test_op_le, (got), (exp))
#define expect_gt(got, exp) test_cmp_m(test_op_gt, (got), (exp))
#define expect_ge(got, exp) test_cmp_m(test_op_ge, (got), (exp))

#define expect_eq_f(got, exp, fmt, ...) \
    test_cmp_mf(test_op_eq, (got), (exp), fmt __VA_OPT__(,) __VA_ARGS__)
#define expect_ne_f(got, exp, fmt, ...) \
    test_cmp_mf(test_op_ne, (got), (exp), fmt __VA_OPT__(,) __VA_ARGS__)
#define expect_lt_f(got, exp, fmt, ...) \
    test_cmp_mf(test_op_lt, (got), (exp), fmt __VA_OPT__(,) __VA_ARGS__)
#define expect_le_f(got, exp, fmt, ...) \
    test_cmp_mf(test_op_le, (got), (exp), fmt __VA_OPT__(,) __VA_ARGS__)
#define expect_gt_f(got, exp, fmt, ...) \
    test_cmp_mf(test_op_gt, (got), (exp), fmt __VA_OPT__(,) __VA_ARGS__)
#define expect_ge_f(got, exp, fmt, ...) \
    test_cmp_mf(test_op_ge, (got), (exp), fmt __VA_OPT__(,) __VA_ARGS__)

#define expect_near(got, exp, eps) \
    test_record_near(test_loc_here(), (double) (got), (double) (exp),   \
                     (double) (eps), #got, #exp)

#define expect_near_f(got, exp, eps, fmt, ...)                          \
    test_record_near_f(test_loc_here(), (double) (got), (double) (exp), \
                       (double) (eps), #got, #exp,                      \
                       fmt __VA_OPT__(,) __VA_ARGS__)

#define expect_null(ptr) \
    test_record_null(test_loc_here(), (ptr), #ptr, true)

#define expect_not_null(ptr) \
    test_record_null(test_loc_here(), (ptr), #ptr, false)

#define expect_str_eq(got, exp) \
    test_record_str_eq(test_loc_here(), (got), (exp), #got, #exp)

#define expect_str_eq_f(got, exp, fmt, ...)                             \
    test_record_str_eq_f(test_loc_here(), (got), (exp), #got, #exp,     \
                         fmt __VA_OPT__(,) __VA_ARGS__)

#define expect_mem_eq(got, exp, len) \
    test_record_mem_eq(test_loc_here(), (got), (exp), (len), #got, #exp)

#define expect_mem_eq_f(got, exp, len, fmt, ...)                        \
    test_record_mem_eq_f(test_loc_here(), (got), (exp), (len),          \
                         #got, #exp, fmt __VA_OPT__(,) __VA_ARGS__)

#define expect_fail(fmt, ...) \
    test_record_fail(test_loc_here(), fmt __VA_OPT__(,) __VA_ARGS__)

#define require(cond) \
    do { if (!expect(cond)) return; } while (false)

#define require_f(cond, fmt, ...)                                       \
    do {                                                                \
        if (!expect_f((cond), fmt __VA_OPT__(,) __VA_ARGS__)) return;   \
    } while (false)

#define require_not_null(ptr) \
    do { if (!expect_not_null(ptr)) return; } while (false)


// -----------------------------------------------------------------------------
// filesystem fixtures
// -----------------------------------------------------------------------------

struct test_tmp_dir
{
    char path[PATH_MAX];
    bool ok;
};

[[nodiscard]] struct test_tmp_dir test_tmp_dir_open(const char *tmpl);
void test_tmp_dir_close(struct test_tmp_dir *dir);
void test_write_file(
        struct test_loc loc,
        const char *path,
        const void *data,
        size_t len);


// -----------------------------------------------------------------------------
// fuzzing
// -----------------------------------------------------------------------------

constexpr uint64_t test_fuzz_default_seed = 0x4c4f43555346555aULL;

struct test_fuzz
{
    struct test_loc loc;
    uint64_t state[4];
    uint64_t root_seed;
    uint64_t case_seed;
    size_t iter;
    size_t iters;
    size_t start_failures;
    struct
    {
        const uint8_t *data;
        size_t len;
        size_t pos;
        bool active;
    } input;
    bool started;
    bool scoped;
    bool closed;
};

[[nodiscard]] struct test_fuzz test_fuzz_open_at(
        struct test_loc loc, size_t default_iters);

#define test_fuzz_open(default_iters) \
    test_fuzz_open_at(test_loc_here(), (default_iters))

bool test_fuzz_next(struct test_fuzz *fz);
void test_fuzz_close(struct test_fuzz *fz);
bool test_failed(void);

bool test_fuzz_input(struct test_fuzz *fz, const uint8_t **data, size_t *len);
bool test_fuzz_eof(const struct test_fuzz *fz);

uint64_t test_fuzz_u64(struct test_fuzz *fz);
uint32_t test_fuzz_u32(struct test_fuzz *fz);
bool test_fuzz_bool(struct test_fuzz *fz);
bool test_fuzz_chance(struct test_fuzz *fz, uint32_t num, uint32_t den);
uint64_t test_fuzz_range(struct test_fuzz *fz, uint64_t min, uint64_t max);
int64_t test_fuzz_irange(struct test_fuzz *fz, int64_t min, int64_t max);
size_t test_fuzz_index(struct test_fuzz *fz, size_t len);
double test_fuzz_f64(struct test_fuzz *fz, double min, double max);
size_t test_fuzz_pick(struct test_fuzz *fz, const uint32_t *weights, size_t len);
uint64_t test_fuzz_edge_u64(struct test_fuzz *fz);
int64_t test_fuzz_edge_i64(struct test_fuzz *fz);
size_t test_fuzz_len(struct test_fuzz *fz, size_t min, size_t max);
void test_fuzz_bytes(struct test_fuzz *fz, void *dst, size_t len);
size_t test_fuzz_ascii(struct test_fuzz *fz, char *dst, size_t cap);
size_t test_fuzz_cstr(
        struct test_fuzz *fz, char *dst, size_t cap, const char *alphabet);
uint32_t test_fuzz_utf8_cp(struct test_fuzz *fz);
size_t test_fuzz_utf8(
        struct test_fuzz *fz, char *dst, size_t cap, bool allow_invalid);
void test_fuzz_shuffle(
        struct test_fuzz *fz, void *arr, size_t count, size_t elem_size);
size_t test_fuzz_mutate(
        struct test_fuzz *fz, uint8_t *buf, size_t len, size_t cap);


// -----------------------------------------------------------------------------
// runner & stderr capture
// -----------------------------------------------------------------------------

size_t test_stderr_read(char *dst, size_t cap);
void test_stderr_clear(void);

typedef void (*test_fn)(void);

struct test_case
{
    const char *name;
    test_fn fn;
    bool fuzz;
};

#define test_case_str(x) #x
#define test_case_fn(x) locus_concat(t_, x)
#define test_case(func) { .name = test_case_str(func), .fn = test_case_fn(func), .fuzz = false }
#define test_fuzz_case(func) { .name = test_case_str(func), .fn = test_case_fn(func), .fuzz = true }

struct test_suite
{
    const char *name;
    const struct test_case *cases;
    size_t len;
};

#define test_suite(suite_name)                      \
    {                                               \
        .name = #suite_name,                        \
        .cases = (suite_name##_tests),              \
        .len = array_len(suite_name##_tests),       \
    }

int test_main(
        int argc,
        char **argv,
        const struct test_suite *suites,
        size_t len);
