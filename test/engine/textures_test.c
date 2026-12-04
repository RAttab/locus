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
    expect_ne(tex, 0U);
    expect(glIsTexture(tex) == GL_TRUE);

    GLint fmt = 0, levels = 0, wrap_s = 0, wrap_t = 0, min_f = 0, mag_f = 0;
    glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt);
    glGetTextureParameteriv(tex, GL_TEXTURE_IMMUTABLE_LEVELS, &levels);
    glGetTextureParameteriv(tex, GL_TEXTURE_WRAP_S, &wrap_s);
    glGetTextureParameteriv(tex, GL_TEXTURE_WRAP_T, &wrap_t);
    glGetTextureParameteriv(tex, GL_TEXTURE_MIN_FILTER, &min_f);
    glGetTextureParameteriv(tex, GL_TEXTURE_MAG_FILTER, &mag_f);

    expect_eq(fmt, exp_fmt);
    expect_eq(levels, exp_levels);
    expect_eq(wrap_s, exp_wrap_x);
    expect_eq(wrap_t, exp_wrap_y);
    expect_eq(min_f, exp_min);
    expect_eq(mag_f, exp_mag);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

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


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case textures_tests[] = {
    test_case(textures_srgb_premul),
    test_case(textures_linear_premul),
    test_case(textures_wrap_filter_mipmaps),
    test_case(textures_draw_and_free),
    test_case(textures_wrap_xy_pixel_gl),
};
