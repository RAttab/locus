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

static uint32_t image_dpi_to_ppm(uint32_t dpi)
{
    if (!dpi) return 0;
    double ppm = (double) dpi / 0.0254;
    if (ppm >= (double) UINT32_MAX) return UINT32_MAX;
    long val = lround(ppm);
    return val > 0 ? (uint32_t) val : 0;
}

static uint32_t image_ppm_to_dpi(uint32_t ppm)
{
    if (!ppm) return 0;
    double dpi = (double) ppm * 0.0254;
    if (dpi >= (double) UINT32_MAX) return UINT32_MAX;
    long val = lround(dpi);
    return val > 0 ? (uint32_t) val : 0;
}

static bool image_write_all(int fd, const uint8_t *data, size_t len, const char *path)
{
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, data + written, len - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            errf_errno("unable to write '%s'", path);
            return false;
        }
        written += (size_t) n;
    }
    return true;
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

    size_t bytes = 0;
    if (!image_calc_bytes(src->w, src->h, &bytes)) {
        errf("invalid image dimensions for clone: %ux%u", src->w, src->h);
        return (struct image) {0};
    }

    struct image dst = image_new(src->w, src->h);
    if (image_is_nil(dst)) return (struct image) {0};

    dst.dpi_x = src->dpi_x;
    dst.dpi_y = src->dpi_y;
    memcpy(dst.px, src->px, bytes);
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

enum image_format image_detect_ext(const char *path)
{
    if (!path) return image_format_nil;

    struct str s = make_str_cstr_n(path, PATH_MAX);
    struct str_split slash = str_rcut_char(s, '/');
    if (slash.ok) s = slash.tail;

    struct str_split dot = str_rcut_char(s, '.');
    if (!dot.ok || !dot.tail.len) return image_format_nil;

    static const struct
    {
        struct str ext;
        enum image_format fmt;
    } table[] = {
        { str_lit("png"),  image_format_png },
        { str_lit("webp"), image_format_webp },
        { str_lit("jpg"),  image_format_jpeg },
        { str_lit("jpeg"), image_format_jpeg },
    };

    for (size_t i = 0; i < array_len(table); ++i) {
        if (str_eq_ci(dot.tail, table[i].ext))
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
    uint32_t dpi_x, dpi_y;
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

static void image_png_warn(png_structp, png_const_charp)
{
}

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
    png_get_IHDR(ctx->png, ctx->info, &w, &h, &bit_depth, &color_type,
                 nullptr, nullptr, nullptr);

    if (!image_calc_bytes(w, h, nullptr)) {
        errf("png dimensions exceed limits: %ux%u", w, h);
        return false;
    }

    if (bit_depth == 16) png_set_strip_16(ctx->png);
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(ctx->png);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
        png_set_expand_gray_1_2_4_to_8(ctx->png);

    bool has_trns = png_get_valid(ctx->png, ctx->info, PNG_INFO_tRNS) != 0;
    if (has_trns) png_set_tRNS_to_alpha(ctx->png);

    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
        png_set_gray_to_rgb(ctx->png);

    bool has_alpha = (color_type & PNG_COLOR_MASK_ALPHA) || has_trns;
    if (!has_alpha) png_set_filler(ctx->png, 0xFF, PNG_FILLER_AFTER);

    (void) png_set_interlace_handling(ctx->png);
    png_read_update_info(ctx->png, ctx->info);

    if (png_get_channels(ctx->png, ctx->info) != 4 ||
        png_get_bit_depth(ctx->png, ctx->info) != 8 ||
        png_get_rowbytes(ctx->png, ctx->info) != (size_t) w * sizeof(struct rgba)) {
        err("png failed to normalize to 8-bit rgba");
        return false;
    }

    ctx->img = image_new(w, h);
    if (image_is_nil(ctx->img)) return false;

    png_uint_32 ppm_x = 0, ppm_y = 0;
    int unit_type = 0;
    if (png_get_pHYs(ctx->png, ctx->info, &ppm_x, &ppm_y, &unit_type) &&
        unit_type == PNG_RESOLUTION_METER) {
        ctx->img.dpi_x = image_ppm_to_dpi(ppm_x);
        ctx->img.dpi_y = image_ppm_to_dpi(ppm_y);
    }

    ctx->rows = mem_array_alloc_t(png_bytep, h);
    if (!ctx->rows) return false;
    for (uint32_t y = 0; y < h; ++y)
        ctx->rows[y] = (png_bytep) (ctx->img.px + ((size_t) y * w));

    png_read_image(ctx->png, ctx->rows);
    png_read_end(ctx->png, nullptr);
    return true;
}

static struct image image_decode_png(const void *data, size_t len)
{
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

