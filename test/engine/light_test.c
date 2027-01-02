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

    // 1b. light_env_eq() + roof_gen no-op guard in render_light_set_env().
    struct render_light_env guard_env = {
        .ambient = { .out = { .color = make_rgba(20, 20, 20, 255), .intensity = 1.0f } },
        .roof_gen = 42ULL,
    };
    render_light_set_env(rl, guard_env);
    render_light_solve(rl);
    expect(!rl->dirty.static_pass && !rl->dirty.final_pass && !rl->dirty.ao);
    render_light_set_env(rl, guard_env);
    expect(!rl->dirty.static_pass && !rl->dirty.final_pass && !rl->dirty.ao);
    guard_env.roof_gen = 43ULL;
    render_light_set_env(rl, guard_env);
    expect(rl->dirty.static_pass);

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

    // 5. Extreme light z/source_radius clamping (<= 65000) and high-z_ray >= 2048 smooth_occ
    //    (where z_ray - dz == z_ray + dz in float32) produce finite, NaN-free HDR & sRGB output.
    float *hdr = mem_alloc((size_t) vp.w * (size_t) vp.h * 4U * sizeof(*hdr));

    render_light_clear(rl);
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true,
        .hard_wall_shadows = false,
    });
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 16.0), .b = make_pt(64.0, 112.0), .height = 32500.0f,
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(48.0, 64.0),
        .z = 1e38f,
        .radius = 80.0f,
        .source_radius = 1e38f,
        .center = rgba_white(),
        .intensity = 1.0f,
    });
    locus_cleanup(image_free) struct image extreme_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    expect_gt(image_at(&extreme_img, 48, 64)->r, 120);
    glGetTextureImage(
            render_light_tex(rl), 0, GL_RGBA, GL_FLOAT,
            (GLsizei) ((size_t) vp.w * (size_t) vp.h * 4U * sizeof(*hdr)), hdr);
    size_t bad_hdr = 0;
    for (size_t k = 0; k < (size_t) vp.w * (size_t) vp.h * 4U; ++k) {
        if (!isfinite(hdr[k]) || hdr[k] < -1e-4f) bad_hdr++;
    }
    expect_eq(bad_hdr, 0U);

    // Overhead sun with z_ray == w_h >= 2048 and pen_slope == 0 (dz == 1e-4 < ULP(2048)):
    // exercises smooth_occ() degenerate edge guard in eval_walls() and eval_height_occ().
    render_light_clear(rl);
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true,
        .hard_wall_shadows = true,
    });
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 1.0f,
            .azimuth = 0.0f,
            .elevation = atanf(1024.0f), // x_hit = 2.0 -> z_ray = 2048.0 == w_h
            .angular_radius = 0.0f,
        },
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(40.0, 16.0), .b = make_pt(40.0, 112.0), .height = 2048.0f,
    });
    locus_cleanup(poly_free) struct poly tall_obj = {0};
    poly_add_rect(&tall_obj, 80.0, 40.0, 16.0, 48.0, poly_ring_outer);
    render_light_obj_poly(rl, &tall_obj, 2048.0f, 1.0f);

    locus_cleanup(image_free) struct image high_z_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    expect_gt(image_at(&high_z_img, 20, 64)->r, 240);
    glGetTextureImage(
            render_light_tex(rl), 0, GL_RGBA, GL_FLOAT,
            (GLsizei) ((size_t) vp.w * (size_t) vp.h * 4U * sizeof(*hdr)), hdr);
    bad_hdr = 0;
    for (size_t k = 0; k < (size_t) vp.w * (size_t) vp.h * 4U; ++k) {
        if (!isfinite(hdr[k]) || hdr[k] < -1e-4f) bad_hdr++;
    }
    expect_eq(bad_hdr, 0U);
    mem_free(hdr);

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_long_range_march_and_resize_and_quality(void)
{
    // 1. Long-range tall object shadow (> 260 px from caster) at default max_march_steps=64:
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
    expect_eq(rl->opts.max_march_steps, 64U);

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

static uint32_t light_make_split_alpha_sprite(uint32_t w, uint32_t h, uint8_t a_left, uint8_t a_right)
{
    locus_cleanup(image_free) struct image img = image_new(w, h);
    assert(!image_is_nil(img));
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t a = (x < w / 2) ? a_left : a_right;
            *image_at(&img, x, y) = make_rgba(255, 255, 255, a);
        }
    }
    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    assert(tex != 0U);
    return tex;
}

static void t_light_crisp_alpha_soft_obj_and_default_steps(void)
{
    const struct dim vp = make_dim(256, 256);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 256, 256)),
        .alpha_cut = 0.50f,
        .crisp_obj_alpha = true,
        .disable_contact_ao = true,
    });
    require_not_null(rl);
    expect_eq(rl->opts.max_march_steps, 64U);

    // 1. crisp_obj_alpha with alpha_cut=0.50: left half alpha=76 (~0.30) is stripped,
    //    right half alpha=192 (~0.75) ramps via smoothstep(0.50, 0.68, 0.75) -> solid 1.0!
    uint32_t split_spr = light_make_split_alpha_sprite(32, 32, 76, 192);
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    render_light_obj_tex(rl, split_spr, render_proj_rect(make_rect(112, 80, 32, 32)),
            (struct render_tex_opts) {0}, 10.0f, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(128.0, 40.0), .z = 5.0f, .radius = 180.0f, .center = rgba_white(),
    });

    locus_cleanup(image_free) struct image crisp_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&crisp_img, 114, 140)->r, 100);
    engine_check_px(test_loc_here(), &crisp_img, 140, 140, rgba_black(), 2);

    // Compare against crisp_obj_alpha = false (alpha=0.75 leaks ~0.25 light instead of 0.0).
    render_light_set_quality(rl, (struct render_light_opts) {
        .alpha_cut = 0.50f, .crisp_obj_alpha = false, .disable_contact_ao = true,
    });
    render_light_objs_clear(rl);
    render_light_obj_tex(rl, split_spr, render_proj_rect(make_rect(112, 80, 32, 32)),
            (struct render_tex_opts) {0}, 10.0f, 1.0f);
    locus_cleanup(image_free) struct image uncrisp_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&uncrisp_img, 140, 140)->r, 20);

    // 2. soft_obj_shadows with source_radius == 0 stays identical to soft_obj_shadows == false.
    render_light_objs_clear(rl);
    render_light_srcs_clear(rl);
    locus_cleanup(poly_free) struct poly pillar = {0};
    poly_add_rect(&pillar, 112.0, 80.0, 32.0, 16.0, poly_ring_outer);
    render_light_obj_poly(rl, &pillar, INFINITY, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(128.0, 40.0), .z = 200.0f, .radius = 220.0f,
        .source_radius = 0.0f, .falloff = 0.25f, .center = rgba_white(),
    });

    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .soft_obj_shadows = false,
    });
    expect_eq(rl->opts.max_march_steps, 64U);
    locus_cleanup(image_free) struct image hard0 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .soft_obj_shadows = true,
    });
    locus_cleanup(image_free) struct image soft0 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_mem_eq(hard0.px, soft0.px, (size_t) vp.w * (size_t) vp.h * 4U);

    // 3. soft_obj_shadows with source_radius > 0 produces smooth intermediate horizontal penumbra
    //    at the side edge (y=144) vs hard cutoff when soft_obj_shadows = false.
    render_light_srcs_clear(rl);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(128.0, 40.0), .z = 200.0f, .radius = 220.0f,
        .source_radius = 16.0f, .falloff = 0.25f, .center = rgba_white(),
    });

    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .soft_obj_shadows = false,
    });
    locus_cleanup(image_free) struct image hard_sr = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .soft_obj_shadows = true,
    });
    locus_cleanup(image_free) struct image soft_sr = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Outer penumbra x=76 is bright under hard single-ray, darkened under 5-ray soft penumbra.
    expect_gt(image_at(&hard_sr, 76, 144)->r, 150);
    expect_lt(image_at(&soft_sr, 76, 144)->r + 15U, image_at(&hard_sr, 76, 144)->r);
    // Inner penumbra x=96 is black under hard single-ray, partially lit under 5-ray soft penumbra.
    engine_check_px(test_loc_here(), &hard_sr, 96, 144, rgba_black(), 2);
    expect_gt(image_at(&soft_sr, 96, 144)->r, 20);
    // Full umbra center x=128 stays dark in both.
    engine_check_px(test_loc_here(), &soft_sr, 128, 144, rgba_black(), 2);

    render_tex_free(split_spr);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static uint64_t light_patch_laplacian_sum(const struct image *img, int x0, int y0, int x1, int y1)
{
    uint64_t sum = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            int c = (int) image_at((struct image *) img, (uint32_t) x, (uint32_t) y)->r;
            int lx = (int) image_at((struct image *) img, (uint32_t) (x - 1), (uint32_t) y)->r;
            int rx = (int) image_at((struct image *) img, (uint32_t) (x + 1), (uint32_t) y)->r;
            int uy = (int) image_at((struct image *) img, (uint32_t) x, (uint32_t) (y - 1))->r;
            int dy = (int) image_at((struct image *) img, (uint32_t) x, (uint32_t) (y + 1))->r;
            sum += (uint64_t) abs(2 * c - lx - rx) + (uint64_t) abs(2 * c - uy - dy);
        }
    }
    return sum;
}

static void t_light_denoise_and_wide_sun(void)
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
        .soft_obj_shadows = true,
        .denoise_shadows = false,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });

    // Opaque vertical wall at x=180 splits lit scene from closed dark room.
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(180.0, 0.0), .b = make_pt(180.0, 256.0),
    });

    locus_cleanup(poly_free) struct poly pillar = {0};
    poly_add_rect(&pillar, 112.0, 80.0, 32.0, 16.0, poly_ring_outer);
    render_light_obj_poly(rl, &pillar, INFINITY, 1.0f);

    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(128.0, 40.0), .z = 200.0f, .radius = 220.0f,
        .source_radius = 20.0f, .falloff = 0.25f, .center = rgba_white(),
    });

    // 1. Raw (denoise_shadows == false): zero denoise VRAM allocated.
    locus_cleanup(image_free) struct image raw_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_eq(rl->denoise.scratch.tex, 0U);
    expect_eq(rl->denoise.out.tex, 0U);
    expect_eq(render_light_tex(rl), (uint32_t) rl->accum.tex);

    uint64_t raw_var = light_patch_laplacian_sum(&raw_img, 80, 120, 112, 168);
    expect_gt(raw_var, 400ULL);

    // 2. Toggle denoise_shadows == true: reuses cached Pass 3 accum without re-running static pass.
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .soft_obj_shadows = true, .denoise_shadows = true,
    });
    expect(!rl->dirty.static_pass);
    expect(rl->dirty.denoise);

    locus_cleanup(image_free) struct image den_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_ne(rl->denoise.scratch.tex, 0U);
    expect_ne(rl->denoise.out.tex, 0U);
    expect_eq(render_light_tex(rl), (uint32_t) rl->denoise.out.tex);

    // Soft penumbra IGN grain is markedly smoothed while closed wall at x=180 stays crisp.
    uint64_t den_var = light_patch_laplacian_sum(&den_img, 80, 120, 112, 168);
    expect_lt(den_var * 2ULL, raw_var);
    expect_gt(image_at(&den_img, 174, 64)->r, 150);
    expect_lt(image_at(&den_img, 182, 64)->r, 20);
    engine_check_px(test_loc_here(), &den_img, 188, 64, rgba_black(), 2);

    // 3. Toggling denoise_shadows OFF returns pristine un-denoised accum.tex instantaneously.
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .soft_obj_shadows = true, .denoise_shadows = false,
    });
    expect_eq(render_light_tex(rl), (uint32_t) rl->accum.tex);
    locus_cleanup(image_free) struct image off_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_mem_eq(raw_img.px, off_img.px, (size_t) vp.w * (size_t) vp.h * 4U);

    // 4. Dynamic light frames preserve raw static_lm without double-denoising.
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .soft_obj_shadows = true, .denoise_shadows = true,
    });
    render_light_dyn_add(rl, (struct render_light_src) {
        .pos = make_pt(224.0, 200.0), .z = 5.0f, .radius = 24.0f, .center = rgba_white(),
    });
    locus_cleanup(image_free) struct image dyn_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&dyn_img, 224, 200)->r, 200);
    expect_eq(image_at(&dyn_img, 96, 144)->r, image_at(&den_img, 96, 144)->r);

    render_light_dyn_clear(rl);
    locus_cleanup(image_free) struct image restored_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    for (uint32_t y = 0; y < (uint32_t) vp.h; ++y) {
        for (uint32_t x = 0; x < (uint32_t) vp.w; ++x) {
            struct rgba a = *image_at(&den_img, x, y);
            struct rgba b = *image_at(&restored_img, x, y);
            expect_le(abs((int) a.r - (int) b.r), 1);
            expect_le(abs((int) a.g - (int) b.g), 1);
            expect_le(abs((int) a.b - (int) b.b), 1);
            expect_eq(a.a, b.a);
        }
    }

    // 5. Wide sun angular_radius up to 0.85 rad (45 deg = 0.785398 rad, clamp at 0.85 rad).
    render_light_objs_clear(rl);
    render_light_walls_clear(rl);
    render_light_srcs_clear(rl);
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(128.0, 80.0), .b = make_pt(128.0, 176.0),
    });
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.0f, .elevation = 0.6f, .angular_radius = 1.2f,
        },
    });
    expect_near((double) rl->env.sun.angular_radius, 0.85, 1e-6);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.0f, .elevation = 0.6f, .angular_radius = 0.785398f,
        },
    });
    expect_near((double) rl->env.sun.angular_radius, 0.785398, 1e-6);

    locus_cleanup(image_free) struct image sun_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&sun_img, 64, 128)->r, 240);
    expect_gt(image_at(&sun_img, 148, 86)->r, 20);
    expect_lt(image_at(&sun_img, 148, 128)->r, image_at(&sun_img, 148, 86)->r);

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


