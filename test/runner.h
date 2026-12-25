/* runner.h
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// runner
// -----------------------------------------------------------------------------

struct test_runner_state
{
    const char *prog;
    const char *case_name;
};

bool test_failed(void);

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
    bool opt_in; // Skipped unless explicitly selected via -s / -k / -x / pattern
};

#define test_suite(suite_name)                      \
    {                                               \
        .name = #suite_name,                        \
        .cases = (suite_name##_tests),              \
        .len = array_len(suite_name##_tests),       \
    }

#define test_opt_in_suite(suite_name)               \
    {                                               \
        .name = #suite_name,                        \
        .cases = (suite_name##_tests),              \
        .len = array_len(suite_name##_tests),       \
        .opt_in = true,                             \
    }

int test_main(
        int argc,
        char **argv,
        const struct test_suite *suites,
        size_t len);