    if (!ok) {
        image_free(&ctx.img);
        return (struct image) {0};
    }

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

static void image_png_flush(png_structp)
{
}

// Out-of-line setjmp() boundary; see image_png_dec_run().
[[gnu::noinline]]
static bool image_png_enc_run(struct image_png_enc *ctx)
{
    if (setjmp(png_jmpbuf(ctx->png))) return false;

    png_set_write_fn(ctx->png, ctx, image_png_write, image_png_flush);
    png_set_IHDR(
            ctx->png,
            ctx->info,
            ctx->img->w,
            ctx->img->h,
            8,
            PNG_COLOR_TYPE_RGBA,
            PNG_INTERLACE_NONE,
            PNG_COMPRESSION_TYPE_DEFAULT,
            PNG_FILTER_TYPE_DEFAULT);

    if (ctx->dpi_x > 0 && ctx->dpi_y > 0) {
        png_set_pHYs(
                ctx->png,
                ctx->info,
                image_dpi_to_ppm(ctx->dpi_x),
                image_dpi_to_ppm(ctx->dpi_y),
                PNG_RESOLUTION_METER);
    }

    png_write_info(ctx->png, ctx->info);

    ctx->rows = mem_array_alloc_t(png_bytep, ctx->img->h);
    if (!ctx->rows) return false;
    for (uint32_t y = 0; y < ctx->img->h; ++y)
        ctx->rows[y] = (png_bytep) (ctx->img->px + ((size_t) y * ctx->img->w));

    png_write_image(ctx->png, ctx->rows);
    png_write_end(ctx->png, nullptr);
    return true;
}

static struct image_buf image_encode_png(
        const struct image *img, uint32_t dpi_x, uint32_t dpi_y)
{
    struct image_png_enc ctx = {
        .img = img,
        .dpi_x = dpi_x,
        .dpi_y = dpi_y,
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

    if (!ok) {
        image_buf_free(&ctx.out);
        return (struct image_buf) {0};
    }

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

static struct image_buf image_encode_webp(
        const struct image *img, struct image_opts opts)
{
    int w = (int) img->w;
    int h = (int) img->h;
    int stride = (int) ((size_t) img->w * sizeof(struct rgba));

    uint8_t *webp_out = nullptr;
    size_t webp_len = 0;
    if (opts.lossless)
        webp_len = WebPEncodeLosslessRGBA((const uint8_t *) img->px, w, h, stride, &webp_out);
    else {
        uint8_t q = opts.quality ? locus_bound(opts.quality, (uint8_t) 1, (uint8_t) 100) : 90;
        webp_len = WebPEncodeRGBA((const uint8_t *) img->px, w, h, stride, (float) q, &webp_out);
    }

    if (!webp_len || !webp_out) {
        if (webp_out) WebPFree(webp_out);
        err("failed to encode webp image");
        return (struct image_buf) {0};
    }

    uint8_t *copy = mem_alloc(webp_len);
    if (!copy) {
        WebPFree(webp_out);
        err("webp output alloc failed");
        return (struct image_buf) {0};
    }

    memcpy(copy, webp_out, webp_len);
    WebPFree(webp_out);
    return (struct image_buf) { .data = copy, .len = webp_len };
}


// -----------------------------------------------------------------------------
// jpeg
// -----------------------------------------------------------------------------

static struct image image_decode_jpeg(const void *data, size_t len)
{
    tjhandle tj = tj3Init(TJINIT_DECOMPRESS);
    if (!tj) {
        err("failed to initialize jpeg decompressor");
        return (struct image) {0};
    }

    if (tj3Set(tj, TJPARAM_STOPONWARNING, 1) < 0) {
        errf("jpeg config error: %s", tj3GetErrorStr(tj));
        tj3Destroy(tj);
        return (struct image) {0};
    }

    if (tj3DecompressHeader(tj, data, len) < 0) {
        errf("jpeg header error: %s", tj3GetErrorStr(tj));
        tj3Destroy(tj);
        return (struct image) {0};
    }

    int w = tj3Get(tj, TJPARAM_JPEGWIDTH);
    int h = tj3Get(tj, TJPARAM_JPEGHEIGHT);
    if (w <= 0 || h <= 0 || !image_calc_bytes((uint32_t) w, (uint32_t) h, nullptr)) {
        errf("jpeg dimensions exceed limits: %dx%d", w, h);
        tj3Destroy(tj);
        return (struct image) {0};
    }

    struct image img = image_new((uint32_t) w, (uint32_t) h);
    if (image_is_nil(img)) {
        tj3Destroy(tj);
        return (struct image) {0};
    }

    int pitch = (int) ((size_t) w * sizeof(struct rgba));
    if (tj3Decompress8(tj, data, len, (unsigned char *) img.px, pitch, TJPF_RGBA) < 0) {
        errf("jpeg decode error: %s", tj3GetErrorStr(tj));
        image_free(&img);
        tj3Destroy(tj);
        return (struct image) {0};
    }

    int units = tj3Get(tj, TJPARAM_DENSITYUNITS);
    int dx = tj3Get(tj, TJPARAM_XDENSITY);
    int dy = tj3Get(tj, TJPARAM_YDENSITY);
    if (units == 1) {
        if (dx > 0) img.dpi_x = (uint32_t) dx;
        if (dy > 0) img.dpi_y = (uint32_t) dy;
    }
    else if (units == 2) {
        if (dx > 0) img.dpi_x = (uint32_t) lround((double) dx * 2.54);
        if (dy > 0) img.dpi_y = (uint32_t) lround((double) dy * 2.54);
    }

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

    uint8_t q = opts.quality ? locus_bound(opts.quality, (uint8_t) 1, (uint8_t) 100) : 90;
    int subsamp = q >= 90 ? TJSAMP_444 : TJSAMP_420;

    if (tj3Set(tj, TJPARAM_QUALITY, (int) q) < 0 || tj3Set(tj, TJPARAM_SUBSAMP, subsamp) < 0) {
        errf("jpeg config error: %s", tj3GetErrorStr(tj));
        tj3Destroy(tj);
        return (struct image_buf) {0};
    }

    if (dpi_x > 0 && dpi_y > 0) {
        int xd = (int) locus_min(dpi_x, (uint32_t) UINT16_MAX);
        int yd = (int) locus_min(dpi_y, (uint32_t) UINT16_MAX);
        if (tj3Set(tj, TJPARAM_DENSITYUNITS, 1) < 0 ||
            tj3Set(tj, TJPARAM_XDENSITY, xd) < 0 ||
            tj3Set(tj, TJPARAM_YDENSITY, yd) < 0) {
            errf("jpeg density error: %s", tj3GetErrorStr(tj));
            tj3Destroy(tj);
            return (struct image_buf) {0};
        }
    }

    unsigned char *jpeg_out = nullptr;
    size_t jpeg_len = 0;
    int w = (int) img->w;
    int h = (int) img->h;
    int pitch = (int) ((size_t) img->w * sizeof(struct rgba));

    if (tj3Compress8(tj, (const unsigned char *) img->px, w, pitch, h,
                     TJPF_RGBA, &jpeg_out, &jpeg_len) < 0 || !jpeg_out || !jpeg_len) {
        errf("jpeg encode error: %s", tj3GetErrorStr(tj));
        if (jpeg_out) tj3Free(jpeg_out);
        tj3Destroy(tj);
        return (struct image_buf) {0};
    }

    uint8_t *copy = mem_alloc(jpeg_len);
    if (!copy) {
        err("jpeg output alloc failed");
        tj3Free(jpeg_out);
        tj3Destroy(tj);
        return (struct image_buf) {0};
    }

    memcpy(copy, jpeg_out, jpeg_len);
    tj3Free(jpeg_out);
    tj3Destroy(tj);

    return (struct image_buf) { .data = copy, .len = jpeg_len };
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
    default:
    {
        err("unrecognized image format");
        return (struct image) {0};
    }
    }
}

struct image image_load(const char *path)
{
    locus_cleanup(mfile_close) struct mfile file = mfile_open(path);
    if (mfile_is_nil(file)) return (struct image) {0};
    return image_decode(file.ptr, file.len);
}

struct image_buf image_encode(const struct image *img, struct image_opts opts)
{
    if (!img || image_is_nil(*img) || !image_calc_bytes(img->w, img->h, nullptr)) {
        err("cannot encode nil or oversized image");
        return (struct image_buf) {0};
    }

    enum image_format fmt = opts.format ? opts.format : image_format_png;
    uint32_t dpi_x = opts.dpi ? opts.dpi : img->dpi_x;
    uint32_t dpi_y = opts.dpi ? opts.dpi : img->dpi_y;
    if (dpi_x && !dpi_y) dpi_y = dpi_x;
    if (dpi_y && !dpi_x) dpi_x = dpi_y;

    switch (fmt)
    {
    case image_format_png:  { return image_encode_png(img, dpi_x, dpi_y); }
    case image_format_webp: { return image_encode_webp(img, opts); }
    case image_format_jpeg: { return image_encode_jpeg(img, opts, dpi_x, dpi_y); }
    default:
    {
        errf("unsupported image format: %u", fmt);
        return (struct image_buf) {0};
    }
    }
}

bool image_save(const struct image *img, const char *path)
{
    return image_save_opts(img, path, (struct image_opts) {0});
}

bool image_save_opts(
        const struct image *img, const char *path, struct image_opts opts)
{
    if (!path || !path[0]) {
        err("invalid image save path");
        return false;
    }

    struct str path_s = make_str_cstr_n(path, PATH_MAX);
    char tmp_path[PATH_MAX] = {0};
    if (path_s.len + 4 >= sizeof(tmp_path)) {
        errf("image path too long (%zu >= %zu)", path_s.len + 4, sizeof(tmp_path));
        return false;
    }
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);

    if (opts.format == image_format_nil) {
        opts.format = image_detect_ext(path);
        if (opts.format == image_format_nil) opts.format = image_format_png;
    }

    locus_cleanup(image_buf_free) struct image_buf buf = image_encode(img, opts);
    if (!buf.data || !buf.len) return false;

    int fd = open(tmp_path, O_CREAT | O_TRUNC | O_WRONLY, 0644);
    if (fd < 0) {
        errf_errno("unable to create '%s'", tmp_path);
        return false;
    }

    if (!image_write_all(fd, buf.data, buf.len, tmp_path)) goto fail_close;
    if (close(fd) < 0) {
        errf_errno("unable to close '%s'", tmp_path);
        goto fail_unlink;
    }
    if (rename(tmp_path, path) < 0) {
        errf_errno("unable to rename '%s' to '%s'", tmp_path, path);
        goto fail_unlink;
    }

    return true;

  fail_close:
    (void) close(fd);
  fail_unlink:
    (void) unlink(tmp_path);
    return false;
}