static void t_light_mood_and_stylization(void)
{
    const struct dim vp = make_dim(128, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *white_alb = light_make_albedo(vp, rgba_white());
    struct render_target *red_alb = light_make_albedo(vp, make_rgba(220, 50, 30, 255));

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 128, 64)),
        .disable_contact_ao = true,
    });
    require_not_null(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black(), .intensity = 0.0f } },
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(16.0, 32.0),
        .z = 4.0f,
        .radius = 48.0f,
        .falloff = 1.1f,
        .center = rgba_white(),
        .intensity = 2.0f,
    });

    // 1. Default mood knobs (0, 0, 0) match baseline exactly.
    locus_cleanup(image_free) struct image base_img = light_solve_and_read(
            vp, rl, white_alb, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    locus_cleanup(image_free) struct image zero_mood = light_composite_read(
            vp, rl, white_alb, rgba_black(),
            (struct render_light_composite_opts) {
                .exposure = 1.0f, .shoulder_knee = 1.0f,
                .shadow_desat = 0.0f, .shadow_floor = 0.0f, .style_bands = 0,
            });
    engine_check_px(test_loc_here(), &base_img, 112, 32, rgba_black(), 0);
    engine_check_px(test_loc_here(), &zero_mood, 112, 32, rgba_black(), 0);
    expect_eq(image_at(&base_img, 24, 32)->r, image_at(&zero_mood, 24, 32)->r);

    // 2. Shadow floor lifts unlit right side without altering bright peak.
    locus_cleanup(image_free) struct image floor_img = light_composite_read(
            vp, rl, white_alb, rgba_black(),
            (struct render_light_composite_opts) {
                .shoulder_knee = 1.0f, .shadow_floor = 0.25f,
            });
    uint8_t expect_floor = linear_to_srgb_u8(0.25f);
    expect_le(abs((int) image_at(&floor_img, 112, 32)->r - (int) expect_floor), 2);
    expect_eq(image_at(&floor_img, 16, 32)->r, image_at(&base_img, 16, 32)->r);

    // 3. Purkinje shadow desaturation cools & desaturates deep shadows while keeping lit peak warm.
    locus_cleanup(image_free) struct image red_base = light_composite_read(
            vp, rl, red_alb, rgba_black(),
            (struct render_light_composite_opts) {
                .shoulder_knee = 0.80f, .shadow_floor = 0.05f, .shadow_desat = 0.0f,
            });
    locus_cleanup(image_free) struct image red_purk = light_composite_read(
            vp, rl, red_alb, rgba_black(),
            (struct render_light_composite_opts) {
                .shoulder_knee = 0.80f, .shadow_floor = 0.05f, .shadow_desat = 1.0f,
            });
    struct rgba sh_base = *image_at(&red_base, 112, 32);
    struct rgba sh_purk = *image_at(&red_purk, 112, 32);
    expect_gt(sh_base.r, sh_base.b + 20);
    expect_gt(sh_purk.b, sh_purk.r); // cool-shifted shadow
    struct rgba lit_purk = *image_at(&red_purk, 16, 32);
    expect_gt(lit_purk.r, lit_purk.b + 80); // bright lit peak remains vivid warm red

    // 4. Stylized banding quantizes gradient into distinct plateaus.
    locus_cleanup(image_free) struct image band_img = light_composite_read(
            vp, rl, white_alb, rgba_black(),
            (struct render_light_composite_opts) {
                .shoulder_knee = 1.0f, .style_bands = 3,
            });
    int smooth_diffs = 0, band_diffs = 0;
    for (uint32_t x = 22; x < 58; ++x) {
        if (image_at(&base_img, x, 32)->r != image_at(&base_img, x + 1, 32)->r)
            smooth_diffs++;
        if (image_at(&band_img, x, 32)->r != image_at(&band_img, x + 1, 32)->r)
            band_diffs++;
    }
    expect_gt(smooth_diffs, band_diffs + 5);

    // 5. Exposure + soft-shoulder interaction compresses peak below 255 while lifting midtone.
    locus_cleanup(image_free) struct image exp_img = light_composite_read(
            vp, rl, white_alb, rgba_black(),
            (struct render_light_composite_opts) {
                .exposure = 2.0f, .shoulder_knee = 0.50f,
            });
    expect_gt(image_at(&exp_img, 42, 32)->r, image_at(&base_img, 42, 32)->r);
    expect_lt(image_at(&exp_img, 16, 32)->r, 255);

    render_light_free(rl);
    render_target_free(white_alb);
    render_target_free(red_alb);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_finite_wall_corner_continuity(void)
{
    struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 128.0, 128.0),
        .scale = 1.0f,
        .disable_obj_shadows = true,
        .disable_contact_ao = true,
    });
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(128, 128, 128, 255), .intensity = 0.50f } },
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 1.0f,
            .azimuth = 0.95f,
            .elevation = 0.65f,
            .angular_radius = 0.15f,
        },
    });

    // Single L-corner of finite-height walls (h = 16 -> shadow length ~21 px,
    // penumbra half-width at tip ~3.2 px -> ~6.4 px smooth transition).
    struct render_light_wall w_top = {
        .a = make_pt(16.0, 16.0), .b = make_pt(48.0, 16.0), .height = 16.0f,
    };
    struct render_light_wall w_right = {
        .a = make_pt(48.0, 16.0), .b = make_pt(48.0, 48.0), .height = 16.0f,
    };
    render_light_wall(rl, w_top);
    render_light_wall(rl, w_right);
    locus_cleanup(image_free) struct image single_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Adding exact duplicate finite-height walls must union identically (no double-darkening).
    render_light_wall(rl, w_top);
    render_light_wall(rl, w_right);
    locus_cleanup(image_free) struct image dup_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Shadow tip of corner (48, 16) sits around (48 + 21*cos(0.95), 16 + 21*sin(0.95)) = (60, 33).
    int max_dup_diff = 0;
    int max_step = 0;
    int min_r = 255, max_r = 0;
    for (uint32_t y = 26; y < 44; ++y) {
        for (uint32_t x = 54; x < 72; ++x) {
            int s = (int) image_at(&single_img, x, y)->r;
            int d = (int) image_at(&dup_img, x, y)->r;
            max_dup_diff = locus_max(max_dup_diff, abs(s - d));
            min_r = locus_min(min_r, s);
            max_r = locus_max(max_r, s);
            int sx = abs(s - (int) image_at(&single_img, x + 1, y)->r);
            int sy = abs(s - (int) image_at(&single_img, x, y + 1)->r);
            max_step = locus_max(max_step, locus_max(sx, sy));
        }
    }
    expect_gt(max_r - min_r, 100); // actually spans dark shadow to sunlit exterior
    expect_le(max_dup_diff, 1);    // idempotent union across overlapping finite walls
    expect_le(max_step, 55);       // smooth penumbra without sharp corner-tip notch

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_large_softness_no_pinwheel(void)
{
    struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 16.0, 16.0),
        .scale = 1.0f,
        .soft_obj_shadows = true,
        .disable_contact_ao = true,
    });
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black(), .intensity = 0.0f } },
    });

    // Place 4 surrounding h = 1.0 props at distance ~2.5 cells around the center (8, 8).
    const struct pt props[4] = {
        make_pt(5.5, 5.5), make_pt(10.5, 5.5),
        make_pt(5.5, 10.5), make_pt(10.5, 10.5),
    };
    for (size_t i = 0; i < array_len(props); ++i) {
        struct pt c = props[i];
        struct poly box = {0};
        struct pt ring[4] = {
            make_pt(c.x - 0.6, c.y - 0.4), make_pt(c.x + 0.6, c.y - 0.4),
            make_pt(c.x + 0.6, c.y + 0.4), make_pt(c.x - 0.6, c.y + 0.4),
        };
        poly_add_ring(&box, ring, 4, false);
        render_light_obj_poly(rl, &box, 1.0f, 1.0f);
        poly_free(&box);
    }

    // Large soft overhead light (z = 3.0, source_radius = 6.0) at (8, 8).
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(8.0, 8.0),
        .z = 3.0f,
        .radius = 8.0f,
        .core_radius = 1.5f,
        .source_radius = 6.0f,
        .falloff = 1.1f,
        .halo_falloff = 2.0f,
        .center = rgba_white(),
        .intensity = 0.90f,
    });

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Pixels on a ring of radius ~0.5 cells (4 px) around the bulb center (64, 64) have
    // no obstacles between them and the bulb and must remain uniformly lit (no pinwheel).
    int min_r = 255, max_r = 0;
    for (int a = 0; a < 36; ++a) {
        double ang = (double) a * (2.0 * f64_pi / 36.0);
        uint32_t x = (uint32_t) lround(64.0 + 4.0 * cos(ang));
        uint32_t y = (uint32_t) lround(64.0 + 4.0 * sin(ang));
        int v = (int) image_at(&img, x, y)->r;
        min_r = locus_min(min_r, v);
        max_r = locus_max(max_r, v);
    }
    expect_le(max_r - min_r, 6);
    expect_gt(min_r, 200);

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_roof_plane_blocks_sun_through_window(void)
{
    struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
        .area = make_rect(0, 0, vp.w, vp.h),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_r8,
    });
    render_target_begin(roof, rgba_black());
    {
        render_layer rl = render_layer_push(1);
        render_rect(rl, make_rect(24, 24, 64, 64), (struct render_rect_opts) {
            .fill = rgba_white(),
        });
        render_layer_pop();
    }
    render_target_end();

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 128.0, 128.0),
        .scale = 1.0f,
        .disable_obj_shadows = true,
        .disable_contact_ao = true,
    });

    // South wall y=88 with an open window gap at x in [50..62] (no wall segments in gap).
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 88.0), .b = make_pt(50.0, 88.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(62.0, 88.0), .b = make_pt(88.0, 88.0), .height = 24.0f,
    });

    struct render_light_env env = {
        .ambient = {
            .out = { .color = rgba_black(), .intensity = 0.0f },
            .in  = { .color = rgba_black(), .intensity = 0.0f },
        },
        .roof_mask = roof,
        .roof_area = make_render_proj(0.0, 0.0, 128.0, 128.0),
        .roof_height = 0.0f,
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 1.0f,
            .azimuth = 0.95f,
            .elevation = 0.65f,
            .angular_radius = 0.02f,
        },
    };

    // 1. With roof_height = 0 (mask-only), sunlight shoots through the roofed room and exits
    //    the south window gap onto grass at (62, 96).
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image mask_only = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&mask_only, 62, 96)->r, 200);

    // 2. With roof_height = 24, the roof plane blocks that through-roof sunbeam completely,
    //    while sunny north-west grass (10, 10) stays bright.
    env.roof_height = 24.0f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image roof_shadow = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &roof_shadow, 62, 96, rgba_black(), 2);
    expect_gt(image_at(&roof_shadow, 10, 10)->r, 220);

    // 3. An indoor local light still shines cleanly out through the south window gap.
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(56.0, 72.0),
        .z = 12.0f,
        .radius = 48.0f,
        .falloff = 1.0f,
        .center = rgba_white(),
        .intensity = 1.0f,
    });
    locus_cleanup(image_free) struct image indoor_spill = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&indoor_spill, 60, 96)->r, 120);

    // 4. Sunny-side north window lets low-angle sunlight stream indoors up to s_roof,
    //    while solid perimeter walls remain watertight even at the wall-roof seam (y = 24 + s_roof).
    render_light_srcs_clear(rl);
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 24.0), .b = make_pt(40.0, 24.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(56.0, 24.0), .b = make_pt(88.0, 24.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 24.0), .b = make_pt(24.0, 88.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(88.0, 24.0), .b = make_pt(88.0, 88.0), .height = 24.0f,
    });
    env.sun.azimuth = f32_pi * 0.5f;   // shines straight south (+y), d_hat = (0, -1)
    env.sun.elevation = f32_pi * 0.25f; // tan = 1.0 -> s_roof = 24 px
    env.sun.angular_radius = 0.08f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image indoor_sun = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&indoor_sun, 48, 32)->r, 200);                    // sunlit through north window (< s_roof)
    engine_check_px(test_loc_here(), &indoor_sun, 48, 60, rgba_black(), 2); // blocked by roof overhead (> s_roof)
    engine_check_px(test_loc_here(), &indoor_sun, 72, 48, rgba_black(), 2); // watertight at solid wall-roof seam (== s_roof)
    engine_check_px(test_loc_here(), &indoor_sun, 56, 96, rgba_black(), 2); // shadowed south window still blocked by roof

    // 5. Oblique-angle sun (Day preset: az=0.55, elev=0.85): solid north & west walls must
    //    stay watertight along the diagonal wall-roof seam (no per-column overshoot leak).
    env.sun.azimuth = 0.55f;
    env.sun.elevation = 0.85f;
    env.sun.angular_radius = 0.04f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image oblique_sun = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    // s_roof = 24 / tan(0.85) = 21.08 px -> dy = 21.08*sin(0.55) = 11.0 px (y = 24 + 11 = 35),
    // dx = 21.08*cos(0.55) = 18.0 px (x = 24 + 18 = 42).
    // Check solid north-wall seam at x=76, y=33..37 and solid west-wall seam at x=40..44, y=68.
    for (uint32_t y = 33; y <= 37; ++y)
        engine_check_px(test_loc_here(), &oblique_sun, 76, y, rgba_black(), 2);
    for (uint32_t x = 40; x <= 44; ++x)
        engine_check_px(test_loc_here(), &oblique_sun, x, 68, rgba_black(), 2);

    // 6. sun.indoor_atten scales indoor sunbeams without dimming outdoor sunlight.
    env.sun.azimuth = f32_pi * 0.5f;
    env.sun.elevation = f32_pi * 0.25f;
    env.sun.indoor_atten = 0.75f; // 25% indoor strength
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image atten_sun = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&atten_sun, 10, 10)->r, 220);                    // outdoors untouched
    expect_gt(image_at(&atten_sun, 48, 32)->r, 80);                     // dimmed (~0.25 linear -> ~135 sRGB)
    expect_lt(image_at(&atten_sun, 48, 32)->r, 170);

    env.sun.indoor_atten = 1.0f; // 0% indoor strength -> blocked indoors, outdoors untouched
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image zero_in_sun = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&zero_in_sun, 10, 10)->r, 220);
    engine_check_px(test_loc_here(), &zero_in_sun, 48, 32, rgba_black(), 2);

    // 7. Outdoor-through-window far interior wall-roof seam must stay watertight even at
    //    indoor_atten = 0.0, without blocking sunny grass beyond the building shadow.
    render_light_walls_clear(rl);
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 24.0), .b = make_pt(88.0, 24.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(88.0, 24.0), .b = make_pt(88.0, 88.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 24.0), .b = make_pt(24.0, 88.0), .height = 24.0f,
    });
    // South wall y=88 with open window gap x in [44..56].
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 88.0), .b = make_pt(44.0, 88.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(56.0, 88.0), .b = make_pt(88.0, 88.0), .height = 24.0f,
    });
    // az=0.55 -> d_hat=(-0.853,-0.522), elev=0.45 -> s_roof=49.68 (dx=42.4, dy=26.0).
    // At outdoor p=(66,98), ray enters south window (49.7,88) at z=9.3 and hits the solid
    // west wall (24,72.3) right at s~s_roof (wall-roof junction).
    env.sun.azimuth = 0.55f;
    env.sun.elevation = 0.45f;
    env.sun.angular_radius = 0.08f;
    env.sun.indoor_atten = 0.0f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image seam_out = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    for (uint32_t x = 65; x <= 67; ++x)
        engine_check_px(test_loc_here(), &seam_out, x, 98, rgba_black(), 2);
    expect_gt(image_at(&seam_out, 80, 120)->r, 220); // sunny grass past roof shadow untouched

    // 8. Aligned corner windows: low-angle outdoor sun rays transiting under a roof between
    //    two open windows respect sun.indoor_atten without clipping soft roof-edge penumbras.
    render_light_walls_clear(rl);
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 24.0), .b = make_pt(88.0, 24.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(88.0, 24.0), .b = make_pt(88.0, 88.0), .height = 24.0f,
    });
    // West wall x=24 with open window gap y in [66..78].
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 24.0), .b = make_pt(24.0, 66.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 78.0), .b = make_pt(24.0, 88.0), .height = 24.0f,
    });
    // South wall y=88 with open window gap x in [44..56].
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(24.0, 88.0), .b = make_pt(44.0, 88.0), .height = 24.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(56.0, 88.0), .b = make_pt(88.0, 88.0), .height = 24.0f,
    });

    // At p=(52,92), ray enters south window (45.5,88), transits under roof, and exits west
    // window (24,74.9) at s=32.8 < s_roof=49.7.
    env.sun.indoor_atten = 0.0f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image pass_full = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&pass_full, 52, 92)->r, 200);

    env.sun.indoor_atten = 0.75f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image pass_dim = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&pass_dim, 52, 92)->r, 80);
    expect_lt(image_at(&pass_dim, 52, 92)->r, 170);

    env.sun.indoor_atten = 1.0f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image pass_zero = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &pass_zero, 52, 92, rgba_black(), 2);
    // Normal soft roof-shadow penumbra at p=(96,114) (q_roof=(53.6,88.05) on south roof edge)
    // must remain identical between indoor_atten=0.0 and indoor_atten=1.0.
    expect_le(abs((int) image_at(&pass_full, 96, 114)->r - (int) image_at(&pass_zero, 96, 114)->r), 2);
    expect_gt(image_at(&pass_zero, 80, 120)->r, 220);

    render_light_free(rl);
    render_target_free(roof);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_tinted_window_no_penumbra_fringe(void)
{
    const struct dim vp = make_dim(256, 256);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 256, 256)),
        .disable_obj_shadows = true,
        .disable_contact_ao = true,
        .hard_wall_shadows = false,
    });
    require_not_null(rl);

    // 1. Infinite-height pure-red window [y=112..144] flanked by opaque walls at x=64
    //    under wide soft sun (azimuth=0 -> +X, angular_radius=0.20 rad -> penumbra half-width
    //    ~13 px at x=128). Every pixel across both penumbra edges must remain pure red
    //    (no un-tinted white/green/blue fringe from global cov_w dilution).
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 1.0f,
            .azimuth = 0.0f,
            .elevation = 0.80f,
            .angular_radius = 0.20f,
        },
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 20.0), .b = make_pt(64.0, 112.0),
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 112.0), .b = make_pt(64.0, 144.0),
        .tint = make_rgba(255, 0, 0, 255), .opacity = 1.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 144.0), .b = make_pt(64.0, 236.0),
    });

    locus_cleanup(image_free) struct image sun_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    engine_check_px(test_loc_here(), &sun_img, 128, 80, rgba_black(), 1);
    struct rgba ctr = *image_at(&sun_img, 128, 128);
    expect_gt(ctr.r, 240);
    expect_le(ctr.g, 1);
    expect_le(ctr.b, 1);

    struct rgba top_edge = *image_at(&sun_img, 128, 112);
    struct rgba bot_edge = *image_at(&sun_img, 128, 144);
    expect_gt(top_edge.r, 40);
    expect_lt(top_edge.r, 220);
    expect_gt(bot_edge.r, 40);
    expect_lt(bot_edge.r, 220);

    for (uint32_t y = 90; y <= 166; ++y) {
        struct rgba px = *image_at(&sun_img, 128, y);
        expect_le(px.g, 1);
        expect_le(px.b, 1);
    }

    // Hard wall mode stays crisp with pure-red center and dark shadow just outside edges.
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_obj_shadows = true,
        .disable_contact_ao = true,
        .hard_wall_shadows = true,
    });
    locus_cleanup(image_free) struct image hard_sun = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&hard_sun, 128, 128)->r, 240);
    expect_le(image_at(&hard_sun, 128, 128)->g, 1);
    engine_check_px(test_loc_here(), &hard_sun, 128, 110, rgba_black(), 1);
    engine_check_px(test_loc_here(), &hard_sun, 128, 146, rgba_black(), 1);

    // 2. Finite-height pure-red window (h=12) flanked by finite-height opaque walls (h=12)
    //    with a soft local point light (z=24, source_radius=12 at (32,128)): light clearing
    //    the top creates a baseline G/B level across the window center, and per-column
    //    tinting guarantees G/B never spike upward along the opaque/window penumbra seams.
    render_light_clear(rl);
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_obj_shadows = true,
        .disable_contact_ao = true,
        .hard_wall_shadows = false,
    });
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(32.0, 128.0),
        .z = 24.0f,
        .radius = 160.0f,
        .source_radius = 12.0f,
        .falloff = 0.01f,
        .center = rgba_white(),
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 20.0), .b = make_pt(64.0, 112.0), .height = 12.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 112.0), .b = make_pt(64.0, 144.0), .height = 12.0f,
        .tint = make_rgba(255, 0, 0, 255), .opacity = 1.0f,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(64.0, 144.0), .b = make_pt(64.0, 236.0), .height = 12.0f,
    });

    locus_cleanup(image_free) struct image fin_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    struct rgba fin_ctr = *image_at(&fin_img, 104, 128);
    expect_gt(fin_ctr.r, fin_ctr.g + 40);
    for (uint32_t y = 96; y <= 160; ++y) {
        struct rgba px = *image_at(&fin_img, 104, y);
        expect_le((int) px.g, (int) fin_ctr.g + 4);
        expect_le((int) px.b, (int) fin_ctr.b + 4);
    }

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_review_regressions(void)
{
    const struct dim vp = make_dim(64, 64);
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
    render_rect(l, make_rect(16, 16, 32, 32), (struct render_rect_opts) { .fill = rgba_white() });
    render_layer_pop();
    render_target_end();

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, 64, 64)),
        .disable_contact_ao = true,
        .denoise_shadows = true,
    });
    require_not_null(rl);

    // 1. denoise_shadows on HDR +Inf overflow + border pixels (x == 0):
    //    must sanitize +Inf -> finite 65504.0 so neither the peak nor its 9x9 gray
    //    neighbors are poisoned by +Inf/+Inf = NaN.
    const struct rgba gray_amb = make_rgba(128, 128, 128, 255);
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = gray_amb, .intensity = 1.0f } },
    });
    struct render_light_src inf_src = {
        .pos = make_pt(0.5, 32.0),
        .z = 6.0f,
        .radius = 2.0f,
        .center = rgba_white(),
        .intensity = 50000.0f,
    };
    render_light_add(rl, inf_src);
    render_light_add(rl, inf_src);

    locus_cleanup(image_free) struct image den_inf = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) {
                .exposure = 1.0f, .shoulder_knee = 1.0f,
            });
    engine_check_px(test_loc_here(), &den_inf, 0, 32, rgba_white(), 4);
    engine_check_px(test_loc_here(), &den_inf, 6, 32, gray_amb, 4);

    // Verify raw GL_RGBA16F denoise output has zero NaN/Inf across all pixels.
    float hdr_px[64 * 64 * 4] = {0};
    glGetTextureImage(rl->denoise.out.tex, 0, GL_RGBA, GL_FLOAT, sizeof(hdr_px), hdr_px);
    for (size_t i = 0; i < array_len(hdr_px); ++i)
        expect(isfinite(hdr_px[i]));

    // 2. Huge roof_height (1e36f) is clamped to <= 65000.0f and azimuth=0 stays clean.
    render_light_clear(rl);
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .denoise_shadows = false,
    });
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black(), .intensity = 0.0f } },
        .roof_mask = roof,
        .roof_height = 1e36f,
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.0f, .elevation = 0.65f,
        },
    });
    expect_le(rl->env.roof_height, 65000.0f);
    expect_gt(rl->env.roof_height, 0.0f);

    locus_cleanup(image_free) struct image roof_clamp = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    // With a 65000-unit-high wall-less roof at elev=0.65, the roof shadow lands far offscreen
    // while all on-screen pixels stay cleanly sunlit with no NaN/Inf overflow.
    expect_gt(image_at(&roof_clamp, 32, 32)->r, 220);
    expect_gt(image_at(&roof_clamp, 10, 10)->r, 220);
    expect_gt(image_at(&roof_clamp, 56, 32)->r, 220);

    // 3. Explicit 0.0f for sun.intensity, ao.radius, and ao.strength stays 0 (no silent fallback).
    render_light_clear(rl);
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = false, .denoise_shadows = false,
    });
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(32.0, 16.0), .b = make_pt(32.0, 48.0),
    });

    const struct rgba amb_col = make_rgba(200, 200, 200, 255);
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = amb_col, .intensity = 1.0f } },
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 0.0f,
            .azimuth = 0.0f, .elevation = 0.65f,
        },
        .ao = { .radius = 0.0f, .strength = 0.8f },
    });
    locus_cleanup(image_free) struct image ao_r0 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &ao_r0, 10, 10, amb_col, 2);
    engine_check_px(test_loc_here(), &ao_r0, 33, 32, amb_col, 2);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = amb_col, .intensity = 1.0f } },
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 0.0f,
            .azimuth = 0.0f, .elevation = 0.65f,
        },
        .ao = { .radius = 16.0f, .strength = 0.0f },
    });
    locus_cleanup(image_free) struct image ao_k0 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &ao_k0, 10, 10, amb_col, 2);
    engine_check_px(test_loc_here(), &ao_k0, 33, 32, amb_col, 2);

    // Control check: non-zero radius and strength darkens wall crease at (33, 32).
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = amb_col, .intensity = 1.0f } },
        .ao = { .radius = 16.0f, .strength = 0.8f },
    });
    locus_cleanup(image_free) struct image ao_on = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_lt(image_at(&ao_on, 33, 32)->r, 140);

    // 4. crisp_obj_alpha = true with alpha_cut = 1.0f preserves fully opaque sprite (alpha == 1.0).
    render_light_clear(rl);
    render_light_set_quality(rl, (struct render_light_opts) {
        .alpha_cut = 1.0f, .crisp_obj_alpha = true, .disable_contact_ao = true,
    });
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black(), .intensity = 0.0f } },
    });
    uint32_t opaque_spr = light_make_solid_tex(rgba_white());
    render_light_obj_tex(rl, opaque_spr, render_proj_rect(make_rect(24, 24, 16, 16)),
            (struct render_tex_opts) {0}, 10.0f, 1.0f);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(12.0, 32.0), .z = 5.0f, .radius = 48.0f, .center = rgba_white(),
    });
    locus_cleanup(image_free) struct image crisp1 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &crisp1, 48, 32, rgba_black(), 2);
    expect_gt(image_at(&crisp1, 18, 32)->r, 120);

    render_tex_free(opaque_spr);
    render_light_free(rl);
    render_target_free(roof);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_style_bands_scope_soft_and_per_light(void)
{
    struct dim vp = make_dim(128, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = vp, .area = make_rect(0, 0, vp.w, vp.h), .fmt = render_target_fmt_r8,
    });
    render_target_begin(roof, rgba_black());
    {
        render_layer l = render_layer_push(1);
        render_rect(l, make_rect(0, 0, 64, 64), (struct render_rect_opts) {
            .fill = rgba_white(),
        });
        render_layer_pop();
    }
    render_target_end();

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp, .world_area = render_proj_rect(make_rect(0, 0, vp.w, vp.h)),
        .disable_contact_ao = true, .disable_obj_shadows = true,
    });
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = rgba_white(), .intensity = 0.05f },
            .in  = { .color = rgba_white(), .intensity = 0.05f },
        },
        .roof_mask = roof,
        .roof_area = render_proj_rect(make_rect(0, 0, vp.w, vp.h)),
    });

    // Two non-overlapping identical smooth point lights: left (indoors, x=16) and right (outdoors, x=80).
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(16.0, 32.0), .z = 4.0f, .radius = 28.0f,
        .falloff = 1.0f, .center = rgba_white(), .intensity = 0.95f,
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(80.0, 32.0), .z = 4.0f, .radius = 28.0f,
        .falloff = 1.0f, .center = rgba_white(), .intensity = 0.95f,
    });
    render_light_solve(rl);

    locus_cleanup(image_free) struct image smooth_img = light_composite_read(
            vp, rl, albedo, rgba_black(),
            (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // 1. Scope = Indoors: left half (roof == 1) bands into plateaus, right half (roof == 0) stays identical to smooth.
    locus_cleanup(image_free) struct image indoors_img = light_composite_read(
            vp, rl, albedo, rgba_black(),
            (struct render_light_composite_opts) {
                .shoulder_knee = 1.0f,
                .style_bands = 3,
                .scope = render_light_bands_indoors,
                .band_soft = 0.0f,
            });
    int smooth_l = 0, ind_l = 0, out_mismatch = 0;
    for (uint32_t x = 18; x < 42; ++x) {
        if (image_at(&smooth_img, x, 32)->r != image_at(&smooth_img, x + 1, 32)->r) smooth_l++;
        if (image_at(&indoors_img, x, 32)->r != image_at(&indoors_img, x + 1, 32)->r) ind_l++;
    }
    for (uint32_t x = 82; x < 106; ++x) {
        int dr = abs((int) image_at(&smooth_img, x, 32)->r - (int) image_at(&indoors_img, x, 32)->r);
        if (dr > 1) out_mismatch++;
    }
    expect_gt(smooth_l, ind_l + 5);
    expect_eq(out_mismatch, 0);

    // 2. Band Softness: soft = 1.0 produces strictly more intermediate gradient steps than soft = 0.0.
    locus_cleanup(image_free) struct image soft_img = light_composite_read(
            vp, rl, albedo, rgba_black(),
            (struct render_light_composite_opts) {
                .shoulder_knee = 1.0f,
                .style_bands = 3,
                .scope = render_light_bands_all,
                .band_soft = 1.0f,
            });
    int soft_l = 0;
    for (uint32_t x = 18; x < 42; ++x) {
        if (image_at(&soft_img, x, 32)->r != image_at(&soft_img, x + 1, 32)->r) soft_l++;
    }
    expect_gt(soft_l, ind_l + 3);

    // 3. Scope = Local Lights disables global Pass 4 banding cleanly; per-light style_bands=3
    //    bands only the left light while leaving the right light completely smooth.
    locus_cleanup(image_free) struct image skip_global_img = light_composite_read(
            vp, rl, albedo, rgba_black(),
            (struct render_light_composite_opts) {
                .shoulder_knee = 1.0f,
                .style_bands = 3,
                .scope = render_light_bands_lights,
            });
    int skip_mismatch = 0;
    for (uint32_t x = 18; x < 42; ++x) {
        int dr = abs((int) image_at(&smooth_img, x, 32)->r - (int) image_at(&skip_global_img, x, 32)->r);
        if (dr > 1) skip_mismatch++;
    }
    expect_eq(skip_mismatch, 0);

    render_light_srcs_clear(rl);
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(16.0, 32.0), .z = 4.0f, .radius = 28.0f,
        .falloff = 1.0f, .center = rgba_white(), .intensity = 0.95f,
        .style_bands = 3, .band_soft = 0.0f,
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(80.0, 32.0), .z = 4.0f, .radius = 28.0f,
        .falloff = 1.0f, .center = rgba_white(), .intensity = 0.95f,
        .style_bands = 0,
    });
    locus_cleanup(image_free) struct image per_light_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    int pl_l = 0, pl_r = 0;
    for (uint32_t x = 18; x < 42; ++x) {
        if (image_at(&per_light_img, x, 32)->r != image_at(&per_light_img, x + 1, 32)->r) pl_l++;
        if (image_at(&per_light_img, x + 64, 32)->r != image_at(&per_light_img, x + 65, 32)->r) pl_r++;
    }
    expect_gt(pl_r, pl_l + 5);

    render_light_free(rl);
    render_target_free(roof);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_roof_corner_penumbra_smooth(void)
{
    const struct dim vp = make_dim(256, 256);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    // Reproduces the outdoor NW shadow corner of a closed roofed building [39..53]x[15..26]
    // (h = 3.0) under low oblique soft sun (d_hat ~ (+0.88, -0.47), elev ~ 17 deg,
    // angular_radius = 0.08 rad) with bilateral denoise enabled.
    const struct render_proj cam = make_render_proj(29.0, 18.2, 3.6, 3.2);
    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = cam,
        .disable_obj_shadows = true,
        .disable_contact_ao = true,
        .hard_wall_shadows = false,
        .denoise_shadows = true,
    });
    require_not_null(rl);

    const struct render_proj roof_area = make_render_proj(38.5, 14.5, 15.0, 12.0);
    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(960, 768),
        .area = make_rect(0, 0, 960, 768),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_r8,
    });
    require_not_null(roof);
    locus_cleanup(poly_free) struct poly rp = {0};
    const struct pt rpts[4] = {
        make_pt(39.0, 15.0), make_pt(53.0, 15.0),
        make_pt(53.0, 26.0), make_pt(39.0, 26.0),
    };
    poly_add_ring(&rp, rpts, 4, poly_ring_outer);
    render_target_begin(roof, rgba_black());
    render_layer l = render_layer_push(1);
    render_poly(l, &rp, (struct render_poly_opts) {
        .color = rgba_white(),
        .area = roof_area,
    });
    render_layer_pop();
    render_target_end();

    for (size_t i = 0; i < array_len(rpts); ++i) {
        render_light_wall(rl, (struct render_light_wall) {
            .a = rpts[i],
            .b = rpts[(i + 1) % array_len(rpts)],
            .height = 3.0f,
        });
    }

    struct render_light_env env = {
        .ambient = {
            .out = { .color = rgba_white(), .intensity = 0.0f },
            .in = { .color = rgba_white(), .intensity = 0.0f },
        },
        .roof_mask = roof,
        .roof_area = roof_area,
        .roof_height = 3.0f,
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 1.0f,
            .indoor_atten = 0.0f,
            .azimuth = 2.65f,
            .elevation = 0.30f,
            .angular_radius = 0.08f,
        },
    };
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image img_in100 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    env.sun.indoor_atten = 1.0f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image img_in0 = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // 1. Solid corner penumbra must be invariant to sun.indoor_atten (no centerline
    //    eval_roof_transit cliff or coarse stair-steps cutting across outdoor rays).
    int max_diff = 0;
    for (uint32_t y = 0; y < vp.h; ++y) {
        for (uint32_t x = 0; x < vp.w; ++x) {
            int d = abs((int) image_at(&img_in100, x, y)->r - (int) image_at(&img_in0, x, y)->r);
            if (d > max_diff) max_diff = d;
        }
    }
    expect_le(max_diff, 2);

    // 2. Soft roof-edge shadow must transition smoothly across the projected west roof edge
    //    (no unjittered 20% center-tap step discontinuity in eval_roof_sun_vis).
    //    With exact 3D elliptical sun projection (el=0.30, ang=0.08, h=3.0), full umbra
    //    begins past x = 39.0 - (3.0 / (tan(0.30)+tan(0.08))) * (-cos(2.65)) = 32.21 (~px 228).
    int max_horiz_step = 0;
    for (uint32_t x = 16; x + 4 < 245; ++x) {
        int step = abs((int) image_at(&img_in0, x + 4, 210)->r - (int) image_at(&img_in0, x, 210)->r);
        if (step > max_horiz_step) max_horiz_step = step;
    }
    expect_gt(image_at(&img_in0, 16, 210)->r, 230);  // sunlit left of west roof shadow
    expect_lt(image_at(&img_in0, 245, 210)->r, 20);  // full 3D umbra inside roof shadow
    expect_le(max_horiz_step, 18);

    render_light_free(rl);
    render_target_free(roof);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


