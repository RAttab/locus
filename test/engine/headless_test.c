/* headless_test.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void headless_check_px(
        struct test_loc loc,
        const struct image *img,
        uint32_t x,
        uint32_t y,
        struct rgba exp,
        int tol)
{
    test_scope_push(loc, "px=(%u,%u) exp=(%u,%u,%u,%u)", x, y, exp.r, exp.g, exp.b, exp.a);
    struct rgba got = *image_at((struct image *) img, x, y);
    expect_le(abs((int) got.r - (int) exp.r), tol);
    expect_le(abs((int) got.g - (int) exp.g), tol);
    expect_le(abs((int) got.b - (int) exp.b), tol);
    expect_le(abs((int) got.a - (int) exp.a), tol);
    test_scope_pop();
}

static void headless_check_capture_scale(
        struct test_loc loc, struct dim size, struct engine_scale scale)
{
    test_scope_push(loc, "size=%ldx%ld scale=%.1fx%.1f", size.w, size.h, scale.x, scale.y);

    bool ok = engine_init_headless((struct engine_headless_opts) {
        .size = size,
        .scale = scale,
    });
    expect(ok);
    if (ok) {
        unit exp_w = (unit) lround((double) size.w * (double) scale.x);
        unit exp_h = (unit) lround((double) size.h * (double) scale.y);
        expect_eq(engine_viewport().w, exp_w);
        expect_eq(engine_viewport().h, exp_h);
        expect_eq(engine_area().w, size.w);
        expect_eq(engine_area().h, size.h);

        engine_step();
        locus_cleanup(image_free) struct image shot = engine_capture();
        expect(!image_is_nil(shot));
        if (!image_is_nil(shot)) {
            expect_eq(shot.w, (uint32_t) exp_w);
            expect_eq(shot.h, (uint32_t) exp_h);

            // Top toolbar renders visible non-black UI pixels near the top edge.
            bool has_toolbar_px = false;
            uint32_t scan_y = (uint32_t) locus_min((unit) (4 * scale.y), (unit) (shot.h - 1));
            for (uint32_t x = 0; x < shot.w && !has_toolbar_px; ++x) {
                struct rgba px = *image_at(&shot, x, scan_y);
                if (px.r || px.g || px.b) has_toolbar_px = true;
            }
            expect(has_toolbar_px);

            // Unoccupied right-side background well below the toolbar remains black opaque.
            headless_check_px(
                    loc, &shot, shot.w - 10, shot.h - 10, make_rgba(0, 0, 0, 255), 0);
        }

        // Subsequent step clears transient events while preserving mouse position.
        ev_inject_mouse(make_pos(42, 24), true);
        ev_inject_key('x', ev_state_down, ev_mods_nil);
        expect(events_any());
        engine_step();
        expect(!events_any());
        expect_eq(ev_mouse_pos().x, 42);
        expect_eq(ev_mouse_pos().y, 24);

        engine_close();
    }

    test_scope_pop();
}

static void headless_check_target_samples(struct test_loc loc, uint8_t samples)
{
    test_scope_push(loc, "samples=%u", samples);

    struct render_target *t = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .samples = samples,
    });
    expect_not_null(t);
    if (t) {
        expect_eq(render_target_viewport(t).w, 64);
        expect_eq(render_target_viewport(t).h, 64);
        expect(rect_eq(render_target_area(t), make_rect(0, 0, 64, 64)));
        expect_ne(render_target_tex(t), 0U);

        // Transparent clear + solid top-left rect + semi-transparent rect + clipped rect.
        render_target_begin(t, rgba_nil());
        render_layer l = render_layer_push(2);
        render_rect(l, make_rect(0, 0, 32, 32),
                (struct render_rect_opts) { .fill = make_rgba(255, 0, 0, 255) });
        render_rect(l, make_rect(32, 0, 32, 32),
                (struct render_rect_opts) { .fill = make_rgba(0, 255, 0, 128) });
        render_clip_push(make_rect(40, 40, 16, 16));
        render_rect(l + 1, make_rect(0, 0, 64, 64),
                (struct render_rect_opts) { .fill = make_rgba(0, 0, 255, 255) });
        render_clip_pop();
        render_layer_pop();
        render_target_end();

        locus_cleanup(image_free) struct image img = render_target_read(t);
        expect(!image_is_nil(img));
        if (!image_is_nil(img)) {
            expect_eq(img.w, 64U);
            expect_eq(img.h, 64U);

            // Top-left quadrant: solid red (proves top-down readback).
            headless_check_px(loc, &img, 10, 10, make_rgba(255, 0, 0, 255), 0);
            // Bottom-left quadrant: untouched transparent clear.
            headless_check_px(loc, &img, 10, 50, make_rgba(0, 0, 0, 0), 0);
            // Top-right quadrant: ~50% alpha green preserved via glBlendFuncSeparate.
            struct rgba tr = *image_at(&img, 48, 10);
            expect_ge(tr.a, 120);
            expect_le(tr.a, 136);
            expect_gt(tr.g, 0);
            // Clipped blue rect inside {40,40,16,16}, untouched outside.
            headless_check_px(loc, &img, 48, 48, make_rgba(0, 0, 255, 255), 0);
            headless_check_px(loc, &img, 36, 48, make_rgba(0, 0, 0, 0), 0);
        }

        render_target_free(t);
    }

    test_scope_pop();
}

static void headless_check_composite_samples(struct test_loc loc, uint8_t samples)
{
    test_scope_push(loc, "composite samples=%u", samples);

    struct render_target *src = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .samples = samples,
    });
    struct render_target *dst = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .samples = samples,
    });
    expect_not_null(src);
    expect_not_null(dst);

    if (src && dst) {
        render_target_begin(src, rgba_nil());
        render_layer l0 = render_layer_push(1);
        render_rect(l0, make_rect(0, 0, 32, 32),
                (struct render_rect_opts) { .fill = make_rgba(255, 0, 0, 255) });
        render_layer_pop();
        render_target_end();

        render_target_begin(dst, rgba_black());
        render_layer l1 = render_layer_push(1);
        render_target_draw(l1, src, make_rect(0, 0, 64, 64),
                (struct render_tex_opts) { .tint = rgba_white() });
        render_layer_pop();
        render_target_end();

        locus_cleanup(image_free) struct image img = render_target_read(dst);
        expect(!image_is_nil(img));
        if (!image_is_nil(img)) {
            headless_check_px(loc, &img, 10, 10, make_rgba(255, 0, 0, 255), 0);
            headless_check_px(loc, &img, 10, 50, make_rgba(0, 0, 0, 255), 0);
            headless_check_px(loc, &img, 50, 10, make_rgba(0, 0, 0, 255), 0);
            headless_check_px(loc, &img, 50, 50, make_rgba(0, 0, 0, 255), 0);
        }
    }

    render_target_free(dst);
    render_target_free(src);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_headless_init_and_metrics(void)
{
    engine_test_init(make_rect(0, 0, 100, 100));
    expect(!engine_has_gl());
    expect(!engine_is_headless());
    engine_test_close();

    // Invalid dimensions, scale, and oversized viewports fail cleanly without leaks.
    static const struct engine_headless_opts bad_opts[] = {
        { .size = { -1, 100 } },
        { .size = { 128, 128 }, .scale = { NAN, 1.0f } },
        { .size = { 128, 128 }, .scale = { 1.0f, INFINITY } },
        { .size = { 128, 128 }, .scale = { -1.0f, 1.0f } },
        { .size = { image_dim_max, image_dim_max }, .scale = { 16.0f, 16.0f } },
    };
    for (size_t i = 0; i < array_len(bad_opts); ++i) {
        test_scope("bad_opts[%zu]", i) {
            test_stderr_clear();
            expect(!engine_init_headless(bad_opts[i]));
            expect(!engine_initialized());
            expect(!engine_has_gl());
            expect(!engine_is_headless());
            char err_buf[256] = {0};
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        }
    }

    // engine_apply_metrics sanitizes non-finite/non-positive scales to 1.0.
    engine_test_init(make_rect(0, 0, 100, 100));
    engine_apply_metrics(make_dim(100, 100), make_dim(100, 100), (struct engine_scale) { NAN, -2.0f });
    expect_near(engine_scale().x, 1.0, 1e-5);
    expect_near(engine_scale().y, 1.0, 1e-5);
    engine_test_close();

    // Default headless options: 1280x800 at 1x scale.
    require(expect(engine_init_headless((struct engine_headless_opts) {0})));
    expect(engine_initialized());
    expect(engine_has_gl());
    expect(engine_is_headless());
    expect(!engine_should_quit());

    GLint gl_maj = 0, gl_min = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &gl_maj);
    glGetIntegerv(GL_MINOR_VERSION, &gl_min);
    expect_eq(gl_maj, 4);
    expect_ge(gl_min, 5);
    expect(rect_eq(engine_area(), make_rect(0, 0, 1280, 800)));
    expect_eq(engine_viewport().w, 1280);
    expect_eq(engine_viewport().h, 800);
    expect_near(engine_scale().x, 1.0, 1e-5);
    expect_near(engine_scale().y, 1.0, 1e-5);

    engine_quit();
    expect(engine_should_quit());
    engine_close();

    expect(!engine_initialized());
    expect(!engine_has_gl());
    expect(!engine_is_headless());

    // Second cycle at 2x scale verifies clean teardown and re-initialization.
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(640, 400),
        .scale = { 2.0f, 2.0f },
        .no_msaa = true,
    })));
    expect(engine_is_headless());
    expect(!engine_should_quit());
    expect(rect_eq(engine_area(), make_rect(0, 0, 640, 400)));
    expect_eq(engine_viewport().w, 1280);
    expect_eq(engine_viewport().h, 800);
    expect_near(engine_scale().x, 2.0, 1e-5);
    expect_near(engine_scale().y, 2.0, 1e-5);
    engine_close();
}

static void t_headless_step_and_capture(void)
{
    headless_check_capture_scale(
            test_loc_here(), make_dim(640, 400), (struct engine_scale) { 1.0f, 1.0f });
    headless_check_capture_scale(
            test_loc_here(), make_dim(640, 400), (struct engine_scale) { 2.0f, 2.0f });
}

static void headless_check_state_preservation(struct test_loc loc, uint8_t samples)
{
    test_scope_push(loc, "state samples=%u", samples);

    struct render_target *prior = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 32),
        .samples = 0,
    });
    struct render_target *t = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .samples = samples,
        .stencil = true,
    });
    expect_not_null(prior);
    expect_not_null(t);

    if (prior && t) {
        // Nested pass: outer target queues a clipped draw, inner pass renders
        // independently, then outer pass resumes and composites inner result.
        render_target_begin(prior, make_rgba(0, 0, 0, 255));
        render_layer pl = render_layer_push(2);
        render_clip_push(make_rect(0, 0, 16, 32));
        render_rect(pl, make_rect(0, 0, 32, 32),
                (struct render_rect_opts) { .fill = make_rgba(0, 255, 0, 255) });
        render_clip_pop();

        render_target_begin(t, make_rgba(10, 20, 30, 255));
        render_layer l = render_layer_push(1);
        render_rect(l, make_rect(16, 16, 40, 40),
                (struct render_rect_opts) { .fill = make_rgba(200, 50, 25, 255) });
        render_layer_pop();
        render_target_end();

        GLint draw_fbo = 0;
        GLint vp_box[4] = {0};
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fbo);
        glGetIntegerv(GL_VIEWPORT, vp_box);
        expect_eq(draw_fbo, (GLint) prior->resolve.fbo);
        expect_eq(vp_box[2], 32);
        expect_eq(vp_box[3], 32);

        render_target_draw(pl + 1, t, make_rect(16, 0, 16, 32),
                (struct render_tex_opts) {0});
        render_layer_pop();
        render_target_end();

        glBindFramebuffer(GL_READ_FRAMEBUFFER, prior->resolve.fbo);
        locus_cleanup(image_free) struct image img = render_target_read(t);
        GLint read_fbo = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fbo);
        expect_eq(read_fbo, (GLint) prior->resolve.fbo);

        expect(!image_is_nil(img));
        if (!image_is_nil(img)) {
            headless_check_px(loc, &img, 5, 5, make_rgba(10, 20, 30, 255), 0);
            headless_check_px(loc, &img, 40, 40, make_rgba(200, 50, 25, 255), 0);
        }

        locus_cleanup(image_free) struct image pimg = render_target_read(prior);
        expect(!image_is_nil(pimg));
        if (!image_is_nil(pimg)) {
            headless_check_px(loc, &pimg, 8, 16, make_rgba(0, 255, 0, 255), 0);
            headless_check_px(loc, &pimg, 24, 16, make_rgba(200, 50, 25, 255), 1);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    render_target_free(t);
    render_target_free(prior);
    test_scope_pop();
}

static void t_headless_render_target_readback(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
    })));

    headless_check_target_samples(test_loc_here(), 0);
    headless_check_target_samples(test_loc_here(), 4);
    headless_check_state_preservation(test_loc_here(), 0);
    headless_check_state_preservation(test_loc_here(), 4);
    render_target_free(nullptr);

    engine_close();
}

static void t_headless_render_target_resize(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
    })));

    struct render_target *t = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 32),
        .samples = 4,
    });
    expect_not_null(t);
    if (t) {
        render_target_resize(t, make_dim(80, 48), make_rect(0, 0, 40, 24));
        expect_eq(render_target_viewport(t).w, 80);
        expect_eq(render_target_viewport(t).h, 48);
        expect(rect_eq(render_target_area(t), make_rect(0, 0, 40, 24)));

        render_target_begin(t, rgba_black());
        render_layer l = render_layer_push(1);
        render_rect(l, make_rect(0, 0, 20, 12),
                (struct render_rect_opts) { .fill = make_rgba(0, 255, 0, 255) });
        render_layer_pop();
        render_target_end();

        locus_cleanup(image_free) struct image img = render_target_read(t);
        expect(!image_is_nil(img));
        if (!image_is_nil(img)) {
            expect_eq(img.w, 80U);
            expect_eq(img.h, 48U);
            headless_check_px(test_loc_here(), &img, 10, 10, make_rgba(0, 255, 0, 255), 0);
            headless_check_px(test_loc_here(), &img, 50, 30, make_rgba(0, 0, 0, 255), 0);
        }

        // Same viewport with updated area preserves dimensions and updates logical area.
        render_target_resize(t, make_dim(80, 48), rect_nil());
        expect(rect_eq(render_target_area(t), make_rect(0, 0, 80, 48)));
        render_target_free(t);
    }

    engine_close();
}

static void t_headless_render_target_composite(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
    })));

    headless_check_composite_samples(test_loc_here(), 0);
    headless_check_composite_samples(test_loc_here(), 4);

    engine_close();
}

static void t_headless_render_target_srgb_unpremul(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
        .stencil = true,
    });
    require_not_null(rt);

    const struct rgba c0 = make_rgba(200, 100, 50, 128);
    const struct rgba c1 = make_rgba(255, 180, 40, 64);
    const struct rgba c2 = make_rgba(80, 220, 160, 192);

    render_target_begin(rt, rgba_nil());
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(0, 0, 32, 32), (struct render_rect_opts) { .fill = c0 });
    render_rect(l, make_rect(32, 0, 32, 32), (struct render_rect_opts) { .fill = c1 });
    render_rect(l, make_rect(0, 32, 32, 32), (struct render_rect_opts) { .fill = c2 });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    headless_check_px(test_loc_here(), &img, 16, 16, c0, 2);
    headless_check_px(test_loc_here(), &img, 48, 16, c1, 2);
    headless_check_px(test_loc_here(), &img, 16, 48, c2, 2);
    headless_check_px(test_loc_here(), &img, 48, 48, rgba_nil(), 0);

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case headless_tests[] = {
    test_case(headless_init_and_metrics),
    test_case(headless_step_and_capture),
    test_case(headless_render_target_readback),
    test_case(headless_render_target_resize),
    test_case(headless_render_target_composite),
    test_case(headless_render_target_srgb_unpremul),
};
