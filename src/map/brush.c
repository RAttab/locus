/* brush.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static inline bool map_brush_chunk_coords_ok(int32_t cx, int32_t cy)
{
    return cx >= -map_brush_chunk_limit && cx < map_brush_chunk_limit
        && cy >= -map_brush_chunk_limit && cy < map_brush_chunk_limit;
}

static uint32_t map_brush_count_nz(const uint8_t px[map_brush_chunk_bytes])
{
    static_assert(map_brush_chunk_bytes == 4096);
    uint32_t nz = 0;
    const uint8_t *p = px;
    // 32 blocks * 16 uint64_t words = 4096 bytes; 16 * 8 = 128 <= 255 prevents overflow.
    for (size_t blk = 0; blk < 32; ++blk) {
        uint64_t acc = 0;
        for (size_t i = 0; i < 16; ++i) {
            uint64_t w = 0;
            memcpy(&w, p, sizeof(w));
            p += sizeof(w);
            uint64_t m = (w | ((w & 0x7F7F7F7F7F7F7F7FULL) + 0x7F7F7F7F7F7F7F7FULL))
                & 0x8080808080808080ULL;
            acc += (m >> 7);
        }
        nz += (uint32_t) ((acc * 0x0101010101010101ULL) >> 56);
    }
    return nz;
}

static bool map_brush_chunks_all_zero(const struct map_brush *a, const struct map_brush *b)
{
    for (size_t i = 0; i < a->chunks.len; ++i) {
        const struct map_brush_chunk *ca = a->chunks.v[i];
        const struct map_brush_chunk *cb = map_brush_chunk_get_c(b, ca->cx, ca->cy);
        if (cb) {
            if (memcmp(ca->px, cb->px, sizeof(ca->px)) != 0) return false;
        }
        else if (map_brush_count_nz(ca->px) != 0) {
            return false;
        }
    }
    return true;
}


// -----------------------------------------------------------------------------
// brush lifecycle & chunk API
// -----------------------------------------------------------------------------

struct map_brush map_brush_default(void)
{
    return (struct map_brush) {
        .scale = 1.0,
        .tint = rgba_white(),
    };
}

void map_brush_free(struct map_brush *b)
{
    if (!b) return;
    strbuf_free(&b->name);
    map_asset_ref_free(&b->asset);
    for (size_t i = 0; i < b->chunks.len; ++i)
        mem_free(b->chunks.v[i]);
    arr_free(&b->chunks);
    htable_free(&b->chunk_index);
    *b = (struct map_brush) {0};
}

struct map_brush map_brush_clone(const struct map_brush *src)
{
    assert(src);
    struct map_brush dst = {
        .id = src->id,
        .layer_id = src->layer_id,
        .name = strbuf_clone(&src->name),
        .origin = src->origin,
        .scale = src->scale,
        .angle = src->angle,
        .tint = src->tint,
        .gen = src->gen,
    };
    map_asset_ref_copy(&dst.asset, &src->asset);

    if (src->chunks.len > 0) {
        arr_reserve(&dst.chunks, src->chunks.len);
        htable_reserve(&dst.chunk_index, src->chunks.len);
        for (size_t i = 0; i < src->chunks.len; ++i) {
            const struct map_brush_chunk *sc = src->chunks.v[i];
            struct map_brush_chunk *dc = mem_alloc_t(dc);
            *dc = *sc;
            arr_push(&dst.chunks, dc);
            struct htable_ret r = htable_put(
                    &dst.chunk_index, map_brush_chunk_key(dc->cx, dc->cy),
                    (uint64_t) i + 1ULL);
            assert(r.ok);
        }
    }
    return dst;
}

bool map_brush_eq(const struct map_brush *a, const struct map_brush *b)
{
    assert(a && b);
    if (!str_eq(strbuf_str(&a->name), strbuf_str(&b->name)) ||
        !map_asset_ref_eq(&a->asset, &b->asset) ||
        a->origin.x != b->origin.x || a->origin.y != b->origin.y ||
        a->scale != b->scale || a->angle != b->angle ||
        !rgba_eq(a->tint, b->tint))
        return false;

    return map_brush_chunks_all_zero(a, b) && map_brush_chunks_all_zero(b, a);
}

bool map_brush_valid(const struct map_brush *b)
{
    if (!b) return false;
    if (!map_valid_opt_name(strbuf_str(&b->name))) return false;
    if (!map_asset_ref_valid(&b->asset)) return false;
    if (!f64_is_pos(b->scale) || !isfinite(b->angle)) return false;
    if (b->chunks.len > map_brush_max_chunks) return false;
    if (b->chunk_index.len != b->chunks.len) return false;

    for (size_t i = 0; i < b->chunks.len; ++i) {
        const struct map_brush_chunk *c = b->chunks.v[i];
        if (!c || !map_brush_chunk_coords_ok(c->cx, c->cy)) return false;
        if (c->non_zero == 0 || c->non_zero > map_brush_chunk_bytes) return false;
        if (map_brush_count_nz(c->px) != c->non_zero) return false;

        struct htable_ret r = htable_get(
                &b->chunk_index, map_brush_chunk_key(c->cx, c->cy));
        if (!r.ok || r.value != (uint64_t) i + 1ULL) return false;
    }
    return true;
}

struct bbox map_brush_chunk_bounds(
        const struct map_brush *b, const struct map_brush_chunk *c)
{
    if (!b || !c || !map_brush_chunk_coords_ok(c->cx, c->cy))
        return map_bbox_invalid();

    double x0 = (double) b->origin.x + (double) c->cx * (double) map_brush_chunk_cells;
    double y0 = (double) b->origin.y + (double) c->cy * (double) map_brush_chunk_cells;
    double side = (double) map_brush_chunk_cells;
    return make_bbox(x0, y0, x0 + side, y0 + side);
}

struct bbox map_brush_bounds(const struct map_brush *b)
{
    if (!b || !b->chunks.len) return map_bbox_invalid();

    bool any = false;
    struct bbox bb = bbox_nil();
    for (size_t i = 0; i < b->chunks.len; ++i) {
        struct bbox cb = map_brush_chunk_bounds(b, b->chunks.v[i]);
        if (!bbox_valid(cb)) return map_bbox_invalid();
        bb = any ? bbox_union(bb, cb) : cb;
        any = true;
    }
    return any ? bb : map_bbox_invalid();
}

struct map_brush_chunk *map_brush_chunk_get(
        struct map_brush *b, int32_t cx, int32_t cy)
{
    return (struct map_brush_chunk *) map_brush_chunk_get_c(b, cx, cy);
}

const struct map_brush_chunk *map_brush_chunk_get_c(
        const struct map_brush *b, int32_t cx, int32_t cy)
{
    assert(b);
    if (!map_brush_chunk_coords_ok(cx, cy)) return nullptr;

    struct htable_ret r = htable_get(&b->chunk_index, map_brush_chunk_key(cx, cy));
    if (!r.ok) return nullptr;

    assert(r.value > 0 && r.value <= b->chunks.len);
    const struct map_brush_chunk *c = b->chunks.v[r.value - 1];
    assert(c && c->cx == cx && c->cy == cy);
    return c;
}

struct map_brush_chunk *map_brush_chunk_ensure(
        struct map_brush *b, int32_t cx, int32_t cy)
{
    assert(b);
    if (!map_brush_chunk_coords_ok(cx, cy)) return nullptr;

    struct map_brush_chunk *c = map_brush_chunk_get(b, cx, cy);
    if (c) return c;
    if (b->chunks.len >= map_brush_max_chunks) return nullptr;

    c = mem_alloc_t(c);
    if (!c) return nullptr;
    c->cx = cx;
    c->cy = cy;
    c->gen = ++b->gen;

    size_t ix = b->chunks.len;
    arr_push(&b->chunks, c);
    // Store 1-based slot index so 0 remains distinguishable from valid entries.
    struct htable_ret r = htable_put(
            &b->chunk_index, map_brush_chunk_key(cx, cy), (uint64_t) ix + 1ULL);
    assert(r.ok);
    return c;
}

uint32_t map_brush_chunk_recount(struct map_brush_chunk *c)
{
    assert(c);
    c->non_zero = map_brush_count_nz(c->px);
    return c->non_zero;
}

size_t map_brush_prune_empty(struct map_brush *b)
{
    assert(b);
    size_t pruned = 0;
    for (size_t i = 0; i < b->chunks.len; ) {
        struct map_brush_chunk *c = b->chunks.v[i];
        if (c->non_zero != 0) {
            ++i;
            continue;
        }
        (void) htable_del(&b->chunk_index, map_brush_chunk_key(c->cx, c->cy));
        mem_free(c);

        size_t last = b->chunks.len - 1;
        if (i != last) {
            struct map_brush_chunk *moved = b->chunks.v[last];
            b->chunks.v[i] = moved;
            struct htable_ret xr = htable_xchg(
                    &b->chunk_index,
                    map_brush_chunk_key(moved->cx, moved->cy),
                    (uint64_t) i + 1ULL);
            assert(xr.ok);
        }
        b->chunks.len--;
        pruned++;
    }
    if (pruned) b->gen++;
    return pruned;
}

static bool map_brush_gather_halo(
        const struct map_brush *b, int32_t cx, int32_t cy,
        const struct map_brush_chunk *opt_center, uint32_t r, uint8_t *out)
{
    assert(b && out && r > 0 && r <= map_brush_chunk_px);
    const struct map_brush_chunk *nbs[3][3] = {0};
    bool any = false;
    for (int32_t oy = -1; oy <= 1; ++oy) {
        for (int32_t ox = -1; ox <= 1; ++ox) {
            const struct map_brush_chunk *nb = (ox == 0 && oy == 0 && opt_center)
                ? opt_center
                : map_brush_chunk_get_c(b, cx + ox, cy + oy);
            nbs[oy + 1][ox + 1] = nb;
            if (nb) any = true;
        }
    }
    if (!any) return false;

    uint32_t w = map_brush_chunk_px;
    uint32_t s = w + 2U * r;
    memset(out, 0, (size_t) s * (size_t) s);

    for (int32_t oy = -1; oy <= 1; ++oy) {
        for (int32_t ox = -1; ox <= 1; ++ox) {
            const struct map_brush_chunk *nb = nbs[oy + 1][ox + 1];
            if (!nb) continue;

            uint32_t sx0 = (ox < 0) ? (w - r) : 0;
            uint32_t sy0 = (oy < 0) ? (w - r) : 0;
            uint32_t sw = (ox == 0) ? w : r;
            uint32_t sh = (oy == 0) ? w : r;
            uint32_t dx0 = (ox < 0) ? 0 : (ox == 0 ? r : w + r);
            uint32_t dy0 = (oy < 0) ? 0 : (oy == 0 ? r : w + r);

            for (uint32_t row = 0; row < sh; ++row)
                memcpy(&out[(dy0 + row) * s + dx0], &nb->px[(sy0 + row) * w + sx0], sw);
        }
    }
    return true;
}

void map_brush_sample_border(
        const struct map_brush *b, const struct map_brush_chunk *c,
        uint8_t out_66x66[66 * 66])
{
    assert(b && c && out_66x66);
    bool ok = map_brush_gather_halo(b, c->cx, c->cy, c, 1U, out_66x66);
    assert(ok);
}
