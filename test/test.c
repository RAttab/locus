/* test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __AFL_COMPILER
__AFL_FUZZ_INIT();
#endif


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
    const char *prog;
    const char *case_name;
    FILE *out;
    int stderr_fd;
    size_t assertions;
    size_t failures;
    size_t case_failures;
    size_t scope_len;
    struct test_scope_frame scopes[test_scope_cap];

    struct
    {
        uint64_t root_seed;
        size_t iters_override;
        size_t seq;
        const uint8_t *input_data;
        size_t input_len;
        const char *input_path;
        bool has_input;
        bool afl;
        bool afl_init;
    } fuzz;
};

static struct test_state test_ctx = {
    .stderr_fd = -1,
    .fuzz.root_seed = test_fuzz_default_seed,
};

static FILE *test_out(void)
{
    return test_ctx.out ? test_ctx.out : stderr;
}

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
    FILE *out = test_out();
    size_t n = test_ctx.scope_len < test_scope_cap
        ? test_ctx.scope_len
        : test_scope_cap;

    for (size_t i = n; i > 0; --i) {
        const struct test_scope_frame *f = &test_ctx.scopes[i - 1];
        fprintf(out, "    at %s:%u (%s): %s\n",
                f->loc.file, f->loc.line, f->loc.func, f->msg);
    }

    if (test_ctx.scope_len > test_scope_cap) {
        fprintf(out, "    ... (%zu more scope(s) truncated)\n",
                test_ctx.scope_len - test_scope_cap);
    }
}

static void test_fail_finish(void)
{
    test_print_scopes();
    if (test_ctx.fuzz.afl) {
        fflush(test_out());
        abort();
    }
}

static void test_print_fail_head(struct test_loc loc, const char *kind)
{
    FILE *out = test_out();
    if (test_ctx.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: %s\n",
                loc.file, loc.line, loc.func, test_ctx.case_name, kind);
    }
    else {
        fprintf(out, "[FAIL] %s:%u (%s): %s\n",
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
    FILE *out = test_out();
    switch (v.kind)
    {
    case test_val_i64: { fprintf(out, "%" PRId64, v.i64); break; }
    case test_val_u64: { fprintf(out, "%" PRIu64, v.u64); break; }
    case test_val_f64: { fprintf(out, "%.12g", v.f64); break; }
    case test_val_ptr:
    {
        if (v.ptr) fprintf(out, "%p", v.ptr);
        else fprintf(out, "nullptr");
        break;
    }
    case test_val_bool: { fprintf(out, "%s", v.b ? "true" : "false"); break; }
    default: { fprintf(out, "<nil>"); break; }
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
    test_fail_finish();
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
    FILE *out = test_out();
    fprintf(out, "  note: ");
    vfprintf(out, fmt, args);
    fprintf(out, "\n");
    va_end(args);

    test_fail_finish();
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

    FILE *out = test_out();
    if (test_ctx.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: %s %s %s%s\n",
                loc.file, loc.line, loc.func, test_ctx.case_name,
                got_expr, test_cmp_op_str(op), exp_expr,
                mismatch ? " (type mismatch)" : "");
    }
    else {
        fprintf(out, "[FAIL] %s:%u (%s): %s %s %s%s\n",
                loc.file, loc.line, loc.func,
                got_expr, test_cmp_op_str(op), exp_expr,
                mismatch ? " (type mismatch)" : "");
    }

    fprintf(out, "  got:  ");
    test_val_print(got);
    fprintf(out, "\n  exp:  ");
    test_val_print(exp);
    fprintf(out, "\n");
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
    test_fail_finish();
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
    FILE *out = test_out();
    fprintf(out, "  note: ");
    vfprintf(out, fmt, args);
    fprintf(out, "\n");
    va_end(args);

    test_fail_finish();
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

    FILE *out = test_out();
    if (test_ctx.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: |%s - %s| <= %.12g\n",
                loc.file, loc.line, loc.func, test_ctx.case_name,
                got_expr, exp_expr, eps);
    }
    else {
        fprintf(out, "[FAIL] %s:%u (%s): |%s - %s| <= %.12g\n",
                loc.file, loc.line, loc.func,
                got_expr, exp_expr, eps);
    }

    fprintf(out, "  got:  %.12g\n  exp:  %.12g\n  diff: %.12g\n  eps:  %.12g\n",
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
    test_fail_finish();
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
    FILE *out = test_out();
    fprintf(out, "  note: ");
    vfprintf(out, fmt, args);
    fprintf(out, "\n");
    va_end(args);

    test_fail_finish();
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
    FILE *out = test_out();
    fprintf(out, "  expr: %s\n  got:  ", expr);
    if (ptr) fprintf(out, "%p\n", ptr);
    else fprintf(out, "nullptr\n");
    fprintf(out, "  exp:  %s\n", want_null ? "nullptr" : "non-null");
    test_fail_finish();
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

    FILE *out = test_out();
    if (test_ctx.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: %s == %s\n",
                loc.file, loc.line, loc.func, test_ctx.case_name,
                got_expr, exp_expr);
    }
    else {
        fprintf(out, "[FAIL] %s:%u (%s): %s == %s\n",
                loc.file, loc.line, loc.func, got_expr, exp_expr);
    }

    if (got) fprintf(out, "  got:  \"%s\"\n", got);
    else fprintf(out, "  got:  nullptr\n");

    if (exp) fprintf(out, "  exp:  \"%s\"\n", exp);
    else fprintf(out, "  exp:  nullptr\n");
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
    test_fail_finish();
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
    FILE *out = test_out();
    fprintf(out, "  note: ");
    vfprintf(out, fmt, args);
    fprintf(out, "\n");
    va_end(args);

    test_fail_finish();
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

    FILE *out = test_out();
    fprintf(out, "  %s: ", label);
    if (start > 0) fprintf(out, "... ");
    for (size_t i = start; i < end; ++i) {
        if (i == off) fprintf(out, "[%02x] ", buf[i]);
        else fprintf(out, "%02x ", buf[i]);
    }
    if (end < len) fprintf(out, "...");
    fprintf(out, "\n");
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

    FILE *out = test_out();
    if (test_ctx.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: mem_eq(%s, %s, %zu)\n",
                loc.file, loc.line, loc.func, test_ctx.case_name,
                got_expr, exp_expr, len);
    }
    else {
        fprintf(out, "[FAIL] %s:%u (%s): mem_eq(%s, %s, %zu)\n",
                loc.file, loc.line, loc.func, got_expr, exp_expr, len);
    }

    if (!got || !exp) {
        fprintf(out, "  got:  %s\n", got ? "non-null" : "nullptr");
        fprintf(out, "  exp:  %s\n", exp ? "non-null" : "nullptr");
        return;
    }

    const uint8_t *a = got;
    const uint8_t *b = exp;
    fprintf(out, "  at:   offset %zu / %zu (got=0x%02x, exp=0x%02x)\n",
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
    test_fail_finish();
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
    FILE *out = test_out();
    fprintf(out, "  note: ");
    vfprintf(out, fmt, args);
    fprintf(out, "\n");
    va_end(args);

    test_fail_finish();
    return false;
}

bool test_record_fail(struct test_loc loc, const char *fmt, ...)
{
    test_ctx.assertions++;
    test_ctx.failures++;
    test_ctx.case_failures++;

    FILE *out = test_out();
    if (test_ctx.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: ",
                loc.file, loc.line, loc.func, test_ctx.case_name);
    }
    else {
        fprintf(out, "[FAIL] %s:%u (%s): ",
                loc.file, loc.line, loc.func);
    }

    va_list args;
    va_start(args, fmt);
    vfprintf(out, fmt, args);
    fprintf(out, "\n");
    va_end(args);

    test_fail_finish();
    return false;
}


// -----------------------------------------------------------------------------
// stderr capture
// -----------------------------------------------------------------------------

static bool test_fd_rewind(int fd)
{
    if (ftruncate(fd, 0) != 0) return false;
    if (lseek(fd, 0, SEEK_SET) < 0) return false;
    return true;
}

static size_t test_fd_size(int fd)
{
    struct stat st = {0};
    if (fstat(fd, &st) != 0 || st.st_size <= 0) return 0;
    return (size_t) st.st_size;
}

static void test_dump_stderr(int cap_fd)
{
    size_t total = test_fd_size(cap_fd);
    if (total == 0) return;

    FILE *out = test_out();
    fprintf(out, "  [stderr] (%zu bytes):\n", total);

    if (lseek(cap_fd, 0, SEEK_SET) < 0) return;

    char buf[4096];
    char last = '\n';
    while (true) {
        ssize_t n = read(cap_fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;

        fwrite(buf, 1, (size_t) n, out);
        last = buf[n - 1];
    }

    if (last != '\n') fputc('\n', out);
}

size_t test_stderr_read(char *dst, size_t cap)
{
    fflush(stderr);
    if (test_ctx.stderr_fd < 0) {
        if (dst && cap > 0) dst[0] = '\0';
        return 0;
    }

    size_t total = test_fd_size(test_ctx.stderr_fd);
    if (!dst || cap == 0) return total;

    size_t want = total < cap - 1 ? total : cap - 1;
    size_t off = 0;
    while (off < want) {
        ssize_t n = pread(test_ctx.stderr_fd, dst + off, want - off, (off_t) off);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        off += (size_t) n;
    }
    dst[off] = '\0';
    return total;
}

void test_stderr_clear(void)
{
    fflush(stderr);
    if (test_ctx.stderr_fd >= 0)
        (void) test_fd_rewind(test_ctx.stderr_fd);
}

struct test_stderr_cap
{
    int orig_fd;
    int cap_fd;
};

static struct test_stderr_cap test_stderr_init(bool afl)
{
    struct test_stderr_cap cap = { .orig_fd = -1, .cap_fd = -1 };

    cap.orig_fd = dup(STDERR_FILENO);
    if (cap.orig_fd < 0) return cap;

    test_ctx.out = fdopen(cap.orig_fd, "w");
    if (!test_ctx.out) {
        close(cap.orig_fd);
        cap.orig_fd = -1;
        return cap;
    }
    setvbuf(test_ctx.out, nullptr, _IONBF, 0);

    if (afl) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            (void) dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        return cap;
    }

    cap.cap_fd = memfd_create("locus_test_stderr", MFD_CLOEXEC);
    return cap;
}

static void test_stderr_free(struct test_stderr_cap *cap)
{
    if (cap->cap_fd >= 0) {
        close(cap->cap_fd);
        cap->cap_fd = -1;
    }
    if (test_ctx.fuzz.afl && cap->orig_fd >= 0)
        (void) dup2(cap->orig_fd, STDERR_FILENO);
    if (test_ctx.out) {
        fclose(test_ctx.out);
        test_ctx.out = nullptr;
        cap->orig_fd = -1;
    }
    else if (cap->orig_fd >= 0) {
        close(cap->orig_fd);
        cap->orig_fd = -1;
    }
}

static void test_stderr_begin(struct test_stderr_cap *cap)
{
    if (cap->orig_fd < 0 || cap->cap_fd < 0) return;

    fflush(stderr);
    (void) test_fd_rewind(cap->cap_fd);
    if (dup2(cap->cap_fd, STDERR_FILENO) >= 0)
        test_ctx.stderr_fd = cap->cap_fd;
}

static void test_stderr_end(struct test_stderr_cap *cap, bool dump)
{
    if (test_ctx.stderr_fd < 0) return;

    fflush(stderr);
    dup2(cap->orig_fd, STDERR_FILENO);
    test_ctx.stderr_fd = -1;
    if (dump) test_dump_stderr(cap->cap_fd);
}


// -----------------------------------------------------------------------------
// filesystem fixtures
// -----------------------------------------------------------------------------

static void test_rm_tree_at(int parent_fd, const char *name);

static void test_rm_dir_entries(DIR *dir, int dir_fd)
{
    struct dirent *ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;

        struct stat st = {0};
        if (fstatat(dir_fd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0 &&
            S_ISDIR(st.st_mode))
        {
            test_rm_tree_at(dir_fd, ent->d_name);
        }
        else {
            (void) unlinkat(dir_fd, ent->d_name, 0);
        }
    }
}

static void test_rm_tree_at(int parent_fd, const char *name)
{
    int dir_fd = openat(parent_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (dir_fd >= 0) {
        DIR *dir = fdopendir(dir_fd);
        if (!dir) {
            close(dir_fd);
            return;
        }

        test_rm_dir_entries(dir, dir_fd);
        closedir(dir);
        (void) unlinkat(parent_fd, name, AT_REMOVEDIR);
        return;
    }

    (void) unlinkat(parent_fd, name, 0);
}

struct test_tmp_dir test_tmp_dir_open(const char *tmpl)
{
    struct test_tmp_dir dir = {0};
    if (!tmpl) return dir;

    int n = snprintf(dir.path, sizeof(dir.path), "%s", tmpl);
    if (n > 0 && (size_t) n < sizeof(dir.path))
        dir.ok = mkdtemp(dir.path) != nullptr;
    return dir;
}

void test_tmp_dir_close(struct test_tmp_dir *dir)
{
    if (!dir || !dir->ok || !dir->path[0]) return;

    DIR *d = opendir(dir->path);
    if (d) {
        test_rm_dir_entries(d, dirfd(d));
        closedir(d);
    }

    (void) rmdir(dir->path);
    dir->ok = false;
}

void test_write_file(
        struct test_loc loc,
        const char *path,
        const void *data,
        size_t len)
{
    test_scope_push(loc, "test_write_file path=%s len=%zu", path, len);
    int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0640);
    if (!expect_ge(fd, 0)) {
        test_scope_pop();
        return;
    }

    const uint8_t *bytes = data;
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, bytes + off, len - off);
        if (!expect_gt(n, 0)) break;
        off += (size_t) n;
    }

    expect_eq(off, len);
    expect_eq(close(fd), 0);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// fuzzing
// -----------------------------------------------------------------------------

static uint64_t test_splitmix64(uint64_t *x)
{
    uint64_t z = (*x += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

static uint64_t test_splitmix64_mix(uint64_t x)
{
    return test_splitmix64(&x);
}

static uint64_t test_fnv1a_64(const char *s)
{
    uint64_t h = 0xcbf29ce484222325ULL;
    if (!s) return h;

    for (const unsigned char *p = (const unsigned char *) s; *p; ++p) {
        h ^= *p;
        h *= 0x100000001b3ULL;
    }
    return h;
}

static inline uint64_t test_rotl64(uint64_t x, int k)
{
    return (x << k) | (x >> (64 - k));
}

static uint64_t test_xoshiro_next(uint64_t s[4])
{
    uint64_t result = test_rotl64(s[1] * 5, 7) * 9;
    uint64_t t = s[1] << 17;

    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];

    s[2] ^= t;
    s[3] = test_rotl64(s[3], 45);
    return result;
}

static uint64_t test_fuzz_pull_le(struct test_fuzz *fz, size_t nbytes)
{
    uint64_t v = 0;
    for (size_t i = 0; i < nbytes; ++i) {
        uint8_t b = 0;
        if (fz->input.pos < fz->input.len)
            b = fz->input.data[fz->input.pos++];
        v |= (uint64_t) b << (i * 8);
    }
    return v;
}

static void test_fuzz_print_repro(const struct test_fuzz *fz)
{
    const char *name = test_ctx.case_name ? test_ctx.case_name : "<unknown>";
    const char *prog = test_ctx.prog ? test_ctx.prog : "test";
    fprintf(test_out(),
            "[FUZZ] %s failed at iter=%zu/%zu (seed=0x%016" PRIx64 " case=0x%016" PRIx64 ")\n"
            "  repro: %s -x %s --seed 0x%016" PRIx64 " --iters %zu\n",
            name, fz->iter, fz->iters, fz->root_seed, fz->case_seed,
            prog, name, fz->root_seed, fz->iter + 1);
}

struct test_fuzz test_fuzz_open_at(struct test_loc loc, size_t default_iters)
{
    struct test_fuzz fz = {
        .loc = loc,
        .root_seed = test_ctx.fuzz.root_seed,
        .start_failures = test_ctx.case_failures,
    };

    size_t seq = test_ctx.fuzz.seq++;
    fz.case_seed = test_splitmix64_mix(
            fz.root_seed ^ test_fnv1a_64(test_ctx.case_name) ^ seq);

    uint64_t sm = fz.case_seed;
    for (size_t i = 0; i < 4; ++i)
        fz.state[i] = test_splitmix64(&sm);

#ifdef __AFL_COMPILER
    if (test_ctx.fuzz.afl) {
        if (!test_ctx.fuzz.afl_init) {
            __AFL_INIT();
            test_ctx.fuzz.afl_init = true;
        }
        fz.input.active = true;
        return fz;
    }
#endif

    if (test_ctx.fuzz.has_input) {
        fz.input.data = test_ctx.fuzz.input_data;
        fz.input.len = test_ctx.fuzz.input_len;
        fz.input.pos = 0;
        fz.input.active = true;
        fz.iters = 1;
        return fz;
    }

    fz.iters = test_ctx.fuzz.iters_override
        ? test_ctx.fuzz.iters_override
        : default_iters;
    if (fz.iters == 0) fz.iters = 1;
    return fz;
}

bool test_fuzz_next(struct test_fuzz *fz)
{
    assert(fz);
    if (fz->closed) return false;

    if (fz->scoped) {
        test_scope_pop();
        fz->scoped = false;
    }

#ifdef __AFL_COMPILER
    if (test_ctx.fuzz.afl) {
        if (test_ctx.case_failures > fz->start_failures) {
            fz->closed = true;
            return false;
        }
        if (!__AFL_LOOP(10000)) {
            fz->closed = true;
            return false;
        }
        fz->input.len = (size_t) __AFL_FUZZ_TESTCASE_LEN;
        fz->input.data = (const uint8_t *) __AFL_FUZZ_TESTCASE_BUF;
        fz->input.pos = 0;
        fz->input.active = true;
        if (fz->started) fz->iter++;
        else fz->started = true;
        return true;
    }
#endif

    if (fz->started) {
        if (test_ctx.case_failures > fz->start_failures) {
            if (!fz->input.active) test_fuzz_print_repro(fz);
            fz->closed = true;
            return false;
        }
        fz->iter++;
    }
    else {
        if (test_ctx.case_failures > fz->start_failures) {
            fz->closed = true;
            return false;
        }
        fz->started = true;
    }

    if (fz->iter >= fz->iters) {
        fz->closed = true;
        return false;
    }

    if (fz->input.active) {
        fz->input.pos = 0;
        test_scope_push(fz->loc, "fuzz input=%s len=%zu",
                test_ctx.fuzz.input_path ? test_ctx.fuzz.input_path : "<mem>",
                fz->input.len);
        fz->scoped = true;
    }
    else {
        test_scope_push(fz->loc, "fuzz iter=%zu/%zu seed=0x%016" PRIx64,
                fz->iter, fz->iters, fz->root_seed);
        fz->scoped = true;
    }

    return true;
}

void test_fuzz_close(struct test_fuzz *fz)
{
    if (!fz) return;

    if (fz->scoped) {
        test_scope_pop();
        fz->scoped = false;
    }

    if (!fz->closed && fz->started && !fz->input.active &&
        test_ctx.case_failures > fz->start_failures)
    {
        test_fuzz_print_repro(fz);
    }

    fz->closed = true;
}

bool test_failed(void)
{
    return test_ctx.case_failures > 0;
}

bool test_fuzz_input(struct test_fuzz *fz, const uint8_t **data, size_t *len)
{
    assert(fz);
    if (!fz->input.active) return false;
    if (data) *data = fz->input.data;
    if (len) *len = fz->input.len;
    return true;
}

bool test_fuzz_eof(const struct test_fuzz *fz)
{
    assert(fz);
    return fz->input.active && fz->input.pos >= fz->input.len;
}

uint64_t test_fuzz_u64(struct test_fuzz *fz)
{
    assert(fz);
    if (fz->input.active) return test_fuzz_pull_le(fz, 8);
    return test_xoshiro_next(fz->state);
}

uint32_t test_fuzz_u32(struct test_fuzz *fz)
{
    assert(fz);
    if (fz->input.active) return (uint32_t) test_fuzz_pull_le(fz, 4);
    return (uint32_t) (test_xoshiro_next(fz->state) >> 32);
}

bool test_fuzz_bool(struct test_fuzz *fz)
{
    assert(fz);
    if (fz->input.active) return (test_fuzz_pull_le(fz, 1) & 1u) != 0;
    return (test_xoshiro_next(fz->state) >> 63) != 0;
}

bool test_fuzz_chance(struct test_fuzz *fz, uint32_t num, uint32_t den)
{
    assert(fz);
    assert(den > 0);
    if (num == 0) return false;
    if (num >= den) return true;
    return test_fuzz_range(fz, 0, (uint64_t) den - 1) < (uint64_t) num;
}

uint64_t test_fuzz_range(struct test_fuzz *fz, uint64_t min, uint64_t max)
{
    assert(fz);
    assert(min <= max);
    if (min == max) return min;

    uint64_t span = max - min;
    if (fz->input.active) {
        size_t nbytes = 8;
        if (span <= UINT8_MAX) nbytes = 1;
        else if (span <= UINT16_MAX) nbytes = 2;
        else if (span <= UINT32_MAX) nbytes = 4;

        uint64_t v = test_fuzz_pull_le(fz, nbytes);
        if (span == UINT64_MAX) return v;
        return min + (v % (span + 1));
    }

    if (span == UINT64_MAX)
        return test_xoshiro_next(fz->state);

    uint64_t bound = span + 1;
    uint64_t threshold = (-bound) % bound;
    while (true) {
        uint64_t r = test_xoshiro_next(fz->state);
        if (r >= threshold)
            return min + (r % bound);
    }
}

int64_t test_fuzz_irange(struct test_fuzz *fz, int64_t min, int64_t max)
{
    assert(fz);
    assert(min <= max);
    if (min == max) return min;

    uint64_t umin = (uint64_t) min;
    uint64_t umax = (uint64_t) max;
    uint64_t off = test_fuzz_range(fz, 0, umax - umin);
    return (int64_t) (umin + off);
}

size_t test_fuzz_index(struct test_fuzz *fz, size_t len)
{
    assert(fz);
    assert(len > 0);
    return (size_t) test_fuzz_range(fz, 0, (uint64_t) len - 1);
}

double test_fuzz_f64(struct test_fuzz *fz, double min, double max)
{
    assert(fz);
    assert(min <= max);
    if (min == max) return min;

    uint64_t r = test_fuzz_u64(fz);
    uint64_t mant = fz->input.active ? (r & ((1ULL << 53) - 1)) : (r >> 11);
    double t = (double) mant * 0x1.0p-53;

    double diff = max - min;
    double val = isfinite(diff)
        ? min + t * diff
        : 2.0 * (min * 0.5 + t * (max * 0.5 - min * 0.5));
    if (val < min) return min;
    if (val > max) return max;
    return val;
}

size_t test_fuzz_pick(struct test_fuzz *fz, const uint32_t *weights, size_t len)
{
    assert(fz);
    assert(weights && len > 0);

    uint64_t total = 0;
    for (size_t i = 0; i < len; ++i)
        total += weights[i];
    assert(total > 0);

    uint64_t target = test_fuzz_range(fz, 0, total - 1);
    uint64_t acc = 0;
    for (size_t i = 0; i < len; ++i) {
        acc += weights[i];
        if (target < acc) return i;
    }
    return len - 1;
}

uint64_t test_fuzz_edge_u64(struct test_fuzz *fz)
{
    static constexpr uint64_t edges[] = {
        0, 1, 2, 3, 7, 8, 15, 16, 31, 32, 63, 64, 127, 128, 255, 256,
        INT16_MAX, UINT16_MAX, (uint64_t) UINT16_MAX + 1,
        INT32_MAX, (uint64_t) INT32_MAX + 1, UINT32_MAX, (uint64_t) UINT32_MAX + 1,
        INT64_MAX, (uint64_t) INT64_MAX + 1, UINT64_MAX - 1, UINT64_MAX,
    };

    size_t idx = (size_t) test_fuzz_range(fz, 0, array_len(edges));
    if (idx < array_len(edges)) return edges[idx];
    return test_fuzz_u64(fz);
}

int64_t test_fuzz_edge_i64(struct test_fuzz *fz)
{
    static constexpr int64_t edges[] = {
        0, 1, -1, 2, -2, 7, -8, 15, -16, 31, -32, 63, -64, 127, -128, 255, 256,
        INT16_MIN, INT16_MAX,
        INT32_MIN, INT32_MAX, (int64_t) INT32_MIN - 1, (int64_t) INT32_MAX + 1,
        INT64_MIN, INT64_MIN + 1, INT64_MAX - 1, INT64_MAX,
    };

    size_t idx = (size_t) test_fuzz_range(fz, 0, array_len(edges));
    if (idx < array_len(edges)) return edges[idx];
    return (int64_t) test_fuzz_u64(fz);
}

size_t test_fuzz_len(struct test_fuzz *fz, size_t min, size_t max)
{
    assert(fz);
    assert(min <= max);
    if (min == max) return min;

    size_t span = max - min;
    if (span <= 32)
        return (size_t) test_fuzz_range(fz, min, max);

    uint64_t bucket = test_fuzz_range(fz, 0, 7);
    switch (bucket)
    {
    case 0: { return min; }
    case 1: { return max; }
    case 2:
    case 3:
    case 4: { return min + (size_t) test_fuzz_range(fz, 0, 15); }
    case 5:
    case 6:
    {
        unsigned bits = 64 - stdc_leading_zeros((uint64_t) span);
        unsigned w = (unsigned) test_fuzz_range(fz, 1, bits);
        uint64_t mask = w == 64 ? UINT64_MAX : ((1ULL << w) - 1);
        uint64_t lim = span < mask ? span : mask;
        return min + (size_t) test_fuzz_range(fz, 0, lim);
    }
    default: { return min + (size_t) test_fuzz_range(fz, 0, span); }
    }
}

void test_fuzz_bytes(struct test_fuzz *fz, void *dst, size_t len)
{
    assert(fz);
    if (len == 0) return;
    assert(dst);

    uint8_t *out = dst;
    if (fz->input.active) {
        size_t avail = fz->input.pos < fz->input.len
            ? fz->input.len - fz->input.pos
            : 0;
        size_t copy = len < avail ? len : avail;
        if (copy > 0) {
            memcpy(out, fz->input.data + fz->input.pos, copy);
            fz->input.pos += copy;
        }
        if (copy < len)
            memset(out + copy, 0, len - copy);
        return;
    }

    size_t off = 0;
    while (off < len) {
        uint64_t r = test_xoshiro_next(fz->state);
        size_t chunk = len - off;
        if (chunk > sizeof(r)) chunk = sizeof(r);
        memcpy(out + off, &r, chunk);
        off += chunk;
    }
}

size_t test_fuzz_ascii(struct test_fuzz *fz, char *dst, size_t cap)
{
    assert(fz && dst && cap > 0);
    size_t len = test_fuzz_len(fz, 0, cap - 1);
    for (size_t i = 0; i < len; ++i)
        dst[i] = (char) test_fuzz_range(fz, 0x20, 0x7e);
    dst[len] = '\0';
    return len;
}

size_t test_fuzz_cstr(
        struct test_fuzz *fz, char *dst, size_t cap, const char *alphabet)
{
    assert(fz && dst && cap > 0);
    if (!alphabet) return test_fuzz_ascii(fz, dst, cap);

    size_t alpha_len = strlen(alphabet);
    assert(alpha_len > 0);

    size_t len = test_fuzz_len(fz, 0, cap - 1);
    for (size_t i = 0; i < len; ++i)
        dst[i] = alphabet[test_fuzz_index(fz, alpha_len)];
    dst[len] = '\0';
    return len;
}

uint32_t test_fuzz_utf8_cp(struct test_fuzz *fz)
{
    assert(fz);
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: { return (uint32_t) test_fuzz_range(fz, 0x01, 0x7f); }
    case 1: { return (uint32_t) test_fuzz_range(fz, 0x80, 0x7ff); }
    case 2:
    {
        uint32_t cp = (uint32_t) test_fuzz_range(fz, 0x800, 0xf7ff);
        return cp >= 0xd800 ? cp + 0x800 : cp;
    }
    default: { return (uint32_t) test_fuzz_range(fz, 0x10000, 0x10ffff); }
    }
}

static size_t test_fuzz_utf8_encode(uint32_t cp, uint8_t out[4])
{
    if (cp <= 0x7f) {
        out[0] = (uint8_t) cp;
        return 1;
    }
    if (cp <= 0x7ff) {
        out[0] = (uint8_t) (0xc0 | (cp >> 6));
        out[1] = (uint8_t) (0x80 | (cp & 0x3f));
        return 2;
    }
    if (cp <= 0xffff) {
        out[0] = (uint8_t) (0xe0 | (cp >> 12));
        out[1] = (uint8_t) (0x80 | ((cp >> 6) & 0x3f));
        out[2] = (uint8_t) (0x80 | (cp & 0x3f));
        return 3;
    }
    out[0] = (uint8_t) (0xf0 | (cp >> 18));
    out[1] = (uint8_t) (0x80 | ((cp >> 12) & 0x3f));
    out[2] = (uint8_t) (0x80 | ((cp >> 6) & 0x3f));
    out[3] = (uint8_t) (0x80 | (cp & 0x3f));
    return 4;
}

static size_t test_fuzz_utf8_invalid(
        struct test_fuzz *fz, uint8_t *dst, size_t rem)
{
    static constexpr uint8_t bad_lead[] = { 0xc0, 0xc1, 0xfe, 0xff };
    uint64_t kind = test_fuzz_range(fz, 0, 5);
    switch (kind)
    {
    case 0:
    {
        dst[0] = (uint8_t) test_fuzz_range(fz, 0x80, 0xbf);
        return 1;
    }
    case 1:
    {
        dst[0] = bad_lead[test_fuzz_index(fz, array_len(bad_lead))];
        return 1;
    }
    case 2:
    {
        if (rem < 2) { dst[0] = 0xff; return 1; }
        dst[0] = 0xc0;
        dst[1] = (uint8_t) test_fuzz_range(fz, 0x81, 0xbf);
        return 2;
    }
    case 3:
    {
        if (rem >= 2 && test_fuzz_bool(fz)) {
            dst[0] = 0xe2;
            dst[1] = 0x82;
            return 2;
        }
        dst[0] = 0xe0;
        return 1;
    }
    case 4:
    {
        if (rem < 3) { dst[0] = 0xff; return 1; }
        dst[0] = 0xed;
        dst[1] = (uint8_t) test_fuzz_range(fz, 0xa0, 0xbf);
        dst[2] = (uint8_t) test_fuzz_range(fz, 0x80, 0xbf);
        return 3;
    }
    default:
    {
        if (rem < 4) { dst[0] = 0xff; return 1; }
        dst[0] = 0xf4;
        dst[1] = (uint8_t) test_fuzz_range(fz, 0x90, 0xbf);
        dst[2] = (uint8_t) test_fuzz_range(fz, 0x80, 0xbf);
        dst[3] = (uint8_t) test_fuzz_range(fz, 0x80, 0xbf);
        return 4;
    }
    }
}

size_t test_fuzz_utf8(
        struct test_fuzz *fz, char *dst, size_t cap, bool allow_invalid)
{
    assert(fz && dst && cap > 0);
    size_t target = test_fuzz_len(fz, 0, cap - 1);
    size_t pos = 0;

    while (pos < target) {
        size_t rem = target - pos;
        if (allow_invalid && test_fuzz_chance(fz, 1, 8)) {
            pos += test_fuzz_utf8_invalid(fz, (uint8_t *) dst + pos, rem);
            continue;
        }

        uint8_t seq[4] = {0};
        size_t n = test_fuzz_utf8_encode(test_fuzz_utf8_cp(fz), seq);
        if (n > rem) break;

        memcpy(dst + pos, seq, n);
        pos += n;
    }

    dst[pos] = '\0';
    return pos;
}

void test_fuzz_shuffle(
        struct test_fuzz *fz, void *arr, size_t count, size_t elem_size)
{
    assert(fz);
    if (count <= 1 || elem_size == 0) return;
    assert(arr);

    uint8_t *base = arr;
    uint8_t tmp[256] = {0};

    for (size_t i = count - 1; i > 0; --i) {
        size_t j = (size_t) test_fuzz_range(fz, 0, i);
        if (i == j) continue;

        uint8_t *a = base + (i * elem_size);
        uint8_t *b = base + (j * elem_size);
        size_t off = 0;
        while (off < elem_size) {
            size_t chunk = elem_size - off;
            if (chunk > sizeof(tmp)) chunk = sizeof(tmp);
            memcpy(tmp, a + off, chunk);
            memcpy(a + off, b + off, chunk);
            memcpy(b + off, tmp, chunk);
            off += chunk;
        }
    }
}

size_t test_fuzz_mutate(
        struct test_fuzz *fz, uint8_t *buf, size_t len, size_t cap)
{
    static constexpr uint8_t interesting[] = { 0x00, 0x7f, 0x80, 0xff };
    assert(fz && buf && len <= cap);
    if (cap == 0) return 0;

    size_t n_muts = (size_t) test_fuzz_range(fz, 1, 4);
    for (size_t m = 0; m < n_muts; ++m) {
        uint64_t op = len == 0 ? 3 : test_fuzz_range(fz, 0, 6);
        switch (op)
        {
        case 0:
        {
            size_t idx = test_fuzz_index(fz, len);
            unsigned bit = (unsigned) test_fuzz_range(fz, 0, 7);
            buf[idx] ^= (uint8_t) (1u << bit);
            break;
        }
        case 1:
        {
            size_t idx = test_fuzz_index(fz, len);
            buf[idx] ^= (uint8_t) test_fuzz_range(fz, 1, 255);
            break;
        }
        case 2:
        {
            size_t idx = test_fuzz_index(fz, len);
            buf[idx] = interesting[test_fuzz_index(fz, array_len(interesting))];
            break;
        }
        case 3:
        {
            if (len < cap) {
                size_t idx = (size_t) test_fuzz_range(fz, 0, len);
                memmove(buf + idx + 1, buf + idx, len - idx);
                buf[idx] = (uint8_t) test_fuzz_range(fz, 0, 255);
                len++;
            }
            break;
        }
        case 4:
        {
            size_t idx = test_fuzz_index(fz, len);
            memmove(buf + idx, buf + idx + 1, len - idx - 1);
            len--;
            break;
        }
        case 5:
        {
            if (len < cap) {
                size_t src = test_fuzz_index(fz, len);
                size_t max_chunk = locus_min(len - src, cap - len);
                size_t lim = locus_min(max_chunk, (size_t) 16);
                size_t chunk = (size_t) test_fuzz_range(fz, 1, lim);
                size_t dst = (size_t) test_fuzz_range(fz, 0, len);

                uint8_t tmp[16] = {0};
                memcpy(tmp, buf + src, chunk);
                memmove(buf + dst + chunk, buf + dst, len - dst);
                memcpy(buf + dst, tmp, chunk);
                len += chunk;
            }
            break;
        }
        default:
        {
            len = (size_t) test_fuzz_range(fz, 0, len - 1);
            break;
        }
        }
    }

    return len;
}


// -----------------------------------------------------------------------------
// runner
// -----------------------------------------------------------------------------

enum test_cli_opt : int
{
    test_opt_no_fuzz = 256,
    test_opt_seed,
    test_opt_iters,
    test_opt_afl,
    test_opt_input,
};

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

static bool test_case_selected(
        const struct test_case *tc,
        const struct test_filter *filters,
        size_t filters_len,
        bool fuzz_only,
        bool no_fuzz)
{
    if (fuzz_only && !tc->fuzz) return false;
    if (no_fuzz && tc->fuzz) return false;
    return test_case_matches(tc->name, filters, filters_len);
}

static bool test_parse_seed(const char *arg, uint64_t *out)
{
    if (!arg || !arg[0]) return false;

    if (strcmp(arg, "random") == 0) {
        uint64_t seed = 0;
        size_t off = 0;
        while (off < sizeof(seed)) {
            ssize_t n = getrandom((uint8_t *) &seed + off, sizeof(seed) - off, 0);
            if (n < 0) {
                if (errno == EINTR) continue;
                return false;
            }
            off += (size_t) n;
        }
        *out = seed;
        return true;
    }

    if (arg[0] < '0' || arg[0] > '9') return false;

    int base = 10;
    if (arg[0] == '0' && (arg[1] == 'x' || arg[1] == 'X')) {
        if (arg[2] == '\0') return false;
        base = 16;
    }

    errno = 0;
    char *end = nullptr;
    unsigned long long val = strtoull(arg, &end, base);
    if (errno == ERANGE || !end || *end != '\0') return false;

    *out = (uint64_t) val;
    return true;
}

static bool test_parse_iters(const char *arg, size_t *out)
{
    if (!arg || arg[0] < '0' || arg[0] > '9') return false;

    errno = 0;
    char *end = nullptr;
    unsigned long long val = strtoull(arg, &end, 10);
    if (errno == ERANGE || !end || *end != '\0') return false;
    if (val == 0 || val > SIZE_MAX) return false;

    *out = (size_t) val;
    return true;
}

static bool test_read_input_file(
        const char *path,
        uint8_t **out_data,
        size_t *out_len)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        fprintf(stderr, "error: unable to open input '%s': %s\n",
                path, strerror(errno));
        return false;
    }

    struct stat st = {0};
    if (fstat(fd, &st) != 0) {
        fprintf(stderr, "error: unable to stat input '%s': %s\n",
                path, strerror(errno));
        close(fd);
        return false;
    }

    size_t cap = st.st_size > 0 ? (size_t) st.st_size : 64;
    uint8_t *buf = mem_alloc(cap);
    if (!buf) {
        fprintf(stderr, "error: out of memory reading '%s'\n", path);
        close(fd);
        return false;
    }

    size_t len = 0;
    while (true) {
        if (len == cap) {
            size_t new_cap = cap * 2;
            uint8_t *next = mem_realloc(buf, cap, new_cap);
            if (!next) {
                fprintf(stderr, "error: out of memory reading '%s'\n", path);
                free(buf);
                close(fd);
                return false;
            }
            buf = next;
            cap = new_cap;
        }

        ssize_t n = read(fd, buf + len, cap - len);
        if (n < 0) {
            if (errno == EINTR) continue;
            fprintf(stderr, "error: unable to read input '%s': %s\n",
                    path, strerror(errno));
            free(buf);
            close(fd);
            return false;
        }
        if (n == 0) break;
        len += (size_t) n;
    }

    close(fd);
    *out_data = buf;
    *out_len = len;
    return true;
}

static void test_print_usage(const char *prog)
{
    printf("Usage: %s [options] [pattern...]\n"
           "  -l, --list             List test cases and exit\n"
           "  -s, --suite <name>     Run cases in suite matching <name> exactly\n"
           "  -k <pattern>           Run cases whose name contains <pattern>\n"
           "  -x, --exact <name>     Run cases matching <name> exactly\n"
           "  -F, --fuzz             Run only fuzz test cases\n"
           "      --no-fuzz          Run only non-fuzz test cases\n"
           "      --seed <u64|random> Set fuzz PRNG root seed (decimal, 0x..., or random)\n"
           "      --iters <n>        Override fuzz iteration count (>= 1)\n"
           "      --afl              Run single matched case in AFL++ persistent mode\n"
           "      --input <path>     Run fuzz case once with raw input bytes from <path>\n"
           "  -h, --help             Show this help message\n",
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
        const struct test_suite *suites,
        size_t len)
{
    constexpr size_t test_filter_cap = 64;
    struct test_filter filters[test_filter_cap] = {0};
    size_t filters_len = 0;
    struct test_filter suite_filters[test_filter_cap] = {0};
    size_t suite_filters_len = 0;
    bool list_only = false;
    bool fuzz_only = false;
    bool no_fuzz = false;
    bool use_afl = false;
    uint64_t root_seed = test_fuzz_default_seed;
    size_t iters_override = 0;
    const char *input_path = nullptr;

    static const struct option longopts[] = {
        { .val = 'h', .name = "help",    .has_arg = no_argument },
        { .val = 'l', .name = "list",    .has_arg = no_argument },
        { .val = 'F', .name = "fuzz",    .has_arg = no_argument },
        { .val = 's', .name = "suite",   .has_arg = required_argument },
        { .val = 'x', .name = "exact",   .has_arg = required_argument },
        { .val = test_opt_no_fuzz, .name = "no-fuzz", .has_arg = no_argument },
        { .val = test_opt_seed,    .name = "seed",    .has_arg = required_argument },
        { .val = test_opt_iters,   .name = "iters",   .has_arg = required_argument },
        { .val = test_opt_afl,     .name = "afl",     .has_arg = no_argument },
        { .val = test_opt_input,   .name = "input",   .has_arg = required_argument },
        {0},
    };

    const char *prog = (argc > 0 && argv && argv[0]) ? argv[0] : "test";

    optind = 1;
    int opt = 0;
    while ((opt = getopt_long(argc, argv, "hlFk:s:x:", longopts, nullptr)) != -1) {
        switch (opt)
        {
        case 'h': { test_print_usage(prog); return 0; }
        case 'l': { list_only = true; break; }
        case 'F': { fuzz_only = true; break; }
        case 'k': {
            if (!test_filter_push(filters, &filters_len, test_filter_cap, false, optarg))
                return 2;
            break;
        }
        case 's': {
            if (!test_filter_push(suite_filters, &suite_filters_len, test_filter_cap, true, optarg))
                return 2;
            break;
        }
        case 'x': {
            if (!test_filter_push(filters, &filters_len, test_filter_cap, true, optarg))
                return 2;
            break;
        }
        case test_opt_no_fuzz: { no_fuzz = true; break; }
        case test_opt_seed: {
            if (!test_parse_seed(optarg, &root_seed)) {
                fprintf(stderr, "error: invalid --seed '%s'\n", optarg);
                return 2;
            }
            break;
        }
        case test_opt_iters: {
            if (!test_parse_iters(optarg, &iters_override)) {
                fprintf(stderr, "error: invalid --iters '%s'\n", optarg);
                return 2;
            }
            break;
        }
        case test_opt_afl: { use_afl = true; break; }
        case test_opt_input: { input_path = optarg; break; }
        case '?':
        default: { return 2; }
        }
    }

    for (int i = optind; i < argc; ++i) {
        if (!test_filter_push(filters, &filters_len, test_filter_cap, false, argv[i]))
            return 2;
    }

    if (fuzz_only && no_fuzz) {
        fprintf(stderr, "error: --fuzz and --no-fuzz are mutually exclusive\n");
        return 2;
    }

    if (use_afl) {
#ifndef __AFL_COMPILER
        fprintf(stderr, "error: --afl requires compiling with AFL++ (make afl-build)\n");
        return 2;
#endif
        if (input_path || list_only || no_fuzz) {
            fprintf(stderr, "error: --afl cannot be combined with --input, --list, or --no-fuzz\n");
            return 2;
        }
    }

    size_t matched = 0;
    const struct test_case *matched_tc = nullptr;
    for (size_t s = 0; s < len; ++s) {
        if (!test_case_matches(suites[s].name, suite_filters, suite_filters_len))
            continue;

        for (size_t i = 0; i < suites[s].len; ++i) {
            if (test_case_selected(
                        &suites[s].cases[i], filters, filters_len, fuzz_only, no_fuzz))
            {
                matched_tc = &suites[s].cases[i];
                matched++;
            }
        }
    }

    if (use_afl && (matched != 1 || !matched_tc || !matched_tc->fuzz)) {
        if (matched != 1) {
            fprintf(stderr, "error: --afl requires exactly 1 matched fuzz case (matched %zu)\n",
                    matched);
        }
        else {
            fprintf(stderr, "error: --afl target '%s' is not registered with test_fuzz_case\n",
                    matched_tc->name);
        }
        return 2;
    }

    if (input_path && matched == 0) {
        fprintf(stderr, "error: --input requires at least 1 matched test case\n");
        return 2;
    }

    bool has_filter = filters_len > 0 || suite_filters_len > 0;
    if (matched == 0 && (has_filter || !list_only)) {
        if (has_filter) {
            fprintf(stderr, "error: no test cases matched filter\n");
            return 2;
        }
        return 0;
    }

    if (list_only) {
        for (size_t s = 0; s < len; ++s) {
            if (!test_case_matches(suites[s].name, suite_filters, suite_filters_len))
                continue;

            for (size_t i = 0; i < suites[s].len; ++i) {
                if (test_case_selected(
                            &suites[s].cases[i], filters, filters_len, fuzz_only, no_fuzz))
                {
                    printf("%s\n", suites[s].cases[i].name);
                }
            }
        }
        return 0;
    }

    uint8_t *input_buf = nullptr;
    size_t input_len = 0;
    if (input_path && !test_read_input_file(input_path, &input_buf, &input_len))
        return 2;

    test_ctx = (struct test_state) {
        .prog = prog,
        .stderr_fd = -1,
        .fuzz = {
            .root_seed = root_seed,
            .iters_override = iters_override,
            .input_data = input_buf,
            .input_len = input_len,
            .input_path = input_path,
            .has_input = input_path != nullptr,
            .afl = use_afl,
        },
    };
    locus_cleanup(test_stderr_free) struct test_stderr_cap cap = test_stderr_init(use_afl);

    size_t cases_run = 0;
    size_t cases_failed = 0;

    for (size_t s = 0; s < len; ++s) {
        if (!test_case_matches(suites[s].name, suite_filters, suite_filters_len))
            continue;

        for (size_t i = 0; i < suites[s].len; ++i) {
            const struct test_case *tc = &suites[s].cases[i];
            if (!test_case_selected(tc, filters, filters_len, fuzz_only, no_fuzz))
                continue;

            test_ctx.case_name = tc->name;
            test_ctx.case_failures = 0;
            test_ctx.scope_len = 0;
            test_ctx.fuzz.seq = 0;

            if (!use_afl) test_stderr_begin(&cap);
            tc->fn();
            if (!use_afl) test_stderr_end(&cap, test_ctx.case_failures > 0);

            test_ctx.scope_len = 0;
            test_ctx.case_name = nullptr;

            cases_run++;
            if (test_ctx.case_failures > 0) cases_failed++;
        }
    }

    size_t failures = test_ctx.failures;
    if (failures > 0) {
        fprintf(test_out(),
                "[SUMMARY] %zu/%zu cases failed (%zu/%zu assertions failed)\n",
                cases_failed, cases_run, test_ctx.failures, test_ctx.assertions);
    }

    free(input_buf);
    return failures > 0 ? 1 : 0;
}
