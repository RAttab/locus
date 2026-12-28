/* rng_test.c
   Rémi Attab (remi.attab@gmail.com), 01 May 2023
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// histo
// -----------------------------------------------------------------------------

constexpr size_t rng_histo_range = 100;
constexpr size_t rng_histo_iters = 1000000;

struct rng_histo
{
    size_t n, max;
    uint64_t min_val, max_val;
    double sum, sum_sq;
    size_t buckets[rng_histo_range];
};

static void rng_histo_reset(struct rng_histo *histo)
{
    *histo = (struct rng_histo) { .min_val = UINT64_MAX };
}

static bool rng_histo_add(struct rng_histo *histo, uint64_t value)
{
    if (value >= rng_histo_range) return false;

    histo->buckets[value]++;
    histo->max = locus_max(histo->max, histo->buckets[value]);
    histo->min_val = locus_min(histo->min_val, value);
    histo->max_val = locus_max(histo->max_val, value);
    histo->sum += (double) value;
    histo->sum_sq += (double) value * (double) value;
    histo->n++;
    return true;
}

static void rng_histo_dump(const struct rng_histo *histo, const char *title)
{
    constexpr size_t rows = 20;
    constexpr size_t cols = 100;

    if (histo->max == 0) return;

    char line[cols];

    {
        memset(line, '-', cols);
        size_t len = strlen(title);
        size_t pad = cols > len ? cols - len : 0;
        fprintf(stderr, "[ %s ] %.*s\n", title, (unsigned) pad, line);
    }

    size_t per = u64_ceil_div(rng_histo_range, rows);
    for (size_t row = 0; row < rows; ++row) {
        size_t sum = 0;
        for (size_t i = 0; i < per; ++i)
            sum += histo->buckets[i + (row * per)];

        size_t value = ((sum / per) * cols) / histo->max;
        if (value > cols) value = cols;

        memset(line, '=', value);
        memset(line + value, ' ', sizeof(line) - value);
        fprintf(stderr, "%02u | %.*s\n", (unsigned) (row * per), (unsigned) cols, line);
    }

    fprintf(stderr, "\n");
}

static void rng_check_dist(
        struct test_loc loc,
        const struct rng_histo *histo,
        const double *probs,
        const char *title)
{
    double mean_exp = 0.0;
    double sq_exp = 0.0;
    for (size_t k = 0; k < rng_histo_range; ++k) {
        mean_exp += (double) k * probs[k];
        sq_exp += (double) k * (double) k * probs[k];
    }
    double std_exp = sqrt(sq_exp - (mean_exp * mean_exp));

    double mean_got = histo->sum / (double) histo->n;
    double var_got = (histo->sum_sq / (double) histo->n) - (mean_got * mean_got);
    double std_got = sqrt(var_got > 0.0 ? var_got : 0.0);

    double chi2 = 0.0;
    for (size_t k = 0; k < rng_histo_range; ++k) {
        double exp_cnt = (double) histo->n * probs[k];
        double diff = (double) histo->buckets[k] - exp_cnt;
        chi2 += (diff * diff) / exp_cnt;
    }

    constexpr double chi2_max = 165.0; // df = 99, p < 4e-5
    bool ok = true;

    test_scope_push(loc, "dist=%s n=%zu mean=%.4f(exp=%.4f) std=%.4f(exp=%.4f) chi2=%.2f",
                    title, histo->n, mean_got, mean_exp, std_got, std_exp, chi2);

    ok &= expect_eq(histo->n, rng_histo_iters);
    ok &= expect_eq(histo->min_val, 0);
    ok &= expect_lt(histo->max_val, rng_histo_range);
    ok &= expect_near(mean_got, mean_exp, 0.25);
    ok &= expect_near(std_got, std_exp, 0.25);
    ok &= expect_lt(chi2, chi2_max);

    test_scope_pop();

    if (!ok) rng_histo_dump(histo, title);
}


// -----------------------------------------------------------------------------
// checks
// -----------------------------------------------------------------------------

static void t_rng_dist_uni(void)
{
    struct rng_histo histo = {0};
    rng_histo_reset(&histo);

    struct rng rng = make_rng(0);
    for (size_t it = 0; it < rng_histo_iters; ++it)
        require(rng_histo_add(&histo, rng_uni(&rng, 0, rng_histo_range)));

    double probs[rng_histo_range] = {0};
    for (size_t k = 0; k < rng_histo_range; ++k)
        probs[k] = 1.0 / (double) rng_histo_range;

    rng_check_dist(test_loc_here(), &histo, probs, "uni");
}

static void t_rng_dist_exp(void)
{
    struct rng_histo histo = {0};
    rng_histo_reset(&histo);

    struct rng rng = make_rng(0);
    for (size_t it = 0; it < rng_histo_iters; ++it)
        require(rng_histo_add(&histo, rng_exp(&rng, 0, rng_histo_range)));

    double probs[rng_histo_range] = {0};
    double tail_sum = 0.0;
    for (size_t k = rng_histo_range; k > 0; --k) {
        tail_sum += 1.0 / (double) k;
        probs[k - 1] = tail_sum / (double) rng_histo_range;
    }

    rng_check_dist(test_loc_here(), &histo, probs, "exp");
}

static void t_rng_dist_norm(void)
{
    struct rng_histo histo = {0};
    rng_histo_reset(&histo);

    struct rng rng = make_rng(0);
    for (size_t it = 0; it < rng_histo_iters; ++it)
        require(rng_histo_add(&histo, rng_norm(&rng, 0, rng_histo_range)));

    double probs[rng_histo_range] = {0};
    double total = (double) rng_histo_range * (double) rng_histo_range;
    for (size_t k = 0; k < rng_histo_range; ++k) {
        size_t s0 = 2 * k;
        size_t s1 = s0 + 1;
        size_t c0 = s0 < rng_histo_range ? (s0 + 1) : ((2 * rng_histo_range) - 1 - s0);
        size_t c1 = s1 < rng_histo_range ? (s1 + 1) : ((2 * rng_histo_range) - 1 - s1);
        probs[k] = (double) (c0 + c1) / total;
    }

    rng_check_dist(test_loc_here(), &histo, probs, "norm");
}

static void t_rng_determinism(void)
{
    expect_eq(rng_max(), UINT64_MAX);

    struct rng a = make_rng(42);
    struct rng b = make_rng(42);
    struct rng c = make_rng(99);

    size_t diff_count = 0;
    for (size_t i = 0; i < 100; ++i) {
        uint64_t va = rng_step(&a);
        uint64_t vb = rng_step(&b);
        uint64_t vc = rng_step(&c);
        expect_eq_f(va, vb, "step=%zu", i);
        if (va != vc) diff_count++;
    }
    expect_gt(diff_count, 90);
}

static void t_rng_bounds(void)
{
    struct rng rng = make_rng(0);

    for (size_t i = 0; i < 100; ++i) {
        expect_eq(rng_uni(&rng, 42, 43), 42);
        expect_eq(rng_exp(&rng, 42, 43), 42);
        expect_eq(rng_norm(&rng, 42, 43), 42);
        expect_eq(rng_exp(&rng, UINT64_MAX - 1, UINT64_MAX), UINT64_MAX - 1);
        expect_eq(rng_norm(&rng, UINT64_MAX - 1, UINT64_MAX), UINT64_MAX - 1);
    }

    for (size_t i = 0; i < 1000; ++i) {
        uint64_t lo = UINT64_MAX - 10;
        uint64_t e = rng_exp(&rng, lo, UINT64_MAX);
        uint64_t n = rng_norm(&rng, lo, UINT64_MAX);
        expect_ge(e, lo);
        expect_lt(e, UINT64_MAX);
        expect_ge(n, lo);
        expect_lt(n, UINT64_MAX);
        expect_lt(rng_exp(&rng, 0, UINT64_MAX), UINT64_MAX);
    }

    for (size_t i = 0; i < 10000; ++i) {
        uint64_t u = rng_uni(&rng, 50, 75);
        uint64_t e = rng_exp(&rng, 50, 75);
        uint64_t n = rng_norm(&rng, 50, 75);
        expect_ge(u, 50);
        expect_lt(u, 75);
        expect_ge(e, 50);
        expect_lt(e, 75);
        expect_ge(n, 50);
        expect_lt(n, 75);
    }
}

static void t_rng_prob_rate(void)
{
    struct rng rng = make_rng(0);

    for (size_t i = 0; i < 10000; ++i) {
        expect(!rng_prob(&rng, 0.0));
        expect(!rng_prob(&rng, -0.5));
        expect(!rng_prob(&rng, -INFINITY));
        expect(!rng_prob(&rng, NAN));
        expect(rng_prob(&rng, 1.0));
        expect(rng_prob(&rng, 1.5));
        expect(rng_prob(&rng, INFINITY));
    }

    constexpr double targets[] = { 0.25, 0.50, 0.75 };
    constexpr size_t samples = 100000;

    for (size_t t = 0; t < array_len(targets); ++t) {
        double p = targets[t];
        size_t hits = 0;
        for (size_t i = 0; i < samples; ++i) {
            if (rng_prob(&rng, p)) hits++;
        }

        double rate = (double) hits / (double) samples;
        expect_near_f(rate, p, 0.01, "prob=%.2f", p);
    }
}

static void t_rng_f64(void)
{
    struct rng a = make_rng(12345);
    struct rng b = make_rng(12345);

    double sum = 0.0;
    constexpr size_t samples = 100000;
    for (size_t i = 0; i < samples; ++i) {
        double va = rng_f64(&a);
        double vb = rng_f64(&b);
        expect_eq_f(va, vb, "step=%zu", i);
        expect_ge(va, 0.0);
        expect_lt(va, 1.0);
        sum += va;
    }

    expect_near(sum / (double) samples, 0.5, 0.01);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case rng_tests[] = {
    test_case(rng_dist_uni),
    test_case(rng_dist_exp),
    test_case(rng_dist_norm),
    test_case(rng_determinism),
    test_case(rng_bounds),
    test_case(rng_prob_rate),
    test_case(rng_f64),
};
