/* brush.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// macro-tile coordinate helpers
// -----------------------------------------------------------------------------

constexpr uint32_t io_brush_pack_chunks = 8;
constexpr uint32_t io_brush_bucket_chunks = 64;
constexpr uint32_t io_brush_tile_max_px = io_brush_bucket_chunks * map_brush_chunk_px;
constexpr uint64_t io_brush_max_decode_px =
    (uint64_t) map_brush_max_chunks * map_brush_chunk_bytes * 4ULL;
constexpr int64_t io_brush_min_px =
    -(int64_t) map_brush_chunk_limit * (int64_t) map_brush_chunk_px;
constexpr int64_t io_brush_max_px =
    (int64_t) map_brush_chunk_limit * (int64_t) map_brush_chunk_px - 1;

static inline int64_t io_brush_floor_div(int64_t a, int64_t d)
{
    assert(d > 0);
    int64_t q = a / d;
    int64_t r = a % d;
    return (r < 0) ? (q - 1) : q;
}


// -----------------------------------------------------------------------------
// macro-tile writer
// -----------------------------------------------------------------------------

struct io_brush_pack_entry
{
    int32_t bx, by;
    const struct map_brush_chunk *chunk;
};

static int io_brush_pack_cmp(const void *a_raw, const void *b_raw)
{
    const struct io_brush_pack_entry *a = a_raw;
    const struct io_brush_pack_entry *b = b_raw;
    if (a->by != b->by) return (a->by > b->by) - (a->by < b->by);
    if (a->bx != b->bx) return (a->bx > b->bx) - (a->bx < b->bx);
    if (a->chunk->cy != b->chunk->cy)
        return (a->chunk->cy > b->chunk->cy) - (a->chunk->cy < b->chunk->cy);
    return (a->chunk->cx > b->chunk->cx) - (a->chunk->cx < b->chunk->cx);
}

static void io_w_brush_tile(
        struct writer *w, const struct io_brush_pack_entry *run, size_t len)
{
    assert(len > 0);
    int32_t min_cx = run[0].chunk->cx, max_cx = min_cx;
    int32_t min_cy = run[0].chunk->cy, max_cy = min_cy;
    for (size_t i = 1; i < len; ++i) {
        const struct map_brush_chunk *c = run[i].chunk;
        if (c->cx < min_cx) min_cx = c->cx;
        if (c->cx > max_cx) max_cx = c->cx;
        if (c->cy < min_cy) min_cy = c->cy;
        if (c->cy > max_cy) max_cy = c->cy;
    }

    uint32_t w_px = (uint32_t) (max_cx - min_cx + 1) * map_brush_chunk_px;
    uint32_t h_px = (uint32_t) (max_cy - min_cy + 1) * map_brush_chunk_px;
    locus_cleanup(image_free) struct image img = image_new(w_px, h_px);
    if (image_is_nil(img)) { w->ok = false; return; }

    // R=G=B=v, A=255 allows VP8L subtract-green transform to compress grayscale cleanly.
    size_t total = (size_t) w_px * (size_t) h_px;
    const struct rgba blank = make_rgba(0, 0, 0, 255);
    for (size_t i = 0; i < total; ++i) img.px[i] = blank;

    for (size_t i = 0; i < len; ++i) {
        const struct map_brush_chunk *c = run[i].chunk;
        uint32_t base_x = (uint32_t) (c->cx - min_cx) * map_brush_chunk_px;
        uint32_t base_y = (uint32_t) (c->cy - min_cy) * map_brush_chunk_px;
        for (uint32_t y = 0; y < map_brush_chunk_px; ++y) {
            struct rgba *dst = img.px + ((size_t) (base_y + y) * w_px) + base_x;
            const uint8_t *src = c->px + ((size_t) y * map_brush_chunk_px);
            for (uint32_t x = 0; x < map_brush_chunk_px; ++x)
                dst[x] = make_rgba(src[x], src[x], src[x], 255);
        }
    }

    locus_cleanup(image_buf_free) struct image_buf enc = image_encode(&img, (struct image_opts) {
        .format = image_format_webp,
        .lossless = true,
        .lossless_level = 2,
    });
    if (!enc.data || !enc.len) { w->ok = false; return; }

    writer_open_nl(w);
    writer_sym_cstr(w, "tile");
    writer_i64(w, (int64_t) min_cx * (int64_t) map_brush_chunk_px);
    writer_i64(w, (int64_t) min_cy * (int64_t) map_brush_chunk_px);
    writer_bytes(w, enc.data, enc.len);
    writer_close(w);
}

static void io_w_brush_tiles(struct writer *w, const struct map_brush *b)
{
    if (b->chunks.len == 0) return;

    locus_cleanup(arr_cleanup) arr(struct io_brush_pack_entry) entries = {0};
    arr_reserve(&entries, b->chunks.len);
    for (size_t i = 0; i < b->chunks.len; ++i) {
        const struct map_brush_chunk *c = b->chunks.v[i];
        arr_push(&entries, ((struct io_brush_pack_entry) {
            .bx = (int32_t) io_brush_floor_div(c->cx, io_brush_pack_chunks),
            .by = (int32_t) io_brush_floor_div(c->cy, io_brush_pack_chunks),
            .chunk = c,
        }));
    }
    arr_sort(&entries, io_brush_pack_cmp);

    writer_open_nl(w);
    writer_sym_cstr(w, "tiles");
    for (size_t start = 0; start < entries.len; ) {
        size_t end = start + 1;
        while (end < entries.len &&
               entries.v[end].bx == entries.v[start].bx &&
               entries.v[end].by == entries.v[start].by)
        {
            end++;
        }
        io_w_brush_tile(w, &entries.v[start], end - start);
        if (!w->ok) break;
        start = end;
    }
    writer_close(w);
}

static void io_w_brush(
        struct writer *w, const struct map_brush *b, const struct io_sexpr_w_meta *m)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "brush");
    io_w_entity_meta(w, m, b->id, map_id_nil, b->layer_id, true, false);
    if (!strbuf_empty(&b->name)) writer_field_str(w, "name", strbuf_str(&b->name));
    if (!strbuf_empty(&b->asset.uri)) io_w_asset(w, "asset", &b->asset);

    writer_open_nl(w);
    writer_sym_cstr(w, "origin");
    writer_i64(w, (int64_t) b->origin.x);
    writer_i64(w, (int64_t) b->origin.y);
    writer_close(w);

    writer_field_f64(w, "scale", b->scale);
    writer_field_f64(w, "angle", b->angle);
    writer_field_rgba(w, "tint", b->tint);
    io_w_brush_tiles(w, b);
    writer_close(w);
}


// -----------------------------------------------------------------------------
// macro-tile reader
// -----------------------------------------------------------------------------

struct io_brush_tile_rect
{
    int64_t x0, y0, x1, y1;
};
typedef arr(struct io_brush_tile_rect) io_brush_tile_rect_arr;

struct io_brush_r_state
{
    io_brush_tile_rect_arr seen;
    struct bvh tree;
    uint64_t local_decoded_px;
    uint64_t *decoded_px;
};

static void io_brush_r_state_free(struct io_brush_r_state *st)
{
    bvh_free(&st->tree);
    arr_free(&st->seen);
    *st = (struct io_brush_r_state) {0};
}

struct io_brush_overlap_ctx
{
    const io_brush_tile_rect_arr *seen;
    struct io_brush_tile_rect rect;
    bool hit;
};

static bool io_brush_overlap_visit(
        bvh_node, struct bbox, uint64_t val, void *raw)
{
    struct io_brush_overlap_ctx *octx = raw;
    struct io_brush_tile_rect r = octx->seen->v[(size_t) val];
    if (octx->rect.x0 < r.x1 && r.x0 < octx->rect.x1 &&
        octx->rect.y0 < r.y1 && r.y0 < octx->rect.y1)
    {
        octx->hit = true;
        return false;
    }
    return true;
}

static bool io_brush_tile_rect_push(
        struct io_brush_r_state *st, struct io_brush_tile_rect rect)
{
    if (st->seen.len >= map_brush_max_chunks) return false;
    struct bbox q = make_bbox(
            (double) rect.x0, (double) rect.y0,
            (double) rect.x1, (double) rect.y1);
    struct io_brush_overlap_ctx octx = { .seen = &st->seen, .rect = rect };
    (void) bvh_query_bbox(&st->tree, q, io_brush_overlap_visit, &octx);
    if (octx.hit) return false;

    size_t idx = st->seen.len;
    if (bvh_insert(&st->tree, q, (uint64_t) idx) == bvh_nil) return false;
    arr_push(&st->seen, rect);
    return true;
}

static uint32_t io_r_brush_extract_chunk_px(
        const struct image *img, uint32_t bx, uint32_t by,
        uint8_t out_buf[map_brush_chunk_bytes])
{
    uint32_t bw = locus_min(map_brush_chunk_px, img->w - bx);
    uint32_t bh = locus_min(map_brush_chunk_px, img->h - by);
    uint32_t nz = 0;

    for (uint32_t ly = 0; ly < bh; ++ly) {
        const struct rgba *src = img->px + ((size_t) (by + ly) * img->w) + bx;
        uint8_t *dst = out_buf + ((size_t) ly * map_brush_chunk_px);
        for (uint32_t lx = 0; lx < bw; ++lx) {
            uint8_t v = src[lx].r;
            dst[lx] = v;
            nz += (v != 0);
        }
    }
    return nz;
}

static void io_r_brush_merge_chunk_px(
        const uint8_t buf[map_brush_chunk_bytes],
        uint32_t bw, uint32_t bh, uint32_t nz,
        struct map_brush_chunk *out_c)
{
    if (bw == map_brush_chunk_px && bh == map_brush_chunk_px && out_c->non_zero == 0) {
        memcpy(out_c->px, buf, map_brush_chunk_bytes);
        out_c->non_zero = nz;
        return;
    }

    for (uint32_t ly = 0; ly < bh; ++ly) {
        const uint8_t *src = buf + ((size_t) ly * map_brush_chunk_px);
        uint8_t *dst = out_c->px + ((size_t) ly * map_brush_chunk_px);
        for (uint32_t lx = 0; lx < bw; ++lx) {
            if (src[lx] == 0) continue;
            if (dst[lx] == 0) out_c->non_zero++;
            dst[lx] = src[lx];
        }
    }
}

static bool io_r_brush_tile_scatter_aligned(
        int64_t ox_px, int64_t oy_px, const struct image *img, struct map_brush *out)
{
    bool any_nz = false;
    int32_t base_cx = (int32_t) (ox_px >> 6);
    int32_t base_cy = (int32_t) (oy_px >> 6);

    for (uint32_t by = 0; by < img->h; by += map_brush_chunk_px) {
        uint32_t bh = locus_min(map_brush_chunk_px, img->h - by);
        int32_t cy = base_cy + (int32_t) (by >> 6);

        for (uint32_t bx = 0; bx < img->w; bx += map_brush_chunk_px) {
            uint8_t buf[map_brush_chunk_bytes];
            uint32_t nz = io_r_brush_extract_chunk_px(img, bx, by, buf);
            if (nz == 0) continue;

            any_nz = true;
            int32_t cx = base_cx + (int32_t) (bx >> 6);
            struct map_brush_chunk *c = map_brush_chunk_ensure(out, cx, cy);
            if (!c) return false;

            uint32_t bw = locus_min(map_brush_chunk_px, img->w - bx);
            io_r_brush_merge_chunk_px(buf, bw, bh, nz, c);
        }
    }
    return any_nz;
}

static bool io_r_brush_tile_scatter(
        int64_t ox_px, int64_t oy_px, const struct image *img, struct map_brush *out)
{
    if ((ox_px & 63) == 0 && (oy_px & 63) == 0)
        return io_r_brush_tile_scatter_aligned(ox_px, oy_px, img, out);

    bool any_nz = false;
    for (uint32_t y = 0; y < img->h; ++y) {
        int64_t py = oy_px + (int64_t) y;
        int32_t cy = (int32_t) (py >> 6);
        uint32_t ly = (uint32_t) (py & 63);
        const struct rgba *row = img->px + ((size_t) y * img->w);

        int32_t cur_cx = 0;
        struct map_brush_chunk *cur_chunk = nullptr;
        for (uint32_t x = 0; x < img->w; ++x) {
            uint8_t v = row[x].r;
            if (v == 0) continue;
            any_nz = true;

            int64_t px = ox_px + (int64_t) x;
            int32_t cx = (int32_t) (px >> 6);
            uint32_t lx = (uint32_t) (px & 63);

            if (!cur_chunk || cx != cur_cx) {
                cur_chunk = map_brush_chunk_ensure(out, cx, cy);
                if (!cur_chunk) return false;
                cur_cx = cx;
            }
            size_t idx = (size_t) ly * map_brush_chunk_px + lx;
            if (cur_chunk->px[idx] == 0) cur_chunk->non_zero++;
            cur_chunk->px[idx] = v;
        }
    }
    return any_nz;
}

static bool io_r_brush_tile(
        struct reader *in, struct io_brush_r_state *st, struct map_brush *out)
{
    int64_t ox_px = 0, oy_px = 0;
    locus_cleanup(arr_cleanup) u8_arr raw = {0};
    if (!reader_i64(in, &ox_px) || !reader_i64(in, &oy_px) ||
        !reader_bytes_compat(in, &raw) || !reader_close(in))
        return false;
    if (raw.len == 0) return false;

    struct image_info info = {0};
    if (!image_probe(raw.v, raw.len, &info)) return false;
    if (info.format != image_format_webp) return false;
    if (info.w == 0 || info.h == 0 ||
        info.w > io_brush_tile_max_px || info.h > io_brush_tile_max_px)
        return false;

    uint64_t tile_px = (uint64_t) info.w * (uint64_t) info.h;
    if (tile_px > io_brush_max_decode_px - *st->decoded_px) return false;

    if (ox_px < io_brush_min_px || oy_px < io_brush_min_px ||
        ox_px > io_brush_max_px - (int64_t) (info.w - 1) ||
        oy_px > io_brush_max_px - (int64_t) (info.h - 1))
        return false;

    struct io_brush_tile_rect rect = {
        .x0 = ox_px,
        .y0 = oy_px,
        .x1 = ox_px + (int64_t) info.w,
        .y1 = oy_px + (int64_t) info.h,
    };
    if (!io_brush_tile_rect_push(st, rect)) return false;
    *st->decoded_px += tile_px;

    locus_cleanup(image_free) struct image img = image_decode(raw.v, raw.len);
    if (image_is_nil(img) || img.w != info.w || img.h != info.h) return false;

    return io_r_brush_tile_scatter(ox_px, oy_px, &img, out);
}

static bool io_r_brush_tiles(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_brush *out)
{
    for (size_t i = 0; i < out->chunks.len; ++i) mem_free(out->chunks.v[i]);
    arr_clear(&out->chunks);
    htable_clear(&out->chunk_index);

    locus_cleanup(io_brush_r_state_free) struct io_brush_r_state st = {0};
    st.decoded_px = (ctx && ctx->brush_decoded_px)
        ? ctx->brush_decoded_px : &st.local_decoded_px;
    struct str tk = {0};
    while (reader_next_form(in, &tk)) {
        if (str_eq(tk, str_lit("tile"))) {
            if (!io_r_brush_tile(in, &st, out)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, tk)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_brush(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_brush *out, struct io_sexpr_r_meta *out_meta)
{
    *out = map_brush_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool matched = false;
        if (!io_r_entity_meta(
                ctx, in, key, map_kind_brush,
                io_meta_layer | io_meta_name, out_meta, &matched))
            return false;
        if (matched) continue;

        if (str_eq(key, str_lit("asset"))) {
            if (!io_r_asset(in, &out->asset)) return false;
        }
        else if (str_eq(key, str_lit("origin"))) {
            int64_t ox = 0, oy = 0;
            if (!reader_i64(in, &ox) || !reader_i64(in, &oy) || !reader_close(in))
                return false;
            if (ox < INT32_MIN || ox > INT32_MAX || oy < INT32_MIN || oy > INT32_MAX)
                return false;
            out->origin.x = (int32_t) ox;
            out->origin.y = (int32_t) oy;
        }
        else if (str_eq(key, str_lit("scale"))) {
            if (!io_r_f64(in, &out->scale) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("angle"))) {
            if (!io_r_f64(in, &out->angle) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("tint"))) {
            if (!io_r_rgba(in, &out->tint)) return false;
        }
        else if (str_eq(key, str_lit("tiles"))) {
            if (!io_r_brush_tiles(ctx, in, out)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->id = out_meta->id;
    out->layer_id = out_meta->layer.id;
    out->name = out_meta->name;
    out_meta->name = (struct strbuf) {0};
    if (ctx->by_seq && (out->id == map_id_nil || out->layer_id == map_id_nil))
        return false;

    (void) map_brush_prune_empty(out);
    return map_brush_valid(out);
}
