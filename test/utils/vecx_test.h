/* vecx_test.h
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#ifndef vecx_name
# error "vecx_name must be defined"
#endif

#ifndef vecx_type
# error "vecx_type must be defined"
#endif

#ifndef vecx_max
# error "vecx_max must be defined"
#endif

#define vecx_cat_impl(a, b) a##_##b
#define vecx_cat(a, b) vecx_cat_impl(a, b)

#define vecx_fn(x) vecx_cat(vecx_name, x)
#define vecx_check(x) locus_concat(t_, vecx_cat(vecx_name, x))


// -----------------------------------------------------------------------------
// ops
// -----------------------------------------------------------------------------

static void vecx_check(alloc_empty)(void)
{
    struct vecx_name *nil = nullptr;
    expect_eq(vecx_fn(len)(nil), 0ULL);
    expect_eq(vecx_fn(cap)(nil), 0ULL);
    expect_null(vecx_fn(clone)(nil));
    expect(vecx_fn(eq)(nil, nil));
    vecx_fn(sort)(nil);
    vecx_fn(sort_fn)(nil, nullptr, nullptr);
    vecx_fn(free)(nil);

    // alloc(0) followed by append() must grow instead of 0 * 2 = 0.
    struct vecx_name *z = vecx_fn(alloc)(0);
    require_not_null(z);
    expect_eq(vecx_fn(len)(z), 0ULL);
    expect_eq(vecx_fn(cap)(z), 0ULL);
    expect(vecx_fn(eq)(z, nil));
    expect(vecx_fn(eq)(nil, z));

    struct vecx_name *z_copy = vecx_fn(clone)(z);
    require_not_null(z_copy);
    expect_ne(z_copy, z);
    expect_eq(vecx_fn(len)(z_copy), 0ULL);
    expect_eq(vecx_fn(cap)(z_copy), 0ULL);
    expect(vecx_fn(eq)(z, z_copy));
    vecx_fn(free)(z_copy);

    vecx_fn(sort)(z);
    z = vecx_fn(append)(z, (vecx_type) 42);
    require_not_null(z);
    expect_eq(vecx_fn(len)(z), 1ULL);
    expect_ge(vecx_fn(cap)(z), 1ULL);
    expect_eq(z->vals[0], (vecx_type) 42);

    z = vecx_fn(append)(z, (vecx_type) 99);
    expect_eq(vecx_fn(len)(z), 2ULL);
    expect_ge(vecx_fn(cap)(z), 2ULL);
    expect_eq(z->vals[0], (vecx_type) 42);
    expect_eq(z->vals[1], (vecx_type) 99);

    vecx_fn(free)(z);

    // grow(nullptr, 0) -> append() also grows cleanly.
    struct vecx_name *gz = vecx_fn(grow)(nullptr, 0);
    require_not_null(gz);
    expect_eq(vecx_fn(cap)(gz), 0ULL);
    gz = vecx_fn(append)(gz, (vecx_type) 7);
    expect_eq(vecx_fn(len)(gz), 1ULL);
    expect_ge(vecx_fn(cap)(gz), 1ULL);
    expect_eq(gz->vals[0], (vecx_type) 7);
    vecx_fn(free)(gz);

    // append(nullptr, val) creates cap >= 1, len == 1.
    struct vecx_name *a = vecx_fn(append)(nullptr, (vecx_type) 13);
    require_not_null(a);
    expect_eq(vecx_fn(len)(a), 1ULL);
    expect_ge(vecx_fn(cap)(a), 1ULL);
    expect_eq(a->vals[0], (vecx_type) 13);
    vecx_fn(free)(a);
}

static void vecx_check(grow)(void)
{
    struct vecx_name *v = vecx_fn(grow)(nullptr, 4);
    require_not_null(v);
    expect_eq(vecx_fn(len)(v), 0ULL);
    expect_eq(vecx_fn(cap)(v), 4ULL);

    for (size_t i = 0; i < 4; ++i)
        v = vecx_fn(append)(v, (vecx_type) (i + 10));
    expect_eq(vecx_fn(len)(v), 4ULL);
    expect_eq(vecx_fn(cap)(v), 4ULL);

    // Shrinking/same grow is a no-op returning the same pointer.
    struct vecx_name *same = vecx_fn(grow)(v, 2);
    expect_eq(same, v);
    expect_eq(vecx_fn(cap)(v), 4ULL);
    same = vecx_fn(grow)(v, 4);
    expect_eq(same, v);

    // Growing preserves elements and zeros new capacity slots.
    v = vecx_fn(grow)(v, 10);
    require_not_null(v);
    expect_eq(vecx_fn(len)(v), 4ULL);
    expect_eq(vecx_fn(cap)(v), 10ULL);
    for (size_t i = 0; i < 4; ++i)
        expect_eq_f(v->vals[i], (vecx_type) (i + 10), "i=%zu", i);
    for (size_t i = 4; i < 10; ++i)
        expect_eq_f(v->vals[i], (vecx_type) 0, "zero tail i=%zu", i);

    vecx_fn(free)(v);
}

static void vecx_check(append)(void)
{
    struct vecx_name *v = vecx_fn(append)(nullptr, (vecx_type) 13);
    require_not_null(v);
    expect_eq(vecx_fn(len)(v), 1ULL);
    expect_ge(vecx_fn(cap)(v), 1ULL);
    expect_eq(v->vals[0], (vecx_type) 13);

    // Cascade appends beyond cap.
    constexpr size_t total = 200;
    for (size_t i = 1; i < total; ++i)
        v = vecx_fn(append)(v, (vecx_type) ((i * 7 + 3) & (vecx_max)));
    expect_eq(vecx_fn(len)(v), total);
    expect_ge(vecx_fn(cap)(v), total);

    expect_eq(v->vals[0], (vecx_type) 13);
    for (size_t i = 1; i < total; ++i) {
        vecx_type exp = (vecx_type) ((i * 7 + 3) & (vecx_max));
        expect_eq_f(v->vals[i], exp, "tail i=%zu", i);
    }

    vecx_fn(free)(v);
}

static void vecx_check(clone)(void)
{
    struct vecx_name *a = vecx_fn(alloc)(8);
    require_not_null(a);
    for (size_t i = 0; i < 5; ++i)
        a = vecx_fn(append)(a, (vecx_type) (i * 11 + 1));

    struct vecx_name *b = vecx_fn(clone)(a);
    require_not_null(b);
    expect_ne(a, b);
    expect_eq(vecx_fn(len)(b), 5ULL);
    expect_eq(vecx_fn(cap)(b), 8ULL);
    expect(vecx_fn(eq)(a, b));

    // Mutating clone leaves source untouched.
    b->vals[0] ^= 1;
    b = vecx_fn(append)(b, 99);
    expect_eq(vecx_fn(len)(a), 5ULL);
    expect_eq(a->vals[0], (vecx_type) 1);
    expect(!vecx_fn(eq)(a, b));

    vecx_fn(free)(b);
    vecx_fn(free)(a);
}

static void vecx_check(eq)(void)
{
    struct vecx_name *a = vecx_fn(alloc)(8);
    require_not_null(a);
    for (size_t i = 0; i < 5; ++i)
        a = vecx_fn(append)(a, (vecx_type) (i * 11 + 1));

    struct vecx_name *b = vecx_fn(clone)(a);
    require_not_null(b);
    expect(vecx_fn(eq)(a, b));
    expect(vecx_fn(eq)(a, a));
    expect(!vecx_fn(eq)(a, nullptr));
    expect(!vecx_fn(eq)(nullptr, a));

    // Different cap, identical len and vals => equal.
    struct vecx_name *c = vecx_fn(alloc)(32);
    for (size_t i = 0; i < 5; ++i)
        c = vecx_fn(append)(c, (vecx_type) (i * 11 + 1));
    expect(vecx_fn(eq)(a, c));

    // Different values at head, middle, tail => not equal.
    b->vals[0] ^= 1;
    expect(!vecx_fn(eq)(a, b));
    b->vals[0] ^= 1;
    b->vals[2] ^= 1;
    expect(!vecx_fn(eq)(a, b));
    b->vals[2] ^= 1;
    b->vals[4] ^= 1;
    expect(!vecx_fn(eq)(a, b));
    b->vals[4] ^= 1;
    expect(vecx_fn(eq)(a, b));

    // Different len => not equal.
    b = vecx_fn(append)(b, 0);
    expect(!vecx_fn(eq)(a, b));
    expect(!vecx_fn(eq)(b, a));

    vecx_fn(free)(c);
    vecx_fn(free)(b);
    vecx_fn(free)(a);
}


// -----------------------------------------------------------------------------
// sort
// -----------------------------------------------------------------------------

static int vecx_fn(test_cmp_ctx)(const void *l, const void *r, void *raw)
{
    struct vec_sort_ctx *ctx = raw;
    ctx->calls++;
    vecx_type lhs = *((const vecx_type *) l) ^ (vecx_type) ctx->xor_mask;
    vecx_type rhs = *((const vecx_type *) r) ^ (vecx_type) ctx->xor_mask;
    int ord = lhs == rhs ? 0 : (lhs < rhs ? -1 : 1);
    return ctx->desc ? -ord : ord;
}

static void vecx_check(sort)(void)
{
    // Single-element sort is safe.
    struct vecx_name *s1 = vecx_fn(append)(nullptr, (vecx_type) 77);
    vecx_fn(sort)(s1);
    expect_eq(s1->vals[0], (vecx_type) 77);
    vecx_fn(free)(s1);

    // Extreme values + duplicates test overflow-free comparator.
    static constexpr vecx_type extremes[] = {
        (vecx_max), 0, (vecx_type) ((vecx_max) / 2), 1, (vecx_max),
        (vecx_type) ((vecx_max) - 1), 0, (vecx_type) ((vecx_max) / 2 + 1),
    };
    struct vecx_name *v = nullptr;
    for (size_t i = 0; i < array_len(extremes); ++i)
        v = vecx_fn(append)(v, extremes[i]);
    vecx_fn(sort)(v);
    for (size_t i = 1; i < vecx_fn(len)(v); ++i)
        expect_le_f(v->vals[i - 1], v->vals[i], "i=%zu", i);

    // Deterministic RNG multi-element sort.
    struct rng rng = make_rng(0);
    vecx_fn(free)(v);
    v = nullptr;
    constexpr size_t n = 64;
    for (size_t i = 0; i < n; ++i)
        v = vecx_fn(append)(v, (vecx_type) rng_step(&rng));

    vecx_fn(sort)(v);
    for (size_t i = 1; i < n; ++i)
        expect_le_f(v->vals[i - 1], v->vals[i], "asc i=%zu", i);

    vecx_fn(free)(v);
}

static void vecx_check(sort_fn)(void)
{
    // Single-element sort_fn performs zero comparisons.
    struct vecx_name *s1 = vecx_fn(append)(nullptr, (vecx_type) 77);
    struct vec_sort_ctx ctx = { .xor_mask = 0, .desc = true, .calls = 0 };
    vecx_fn(sort_fn)(s1, vecx_fn(test_cmp_ctx), &ctx);
    expect_eq(ctx.calls, 0ULL);
    expect_eq(s1->vals[0], (vecx_type) 77);
    vecx_fn(free)(s1);

    // Deterministic RNG multi-element sort_fn with ctx.
    struct rng rng = make_rng(0);
    struct vecx_name *v = nullptr;
    constexpr size_t n = 64;
    for (size_t i = 0; i < n; ++i)
        v = vecx_fn(append)(v, (vecx_type) rng_step(&rng));

    ctx = (struct vec_sort_ctx) {
        .xor_mask = (vecx_type) 0x5a5a5a5a5a5a5a5aULL,
        .desc = true,
        .calls = 0,
    };
    vecx_fn(sort_fn)(v, vecx_fn(test_cmp_ctx), &ctx);
    expect_gt(ctx.calls, 0ULL);
    for (size_t i = 1; i < n; ++i) {
        vecx_type prev = v->vals[i - 1] ^ (vecx_type) ctx.xor_mask;
        vecx_type curr = v->vals[i] ^ (vecx_type) ctx.xor_mask;
        expect_ge_f(prev, curr, "desc xor i=%zu", i);
    }

    vecx_fn(free)(v);
}

#ifdef vecx_save

// -----------------------------------------------------------------------------
// save
// -----------------------------------------------------------------------------

#define vecx_save_write vecx_cat(save_write, vecx_name)
#define vecx_save_read  vecx_cat(save_read, vecx_name)
#define vecx_save_magic vecx_cat(save_magic, vecx_name)

static void vecx_check(save_load)(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    // 1. nullptr round-trip, including overwriting a non-null target.
    save_mem_reset(save);
    vecx_save_write(save, nullptr);
    save_mem_reset(save);
    struct vecx_name *loaded = vecx_fn(append)(nullptr, (vecx_type) 123);
    expect(vecx_save_read(save, &loaded));
    expect_null(loaded);

    // 2. alloc(0) empty vector round-trip.
    struct vecx_name *z = vecx_fn(alloc)(0);
    save_mem_reset(save);
    vecx_save_write(save, z);
    save_mem_reset(save);
    expect(vecx_save_read(save, &loaded));
    expect(vecx_fn(eq)(loaded, z));
    vecx_fn(free)(z);
    vecx_fn(free)(loaded);
    loaded = nullptr;

    // 3. Allocated but len == 0.
    struct vecx_name *res = vecx_fn(alloc)(6);
    save_mem_reset(save);
    vecx_save_write(save, res);
    save_mem_reset(save);
    expect(vecx_save_read(save, &loaded));
    require_not_null(loaded);
    expect_eq(vecx_fn(len)(loaded), 0ULL);
    expect_eq(vecx_fn(cap)(loaded), 6ULL);
    vecx_fn(free)(res);

    // 4. Single element into existing loaded vec.
    struct vecx_name *one = vecx_fn(append)(nullptr, (vecx_type) (vecx_max));
    save_mem_reset(save);
    vecx_save_write(save, one);
    save_mem_reset(save);
    expect(vecx_save_read(save, &loaded));
    expect(vecx_fn(eq)(loaded, one));
    vecx_fn(free)(one);

    // 5. Multi-element round-trip.
    struct vecx_name *many = nullptr;
    for (size_t i = 0; i < 100; ++i)
        many = vecx_fn(append)(many, (vecx_type) (i * 97 + 13));
    save_mem_reset(save);
    vecx_save_write(save, many);
    save_mem_reset(save);
    expect(vecx_save_read(save, &loaded));
    expect(vecx_fn(eq)(loaded, many));
    expect_eq(vecx_fn(cap)(loaded), vecx_fn(cap)(many));

    vecx_fn(free)(many);
    vecx_fn(free)(loaded);
    save_mem_free(save);
}

static void vecx_check(load_corruption)(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    struct vecx_name *many = nullptr;
    for (size_t i = 0; i < 100; ++i)
        many = vecx_fn(append)(many, (vecx_type) (i * 97 + 13));
    save_mem_reset(save);
    vecx_save_write(save, many);
    size_t written = save_len(save);

    // 1. Corrupted start magic.
    uint8_t *bytes = save_bytes(save);
    uint8_t orig_start = bytes[0];
    bytes[0] ^= 0x55;
    save_mem_reset(save);
    struct vecx_name *bad = nullptr;
    expect(!vecx_save_read(save, &bad));
    expect_null(bad);
    bytes[0] = orig_start;

    // 2. Corrupted trailing magic.
    size_t end_off = written - 1;
    uint8_t orig_end = bytes[end_off];
    bytes[end_off] ^= 0x55;
    save_mem_reset(save);
    expect(!vecx_save_read(save, &bad));
    expect_null(bad);
    bytes[end_off] = orig_end;

    // 3. Bogus huge cap with len == 0 fails without huge allocation.
    save_mem_reset(save);
    save_write_magic(save, vecx_save_magic);
    save_write_value(save, (uint32_t) 0);
    save_write_value(save, UINT32_MAX);
    save_write_magic(save, vecx_save_magic);
    save_mem_reset(save);
    expect(!vecx_save_read(save, &bad));
    expect_null(bad);

    vecx_fn(free)(many);
    save_mem_free(save);
}

#undef vecx_save_write
#undef vecx_save_read
#undef vecx_save_magic

#endif


// -----------------------------------------------------------------------------
// footer
// -----------------------------------------------------------------------------

#undef vecx_cat_impl
#undef vecx_cat
#undef vecx_fn
#undef vecx_check

#undef vecx_name
#undef vecx_type
#undef vecx_max
#undef vecx_save