static void t_light_joint_bleed_and_distant_wall_seal(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
        .area = make_rect(0, 0, vp.w, vp.h),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_r8,
    });
    require_not_null(roof);

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = render_proj_rect(make_rect(0, 0, vp.w, vp.h)),
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    // 1. bleed > 0 consistency across the soft-sun roof-penumbra use_joint boundary:
    //    Roof [16..40]x[0..64] at h=10 under sun (+X, slope=0.5, ang=0.06) casts a soft
    //    south roof edge across y=64 at x=48 (s_roof=20 -> q_roof=(28, 64)). A vertical
    //    wall at x=44 with bleed=8 lets x=48 (4 units past wall < bleed) stay lit in BOTH
    //    the joint penumbra (y=64) and non-joint outdoors (y=72), with zero dark notch.
    render_target_begin(roof, rgba_black());
    {
        render_layer l = render_layer_push(1);
        render_rect(l, make_rect(16, 0, 24, 64), (struct render_rect_opts) { .fill = rgba_white() });
        render_layer_pop();
    }
    render_target_end();

    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(44.0, 0.0), .b = make_pt(44.0, 128.0),
        .height = INFINITY, .opacity = 1.0f, .bleed = 8.0f,
    });
    render_light_set_env(rl, (struct render_light_env) {
        .roof_mask = roof,
        .roof_area = render_proj_rect(make_rect(0, 0, vp.w, vp.h)),
        .roof_height = 10.0f,
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.0f, .elevation = atanf(0.5f), .angular_radius = 0.06f,
            .indoor_atten = 0.0f,
        },
    });
    locus_cleanup(image_free) struct image bleed_img = light_solve_and_read(vp, rl, albedo, comp);

    // Deep under roof shadow (48, 54) is dark; past roof penumbra (48, 72) is full sun;
    // right on the soft penumbra center (48, 64) where use_joint==true, bleed=8 keeps it lit (~half sun).
    expect_lt(image_at(&bleed_img, 48, 54)->r, 10);
    expect_gt(image_at(&bleed_img, 48, 64)->r, 120);
    expect_gt(image_at(&bleed_img, 48, 72)->r, 240);
    // Beyond bleed distance (x=56 is 12 units past x=44 > bleed=8), wall shadows normally.
    expect_lt(image_at(&bleed_img, 56, 72)->r, 10);

    // 2. Finite wall (h >= roof_height) placed past s_roof is NOT falsely sealed as infinite:
    //    Roof [40..80]x[16..112] at h=8 under sun (+X, slope=0.5 -> s_roof=16).
    //    At indoor receiver P=(54, 64), q_roof=(38, 64) clears the west roof edge (x=40),
    //    while s_roof - roof_back = 13 -> (41, 64) lies under the roof. A distant courtyard
    //    wall at x=20 (x_hit=34 >> s_roof + roof_back, h=10 < z_ray=17) must be cleared!
    render_target_begin(roof, rgba_black());
    {
        render_layer l = render_layer_push(1);
        render_rect(l, make_rect(40, 16, 40, 96), (struct render_rect_opts) { .fill = rgba_white() });
        // Second small roof [30..36]x[16..112] paired with parapet wall at x=30 (h=12.5)
        // exercises eval_sun_roof_walls_joint()'s s_w <= s_r + roof_back parapet guard at P=(56, 64).
        render_rect(l, make_rect(30, 16, 6, 96), (struct render_rect_opts) { .fill = rgba_white() });
        render_layer_pop();
    }
    render_target_end();

    render_light_walls_clear(rl);
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(20.0, 16.0), .b = make_pt(20.0, 112.0),
        .height = 10.0f, .opacity = 1.0f,
    });
    struct render_light_env env2 = {
        .roof_mask = roof,
        .roof_area = render_proj_rect(make_rect(0, 0, vp.w, vp.h)),
        .roof_height = 8.0f,
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.0f, .elevation = atanf(0.5f), .angular_radius = 0.0f,
            .indoor_atten = 0.0f,
        },
    };
    // 2a. Hard sun (wall_vertical_occ): ray at (54, 64) clears wall at x=20 (h=10 < z_ray=17).
    render_light_set_env(rl, env2);
    locus_cleanup(image_free) struct image hard_far = light_solve_and_read(vp, rl, albedo, comp);
    expect_gt(image_at(&hard_far, 54, 64)->r, 230);
    // Nearby pixel (28, 64) at x_hit=8 (z_ray=4 < h=10) is still shadowed by the wall.
    expect_lt(image_at(&hard_far, 28, 64)->r, 10);

    // 2b. Soft sun (wall_classify_height + wall_vertical_occ): (54, 64) still clears x=20.
    env2.sun.angular_radius = 0.03f;
    render_light_set_env(rl, env2);
    locus_cleanup(image_free) struct image soft_far = light_solve_and_read(vp, rl, albedo, comp);
    expect_gt(image_at(&soft_far, 54, 64)->r, 230);

    // 2c. Joint soft-sun parapet wall at x=30 (h=12.0 > roof_height=8) past s_r=16:
    //     At P=(55, 64) (p.x=55.5 -> q_roof=39.5 inside soft penumbra of x=40 -> use_joint==true),
    //     s_w=25.5 > s_r + roof_back=19 and z_hit=12.75 > h=12.0, so rays clear the parapet
    //     even though s_w - roof_back lands under the secondary roof [30..36].
    render_light_walls_clear(rl);
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(30.0, 16.0), .b = make_pt(30.0, 112.0),
        .height = 12.0f, .opacity = 1.0f,
    });
    env2.sun.angular_radius = 0.06f;
    render_light_set_env(rl, env2);
    locus_cleanup(image_free) struct image joint_parapet = light_solve_and_read(vp, rl, albedo, comp);
    expect_gt(image_at(&joint_parapet, 55, 64)->r, 120);

    render_light_free(rl);
    render_target_free(roof);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_wall_bvh_and_ao_grid(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    const struct render_proj world = make_render_proj(20.0, 20.0, 40.0, 40.0);
    const struct render_light_opts opts = {
        .viewport = vp,
        .world_area = world,
    };
    const struct render_light_env env = {
        .ambient = { .out = { .color = rgba_white(), .intensity = 0.40f } },
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 0.80f,
            .azimuth = 0.0f,
            .elevation = atanf(0.5f),
            .angular_radius = 0.04f,
        },
        .ao = { .radius = 3.0f, .strength = 0.85f },
    };

    // Active walls that actually influence world_area [20..60] x [20..60].
    const struct render_light_wall active_walls[] = {
        // Upstream finite-height wall at x=15 whose shadow (len ~ 8.7) reaches x=20..23.7,
        // while staying beyond ao.radius = 3.0 from world_area [20..60].
        { .a = make_pt(15.0, 30.0), .b = make_pt(15.0, 50.0), .height = 4.0f, .opacity = 1.0f },
        // In-view opaque wall casting both AO and local/sun shadows.
        { .a = make_pt(35.0, 30.0), .b = make_pt(35.0, 50.0), .height = 2.0f, .opacity = 1.0f },
    };
    const struct render_light_src src = {
        .pos = make_pt(30.0, 40.0),
        .z = 3.0f,
        .radius = 12.0f,
        .source_radius = 0.5f,
        .center = make_rgba(255, 220, 160, 255),
        .intensity = 1.0f,
    };

    struct render_light *rl_culled = render_light_alloc(opts);
    struct render_light *rl_ref = render_light_alloc(opts);
    require_not_null(rl_culled);
    require_not_null(rl_ref);

    render_light_set_env(rl_culled, env);
    render_light_set_env(rl_ref, env);
    for (size_t i = 0; i < array_len(active_walls); ++i) {
        render_light_wall(rl_culled, active_walls[i]);
        render_light_wall(rl_ref, active_walls[i]);
    }
    // Add walls outside AO reach, outside local radius, downstream of sun, or far upstream finite.
    render_light_wall(rl_culled, (struct render_light_wall) {
        .a = make_pt(5.0, 30.0), .b = make_pt(5.0, 50.0), .height = 1.0f, .opacity = 1.0f,
    });
    render_light_wall(rl_culled, (struct render_light_wall) {
        .a = make_pt(70.0, 25.0), .b = make_pt(70.0, 55.0), .height = 5.0f, .opacity = 1.0f,
    });
    for (size_t i = 0; i < 12U; ++i) {
        double y = 100.0 + (double) i * 10.0;
        render_light_wall(rl_culled, (struct render_light_wall) {
            .a = make_pt(100.0, y), .b = make_pt(120.0, y), .height = 3.0f, .opacity = 1.0f,
        });
    }
    render_light_add(rl_culled, src);
    render_light_add(rl_ref, src);

    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };
    locus_cleanup(image_free) struct image img_culled = light_solve_and_read(vp, rl_culled, albedo, comp);
    locus_cleanup(image_free) struct image img_ref = light_solve_and_read(vp, rl_ref, albedo, comp);

    // BVH + sun frustum + AO grid culling dropped all unreachable walls while matching pixel output.
    expect_eq(rl_culled->gpu.sun_walls.cnt, 2U);
    expect_eq(rl_culled->gpu.ao.wall_cnt, 1U);
    require(expect_eq(rl_culled->gpu.lights.len, 1U));
    expect_eq(rl_culled->gpu.lights.v[0].wall_slice[1], 1U);
    expect_mem_eq(img_culled.px, img_ref.px, (size_t) vp.w * vp.h * sizeof(struct rgba));

    render_light_free(rl_culled);
    render_light_free(rl_ref);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_h_batch_coalescing_and_layer_flush(void)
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

    uint32_t tex_a = light_make_solid_tex(rgba_white());
    uint32_t tex_b = light_make_solid_tex(rgba_white());

    // Consecutive same-texture quads coalesce into 1 command; different tex/poly split.
    render_light_obj_tex(rl, tex_a, render_proj_rect(make_rect(10, 20, 8, 8)),
            (struct render_tex_opts) {0}, 6.0f, 1.0f);
    render_light_obj_tex(rl, tex_a, render_proj_rect(make_rect(10, 40, 8, 8)),
            (struct render_tex_opts) {0}, 6.0f, 1.0f);
    expect_eq(rl->h_batch.cmds.len, 1U);
    expect_eq(rl->h_batch.cmds.v[0].cnt, 12U);

    render_light_obj_tex(rl, tex_b, render_proj_rect(make_rect(10, 60, 8, 8)),
            (struct render_tex_opts) {0}, 6.0f, 1.0f);
    expect_eq(rl->h_batch.cmds.len, 2U);

    locus_cleanup(poly_free) struct poly pbox = {0};
    poly_add_rect(&pbox, 10.0, 80.0, 8.0, 8.0, poly_ring_outer);
    render_light_obj_poly(rl, &pbox, 6.0f, 1.0f);
    expect_eq(rl->h_batch.cmds.len, 3U);

    // Scratch layer flushes immediately inside render_light_obj_layer() so clearing
    // the scratch RT right afterward preserves the stamped object height.
    struct render_target *layer_rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128), .fmt = render_target_fmt_srgb8, .samples = 0,
    });
    require_not_null(layer_rt);
    render_target_begin(layer_rt, rgba_nil());
    {
        render_layer l = render_layer_push(1);
        render_rect(l, make_rect(10, 100, 8, 8), (struct render_rect_opts) { .fill = rgba_white() });
        render_layer_pop();
    }
    render_target_end();
    render_light_obj_layer(rl, layer_rt, render_proj_nil(), 6.0f, 1.0f);
    expect_eq(rl->h_batch.cmds.len, 0U);

    render_target_begin(layer_rt, rgba_nil());
    render_target_end();

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.0f, .elevation = atanf(0.5f),
        },
    });

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_eq(rl->h_batch.cmds.len, 0U);
    expect_lt(image_at(&img, 24, 24)->r, 15);
    expect_lt(image_at(&img, 24, 64)->r, 15);
    expect_lt(image_at(&img, 24, 84)->r, 15);
    expect_lt(image_at(&img, 24, 104)->r, 15);
    expect_gt(image_at(&img, 24, 10)->r, 230);

    render_target_free(layer_rt);
    render_tex_free(tex_a);
    render_tex_free(tex_b);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


