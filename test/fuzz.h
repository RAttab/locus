/* fuzz.h
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr uint64_t test_fuzz_default_seed = 0x4c4f43555346555aULL;
constexpr uint64_t test_fuzz_default_timeout_ms = 5000;

enum test_fuzz_mode : uint8_t
{
    test_fuzz_mode_prng = 0,
    test_fuzz_mode_input,
    test_fuzz_mode_afl,
};

struct test_fuzz_watchdog
{
    bool started;
    bool stop;
    pthread_t thread;
    pthread_mutex_t mu;
    pthread_cond_t cv;

    locus_atomic(bool) active;
    locus_atomic(uint64_t) tick;
    locus_atomic(size_t) iter;

    const char *case_name;
    const char *prog;
    enum test_fuzz_mode mode;
    uint64_t root_seed;
    uint64_t case_seed;
    size_t iters;
    const char *input_path;
    size_t input_len;
    int out_fd;
};

struct test_fuzz_state
{
    enum test_fuzz_mode mode;
    uint64_t root_seed;
    size_t iters_override;
    uint64_t timeout_ms;
    size_t seq;
    bool afl_init;
    struct
    {
        uint8_t *data;
        size_t len;
        const char *path;
    } input;
    struct test_fuzz_watchdog watchdog;
};


// -----------------------------------------------------------------------------
// loop
// -----------------------------------------------------------------------------

enum test_fuzz_phase : uint8_t
{
    test_fuzz_phase_init = 0,
    test_fuzz_phase_running,
    test_fuzz_phase_done,
};

struct test_fuzz
{
    struct test_loc loc;
    enum test_fuzz_mode mode;
    enum test_fuzz_phase phase;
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
    } input;
};

[[nodiscard]] struct test_fuzz test_fuzz_open_at(
        struct test_loc loc, size_t default_iters);

#define test_fuzz_open(default_iters) \
    test_fuzz_open_at(test_loc_here(), (default_iters))

bool test_fuzz_next(struct test_fuzz *fz);
void test_fuzz_close(struct test_fuzz *fz);

bool test_fuzz_input(struct test_fuzz *fz, const uint8_t **data, size_t *len);
bool test_fuzz_eof(const struct test_fuzz *fz);


// -----------------------------------------------------------------------------
// scalars & ranges
// -----------------------------------------------------------------------------

uint64_t test_fuzz_u64(struct test_fuzz *fz);
uint32_t test_fuzz_u32(struct test_fuzz *fz);
bool test_fuzz_bool(struct test_fuzz *fz);
bool test_fuzz_chance(struct test_fuzz *fz, uint32_t num, uint32_t den);

uint64_t test_fuzz_range(struct test_fuzz *fz, uint64_t min, uint64_t max);
int64_t test_fuzz_irange(struct test_fuzz *fz, int64_t min, int64_t max);
size_t test_fuzz_index(struct test_fuzz *fz, size_t len);
double test_fuzz_f64(struct test_fuzz *fz, double min, double max);

uint64_t test_fuzz_edge_u64(struct test_fuzz *fz);
int64_t test_fuzz_edge_i64(struct test_fuzz *fz);
size_t test_fuzz_len(struct test_fuzz *fz, size_t min, size_t max);

size_t test_fuzz_pick(struct test_fuzz *fz, const uint32_t *weights, size_t len);
size_t test_fuzz_pick_stride(
        struct test_fuzz *fz,
        const void *items,
        size_t len,
        size_t stride,
        size_t weight_off);


// -----------------------------------------------------------------------------
// buffers, text, & mutators
// -----------------------------------------------------------------------------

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
// op tables
// -----------------------------------------------------------------------------

#define test_fuzz_op_t(state_t)                                     \
    struct                                                          \
    {                                                               \
        uint32_t weight;                                            \
        const char *name;                                           \
        void (*fn)(struct test_fuzz *, state_t *);                  \
    }

#define test_fuzz_pick_op(fz, ops)                                  \
    (&(ops)[test_fuzz_pick_stride(                                  \
        (fz), (ops), array_len(ops), sizeof((ops)[0]),              \
        offsetof(typeof((ops)[0]), weight))])

#define test_fuzz_steps_impl(_fz, _state, _ops, _min, _max,             \
                             ufz, ustate, usteps, ustep, uop, ...)      \
    do {                                                                \
        struct test_fuzz *ufz = (_fz);                                  \
        auto ustate = (_state);                                         \
        size_t usteps = (size_t) test_fuzz_range(ufz, (_min), (_max));  \
        for (size_t ustep = 0;                                          \
             ustep < usteps && !test_failed() && !test_fuzz_eof(ufz);   \
             ++ustep)                                                   \
        {                                                               \
            auto uop = test_fuzz_pick_op(ufz, _ops);                    \
            test_scope("step=%zu op=%s", ustep, uop->name) {            \
                uop->fn(ufz, ustate);                                   \
                __VA_OPT__(__VA_ARGS__(test_loc_here(), ustate);)       \
            }                                                           \
        }                                                               \
    } while (false)

#define test_fuzz_steps(_fz, _state, _ops, _min, _max, ...)             \
    test_fuzz_steps_impl(                                               \
            (_fz), (_state), (_ops), (_min), (_max),                    \
            locus_unique(fz), locus_unique(state), locus_unique(steps), \
            locus_unique(step), locus_unique(op) __VA_OPT__(,) __VA_ARGS__)
