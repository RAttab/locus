/* color_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"
#include "utils/color.h"


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void check_rgba_eq(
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

static void check_hsv_from_rgb_case(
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

static void check_hsv_to_rgb_case(
        struct test_loc loc,
        float h,
        float s,
        float v,
        struct rgba exp)
{
    test_scope_push(loc, "hsv=(%.6f,%.6f,%.6f)", h, s, v);
    struct rgba got = hsv_to_rgb((struct hsv) { .h = h, .s = s, .v = v });
    check_rgba_eq(loc, got, exp);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// rgba
// -----------------------------------------------------------------------------

static void check_rgba(void)
{
    struct rgba nil = rgba_nil();
    expect(rgba_is_nil(nil));
    check_rgba_eq(test_loc_here(), nil, make_rgba(0, 0, 0, 0));

    expect(!rgba_is_nil(make_rgba(1, 0, 0, 0)));
    expect(!rgba_is_nil(make_rgba(0, 1, 0, 0)));
    expect(!rgba_is_nil(make_rgba(0, 0, 1, 0)));
    expect(!rgba_is_nil(make_rgba(0, 0, 0, 1)));
    expect(!rgba_is_nil(rgba_black()));

    check_rgba_eq(test_loc_here(), rgba_gray_a(0x42, 0x80), make_rgba(0x42, 0x42, 0x42, 0x80));
    check_rgba_eq(test_loc_here(), rgba_gray(0x77), make_rgba(0x77, 0x77, 0x77, 0xFF));
    check_rgba_eq(test_loc_here(), rgba_white(), make_rgba(0xFF, 0xFF, 0xFF, 0xFF));
    check_rgba_eq(test_loc_here(), rgba_black(), make_rgba(0x00, 0x00, 0x00, 0xFF));
    check_rgba_eq(test_loc_here(), rgba_red(), make_rgba(0xCC, 0x00, 0x00, 0xFF));
    check_rgba_eq(test_loc_here(), rgba_green(), make_rgba(0x00, 0xCC, 0x00, 0xFF));
    check_rgba_eq(test_loc_here(), rgba_blue(), make_rgba(0x00, 0x00, 0xCC, 0xFF));
    check_rgba_eq(test_loc_here(), rgba_yellow(), make_rgba(0xCC, 0xCC, 0x00, 0xFF));
}


// -----------------------------------------------------------------------------
// hsv
// -----------------------------------------------------------------------------

static void check_hsv_from_rgb(void)
{
    check_hsv_from_rgb_case(test_loc_here(), rgba_black(), 0.0f, 0.0f, 0.0f);
    check_hsv_from_rgb_case(test_loc_here(), rgba_white(), 0.0f, 0.0f, 1.0f);
    check_hsv_from_rgb_case(test_loc_here(), rgba_gray(128), 0.0f, 0.0f, 128.0f / 255.0f);

    // All 6 hue sectors
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(255, 0, 0, 255), 0.0f / 6.0f, 1.0f, 1.0f);
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(255, 255, 0, 255), 1.0f / 6.0f, 1.0f, 1.0f);
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(0, 255, 0, 255), 2.0f / 6.0f, 1.0f, 1.0f);
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(0, 255, 255, 255), 3.0f / 6.0f, 1.0f, 1.0f);
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(0, 0, 255, 255), 4.0f / 6.0f, 1.0f, 1.0f);
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(255, 0, 255, 255), 5.0f / 6.0f, 1.0f, 1.0f);

    // Specifically v == r && g < b (negative raw hue before normalization)
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(255, 0, 128, 255), 329.88235f / 360.0f, 1.0f, 1.0f);
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(200, 50, 150, 255), 320.0f / 360.0f, 0.75f, 200.0f / 255.0f);

    // Mid-sector green and blue dominant cases
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(100, 200, 50, 255), 100.0f / 360.0f, 0.75f, 200.0f / 255.0f);
    check_hsv_from_rgb_case(test_loc_here(), make_rgba(50, 150, 200, 255), 200.0f / 360.0f, 0.75f, 200.0f / 255.0f);
}

static void check_hsv_to_rgb(void)
{
    // Grayscale & black
    check_hsv_to_rgb_case(test_loc_here(), 0.0f, 0.0f, 0.0f, make_rgba(0, 0, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 0.5f, 0.0f, 0.0f, make_rgba(0, 0, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 0.3f, 0.0f, 1.0f, make_rgba(255, 255, 255, 255));

    // All 6 sectors + mid-sector points
    check_hsv_to_rgb_case(test_loc_here(), 0.0f / 6.0f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 0.125f, 1.0f, 1.0f, make_rgba(255, 191, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 1.0f / 6.0f, 1.0f, 1.0f, make_rgba(255, 255, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 0.25f, 1.0f, 1.0f, make_rgba(128, 255, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 2.0f / 6.0f, 1.0f, 1.0f, make_rgba(0, 255, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 0.375f, 1.0f, 1.0f, make_rgba(0, 255, 64, 255));
    check_hsv_to_rgb_case(test_loc_here(), 3.0f / 6.0f, 1.0f, 1.0f, make_rgba(0, 255, 255, 255));
    check_hsv_to_rgb_case(test_loc_here(), 0.625f, 1.0f, 1.0f, make_rgba(0, 64, 255, 255));
    check_hsv_to_rgb_case(test_loc_here(), 4.0f / 6.0f, 1.0f, 1.0f, make_rgba(0, 0, 255, 255));
    check_hsv_to_rgb_case(test_loc_here(), 0.75f, 1.0f, 1.0f, make_rgba(128, 0, 255, 255));
    check_hsv_to_rgb_case(test_loc_here(), 5.0f / 6.0f, 1.0f, 1.0f, make_rgba(255, 0, 255, 255));
    check_hsv_to_rgb_case(test_loc_here(), 0.875f, 1.0f, 1.0f, make_rgba(255, 0, 191, 255));

    // h == 1.0f boundary wraps cleanly to red
    check_hsv_to_rgb_case(test_loc_here(), 1.0f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 1.0f, 1.0f, 0.8f, make_rgba(204, 0, 0, 255));

    // Negative and > 1.0f wrapped hues (including tiny negative -0x1p-54f)
    check_hsv_to_rgb_case(test_loc_here(), -0x1p-54f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), -0.25f, 1.0f, 1.0f, make_rgba(128, 0, 255, 255));
    check_hsv_to_rgb_case(test_loc_here(), -1.0f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 1.25f, 1.0f, 1.0f, make_rgba(128, 255, 0, 255));
    check_hsv_to_rgb_case(test_loc_here(), 2.0f, 1.0f, 1.0f, make_rgba(255, 0, 0, 255));
}

static void check_hsv_roundtrip(void)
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

int main(int argc, char **argv)
{
    static const struct test_case tests[] = {
        test_case(check_rgba),
        test_case(check_hsv_from_rgb),
        test_case(check_hsv_to_rgb),
        test_case(check_hsv_roundtrip),
    };

    return test_main(argc, argv, tests, array_len(tests));
}
