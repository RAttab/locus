/* engine.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"


// -----------------------------------------------------------------------------
// shared lighting fixture helpers
// -----------------------------------------------------------------------------

typedef arr(struct render_light_wall) engine_wall_arr;
typedef arr(struct render_light_src) engine_src_arr;

static void engine_fill_walls_lights(
        uint64_t seed, size_t wall_n, size_t light_n,
        engine_wall_arr *walls, engine_src_arr *srcs)
{
    struct rng rng = make_rng(seed);
    arr_reserve(walls, wall_n);
    for (size_t i = 0; i < wall_n; ++i) {
        double ax = rng_f64(&rng) * 48.0;
        double ay = rng_f64(&rng) * 30.0;
        double ang = rng_f64(&rng) * 2.0 * M_PI;
        double len = 0.5 + rng_f64(&rng) * 2.5;
        arr_push(walls, ((struct render_light_wall) {
            .a = make_pt(ax, ay),
            .b = make_pt(ax + len * cos(ang), ay + len * sin(ang)),
            .height = INFINITY,
            .opacity = 1.0f,
        }));
    }

    arr_reserve(srcs, light_n);
    for (size_t i = 0; i < light_n; ++i) {
        arr_push(srcs, ((struct render_light_src) {
            .pos = make_pt(rng_f64(&rng) * 48.0, rng_f64(&rng) * 30.0),
            .z = 1.8f,
            .radius = 4.5f + (float) rng_f64(&rng) * 3.5f,
            .source_radius = 0.35f,
            .center = make_rgba(255, 200, 120, 255),
            .intensity = 1.2f,
        }));
    }
}

static uint32_t engine_make_disc_tex(void)
{
    constexpr uint32_t dim = 64;
    struct image img = image_new(dim, dim);
    for (uint32_t y = 0; y < dim; ++y) {
        for (uint32_t x = 0; x < dim; ++x) {
            int dx = (int) x - (int) (dim / 2U);
            int dy = (int) y - (int) (dim / 2U);
            uint8_t a = (dx * dx + dy * dy <= 26 * 26) ? 255U : 0U;
            *image_at(&img, x, y) = make_rgba(200, 180, 160, a);
        }
    }
    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .vram_cat = engine_vram_assets_lru,
    });
    image_free(&img);
    return tex;
}


// -----------------------------------------------------------------------------
// render_light cpu culling benchmark (non-GL)
// -----------------------------------------------------------------------------

static void bench_light_cull_step(
        struct render_light *rl,
        const struct render_light_wall *walls, size_t wall_n,
        const struct render_light_src *srcs, size_t light_n)
{
    render_light_walls_clear(rl);
    for (size_t i = 0; i < wall_n; ++i)
        render_light_wall(rl, walls[i]);
    render_light_srcs_clear(rl);
    for (size_t i = 0; i < light_n - 5U; ++i)
        render_light_add(rl, srcs[i]);
    render_light_dyn_clear(rl);
    for (size_t i = light_n - 5U; i < light_n; ++i)
        render_light_dyn_add(rl, srcs[i]);
    render_light_solve(rl);
}

static bool bench_light_cull_50l_500w(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t wall_n = 500;
    constexpr size_t light_n = 50;

    struct render_light *rl = render_light_alloc((struct render_light_opts) {
        .viewport = make_dim(1280, 800),
        .world_area = make_render_proj(0.0, 0.0, 48.0, 30.0),
        .overscan = 4.0f,
    });
    assert(rl);

    render_light_set_env(rl, (struct render_light_env) {
        .ambient = { .out = { .color = rgba_white(), .intensity = 0.4f } },
        .sun = { .on = true, .color = rgba_white(), .intensity = 0.8f, .azimuth = 1.1f, .elevation = 0.5f },
    });

    engine_wall_arr walls = {0};
    engine_src_arr srcs = {0};
    engine_fill_walls_lights(ctx->seed ^ 0x8888ULL, wall_n, light_n, &walls, &srcs);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        bench_light_cull_step(rl, walls.v, wall_n, srcs.v, light_n);
        bench_sink_u64(render_light_tex(rl));
    }

    arr_free(&srcs);
    arr_free(&walls);
    render_light_free(rl);
    return true;
}


// -----------------------------------------------------------------------------
// isolated gpu lighting & renderer benchmarks (headless EGL)
// -----------------------------------------------------------------------------

enum engine_gpu_mode : uint8_t
{
    engine_gpu_dyn_lights = 0,
    engine_gpu_static_lights,
    engine_gpu_heights,
    engine_gpu_quads,
};

struct engine_gpu_bench
{
    enum engine_gpu_mode mode;
    uint32_t dyn_count;
    uint32_t step;
    struct render_light *rl;
    struct render_target *roof;
    uint32_t disc_tex;
    engine_wall_arr walls;
    engine_src_arr srcs;
    arr(struct render_proj) stamps;
};

static void engine_gpu_render_cb(void *raw)
{
    struct engine_gpu_bench *st = raw;

    if (st->mode == engine_gpu_quads) {
        render_layer base = render_layer_push(1);
        for (size_t i = 0; i < 10000; ++i) {
            unit x = (unit) ((i * 37U) % 1240U);
            unit y = (unit) ((i * 53U) % 760U);
            struct rgba col = make_rgba(
                    (uint8_t) ((i * 13U) & 255U),
                    (uint8_t) ((i * 29U) & 255U),
                    (uint8_t) ((i * 47U) & 255U),
                    220);
            render_rect(base, make_rect(x, y, 28, 22), (struct render_rect_opts) {
                .fill = col,
                .radius = 3.0f,
            });
        }
        render_layer_pop();
        return;
    }

    if (st->mode == engine_gpu_dyn_lights) {
        render_light_dyn_clear(st->rl);
        double a = (double) st->step * 0.35;
        for (uint32_t i = 0; i < st->dyn_count; ++i) {
            struct render_light_src l = st->srcs.v[i];
            l.pos.x += 2.0 * cos(a + (double) i * 1.1);
            l.pos.y += 1.5 * sin(a + (double) i * 0.9);
            render_light_dyn_add(st->rl, l);
        }
    }
    else if (st->mode == engine_gpu_static_lights) {
        render_light_srcs_clear(st->rl);
        double jitter = 0.02 * sin((double) st->step * 0.5);
        for (size_t i = 0; i < st->srcs.len; ++i) {
            struct render_light_src l = st->srcs.v[i];
            l.pos.x += jitter;
            render_light_add(st->rl, l);
        }
    }
    else if (st->mode == engine_gpu_heights) {
        render_light_objs_clear(st->rl);
        for (size_t i = 0; i < st->stamps.len; ++i) {
            render_light_obj_tex(
                    st->rl, st->disc_tex, st->stamps.v[i],
                    (struct render_tex_opts) {0}, 2.0f, 1.0f);
        }
    }

    render_light_solve(st->rl);
}

static bool engine_gpu_init_scene(
        const struct bench_ctx *ctx, enum engine_gpu_mode mode,
        uint32_t dyn_count, struct engine_gpu_bench *st)
{
    *st = (struct engine_gpu_bench) {
        .mode = mode,
        .dyn_count = dyn_count,
    };

    if (!engine_init_headless((struct engine_headless_opts) {
            .size = make_dim(1280, 800),
            .scale = { 1.0f, 1.0f },
            .gpu = ctx->gpu,
            .drm_node = ctx->drm_node,
        }))
    {
        return false;
    }

    bench_record_gl_info();
    engine_perf_set_detailed(engine_perf_src_bench, true);

    if (mode != engine_gpu_quads) {
        size_t wall_n = (mode == engine_gpu_static_lights) ? 500 : 250;
        size_t light_n = (mode == engine_gpu_static_lights) ? 50 : 30;
        engine_fill_walls_lights(ctx->seed ^ 0x9999ULL, wall_n, light_n, &st->walls, &st->srcs);

        st->disc_tex = engine_make_disc_tex();
        struct rng rng = make_rng(ctx->seed ^ 0xAAAAULL);
        size_t stamp_n = (mode == engine_gpu_heights) ? 250 : 120;
        arr_reserve(&st->stamps, stamp_n);
        for (size_t i = 0; i < stamp_n; ++i) {
            double x = 1.0 + rng_f64(&rng) * 44.0;
            double y = 1.0 + rng_f64(&rng) * 26.0;
            double s = 0.8 + rng_f64(&rng) * 1.4;
            arr_push(&st->stamps, make_render_proj(x, y, s, s));
        }

        st->roof = render_target_alloc((struct render_target_opts) {
            .viewport = make_dim(512, 320),
            .area = make_rect(0, 0, 512, 320),
            .fmt = render_target_fmt_r8,
            .vram_cat = engine_vram_lighting_rts,
        });
        assert(st->roof);
        render_target_begin(st->roof, make_rgba(0, 0, 0, 0));
        render_layer rbase = render_layer_push(1);
        render_rect(rbase, make_rect(64, 48, 224, 224), (struct render_rect_opts) {
            .fill = rgba_white(),
        });
        render_layer_pop();
        render_target_end();

        struct render_proj world = make_render_proj(0.0, 0.0, 48.0, 30.0);
        st->rl = render_light_alloc((struct render_light_opts) {
            .viewport = make_dim(1280, 800),
            .world_area = world,
            .overscan = 4.0f,
            .soft_obj_shadows = true,
            .denoise_shadows = true,
        });
        assert(st->rl);

        render_light_set_env(st->rl, (struct render_light_env) {
            .ambient = {
                .out = { .color = make_rgba(190, 205, 235, 255), .intensity = 0.35f },
                .in  = { .color = make_rgba(120, 130, 160, 255), .intensity = 0.12f },
            },
            .roof_mask = st->roof,
            .roof_area = world,
            .roof_height = 3.0f,
            .sun = {
                .on = true,
                .color = make_rgba(255, 240, 205, 255),
                .intensity = 1.1f,
                .indoor_atten = 0.95f,
                .azimuth = 1.05f,
                .elevation = 0.65f,
                .angular_radius = 0.04f,
            },
            .ao = { .radius = 0.65f, .strength = 0.45f },
        });

        for (size_t i = 0; i < st->walls.len; ++i)
            render_light_wall(st->rl, st->walls.v[i]);
        for (size_t i = 0; i < st->stamps.len; ++i) {
            render_light_obj_tex(
                    st->rl, st->disc_tex, st->stamps.v[i],
                    (struct render_tex_opts) {0}, 2.0f, 1.0f);
        }
        for (size_t i = dyn_count; i < st->srcs.len; ++i)
            render_light_add(st->rl, st->srcs.v[i]);
        render_light_solve(st->rl);
    }

    engine_set_host((struct engine_host) {
        .render = engine_gpu_render_cb,
        .ctx = st,
    });
    engine_redraw();
    engine_step();
    engine_perf_flush();
    return true;
}

static void engine_gpu_free_scene(struct engine_gpu_bench *st)
{
    engine_perf_set_detailed(engine_perf_src_bench, false);
    engine_set_host((struct engine_host) {0});
    render_light_free(st->rl);
    render_target_free(st->roof);
    if (st->disc_tex) render_tex_free(st->disc_tex);
    arr_free(&st->stamps);
    arr_free(&st->srcs);
    arr_free(&st->walls);
    engine_close();
}

static bool bench_engine_gpu(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    enum engine_gpu_mode mode = (enum engine_gpu_mode) ((ctx->case_arg >> 8) & 0xFFU);
    uint32_t dyn_count = (uint32_t) (ctx->case_arg & 0xFFU);

    struct engine_gpu_bench st = {0};
    if (!engine_gpu_init_scene(ctx, mode, dyn_count, &st)) return false;

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        st.step = lp.step;
        engine_redraw();
        engine_step();
    }

    engine_gpu_free_scene(&st);
    return true;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

#define engine_gpu_arg(mode_, dyn_) (((uint64_t) (mode_) << 8) | (uint64_t) (dyn_))

static const struct bench_case engine_cases[] = {
    { .name = "light_cull_50l_500w",   .group = "engine",     .unit = "ns", .run = bench_light_cull_50l_500w },
    { .name = "light_dyn_1",           .group = "engine_gpu", .unit = "ns", .is_gpu = true, .run = bench_engine_gpu, .arg = engine_gpu_arg(engine_gpu_dyn_lights, 1) },
    { .name = "light_dyn_5",           .group = "engine_gpu", .unit = "ns", .is_gpu = true, .run = bench_engine_gpu, .arg = engine_gpu_arg(engine_gpu_dyn_lights, 5) },
    { .name = "light_static_50l_500w", .group = "engine_gpu", .unit = "ns", .is_gpu = true, .run = bench_engine_gpu, .arg = engine_gpu_arg(engine_gpu_static_lights, 0) },
    { .name = "light_heights_250",     .group = "engine_gpu", .unit = "ns", .is_gpu = true, .run = bench_engine_gpu, .arg = engine_gpu_arg(engine_gpu_heights, 0) },
    { .name = "render_quads_10k",      .group = "engine_gpu", .unit = "ns", .is_gpu = true, .run = bench_engine_gpu, .arg = engine_gpu_arg(engine_gpu_quads, 0) },
};

int main(int argc, char *const argv[])
{
    return bench_main("engine", engine_cases, array_len(engine_cases), argc, argv);
}
