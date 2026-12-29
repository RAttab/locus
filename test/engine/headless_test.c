/* headless_test.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct headless_host_ctx
{
    int seq;
    int events;
    int renders;
    int event_seq;
    int render_seq;
    sys_ts wake_deadline;
    struct rect rect;
    struct rgba fill;
};

static void headless_host_event(void *p)
{
    struct headless_host_ctx *ctx = p;
    ctx->events++;
    ctx->event_seq = ++ctx->seq;
    if (ctx->wake_deadline) engine_wake_at(ctx->wake_deadline);
}

static void headless_host_render(void *p)
{
    struct headless_host_ctx *ctx = p;
    ctx->renders++;
    ctx->render_seq = ++ctx->seq;

    if (!rect_is_nil(ctx->rect)) {
        render_layer l = render_layer_push(1);
        render_rect(l, ctx->rect, (struct render_rect_opts) { .fill = ctx->fill });
        render_layer_pop();
    }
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

        struct headless_host_ctx host = {
            .rect = make_rect(40, 30, 120, 80),
            .fill = make_rgba(0x28, 0x90, 0xd8, 255),
        };
        engine_set_host((struct engine_host) {
            .event = headless_host_event,
            .render = headless_host_render,
            .ctx = &host,
        });

        engine_step();
        expect_eq(host.events, 1);
        expect_eq(host.renders, 1);
        expect_eq(host.event_seq, 1);
        expect_eq(host.render_seq, 2);

        locus_cleanup(image_free) struct image shot = engine_capture();
        expect(!image_is_nil(shot));
        if (!image_is_nil(shot)) {
            expect_eq(shot.w, (uint32_t) exp_w);
            expect_eq(shot.h, (uint32_t) exp_h);

            uint32_t ix = (uint32_t) lround(100.0 * (double) scale.x);
            uint32_t iy = (uint32_t) lround(70.0 * (double) scale.y);
            engine_check_px(loc, &shot, ix, iy, host.fill, 0);
            engine_check_px(loc, &shot, 10, 10, rgba_black(), 0);
        }

        // Subsequent step clears transient events while preserving mouse position.
        ev_inject_mouse(make_pos(42, 24), true);
        ev_inject_key('x', ev_state_down, ev_mods_nil);
        expect(events_any());
        engine_step();
        expect_eq(host.events, 2);
        expect_eq(host.renders, 2);
        expect(!events_any());
        expect_eq(ev_mouse_pos().x, 42);
        expect_eq(ev_mouse_pos().y, 24);

        // engine_step() clears an un-re-armed wake deadline while preserving one re-armed in-frame.
        engine_wake_at(12345);
        engine_step();
        expect_eq(engine_test_take_wake(), 0U);

        host.wake_deadline = 67890;
        engine_wake_at(12345);
        engine_step();
        expect_eq(engine_test_take_wake(), 67890U);
        host.wake_deadline = 0;

        engine_set_host((struct engine_host) {0});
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
            engine_check_px(loc, &img, 10, 10, make_rgba(255, 0, 0, 255), 0);
            // Bottom-left quadrant: untouched transparent clear.
            engine_check_px(loc, &img, 10, 50, make_rgba(0, 0, 0, 0), 0);
            // Top-right quadrant: ~50% alpha green preserved via glBlendFuncSeparate.
            struct rgba tr = *image_at(&img, 48, 10);
            expect_ge(tr.a, 120);
            expect_le(tr.a, 136);
            expect_gt(tr.g, 0);
            // Clipped blue rect inside {40,40,16,16}, untouched outside.
            engine_check_px(loc, &img, 48, 48, make_rgba(0, 0, 255, 255), 0);
            engine_check_px(loc, &img, 36, 48, make_rgba(0, 0, 0, 0), 0);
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
            engine_check_px(loc, &img, 10, 10, make_rgba(255, 0, 0, 255), 0);
            engine_check_px(loc, &img, 10, 50, make_rgba(0, 0, 0, 255), 0);
            engine_check_px(loc, &img, 50, 10, make_rgba(0, 0, 0, 255), 0);
            engine_check_px(loc, &img, 50, 50, make_rgba(0, 0, 0, 255), 0);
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

static void t_headless_set_host(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    // Null host steps safely and clears framebuffer to opaque black.
    engine_step();
    locus_cleanup(image_free) struct image blank = engine_capture();
    require(!image_is_nil(blank));
    engine_check_px(test_loc_here(), &blank, 32, 32, rgba_black(), 0);

    // Registered host receives ctx and drives event -> render in order.
    struct headless_host_ctx host = {
        .rect = make_rect(16, 16, 32, 32),
        .fill = make_rgba(220, 80, 40, 255),
    };
    engine_set_host((struct engine_host) {
        .event = headless_host_event,
        .render = headless_host_render,
        .ctx = &host,
    });

    engine_step();
    expect_eq(host.events, 1);
    expect_eq(host.renders, 1);
    expect_eq(host.event_seq, 1);
    expect_eq(host.render_seq, 2);

    locus_cleanup(image_free) struct image drawn = engine_capture();
    require(!image_is_nil(drawn));
    engine_check_px(test_loc_here(), &drawn, 32, 32, host.fill, 0);
    engine_check_px(test_loc_here(), &drawn, 4, 4, rgba_black(), 0);

    // Clearing host stops callbacks and subsequent step clears framebuffer.
    engine_set_host((struct engine_host) {0});
    engine_step();
    expect_eq(host.events, 1);
    expect_eq(host.renders, 1);

    locus_cleanup(image_free) struct image cleared = engine_capture();
    require(!image_is_nil(cleared));
    engine_check_px(test_loc_here(), &cleared, 32, 32, rgba_black(), 0);

    // Re-registering host and closing engine clears host across re-initialization.
    engine_set_host((struct engine_host) {
        .event = headless_host_event,
        .render = headless_host_render,
        .ctx = &host,
    });
    engine_close();

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));
    engine_step();
    expect_eq(host.events, 1);
    expect_eq(host.renders, 1);
    engine_close();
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
            engine_check_px(loc, &img, 5, 5, make_rgba(10, 20, 30, 255), 0);
            engine_check_px(loc, &img, 40, 40, make_rgba(200, 50, 25, 255), 0);
        }

        locus_cleanup(image_free) struct image pimg = render_target_read(prior);
        expect(!image_is_nil(pimg));
        if (!image_is_nil(pimg)) {
            engine_check_px(loc, &pimg, 8, 16, make_rgba(0, 255, 0, 255), 0);
            engine_check_px(loc, &pimg, 24, 16, make_rgba(200, 50, 25, 255), 1);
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
            engine_check_px(test_loc_here(), &img, 10, 10, make_rgba(0, 255, 0, 255), 0);
            engine_check_px(test_loc_here(), &img, 50, 30, make_rgba(0, 0, 0, 255), 0);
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

    engine_check_px(test_loc_here(), &img, 16, 16, c0, 2);
    engine_check_px(test_loc_here(), &img, 48, 16, c1, 2);
    engine_check_px(test_loc_here(), &img, 16, 48, c2, 2);
    engine_check_px(test_loc_here(), &img, 48, 48, rgba_nil(), 0);

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

struct headless_blur_gl_state
{
    GLuint fbo;
    GLint vp[4];
    GLuint tex0;
    GLuint vao;
    GLuint prog;
    bool scissor;
    bool blend;
    bool srgb;
};

static void headless_check_blur_gl_state(
        struct test_loc loc, const struct headless_blur_gl_state *exp)
{
    test_scope_push(loc, "blur gl state");
    GLint got_fbo = 0, got_vp[4] = {0}, got_tex0 = 0, got_vao = 0, got_prog = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &got_fbo);
    glGetIntegerv(GL_VIEWPORT, got_vp);
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 0, &got_tex0);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &got_vao);
    glGetIntegerv(GL_CURRENT_PROGRAM, &got_prog);

    expect_eq((GLuint) got_fbo, exp->fbo);
    expect_eq(got_vp[0], exp->vp[0]);
    expect_eq(got_vp[1], exp->vp[1]);
    expect_eq(got_vp[2], exp->vp[2]);
    expect_eq(got_vp[3], exp->vp[3]);
    expect_eq((GLuint) got_tex0, exp->tex0);
    expect_eq((GLuint) got_vao, exp->vao);
    expect_eq((GLuint) got_prog, exp->prog);
    bool got_scissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    bool got_blend = glIsEnabled(GL_BLEND) == GL_TRUE;
    bool got_srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;
    expect_eq(got_scissor, exp->scissor);
    expect_eq(got_blend, exp->blend);
    expect_eq(got_srgb, exp->srgb);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    test_scope_pop();
}

static void t_headless_render_target_blur(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = true,
    })));

    struct render_target *src = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *dst = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *scratch = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(src);
    require_not_null(dst);
    require_not_null(scratch);

    // Draw a bright white box centered on transparent dark background.
    const struct rgba white = make_rgba(255, 255, 255, 255);
    render_target_begin(src, rgba_nil());
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(24, 24, 16, 16), (struct render_rect_opts) { .fill = white });
    render_layer_pop();
    render_target_end();

    // Set distinctive sentinel GL state before calling blur to verify exact restoration.
    GLuint dummy_tex = 0, dummy_vao = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &dummy_tex);
    glTextureStorage2D(dummy_tex, 1, GL_RGBA8, 2, 2);
    glCreateVertexArrays(1, &dummy_vao);
    GLuint blur_prog = shader_get(shader_blur)->id;

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, src->resolve.fbo);
    const GLint sent_vp[4] = { 3, 5, 29, 31 };
    glViewport(sent_vp[0], sent_vp[1], sent_vp[2], sent_vp[3]);
    glBindTextureUnit(0, dummy_tex);
    glBindVertexArray(dummy_vao);
    glUseProgram(blur_prog);
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glDisable(GL_FRAMEBUFFER_SRGB);

    render_target_blur(dst, src, scratch, 6.0f);
    headless_check_blur_gl_state(test_loc_here(), &(struct headless_blur_gl_state) {
        .fbo = src->resolve.fbo,
        .vp = { sent_vp[0], sent_vp[1], sent_vp[2], sent_vp[3] },
        .tex0 = dummy_tex,
        .vao = dummy_vao,
        .prog = blur_prog,
        .scissor = true,
        .blend = true,
        .srgb = false,
    });

    // Restore clean defaults before readback.
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glBindTextureUnit(0, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glDeleteTextures(1, &dummy_tex);
    glDeleteVertexArrays(1, &dummy_vao);

    locus_cleanup(image_free) struct image blurred = render_target_read(dst);
    require(!image_is_nil(blurred));

    // Center stays bright white; outer halo blurs smoothly in X, Y, and diagonal without dark halos.
    struct rgba center = *image_at(&blurred, 32, 32);
    struct rgba near_x = *image_at(&blurred, 41, 32);
    struct rgba far_x = *image_at(&blurred, 44, 32);
    struct rgba near_y = *image_at(&blurred, 32, 41);
    struct rgba far_y = *image_at(&blurred, 32, 44);
    struct rgba diag = *image_at(&blurred, 41, 41);
    struct rgba corner = *image_at(&blurred, 2, 2);

    expect_gt(center.r, 200);
    expect_gt(center.g, 200);
    expect_gt(center.b, 200);
    expect_gt(center.a, 200);

    expect_gt(near_x.a, 10);
    expect_lt(near_x.a, center.a);
    expect_gt(near_x.a, far_x.a);
    expect_gt(near_y.a, 10);
    expect_lt(near_y.a, center.a);
    expect_gt(near_y.a, far_y.a);
    expect_gt(diag.a, 0);
    expect_lt(diag.a, near_x.a);
    expect_eq(corner.a, 0);

    // Zero dark halo: unpremultiplied RGB in semi-transparent fringes remains white (~255).
    expect_ge(near_x.r, 240);
    expect_ge(near_x.g, 240);
    expect_ge(near_x.b, 240);
    expect_ge(near_y.r, 240);
    expect_ge(diag.r, 230);

    // Radius 0.0 copies src -> dst cleanly without blurring.
    render_target_blur(dst, src, scratch, 0.0f);
    locus_cleanup(image_free) struct image sharp = render_target_read(dst);
    require(!image_is_nil(sharp));
    engine_check_px(test_loc_here(), &sharp, 32, 32, white, 0);
    engine_check_px(test_loc_here(), &sharp, 41, 32, rgba_nil(), 0);
    engine_check_px(test_loc_here(), &sharp, 32, 41, rgba_nil(), 0);

    // In-place blur (dst == src) blurs cleanly using scratch.
    render_target_blur(dst, dst, scratch, 4.0f);
    locus_cleanup(image_free) struct image inplace = render_target_read(dst);
    require(!image_is_nil(inplace));
    expect_gt(image_at(&inplace, 41, 32)->a, 5);
    expect_gt(image_at(&inplace, 32, 41)->a, 5);

    // Half-resolution non-MSAA dst/scratch reading an MSAA source target.
    struct render_target *msaa_src = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
        .samples = 4,
    });
    struct render_target *half_dst = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 32),
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *half_scratch = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 32),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(msaa_src);
    require_not_null(half_dst);
    require_not_null(half_scratch);

    render_target_begin(msaa_src, rgba_nil());
    render_layer ml = render_layer_push(1);
    render_rect(ml, make_rect(24, 24, 16, 16), (struct render_rect_opts) { .fill = white });
    render_layer_pop();
    render_target_end();

    render_target_blur(half_dst, msaa_src, half_scratch, 3.0f);
    locus_cleanup(image_free) struct image half_img = render_target_read(half_dst);
    require(!image_is_nil(half_img));
    expect_gt(image_at(&half_img, 16, 16)->a, 180);
    expect_gt(image_at(&half_img, 21, 16)->a, 5);
    expect_gt(image_at(&half_img, 16, 21)->a, 5);
    expect_eq(image_at(&half_img, 1, 1)->a, 0);

    render_target_free(half_scratch);
    render_target_free(half_dst);
    render_target_free(msaa_src);

    // Strided radius > blur_max_taps (16.0f): step_px > 1.0f spreads across outer fringes.
    render_target_blur(dst, src, scratch, 24.0f);
    locus_cleanup(image_free) struct image wide = render_target_read(dst);
    require(!image_is_nil(wide));
    expect_gt(image_at(&wide, 32, 32)->a, 0);
    expect_gt(image_at(&wide, 52, 32)->a, 0);
    expect_gt(image_at(&wide, 32, 52)->a, 0);

    // Huge finite radius on srgb8 never overflows to NaN/0.
    render_target_blur(dst, src, scratch, 1e25f);
    locus_cleanup(image_free) struct image huge_srgb = render_target_read(dst);
    require(!image_is_nil(huge_srgb));
    expect_gt(image_at(&huge_srgb, 32, 32)->a, 0);
    expect_gt(image_at(&huge_srgb, 32, 32)->r, 0);

    // HDR rgba16f blur (standard radius, 1e25f, and 1e38f) yields finite non-NaN output.
    struct render_target *src16 = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_rgba16f,
    });
    struct render_target *dst16 = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_rgba16f,
    });
    struct render_target *scratch16 = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_rgba16f,
    });
    require_not_null(src16);
    require_not_null(dst16);
    require_not_null(scratch16);

    render_target_begin(src16, rgba_nil());
    render_layer l16 = render_layer_push(1);
    render_rect(l16, make_rect(24, 24, 16, 16), (struct render_rect_opts) { .fill = white });
    render_layer_pop();
    render_target_end();

    render_target_blur(dst16, src16, scratch16, 4.0f);
    locus_cleanup(image_free) struct image hdr_blur = render_target_read(dst16);
    require(!image_is_nil(hdr_blur));
    expect_gt(image_at(&hdr_blur, 32, 32)->a, 180);
    expect_gt(image_at(&hdr_blur, 41, 32)->a, 5);
    expect_ge(image_at(&hdr_blur, 41, 32)->r, 230);

    static const float huge_radii[] = { 1e25f, 1e38f };
    float raw16[64 * 64 * 4] = {0};
    for (size_t ri = 0; ri < array_len(huge_radii); ++ri) {
        test_scope("huge_radius=%.0e", (double) huge_radii[ri]) {
            render_target_blur(dst16, src16, scratch16, huge_radii[ri]);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, dst16->resolve.fbo);
            glReadPixels(0, 0, 64, 64, GL_RGBA, GL_FLOAT, raw16);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);

            for (size_t i = 0; i < array_len(raw16); ++i)
                require(expect(isfinite(raw16[i])));

            locus_cleanup(image_free) struct image huge_hdr = render_target_read(dst16);
            require(!image_is_nil(huge_hdr));
            expect_gt(image_at(&huge_hdr, 32, 32)->a, 0);
            expect_gt(image_at(&huge_hdr, 32, 32)->r, 0);
        }
    }

    render_target_free(scratch16);
    render_target_free(dst16);
    render_target_free(src16);

    render_target_free(scratch);
    render_target_free(dst);
    render_target_free(src);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();

    // Sequential engine_close() -> engine_init_headless() clears cached blur uniform locs.
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    struct render_target *src2 = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 32),
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *dst2 = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 32),
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *scratch2 = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 32),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(src2);
    require_not_null(dst2);
    require_not_null(scratch2);

    render_target_begin(src2, rgba_nil());
    render_layer l2 = render_layer_push(1);
    render_rect(l2, make_rect(12, 12, 8, 8), (struct render_rect_opts) { .fill = white });
    render_layer_pop();
    render_target_end();

    render_target_blur(dst2, src2, scratch2, 3.0f);
    locus_cleanup(image_free) struct image reinit_img = render_target_read(dst2);
    require(!image_is_nil(reinit_img));
    expect_gt(image_at(&reinit_img, 16, 16)->a, 150);
    expect_gt(image_at(&reinit_img, 21, 16)->a, 5);
    expect_gt(image_at(&reinit_img, 16, 21)->a, 5);

    render_target_free(scratch2);
    render_target_free(dst2);
    render_target_free(src2);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case headless_tests[] = {
    test_case(headless_init_and_metrics),
    test_case(headless_step_and_capture),
    test_case(headless_set_host),
    test_case(headless_render_target_readback),
    test_case(headless_render_target_resize),
    test_case(headless_render_target_composite),
    test_case(headless_render_target_srgb_unpremul),
    test_case(headless_render_target_blur),
};
