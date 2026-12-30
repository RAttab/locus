/* image_test.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct image image_test_make_pattern(
        uint32_t w, uint32_t h, uint32_t dpi_x, uint32_t dpi_y, bool with_alpha)
{
    struct image img = image_new(w, h);
    if (!expect(!image_is_nil(img))) return (struct image) {0};
    img.dpi.x = dpi_x;
    img.dpi.y = dpi_y;

    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t r = (uint8_t) ((x * 251 + y * 13) & 0xFF);
            uint8_t g = (uint8_t) ((y * 239 + x * 29) & 0xFF);
            uint8_t b = (uint8_t) (((x + y) * 197 + 41) & 0xFF);
            uint8_t a = 0xFF;
            if (with_alpha) {
                if (((x + y) % 5) == 0) a = 0;
                else if (((x + y) % 3) == 0) a = 128;
                else a = (uint8_t) (64 + ((x * 37 + y * 19) % 191));
            }
            *image_at(&img, x, y) = make_rgba(r, g, b, a);
        }
    }

    return img;
}

static void image_check_exact(
        struct test_loc loc,
        const struct image *got,
        const struct image *exp,
        uint32_t exp_dpi_x,
        uint32_t exp_dpi_y)
{
    test_scope_push(loc, "w=%u h=%u dpi=(%u,%u)", exp->w, exp->h, exp_dpi_x, exp_dpi_y);
    require(!image_is_nil(*got));
    expect_eq(got->w, exp->w);
    expect_eq(got->h, exp->h);
    expect_eq(got->dpi.x, exp_dpi_x);
    expect_eq(got->dpi.y, exp_dpi_y);

    if (got->w == exp->w && got->h == exp->h) {
        for (uint32_t y = 0; y < exp->h; ++y) {
            for (uint32_t x = 0; x < exp->w; ++x) {
                struct rgba g = got->px[(size_t) y * got->w + x];
                struct rgba e = exp->px[(size_t) y * exp->w + x];
                if (g.r != e.r || g.g != e.g || g.b != e.b || g.a != e.a) {
                    expect_fail("pixel (%u,%u) got=(%u,%u,%u,%u) exp=(%u,%u,%u,%u)",
                                x, y, g.r, g.g, g.b, g.a, e.r, e.g, e.b, e.a);
                    test_scope_pop();
                    return;
                }
            }
        }
    }

    test_scope_pop();
}

static void image_check_near(
        struct test_loc loc,
        const struct image *got,
        const struct image *exp,
        uint32_t exp_dpi_x,
        uint32_t exp_dpi_y,
        int tol,
        bool opaque_alpha)
{
    test_scope_push(loc, "w=%u h=%u tol=%d", exp->w, exp->h, tol);
    require(!image_is_nil(*got));
    expect_eq(got->w, exp->w);
    expect_eq(got->h, exp->h);
    expect_eq(got->dpi.x, exp_dpi_x);
    expect_eq(got->dpi.y, exp_dpi_y);

    if (got->w == exp->w && got->h == exp->h) {
        for (uint32_t y = 0; y < exp->h; ++y) {
            for (uint32_t x = 0; x < exp->w; ++x) {
                struct rgba g = got->px[(size_t) y * got->w + x];
                struct rgba e = exp->px[(size_t) y * exp->w + x];
                int dr = abs((int) g.r - (int) e.r);
                int dg = abs((int) g.g - (int) e.g);
                int db = abs((int) g.b - (int) e.b);
                uint8_t exp_a = opaque_alpha ? 0xFF : e.a;
                int da = abs((int) g.a - (int) exp_a);
                if (dr > tol || dg > tol || db > tol || (opaque_alpha ? g.a != 0xFF : da > tol)) {
                    expect_fail("pixel (%u,%u) got=(%u,%u,%u,%u) exp=(%u,%u,%u,%u)",
                                x, y, g.r, g.g, g.b, g.a, e.r, e.g, e.b, exp_a);
                    test_scope_pop();
                    return;
                }
            }
        }
    }

    test_scope_pop();
}

static uint32_t image_test_crc32(const uint8_t *buf, size_t len)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= buf[i];
        for (int b = 0; b < 8; ++b)
            crc = (crc & 1) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
    }
    return crc ^ 0xFFFFFFFFU;
}

static void image_test_write_be32(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t) (v >> 24);
    dst[1] = (uint8_t) (v >> 16);
    dst[2] = (uint8_t) (v >> 8);
    dst[3] = (uint8_t) v;
}


// -----------------------------------------------------------------------------
// lifecycle & pixel ops
// -----------------------------------------------------------------------------

static void t_image_lifecycle(void)
{
    struct image nil = {0};
    expect(image_is_nil(nil));
    expect(image_is_nil((struct image) { .w = 4, .h = 4, .px = nullptr }));

    struct rgba dummy = make_rgba(1, 2, 3, 4);
    expect(image_is_nil((struct image) { .w = 0, .h = 4, .px = &dummy }));
    expect(image_is_nil((struct image) { .w = 4, .h = 0, .px = &dummy }));

    // Valid allocation & zero initialization.
    struct image img = image_new(4, 3);
    require(!image_is_nil(img));
    expect_eq(img.w, 4U);
    expect_eq(img.h, 3U);
    expect_eq(img.dpi.x, 0U);
    expect_eq(img.dpi.y, 0U);
    utils_check_rgba_eq(test_loc_here(), *image_at(&img, 0, 0), rgba_nil());
    utils_check_rgba_eq(test_loc_here(), *image_at(&img, 3, 2), rgba_nil());

    *image_at(&img, 2, 1) = make_rgba(11, 22, 33, 44);
    img.dpi.x = 300;
    img.dpi.y = 150;
    utils_check_rgba_eq(test_loc_here(), img.px[1 * 4 + 2], make_rgba(11, 22, 33, 44));

    // Clone copies pixels and metadata independently.
    struct image copy = image_clone(&img);
    require(!image_is_nil(copy));
    image_check_exact(test_loc_here(), &copy, &img, 300, 150);
    *image_at(&copy, 2, 1) = make_rgba(99, 88, 77, 66);
    utils_check_rgba_eq(test_loc_here(), *image_at(&img, 2, 1), make_rgba(11, 22, 33, 44));

    // Nil clone & double free safety.
    struct image clone_nil = image_clone(nullptr);
    expect(image_is_nil(clone_nil));
    clone_nil = image_clone(&nil);
    expect(image_is_nil(clone_nil));

    image_free(&copy);
    expect(image_is_nil(copy));
    expect_null(copy.px);
    image_free(&copy);
    image_free(nullptr);

    struct image_buf buf = {0};
    image_buf_free(&buf);
    image_buf_free(nullptr);
    image_free(&img);

    // Invalid dimension rejections.
    static const struct { uint32_t w, h; } bad_dims[] = {
        { 0, 0 },
        { 0, 4 },
        { 4, 0 },
        { image_dim_max + 1, 1 },
        { 1, image_dim_max + 1 },
        { image_dim_max, image_dim_max },
    };

    for (size_t i = 0; i < array_len(bad_dims); ++i) {
        test_scope("bad_dims %ux%u", bad_dims[i].w, bad_dims[i].h) {
            test_stderr_clear();
            struct image bad = image_new(bad_dims[i].w, bad_dims[i].h);
            expect(image_is_nil(bad));
            char err_buf[256] = {0};
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
            image_free(&bad);
        }
    }
}

static void t_image_flip_y(void)
{
    // Safe no-op on nullptr, nil, and height-1 images.
    image_flip_y(nullptr);
    struct image nil = {0};
    image_flip_y(&nil);

    locus_cleanup(image_free) struct image h1 = image_test_make_pattern(5, 1, 0, 0, true);
    locus_cleanup(image_free) struct image h1_exp = image_clone(&h1);
    image_flip_y(&h1);
    image_check_exact(test_loc_here(), &h1, &h1_exp, 0, 0);

    // Odd and even heights.
    static constexpr uint32_t heights[] = { 2, 3, 4, 7 };
    for (size_t i = 0; i < array_len(heights); ++i) {
        uint32_t h = heights[i];
        test_scope("height=%u", h) {
            locus_cleanup(image_free) struct image orig =
                    image_test_make_pattern(5, h, 72, 72, true);
            locus_cleanup(image_free) struct image flipped = image_clone(&orig);
            image_flip_y(&flipped);

            for (uint32_t y = 0; y < h; ++y) {
                for (uint32_t x = 0; x < orig.w; ++x) {
                    utils_check_rgba_eq(
                            test_loc_here(),
                            *image_at(&flipped, x, y),
                            *image_at(&orig, x, h - 1 - y));
                }
            }

            image_flip_y(&flipped);
            image_check_exact(test_loc_here(), &flipped, &orig, 72, 72);
        }
    }
}


// -----------------------------------------------------------------------------
// format detection
// -----------------------------------------------------------------------------

static void t_image_detect(void)
{
    static constexpr uint8_t png_sig[8] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
    };
    static constexpr uint8_t webp_sig[12] = {
        'R', 'I', 'F', 'F', 0x24, 0x00, 0x00, 0x00, 'W', 'E', 'B', 'P',
    };
    static constexpr uint8_t avi_sig[12] = {
        'R', 'I', 'F', 'F', 0x24, 0x00, 0x00, 0x00, 'A', 'V', 'I', ' ',
    };
    static constexpr uint8_t jpeg_sig[3] = { 0xFF, 0xD8, 0xFF };
    static constexpr uint8_t junk[16] = { 1, 2, 3, 4, 5, 6, 7, 8 };

    expect_eq(image_detect_mem(nullptr, 0), image_format_nil);
    expect_eq(image_detect_mem(png_sig, 0), image_format_nil);
    expect_eq(image_detect_mem(png_sig, 7), image_format_nil);
    expect_eq(image_detect_mem(png_sig, sizeof(png_sig)), image_format_png);
    expect_eq(image_detect_mem(webp_sig, 11), image_format_nil);
    expect_eq(image_detect_mem(webp_sig, sizeof(webp_sig)), image_format_webp);
    expect_eq(image_detect_mem(avi_sig, sizeof(avi_sig)), image_format_nil);
    expect_eq(image_detect_mem(jpeg_sig, 2), image_format_nil);
    expect_eq(image_detect_mem(jpeg_sig, sizeof(jpeg_sig)), image_format_jpeg);
    expect_eq(image_detect_mem(junk, sizeof(junk)), image_format_nil);

    static const struct { const char *path; enum image_format exp; } ext_cases[] = {
        { nullptr,                image_format_nil },
        { "",                     image_format_nil },
        { "no_ext",               image_format_nil },
        { "trailing.",            image_format_nil },
        { "/dir.png/file",        image_format_nil },
        { "map.bmp",              image_format_nil },
        { "shot.png",             image_format_png },
        { "SHOT.PNG",             image_format_png },
        { "/tmp/a.jpg/out.WebP",  image_format_webp },
        { "tex.jpg",              image_format_jpeg },
        { "tex.JPEG",             image_format_jpeg },
    };

    for (size_t i = 0; i < array_len(ext_cases); ++i) {
        test_scope("path=%s", ext_cases[i].path ? ext_cases[i].path : "(null)") {
            expect_eq(image_detect_ext(make_str_cstr(ext_cases[i].path)), ext_cases[i].exp);
        }
    }
}


static constexpr uint8_t image_seed_png_rgb[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
    0x08, 0x02, 0x00, 0x00, 0x00, 0x7b, 0x40, 0xe8, 0xdd, 0x00, 0x00, 0x00,
    0x0f, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xe0, 0x12, 0x91, 0xd3,
    0x30, 0xb2, 0x01, 0x00, 0x02, 0x37, 0x00, 0xd3, 0x5b, 0x56, 0x51, 0xd8,
    0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};
static constexpr uint8_t image_seed_png_gray[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
    0x08, 0x00, 0x00, 0x00, 0x00, 0xd1, 0x49, 0x20, 0x56, 0x00, 0x00, 0x00,
    0x0b, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x48, 0x39, 0x01, 0x00,
    0x01, 0x93, 0x01, 0x2d, 0x81, 0x43, 0xbe, 0x76, 0x00, 0x00, 0x00, 0x00,
    0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};
static constexpr uint8_t image_seed_png_pal[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
    0x08, 0x03, 0x00, 0x00, 0x00, 0xc3, 0xfc, 0x8f, 0xb8, 0x00, 0x00, 0x00,
    0x06, 0x50, 0x4c, 0x54, 0x45, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x95,
    0x53, 0x6f, 0x48, 0x00, 0x00, 0x00, 0x02, 0x74, 0x52, 0x4e, 0x53, 0x80,
    0xff, 0x60, 0x12, 0xba, 0xfe, 0x00, 0x00, 0x00, 0x0b, 0x49, 0x44, 0x41,
    0x54, 0x78, 0x9c, 0x63, 0x60, 0x60, 0x04, 0x00, 0x00, 0x04, 0x00, 0x02,
    0xbf, 0x7a, 0x3f, 0x4a, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44,
    0xae, 0x42, 0x60, 0x82,
};
static constexpr uint8_t image_seed_png_u16[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
    0x10, 0x06, 0x00, 0x00, 0x00, 0x4f, 0x85, 0x18, 0xca, 0x00, 0x00, 0x00,
    0x11, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x10, 0x32, 0x09, 0xab,
    0x98, 0xb5, 0xe7, 0xde, 0x07, 0x00, 0x0d, 0xa9, 0x04, 0x39, 0x53, 0x00,
    0xc9, 0xba, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42,
    0x60, 0x82,
};
static constexpr uint8_t image_seed_png_ga[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
    0x08, 0x04, 0x00, 0x00, 0x00, 0x5e, 0x2b, 0xb7, 0x01, 0x00, 0x00, 0x00,
    0x0d, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x30, 0x6a, 0xb8, 0xf4,
    0x1f, 0x00, 0x04, 0xf0, 0x02, 0x84, 0x26, 0xba, 0xf5, 0x1f, 0x00, 0x00,
    0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};
static constexpr uint8_t image_seed_png_gray2_trns[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01,
    0x02, 0x00, 0x00, 0x00, 0x00, 0x96, 0xe7, 0x48, 0xb0, 0x00, 0x00, 0x00,
    0x02, 0x74, 0x52, 0x4e, 0x53, 0x00, 0x01, 0x01, 0x94, 0xfd, 0xae, 0x00,
    0x00, 0x00, 0x0a, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x90, 0x06,
    0x00, 0x00, 0x1d, 0x00, 0x1c, 0x8e, 0xf4, 0xf5, 0x21, 0x00, 0x00, 0x00,
    0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};
static constexpr uint8_t image_seed_png_adam7[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x05,
    0x08, 0x06, 0x00, 0x00, 0x01, 0xfa, 0x68, 0x16, 0x73, 0x00, 0x00, 0x00,
    0x68, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x0d, 0x8a, 0x31, 0x0d, 0xc0,
    0x30, 0x0c, 0x04, 0x3d, 0x67, 0xb6, 0x3a, 0x96, 0x47, 0x86, 0x02, 0x30,
    0x87, 0x00, 0x08, 0x87, 0x48, 0xa6, 0x11, 0x29, 0x34, 0x3c, 0x95, 0x40,
    0x64, 0x08, 0x85, 0x60, 0x06, 0x19, 0xdd, 0x5f, 0x5e, 0xff, 0xf7, 0x47,
    0x85, 0xef, 0xa4, 0xcd, 0x2b, 0xa9, 0xc4, 0xca, 0x1d, 0x57, 0x52, 0xe7,
    0x86, 0x88, 0x0f, 0x48, 0x5b, 0x76, 0x05, 0x56, 0x8c, 0xca, 0x8f, 0x4f,
    0x1e, 0x4e, 0x55, 0x87, 0x4f, 0x7d, 0x51, 0xe2, 0xf5, 0x19, 0xc7, 0xa9,
    0xc8, 0xe3, 0x55, 0xe0, 0x0a, 0x1e, 0x81, 0x2f, 0x78, 0x8b, 0x0d, 0xaf,
    0xb6, 0xb2, 0x1b, 0x2c, 0xfb, 0x72, 0xdb, 0xf1, 0x1f, 0xe2, 0x9c, 0x3a,
    0xd4, 0x76, 0x7e, 0xbf, 0x17, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e,
    0x44, 0xae, 0x42, 0x60, 0x82,
};


// -----------------------------------------------------------------------------
// codecs
// -----------------------------------------------------------------------------

static void t_image_png_roundtrip(void)
{
    locus_cleanup(image_free) struct image src =
            image_test_make_pattern(19, 13, 150, 200, true);

    // 1. Default options -> PNG, fallback to img->dpi_{x,y}.
    locus_cleanup(image_buf_free) struct image_buf buf_fb =
            image_encode(&src, (struct image_opts) {0});
    require_not_null(buf_fb.data);
    expect_gt(buf_fb.len, 0U);
    expect_eq(image_detect_mem(buf_fb.data, buf_fb.len), image_format_png);

    locus_cleanup(image_free) struct image dec_fb =
            image_decode(buf_fb.data, buf_fb.len);
    image_check_exact(test_loc_here(), &dec_fb, &src, 150, 200);

    // 2. Explicit 300 DPI and 72 DPI override pHYs round-trip.
    static constexpr uint32_t dpis[] = { 300, 72 };
    for (size_t i = 0; i < array_len(dpis); ++i) {
        test_scope("dpi=%u", dpis[i]) {
            locus_cleanup(image_buf_free) struct image_buf buf = image_encode(
                    &src, (struct image_opts) { .format = image_format_png, .dpi = dpis[i] });
            if (expect_not_null(buf.data)) {
                locus_cleanup(image_free) struct image dec = image_decode(buf.data, buf.len);
                image_check_exact(test_loc_here(), &dec, &src, dpis[i], dpis[i]);
            }
        }
    }

    // 3. Unspecified DPI stays 0.
    src.dpi.x = 0;
    src.dpi.y = 0;
    locus_cleanup(image_buf_free) struct image_buf buf_zero =
            image_encode(&src, (struct image_opts) { .format = image_format_png });
    require_not_null(buf_zero.data);
    locus_cleanup(image_free) struct image dec_zero =
            image_decode(buf_zero.data, buf_zero.len);
    image_check_exact(test_loc_here(), &dec_zero, &src, 0, 0);

    // 4. Non-RGBA PNG normalization (RGB, Gray, Palette+tRNS, 16-bit RGBA).
    locus_cleanup(image_free) struct image dec_rgb =
            image_decode(image_seed_png_rgb, sizeof(image_seed_png_rgb));
    require(!image_is_nil(dec_rgb));
    expect_eq(dec_rgb.w, 2U);
    expect_eq(dec_rgb.h, 1U);
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_rgb, 0, 0), make_rgba(10, 20, 30, 255));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_rgb, 1, 0), make_rgba(40, 50, 60, 255));

    locus_cleanup(image_free) struct image dec_gray =
            image_decode(image_seed_png_gray, sizeof(image_seed_png_gray));
    require(!image_is_nil(dec_gray));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_gray, 0, 0), make_rgba(100, 100, 100, 255));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_gray, 1, 0), make_rgba(200, 200, 200, 255));

    locus_cleanup(image_free) struct image dec_pal =
            image_decode(image_seed_png_pal, sizeof(image_seed_png_pal));
    require(!image_is_nil(dec_pal));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_pal, 0, 0), make_rgba(1, 2, 3, 128));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_pal, 1, 0), make_rgba(4, 5, 6, 255));

    locus_cleanup(image_free) struct image dec_u16 =
            image_decode(image_seed_png_u16, sizeof(image_seed_png_u16));
    require(!image_is_nil(dec_u16));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_u16, 0, 0), make_rgba(0x12, 0x56, 0x9A, 0xDE));

    // 5. Gray+Alpha, sub-8-bit Gray+tRNS, and Adam7 interlaced PNGs.
    locus_cleanup(image_free) struct image dec_ga =
            image_decode(image_seed_png_ga, sizeof(image_seed_png_ga));
    require(!image_is_nil(dec_ga));
    expect_eq(dec_ga.w, 2U);
    expect_eq(dec_ga.h, 1U);
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_ga, 0, 0), make_rgba(50, 50, 50, 128));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_ga, 1, 0), make_rgba(210, 210, 210, 255));

    locus_cleanup(image_free) struct image dec_g2 =
            image_decode(image_seed_png_gray2_trns, sizeof(image_seed_png_gray2_trns));
    require(!image_is_nil(dec_g2));
    expect_eq(dec_g2.w, 4U);
    expect_eq(dec_g2.h, 1U);
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_g2, 0, 0), make_rgba(0x00, 0x00, 0x00, 255));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_g2, 1, 0), make_rgba(0x55, 0x55, 0x55, 0));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_g2, 2, 0), make_rgba(0xAA, 0xAA, 0xAA, 255));
    utils_check_rgba_eq(test_loc_here(), *image_at(&dec_g2, 3, 0), make_rgba(0xFF, 0xFF, 0xFF, 255));

    locus_cleanup(image_free) struct image dec_adam7 =
            image_decode(image_seed_png_adam7, sizeof(image_seed_png_adam7));
    require(!image_is_nil(dec_adam7));
    expect_eq(dec_adam7.w, 5U);
    expect_eq(dec_adam7.h, 5U);
    for (uint32_t y = 0; y < 5; ++y) {
        for (uint32_t x = 0; x < 5; ++x) {
            struct rgba exp = make_rgba(
                    (uint8_t) ((x * 47 + 10) & 0xFF),
                    (uint8_t) ((y * 53 + 20) & 0xFF),
                    (uint8_t) (((x + y) * 31 + 30) & 0xFF),
                    ((x + y) % 2) ? 200 : 255);
            utils_check_rgba_eq(test_loc_here(), *image_at(&dec_adam7, x, y), exp);
        }
    }
}

static void t_image_webp_roundtrip(void)
{
    // Lossless mode preserves exact RGBA values for non-zero alpha pixels.
    locus_cleanup(image_free) struct image src = image_new(17, 11);
    require(!image_is_nil(src));
    for (uint32_t y = 0; y < src.h; ++y) {
        for (uint32_t x = 0; x < src.w; ++x) {
            uint8_t a = ((x + y) % 4 == 0) ? 128 : 255;
            *image_at(&src, x, y) = make_rgba(
                    (uint8_t) (x * 15), (uint8_t) (y * 23), (uint8_t) ((x + y) * 9), a);
        }
    }

    locus_cleanup(image_buf_free) struct image_buf buf_ll = image_encode(
            &src, (struct image_opts) { .format = image_format_webp, .lossless = true });
    require_not_null(buf_ll.data);
    expect_eq(image_detect_mem(buf_ll.data, buf_ll.len), image_format_webp);

    locus_cleanup(image_free) struct image dec_ll = image_decode(buf_ll.data, buf_ll.len);
    image_check_exact(test_loc_here(), &dec_ll, &src, 0, 0);

    // Lossless levels 1..10 preserve bit-exact RGBA even under alpha == 0 (cfg.exact = 1).
    locus_cleanup(image_free) struct image exact_src = image_new(16, 12);
    require(!image_is_nil(exact_src));
    for (uint32_t y = 0; y < exact_src.h; ++y) {
        for (uint32_t x = 0; x < exact_src.w; ++x) {
            uint8_t a = ((x + y) % 3 == 0) ? 0 : (uint8_t) (60 + x * 11);
            *image_at(&exact_src, x, y) = make_rgba(
                    (uint8_t) (10 + x * 13), (uint8_t) (20 + y * 17),
                    (uint8_t) (30 + (x ^ y) * 7), a);
        }
    }
    static constexpr uint8_t levels[] = { 1, 2, 6, 10 };
    for (size_t i = 0; i < array_len(levels); ++i) {
        locus_cleanup(image_buf_free) struct image_buf buf_lvl = image_encode(
                &exact_src, (struct image_opts) {
                    .format = image_format_webp,
                    .lossless = true,
                    .lossless_level = levels[i],
                });
        require_not_null(buf_lvl.data);
        locus_cleanup(image_free) struct image dec_lvl =
                image_decode(buf_lvl.data, buf_lvl.len);
        image_check_exact(test_loc_here(), &dec_lvl, &exact_src, 0, 0);
    }

    // Lossy mode on smooth gradient preserves dimensions and approximate color/alpha.
    locus_cleanup(image_free) struct image smooth = image_new(16, 16);
    require(!image_is_nil(smooth));
    for (uint32_t y = 0; y < smooth.h; ++y) {
        for (uint32_t x = 0; x < smooth.w; ++x)
            *image_at(&smooth, x, y) = make_rgba(120, 180, 60, 200);
    }

    locus_cleanup(image_buf_free) struct image_buf buf_lossy = image_encode(
            &smooth, (struct image_opts) { .format = image_format_webp, .quality = 95 });
    require_not_null(buf_lossy.data);
    expect_eq(image_detect_mem(buf_lossy.data, buf_lossy.len), image_format_webp);

    locus_cleanup(image_free) struct image dec_lossy =
            image_decode(buf_lossy.data, buf_lossy.len);
    image_check_near(test_loc_here(), &dec_lossy, &smooth, 0, 0, 12, false);
}

static void t_image_jpeg_roundtrip(void)
{
    locus_cleanup(image_free) struct image src = image_new(16, 16);
    require(!image_is_nil(src));
    src.dpi.x = 72;
    src.dpi.y = 72;

    for (uint32_t y = 0; y < src.h; ++y) {
        for (uint32_t x = 0; x < src.w; ++x)
            *image_at(&src, x, y) = make_rgba(200, 100, 50, 123);
    }

    // Quality 95 (4:4:4) + explicit 300 DPI.
    locus_cleanup(image_buf_free) struct image_buf buf = image_encode(
            &src, (struct image_opts) {
                .format = image_format_jpeg,
                .quality = 95,
                .dpi = 300,
            });
    require_not_null(buf.data);
    expect_eq(image_detect_mem(buf.data, buf.len), image_format_jpeg);

    locus_cleanup(image_free) struct image dec = image_decode(buf.data, buf.len);
    image_check_near(test_loc_here(), &dec, &src, 300, 300, 8, true);

    // Quality 75 (4:2:0) + fallback img->dpi_{x,y}.
    locus_cleanup(image_buf_free) struct image_buf buf_72 = image_encode(
            &src, (struct image_opts) { .format = image_format_jpeg, .quality = 75 });
    require_not_null(buf_72.data);

    locus_cleanup(image_free) struct image dec_72 = image_decode(buf_72.data, buf_72.len);
    image_check_near(test_loc_here(), &dec_72, &src, 72, 72, 16, true);
}


// -----------------------------------------------------------------------------
// file i/o & errors
// -----------------------------------------------------------------------------

static void t_image_file_io(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_image_test_XXXXXX");
    require(dir.ok);

    char png_path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    char webp_path[PATH_MAX] = {0};
    char jpg_path[PATH_MAX] = {0};
    char noext_path[PATH_MAX] = {0};
    test_join_path(png_path, sizeof(png_path), dir.path, "shot.png");
    test_join_path(bak_path, sizeof(bak_path), dir.path, "shot.png.bak");
    test_join_path(webp_path, sizeof(webp_path), dir.path, "tex.webp");
    test_join_path(jpg_path, sizeof(jpg_path), dir.path, "photo.jpg");
    test_join_path(noext_path, sizeof(noext_path), dir.path, "default_png");

    // 1. Save & load PNG (no .tmp.* / .bak* left behind).
    locus_cleanup(image_free) struct image src1 =
            image_test_make_pattern(11, 9, 300, 300, true);
    expect(image_save(&src1, make_str_cstr(png_path)));
    expect(file_exists(make_str_cstr(png_path)));
    utils_check_no_tmp(test_loc_here(), dir.path);
    expect(!file_exists(make_str_cstr(bak_path)));

    locus_cleanup(image_free) struct image load1 = image_load(make_str_cstr(png_path));
    image_check_exact(test_loc_here(), &load1, &src1, 300, 300);

    // 2. Overwrite existing PNG with new dimensions (still no .tmp.* / .bak*).
    locus_cleanup(image_free) struct image src2 =
            image_test_make_pattern(5, 7, 72, 72, true);
    expect(image_save(&src2, make_str_cstr(png_path)));
    utils_check_no_tmp(test_loc_here(), dir.path);
    expect(!file_exists(make_str_cstr(bak_path)));

    locus_cleanup(image_free) struct image load2 = image_load(make_str_cstr(png_path));
    image_check_exact(test_loc_here(), &load2, &src2, 72, 72);

    // 3. Infer WebP & JPEG from extension, and default unknown ext to PNG.
    locus_cleanup(image_free) struct image solid = image_new(8, 8);
    require(!image_is_nil(solid));
    for (uint32_t i = 0; i < solid.w * solid.h; ++i)
        solid.px[i] = make_rgba(40, 120, 220, 255);

    expect(image_save_opts(&solid, make_str_cstr(webp_path),
            (struct image_opts) { .lossless = true }));
    locus_cleanup(image_free) struct image load_webp = image_load(make_str_cstr(webp_path));
    image_check_exact(test_loc_here(), &load_webp, &solid, 0, 0);

    expect(image_save_opts(&solid, make_str_cstr(jpg_path),
            (struct image_opts) { .quality = 95, .dpi = 150 }));
    locus_cleanup(image_free) struct image load_jpg = image_load(make_str_cstr(jpg_path));
    image_check_near(test_loc_here(), &load_jpg, &solid, 150, 150, 8, true);

    expect(image_save(&src2, make_str_cstr(noext_path)));
    locus_cleanup(image_free) struct image load_noext = image_load(make_str_cstr(noext_path));
    image_check_exact(test_loc_here(), &load_noext, &src2, 72, 72);

    // 4. File error paths.
    char missing_path[PATH_MAX] = {0};
    char empty_path[PATH_MAX] = {0};
    char corrupt_path[PATH_MAX] = {0};
    char bad_dir_path[PATH_MAX] = {0};
    test_join_path(missing_path, sizeof(missing_path), dir.path, "missing.png");
    test_join_path(empty_path, sizeof(empty_path), dir.path, "empty.png");
    test_join_path(corrupt_path, sizeof(corrupt_path), dir.path, "corrupt.png");
    test_join_path(bad_dir_path, sizeof(bad_dir_path), dir.path, "no_dir/out.png");

    test_write_file(test_loc_here(), empty_path, "", 0);
    test_write_file(test_loc_here(), corrupt_path, "not an image", 12);

    test_stderr_clear();
    struct image bad_load = image_load(make_str_cstr(missing_path));
    expect(image_is_nil(bad_load));
    char err_buf[256] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    bad_load = image_load(make_str_cstr(empty_path));
    expect(image_is_nil(bad_load));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    bad_load = image_load(make_str_cstr(corrupt_path));
    expect(image_is_nil(bad_load));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    bad_load = image_load(make_str_cstr(dir.path));
    expect(image_is_nil(bad_load));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    expect(!image_save(&src1, make_str_cstr(bad_dir_path)));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    struct image nil = {0};
    test_stderr_clear();
    expect(!image_save(&nil, make_str_cstr(png_path)));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    char overlong[PATH_MAX] = {0};
    memset(overlong, 'a', PATH_MAX - 4);
    test_stderr_clear();
    expect(!image_save(&src1, make_str_cstr(overlong)));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    expect(!image_save_opts(&src1, str_nil(), (struct image_opts) {0}));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    expect(!image_save_opts(&src1, str_lit(""), (struct image_opts) {0}));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    // Rename failure onto an existing directory unlinks the temporary .tmp.* file.
    char target_dir[PATH_MAX] = {0};
    test_join_path(target_dir, sizeof(target_dir), dir.path, "existing_dir");
    require(dir_create(make_str_cstr(target_dir)));
    test_stderr_clear();
    expect(!image_save(&src1, make_str_cstr(target_dir)));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    utils_check_no_tmp(test_loc_here(), dir.path);
}

static void t_image_decode_errors(void)
{
    char err_buf[256] = {0};

    // Encode error paths: nil image, oversized dims, and invalid format.
    test_stderr_clear();
    struct image_buf bad_enc = image_encode(nullptr, (struct image_opts) {0});
    expect_null(bad_enc.data);
    expect_eq(bad_enc.len, 0U);
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    struct image nil_enc = {0};
    test_stderr_clear();
    bad_enc = image_encode(&nil_enc, (struct image_opts) {0});
    expect_null(bad_enc.data);
    expect_eq(bad_enc.len, 0U);
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    struct rgba dummy_px = make_rgba(1, 2, 3, 4);
    struct image over_w = { .w = image_dim_max + 1, .h = 1, .px = &dummy_px };
    test_stderr_clear();
    bad_enc = image_encode(&over_w, (struct image_opts) {0});
    expect_null(bad_enc.data);
    expect_eq(bad_enc.len, 0U);
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    struct image over_bytes = { .w = image_dim_max, .h = image_dim_max, .px = &dummy_px };
    test_stderr_clear();
    bad_enc = image_encode(&over_bytes, (struct image_opts) {0});
    expect_null(bad_enc.data);
    expect_eq(bad_enc.len, 0U);
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    locus_cleanup(image_free) struct image small_ok = image_test_make_pattern(2, 2, 0, 0, false);
    test_stderr_clear();
    bad_enc = image_encode(&small_ok, (struct image_opts) { .format = (enum image_format) 99 });
    expect_null(bad_enc.data);
    expect_eq(bad_enc.len, 0U);
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    // Empty & unrecognized buffers.
    test_stderr_clear();
    expect(image_is_nil(image_decode(nullptr, 0)));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    expect(image_is_nil(image_decode("ABCD", 4)));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    // Encode valid buffers of each format, then verify header and mid-scan truncations.
    locus_cleanup(image_free) struct image tiny = image_test_make_pattern(8, 8, 0, 0, true);
    static constexpr enum image_format fmts[] = {
        image_format_png,
        image_format_webp,
        image_format_jpeg,
    };

    for (size_t fi = 0; fi < array_len(fmts); ++fi) {
        locus_cleanup(image_buf_free) struct image_buf buf =
                image_encode(&tiny, (struct image_opts) { .format = fmts[fi] });
        require_not_null(buf.data);
        require(buf.len > 32U);

        const size_t cuts[] = { 4, 8, 12, 16, buf.len / 2, buf.len - 2 };
        for (size_t ci = 0; ci < array_len(cuts); ++ci) {
            size_t len = locus_min(cuts[ci], buf.len - 1);
            test_scope("fmt=%u trunc=%zu", fmts[fi], len) {
                test_stderr_clear();
                struct image bad = image_decode(buf.data, len);
                expect(image_is_nil(bad));
                expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
                image_free(&bad);
            }
        }
    }

    // PNG IHDR zero & oversized dimension rejections (valid chunk CRC).
    locus_cleanup(image_buf_free) struct image_buf png_ok =
            image_encode(&tiny, (struct image_opts) { .format = image_format_png });
    require_not_null(png_ok.data);
    require(png_ok.len >= 33U);

    static const struct { uint32_t w, h; } bad_png_dims[] = {
        { 0, 4 },
        { 4, 0 },
        { image_dim_max + 1, 1 },
        { 1, image_dim_max + 1 },
        { image_dim_max, image_dim_max },
    };

    for (size_t i = 0; i < array_len(bad_png_dims); ++i) {
        test_scope("png_ihdr %ux%u", bad_png_dims[i].w, bad_png_dims[i].h) {
            uint8_t *mut = mem_alloc(png_ok.len);
            if (expect_not_null(mut)) {
                memcpy(mut, png_ok.data, png_ok.len);
                image_test_write_be32(mut + 16, bad_png_dims[i].w);
                image_test_write_be32(mut + 20, bad_png_dims[i].h);
                uint32_t crc = image_test_crc32(mut + 12, 17);
                image_test_write_be32(mut + 29, crc);

                test_stderr_clear();
                struct image bad = image_decode(mut, png_ok.len);
                expect(image_is_nil(bad));
                expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
                image_free(&bad);
                mem_free(mut);
            }
        }
    }

    // Unknown ancillary chunk before IHDR violates ISO/IEC 15948 §5.6 and must
    // be rejected by both image_probe() and image_decode() (libpng otherwise
    // skips it under PNG_HANDLE_CHUNK_NEVER).
    test_scope("png_chunk_before_ihdr") {
        constexpr size_t extra = 12; // 4B len(0) + 4B "pHYr" + 4B CRC
        uint8_t *mut = mem_alloc(png_ok.len + extra);
        if (expect_not_null(mut)) {
            memcpy(mut, png_ok.data, 8);
            image_test_write_be32(mut + 8, 0);
            memcpy(mut + 12, "pHYr", 4);
            image_test_write_be32(mut + 16, image_test_crc32(mut + 12, 4));
            memcpy(mut + 8 + extra, png_ok.data + 8, png_ok.len - 8);

            struct image_info info = {0};
            expect(!image_probe(mut, png_ok.len + extra, &info));

            test_stderr_clear();
            struct image bad = image_decode(mut, png_ok.len + extra);
            expect(image_is_nil(bad));
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
            image_free(&bad);
            mem_free(mut);
        }
    }
}


// -----------------------------------------------------------------------------
// probe & downscale
// -----------------------------------------------------------------------------

static void image_check_probe_ok(
        struct test_loc loc, const void *data, size_t len,
        enum image_format exp_fmt, uint32_t exp_w, uint32_t exp_h,
        uint32_t exp_dpi_x, uint32_t exp_dpi_y)
{
    test_scope_push(loc, "fmt=%u %ux%u", exp_fmt, exp_w, exp_h);
    test_stderr_clear();
    struct image_info info = { .format = image_format_jpeg, .w = 999, .h = 888 };
    expect(image_probe(data, len, &info));
    expect_eq(info.format, exp_fmt);
    expect_eq(info.w, exp_w);
    expect_eq(info.h, exp_h);
    expect_eq(info.dpi.x, exp_dpi_x);
    expect_eq(info.dpi.y, exp_dpi_y);
    char err_buf[128] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    test_scope_pop();
}

static void image_check_probe_fail(
        struct test_loc loc, const void *data, size_t len)
{
    test_scope_push(loc, "len=%zu", len);
    test_stderr_clear();
    struct image_info info = {
        .format = image_format_png,
        .w = 123,
        .h = 456,
        .dpi.x = 300,
        .dpi.y = 300,
    };
    expect(!image_probe(data, len, &info));
    expect_eq(info.format, image_format_nil);
    expect_eq(info.w, 0U);
    expect_eq(info.h, 0U);
    expect_eq(info.dpi.x, 0U);
    expect_eq(info.dpi.y, 0U);
    char err_buf[128] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    test_scope_pop();
}

static void t_image_probe(void)
{
    locus_cleanup(image_free) struct image src =
            image_test_make_pattern(23, 17, 150, 200, true);
    locus_cleanup(image_buf_free) struct image_buf png =
            image_encode(&src, (struct image_opts) { .format = image_format_png });
    locus_cleanup(image_buf_free) struct image_buf webp_ll =
            image_encode(&src, (struct image_opts) { .format = image_format_webp, .lossless = true });
    locus_cleanup(image_buf_free) struct image_buf webp_lossy =
            image_encode(&src, (struct image_opts) { .format = image_format_webp, .quality = 90 });
    locus_cleanup(image_buf_free) struct image_buf jpg =
            image_encode(&src, (struct image_opts) { .format = image_format_jpeg, .quality = 90, .dpi = 300 });
    require_not_null(png.data);
    require_not_null(webp_ll.data);
    require_not_null(webp_lossy.data);
    require_not_null(jpg.data);

    // Valid PNG (with pHYs DPI), WebP (lossless & lossy), and JPEG (with JFIF DPI).
    image_check_probe_ok(test_loc_here(), png.data, png.len, image_format_png, 23, 17, 150, 200);
    image_check_probe_ok(test_loc_here(), png.data, 33, image_format_png, 23, 17, 0, 0);
    image_check_probe_ok(test_loc_here(), webp_ll.data, webp_ll.len, image_format_webp, 23, 17, 0, 0);
    image_check_probe_ok(test_loc_here(), webp_lossy.data, webp_lossy.len, image_format_webp, 23, 17, 0, 0);
    image_check_probe_ok(test_loc_here(), jpg.data, jpg.len, image_format_jpeg, 23, 17, 300, 300);

    // Null, empty, and random garbage inputs.
    expect(!image_probe(png.data, png.len, nullptr));
    image_check_probe_fail(test_loc_here(), nullptr, 0);
    image_check_probe_fail(test_loc_here(), png.data, 0);
    static constexpr uint8_t junk[] = { 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0 };
    image_check_probe_fail(test_loc_here(), junk, sizeof(junk));

    // Truncated headers across formats.
    static constexpr size_t png_cuts[] = { 4, 8, 12, 16, 24, 32 };
    for (size_t i = 0; i < array_len(png_cuts); ++i)
        image_check_probe_fail(test_loc_here(), png.data, png_cuts[i]);

    static constexpr size_t other_cuts[] = { 4, 8, 12, 16 };
    for (size_t i = 0; i < array_len(other_cuts); ++i) {
        image_check_probe_fail(test_loc_here(), webp_ll.data, other_cuts[i]);
        image_check_probe_fail(test_loc_here(), webp_lossy.data, other_cuts[i]);
        image_check_probe_fail(test_loc_here(), jpg.data, other_cuts[i]);
    }

    // Corrupt JPEG header after magic bytes.
    static constexpr uint8_t bad_jpg[] = { 0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 0x00 };
    image_check_probe_fail(test_loc_here(), bad_jpg, sizeof(bad_jpg));

    // Forged oversized/zero PNG IHDR dimensions & bad IHDR chunk tag.
    static const struct { uint32_t w, h; } bad_dims[] = {
        { 0, 4 },
        { 4, 0 },
        { image_dim_max + 1, 1 },
        { 1, image_dim_max + 1 },
        { image_dim_max, image_dim_max },
        { 16385, 16385 }, // Exceeds 1 GiB image_bytes_max
    };
    uint8_t mut[64] = {0};
    size_t mut_len = locus_min(png.len, sizeof(mut));
    for (size_t i = 0; i < array_len(bad_dims); ++i) {
        memcpy(mut, png.data, mut_len);
        image_test_write_be32(mut + 16, bad_dims[i].w);
        image_test_write_be32(mut + 20, bad_dims[i].h);
        image_check_probe_fail(test_loc_here(), mut, mut_len);
    }

    memcpy(mut, png.data, mut_len);
    memcpy(mut + 12, "XXXX", 4);
    image_check_probe_fail(test_loc_here(), mut, mut_len);
}

static void image_check_fit_case(
        struct test_loc loc,
        uint32_t src_w, uint32_t src_h,
        uint32_t max_w, uint32_t max_h,
        uint32_t exp_w, uint32_t exp_h)
{
    test_scope_push(loc, "%ux%u -> max %ux%u", src_w, src_h, max_w, max_h);
    uint32_t out_w = 9999, out_h = 9999;
    image_fit_size(src_w, src_h, max_w, max_h, &out_w, &out_h);
    expect_eq(out_w, exp_w);
    expect_eq(out_h, exp_h);
    test_scope_pop();
}

static void t_image_fit_size(void)
{
    image_check_fit_case(test_loc_here(), 256, 128, 128, 128, 128, 64);
    image_check_fit_case(test_loc_here(), 128, 256, 128, 128, 64, 128);
    image_check_fit_case(test_loc_here(), 200, 100, 50, 100, 50, 25);
    image_check_fit_case(test_loc_here(), 100, 200, 100, 50, 25, 50);
    image_check_fit_case(test_loc_here(), 1000, 4, 128, 128, 128, 1);
    image_check_fit_case(test_loc_here(), 4, 1000, 128, 128, 1, 128);
    image_check_fit_case(test_loc_here(), 10000, 4, 128, 128, 128, 1);
    image_check_fit_case(test_loc_here(), 32, 24, 128, 128, 32, 24);
    image_check_fit_case(test_loc_here(), 128, 128, 128, 128, 128, 128);
    image_check_fit_case(test_loc_here(), 0, 10, 128, 128, 0, 0);
    image_check_fit_case(test_loc_here(), 10, 0, 128, 128, 0, 0);
    image_check_fit_case(test_loc_here(), 10, 10, 0, 128, 0, 0);
    image_check_fit_case(test_loc_here(), 10, 10, 128, 0, 0, 0);
    image_fit_size(256, 128, 128, 128, nullptr, nullptr);
}

static void t_image_downscale(void)
{
    // 1. Alpha halo check: opaque white + transparent black -> white RGB, ~128 alpha.
    locus_cleanup(image_free) struct image halo_src = image_new(4, 4);
    require(!image_is_nil(halo_src));
    for (uint32_t y = 0; y < 4; ++y) {
        for (uint32_t x = 0; x < 4; ++x) {
            *image_at(&halo_src, x, y) = ((x + y) & 1)
                ? make_rgba(255, 255, 255, 255)
                : make_rgba(0, 0, 0, 0);
        }
    }
    locus_cleanup(image_free) struct image halo_dst = image_downscale_exact(&halo_src, 2, 2);
    require(!image_is_nil(halo_dst));
    for (uint32_t y = 0; y < 2; ++y) {
        for (uint32_t x = 0; x < 2; ++x) {
            struct rgba px = *image_at(&halo_dst, x, y);
            expect_ge(px.r, 254U);
            expect_ge(px.g, 254U);
            expect_ge(px.b, 254U);
            expect_ge(px.a, 127U);
            expect_le(px.a, 129U);
        }
    }

    // 1b. Transparent colored pixels (alpha=0) must not bleed color into opaque neighbors.
    locus_cleanup(image_free) struct image bleed_src = image_new(2, 2);
    require(!image_is_nil(bleed_src));
    *image_at(&bleed_src, 0, 0) = make_rgba(255, 0, 0, 255);
    *image_at(&bleed_src, 1, 0) = make_rgba(0, 255, 0, 0);
    *image_at(&bleed_src, 0, 1) = make_rgba(0, 255, 0, 0);
    *image_at(&bleed_src, 1, 1) = make_rgba(255, 0, 0, 255);
    locus_cleanup(image_free) struct image bleed_dst = image_downscale_exact(&bleed_src, 1, 1);
    require(!image_is_nil(bleed_dst));
    utils_check_rgba_eq(test_loc_here(), *image_at(&bleed_dst, 0, 0), make_rgba(255, 0, 0, 128));

    // 2. Linear gamma check: opaque black + opaque white -> ~188 sRGB, not 128.
    locus_cleanup(image_free) struct image gamma_src = image_new(4, 4);
    require(!image_is_nil(gamma_src));
    for (uint32_t y = 0; y < 4; ++y) {
        for (uint32_t x = 0; x < 4; ++x) {
            *image_at(&gamma_src, x, y) = ((x + y) & 1)
                ? make_rgba(255, 255, 255, 255)
                : make_rgba(0, 0, 0, 255);
        }
    }
    locus_cleanup(image_free) struct image gamma_dst = image_downscale_exact(&gamma_src, 2, 2);
    require(!image_is_nil(gamma_dst));
    for (uint32_t y = 0; y < 2; ++y) {
        for (uint32_t x = 0; x < 2; ++x) {
            struct rgba px = *image_at(&gamma_dst, x, y);
            expect_ge(px.r, 186U);
            expect_le(px.r, 190U);
            expect_ge(px.g, 186U);
            expect_le(px.g, 190U);
            expect_ge(px.b, 186U);
            expect_le(px.b, 190U);
            expect_eq(px.a, 255U);
        }
    }

    // 3. Non-integer scale ratios preserve solid colors & DPI cleanly.
    locus_cleanup(image_free) struct image solid_15x9 = image_new(15, 9);
    require(!image_is_nil(solid_15x9));
    solid_15x9.dpi.x = 144;
    solid_15x9.dpi.y = 288;
    struct rgba tint = make_rgba(120, 180, 75, 200);
    for (size_t i = 0; i < (size_t) solid_15x9.w * solid_15x9.h; ++i)
        solid_15x9.px[i] = tint;

    locus_cleanup(image_free) struct image dst_4x3 = image_downscale_exact(&solid_15x9, 4, 3);
    require(!image_is_nil(dst_4x3));
    expect_eq(dst_4x3.w, 4U);
    expect_eq(dst_4x3.h, 3U);
    expect_eq(dst_4x3.dpi.x, 144U);
    expect_eq(dst_4x3.dpi.y, 288U);
    for (size_t i = 0; i < (size_t) dst_4x3.w * dst_4x3.h; ++i)
        utils_check_rgba_eq(test_loc_here(), dst_4x3.px[i], tint);

    locus_cleanup(image_free) struct image pat_100x50 =
            image_test_make_pattern(100, 50, 300, 300, true);
    locus_cleanup(image_free) struct image dst_33x17 = image_downscale(&pat_100x50, 33, 33);
    require(!image_is_nil(dst_33x17));
    expect_eq(dst_33x17.w, 33U);
    expect_eq(dst_33x17.h, 17U);
    expect_eq(dst_33x17.dpi.x, 300U);
    expect_eq(dst_33x17.dpi.y, 300U);

    // 4. All-transparent pixels with non-zero RGB normalize to rgba_nil().
    locus_cleanup(image_free) struct image trans_src = image_new(4, 4);
    require(!image_is_nil(trans_src));
    for (size_t i = 0; i < 16; ++i)
        trans_src.px[i] = make_rgba(200, 100, 50, 0);
    locus_cleanup(image_free) struct image trans_dst = image_downscale_exact(&trans_src, 2, 2);
    require(!image_is_nil(trans_dst));
    for (size_t i = 0; i < 4; ++i)
        utils_check_rgba_eq(test_loc_here(), trans_dst.px[i], rgba_nil());

    // 5. Non-upscale clone preserves exact pixels and DPI, and upscale requests fail.
    locus_cleanup(image_free) struct image small =
            image_test_make_pattern(32, 24, 300, 150, true);
    locus_cleanup(image_free) struct image cloned = image_downscale(&small, 128, 128);
    image_check_exact(test_loc_here(), &cloned, &small, 300, 150);

    locus_cleanup(image_free) struct image same =
            image_downscale_exact(&small, small.w, small.h);
    image_check_exact(test_loc_here(), &same, &small, 300, 150);

    expect(image_is_nil(image_downscale_exact(&small, small.w + 1, small.h)));
    expect(image_is_nil(image_downscale_exact(&small, small.w, small.h + 1)));
    expect(image_is_nil(image_downscale_exact(&small, 64, 64)));
    expect(image_is_nil(image_downscale_exact(&small, 0, 10)));
    expect(image_is_nil(image_downscale_exact(&small, 10, 0)));
    expect(image_is_nil(image_downscale_exact(nullptr, 4, 4)));
    expect(image_is_nil(image_downscale(&small, 0, 128)));
    expect(image_is_nil(image_downscale(&small, 128, 0)));
    expect(image_is_nil(image_downscale(nullptr, 128, 128)));
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void image_fuzz_scan_pixels(const struct image *img, uint32_t *acc)
{
    size_t count = (size_t) img->w * (size_t) img->h;
    if (count <= 4096) {
        for (size_t i = 0; i < count; ++i)
            *acc ^= rgba_pack(img->px[i]);
        return;
    }

    uint32_t step = locus_max(img->h / 16U, 1U);
    for (uint32_t y = 0; y < img->h; y += step) {
        *acc ^= rgba_pack(img->px[(size_t) y * img->w]);
        *acc ^= rgba_pack(img->px[(size_t) y * img->w + (img->w - 1)]);
    }
    uint32_t last = img->h - 1;
    *acc ^= rgba_pack(img->px[(size_t) last * img->w]);
    *acc ^= rgba_pack(img->px[(size_t) last * img->w + (img->w - 1)]);
}

static void image_fuzz_check_clone_and_flip(struct image *img)
{
    size_t count = (size_t) img->w * (size_t) img->h;
    if (count > 1048576) {
        image_flip_y(img);
        image_flip_y(img);
        return;
    }

    locus_cleanup(image_free) struct image copy = image_clone(img);
    require(!image_is_nil(copy));
    expect_eq(copy.w, img->w);
    expect_eq(copy.h, img->h);
    expect_eq(copy.dpi.x, img->dpi.x);
    expect_eq(copy.dpi.y, img->dpi.y);
    expect_mem_eq(copy.px, img->px, count * sizeof(struct rgba));

    image_flip_y(&copy);
    if (count <= 4096) {
        for (uint32_t y = 0; y < img->h; ++y) {
            for (uint32_t x = 0; x < img->w; ++x) {
                expect(rgba_eq(*image_at(&copy, x, y),
                               *image_at(img, x, img->h - 1 - y)));
            }
        }
    }
    else {
        uint32_t step = locus_max(img->h / 16U, 1U);
        for (uint32_t y = 0; y < img->h; y += step) {
            expect(rgba_eq(*image_at(&copy, 0, y),
                           *image_at(img, 0, img->h - 1 - y)));
            expect(rgba_eq(*image_at(&copy, img->w - 1, y),
                           *image_at(img, img->w - 1, img->h - 1 - y)));
        }
    }

    image_flip_y(&copy);
    expect_mem_eq(copy.px, img->px, count * sizeof(struct rgba));

    image_free(&copy);
    expect_eq(copy.w, 0U);
    expect_eq(copy.h, 0U);
    expect_eq(copy.dpi.x, 0U);
    expect_eq(copy.dpi.y, 0U);
    expect_null(copy.px);
}

static void image_fuzz_one(const uint8_t *data, size_t len)
{
    test_stderr_clear();
    enum image_format detected = image_detect_mem(data, len);
    struct image_info info = {0};
    bool probed = image_probe(data, len, &info);
    if (!probed) {
        expect_eq(info.format, image_format_nil);
        expect_eq(info.w, 0U);
        expect_eq(info.h, 0U);
        expect_eq(info.dpi.x, 0U);
        expect_eq(info.dpi.y, 0U);
    }

    locus_cleanup(image_free) struct image img = image_decode(data, len);
    char err_buf[256] = {0};
    size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));

    if (detected == image_format_nil)
        expect(image_is_nil(img));

    if (!image_is_nil(img)) {
        expect(probed);
        expect_eq(info.format, detected);
        expect_eq(info.w, img.w);
        expect_eq(info.h, img.h);
        expect_eq(err_len, 0U);
        expect_gt(img.w, 0U);
        expect_le(img.w, image_dim_max);
        expect_gt(img.h, 0U);
        expect_le(img.h, image_dim_max);
        size_t bytes = 0;
        expect(!ckd_mul(&bytes, (size_t) img.w, (size_t) img.h) &&
               !ckd_mul(&bytes, bytes, sizeof(struct rgba)));
        expect_le(bytes, image_bytes_max);

        volatile uint32_t acc = 0;
        uint32_t tmp = 0;
        image_fuzz_scan_pixels(&img, &tmp);
        acc = tmp;
        (void) acc;

        image_fuzz_check_clone_and_flip(&img);

        image_free(&img);
        expect_eq(img.w, 0U);
        expect_eq(img.h, 0U);
        expect_eq(img.dpi.x, 0U);
        expect_eq(img.dpi.y, 0U);
        expect_null(img.px);
    }
    else {
        expect_eq(img.w, 0U);
        expect_eq(img.h, 0U);
        expect_eq(img.dpi.x, 0U);
        expect_eq(img.dpi.y, 0U);
        expect_null(img.px);
        expect_gt(err_len, 0U);
    }
}

static void image_fuzz_check_ext(struct test_fuzz *fz)
{
    static const struct { const char *ext; enum image_format fmt; } exts[] = {
        { ".png",  image_format_png },
        { ".PNG",  image_format_png },
        { ".webp", image_format_webp },
        { ".WebP", image_format_webp },
        { ".jpg",  image_format_jpeg },
        { ".JPEG", image_format_jpeg },
        { ".bmp",  image_format_nil },
        { "",      image_format_nil },
    };

    size_t idx = test_fuzz_index(fz, array_len(exts));
    char stem[24] = {0};
    (void) test_fuzz_cstr(fz, stem, sizeof(stem), "abcdefghijklmnopqrstuvwxyz0123456789_-");

    char path[64] = {0};
    snprintf(path, sizeof(path), "/tmp/dir.png/%s%s",
             stem[0] ? stem : "img", exts[idx].ext);
    expect_eq(image_detect_ext(make_str_cstr(path)), exts[idx].fmt);
}

static void image_fuzz_check_roundtrip(struct test_fuzz *fz)
{
    uint32_t w = (uint32_t) test_fuzz_range(fz, 1, 32);
    uint32_t h = (uint32_t) test_fuzz_range(fz, 1, 32);
    locus_cleanup(image_free) struct image src = image_new(w, h);
    require(!image_is_nil(src));

    static constexpr uint32_t dpis[] = { 0, 72, 150, 300 };
    src.dpi.x = dpis[test_fuzz_index(fz, array_len(dpis))];
    src.dpi.y = dpis[test_fuzz_index(fz, array_len(dpis))];

    for (size_t i = 0; i < (size_t) w * h; ++i) {
        uint8_t r = (uint8_t) test_fuzz_range(fz, 0, 255);
        uint8_t g = (uint8_t) test_fuzz_range(fz, 0, 255);
        uint8_t b = (uint8_t) test_fuzz_range(fz, 0, 255);
        uint8_t a = test_fuzz_chance(fz, 1, 8) ? 0 : (uint8_t) test_fuzz_range(fz, 1, 255);
        src.px[i] = make_rgba(r, g, b, a);
    }

    uint64_t mode = test_fuzz_range(fz, 0, 3);
    struct image_opts opts = {0};
    if (mode == 0) {
        opts.format = image_format_png;
    }
    else if (mode == 1) {
        opts.format = image_format_webp;
        opts.lossless = true;
    }
    else if (mode == 2) {
        opts.format = image_format_webp;
        opts.quality = (uint8_t) test_fuzz_range(fz, 0, 100);
    }
    else {
        opts.format = image_format_jpeg;
        opts.quality = (uint8_t) test_fuzz_range(fz, 0, 100);
    }
    opts.dpi = dpis[test_fuzz_index(fz, array_len(dpis))];

    test_stderr_clear();
    locus_cleanup(image_buf_free) struct image_buf buf = image_encode(&src, opts);
    char err_buf[256] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    require_not_null(buf.data);
    expect_gt(buf.len, 0U);
    expect_eq(image_detect_mem(buf.data, buf.len), opts.format);

    locus_cleanup(image_free) struct image dec = image_decode(buf.data, buf.len);
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    require(!image_is_nil(dec));
    expect_eq(dec.w, src.w);
    expect_eq(dec.h, src.h);

    if (opts.format == image_format_png) {
        expect_mem_eq(dec.px, src.px, (size_t) w * h * sizeof(struct rgba));
    }
    else if (opts.format == image_format_webp && opts.lossless) {
        for (size_t i = 0; i < (size_t) w * h; ++i) {
            expect_eq(dec.px[i].a, src.px[i].a);
            if (src.px[i].a) expect(rgba_eq(dec.px[i], src.px[i]));
        }
    }

    image_buf_free(&buf);
    expect_null(buf.data);
    expect_eq(buf.len, 0U);
}

struct image_seed_span
{
    const uint8_t *data;
    size_t len;
};

static void t_image_fuzz(void)
{
    locus_cleanup(image_free) struct image seed_img =
            image_test_make_pattern(8, 8, 72, 72, true);
    locus_cleanup(image_free) struct image seed_rect =
            image_test_make_pattern(13, 5, 300, 300, true);
    locus_cleanup(image_buf_free) struct image_buf seed_png =
            image_encode(&seed_img, (struct image_opts) { .format = image_format_png });
    locus_cleanup(image_buf_free) struct image_buf seed_webp =
            image_encode(&seed_img, (struct image_opts) { .format = image_format_webp, .lossless = true });
    locus_cleanup(image_buf_free) struct image_buf seed_jpeg =
            image_encode(&seed_img, (struct image_opts) { .format = image_format_jpeg, .quality = 90 });
    locus_cleanup(image_buf_free) struct image_buf seed_rect_png =
            image_encode(&seed_rect, (struct image_opts) { .format = image_format_png });

    const struct image_seed_span seeds[] = {
        { seed_png.data, seed_png.len },
        { seed_webp.data, seed_webp.len },
        { seed_jpeg.data, seed_jpeg.len },
        { seed_rect_png.data, seed_rect_png.len },
        { image_seed_png_rgb, sizeof(image_seed_png_rgb) },
        { image_seed_png_gray, sizeof(image_seed_png_gray) },
        { image_seed_png_pal, sizeof(image_seed_png_pal) },
        { image_seed_png_u16, sizeof(image_seed_png_u16) },
        { image_seed_png_ga, sizeof(image_seed_png_ga) },
        { image_seed_png_gray2_trns, sizeof(image_seed_png_gray2_trns) },
        { image_seed_png_adam7, sizeof(image_seed_png_adam7) },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            image_fuzz_one(in, len);
            continue;
        }

        image_fuzz_check_ext(&fz);
        if (test_fuzz_chance(&fz, 1, 2))
            image_fuzz_check_roundtrip(&fz);

        uint8_t buf[512] = {0};
        if (test_fuzz_chance(&fz, 2, 3)) {
            size_t idx = test_fuzz_index(&fz, array_len(seeds));
            size_t copy_len = locus_min(seeds[idx].len, sizeof(buf));
            memcpy(buf, seeds[idx].data, copy_len);
            len = test_fuzz_mutate(&fz, buf, copy_len, sizeof(buf));
        }
        else {
            len = test_fuzz_len(&fz, 0, sizeof(buf));
            test_fuzz_bytes(&fz, buf, len);
        }

        image_fuzz_one(buf, len);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case image_tests[] = {
    test_case(image_lifecycle),
    test_case(image_flip_y),
    test_case(image_detect),
    test_case(image_png_roundtrip),
    test_case(image_webp_roundtrip),
    test_case(image_jpeg_roundtrip),
    test_case(image_file_io),
    test_case(image_decode_errors),
    test_case(image_probe),
    test_case(image_fit_size),
    test_case(image_downscale),
    test_fuzz_case(image_fuzz),
};
