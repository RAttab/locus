/* image.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

static_assert(sizeof(struct rgba) == 4);


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static bool image_calc_bytes(uint32_t w, uint32_t h, size_t *out_bytes)
{
    if (!w || !h || w > image_dim_max || h > image_dim_max) return false;

    size_t count = 0;
    size_t bytes = 0;
    if (ckd_mul(&count, (size_t) w, (size_t) h)) return false;
    if (ckd_mul(&bytes, count, sizeof(struct rgba))) return false;
    if (bytes > image_bytes_max) return false;

    if (out_bytes) *out_bytes = bytes;
    return true;
}

bool image_format_dims_valid(uint32_t w, uint32_t h, enum image_format fmt)
{
    uint32_t max_dim = image_format_dim_max(fmt);
    if (!w || !h || w > max_dim || h > max_dim) return false;
    return image_calc_bytes(w, h, nullptr);
}

static uint32_t image_dpi_to_ppm(uint32_t dpi)
{
    if (!dpi) return 0;
    double ppm = (double) dpi / 0.0254;
    if (ppm >= (double) UINT32_MAX) return UINT32_MAX;
    long val = lround(ppm);
    return val > 0 ? (uint32_t) val : 0;
}

static uint8_t image_clamp_quality(uint8_t quality)
{
    return quality ? locus_bound(quality, (uint8_t) 1, (uint8_t) 100) : 90;
}

static struct image_buf image_buf_copy_free(
        void *src, size_t len, void (*free_fn)(void *), const char *codec)
{
    uint8_t *copy = mem_alloc(len);
    if (copy) memcpy(copy, src, len);
    else errf("%s output alloc failed", codec);
    free_fn(src);
    return copy ? (struct image_buf) { .data = copy, .len = len } : (struct image_buf) {0};
}

static void image_tj_free(void *p)
{
    tj3Free(p);
}

static uint32_t image_ppm_to_dpi(uint32_t ppm)
{
    if (!ppm) return 0;
    double dpi = (double) ppm * 0.0254;
    if (dpi >= (double) UINT32_MAX) return UINT32_MAX;
    long val = lround(dpi);
    return val > 0 ? (uint32_t) val : 0;
}


// -----------------------------------------------------------------------------
// lifecycle & pixel ops
// -----------------------------------------------------------------------------

struct image image_new(uint32_t w, uint32_t h)
{
    size_t bytes = 0;
    if (!image_calc_bytes(w, h, &bytes)) {
        errf("invalid image dimensions: %ux%u", w, h);
        return (struct image) {0};
    }

    struct rgba *px = mem_alloc(bytes);
    if (!px) {
        errf("failed to allocate %zu image bytes", bytes);
        return (struct image) {0};
    }

    return (struct image) { .w = w, .h = h, .px = px };
}

void image_free(struct image *img)
{
    if (!img) return;
    mem_free(img->px);
    *img = (struct image) {0};
}

struct image image_clone(const struct image *src)
{
    if (!src || image_is_nil(*src)) return (struct image) {0};

    struct image dst = image_new(src->w, src->h);
    if (image_is_nil(dst)) return (struct image) {0};

    dst.dpi = src->dpi;
    memcpy(dst.px, src->px, (size_t) src->w * src->h * sizeof(struct rgba));
    return dst;
}

void image_buf_free(struct image_buf *buf)
{
    if (!buf) return;
    mem_free(buf->data);
    *buf = (struct image_buf) {0};
}

void image_flip_y(struct image *img)
{
    if (!img || image_is_nil(*img) || img->h <= 1) return;

    size_t row_bytes = 0;
    if (!image_calc_bytes(img->w, 1, &row_bytes)) return;

    uint8_t *tmp = mem_alloc(row_bytes);
    if (!tmp) {
        err("failed to allocate row buffer for flip");
        return;
    }

    uint8_t *base = (uint8_t *) img->px;
    for (uint32_t y = 0; y < img->h / 2; ++y) {
        uint8_t *top = base + ((size_t) y * row_bytes);
        uint8_t *bot = base + ((size_t) (img->h - 1 - y) * row_bytes);
        memcpy(tmp, top, row_bytes);
        memcpy(top, bot, row_bytes);
        memcpy(bot, tmp, row_bytes);
    }

    mem_free(tmp);
}


// -----------------------------------------------------------------------------
// format detection
// -----------------------------------------------------------------------------

enum image_format image_detect_mem(const void *data, size_t len)
{
    if (!data || !len) return image_format_nil;

    const uint8_t *b = data;
    static constexpr uint8_t png_magic[8] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
    };

    if (len >= sizeof(png_magic) && memcmp(b, png_magic, sizeof(png_magic)) == 0)
        return image_format_png;

    if (len >= 12 && memcmp(b, "RIFF", 4) == 0 && memcmp(b + 8, "WEBP", 4) == 0)
        return image_format_webp;

    if (len >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF)
        return image_format_jpeg;

    return image_format_nil;
}

enum image_format image_detect_ext(struct str path)
{
    struct str ext = path_ext(path);
    if (str_empty(ext)) return image_format_nil;

    static const struct
    {
        struct str ext;
        enum image_format fmt;
    } table[] = {
        { str_lit(".png"),  image_format_png },
        { str_lit(".webp"), image_format_webp },
        { str_lit(".jpg"),  image_format_jpeg },
        { str_lit(".jpeg"), image_format_jpeg },
    };

    for (size_t i = 0; i < array_len(table); ++i) {
        if (str_eq_ci(ext, table[i].ext))
            return table[i].fmt;
    }

    return image_format_nil;
}


// -----------------------------------------------------------------------------
// png
// -----------------------------------------------------------------------------

struct image_png_dec
{
    const uint8_t *src;
    size_t len;
    size_t pos;
    png_structp png;
    png_infop info;
    png_bytep *rows;
    struct image img;
};

struct image_png_enc
{
    const struct image *img;
    struct { uint32_t x, y; } dpi;
    png_structp png;
    png_infop info;
    png_bytep *rows;
    struct image_buf out;
    size_t cap;
};

// libpng's core API does not return error codes from read/write calls; instead,
// on any error it invokes this handler, which MUST NOT return (otherwise libpng
// calls abort()). Unwind via png_longjmp() back to setjmp(png_jmpbuf(...)).
static void image_png_err(png_structp png, png_const_charp msg)
{
    errf("png: %s", msg ? msg : "unknown error");
    png_longjmp(png, 1);
}

static void image_png_warn(png_structp, png_const_charp) {}

// libpng's I/O callbacks do not take a user_data parameter directly; instead,
// png_set_read_fn() stashes ctx inside png and the callback fetches it back
// with png_get_io_ptr().
static void image_png_read(png_structp png, png_bytep dst, size_t len)
{
    struct image_png_dec *ctx = png_get_io_ptr(png);
    assert(ctx && ctx->pos <= ctx->len);
    if (len > ctx->len - ctx->pos)
        png_error(png, "unexpected end of png data");

    memcpy(dst, ctx->src + ctx->pos, len);
    ctx->pos += len;
}

static png_bytep *image_png_alloc_rows(const struct image *img)
{
    png_bytep *rows = mem_array_alloc_t(png_bytep, img->h);
    if (!rows) return nullptr;

    for (uint32_t y = 0; y < img->h; ++y)
        rows[y] = (png_bytep) (img->px + ((size_t) y * img->w));
    return rows;
}

static bool image_png_setup_rgba(
        png_structp png, png_infop info, int bit_depth, int color_type, png_uint_32 w)
{
    if (bit_depth == 16) png_set_strip_16(png);
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
        png_set_expand_gray_1_2_4_to_8(png);

    bool has_trns = png_get_valid(png, info, PNG_INFO_tRNS) != 0;
    if (has_trns) png_set_tRNS_to_alpha(png);

    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
        png_set_gray_to_rgb(png);

    if (!((color_type & PNG_COLOR_MASK_ALPHA) || has_trns))
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);

    (void) png_set_interlace_handling(png);
    png_read_update_info(png, info);

    if (png_get_channels(png, info) != 4 ||
        png_get_bit_depth(png, info) != 8 ||
        png_get_rowbytes(png, info) != (size_t) w * sizeof(struct rgba)) {
        err("png failed to normalize to 8-bit rgba");
        return false;
    }
    return true;
}

// Kept out-of-line so setjmp() lives in its own frame while all owned pointers
// (ctx->rows, ctx->img, ctx->png, ctx->info) live in the caller's struct. That
// prevents longjmp from clobbering locals under -O3 -Werror (-Wclobbered) and
// guarantees leak-free cleanup in image_decode_png() after a jump.
[[gnu::noinline]]
static bool image_png_dec_run(struct image_png_dec *ctx)
{
    if (setjmp(png_jmpbuf(ctx->png))) return false;

    png_set_user_limits(ctx->png, image_dim_max, image_dim_max);
    png_set_chunk_cache_max(ctx->png, 64);
    png_set_chunk_malloc_max(ctx->png, 8 * 1024 * 1024);
    png_set_keep_unknown_chunks(ctx->png, PNG_HANDLE_CHUNK_NEVER, nullptr, 0);
    png_set_read_fn(ctx->png, ctx, image_png_read);

    png_read_info(ctx->png, ctx->info);

    png_uint_32 w = 0, h = 0;
    int bit_depth = 0, color_type = 0;
    png_get_IHDR(ctx->png, ctx->info, &w, &h, &bit_depth, &color_type, nullptr, nullptr, nullptr);

    if (!image_calc_bytes(w, h, nullptr)) {
        errf("png dimensions exceed limits: %ux%u", w, h);
        return false;
    }
    if (!image_png_setup_rgba(ctx->png, ctx->info, bit_depth, color_type, w))
        return false;

    ctx->img = image_new(w, h);
    if (image_is_nil(ctx->img)) return false;

    png_uint_32 ppm_x = 0, ppm_y = 0;
    int unit_type = 0;
    if (png_get_pHYs(ctx->png, ctx->info, &ppm_x, &ppm_y, &unit_type) &&
        unit_type == PNG_RESOLUTION_METER) {
        ctx->img.dpi.x = image_ppm_to_dpi(ppm_x);
        ctx->img.dpi.y = image_ppm_to_dpi(ppm_y);
    }

    ctx->rows = image_png_alloc_rows(&ctx->img);
    if (!ctx->rows) return false;

    png_read_image(ctx->png, ctx->rows);
    png_read_end(ctx->png, nullptr);
    return true;
}

// Validates the 8-byte PNG signature + leading 25-byte IHDR chunk and advances r
// past IHDR. Enforces ISO/IEC 15948 §5.6 (IHDR must be the first chunk), which
// libpng otherwise relaxes for unknown ancillary chunks under PNG_HANDLE_CHUNK_NEVER.
static bool image_png_parse_ihdr(
        struct mread *r, uint32_t *out_w, uint32_t *out_h)
{
    uint32_t ihdr_len = 0, w = 0, h = 0;
    const uint8_t *ihdr_type = nullptr;
    if (!mread_skip(r, 8) ||
        !mread_u32_be(r, &ihdr_len) || ihdr_len != 13 ||
        !(ihdr_type = mread_ptr(r, 4)) || memcmp(ihdr_type, "IHDR", 4) != 0 ||
        !mread_u32_be(r, &w) || !mread_u32_be(r, &h) ||
        !mread_skip(r, 9))
        return false;
    if (!image_calc_bytes(w, h, nullptr)) return false;

    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return true;
}

static struct image image_decode_png(const void *data, size_t len)
{
    struct mread hdr = mread_mem(data, len);
    if (!image_png_parse_ihdr(&hdr, nullptr, nullptr)) {
        err("png: missing or invalid leading IHDR chunk");
        return (struct image) {0};
    }

    struct image_png_dec ctx = { .src = data, .len = len };

    ctx.png = png_create_read_struct(
            PNG_LIBPNG_VER_STRING, nullptr, image_png_err, image_png_warn);
    if (!ctx.png) {
        err("failed to create png read struct");
        return (struct image) {0};
    }

    ctx.info = png_create_info_struct(ctx.png);
    if (!ctx.info) {
        err("failed to create png info struct");
        png_destroy_read_struct(&ctx.png, nullptr, nullptr);
        return (struct image) {0};
    }

    bool ok = image_png_dec_run(&ctx);
    mem_free(ctx.rows);
    png_destroy_read_struct(&ctx.png, &ctx.info, nullptr);

    if (!ok) { image_free(&ctx.img); return (struct image) {0}; }
    return ctx.img;
}

// See image_png_read() for why libpng fetches ctx via png_get_io_ptr().
static void image_png_write(png_structp png, png_bytep src, size_t len)
{
    struct image_png_enc *ctx = png_get_io_ptr(png);
    assert(ctx);
    if (!len) return;

    size_t need = 0;
    if (ckd_add(&need, ctx->out.len, len))
        png_error(png, "png output size overflow");

    if (need > ctx->cap) {
        size_t new_cap = ctx->cap ? ctx->cap : 4096;
        while (new_cap < need) {
            if (ckd_mul(&new_cap, new_cap, 2)) {
                new_cap = need;
                break;
            }
        }

        uint8_t *next = mem_realloc(ctx->out.data, ctx->cap, new_cap);
        if (!next) png_error(png, "png output alloc failed");
        ctx->out.data = next;
        ctx->cap = new_cap;
    }

    memcpy(ctx->out.data + ctx->out.len, src, len);
    ctx->out.len = need;
}

static void image_png_flush(png_structp) {}

// Out-of-line setjmp() boundary; see image_png_dec_run().
[[gnu::noinline]]
static bool image_png_enc_run(struct image_png_enc *ctx)
{
    if (setjmp(png_jmpbuf(ctx->png))) return false;

    png_set_write_fn(ctx->png, ctx, image_png_write, image_png_flush);
    png_set_IHDR(ctx->png, ctx->info, ctx->img->w, ctx->img->h, 8, PNG_COLOR_TYPE_RGBA,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);

    if (ctx->dpi.x > 0 && ctx->dpi.y > 0) {
        png_set_pHYs(ctx->png, ctx->info, image_dpi_to_ppm(ctx->dpi.x),
                     image_dpi_to_ppm(ctx->dpi.y), PNG_RESOLUTION_METER);
    }

    png_write_info(ctx->png, ctx->info);

    ctx->rows = image_png_alloc_rows(ctx->img);
    if (!ctx->rows) return false;

    png_write_image(ctx->png, ctx->rows);
    png_write_end(ctx->png, nullptr);
    return true;
}

static struct image_buf image_encode_png(
        const struct image *img, uint32_t dpi_x, uint32_t dpi_y)
{
    struct image_png_enc ctx = {
        .img = img,
        .dpi = { dpi_x, dpi_y },
    };

    ctx.png = png_create_write_struct(
            PNG_LIBPNG_VER_STRING, nullptr, image_png_err, image_png_warn);
    if (!ctx.png) {
        err("failed to create png write struct");
        return (struct image_buf) {0};
    }

    ctx.info = png_create_info_struct(ctx.png);
    if (!ctx.info) {
        err("failed to create png write info struct");
        png_destroy_write_struct(&ctx.png, nullptr);
        return (struct image_buf) {0};
    }

    bool ok = image_png_enc_run(&ctx);
    mem_free(ctx.rows);
    png_destroy_write_struct(&ctx.png, &ctx.info);

    if (!ok) { image_buf_free(&ctx.out); return (struct image_buf) {0}; }
    return ctx.out;
}


// -----------------------------------------------------------------------------
// webp
// -----------------------------------------------------------------------------

static struct image image_decode_webp(const void *data, size_t len)
{
    int w = 0, h = 0;
    if (!WebPGetInfo(data, len, &w, &h)) {
        err("invalid webp header");
        return (struct image) {0};
    }

    size_t bytes = 0;
    if (w <= 0 || h <= 0 || !image_calc_bytes((uint32_t) w, (uint32_t) h, &bytes)) {
        errf("webp dimensions exceed limits: %dx%d", w, h);
        return (struct image) {0};
    }

    struct image img = image_new((uint32_t) w, (uint32_t) h);
    if (image_is_nil(img)) return (struct image) {0};

    int stride = (int) ((size_t) w * sizeof(struct rgba));
    if (!WebPDecodeRGBAInto(data, len, (uint8_t *) img.px, bytes, stride)) {
        err("failed to decode webp image");
        image_free(&img);
        return (struct image) {0};
    }

    return img;
}

static struct image_buf image_encode_webp_lossless_level(
        const struct image *img, int level)
{
    WebPConfig cfg;
    if (!WebPConfigInit(&cfg) || !WebPConfigLosslessPreset(&cfg, level)) {
        err("failed to configure lossless webp preset");
        return (struct image_buf) {0};
    }
    cfg.exact = 1;
    if (!WebPValidateConfig(&cfg)) {
        err("invalid lossless webp config");
        return (struct image_buf) {0};
    }

    WebPPicture pic;
    if (!WebPPictureInit(&pic)) {
        err("failed to initialize webp picture");
        return (struct image_buf) {0};
    }
    pic.use_argb = 1;
    pic.width = (int) img->w;
    pic.height = (int) img->h;

    WebPMemoryWriter wrt;
    WebPMemoryWriterInit(&wrt);
    pic.writer = WebPMemoryWrite;
    pic.custom_ptr = &wrt;

    int stride = (int) ((size_t) img->w * sizeof(struct rgba));
    bool ok = WebPPictureImportRGBA(&pic, (const uint8_t *) img->px, stride)
        && WebPEncode(&cfg, &pic);
    WebPPictureFree(&pic);
    if (!ok || !wrt.mem || !wrt.size) {
        WebPMemoryWriterClear(&wrt);
        err("failed to encode lossless webp image");
        return (struct image_buf) {0};
    }

    uint8_t *copy = mem_alloc(wrt.size);
    if (!copy) {
        WebPMemoryWriterClear(&wrt);
        err("webp output alloc failed");
        return (struct image_buf) {0};
    }
    memcpy(copy, wrt.mem, wrt.size);
    size_t len = wrt.size;
    WebPMemoryWriterClear(&wrt);
    return (struct image_buf) { .data = copy, .len = len };
}

static struct image_buf image_encode_webp(
        const struct image *img, struct image_opts opts)
{
    if (img->w > image_webp_dim_max || img->h > image_webp_dim_max) {
        errf("webp dimensions exceed %upx limit: %ux%u",
                image_webp_dim_max, img->w, img->h);
        return (struct image_buf) {0};
    }

    if (opts.lossless && opts.lossless_level > 0U) {
        int level = locus_bound((int) opts.lossless_level - 1, 0, 9);
        return image_encode_webp_lossless_level(img, level);
    }

    int w = (int) img->w;
    int h = (int) img->h;
    int stride = (int) ((size_t) img->w * sizeof(struct rgba));

    uint8_t *webp_out = nullptr;
    size_t webp_len = 0;
    if (opts.lossless)
        webp_len = WebPEncodeLosslessRGBA((const uint8_t *) img->px, w, h, stride, &webp_out);
    else {
        uint8_t q = image_clamp_quality(opts.quality);
        webp_len = WebPEncodeRGBA((const uint8_t *) img->px, w, h, stride, (float) q, &webp_out);
    }

    if (!webp_len || !webp_out) {
        if (webp_out) WebPFree(webp_out);
        err("failed to encode webp image");
        return (struct image_buf) {0};
    }

    return image_buf_copy_free(webp_out, webp_len, WebPFree, "webp");
}


// -----------------------------------------------------------------------------
// jpeg
// -----------------------------------------------------------------------------

static void image_jpeg_read_dpi(tjhandle tj, uint32_t *dpi_x, uint32_t *dpi_y)
{
    int units = tj3Get(tj, TJPARAM_DENSITYUNITS);
    int dx = tj3Get(tj, TJPARAM_XDENSITY);
    int dy = tj3Get(tj, TJPARAM_YDENSITY);
    if (units != 1 && units != 2) return;

    double mul = (units == 2) ? 2.54 : 1.0;
    if (dx > 0) *dpi_x = (uint32_t) lround((double) dx * mul);
    if (dy > 0) *dpi_y = (uint32_t) lround((double) dy * mul);
}

static struct image image_decode_jpeg(const void *data, size_t len)
{
    tjhandle tj = tj3Init(TJINIT_DECOMPRESS);
    if (!tj) {
        err("failed to initialize jpeg decompressor");
        return (struct image) {0};
    }

    struct image img = {0};
    if (tj3Set(tj, TJPARAM_STOPONWARNING, 1) < 0 ||
        tj3DecompressHeader(tj, data, len) < 0) {
        errf("jpeg header error: %s", tj3GetErrorStr(tj));
        goto out;
    }

    int w = tj3Get(tj, TJPARAM_JPEGWIDTH);
    int h = tj3Get(tj, TJPARAM_JPEGHEIGHT);
    if (w <= 0 || h <= 0 || !image_calc_bytes((uint32_t) w, (uint32_t) h, nullptr)) {
        errf("jpeg dimensions exceed limits: %dx%d", w, h);
        goto out;
    }

    img = image_new((uint32_t) w, (uint32_t) h);
    if (image_is_nil(img)) goto out;

    int pitch = (int) ((size_t) w * sizeof(struct rgba));
    if (tj3Decompress8(tj, data, len, (unsigned char *) img.px, pitch, TJPF_RGBA) < 0) {
        errf("jpeg decode error: %s", tj3GetErrorStr(tj));
        image_free(&img);
        goto out;
    }

    image_jpeg_read_dpi(tj, &img.dpi.x, &img.dpi.y);

out:
    tj3Destroy(tj);
    return img;
}

static struct image_buf image_encode_jpeg(
        const struct image *img, struct image_opts opts,
        uint32_t dpi_x, uint32_t dpi_y)
{
    tjhandle tj = tj3Init(TJINIT_COMPRESS);
    if (!tj) {
        err("failed to initialize jpeg compressor");
        return (struct image_buf) {0};
    }

    struct image_buf out = {0};
    uint8_t q = image_clamp_quality(opts.quality);
    int subsamp = q >= 90 ? TJSAMP_444 : TJSAMP_420;
    if (tj3Set(tj, TJPARAM_QUALITY, (int) q) < 0 ||
        tj3Set(tj, TJPARAM_SUBSAMP, subsamp) < 0) {
        errf("jpeg config error: %s", tj3GetErrorStr(tj));
        goto out;
    }

    if (dpi_x > 0 && dpi_y > 0) {
        int xd = (int) locus_min(dpi_x, (uint32_t) UINT16_MAX);
        int yd = (int) locus_min(dpi_y, (uint32_t) UINT16_MAX);
        if (tj3Set(tj, TJPARAM_DENSITYUNITS, 1) < 0 ||
            tj3Set(tj, TJPARAM_XDENSITY, xd) < 0 ||
            tj3Set(tj, TJPARAM_YDENSITY, yd) < 0) {
            errf("jpeg density error: %s", tj3GetErrorStr(tj));
            goto out;
        }
    }

    unsigned char *jpeg_out = nullptr;
    size_t jpeg_len = 0;
    int pitch = (int) ((size_t) img->w * sizeof(struct rgba));
    if (tj3Compress8(tj, (const unsigned char *) img->px, (int) img->w, pitch,
                     (int) img->h, TJPF_RGBA, &jpeg_out, &jpeg_len) < 0 ||
        !jpeg_out || !jpeg_len) {
        errf("jpeg encode error: %s", tj3GetErrorStr(tj));
        if (jpeg_out) tj3Free(jpeg_out);
        goto out;
    }

    out = image_buf_copy_free(jpeg_out, jpeg_len, image_tj_free, "jpeg");

out:
    tj3Destroy(tj);
    return out;
}


// -----------------------------------------------------------------------------
// codec i/o
// -----------------------------------------------------------------------------

struct image image_decode(const void *data, size_t len)
{
    if (!data || !len) {
        err("empty image buffer");
        return (struct image) {0};
    }

    switch (image_detect_mem(data, len))
    {
    case image_format_png:  { return image_decode_png(data, len); }
    case image_format_webp: { return image_decode_webp(data, len); }
    case image_format_jpeg: { return image_decode_jpeg(data, len); }
    default: { err("unrecognized image format"); return (struct image) {0}; }
    }
}

struct image image_load(struct str path)
{
    if (!path_is_valid(path)) {
        err("invalid image load path");
        return (struct image) {0};
    }

    locus_cleanup(mfile_close) struct mfile file = mfile_open(path);
    if (mfile_is_nil(file)) {
        errf_errno("unable to open image '%.*s'", str_fmt(path));
        return (struct image) {0};
    }
    return image_decode(file.ptr, file.len);
}

struct image_buf image_encode(const struct image *img, struct image_opts opts)
{
    if (!img || image_is_nil(*img) || !image_calc_bytes(img->w, img->h, nullptr)) {
        err("cannot encode nil or oversized image");
        return (struct image_buf) {0};
    }

    enum image_format fmt = opts.format ? opts.format : image_format_png;
    uint32_t dpi_x = opts.dpi ? opts.dpi : img->dpi.x;
    uint32_t dpi_y = opts.dpi ? opts.dpi : img->dpi.y;
    if (dpi_x && !dpi_y) dpi_y = dpi_x;
    if (dpi_y && !dpi_x) dpi_x = dpi_y;

    switch (fmt)
    {
    case image_format_png:  { return image_encode_png(img, dpi_x, dpi_y); }
    case image_format_webp: { return image_encode_webp(img, opts); }
    case image_format_jpeg: { return image_encode_jpeg(img, opts, dpi_x, dpi_y); }
    default: { errf("unsupported image format: %u", fmt); return (struct image_buf) {0}; }
    }
}

bool image_save(const struct image *img, struct str path)
{
    return image_save_opts(img, path, (struct image_opts) {0});
}

bool image_save_opts(
        const struct image *img, struct str path, struct image_opts opts)
{
    if (!path_is_valid(path)) {
        err("invalid image save path");
        return false;
    }

    if (opts.format == image_format_nil) {
        opts.format = image_detect_ext(path);
        if (opts.format == image_format_nil) opts.format = image_format_png;
    }

    locus_cleanup(image_buf_free) struct image_buf buf = image_encode(img, opts);
    if (!buf.data || !buf.len) return false;

    if (!file_write_atomic(path, buf.data, buf.len, false)) {
        errf_errno("unable to save image '%.*s'", str_fmt(path));
        return false;
    }
    return true;
}