struct light_test_stamp_state
{
    const struct poly *obj;
    float height;
    uint32_t calls;
};

static void light_test_stamp_cb(
        struct render_light *baker, struct render_proj pad_area, void *raw)
{
    (void) pad_area;
    struct light_test_stamp_state *st = raw;
    st->calls++;
    if (st->obj) render_light_obj_poly(baker, st->obj, st->height, 1.0f);
}

static struct image light_cache_composite_read(
        struct dim vp,
        const struct render_light_cache *c,
        const struct render_target *albedo,
        struct render_light_composite_opts opts)
{
    struct render_target *out = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
        .fmt = render_target_fmt_srgb8,
        .samples = 0,
    });
    assert(out);

    render_target_begin(out, rgba_black());
    render_layer l = render_layer_push(1);
    render_light_cache_composite(l, c, albedo, make_rect(0, 0, vp.w, vp.h), opts);
    render_layer_pop();
    render_target_end();

    struct image img = render_target_read(out);
    render_target_free(out);
    assert(!image_is_nil(img));
    return img;
}

static void t_light_cache_lod_lru_fallback_budget_stub(void)
{
    engine_test_begin();

    struct render_target *albedo = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(albedo);

    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 16U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .cpu_budget = 0,
        .gpu_budget = 0,
    });
    require_not_null(c);

    // 1. Dyadic zoom-LOD hysteresis (k in [-3..+3], deadband +-0.65 octaves).
    struct render_light_cache_view v = {
        .viewport = make_dim(128, 128),
        .world_area = make_render_proj(0.5, 0.5, 2.0, 2.0),
        .focus_world = make_pt(1.5, 1.5),
        .target_ppc = 64.0f,
    };
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), 0);

    v.target_ppc = (float) (64.0 * exp2(0.55));
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), 0);

    v.target_ppc = (float) (64.0 * exp2(-0.55));
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), 0);

    v.target_ppc = (float) (64.0 * exp2(0.75));
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), 1);

    v.target_ppc = (float) (64.0 * exp2(0.45));
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), 1);

    v.target_ppc = 4.0f;
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), -3);

    v.target_ppc = 1024.0f;
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), 3);

    // 2. Regional box and ray-corridor invalidation on 3x3 tiles at k = 0.
    render_light_cache_free(c);
    c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 9U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
    });
    require_not_null(c);
    v = (struct render_light_cache_view) {
        .viewport = make_dim(768, 768),
        .world_area = make_render_proj(0.0, 0.0, 12.0, 12.0),
        .focus_world = make_pt(2.0, 2.0),
        .target_ppc = 64.0f,
    };
    render_light_cache_solve(c, v, nullptr, nullptr);
    uint64_t b0 = render_light_cache_baked_count(c);
    expect_eq(b0, 9ULL);
    expect_eq(render_light_cache_resident_count(c), 9U);

    // Steady solve does 0 bakes.
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), b0);

    // Single interior box at (1, 1) dirties only tile (0, 0).
    render_light_cache_invalidate_box(c, make_bbox(1.0, 1.0, 1.5, 1.5), false);
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), b0 + 1ULL);
    b0 = render_light_cache_baked_count(c);

    // Ray corridor along +X from (1, 1)..(1.5, 1.5) dirties row ty=0 (3 tiles), not ty=1..2.
    render_light_cache_invalidate_ray_corridor(
            c, make_bbox(1.0, 1.0, 1.5, 1.5), make_pt(1.0, 0.0), 0.0, bbox_nil());
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), b0 + 3ULL);
    b0 = render_light_cache_baked_count(c);

    // Clipping corridor to [0..4] invalidates only tile (0, 0).
    render_light_cache_invalidate_ray_corridor(
            c, make_bbox(1.0, 1.0, 1.5, 1.5), make_pt(1.0, 0.0), 0.0,
            make_bbox(0.0, 0.0, 3.5, 3.5));
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), b0 + 1ULL);

    // 3. Progressive budget > 0 bakes >= 1 tile nearest focus per step until pending == 0.
    render_light_cache_invalidate_all(c, false);
    render_light_cache_set_budget(c, 1ULL, 1ULL);
    v = (struct render_light_cache_view) {
        .viewport = make_dim(256, 256),
        .world_area = make_render_proj(2.0, 2.0, 4.0, 4.0),
        .focus_world = make_pt(2.5, 2.5),
        .target_ppc = 64.0f,
    };
    b0 = render_light_cache_baked_count(c);
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), b0 + 1ULL);
    expect_eq(render_light_cache_pending(c), 3U);
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), b0 + 2ULL);
    expect_eq(render_light_cache_pending(c), 2U);
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), b0 + 3ULL);
    expect_eq(render_light_cache_pending(c), 1U);
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), b0 + 4ULL);
    expect_eq(render_light_cache_pending(c), 0U);

    // 4. LRU eviction & non-GL composite stub.
    render_light_cache_set_budget(c, 0, 0);
    v.world_area = make_render_proj(12.0, 12.0, 8.0, 8.0);
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_le(render_light_cache_resident_count(c), 9U);

    render_layer l = render_layer_push(1);
    render_light_cache_composite(
            l, c, albedo, make_rect(0, 0, 128, 128),
            (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    render_layer_pop();

    render_light_cache_free(c);
    render_target_free(albedo);
    engine_test_end();
}

static void t_light_cache_gl_seam_fallback_and_dyn_overlay(void)
{
    const struct dim vp = make_dim(256, 256);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));
    uint64_t vram0 = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    const struct render_proj view_w = make_render_proj(2.0, 2.0, 4.0, 4.0);

    locus_cleanup(poly_free) struct poly obj = {0};
    poly_add_rect(&obj, 3.6, 3.4, 0.8, 0.5, poly_ring_outer);
    struct light_test_stamp_state st = { .obj = &obj, .height = 2.0f };

    struct render_light_env env = {
        .ambient = { .out = { .color = make_rgba(25, 30, 40, 255), .intensity = 0.25f } },
        .sun = {
            .on = true, .color = make_rgba(255, 240, 210, 255), .intensity = 0.8f,
            .azimuth = 0.45f, .elevation = 0.8f, .angular_radius = 0.04f,
        },
        .ao = { .radius = 0.5f, .strength = 0.3f },
    };
    struct render_light_wall w = {
        .a = make_pt(3.5, 4.0), .b = make_pt(4.5, 4.0), .height = 3.0f, .opacity = 1.0f,
    };
    struct render_light_src src = {
        .pos = make_pt(3.8, 3.2), .z = 1.8f, .radius = 2.4f, .source_radius = 0.35f,
        .center = make_rgba(255, 190, 110, 255), .intensity = 1.4f,
    };
    struct render_light_opts qopts = {
        .viewport = vp,
        .world_area = view_w,
        .overscan = 4.0f,
        .denoise_shadows = true,
        .soft_obj_shadows = true,
    };
    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    // 1. Cross-tile seam & full parity vs untiled reference (4 tiles meeting at (4.0, 4.0) == px (128, 128)).
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 8U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .quality = qopts,
    });
    require_not_null(c);
    render_light_cache_set_env(c, env);
    render_light_cache_wall(c, w);
    render_light_cache_add(c, src);

    struct render_light_cache_view cview = {
        .viewport = vp,
        .world_area = view_w,
        .focus_world = make_pt(4.0, 4.0),
        .target_ppc = 64.0f,
    };
    render_light_cache_solve(c, cview, light_test_stamp_cb, &st);
    uint64_t baked0 = render_light_cache_baked_count(c);
    expect_eq(baked0, 4ULL);

    struct render_light_opts ref_opts = qopts;
    ref_opts.noise_offset = (typeof(ref_opts.noise_offset)) { 128.0f, -384.0f };
    struct render_light *ref = render_light_alloc(ref_opts);
    require_not_null(ref);
    render_light_set_env(ref, env);
    render_light_wall(ref, w);
    render_light_add(ref, src);
    render_light_obj_poly(ref, &obj, st.height, 1.0f);

    locus_cleanup(image_free) struct image tile_img =
        light_cache_composite_read(vp, c, albedo, comp);
    locus_cleanup(image_free) struct image ref_img =
        light_solve_and_read(vp, ref, albedo, comp);

    int inner_max_diff = 0;
    int seam_diff = 0;
    for (uint32_t y = 0; y < (uint32_t) vp.h; ++y) {
        for (uint32_t x = 0; x < (uint32_t) vp.w; ++x) {
            struct rgba a = *image_at(&tile_img, x, y);
            struct rgba b = *image_at(&ref_img, x, y);
            int d = locus_max(
                    locus_max(abs((int) a.r - (int) b.r), abs((int) a.g - (int) b.g)),
                    locus_max(abs((int) a.b - (int) b.b), abs((int) a.a - (int) b.a)));
            if (x >= 4U && x < (uint32_t) vp.w - 4U &&
                y >= 4U && y < (uint32_t) vp.h - 4U)
            {
                inner_max_diff = locus_max(inner_max_diff, d);
            }
            if ((x >= 126U && x <= 130U) || (y >= 126U && y <= 130U))
                seam_diff = locus_max(seam_diff, d);
        }
    }
    expect_le(seam_diff, 2);
    expect_le(inner_max_diff, 2);

    // 2. Stationary-height dynamic light overlay: 0 static bakes and 0 extra height stamps during drag.
    uint32_t stamps_before_dyn = st.calls;
    static constexpr struct pt dyn_pts[] = {
        { 3.0, 4.8 }, { 4.8, 4.6 }, { 5.0, 3.0 },
    };
    for (size_t i = 0; i < array_len(dyn_pts); ++i) {
        struct render_light_src dsrc = {
            .pos = dyn_pts[i], .z = 1.5f, .radius = 1.8f, .source_radius = 0.25f,
            .center = make_rgba(80, 180, 255, 255), .intensity = 1.3f,
        };
        render_light_cache_dyn_clear(c);
        render_light_cache_dyn_add(c, dsrc);
        render_light_cache_solve(c, cview, light_test_stamp_cb, &st);
        expect_eq(render_light_cache_baked_count(c), baked0);
        expect_eq(st.calls, stamps_before_dyn + 1U);

        locus_cleanup(image_free) struct image tdyn =
            light_cache_composite_read(vp, c, albedo, comp);
        uint32_t px = (uint32_t) lround((dyn_pts[i].x - view_w.x) * 64.0);
        uint32_t py = (uint32_t) lround((dyn_pts[i].y - view_w.y) * 64.0);
        expect_gt(image_at(&tdyn, px, py)->b, image_at(&tile_img, px, py)->b + 30);
    }

    render_light_cache_dyn_clear(c);
    render_light_cache_solve(c, cview, light_test_stamp_cb, &st);
    locus_cleanup(image_free) struct image restored =
        light_cache_composite_read(vp, c, albedo, comp);
    expect_mem_eq(tile_img.px, restored.px, (size_t) vp.w * vp.h * sizeof(struct rgba));

    // Dynamic light overlay exact E_static + E_dyn parity vs untiled render_light when
    // denoise_shadows = false and IGN phases match (source_radius = 0, soft_obj_shadows = false).
    qopts.denoise_shadows = false;
    qopts.soft_obj_shadows = false;
    render_light_cache_set_quality(c, (struct render_light_cache_opts) {
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .quality = qopts,
    });
    struct render_light_src crisp_dyn = {
        .pos = make_pt(3.0, 4.8), .z = 1.5f, .radius = 1.8f,
        .center = make_rgba(80, 180, 255, 255), .intensity = 1.3f,
    };
    render_light_cache_dyn_clear(c);
    render_light_cache_dyn_add(c, crisp_dyn);
    render_light_cache_solve(c, cview, light_test_stamp_cb, &st);
    locus_cleanup(image_free) struct image cdyn_crisp =
        light_cache_composite_read(vp, c, albedo, comp);

    ref_opts.denoise_shadows = false;
    ref_opts.soft_obj_shadows = false;
    render_light_set_quality(ref, ref_opts);
    render_light_dyn_clear(ref);
    render_light_dyn_add(ref, crisp_dyn);
    locus_cleanup(image_free) struct image rdyn_crisp =
        light_solve_and_read(vp, ref, albedo, comp);

    int crisp_diff = 0;
    for (uint32_t y = 4U; y < (uint32_t) vp.h - 4U; ++y) {
        for (uint32_t x = 4U; x < (uint32_t) vp.w - 4U; ++x) {
            struct rgba a = *image_at(&cdyn_crisp, x, y);
            struct rgba b = *image_at(&rdyn_crisp, x, y);
            int d = locus_max(
                    locus_max(abs((int) a.r - (int) b.r), abs((int) a.g - (int) b.g)),
                    abs((int) a.b - (int) b.b));
            crisp_diff = locus_max(crisp_diff, d);
        }
    }
    expect_le(crisp_diff, 3);

    // 3. Multi-LOD parent (Tier 2), child (Tier 3), and ambient (Tier 4) GPU fallbacks.
    render_light_free(ref);
    render_light_cache_free(c);

    c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 8U,
        .base_ppc = 64.0f,
        .overscan = 0.0f,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    require_not_null(c);
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(20, 220, 40, 255), .intensity = 1.0f } },
    });
    struct render_light_cache_view lod0 = {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 4.0, 4.0),
        .focus_world = make_pt(1.0, 1.0),
        .target_ppc = 64.0f,
    };
    render_light_cache_solve(c, lod0, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), 1ULL);

    // Switch to k = 1 with 1-tile budget after changing env to red: quadrant (0, 0) turns red,
    // while unbaked quadrants fall back to valid k = 0 green ancestor (Tier 2).
    render_light_cache_set_budget(c, 1ULL, 1ULL);
    render_light_cache_set_quality(c, (struct render_light_cache_opts) {
        .base_ppc = 64.0f,
        .overscan = 0.0f,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    cview = (struct render_light_cache_view) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 4.0, 4.0),
        .focus_world = make_pt(0.5, 0.5),
        .target_ppc = 128.0f,
    };
    // Make k=0 stay valid green while only 1 k=1 tile is baked via direct box/solve:
    // invalidate_all would mark k=0 dirty (still valid!), and Tier 1/2 uses valid=true.
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(220, 30, 30, 255), .intensity = 1.0f } },
    });
    render_light_cache_solve(c, cview, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), 1);
    expect_eq(render_light_cache_pending(c), 3U);

    locus_cleanup(image_free) struct image tier2 =
        light_cache_composite_read(vp, c, albedo, comp);
    expect_gt(image_at(&tier2, 32, 32)->r, 180);   // baked red (1, 0, 0)
    expect_gt(image_at(&tier2, 200, 200)->g, 180); // Tier 2 stale green ancestor (0, 0, 0)

    // Fresh cache with child (1, 0, 0) baked blue; then switch to k = 0 over [0..8] x [0..4]
    // with 1-tile budget focused at (6, 2): tile (0, 1, 0) bakes red while unbaked (0, 0, 0)
    // exercises Tier 3 child (1, 0, 0) blue in top-left and Tier 4 ambient red in bottom-right.
    render_light_cache_free(c);
    c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 8U,
        .base_ppc = 64.0f,
        .overscan = 0.0f,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(30, 60, 220, 255), .intensity = 1.0f } },
    });
    render_light_cache_solve(c, (struct render_light_cache_view) {
        .viewport = make_dim(128, 128),
        .world_area = make_render_proj(0.0, 0.0, 2.0, 2.0),
        .focus_world = make_pt(1.0, 1.0),
        .target_ppc = 128.0f,
    }, nullptr, nullptr);
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(200, 40, 40, 255), .intensity = 1.0f } },
    });
    render_light_cache_set_budget(c, 1ULL, 1ULL);
    render_light_cache_solve(c, (struct render_light_cache_view) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 8.0, 4.0),
        .focus_world = make_pt(6.0, 2.0),
        .target_ppc = 64.0f,
    }, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), 0);
    expect_eq(render_light_cache_pending(c), 1U);
    locus_cleanup(image_free) struct image tier34 =
        light_cache_composite_read(vp, c, albedo, comp);
    expect_gt(image_at(&tier34, 32, 64)->b, 160);   // Tier 3 child (1, 0, 0) blue in [0..2] x [0..2]
    expect_gt(image_at(&tier34, 96, 192)->r, 160);  // Tier 4 ambient fallback in [2..4] x [2..4]
    expect_gt(image_at(&tier34, 192, 128)->r, 160); // Tier 1 baked (0, 1, 0) red in [4..8] x [0..4]

    render_light_cache_free(c);
    render_target_free(albedo);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], vram0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cache_batch_sun_drag_and_parity(void)
{
    const struct dim vp = make_dim(768, 512);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));
    uint64_t vram0 = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    const struct render_proj view_w = make_render_proj(4.0, 4.0, 12.0, 8.0);

    locus_cleanup(poly_free) struct poly obj = {0};
    poly_add_rect(&obj, 9.6, 7.6, 1.2, 0.9, poly_ring_outer);
    struct light_test_stamp_state st_batch = { .obj = &obj, .height = 2.5f };
    struct light_test_stamp_state st_tile = { .obj = &obj, .height = 2.5f };

    struct render_light_env env = {
        .ambient = { .out = { .color = make_rgba(25, 30, 40, 255), .intensity = 0.25f } },
        .sun = {
            .on = true, .color = make_rgba(255, 240, 210, 255), .intensity = 0.75f,
            .azimuth = 0.35f, .elevation = 0.75f, .angular_radius = 0.0f,
        },
    };
    struct render_light_wall w = {
        .a = make_pt(7.5, 8.1), .b = make_pt(12.5, 8.1), .height = 3.0f, .opacity = 1.0f,
    };
    struct render_light_src src = {
        .pos = make_pt(6.25, 6.25), .z = 1.8f, .radius = 1.2f, .source_radius = 0.25f,
        .center = make_rgba(255, 190, 110, 255), .intensity = 1.25f,
    };
    struct render_light_opts qopts = {
        .viewport = vp,
        .world_area = view_w,
        .overscan = 4.0f,
        .disable_contact_ao = true,
        .hard_wall_shadows = true,
        .denoise_shadows = false,
        .soft_obj_shadows = false,
    };
    struct render_light_cache_view cview = {
        .viewport = vp,
        .world_area = view_w,
        .focus_world = make_pt(10.0, 8.0),
        .target_ppc = 64.0f,
    };
    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    struct render_light_cache *c_batch = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 16U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .quality = qopts,
    });
    require_not_null(c_batch);
    render_light_cache_set_env(c_batch, env);
    render_light_cache_wall(c_batch, w);
    // 1. Initial 3x2 batch bake at sun azimuth 0.35 stamps heights once (sun + obj + wall).
    render_light_cache_solve(c_batch, cview, light_test_stamp_cb, &st_batch);
    expect_eq(render_light_cache_baked_count(c_batch), 6ULL);
    expect_eq(render_light_cache_pending(c_batch), 0U);
    expect_eq(st_batch.calls, 1U);
    expect_not_null(c_batch->batch.rl);
    expect(c_batch->batch.heights_valid);
    expect(!c_batch->batch.walls_dirty);
    expect(!c_batch->batch.srcs_dirty);

    // 2. sun_drag env change keeps cached heights & walls intact (stamp_calls stays 1).
    env.sun.azimuth = 1.15f;
    render_light_cache_set_env(c_batch, env);
    expect(c_batch->batch.heights_valid);
    expect(!c_batch->batch.walls_dirty);
    expect(!c_batch->batch.srcs_dirty);

    render_light_cache_solve(c_batch, cview, light_test_stamp_cb, &st_batch);
    expect_eq(render_light_cache_baked_count(c_batch), 12ULL);
    expect_eq(render_light_cache_pending(c_batch), 0U);
    expect_eq(st_batch.calls, 1U);

    locus_cleanup(image_free) struct image batch_img =
        light_cache_composite_read(vp, c_batch, albedo, comp);

    // 3. Per-tile reference via progressive 1-tile baker must match batch output bit-for-bit.
    struct render_light_cache *c_tile = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 16U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .cpu_budget = 1ULL,
        .gpu_budget = 1ULL,
        .quality = qopts,
    });
    require_not_null(c_tile);
    render_light_cache_set_env(c_tile, env);
    render_light_cache_wall(c_tile, w);
    for (uint32_t i = 0; i < 6U; ++i)
        render_light_cache_solve(c_tile, cview, light_test_stamp_cb, &st_tile);
    expect_eq(render_light_cache_baked_count(c_tile), 6ULL);
    expect_eq(render_light_cache_pending(c_tile), 0U);
    expect_eq(st_tile.calls, 6U);

    locus_cleanup(image_free) struct image tile_img =
        light_cache_composite_read(vp, c_tile, albedo, comp);

    int max_diff = 0;
    for (uint32_t y = 0; y < (uint32_t) vp.h; ++y) {
        for (uint32_t x = 0; x < (uint32_t) vp.w; ++x) {
            struct rgba a = *image_at(&batch_img, x, y);
            struct rgba b = *image_at(&tile_img, x, y);
            int d = locus_max(
                    locus_max(abs((int) a.r - (int) b.r), abs((int) a.g - (int) b.g)),
                    locus_max(abs((int) a.b - (int) b.b), abs((int) a.a - (int) b.a)));
            max_diff = locus_max(max_diff, d);
        }
    }
    expect_eq(max_diff, 0);

    // 3b. Adding a static local light + invalidating updates srcs_dirty without re-stamping heights.
    render_light_cache_add(c_batch, src);
    render_light_cache_invalidate_all(c_batch, false);
    expect(c_batch->batch.heights_valid);
    expect(c_batch->batch.srcs_dirty);
    render_light_cache_solve(c_batch, cview, light_test_stamp_cb, &st_batch);
    expect_eq(st_batch.calls, 1U);
    expect(!c_batch->batch.srcs_dirty);

    render_light_cache_add(c_tile, src);
    render_light_cache_invalidate_all(c_tile, false);
    for (uint32_t i = 0; i < 6U; ++i)
        render_light_cache_solve(c_tile, cview, light_test_stamp_cb, &st_tile);

    locus_cleanup(image_free) struct image batch_src_img =
        light_cache_composite_read(vp, c_batch, albedo, comp);
    locus_cleanup(image_free) struct image tile_src_img =
        light_cache_composite_read(vp, c_tile, albedo, comp);
    int src_max_diff = 0;
    for (uint32_t y = 0; y < (uint32_t) vp.h; ++y) {
        for (uint32_t x = 0; x < (uint32_t) vp.w; ++x) {
            struct rgba a = *image_at(&batch_src_img, x, y);
            struct rgba b = *image_at(&tile_src_img, x, y);
            int d = locus_max(
                    locus_max(abs((int) a.r - (int) b.r), abs((int) a.g - (int) b.g)),
                    locus_max(abs((int) a.b - (int) b.b), abs((int) a.a - (int) b.a)));
            src_max_diff = locus_max(src_max_diff, d);
        }
    }
    expect_le(src_max_diff, 1);

    // 4. invalidate_box(..., dirty_dyn_heights = true) only clears batch.heights_valid on overlap.
    render_light_cache_invalidate_box(c_batch, make_bbox(-20.0, -20.0, -10.0, -10.0), true);
    expect(c_batch->batch.heights_valid);
    render_light_cache_invalidate_box(c_batch, make_bbox(9.0, 7.0, 10.0, 8.0), true);
    expect(!c_batch->batch.heights_valid);
    render_light_cache_solve(c_batch, cview, light_test_stamp_cb, &st_batch);
    expect_eq(st_batch.calls, 2U);
    expect(c_batch->batch.heights_valid);

    render_light_cache_free(c_tile);
    render_light_cache_free(c_batch);
    render_target_free(albedo);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], vram0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cache_full_pool_lod_convergence(void)
{
    engine_test_begin();

    // 1. Full 16-layer pool: fill k=1 (4x4), zoom out to k=0 (4x4 protecting all 16 k=1
    //    children), then zoom back in to k=1 (4x4 protecting k=0 parents).
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 16U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .cpu_budget = 1ULL,
        .gpu_budget = 1ULL,
    });
    require_not_null(c);

    struct render_light_cache_view v1 = {
        .viewport = make_dim(512, 512),
        .world_area = make_render_proj(0.0, 0.0, 8.0, 8.0),
        .focus_world = make_pt(4.0, 4.0),
        .target_ppc = 128.0f,
    };
    for (uint32_t step = 0; step < 32U; ++step) {
        render_light_cache_solve(c, v1, nullptr, nullptr);
        if (!render_light_cache_pending(c)) break;
    }
    expect_eq(render_light_cache_lod(c), 1);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_resident_count(c), 16U);

    struct render_light_cache_view v0 = {
        .viewport = make_dim(512, 512),
        .world_area = make_render_proj(0.0, 0.0, 16.0, 16.0),
        .focus_world = make_pt(8.0, 8.0),
        .target_ppc = 64.0f,
    };
    for (uint32_t step = 0; step < 32U; ++step) {
        render_light_cache_solve(c, v0, nullptr, nullptr);
        if (!render_light_cache_pending(c)) break;
    }
    expect_eq(render_light_cache_lod(c), 0);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_resident_count(c), 16U);

    for (uint32_t step = 0; step < 32U; ++step) {
        render_light_cache_solve(c, v1, nullptr, nullptr);
        if (!render_light_cache_pending(c)) break;
    }
    expect_eq(render_light_cache_lod(c), 1);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_resident_count(c), 16U);
    render_light_cache_free(c);

    // 2. Full 4-layer pool: k=0 -> k=1 where all 4 k=0 slots are ancestors of k=1 tiles.
    c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 4U,
        .base_ppc = 64.0f,
        .cpu_budget = 1ULL,
        .gpu_budget = 1ULL,
    });
    require_not_null(c);

    struct render_light_cache_view v4_0 = {
        .viewport = make_dim(512, 512),
        .world_area = make_render_proj(0.0, 0.0, 8.0, 8.0),
        .focus_world = make_pt(4.0, 4.0),
        .target_ppc = 64.0f,
    };
    for (uint32_t step = 0; step < 8U; ++step) {
        render_light_cache_solve(c, v4_0, nullptr, nullptr);
        if (!render_light_cache_pending(c)) break;
    }
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_resident_count(c), 4U);

    struct render_light_cache_view v4_1 = {
        .viewport = make_dim(256, 256),
        .world_area = make_render_proj(2.0, 2.0, 4.0, 4.0),
        .focus_world = make_pt(4.0, 4.0),
        .target_ppc = 128.0f,
    };
    for (uint32_t step = 0; step < 8U; ++step) {
        render_light_cache_solve(c, v4_1, nullptr, nullptr);
        if (!render_light_cache_pending(c)) break;
    }
    expect_eq(render_light_cache_lod(c), 1);
    expect_eq(render_light_cache_pending(c), 0U);

    render_light_cache_free(c);
    engine_test_end();
}

