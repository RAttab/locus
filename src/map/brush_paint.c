/* brush_paint.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// noise & radial falloff
// -----------------------------------------------------------------------------

static bool map_brush_dab_valid(const struct map_brush_dab *dab)
{
    if (!dab || dab->mode >= map_brush_mode_len) return false;
    if (!isfinite(dab->radius) ||
        dab->radius < map_brush_min_radius || dab->radius > map_brush_max_radius)
        return false;
    if (!isfinite(dab->softness) || dab->softness < 0.0 || dab->softness > 1.0)
        return false;
    if (!isfinite(dab->strength) || dab->strength < 0.0 || dab->strength > 1.0)
        return false;
    if (!isfinite(dab->noise) || dab->noise < 0.0 || dab->noise > 1.0)
        return false;
    return true;
}

static inline double map_brush_lattice_val(int64_t ix, int64_t iy)
{
    uint64_t h = (uint64_t) ix * 0x9E3779B185EBCA87ULL
               ^ (uint64_t) iy * 0xC2B2AE3D27D4EB4FULL
               ^ 0x165667B19E3779F9ULL;
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBULL;
    h ^= h >> 31;
    // Map top 53 bits to [-1.0, 1.0).
    return ((double) (h >> 11) * (1.0 / 9007199254740992.0)) * 2.0 - 1.0;
}

static double map_brush_value_noise_1(double x, double y)
{
    int64_t ix = (int64_t) floor(x);
    int64_t iy = (int64_t) floor(y);
    double fx = x - (double) ix;
    double fy = y - (double) iy;

    double ux = fx * fx * (3.0 - 2.0 * fx);
    double uy = fy * fy * (3.0 - 2.0 * fy);

    double v00 = map_brush_lattice_val(ix, iy);
    double v10 = map_brush_lattice_val(ix + 1, iy);
    double v01 = map_brush_lattice_val(ix, iy + 1);
    double v11 = map_brush_lattice_val(ix + 1, iy + 1);

    double vx0 = v00 + (v10 - v00) * ux;
    double vx1 = v01 + (v11 - v01) * ux;
    return vx0 + (vx1 - vx0) * uy;
}

static double map_brush_noise2(double x, double y)
{
    double o1 = map_brush_value_noise_1(x, y);
    // Offset octave 2 to prevent radial symmetry around (0, 0).
    double o2 = map_brush_value_noise_1(x * 2.0 + 17.3, y * 2.0 - 31.7);
    return (2.0 / 3.0) * o1 + (1.0 / 3.0) * o2;
}

static double map_brush_dab_falloff(
        const struct map_brush_dab *dab,
        double lx_pix, double ly_pix, double lx_center, double ly_center)
{
    double dx = lx_pix - lx_center;
    double dy = ly_pix - ly_center;
    double d = hypot(dx, dy) / dab->radius;

    if (dab->noise > 0.0) {
        double freq = 2.5 / locus_max(dab->radius, 0.25);
        double n = map_brush_noise2(lx_pix * freq, ly_pix * freq);
        d += dab->noise * 0.45 * n;
    }

    if (d < 0.0) d = 0.0;
    if (d >= 1.0) return 0.0;

    double inner = 1.0 - dab->softness;
    if (d <= inner || 1.0 - inner <= 0.0) return 1.0;

    double t = locus_bound((d - inner) / (1.0 - inner), 0.0, 1.0);
    return 1.0 - t * t * (3.0 - 2.0 * t);
}


// -----------------------------------------------------------------------------
// stroke original tracking
// -----------------------------------------------------------------------------

void map_brush_stroke_free(struct map_brush_stroke *s)
{
    if (!s) return;
    for (size_t i = 0; i < s->origs.len; ++i)
        mem_free(s->origs.v[i]);
    arr_free(&s->origs);
    htable_free(&s->index);
    *s = (struct map_brush_stroke) {0};
}

static void map_brush_stroke_record(
        struct map_brush_stroke *s, int32_t cx, int32_t cy,
        const struct map_brush_chunk *existing)
{
    if (!s) return;
    uint64_t key = map_brush_chunk_key(cx, cy);
    if (htable_get(&s->index, key).ok) return;

    struct map_brush_stroke_orig *orig = mem_alloc_t(orig);
    orig->cx = cx;
    orig->cy = cy;
    if (existing) {
        orig->had_chunk = true;
        memcpy(orig->px, existing->px, sizeof(orig->px));
    }

    arr_push(&s->origs, orig);
    struct htable_ret r = htable_put(&s->index, key, (uint64_t) s->origs.len);
    assert(r.ok);
}


// -----------------------------------------------------------------------------
// dab rasterization (paint, erase, smooth)
// -----------------------------------------------------------------------------

struct map_brush_px_box
{
    uint32_t x0, x1, y0, y1;
};

struct map_brush_dab_ctx
{
    struct map_brush *b;
    struct map_brush_stroke *stroke;
    const struct map_brush_dab *dab;
    struct { double x, y; } center;
    struct { int32_t cx0, cx1, cy0, cy1; } chunk_box;
    struct bbox local_box;
};

static struct map_brush_px_box map_brush_chunk_px_bounds(
        const struct map_brush_dab_ctx *ctx, int32_t cx, int32_t cy)
{
    constexpr double ppc = (double) map_brush_ppc;
    double ox = (double) cx * (double) map_brush_chunk_cells;
    double oy = (double) cy * (double) map_brush_chunk_cells;

    int px0 = (int) floor((ctx->local_box.x0 - ox) * ppc - 0.5);
    int px1 = (int) ceil((ctx->local_box.x1 - ox) * ppc - 0.5);
    int py0 = (int) floor((ctx->local_box.y0 - oy) * ppc - 0.5);
    int py1 = (int) ceil((ctx->local_box.y1 - oy) * ppc - 0.5);

    int max_i = (int) map_brush_chunk_px - 1;
    return (struct map_brush_px_box) {
        .x0 = (uint32_t) locus_bound(px0, 0, max_i),
        .x1 = (uint32_t) locus_bound(px1, 0, max_i),
        .y0 = (uint32_t) locus_bound(py0, 0, max_i),
        .y1 = (uint32_t) locus_bound(py1, 0, max_i),
    };
}

static bool map_brush_dab_paint_chunk(
        const struct map_brush_dab_ctx *ctx, int32_t cx, int32_t cy,
        bool *out_changed)
{
    struct map_brush_px_box pxb = map_brush_chunk_px_bounds(ctx, cx, cy);

    struct map_brush_chunk *c = map_brush_chunk_get(ctx->b, cx, cy);
    bool recorded = false;
    bool changed = false;

    double ox = (double) cx * (double) map_brush_chunk_cells;
    double oy = (double) cy * (double) map_brush_chunk_cells;
    constexpr double inv_ppc = 1.0 / (double) map_brush_ppc;

    for (uint32_t py = pxb.y0; py <= pxb.y1; ++py) {
        double ly_pix = oy + ((double) py + 0.5) * inv_ppc;
        for (uint32_t px = pxb.x0; px <= pxb.x1; ++px) {
            double lx_pix = ox + ((double) px + 0.5) * inv_ppc;
            double fall = map_brush_dab_falloff(
                    ctx->dab, lx_pix, ly_pix, ctx->center.x, ctx->center.y);
            double a = fall * ctx->dab->strength;
            if (a <= 0.0) continue;

            size_t idx = py * map_brush_chunk_px + px;
            uint8_t dst = c ? c->px[idx] : 0;
            if (dst == 255) continue;

            long val = lround((double) dst + (255.0 - (double) dst) * a);
            if (fall > 0.25 && ctx->dab->strength > 0.0 && val == (long) dst)
                val = (long) dst + 1;
            uint8_t next = (uint8_t) locus_bound(val, 0L, 255L);
            if (next == dst) continue;

            if (!c) {
                c = map_brush_chunk_ensure(ctx->b, cx, cy);
                if (!c) return false;
                map_brush_stroke_record(ctx->stroke, cx, cy, nullptr);
                recorded = true;
            }
            else if (!recorded) {
                map_brush_stroke_record(ctx->stroke, cx, cy, c);
                recorded = true;
            }

            if (dst == 0) c->non_zero++;
            c->px[idx] = next;
            changed = true;
        }
    }

    if (changed) {
        c->gen++;
        *out_changed = true;
    }
    return true;
}

static bool map_brush_dab_erase_chunk(
        const struct map_brush_dab_ctx *ctx, int32_t cx, int32_t cy,
        bool *out_changed, bool *out_prune)
{
    struct map_brush_chunk *c = map_brush_chunk_get(ctx->b, cx, cy);
    if (!c) return true;

    struct map_brush_px_box pxb = map_brush_chunk_px_bounds(ctx, cx, cy);

    bool recorded = false;
    bool changed = false;

    double ox = (double) cx * (double) map_brush_chunk_cells;
    double oy = (double) cy * (double) map_brush_chunk_cells;
    constexpr double inv_ppc = 1.0 / (double) map_brush_ppc;

    for (uint32_t py = pxb.y0; py <= pxb.y1; ++py) {
        double ly_pix = oy + ((double) py + 0.5) * inv_ppc;
        for (uint32_t px = pxb.x0; px <= pxb.x1; ++px) {
            size_t idx = py * map_brush_chunk_px + px;
            uint8_t dst = c->px[idx];
            if (dst == 0) continue;

            double lx_pix = ox + ((double) px + 0.5) * inv_ppc;
            double fall = map_brush_dab_falloff(
                    ctx->dab, lx_pix, ly_pix, ctx->center.x, ctx->center.y);
            double a = fall * ctx->dab->strength;
            if (a <= 0.0) continue;

            long val = lround((double) dst - (double) dst * a);
            if (fall > 0.25 && ctx->dab->strength > 0.0 && val == (long) dst)
                val = (long) dst - 1;
            uint8_t next = (uint8_t) locus_bound(val, 0L, 255L);
            if (next == dst) continue;

            if (!recorded) {
                map_brush_stroke_record(ctx->stroke, cx, cy, c);
                recorded = true;
            }

            c->px[idx] = next;
            if (next == 0) c->non_zero--;
            changed = true;
        }
    }

    if (changed) {
        c->gen++;
        *out_changed = true;
        if (c->non_zero == 0) *out_prune = true;
    }
    return true;
}

struct map_brush_smooth_tile
{
    int32_t cx, cy;
    uint8_t px[map_brush_chunk_bytes];
};

static bool map_brush_smooth_gather_68x68(
        const struct map_brush *b, int32_t cx, int32_t cy,
        uint8_t out_68x68[68 * 68])
{
    bool any_neighbor = false;
    for (int32_t oy = -1; oy <= 1 && !any_neighbor; ++oy) {
        for (int32_t ox = -1; ox <= 1; ++ox) {
            if (map_brush_chunk_get_c(b, cx + ox, cy + oy)) {
                any_neighbor = true;
                break;
            }
        }
    }
    if (!any_neighbor) return false;

    constexpr uint32_t w = map_brush_chunk_px;
    constexpr uint32_t s = w + 4;
    memset(out_68x68, 0, s * s);

    for (int32_t oy = -1; oy <= 1; ++oy) {
        for (int32_t ox = -1; ox <= 1; ++ox) {
            const struct map_brush_chunk *nb = map_brush_chunk_get_c(b, cx + ox, cy + oy);
            if (!nb) continue;

            uint32_t sx0 = (ox < 0) ? (w - 2) : 0;
            uint32_t sy0 = (oy < 0) ? (w - 2) : 0;
            uint32_t sw = (ox == 0) ? w : 2;
            uint32_t sh = (oy == 0) ? w : 2;
            uint32_t dx0 = (ox < 0) ? 0 : (ox == 0 ? 2 : w + 2);
            uint32_t dy0 = (oy < 0) ? 0 : (oy == 0 ? 2 : w + 2);

            for (uint32_t row = 0; row < sh; ++row)
                memcpy(&out_68x68[(dy0 + row) * s + dx0], &nb->px[(sy0 + row) * w + sx0], sw);
        }
    }
    return true;
}

static uint32_t map_brush_gauss5x5(const uint8_t pad[68 * 68], uint32_t px, uint32_t py)
{
    static constexpr uint32_t k5[5] = { 1, 4, 6, 4, 1 };
    constexpr uint32_t s = map_brush_chunk_px + 4;

    uint32_t sum = 0;
    for (uint32_t ky = 0; ky < 5; ++ky) {
        const uint8_t *row = &pad[(py + ky) * s + px];
        uint32_t rsum = 0;
        for (uint32_t kx = 0; kx < 5; ++kx)
            rsum += (uint32_t) row[kx] * k5[kx];
        sum += rsum * k5[ky];
    }
    return sum;
}

static bool map_brush_dab_smooth(
        const struct map_brush_dab_ctx *ctx, bool *out_changed)
{
    if (!ctx->b->chunks.len) return true;

    locus_cleanup(arr_cleanup) arr(struct map_brush_smooth_tile) tiles = {0};
    constexpr double inv_ppc = 1.0 / (double) map_brush_ppc;

    // Phase 1: evaluate 5x5 blur strictly from pre-dab chunks so smoothing is
    // seamless across chunk edges and order-independent within the dab.
    for (int32_t cy = ctx->chunk_box.cy0; cy <= ctx->chunk_box.cy1; ++cy) {
        for (int32_t cx = ctx->chunk_box.cx0; cx <= ctx->chunk_box.cx1; ++cx) {
            uint8_t pad[68 * 68];
            if (!map_brush_smooth_gather_68x68(ctx->b, cx, cy, pad)) continue;

            struct map_brush_smooth_tile tile = { .cx = cx, .cy = cy };
            const struct map_brush_chunk *cur = map_brush_chunk_get_c(ctx->b, cx, cy);
            if (cur) memcpy(tile.px, cur->px, sizeof(tile.px));

            struct map_brush_px_box pxb = map_brush_chunk_px_bounds(ctx, cx, cy);

            double ox = (double) cx * (double) map_brush_chunk_cells;
            double oy = (double) cy * (double) map_brush_chunk_cells;
            bool tile_changed = false;

            for (uint32_t py = pxb.y0; py <= pxb.y1; ++py) {
                double ly_pix = oy + ((double) py + 0.5) * inv_ppc;
                for (uint32_t px = pxb.x0; px <= pxb.x1; ++px) {
                    double lx_pix = ox + ((double) px + 0.5) * inv_ppc;
                    double fall = map_brush_dab_falloff(
                            ctx->dab, lx_pix, ly_pix, ctx->center.x, ctx->center.y);
                    double a = fall * ctx->dab->strength;
                    if (a <= 0.0) continue;

                    size_t idx = py * map_brush_chunk_px + px;
                    uint8_t dst = tile.px[idx];
                    double blur = (double) map_brush_gauss5x5(pad, px, py) / 256.0;
                    long val = lround((double) dst + (blur - (double) dst) * a);
                    uint8_t next = (uint8_t) locus_bound(val, 0L, 255L);
                    if (next != dst) {
                        tile.px[idx] = next;
                        tile_changed = true;
                    }
                }
            }

            if (tile_changed) arr_push(&tiles, tile);
        }
    }

    // Phase 2: commit changed tiles and record pre-stroke originals.
    bool need_prune = false;
    for (size_t i = 0; i < tiles.len; ++i) {
        const struct map_brush_smooth_tile *t = &tiles.v[i];
        struct map_brush_chunk *c = map_brush_chunk_get(ctx->b, t->cx, t->cy);
        if (!c) {
            c = map_brush_chunk_ensure(ctx->b, t->cx, t->cy);
            if (!c) return false;
            map_brush_stroke_record(ctx->stroke, t->cx, t->cy, nullptr);
        }
        else {
            map_brush_stroke_record(ctx->stroke, t->cx, t->cy, c);
        }
        memcpy(c->px, t->px, sizeof(c->px));
        if (map_brush_chunk_recount(c) == 0) need_prune = true;
        c->gen++;
        *out_changed = true;
    }

    if (need_prune) (void) map_brush_prune_empty(ctx->b);
    return true;
}

bool map_brush_dab_apply(
        struct map_brush *b, struct map_brush_stroke *opt_stroke,
        struct pt center, const struct map_brush_dab *dab)
{
    if (!b || !pt_finite(center) || !map_brush_dab_valid(dab)) return false;
    if (dab->strength == 0.0) return true;

    double reach = dab->radius * (1.0 + 0.45 * dab->noise);
    double lx = center.x - (double) b->origin.x;
    double ly = center.y - (double) b->origin.y;
    double min_x = lx - reach;
    double max_x = lx + reach;
    double min_y = ly - reach;
    double max_y = ly + reach;

    double cmin_x = floor(min_x / (double) map_brush_chunk_cells);
    double cmax_x = floor(max_x / (double) map_brush_chunk_cells);
    double cmin_y = floor(min_y / (double) map_brush_chunk_cells);
    double cmax_y = floor(max_y / (double) map_brush_chunk_cells);
    if (cmax_x < (double) (-map_brush_chunk_limit) ||
        cmin_x >= (double) map_brush_chunk_limit ||
        cmax_y < (double) (-map_brush_chunk_limit) ||
        cmin_y >= (double) map_brush_chunk_limit)
        return true;

    struct map_brush_dab_ctx ctx = {
        .b = b,
        .stroke = opt_stroke,
        .dab = dab,
        .center = { .x = lx, .y = ly },
        .chunk_box = {
            .cx0 = (int32_t) locus_max(cmin_x, (double) (-map_brush_chunk_limit)),
            .cx1 = (int32_t) locus_min(cmax_x, (double) (map_brush_chunk_limit - 1)),
            .cy0 = (int32_t) locus_max(cmin_y, (double) (-map_brush_chunk_limit)),
            .cy1 = (int32_t) locus_min(cmax_y, (double) (map_brush_chunk_limit - 1)),
        },
        .local_box = make_bbox(min_x, min_y, max_x, max_y),
    };

    bool any_changed = false;
    bool need_prune = false;

    if (dab->mode == map_brush_smooth) {
        if (!map_brush_dab_smooth(&ctx, &any_changed)) return false;
    }
    else {
        for (int32_t cy = ctx.chunk_box.cy0; cy <= ctx.chunk_box.cy1; ++cy) {
            for (int32_t cx = ctx.chunk_box.cx0; cx <= ctx.chunk_box.cx1; ++cx) {
                bool ok = (dab->mode == map_brush_paint)
                    ? map_brush_dab_paint_chunk(&ctx, cx, cy, &any_changed)
                    : map_brush_dab_erase_chunk(&ctx, cx, cy, &any_changed, &need_prune);
                if (!ok) return false;
            }
        }
        if (need_prune) (void) map_brush_prune_empty(b);
    }

    if (any_changed) b->gen++;
    return true;
}

bool map_brush_stroke_seg(
        struct map_brush *b, struct map_brush_stroke *opt_stroke,
        struct pt a, struct pt b_pt, const struct map_brush_dab *dab,
        double *acc_dist)
{
    if (!b || !pt_finite(a) || !pt_finite(b_pt) || !map_brush_dab_valid(dab))
        return false;

    double local_acc = 0.0;
    double *acc = acc_dist ? acc_dist : &local_acc;
    if (!isfinite(*acc) || *acc < 0.0) return false;

    double step = locus_max(0.05, 0.20 * dab->radius);
    double len = pt_dist(a, b_pt);
    if (!isfinite(len)) return false;

    double rem = *acc;
    double s = (rem >= step) ? 0.0 : (step - rem);
    if (s > len) {
        *acc = rem + len;
        return true;
    }

    double last_s = 0.0;
    for (; s <= len; s += step) {
        double t = (len > 0.0) ? (s / len) : 0.0;
        struct pt p = pt_lerp(a, b_pt, t);
        if (!map_brush_dab_apply(b, opt_stroke, p, dab)) return false;
        last_s = s;
    }
    *acc = locus_max(0.0, len - last_s);
    return true;
}


// -----------------------------------------------------------------------------
// XOR + RLE delta encoding, application & rollback
// -----------------------------------------------------------------------------

static void map_brush_rle_encode(
        const uint8_t xor_buf[map_brush_chunk_bytes], u8_arr *out)
{
    size_t i = 0;
    while (i < map_brush_chunk_bytes) {
        if (xor_buf[i] == 0) {
            size_t run = 1;
            while (run < 128 && i + run < map_brush_chunk_bytes && xor_buf[i + run] == 0)
                run++;
            arr_push(out, (uint8_t) (run - 1));
            i += run;
            continue;
        }

        // Split literal runs on >= 2 consecutive zeros (never larger, saves bytes on >= 3).
        size_t run = 1;
        while (run < 128 && i + run < map_brush_chunk_bytes) {
            if (xor_buf[i + run] == 0 &&
                i + run + 1 < map_brush_chunk_bytes && xor_buf[i + run + 1] == 0)
                break;
            run++;
        }
        arr_push(out, (uint8_t) (0x80U | (run - 1)));
        (void) arr_append(out, &xor_buf[i], run);
        i += run;
    }
}

static bool map_brush_rle_valid(const uint8_t *rle, size_t len)
{
    size_t off = 0;
    size_t pos = 0;
    while (off < len) {
        uint8_t hdr = rle[off++];
        size_t run = (size_t) (hdr & 0x7FU) + 1;
        if (pos + run > map_brush_chunk_bytes) return false;
        if (hdr & 0x80U) {
            if (off + run > len) return false;
            off += run;
        }
        pos += run;
    }
    return pos == map_brush_chunk_bytes && off == len;
}

static void map_brush_rle_apply_xor(
        const uint8_t *rle, size_t len, uint8_t dst[map_brush_chunk_bytes])
{
    size_t off = 0;
    size_t pos = 0;
    while (off < len) {
        uint8_t hdr = rle[off++];
        size_t run = (size_t) (hdr & 0x7FU) + 1;
        if (hdr & 0x80U) {
            for (size_t k = 0; k < run; ++k)
                dst[pos + k] ^= rle[off + k];
            off += run;
        }
        pos += run;
    }
}

bool map_brush_stroke_finish(
        const struct map_brush *b, const struct map_brush_stroke *s,
        struct map_brush_delta *out_delta)
{
    if (!b || !s || !out_delta) return false;
    map_brush_delta_free(out_delta);

    for (size_t i = 0; i < s->origs.len; ++i) {
        const struct map_brush_stroke_orig *orig = s->origs.v[i];
        const struct map_brush_chunk *cur = map_brush_chunk_get_c(b, orig->cx, orig->cy);

        uint8_t xor_buf[map_brush_chunk_bytes];
        bool any = false;
        for (size_t k = 0; k < map_brush_chunk_bytes; ++k) {
            uint8_t v = (cur ? cur->px[k] : 0) ^ orig->px[k];
            xor_buf[k] = v;
            if (v != 0) any = true;
        }
        if (!any) continue;

        struct map_brush_chunk_delta cd = { .cx = orig->cx, .cy = orig->cy };
        map_brush_rle_encode(xor_buf, &cd.rle);
        arr_push(&out_delta->chunks, cd);
    }
    return true;
}

void map_brush_stroke_rollback(
        struct map_brush *b, const struct map_brush_stroke *s)
{
    assert(b && s);
    if (!s->origs.len) return;

    // Pass 1: drop newly created chunks first so restoring deleted chunks never hits max_chunks.
    bool need_prune = false;
    for (size_t i = 0; i < s->origs.len; ++i) {
        const struct map_brush_stroke_orig *orig = s->origs.v[i];
        if (orig->had_chunk) continue;
        struct map_brush_chunk *c = map_brush_chunk_get(b, orig->cx, orig->cy);
        if (c) {
            c->non_zero = 0;
            need_prune = true;
        }
    }
    if (need_prune) (void) map_brush_prune_empty(b);

    // Pass 2: restore pre-stroke pixel contents for original chunks.
    for (size_t i = 0; i < s->origs.len; ++i) {
        const struct map_brush_stroke_orig *orig = s->origs.v[i];
        if (!orig->had_chunk) continue;
        struct map_brush_chunk *c = map_brush_chunk_ensure(b, orig->cx, orig->cy);
        assert(c);
        memcpy(c->px, orig->px, sizeof(c->px));
        (void) map_brush_chunk_recount(c);
        c->gen++;
    }
    b->gen++;
}

void map_brush_delta_free(struct map_brush_delta *d)
{
    if (!d) return;
    for (size_t i = 0; i < d->chunks.len; ++i)
        arr_free(&d->chunks.v[i].rle);
    arr_free(&d->chunks);
    *d = (struct map_brush_delta) {0};
}

size_t map_brush_delta_bytes(const struct map_brush_delta *d)
{
    if (!d) return 0;
    size_t total = sizeof(*d) + d->chunks.cap * sizeof(d->chunks.v[0]);
    for (size_t i = 0; i < d->chunks.len; ++i)
        total += d->chunks.v[i].rle.cap * sizeof(d->chunks.v[i].rle.v[0]);
    return total;
}

bool map_brush_delta_empty(const struct map_brush_delta *d)
{
    return !d || d->chunks.len == 0;
}

bool map_brush_delta_apply(
        struct map_brush *b, const struct map_brush_delta *d)
{
    if (!b || !d) return false;
    if (!d->chunks.len) return true;

    for (size_t i = 0; i < d->chunks.len; ++i) {
        const struct map_brush_chunk_delta *cd = &d->chunks.v[i];
        if (!map_brush_chunk_coords_ok(cd->cx, cd->cy)) return false;
        if (!map_brush_rle_valid(cd->rle.v, cd->rle.len)) return false;
    }

    size_t new_chunks = 0;
    for (size_t i = 0; i < d->chunks.len; ++i) {
        const struct map_brush_chunk_delta *cd = &d->chunks.v[i];
        if (!map_brush_chunk_get_c(b, cd->cx, cd->cy)) new_chunks++;
    }
    if (b->chunks.len + new_chunks > map_brush_max_chunks) return false;

    bool need_prune = false;
    for (size_t i = 0; i < d->chunks.len; ++i) {
        const struct map_brush_chunk_delta *cd = &d->chunks.v[i];
        struct map_brush_chunk *c = map_brush_chunk_ensure(b, cd->cx, cd->cy);
        assert(c);
        map_brush_rle_apply_xor(cd->rle.v, cd->rle.len, c->px);
        if (map_brush_chunk_recount(c) == 0) need_prune = true;
        c->gen++;
    }

    if (need_prune) (void) map_brush_prune_empty(b);
    b->gen++;
    return true;
}
