/* assert.c
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// diagnostics
// -----------------------------------------------------------------------------

static void test_print_scopes(void)
{
    FILE *out = test_out();
    size_t n = test_ctx.scope.len < test_scope_cap
        ? test_ctx.scope.len
        : test_scope_cap;

    for (size_t i = n; i > 0; --i) {
        const struct test_scope_frame *f = &test_ctx.scope.frames[i - 1];
        fprintf(out, "    at %s:%u (%s): %s\n",
                f->loc.file, f->loc.line, f->loc.func, f->msg);
    }

    if (test_ctx.scope.len > test_scope_cap) {
        fprintf(out, "    ... (%zu more scope(s) truncated)\n",
                test_ctx.scope.len - test_scope_cap);
    }
}

static void test_fail_finish(void)
{
    test_print_scopes();
    if (test_fuzz_afl()) {
        fflush(test_out());
        abort();
    }
}

static void test_print_fail_head(struct test_loc loc, const char *kind)
{
    FILE *out = test_out();
    if (test_ctx.runner.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: %s\n",
                loc.file, loc.line, loc.func, test_ctx.runner.case_name, kind);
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
    test_ctx.asserts.assertions++;
    if (likely(cond)) return true;

    test_ctx.asserts.failures++;
    test_ctx.asserts.case_failures++;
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
    test_ctx.asserts.assertions++;
    if (likely(cond)) return true;

    test_ctx.asserts.failures++;
    test_ctx.asserts.case_failures++;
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
    test_ctx.asserts.failures++;
    test_ctx.asserts.case_failures++;

    FILE *out = test_out();
    if (test_ctx.runner.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: %s %s %s%s\n",
                loc.file, loc.line, loc.func, test_ctx.runner.case_name,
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
    test_ctx.asserts.assertions++;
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
    test_ctx.asserts.assertions++;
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
    test_ctx.asserts.failures++;
    test_ctx.asserts.case_failures++;

    FILE *out = test_out();
    if (test_ctx.runner.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: |%s - %s| <= %.12g\n",
                loc.file, loc.line, loc.func, test_ctx.runner.case_name,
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
    test_ctx.asserts.assertions++;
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
    test_ctx.asserts.assertions++;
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
    test_ctx.asserts.assertions++;
    bool ok = want_null ? (ptr == nullptr) : (ptr != nullptr);
    if (likely(ok)) return true;

    test_ctx.asserts.failures++;
    test_ctx.asserts.case_failures++;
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
    test_ctx.asserts.failures++;
    test_ctx.asserts.case_failures++;

    FILE *out = test_out();
    if (test_ctx.runner.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: %s == %s\n",
                loc.file, loc.line, loc.func, test_ctx.runner.case_name,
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
    test_ctx.asserts.assertions++;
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
    test_ctx.asserts.assertions++;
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
    test_ctx.asserts.failures++;
    test_ctx.asserts.case_failures++;

    FILE *out = test_out();
    if (test_ctx.runner.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: mem_eq(%s, %s, %zu)\n",
                loc.file, loc.line, loc.func, test_ctx.runner.case_name,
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
    test_ctx.asserts.assertions++;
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
    test_ctx.asserts.assertions++;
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
    test_ctx.asserts.assertions++;
    test_ctx.asserts.failures++;
    test_ctx.asserts.case_failures++;

    FILE *out = test_out();
    if (test_ctx.runner.case_name) {
        fprintf(out, "[FAIL] %s:%u (%s) [%s]: ",
                loc.file, loc.line, loc.func, test_ctx.runner.case_name);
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