static void t_light_cache_oversubscribed_world_area(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 4U,
        .base_ppc = 64.0f,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    require_not_null(c);
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(40, 80, 120, 255), .intensity = 1.0f } },
    });

    // 1. Huge world_area (> 4096 visible tiles even at min_lod) finishes in 1 solve, pending == 0,
    //    and composite falls back cleanly to a single Tier-4 ambient quad.
    struct render_light_cache_view huge_v = {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 1e6, 1e6),
        .focus_world = make_pt(5e5, 5e5),
        .target_ppc = 64.0f,
    };
    render_light_cache_solve(c, huge_v, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), light_cache_min_lod);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_le(render_light_cache_baked_count(c), 4ULL);
    expect_le(render_light_cache_resident_count(c), 4U);

    uint64_t b0 = render_light_cache_baked_count(c);
    render_light_cache_solve(c, huge_v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), b0);
    expect_eq(render_light_cache_pending(c), 0U);

    locus_cleanup(image_free) struct image amb = light_cache_composite_read(
            vp, c, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    engine_check_px(test_loc_here(), &amb, 64, 64, make_rgba(40, 80, 120, 255), 2);

    // 2. Progressive budget with oversubscribed min_lod (8x8 = 64 tiles > cap = 4) converges in 4 steps.
    render_light_cache_free(c);
    c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 4U,
        .base_ppc = 64.0f,
        .cpu_budget = 1ULL,
        .gpu_budget = 1ULL,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    require_not_null(c);

    struct render_light_cache_view pv = {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 256.0, 256.0),
        .focus_world = make_pt(16.0, 16.0),
        .target_ppc = 64.0f,
    };
    for (uint32_t step = 0; step < 4U; ++step)
        render_light_cache_solve(c, pv, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), light_cache_min_lod);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_baked_count(c), 4ULL);

    render_light_cache_solve(c, pv, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), 4ULL);
    expect_eq(render_light_cache_pending(c), 0U);

    // Pan focus to opposite corner: converges to pending == 0 in 4 solves.
    pv.focus_world = make_pt(240.0, 240.0);
    for (uint32_t step = 0; step < 4U; ++step)
        render_light_cache_solve(c, pv, nullptr, nullptr);
    expect_eq(render_light_cache_pending(c), 0U);

    render_light_cache_free(c);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cache_invalidate_box_overscan(void)
{
    engine_test_begin();

    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 4U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .quality = (struct render_light_opts) {
            .disable_obj_shadows = false,
            .disable_contact_ao = true,
        },
    });
    require_not_null(c);

    struct render_light_cache_view v = {
        .viewport = make_dim(128, 128),
        .world_area = make_render_proj(0.5, 0.5, 2.0, 2.0),
        .focus_world = make_pt(1.5, 1.5),
        .target_ppc = 64.0f,
    };
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), 1ULL);

    // Tile (0, 0) pad box is [-0.125, 4.125]^2; (5.0, 1.0)-(5.5, 1.5) is outside gutter
    // but inside overscan (4.125 + 4.0 + 1/64). Only dirty_dyn_heights == true dirties it.
    render_light_cache_invalidate_box(c, make_bbox(5.0, 1.0, 5.5, 1.5), false);
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), 1ULL);

    render_light_cache_invalidate_box(c, make_bbox(5.0, 1.0, 5.5, 1.5), true);
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), 2ULL);

    // Beyond overscan (> 8.14): must not invalidate tile (0, 0).
    render_light_cache_invalidate_box(c, make_bbox(10.0, 1.0, 10.5, 1.5), true);
    render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), 2ULL);

    // Dynamic overlay fringe: with scale = 0.25 and overscan = 0.02 on a 128x128 / 2x2 view
    // (16 texels/world), raw pad = ceil(0.02 * 16) = 1 texel = 0.0625 world, so the
    // texel-aligned render_light_pad_area(c->dyn.rl) reaches x = 2.5625 while unaligned
    // bbox_pad(world, overscan) stops at 2.52.
    render_light_cache_set_quality(c, (struct render_light_cache_opts) {
        .base_ppc = 64.0f,
        .overscan = 0.02f,
        .quality = (struct render_light_opts) {
            .scale = 0.25f,
            .disable_obj_shadows = false,
            .disable_contact_ao = true,
        },
    });
    render_light_cache_dyn_add(c, (struct render_light_src) {
        .pos = make_pt(1.5, 1.5), .radius = 1.0f, .center = rgba_white(),
    });
    render_light_cache_solve(c, v, nullptr, nullptr);
    require_not_null(c->dyn.rl);
    expect(c->dyn.height.has);
    expect(!c->dyn.dirty_heights);
    struct render_proj dpa = render_light_pad_area(c->dyn.rl);
    expect_gt(dpa.x + dpa.w, 2.55);

    render_light_cache_invalidate_box(c, make_bbox(2.53, 1.0, 2.55, 1.5), true);
    expect(c->dyn.dirty_heights);

    render_light_cache_solve(c, v, nullptr, nullptr);
    expect(!c->dyn.dirty_heights);

    render_light_cache_invalidate_box(c, make_bbox(2.60, 1.0, 2.65, 1.5), true);
    expect(!c->dyn.dirty_heights);

    render_light_cache_free(c);
    engine_test_end();
}

