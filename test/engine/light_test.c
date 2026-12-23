/* light_test.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct render_target *light_make_albedo(struct dim vp, struct rgba fill)
{
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
        .fmt = render_target_fmt_srgb8,
        .samples = 0,
    });
    assert(rt);
    render_target_begin(rt, fill);
    render_target_end();
    return rt;
}

static struct image light_composite_read(
        struct dim vp,
        const struct render_light *rl,
        const struct render_target *albedo,
        struct rgba clear,
        struct render_light_composite_opts opts)
{
    struct render_target *out = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
        .fmt = render_target_fmt_srgb8,
        .samples = 0,
    });
    assert(out);

    render_target_begin(out, clear);
    render_layer l = render_layer_push(1);
    render_light_composite(l, rl, albedo, make_rect(0, 0, vp.w, vp.h), opts);
    render_layer_pop();
    render_target_end();

    struct image img = render_target_read(out);
    render_target_free(out);
    assert(!image_is_nil(img));
    return img;
}

static struct image light_solve_and_read(
        struct dim vp,
        struct render_light *rl,
        const struct render_target *albedo,
        struct render_light_composite_opts opts)
{
    render_light_solve(rl);
    return light_composite_read(vp, rl, albedo, rgba_black(), opts);
}

static uint32_t light_make_alpha_sprite(uint32_t w, uint32_t h, struct rect opaque_box)
{
    locus_cleanup(image_free) struct image img = image_new(w, h);
    assert(!image_is_nil(img));

    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            bool inside = (int64_t) x >= opaque_box.x &&
                          (int64_t) x < opaque_box.x + opaque_box.w &&
                          (int64_t) y >= opaque_box.y &&
                          (int64_t) y < opaque_box.y + opaque_box.h;
            *image_at(&img, x, y) = inside ? rgba_white() : rgba_nil();
        }
    }

    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    assert(tex != 0U);
    return tex;
}


// -----------------------------------------------------------------------------
// tests: tone mapping, radial falloff & cones
// -----------------------------------------------------------------------------

static void t_light_ambient_and_tonemap(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    // 1. Exact 1:1 sRGB preservation below knee (0.80 linear ~ sRGB 231) under 1.0 light.
    const struct rgba swatch = make_rgba(128, 180, 64, 255);
    struct render_target *albedo = light_make_albedo(vp, swatch);

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 128, 128)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_white(), .intensity = 1.0f } },
    });

    locus_cleanup(image_free) struct image exact_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) {0});
    engine_check_px(test_loc_here(), &exact_img, 64, 64, swatch, 1);

    // 2. White albedo (linear 1.0): knee 0.80 -> f(1.0) = 0.90 -> sRGB ~243; knee 1.0 -> 255.
    struct render_target *white_alb = light_make_albedo(vp, rgba_white());
    locus_cleanup(image_free) struct image knee80 = light_composite_read(
            vp, rl, white_alb, rgba_black(),
            (struct render_light_composite_opts) { .shoulder_knee = 0.80f });
    locus_cleanup(image_free) struct image knee100 = light_composite_read(
            vp, rl, white_alb, rgba_black(),
            (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    struct rgba p80 = *image_at(&knee80, 64, 64);
    expect_lt(p80.r, 250);
    expect_gt(p80.r, 235);
    engine_check_px(test_loc_here(), &knee100, 64, 64, rgba_white(), 0);

    // 3. Exposure scaling: 0.5x dims linear light by half.
    locus_cleanup(image_free) struct image exp_half = light_composite_read(
            vp, rl, white_alb, rgba_black(),
            (struct render_light_composite_opts) { .exposure = 0.5f });
    struct rgba phalf = *image_at(&exp_half, 64, 64);
    uint8_t exp_05_srgb = linear_to_srgb_u8(0.5f);
    expect_le(abs((int) phalf.r - (int) exp_05_srgb), 2);

    // 4. Overlapping HDR orange torches preserve hue ratio without channel clipping.
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    struct render_light_src torch = {
        .pos = make_pt(64.0, 64.0),
        .z = 5.0f,
        .radius = 60.0f,
        .center = make_rgba(240, 180, 90, 255),
        .intensity = 1.2f,
    };
    render_light_add(rl, torch);
    render_light_add(rl, torch);

    locus_cleanup(image_free) struct image hdr_img = light_solve_and_read(
            vp, rl, white_alb, (struct render_light_composite_opts) {0});
    struct rgba phdr = *image_at(&hdr_img, 64, 64);
    expect_lt(phdr.r, 255); // Soft shoulder prevents flat 255 clipping
    expect_gt(phdr.r, 230);
    expect_gt(phdr.r, phdr.g);
    expect_gt(phdr.g, phdr.b);

    // 5. Premultiplied alpha preservation on semi-transparent albedo.
    struct render_target *semi_alb = render_target_alloc((struct render_target_opts) {
        .viewport = vp, .fmt = render_target_fmt_srgb8, .samples = 0,
    });
    require_not_null(semi_alb);
    render_target_begin(semi_alb, rgba_nil());
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(0, 0, 128, 128), (struct render_rect_opts) {
        .fill = make_rgba(200, 100, 50, 128),
    });
    render_layer_pop();
    render_target_end();

    render_light_srcs_clear(rl);
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_white(), .intensity = 1.0f } },
    });
    render_light_solve(rl);
    locus_cleanup(image_free) struct image semi_img = light_composite_read(
            vp, rl, semi_alb, rgba_nil(),
            (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &semi_img, 64, 64, make_rgba(200, 100, 50, 128), 3);

    render_light_free(rl);
    render_target_free(albedo);
    render_target_free(white_alb);
    render_target_free(semi_alb);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_point_and_spotlight_falloff(void)
{
    const struct dim vp = make_dim(256, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 256, 128)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });

    // Dual-zone point light at (64, 64): bright core 25 (white->blue), outer halo 55.
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(64.0, 64.0),
        .z = 5.0f,
        .radius = 55.0f,
        .core_radius = 25.0f,
        .falloff = 1.0f,
        .halo_falloff = 1.0f,
        .center = rgba_white(),
        .edge = make_rgba(0, 120, 255, 255),
        .intensity = 1.0f,
    });

    // Spotlight at (192, 64) aiming right (+X, angle=0), half-angle 0.45 rad, soft 0.15 rad.
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(192.0, 64.0),
        .z = 5.0f,
        .radius = 55.0f,
        .angle = 0.0f,
        .spread = 0.45f,
        .cone_soft = 0.15f,
        .falloff = 1.0f,
        .center = make_rgba(0, 230, 0, 255),
        .intensity = 1.0f,
    });

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Dual-zone point: center white, core boundary blue, outer halo dimmer blue, outside black.
    struct rgba p_ctr = *image_at(&img, 64, 64);
    expect_gt(p_ctr.r, 240);
    expect_gt(p_ctr.b, 240);
    struct rgba p_rim = *image_at(&img, 89, 64); // d = 25 (core boundary)
    expect_lt(p_rim.r, 20);
    expect_gt(p_rim.b, 235);
    struct rgba p_halo = *image_at(&img, 104, 64); // d = 40 (halfway in halo [25, 55])
    expect_gt(p_halo.b, 140);
    expect_lt(p_halo.b, p_rim.b);
    engine_check_px(test_loc_here(), &img, 122, 64, rgba_black(), 1);

    // Spotlight cone: along +X lit, perpendicular (+Y) black, behind (-X) black, rim feathered.
    struct rgba c_axis = *image_at(&img, 212, 64); // d = 20 along +X
    expect_gt(c_axis.g, 160);
    engine_check_px(test_loc_here(), &img, 192, 94, rgba_black(), 1);
    engine_check_px(test_loc_here(), &img, 172, 64, rgba_black(), 1);
    // At dx=30, dy=11 -> atan2(11, 30) = 0.351 rad (inside soft band [0.30, 0.45]).
    struct rgba c_edge = *image_at(&img, 222, 75);
    expect_gt(c_edge.g, 20);
    expect_lt(c_edge.g, c_axis.g);

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// tests: wall shadows, penumbras, finite height, glass & bleed
// -----------------------------------------------------------------------------

static void t_light_walls_penumbra_corner_height_glass_bleed(void)
{
    const struct dim vp = make_dim(256, 256);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 256, 256)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });

    // Quadrant 1 (top-left, x in [0,128)): L at (36, 64), radius=60, L-corner at (64, 64).
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(36.0, 64.0),
        .z = 10.0f,
        .radius = 60.0f,
        .source_radius = 8.0f,
        .falloff = 0.5f,
        .center = make_rgba(220, 220, 220, 255),
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 36.0), .b = make_pt(64.0, 64.0),
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 64.0), .b = make_pt(64.0, 92.0),
    });

    // Quadrant 2 (top-right, x in [128,256)): finite-height wall (h=5) vs light z=10 -> L_shadow=d_occ.
    // Light at (164, 64), radius=62, wall at x=184 (d_occ=20) -> shadow ends at x=204.
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(164.0, 64.0),
        .z = 10.0f,
        .radius = 62.0f,
        .source_radius = 2.0f,
        .falloff = 0.5f,
        .center = make_rgba(220, 220, 220, 255),
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(184.0, 34.0), .b = make_pt(184.0, 94.0), .height = 5.0f,
    });

    // Quadrant 3 (bottom-left, x in [0,128)): stained-glass blue pane + translucent 50% barrier.
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(36.0, 184.0),
        .z = 10.0f,
        .radius = 60.0f,
        .source_radius = 3.0f,
        .falloff = 0.5f,
        .center = make_rgba(220, 220, 220, 255),
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 148.0), .b = make_pt(64.0, 184.0),
        .tint = make_rgba(0, 128, 255, 255), .opacity = 1.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 184.0), .b = make_pt(64.0, 220.0),
        .tint = rgba_black(), .opacity = 0.5f,
    });

    // Quadrant 4 (bottom-right, x in [128,256)): wall with bleed = 8.0 at x=184, light at (164, 184).
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(164.0, 184.0),
        .z = 10.0f,
        .radius = 60.0f,
        .falloff = 0.5f,
        .center = make_rgba(220, 220, 220, 255),
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(184.0, 154.0), .b = make_pt(184.0, 214.0), .bleed = 8.0f,
    });

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Q1: lit in front, zero leak straight behind shared corner (64, 64), soft penumbra past (64, 36).
    // Ray from (36, 64) through (64, 36) passes (78, 22). At (78, 25) penumbra is partial; at (78, 20) outside.
    expect_gt(image_at(&img, 54, 64)->r, 150);
    engine_check_px(test_loc_here(), &img, 80, 64, rgba_black(), 1);
    struct rgba pen = *image_at(&img, 78, 25);
    expect_gt(pen.r, 15);
    expect_lt(pen.r, 180);

    // Q2: finite-height wall shadow at x=196 (inside shadow <= 204) is dark; x=212 (past tip) is lit.
    engine_check_px(test_loc_here(), &img, 196, 64, rgba_black(), 2);
    expect_gt(image_at(&img, 212, 64)->r, 80);

    // Q3: blue stained glass transmits B >> G > R; translucent 50% wall dims grey.
    struct rgba glass = *image_at(&img, 80, 166);
    expect_lt(glass.r, 15);
    expect_gt(glass.g, 40);
    expect_gt(glass.b, 110);
    struct rgba semi = *image_at(&img, 80, 200);
    expect_gt(semi.r, 50);
    expect_lt(semi.r, 160);

    // Q4: bleed = 8 lets x=188 (4 past wall 184) stay lit, while x=196 (12 past wall) is shadowed.
    expect_gt(image_at(&img, 188, 184)->r, 120);
    engine_check_px(test_loc_here(), &img, 196, 184, rgba_black(), 1);

    // Hard wall shadow toggle removes soft penumbra at (78, 25) (inside shadow -> 0) and leaves (76, 20) lit.
    render_light_set_quality(rl, (struct render_light_opts) { .hard_wall_shadows = true });
    locus_cleanup(image_free) struct image hard_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&hard_img, 76, 20)->r, 20);
    engine_check_px(test_loc_here(), &hard_img, 78, 25, rgba_black(), 1);
    engine_check_px(test_loc_here(), &hard_img, 80, 64, rgba_black(), 1);

    // Path & poly wall submission helpers.
    render_light_walls_clear(rl);
    render_light_srcs_clear(rl);
    render_light_set_quality(rl, (struct render_light_opts) { .hard_wall_shadows = false });

    locus_cleanup(path_free) struct path wpath = {0};
    path_push(&wpath, make_pt(80.0, 40.0));
    path_push(&wpath, make_pt(80.0, 100.0));
    render_light_wall_path(rl, &wpath, (struct render_light_wall) {0});

    locus_cleanup(poly_free) struct poly wpoly = {0};
    poly_add_rect(&wpoly, 160.0, 140.0, 20.0, 40.0, poly_ring_outer);
    render_light_wall_poly(rl, &wpoly, (struct render_light_wall) {0});

    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(50.0, 70.0), .z = 10.0f, .radius = 80.0f, .center = rgba_white(),
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(130.0, 160.0), .z = 10.0f, .radius = 80.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image pp_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &pp_img, 100, 70, rgba_black(), 1);
    engine_check_px(test_loc_here(), &pp_img, 190, 160, rgba_black(), 1);

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// tests: object height buffer, y-alignment, clearance & overscan
// -----------------------------------------------------------------------------

static void t_light_objects_height_clearance_and_overscan(void)
{
    const struct dim vp = make_dim(256, 256);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 256, 256)),
        .overscan = 32.0f,
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });

    // 1. Asymmetric sprite (opaque in TOP half only) tests Y-down alignment in obj_tex.
    uint32_t top_sprite = light_make_alpha_sprite(16, 16, make_rect(2, 1, 12, 6));
    render_light_obj_tex(
            rl, top_sprite, render_proj_rect(make_rect(72, 40, 16, 16)),
            (struct render_tex_opts) {0}, 8.0f, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(48.0, 48.0), .z = 6.0f, .radius = 65.0f, .center = rgba_white(),
    });

    // 2. obj_poly + mixed-height GL_MAX: tall prop (h=8) shadows short prop (h=2) behind it,
    //    while tall prop top stays lit even when light z=5 < h=8.
    locus_cleanup(poly_free) struct poly tall_p = {0};
    poly_add_rect(&tall_p, 80.0, 140.0, 16.0, 24.0, poly_ring_outer);
    locus_cleanup(poly_free) struct poly short_p = {0};
    poly_add_rect(&short_p, 108.0, 144.0, 14.0, 16.0, poly_ring_outer);
    render_light_obj_poly(rl, &tall_p, 8.0f, 1.0f);
    render_light_obj_poly(rl, &short_p, 2.0f, 1.0f);

    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(56.0, 152.0), .z = 5.0f, .radius = 75.0f, .center = rgba_white(),
    });

    // 3. obj_layer adapter (opaque rect inside an offscreen RGBA render_target).
    struct render_target *layer_rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(256, 256), .fmt = render_target_fmt_srgb8, .samples = 0,
    });
    require_not_null(layer_rt);
    render_target_begin(layer_rt, rgba_nil());
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(180, 40, 16, 16), (struct render_rect_opts) { .fill = rgba_white() });
    render_layer_pop();
    render_target_end();
    render_light_obj_layer(rl, layer_rt, render_proj_nil(), 8.0f, 1.0f);

    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(156.0, 48.0), .z = 6.0f, .radius = 55.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // 1. Top half of sprite (y=41..47) blocks ray -> shadow at (98, 42); bottom half (y=54) -> lit!
    engine_check_px(test_loc_here(), &img, 98, 42, rgba_black(), 2);
    expect_gt(image_at(&img, 98, 54)->r, 40);

    // 2. Tall prop top (88, 152) lit despite z=5 < h=8; shorter prop (115, 152) shadowed by tall prop.
    expect_gt(image_at(&img, 88, 152)->r, 120);
    engine_check_px(test_loc_here(), &img, 115, 152, rgba_black(), 2);

    // 3. obj_layer rect at (180, 40, 16, 16) shadows (200, 48), outside (196, 64) stays lit.
    engine_check_px(test_loc_here(), &img, 200, 48, rgba_black(), 2);
    expect_gt(image_at(&img, 196, 64)->r, 100);

    // 4. Overscan off-screen prop at x=-18..0 casts sun shadow into visible viewport (x=8, y=212).
    render_light_srcs_clear(rl);
    locus_cleanup(poly_free) struct poly off_p = {0};
    poly_add_rect(&off_p, -18.0, 200.0, 14.0, 24.0, poly_ring_outer);
    render_light_obj_poly(rl, &off_p, 10.0f, 1.0f);
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 1.0f,
            .azimuth = 0.0f, // Sunlight travels +X -> shadow cast to +X
            .elevation = 0.45f,
        },
    });

    locus_cleanup(image_free) struct image sun_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &sun_img, 8, 212, rgba_black(), 2);
    expect_gt(image_at(&sun_img, 8, 240)->r, 240);

    // 5. disable_obj_shadows disables object shadows cleanly.
    render_light_set_quality(rl, (struct render_light_opts) { .disable_obj_shadows = true });
    locus_cleanup(image_free) struct image no_obj = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&no_obj, 8, 212)->r, 240);

    // 6. max_march_steps = 1 limits long-range object shadow reach vs max_march_steps = 32.
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_obj_shadows = false, .max_march_steps = 1,
    });
    render_light_objs_clear(rl);
    render_light_srcs_clear(rl);
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });

    locus_cleanup(poly_free) struct poly far_p = {0};
    poly_add_rect(&far_p, 80.0, 120.0, 8.0, 16.0, poly_ring_outer);
    render_light_obj_poly(rl, &far_p, 20.0f, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(40.0, 128.0), .z = 10.0f, .radius = 180.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image step1 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    // Pixel at x=160 is ~72 px away from prop at x=88; 1 coarse step (~8 px) cannot reach it.
    expect_gt(image_at(&step1, 160, 128)->r, 50);

    render_light_set_quality(rl, (struct render_light_opts) { .max_march_steps = 32 });
    locus_cleanup(image_free) struct image step32 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &step32, 160, 128, rgba_black(), 2);

    render_tex_free(top_sprite);
    render_target_free(layer_rt);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// tests: sun, roof_mask, contact AO & caching
// -----------------------------------------------------------------------------

static void t_light_sun_roof_mask_and_ao(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());

    // Roof mask (R8): left half [0, 64) indoors (255), right half [64, 128) outdoors (0).
    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = vp, .fmt = render_target_fmt_r8, .samples = 0,
    });
    require_not_null(roof);
    render_target_begin(roof, rgba_black());
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(0, 0, 64, 128), (struct render_rect_opts) { .fill = rgba_white() });
    render_layer_pop();
    render_target_end();

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 128, 128)),
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = make_rgba(120, 140, 180, 255), .intensity = 1.0f },
            .in = { .color = make_rgba(40, 40, 60, 255), .intensity = 1.0f },
        },
        .roof_mask = roof,
        .sun = {
            .on = true,
            .color = make_rgba(220, 200, 160, 255),
            .intensity = 0.8f,
            .azimuth = 0.0f,
            .elevation = 0.78f,
        },
        .ao = {
            .radius = 16.0f,
            .strength = 0.6f,
        },
    });

    // Wall in outdoors at x=96 and tall prop indoors at (32, 64) to test contact AO.
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(96.0, 20.0), .b = make_pt(96.0, 50.0), .height = 10.0f,
    });
    locus_cleanup(poly_free) struct poly pillar = {0};
    poly_add_rect(&pillar, 20.0, 80.0, 16.0, 16.0, poly_ring_outer);
    render_light_obj_poly(rl, &pillar, 20.0f, 1.0f);

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Indoors (32, 32): sun blocked, receives ambient_in (~40, 40, 60).
    engine_check_px(test_loc_here(), &img, 32, 32, make_rgba(40, 40, 60, 255), 3);

    // Indoors contact AO right next to pillar (38, 88) is darker than open indoor floor (32, 32).
    struct rgba ao_near = *image_at(&img, 38, 88);
    struct rgba ao_far = *image_at(&img, 32, 32);
    expect_lt(ao_near.b, ao_far.b);

    // Outdoors open (80, 96): sun + ambient_out, bright; behind sun wall (100, 35): ambient_out only.
    expect_gt(image_at(&img, 80, 96)->r, 220);
    struct rgba sun_shad = *image_at(&img, 100, 35);
    expect_lt(sun_shad.r, 120); // Wall AO + blocked sun

    // disable_contact_ao restores indoor pixel next to pillar to unoccluded ambient_in.
    render_light_set_quality(rl, (struct render_light_opts) { .disable_contact_ao = true });
    locus_cleanup(image_free) struct image no_ao = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &no_ao, 38, 88, make_rgba(40, 40, 60, 255), 3);

    render_light_free(rl);
    render_target_free(roof);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_caching_resize_scale_and_edge_inputs(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 128, 128)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    struct render_light_src s1 = {
        .pos = make_pt(32.0, 64.0), .z = 8.0f, .radius = 50.0f,
        .center = make_rgba(200, 80, 40, 255),
    };
    struct render_light_src d1 = {
        .pos = make_pt(80.0, 64.0), .z = 8.0f, .radius = 50.0f,
        .center = make_rgba(40, 120, 220, 255),
    };

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(20, 20, 20, 255), .intensity = 1.0f } },
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(56.0, 32.0), .b = make_pt(56.0, 96.0),
    });
    render_light_add(rl, s1);

    // 1. Fresh solve with static only -> dyn_add -> dyn_clear restores static -> matches fresh static+dyn.
    locus_cleanup(image_free) struct image static_only = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) {0});
    expect_eq(rl->static_lm.tex, 0U); // Lazy static_lightmap not allocated until dyn light added

    render_light_dyn_add(rl, d1);
    locus_cleanup(image_free) struct image with_dyn = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) {0});
    expect_ne(rl->static_lm.tex, 0U);
    expect_gt(image_at(&with_dyn, 80, 64)->b, image_at(&static_only, 80, 64)->b + 100);

    // No-op solve preserves exact image.
    render_light_solve(rl);
    locus_cleanup(image_free) struct image noop_img = light_composite_read(
            vp, rl, albedo, rgba_black(), (struct render_light_composite_opts) {0});
    expect_mem_eq(with_dyn.px, noop_img.px, (size_t) vp.w * vp.h * sizeof(struct rgba));

    // dyn_clear restores exact static-only pixels.
    render_light_dyn_clear(rl);
    locus_cleanup(image_free) struct image restored = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) {0});
    expect_mem_eq(static_only.px, restored.px, (size_t) vp.w * vp.h * sizeof(struct rgba));

    // Compare cached dyn against fresh solve where both lights are static.
    render_light_add(rl, d1);
    locus_cleanup(image_free) struct image both_static = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) {0});
    expect_mem_eq(with_dyn.px, both_static.px, (size_t) vp.w * vp.h * sizeof(struct rgba));

    // 2. Half-scale quality + resize + large 2^31 world coordinates.
    render_light_set_quality(rl, (struct render_light_opts) { .scale = 0.5f, .disable_contact_ao = true });
    expect_eq(rl->vp.light.w, 64);
    expect_eq(rl->vp.light.h, 64);
    locus_cleanup(image_free) struct image half_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) {0});
    expect_gt(image_at(&half_img, 32, 64)->r, 150);

    unit big_x = 1LL << 30;
    unit big_y = 1LL << 30;
    render_light_clear(rl);
    render_light_resize(rl, vp, render_proj_rect(make_rect(big_x, big_y, 128, 128)));
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt((double) big_x + 64.0, (double) big_y + 64.0),
        .z = 8.0f, .radius = 40.0f, .center = rgba_white(),
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt((double) big_x + 80.0, (double) big_y + 32.0),
        .b = make_pt((double) big_x + 80.0, (double) big_y + 96.0),
    });
    locus_cleanup(image_free) struct image big_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&big_img, 64, 64)->r, 200);
    engine_check_px(test_loc_here(), &big_img, 90, 64, rgba_black(), 1);

    // 3. Non-finite & degenerate inputs do not crash or poison GPU state.
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(NAN, 0.0), .b = make_pt(10.0, 10.0),
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(10.0, 10.0), .b = make_pt(10.0, 10.0), .height = NAN,
    });
    render_light_wall_path(rl, nullptr, (struct render_light_wall) {0});
    render_light_wall_poly(rl, nullptr, (struct render_light_wall) {0});
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(INFINITY, 0.0), .radius = 50.0f, .center = rgba_white(),
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(64.0, 64.0), .radius = -5.0f, .center = rgba_white(),
    });
    render_light_dyn_add(rl, (struct render_light_src) {
        .pos = make_pt((double) big_x + 32.0, (double) big_y + 32.0),
        .z = NAN, .radius = 30.0f, .source_radius = NAN, .falloff = NAN,
        .halo_falloff = INFINITY, .angle = NAN, .spread = NAN, .cone_soft = NAN,
        .center = rgba_white(), .intensity = NAN,
    });
    render_light_obj_poly(rl, nullptr, 10.0f, 1.0f);
    render_light_solve(rl);

    render_light_free(nullptr);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static uint32_t light_make_alpha_fringe_sprite(
        uint32_t w, uint32_t h, struct rect opaque_box, uint8_t bg_alpha)
{
    locus_cleanup(image_free) struct image img = image_new(w, h);
    assert(!image_is_nil(img));

    const struct rgba faint = make_rgba(255, 255, 255, bg_alpha);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            bool inside = (int64_t) x >= opaque_box.x &&
                          (int64_t) x < opaque_box.x + opaque_box.w &&
                          (int64_t) y >= opaque_box.y &&
                          (int64_t) y < opaque_box.y + opaque_box.h;
            *image_at(&img, x, y) = inside ? rgba_white() : faint;
        }
    }

    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    assert(tex != 0U);
    return tex;
}


// -----------------------------------------------------------------------------
// tests: regression guards, long-range march, resize & obj_tex transforms
// -----------------------------------------------------------------------------

static void t_light_regression_guards_and_hdr_overflow(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 128, 128)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    // 1. Overhead sun (sun_elevation = pi/2) must stay positive (no inverted full-map shadow).
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 1.0f,
            .azimuth = 0.0f,
            .elevation = f32_pi * 0.5f,
        },
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(40.0, 20.0), .b = make_pt(40.0, 108.0), .height = 8.0f,
    });
    locus_cleanup(poly_free) struct poly sun_obj = {0};
    poly_add_rect(&sun_obj, 80.0, 40.0, 16.0, 48.0, poly_ring_outer);
    render_light_obj_poly(rl, &sun_obj, 8.0f, 1.0f);

    locus_cleanup(image_free) struct image overhead_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &overhead_img, 20, 64, rgba_white(), 1);
    engine_check_px(test_loc_here(), &overhead_img, 60, 64, rgba_white(), 1);
    engine_check_px(test_loc_here(), &overhead_img, 112, 64, rgba_white(), 1);

    // 2. wall.bleed >= d must not extrapolate bogus shadows from behind the light.
    render_light_clear(rl);
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(64.0, 64.0), .z = 10.0f, .radius = 80.0f, .center = rgba_white(),
    });
    // From P=(72, 64), d=8 <= bleed=10 while endpoint (58, 60) sits behind L=(64, 64).
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(58.0, 60.0), .b = make_pt(70.0, 68.0), .bleed = 10.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(80.0, 32.0), .b = make_pt(80.0, 96.0), .bleed = 10.0f,
    });

    locus_cleanup(image_free) struct image bleed_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&bleed_img, 72, 64)->r, 200);
    expect_gt(image_at(&bleed_img, 84, 64)->r, 120);
    engine_check_px(test_loc_here(), &bleed_img, 96, 64, rgba_black(), 1);

    // 3. RGBA16F HDR overflow (Inf) and huge exposure must tone-map to finite bright pixels (zero NaN/black).
    render_light_clear(rl);
    struct render_light_src over_src = {
        .pos = make_pt(64.0, 64.0), .z = 10.0f, .radius = 60.0f,
        .center = rgba_white(), .intensity = 40000.0f,
    };
    render_light_add(rl, over_src);
    render_light_add(rl, over_src);

    locus_cleanup(image_free) struct image inf_soft = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) {
                .exposure = 100.0f, .shoulder_knee = 0.80f,
            });
    engine_check_px(test_loc_here(), &inf_soft, 64, 64, rgba_white(), 4);

    locus_cleanup(image_free) struct image inf_raw = light_composite_read(
            vp, rl, albedo, rgba_black(),
            (struct render_light_composite_opts) { .exposure = 100.0f, .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &inf_raw, 64, 64, rgba_white(), 4);

    // 4. Off-screen lights outside world_area are culled; overlapping lights are packed.
    render_light_clear(rl);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(-100.0, 64.0), .radius = 40.0f, .center = rgba_white(),
    });
    render_light_solve(rl);
    expect_eq(rl->gpu.static_cnt, 0U);

    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(-20.0, 64.0), .radius = 40.0f, .center = rgba_white(),
    });
    render_light_solve(rl);
    expect_eq(rl->gpu.static_cnt, 1U);

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_long_range_march_and_resize_and_quality(void)
{
    // 1. Long-range tall object shadow (> 260 px from caster) at default max_march_steps=32:
    //    must cast a continuous shadow with zero comb/fringe cutoff.
    const struct dim long_vp = make_dim(512, 256);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = long_vp, .no_msaa = true,
    })));

    struct render_target *long_alb = light_make_albedo(long_vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = long_vp,
        .world_area = render_proj_rect(make_rect(0, 0, 512, 256)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    locus_cleanup(poly_free) struct poly pillar = {0};
    poly_add_rect(&pillar, 80.0, 120.0, 8.0, 16.0, poly_ring_outer);
    render_light_obj_poly(rl, &pillar, 10.0f, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(40.0, 128.0), .z = 5.0f, .radius = 450.0f,
        .falloff = 0.25f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image long_img = light_solve_and_read(
            long_vp, rl, long_alb, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    for (uint32_t x = 96; x <= 450; x += 4) {
        for (uint32_t y = 124; y <= 132; y += 2)
            engine_check_px(test_loc_here(), &long_img, x, y, rgba_black(), 2);
    }
    expect_gt(image_at(&long_img, 200, 48)->r, 120);
    expect_gt(image_at(&long_img, 400, 24)->r, 80);

    // 2. Overscan/viewport dimension clamping against GL_MAX_TEXTURE_SIZE without overflow.
    struct render_light dim_probe = {
        .opts = light_sanitize_opts((struct render_light_opts) {
            .viewport = make_dim(INT32_MAX, INT32_MAX),
            .world_area = render_proj_rect(make_rect(0, 0, 128, 128)),
            .scale = 2.0f,
            .overscan = 1e30f,
        }),
    };
    light_gl_compute_dims(&dim_probe);
    expect_gt(dim_probe.vp.light.w, 0);
    expect_le(dim_probe.vp.light.w, INT32_MAX);
    expect_gt(dim_probe.vp.height.w, 0);
    expect_le(dim_probe.vp.height.w, INT32_MAX);
    expect(f64_all_finite(dim_probe.pad_rect.x, dim_probe.pad_rect.y,
                          dim_probe.pad_rect.w, dim_probe.pad_rect.h));

    // 3. render_light_resize() changes viewport dimensions cleanly, and
    //    render_light_set_quality() toggling disable_obj_shadows true -> false rebuilds mips.
    const struct dim new_vp = make_dim(256, 160);
    struct render_target *new_alb = light_make_albedo(new_vp, rgba_white());
    render_light_free(rl);
    rl = render_light_alloc((struct render_light_opts) {
        .viewport = make_dim(128, 128),
        .world_area = render_proj_rect(make_rect(0, 0, 128, 128)),
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    render_light_resize(rl, new_vp, render_proj_rect(make_rect(0, 0, 256, 160)));
    expect_eq(rl->vp.light.w, 256);
    expect_eq(rl->vp.light.h, 160);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    locus_cleanup(poly_free) struct poly box = {0};
    poly_add_rect(&box, 80.0, 64.0, 16.0, 32.0, poly_ring_outer);
    render_light_obj_poly(rl, &box, 10.0f, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(56.0, 80.0), .z = 5.0f, .radius = 80.0f, .center = rgba_white(),
    });

    // While disable_obj_shadows=true, (108, 80) behind box stays lit.
    locus_cleanup(image_free) struct image off_img = light_solve_and_read(
            new_vp, rl, new_alb, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&off_img, 108, 80)->r, 80);

    // Toggling disable_obj_shadows true -> false without re-stamping triggers mip build + shadow.
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_obj_shadows = false, .disable_contact_ao = true,
    });
    locus_cleanup(image_free) struct image on_img = light_solve_and_read(
            new_vp, rl, new_alb, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &on_img, 108, 80, rgba_black(), 2);

    // Non-finite float32 relative coordinates are rejected cleanly without GPU errors.
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(1e40, 0.0), .b = make_pt(1e40, 20.0),
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(1e40, 0.0), .radius = 50.0f, .center = rgba_white(),
    });
    locus_cleanup(poly_free) struct poly huge_p = {0};
    poly_add_rect(&huge_p, 1e40, 0.0, 10.0, 10.0, poly_ring_outer);
    render_light_obj_poly(rl, &huge_p, 10.0f, 1.0f);
    render_light_solve(rl);

    render_light_free(rl);
    render_target_free(new_alb);
    render_target_free(long_alb);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_obj_tex_transforms_alpha_cut_and_opacity(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 128, 128)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    // Top-half opaque sprite with faint alpha=25 (< alpha_cut=0.2) in bottom half.
    uint32_t top_spr = light_make_alpha_fringe_sprite(16, 16, make_rect(0, 0, 16, 7), 25);
    // Left-half opaque sprite with faint alpha=25 in right half.
    uint32_t left_spr = light_make_alpha_fringe_sprite(16, 16, make_rect(0, 0, 7, 16), 25);

    // 1. angle = +pi/2 rotates top opaque half -> right side; alpha=25 half -> left side (discarded).
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    render_light_obj_tex(rl, top_spr, render_proj_rect(make_rect(48, 48, 16, 16)),
            (struct render_tex_opts) { .angle = f32_pi * 0.5f }, 10.0f, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(56.0, 24.0), .z = 5.0f, .radius = 70.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image rot_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &rot_img, 60, 74, rgba_black(), 2);
    expect_gt(image_at(&rot_img, 52, 74)->r, 80);

    // 2. flip_y flips top opaque half -> bottom; alpha_cut discards faint top half.
    render_light_objs_clear(rl);
    render_light_srcs_clear(rl);
    render_light_obj_tex(rl, top_spr, render_proj_rect(make_rect(48, 48, 16, 16)),
            (struct render_tex_opts) { .flip_y = true }, 10.0f, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(24.0, 56.0), .z = 5.0f, .radius = 70.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image fy_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &fy_img, 74, 60, rgba_black(), 2);
    expect_gt(image_at(&fy_img, 74, 52)->r, 80);

    // 3. flip_x flips left opaque half -> right; light above casts shadow below right half only.
    render_light_objs_clear(rl);
    render_light_srcs_clear(rl);
    render_light_obj_tex(rl, left_spr, render_proj_rect(make_rect(48, 48, 16, 16)),
            (struct render_tex_opts) { .flip_x = true }, 10.0f, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(56.0, 24.0), .z = 5.0f, .radius = 70.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image fx_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &fx_img, 60, 74, rgba_black(), 2);
    expect_gt(image_at(&fx_img, 52, 74)->r, 80);

    // 4. opacity = 0.0f stamps zero shadow opacity -> pixels behind remain brightly lit.
    render_light_objs_clear(rl);
    render_light_srcs_clear(rl);
    render_light_obj_tex(rl, top_spr, render_proj_rect(make_rect(48, 48, 16, 16)),
            (struct render_tex_opts) {0}, 10.0f, 0.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(24.0, 56.0), .z = 5.0f, .radius = 70.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image op0_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&op0_img, 74, 52)->r, 80);

    render_tex_free(top_spr);
    render_tex_free(left_spr);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_non_gl_stub(void)
{
    engine_test_begin();

    struct render_target *albedo = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(albedo);

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = make_dim(128, 128),
        .world_area = render_proj_rect(make_rect(0, 0, 64, 64)),
    });
    require_not_null(rl);
    expect_ne(render_light_tex(rl), 0U);
    expect_eq(rl->vp.light.w, 128);
    expect_eq(rl->vp.light.h, 128);

    render_light_resize(rl, make_dim(256, 128), render_proj_rect(make_rect(0, 0, 64, 32)));
    expect_eq(rl->vp.light.w, 256);
    expect_eq(rl->vp.light.h, 128);

    render_light_set_quality(rl, (struct render_light_opts) { .scale = 0.5f });
    expect_eq(rl->vp.light.w, 128);
    expect_eq(rl->vp.light.h, 64);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_white(), .intensity = 1.0f } },
        .sun = { .on = true, .color = rgba_white() },
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(10.0, 10.0), .b = make_pt(30.0, 10.0),
    });

    locus_cleanup(poly_free) struct poly box = {0};
    poly_add_rect(&box, 20.0, 15.0, 8.0, 8.0, poly_ring_outer);
    render_light_obj_poly(rl, &box, 2.0f, 1.0f);
    render_light_obj_layer(rl, albedo, render_proj_nil(), 1.5f, 1.0f);

    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(20.0, 12.0), .radius = 25.0f, .center = rgba_white(),
    });
    render_light_dyn_clear(rl);
    render_light_dyn_add(rl, (struct render_light_src) {
        .pos = make_pt(40.0, 20.0), .radius = 15.0f, .center = rgba_white(),
    });

    render_light_solve(rl);
    expect(!rl->dirty.walls);
    expect(!rl->dirty.ao);
    expect(!rl->dirty.static_pass);
    expect(!rl->dirty.final_pass);
    expect(rl->cache.static_valid);

    render_light_dyn_clear(rl);
    render_light_solve(rl);
    expect(rl->cache.lightmap_is_static);

    render_layer l = render_layer_push(1);
    render_light_composite(l, rl, albedo, make_rect(0, 0, 128, 64),
            (struct render_light_composite_opts) {0});
    const struct render_layer_buf *buf = &render_active_pass()->buf[l];
    require(expect_eq(buf->cmds.len, 1U));
    expect_eq(buf->cmds.v[0].kind, render_cmd_quad_prim);
    render_layer_pop();

    render_light_free(rl);
    render_light_free(nullptr);
    render_target_free(albedo);
    engine_test_end();
}


static uint32_t light_make_solid_tex(struct rgba col)
{
    locus_cleanup(image_free) struct image img = image_new(4, 4);
    assert(!image_is_nil(img));
    for (uint32_t y = 0; y < 4; ++y)
        for (uint32_t x = 0; x < 4; ++x)
            *image_at(&img, x, y) = col;
    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    assert(tex != 0U);
    return tex;
}

static uint32_t light_make_quad_cookie_tex(void)
{
    // 32x32 cookie atlas with 4 colored quadrants and a dark 4x4 center hole in the top-left tile.
    locus_cleanup(image_free) struct image img = image_new(32, 32);
    assert(!image_is_nil(img));
    for (uint32_t y = 0; y < 32; ++y) {
        for (uint32_t x = 0; x < 32; ++x) {
            struct rgba c = rgba_black();
            if (x < 16 && y < 16) {
                bool hole = (x >= 6 && x < 10 && y >= 6 && y < 10);
                c = hole ? rgba_black() : ((x >= 8) ? make_rgba(255, 0, 0, 255) : make_rgba(0, 255, 0, 255));
            }
            else if (x >= 16 && y < 16) {
                c = make_rgba(0, 0, 255, 255);
            }
            else if (x < 16 && y >= 16) {
                c = make_rgba(255, 255, 0, 255);
            }
            else {
                c = make_rgba(255, 0, 255, 255);
            }
            *image_at(&img, x, y) = c;
        }
    }
    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    assert(tex != 0U);
    return tex;
}

static void t_light_cookie_modulation(void)
{
    const struct dim vp = make_dim(256, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 256, 128)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    uint32_t cookie = light_make_quad_cookie_tex();
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });

    // Left light (64, 64): sub-UV top-left tile (dark center at d==0, green left, red right),
    // blocked on +X at x=84 by an opaque wall.
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(84.0, 20.0), .b = make_pt(84.0, 108.0),
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(64.0, 64.0),
        .z = 8.0f,
        .radius = 40.0f,
        .falloff = 0.25f,
        .center = rgba_white(),
        .cookie = { .tex = cookie, .uv = make_uv(0.0f, 0.0f, 0.5f, 0.5f) },
    });

    // Right light (192, 64): same sub-UV rotated by angle = +pi/2 -> green rotates to -Y (top),
    // red rotates to +Y (bottom).
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(192.0, 64.0),
        .z = 8.0f,
        .radius = 40.0f,
        .angle = f32_pi * 0.5f,
        .falloff = 0.25f,
        .center = rgba_white(),
        .cookie = { .tex = cookie, .uv = make_uv(0.0f, 0.0f, 0.5f, 0.5f) },
    });

    // Non-finite cookie UVs are rejected cleanly without GPU errors.
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(128.0, 64.0),
        .radius = 20.0f,
        .center = rgba_white(),
        .cookie = { .tex = cookie, .uv = make_uv(NAN, 0.0f, 1.0f, 1.0f) },
    });
    expect_eq(rl->statics.len, 2U);

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Dark-center cookie stays black right at d == 0!
    engine_check_px(test_loc_here(), &img, 64, 64, rgba_black(), 1);
    // Left half (x=36, y=64) is green; right half in front of wall (x=78) is red; behind wall (x=90) is black.
    struct rgba l_green = *image_at(&img, 36, 64);
    expect_gt(l_green.g, 150);
    expect_lt(l_green.r, 10);
    struct rgba l_red = *image_at(&img, 78, 64);
    expect_gt(l_red.r, 150);
    expect_lt(l_red.g, 10);
    engine_check_px(test_loc_here(), &img, 90, 64, rgba_black(), 1);
    // Outside radius is black.
    engine_check_px(test_loc_here(), &img, 20, 64, rgba_black(), 1);

    // Rotated by +pi/2: local -X (green) maps to -Y (above center), local +X (red) maps to +Y (below center).
    struct rgba r_top = *image_at(&img, 192, 36);
    expect_gt(r_top.g, 150);
    expect_lt(r_top.r, 10);
    struct rgba r_bot = *image_at(&img, 192, 92);
    expect_gt(r_bot.r, 150);
    expect_lt(r_bot.g, 10);

    // Sub-UV bottom-right tile (magenta: R>150, B>150, G<10).
    render_light_srcs_clear(rl);
    render_light_walls_clear(rl);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(64.0, 64.0),
        .z = 8.0f,
        .radius = 30.0f,
        .center = rgba_white(),
        .cookie = { .tex = cookie, .uv = make_uv(0.5f, 0.5f, 1.0f, 1.0f) },
    });
    locus_cleanup(image_free) struct image mag = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    struct rgba pm = *image_at(&mag, 64, 64);
    expect_gt(pm.r, 200);
    expect_lt(pm.g, 10);
    expect_gt(pm.b, 200);

    render_tex_free(cookie);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_multi_cookie_sorting(void)
{
    const struct dim vp = make_dim(256, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 256, 128)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });

    // Create 10 unique cookie textures (> 8) with distinct colors, plus untextured (tex == 0).
    constexpr size_t n_cookies = 10;
    uint32_t texs[n_cookies] = {0};
    struct rgba cols[n_cookies] = {0};
    for (size_t i = 0; i < n_cookies; ++i) {
        cols[i] = make_rgba(
                (uint8_t) (80 + ((i * 37) % 170)),
                (uint8_t) (80 + ((i * 73) % 170)),
                (uint8_t) (80 + ((i * 113) % 170)), 255);
        texs[i] = light_make_solid_tex(cols[i]);
    }

    // Submit statics in reverse texture order interleaved with untextured lights.
    for (size_t i = 0; i < n_cookies; ++i) {
        size_t idx = n_cookies - 1 - i;
        double cx = 16.5 + (double) idx * 24.0;
        render_light_add(rl, (struct render_light_src) {
            .pos = make_pt(cx, 32.5),
            .z = 8.0f,
            .radius = 10.0f,
            .center = rgba_white(),
            .cookie = { .tex = texs[idx] },
        });
    }
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(64.5, 64.5),
        .z = 8.0f,
        .radius = 10.0f,
        .center = rgba_white(),
    });

    // Verify static lights are sorted by cookie.tex ascending (0 first) while caching works.
    locus_cleanup(image_free) struct image static_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_eq(rl->gpu.static_cnt, (uint32_t) (n_cookies + 1));
    expect_eq(rl->gpu.light_cookie_tex.v[0], 0U);
    for (uint32_t i = 1; i < rl->gpu.static_cnt; ++i)
        expect_le(rl->gpu.light_cookie_tex.v[i - 1], rl->gpu.light_cookie_tex.v[i]);

    // Add 10 dynamic cookie lights + 1 untextured dynamic light in reverse order.
    for (size_t i = 0; i < n_cookies; ++i) {
        size_t idx = n_cookies - 1 - i;
        double cx = 16.5 + (double) idx * 24.0;
        render_light_dyn_add(rl, (struct render_light_src) {
            .pos = make_pt(cx, 96.5),
            .z = 8.0f,
            .radius = 10.0f,
            .center = rgba_white(),
            .cookie = { .tex = texs[idx] },
        });
    }
    render_light_dyn_add(rl, (struct render_light_src) {
        .pos = make_pt(192.5, 64.5),
        .z = 8.0f,
        .radius = 10.0f,
        .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image both_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_eq(rl->gpu.dyn_cnt, (uint32_t) (n_cookies + 1));
    expect_eq(rl->gpu.light_cookie_tex.v[rl->gpu.static_cnt], 0U);
    for (uint32_t i = rl->gpu.static_cnt + 1; i < rl->gpu.lights.len; ++i)
        expect_le(rl->gpu.light_cookie_tex.v[i - 1], rl->gpu.light_cookie_tex.v[i]);

    for (size_t i = 0; i < n_cookies; ++i) {
        uint32_t px = (uint32_t) (16 + i * 24);
        engine_check_px(test_loc_here(), &both_img, px, 32, cols[i], 3);
        engine_check_px(test_loc_here(), &both_img, px, 96, cols[i], 3);
    }
    engine_check_px(test_loc_here(), &both_img, 64, 64, rgba_white(), 1);
    engine_check_px(test_loc_here(), &both_img, 192, 64, rgba_white(), 1);

    // Clearing dynamics restores exact static image.
    render_light_dyn_clear(rl);
    locus_cleanup(image_free) struct image restored = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_mem_eq(static_img.px, restored.px, (size_t) vp.w * vp.h * sizeof(struct rgba));

    for (size_t i = 0; i < n_cookies; ++i)
        render_tex_free(texs[i]);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_subpixel_proj_and_resize(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64), .fmt = render_target_fmt_r8, .samples = 0,
    });
    require_not_null(roof);
    render_target_begin(roof, rgba_white());
    render_target_end();

    const struct render_proj world = make_render_proj(10.5, 20.25, 64.5, 64.5);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = world,
        .overscan = 8.0f,
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    // 1. Getters: height_viewport and absolute pad_area.
    struct dim hv = render_light_height_viewport(rl);
    struct render_proj pa = render_light_pad_area(rl);
    expect_gt(hv.w, vp.w);
    expect_gt(hv.h, vp.h);
    expect_lt(pa.x, world.x);
    expect_lt(pa.y, world.y);
    expect_gt(pa.w, world.w);
    expect_gt(pa.h, world.h);
    expect_near(pa.x + pa.w * 0.5, world.x + world.w * 0.5, 1e-9);
    expect_near(pa.y + pa.h * 0.5, world.y + world.h * 0.5, 1e-9);

    // 2. Fractional roof_area, obj_tex, and obj_layer.
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = make_rgba(200, 200, 200, 255), .intensity = 1.0f },
            .in = { .color = make_rgba(40, 40, 40, 255), .intensity = 1.0f },
        },
        .roof_mask = roof,
        .roof_area = make_render_proj(10.5, 20.25, 32.25, 64.5),
    });

    uint32_t solid_spr = light_make_solid_tex(rgba_white());
    render_light_obj_tex(rl, solid_spr, make_render_proj(48.5, 44.25, 8.5, 16.5),
            (struct render_tex_opts) {0}, 12.0f, 1.0f);

    struct render_target *layer_rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 32), .fmt = render_target_fmt_srgb8, .samples = 0,
    });
    require_not_null(layer_rt);
    render_target_begin(layer_rt, rgba_white());
    render_target_end();
    render_light_obj_layer(rl, layer_rt, make_render_proj(48.5, 68.25, 8.5, 12.5), 12.0f, 1.0f);

    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(40.5, 52.5), .z = 6.0f, .radius = 40.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    // Left half [0, 64 px) outside light radius is under roof (ambient_in ~40),
    // right half open (ambient_out ~200) except behind obj_tex and obj_layer shadows (~200).
    expect_lt(image_at(&img, 4, 4)->r, 60);
    expect_gt(image_at(&img, 124, 4)->r, 180);
    engine_check_px(test_loc_here(), &img, 104, 64, make_rgba(200, 200, 200, 255), 4);
    engine_check_px(test_loc_here(), &img, 102, 122, make_rgba(200, 200, 200, 255), 4);

    // 3. No-op resize and 1-ULP pan drift on w/h never reallocate FBOs.
    GLuint prev_h = rl->height.tex;
    GLuint prev_a = rl->accum.tex;
    render_light_resize(rl, vp, world);
    expect(!rl->dirty.static_pass);
    expect_eq(rl->height.tex, prev_h);
    expect_eq(rl->accum.tex, prev_a);

    struct render_proj panned = make_render_proj(15.25, 25.5, world.w + 1e-12, world.h - 1e-12);
    render_light_resize(rl, vp, panned);
    expect_eq(rl->height.tex, prev_h);
    expect_eq(rl->accum.tex, prev_a);

    // 4. 0.5-unit pan at large origin (1LL << 30) triggers resize without FBO reallocation,
    //    while 1e-10 sub-ULP pan at 1LL << 30 stays a no-op.
    struct render_proj far_world = make_render_proj(
            (double) (1LL << 30), (double) (1LL << 30), 64.0, 64.0);
    render_light_resize(rl, vp, far_world);
    GLuint far_h = rl->height.tex;
    GLuint far_a = rl->accum.tex;
    rl->dirty.static_pass = false;

    render_light_resize(rl, vp, make_render_proj(
            far_world.x + 1e-10, far_world.y, far_world.w, far_world.h));
    expect(!rl->dirty.static_pass);

    render_light_resize(rl, vp, make_render_proj(
            far_world.x + 0.5, far_world.y, far_world.w, far_world.h));
    expect(rl->dirty.static_pass);
    expect_eq(rl->height.tex, far_h);
    expect_eq(rl->accum.tex, far_a);

    // 5. Sub-unit zoom (1e-10 -> 1e-9) triggers dimension change & FBO realloc.
    struct render_proj tiny = make_render_proj(0.0, 0.0, 1e-10, 1e-10);
    render_light_resize(rl, vp, tiny);
    expect(rl->vp.height.w == vp.w || rl->vp.height.w > vp.w);
    rl->dirty.static_pass = false;
    render_light_resize(rl, vp, make_render_proj(0.0, 0.0, 1e-9, 1e-9));
    expect(rl->dirty.static_pass);

    // 6. Zero overscan skips pad computation cleanly, and -0.0f ambient normalizes to +0.0f.
    expect_eq(light_sanitize_amb_intensity(-0.0f), 0.0f);
    expect(!signbit(light_sanitize_amb_intensity(-0.0f)));

    render_light_set_quality(rl, (struct render_light_opts) { .overscan = 0.0f });
    expect_eq(render_light_height_viewport(rl).w, vp.w);
    expect_eq(render_light_height_viewport(rl).h, vp.h);

    render_tex_free(solid_spr);
    render_target_free(layer_rt);
    render_target_free(roof);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cookie_mipmapped_and_edges(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    // 64x64 mipmapped cookie (linear + full mip chain) with bright red left, green right,
    // and white outer border frame. Minified onto radius=12 -> exercises textureGrad mip selection.
    locus_cleanup(image_free) struct image cimg = image_new(64, 64);
    require(!image_is_nil(cimg));
    for (uint32_t y = 0; y < 64; ++y) {
        for (uint32_t x = 0; x < 64; ++x) {
            bool border = (x < 4 || x >= 60 || y < 4 || y >= 60);
            *image_at(&cimg, x, y) = border
                ? rgba_white()
                : ((x < 32) ? make_rgba(255, 0, 0, 255) : make_rgba(0, 255, 0, 255));
        }
    }
    uint32_t mip_cookie = render_tex_alloc(&cimg, (struct render_tex_alloc_opts) {
        .filter = render_filter_linear,
        .no_mipmaps = false,
    });
    require(mip_cookie != 0U);

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 128, 128)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });

    // Rotated by pi/4: local -X (red) points (-1, -1)/sqrt(2), local +X (green) points (+1, +1)/sqrt(2).
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(64.0, 64.0),
        .z = 8.0f,
        .radius = 12.0f,
        .angle = f32_pi * 0.25f,
        .falloff = 0.2f,
        .center = rgba_white(),
        .cookie = { .tex = mip_cookie },
    });

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Inside circle along rotated -X (59, 59): red dominates; along +X (69, 69): green dominates.
    struct rgba p_neg = *image_at(&img, 59, 59);
    expect_gt(p_neg.r, 140);
    expect_lt(p_neg.g, 40);
    struct rgba p_pos = *image_at(&img, 69, 69);
    expect_gt(p_pos.g, 140);
    expect_lt(p_pos.r, 40);

    // Outside circular edge (d > 12) stays black even inside the rotated square corner (64+10, 64-10 -> d=14.1).
    engine_check_px(test_loc_here(), &img, 74, 54, rgba_black(), 1);
    engine_check_px(test_loc_here(), &img, 54, 74, rgba_black(), 1);
    // Cardinal edge outside circle (d = 14 > 12) stays black (no CLAMP_TO_EDGE border smear).
    engine_check_px(test_loc_here(), &img, 78, 64, rgba_black(), 1);
    engine_check_px(test_loc_here(), &img, 64, 78, rgba_black(), 1);

    render_tex_free(mip_cookie);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_ambient_independent_intensity(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = vp, .fmt = render_target_fmt_r8, .samples = 0,
    });
    require_not_null(roof);
    render_target_begin(roof, rgba_black());
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(0, 0, 64, 128), (struct render_rect_opts) { .fill = rgba_white() });
    render_layer_pop();
    render_target_end();

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 128, 128)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    // 1. Exact 0.0f intensity with white color stays strictly black (never mapped to 1.0f).
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = rgba_white(), .intensity = 0.0f },
            .in = { .color = rgba_white(), .intensity = 1.0f },
        },
        .roof_mask = roof,
    });
    locus_cleanup(image_free) struct image out0 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &out0, 32, 64, rgba_white(), 1);
    engine_check_px(test_loc_here(), &out0, 96, 64, rgba_black(), 1);

    // 2. Flip: out=1.0f, in=0.0f -> indoor stays strictly black, outdoor is white.
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = rgba_white(), .intensity = 1.0f },
            .in = { .color = rgba_white(), .intensity = 0.0f },
        },
        .roof_mask = roof,
    });
    locus_cleanup(image_free) struct image in0 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &in0, 32, 64, rgba_black(), 1);
    engine_check_px(test_loc_here(), &in0, 96, 64, rgba_white(), 1);

    // 3. Independent scaling + negative/NaN clamping to 0.0f.
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = make_rgba(128, 128, 128, 255), .intensity = 0.5f },
            .in = { .color = make_rgba(128, 128, 128, 255), .intensity = 2.0f },
        },
        .roof_mask = roof,
    });
    locus_cleanup(image_free) struct image scaled = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&scaled, 32, 64)->r, 150);
    expect_lt(image_at(&scaled, 96, 64)->r, 100);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = rgba_white(), .intensity = -1.0f },
            .in = { .color = rgba_white(), .intensity = NAN },
        },
        .roof_mask = roof,
    });
    locus_cleanup(image_free) struct image bad = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &bad, 32, 64, rgba_black(), 1);
    engine_check_px(test_loc_here(), &bad, 96, 64, rgba_black(), 1);

    render_light_free(rl);
    render_target_free(roof);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_obj_pos_inf_height(void)
{
    const struct dim vp = make_dim(256, 256);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 256, 256)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });

    // +INFINITY height across obj_poly, obj_tex, and obj_layer must stamp 65000.0f and block high z=500.
    locus_cleanup(poly_free) struct poly pillar = {0};
    poly_add_rect(&pillar, 56.0, 48.0, 12.0, 16.0, poly_ring_outer);
    render_light_obj_poly(rl, &pillar, INFINITY, 1.0f);

    uint32_t spr = light_make_solid_tex(rgba_white());
    render_light_obj_tex(rl, spr, render_proj_rect(make_rect(56, 176, 12, 16)),
            (struct render_tex_opts) {0}, INFINITY, 1.0f);

    struct render_target *layer_rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(16, 16), .fmt = render_target_fmt_srgb8, .samples = 0,
    });
    require_not_null(layer_rt);
    render_target_begin(layer_rt, rgba_white());
    render_target_end();
    render_light_obj_layer(rl, layer_rt, render_proj_rect(make_rect(184, 48, 12, 16)), INFINITY, 1.0f);

    // Negative -INFINITY height is still dropped.
    render_light_obj_tex(rl, spr, render_proj_rect(make_rect(184, 176, 12, 16)),
            (struct render_tex_opts) {0}, -INFINITY, 1.0f);

    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(32.0, 56.0), .z = 500.0f, .radius = 55.0f, .center = rgba_white(),
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(32.0, 184.0), .z = 500.0f, .radius = 55.0f, .center = rgba_white(),
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(160.0, 56.0), .z = 500.0f, .radius = 55.0f, .center = rgba_white(),
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(160.0, 184.0), .z = 10.0f, .radius = 55.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &img, 76, 56, rgba_black(), 2);
    engine_check_px(test_loc_here(), &img, 76, 184, rgba_black(), 2);
    engine_check_px(test_loc_here(), &img, 204, 56, rgba_black(), 2);
    expect_gt(image_at(&img, 204, 184)->r, 40);

    render_tex_free(spr);
    render_target_free(layer_rt);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case light_tests[] = {
    test_case(light_ambient_and_tonemap),
    test_case(light_point_and_spotlight_falloff),
    test_case(light_walls_penumbra_corner_height_glass_bleed),
    test_case(light_objects_height_clearance_and_overscan),
    test_case(light_sun_roof_mask_and_ao),
    test_case(light_caching_resize_scale_and_edge_inputs),
    test_case(light_regression_guards_and_hdr_overflow),
    test_case(light_long_range_march_and_resize_and_quality),
    test_case(light_obj_tex_transforms_alpha_cut_and_opacity),
    test_case(light_non_gl_stub),
    test_case(light_cookie_modulation),
    test_case(light_cookie_mipmapped_and_edges),
    test_case(light_multi_cookie_sorting),
    test_case(light_subpixel_proj_and_resize),
    test_case(light_ambient_independent_intensity),
    test_case(light_obj_pos_inf_height),
};
