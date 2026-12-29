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

static double map_brush_dab_falloff(
        const struct map_brush_dab *dab,
        double lx_pix, double ly_pix, double lx_center, double ly_center)
{
    double dx = lx_pix - lx_center;
    double dy = ly_pix - ly_center;
    double d = hypot(dx, dy) / dab->radius;

    if (dab->noise > 0.0) {
        double freq = 2.5 / locus_max(dab->radius, 0.25);
        double n = geom_noise_fbm2(lx_pix * freq, ly_pix * freq);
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

static bool map_brush_dab_chunk_would_paint(
        const struct map_brush_dab_ctx *ctx, int32_t cx, int32_t cy)
{
    struct map_brush_px_box pxb = map_brush_chunk_px_bounds(ctx, cx, cy);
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

            long val = lround(255.0 * a);
            if (fall > 0.25 && ctx->dab->strength > 0.0 && val == 0L) val = 1L;
            if (val > 0L) return true;
        }
    }
    return false;
}

static bool map_brush_dab_paint_fits(const struct map_brush_dab_ctx *ctx)
{
    uint64_t nx = (uint64_t) ((int64_t) ctx->chunk_box.cx1 - (int64_t) ctx->chunk_box.cx0 + 1);
    uint64_t ny = (uint64_t) ((int64_t) ctx->chunk_box.cy1 - (int64_t) ctx->chunk_box.cy0 + 1);
    if (nx <= map_brush_max_chunks && ny <= map_brush_max_chunks &&
        ctx->b->chunks.len + nx * ny <= map_brush_max_chunks)
    {
        return true;
    }

    size_t new_chunks = 0;
    for (int32_t cy = ctx->chunk_box.cy0; cy <= ctx->chunk_box.cy1; ++cy) {
        for (int32_t cx = ctx->chunk_box.cx0; cx <= ctx->chunk_box.cx1; ++cx) {
            if (map_brush_chunk_get_c(ctx->b, cx, cy)) continue;
            if (!map_brush_dab_chunk_would_paint(ctx, cx, cy)) continue;
            new_chunks++;
            if (ctx->b->chunks.len + new_chunks > map_brush_max_chunks)
                return false;
        }
    }
    return true;
}

