/* light_oracle_test.c
   Rémi Attab (remi.attab@gmail.com), 24 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// 1. Differential 3D CPU raytracer oracle: directional sun + roofs + walls
// -----------------------------------------------------------------------------

static void t_light_oracle_cpu_raytracer_sun(void)
{
    const struct dim vp = make_dim(64, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    // Scene A: Roofed room [16..48]^2 with north open window, south open window,
    // and cyan stained-glass west window under oblique low sun (indoor_atten = 0.0).
    const struct light_oracle_wall walls_a[] = {
        { .a = make_pt(16, 16), .b = make_pt(26, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(34, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(28, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(36, 48), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 16), .b = make_pt(16, 26), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 26), .b = make_pt(16, 36), .height = 14.0f, .opacity = 1.0f,
          .tint = { 0.0f, 0.85f, 1.0f } },
        { .a = make_pt(16, 36), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc_a = {
        .walls = walls_a, .walls_len = array_len(walls_a),
        .roof = { .x0 = 16.0, .y0 = 16.0, .x1 = 48.0, .y1 = 48.0, .height = 14.0f, .active = true },
    };
    struct render_target *roof_a = light_oracle_make_roof(vp, &sc_a.roof);
    light_oracle_upload_walls(rl, sc_a.walls, sc_a.walls_len);

    struct render_light_env env = {
        .ambient = {
            .out = { .color = rgba_white(), .intensity = 0.05f },
            .in  = { .color = rgba_white(), .intensity = 0.02f },
        },
        .roof_mask = roof_a,
        .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .roof_height = sc_a.roof.height,
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 0.9f,
            .azimuth = 0.58f, .elevation = 0.52f, .angular_radius = 0.04f,
            .indoor_atten = 0.0f,
        },
    };
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image gpu_a = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_a = light_oracle_render_sun(vp, &sc_a, &env, false);
    struct light_oracle_diff da = light_oracle_compare(&sc_a, &gpu_a, &cpu_a, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "sun_scene_a_oblique_windows", &da, 9.0, 12U);

    // Scene B: Aligned SW corner windows with indoor_atten = 1.0 (Indoor = 0):
    // must match CPU oracle with zero indoor light and zero outdoor pass-through.
    const struct light_oracle_wall walls_b[] = {
        { .a = make_pt(16, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 16), .b = make_pt(16, 36), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 44), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(22, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(30, 48), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc_b = {
        .walls = walls_b, .walls_len = array_len(walls_b),
        .roof = sc_a.roof,
    };
    light_oracle_upload_walls(rl, sc_b.walls, sc_b.walls_len);
    env.sun.azimuth = 0.62f;
    env.sun.elevation = 0.42f;
    env.sun.angular_radius = 0.03f;
    env.sun.indoor_atten = 1.0f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image gpu_b = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_b = light_oracle_render_sun(vp, &sc_b, &env, false);
    struct light_oracle_diff db = light_oracle_compare(&sc_b, &gpu_b, &cpu_b, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "sun_scene_b_corner_indoor0", &db, 8.0, 8U);

    // Scene C: Hard sun (ang = 0) on unroofed finite-height L-wall (exact hard shadows).
    const struct light_oracle_wall walls_c[] = {
        { .a = make_pt(18, 20), .b = make_pt(44, 20), .height = 10.0f, .opacity = 1.0f },
        { .a = make_pt(18, 20), .b = make_pt(18, 44), .height = 10.0f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc_c = {
        .walls = walls_c, .walls_len = array_len(walls_c),
        .roof = { .active = false },
    };
    light_oracle_upload_walls(rl, sc_c.walls, sc_c.walls_len);
    env.roof_mask = nullptr;
    env.roof_height = 0.0f;
    env.sun.azimuth = 0.72f;
    env.sun.elevation = 0.60f;
    env.sun.angular_radius = 0.0f;
    env.sun.indoor_atten = 0.0f;
    render_light_set_env(rl, env);
    locus_cleanup(image_free) struct image gpu_c = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_c = light_oracle_render_sun(vp, &sc_c, &env, false);
    struct light_oracle_diff dc = light_oracle_compare(&sc_c, &gpu_c, &cpu_c, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "sun_scene_c_hard_lwall", &dc, 7.0, 8U);

    // Regression: unroofed L-wall corner (29, 8) grazed 5.4e-6 outside by a crisp
    // zero-radius 45 deg sun (az = pi/4 + 1.5e-6) must stay lit on both GPU & CPU
    // (guards against +/-1e-6 segment endpoint fattening in light_oracle_ray_seg()).
    {
        const struct light_oracle_wall corner_w[] = {
            { .a = make_pt(6, 8),  .b = make_pt(29, 8),  .height = 8.4f, .opacity = 1.0f },
            { .a = make_pt(29, 8), .b = make_pt(29, 33), .height = 8.4f, .opacity = 1.0f },
        };
        const struct light_oracle_scene sc_g = {
            .walls = corner_w, .walls_len = array_len(corner_w),
        };
        light_oracle_upload_walls(rl, sc_g.walls, sc_g.walls_len);
        struct render_light_env env_g = env;
        env_g.roof_mask = nullptr;
        env_g.roof_height = 0.0f;
        env_g.sun.azimuth = (float) (M_PI * 0.25 + 1.5e-6);
        env_g.sun.elevation = 0.35f;
        env_g.sun.angular_radius = 0.0f;
        render_light_set_env(rl, env_g);
        locus_cleanup(image_free) struct image gg = light_oracle_solve_read(vp, rl, albedo, comp);
        locus_cleanup(image_free) struct image cg = light_oracle_render_sun(vp, &sc_g, &env_g, false);
        struct rgba gp = *image_at(&gg, 31U, 10U);
        struct rgba cp = *image_at(&cg, 31U, 10U);
        expect_gt(gp.r, 180U);
        expect_gt(cp.r, 180U);
        expect_le(light_oracle_rgb_max_diff(gp, cp), 2);
    }

    render_target_free(roof_a);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 2. Differential 3D CPU raytracer oracle: local point & spotlights
// -----------------------------------------------------------------------------

static void t_light_oracle_cpu_raytracer_local(void)
{
    const struct dim vp = make_dim(64, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    // Wall partition with an open doorway [22..28] and an amber tinted window [34..42].
    const struct light_oracle_wall walls[] = {
        { .a = make_pt(30, 8),  .b = make_pt(30, 22), .height = 12.0f, .opacity = 1.0f },
        { .a = make_pt(30, 28), .b = make_pt(30, 34), .height = 12.0f, .opacity = 1.0f },
        { .a = make_pt(30, 34), .b = make_pt(30, 42), .height = 12.0f, .opacity = 0.85f,
          .tint = { 1.0f, 0.25f, 0.0f } },
        { .a = make_pt(30, 42), .b = make_pt(30, 56), .height = 12.0f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc = { .walls = walls, .walls_len = array_len(walls) };
    light_oracle_upload_walls(rl, sc.walls, sc.walls_len);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = { .color = rgba_black(), .intensity = 0.0f },
            .in  = { .color = rgba_black(), .intensity = 0.0f },
        },
    });
    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    // Point light with soft penumbra (hard_wall_shadows = false) and finite wall height.
    const struct render_light_src pt_src = {
        .pos = make_pt(16.0, 32.0),
        .z = 8.0f,
        .radius = 44.0f,
        .core_radius = 12.0f,
        .falloff = 1.5f,
        .halo_falloff = 1.2f,
        .source_radius = 1.8f,
        .center = rgba_white(),
        .edge = make_rgba(200, 180, 150, 255),
        .intensity = 0.95f,
    };
    render_light_add(rl, pt_src);
    locus_cleanup(image_free) struct image gpu_soft = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_soft = light_oracle_render_local(vp, &sc, &pt_src, false);
    struct light_oracle_diff ds = light_oracle_compare(&sc, &gpu_soft, &cpu_soft, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "local_point_soft", &ds, 10.0, 12U);

    // Spotlight with hard walls (hard_wall_shadows = true).
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
        .hard_wall_shadows = true,
    });
    const struct render_light_src spot_src = {
        .pos = make_pt(14.0, 26.0),
        .z = 6.0f,
        .radius = 46.0f,
        .falloff = 1.2f,
        .source_radius = 0.5f,
        .angle = 0.25f,
        .spread = 0.70f,
        .cone_soft = 0.18f,
        .center = make_rgba(240, 220, 200, 255),
        .intensity = 0.95f,
    };
    render_light_srcs_clear(rl);
    render_light_add(rl, spot_src);
    locus_cleanup(image_free) struct image gpu_spot = light_oracle_solve_read(vp, rl, albedo, comp);
    locus_cleanup(image_free) struct image cpu_spot = light_oracle_render_local(vp, &sc, &spot_src, true);
    struct light_oracle_diff dp = light_oracle_compare(&sc, &gpu_spot, &cpu_spot, 1.5, 48);
    light_oracle_check_diff(test_loc_here(), "local_spot_hard", &dp, 8.0, 8U);

    // Regression: hard_wall_shadows local light with source_radius < 0.5 * delta_px
    // (including <= 0.05 * delta_px and 0.0) grazing a finite-height horizontal wall.
    // Guards both eval_local_pass() honoring raw source_radius in hard mode and
    // light_oracle_eval_local_px() sampling vertical penumbras whenever r_eff > 1e-5.
    {
        const double l_x = 30.9, l_y = 36.9, l_z = 10.4, w_y = 26.0;
        const float z_ray = (float) (((w_y - 14.5) / (l_y - 14.5)) * l_z);
        const struct { const char *name; float rs, dz; bool expect_lit; } cases[] = {
            { "local_hard_tiny_rs_grazing", 0.03168f, 0.0018f, true  },
            { "local_hard_tiny_rs_blocked", 0.03168f, 0.10f,   false },
            { "local_hard_zero_rs_blocked", 0.0f,     0.01f,   false },
            { "local_hard_subthresh_rs",    5e-6f,    5e-6f,   false },
        };
        for (size_t i = 0; i < array_len(cases); ++i) {
            test_scope_push(test_loc_here(), "%s rs=%.5f dz=%.4f",
                    cases[i].name, (double) cases[i].rs, (double) cases[i].dz);
            const struct light_oracle_wall hw = {
                .a = make_pt(4.0, w_y), .b = make_pt(60.0, w_y),
                .height = z_ray + cases[i].dz, .opacity = 1.0f,
            };
            const struct light_oracle_scene hsc = { .walls = &hw, .walls_len = 1U };
            const struct render_light_src hsrc = {
                .pos = make_pt(l_x, l_y),
                .z = (float) l_z,
                .radius = 36.0f,
                .core_radius = 12.0f,
                .falloff = 1.1f,
                .halo_falloff = 1.2f,
                .source_radius = cases[i].rs,
                .center = rgba_white(),
                .edge = make_rgba(210, 185, 155, 255),
                .intensity = 0.95f,
            };
            light_oracle_upload_walls(rl, hsc.walls, hsc.walls_len);
            render_light_srcs_clear(rl);
            render_light_add(rl, hsrc);
            locus_cleanup(image_free) struct image hgpu = light_oracle_solve_read(vp, rl, albedo, comp);
            locus_cleanup(image_free) struct image hcpu = light_oracle_render_local(vp, &hsc, &hsrc, true);

            struct rgba gp = *image_at(&hgpu, 29U, 14U);
            struct rgba cp = *image_at(&hcpu, 29U, 14U);
            if (cases[i].expect_lit) {
                expect_gt(gp.r, 40U);
                expect_gt(cp.r, 40U);
                expect_le(light_oracle_rgb_max_diff(gp, cp), 10);
            }
            else {
                expect_le(gp.r, 1U);
                expect_le(cp.r, 1U);
            }
            struct light_oracle_diff hd = light_oracle_compare(&hsc, &hgpu, &hcpu, 1.8, 52);
            light_oracle_check_diff(
                    test_loc_here(), cases[i].name, &hd, cases[i].expect_lit ? 8.0 : 4.0, 4U);
            test_scope_pop();
        }
    }

    // Regression: hard-edged spotlight (cone_soft == 0) whose beam edge passes ~1.1e-5 rad
    // outside pixels (26,26)..(34,34) must stay lit on GPU (guards against degree-3 GPU
    // acos() polynomial +1.6e-5 rad bias in eval_cone_mask()).
    {
        const struct light_oracle_scene empty_sc = {0};
        const double lx = 38.3653, ly = 38.3652;
        const float spread = 0.45f;
        const float ang = (float) (atan2(24.0 - ly, 24.0 - lx) - (double) spread);
        const struct render_light_src ssrc = {
            .pos = make_pt(lx, ly),
            .z = 4.0f,
            .radius = 44.5f,
            .core_radius = 12.0f,
            .falloff = 1.0f,
            .halo_falloff = 1.0f,
            .source_radius = 0.0f,
            .angle = ang,
            .spread = spread,
            .cone_soft = 0.0f,
            .center = rgba_white(),
            .edge = rgba_white(),
            .intensity = 1.0f,
        };
        light_oracle_upload_walls(rl, nullptr, 0U);
        render_light_srcs_clear(rl);
        render_light_add(rl, ssrc);
        locus_cleanup(image_free) struct image sgpu = light_oracle_solve_read(vp, rl, albedo, comp);
        locus_cleanup(image_free) struct image scpu = light_oracle_render_local(vp, &empty_sc, &ssrc, false);
        for (uint32_t k = 26U; k <= 34U; ++k) {
            struct rgba gp = *image_at(&sgpu, k, k);
            struct rgba cp = *image_at(&scpu, k, k);
            expect_gt(gp.r, 150U);
            expect_gt(cp.r, 150U);
            expect_le(light_oracle_rgb_max_diff(gp, cp), 2);
        }
    }

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 3. Whole-image physical & mathematical invariants across oblique angles
// -----------------------------------------------------------------------------

static int light_oracle_max_box_r(
        const struct image *img, struct rect box, struct pos *out_at)
{
    int max_v = 0;
    struct pos at = {0};
    for (unit y = box.y; y <= box.y + box.h; ++y) {
        for (unit x = box.x; x <= box.x + box.w; ++x) {
            int v = image_at((struct image *) img, (uint32_t) x, (uint32_t) y)->r;
            if (v > max_v) { max_v = v; at = make_pos(x, y); }
        }
    }
    *out_at = at;
    return max_v;
}

static void light_oracle_check_watertight_room(
        struct dim vp, struct render_light *rl,
        struct render_target *albedo, struct render_target *roof,
        const struct render_light_composite_opts *comp)
{
    static const float az_list[] = { 0.31f, 0.55f, 1.13f, 2.09f, 3.71f, 5.17f };
    static const float el_list[] = { 0.40f, 0.85f };
    for (size_t ai = 0; ai < array_len(az_list); ++ai) {
        for (size_t ei = 0; ei < array_len(el_list); ++ei) {
            bool hard = ((ai + ei) & 1U) != 0U;
            render_light_set_quality(rl, (struct render_light_opts) {
                .disable_contact_ao = true,
                .disable_obj_shadows = true,
                .hard_wall_shadows = hard,
            });
            render_light_set_env(rl, (struct render_light_env) {
                .roof_mask = roof,
                .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
                .roof_height = 14.0f,
                .sun = {
                    .on = true, .color = rgba_white(), .intensity = 1.0f,
                    .azimuth = az_list[ai], .elevation = el_list[ei],
                    .angular_radius = 0.07f, .indoor_atten = 0.0f,
                },
            });
            locus_cleanup(image_free) struct image img =
                    light_oracle_solve_read(vp, rl, albedo, *comp);
            struct pos at = {0};
            int max_in = light_oracle_max_box_r(&img, make_rect(18, 18, 28, 28), &at);
            test_scope_push(
                    test_loc_here(), "watertight az=%.2f el=%.2f hard=%d leak=%d at (%ld,%ld)",
                    (double) az_list[ai], (double) el_list[ei], (int) hard, max_in, at.x, at.y);
            expect_le(max_in, 2);
            test_scope_pop();
        }
    }
}

static void t_light_oracle_whole_image_invariants(void)
{
    const struct dim vp = make_dim(64, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    const struct light_oracle_roof room_roof = {
        .x0 = 16.0, .y0 = 16.0, .x1 = 48.0, .y1 = 48.0, .height = 14.0f, .active = true,
    };
    struct render_target *roof = light_oracle_make_roof(vp, &room_roof);
    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    // A. Watertight closed roofed room: ZERO light leak at EVERY interior pixel
    //    across 6 oblique azimuths, 2 elevations, hard & soft walls, indoor_atten=0.
    const struct light_oracle_wall closed_walls[] = {
        { .a = make_pt(16, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 48), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(16, 16), .height = 14.0f, .opacity = 1.0f },
    };
    light_oracle_upload_walls(rl, closed_walls, array_len(closed_walls));
    light_oracle_check_watertight_room(vp, rl, albedo, roof, &comp);

    // B. Single shadowed south window (solid north/east/west walls): ZERO sun leak
    //    anywhere in the shadowed exterior wake south of y=48 (even at indoor_atten=0).
    const struct light_oracle_wall one_win_walls[] = {
        { .a = make_pt(16, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 16), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(26, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(34, 48), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
    };
    light_oracle_upload_walls(rl, one_win_walls, array_len(one_win_walls));
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .disable_obj_shadows = true,
    });
    // az=0.55 -> d_hat=(-0.853,-0.522); elev=0.52 -> s_roof=24.4 (dx=20.8, dy=12.7).
    // Shadow wake behind south wall y=48 for x in [28..48], y in [49..58] must stay pitch black.
    render_light_set_env(rl, (struct render_light_env) {
        .roof_mask = roof,
        .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .roof_height = 14.0f,
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.55f, .elevation = 0.52f, .angular_radius = 0.07f,
            .indoor_atten = 0.0f,
        },
    });
    locus_cleanup(image_free) struct image wake_img =
            light_oracle_solve_read(vp, rl, albedo, comp);
    int wake_max = 0;
    uint32_t wx = 0, wy = 0;
    double sw_slope = tan(0.55); // SW corner (16,48) shadow boundary slope dy/dx
    // Stay >= 3 px inside the SW corner & south roof shadow edge (y_roof_edge = 48 + 12.76 = 60.8).
    for (uint32_t y = 50; y <= 57; ++y) {
        for (uint32_t x = 24; x <= 56; ++x) {
            // Stay >= 3 px inside the SW corner & south-roof shadow wake (outside soft corner penumbra).
            double corner_y = 48.0 + ((double) x - 16.0) * sw_slope - 3.0;
            if ((double) y >= corner_y) continue;
            if (x > 48 && (double) y < 48.0 + ((double) x - 48.0) * sw_slope + 3.0) continue;
            int v = image_at(&wake_img, x, y)->r;
            if (v > wake_max) { wake_max = v; wx = x; wy = y; }
        }
    }
    test_scope_push(test_loc_here(), "shadowed_window_wake max=%d at (%u,%u)", wake_max, wx, wy);
    expect_le(wake_max, 2);
    test_scope_pop();

    // C. Chroma purity under pure-red stained glass flanked by opaque walls:
    //    g <= 2 && b <= 2 at EVERY pixel behind the wall in BOTH soft and hard modes.
    const struct light_oracle_wall red_glass_walls[] = {
        { .a = make_pt(30, 0),  .b = make_pt(30, 26), .height = 16.0f, .opacity = 1.0f },
        { .a = make_pt(30, 26), .b = make_pt(30, 38), .height = 16.0f, .opacity = 1.0f,
          .tint = { 1.0f, 0.0f, 0.0f } },
        { .a = make_pt(30, 38), .b = make_pt(30, 64), .height = 16.0f, .opacity = 1.0f },
    };
    light_oracle_upload_walls(rl, red_glass_walls, array_len(red_glass_walls));
    render_light_set_env(rl, (struct render_light_env) {0});
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(14.0, 32.0), .z = 6.0f, .radius = 52.0f,
        .falloff = 1.0f, .source_radius = 2.5f, .center = rgba_white(), .intensity = 1.0f,
    });
    for (int hard = 0; hard <= 1; ++hard) {
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = true,
            .hard_wall_shadows = (hard != 0),
        });
        locus_cleanup(image_free) struct image chroma =
                light_oracle_solve_read(vp, rl, albedo, comp);
        int max_r = 0, max_gb = 0;
        uint32_t bx = 0, by = 0;
        for (uint32_t y = 2; y < 62; ++y) {
            for (uint32_t x = 32; x < 62; ++x) {
                struct rgba px = *image_at(&chroma, x, y);
                if (px.r > max_r) max_r = px.r;
                int gb = locus_max((int) px.g, (int) px.b);
                if (gb > max_gb) { max_gb = gb; bx = x; by = y; }
            }
        }
        test_scope_push(
                test_loc_here(), "chroma_purity hard=%d max_r=%d max_gb=%d at (%u,%u)",
                hard, max_r, max_gb, bx, by);
        expect_gt(max_r, 150);
        expect_le(max_gb, 2);
        test_scope_pop();
    }

    // D. Whole-image monotonicity: increasing indoor_atten (0 -> 0.5 -> 1.0) on aligned
    //    corner windows can NEVER brighten any pixel anywhere in the image.
    render_light_srcs_clear(rl);
    const struct light_oracle_wall mono_walls[] = {
        { .a = make_pt(16, 16), .b = make_pt(48, 16), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(48, 16), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 16), .b = make_pt(16, 36), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 44), .b = make_pt(16, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(16, 48), .b = make_pt(22, 48), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(30, 48), .b = make_pt(48, 48), .height = 14.0f, .opacity = 1.0f },
    };
    light_oracle_upload_walls(rl, mono_walls, array_len(mono_walls));
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true, .disable_obj_shadows = true,
    });

    struct render_light_env menv = {
        .roof_mask = roof,
        .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
        .roof_height = 14.0f,
        .sun = {
            .on = true, .color = rgba_white(), .intensity = 1.0f,
            .azimuth = 0.62f, .elevation = 0.42f, .angular_radius = 0.04f,
            .indoor_atten = 0.0f,
        },
    };
    render_light_set_env(rl, menv);
    locus_cleanup(image_free) struct image m0 = light_oracle_solve_read(vp, rl, albedo, comp);
    menv.sun.indoor_atten = 0.5f;
    render_light_set_env(rl, menv);
    locus_cleanup(image_free) struct image m5 = light_oracle_solve_read(vp, rl, albedo, comp);
    menv.sun.indoor_atten = 1.0f;
    render_light_set_env(rl, menv);
    locus_cleanup(image_free) struct image m1 = light_oracle_solve_read(vp, rl, albedo, comp);

    int worst_inc = 0;
    for (uint32_t y = 0; y < 64; ++y) {
        for (uint32_t x = 0; x < 64; ++x) {
            int r0 = image_at(&m0, x, y)->r;
            int r5 = image_at(&m5, x, y)->r;
            int r1 = image_at(&m1, x, y)->r;
            worst_inc = locus_max(worst_inc, locus_max(r5 - r0, r1 - r5));
        }
    }
    expect_le(worst_inc, 2);
    // Open sunny NW grass stays invariant across all indoor_atten values.
    expect_le(abs((int) image_at(&m0, 4, 4)->r - (int) image_at(&m1, 4, 4)->r), 2);
    expect_gt(image_at(&m1, 4, 4)->r, 220);

    render_target_free(roof);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 4. Pairwise option-matrix covering all lighting knobs + HDR NaN/Inf audit
// -----------------------------------------------------------------------------

static void t_light_oracle_pairwise_matrix(void)
{
    const struct dim vp = make_dim(64, 64);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    const struct light_oracle_roof rbox = {
        .x0 = 12.0, .y0 = 12.0, .x1 = 40.0, .y1 = 44.0, .height = 14.0f, .active = true,
    };
    struct render_target *roof = light_oracle_make_roof(vp, &rbox);

    struct render_target *obj_rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(16, 16), .fmt = render_target_fmt_srgb8, .samples = 0,
    });
    require_not_null(obj_rt);
    render_target_begin(obj_rt, rgba_white());
    render_target_end();

    const struct light_oracle_wall walls[] = {
        { .a = make_pt(12, 12), .b = make_pt(40, 12), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(40, 12), .b = make_pt(40, 24), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(40, 24), .b = make_pt(40, 34), .height = 14.0f, .opacity = 0.7f,
          .tint = { 0.3f, 0.8f, 1.0f } },
        { .a = make_pt(40, 34), .b = make_pt(40, 44), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(12, 44), .b = make_pt(40, 44), .height = 14.0f, .opacity = 1.0f },
        { .a = make_pt(12, 12), .b = make_pt(12, 44), .height = 14.0f, .opacity = 1.0f },
    };

    // 16-row pairwise covering array over all major render_light quality/env/composite knobs.
    struct matrix_row
    {
        bool hard_walls, soft_objs, denoise, no_ao, sun_on;
        float roof_h, indoor_atten, scale, band_soft, desat, floor_lift;
        uint8_t bands, src_bands;
        enum render_light_band_scope scope;
    };
    static const struct matrix_row rows[] = {
        { false, false, false, false, false,  0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.00f, 0, 0, render_light_bands_all     },
        { false, false, true,  true,  true,  14.0f, 0.0f, 0.5f, 0.8f, 0.4f, 0.05f, 4, 3, render_light_bands_indoors },
        { false, true,  false, true,  true,  14.0f, 0.6f, 1.0f, 0.4f, 0.0f, 0.05f, 3, 0, render_light_bands_lights  },
        { false, true,  true,  false, false,  0.0f, 1.0f, 0.5f, 0.0f, 0.5f, 0.00f, 0, 4, render_light_bands_all     },
        { true,  false, false, true,  true,   0.0f, 1.0f, 0.5f, 0.8f, 0.5f, 0.00f, 4, 0, render_light_bands_indoors },
        { true,  false, true,  false, false, 14.0f, 0.6f, 1.0f, 0.0f, 0.0f, 0.05f, 0, 3, render_light_bands_lights  },
        { true,  true,  false, false, false, 14.0f, 0.0f, 0.5f, 0.4f, 0.4f, 0.05f, 3, 4, render_light_bands_all     },
        { true,  true,  true,  true,  true,   0.0f, 0.6f, 1.0f, 0.8f, 0.0f, 0.00f, 4, 3, render_light_bands_indoors },
        { false, true,  true,  false, true,  14.0f, 1.0f, 1.0f, 0.0f, 0.4f, 0.05f, 4, 0, render_light_bands_all     },
        { true,  false, false, true,  false, 14.0f, 0.0f, 1.0f, 0.4f, 0.5f, 0.00f, 0, 4, render_light_bands_indoors },
        { false, false, true,  true,  false, 14.0f, 0.6f, 0.5f, 0.8f, 0.0f, 0.05f, 3, 3, render_light_bands_lights  },
        { true,  true,  false, false, true,   0.0f, 0.0f, 1.0f, 0.8f, 0.4f, 0.00f, 0, 0, render_light_bands_lights  },
        { false, true,  false, true,  false,  0.0f, 1.0f, 1.0f, 0.0f, 0.5f, 0.05f, 4, 3, render_light_bands_indoors },
        { true,  false, true,  false, true,  14.0f, 1.0f, 0.5f, 0.4f, 0.0f, 0.05f, 3, 0, render_light_bands_all     },
        { true,  true,  true,  false, true,  14.0f, 0.6f, 0.5f, 0.0f, 0.5f, 0.00f, 0, 4, render_light_bands_indoors },
        { false, false, false, true,  true,  14.0f, 0.0f, 1.0f, 0.8f, 0.4f, 0.05f, 4, 4, render_light_bands_lights  },
    };

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
    });
    require_not_null(rl);
    light_oracle_upload_walls(rl, walls, array_len(walls));

    float *hdr = mem_alloc(64U * 64U * 4U * sizeof(*hdr));

    for (size_t i = 0; i < array_len(rows); ++i) {
        const struct matrix_row *r = &rows[i];
        test_scope_push(
                test_loc_here(), "row=%zu hard=%d soft_obj=%d denoise=%d sun=%d bands=%u scope=%u",
                i, (int) r->hard_walls, (int) r->soft_objs, (int) r->denoise,
                (int) r->sun_on, (unsigned) r->bands, (unsigned) r->scope);

        render_light_set_quality(rl, (struct render_light_opts) {
            .scale = r->scale,
            .hard_wall_shadows = r->hard_walls,
            .soft_obj_shadows = r->soft_objs,
            .denoise_shadows = r->denoise,
            .disable_contact_ao = r->no_ao,
        });
        render_light_objs_clear(rl);
        render_light_obj_layer(rl, obj_rt, make_render_proj(22.0, 24.0, 6.0, 6.0), 6.0f, 1.0f);
        render_light_obj_layer(rl, obj_rt, make_render_proj(48.0, 30.0, 6.0, 6.0), 8.0f, 1.0f);
        render_light_set_env(rl, (struct render_light_env) {
            .ambient = {
                .out = { .color = make_rgba(120, 140, 170, 255), .intensity = 0.25f },
                .in  = { .color = make_rgba(60, 70, 90, 255), .intensity = 0.12f },
            },
            .roof_mask = roof,
            .roof_area = make_render_proj(0.0, 0.0, 64.0, 64.0),
            .roof_height = r->roof_h,
            .sun = {
                .on = r->sun_on,
                .color = make_rgba(255, 235, 200, 255),
                .intensity = 1.1f,
                .indoor_atten = r->indoor_atten,
                .azimuth = 0.58f,
                .elevation = 0.55f,
                .angular_radius = 0.05f,
            },
        });
        render_light_srcs_clear(rl);
        render_light_add(rl, (struct render_light_src) {
            .pos = make_pt(28.0, 28.0), .z = 10.0f, .radius = 30.0f,
            .core_radius = 8.0f, .falloff = 1.4f, .halo_falloff = 1.2f,
            .source_radius = 1.5f,
            .center = make_rgba(255, 190, 110, 255),
            .edge = make_rgba(240, 110, 60, 255),
            .intensity = 1.6f,
            .style_bands = r->src_bands,
            .band_soft = r->band_soft,
        });
        render_light_add(rl, (struct render_light_src) {
            .pos = make_pt(52.0, 22.0), .z = 10.0f, .radius = 28.0f,
            .falloff = 1.2f, .source_radius = 1.2f,
            .angle = 2.6f, .spread = 0.7f, .cone_soft = 0.2f,
            .center = make_rgba(110, 200, 255, 255),
            .intensity = 1.4f,
        });

        locus_cleanup(image_free) struct image img = light_oracle_solve_read(
                vp, rl, albedo, (struct render_light_composite_opts) {
                    .exposure = 1.0f,
                    .shoulder_knee = 0.8f,
                    .shadow_desat = r->desat,
                    .shadow_floor = r->floor_lift,
                    .band_soft = r->band_soft,
                    .style_bands = r->bands,
                    .scope = r->scope,
                });
        expect(rl->cache.has_objs);
        light_oracle_check_hdr(test_loc_here(), rl, vp, hdr);

        // Composited scene must stay opaque and non-blank.
        uint8_t max_luma = 0;
        size_t bad_alpha = 0;
        for (uint32_t y = 0; y < 64; ++y) {
            for (uint32_t x = 0; x < 64; ++x) {
                struct rgba px = *image_at(&img, x, y);
                if (px.a != 255) bad_alpha++;
                uint8_t m = locus_max(px.r, locus_max(px.g, px.b));
                if (m > max_luma) max_luma = m;
            }
        }
        expect_eq(bad_alpha, 0U);
        expect_gt(max_luma, 100U);

        test_scope_pop();
    }

    mem_free(hdr);
    render_target_free(obj_rt);
    render_target_free(roof);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 5. Differential PRNG fuzzing against exact 3D CPU raytracer oracle
// -----------------------------------------------------------------------------

struct light_oracle_fuzz_ctx
{
    bool inited;
    struct dim vp;
    struct render_target *albedo;
    struct render_target *roof;
    struct render_target *out;
    struct render_light *rl;
    float *hdr;
};

static bool light_oracle_fuzz_init(struct light_oracle_fuzz_ctx *ctx)
{
    if (!expect(engine_init_headless((struct engine_headless_opts) {
        .size = ctx->vp, .no_msaa = true,
    })))
    {
        return false;
    }
    ctx->inited = true;

    ctx->albedo = light_oracle_make_albedo(ctx->vp);
    ctx->roof = render_target_alloc((struct render_target_opts) {
        .viewport = ctx->vp,
        .area = make_rect(0, 0, ctx->vp.w, ctx->vp.h),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_r8,
    });
    ctx->out = render_target_alloc((struct render_target_opts) {
        .viewport = ctx->vp,
        .area = make_rect(0, 0, ctx->vp.w, ctx->vp.h),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_srgb8,
    });
    ctx->rl = render_light_alloc((struct render_light_opts) {
        .viewport = ctx->vp,
        .world_area = make_render_proj(0.0, 0.0, (double) ctx->vp.w, (double) ctx->vp.h),
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    ctx->hdr = mem_alloc((size_t) ctx->vp.w * (size_t) ctx->vp.h * 4U * sizeof(*ctx->hdr));
    return expect_not_null(ctx->albedo)
        && expect_not_null(ctx->roof)
        && expect_not_null(ctx->out)
        && expect_not_null(ctx->rl)
        && expect_not_null(ctx->hdr);
}

static void light_oracle_fuzz_free(struct light_oracle_fuzz_ctx *ctx)
{
    if (!ctx || !ctx->inited) return;
    mem_free(ctx->hdr);
    render_light_free(ctx->rl);
    render_target_free(ctx->out);
    render_target_free(ctx->roof);
    render_target_free(ctx->albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
    ctx->inited = false;
}

static struct image light_oracle_fuzz_solve_read(struct light_oracle_fuzz_ctx *ctx)
{
    render_light_solve(ctx->rl);
    render_target_begin(ctx->out, rgba_black());
    render_layer l = render_layer_push(1);
    render_light_composite(
            l, ctx->rl, ctx->albedo, make_rect(0, 0, ctx->vp.w, ctx->vp.h),
            (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
    render_layer_pop();
    render_target_end();
    return render_target_read(ctx->out);
}

static void light_oracle_fuzz_push_seg(
        struct test_fuzz *fz,
        struct light_oracle_fuzz_walls *w,
        struct pt a, struct pt b,
        float height, bool infinite, bool with_win)
{
    if (!with_win) {
        w->v[w->len++] = (struct light_oracle_wall) {
            .a = a, .b = b, .height = height, .opacity = 1.0f, .infinite = infinite,
        };
        return;
    }

    double dx = b.x - a.x, dy = b.y - a.y;
    double len = hypot(dx, dy);
    int64_t max_ww = locus_min((int64_t) (len * 0.45), (int64_t) len - 6);
    if (max_ww < 4) {
        w->v[w->len++] = (struct light_oracle_wall) {
            .a = a, .b = b, .height = height, .opacity = 1.0f, .infinite = infinite,
        };
        return;
    }

    double ww = (double) test_fuzz_irange(fz, 4, max_ww);
    double wo = (double) test_fuzz_irange(fz, 3, (int64_t) (len - ww - 3.0));
    double t0 = wo / len;
    double t1 = (wo + ww) / len;
    struct pt p0 = make_pt(a.x + dx * t0, a.y + dy * t0);
    struct pt p1 = make_pt(a.x + dx * t1, a.y + dy * t1);

    w->v[w->len++] = (struct light_oracle_wall) {
        .a = a, .b = p0, .height = height, .opacity = 1.0f, .infinite = infinite,
    };
    if (test_fuzz_bool(fz)) {
        // Tinted glass pane instead of open window.
        struct light_oracle_wall glass = {
            .a = p0, .b = p1, .height = height,
            .opacity = (float) test_fuzz_f64(fz, 0.55, 1.0),
            .infinite = infinite,
        };
        light_oracle_fuzz_rand_tint(fz, glass.tint);
        w->v[w->len++] = glass;
    }
    w->v[w->len++] = (struct light_oracle_wall) {
        .a = p1, .b = b, .height = height, .opacity = 1.0f, .infinite = infinite,
    };
}

static size_t light_oracle_build_sun_cmp_walls(
        const struct light_oracle_scene *sc, const struct pt corners[4],
        const struct render_light_env *env, bool hard_walls,
        size_t cap, struct light_oracle_wall *out_walls)
{
    bool crisp_sun = tanf(env->sun.angular_radius) <= 1e-5f;
    bool hard_wall_ray = hard_walls || crisp_sun;
    if (!sc->roof.active && !hard_wall_ray) return 0;

    memcpy(out_walls, sc->walls, sc->walls_len * sizeof(out_walls[0]));
    size_t n = sc->walls_len;
    double d_x = -(double) cosf(env->sun.azimuth);
    double d_y = -(double) sinf(env->sun.azimuth);
    double inv_tan = 1.0 / (double) tanf(env->sun.elevation);

    if (sc->roof.active) {
        // Also skip the 1-px GL_LINEAR bilinear roof-mask boundary projected onto the floor.
        double s_r = (double) sc->roof.height * inv_tan;
        double sx = d_x * s_r;
        double sy = d_y * s_r;
        struct pt rc[4] = {
            make_pt(sc->roof.x0 - sx, sc->roof.y0 - sy),
            make_pt(sc->roof.x1 - sx, sc->roof.y0 - sy),
            make_pt(sc->roof.x1 - sx, sc->roof.y1 - sy),
            make_pt(sc->roof.x0 - sx, sc->roof.y1 - sy),
        };
        for (size_t i = 0; i < array_len(rc); ++i)
            out_walls[n++] = (struct light_oracle_wall) { .a = rc[i], .b = rc[(i + 1) & 3U] };
        // On a razor-sharp 1-ray sun with under-roof transit attenuation, the 2 outer
        // silhouette corner rays also graze the 1-px GL_LINEAR roof-mask corner.
        if (env->sun.indoor_atten > 0.0f && crisp_sun) {
            size_t c0 = (sx * sy >= 0.0) ? 1U : 0U;
            out_walls[n++] = (struct light_oracle_wall) { .a = corners[c0], .b = rc[c0] };
            out_walls[n++] = (struct light_oracle_wall) {
                .a = corners[c0 + 2U], .b = rc[c0 + 2U],
            };
        }
    }

    // On any single-ray hard wall shadow (hard_walls or crisp_sun), exact 45 deg
    // wall-endpoint rays straddle float32 vs float64 sign flips at pixel centers;
    // exclude their 1-px ridge.
    if (hard_wall_ray) {
        for (size_t i = 0; i < sc->walls_len && n + 2 <= cap; ++i) {
            double sh = sc->walls[i].infinite ? 96.0 : (double) sc->walls[i].height * inv_tan;
            double wx = d_x * sh;
            double wy = d_y * sh;
            out_walls[n++] = (struct light_oracle_wall) {
                .a = sc->walls[i].a,
                .b = make_pt(sc->walls[i].a.x - wx, sc->walls[i].a.y - wy),
            };
            out_walls[n++] = (struct light_oracle_wall) {
                .a = sc->walls[i].b,
                .b = make_pt(sc->walls[i].b.x - wx, sc->walls[i].b.y - wy),
            };
        }
    }

    assert(n <= cap);
    return n;
}

static void light_oracle_fuzz_sun(
        struct test_fuzz *fz, struct light_oracle_fuzz_ctx *ctx)
{
    double x0 = (double) test_fuzz_irange(fz, 6, 14);
    double y0 = (double) test_fuzz_irange(fz, 6, 14);
    double x1 = x0 + (double) test_fuzz_irange(fz, 16, 26);
    double y1 = y0 + (double) test_fuzz_irange(fz, 16, 26);
    bool roofed = test_fuzz_bool(fz);
    float roof_h = (float) test_fuzz_f64(fz, 8.0, 16.0);
    float wall_h = (roofed && test_fuzz_bool(fz))
        ? roof_h : (float) test_fuzz_f64(fz, 4.0, (double) roof_h);

    uint32_t side_idx[4] = { 0, 1, 2, 3 };
    test_fuzz_shuffle(fz, side_idx, 4, sizeof(side_idx[0]));
    size_t n_win = (size_t) test_fuzz_range(fz, 1, 3);
    bool has_win[4] = {0};
    for (size_t i = 0; i < n_win; ++i) has_win[side_idx[i]] = true;

    struct pt corners[4] = {
        make_pt(x0, y0), make_pt(x1, y0), make_pt(x1, y1), make_pt(x0, y1),
    };
    struct light_oracle_fuzz_walls walls = {0};
    for (size_t s = 0; s < array_len(corners); ++s) {
        light_oracle_fuzz_push_seg(
                fz, &walls, corners[s], corners[(s + 1) & 3U],
                wall_h, false, has_win[s]);
    }

    struct light_oracle_scene sc = {
        .walls = walls.v,
        .walls_len = walls.len,
        .roof = { .x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1, .height = roof_h, .active = roofed },
    };

    render_target_begin(ctx->roof, rgba_black());
    if (roofed) {
        render_layer l = render_layer_push(1);
        render_rect(l, make_rect(
                (unit) llround(x0), (unit) llround(y0),
                (unit) llround(x1 - x0), (unit) llround(y1 - y0)),
                (struct render_rect_opts) { .fill = rgba_white() });
        render_layer_pop();
    }
    render_target_end();

    static const float atten_opts[] = { 0.0f, 0.4f, 1.0f };
    bool hard_walls = test_fuzz_bool(fz);
    struct render_light_env env = {
        .ambient = {
            .out = { .color = rgba_white(), .intensity = 0.05f },
            .in  = { .color = rgba_white(), .intensity = 0.02f },
        },
        .roof_mask = roofed ? ctx->roof : nullptr,
        .roof_area = make_render_proj(0.0, 0.0, (double) ctx->vp.w, (double) ctx->vp.h),
        .roof_height = roofed ? roof_h : 0.0f,
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 0.90f,
            .azimuth = (float) test_fuzz_f64(fz, 0.0, 2.0 * f64_pi),
            .elevation = (float) test_fuzz_f64(fz, 0.35, 1.25),
            .angular_radius = test_fuzz_chance(fz, 1, 4)
                ? 0.0f : (float) test_fuzz_f64(fz, 0.01, 0.07),
            .indoor_atten = atten_opts[test_fuzz_index(fz, array_len(atten_opts))],
        },
    };

    render_light_set_quality(ctx->rl, (struct render_light_opts) {
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
        .hard_wall_shadows = hard_walls,
    });
    render_light_srcs_clear(ctx->rl);
    light_oracle_upload_walls(ctx->rl, sc.walls, sc.walls_len);
    render_light_set_env(ctx->rl, env);

    locus_cleanup(image_free) struct image gpu = light_oracle_fuzz_solve_read(ctx);
    light_oracle_check_hdr(test_loc_here(), ctx->rl, ctx->vp, ctx->hdr);
    locus_cleanup(image_free) struct image cpu =
            light_oracle_render_sun(ctx->vp, &sc, &env, hard_walls);

    struct light_oracle_scene cmp_sc = sc;
    struct light_oracle_wall cmp_walls[64];
    size_t cmp_n = light_oracle_build_sun_cmp_walls(
            &sc, corners, &env, hard_walls, array_len(cmp_walls), cmp_walls);
    if (cmp_n) {
        cmp_sc.walls = cmp_walls;
        cmp_sc.walls_len = cmp_n;
    }

    struct light_oracle_diff d = light_oracle_compare(&cmp_sc, &gpu, &cpu, 1.8, 52);
    test_scope_push(
            test_loc_here(),
            "fuzz_sun roof=%d rh=%.1f wh=%.1f az=%.2f el=%.2f ang=%.3f att=%.1f hard=%d",
            (int) roofed, (double) roof_h, (double) wall_h, (double) env.sun.azimuth,
            (double) env.sun.elevation, (double) env.sun.angular_radius,
            (double) env.sun.indoor_atten, (int) hard_walls);
    light_oracle_check_diff(test_loc_here(), "fuzz_sun", &d, 10.0, 20U);
    test_scope_pop();
}

static struct pt light_oracle_fuzz_build_local_walls(
        struct test_fuzz *fz, struct light_oracle_fuzz_walls *walls,
        bool is_lwall, float wall_h, bool infinite)
{
    if (is_lwall) {
        double cx = (double) test_fuzz_irange(fz, 18, 30);
        double cy = (double) test_fuzz_irange(fz, 18, 30);
        double x_end = (cx >= 24.0) ? 4.0 : 44.0;
        double y_end = (cy >= 24.0) ? 4.0 : 44.0;
        bool win2 = test_fuzz_bool(fz);
        light_oracle_fuzz_push_seg(
                fz, walls, make_pt(x_end, cy), make_pt(cx, cy), wall_h, infinite, true);
        light_oracle_fuzz_push_seg(
                fz, walls, make_pt(cx, cy), make_pt(cx, y_end), wall_h, infinite, win2);

        double lx = test_fuzz_bool(fz)
            ? test_fuzz_f64(fz, 5.0, cx - 5.5) : test_fuzz_f64(fz, cx + 5.5, 43.0);
        double ly = test_fuzz_bool(fz)
            ? test_fuzz_f64(fz, 5.0, cy - 5.5) : test_fuzz_f64(fz, cy + 5.5, 43.0);
        return make_pt(lx, ly);
    }

    bool vert = test_fuzz_bool(fz);
    double coord = (double) test_fuzz_irange(fz, 18, 30);
    double mid = (double) test_fuzz_irange(fz, 20, 28);
    bool two_win = test_fuzz_bool(fz);
    struct pt p0 = vert ? make_pt(coord, 4.0)  : make_pt(4.0, coord);
    struct pt pm = vert ? make_pt(coord, mid)  : make_pt(mid, coord);
    struct pt p1 = vert ? make_pt(coord, 44.0) : make_pt(44.0, coord);
    if (two_win) {
        light_oracle_fuzz_push_seg(fz, walls, p0, pm, wall_h, infinite, true);
        light_oracle_fuzz_push_seg(fz, walls, pm, p1, wall_h, infinite, true);
    }
    else {
        light_oracle_fuzz_push_seg(fz, walls, p0, p1, wall_h, infinite, true);
    }
    double side = test_fuzz_bool(fz)
        ? test_fuzz_f64(fz, 5.0, coord - 5.5) : test_fuzz_f64(fz, coord + 5.5, 43.0);
    double along = test_fuzz_f64(fz, 8.0, 40.0);
    return vert ? make_pt(side, along) : make_pt(along, side);
}

static size_t light_oracle_build_local_cmp_walls(
        const struct light_oracle_scene *sc, const struct render_light_src *src,
        bool hard_walls, size_t cap, struct light_oracle_wall *out_walls)
{
    bool hard_cone = src->spread > 0.0f && src->cone_soft <= 1e-5f;
    if (!hard_cone && !hard_walls) return 0;

    memcpy(out_walls, sc->walls, sc->walls_len * sizeof(out_walls[0]));
    size_t n = sc->walls_len;
    if (hard_cone) {
        // Exclude the 2 zero-width hard-cone boundary rays where float32 vs float64
        // dot(d, dir) == cos(spread) ties can flip at exact diagonal pixel centers.
        double a_lo = (double) src->angle - (double) src->spread;
        double a_hi = (double) src->angle + (double) src->spread;
        out_walls[n++] = (struct light_oracle_wall) {
            .a = src->pos,
            .b = make_pt(src->pos.x + cos(a_lo) * (double) src->radius,
                         src->pos.y + sin(a_lo) * (double) src->radius),
        };
        out_walls[n++] = (struct light_oracle_wall) {
            .a = src->pos,
            .b = make_pt(src->pos.x + cos(a_hi) * (double) src->radius,
                         src->pos.y + sin(a_hi) * (double) src->radius),
        };
    }
    if (hard_walls) {
        // Exclude zero-width hard-wall endpoint shadow rays where float32 light pos
        // rounding vs float64 can flip sign along exact diagonal corner rays.
        for (size_t i = 0; i < sc->walls_len && n + 2 <= cap; ++i) {
            struct pt eps[2] = { sc->walls[i].a, sc->walls[i].b };
            for (size_t k = 0; k < 2; ++k) {
                double ex = eps[k].x - src->pos.x;
                double ey = eps[k].y - src->pos.y;
                double d = hypot(ex, ey);
                if (d <= 1e-4 || d >= (double) src->radius) continue;
                out_walls[n++] = (struct light_oracle_wall) {
                    .a = eps[k],
                    .b = make_pt(src->pos.x + (ex / d) * (double) src->radius,
                                 src->pos.y + (ey / d) * (double) src->radius),
                };
            }
        }
    }
    assert(n <= cap);
    return n;
}

static void light_oracle_fuzz_local(
        struct test_fuzz *fz, struct light_oracle_fuzz_ctx *ctx)
{
    bool is_lwall = test_fuzz_bool(fz);
    bool infinite = test_fuzz_chance(fz, 1, 3);
    float wall_h = (float) test_fuzz_f64(fz, 5.0, 16.0);
    struct light_oracle_fuzz_walls walls = {0};
    struct pt lpos = light_oracle_fuzz_build_local_walls(fz, &walls, is_lwall, wall_h, infinite);
    double lx = lpos.x, ly = lpos.y;

    struct light_oracle_scene sc = { .walls = walls.v, .walls_len = walls.len };
    bool hard_walls = test_fuzz_bool(fz);
    float radius = (float) test_fuzz_f64(fz, 24.0, 46.0);
    float core = test_fuzz_bool(fz) ? 0.0f : (float) test_fuzz_f64(fz, 4.0, (double) radius * 0.45);
    bool is_spot = test_fuzz_bool(fz);
    float spread = is_spot ? (float) test_fuzz_f64(fz, 0.45, 1.15) : 0.0f;
    float cone_soft = is_spot ? (float) test_fuzz_f64(fz, 0.0, (double) spread * 0.6) : 0.0f;
    float angle = is_spot
        ? (float) (atan2(24.0 - ly, 24.0 - lx) + test_fuzz_f64(fz, -0.45, 0.45)) : 0.0f;

    struct render_light_src src = {
        .pos = make_pt(lx, ly),
        .z = (float) test_fuzz_f64(fz, 4.0, 14.0),
        .radius = radius,
        .core_radius = core,
        .falloff = (float) test_fuzz_f64(fz, 0.7, 2.0),
        .halo_falloff = (float) test_fuzz_f64(fz, 0.8, 2.0),
        .source_radius = (float) test_fuzz_f64(fz, 0.0, 2.0),
        .angle = angle,
        .spread = spread,
        .cone_soft = cone_soft,
        .center = rgba_white(),
        .edge = make_rgba(210, 185, 155, 255),
        .intensity = (float) test_fuzz_f64(fz, 0.75, 1.0),
    };

    render_light_set_quality(ctx->rl, (struct render_light_opts) {
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
        .hard_wall_shadows = hard_walls,
    });
    render_light_set_env(ctx->rl, (struct render_light_env) {0});
    light_oracle_upload_walls(ctx->rl, sc.walls, sc.walls_len);
    render_light_srcs_clear(ctx->rl);
    render_light_add(ctx->rl, src);

    locus_cleanup(image_free) struct image gpu = light_oracle_fuzz_solve_read(ctx);
    light_oracle_check_hdr(test_loc_here(), ctx->rl, ctx->vp, ctx->hdr);
    locus_cleanup(image_free) struct image cpu =
            light_oracle_render_local(ctx->vp, &sc, &src, hard_walls);

    struct light_oracle_scene cmp_sc = sc;
    struct light_oracle_wall cmp_walls[24];
    size_t cmp_n = light_oracle_build_local_cmp_walls(
            &sc, &src, hard_walls, array_len(cmp_walls), cmp_walls);
    if (cmp_n) {
        cmp_sc.walls = cmp_walls;
        cmp_sc.walls_len = cmp_n;
    }

    struct light_oracle_diff d = light_oracle_compare(&cmp_sc, &gpu, &cpu, 1.8, 52);
    test_scope_push(
            test_loc_here(),
            "fuzz_local lwall=%d inf=%d wh=%.1f pos=(%.1f,%.1f) z=%.1f r=%.1f rs=%.2f sp=%.2f hard=%d",
            (int) is_lwall, (int) infinite, (double) wall_h, lx, ly, (double) src.z,
            (double) radius, (double) src.source_radius, (double) spread, (int) hard_walls);
    light_oracle_check_diff(test_loc_here(), "fuzz_local", &d, 10.0, 20U);
    test_scope_pop();
}

static void t_light_oracle_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(24);
    locus_cleanup(light_oracle_fuzz_free) struct light_oracle_fuzz_ctx ctx = {
        .vp = make_dim(48, 48),
    };

    while (test_fuzz_next(&fz)) {
        if (!ctx.inited) {
            require(light_oracle_fuzz_init(&ctx));
        }
        if (test_fuzz_bool(&fz))
            light_oracle_fuzz_sun(&fz, &ctx);
        else
            light_oracle_fuzz_local(&fz, &ctx);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case light_oracle_tests[] = {
    test_case(light_oracle_cpu_raytracer_sun),
    test_case(light_oracle_cpu_raytracer_local),
    test_case(light_oracle_whole_image_invariants),
    test_case(light_oracle_pairwise_matrix),
    test_fuzz_case(light_oracle_fuzz),
};