static void t_light_cache_dyn_scale_retains_shadow(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));
    uint64_t vram0 = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    const struct render_proj view_w = make_render_proj(0.0, 0.0, 2.0, 2.0);

    locus_cleanup(poly_free) struct poly obj = {0};
    poly_add_rect(&obj, 0.9, 0.75, 0.2, 0.5, poly_ring_outer);
    struct light_test_stamp_state st = { .obj = &obj, .height = 10.0f };

    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 4U,
        .base_ppc = 64.0f,
        .overscan = 0.0f,
        .quality = (struct render_light_opts) {
            .scale = 1.0f,
            .disable_contact_ao = true,
            .soft_obj_shadows = false,
            .denoise_shadows = false,
        },
    });
    require_not_null(c);
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_black() } },
    });
    render_light_cache_dyn_add(c, (struct render_light_src) {
        .pos = make_pt(0.5, 1.0), .z = 1.0f, .radius = 1.4f,
        .center = rgba_white(), .intensity = 1.0f,
    });

    const struct render_light_cache_view cview = {
        .viewport = vp,
        .world_area = view_w,
        .focus_world = make_pt(1.0, 1.0),
        .target_ppc = 64.0f,
    };
    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    static constexpr float scales[] = { 1.0f, 0.5f, 1.0f };
    for (size_t i = 0; i < array_len(scales); ++i) {
        if (i > 0) {
            render_light_cache_set_quality(c, (struct render_light_cache_opts) {
                .base_ppc = 64.0f,
                .overscan = 0.0f,
                .quality = (struct render_light_opts) {
                    .scale = scales[i],
                    .disable_contact_ao = true,
                    .soft_obj_shadows = false,
                    .denoise_shadows = false,
                },
            });
        }
        uint32_t stamps_before = st.calls;
        render_light_cache_solve(c, cview, light_test_stamp_cb, &st);
        expect_gt(st.calls, stamps_before);
        expect_not_null(c->dyn.rl);
        expect(c->dyn.rl->cache.has_objs);
        expect(!c->dyn.dirty_heights);

        locus_cleanup(image_free) struct image img =
            light_cache_composite_read(vp, c, albedo, comp);
        expect_gt(image_at(&img, 32, 64)->r, 180);
        engine_check_px(test_loc_here(), &img, 90, 64, rgba_black(), 2);
    }

    render_light_cache_free(c);
    render_target_free(albedo);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], vram0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cache_batch_ao_denoise_parity(void)
{
    const struct dim vp = make_dim(768, 512);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));
    uint64_t vram0 = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    const struct render_proj view_w = make_render_proj(4.0, 4.0, 12.0, 8.0);

    locus_cleanup(poly_free) struct poly obj = {0};
    poly_add_rect(&obj, 9.6, 7.6, 1.2, 0.9, poly_ring_outer);
    struct light_test_stamp_state st_batch = { .obj = &obj, .height = 2.5f };
    struct light_test_stamp_state st_tile = { .obj = &obj, .height = 2.5f };

    struct render_light_env env = {
        .ambient = { .out = { .color = make_rgba(25, 30, 40, 255), .intensity = 0.3f } },
        .sun = {
            .on = true, .color = make_rgba(255, 240, 210, 255), .intensity = 0.75f,
            .azimuth = 0.45f, .elevation = 0.75f, .angular_radius = 0.04f,
        },
        .ao = { .radius = 0.6f, .strength = 0.5f },
    };
    struct render_light_wall w = {
        .a = make_pt(7.5, 8.1), .b = make_pt(12.5, 8.1), .height = 3.0f, .opacity = 1.0f,
    };
    struct render_light_src src = {
        .pos = make_pt(8.5, 6.5), .z = 1.8f, .radius = 2.5f, .source_radius = 0.25f,
        .center = make_rgba(255, 190, 110, 255), .intensity = 1.25f,
    };
    struct render_light_opts qopts = {
        .viewport = vp,
        .world_area = view_w,
        .overscan = 4.0f,
        .disable_contact_ao = false,
        .denoise_shadows = true,
        .soft_obj_shadows = true,
    };
    struct render_light_cache_view cview = {
        .viewport = vp,
        .world_area = view_w,
        .focus_world = make_pt(10.0, 8.0),
        .target_ppc = 64.0f,
    };
    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    struct render_light_cache *c_batch = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 16U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .quality = qopts,
    });
    require_not_null(c_batch);
    render_light_cache_set_env(c_batch, env);
    render_light_cache_wall(c_batch, w);
    render_light_cache_add(c_batch, src);
    render_light_cache_solve(c_batch, cview, light_test_stamp_cb, &st_batch);
    expect_eq(render_light_cache_baked_count(c_batch), 6ULL);
    expect_eq(render_light_cache_pending(c_batch), 0U);

    struct render_light_cache *c_tile = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 16U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .cpu_budget = 1ULL,
        .gpu_budget = 1ULL,
        .quality = qopts,
    });
    require_not_null(c_tile);
    render_light_cache_set_env(c_tile, env);
    render_light_cache_wall(c_tile, w);
    render_light_cache_add(c_tile, src);
    for (uint32_t i = 0; i < 6U; ++i)
        render_light_cache_solve(c_tile, cview, light_test_stamp_cb, &st_tile);
    expect_eq(render_light_cache_baked_count(c_tile), 6ULL);
    expect_eq(render_light_cache_pending(c_tile), 0U);

    locus_cleanup(image_free) struct image batch_img =
        light_cache_composite_read(vp, c_batch, albedo, comp);
    locus_cleanup(image_free) struct image tile_img =
        light_cache_composite_read(vp, c_tile, albedo, comp);

    int max_diff = 0;
    for (uint32_t y = 0; y < (uint32_t) vp.h; ++y) {
        for (uint32_t x = 0; x < (uint32_t) vp.w; ++x) {
            struct rgba a = *image_at(&batch_img, x, y);
            struct rgba b = *image_at(&tile_img, x, y);
            int d = locus_max(
                    locus_max(abs((int) a.r - (int) b.r), abs((int) a.g - (int) b.g)),
                    locus_max(abs((int) a.b - (int) b.b), abs((int) a.a - (int) b.a)));
            max_diff = locus_max(max_diff, d);
        }
    }
    expect_le(max_diff, 2);

    render_light_cache_free(c_tile);
    render_light_cache_free(c_batch);
    render_target_free(albedo);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], vram0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_huge_finite_coords_no_ub(void)
{
    const struct dim vp = make_dim(64, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());

    // 1. light_cull: > 64 walls (wall_grid + AO grid) + huge finite coordinates.
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(1e30, 1e30, 1e29, 1e29),
    });
    require_not_null(rl);
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_white(), .intensity = 0.2f } },
        .sun = { .on = true, .color = rgba_white(), .intensity = 0.5f },
        .ao = { .radius = 1e28f, .strength = 0.5f },
    });
    for (int i = 0; i < 70; ++i) {
        double off = (i % 2 == 0) ? -1e37 : 1e37;
        render_light_wall(rl, (struct render_light_wall) {
            .a = make_pt(1e30 + off, 1e30 + (double) i * 1e27),
            .b = make_pt(1e30 + off + 1e28, 1e30 + (double) i * 1e27),
            .height = 10.0f,
        });
    }
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(1e30 + 0.5e29, 1e30 + 0.5e29),
        .z = 10.0f,
        .radius = 1e36f,
        .source_radius = 1e35f,
        .center = rgba_white(),
    });
    locus_cleanup(image_free) struct image rl_img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect(!image_is_nil(rl_img));
    render_light_free(rl);

    // 2. light_cache: huge finite world_area + bake/composite without float-to-int64 UB.
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 4U,
        .base_ppc = 64.0f,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    require_not_null(c);
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(60, 70, 80, 255), .intensity = 1.0f } },
    });
    render_light_cache_solve(c, (struct render_light_cache_view) {
        .viewport = vp,
        .world_area = make_render_proj(-1e36, 1e36, 1e35, 1e35),
        .focus_world = make_pt(-1e36 + 0.5e35, 1e36 + 0.5e35),
        .target_ppc = 64.0f,
    }, nullptr, nullptr);
    expect_eq(render_light_cache_pending(c), 0U);
    locus_cleanup(image_free) struct image lc_img = light_cache_composite_read(
            vp, c, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect(!image_is_nil(lc_img));

    render_light_cache_free(c);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_sun_roof_joint_obj_umbra_no_spike(void)
{
    const struct dim vp = make_dim(256, 256);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_proj world = make_render_proj(0.0, 0.0, 8.0, 8.0);

    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 128),
        .area = make_rect(0, 0, 64, 128),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_r8,
    });
    require_not_null(roof);
    render_target_begin(roof, rgba_white());
    render_target_end();

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = world,
        .scale = 1.0f,
        .overscan = 4.0f,
        .disable_contact_ao = true,
        .soft_obj_shadows = false,
    });
    require_not_null(rl);

    // Low-angle sunset sun (matching Cows) casts a wide roof penumbra overlapping an
    // object's 0.5-tall shadow across ~120 slanted rows, reliably hitting ov in (1e-5, 1e-4].
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = make_rgba(30, 30, 40, 255), .intensity = 1.0f },
            .in = { .color = make_rgba(30, 30, 40, 255), .intensity = 1.0f },
        },
        .roof_mask = roof,
        .roof_area = make_render_proj(8.0, 0.0, 6.0, 8.0),
        .roof_height = 2.0f,
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 1.5f,
            .indoor_atten = 0.65f,
            .azimuth = 2.65f,
            .elevation = 0.30f,
            .angular_radius = 0.07f,
        },
    });

    locus_cleanup(poly_free) struct poly obj = {0};
    poly_add_rect(&obj, 4.0, 1.0, 1.0, 5.0, poly_ring_outer);
    render_light_obj_poly(rl, &obj, 0.5f, 1.0f);

    locus_cleanup(image_free) struct image img = light_solve_and_read(
            vp, rl, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });

    // Along every row crossing the object shadow tip into the umbra (strictly on ground,
    // x < 128 where obj starts), luminance must decrease smoothly without any bright spike
    // at ov in (1e-5, 1e-4].
    int max_jump = 0;
    for (uint32_t y = 100; y <= 180; ++y) {
        uint8_t prev = image_at(&img, 48, y)->r;
        for (uint32_t x = 49; x <= 124; ++x) {
            uint8_t cur = image_at(&img, x, y)->r;
            int jump = (int) cur - (int) prev;
            if (jump > max_jump) max_jump = jump;
            prev = cur;
        }
    }
    expect_gt(image_at(&img, 48, 128)->r, 100);
    expect_lt(image_at(&img, 120, 128)->r, 50);
    expect_le(max_jump, 40);

    render_light_free(rl);
    render_target_free(roof);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cache_subbatch_defer_and_idle_vram(void)
{
    const struct dim vp = make_dim(512, 512);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    uint64_t vram0 = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 32U,
        .base_ppc = 64.0f,
        .overscan = 1.0f,
        .cpu_budget = 8ULL * sys_msec,
        .gpu_budget = 10ULL * sys_msec,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    require_not_null(c);
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(120, 140, 160, 255), .intensity = 1.0f } },
    });

    // 1. 4x4 = 16 tiles with batching enabled bakes via batch.rl and converges cleanly.
    struct render_light_cache_view v0 = {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 16.0, 16.0),
        .focus_world = make_pt(8.0, 8.0),
        .target_ppc = 64.0f,
        .defer_lod = true,
    };
    for (uint32_t i = 0; i < 16U; ++i) {
        render_light_cache_solve(c, v0, nullptr, nullptr);
        if (!render_light_cache_pending(c)) break;
    }
    expect_eq(render_light_cache_lod(c), 0);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_baked_count(c), 16ULL);

    // 2. Active zoom with defer_lod = true holds LOD k = 0 immediately (no mid-zoom stutter).
    struct render_light_cache_view v_zoom = {
        .viewport = vp,
        .world_area = make_render_proj(4.0, 4.0, 8.0, 8.0),
        .focus_world = make_pt(8.0, 8.0),
        .target_ppc = 128.0f,
        .defer_lod = true,
    };
    render_light_cache_solve(c, v_zoom, nullptr, nullptr);
    expect_eq(render_light_cache_lod(c), 0);
    expect_eq(render_light_cache_baked_count(c), 16ULL);

    // 3. Idle VRAM release frees transient batch.rl after 60 idle frames.
    uint64_t vram_warm = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];
    for (uint32_t i = 0; i < 65U; ++i)
        render_light_cache_solve(c, v0, nullptr, nullptr);
    uint64_t vram_idle = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];
    expect_lt(vram_idle, vram_warm);

    render_light_cache_free(c);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], vram0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cache_multibatch_and_idle_prefetch(void)
{
    const struct dim vp = make_dim(512, 512);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    uint64_t vram0 = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 64U,
        .base_ppc = 64.0f,
        .overscan = 1.0f,
        .cpu_budget = 500ULL * sys_msec,
        .gpu_budget = 40ULL * sys_msec,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    require_not_null(c);
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(120, 150, 180, 255), .intensity = 1.0f } },
    });

    // 1. Seed 4x4 grid at [0..16] x [0..16] (k = 0).
    struct render_light_cache_view v0 = {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 16.0, 16.0),
        .focus_world = make_pt(8.0, 8.0),
        .prefetch = { .bounds = make_bbox(0.0, 0.0, 24.0, 24.0) },
        .target_ppc = 64.0f,
    };
    render_light_cache_solve(c, v0, nullptr, nullptr);
    expect_eq(render_light_cache_pending(c), 0U);
    uint64_t b0 = render_light_cache_baked_count(c);
    expect_eq(b0, 16ULL);

    // 2. Diagonal pan by (+4, +4) exposes an L-shaped dirty set (right col + bottom row = 7 tiles,
    //    bounding box 4x4 = 16 tiles, density < 50%). Multi-batch loop bakes both strips in 1 frame.
    struct render_light_cache_view v_diag = v0;
    v_diag.world_area = make_render_proj(4.0, 4.0, 16.0, 16.0);
    v_diag.focus_world = make_pt(12.0, 12.0);
    render_light_cache_solve(c, v_diag, nullptr, nullptr);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_baked_count(c), b0 + 7ULL);

    // 3. Idle prefetch warms coarse fallback tiers (k = -2, k = -1) and 1-tile k = 0 border
    //    bounded by prefetch_bounds, then stops cleanly with zero active-tile evictions.
    struct render_light_cache_view v_pf = v_diag;
    v_pf.prefetch.idle = true;
    uint64_t b_pre = render_light_cache_baked_count(c);
    uint32_t idle_steps = 0;
    for (uint32_t step = 0; step < 32U; ++step) {
        uint64_t before = render_light_cache_baked_count(c);
        render_light_cache_solve(c, v_pf, nullptr, nullptr);
        expect_eq(render_light_cache_pending(c), 0U);
        if (render_light_cache_baked_count(c) == before) {
            idle_steps++;
            if (idle_steps >= 2U) break;
        }
        else {
            idle_steps = 0U;
        }
    }
    expect_gt(render_light_cache_baked_count(c), b_pre);
    expect_ge(idle_steps, 2U); // Converged cleanly with zero redraw loop.

    // Verify coarse k = -1 and k = -2 fallback tiles were populated for instant zoom-out.
    expect_not_null(light_cache_lookup(c, -1, 1, 1));
    expect_not_null(light_cache_lookup(c, -2, 0, 0));

    // Panning 1 tile further right hits already-prefetched border tiles -> 0 visible bakes.
    uint64_t b_warm = render_light_cache_baked_count(c);
    struct render_light_cache_view v_pan = v_diag;
    v_pan.world_area = make_render_proj(8.0, 4.0, 16.0, 16.0);
    v_pan.focus_world = make_pt(16.0, 12.0);
    v_pan.prefetch.idle = false;
    render_light_cache_solve(c, v_pan, nullptr, nullptr);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_baked_count(c), b_warm);

    render_light_cache_free(c);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], vram0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cache_dyn_lod_cap_and_zero_static(void)
{
    const struct dim vp = make_dim(2048, 1024);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    uint64_t vram0 = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];
    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 16U,
        .base_ppc = 64.0f,
        .overscan = 4.0f,
        .quality = (struct render_light_opts) {
            .scale = 1.0f,
            .disable_contact_ao = true,
            .soft_obj_shadows = true,
        },
    });
    require_not_null(c);
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(20, 20, 25, 255), .intensity = 1.0f } },
    });
    render_light_cache_dyn_add(c, (struct render_light_src) {
        .pos = make_pt(2.0, 1.0),
        .z = 1.5f,
        .radius = 4.0f,
        .source_radius = 0.5f,
        .intensity = 1.5f,
        .center = rgba_white(),
        .edge = rgba_white(),
    });

    // Simulate 700% zoom (4x2 cells in 2048x1024 = 512 dip/cell) with target_ppc capped to 128.
    struct render_light_cache_view v = {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 4.0, 2.0),
        .focus_world = make_pt(2.0, 1.0),
        .target_ppc = 128.0f,
    };
    render_light_cache_solve(c, v, nullptr, nullptr);
    require_not_null(c->dyn.rl);

    // dyn.rl must cap its RT to match k=+1 (128 ppc -> 512x256), not raw 2048x1024,
    // and skip allocating an all-zero static_lm backing RT.
    expect_le(c->dyn.rl->vp.light.w, (unit) 520);
    expect_le(c->dyn.rl->vp.light.h, (unit) 264);
    expect_eq(c->dyn.rl->static_lm.tex, 0U);

    // Composite still lights the center brightly.
    locus_cleanup(image_free) struct image img = light_cache_composite_read(
            vp, c, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    expect_gt(image_at(&img, 1024, 512)->r, 200);

    render_light_cache_free(c);
    render_target_free(albedo);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], vram0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cache_prefetch_no_eviction_thrash(void)
{
    // Pool is large enough for active tiles (4x3 = 12) plus a subset of prefetch
    // tiers, but smaller than active + Tier A + Tier B + Tier C combined (~38).
    // Idle prefetch must fill available headroom and converge to 0 bakes/frame
    // without evicting valid fallback tiles and thrashing endlessly.
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 20U,
        .base_ppc = 64.0f,
        .overscan = 1.0f,
        .cpu_budget = 500ULL * sys_msec,
        .gpu_budget = 500ULL * sys_msec,
    });
    require_not_null(c);

    struct render_light_cache_view v = {
        .viewport = make_dim(800, 600),
        .world_area = make_render_proj(8.0, 8.0, 12.0, 9.0),
        .focus_world = make_pt(14.0, 12.5),
        .prefetch = {
            .bounds = make_bbox(0.0, 0.0, 64.0, 64.0),
            .idle = true,
        },
        .target_ppc = 64.0f,
    };

    // Let active tiles + idle prefetch saturate the 20-layer pool.
    for (uint32_t i = 0; i < 32U; ++i)
        render_light_cache_solve(c, v, nullptr, nullptr);

    uint64_t steady_bakes = render_light_cache_baked_count(c);
    expect_gt(steady_bakes, 12ULL);
    expect_le(steady_bakes, 24ULL);

    // Subsequent idle frames (e.g. mouse moves) must perform ZERO extra bakes.
    for (uint32_t i = 0; i < 16U; ++i)
        render_light_cache_solve(c, v, nullptr, nullptr);
    expect_eq(render_light_cache_baked_count(c), steady_bakes);

    render_light_cache_free(c);
}

