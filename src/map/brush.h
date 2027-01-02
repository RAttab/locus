/* brush.h
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants & enums
// -----------------------------------------------------------------------------

constexpr uint32_t map_brush_ppc = 32;
constexpr uint32_t map_brush_chunk_cells = 2;
constexpr uint32_t map_brush_chunk_px = 64;
constexpr size_t map_brush_chunk_bytes = 64 * 64;
constexpr size_t map_brush_max_chunks = 16384;
constexpr int32_t map_brush_chunk_limit = 1 << 23;
constexpr double map_brush_min_radius = 0.1;
constexpr double map_brush_max_radius = 16.0;

enum map_brush_mode : uint8_t
{
    map_brush_paint = 0,
    map_brush_erase,
    map_brush_smooth,
    map_brush_mode_len,
};
static_assert(sizeof(enum map_brush_mode) == 1);


// -----------------------------------------------------------------------------
// chunk & brush structs
// -----------------------------------------------------------------------------

struct map_brush_chunk
{
    int32_t cx, cy;
    uint32_t non_zero;
    locus_pad(4);
    uint64_t gen;
    alignas(8) uint8_t px[map_brush_chunk_bytes];
};
typedef arr(struct map_brush_chunk *) map_brush_chunk_arr;

struct map_brush
{
    map_id id, layer_id;
    struct strbuf name;
    struct map_asset_ref asset;
    struct { int32_t x, y; } origin; // Integer grid-cell anchor
    double scale;
    double angle;
    struct rgba tint;
    locus_pad(4);
    uint64_t gen;
    map_brush_chunk_arr chunks;
    struct htable chunk_index;       // map_brush_chunk_key(cx, cy) -> ix + 1
};
typedef arr(struct map_brush) map_brush_arr;

[[nodiscard]] static inline uint64_t map_brush_chunk_key(int32_t cx, int32_t cy)
{
    assert(cx >= -map_brush_chunk_limit && cx < map_brush_chunk_limit);
    assert(cy >= -map_brush_chunk_limit && cy < map_brush_chunk_limit);
    uint64_t ux = (uint64_t) ((int64_t) cx + map_brush_chunk_limit);
    uint64_t uy = (uint64_t) ((int64_t) cy + map_brush_chunk_limit);
    // Bit 63 guarantees a non-zero htable key even at (-limit, -limit).
    return (1ULL << 63) | (ux << 24) | uy;
}


// -----------------------------------------------------------------------------
// dab, stroke & XOR+RLE delta structs
// -----------------------------------------------------------------------------

struct map_brush_dab
{
    enum map_brush_mode mode;
    locus_pad(7);
    double radius;
    double softness;
    double strength;
    double noise;
};

struct map_brush_chunk_delta
{
    int32_t cx, cy;
    u8_arr rle;
};
typedef arr(struct map_brush_chunk_delta) map_brush_chunk_delta_arr;

struct map_brush_delta
{
    map_brush_chunk_delta_arr chunks;
};

struct map_brush_stroke_orig
{
    int32_t cx, cy;
    bool had_chunk;
    uint8_t px[map_brush_chunk_bytes];
};

struct map_brush_stroke
{
    arr(struct map_brush_stroke_orig *) origs;
    struct htable index;
};


// -----------------------------------------------------------------------------
// brush lifecycle & chunk API
// -----------------------------------------------------------------------------

[[nodiscard]] struct map_brush map_brush_default(void);
void map_brush_free(struct map_brush *);
[[nodiscard]] struct map_brush map_brush_clone(const struct map_brush *);
// Compares value fields (name, asset, origin, scale, angle, tint) and exact
// chunk pixel contents regardless of chunk array ordering; ignores id/layer_id/gen.
[[nodiscard]] bool map_brush_eq(const struct map_brush *, const struct map_brush *);
[[nodiscard]] bool map_brush_valid(const struct map_brush *);
[[nodiscard]] struct bbox map_brush_bounds(const struct map_brush *);
[[nodiscard]] struct bbox map_brush_chunk_bounds(
        const struct map_brush *, const struct map_brush_chunk *);

[[nodiscard]] struct map_brush_chunk *map_brush_chunk_get(
        struct map_brush *, int32_t cx, int32_t cy);
[[nodiscard]] const struct map_brush_chunk *map_brush_chunk_get_c(
        const struct map_brush *, int32_t cx, int32_t cy);
[[nodiscard]] struct map_brush_chunk *map_brush_chunk_ensure(
        struct map_brush *, int32_t cx, int32_t cy);
uint32_t map_brush_chunk_recount(struct map_brush_chunk *);
size_t map_brush_prune_empty(struct map_brush *);
void map_brush_sample_border(
        const struct map_brush *, const struct map_brush_chunk *,
        uint8_t out_66x66[66 * 66]);


// -----------------------------------------------------------------------------
// dab painting, stroke & delta API
// -----------------------------------------------------------------------------

void map_brush_stroke_free(struct map_brush_stroke *);
[[nodiscard]] bool map_brush_dab_apply(
        struct map_brush *, struct map_brush_stroke *opt_stroke,
        struct pt center, const struct map_brush_dab *);
[[nodiscard]] bool map_brush_stroke_seg(
        struct map_brush *, struct map_brush_stroke *opt_stroke,
        struct pt a, struct pt b, const struct map_brush_dab *,
        double *acc_dist);
[[nodiscard]] bool map_brush_stroke_finish(
        const struct map_brush *, const struct map_brush_stroke *,
        struct map_brush_delta *out_delta);
void map_brush_stroke_rollback(
        struct map_brush *, const struct map_brush_stroke *);

void map_brush_delta_free(struct map_brush_delta *);
[[nodiscard]] size_t map_brush_delta_bytes(const struct map_brush_delta *);
[[nodiscard]] bool map_brush_delta_empty(const struct map_brush_delta *);
[[nodiscard]] bool map_brush_delta_apply(
        struct map_brush *, const struct map_brush_delta *);