static bool map_brush_dab_chunk(
        const struct map_brush_dab_ctx *ctx, int32_t cx, int32_t cy,
        bool *out_changed, bool *out_prune)
{
    bool erase = (ctx->dab->mode == map_brush_erase);
    struct map_brush_chunk *c = map_brush_chunk_get(ctx->b, cx, cy);
    if (erase && !c) return true;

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
            uint8_t dst = c ? c->px[idx] : 0;
            if (erase ? (dst == 0) : (dst == 255)) continue;

            double lx_pix = ox + ((double) px + 0.5) * inv_ppc;
            double fall = map_brush_dab_falloff(
                    ctx->dab, lx_pix, ly_pix, ctx->center.x, ctx->center.y);
            double a = fall * ctx->dab->strength;
            if (a <= 0.0) continue;

            long val = erase
                ? lround((double) dst - (double) dst * a)
                : lround((double) dst + (255.0 - (double) dst) * a);
            if (fall > 0.25 && ctx->dab->strength > 0.0 && val == (long) dst)
                val = (long) dst + (erase ? -1L : 1L);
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
            if (next == 0) c->non_zero--;
            changed = true;
        }
    }

    if (changed) {
        c->gen = ++ctx->b->gen;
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

static bool map_brush_smooth_tile_eval(
        const struct map_brush_dab_ctx *ctx, int32_t cx, int32_t cy,
        struct map_brush_smooth_tile *out_tile)
{
    uint8_t pad[68 * 68];
    if (!map_brush_gather_halo(ctx->b, cx, cy, nullptr, 2U, pad)) return false;

    *out_tile = (struct map_brush_smooth_tile) { .cx = cx, .cy = cy };
    const struct map_brush_chunk *cur = map_brush_chunk_get_c(ctx->b, cx, cy);
    if (cur) memcpy(out_tile->px, cur->px, sizeof(out_tile->px));

    struct map_brush_px_box pxb = map_brush_chunk_px_bounds(ctx, cx, cy);
    double ox = (double) cx * (double) map_brush_chunk_cells;
    double oy = (double) cy * (double) map_brush_chunk_cells;
    constexpr double inv_ppc = 1.0 / (double) map_brush_ppc;
    bool changed = false;

    for (uint32_t py = pxb.y0; py <= pxb.y1; ++py) {
        double ly_pix = oy + ((double) py + 0.5) * inv_ppc;
        for (uint32_t px = pxb.x0; px <= pxb.x1; ++px) {
            double lx_pix = ox + ((double) px + 0.5) * inv_ppc;
            double fall = map_brush_dab_falloff(
                    ctx->dab, lx_pix, ly_pix, ctx->center.x, ctx->center.y);
            double a = fall * ctx->dab->strength;
            if (a <= 0.0) continue;

            size_t idx = py * map_brush_chunk_px + px;
            uint8_t dst = out_tile->px[idx];
            double blur = (double) map_brush_gauss5x5(pad, px, py) / 256.0;
            long val = lround((double) dst + (blur - (double) dst) * a);
            uint8_t next = (uint8_t) locus_bound(val, 0L, 255L);
            if (next != dst) {
                out_tile->px[idx] = next;
                changed = true;
            }
        }
    }
    return changed;
}

static bool map_brush_dab_smooth(
        const struct map_brush_dab_ctx *ctx, bool *out_changed)
{
    if (!ctx->b->chunks.len) return true;

    locus_cleanup(arr_cleanup) arr(struct map_brush_smooth_tile) tiles = {0};

    // Phase 1: evaluate 5x5 blur strictly from pre-dab chunks so smoothing is
    // seamless across chunk edges and order-independent within the dab.
    for (int32_t cy = ctx->chunk_box.cy0; cy <= ctx->chunk_box.cy1; ++cy) {
        for (int32_t cx = ctx->chunk_box.cx0; cx <= ctx->chunk_box.cx1; ++cx) {
            struct map_brush_smooth_tile tile = {0};
            if (map_brush_smooth_tile_eval(ctx, cx, cy, &tile))
                arr_push(&tiles, tile);
        }
    }

    size_t new_tiles = 0;
    for (size_t i = 0; i < tiles.len; ++i) {
        if (!map_brush_chunk_get_c(ctx->b, tiles.v[i].cx, tiles.v[i].cy))
            new_tiles++;
    }
    if (ctx->b->chunks.len + new_tiles > map_brush_max_chunks) return false;

    // Phase 2: commit changed tiles and record pre-stroke originals.
    bool need_prune = false;
    for (size_t i = 0; i < tiles.len; ++i) {
        const struct map_brush_smooth_tile *t = &tiles.v[i];
        struct map_brush_chunk *c = map_brush_chunk_get(ctx->b, t->cx, t->cy);
        if (!c) {
            c = map_brush_chunk_ensure(ctx->b, t->cx, t->cy);
            assert(c);
            map_brush_stroke_record(ctx->stroke, t->cx, t->cy, nullptr);
        }
        else {
            map_brush_stroke_record(ctx->stroke, t->cx, t->cy, c);
        }
        memcpy(c->px, t->px, sizeof(c->px));
        if (map_brush_chunk_recount(c) == 0) need_prune = true;
        c->gen = ++ctx->b->gen;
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
    bool ok = true;

    if (dab->mode == map_brush_smooth) {
        ok = map_brush_dab_smooth(&ctx, &any_changed);
    }
    else {
        if (dab->mode == map_brush_paint && !map_brush_dab_paint_fits(&ctx))
            return false;
        for (int32_t cy = ctx.chunk_box.cy0; cy <= ctx.chunk_box.cy1 && ok; ++cy) {
            for (int32_t cx = ctx.chunk_box.cx0; cx <= ctx.chunk_box.cx1; ++cx) {
                if (!map_brush_dab_chunk(&ctx, cx, cy, &any_changed, &need_prune)) {
                    ok = false;
                    break;
                }
            }
        }
        if (need_prune) (void) map_brush_prune_empty(b);
    }

    if (any_changed) b->gen++;
    return ok;
}

static bool map_brush_clip_seg(
        struct pt a, struct pt b, struct bbox bounds,
        double *out_t0, double *out_t1)
{
    double t0 = 0.0, t1 = 1.0;
    double dx = b.x - a.x;
    double dy = b.y - a.y;
    const double p[4] = { -dx, dx, -dy, dy };
    const double q[4] = {
        a.x - bounds.x0, bounds.x1 - a.x,
        a.y - bounds.y0, bounds.y1 - a.y,
    };

    for (size_t i = 0; i < 4; ++i) {
        if (p[i] == 0.0) {
            if (q[i] < 0.0) return false;
        }
        else {
            double r = q[i] / p[i];
            if (p[i] < 0.0) {
                if (r > t1) return false;
                if (r > t0) t0 = r;
            }
            else {
                if (r < t0) return false;
                if (r < t1) t1 = r;
            }
        }
    }
    *out_t0 = t0;
    *out_t1 = t1;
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
    if (dab->strength == 0.0) return true;

    double step = locus_max(0.05, 0.20 * dab->radius);
    double len = pt_dist(a, b_pt);
    if (!isfinite(len)) return false;

    double rem = *acc;
    double s0 = (rem >= step) ? 0.0 : (step - rem);
    if (s0 > len) {
        *acc = rem + len;
        return true;
    }

    double reach = dab->radius * (1.0 + 0.45 * dab->noise);
    double span = (double) map_brush_chunk_limit * (double) map_brush_chunk_cells + reach;
    struct bbox world_bounds = make_bbox(
            (double) b->origin.x - span, (double) b->origin.y - span,
            (double) b->origin.x + span, (double) b->origin.y + span);

    double t0 = 0.0, t1 = 1.0;
    if (!map_brush_clip_seg(a, b_pt, world_bounds, &t0, &t1)) {
        double n_d = floor((len - s0) / step);
        *acc = (isfinite(n_d) && n_d < (double) (1ULL << 53))
            ? locus_max(0.0, len - (s0 + n_d * step))
            : fmod(len - s0, step);
        return true;
    }

    double s_lo = t0 * len;
    double s_hi = t1 * len;
    double k_lo_d = (s_lo <= s0) ? 0.0 : ceil((s_lo - s0) / step);
    double k_hi_d = floor((s_hi - s0) / step);
    double k_end_d = floor((len - s0) / step);
    if (!isfinite(k_lo_d) || !isfinite(k_hi_d) || !isfinite(k_end_d) ||
        k_end_d >= (double) (1ULL << 53))
        return false;

    if (k_hi_d >= k_lo_d) {
        constexpr uint64_t max_steps = 1ULL << 18;
        double count_d = (k_hi_d - k_lo_d) + 1.0;
        if (count_d > (double) max_steps) return false;

        uint64_t k_lo = (uint64_t) k_lo_d;
        uint64_t k_hi = (uint64_t) k_hi_d;
        for (uint64_t k = k_lo; k <= k_hi; ++k) {
            double s = s0 + (double) k * step;
            if (s > len) break;
            double t = (len > 0.0) ? (s / len) : 0.0;
            struct pt p = pt_lerp(a, b_pt, t);
            if (!map_brush_dab_apply(b, opt_stroke, p, dab)) return false;
        }
    }

    double last_s = s0 + k_end_d * step;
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

static bool map_brush_rle_has_nz(const uint8_t *rle, size_t len)
{
    size_t off = 0;
    while (off < len) {
        uint8_t hdr = rle[off++];
        size_t run = (size_t) (hdr & 0x7FU) + 1;
        if (hdr & 0x80U) {
            for (size_t k = 0; k < run; ++k) {
                if (rle[off + k] != 0) return true;
            }
            off += run;
        }
    }
    return false;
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
        c->gen = ++b->gen;
    }
    b->gen++;
}

static void map_brush_hset_cleanup(struct hset **hs)
{
    hset_free(*hs);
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

static bool map_brush_rle_xor_becomes_zero(
        const uint8_t *rle, size_t len, const uint8_t px[map_brush_chunk_bytes])
{
    size_t off = 0;
    size_t pos = 0;
    while (off < len) {
        uint8_t hdr = rle[off++];
        size_t run = (size_t) (hdr & 0x7FU) + 1;
        if (hdr & 0x80U) {
            for (size_t k = 0; k < run; ++k) {
                if ((px[pos + k] ^ rle[off + k]) != 0) return false;
            }
            off += run;
        }
        else {
            for (size_t k = 0; k < run; ++k) {
                if (px[pos + k] != 0) return false;
            }
        }
        pos += run;
    }
    return true;
}

bool map_brush_delta_apply(
        struct map_brush *b, const struct map_brush_delta *d)
{
    if (!b || !d) return false;
    if (!d->chunks.len) return true;

    locus_cleanup(map_brush_hset_cleanup) struct hset *seen = nullptr;
    locus_cleanup(bits_free) struct bits is_new = {0};
    bits_grow(&is_new, d->chunks.len);
    size_t new_chunks = 0;
    size_t freed_chunks = 0;
    for (size_t i = 0; i < d->chunks.len; ++i) {
        const struct map_brush_chunk_delta *cd = &d->chunks.v[i];
        if (!map_brush_chunk_coords_ok(cd->cx, cd->cy)) return false;
        if (!map_brush_rle_valid(cd->rle.v, cd->rle.len)) return false;

        uint64_t key = map_brush_chunk_key(cd->cx, cd->cy);
        if (hset_test(seen, key)) return false;
        seen = hset_put(seen, key);

        const struct map_brush_chunk *cur = map_brush_chunk_get_c(b, cd->cx, cd->cy);
        if (!cur) {
            if (map_brush_rle_has_nz(cd->rle.v, cd->rle.len)) {
                bits_set(&is_new, i);
                new_chunks++;
            }
        }
        else if (map_brush_rle_xor_becomes_zero(cd->rle.v, cd->rle.len, cur->px)) {
            freed_chunks++;
        }
    }
    if (b->chunks.len - freed_chunks + new_chunks > map_brush_max_chunks)
        return false;

    bool any_changed = false;
    bool need_prune = false;

    // Pass 1: apply deltas to existing chunks and prune emptied ones first so
    // chunk-swapping strokes at map_brush_max_chunks stay self-inverse.
    for (size_t i = 0; i < d->chunks.len; ++i) {
        if (bits_has(&is_new, i)) continue;
        const struct map_brush_chunk_delta *cd = &d->chunks.v[i];
        if (!map_brush_rle_has_nz(cd->rle.v, cd->rle.len)) continue;
        struct map_brush_chunk *c = map_brush_chunk_get(b, cd->cx, cd->cy);
        assert(c);

        map_brush_rle_apply_xor(cd->rle.v, cd->rle.len, c->px);
        if (map_brush_chunk_recount(c) == 0) need_prune = true;
        c->gen = ++b->gen;
        any_changed = true;
    }
    if (need_prune) (void) map_brush_prune_empty(b);

    // Pass 2: allocate and populate newly created chunks.
    for (size_t i = 0; i < d->chunks.len; ++i) {
        if (!bits_has(&is_new, i)) continue;
        const struct map_brush_chunk_delta *cd = &d->chunks.v[i];

        struct map_brush_chunk *c = map_brush_chunk_ensure(b, cd->cx, cd->cy);
        assert(c);
        map_brush_rle_apply_xor(cd->rle.v, cd->rle.len, c->px);
        (void) map_brush_chunk_recount(c);
        c->gen = ++b->gen;
        any_changed = true;
    }

    if (any_changed) b->gen++;
    return true;
}
