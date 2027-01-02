/* perf_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct perf_test_host_ctx
{
    bool run_scopes;
    bool draw_quad;
    bool telescope;
    bool overflow_queries;
    bool toggle_mid_frame;
    bool toggle_to;
    struct render_target *rt;
};

static void perf_test_burn_cpu(void)
{
    sys_ts start = sys_now();
    volatile uint64_t sink = 0;
    while (sys_now() - start < 200ULL * sys_usec)
        sink++;
    (void) sink;
}

static void perf_test_gpu_work(struct render_target *rt, struct rgba col)
{
    if (!rt) return;
    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(0, 0, 256, 256), (struct render_rect_opts) { .fill = col });
    render_layer_pop();
    render_target_end();
}

static void perf_test_host_render(void *raw)
{
    struct perf_test_host_ctx *ctx = raw;

    if (ctx->toggle_mid_frame) {
        engine_perf_set_detailed(engine_perf_src_bench, ctx->toggle_to);
        ctx->toggle_mid_frame = false;
        engine_perf_scope(engine_perf_stage_albedo, true);
        perf_test_burn_cpu();
        return;
    }

    if (ctx->telescope) {
        engine_perf_scope(engine_perf_stage_albedo, true);
        perf_test_gpu_work(ctx->rt, make_rgba(200, 60, 40, 255));
        {
            engine_perf_scope(engine_perf_stage_light_accum, true);
            perf_test_gpu_work(ctx->rt, make_rgba(40, 180, 220, 255));
        }
        perf_test_gpu_work(ctx->rt, make_rgba(120, 200, 80, 255));
        return;
    }

    if (ctx->overflow_queries) {
        engine_perf_scope(engine_perf_stage_albedo, true);
        perf_test_gpu_work(ctx->rt, make_rgba(200, 60, 40, 255));
        for (size_t i = 0; i < 600U; ++i) {
            engine_perf_scope(engine_perf_stage_light_accum, true);
            if (i == 0) perf_test_gpu_work(ctx->rt, make_rgba(40, 180, 220, 255));
        }
        perf_test_gpu_work(ctx->rt, make_rgba(120, 200, 80, 255));
        return;
    }

    if (ctx->run_scopes) {
        engine_perf_scope(engine_perf_stage_events_ui, false);
        perf_test_burn_cpu();

        {
            engine_perf_scope(engine_perf_stage_albedo, true);
            perf_test_burn_cpu();
            if (ctx->draw_quad) {
                render_layer l = render_layer_push(1);
                render_rect(l, make_rect(4, 4, 20, 20),
                        (struct render_rect_opts) { .fill = make_rgba(200, 60, 40, 255) });
                render_layer_pop();
            }
        }
        {
            engine_perf_scope(engine_perf_stage_albedo, true);
            perf_test_burn_cpu();
        }
        {
            engine_perf_scope_exclusive(engine_perf_stage_blur_below, true);
            perf_test_burn_cpu();
            {
                engine_perf_scope(engine_perf_stage_light_ao, true);
                perf_test_burn_cpu();
            }
            {
                engine_perf_scope(engine_perf_stage_light_accum, true);
                perf_test_burn_cpu();
            }
            if (ctx->draw_quad) {
                render_layer l = render_layer_push(1);
                render_rect(l, make_rect(30, 8, 16, 16),
                        (struct render_rect_opts) { .fill = make_rgba(40, 180, 220, 255) });
                render_layer_pop();
            }
        }
        return;
    }

    if (ctx->draw_quad) {
        render_layer l = render_layer_push(1);
        render_rect(l, make_rect(4, 4, 24, 24),
                (struct render_rect_opts) { .fill = make_rgba(120, 200, 80, 255) });
        render_layer_pop();
    }
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_perf_vram_symmetry(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .samples = 4,
    })));

    struct engine_vram_stats base = engine_vram_snapshot(true);
    uint64_t exp_fbos = 64ULL * 64ULL * 4ULL + 4ULL * 64ULL * 64ULL * 4ULL;
    uint64_t exp_fonts_icons =
        (uint64_t) font_atlas_w * (uint64_t) font_atlas_h
        + (uint64_t) db_icons_atlas_w * (uint64_t) db_icons_atlas_h * 4ULL;
    expect_eq(base.bytes[engine_vram_offscreen_fbos], exp_fbos);
    expect_eq(base.bytes[engine_vram_fonts_icons], exp_fonts_icons);
    expect_eq(base.bytes[engine_vram_other], 0ULL);
    expect_eq(base.bytes[engine_vram_assets_lru], 0ULL);
    expect_eq(base.bytes[engine_vram_lighting_rts], 0ULL);
    expect_eq(base.bytes[engine_vram_brush_atlas], 0ULL);
    expect_eq(base.bytes[engine_vram_gpu_buffers], 0ULL);
    expect_eq(base.total_bytes, exp_fbos + exp_fonts_icons);
    expect_ge(base.peak_bytes, base.total_bytes);

    // 1. Textures: mipmapped, non-mipmapped, R8, and assets_lru.
    locus_cleanup(image_free) struct image img = image_new(16, 16);
    require(!image_is_nil(img));

    uint32_t tex_mip = render_tex_alloc(&img, (struct render_tex_alloc_opts) {0});
    uint32_t tex_nomip = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .no_mipmaps = true,
    });
    uint32_t tex_r8 = render_tex_r8_alloc(12, 8);
    uint32_t tex_lru = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .no_mipmaps = true,
        .vram_cat = engine_vram_assets_lru,
    });
    require(tex_mip && tex_nomip && tex_r8 && tex_lru);

    uint64_t exp_mip = (16ULL * 16ULL + 8ULL * 8ULL + 4ULL * 4ULL + 2ULL * 2ULL + 1ULL) * 4ULL;
    uint64_t exp_nomip = 16ULL * 16ULL * 4ULL;
    uint64_t exp_r8 = 12ULL * 8ULL;
    struct engine_vram_stats st = engine_vram_snapshot(false);
    expect_eq(st.bytes[engine_vram_other], exp_mip + exp_nomip + exp_r8);
    expect_eq(st.bytes[engine_vram_assets_lru], exp_nomip);

    render_tex_free(tex_mip);
    render_tex_free(tex_nomip);
    render_tex_free(tex_r8);
    render_tex_free(tex_lru);
    st = engine_vram_snapshot(false);
    expect_eq(st.bytes[engine_vram_other], 0ULL);
    expect_eq(st.bytes[engine_vram_assets_lru], 0ULL);

    // 2. Render targets with MSAA + stencil + resize.
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(32, 16),
        .fmt = render_target_fmt_rgba8,
        .samples = 4,
        .stencil = true,
    });
    require_not_null(rt);
    uint64_t rt_bytes_1 = 32ULL * 16ULL * 4ULL + 4ULL * 32ULL * 16ULL * 4ULL + 4ULL * 32ULL * 16ULL;
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_offscreen_fbos], exp_fbos + rt_bytes_1);

    render_target_resize(rt, make_dim(40, 20), rect_nil());
    uint64_t rt_bytes_2 = 40ULL * 20ULL * 4ULL + 4ULL * 40ULL * 20ULL * 4ULL + 4ULL * 40ULL * 20ULL;
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_offscreen_fbos], exp_fbos + rt_bytes_2);

    render_target_free(rt);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_offscreen_fbos], exp_fbos);

    // 3. Paged atlas with multi-page growth & reclamation.
    struct render_atlas *atlas = render_atlas_alloc((struct render_atlas_opts) {
        .page_px = 16,
        .slot_px = 8,
        .pad_px = 1,
        .fmt = render_atlas_fmt_r8,
        .vram_cat = engine_vram_brush_atlas,
    });
    require_not_null(atlas);
    render_atlas_slot slots[5] = {0};
    for (size_t i = 0; i < array_len(slots); ++i)
        slots[i] = render_atlas_slot_alloc(atlas);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_brush_atlas], 2ULL * 16ULL * 16ULL);
    render_atlas_slot_free(atlas, slots[4]);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_brush_atlas], 1ULL * 16ULL * 16ULL);
    render_atlas_free(atlas);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_brush_atlas], 0ULL);

    // 4. Lighting RTs + lazy static_lm + lazy denoise + SSBOs + resize.
    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = make_dim(32, 32),
        .world_area = make_render_proj(0.0, 0.0, 10.0, 10.0),
        .scale = 1.0f,
        .denoise_shadows = true,
    });
    require_not_null(rl);
    uint64_t l_base = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];
    expect_gt(l_base, 0ULL);

    render_light_wall(rl, (struct render_light_wall) {
        .a = make_pt(2.0, 2.0), .b = make_pt(8.0, 2.0), .height = 2.0f,
    });
    render_light_add(rl, (struct render_light_src) {
        .pos = make_pt(5.0, 5.0), .z = 2.0f, .radius = 6.0f,
        .center = rgba_white(), .intensity = 1.0f,
    });
    render_light_dyn_add(rl, (struct render_light_src) {
        .pos = make_pt(3.0, 5.0), .z = 2.0f, .radius = 4.0f,
        .center = rgba_white(), .intensity = 1.0f,
    });
    render_light_solve(rl);

    uint64_t l_solved = engine_vram_snapshot(false).bytes[engine_vram_lighting_rts];
    expect_eq(l_solved, l_base + 32ULL * 32ULL * 8ULL + 32ULL * 32ULL * 16ULL);
    expect_gt(engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers], 0ULL);

    render_light_resize(rl, make_dim(48, 32), make_render_proj(0.0, 0.0, 12.0, 8.0));
    expect_gt(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], 0ULL);
    render_light_free(rl);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_lighting_rts], 0ULL);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers], 0ULL);

    // 5. Render quad SSBO growth and peak reset.
    struct perf_test_host_ctx host = { .draw_quad = true };
    engine_set_host((struct engine_host) { .render = perf_test_host_render, .ctx = &host });
    engine_step();
    engine_perf_flush();
    expect_gt(engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers], 0ULL);

    engine_perf_reset_peaks();
    st = engine_vram_snapshot(false);
    expect_eq(st.peak_bytes, st.total_bytes);

    // Verify exact teardown to 0 before perf_close() resets perf state.
    engine_set_host((struct engine_host) {0});
    render_target_free(engine.headless.target);
    engine.headless.target = nullptr;
    render_close();
    icons_close();
    fonts_close();
    expect_eq(perf.vram.total_bytes, 0ULL);
    for (size_t c = 0; c < engine_vram_len; ++c)
        expect_eq(perf.vram.bytes[c], 0ULL);

    engine_close();
    expect_eq(engine_vram_snapshot(false).total_bytes, 0ULL);
}

static void t_perf_scopes_and_mask(void)
{
    engine_perf_set_detailed(engine_perf_src_hud, false);
    engine_perf_set_detailed(engine_perf_src_bench, false);
    expect(!engine_perf_detailed());

    engine_perf_set_detailed(engine_perf_src_hud, true);
    engine_perf_set_detailed(engine_perf_src_bench, true);
    expect(engine_perf_detailed());
    engine_perf_set_detailed(engine_perf_src_hud, false);
    expect(engine_perf_detailed());
    engine_perf_set_detailed(engine_perf_src_bench, false);
    expect(!engine_perf_detailed());

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    struct perf_test_host_ctx host = { .run_scopes = true, .draw_quad = true };
    engine_set_host((struct engine_host) { .render = perf_test_host_render, .ctx = &host });

    // Disabled Tier-2: stage timings stay 0 while Tier-1 total records.
    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f0 = engine_perf_latest_ready();
    require_not_null(f0);
    expect(!f0->detailed);
    expect(f0->gpu_ready);
    expect_gt(f0->total.cpu_ns, 0ULL);
    for (size_t i = 0; i < engine_perf_stage_len; ++i) {
        expect_eq(f0->stage.cpu_ns[i], 0ULL);
        expect_eq(f0->stage.gpu_ns[i], 0ULL);
    }

    // Enabled Tier-2: nested scopes don't double count & exclusive absorbs children.
    engine_perf_set_detailed(engine_perf_src_bench, true);
    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f1 = engine_perf_latest_ready();
    require_not_null(f1);
    expect(f1->detailed);
    expect(f1->gpu_ready);
    expect_gt(f1->total.cpu_ns, 0ULL);
    expect_gt(f1->stage.cpu_ns[engine_perf_stage_events_ui], 0ULL);
    expect_gt(f1->stage.cpu_ns[engine_perf_stage_albedo], 0ULL);
    expect_gt(f1->stage.cpu_ns[engine_perf_stage_blur_below], 0ULL);
    expect_eq(f1->stage.cpu_ns[engine_perf_stage_light_ao], 0ULL);
    expect_eq(f1->stage.cpu_ns[engine_perf_stage_light_accum], 0ULL);
    expect_eq(f1->stage.gpu_ns[engine_perf_stage_light_ao], 0ULL);
    expect_eq(f1->stage.gpu_ns[engine_perf_stage_light_accum], 0ULL);
    expect_gt(f1->counts.render.draws, 0U);
    expect_gt(f1->counts.render.quads, 0U);
    expect_gt(f1->counts.render.tris, 0U);

    uint64_t stage_cpu_sum = 0;
    for (size_t i = 0; i < engine_perf_stage_len; ++i)
        stage_cpu_sum += f1->stage.cpu_ns[i];
    expect_le(stage_cpu_sum, f1->total.cpu_ns);

    engine_perf_set_detailed(engine_perf_src_bench, false);
    engine_set_host((struct engine_host) {0});
    engine_close();
}

static void t_perf_ring_and_history_wrap(void)
{
    for (size_t s = 0; s < engine_perf_stage_len; ++s) {
        struct str name = engine_perf_stage_name((enum engine_perf_stage) s);
        expect_gt(name.len, 0U);
        expect_ne(name.str[0], '?');
    }
    expect_eq(engine_perf_stage_name(engine_perf_stage_len).str[0], '?');

    for (size_t c = 0; c < engine_vram_len; ++c) {
        struct str name = engine_vram_cat_name((enum engine_vram_cat) c);
        expect_gt(name.len, 0U);
        expect_ne(name.str[0], '?');
    }
    expect_eq(engine_vram_cat_name(engine_vram_len).str[0], '?');

    expect(str_eq(engine_vram_driver_str(engine_vram_driver_nil), str_lit("nil")));
    expect(str_eq(engine_vram_driver_str(engine_vram_driver_nvx), str_lit("NVX_gpu_memory_info")));
    expect(str_eq(engine_vram_driver_str(engine_vram_driver_ati), str_lit("ATI_meminfo")));
    expect(str_eq(engine_vram_driver_str((enum engine_vram_driver) 99), str_lit("?")));

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));
    engine_perf_set_detailed(engine_perf_src_bench, true);

    struct perf_test_host_ctx host = { .run_scopes = false, .draw_quad = true };
    engine_set_host((struct engine_host) { .render = perf_test_host_render, .ctx = &host });

    constexpr size_t total_frames = 135;
    for (size_t i = 0; i < total_frames; ++i)
        engine_step();
    engine_perf_flush();

    const struct engine_perf_frame *latest = engine_perf_latest_ready();
    require_not_null(latest);
    expect_eq(latest->seq, (uint64_t) total_frames);
    expect(latest->gpu_ready);
    expect_gt(latest->stage.cpu_ns[engine_perf_stage_canvas_flush], 0ULL);
    expect_gt(latest->stage.gpu_ns[engine_perf_stage_canvas_flush], 0ULL);

    const struct engine_perf_frame *sentinel =
        (const struct engine_perf_frame *) (uintptr_t) 0xDEADBEEFULL;
    const struct engine_perf_frame *zero_buf[2] = { sentinel, sentinel };
    expect_eq(engine_perf_history(zero_buf, 0, true), 0U);
    expect_eq(zero_buf[0], sentinel);
    expect_eq(engine_perf_history(nullptr, 4, true), 0U);
    expect_eq(engine_perf_history(nullptr, 0, true), engine_perf_hist_cap);

    const struct engine_perf_frame *trunc[6] = {
        nullptr, nullptr, nullptr, nullptr, nullptr, sentinel,
    };
    expect_eq(engine_perf_history(trunc, 5, true), 5U);
    expect_eq(trunc[5], sentinel);
    for (size_t i = 0; i < 5; ++i) {
        require_not_null(trunc[i]);
        expect_eq(trunc[i]->seq, (uint64_t) (total_frames - 4U + i));
    }

    const struct engine_perf_frame *hist[engine_perf_hist_cap] = {0};
    size_t n = engine_perf_history(hist, array_len(hist), true);
    expect_eq(n, engine_perf_hist_cap);
    for (size_t i = 0; i < n; ++i) {
        require_not_null(hist[i]);
        expect(hist[i]->gpu_ready);
        expect_eq(hist[i]->seq, (uint64_t) (total_frames - engine_perf_hist_cap + 1U + i));
    }

    engine_perf_set_detailed(engine_perf_src_bench, false);
    engine_set_host((struct engine_host) {0});
    engine_close();
}

static void t_perf_non_gl_mock(void)
{
    engine_test_init(make_rect(0, 0, 100, 100));
    engine_perf_set_detailed(engine_perf_src_hud, true);

    locus_cleanup(image_free) struct image img = image_new(8, 8);
    require(!image_is_nil(img));
    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {0});
    uint32_t r8 = render_tex_r8_alloc(8, 8);
    render_tex_free(tex);
    render_tex_free(r8);

    struct engine_vram_stats vs = engine_vram_snapshot(true);
    expect_eq(vs.total_bytes, 0ULL);
    expect_eq(vs.driver.source, engine_vram_driver_nil);

    struct engine_gl_info gi = engine_gl_info();
    expect_null(gi.renderer.str);
    expect_eq(gi.renderer.len, 0U);

    perf_frame_begin();
    {
        engine_perf_scope(engine_perf_stage_events_ui, true);
        engine_perf_count_mesh_cache(true);
        engine_perf_count_mesh_cache(false);
        engine_perf_count_brush_upload(2U);
        engine_perf_count_light_domain(engine_perf_light_walls);
        engine_perf_count_light_scene(1U, 2U, 3U, 4U);
    }
    perf_frame_end();
    engine_perf_flush();

    const struct engine_perf_frame *f = engine_perf_latest_ready();
    require_not_null(f);
    expect(f->gpu_ready);
    expect_eq(f->counts.cache.mesh_hits, 1U);
    expect_eq(f->counts.cache.mesh_misses, 1U);
    expect_eq(f->counts.cache.brush_uploads, 2U);
    expect_eq(f->counts.light.dirty, engine_perf_light_walls);
    expect_eq(f->counts.light.walls, 1U);

    engine_perf_set_detailed(engine_perf_src_hud, false);
    engine_test_close();
}

struct perf_env_guard
{
    const char *name;
    bool had;
    struct strbuf saved;
};

static void perf_env_guard_restore(struct perf_env_guard *g)
{
    if (g->had) setenv(g->name, strbuf_cstr(&g->saved), 1);
    else unsetenv(g->name);
    strbuf_free(&g->saved);
}

static void t_perf_gpu_selection_and_gl_info(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
        .gpu = engine_gpu_auto,
    })));
    struct engine_gl_info auto_info = engine_gl_info();
    expect_gt(auto_info.renderer.len, 0U);
    expect_gt(auto_info.vendor.len, 0U);
    expect_gt(auto_info.version.len, 0U);
    engine_close();

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
        .gpu = engine_gpu_software,
    })));
    struct engine_gl_info sw_info = engine_gl_info();
    expect_gt(sw_info.renderer.len, 0U);
    expect(sw_info.is_software);
    engine_close();

    // LIBGL_ALWAYS_SOFTWARE=1 promotes engine_gpu_auto to software.
    const char *prev_sw = getenv("LIBGL_ALWAYS_SOFTWARE");
    locus_cleanup(perf_env_guard_restore) struct perf_env_guard sw_guard = {
        .name = "LIBGL_ALWAYS_SOFTWARE",
        .had = prev_sw != nullptr,
        .saved = prev_sw ? strbuf_from(make_str_cstr(prev_sw)) : (struct strbuf) {0},
    };
    require(setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1) == 0);
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
        .gpu = engine_gpu_auto,
    })));
    expect(engine_gl_info().is_software);
    engine_close();

    test_stderr_clear();
    expect(!engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .drm_node = str_lit("/dev/dri/renderD255_nonexistent"),
    }));
    expect(!engine_initialized());
    expect(!engine_has_gl());
    char err_buf[256] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
}

static void t_perf_gpu_telescoping_and_midframe_toggle(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    // 1. Mid-frame detailed toggle latches cleanly per frame.
    engine_perf_set_detailed(engine_perf_src_bench, false);
    struct perf_test_host_ctx host = { .toggle_mid_frame = true, .toggle_to = true };
    engine_set_host((struct engine_host) { .render = perf_test_host_render, .ctx = &host });

    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f_on = engine_perf_latest_ready();
    require_not_null(f_on);
    expect(!f_on->detailed);
    for (size_t i = 0; i < engine_perf_stage_len; ++i) {
        expect_eq(f_on->stage.cpu_ns[i], 0ULL);
        expect_eq(f_on->stage.gpu_ns[i], 0ULL);
    }

    host = (struct perf_test_host_ctx) { .toggle_mid_frame = true, .toggle_to = false };
    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f_off = engine_perf_latest_ready();
    require_not_null(f_off);
    expect(f_off->detailed);
    expect_gt(f_off->stage.cpu_ns[engine_perf_stage_albedo], 0ULL);

    host = (struct perf_test_host_ctx) { .draw_quad = true };
    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f_next = engine_perf_latest_ready();
    require_not_null(f_next);
    expect(!f_next->detailed);

    // 2. GPU-inside-GPU telescoping preserves outer and inner GPU spans.
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(256, 256),
        .fmt = render_target_fmt_rgba8,
    });
    require_not_null(rt);

    engine_perf_set_detailed(engine_perf_src_bench, true);
    host = (struct perf_test_host_ctx) { .telescope = true, .rt = rt };
    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f_tele = engine_perf_latest_ready();
    require_not_null(f_tele);
    expect(f_tele->gpu_ready);
    expect_gt(f_tele->stage.gpu_ns[engine_perf_stage_albedo], 0ULL);
    expect_gt(f_tele->stage.gpu_ns[engine_perf_stage_light_accum], 0ULL);
    uint64_t tele_gpu_sum = 0;
    for (size_t i = 0; i < engine_perf_stage_len; ++i)
        tele_gpu_sum += f_tele->stage.gpu_ns[i];
    expect_le(tele_gpu_sum, f_tele->total.gpu_ns);

    // 3. Repeated nested GPU scopes accumulate cleanly and still close the outer GPU span.
    host = (struct perf_test_host_ctx) { .overflow_queries = true, .rt = rt };
    engine_step();
    engine_perf_flush();
    const struct engine_perf_frame *f_ovf = engine_perf_latest_ready();
    require_not_null(f_ovf);
    expect(f_ovf->gpu_ready);
    expect_gt(f_ovf->stage.gpu_ns[engine_perf_stage_albedo], 0ULL);
    expect_gt(f_ovf->stage.gpu_ns[engine_perf_stage_light_accum], 0ULL);
    uint64_t ovf_gpu_sum = 0;
    for (size_t i = 0; i < engine_perf_stage_len; ++i)
        ovf_gpu_sum += f_ovf->stage.gpu_ns[i];
    expect_le(ovf_gpu_sum, f_ovf->total.gpu_ns);

    engine_perf_set_detailed(engine_perf_src_bench, false);
    engine_set_host((struct engine_host) {0});
    render_target_free(rt);
    engine_close();
}

static void perf_test_write_sysfs_page(struct str path, const char *val, size_t page_bytes)
{
    char *page = mem_alloc(page_bytes);
    require_not_null(page);
    memset(page, ' ', page_bytes);
    size_t n = strnlen(val, page_bytes);
    assert(n + 1U < page_bytes);
    memcpy(page, val, n);
    page[n] = '\n';
    page[page_bytes - 1U] = '\n';
    bool ok = file_write_atomic(path, page, page_bytes, false);
    mem_free(page);
    require(expect(ok));
}

static void t_perf_egl_sysfs_page_sized(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("locus_egl_sysfs_XXXXXX");
    require(expect(dir.ok));
    struct str root = make_str_cstr(dir.path);

    locus_cleanup(strbuf_free) struct strbuf p = {0};
    strbuf_setf(&p, "%.*s/renderD128/device", str_fmt(root));
    require(expect(dir_create_all(strbuf_str(&p))));
    strbuf_setf(&p, "%.*s/renderD128/device/mem_info_vram_total", str_fmt(root));
    perf_test_write_sysfs_page(strbuf_str(&p), "17179869184", 4096U);

    strbuf_setf(&p, "%.*s/renderD129/device", str_fmt(root));
    require(expect(dir_create_all(strbuf_str(&p))));
    strbuf_setf(&p, "%.*s/renderD129/device/mem_info_vram_total", str_fmt(root));
    perf_test_write_sysfs_page(strbuf_str(&p), "536870912", 16384U);

    strbuf_setf(&p, "%.*s/renderD130/device", str_fmt(root));
    require(expect(dir_create_all(strbuf_str(&p))));
    strbuf_setf(&p, "%.*s/renderD130/device/vendor", str_fmt(root));
    perf_test_write_sysfs_page(strbuf_str(&p), "0x10de", 65536U);

    strbuf_setf(&p, "%.*s/renderD132/device", str_fmt(root));
    require(expect(dir_create_all(strbuf_str(&p))));
    strbuf_setf(&p, "%.*s/renderD132/device/vendor", str_fmt(root));
    perf_test_write_sysfs_page(strbuf_str(&p), "0x1002", 65537U);

    expect_eq(egl_sysfs_kind_at(root, "/dev/dri/renderD128"), egl_dev_discrete);
    expect_eq(egl_sysfs_kind_at(root, "/dev/dri/renderD129"), egl_dev_integrated);
    expect_eq(egl_sysfs_kind_at(root, "/dev/dri/renderD130"), egl_dev_discrete);
    expect_eq(egl_sysfs_kind_at(root, "/dev/dri/renderD131"), egl_dev_unknown);
    expect_eq(egl_sysfs_kind_at(root, "/dev/dri/renderD132"), egl_dev_unknown);

    locus_cleanup(strbuf_free) struct strbuf val = {0};
    expect(perf_hw_read_sysfs_str_at(root, str_lit("renderD128"), "mem_info_vram_total", &val));
    expect_str_eq(strbuf_cstr(&val), "17179869184");
    expect(perf_hw_read_sysfs_str_at(root, str_lit("renderD129"), "mem_info_vram_total", &val));
    expect_str_eq(strbuf_cstr(&val), "536870912");
    expect(perf_hw_read_sysfs_str_at(root, str_lit("renderD130"), "vendor", &val));
    expect_str_eq(strbuf_cstr(&val), "0x10de");
    expect(!perf_hw_read_sysfs_str_at(root, str_lit("renderD132"), "vendor", &val));
}

struct perf_fifo_mock
{
    const char *ctl_path;
    const char *ack_path;
    uint32_t enables;
    uint32_t disables;
    bool ok;
};

static void *perf_fifo_mock_thread(void *arg)
{
    struct perf_fifo_mock *m = arg;
    int ctl_fd = open(m->ctl_path, O_RDONLY);
    if (ctl_fd < 0) return nullptr;
    int ack_fd = open(m->ack_path, O_WRONLY);
    if (ack_fd < 0) {
        close(ctl_fd);
        return nullptr;
    }

    char line[64] = {0};
    size_t len = 0;
    for (;;) {
        char ch = 0;
        ssize_t n = read(ctl_fd, &ch, 1);
        if (n <= 0) break;
        if (len + 1U < sizeof(line)) line[len++] = ch;
        if (ch == '\n') {
            line[len] = '\0';
            if (strcmp(line, "enable\n") == 0) m->enables++;
            else if (strcmp(line, "disable\n") == 0) m->disables++;
            // Mimic Linux perf evlist__ctlfd_ack() writing "ack\n\0" (5 bytes).
            static constexpr char ack[5] = { 'a', 'c', 'k', '\n', '\0' };
            if (write(ack_fd, ack, sizeof(ack)) != (ssize_t) sizeof(ack)) break;
            len = 0;
        }
    }

    m->ok = true;
    close(ack_fd);
    close(ctl_fd);
    return nullptr;
}

static void t_perf_live_record_and_fifo(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("locus_perf_rec_XXXXXX");
    require(expect(dir.ok));

    locus_cleanup(strbuf_free) struct strbuf ctl_p = {0};
    locus_cleanup(strbuf_free) struct strbuf ack_p = {0};
    locus_cleanup(strbuf_free) struct strbuf out_p = {0};
    strbuf_setf(&ctl_p, "%s/ctl.fifo", dir.path);
    strbuf_setf(&ack_p, "%s/ack.fifo", dir.path);
    strbuf_setf(&out_p, "%s/sub/telemetry.json", dir.path);

    require(expect_eq(mkfifo(strbuf_cstr(&ctl_p), 0600), 0));
    require(expect_eq(mkfifo(strbuf_cstr(&ack_p), 0600), 0));

    struct perf_fifo_mock mock = {
        .ctl_path = strbuf_cstr(&ctl_p),
        .ack_path = strbuf_cstr(&ack_p),
    };
    pthread_t th = 0;
    require(expect_eq(pthread_create(&th, nullptr, perf_fifo_mock_thread, &mock), 0));

    require(expect(engine_perf_ctl_open(strbuf_str(&ctl_p), strbuf_str(&ack_p))));
    expect(engine_perf_ctl_connected());

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));
    struct perf_test_host_ctx host = { .run_scopes = false, .draw_quad = true };
    engine_set_host((struct engine_host) { .render = perf_test_host_render, .ctx = &host });

    expect(!engine_perf_rec_active());
    expect(!engine_perf_detailed());

    engine_perf_rec_set_out(strbuf_str(&out_p));
    require(expect(engine_perf_rec_start()));
    expect(engine_perf_rec_active());
    expect(engine_perf_detailed());

    for (int i = 0; i < 6; ++i) engine_step();

    struct engine_perf_rec_summary sum = {0};
    locus_cleanup(strbuf_free) struct strbuf written = {0};
    require(expect(engine_perf_rec_stop(str_nil(), &sum, &written)));
    expect(!engine_perf_rec_active());
    expect(!engine_perf_detailed());
    expect(str_eq(strbuf_str(&written), strbuf_str(&out_p)));
    expect_eq(sum.frames, 6U);
    expect_eq(sum.dropped, 0U);
    expect_gt(sum.duration_ms, 0.0);
    expect_gt(sum.cpu.med_ms, 0.0);
    expect_gt(sum.gpu.med_ms, 0.0);
    expect_gt(sum.stage.gpu[engine_perf_stage_canvas_flush].med_ms, 0.0);
    expect_gt(sum.render_avg.draws, 0.0);

    // Parse written JSON and validate structure & counts.
    locus_cleanup(mfile_close) struct mfile mf = mfile_open(strbuf_str(&out_p));
    require(expect(!mfile_is_nil(mf)));
    struct json_doc doc = {0};
    require(expect(json_parse(make_str((const char *) mf.ptr, mf.len), &doc)));

    uint64_t ver = 0, frames_n = 0;
    struct str kind = {0};
    bool perf_ctl_flag = false;
    expect(json_as_u64(&doc, json_obj_get(&doc, doc.root, str_lit("version")), &ver));
    expect_eq(ver, 1ULL);
    expect(json_as_str(&doc, json_obj_get(&doc, doc.root, str_lit("kind")), &kind));
    expect(str_eq(kind, str_lit("live")));
    expect(json_as_bool(&doc, json_obj_get(&doc, doc.root, str_lit("perf_ctl")), &perf_ctl_flag));
    expect(perf_ctl_flag);
    expect(json_as_u64(&doc, json_obj_get(&doc, doc.root, str_lit("frames_count")), &frames_n));
    expect_eq(frames_n, 6ULL);
    json_node_t frames_arr = json_obj_get(&doc, doc.root, str_lit("frames"));
    expect_eq(json_len(&doc, frames_arr), 6U);
    json_free(&doc);

    engine_set_host((struct engine_host) {0});
    engine_close();
    // engine_close() must preserve process-level FIFO connection for multi-case runs.
    expect(engine_perf_ctl_connected());

    engine_perf_ctl_close();
    engine_perf_rec_set_out(str_nil());
    expect(!engine_perf_ctl_connected());

    require(expect_eq(pthread_join(th, nullptr), 0));
    expect(mock.ok);
    expect_eq(mock.enables, 1U);
    expect_eq(mock.disables, 1U);
}

static void t_perf_hw_classifier(void)
{
    constexpr uint64_t mib = (1ULL << 20);
    constexpr uint64_t gib = (1ULL << 30);

    // Non-GL fallback.
    struct engine_gpu_profile no_gl = engine_gpu_profile();
    expect_eq(no_gl.tier, engine_gpu_tier_nil);
    expect_eq(no_gl.auto_cache_mb, 512U);
    expect_eq(no_gl.max_tex_px, 1024U);
    expect_str_eq(engine_gpu_tier_str(engine_gpu_tier_high).str, "High");
    expect_str_eq(engine_gpu_tier_str(engine_gpu_tier_medium).str, "Medium");
    expect_str_eq(engine_gpu_tier_str(engine_gpu_tier_low).str, "Low");

    // 1. Discrete NVIDIA GPU (> 1 GiB VRAM).
    struct perf_hw_result nv = perf_hw_classify(&(struct perf_hw_probe) {
        .has_gl = true,
        .renderer = str_lit("NVIDIA GeForce RTX 4070/PCIe/SSE2"),
        .vendor = str_lit("NVIDIA Corporation"),
        .pci = { .vendor = str_lit("0x10de"), .bdf = str_lit("0000:01:00.0") },
        .driver = { .total_bytes = 12ULL * gib, .free_bytes = 10ULL * gib },
        .sys_ram_bytes = 32ULL * gib,
        .max_tex_px = 32768U,
    });
    expect_eq(nv.tier, engine_gpu_tier_high);
    expect(!nv.is_software);
    expect(!nv.is_integrated);
    expect_eq(nv.dedicated_vram_bytes, 12ULL * gib);
    expect_eq(nv.auto_cache_mb, 4096U);
    expect_eq(nv.max_tex_px, image_dim_max);

    // 2. Discrete AMD GPU (> 1 GiB sysfs VRAM).
    struct perf_hw_result amd_dgpu = perf_hw_classify(&(struct perf_hw_probe) {
        .has_gl = true,
        .renderer = str_lit("AMD Radeon RX 7800 XT (radeonsi, navi32, LLVM 18.1.8)"),
        .vendor = str_lit("AMD"),
        .pci = { .vendor = str_lit("0x1002"), .bdf = str_lit("0000:03:00.0") },
        .sysfs = { .vram_bytes = 8ULL * gib, .gtt_bytes = 16ULL * gib },
        .sys_ram_bytes = 32ULL * gib,
        .max_tex_px = 16384U,
    });
    expect_eq(amd_dgpu.tier, engine_gpu_tier_high);
    expect(!amd_dgpu.is_software);
    expect(!amd_dgpu.is_integrated);
    expect_eq(amd_dgpu.auto_cache_mb, 2688U); // 8192 / 3 = 2730 -> 2688 (64 MiB aligned)

    // 3. Discrete Intel Arc GPU (lmem_total_bytes + DG2 token).
    struct perf_hw_result intel_arc = perf_hw_classify(&(struct perf_hw_probe) {
        .has_gl = true,
        .renderer = str_lit("Intel(R) Arc(TM) A770 Graphics (DG2)"),
        .vendor = str_lit("Intel"),
        .pci = { .vendor = str_lit("0x8086"), .bdf = str_lit("0000:04:00.0") },
        .sysfs = { .vram_bytes = 16ULL * gib },
        .sys_ram_bytes = 32ULL * gib,
        .max_tex_px = 16384U,
    });
    expect_eq(intel_arc.tier, engine_gpu_tier_high);
    expect(!intel_arc.is_integrated);
    expect_eq(intel_arc.dedicated_vram_bytes, 16ULL * gib);
    expect_eq(intel_arc.auto_cache_mb, 4096U);

    // 4. Intel UHD/Iris iGPU with fake 24 GiB NVX trap (must NOT promote to high).
    struct perf_hw_result intel_igpu = perf_hw_classify(&(struct perf_hw_probe) {
        .has_gl = true,
        .renderer = str_lit("Mesa Intel(R) Graphics (RPL-S)"),
        .vendor = str_lit("Intel"),
        .pci = { .vendor = str_lit("0x8086"), .bdf = str_lit("0000:00:02.0") },
        .sysfs = { .vram_bytes = 0ULL },
        .driver = { .total_bytes = 24ULL * gib, .free_bytes = 24ULL * gib },
        .sys_ram_bytes = 16ULL * gib,
        .max_tex_px = 16384U,
    });
    expect_eq(intel_igpu.tier, engine_gpu_tier_medium);
    expect(intel_igpu.is_integrated);
    expect(!intel_igpu.is_software);
    expect_eq(intel_igpu.dedicated_vram_bytes, 0ULL);
    expect_eq(intel_igpu.auto_cache_mb, 2048U);

    // 5. AMD Raphael & Phoenix APUs (stay medium even with large UMA carveout).
    const char *apus[] = {
        "AMD Radeon Graphics (raphael, LLVM 17.0.6, DRM 3.57, 6.8.0)",
        "AMD Radeon 780M Graphics (phoenix, LLVM 18.1.8)",
    };
    for (size_t i = 0; i < array_len(apus); ++i) {
        struct perf_hw_result apu = perf_hw_classify(&(struct perf_hw_probe) {
            .has_gl = true,
            .renderer = make_str_cstr(apus[i]),
            .vendor = str_lit("AMD"),
            .pci = { .vendor = str_lit("0x1002"), .bdf = str_lit("0000:0c:00.0") },
            .sysfs = { .vram_bytes = 4ULL * gib, .gtt_bytes = 8ULL * gib },
            .sys_ram_bytes = 32ULL * gib,
            .max_tex_px = 16384U,
        });
        expect_eq(apu.tier, engine_gpu_tier_medium);
        expect(apu.is_integrated);
        expect_eq(apu.auto_cache_mb, 2048U);
    }

    // 6. Apple / ARM UMA SoCs.
    struct perf_hw_result apple = perf_hw_classify(&(struct perf_hw_probe) {
        .has_gl = true,
        .renderer = str_lit("Apple M2 Max (G14C B0)"),
        .vendor = str_lit("Asahi"),
        .sys_ram_bytes = 32ULL * gib,
        .max_tex_px = 16384U,
    });
    expect_eq(apple.tier, engine_gpu_tier_medium);
    expect(apple.is_integrated);

    // 7. <= 1 GiB discrete GPU degrades conservatively to medium.
    struct perf_hw_result small_dgpu = perf_hw_classify(&(struct perf_hw_probe) {
        .has_gl = true,
        .renderer = str_lit("NVIDIA GeForce GT 710/PCIe/SSE2"),
        .vendor = str_lit("NVIDIA Corporation"),
        .pci = { .vendor = str_lit("0x10de"), .bdf = str_lit("0000:02:00.0") },
        .driver = { .total_bytes = 1024ULL * mib },
        .sys_ram_bytes = 16ULL * gib,
        .max_tex_px = 16384U,
    });
    expect_eq(small_dgpu.tier, engine_gpu_tier_medium);
    expect(!small_dgpu.is_integrated);
    expect_eq(small_dgpu.dedicated_vram_bytes, 1024ULL * mib);

    // 8. Software rasterizers (llvmpipe & lavapipe).
    struct perf_hw_result sw = perf_hw_classify(&(struct perf_hw_probe) {
        .has_gl = true,
        .renderer = str_lit("llvmpipe (LLVM 18.1.8, 256 bits)"),
        .vendor = str_lit("Mesa"),
        .sys_ram_bytes = 16ULL * gib,
        .max_tex_px = 512U,
    });
    expect_eq(sw.tier, engine_gpu_tier_low);
    expect(sw.is_software);
    expect(!sw.is_integrated);
    expect_eq(sw.auto_cache_mb, 1024U);
    expect_eq(sw.max_tex_px, 1024U);

    struct perf_hw_result lava = perf_hw_classify(&(struct perf_hw_probe) {
        .has_gl = true,
        .renderer = str_lit("zink Vulkan 1.3(llvmpipe / lavapipe)"),
        .vendor = str_lit("Mesa"),
        .sys_ram_bytes = 2ULL * gib,
    });
    expect_eq(lava.tier, engine_gpu_tier_low);
    expect(lava.is_software);
    expect_eq(lava.auto_cache_mb, 256U);

    // 9. short_name formatting stays concise (<= 28 cp) and preserves generic labels.
    locus_cleanup(strbuf_free) struct strbuf sn = {0};
    perf_hw_format_short_name(
            str_lit("NVIDIA GeForce RTX 4070/PCIe/SSE2"), str_lit("NVIDIA"), &sn);
    expect_str_eq(strbuf_cstr(&sn), "RTX 4070");

    perf_hw_format_short_name(
            str_lit("Mesa Intel(R) Graphics (RPL-S)"), str_lit("Intel"), &sn);
    expect_str_eq(strbuf_cstr(&sn), "Intel Graphics");

    perf_hw_format_short_name(
            str_lit("AMD Radeon Graphics (raphael, LLVM 17.0.6, DRM 3.57, 6.8.0)"),
            str_lit("AMD"), &sn);
    expect_str_eq(strbuf_cstr(&sn), "Radeon Graphics");

    // 10. Quality counter & seq on headless GL.
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));
    struct engine_gpu_profile live = engine_gpu_profile();
    expect(live.tier >= engine_gpu_tier_high && live.tier <= engine_gpu_tier_low);
    expect_ge(live.auto_cache_mb, 256U);
    expect_le(live.auto_cache_mb, 4096U);
    expect_eq(live.auto_cache_mb % 64U, 0U);
    expect_ge(live.max_tex_px, 1024U);
    expect_gt(live.short_name.len, 0U);
    expect_le(live.short_name.len, 28U * 4U);

    uint64_t seq0 = engine_perf_cur_seq();
    engine_step();
    uint64_t seq1 = engine_perf_cur_seq();
    expect_gt(seq1, seq0);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case perf_tests[] = {
    test_case(perf_vram_symmetry),
    test_case(perf_scopes_and_mask),
    test_case(perf_ring_and_history_wrap),
    test_case(perf_non_gl_mock),
    test_case(perf_gpu_selection_and_gl_info),
    test_case(perf_gpu_telescoping_and_midframe_toggle),
    test_case(perf_egl_sysfs_page_sized),
    test_case(perf_live_record_and_fifo),
    test_case(perf_hw_classifier),
};
