/* color_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void color_check_rgba_eq(
        struct test_loc loc, struct rgba got, struct rgba exp)
{
    test_scope_push(loc, "got=(%u,%u,%u,%u) exp=(%u,%u,%u,%u)",
                    got.r, got.g, got.b, got.a, exp.r, exp.g, exp.b, exp.a);
    expect_eq(got.r, exp.r);
    expect_eq(got.g, exp.g);
    expect_eq(got.b, exp.b);
    expect_eq(got.a, exp.a);
    test_scope_pop();
}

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
    color_check_rgba_eq(loc, got, exp);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// rgba
// -----------------------------------------------------------------------------

static void t_color_rgba(void)
{
    struct rgba nil = rgba_nil();
    expect(rgba_is_nil(nil));
    color_check_rgba_eq(test_loc_here(), nil, make_rgba(0, 0, 0, 0));

    expect(!rgba_is_nil(make_rgba(1, 0, 0, 0)));
    expect(!rgba_is_nil(make_rgba(0, 1, 0, 0)));
    expect(!rgba_is_nil(make_rgba(0, 0, 1, 0)));
    expect(!rgba_is_nil(make_rgba(0, 0, 0, 1)));
    expect(!rgba_is_nil(rgba_black()));

    color_check_rgba_eq(test_loc_here(), rgba_gray_a(0x42, 0x80), make_rgba(0x42, 0x42, 0x42, 0x80));
    color_check_rgba_eq(test_loc_here(), rgba_gray(0x77), make_rgba(0x77, 0x77, 0x77, 0xFF));
    color_check_rgba_eq(test_loc_here(), rgba_white(), make_rgba(0xFF, 0xFF, 0xFF, 0xFF));
    color_check_rgba_eq(test_loc_here(), rgba_black(), make_rgba(0x00, 0x00, 0x00, 0xFF));
    color_check_rgba_eq(test_loc_here(), rgba_red(), make_rgba(0xCC, 0x00, 0x00, 0xFF));
    color_check_rgba_eq(test_loc_here(), rgba_green(), make_rgba(0x00, 0xCC, 0x00, 0xFF));
    color_check_rgba_eq(test_loc_here(), rgba_blue(), make_rgba(0x00, 0x00, 0xCC, 0xFF));
    color_check_rgba_eq(test_loc_here(), rgba_yellow(), make_rgba(0xCC, 0xCC, 0x00, 0xFF));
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
            color_check_rgba_eq(test_loc_here(), back, in);
        }
    }
}

static void t_color_unpremul_srgb_cases(void)
{
    // Non-positive or NaN alpha yields rgba_nil()
    color_check_rgba_eq(test_loc_here(), rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, 0.0f }), rgba_nil());
    color_check_rgba_eq(test_loc_here(), rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, -0.25f }), rgba_nil());
    color_check_rgba_eq(test_loc_here(), rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, -INFINITY }), rgba_nil());
    color_check_rgba_eq(test_loc_here(), rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, NAN }), rgba_nil());

    // HDR / out-of-range / NaN channels with mid-alpha
    color_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb((const float[4]) { 1.0f, 0.25f, -0.5f, 0.5f }),
            make_rgba(255, 188, 0, 128));
    color_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb((const float[4]) { NAN, 0.5f, 0.0f, 0.5f }),
            make_rgba(0, 255, 0, 128));

    // Alpha >= 1.0 clamps output alpha to 255 while un-premultiplying by actual alpha
    color_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb((const float[4]) { 0.5f, 0.0f, 1.5f, 1.5f }),
            make_rgba(156, 0, 255, 255));
    color_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb((const float[4]) { 0.5f, 0.5f, 0.5f, INFINITY }),
            make_rgba(0, 0, 0, 255));
}

static void t_color_unpremul_srgb_u8_cases(void)
{
    // Alpha 0 -> rgba_nil()
    color_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb_u8(make_rgba(200, 100, 50, 0)),
            rgba_nil());

    // Alpha 255 -> exact identity fast path
    color_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb_u8(make_rgba(1, 127, 254, 255)),
            make_rgba(1, 127, 254, 255));

    // Mid-alpha un-premultiply in linear space (188 -> lin 0.503 -> /0.502 -> 255;
    // 138 -> lin 0.254 -> /0.502 -> 189; 128 -> lin 0.216 -> /0.502 -> 175)
    color_check_rgba_eq(
            test_loc_here(),
            rgba_unpremul_srgb_u8(make_rgba(188, 128, 138, 128)),
            make_rgba(255, 175, 189, 128));

    // Premultiplied RGB exceeding alpha clamps to 255
    color_check_rgba_eq(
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
// suite
// -----------------------------------------------------------------------------

static const struct test_case color_tests[] = {
    test_case(color_rgba),
    test_case(color_pack),
    test_case(color_srgb_lut_and_roundtrip),
    test_case(color_linear_premul),
    test_case(color_unpremul_srgb_cases),
    test_case(color_unpremul_srgb_u8_cases),
    test_case(color_hsv_from_rgb),
    test_case(color_hsv_to_rgb),
    test_case(color_hsv_roundtrip),
};
