/* textures_test.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void textures_check_rgba(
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

static void textures_check_params(
        struct test_loc loc,
        uint32_t w,
        uint32_t h,
        struct render_tex_alloc_opts opts,
        GLint exp_fmt,
        GLint exp_levels,
        GLint exp_wrap_x,
        GLint exp_wrap_y,
        GLint exp_min,
        GLint exp_mag)
{
    test_scope_push(loc, "%ux%u wrap=(%u,%u) filter=%u lin=%d nomip=%d",
            w, h, opts.wrap_x, opts.wrap_y, opts.filter, opts.linear_color, opts.no_mipmaps);

    locus_cleanup(image_free) struct image img = image_new(w, h);
    require(!image_is_nil(img));
    for (size_t i = 0; i < (size_t) w * h; ++i)
        img.px[i] = make_rgba(128, 64, 32, 255);

    uint32_t tex = render_tex_alloc(&img, opts);
    engine_check_tex_params(
            loc, tex, exp_fmt, exp_levels, exp_wrap_x, exp_wrap_y, exp_min, exp_mag);

    render_tex_free(tex);
    expect(glIsTexture(tex) == GL_FALSE);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_textures_srgb_premul(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
    })));

    locus_cleanup(image_free) struct image img = image_new(2, 2);
    require(!image_is_nil(img));

    const struct rgba c_zero = make_rgba(200, 100, 50, 0);
    const struct rgba c_full = make_rgba(200, 100, 50, 255);
    const struct rgba c_mid0 = make_rgba(255, 0, 0, 128);
    const struct rgba c_mid1 = make_rgba(128, 64, 32, 64);

    *image_at(&img, 0, 0) = c_zero;
    *image_at(&img, 1, 0) = c_full;
    *image_at(&img, 0, 1) = c_mid0;
    *image_at(&img, 1, 1) = c_mid1;

    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {0});
    expect_ne(tex, 0U);

    GLint fmt = 0, levels = 0;
    glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt);
    glGetTextureParameteriv(tex, GL_TEXTURE_IMMUTABLE_LEVELS, &levels);
    expect_eq(fmt, (GLint) GL_SRGB8_ALPHA8);
    expect_eq(levels, 2);

    struct rgba got[4] = {0};
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTextureImage(tex, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(got), got);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    float lin0[4] = {0}, lin1[4] = {0};
    rgba_to_linear_premul(c_mid0, lin0);
    rgba_to_linear_premul(c_mid1, lin1);

    const struct rgba exp_mid0 = make_rgba(
            linear_to_srgb_u8(lin0[0]),
            linear_to_srgb_u8(lin0[1]),
            linear_to_srgb_u8(lin0[2]),
            c_mid0.a);
    const struct rgba exp_mid1 = make_rgba(
            linear_to_srgb_u8(lin1[0]),
            linear_to_srgb_u8(lin1[1]),
            linear_to_srgb_u8(lin1[2]),
            c_mid1.a);

    // Linear premultiplication for (255, 0, 0, 128) yields ~188, distinct from naive 128.
    expect_gt(exp_mid0.r, 170);

    textures_check_rgba(test_loc_here(), got[0], rgba_nil());
    textures_check_rgba(test_loc_here(), got[1], c_full);
    textures_check_rgba(test_loc_here(), got[2], exp_mid0);
    textures_check_rgba(test_loc_here(), got[3], exp_mid1);

    // Mipmap level 1 (1x1) is generated with non-zero alpha and color.
    struct rgba mip1 = {0};
    glGetTextureImage(tex, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(mip1), &mip1);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    expect_gt(mip1.a, 0);
    expect_gt(mip1.r, 0);

    render_tex_free(tex);
    engine_close();
}

static void t_textures_linear_premul(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
    })));

    locus_cleanup(image_free) struct image img = image_new(2, 2);
    require(!image_is_nil(img));

    *image_at(&img, 0, 0) = make_rgba(200, 100, 50, 0);
    *image_at(&img, 1, 0) = make_rgba(200, 100, 50, 255);
    *image_at(&img, 0, 1) = make_rgba(255, 100, 50, 128);
    *image_at(&img, 1, 1) = make_rgba(10, 200, 250, 64);

    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .linear_color = true,
    });
    expect_ne(tex, 0U);

    GLint fmt = 0;
    glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt);
    expect_eq(fmt, (GLint) GL_RGBA8);

    struct rgba got[4] = {0};
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTextureImage(tex, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(got), got);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    textures_check_rgba(test_loc_here(), got[0], rgba_nil());
    textures_check_rgba(test_loc_here(), got[1], make_rgba(200, 100, 50, 255));
    textures_check_rgba(test_loc_here(), got[2], make_rgba(128, 50, 25, 128));
    textures_check_rgba(test_loc_here(), got[3], make_rgba(
            (10U * 64U + 127U) / 255U,
            (200U * 64U + 127U) / 255U,
            (250U * 64U + 127U) / 255U,
            64));

    render_tex_free(tex);
    engine_close();
}

static void t_textures_wrap_filter_mipmaps(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
    })));

    // Wrap modes + mipmapped linear (8x8 -> 4 levels).
    textures_check_params(
            test_loc_here(), 8, 8,
            (struct render_tex_alloc_opts) {
                .wrap_x = render_wrap_clamp, .wrap_y = render_wrap_clamp,
            },
            GL_SRGB8_ALPHA8, 4, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE,
            GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);
    textures_check_params(
            test_loc_here(), 8, 8,
            (struct render_tex_alloc_opts) {
                .wrap_x = render_wrap_repeat, .wrap_y = render_wrap_repeat,
            },
            GL_SRGB8_ALPHA8, 4, GL_REPEAT, GL_REPEAT,
            GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);
    textures_check_params(
            test_loc_here(), 8, 8,
            (struct render_tex_alloc_opts) {
                .wrap_x = render_wrap_mirror, .wrap_y = render_wrap_mirror,
            },
            GL_SRGB8_ALPHA8, 4, GL_MIRRORED_REPEAT, GL_MIRRORED_REPEAT,
            GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);
    textures_check_params(
            test_loc_here(), 8, 8,
            (struct render_tex_alloc_opts) {
                .wrap_x = render_wrap_repeat, .wrap_y = render_wrap_clamp,
            },
            GL_SRGB8_ALPHA8, 4, GL_REPEAT, GL_CLAMP_TO_EDGE,
            GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);
    textures_check_params(
            test_loc_here(), 8, 8,
            (struct render_tex_alloc_opts) {
                .wrap_x = render_wrap_mirror, .wrap_y = render_wrap_repeat,
            },
            GL_SRGB8_ALPHA8, 4, GL_MIRRORED_REPEAT, GL_REPEAT,
            GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);

    // Nearest + mipmaps and no_mipmaps variants.
    textures_check_params(
            test_loc_here(), 8, 8,
            (struct render_tex_alloc_opts) { .filter = render_filter_nearest },
            GL_SRGB8_ALPHA8, 4, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE,
            GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
    textures_check_params(
            test_loc_here(), 8, 8,
            (struct render_tex_alloc_opts) { .no_mipmaps = true },
            GL_SRGB8_ALPHA8, 1, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, GL_LINEAR, GL_LINEAR);
    textures_check_params(
            test_loc_here(), 8, 8,
            (struct render_tex_alloc_opts) {
                .filter = render_filter_nearest,
                .linear_color = true,
                .no_mipmaps = true,
            },
            GL_RGBA8, 1, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, GL_NEAREST, GL_NEAREST);

    // Non-power-of-two (7x5 -> stdc_bit_width(7) == 3) and 1x1 (single level).
    textures_check_params(
            test_loc_here(), 7, 5,
            (struct render_tex_alloc_opts) {0},
            GL_SRGB8_ALPHA8, 3, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE,
            GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);
    textures_check_params(
            test_loc_here(), 1, 1,
            (struct render_tex_alloc_opts) { .filter = render_filter_nearest },
            GL_SRGB8_ALPHA8, 1, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, GL_NEAREST, GL_NEAREST);

    engine_close();
}

static void t_textures_draw_and_free(void)
{
    // Safe no-op without GL context.
    engine_test_init(make_rect(0, 0, 64, 64));
    locus_cleanup(image_free) struct image mock_img = image_new(2, 2);
    require(!image_is_nil(mock_img));
    uint32_t mock_tex = render_tex_alloc(&mock_img, (struct render_tex_alloc_opts) {0});
    expect_ne(mock_tex, 0U);
    render_tex_free(mock_tex);
    render_tex_free(0);
    render_tex_free(42);
    engine_test_close();

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
    })));
    render_tex_free(0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    locus_cleanup(image_free) struct image src = image_new(2, 2);
    require(!image_is_nil(src));
    *image_at(&src, 0, 0) = make_rgba(255, 0, 0, 255);
    *image_at(&src, 1, 0) = make_rgba(0, 255, 0, 255);
    *image_at(&src, 0, 1) = make_rgba(0, 0, 255, 255);
    *image_at(&src, 1, 1) = make_rgba(255, 255, 0, 0);

    uint32_t tex = render_tex_alloc(&src, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    expect_ne(tex, 0U);

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
    });
    require_not_null(rt);

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_tex(l, tex, make_rect(0, 0, 64, 64), (struct render_tex_opts) {
        .tint = rgba_white(),
        .uv = uv_top_down(),
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image out = render_target_read(rt);
    require(!image_is_nil(out));
    textures_check_rgba(test_loc_here(), *image_at(&out, 16, 16), make_rgba(255, 0, 0, 255));
    textures_check_rgba(test_loc_here(), *image_at(&out, 48, 16), make_rgba(0, 255, 0, 255));
    textures_check_rgba(test_loc_here(), *image_at(&out, 16, 48), make_rgba(0, 0, 255, 255));
    textures_check_rgba(test_loc_here(), *image_at(&out, 48, 48), rgba_black());

    render_target_free(rt);
    render_tex_free(tex);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_textures_wrap_xy_pixel_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba green = make_rgba(0, 255, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    const struct rgba yellow = make_rgba(255, 255, 0, 255);

    locus_cleanup(image_free) struct image src = image_new(2, 2);
    require(!image_is_nil(src));
    *image_at(&src, 0, 0) = red;
    *image_at(&src, 1, 0) = green;
    *image_at(&src, 0, 1) = blue;
    *image_at(&src, 1, 1) = yellow;

    uint32_t tex = render_tex_alloc(&src, (struct render_tex_alloc_opts) {
        .wrap_x = render_wrap_repeat,
        .wrap_y = render_wrap_clamp,
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(tex, 0U));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    // u in [0, 2] repeats horizontally; v in [-1, +2] clamps top/bottom rows vertically.
    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_tex(l, tex, make_rect(0, 0, 64, 64), (struct render_tex_opts) {
        .tint = rgba_white(),
        .uv = make_uv(0.0f, -1.0f, 2.0f, 2.0f),
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image out = render_target_read(rt);
    require(!image_is_nil(out));

    // v < 0 (y = 5, y = 16) and row 0 (y = 26) clamp to top row (red, green) and repeat on X.
    static const uint32_t top_ys[] = { 5, 16, 26 };
    for (size_t i = 0; i < array_len(top_ys); ++i) {
        uint32_t y = top_ys[i];
        textures_check_rgba(test_loc_here(), *image_at(&out, 8, y), red);
        textures_check_rgba(test_loc_here(), *image_at(&out, 24, y), green);
        textures_check_rgba(test_loc_here(), *image_at(&out, 40, y), red);
        textures_check_rgba(test_loc_here(), *image_at(&out, 56, y), green);
    }

    // row 1 (y = 37) and v > 1 (y = 48, y = 58) clamp to bottom row (blue, yellow) and repeat on X.
    static const uint32_t bot_ys[] = { 37, 48, 58 };
    for (size_t i = 0; i < array_len(bot_ys); ++i) {
        uint32_t y = bot_ys[i];
        textures_check_rgba(test_loc_here(), *image_at(&out, 8, y), blue);
        textures_check_rgba(test_loc_here(), *image_at(&out, 24, y), yellow);
        textures_check_rgba(test_loc_here(), *image_at(&out, 40, y), blue);
        textures_check_rgba(test_loc_here(), *image_at(&out, 56, y), yellow);
    }

    render_target_free(rt);
    render_tex_free(tex);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


static void t_textures_recolor_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    // 8x1 strip covering pure red, dark red, pink highlight, off-red, wood brown,
    // green, neutral gray, and transparent red.
    const struct rgba px_src[8] = {
        make_rgba(255,   0,   0, 255), // [0] pure red -> full custom color
        make_rgba(128,   0,   0, 255), // [1] dark red -> darker custom color
        make_rgba(255, 160, 160, 255), // [2] pink highlight -> white highlight lift
        make_rgba(255,  40,   0, 255), // [3] off-red (|g-b| = 0.157 > default 0.04)
        make_rgba(140,  90,  50, 255), // [4] wood brown -> untouched
        make_rgba(  0, 200,   0, 255), // [5] green -> untouched
        make_rgba(128, 128, 128, 255), // [6] neutral gray -> untouched
        make_rgba(255,   0,   0,   0), // [7] transparent -> background
    };

    locus_cleanup(image_free) struct image src = image_new(8, 1);
    require(!image_is_nil(src));
    for (uint32_t x = 0; x < 8; ++x)
        *image_at(&src, x, 0) = px_src[x];

    uint32_t tex = render_tex_alloc(&src, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(tex, 0U));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    const struct rgba target_blue = make_rgba(40, 120, 220, 255);

    // 1. Default Dungeondraft recolor thresholds.
    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_tex(l, tex, make_rect(0, 0, 64, 16), (struct render_tex_opts) {
        .tint = rgba_white(),
        .recolor = { .color = target_blue },
    });
    // 2. Recolor + multiplicative tint composition.
    render_tex(l, tex, make_rect(0, 16, 64, 16), (struct render_tex_opts) {
        .tint = make_rgba(255, 128, 128, 255),
        .recolor = { .color = target_blue },
    });
    // 3. custom_color_overrides (higher min_redness + wider red_tolerance + min_saturation).
    render_tex(l, tex, make_rect(0, 32, 64, 16), (struct render_tex_opts) {
        .tint = rgba_white(),
        .recolor = {
            .color = target_blue,
            .has_override = true,
            .min_redness = 0.60f,
            .red_tolerance = 0.25f,
            .min_saturation = 0.50f,
        },
    });
    // 4. alpha_mask = true overrides recolor.
    const struct rgba mask_green = make_rgba(0, 210, 60, 255);
    render_tex(l, tex, make_rect(0, 48, 64, 16), (struct render_tex_opts) {
        .tint = mask_green,
        .recolor = { .color = target_blue },
        .alpha_mask = true,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image out = render_target_read(rt);
    require(!image_is_nil(out));

    // Row 0 (y = 8): default recolor (each texel is 8 px wide: x = 4, 12, 20, 28, 36, 44, 52, 60).
    engine_check_px(test_loc_here(), &out, 4, 8, target_blue, 2);

    struct rgba dark = *image_at(&out, 12, 8);
    expect_gt(dark.b, dark.r);
    expect_lt(dark.b, target_blue.b);
    expect_gt(dark.b, 80);

    struct rgba pink = *image_at(&out, 20, 8);
    expect_gt(pink.r, 155);
    expect_gt(pink.g, 180);
    expect_gt(pink.b, 220);
    expect_gt(pink.b, pink.r);

    engine_check_px(test_loc_here(), &out, 28, 8, px_src[3], 2);
    engine_check_px(test_loc_here(), &out, 36, 8, px_src[4], 2);
    engine_check_px(test_loc_here(), &out, 44, 8, px_src[5], 2);
    engine_check_px(test_loc_here(), &out, 52, 8, px_src[6], 2);
    engine_check_px(test_loc_here(), &out, 60, 8, rgba_black(), 2);

    // Row 1 (y = 24): tinted recolor attenuates green/blue relative to Row 0.
    struct rgba tinted = *image_at(&out, 4, 24);
    expect_near((double) tinted.r, (double) target_blue.r, 3.0);
    expect_lt(tinted.g, target_blue.g / 2 + 15);
    expect_lt(tinted.b, target_blue.b / 2 + 25);

    // Row 2 (y = 40): custom overrides.
    // Pure red [0] recolors; dark red [1] (redness ~0.50 < 0.60) & pink [2] (sat ~0.37 < 0.50)
    // stay untouched; off-red [3] (|g-b| ~0.16 < 0.25) now recolors to blue!
    engine_check_px(test_loc_here(), &out, 4, 40, target_blue, 2);
    engine_check_px(test_loc_here(), &out, 12, 40, px_src[1], 2);
    engine_check_px(test_loc_here(), &out, 20, 40, px_src[2], 2);
    struct rgba off_red = *image_at(&out, 28, 40);
    expect_gt(off_red.b, 150);
    expect_lt(off_red.r, 120);

    // Row 3 (y = 56): alpha_mask overrides recolor on opaque texels, keeps transparent black.
    engine_check_px(test_loc_here(), &out, 4, 56, mask_green, 2);
    engine_check_px(test_loc_here(), &out, 36, 56, mask_green, 2);
    engine_check_px(test_loc_here(), &out, 60, 56, rgba_black(), 2);

    render_target_free(rt);
    render_tex_free(tex);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_textures_recolor_edge_cases_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(32, 32),
        .no_msaa = true,
    })));

    // 4x1 strip: near-white reddish, semi-transparent pure red, pure red, off-red.
    const struct rgba px_src[4] = {
        make_rgba(255, 252, 252, 255), // [0] sat ~0.0118 < 0.015 -> must NOT recolor
        make_rgba(255,   0,   0, 128), // [1] semi-transparent source
        make_rgba(255,   0,   0, 255), // [2] pure red (redness == 1.0)
        make_rgba(255,  40,   0, 255), // [3] off-red (|g - b| ~0.157)
    };

    locus_cleanup(image_free) struct image src = image_new(4, 1);
    require(!image_is_nil(src));
    for (uint32_t x = 0; x < 4; ++x)
        *image_at(&src, x, 0) = px_src[x];

    uint32_t tex = render_tex_alloc(&src, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(tex, 0U));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 32),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    const struct rgba target_blue = make_rgba(40, 120, 220, 255);
    const struct rgba half_blue = make_rgba(40, 120, 220, 128);

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    // Row 0 (y = 0..8): min_saturation = 0.015f keeps near-white reddish (255, 252, 252) untouched.
    render_tex(l, tex, make_rect(0, 0, 32, 8), (struct render_tex_opts) {
        .tint = rgba_white(),
        .recolor = {
            .color = target_blue,
            .has_override = true,
            .min_redness = 0.0f,
            .red_tolerance = 0.04f,
            .min_saturation = 0.015f,
        },
    });
    // Row 1 (y = 8..16): semi-transparent source pixel & semi-transparent recolor.color.
    render_tex(l, tex, make_rect(0, 8, 32, 8), (struct render_tex_opts) {
        .tint = rgba_white(),
        .recolor = { .color = half_blue },
    });
    // Row 2 (y = 16..24): +Inf min_redness clamps to 1.0 (unorm8 255), so pure red stays untouched.
    render_tex(l, tex, make_rect(0, 16, 32, 8), (struct render_tex_opts) {
        .tint = rgba_white(),
        .recolor = {
            .color = target_blue,
            .has_override = true,
            .min_redness = INFINITY,
            .red_tolerance = 0.04f,
            .min_saturation = 0.0f,
        },
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image out = render_target_read(rt);
    require(!image_is_nil(out));

    // Row 0 (y = 4): x = 4 is pixel [0] (255, 252, 252, 255) -> un-recolored (exact match)!
    textures_check_rgba(test_loc_here(), *image_at(&out, 4, 4), px_src[0]);

    // Row 1 (y = 12): x = 12 is pixel [1] (alpha 128) + half_blue (alpha 128) over black;
    // x = 20 is pixel [2] (alpha 255) + half_blue (alpha 128) over black.
    struct rgba semi = *image_at(&out, 12, 12);
    expect_near((double) semi.r, 107.0, 4.0);
    expect_near((double) semi.g, 42.0, 4.0);
    expect_near((double) semi.b, 79.0, 4.0);

    struct rgba semi_opaque_src = *image_at(&out, 20, 12);
    expect_near((double) semi_opaque_src.r, 147.0, 4.0);
    expect_near((double) semi_opaque_src.g, 60.0, 4.0);
    expect_near((double) semi_opaque_src.b, 111.0, 4.0);

    // Row 2 (y = 20): x = 20 is pixel [2] pure red -> un-recolored due to min_redness -> 1.0!
    engine_check_px(test_loc_here(), &out, 20, 20, px_src[2], 2);

    render_target_free(rt);
    render_tex_free(tex);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_textures_r8_alloc_and_update(void)
{
    // Non-GL mock path: alloc returns 1U, update safely no-ops.
    engine_test_init(make_rect(0, 0, 64, 64));
    uint32_t mock_r8 = render_tex_r8_alloc(16, 16);
    expect_eq(mock_r8, 1U);
    const uint8_t sample[4] = { 10, 20, 30, 40 };
    render_tex_r8_update(mock_r8, 0, 0, 2, 2, sample);
    render_tex_r8_update(0, 0, 0, 2, 2, sample);
    render_tex_r8_update(mock_r8, 0, 0, 2, 2, nullptr);
    render_tex_r8_update(mock_r8, 0, 0, 0, 2, sample);
    render_tex_free(mock_r8);
    engine_test_close();

    // Headless GL path: GL_R8 cleared to zero, linear clamp, sub-rect update preserves border.
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    uint32_t tex = render_tex_r8_alloc(8, 6);
    engine_check_tex_params(
            test_loc_here(), tex, GL_R8, 1,
            GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, GL_LINEAR, GL_LINEAR);

    uint8_t got[8 * 6] = {0};
    memset(got, 0xAA, sizeof(got));
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTextureImage(tex, 0, GL_RED, GL_UNSIGNED_BYTE, sizeof(got), got);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    for (size_t i = 0; i < sizeof(got); ++i)
        expect_eq(got[i], 0U);

    // Early-outs on zero/null arguments keep GL clean and contents zeroed.
    render_tex_r8_update(0, 1, 1, 2, 2, sample);
    render_tex_r8_update(tex, 1, 1, 2, 2, nullptr);
    render_tex_r8_update(tex, 1, 1, 0, 2, sample);
    render_tex_r8_update(tex, 1, 1, 2, 0, sample);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    // Update a 3x2 inner sub-rect at (2, 1) with tight stride (GL_UNPACK_ALIGNMENT == 1).
    const uint8_t patch[3 * 2] = {
        17,  64, 128,
        192, 220, 255,
    };
    render_tex_r8_update(tex, 2, 1, 3, 2, patch);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    glGetTextureImage(tex, 0, GL_RED, GL_UNSIGNED_BYTE, sizeof(got), got);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    for (uint32_t y = 0; y < 6; ++y) {
        for (uint32_t x = 0; x < 8; ++x) {
            uint8_t exp = 0;
            if (x >= 2 && x < 5 && y >= 1 && y < 3)
                exp = patch[(y - 1) * 3 + (x - 2)];
            expect_eq(got[y * 8 + x], exp);
        }
    }

    render_tex_free(tex);
    expect(glIsTexture(tex) == GL_FALSE);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case textures_tests[] = {
    test_case(textures_srgb_premul),
    test_case(textures_linear_premul),
    test_case(textures_wrap_filter_mipmaps),
    test_case(textures_draw_and_free),
    test_case(textures_wrap_xy_pixel_gl),
    test_case(textures_recolor_gl),
    test_case(textures_recolor_edge_cases_gl),
    test_case(textures_r8_alloc_and_update),
};
