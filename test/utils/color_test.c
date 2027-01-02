/* color_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void color_check_hsv_from_rgb_case(
        struct test_loc loc,
        struct rgba rgb,
        float exp_h,
        float exp_s,
        float exp_v)
{
    test_scope_push(loc, "rgb=(%u,%u,%u,%u)", rgb.r, rgb.g, rgb.b, rgb.a);
    struct hsv hsv = hsv_from_rgb(rgb);
    expect_ge(hsv.h, 0.0f);
    expect_lt(hsv.h, 1.0f);
    expect_near(hsv.h, exp_h, 1e-5);
    expect_near(hsv.s, exp_s, 1e-5);
    expect_near(hsv.v, exp_v, 1e-5);
    test_scope_pop();
}

static void color_check_hsv_to_rgb_case(
        struct test_loc loc,
        float h,
        float s,
        float v,
        struct rgba exp)
{
    test_scope_push(loc, "hsv=(%.6f,%.6f,%.6f)", h, s, v);
    struct rgba got = hsv_to_rgb((struct hsv) { .h = h, .s = s, .v = v });
    utils_check_rgba_eq(loc, got, exp);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// rgba
// -----------------------------------------------------------------------------

static void t_color_rgba(void)
{
    struct rgba nil = rgba_nil();
    expect(rgba_is_nil(nil));
    utils_check_rgba_eq(test_loc_here(), nil, make_rgba(0, 0, 0, 0));

    expect(!rgba_is_nil(make_rgba(1, 0, 0, 0)));
    expect(!rgba_is_nil(make_rgba(0, 1, 0, 0)));
    expect(!rgba_is_nil(make_rgba(0, 0, 1, 0)));
    expect(!rgba_is_nil(make_rgba(0, 0, 0, 1)));
    expect(!rgba_is_nil(rgba_black()));

    utils_check_rgba_eq(test_loc_here(), rgba_gray_a(0x42, 0x80), make_rgba(0x42, 0x42, 0x42, 0x80));
    utils_check_rgba_eq(test_loc_here(), rgba_gray(0x77), make_rgba(0x77, 0x77, 0x77, 0xFF));
    utils_check_rgba_eq(test_loc_here(), rgba_white(), make_rgba(0xFF, 0xFF, 0xFF, 0xFF));
    utils_check_rgba_eq(test_loc_here(), rgba_black(), make_rgba(0x00, 0x00, 0x00, 0xFF));
    utils_check_rgba_eq(test_loc_here(), rgba_red(), make_rgba(0xCC, 0x00, 0x00, 0xFF));
    utils_check_rgba_eq(test_loc_here(), rgba_green(), make_rgba(0x00, 0xCC, 0x00, 0xFF));
    utils_check_rgba_eq(test_loc_here(), rgba_blue(), make_rgba(0x00, 0x00, 0xCC, 0xFF));
    utils_check_rgba_eq(test_loc_here(), rgba_yellow(), make_rgba(0xCC, 0xCC, 0x00, 0xFF));
}

static void t_color_pack(void)
{
    expect_eq(rgba_pack(rgba_nil()), 0U);
    expect_eq(rgba_pack(make_rgba(0x01, 0x00, 0x00, 0x00)), 0x00000001U);
    expect_eq(rgba_pack(make_rgba(0x00, 0x01, 0x00, 0x00)), 0x00000100U);
    expect_eq(rgba_pack(make_rgba(0x00, 0x00, 0x01, 0x00)), 0x00010000U);
    expect_eq(rgba_pack(make_rgba(0x00, 0x00, 0x00, 0x01)), 0x01000000U);
    expect_eq(rgba_pack(make_rgba(0x12, 0x34, 0x56, 0x78)), 0x78563412U);
    expect_eq(rgba_pack(rgba_white()), 0xFFFFFFFFU);
    expect_eq(rgba_pack(rgba_red()), 0xFF0000CCU);
}

static void t_color_mul(void)
{
    struct rgba a = make_rgba(0x80, 0xCC, 0x33, 0x40);
    utils_check_rgba_eq(test_loc_here(), rgba_mul(a, rgba_white()), a);
    utils_check_rgba_eq(test_loc_here(), rgba_mul(rgba_white(), a), a);
    utils_check_rgba_eq(test_loc_here(), rgba_mul(a, rgba_nil()), rgba_nil());
    utils_check_rgba_eq(test_loc_here(), rgba_mul(rgba_nil(), a), rgba_nil());

    // Rounding: (128 * 128 + 127) / 255 = 16511 / 255 = 64
    // (200 * 100 + 127) / 255 = 20127 / 255 = 78
    // (255 * 1 + 127) / 255 = 382 / 255 = 1
    // (127 * 255 + 127) / 255 = 127
    utils_check_rgba_eq(
            test_loc_here(),
            rgba_mul(make_rgba(128, 200, 255, 127), make_rgba(128, 100, 1, 255)),
            make_rgba(64, 78, 1, 127));
}

static void t_color_hex(void)
{
    locus_cleanup(strbuf_free) struct strbuf sb = strbuf_from(str_lit("stale"));
    rgba_fmt_hex(make_rgba(0x38, 0xbd, 0xf8, 0x73), &sb);
    expect_str_eq(strbuf_cstr(&sb), "#38BDF873");

    rgba_fmt_hex(rgba_nil(), &sb);
    expect_str_eq(strbuf_cstr(&sb), "#00000000");

    rgba_fmt_hex(rgba_white(), &sb);
    expect_str_eq(strbuf_cstr(&sb), "#FFFFFFFF");

    struct rgba c = {0};
    expect(rgba_parse_hex(str_lit("#38BDF8"), &c));
    utils_check_rgba_eq(test_loc_here(), c, make_rgba(0x38, 0xBD, 0xF8, 0xFF));

    expect(rgba_parse_hex(str_lit("1a2b3c"), &c));
    utils_check_rgba_eq(test_loc_here(), c, make_rgba(0x1A, 0x2B, 0x3C, 0xFF));

    expect(rgba_parse_hex(str_lit("#aB12cD34"), &c));
    utils_check_rgba_eq(test_loc_here(), c, make_rgba(0xAB, 0x12, 0xCD, 0x34));

    expect(rgba_parse_hex(str_lit("00ff807f"), &c));
    utils_check_rgba_eq(test_loc_here(), c, make_rgba(0x00, 0xFF, 0x80, 0x7F));

    // Roundtrip via rgba_fmt_hex
    struct rgba orig = make_rgba(0x09, 0xAF, 0x5C, 0x01);
    rgba_fmt_hex(orig, &sb);
    expect(rgba_parse_hex(strbuf_str(&sb), &c));
    utils_check_rgba_eq(test_loc_here(), c, orig);

    // Invalid inputs leave `out` untouched and return false
    struct rgba sentinel = make_rgba(0x11, 0x22, 0x33, 0x44);
    c = sentinel;
    expect(!rgba_parse_hex(str_lit("#38BDF8"), nullptr));
    expect(!rgba_parse_hex(str_nil(), &c));
    expect(!rgba_parse_hex(str_lit(""), &c));
    expect(!rgba_parse_hex(str_lit("#"), &c));
    expect(!rgba_parse_hex(str_lit("#12345"), &c));
    expect(!rgba_parse_hex(str_lit("#1234567"), &c));
    expect(!rgba_parse_hex(str_lit("#123456789"), &c));
    expect(!rgba_parse_hex(str_lit("12345"), &c));
    expect(!rgba_parse_hex(str_lit("1234567"), &c));
    expect(!rgba_parse_hex(str_lit("123456789"), &c));
    expect(!rgba_parse_hex(str_lit("##112233"), &c));
    expect(!rgba_parse_hex(str_lit("#11223G"), &c));
    expect(!rgba_parse_hex(str_lit("#112233 0"), &c));
    expect(!rgba_parse_hex(str_lit(" #112233"), &c));
    expect(!rgba_parse_hex(str_lit("#112233 "), &c));
    utils_check_rgba_eq(test_loc_here(), c, sentinel);
}


// -----------------------------------------------------------------------------
// srgb
// -----------------------------------------------------------------------------

static void t_color_srgb_lut_and_roundtrip(void)
{
    expect_eq(srgb_u8_to_linear(0), 0.0f);
    expect_eq(srgb_u8_to_linear(255), 1.0f);

    float prev = -1.0f;
    for (uint32_t i = 0; i <= 255; ++i) {
        uint8_t u = (uint8_t) i;
        float lin = srgb_u8_to_linear(u);

        double x = (double) i / 255.0;
        float exp = (float) (x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4));

        expect_eq_f(lin, exp, "i=%u", i);
        expect_gt_f(lin, prev, "i=%u", i);
        expect_eq_f(linear_to_srgb_u8(lin), u, "i=%u", i);
        prev = lin;
    }

    // Piecewise transfer boundaries and midpoint
    expect_eq(linear_to_srgb_u8(0.0f), 0U);
    expect_eq(linear_to_srgb_u8(0.0031308f), 10U);
    expect_eq(linear_to_srgb_u8(0.0031309f), 10U);
    expect_eq(linear_to_srgb_u8(0.5f), 188U);
    expect_eq(linear_to_srgb_u8(1.0f), 255U);

    // Clamping: negative, NaN, and >= 1.0 / +inf
    expect_eq(linear_to_srgb_u8(-0.0f), 0U);
    expect_eq(linear_to_srgb_u8(-0.25f), 0U);
    expect_eq(linear_to_srgb_u8(-INFINITY), 0U);
    expect_eq(linear_to_srgb_u8(NAN), 0U);
    expect_eq(linear_to_srgb_u8(-NAN), 0U);
    expect_eq(linear_to_srgb_u8(1.0001f), 255U);
    expect_eq(linear_to_srgb_u8(4.5f), 255U);
    expect_eq(linear_to_srgb_u8(INFINITY), 255U);
}

static void t_color_linear_premul(void)
{
    float out[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    rgba_to_linear_premul(make_rgba(255, 128, 64, 0), out);
    expect_eq(out[0], 0.0f);
    expect_eq(out[1], 0.0f);
    expect_eq(out[2], 0.0f);
    expect_eq(out[3], 0.0f);

    rgba_to_linear_premul(make_rgba(0, 128, 255, 255), out);
    expect_eq(out[0], 0.0f);
    expect_eq(out[1], srgb_u8_to_linear(128));
    expect_eq(out[2], 1.0f);
    expect_eq(out[3], 1.0f);

    float a128 = 128.0f / 255.0f;
    rgba_to_linear_premul(make_rgba(100, 188, 255, 128), out);
    expect_near(out[0], srgb_u8_to_linear(100) * a128, 1e-6);
    expect_near(out[1], srgb_u8_to_linear(188) * a128, 1e-6);
    expect_near(out[2], a128, 1e-6);
    expect_eq(out[3], a128);

    // Round-trip via rgba_unpremul_srgb across alphas
    static constexpr uint8_t alphas[] = { 1, 17, 64, 128, 192, 254, 255 };
    static constexpr uint8_t chans[] = { 0, 1, 10, 64, 128, 188, 254, 255 };
    for (size_t ai = 0; ai < array_len(alphas); ++ai) {
        for (size_t ri = 0; ri < array_len(chans); ++ri) {
            struct rgba in = make_rgba(chans[ri], chans[(ri + 3) % array_len(chans)], 255 - chans[ri], alphas[ai]);
            float premul[4] = {0};
            rgba_to_linear_premul(in, premul);
            struct rgba back = rgba_unpremul_srgb(premul);
            utils_check_rgba_eq(test_loc_here(), back, in);
        }
    }
}

static void t_color_unpremul_srgb_cases(void)
{
    // Non-positive or NaN alpha yields rgba_nil()
    utils_check_rgba_eq(test_loc_here(), rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, 0.0f }), rgba_nil());
    utils_check_rgba_eq(test_loc_here(), rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, -0.25f }), rgba_nil());
    utils_check_rgba_eq(test_loc_here(), rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, -INFINITY }), rgba_nil());
    utils_check_rgba_eq(test_loc_here(), rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, NAN }), rgba_nil());

    // HDR / out-of-range / NaN channels with mid-alpha
    utils_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb((const float[4]) { 1.0f, 0.25f, -0.5f, 0.5f }),
            make_rgba(255, 188, 0, 128));
    utils_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb((const float[4]) { NAN, 0.5f, 0.0f, 0.5f }),
            make_rgba(0, 255, 0, 128));

    // Alpha >= 1.0 clamps output alpha to 255 while un-premultiplying by actual alpha
    utils_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb((const float[4]) { 0.5f, 0.0f, 1.5f, 1.5f }),
            make_rgba(156, 0, 255, 255));
    utils_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, INFINITY }),
            make_rgba(0, 0, 0, 255));
}

static void t_color_unpremul_srgb_u8_cases(void)
{
    // Alpha 0 -> rgba_nil()
    utils_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb_u8(make_rgba(200, 100, 50, 0)),
            rgba_nil());

    // Alpha 255 -> exact identity fast path
    utils_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb_u8(make_rgba(1, 127, 254, 255)),
            make_rgba(1, 127, 254, 255));

    // Mid-alpha un-premultiply in linear space (188 -> lin 0.503 -> /0.502 -> 255;
    // 138 -> lin 0.254 -> /0.502 -> 189; 128 -> lin 0.216 -> /0.502 -> 175)
    utils_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb_u8(make_rgba(188, 128, 138, 128)),
            make_rgba(255, 175, 189, 128));

    // Premultiplied RGB exceeding alpha clamps to 255
    utils_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb_u8(make_rgba(255, 188, 0, 128)),
            make_rgba(255, 255, 0, 128));
}


// -----------------------------------------------------------------------------
// hsv
// -----------------------------------------------------------------------------

static void t_color_hsv_from_rgb(void)
{
    color_check_hsv_from_rgb_case(test_loc_here(), rgba_black(), 0.0f, 0.0f, 0.0f);
    color_check_hsv_from_rgb_case(test_loc_here(), rgba_white(), 0.0f, 0.0f, 1.0f);
    color_check_hsv_from_rgb_case(test_loc_here(), rgba_gray(128), 0.0f, 0.0f, 128.0f / 255.0f);

    // All 6 hue sectors
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(255, 0, 0, 255), 0.0f / 6.0f, 1.0f, 1.0f);
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(255, 255, 0, 255), 1.0f / 6.0f, 1.0f, 1.0f);
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(0, 255, 0, 255), 2.0f / 6.0f, 1.0f, 1.0f);
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(0, 255, 255, 255), 3.0f / 6.0f, 1.0f, 1.0f);
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(0, 0, 255, 255), 4.0f / 6.0f, 1.0f, 1.0f);
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(255, 0, 255, 255), 5.0f / 6.0f, 1.0f, 1.0f);

    // Specifically v == r && g < b (negative raw hue before normalization)
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(255, 0, 128, 255), 329.88235f / 360.0f, 1.0f, 1.0f);
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(200, 50, 150, 255), 320.0f / 360.0f, 0.75f, 200.0f / 255.0f);

    // Mid-sector green and blue dominant cases
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(100, 200, 50, 255), 100.0f / 360.0f, 0.75f, 200.0f / 255.0f);
    color_check_hsv_from_rgb_case(test_loc_here(), make_rgba(50, 150, 200, 255), 200.0f / 360.0f, 0.75f, 200.0f / 255.0f);
}

static void t_color_hsv_to_rgb(void)
{
    // Grayscale & black
    color_check_hsv_to_rgb_case(test_loc_here(), 0.0f, 0.0f, 0.0f, make_rgba(0, 0, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.5f, 0.0f, 0.0f, make_rgba(0, 0, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.3f, 0.0f, 1.0f, make_rgba(255, 255, 255, 255));

    // All 6 sectors + mid-sector points
    color_check_hsv_to_rgb_case(test_loc_here(), 0.0f / 6.0f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.125f, 1.0f, 1.0f, make_rgba(255, 191, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 1.0f / 6.0f, 1.0f, 1.0f, make_rgba(255, 255, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.25f, 1.0f, 1.0f, make_rgba(128, 255, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 2.0f / 6.0f, 1.0f, 1.0f, make_rgba(0, 255, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.375f, 1.0f, 1.0f, make_rgba(0, 255, 64, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 3.0f / 6.0f, 1.0f, 1.0f, make_rgba(0, 255, 255, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.625f, 1.0f, 1.0f, make_rgba(0, 64, 255, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 4.0f / 6.0f, 1.0f, 1.0f, make_rgba(0, 0, 255, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.75f, 1.0f, 1.0f, make_rgba(128, 0, 255, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 5.0f / 6.0f, 1.0f, 1.0f, make_rgba(255, 0, 255, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.875f, 1.0f, 1.0f, make_rgba(255, 0, 191, 255));

    // h == 1.0f boundary wraps cleanly to red
    color_check_hsv_to_rgb_case(test_loc_here(), 1.0f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 1.0f, 1.0f, 0.8f, make_rgba(204, 0, 0, 255));

    // Negative and > 1.0f wrapped hues (including tiny negative -0x1p-54f)
    color_check_hsv_to_rgb_case(test_loc_here(), -0x1p-54f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), -0.25f, 1.0f, 1.0f, make_rgba(128, 0, 255, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), -1.0f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 1.25f, 1.0f, 1.0f, make_rgba(128, 255, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 2.0f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));

    // Non-finite components return rgba_black() without aborting.
    static constexpr float bad[] = { NAN, -NAN, INFINITY, -INFINITY };
    for (size_t i = 0; i < array_len(bad); ++i) {
        color_check_hsv_to_rgb_case(test_loc_here(), bad[i], 1.0f, 1.0f, rgba_black());
        color_check_hsv_to_rgb_case(test_loc_here(), 0.5f, bad[i], 1.0f, rgba_black());
        color_check_hsv_to_rgb_case(test_loc_here(), 0.5f, 1.0f, bad[i], rgba_black());
    }

    // Large / negative finite v and s clamp cleanly to [0, 255] without lround() overflow.
    color_check_hsv_to_rgb_case(test_loc_here(), 0.0f, 1.0f, 1e38f, make_rgba(255, 0, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 1.0f / 3.0f, 1.0f, 1e38f, make_rgba(0, 255, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.5f, 0.0f, 1e38f, make_rgba(255, 255, 255, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.0f, 1e38f, 1e38f, make_rgba(255, 0, 0, 255));
    color_check_hsv_to_rgb_case(test_loc_here(), 0.0f, 1.0f, -1e38f, make_rgba(0, 0, 0, 255));
}

static void t_color_hsv_roundtrip(void)
{
    static constexpr uint8_t samples[] = { 0, 1, 17, 51, 85, 127, 128, 170, 204, 238, 254, 255 };

    for (size_t ri = 0; ri < array_len(samples); ++ri) {
        for (size_t gi = 0; gi < array_len(samples); ++gi) {
            for (size_t bi = 0; bi < array_len(samples); ++bi) {
                struct rgba in = make_rgba(samples[ri], samples[gi], samples[bi], 255);
                struct hsv hsv = hsv_from_rgb(in);

                expect_ge_f(hsv.h, 0.0f, "rgb=(%u,%u,%u)", in.r, in.g, in.b);
                expect_lt_f(hsv.h, 1.0f, "rgb=(%u,%u,%u)", in.r, in.g, in.b);
                expect_ge_f(hsv.s, 0.0f, "rgb=(%u,%u,%u)", in.r, in.g, in.b);
                expect_le_f(hsv.s, 1.0f, "rgb=(%u,%u,%u)", in.r, in.g, in.b);
                expect_ge_f(hsv.v, 0.0f, "rgb=(%u,%u,%u)", in.r, in.g, in.b);
                expect_le_f(hsv.v, 1.0f, "rgb=(%u,%u,%u)", in.r, in.g, in.b);

                struct rgba out = hsv_to_rgb(hsv);
                expect_eq_f(out.r, in.r, "rgb=(%u,%u,%u) hsv=(%f,%f,%f)", in.r, in.g, in.b, hsv.h, hsv.s, hsv.v);
                expect_eq_f(out.g, in.g, "rgb=(%u,%u,%u) hsv=(%f,%f,%f)", in.r, in.g, in.b, hsv.h, hsv.s, hsv.v);
                expect_eq_f(out.b, in.b, "rgb=(%u,%u,%u) hsv=(%f,%f,%f)", in.r, in.g, in.b, hsv.h, hsv.s, hsv.v);
                expect_eq_f(out.a, 255U, "rgb=(%u,%u,%u)", in.r, in.g, in.b);
            }
        }
    }
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static float color_fuzz_f32(struct test_fuzz *fz)
{
    static constexpr uint32_t edge_bits[] = {
        0x00000000u, // +0.0f
        0x80000000u, // -0.0f
        0x00000001u, // +FLT_TRUE_MIN (subnormal)
        0x80000001u, // -FLT_TRUE_MIN (subnormal)
        0x00800000u, // +FLT_MIN
        0x80800000u, // -FLT_MIN
        0x3b4d2e1cu, // ~0.0031308f (sRGB boundary)
        0x3f000000u, // 0.5f
        0x3f800000u, // 1.0f
        0xbf800000u, // -1.0f
        0x3fc00000u, // 1.5f (HDR)
        0x42c80000u, // 100.0f (HDR)
        0x7f7fffffu, // +FLT_MAX
        0xff7fffffu, // -FLT_MAX
        0x7f800000u, // +INFINITY
        0xff800000u, // -INFINITY
        0x7fc00000u, // +qNaN
        0xffc00000u, // -qNaN
        0x7f800001u, // +sNaN
    };

    uint32_t bits = 0;
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0:
    {
        bits = edge_bits[test_fuzz_index(fz, array_len(edge_bits))];
        break;
    }
    case 1:
    {
        float v = (float) test_fuzz_f64(fz, -2.0, 8.0);
        memcpy(&bits, &v, sizeof(bits));
        break;
    }
    default:
    {
        bits = test_fuzz_u32(fz);
        break;
    }
    }

    float out = 0.0f;
    memcpy(&out, &bits, sizeof(out));
    return out;
}

static struct rgba color_fuzz_rgba(struct test_fuzz *fz)
{
    static constexpr uint8_t edge_u8[] = { 0, 1, 10, 64, 128, 188, 254, 255 };
    if (test_fuzz_chance(fz, 1, 3)) {
        return make_rgba(
                edge_u8[test_fuzz_index(fz, array_len(edge_u8))],
                edge_u8[test_fuzz_index(fz, array_len(edge_u8))],
                edge_u8[test_fuzz_index(fz, array_len(edge_u8))],
                edge_u8[test_fuzz_index(fz, array_len(edge_u8))]);
    }
    uint32_t raw = test_fuzz_u32(fz);
    return make_rgba(
            (uint8_t) raw,
            (uint8_t) (raw >> 8),
            (uint8_t) (raw >> 16),
            (uint8_t) (raw >> 24));
}

static uint8_t color_fuzz_ref_srgb_u8(double v)
{
    if (!(v > 0.0)) return 0;
    if (v >= 1.0) return 255;

    double s = (v <= 0.0031308)
        ? v * 12.92
        : 1.055 * pow(v, 1.0 / 2.4) - 0.055;
    return (uint8_t) locus_bound(lround(s * 255.0), 0L, 255L);
}

static void color_fuzz_rgba_ops(struct test_fuzz *fz, struct rgba c)
{
    uint32_t packed = rgba_pack(c);
    expect_eq(packed & 0xFFu, c.r);
    expect_eq((packed >> 8) & 0xFFu, c.g);
    expect_eq((packed >> 16) & 0xFFu, c.b);
    expect_eq((packed >> 24) & 0xFFu, c.a);
    expect_eq(rgba_is_nil(c), (bool) (packed == 0u));

    struct rgba c2 = color_fuzz_rgba(fz);
    expect(rgba_eq(c, c));
    expect_eq(rgba_eq(c, c2), (bool) (rgba_pack(c) == rgba_pack(c2)));
    expect_eq(rgba_eq(c, c2), rgba_eq(c2, c));

    struct rgba flipped = make_rgba(c.r ^ 1u, c.g, c.b, c.a);
    expect(!rgba_eq(c, flipped));

    utils_check_rgba_eq(test_loc_here(), rgba_gray(c.r), make_rgba(c.r, c.r, c.r, 0xFF));
    utils_check_rgba_eq(test_loc_here(), rgba_gray_a(c.r, c.a), make_rgba(c.r, c.r, c.r, c.a));
}

static void color_fuzz_srgb(struct test_fuzz *fz)
{
    uint8_t u0 = (uint8_t) test_fuzz_range(fz, 0, 255);
    uint8_t u1 = (uint8_t) test_fuzz_range(fz, 0, 255);
    float l0 = srgb_u8_to_linear(u0);
    float l1 = srgb_u8_to_linear(u1);
    expect(isfinite(l0) && l0 >= 0.0f && l0 <= 1.0f);
    expect(isfinite(l1) && l1 >= 0.0f && l1 <= 1.0f);
    if (u0 < u1) expect_lt(l0, l1);
    else if (u0 > u1) expect_gt(l0, l1);
    else expect_eq(l0, l1);
    expect_eq(linear_to_srgb_u8(l0), u0);
    expect_eq(linear_to_srgb_u8(l1), u1);

    float rf = color_fuzz_f32(fz);
    uint8_t rs = linear_to_srgb_u8(rf);
    if (!(rf > 0.0f)) expect_eq(rs, 0U);
    else if (rf >= 1.0f) expect_eq(rs, 255U);
    else expect_le(abs((int) rs - (int) color_fuzz_ref_srgb_u8((double) rf)), 1);

    float f0 = (float) test_fuzz_f64(fz, -0.25, 1.25);
    float f1 = (float) test_fuzz_f64(fz, -0.25, 1.25);
    if (f0 > f1) { float tmp = f0; f0 = f1; f1 = tmp; }
    expect_le(linear_to_srgb_u8(f0), linear_to_srgb_u8(f1));
}

static void color_fuzz_check_unpremul_chan(
        struct test_loc loc, uint8_t got, float ch, float a)
{
    test_scope_push(loc, "ch=%g a=%g", (double) ch, (double) a);
    if (!(ch > 0.0f)) {
        expect_eq(got, 0U);
    }
    else if (isfinite(ch) && isfinite(a)) {
        if ((ch / a) >= 1.0f) expect_eq(got, 255U);
        else expect_le(abs((int) got - (int) color_fuzz_ref_srgb_u8((double) ch / (double) a)), 1);
    }
    else if (!isfinite(ch) && isfinite(a)) {
        expect_eq(got, 255U);
    }
    else {
        expect_eq(got, 0U);
    }
    test_scope_pop();
}

static void color_fuzz_premul_f32(struct test_fuzz *fz, struct rgba c)
{
    float premul[4] = { 0 };
    rgba_to_linear_premul(c, premul);
    for (size_t i = 0; i < array_len(premul); ++i)
        expect(isfinite(premul[i]) && premul[i] >= 0.0f && premul[i] <= 1.0f);
    for (size_t i = 0; i < 3; ++i)
        expect_le(premul[i], premul[3] + 1e-6f);

    struct rgba back = rgba_unpremul_srgb(premul);
    if (c.a == 0) {
        utils_check_rgba_eq(test_loc_here(), back, rgba_nil());
    }
    else {
        expect_eq(back.a, c.a);
        expect_le(abs((int) back.r - (int) c.r), 1);
        expect_le(abs((int) back.g - (int) c.g), 1);
        expect_le(abs((int) back.b - (int) c.b), 1);
    }

    float raw_premul[4] = {
        color_fuzz_f32(fz),
        color_fuzz_f32(fz),
        color_fuzz_f32(fz),
        color_fuzz_f32(fz),
    };
    struct rgba up_raw = rgba_unpremul_srgb(raw_premul);
    if (!(raw_premul[3] > 0.0f)) {
        utils_check_rgba_eq(test_loc_here(), up_raw, rgba_nil());
        return;
    }

    if (raw_premul[3] >= 1.0f) expect_eq(up_raw.a, 255U);
    else expect_eq(up_raw.a, (uint8_t) locus_bound(lroundf(raw_premul[3] * 255.0f), 0L, 255L));
    color_fuzz_check_unpremul_chan(test_loc_here(), up_raw.r, raw_premul[0], raw_premul[3]);
    color_fuzz_check_unpremul_chan(test_loc_here(), up_raw.g, raw_premul[1], raw_premul[3]);
    color_fuzz_check_unpremul_chan(test_loc_here(), up_raw.b, raw_premul[2], raw_premul[3]);
}

static void color_fuzz_premul_u8(struct test_fuzz *fz, struct rgba c)
{
    struct rgba up_u8 = rgba_unpremul_srgb_u8(c);
    if (c.a == 0) utils_check_rgba_eq(test_loc_here(), up_u8, rgba_nil());
    else if (c.a == 255) utils_check_rgba_eq(test_loc_here(), up_u8, c);
    else {
        expect_eq(up_u8.a, c.a);
        expect_ge(up_u8.r, c.r);
        expect_ge(up_u8.g, c.g);
        expect_ge(up_u8.b, c.b);
    }

    uint8_t ra = (uint8_t) test_fuzz_range(fz, 32, 255);
    struct rgba src = make_rgba(c.r, c.g, c.b, ra);
    float src_premul[4] = { 0 };
    rgba_to_linear_premul(src, src_premul);
    struct rgba srgb_premul = make_rgba(
            linear_to_srgb_u8(src_premul[0]),
            linear_to_srgb_u8(src_premul[1]),
            linear_to_srgb_u8(src_premul[2]),
            ra);
    struct rgba dec = rgba_unpremul_srgb_u8(srgb_premul);
    int tol = ra >= 128 ? 1 : 4;
    expect_eq(dec.a, ra);
    expect_le(abs((int) dec.r - (int) src.r), tol);
    expect_le(abs((int) dec.g - (int) src.g), tol);
    expect_le(abs((int) dec.b - (int) src.b), tol);

    uint8_t low_a = (uint8_t) test_fuzz_range(fz, 1, 31);
    struct rgba low_in = make_rgba(c.r, c.g, c.b, low_a);
    struct rgba low_got = rgba_unpremul_srgb_u8(low_in);
    double da = (double) low_a / 255.0;
    expect_eq(low_got.a, low_a);
    expect_le(abs((int) low_got.r -
            (int) color_fuzz_ref_srgb_u8((double) srgb_u8_to_linear(low_in.r) / da)), 1);
    expect_le(abs((int) low_got.g -
            (int) color_fuzz_ref_srgb_u8((double) srgb_u8_to_linear(low_in.g) / da)), 1);
    expect_le(abs((int) low_got.b -
            (int) color_fuzz_ref_srgb_u8((double) srgb_u8_to_linear(low_in.b) / da)), 1);
}

static void color_fuzz_hsv(struct test_fuzz *fz, struct rgba c)
{
    struct hsv hsv = hsv_from_rgb(c);
    expect_ge(hsv.h, 0.0f);
    expect_lt(hsv.h, 1.0f);
    expect_ge(hsv.s, 0.0f);
    expect_le(hsv.s, 1.0f);
    expect_ge(hsv.v, 0.0f);
    expect_le(hsv.v, 1.0f);

    struct rgba alt_a = make_rgba(c.r, c.g, c.b, (uint8_t) test_fuzz_range(fz, 0, 255));
    struct hsv hsv_alt = hsv_from_rgb(alt_a);
    expect_eq(hsv_alt.h, hsv.h);
    expect_eq(hsv_alt.s, hsv.s);
    expect_eq(hsv_alt.v, hsv.v);

    struct rgba back = hsv_to_rgb(hsv);
    expect_eq(back.a, 255U);
    expect_eq(back.r, c.r);
    expect_eq(back.g, c.g);
    expect_eq(back.b, c.b);

    float dh = (float) test_fuzz_range(fz, 0, 15) / 16.0f;
    float ds = (float) test_fuzz_f64(fz, 0.0, 1.0);
    float dv = (float) test_fuzz_f64(fz, 0.0, 1.0);
    int k = (int) test_fuzz_irange(fz, -4, 4);
    utils_check_rgba_eq(
            test_loc_here(),
            hsv_to_rgb((struct hsv) { .h = dh + (float) k, .s = ds, .v = dv }),
            hsv_to_rgb((struct hsv) { .h = dh, .s = ds, .v = dv }));

    struct rgba gray = hsv_to_rgb((struct hsv) {
        .h = (float) test_fuzz_f64(fz, -2.0, 2.0), .s = 0.0f, .v = dv,
    });
    uint8_t gv = (uint8_t) locus_bound(lround((double) dv * 255.0), 0L, 255L);
    utils_check_rgba_eq(test_loc_here(), gray, make_rgba(gv, gv, gv, 255));

    struct rgba blk = hsv_to_rgb((struct hsv) {
        .h = (float) test_fuzz_f64(fz, -2.0, 2.0), .s = ds, .v = 0.0f,
    });
    utils_check_rgba_eq(test_loc_here(), blk, rgba_black());

    struct rgba clamped = hsv_to_rgb((struct hsv) {
        .h = (float) test_fuzz_f64(fz, -4.0, 4.0),
        .s = (float) test_fuzz_f64(fz, -2.0, 4.0),
        .v = (float) test_fuzz_f64(fz, -2.0, 4.0),
    });
    expect_eq(clamped.a, 255U);
}

static void color_fuzz_step(struct test_fuzz *fz)
{
    struct rgba c = color_fuzz_rgba(fz);
    color_fuzz_rgba_ops(fz, c);
    color_fuzz_srgb(fz);
    color_fuzz_premul_f32(fz, c);
    color_fuzz_premul_u8(fz, c);
    color_fuzz_hsv(fz, c);
}

static void t_color_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        color_fuzz_step(&fz);
        char err[128] = {0};
        expect_eq(test_stderr_read(err, sizeof(err)), 0ULL);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case color_tests[] = {
    test_case(color_rgba),
    test_case(color_pack),
    test_case(color_mul),
    test_case(color_hex),
    test_case(color_srgb_lut_and_roundtrip),
    test_case(color_linear_premul),
    test_case(color_unpremul_srgb_cases),
    test_case(color_unpremul_srgb_u8_cases),
    test_case(color_hsv_from_rgb),
    test_case(color_hsv_to_rgb),
    test_case(color_hsv_roundtrip),
    test_fuzz_case(color_fuzz),
};
