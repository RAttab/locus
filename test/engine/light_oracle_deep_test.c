/* light_oracle_deep_test.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// deep oracle helpers (object stamping & HDR audit)
// -----------------------------------------------------------------------------

struct light_oracle_deep_obj_rts
{
    struct render_target *box;
    struct render_target *cyl;
};

static bool light_oracle_deep_obj_rts_init(struct light_oracle_deep_obj_rts *rts)
{
    rts->box = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(16, 16),
        .area = make_rect(0, 0, 16, 16),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_srgb8,
    });
    rts->cyl = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .area = make_rect(0, 0, 128, 128),
        .scale = { 1.0f, 1.0f },
        .fmt = render_target_fmt_srgb8,
    });
    if (!expect_not_null(rts->box) || !expect_not_null(rts->cyl)) return false;

    render_target_begin(rts->box, rgba_white());
    render_target_end();

    render_target_begin(rts->cyl, rgba_nil());
    {
        render_layer l = render_layer_push(1);
        render_circle(l, make_pos(64, 64), 64, (struct render_circle_opts) {
            .center = rgba_white(),
            .edge = rgba_white(),
        });
        render_layer_pop();
    }
    render_target_end();
    return true;
}

static void light_oracle_deep_obj_rts_free(struct light_oracle_deep_obj_rts *rts)
{
    if (!rts) return;
    render_target_free(rts->cyl);
    render_target_free(rts->box);
    *rts = (struct light_oracle_deep_obj_rts) {0};
}

static void light_oracle_deep_upload_objs(
        struct render_light *rl,
        const struct light_oracle_deep_obj_rts *rts,
        const struct light_oracle_obj *objs,
        size_t n)
{
    render_light_objs_clear(rl);
    for (size_t i = 0; i < n; ++i) {
        const struct light_oracle_obj *o = &objs[i];
        if (o->kind == light_oracle_obj_box) {
            render_light_obj_layer(
                    rl, rts->box,
                    make_render_proj(o->x0, o->y0, o->x1 - o->x0, o->y1 - o->y0),
                    o->height, 1.0f);
        }
        else {
            double r = o->x1;
            render_light_obj_layer(
                    rl, rts->cyl,
                    make_render_proj(o->x0 - r, o->y0 - r, 2.0 * r, 2.0 * r),
                    o->height, 1.0f);
        }
    }
}


// -----------------------------------------------------------------------------
// 1. Zoomed sub-cell NW roof corner (exposes center-tap & stepping bugs)
// -----------------------------------------------------------------------------

static void t_light_oracle_deep_zoomed_roof_corner(void)
{
    // 256x256 viewport viewing 6x6 world cells (~42.67 px/cell) with a decoupled
    // 128x128 roof mask: soft penumbras span ~25+ screen px, leaving 90%+ scored.
    const struct dim vp = make_dim(256, 256);
    const struct dim roof_vp = make_dim(128, 128);
    const struct render_proj wa = make_render_proj(0.0, 0.0, 6.0, 6.0);
    const double roof_tex_w = wa.w / (double) roof_vp.w;

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = wa,
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    const struct light_oracle_wall walls[] = {
        { .a = make_pt(1.5, 1.5), .b = make_pt(2.5, 1.5), .height = 2.5f, .opacity = 1.0f },
        { .a = make_pt(3.5, 1.5), .b = make_pt(4.5, 1.5), .height = 2.5f, .opacity = 1.0f },
        { .a = make_pt(4.5, 1.5), .b = make_pt(4.5, 4.5), .height = 2.5f, .opacity = 1.0f },
        { .a = make_pt(1.5, 4.5), .b = make_pt(4.5, 4.5), .height = 2.5f, .opacity = 1.0f },
        { .a = make_pt(1.5, 1.5), .b = make_pt(1.5, 2.5), .height = 2.5f, .opacity = 1.0f },
        { .a = make_pt(1.5, 3.5), .b = make_pt(1.5, 4.5), .height = 2.5f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc = {
        .walls = walls,
        .walls_len = array_len(walls),
        .roof = { .x0 = 1.5, .y0 = 1.5, .x1 = 4.5, .y1 = 4.5, .height = 2.5f, .active = true },
    };
    struct render_target *roof = light_oracle_make_roof_world(roof_vp, wa, &sc.roof);
    light_oracle_upload_walls(rl, sc.walls, sc.walls_len);

    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };
    static const float attens[] = { 0.5f, 1.0f };

    for (size_t ai = 0; ai < array_len(attens); ++ai) {
        struct render_light_env env = {
            .ambient = {
                .out = { .color = rgba_white(), .intensity = 0.05f },
                .in  = { .color = rgba_white(), .intensity = 0.02f },
            },
            .roof_mask = roof,
            .roof_area = wa,
            .roof_height = sc.roof.height,
            .sun = {
                .on = true,
                .color = rgba_white(),
                .intensity = 0.90f,
                .azimuth = 0.58f,
                .elevation = 0.52f,
                .angular_radius = 0.06f,
                .indoor_atten = attens[ai],
            },
        };

        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                    .vp = vp,
                    .world_area = wa,
                    .roof_tex_world = roof_tex_w,
                    .sun_samples = 208U,
                    .parallel = true,
                });

        for (int denoise = 0; denoise <= 1; ++denoise) {
            render_light_set_quality(rl, (struct render_light_opts) {
                .disable_contact_ao = true,
                .disable_obj_shadows = true,
                .denoise_shadows = (denoise != 0),
            });
            render_light_set_env(rl, env);
            locus_cleanup(image_free) struct image gpu =
                    light_oracle_solve_read(vp, rl, albedo, comp);
            light_oracle_check_hdr(test_loc_here(), rl, vp, nullptr);

            char label[64];
            snprintf(label, sizeof(label), "deep_zoomed_roof_att%u_dn%d",
                    (unsigned) (attens[ai] * 10.0f), denoise);
            // Bilateral denoise is an edge-preserving nonlinear filter: it smoothly removes
            // IGN grain on wide roof penumbras (lowering raw RMSE) while slightly steepening
            // narrow 2-px wall-corner ramps, so check strict RMSE & soft-penumbra smoothness.
            light_oracle_check_deep(
                    test_loc_here(), label, &sc, wa, &gpu, &cpu,
                    (struct light_oracle_deep_gate) {
                        .edge_margin_px = 2.0,
                        .raw_leak_thresh = denoise ? 42 : 34,
                        .raw_max_rmse = denoise ? 4.5 : 7.5,
                        .raw_max_leaks = 120U,
                        .box_leak_thresh = denoise ? 34 : 20,
                        .box_max_rmse = denoise ? 3.8 : 4.0,
                        .box_max_leaks = denoise ? 16U : 8U,
                        .grad_max_excess = denoise ? 0 : 22,
                    });
        }
    }

    // Also test a wall-free roof canopy (wall_cnt == 0) so eval_roof_sun_vis() is
    // verified directly without entering eval_sun_roof_walls_joint().
    {
        const struct light_oracle_scene sc_canopy = { .roof = sc.roof };
        render_light_walls_clear(rl);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true,
            .disable_obj_shadows = true,
        });
        struct render_light_env env = {
            .ambient = {
                .out = { .color = rgba_white(), .intensity = 0.05f },
                .in  = { .color = rgba_white(), .intensity = 0.02f },
            },
            .roof_mask = roof,
            .roof_area = wa,
            .roof_height = sc.roof.height,
            .sun = {
                .on = true, .color = rgba_white(), .intensity = 0.90f,
                .azimuth = 0.58f, .elevation = 0.52f, .angular_radius = 0.06f,
                .indoor_atten = 0.0f,
            },
        };
        render_light_set_env(rl, env);
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc_canopy, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                    .vp = vp, .world_area = wa, .roof_tex_world = roof_tex_w,
                    .sun_samples = 208U, .parallel = true,
                });
        light_oracle_check_deep(
                test_loc_here(), "deep_zoomed_roof_canopy", &sc_canopy, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.0,
                    .raw_leak_thresh = 42,
                    .raw_max_rmse = 8.0,
                    .raw_max_leaks = 160U,
                    .box_leak_thresh = 20,
                    .box_max_rmse = 4.0,
                    .box_max_leaks = 8U,
                    .grad_max_excess = 20,
                });
    }

    render_target_free(roof);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 2. Concave L-shaped roof + dual stained-glass windows at zoomed scale
// -----------------------------------------------------------------------------

static void t_light_oracle_deep_l_roof_and_glass(void)
{
    const struct dim vp = make_dim(256, 256);
    const struct render_proj wa = make_render_proj(0.0, 0.0, 8.0, 8.0);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = wa,
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    // L-shaped building: top wing [1.5..6.0] x [1.5..3.5] + left wing [1.5..3.5] x [3.5..6.0],
    // creating a concave interior corner at (3.5, 3.5), with red & cyan stained glass.
    const struct light_oracle_wall walls[] = {
        // North wall (with red stained-glass window [2.5..3.75])
        { .a = make_pt(1.5, 1.5),  .b = make_pt(2.5, 1.5),  .height = 2.6f, .opacity = 1.0f },
        { .a = make_pt(2.5, 1.5),  .b = make_pt(3.75, 1.5), .height = 2.6f, .opacity = 1.0f,
          .tint = { 1.0f, 0.10f, 0.10f } },
        { .a = make_pt(3.75, 1.5), .b = make_pt(6.0, 1.5),  .height = 2.6f, .opacity = 1.0f },
        // East wall of top wing
        { .a = make_pt(6.0, 1.5),  .b = make_pt(6.0, 3.5),  .height = 2.6f, .opacity = 1.0f },
        // Concave horizontal re-entrant wall (with open doorway [4.25..5.25])
        { .a = make_pt(3.5, 3.5),  .b = make_pt(4.25, 3.5), .height = 2.6f, .opacity = 1.0f },
        { .a = make_pt(5.25, 3.5), .b = make_pt(6.0, 3.5),  .height = 2.6f, .opacity = 1.0f },
        // Concave vertical re-entrant wall (with cyan stained-glass window [4.0..5.25])
        { .a = make_pt(3.5, 3.5),  .b = make_pt(3.5, 4.0),  .height = 2.6f, .opacity = 1.0f },
        { .a = make_pt(3.5, 4.0),  .b = make_pt(3.5, 5.25), .height = 2.6f, .opacity = 1.0f,
          .tint = { 0.05f, 0.85f, 1.0f } },
        { .a = make_pt(3.5, 5.25), .b = make_pt(3.5, 6.0),  .height = 2.6f, .opacity = 1.0f },
        // South & west walls of left wing
        { .a = make_pt(1.5, 6.0),  .b = make_pt(3.5, 6.0),  .height = 2.6f, .opacity = 1.0f },
        { .a = make_pt(1.5, 1.5),  .b = make_pt(1.5, 3.0),  .height = 2.6f, .opacity = 1.0f },
        { .a = make_pt(1.5, 4.0),  .b = make_pt(1.5, 6.0),  .height = 2.6f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc = {
        .walls = walls,
        .walls_len = array_len(walls),
        .roof = {
            .x0 = 1.5, .y0 = 1.5, .x1 = 6.0, .y1 = 3.5,
            .extra = { { .x0 = 1.5, .y0 = 3.5, .x1 = 3.5, .y1 = 6.0 } },
            .extra_len = 1U,
            .height = 2.6f,
            .active = true,
        },
    };
    struct render_target *roof = light_oracle_make_roof_world(vp, wa, &sc.roof);
    light_oracle_upload_walls(rl, sc.walls, sc.walls_len);

    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };
    static const float attens[] = { 0.0f, 0.7f };

    for (size_t i = 0; i < array_len(attens); ++i) {
        struct render_light_env env = {
            .ambient = {
                .out = { .color = rgba_white(), .intensity = 0.05f },
                .in  = { .color = rgba_white(), .intensity = 0.02f },
            },
            .roof_mask = roof,
            .roof_area = wa,
            .roof_height = sc.roof.height,
            .sun = {
                .on = true,
                .color = rgba_white(),
                .intensity = 0.90f,
                .azimuth = 0.72f,
                .elevation = 0.58f,
                .angular_radius = 0.05f,
                .indoor_atten = attens[i],
            },
        };
        render_light_set_env(rl, env);
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        light_oracle_check_hdr(test_loc_here(), rl, vp, nullptr);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                    .vp = vp,
                    .world_area = wa,
                    .sun_samples = 208U,
                    .parallel = true,
                });

        char label[64];
        snprintf(label, sizeof(label), "deep_l_roof_glass_att%u",
                (unsigned) (attens[i] * 10.0f));
        light_oracle_check_deep(
                test_loc_here(), label, &sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.0,
                    .raw_leak_thresh = 36,
                    .raw_max_rmse = 7.5,
                    .raw_max_leaks = 140U,
                    .box_leak_thresh = 24,
                    .box_max_rmse = 4.5,
                    .box_max_leaks = 24U,
                    .grad_max_excess = 28,
                });
    }

    render_target_free(roof);
    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 3. Multi-light local point + spotlight across finite walls & stained glass
// -----------------------------------------------------------------------------

static void t_light_oracle_deep_local_and_multi(void)
{
    const struct dim vp = make_dim(256, 256);
    const struct render_proj wa = make_render_proj(0.0, 0.0, 8.0, 8.0);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = wa,
        .disable_contact_ao = true,
        .disable_obj_shadows = true,
    });
    require_not_null(rl);

    const struct light_oracle_wall walls[] = {
        { .a = make_pt(4.0, 1.0), .b = make_pt(4.0, 2.5), .height = 2.2f, .opacity = 1.0f },
        { .a = make_pt(4.0, 3.5), .b = make_pt(4.0, 4.5), .height = 2.2f, .opacity = 1.0f },
        { .a = make_pt(4.0, 4.5), .b = make_pt(4.0, 5.75), .height = 2.2f, .opacity = 0.85f,
          .tint = { 1.0f, 0.30f, 0.05f } },
        { .a = make_pt(4.0, 5.75), .b = make_pt(4.0, 7.0), .height = 2.2f, .opacity = 1.0f },
    };
    const struct light_oracle_scene sc = {
        .walls = walls,
        .walls_len = array_len(walls),
    };
    light_oracle_upload_walls(rl, sc.walls, sc.walls_len);
    render_light_set_env(rl, (struct render_light_env) {0});

    const struct render_light_src srcs[] = {
        {
            .pos = make_pt(2.0, 4.0),
            .z = 1.8f,
            .radius = 5.5f,
            .core_radius = 1.6f,
            .falloff = 1.4f,
            .halo_falloff = 1.2f,
            .source_radius = 0.30f,
            .center = make_rgba(255, 220, 170, 255),
            .edge = make_rgba(210, 140, 90, 255),
            .intensity = 0.85f,
        },
        {
            .pos = make_pt(6.2, 2.2),
            .z = 2.0f,
            .radius = 5.8f,
            .falloff = 1.2f,
            .source_radius = 0.22f,
            .angle = 2.55f,
            .spread = 0.65f,
            .cone_soft = 0.20f,
            .center = make_rgba(140, 210, 255, 255),
            .intensity = 0.80f,
        },
    };
    for (size_t i = 0; i < array_len(srcs); ++i) render_light_add(rl, srcs[i]);

    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };
    for (int hard = 0; hard <= 1; ++hard) {
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true,
            .disable_obj_shadows = true,
            .hard_wall_shadows = (hard != 0),
        });
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        light_oracle_check_hdr(test_loc_here(), rl, vp, nullptr);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, nullptr, srcs, array_len(srcs), (struct light_oracle_render_opts) {
                    .vp = vp,
                    .world_area = wa,
                    .local_u = 32U,
                    .local_v = 8U,
                    .hard_walls = (hard != 0),
                    .parallel = true,
                });

        char label[64];
        snprintf(label, sizeof(label), "deep_multi_local_hard%d", hard);
        light_oracle_check_deep(
                test_loc_here(), label, &sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.0,
                    .raw_leak_thresh = 24,
                    .raw_max_rmse = 4.5,
                    .raw_max_leaks = 16U,
                    .box_leak_thresh = 18,
                    .box_max_rmse = 3.5,
                    .box_max_leaks = 8U,
                    .grad_max_excess = hard ? 0 : 22,
                });
    }

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 4. Exact 3D object heightfield oracle (boxes + cylinders, hard & soft, z_recv)
// -----------------------------------------------------------------------------

static void t_light_oracle_deep_3d_objects(void)
{
    const struct dim vp = make_dim(256, 256);
    const struct render_proj wa = make_render_proj(0.0, 0.0, 8.0, 8.0);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = wa,
        .disable_contact_ao = true,
        .disable_obj_shadows = false,
    });
    require_not_null(rl);

    locus_cleanup(light_oracle_deep_obj_rts_free) struct light_oracle_deep_obj_rts obj_rts = {0};
    require(light_oracle_deep_obj_rts_init(&obj_rts));

    // Tall pillar box (h=3.0), lower crate box (h=1.2, partially inside pillar's shadow
    // to test z_recv elevation), and a cylindrical column (h=2.4).
    const struct light_oracle_obj objs[] = {
        { .kind = light_oracle_obj_box, .x0 = 2.0, .y0 = 2.0, .x1 = 3.0, .y1 = 3.0, .height = 3.0f },
        { .kind = light_oracle_obj_box, .x0 = 3.5, .y0 = 3.25, .x1 = 4.75, .y1 = 4.25, .height = 1.2f },
        { .kind = light_oracle_obj_cyl, .x0 = 5.5, .y0 = 2.5, .x1 = 0.625, .height = 2.4f },
    };
    const struct light_oracle_scene sc = {
        .objs = objs,
        .objs_len = array_len(objs),
    };
    light_oracle_deep_upload_objs(rl, &obj_rts, sc.objs, sc.objs_len);

    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    // A. Sun + 3D objects: both single-ray hard objects and 5-ray soft objects.
    struct render_light_env env = {
        .ambient = {
            .out = { .color = rgba_white(), .intensity = 0.06f },
        },
        .sun = {
            .on = true,
            .color = rgba_white(),
            .intensity = 0.90f,
            .azimuth = 0.55f,
            .elevation = 0.65f,
            .angular_radius = 0.06f,
        },
    };
    render_light_set_env(rl, env);

    for (int soft = 0; soft <= 1; ++soft) {
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true,
            .disable_obj_shadows = false,
            .soft_obj_shadows = (soft != 0),
        });
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        light_oracle_check_hdr(test_loc_here(), rl, vp, nullptr);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                    .vp = vp,
                    .world_area = wa,
                    .sun_samples = 208U,
                    .soft_objs = (soft != 0),
                    .parallel = true,
                });

        char label[64];
        snprintf(label, sizeof(label), "deep_3d_objs_sun_soft%d", soft);
        // Exact Amanatides-Woo mip-0 DDA eliminates skipped box corners/top caps but
        // conservatively dilates a GL_NEAREST curved cylinder rim by up to ~0.5 texel
        // along both extruded tangent rays (~94 px in soft0, ~0.5-px shift in soft1).
        light_oracle_check_deep(
                test_loc_here(), label, &sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.5,
                    .raw_leak_thresh = 44,
                    .raw_max_rmse = soft ? 8.5 : 5.8,
                    .raw_max_leaks = soft ? 180U : 140U,
                    .box_leak_thresh = soft ? 24 : 38,
                    .box_max_rmse = soft ? 5.0 : 2.5,
                    .box_max_leaks = soft ? 64U : 32U,
                    .grad_max_excess = soft ? 32 : 0,
                });
    }

    // B. Local point light + 5-ray soft 3D objects + rooftop z_recv check.
    render_light_set_env(rl, (struct render_light_env) {0});
    render_light_set_quality(rl, (struct render_light_opts) {
        .disable_contact_ao = true,
        .disable_obj_shadows = false,
        .soft_obj_shadows = true,
    });
    const struct render_light_src src = {
        .pos = make_pt(1.2, 1.5),
        .z = 2.4f,
        .radius = 7.5f,
        .falloff = 1.2f,
        .source_radius = 0.25f,
        .center = rgba_white(),
        .intensity = 0.95f,
    };
    render_light_add(rl, src);
    locus_cleanup(image_free) struct image gpu_l = light_oracle_solve_read(vp, rl, albedo, comp);
    light_oracle_check_hdr(test_loc_here(), rl, vp, nullptr);
    locus_cleanup(image_free) struct image cpu_l = light_oracle_render_scene(
            &sc, nullptr, &src, 1U, (struct light_oracle_render_opts) {
                .vp = vp,
                .world_area = wa,
                .local_u = 32U,
                .local_v = 8U,
                .soft_objs = true,
                .parallel = true,
            });
    light_oracle_check_deep(
            test_loc_here(), "deep_3d_objs_local_soft", &sc, wa, &gpu_l, &cpu_l,
            (struct light_oracle_deep_gate) {
                .edge_margin_px = 2.5,
                .raw_leak_thresh = 44,
                .raw_max_rmse = 8.5,
                .raw_max_leaks = 180U,
                .box_leak_thresh = 24,
                .box_max_rmse = 5.0,
                .box_max_leaks = 32U,
                .grad_max_excess = 32,
            });

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 5. Targeted regression suite for fuzz-caught corner/joint/DDA invariants
// -----------------------------------------------------------------------------

static void t_light_oracle_deep_regressions(void)
{
    const struct dim vp = make_dim(192, 192);
    const struct dim roof_vp = make_dim(128, 128);
    const struct render_light_composite_opts comp = { .shoulder_knee = 1.0f };

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = vp, .no_msaa = true,
    })));

    struct render_target *albedo = light_oracle_make_albedo(vp);
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = vp,
        .world_area = make_render_proj(0.0, 0.0, 7.0, 7.0),
        .disable_contact_ao = true,
    });
    require_not_null(albedo);
    require_not_null(rl);

    locus_cleanup(light_oracle_deep_obj_rts_free) struct light_oracle_deep_obj_rts obj_rts = {0};
    require(light_oracle_deep_obj_rts_init(&obj_rts));

    // A. Under-roof corner transit with low walls (wall_h < roof_h) and att=1.0
    //    (guards against coarse 2-texel transit_step skipping roof corner chords).
    {
        const struct render_proj wa = make_render_proj(0.0, 0.0, 7.0, 7.0);
        const double roof_tex_w = wa.w / (double) roof_vp.w;
        render_light_resize(rl, vp, wa);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = true,
        });
        const struct light_oracle_wall walls[] = {
            { .a = make_pt(1.421875, 1.421875), .b = make_pt(5.03125, 1.421875), .height = 1.33f, .opacity = 1.0f },
            { .a = make_pt(5.03125, 1.421875),  .b = make_pt(5.03125, 5.03125),  .height = 1.33f, .opacity = 1.0f },
            { .a = make_pt(5.03125, 5.03125),   .b = make_pt(1.421875, 5.03125), .height = 1.33f, .opacity = 1.0f },
            { .a = make_pt(1.421875, 5.03125),  .b = make_pt(1.421875, 1.421875),.height = 1.33f, .opacity = 1.0f },
        };
        const struct light_oracle_scene sc = {
            .walls = walls, .walls_len = array_len(walls),
            .roof = { .x0 = 1.421875, .y0 = 1.421875, .x1 = 5.03125, .y1 = 5.03125,
                      .height = 3.11f, .active = true },
        };
        struct render_target *roof = light_oracle_make_roof_world(roof_vp, wa, &sc.roof);
        struct render_light_env env = {
            .ambient = {
                .out = { .color = rgba_white(), .intensity = 0.04f },
                .in  = { .color = rgba_white(), .intensity = 0.02f },
            },
            .roof_mask = roof, .roof_area = wa, .roof_height = sc.roof.height,
            .sun = {
                .on = true, .color = rgba_white(), .intensity = 0.85f,
                .azimuth = 5.27f, .elevation = 1.07f, .angular_radius = 0.040f,
                .indoor_atten = 1.0f,
            },
        };
        light_oracle_upload_walls(rl, sc.walls, sc.walls_len);
        render_light_set_env(rl, env);
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                    .vp = vp, .world_area = wa, .roof_tex_world = roof_tex_w,
                    .sun_samples = 128U, .parallel = true,
                });
        light_oracle_check_deep(
                test_loc_here(), "regress_roof_corner_transit", &sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.0,
                    .raw_leak_thresh = 48, .raw_max_rmse = 6.0, .raw_max_leaks = 120U,
                    .box_leak_thresh = 28, .box_max_rmse = 4.0, .box_max_leaks = 80U,
                });
        render_target_free(roof);
    }

    // B. Hard walls + soft roof sun (guards joint split-ray roof+wall sealing and
    //    8-tap soft under-roof transit instead of razor-sharp centerline seams).
    {
        const struct render_proj wa = make_render_proj(0.0, 0.0, 8.0, 8.0);
        const double roof_tex_w = wa.w / (double) roof_vp.w;
        render_light_resize(rl, vp, wa);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = true,
            .hard_wall_shadows = true,
        });
        const struct light_oracle_roof roof_cfg = {
            .x0 = 1.625, .y0 = 1.625, .x1 = 5.75, .y1 = 5.75, .active = true,
        };
        struct render_target *roof = light_oracle_make_roof_world(roof_vp, wa, &roof_cfg);

        static const float attens[] = { 0.0f, 1.0f };
        static const float azs[] = { 2.56f, 2.77f };
        static const float els[] = { 0.44f, 0.48f };
        static const float roof_hs[] = { 1.82f, 3.00f };
        static const float wall_hs[] = { 1.82f, 1.63f };
        for (size_t i = 0; i < array_len(attens); ++i) {
            const struct light_oracle_wall w_i[] = {
                { .a = make_pt(1.625, 1.625), .b = make_pt(5.75, 1.625), .height = wall_hs[i], .opacity = 1.0f },
                { .a = make_pt(5.75, 1.625),  .b = make_pt(5.75, 5.75),  .height = wall_hs[i], .opacity = 1.0f },
                { .a = make_pt(5.75, 5.75),   .b = make_pt(1.625, 5.75), .height = wall_hs[i], .opacity = 1.0f },
                { .a = make_pt(1.625, 5.75),  .b = make_pt(1.625, 1.625),.height = wall_hs[i], .opacity = 1.0f },
            };
            const struct light_oracle_scene sc_i = {
                .walls = w_i, .walls_len = array_len(w_i),
                .roof = { .x0 = 1.625, .y0 = 1.625, .x1 = 5.75, .y1 = 5.75,
                          .height = roof_hs[i], .active = true },
            };
            light_oracle_upload_walls(rl, sc_i.walls, sc_i.walls_len);
            struct render_light_env env = {
                .ambient = {
                    .out = { .color = rgba_white(), .intensity = 0.04f },
                    .in  = { .color = rgba_white(), .intensity = 0.02f },
                },
                .roof_mask = roof, .roof_area = wa, .roof_height = sc_i.roof.height,
                .sun = {
                    .on = true, .color = rgba_white(), .intensity = 0.85f,
                    .azimuth = azs[i], .elevation = els[i], .angular_radius = 0.065f,
                    .indoor_atten = attens[i],
                },
            };
            render_light_set_env(rl, env);
            locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
            locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                    &sc_i, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                        .vp = vp, .world_area = wa, .roof_tex_world = roof_tex_w,
                        .sun_samples = 128U, .hard_walls = true, .parallel = true,
                    });
            char label[64];
            snprintf(label, sizeof(label), "regress_hard_wall_soft_roof_att%u",
                    (unsigned) (attens[i] * 10.0f));
            light_oracle_check_deep(
                    test_loc_here(), label, &sc_i, wa, &gpu, &cpu,
                    (struct light_oracle_deep_gate) {
                        .edge_margin_px = 2.0,
                        .raw_leak_thresh = 48, .raw_max_rmse = 6.5, .raw_max_leaks = 160U,
                        .box_leak_thresh = 36, .box_max_rmse = 5.0, .box_max_leaks = 160U,
                    });
        }
        render_target_free(roof);
    }

    // C. Hard sun + grazing cylinder top cap & snapped box corner (guards exact
    //    Amanatides-Woo mip-0 DDA cell traversal without fixed delta_s skips).
    {
        const struct render_proj wa = make_render_proj(0.0, 0.0, 6.0, 6.0);
        render_light_resize(rl, vp, wa);
        render_light_walls_clear(rl);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = false,
            .hard_wall_shadows = true, .soft_obj_shadows = false,
        });
        const struct light_oracle_obj objs[] = {
            { .kind = light_oracle_obj_box, .x0 = 2.0, .y0 = 2.0, .x1 = 2.84375, .y1 = 2.84375, .height = 0.91f },
            { .kind = light_oracle_obj_cyl, .x0 = 5.04, .y0 = 3.0, .x1 = 0.48, .height = 1.13f },
        };
        const struct light_oracle_scene sc = { .objs = objs, .objs_len = array_len(objs) };
        struct render_light_env env = {
            .ambient = { .out = { .color = rgba_white(), .intensity = 0.04f } },
            .sun = {
                .on = true, .color = rgba_white(), .intensity = 0.85f,
                .azimuth = 2.06f, .elevation = 0.73f, .angular_radius = 0.0f,
            },
        };
        light_oracle_deep_upload_objs(rl, &obj_rts, sc.objs, sc.objs_len);
        render_light_set_env(rl, env);
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                    .vp = vp, .world_area = wa, .sun_samples = 1U,
                    .hard_walls = true, .soft_objs = false, .parallel = true,
                });
        light_oracle_check_deep(
                test_loc_here(), "regress_hard_obj_dda", &sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.5,
                    .raw_leak_thresh = 48, .raw_max_rmse = 8.5, .raw_max_leaks = 160U,
                    .box_leak_thresh = 36, .box_max_rmse = 5.0, .box_max_leaks = 120U,
                });
    }

    // D. Correlated wall/stained-glass + soft 3D object occlusion (guards against
    //    factored wall*object horizontal ghost beams and vertical double-darkening).
    {
        const struct render_proj wa = make_render_proj(0.0, 0.0, 7.0, 7.0);
        render_light_resize(rl, vp, wa);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = false,
            .soft_obj_shadows = true,
        });
        const struct light_oracle_wall walls[] = {
            { .a = make_pt(1.421875, 1.421875), .b = make_pt(5.03125, 1.421875), .height = 2.44f, .opacity = 1.0f },
            { .a = make_pt(5.03125, 1.421875),  .b = make_pt(5.03125, 2.19f),    .height = 2.44f, .opacity = 1.0f },
            { .a = make_pt(5.03125, 2.19f),     .b = make_pt(5.03125, 3.06f),    .height = 2.44f, .opacity = 0.89f,
              .tint = { 1.0f, 0.045f, 0.021f } },
            { .a = make_pt(5.03125, 3.06f),     .b = make_pt(5.03125, 5.03125),  .height = 2.44f, .opacity = 1.0f },
            { .a = make_pt(5.03125, 5.03125),   .b = make_pt(3.73f, 5.03125),    .height = 2.44f, .opacity = 1.0f },
            { .a = make_pt(2.54f, 5.03125),     .b = make_pt(1.421875, 5.03125), .height = 2.44f, .opacity = 1.0f },
            { .a = make_pt(1.421875, 5.03125),  .b = make_pt(1.421875, 1.421875),.height = 2.44f, .opacity = 1.0f },
        };
        const struct light_oracle_obj objs[] = {
            { .kind = light_oracle_obj_box, .x0 = 2.333333, .y0 = 2.333333, .x1 = 3.317708, .y1 = 3.317708, .height = 1.51f },
            { .kind = light_oracle_obj_cyl, .x0 = 5.88, .y0 = 3.50, .x1 = 0.56, .height = 1.57f },
        };
        const struct light_oracle_scene sc = {
            .walls = walls, .walls_len = array_len(walls),
            .objs = objs, .objs_len = array_len(objs),
        };
        struct render_light_env env = {
            .ambient = { .out = { .color = rgba_white(), .intensity = 0.04f } },
            .sun = {
                .on = true, .color = rgba_white(), .intensity = 0.85f,
                .azimuth = 1.12f, .elevation = 0.43f, .angular_radius = 0.070f,
            },
        };
        light_oracle_upload_walls(rl, sc.walls, sc.walls_len);
        light_oracle_deep_upload_objs(rl, &obj_rts, sc.objs, sc.objs_len);
        render_light_set_env(rl, env);
        render_light_srcs_clear(rl);
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                    .vp = vp, .world_area = wa, .sun_samples = 128U,
                    .soft_objs = true, .parallel = true,
                });
        light_oracle_check_deep(
                test_loc_here(), "regress_wall_obj_joint_sun", &sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.5,
                    .raw_leak_thresh = 48, .raw_max_rmse = 6.0, .raw_max_leaks = 80U,
                    .box_leak_thresh = 28, .box_max_rmse = 4.0, .box_max_leaks = 64U,
                });
    }

    // E. Indoor skylight past a distant outdoor wall under hard_walls = true
    //    (guards that split_dir roof sealing requires s_w <= s_r + roof_back so
    //    high skylight rays clear distant walls outside the roof overhang).
    {
        const struct render_proj wa = make_render_proj(0.0, 0.0, 12.0, 12.0);
        const double roof_tex_w = wa.w / (double) roof_vp.w;
        render_light_resize(rl, vp, wa);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = true,
            .hard_wall_shadows = true,
        });
        const struct light_oracle_wall walls[] = {
            // Distant outdoor wall at x = 8.0 (height matches roof_h, well past s_r + roof_back).
            { .a = make_pt(8.0, 1.5), .b = make_pt(8.0, 10.5), .height = 2.0f, .opacity = 1.0f },
        };
        const struct light_oracle_scene sc = {
            .walls = walls, .walls_len = array_len(walls),
            // Roof edge x = 6.0 left open (no wall) so sun at az = pi shines indoors.
            .roof = { .x0 = 0.75, .y0 = 1.5, .x1 = 6.0, .y1 = 10.5,
                      .height = 2.0f, .active = true },
        };
        struct render_target *roof = light_oracle_make_roof_world(roof_vp, wa, &sc.roof);
        struct render_light_env env = {
            .ambient = {
                .out = { .color = rgba_white(), .intensity = 0.04f },
                .in  = { .color = rgba_white(), .intensity = 0.02f },
            },
            .roof_mask = roof, .roof_area = wa, .roof_height = sc.roof.height,
            .sun = {
                .on = true, .color = rgba_white(), .intensity = 0.90f,
                .azimuth = (float) f64_pi, .elevation = 0.65f, .angular_radius = 0.06f,
                .indoor_atten = 0.0f,
            },
        };
        light_oracle_upload_walls(rl, sc.walls, sc.walls_len);
        render_light_set_env(rl, env);
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                    .vp = vp, .world_area = wa, .roof_tex_world = roof_tex_w,
                    .sun_samples = 128U, .hard_walls = true, .parallel = true,
                });
        // Pixel (55, 96) => (3.46875, 6.03125): inside the roof penumbra where the ray
        // clears the roof edge at s_r <= 2.86 and crosses x = 8.0 at s_w = 4.53 > s_r + roof_back.
        struct rgba px_gpu = *image_at(&gpu, 55, 96);
        struct rgba px_cpu = *image_at(&cpu, 55, 96);
        expect_gt(px_gpu.r, 180);
        expect_gt(px_cpu.r, 180);
        light_oracle_check_deep(
                test_loc_here(), "regress_skylight_distant_wall_hard", &sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.0,
                    .raw_leak_thresh = 48, .raw_max_rmse = 6.5, .raw_max_leaks = 160U,
                    .box_leak_thresh = 36, .box_max_rmse = 5.0, .box_max_leaks = 160U,
                });
        render_target_free(roof);
    }

    // F. Wall-free floating canopies with indoor_atten = 1.0:
    //    (1) diagonal corner transit guards sample_roof_hard() against GL_LINEAR
    //        1-2 texel translucent corner leaks in eval_roof_transit_ray();
    //    (2) near-axis penumbra guards use_joint when u_sun_slice.y == 0u and
    //        under-roof transit is active (prevents v_roof * t_wall double-darkening
    //        and GL_LINEAR edge leaks in eval_joint_transit_vis()).
    {
        struct canopy_case
        {
            const char *label;
            double world_sz;
            double x0, y0, x1, y1;
            float roof_h, azimuth, elevation, angular_radius;
            bool check_px;
            uint32_t px_x, px_y;
        };
        static const struct canopy_case cases[] = {
            {
                .label = "regress_canopy_corner_transit",
                .world_sz = 10.0,
                .x0 = 2.03125, .y0 = 2.03125, .x1 = 7.1875, .y1 = 7.1875,
                .roof_h = 2.29f, .azimuth = 2.21f, .elevation = 0.67f, .angular_radius = 0.043f,
            },
            {
                .label = "regress_canopy_penumbra_joint",
                .world_sz = 8.0,
                .x0 = 1.625, .y0 = 1.625, .x1 = 5.75, .y1 = 5.75,
                .roof_h = 2.11f, .azimuth = 0.05f, .elevation = 0.86f, .angular_radius = 0.060f,
                .check_px = true, .px_x = 157U, .px_y = 139U,
            },
        };

        render_light_walls_clear(rl);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = true,
        });
        for (size_t i = 0; i < array_len(cases); ++i) {
            const struct canopy_case *c = &cases[i];
            const struct render_proj wa = make_render_proj(0.0, 0.0, c->world_sz, c->world_sz);
            const double roof_tex_w = wa.w / (double) roof_vp.w;
            render_light_resize(rl, vp, wa);

            const struct light_oracle_scene sc = {
                .roof = { .x0 = c->x0, .y0 = c->y0, .x1 = c->x1, .y1 = c->y1,
                          .height = c->roof_h, .active = true },
            };
            struct render_target *roof = light_oracle_make_roof_world(roof_vp, wa, &sc.roof);
            struct render_light_env env = {
                .ambient = {
                    .out = { .color = rgba_white(), .intensity = 0.04f },
                    .in  = { .color = rgba_white(), .intensity = 0.02f },
                },
                .roof_mask = roof, .roof_area = wa, .roof_height = sc.roof.height,
                .sun = {
                    .on = true, .color = rgba_white(), .intensity = 0.85f,
                    .azimuth = c->azimuth, .elevation = c->elevation,
                    .angular_radius = c->angular_radius, .indoor_atten = 1.0f,
                },
            };
            render_light_set_env(rl, env);
            locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
            locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                    &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                        .vp = vp, .world_area = wa, .roof_tex_world = roof_tex_w,
                        .sun_samples = 128U, .parallel = true,
                    });
            if (c->check_px) {
                struct rgba px_gpu = *image_at(&gpu, c->px_x, c->px_y);
                struct rgba px_cpu = *image_at(&cpu, c->px_x, c->px_y);
                expect_le(light_oracle_rgb_max_diff(px_gpu, px_cpu), 24);
            }
            light_oracle_check_deep(
                    test_loc_here(), c->label, &sc, wa, &gpu, &cpu,
                    (struct light_oracle_deep_gate) {
                        .edge_margin_px = 2.0,
                        .raw_leak_thresh = 48, .raw_max_rmse = 6.0, .raw_max_leaks = 80U,
                        .box_leak_thresh = 28, .box_max_rmse = 4.0, .box_max_leaks = 32U,
                    });
            render_target_free(roof);
        }
    }

    // G. Wall-free floating canopy (indoor_atten = 0) + grounded box object under
    //    soft sun (guards against factored v_roof * ov.avg inclusion-exclusion leak
    //    where roof blocks the upper solar disc and box blocks the lower disc).
    {
        const struct render_proj wa = make_render_proj(0.0, 0.0, 8.0, 8.0);
        const double roof_tex_w = wa.w / (double) roof_vp.w;
        render_light_resize(rl, vp, wa);
        render_light_walls_clear(rl);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = false,
            .soft_obj_shadows = false,
        });
        const struct light_oracle_obj objs[] = {
            { .kind = light_oracle_obj_box, .x0 = 2.6666666666666665, .y0 = 2.6666666666666665,
              .x1 = 3.7916666666666665, .y1 = 3.7916666666666665, .height = 0.907407761f },
        };
        const struct light_oracle_scene sc = {
            .objs = objs, .objs_len = array_len(objs),
            .roof = { .x0 = 1.625, .y0 = 1.625, .x1 = 5.75, .y1 = 5.75,
                      .height = 2.18410015f, .active = true },
        };
        struct render_target *roof = light_oracle_make_roof_world(roof_vp, wa, &sc.roof);
        struct render_light_env env = {
            .ambient = {
                .out = { .color = rgba_white(), .intensity = 0.04f },
                .in  = { .color = rgba_white(), .intensity = 0.02f },
            },
            .roof_mask = roof, .roof_area = wa, .roof_height = sc.roof.height,
            .sun = {
                .on = true, .color = rgba_white(), .intensity = 0.85f,
                .azimuth = 2.13262653f, .elevation = 0.457313836f,
                .angular_radius = 0.0509824902f, .indoor_atten = 0.0f,
            },
        };
        light_oracle_deep_upload_objs(rl, &obj_rts, sc.objs, sc.objs_len);
        render_light_set_env(rl, env);
        render_light_srcs_clear(rl);
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                    .vp = vp, .world_area = wa, .roof_tex_world = roof_tex_w,
                    .sun_samples = 128U, .soft_objs = false, .parallel = true,
                });
        // Strip at y = 126..128, x = 50 sits in the roof/box complementary-disc overlap
        // (factored v_roof * ov.avg leaked +50..+60 sRGB before joint disc correlation).
        for (uint32_t py = 126U; py <= 128U; ++py) {
            struct rgba px_gpu = *image_at(&gpu, 50U, py);
            struct rgba px_cpu = *image_at(&cpu, 50U, py);
            expect_le(light_oracle_rgb_max_diff(px_gpu, px_cpu), 24);
        }
        light_oracle_check_deep(
                test_loc_here(), "regress_canopy_obj_joint_sun", &sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.5,
                    .raw_leak_thresh = 48, .raw_max_rmse = 6.5, .raw_max_leaks = 80U,
                    .box_leak_thresh = 28, .box_max_rmse = 4.0, .box_max_leaks = 32U,
                });
        render_target_free(roof);
    }

    // H. Soft local point light straddling a 90-degree opaque wall corner
    //    (guards circular-disc chord weighting sqrt(1 - u^2) in eval_walls_soft()
    //    vs. 1D uniform bar which over-brightened grazing corner fans by +25 sRGB).
    {
        const struct render_proj wa = make_render_proj(0.0, 0.0, 7.0, 7.0);
        render_light_resize(rl, vp, wa);
        render_light_objs_clear(rl);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = true,
        });
        const struct light_oracle_wall walls[] = {
            { .a = make_pt(1.421875, 1.421875), .b = make_pt(5.03125, 1.421875), .height = 3.0f, .opacity = 1.0f },
            { .a = make_pt(5.03125, 1.421875),  .b = make_pt(5.03125, 5.03125),  .height = 3.0f, .opacity = 1.0f },
            { .a = make_pt(5.03125, 5.03125),   .b = make_pt(1.421875, 5.03125), .height = 3.0f, .opacity = 1.0f },
            { .a = make_pt(1.421875, 5.03125),  .b = make_pt(1.421875, 1.421875),.height = 3.0f, .opacity = 1.0f },
        };
        const struct light_oracle_scene sc = {
            .walls = walls, .walls_len = array_len(walls),
        };
        const struct render_light_env env = {
            .ambient = { .out = { .color = rgba_white(), .intensity = 0.04f } },
        };
        const struct render_light_src src = {
            .pos = make_pt(4.9035934844501625, 4.9901264863161696),
            .z = 2.16416121f, .radius = 5.2919817f, .falloff = 0.861519158f,
            .source_radius = 0.197470978f,
            .center = make_rgba(255, 225, 190, 255), .intensity = 0.85f,
        };
        light_oracle_upload_walls(rl, sc.walls, sc.walls_len);
        render_light_set_env(rl, env);
        render_light_srcs_clear(rl);
        render_light_add(rl, src);
        locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, &src, 1U, (struct light_oracle_render_opts) {
                    .vp = vp, .world_area = wa,
                    .local_u = 24U, .local_v = 6U, .parallel = true,
                });
        light_oracle_check_deep(
                test_loc_here(), "regress_local_corner_disc_weight", &sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = 2.0,
                    .raw_leak_thresh = 20, .raw_max_rmse = 3.0, .raw_max_leaks = 8U,
                    .box_leak_thresh = 16, .box_max_rmse = 2.5, .box_max_leaks = 4U,
                });
    }

    // I. Crisp zero-radius sun grazing horizontal wall and box shadow edges
    //    within |z_ray - h| < 1e-4 (guards pen_dz() returning exact 0.0 when
    //    pen_slope <= 0 instead of softening a whole horizontal row to ~175 sRGB).
    {
        const struct render_proj wa = make_render_proj(0.0, 0.0, 7.0, 7.0);
        const double px_w = wa.w / (double) vp.w;
        const float az = 4.033820f;
        const double dy_s = -sin((double) az);
        const double y_wall = 1.421875;
        const double y_box = 5.031250; // exact height-buffer texel row 138
        const double py_row18 = 18.5 * px_w;
        const double py_row117 = 117.5 * px_w;
        // Pick box_h = 1.5f (exact in GL_RG16F) and tune el so march_height_field()
        // (nudging 0.005 * delta_s past row 138 with eps_z = 1e-3) hits z_ray = box_h - 5e-6.
        const float box_h = 1.5f;
        const double s_box_nudge = (y_box - py_row117) / dy_s + 0.005 * px_w;
        const float el = (float) atan(((double) box_h - 1e-3 - 5e-6) / s_box_nudge);
        const double slope = tan((double) el);
        const float wall_h = (float) (((y_wall - py_row18) / dy_s) * slope + 5e-6);

        render_light_resize(rl, vp, wa);
        render_light_set_quality(rl, (struct render_light_opts) {
            .disable_contact_ao = true, .disable_obj_shadows = false,
            .hard_wall_shadows = true, .soft_obj_shadows = false,
        });
        const struct light_oracle_wall walls[] = {
            { .a = make_pt(0.75, y_wall), .b = make_pt(3.0, y_wall), .height = wall_h, .opacity = 1.0f },
        };
        const struct light_oracle_obj objs[] = {
            // Snap all 4 box edges to the height-buffer texel grid (96, 138, 151, 165).
            { .kind = light_oracle_obj_box,
              .x0 = 96.0 * px_w, .y0 = y_box, .x1 = 151.0 * px_w, .y1 = 165.0 * px_w,
              .height = box_h },
        };
        const struct light_oracle_scene sc = {
            .walls = walls, .walls_len = array_len(walls),
            .objs = objs, .objs_len = array_len(objs),
        };
        static constexpr float sun_radii[] = { 0.0f, 5e-6f };
        for (size_t ri = 0; ri < array_len(sun_radii); ++ri) {
            const struct render_light_env env = {
                .ambient = { .out = { .color = rgba_white(), .intensity = 0.04f } },
                .sun = {
                    .on = true, .color = rgba_white(), .intensity = 0.85f,
                    .azimuth = az, .elevation = el, .angular_radius = sun_radii[ri],
                },
            };
            light_oracle_upload_walls(rl, sc.walls, sc.walls_len);
            light_oracle_deep_upload_objs(rl, &obj_rts, sc.objs, sc.objs_len);
            render_light_set_env(rl, env);
            render_light_srcs_clear(rl);
            locus_cleanup(image_free) struct image gpu = light_oracle_solve_read(vp, rl, albedo, comp);
            locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                    &sc, &env, nullptr, 0U, (struct light_oracle_render_opts) {
                        .vp = vp, .world_area = wa, .sun_samples = 1U,
                        .hard_walls = true, .soft_objs = false, .parallel = true,
                    });
            // Pixel (40, 18) lies on the horizontal wall edge; (110, 117) on the box edge.
            expect_le(light_oracle_rgb_max_diff(*image_at(&gpu, 40U, 18U), *image_at(&cpu, 40U, 18U)), 2);
            expect_le(light_oracle_rgb_max_diff(*image_at(&gpu, 110U, 117U), *image_at(&cpu, 110U, 117U)), 2);
            light_oracle_check_deep(
                    test_loc_here(), "regress_hard_sun_grazing_horiz_edge", &sc, wa, &gpu, &cpu,
                    (struct light_oracle_deep_gate) {
                        .edge_margin_px = 2.0,
                        .raw_leak_thresh = 16, .raw_max_rmse = 2.0, .raw_max_leaks = 8U,
                        .box_leak_thresh = 16, .box_max_rmse = 2.0, .box_max_leaks = 16U,
                    });
        }
    }

    render_light_free(rl);
    render_target_free(albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// 6. Multi-threaded zoomed deep PRNG fuzzer (make oracle-deep-fuzz)
// -----------------------------------------------------------------------------

struct light_oracle_deep_fuzz_ctx
{
    bool inited;
    struct dim vp;
    struct render_target *albedo;
    struct render_target *roof;
    struct render_target *out;
    struct render_light *rl;
    struct light_oracle_deep_obj_rts obj_rts;
};

static bool light_oracle_deep_fuzz_init(struct light_oracle_deep_fuzz_ctx *ctx)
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
        .viewport = make_dim(128, 128),
        .area = make_rect(0, 0, 128, 128),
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
        .world_area = make_render_proj(0.0, 0.0, 8.0, 8.0),
        .disable_contact_ao = true,
    });
    return expect_not_null(ctx->albedo)
        && expect_not_null(ctx->roof)
        && expect_not_null(ctx->out)
        && expect_not_null(ctx->rl)
        && light_oracle_deep_obj_rts_init(&ctx->obj_rts);
}

static void light_oracle_deep_fuzz_free(struct light_oracle_deep_fuzz_ctx *ctx)
{
    if (!ctx || !ctx->inited) return;
    light_oracle_deep_obj_rts_free(&ctx->obj_rts);
    render_light_free(ctx->rl);
    render_target_free(ctx->out);
    render_target_free(ctx->roof);
    render_target_free(ctx->albedo);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
    ctx->inited = false;
}

static void light_oracle_deep_fuzz_push_seg(
        struct test_fuzz *fz,
        struct light_oracle_fuzz_walls *w,
        struct pt a, struct pt b,
        float height, bool with_win)
{
    if (!with_win) {
        w->v[w->len++] = (struct light_oracle_wall) {
            .a = a, .b = b, .height = height, .opacity = 1.0f,
        };
        return;
    }
    double dx = b.x - a.x, dy = b.y - a.y;
    double t0 = test_fuzz_f64(fz, 0.18, 0.42);
    double t1 = t0 + test_fuzz_f64(fz, 0.22, 0.38);
    struct pt p0 = make_pt(a.x + dx * t0, a.y + dy * t0);
    struct pt p1 = make_pt(a.x + dx * t1, a.y + dy * t1);

    w->v[w->len++] = (struct light_oracle_wall) {
        .a = a, .b = p0, .height = height, .opacity = 1.0f,
    };
    if (test_fuzz_bool(fz)) {
        struct light_oracle_wall glass = {
            .a = p0, .b = p1, .height = height,
            .opacity = (float) test_fuzz_f64(fz, 0.6, 1.0),
        };
        light_oracle_fuzz_rand_tint(fz, glass.tint);
        w->v[w->len++] = glass;
    }
    w->v[w->len++] = (struct light_oracle_wall) {
        .a = p1, .b = b, .height = height, .opacity = 1.0f,
    };
}

static struct pt light_oracle_deep_fuzz_pick_local_pos(
        struct test_fuzz *fz, double world_sz,
        const struct light_oracle_obj *objs, size_t objs_len)
{
    struct pt pos = pt_nil();
    for (int tries = 0; tries < 16; ++tries) {
        pos = make_pt(
                test_fuzz_f64(fz, world_sz * 0.12, world_sz * 0.88),
                test_fuzz_f64(fz, world_sz * 0.12, world_sz * 0.88));
        // Keep random local lights clear of 3D object silhouettes so a light
        // sitting 0.05 cells inside/grazing a pillar doesn't magnify 1-texel raster steps.
        bool clear = true;
        for (size_t oi = 0; oi < objs_len; ++oi) {
            const struct light_oracle_obj *o = &objs[oi];
            constexpr double pad = 0.40;
            if (o->kind == light_oracle_obj_box) {
                if (pos.x >= o->x0 - pad && pos.x <= o->x1 + pad &&
                    pos.y >= o->y0 - pad && pos.y <= o->y1 + pad)
                {
                    clear = false;
                    break;
                }
            }
            else if (hypot(pos.x - o->x0, pos.y - o->y0) <= o->x1 + pad) {
                clear = false;
                break;
            }
        }
        if (clear) break;
    }
    return pos;
}

static void light_oracle_deep_fuzz_add_roof_edges(
        const struct light_oracle_scene *sc,
        const struct render_light_env *env,
        double roof_tex_w,
        struct light_oracle_wall out_walls[20],
        struct light_oracle_scene *out_sc)
{
    *out_sc = *sc;
    if (!sc->roof.active || !env->sun.on) return;

    // Mask the 1-texel bilinear roof boundary when the sun's projected penumbra is
    // strictly narrower than one decoupled roof-mask texel (bilinear blur dominates).
    double s_r = (double) sc->roof.height / (double) tanf(env->sun.elevation);
    if (env->sun.angular_radius > 1e-5f &&
        s_r * (double) tanf(env->sun.angular_radius) >= roof_tex_w)
    {
        return;
    }

    double sx = -(double) cosf(env->sun.azimuth) * s_r;
    double sy = -(double) sinf(env->sun.azimuth) * s_r;
    memcpy(out_walls, sc->walls, sc->walls_len * sizeof(out_walls[0]));
    size_t n = sc->walls_len;
    struct pt rc[4] = {
        make_pt(sc->roof.x0 - sx, sc->roof.y0 - sy),
        make_pt(sc->roof.x1 - sx, sc->roof.y0 - sy),
        make_pt(sc->roof.x1 - sx, sc->roof.y1 - sy),
        make_pt(sc->roof.x0 - sx, sc->roof.y1 - sy),
    };
    for (size_t i = 0; i < array_len(rc); ++i)
        out_walls[n++] = (struct light_oracle_wall) { .a = rc[i], .b = rc[(i + 1) & 3U] };
    out_sc->walls = out_walls;
    out_sc->walls_len = n;
}

static void t_light_oracle_deep_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(12);
    locus_cleanup(light_oracle_deep_fuzz_free) struct light_oracle_deep_fuzz_ctx ctx = {
        .vp = make_dim(192, 192),
    };

    while (test_fuzz_next(&fz)) {
        if (!ctx.inited) require(light_oracle_deep_fuzz_init(&ctx));

        // Zoomed cell-scale world: 6..10 cells across 192 px (19..32 px/cell)
        // with a decoupled 128x128 roof mask.
        double world_sz = (double) test_fuzz_irange(&fz, 6, 10);
        struct render_proj wa = make_render_proj(0.0, 0.0, world_sz, world_sz);
        struct dim roof_vp = render_target_viewport(ctx.roof);
        double roof_tex_w = wa.w / (double) roof_vp.w;

        render_light_resize(ctx.rl, ctx.vp, wa);

        double x0 = world_sz * 0.20;
        double y0 = world_sz * 0.20;
        double x1 = world_sz * 0.72;
        double y1 = world_sz * 0.72;
        // Snap roof corners to roof_vp texel grid to avoid sub-texel quantization ambiguity.
        double rt_sx = (double) roof_vp.w / wa.w;
        x0 = round(x0 * rt_sx) / rt_sx;
        y0 = round(y0 * rt_sx) / rt_sx;
        x1 = round(x1 * rt_sx) / rt_sx;
        y1 = round(y1 * rt_sx) / rt_sx;

        bool roofed = test_fuzz_bool(&fz);
        bool wall_free = roofed && test_fuzz_chance(&fz, 1, 6);
        bool detached_wall = roofed && !wall_free && test_fuzz_chance(&fz, 1, 4);
        bool use_objs = test_fuzz_chance(&fz, 1, 3);
        bool hard_walls = test_fuzz_bool(&fz);
        bool soft_objs = use_objs && test_fuzz_bool(&fz);
        float roof_h = (float) test_fuzz_f64(&fz, 1.8, 3.2);
        float wall_h = (roofed && test_fuzz_bool(&fz))
            ? roof_h : (float) test_fuzz_f64(&fz, 1.2, (double) roof_h);

        struct pt corners[4] = {
            make_pt(x0, y0), make_pt(x1, y0), make_pt(x1, y1), make_pt(x0, y1),
        };
        struct light_oracle_fuzz_walls walls = {0};
        if (!wall_free) {
            size_t open_side = detached_wall ? test_fuzz_index(&fz, 4) : SIZE_MAX;
            for (size_t s = 0; s < array_len(corners); ++s) {
                if (s == open_side) continue;
                light_oracle_deep_fuzz_push_seg(
                        &fz, &walls, corners[s], corners[(s + 1) & 3U],
                        wall_h, test_fuzz_bool(&fz));
            }
            if (detached_wall) {
                // Outdoor detached wall strictly outside the roof overhang and clear
                // of the cylinder at (0.84, 0.50) * world_sz (r = 0.08 * world_sz),
                // exercising the split_dir distant-wall seal (s_w <= s_r + roof_back).
                struct pt da = pt_nil(), db = pt_nil();
                switch (open_side) {
                case 0: { da = make_pt(x0, world_sz * 0.06); db = make_pt(x1, world_sz * 0.06); break; }
                case 1: { da = make_pt(world_sz * 0.95, y0); db = make_pt(world_sz * 0.95, y1); break; }
                case 2: { da = make_pt(x0, world_sz * 0.90); db = make_pt(x1, world_sz * 0.90); break; }
                default:{ da = make_pt(world_sz * 0.06, y0); db = make_pt(world_sz * 0.06, y1); break; }
                }
                walls.v[walls.len++] = (struct light_oracle_wall) {
                    .a = da, .b = db, .height = wall_h, .opacity = 1.0f,
                };
            }
        }

        struct light_oracle_obj objs[2] = {0};
        size_t objs_len = 0;
        if (use_objs) {
            // Snap axis-aligned box faces to the height-buffer texel grid (matching
            // roof snapping above) to avoid sub-texel GL_NEAREST quantization steps.
            double ht_sx = (double) ctx.vp.w / wa.w;
            double bx0 = round((x0 + (x1 - x0) * 0.25) * ht_sx) / ht_sx;
            double by0 = round((y0 + (y1 - y0) * 0.25) * ht_sx) / ht_sx;
            double bw = round((world_sz * 0.14) * ht_sx) / ht_sx;
            objs[objs_len++] = (struct light_oracle_obj) {
                .kind = light_oracle_obj_box,
                .x0 = bx0, .y0 = by0, .x1 = bx0 + bw, .y1 = by0 + bw,
                .height = (float) test_fuzz_f64(&fz, 0.8, (double) wall_h * 0.85),
            };
            double cx = world_sz * 0.84;
            double cy = world_sz * 0.50;
            objs[objs_len++] = (struct light_oracle_obj) {
                .kind = light_oracle_obj_cyl,
                .x0 = cx, .y0 = cy, .x1 = world_sz * 0.08,
                .height = (float) test_fuzz_f64(&fz, 1.0, 2.6),
            };
        }

        struct light_oracle_scene sc = {
            .walls = walls.v,
            .walls_len = walls.len,
            .objs = objs,
            .objs_len = objs_len,
            .roof = { .x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1, .height = roof_h, .active = roofed },
        };

        render_target_begin(ctx.roof, rgba_black());
        if (roofed) {
            render_layer l = render_layer_push(1);
            unit rx0 = (unit) llround(x0 * rt_sx);
            unit ry0 = (unit) llround(y0 * rt_sx);
            unit rx1 = (unit) llround(x1 * rt_sx);
            unit ry1 = (unit) llround(y1 * rt_sx);
            render_rect(l, make_rect(rx0, ry0, rx1 - rx0, ry1 - ry0),
                    (struct render_rect_opts) { .fill = rgba_white() });
            render_layer_pop();
        }
        render_target_end();

        bool sun_on = test_fuzz_chance(&fz, 2, 3);
        bool local_on = !sun_on || test_fuzz_bool(&fz);
        static const float atten_opts[] = { 0.0f, 0.5f, 1.0f };
        struct render_light_env env = {
            .ambient = {
                .out = { .color = rgba_white(), .intensity = 0.04f },
                .in  = { .color = rgba_white(), .intensity = 0.02f },
            },
            .roof_mask = roofed ? ctx.roof : nullptr,
            .roof_area = wa,
            .roof_height = roofed ? roof_h : 0.0f,
            .sun = {
                .on = sun_on,
                .color = rgba_white(),
                .intensity = local_on ? 0.55f : 0.85f,
                .azimuth = (float) test_fuzz_f64(&fz, 0.0, 2.0 * f64_pi),
                .elevation = (float) test_fuzz_f64(&fz, 0.40, 1.15),
                .angular_radius = test_fuzz_chance(&fz, 1, 4)
                    ? 0.0f : (float) test_fuzz_f64(&fz, 0.02, 0.07),
                .indoor_atten = atten_opts[test_fuzz_index(&fz, array_len(atten_opts))],
            },
        };

        struct render_light_src src = {0};
        size_t srcs_len = 0;
        if (local_on) {
            bool is_spot = test_fuzz_bool(&fz);
            float spread = is_spot ? (float) test_fuzz_f64(&fz, 0.50, 1.10) : 0.0f;
            float cone_soft = is_spot ? (float) test_fuzz_f64(&fz, 0.05, (double) spread * 0.5) : 0.0f;
            struct pt lpos = light_oracle_deep_fuzz_pick_local_pos(&fz, world_sz, objs, objs_len);
            src = (struct render_light_src) {
                .pos = lpos,
                .z = (float) test_fuzz_f64(&fz, 1.4, 3.0),
                .radius = (float) test_fuzz_f64(&fz, world_sz * 0.45, world_sz * 0.85),
                .falloff = (float) test_fuzz_f64(&fz, 0.8, 1.8),
                .source_radius = (float) test_fuzz_f64(&fz, 0.05, 0.25),
                .angle = is_spot ? (float) atan2(world_sz * 0.5 - lpos.y, world_sz * 0.5 - lpos.x) : 0.0f,
                .spread = spread,
                .cone_soft = cone_soft,
                .center = make_rgba(255, 225, 190, 255),
                .intensity = sun_on ? 0.55f : 0.85f,
            };
            srcs_len = 1U;
        }

        render_light_set_quality(ctx.rl, (struct render_light_opts) {
            .disable_contact_ao = true,
            .disable_obj_shadows = !use_objs,
            .hard_wall_shadows = hard_walls,
            .soft_obj_shadows = soft_objs,
        });
        light_oracle_upload_walls(ctx.rl, sc.walls, sc.walls_len);
        light_oracle_deep_upload_objs(ctx.rl, &ctx.obj_rts, sc.objs, sc.objs_len);
        render_light_set_env(ctx.rl, env);
        render_light_srcs_clear(ctx.rl);
        if (srcs_len) render_light_add(ctx.rl, src);

        render_light_solve(ctx.rl);
        render_target_begin(ctx.out, rgba_black());
        render_layer l = render_layer_push(1);
        render_light_composite(
                l, ctx.rl, ctx.albedo, make_rect(0, 0, ctx.vp.w, ctx.vp.h),
                (struct render_light_composite_opts) { .shoulder_knee = 1.0f });
        render_layer_pop();
        render_target_end();
        locus_cleanup(image_free) struct image gpu = render_target_read(ctx.out);
        light_oracle_check_hdr(test_loc_here(), ctx.rl, ctx.vp, nullptr);

        locus_cleanup(image_free) struct image cpu = light_oracle_render_scene(
                &sc, &env, srcs_len ? &src : nullptr, srcs_len,
                (struct light_oracle_render_opts) {
                    .vp = ctx.vp,
                    .world_area = wa,
                    .roof_tex_world = roof_tex_w,
                    .sun_samples = 128U,
                    .local_u = 24U,
                    .local_v = 6U,
                    .hard_walls = hard_walls,
                    .soft_objs = soft_objs,
                    .parallel = true,
                });

        struct light_oracle_scene cmp_sc = {0};
        struct light_oracle_wall cmp_walls[20];
        light_oracle_deep_fuzz_add_roof_edges(&sc, &env, roof_tex_w, cmp_walls, &cmp_sc);

        char label[64];
        snprintf(label, sizeof(label), "deep_fuzz_iter%zu", fz.iter);
        double px_w = world_sz / (double) ctx.vp.w;
        // Narrow cylinder sun penumbra (mid-shadow half-width < 2.5 px) behaves
        // like a shifted hard edge on the near half of the shadow under GL_NEAREST
        // Amanatides-Woo square-cell corner dilation: 0.5*(|dx|+|dy|)*px_w <= 0.71 px,
        // plus ~0.12 px from alpha_cut=0.2 on the 128x128 AA circle (~0.83 px worst case,
        // >= 33% of a 2.5 px half-width; matches local_on's 2.5 * px_w cutoff below).
        bool narrow_sun_obj = objs_len > 1U && objs[1].kind == light_oracle_obj_cyl
            && env.sun.on
            && (0.5 * (double) objs[1].height / (double) tanf(env.sun.elevation))
                * (double) tanf(env.sun.angular_radius) < 2.5 * px_w;
        bool has_hard_edge = hard_walls
            || (use_objs && !soft_objs)
            || (env.sun.on && env.sun.angular_radius <= 1e-5f)
            || narrow_sun_obj
            || (local_on && (double) src.source_radius < 2.5 * px_w);
        double fuzz_margin = (roofed && env.sun.on && env.sun.angular_radius <= 1e-5f)
            ? 3.0 : (use_objs ? 2.5 : 2.0);
        test_scope_push(
                test_loc_here(),
                "deep_fuzz wsz=%.0f roof=%d wfree=%d det=%d walls=%zu objs=%d sun=%d loc=%d "
                "hard=%d soft_obj=%d az=%.2f el=%.2f ang=%.3f att=%.1f",
                world_sz, (int) roofed, (int) wall_free, (int) detached_wall, walls.len,
                (int) use_objs, (int) sun_on, (int) local_on, (int) hard_walls,
                (int) soft_objs, (double) env.sun.azimuth, (double) env.sun.elevation,
                (double) env.sun.angular_radius, (double) env.sun.indoor_atten);
        light_oracle_check_deep(
                test_loc_here(), label, &cmp_sc, wa, &gpu, &cpu,
                (struct light_oracle_deep_gate) {
                    .edge_margin_px = fuzz_margin,
                    .raw_leak_thresh = 48,
                    .raw_max_rmse = 9.5,
                    .raw_max_leaks = 220U,
                    .box_leak_thresh = has_hard_edge ? 36 : 28,
                    .box_max_rmse = 6.0,
                    .box_max_leaks = has_hard_edge ? 260U : 96U,
                    .grad_max_excess = 0,
                });
        test_scope_pop();
    }
}


// -----------------------------------------------------------------------------
// suite (opt-in: run via `make oracle-deep` or `-s light_oracle_deep`)
// -----------------------------------------------------------------------------

static const struct test_case light_oracle_deep_tests[] = {
    test_case(light_oracle_deep_zoomed_roof_corner),
    test_case(light_oracle_deep_l_roof_and_glass),
    test_case(light_oracle_deep_local_and_multi),
    test_case(light_oracle_deep_3d_objects),
    test_case(light_oracle_deep_regressions),
    test_fuzz_case(light_oracle_deep_fuzz),
};