static void t_light_cache_grandchild_fallback_and_pin(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 20U,
        .base_ppc = 64.0f,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    require_not_null(c);

    // Dark ambient + bright red light covering [0..8]x[0..8].
    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(10, 10, 10, 255), .intensity = 1.0f } },
    });
    render_light_cache_add(c, (struct render_light_src) {
        .pos = make_pt(4.0, 4.0),
        .z = 2.0f,
        .radius = 8.0f,
        .core_radius = 6.0f,
        .center = make_rgba(240, 20, 20, 255),
        .edge = make_rgba(240, 20, 20, 255),
        .intensity = 1.5f,
    });

    // 1. Warm k = +1 tiles covering [0..8]x[0..8] (16 tiles of 2x2 cells), with zero k = 0 tiles.
    render_light_cache_solve(c, (struct render_light_cache_view) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 8.0, 8.0),
        .focus_world = make_pt(4.0, 4.0),
        .target_ppc = 128.0f,
    }, nullptr, nullptr);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_resident_count(c), 16U);

    // 1b. Fill the remaining 4/20 pool slots with unrelated off-screen k = +1 tiles
    //     so all 20 slots are occupied and the 16 [0..8]x[0..8] grandchildren sit at
    //     the LRU tail, forcing light_cache_pick_victim() to run in Step 2.
    render_light_cache_solve(c, (struct render_light_cache_view) {
        .viewport = vp,
        .world_area = make_render_proj(32.0, 0.0, 4.0, 4.0),
        .focus_world = make_pt(34.0, 2.0),
        .target_ppc = 128.0f,
    }, nullptr, nullptr);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_resident_count(c), 20U);

    // 2. Jump 2 octaves out to k = -1 (target_ppc = 32) across 2 tiles with a tight
    //    1 ns budget so tile (1, 0) bakes while tile (0, 0) stays unbaked:
    //    light_cache_pick_victim() must skip the pinned k = +1 grandchildren at the
    //    LRU tail (evicting a newer off-screen tile instead) and composite them.
    render_light_cache_set_budget(c, 1ULL, 1ULL);
    render_light_cache_solve(c, (struct render_light_cache_view) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 16.0, 8.0),
        .focus_world = make_pt(12.0, 4.0),
        .target_ppc = 32.0f,
        .defer_lod = false,
    }, nullptr, nullptr);

    expect_gt(render_light_cache_pending(c), 0U);
    for (int32_t ty = 0; ty < 4; ++ty) {
        for (int32_t tx = 0; tx < 4; ++tx)
            expect_not_null(light_cache_lookup(c, 1, tx, ty));
    }
    locus_cleanup(image_free) struct image img = light_cache_composite_read(
            vp, c, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    struct rgba px_oldest = *image_at(&img, 8, 16); // world (1, 1) inside oldest grandchild (0, 0)
    expect_gt(px_oldest.r, 140);
    expect_lt(px_oldest.g, 60);
    struct rgba px_left = *image_at(&img, 32, 64); // world (4, 4) inside unbaked tile (0, 0)
    expect_gt(px_left.r, 140);
    expect_lt(px_left.g, 60);

    render_light_cache_free(c);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cache_base_ppc_eviction_budget(void)
{
    const struct dim vp = make_dim(128, 128);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    uint64_t vram0 = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];
    struct render_target *albedo = light_make_albedo(vp, rgba_white());
    struct render_light_cache *c = render_light_cache_alloc((struct render_light_cache_opts) {
        .max_layers = 16U,
        .base_ppc = 32.0f,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    require_not_null(c);

    render_light_cache_set_env(c, (struct render_light_env) {
        .ambient = { .out = { .color = make_rgba(10, 10, 10, 255), .intensity = 1.0f } },
    });
    render_light_cache_add(c, (struct render_light_src) {
        .pos = make_pt(6.0, 6.0),
        .z = 1.5f,
        .radius = 1.5f,
        .core_radius = 1.0f,
        .center = make_rgba(240, 20, 20, 255),
        .edge = make_rgba(240, 20, 20, 255),
        .intensity = 2.0f,
    });

    // At base_ppc = 32, tile (0, 0) spans [0..8]x[0..8] with bright red at (6, 6).
    render_light_cache_solve(c, (struct render_light_cache_view) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 8.0, 8.0),
        .focus_world = make_pt(6.0, 6.0),
        .target_ppc = 32.0f,
    }, nullptr, nullptr);
    expect_eq(render_light_cache_pending(c), 0U);
    expect_eq(render_light_cache_resident_count(c), 1U);
    expect_not_null(light_cache_lookup(c, 0, 0, 0));

    // Changing base_ppc must evict all old-grid slots so budgeted solves never
    // composite stale [0..8]x[0..8] tile (0, 0) onto the new [0..4]x[0..4] grid.
    render_light_cache_set_quality(c, (struct render_light_cache_opts) {
        .base_ppc = 64.0f,
        .quality = (struct render_light_opts) { .disable_contact_ao = true },
    });
    expect_eq(render_light_cache_resident_count(c), 0U);
    expect_null(light_cache_lookup(c, 0, 0, 0));

    render_light_cache_set_budget(c, 1ULL, 1ULL);
    render_light_cache_solve(c, (struct render_light_cache_view) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 8.0, 8.0),
        .focus_world = make_pt(6.0, 6.0),
        .target_ppc = 64.0f,
        .defer_lod = false,
    }, nullptr, nullptr);
    expect_eq(render_light_cache_pending(c), 3U);
    expect_eq(render_light_cache_resident_count(c), 1U);
    expect_null(light_cache_lookup(c, 0, 0, 0));
    expect_not_null(light_cache_lookup(c, 0, 1, 1));

    locus_cleanup(image_free) struct image img = light_cache_composite_read(
            vp, c, albedo, (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    struct rgba px_unbaked = *image_at(&img, 48, 48); // world (3, 3) in unbaked tile (0, 0)
    expect_lt(px_unbaked.r, 30);
    struct rgba px_baked = *image_at(&img, 96, 96);   // world (6, 6) in baked tile (1, 1)
    expect_gt(px_baked.r, 180);
    expect_lt(px_baked.g, 60);

    render_light_cache_free(c);
    render_target_free(albedo);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], vram0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_light_cull_sun_roof_seal_back(void)
{
    engine_test_begin();

    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(10, 10),
        .area = make_rect(0, 0, 100, 100),
        .fmt = render_target_fmt_r8,
    });
    require_not_null(roof);

    // roof_back = 3.0 * (100 / 10) = 30.0. Sun along +X at 45 deg gives s_max = 2.0
    // without roof_back and s_max = 32.0 with roof_back for walls with h >= roof_height.
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = make_dim(64, 64),
        .world_area = make_render_proj(5.0, 0.0, 10.0, 10.0),
    });
    require_not_null(rl);

    struct render_light_env env = {
        .roof_mask = roof,
        .roof_gen = 1ULL,
        .roof_area = make_render_proj(0.0, 0.0, 100.0, 100.0),
        .roof_height = 2.0f,
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 1.0f,
            .azimuth = 0.0f,
            .elevation = f32_pi * 0.25f,
            .angular_radius = 0.0f,
        },
    };
    render_light_set_env(rl, env);

    // Roof-sealing wall at x = 0 reaches downstream [5..15] via s_max + roof_back = 32.
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(0.0, 0.0),
        .b = make_pt(0.0, 10.0),
        .height = 2.0f,
    });
    render_light_solve(rl);
    expect_eq(rl->gpu.sun_walls.cnt, 1U);

    // Beyond s_max + roof_back (x = 40 > 32.01), the wall is culled.
    render_light_resize(rl, make_dim(64, 64), make_render_proj(40.0, 0.0, 10.0, 10.0));
    render_light_solve(rl);
    expect_eq(rl->gpu.sun_walls.cnt, 0U);

    // Shorter non-sealing wall (h < roof_height - 1e-3) at x = 0 is culled for [5..15].
    render_light_resize(rl, make_dim(64, 64), make_render_proj(5.0, 0.0, 10.0, 10.0));
    render_light_walls_clear(rl);
    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(0.0, 0.0),
        .b = make_pt(0.0, 10.0),
        .height = 1.0f,
    });
    render_light_solve(rl);
    expect_eq(rl->gpu.sun_walls.cnt, 0U);

    render_light_free(rl);
    render_target_free(roof);
    engine_test_end();
}

