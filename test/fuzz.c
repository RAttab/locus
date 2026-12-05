/* fuzz.c
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

static bool test_fuzz_afl(void)
{
    return test_ctx.fuzz.mode == test_fuzz_mode_afl;
}

static void test_fuzz_case_reset(void)
{
    test_ctx.fuzz.seq = 0;
}


// -----------------------------------------------------------------------------
// watchdog
// -----------------------------------------------------------------------------

static bool test_watchdog_enabled(void)
{
    return test_ctx.fuzz.mode != test_fuzz_mode_afl &&
           test_ctx.fuzz.timeout_ms > 0;
}

static uint64_t test_monotonic_ns(void)
{
    struct timespec ts = {0};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000000ULL + (uint64_t) ts.tv_nsec;
}

static struct timespec test_watchdog_deadline(struct timespec now, uint64_t wait_ms)
{
    uint64_t ns = (uint64_t) now.tv_nsec + wait_ms * 1000000ULL;
    return (struct timespec) {
        .tv_sec = now.tv_sec + (time_t) (ns / 1000000000ULL),
        .tv_nsec = (long) (ns % 1000000000ULL),
    };
}

[[noreturn]] static void test_watchdog_abort(
        const struct test_watchdog *wd,
        uint64_t timeout_ms)
{
    const char *name = wd->case_name ? wd->case_name : "<unknown>";
    const char *prog = wd->prog ? wd->prog : "test";
    int fd = wd->out_fd >= 0 ? wd->out_fd : STDERR_FILENO;

    if (!wd->in_fuzz) {
        dprintf(fd,
                "[TEST] %s timed out after %" PRIu64 " ms\n"
                "  repro: %s -x %s\n",
                name, timeout_ms,
                prog, name);
    }
    else if (wd->mode == test_fuzz_mode_input) {
        const char *input = wd->input_path ? wd->input_path : "<mem>";
        dprintf(fd,
                "[FUZZ] %s timed out after %" PRIu64 " ms (input=%s len=%zu)\n"
                "  repro: %s -x %s --input %s\n",
                name, timeout_ms, input, wd->input_len,
                prog, name, input);
    }
    else {
        dprintf(fd,
                "[FUZZ] %s timed out after %" PRIu64 " ms at iter=%zu/%zu "
                "(seed=0x%016" PRIx64 " case=0x%016" PRIx64 ")\n"
                "  repro: %s -x %s --seed 0x%016" PRIx64 " --iters %zu\n",
                name, timeout_ms, wd->iter, wd->iters,
                wd->root_seed, wd->case_seed,
                prog, name, wd->root_seed, wd->iter + 1);
    }

    abort();
}

static void *test_watchdog_main(void *arg)
{
    struct test_watchdog *wd = arg;
    pthread_mutex_lock(&wd->mu);

    uint64_t timeout_ms = wd->timeout_ms;
    uint64_t timeout_ns = 0;
    if (ckd_mul(&timeout_ns, timeout_ms, 1000000ULL))
        timeout_ns = UINT64_MAX;
    uint64_t poll_ms = locus_bound(timeout_ms / 4, 1ULL, 50ULL);

    while (!wd->stop) {
        struct timespec now = {0};
        clock_gettime(CLOCK_MONOTONIC, &now);
        struct timespec deadline = test_watchdog_deadline(now, poll_ms);

        int rc = pthread_cond_timedwait(&wd->cv, &wd->mu, &deadline);
        if (wd->stop) break;
        if (rc != 0 && rc != ETIMEDOUT) continue;
        if (!wd->active) continue;

        uint64_t now_ns = test_monotonic_ns();
        if (now_ns <= wd->armed_ns || (now_ns - wd->armed_ns) < timeout_ns)
            continue;

        test_watchdog_abort(wd, timeout_ms);
    }

    pthread_mutex_unlock(&wd->mu);
    return nullptr;
}

static void test_watchdog_ensure_started(struct test_watchdog *wd)
{
    if (wd->started) return;

    if (pthread_mutex_init(&wd->mu, nullptr) != 0) {
        fprintf(test_out(), "error: failed to init test watchdog mutex\n");
        abort();
    }

    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr) != 0) {
        fprintf(test_out(), "error: failed to init test watchdog condattr\n");
        abort();
    }
    if (pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) != 0 ||
        pthread_cond_init(&wd->cv, &attr) != 0)
    {
        pthread_condattr_destroy(&attr);
        fprintf(test_out(), "error: failed to init test watchdog cond\n");
        abort();
    }
    pthread_condattr_destroy(&attr);

    pthread_mutex_lock(&wd->mu);
    wd->stop = false;
    wd->active = false;
    wd->in_fuzz = false;
    wd->timeout_ms = test_ctx.fuzz.timeout_ms;
    if (pthread_create(&wd->thread, nullptr, test_watchdog_main, wd) != 0) {
        pthread_mutex_unlock(&wd->mu);
        fprintf(test_out(), "error: failed to spawn test watchdog thread\n");
        abort();
    }
    wd->started = true;
    pthread_mutex_unlock(&wd->mu);
}

static void test_watchdog_begin_case(const char *case_name)
{
    if (!test_watchdog_enabled()) return;

    struct test_watchdog *wd = &test_ctx.watchdog;
    test_watchdog_ensure_started(wd);

    pthread_mutex_lock(&wd->mu);
    wd->case_name = case_name;
    wd->prog = test_ctx.runner.prog;
    wd->out_fd = test_ctx.err.out ? fileno(test_ctx.err.out) : STDERR_FILENO;
    wd->in_fuzz = false;
    wd->iter = 0;
    wd->mode = test_ctx.fuzz.mode;
    wd->root_seed = test_ctx.fuzz.root_seed;
    wd->case_seed = 0;
    wd->iters = 0;
    wd->input_path = test_ctx.fuzz.input.path;
    wd->input_len = 0;
    wd->armed_ns = test_monotonic_ns();
    wd->active = true;
    pthread_mutex_unlock(&wd->mu);
}

static void test_watchdog_bind_fuzz(const struct test_fuzz *fz)
{
    if (!test_watchdog_enabled()) return;

    struct test_watchdog *wd = &test_ctx.watchdog;
    pthread_mutex_lock(&wd->mu);
    wd->mode = fz->mode;
    wd->root_seed = fz->root_seed;
    wd->case_seed = fz->case_seed;
    wd->iters = fz->iters;
    wd->input_path = test_ctx.fuzz.input.path;
    wd->input_len = fz->input.len;
    pthread_mutex_unlock(&wd->mu);
}

static void test_watchdog_arm_fuzz(size_t iter)
{
    if (!test_watchdog_enabled()) return;

    struct test_watchdog *wd = &test_ctx.watchdog;
    pthread_mutex_lock(&wd->mu);
    wd->in_fuzz = true;
    wd->iter = iter;
    wd->armed_ns = test_monotonic_ns();
    wd->active = true;
    pthread_mutex_unlock(&wd->mu);
}

static void test_watchdog_leave_fuzz(void)
{
    if (!test_watchdog_enabled()) return;

    struct test_watchdog *wd = &test_ctx.watchdog;
    pthread_mutex_lock(&wd->mu);
    wd->in_fuzz = false;
    wd->armed_ns = test_monotonic_ns();
    pthread_mutex_unlock(&wd->mu);
}

static void test_watchdog_end_case(void)
{
    if (!test_watchdog_enabled()) return;

    struct test_watchdog *wd = &test_ctx.watchdog;
    pthread_mutex_lock(&wd->mu);
    wd->active = false;
    wd->in_fuzz = false;
    wd->case_name = nullptr;
    pthread_mutex_unlock(&wd->mu);
}

static void test_watchdog_shutdown(void)
{
    struct test_watchdog *wd = &test_ctx.watchdog;
    if (!wd->started) return;

    pthread_mutex_lock(&wd->mu);
    wd->active = false;
    wd->in_fuzz = false;
    wd->stop = true;
    pthread_cond_signal(&wd->cv);
    pthread_mutex_unlock(&wd->mu);

    pthread_join(wd->thread, nullptr);
    pthread_cond_destroy(&wd->cv);
    pthread_mutex_destroy(&wd->mu);
    *wd = (struct test_watchdog) {0};
}

static void test_fuzz_shutdown(void)
{
    test_watchdog_shutdown();
    free(test_ctx.fuzz.input.data);
    test_ctx.fuzz = (struct test_fuzz_state) {
        .root_seed = test_fuzz_default_seed,
        .timeout_ms = test_default_timeout_ms,
    };
}


// -----------------------------------------------------------------------------
// afl
// -----------------------------------------------------------------------------

#ifdef __AFL_COMPILER

__AFL_FUZZ_INIT();

static bool test_afl_supported(void) { return true; }

static void test_afl_init(void)
{
    if (test_ctx.fuzz.afl_init) return;
    __AFL_INIT();
    test_ctx.fuzz.afl_init = true;
}

static bool test_afl_next(const uint8_t **data, size_t *len)
{
    if (!__AFL_LOOP(10000)) return false;
    *data = (const uint8_t *) __AFL_FUZZ_TESTCASE_BUF;
    *len = (size_t) __AFL_FUZZ_TESTCASE_LEN;
    return true;
}

#else

static bool test_afl_supported(void) { return false; }
static void test_afl_init(void) {}
static bool test_afl_next(const uint8_t **, size_t *) { return false; }

#endif


// -----------------------------------------------------------------------------
// prng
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

static void test_fuzz_print_repro(const struct test_fuzz *fz)
{
    const char *name = test_ctx.runner.case_name ? test_ctx.runner.case_name : "<unknown>";
    const char *prog = test_ctx.runner.prog ? test_ctx.runner.prog : "test";
    fprintf(test_out(),
            "[FUZZ] %s failed at iter=%zu/%zu (seed=0x%016" PRIx64 " case=0x%016" PRIx64 ")\n"
            "  repro: %s -x %s --seed 0x%016" PRIx64 " --iters %zu\n",
            name, fz->iter, fz->iters, fz->root_seed, fz->case_seed,
            prog, name, fz->root_seed, fz->iter + 1);
}


// -----------------------------------------------------------------------------
// loop
// -----------------------------------------------------------------------------

static bool test_fuzz_has_bytes(const struct test_fuzz *fz)
{
    return fz->mode != test_fuzz_mode_prng;
}

struct test_fuzz test_fuzz_open_at(struct test_loc loc, size_t default_iters)
{
    struct test_fuzz fz = {
        .loc = loc,
        .mode = test_ctx.fuzz.mode,
        .phase = test_fuzz_phase_init,
        .root_seed = test_ctx.fuzz.root_seed,
        .start_failures = test_ctx.asserts.case_failures,
    };

    size_t seq = test_ctx.fuzz.seq++;
    fz.case_seed = test_splitmix64_mix(
            fz.root_seed ^ test_fnv1a_64(test_ctx.runner.case_name) ^ seq);

    uint64_t sm = fz.case_seed;
    for (size_t i = 0; i < 4; ++i)
        fz.state[i] = test_splitmix64(&sm);

    if (fz.mode == test_fuzz_mode_afl) {
        test_afl_init();
        return fz;
    }

    if (fz.mode == test_fuzz_mode_input) {
        fz.input.data = test_ctx.fuzz.input.data;
        fz.input.len = test_ctx.fuzz.input.len;
        fz.iters = 1;
    }
    else {
        fz.iters = test_ctx.fuzz.iters_override
            ? test_ctx.fuzz.iters_override
            : default_iters;
        if (fz.iters == 0) fz.iters = 1;
    }

    test_watchdog_bind_fuzz(&fz);
    return fz;
}

bool test_fuzz_next(struct test_fuzz *fz)
{
    assert(fz);
    if (fz->phase == test_fuzz_phase_done) {
        test_watchdog_leave_fuzz();
        return false;
    }

    if (fz->phase == test_fuzz_phase_running) {
        if (fz->mode != test_fuzz_mode_afl) test_scope_pop();
        if (test_ctx.asserts.case_failures > fz->start_failures) {
            test_watchdog_leave_fuzz();
            if (fz->mode == test_fuzz_mode_prng) test_fuzz_print_repro(fz);
            fz->phase = test_fuzz_phase_done;
            return false;
        }
        fz->iter++;
    }
    else if (test_ctx.asserts.case_failures > fz->start_failures) {
        test_watchdog_leave_fuzz();
        fz->phase = test_fuzz_phase_done;
        return false;
    }

    if (fz->mode == test_fuzz_mode_afl) {
        if (!test_afl_next(&fz->input.data, &fz->input.len)) {
            fz->phase = test_fuzz_phase_done;
            return false;
        }
        fz->input.pos = 0;
        fz->phase = test_fuzz_phase_running;
        return true;
    }

    if (fz->iter >= fz->iters) {
        test_watchdog_leave_fuzz();
        fz->phase = test_fuzz_phase_done;
        return false;
    }

    if (fz->mode == test_fuzz_mode_input) {
        fz->input.pos = 0;
        test_scope_push(fz->loc, "fuzz input=%s len=%zu",
                test_ctx.fuzz.input.path ? test_ctx.fuzz.input.path : "<mem>",
                fz->input.len);
    }
    else {
        test_scope_push(fz->loc, "fuzz iter=%zu/%zu seed=0x%016" PRIx64,
                fz->iter, fz->iters, fz->root_seed);
    }

    fz->phase = test_fuzz_phase_running;
    test_watchdog_arm_fuzz(fz->iter);
    return true;
}

void test_fuzz_close(struct test_fuzz *fz)
{
    if (!fz) return;
    test_watchdog_leave_fuzz();

    if (fz->phase == test_fuzz_phase_running) {
        if (fz->mode != test_fuzz_mode_afl) test_scope_pop();
        if (fz->mode == test_fuzz_mode_prng &&
            test_ctx.asserts.case_failures > fz->start_failures)
        {
            test_fuzz_print_repro(fz);
        }
    }

    fz->phase = test_fuzz_phase_done;
}

bool test_fuzz_input(struct test_fuzz *fz, const uint8_t **data, size_t *len)
{
    assert(fz);
    if (!test_fuzz_has_bytes(fz)) return false;
    if (data) *data = fz->input.data;
    if (len) *len = fz->input.len;
    return true;
}

bool test_fuzz_eof(const struct test_fuzz *fz)
{
    assert(fz);
    return test_fuzz_has_bytes(fz) && fz->input.pos >= fz->input.len;
}


// -----------------------------------------------------------------------------
// scalars & ranges
// -----------------------------------------------------------------------------

static uint64_t test_fuzz_pull(struct test_fuzz *fz, size_t nbytes)
{
    assert(nbytes <= 8);
    uint8_t buf[8] = {0};
    test_fuzz_bytes(fz, buf, nbytes);

    uint64_t v = 0;
    for (size_t i = 0; i < nbytes; ++i)
        v |= (uint64_t) buf[i] << (i * 8);
    return v;
}

uint64_t test_fuzz_u64(struct test_fuzz *fz)
{
    assert(fz);
    return test_fuzz_pull(fz, 8);
}

uint32_t test_fuzz_u32(struct test_fuzz *fz)
{
    assert(fz);
    return (uint32_t) test_fuzz_pull(fz, 4);
}

bool test_fuzz_bool(struct test_fuzz *fz)
{
    assert(fz);
    return (test_fuzz_pull(fz, 1) & 1u) != 0;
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
    size_t nbytes = 8;
    if (span <= UINT8_MAX) nbytes = 1;
    else if (span <= UINT16_MAX) nbytes = 2;
    else if (span <= UINT32_MAX) nbytes = 4;

    uint64_t v = test_fuzz_pull(fz, nbytes);
    if (span == UINT64_MAX) return v;
    return min + (v % (span + 1));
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

    uint64_t mant = test_fuzz_pull(fz, 7) & ((1ULL << 53) - 1);
    double t = (double) mant * 0x1.0p-53;

    double diff = max - min;
    double val = isfinite(diff)
        ? min + t * diff
        : 2.0 * (min * 0.5 + t * (max * 0.5 - min * 0.5));
    if (val < min) return min;
    if (val > max) return max;
    return val;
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

size_t test_fuzz_pick_stride(
        struct test_fuzz *fz,
        const void *items,
        size_t len,
        size_t stride,
        size_t weight_off)
{
    assert(fz);
    assert(items && len > 0 && stride >= sizeof(uint32_t));

    const uint8_t *base = items;
    uint64_t total = 0;
    for (size_t i = 0; i < len; ++i) {
        uint32_t w = 0;
        memcpy(&w, base + i * stride + weight_off, sizeof(w));
        total += w;
    }
    assert(total > 0);

    uint64_t target = test_fuzz_range(fz, 0, total - 1);
    uint64_t acc = 0;
    for (size_t i = 0; i < len; ++i) {
        uint32_t w = 0;
        memcpy(&w, base + i * stride + weight_off, sizeof(w));
        acc += w;
        if (target < acc) return i;
    }
    return len - 1;
}

size_t test_fuzz_pick(struct test_fuzz *fz, const uint32_t *weights, size_t len)
{
    return test_fuzz_pick_stride(fz, weights, len, sizeof(weights[0]), 0);
}


// -----------------------------------------------------------------------------
// buffers, text, & mutators
// -----------------------------------------------------------------------------

void test_fuzz_bytes(struct test_fuzz *fz, void *dst, size_t len)
{
    assert(fz);
    if (len == 0) return;
    assert(dst);

    uint8_t *out = dst;
    if (test_fuzz_has_bytes(fz)) {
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
// cli helpers
// -----------------------------------------------------------------------------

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

static bool test_parse_timeout(const char *arg, uint64_t *out)
{
    if (!arg || arg[0] < '0' || arg[0] > '9') return false;

    errno = 0;
    char *end = nullptr;
    unsigned long long val = strtoull(arg, &end, 10);
    if (errno == ERANGE || !end || *end != '\0') return false;

    *out = (uint64_t) val;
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

static bool test_fuzz_init(
        uint64_t root_seed,
        size_t iters_override,
        uint64_t timeout_ms,
        const char *input_path,
        bool afl)
{
    uint8_t *input_data = nullptr;
    size_t input_len = 0;
    if (input_path && !test_read_input_file(input_path, &input_data, &input_len))
        return false;

    enum test_fuzz_mode mode = test_fuzz_mode_prng;
    if (afl) mode = test_fuzz_mode_afl;
    else if (input_path) mode = test_fuzz_mode_input;

    test_ctx.fuzz = (struct test_fuzz_state) {
        .mode = mode,
        .root_seed = root_seed,
        .iters_override = iters_override,
        .timeout_ms = timeout_ms,
        .input = {
            .data = input_data,
            .len = input_len,
            .path = input_path,
        },
    };
    return true;
}
