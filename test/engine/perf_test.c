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
        for (size_t i = 0; i < perf_gpu_queries_cap + 10U; ++i) {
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
    for (size_t i = 0; i < 5; ++i)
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

    // 3. > perf_gpu_queries_cap inner GPU scopes still close outer GPU span safely.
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
};