static void t_light_solve_early_out_and_roof_mip_stub(void)
{
    // 1. Non-GL mode: roof_mip metadata/dirty clears without looping every frame.
    engine_test_begin();
    struct render_target *roof = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(16, 16),
        .area = make_rect(0, 0, 16, 16),
        .fmt = render_target_fmt_r8,
    });
    require_not_null(roof);

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = make_dim(32, 32),
        .world_area = make_render_proj(0.0, 0.0, 16.0, 16.0),
    });
    require_not_null(rl);
    render_light_set_env(rl, (struct render_light_env) {
        .roof_mask = roof,
        .roof_gen = 7ULL,
        .roof_height = 2.0f,
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(8.0, 8.0),
        .radius = 4.0f,
        .center = rgba_white(),
    });
    render_light_solve(rl);
    expect(!rl->dirty.roof_mip);
    expect(!light_gl_roof_mip_stale(rl));
    expect_eq(rl->roof_mip.rt.id, render_target_id(roof));
    expect_eq(rl->roof_mip.gen, 7ULL);
    expect_eq(rl->roof_mip.vp.w, (unit) 16);
    expect_eq(rl->roof_mip.vp.h, (unit) 16);

    arr_clear(&rl->gpu.lights);
    render_light_solve(rl);
    expect(!rl->dirty.static_pass);
    expect_eq(rl->gpu.lights.len, 0U);

    render_light_free(rl);
    render_target_free(roof);
    engine_test_end();

    // 2. GL mode: disable_obj_shadows == true does not defeat early-out, and
    //    !has_objs clears dirty.mips.
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64), .no_msaa = true,
    })));

    uint32_t tex = light_make_alpha_sprite(4, 4, make_rect(0, 0, 4, 4));
    require(expect_ne(tex, 0U));

    struct render_light *gl_rl = render_light_alloc((struct render_light_opts) {
        .viewport = make_dim(64, 64),
        .world_area = make_render_proj(0.0, 0.0, 16.0, 16.0),
        .disable_obj_shadows = true,
    });
    require_not_null(gl_rl);

    render_light_obj_tex(
            gl_rl, tex, make_render_proj(2.0, 2.0, 4.0, 4.0),
            (struct render_tex_opts) {0}, 2.0f, 1.0f);
    render_light_solve(gl_rl);
    expect(gl_rl->cache.has_objs);
    expect(gl_rl->dirty.mips);

    // Early-out must return before light_gl_save()/light_gl_restore() touches TU0.
    glBindTextureUnit(0, tex);
    render_light_solve(gl_rl);
    GLint bound = 0;
    glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 0, &bound);
    expect_eq((uint32_t) bound, tex);
    glBindTextureUnit(0, 0);

    // Enabling object shadows builds deferred mips and clears dirty.mips.
    render_light_set_quality(gl_rl, (struct render_light_opts) {
        .disable_obj_shadows = false,
    });
    render_light_solve(gl_rl);
    expect(!gl_rl->dirty.mips);

    // Clearing objects clears dirty.mips on next solve.
    render_light_objs_clear(gl_rl);
    expect(!gl_rl->cache.has_objs);
    expect(gl_rl->dirty.mips);
    render_light_solve(gl_rl);
    expect(!gl_rl->dirty.mips);

    render_light_free(gl_rl);
    render_tex_free(tex);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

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
    test_case(light_crisp_alpha_soft_obj_and_default_steps),
    test_case(light_denoise_and_wide_sun),
    test_case(light_mood_and_stylization),
    test_case(light_finite_wall_corner_continuity),
    test_case(light_large_softness_no_pinwheel),
    test_case(light_roof_plane_blocks_sun_through_window),
    test_case(light_tinted_window_no_penumbra_fringe),
    test_case(light_review_regressions),
    test_case(light_style_bands_scope_soft_and_per_light),
    test_case(light_roof_corner_penumbra_smooth),
    test_case(light_joint_bleed_and_distant_wall_seal),
    test_case(light_wall_bvh_and_ao_grid),
    test_case(light_h_batch_coalescing_and_layer_flush),
    test_case(light_cache_lod_lru_fallback_budget_stub),
    test_case(light_cache_gl_seam_fallback_and_dyn_overlay),
    test_case(light_cache_batch_sun_drag_and_parity),
    test_case(light_cache_full_pool_lod_convergence),
    test_case(light_cache_oversubscribed_world_area),
    test_case(light_cache_invalidate_box_overscan),
    test_case(light_cache_dyn_scale_retains_shadow),
    test_case(light_cache_batch_ao_denoise_parity),
    test_case(light_huge_finite_coords_no_ub),
    test_case(light_sun_roof_joint_obj_umbra_no_spike),
    test_case(light_cache_subbatch_defer_and_idle_vram),
    test_case(light_cache_multibatch_and_idle_prefetch),
    test_case(light_cache_dyn_lod_cap_and_zero_static),
    test_case(light_cache_prefetch_no_eviction_thrash),
    test_case(light_cache_grandchild_fallback_and_pin),
    test_case(light_cache_base_ppc_eviction_budget),
    test_case(light_cull_sun_roof_seal_back),
    test_case(light_solve_early_out_and_roof_mip_stub),
};
