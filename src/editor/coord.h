/* coord.h
   Rémi Attab (remi.attab@gmail.com), 25 Oct 2020
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// coord
// -----------------------------------------------------------------------------

constexpr uint32_t coord_sector_bits = 16;
constexpr uint32_t coord_sector_size = 1U << coord_sector_bits;
constexpr uint32_t coord_sector_mask = coord_sector_size - 1;

constexpr uint32_t coord_area_bits = 8;
constexpr uint32_t coord_area_size = 1U << coord_area_bits;
constexpr uint32_t coord_area_mask = coord_area_size - 1;
constexpr uint32_t coord_area_inc = 1U << (coord_area_bits + coord_sector_bits);

constexpr uint32_t coord_top_bits = 8;
constexpr uint32_t coord_top_size = 1U << coord_top_bits;
constexpr uint32_t coord_top_mask = coord_top_size - 1;

constexpr uint32_t coord_mid = UINT32_MAX / 2;

static_assert(coord_top_bits + coord_area_bits + coord_sector_bits == 32);


struct [[gnu::packed]] coord
{
    uint32_t x, y;
};

static_assert(sizeof(struct coord) == 8);


static inline struct coord make_coord(uint32_t x, uint32_t y)
{
    return (struct coord) { .x = x, .y = y };
}

static inline struct coord coord_center(void)
{
    return make_coord(UINT32_MAX / 2, UINT32_MAX / 2);
}

static inline struct coord coord_nil(void) { return make_coord(0,0); }

static inline bool coord_is_nil(struct coord coord)
{
    return coord.x == 0 && coord.y == 0;
}

static inline bool coord_eq(struct coord lhs, struct coord rhs)
{
    return lhs.x == rhs.x && lhs.y == rhs.y;
}

static inline int coord_cmp(struct coord lhs, struct coord rhs)
{
    if (coord_eq(lhs, rhs)) return 0;
    if (lhs.x < rhs.x) return -1;
    if (lhs.x > rhs.x) return 1;
    if (lhs.y < rhs.y) return -1;
    if (lhs.y > rhs.y) return 1;
    assert(false);
}

static inline struct coord coord_area(struct coord coord)
{
    const size_t bits = coord_sector_bits + coord_area_bits;
    return (struct coord) {
        .x = (coord.x >> bits) << bits,
        .y = (coord.y >> bits) << bits,
    };
}

static inline struct coord coord_sector(struct coord coord)
{
    const size_t bits = coord_sector_bits;
    return (struct coord) {
        .x = (coord.x >> bits) << bits,
        .y = (coord.y >> bits) << bits,
    };
}

static inline uint64_t coord_dist_2(struct coord base, struct coord target)
{
    uint64_t dx = target.x < base.x ? base.x - target.x : target.x - base.x;
    uint64_t dy = target.y < base.y ? base.y - target.y : target.y - base.y;
    return dx*dx + dy*dy;
}

static inline uint64_t coord_dist(struct coord base, struct coord target)
{
    double dx = target.x < base.x ? base.x - target.x : target.x - base.x;
    double dy = target.y < base.y ? base.y - target.y : target.y - base.y;
    return sqrt(dx*dx + dy*dy);
}

static inline uint64_t coord_to_u64(struct coord coord)
{
    return (((uint64_t) coord.x) << 32) | coord.y;
}

static inline struct coord coord_from_u64(uint64_t id)
{
    return (struct coord) {
        .x = id >> 32,
        .y = id & ((uint32_t) -1),
    };
}

constexpr size_t coord_str_len = (2+1+2+1+4)*2 + 3;

size_t coord_str(struct coord coord, char *str, size_t len);


// -----------------------------------------------------------------------------
// rect
// -----------------------------------------------------------------------------

struct coord_rect
{
    struct coord top, bot;
};

static inline struct coord_rect make_coord_rect(struct coord a, struct coord b)
{
    return (struct coord_rect) {
        .top = { .x = locus_min(a.x, b.x), .y = locus_min(a.y, b.y) },
        .bot = { .x = locus_max(a.x, b.x), .y = locus_max(a.y, b.y) },
    };
}

static inline bool coord_rect_contains(const struct coord_rect r, struct coord coord)
{
    return
        (coord.x >= r.top.x && coord.x < r.bot.x) &&
        (coord.y >= r.top.y && coord.y < r.bot.y);
}


static inline bool coord_rect_intersect(
        const struct coord_rect lhs, struct coord_rect rhs)
{
    return
        lhs.top.x <= rhs.bot.x && rhs.top.x <= lhs.bot.x &&
        lhs.top.y <= rhs.bot.y && rhs.top.y <= lhs.bot.y;
}

static inline struct coord coord_rect_center(const struct coord_rect r)
{
    return (struct coord) {
        .x = r.top.x + ((r.bot.x - r.top.x) / 2),
        .y = r.top.y + ((r.bot.y - r.top.y) / 2),
    };
}

static inline struct coord coord_rect_next_sector(
        struct coord_rect rect, struct coord it)
{
    if (coord_is_nil(it)) return coord_sector(rect.top);

    if (it.x < rect.bot.x)
        return make_coord(u32_saturate_add(it.x, coord_sector_size), it.y);

    if (it.y < rect.bot.y) {
        const size_t bits = coord_sector_bits;
        return make_coord(
                (rect.top.x >> bits) << bits,
                u32_saturate_add(it.y, coord_sector_size));
    }

    return coord_nil();
}

static inline struct coord coord_rect_next_area(
        struct coord_rect rect, struct coord it)
{
    if (coord_is_nil(it)) return coord_area(rect.top);

    if (it.x < rect.bot.x)
        return make_coord(u32_saturate_add(it.x, coord_area_inc), it.y);

    if (it.y < rect.bot.y) {
        const size_t bits = coord_sector_bits + coord_area_bits;
        return make_coord(
                (rect.top.x >> bits) << bits,
                u32_saturate_add(it.y, coord_area_inc));
    }

    return coord_nil();
}


// -----------------------------------------------------------------------------
// scale
// -----------------------------------------------------------------------------

typedef int64_t coord_scale;
constexpr coord_scale coord_scale_bits = 4;
constexpr coord_scale coord_scale_min = 1LL << coord_scale_bits;

static inline coord_scale make_coord_scale(void) { return coord_scale_min; }

coord_scale coord_scale_inc(coord_scale scale, int dir);

static inline int64_t coord_scale_mult(coord_scale scale, int64_t value)
{
    return (value * scale) / coord_scale_min;
}

static inline int64_t coord_scale_div(coord_scale scale, int64_t value)
{
    return (value * coord_scale_min) / scale;
}

constexpr size_t coord_scale_str_len = 1+2+1+2;
size_t coord_scale_str(coord_scale, char *str, size_t len);
