/* test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>


// -----------------------------------------------------------------------------
// state & scope
// -----------------------------------------------------------------------------

constexpr size_t test_scope_cap = 8;
constexpr size_t test_scope_msg_cap = 256;

struct test_scope_frame
{
    struct test_loc loc;
    char msg[test_scope_msg_cap];
};

struct test_state
{
    const char *case_name;
    size_t assertions;
    size_t failures;
    size_t case_failures;
    size_t scope_len;
    struct test_scope_frame scopes[test_scope_cap];
};

static struct test_state test_ctx = {0};

void test_scope_push(struct test_loc loc, const char *fmt, ...)
{
    if (test_ctx.scope_len < test_scope_cap) {
        struct test_scope_frame *frame = &test_ctx.scopes[test_ctx.scope_len];
        frame->loc = loc;

        va_list args;
        va_start(args, fmt);
        vsnprintf(frame->msg, sizeof(frame->msg), fmt, args);
        va_end(args);
    }
    test_ctx.scope_len++;
}

void test_scope_pop(void)
{
    if (test_ctx.scope_len > 0) test_ctx.scope_len--;
}

static void test_print_scopes(void)
{
    size_t n = test_ctx.scope_len < test_scope_cap
        ? test_ctx.scope_len
        : test_scope_cap;

    for (size_t i = n; i > 0; --i) {
        const struct test_scope_frame *f = &test_ctx.scopes[i - 1];
        fprintf(stderr, "    at %s:%u (%s): %s\n",
                f->loc.file, f->loc.line, f->loc.func, f->msg);
    }

    if (test_ctx.scope_len > test_scope_cap) {
        fprintf(stderr, "    ... (%zu more scope(s) truncated)\n",
                test_ctx.scope_len - test_scope_cap);
    }
}

static void test_print_fail_head(struct test_loc loc, const char *kind)
{
    if (test_ctx.case_name) {
        fprintf(stderr, "[FAIL] %s:%u (%s) [%s]: %s\n",
                loc.file, loc.line, loc.func, test_ctx.case_name, kind);
    }
    else {
        fprintf(stderr, "[FAIL] %s:%u (%s): %s\n",
                loc.file, loc.line, loc.func, kind);
    }
}


// -----------------------------------------------------------------------------
// values & comparisons
// -----------------------------------------------------------------------------

enum test_cmp_rel : uint8_t
{
    test_rel_lt = 0,
    test_rel_eq,
    test_rel_gt,
    test_rel_nan,
    test_rel_mismatch,
};

static void test_val_print(struct test_val v)
{
    switch (v.kind)
    {
    case test_val_i64: { fprintf(stderr, "%" PRId64, v.i64); break; }
    case test_val_u64: { fprintf(stderr, "%" PRIu64, v.u64); break; }
    case test_val_f64: { fprintf(stderr, "%.12g", v.f64); break; }
    case test_val_ptr:
    {
        if (v.ptr) fprintf(stderr, "%p", v.ptr);
        else fprintf(stderr, "nullptr");
        break;
    }
    case test_val_bool: { fprintf(stderr, "%s", v.b ? "true" : "false"); break; }
    default: { fprintf(stderr, "<nil>"); break; }
    }
}

static const char *test_cmp_op_str(enum test_cmp_op op)
{
    switch (op)
    {
    case test_op_eq: { return "=="; }
    case test_op_ne: { return "!="; }
    case test_op_lt: { return "<"; }
    case test_op_le: { return "<="; }
    case test_op_gt: { return ">"; }
    case test_op_ge: { return ">="; }
    default: { return "?"; }
    }
}

static enum test_cmp_rel test_cmp_f64_i64(double d, int64_t i)
{
    if (isnan(d)) return test_rel_nan;
    if (d < -9223372036854775808.0) return test_rel_lt;
    if (d >= 9223372036854775808.0) return test_rel_gt;

    double t = trunc(d);
    int64_t ti = (int64_t) t;
    if (ti < i) return test_rel_lt;
    if (ti > i) return test_rel_gt;
    if (d < t) return test_rel_lt;
    if (d > t) return test_rel_gt;
    return test_rel_eq;
}

static enum test_cmp_rel test_cmp_f64_u64(double d, uint64_t u)
{
    if (isnan(d)) return test_rel_nan;
    if (d < 0.0) return test_rel_lt;
    if (d >= 18446744073709551616.0) return test_rel_gt;

    double t = trunc(d);
    uint64_t tu = (uint64_t) t;
    if (tu < u) return test_rel_lt;
    if (tu > u) return test_rel_gt;
    if (d < t) return test_rel_lt;
    if (d > t) return test_rel_gt;
    return test_rel_eq;
}

static enum test_cmp_rel test_cmp_flip(enum test_cmp_rel rel)
{
    if (rel == test_rel_lt) return test_rel_gt;
    if (rel == test_rel_gt) return test_rel_lt;
    return rel;
}

static enum test_cmp_rel test_val_rel(struct test_val a, struct test_val b)
{
    if (a.kind == test_val_i64 && b.kind == test_val_i64)
        return a.i64 < b.i64 ? test_rel_lt : (a.i64 > b.i64 ? test_rel_gt : test_rel_eq);

    if (a.kind == test_val_u64 && b.kind == test_val_u64)
        return a.u64 < b.u64 ? test_rel_lt : (a.u64 > b.u64 ? test_rel_gt : test_rel_eq);

    if (a.kind == test_val_i64 && b.kind == test_val_u64) {
        if (a.i64 < 0) return test_rel_lt;
        uint64_t au = (uint64_t) a.i64;
        return au < b.u64 ? test_rel_lt : (au > b.u64 ? test_rel_gt : test_rel_eq);
    }

    if (a.kind == test_val_u64 && b.kind == test_val_i64) {
        if (b.i64 < 0) return test_rel_gt;
        uint64_t bu = (uint64_t) b.i64;
        return a.u64 < bu ? test_rel_lt : (a.u64 > bu ? test_rel_gt : test_rel_eq);
    }

    if (a.kind == test_val_f64 && b.kind == test_val_f64) {
        if (isnan(a.f64) || isnan(b.f64)) return test_rel_nan;
        return a.f64 < b.f64 ? test_rel_lt : (a.f64 > b.f64 ? test_rel_gt : test_rel_eq);
    }

    if (a.kind == test_val_f64 && b.kind == test_val_i64)
        return test_cmp_f64_i64(a.f64, b.i64);

    if (a.kind == test_val_i64 && b.kind == test_val_f64)
        return test_cmp_flip(test_cmp_f64_i64(b.f64, a.i64));

    if (a.kind == test_val_f64 && b.kind == test_val_u64)
        return test_cmp_f64_u64(a.f64, b.u64);

    if (a.kind == test_val_u64 && b.kind == test_val_f64)
        return test_cmp_flip(test_cmp_f64_u64(b.f64, a.u64));

    if (a.kind == test_val_ptr && b.kind == test_val_ptr) {
        uintptr_t pa = (uintptr_t) a.ptr;
        uintptr_t pb = (uintptr_t) b.ptr;
        return pa < pb ? test_rel_lt : (pa > pb ? test_rel_gt : test_rel_eq);
    }

    if (a.kind == test_val_bool && b.kind == test_val_bool)
        return a.b < b.b ? test_rel_lt : (a.b > b.b ? test_rel_gt : test_rel_eq);

    return test_rel_mismatch;
}

static bool test_val_eval(
        enum test_cmp_op op,
        struct test_val a,
        struct test_val b,
        bool *mismatch)
{
    enum test_cmp_rel rel = test_val_rel(a, b);
    *mismatch = (rel == test_rel_mismatch);
    if (rel == test_rel_mismatch) return false;
    if (rel == test_rel_nan) return op == test_op_ne;

    switch (op)
    {
    case test_op_eq: { return rel == test_rel_eq; }
    case test_op_ne: { return rel != test_rel_eq; }
    case test_op_lt: { return rel == test_rel_lt; }
    case test_op_le: { return rel == test_rel_lt || rel == test_rel_eq; }
    case test_op_gt: { return rel == test_rel_gt; }
    case test_op_ge: { return rel == test_rel_gt || rel == test_rel_eq; }
    default: { return false; }
    }
}


// -----------------------------------------------------------------------------
// assertion helpers
// -----------------------------------------------------------------------------

bool test_record_bool(struct test_loc loc, bool cond, const char *expr)
{
    test_ctx.assertions++;
    if (likely(cond)) return true;

    test_ctx.failures++;
    test_ctx.case_failures++;
    test_print_fail_head(loc, expr);
    test_print_scopes();
    return false;
}

bool test_record_bool_f(
        struct test_loc loc,
        bool cond,
        const char *expr,
        const char *fmt, ...)
{
    test_ctx.assertions++;
    if (likely(cond)) return true;

    test_ctx.failures++;
    test_ctx.case_failures++;
    test_print_fail_head(loc, expr);

    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "  note: ");
    vfprintf(stderr, fmt, args);
    fprintf(stderr, "\n");
    va_end(args);

    test_print_scopes();
    return false;
}

static void test_fail_cmp_diag(
        struct test_loc loc,
        enum test_cmp_op op,
        struct test_val got,
        struct test_val exp,
        const char *got_expr,
        const char *exp_expr,
        bool mismatch)
{
    test_ctx.failures++;
    test_ctx.case_failures++;

    if (test_ctx.case_name) {
        fprintf(stderr, "[FAIL] %s:%u (%s) [%s]: %s %s %s%s\n",
                loc.file, loc.line, loc.func, test_ctx.case_name,
                got_expr, test_cmp_op_str(op), exp_expr,
                mismatch ? " (type mismatch)" : "");
    }
    else {
        fprintf(stderr, "[FAIL] %s:%u (%s): %s %s %s%s\n",
                loc.file, loc.line, loc.func,
                got_expr, test_cmp_op_str(op), exp_expr,
                mismatch ? " (type mismatch)" : "");
    }

    fprintf(stderr, "  got:  ");
    test_val_print(got);
    fprintf(stderr, "\n  exp:  ");
    test_val_print(exp);
    fprintf(stderr, "\n");
}

bool test_record_cmp(
        struct test_loc loc,
        enum test_cmp_op op,
        struct test_val got,
        struct test_val exp,
        const char *got_expr,
        const char *exp_expr)
{
    test_ctx.assertions++;
    bool mismatch = false;
    if (likely(test_val_eval(op, got, exp, &mismatch))) return true;

    test_fail_cmp_diag(loc, op, got, exp, got_expr, exp_expr, mismatch);
    test_print_scopes();
    return false;
}

bool test_record_cmp_f(
        struct test_loc loc,
        enum test_cmp_op op,
        struct test_val got,
        struct test_val exp,
        const char *got_expr,
        const char *exp_expr,
        const char *fmt, ...)
{
    test_ctx.assertions++;
    bool mismatch = false;
    if (likely(test_val_eval(op, got, exp, &mismatch))) return true;

    test_fail_cmp_diag(loc, op, got, exp, got_expr, exp_expr, mismatch);

    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "  note: ");
    vfprintf(stderr, fmt, args);
    fprintf(stderr, "\n");
    va_end(args);

    test_print_scopes();
    return false;
}

static void test_fail_near_diag(
        struct test_loc loc,
        double got,
        double exp,
        double eps,
        const char *got_expr,
        const char *exp_expr)
{
    test_ctx.failures++;
    test_ctx.case_failures++;

    if (test_ctx.case_name) {
        fprintf(stderr, "[FAIL] %s:%u (%s) [%s]: |%s - %s| <= %.12g\n",
                loc.file, loc.line, loc.func, test_ctx.case_name,
                got_expr, exp_expr, eps);
    }
    else {
        fprintf(stderr, "[FAIL] %s:%u (%s): |%s - %s| <= %.12g\n",
                loc.file, loc.line, loc.func,
                got_expr, exp_expr, eps);
    }

    fprintf(stderr, "  got:  %.12g\n  exp:  %.12g\n  diff: %.12g\n  eps:  %.12g\n",
            got, exp, fabs(got - exp), eps);
}

bool test_record_near(
        struct test_loc loc,
        double got,
        double exp,
        double eps,
        const char *got_expr,
        const char *exp_expr)
{
    test_ctx.assertions++;
    bool ok = (eps >= 0.0) && (got == exp || fabs(got - exp) <= eps);
    if (likely(ok)) return true;

    test_fail_near_diag(loc, got, exp, eps, got_expr, exp_expr);
    test_print_scopes();
    return false;
}

bool test_record_near_f(
        struct test_loc loc,
        double got,
        double exp,
        double eps,
        const char *got_expr,
        const char *exp_expr,
        const char *fmt, ...)
{
    test_ctx.assertions++;
    bool ok = (eps >= 0.0) && (got == exp || fabs(got - exp) <= eps);
    if (likely(ok)) return true;

    test_fail_near_diag(loc, got, exp, eps, got_expr, exp_expr);

    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "  note: ");
    vfprintf(stderr, fmt, args);
    fprintf(stderr, "\n");
    va_end(args);

    test_print_scopes();
    return false;
}

bool test_record_null(
        struct test_loc loc,
        const void *ptr,
        const char *expr,
        bool want_null)
{
    test_ctx.assertions++;
    bool ok = want_null ? (ptr == nullptr) : (ptr != nullptr);
    if (likely(ok)) return true;

    test_ctx.failures++;
    test_ctx.case_failures++;
    test_print_fail_head(loc, want_null ? "expect_null" : "expect_not_null");
    fprintf(stderr, "  expr: %s\n  got:  ", expr);
    if (ptr) fprintf(stderr, "%p\n", ptr);
    else fprintf(stderr, "nullptr\n");
    fprintf(stderr, "  exp:  %s\n", want_null ? "nullptr" : "non-null");
    test_print_scopes();
    return false;
}

static void test_fail_str_diag(
        struct test_loc loc,
        const char *got,
        const char *exp,
        const char *got_expr,
        const char *exp_expr)
{
    test_ctx.failures++;
    test_ctx.case_failures++;

    if (test_ctx.case_name) {
        fprintf(stderr, "[FAIL] %s:%u (%s) [%s]: %s == %s\n",
                loc.file, loc.line, loc.func, test_ctx.case_name,
                got_expr, exp_expr);
    }
    else {
        fprintf(stderr, "[FAIL] %s:%u (%s): %s == %s\n",
                loc.file, loc.line, loc.func, got_expr, exp_expr);
    }

    if (got) fprintf(stderr, "  got:  \"%s\"\n", got);
    else fprintf(stderr, "  got:  nullptr\n");

    if (exp) fprintf(stderr, "  exp:  \"%s\"\n", exp);
    else fprintf(stderr, "  exp:  nullptr\n");
}

static bool test_str_eq_raw(const char *got, const char *exp)
{
    if (!got && !exp) return true;
    if (!got || !exp) return false;
    return strcmp(got, exp) == 0;
}

bool test_record_str_eq(
        struct test_loc loc,
        const char *got,
        const char *exp,
        const char *got_expr,
        const char *exp_expr)
{
    test_ctx.assertions++;
    if (likely(test_str_eq_raw(got, exp))) return true;

    test_fail_str_diag(loc, got, exp, got_expr, exp_expr);
    test_print_scopes();
    return false;
}

bool test_record_str_eq_f(
        struct test_loc loc,
        const char *got,
        const char *exp,
        const char *got_expr,
        const char *exp_expr,
        const char *fmt, ...)
{
    test_ctx.assertions++;
    if (likely(test_str_eq_raw(got, exp))) return true;

    test_fail_str_diag(loc, got, exp, got_expr, exp_expr);

    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "  note: ");
    vfprintf(stderr, fmt, args);
    fprintf(stderr, "\n");
    va_end(args);

    test_print_scopes();
    return false;
}

static void test_print_mem_slice(
        const char *label,
        const uint8_t *buf,
        size_t off,
        size_t len)
{
    size_t start = off >= 4 ? off - 4 : 0;
    size_t end = start + 12 < len ? start + 12 : len;

    fprintf(stderr, "  %s: ", label);
    if (start > 0) fprintf(stderr, "... ");
    for (size_t i = start; i < end; ++i) {
        if (i == off) fprintf(stderr, "[%02x] ", buf[i]);
        else fprintf(stderr, "%02x ", buf[i]);
    }
    if (end < len) fprintf(stderr, "...");
    fprintf(stderr, "\n");
}

static bool test_mem_find_diff(
        const void *got,
        const void *exp,
        size_t len,
        size_t *off)
{
    if (len == 0 || got == exp) return true;
    if (!got || !exp) { *off = 0; return false; }

    const uint8_t *a = got;
    const uint8_t *b = exp;
    for (size_t i = 0; i < len; ++i) {
        if (a[i] != b[i]) {
            *off = i;
            return false;
        }
    }
    return true;
}

static void test_fail_mem_diag(
        struct test_loc loc,
        const void *got,
        const void *exp,
        size_t len,
        size_t off,
        const char *got_expr,
        const char *exp_expr)
{
    test_ctx.failures++;
    test_ctx.case_failures++;

    if (test_ctx.case_name) {
        fprintf(stderr, "[FAIL] %s:%u (%s) [%s]: mem_eq(%s, %s, %zu)\n",
                loc.file, loc.line, loc.func, test_ctx.case_name,
                got_expr, exp_expr, len);
    }
    else {
        fprintf(stderr, "[FAIL] %s:%u (%s): mem_eq(%s, %s, %zu)\n",
                loc.file, loc.line, loc.func, got_expr, exp_expr, len);
    }

    if (!got || !exp) {
        fprintf(stderr, "  got:  %s\n", got ? "non-null" : "nullptr");
        fprintf(stderr, "  exp:  %s\n", exp ? "non-null" : "nullptr");
        return;
    }

    const uint8_t *a = got;
    const uint8_t *b = exp;
    fprintf(stderr, "  at:   offset %zu / %zu (got=0x%02x, exp=0x%02x)\n",
            off, len, a[off], b[off]);
    test_print_mem_slice("got", a, off, len);
    test_print_mem_slice("exp", b, off, len);
}

bool test_record_mem_eq(
        struct test_loc loc,
        const void *got,
        const void *exp,
        size_t len,
        const char *got_expr,
        const char *exp_expr)
{
    test_ctx.assertions++;
    size_t off = 0;
    if (likely(test_mem_find_diff(got, exp, len, &off))) return true;

    test_fail_mem_diag(loc, got, exp, len, off, got_expr, exp_expr);
    test_print_scopes();
    return false;
}

bool test_record_mem_eq_f(
        struct test_loc loc,
        const void *got,
        const void *exp,
        size_t len,
        const char *got_expr,
        const char *exp_expr,
        const char *fmt, ...)
{
    test_ctx.assertions++;
    size_t off = 0;
    if (likely(test_mem_find_diff(got, exp, len, &off))) return true;

    test_fail_mem_diag(loc, got, exp, len, off, got_expr, exp_expr);

    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "  note: ");
    vfprintf(stderr, fmt, args);
    fprintf(stderr, "\n");
    va_end(args);

    test_print_scopes();
    return false;
}

bool test_record_fail(struct test_loc loc, const char *fmt, ...)
{
    test_ctx.assertions++;
    test_ctx.failures++;
    test_ctx.case_failures++;

    if (test_ctx.case_name) {
        fprintf(stderr, "[FAIL] %s:%u (%s) [%s]: ",
                loc.file, loc.line, loc.func, test_ctx.case_name);
    }
    else {
        fprintf(stderr, "[FAIL] %s:%u (%s): ",
                loc.file, loc.line, loc.func);
    }

    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    fprintf(stderr, "\n");
    va_end(args);

    test_print_scopes();
    return false;
}


// -----------------------------------------------------------------------------
// runner
// -----------------------------------------------------------------------------

struct test_filter
{
    bool exact;
    const char *pat;
};

static bool test_case_matches(
        const char *name,
        const struct test_filter *filters,
        size_t filters_len)
{
    if (filters_len == 0) return true;

    for (size_t i = 0; i < filters_len; ++i) {
        if (filters[i].exact) {
            if (strcmp(name, filters[i].pat) == 0) return true;
        }
        else {
            if (strstr(name, filters[i].pat) != nullptr) return true;
        }
    }
    return false;
}

static void test_print_usage(const char *prog)
{
    printf("Usage: %s [options] [pattern...]\n"
           "  -l, --list           List test cases and exit\n"
           "  -k <pattern>         Run cases whose name contains <pattern>\n"
           "  -x, --exact <name>   Run cases matching <name> exactly\n"
           "  -h, --help           Show this help message\n",
           prog ? prog : "test");
}

static bool test_filter_push(
        struct test_filter *filters,
        size_t *len,
        size_t cap,
        bool exact,
        const char *pat)
{
    if (*len >= cap) {
        fprintf(stderr, "error: too many filters (max %zu)\n", cap);
        return false;
    }

    filters[(*len)++] = (struct test_filter) { .exact = exact, .pat = pat };
    return true;
}

int test_main(
        int argc,
        char **argv,
        const struct test_case *cases,
        size_t len)
{
    constexpr size_t test_filter_cap = 64;
    struct test_filter filters[test_filter_cap] = {0};
    size_t filters_len = 0;
    bool list_only = false;

    static const struct option longopts[] = {
        { .val = 'h', .name = "help",  .has_arg = no_argument },
        { .val = 'l', .name = "list",  .has_arg = no_argument },
        { .val = 'x', .name = "exact", .has_arg = required_argument },
        {0},
    };

    optind = 1;
    int opt = 0;
    while ((opt = getopt_long(argc, argv, "hlk:x:", longopts, nullptr)) != -1) {
        switch (opt)
        {
        case 'h': { test_print_usage(argc > 0 ? argv[0] : nullptr); return 0; }
        case 'l': { list_only = true; break; }
        case 'k': {
            if (!test_filter_push(filters, &filters_len, test_filter_cap, false, optarg))
                return 2;
            break;
        }
        case 'x': {
            if (!test_filter_push(filters, &filters_len, test_filter_cap, true, optarg))
                return 2;
            break;
        }
        case '?':
        default: { return 2; }
        }
    }

    for (int i = optind; i < argc; ++i) {
        if (!test_filter_push(filters, &filters_len, test_filter_cap, false, argv[i]))
            return 2;
    }

    size_t matched = 0;
    for (size_t i = 0; i < len; ++i) {
        if (test_case_matches(cases[i].name, filters, filters_len))
            matched++;
    }

    if (matched == 0 && (filters_len > 0 || !list_only)) {
        if (filters_len > 0) {
            fprintf(stderr, "error: no test cases matched filter\n");
            return 2;
        }
        return 0;
    }

    if (list_only) {
        for (size_t i = 0; i < len; ++i) {
            if (test_case_matches(cases[i].name, filters, filters_len))
                printf("%s\n", cases[i].name);
        }
        return 0;
    }

    test_ctx = (struct test_state) {0};
    size_t cases_run = 0;
    size_t cases_failed = 0;

    for (size_t i = 0; i < len; ++i) {
        if (!test_case_matches(cases[i].name, filters, filters_len))
            continue;

        test_ctx.case_name = cases[i].name;
        test_ctx.case_failures = 0;
        test_ctx.scope_len = 0;

        cases[i].fn();

        test_ctx.scope_len = 0;
        test_ctx.case_name = nullptr;

        cases_run++;
        if (test_ctx.case_failures > 0) cases_failed++;
    }

    if (test_ctx.failures > 0) {
        fprintf(stderr, "[SUMMARY] %zu/%zu cases failed (%zu/%zu assertions failed)\n",
                cases_failed, cases_run, test_ctx.failures, test_ctx.assertions);
        return 1;
    }

    return 0;
}
