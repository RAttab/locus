/* cpu_assets_ui.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"
#include "scenes.h"
#include "assets.h"
#include "ui.h"


// -----------------------------------------------------------------------------
// assets catalog benchmarks
// -----------------------------------------------------------------------------

static bool bench_assets_idx_open_50k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 50000;
    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    if (!bench_build_synthetic_assets_idx(ctx->seed, count, &blob)) return false;

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        struct assets_catalog cat = {0};
        if (!assets_idx_open_mem(blob.str, blob.len, &cat)) return false;
        bench_sink_u64(cat.entries.len);
        assets_catalog_free(&cat);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        struct assets_catalog cat = {0};
        sys_ts t0 = sys_now();
        bool ok = assets_idx_open_mem(blob.str, blob.len, &cat);
        sys_ts t1 = sys_now();
        bench_sink_u64(ok ? cat.entries.len : 0U);
        assets_catalog_free(&cat);
        if (!ok) return false;

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);
    return true;
}

static bool bench_assets_query_fuzzy_50k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 50000;
    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    if (!bench_build_synthetic_assets_idx(ctx->seed, count, &blob)) return false;

    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    if (!assets_idx_open_mem(blob.str, blob.len, &cat)) return false;

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_nil());

    static const char *const terms[] = {
        "ancient pilar",
        "stone torhc -broken",
        "gilded brazir",
        "mossy flagstone",
    };

    struct assets_query_res res = {0};
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        struct assets_query_opts opts = {
            .text = make_str_cstr(terms[w % array_len(terms)]),
            .fuzzy_threshold = 0.65f,
        };
        assets_catalog_query(&cat, &cfg, opts, &res);
        bench_sink_u64(res.ids.len);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        uint64_t hits = 0;
        sys_ts t0 = sys_now();
        for (size_t q = 0; q < array_len(terms); ++q) {
            struct assets_query_opts opts = {
                .text = make_str_cstr(terms[q]),
                .fuzzy_threshold = 0.65f,
            };
            assets_catalog_query(&cat, &cfg, opts, &res);
            hits += res.ids.len;
        }
        sys_ts t1 = sys_now();
        bench_sink_u64(hits);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    assets_query_res_free(&res);
    return true;
}

static bool bench_assets_query_tag_csr_50k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 50000;
    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    if (!bench_build_synthetic_assets_idx(ctx->seed, count, &blob)) return false;

    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    if (!assets_idx_open_mem(blob.str, blob.len, &cat)) return false;

    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_nil());

    static const struct str tag_sets[][3] = {
        { str_lit("stone"), str_lit("dungeon"), str_lit("ruin") },
        { str_lit("wood"),  str_lit("tavern"),  str_lit("chair") },
        { str_lit("metal"), str_lit("torch"),   str_lit("glow") },
    };

    struct assets_query_res res = {0};
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        struct assets_query_opts opts = {
            .text = str_lit("#stone @pack_00"),
            .tags = tag_sets[0],
            .tags_len = 3,
        };
        assets_catalog_query(&cat, &cfg, opts, &res);
        bench_sink_u64(res.ids.len);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        uint64_t hits = 0;
        sys_ts t0 = sys_now();
        for (size_t s = 0; s < array_len(tag_sets); ++s) {
            struct assets_query_opts opts = {
                .tags = tag_sets[s],
                .tags_len = 3,
                .pack_id = str_lit("pack_00"),
            };
            assets_catalog_query(&cat, &cfg, opts, &res);
            hits += res.ids.len;
        }
        sys_ts t1 = sys_now();
        bench_sink_u64(hits);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    assets_query_res_free(&res);
    return true;
}


// -----------------------------------------------------------------------------
// ui layout benchmarks
// -----------------------------------------------------------------------------

static void ui_build_deep_tree(struct ui_layout_tree *tree)
{
    ui_layout_build_tree(tree) {
        ui_col(.gap = 4, .w = ui_grow(1), .h = ui_grow(1)) {
            for (size_t g = 0; g < 16; ++g) {
                ui_col(.gap = 2, .w = ui_grow(1), .pad = make_dim(4, 4)) {
                    ui_row(.gap = 4, .w = ui_grow(1)) {
                        ui_text("Group Header", .id = "hdr");
                        ui_spacer();
                        ui_text("meta", .id = "meta");
                    }
                    ui_grid(4, .gap = 4, .w = ui_grow(1),
                            .cols = { ui_grow(1), ui_grow(1), ui_grow(1), ui_grow(1) })
                    {
                        for (size_t c = 0; c < 12; ++c) {
                            ui_col(.gap = 2, .w = ui_grow(1)) {
                                ui_row(.gap = 2, .w = ui_grow(1)) {
                                    ui_text("lbl", .id = "cell_lbl");
                                    ui_spacer();
                                    ui_text("val", .id = "cell_val");
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

static bool bench_ui_layout_solve_deep(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    engine_test_init(make_rect(0, 0, 1280, 800));
    ui_init();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);
    ui_build_deep_tree(&tree);

    constexpr size_t batch = 20;
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        ui_layout_tree_dirty(&tree);
        ui_layout_solve(&tree, make_rect(0, 0, 420, 780));
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        for (size_t b = 0; b < batch; ++b) {
            ui_layout_tree_dirty(&tree);
            ui_layout_solve(&tree, make_rect(0, 0, 400 + (unit) (b * 4U), 780));
        }
        sys_ts t1 = sys_now();
        bench_sink_u64(tree.nodes.len);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    ui_layout_tree_free(&tree);
    ui_close();
    engine_test_close();
    return true;
}

static bool bench_ui_tree_walk_5k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    engine_test_init(make_rect(0, 0, 1280, 800));
    ui_init();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);

    char ids[64][24] = {0};
    for (size_t i = 0; i < 64; ++i)
        snprintf(ids[i], sizeof(ids[i]), "item_%02zu", i);

    ui_layout_build_tree(&tree) {
        ui_col(.gap = 2, .w = ui_grow(1), .h = ui_grow(1)) {
            for (size_t g = 0; g < 100; ++g) {
                ui_row(.gap = 2, .w = ui_grow(1)) {
                    for (size_t k = 0; k < 49; ++k)
                        ui_text("x", .id = ids[(g + k) % 64U]);
                }
            }
        }
    }
    ui_layout_solve(&tree, make_rect(0, 0, 600, 800));

    ui_id_arr list = {0};
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        arr_clear(&list);
        ui_layout_list_ids(&tree, &list);
        struct rect r = ui_layout_elem_rect(&tree, str_lit("item_63"));
        bench_sink_u64(list.len + (uint64_t) r.w);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        arr_clear(&list);
        ui_layout_list_ids(&tree, &list);
        struct ui_widget *fw = ui_layout_find_id(&tree, str_lit("item_63"));
        struct rect r = ui_layout_elem_rect(&tree, str_lit("item_31"));
        sys_ts t1 = sys_now();
        bench_sink_u64(list.len + (uint64_t) r.w);
        bench_sink_ptr(fw);

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    arr_free(&list);
    ui_layout_tree_free(&tree);
    ui_close();
    engine_test_close();
    return true;
}


// -----------------------------------------------------------------------------
// render_light cpu culling benchmark (non-GL)
// -----------------------------------------------------------------------------

static bool bench_light_cull_50l_500w(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t wall_n = 500;
    constexpr size_t light_n = 50;
    struct rng rng = make_rng(ctx->seed ^ 0x8888ULL);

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

    arr(struct render_light_wall) walls = {0};
    arr_reserve(&walls, wall_n);
    for (size_t i = 0; i < wall_n; ++i) {
        double ax = rng_f64(&rng) * 48.0;
        double ay = rng_f64(&rng) * 30.0;
        double ang = rng_f64(&rng) * 2.0 * M_PI;
        double len = 0.5 + rng_f64(&rng) * 2.5;
        arr_push(&walls, ((struct render_light_wall) {
            .a = make_pt(ax, ay),
            .b = make_pt(ax + len * cos(ang), ay + len * sin(ang)),
            .height = INFINITY,
            .opacity = 1.0f,
        }));
    }

    arr(struct render_light_src) srcs = {0};
    arr_reserve(&srcs, light_n);
    for (size_t i = 0; i < light_n; ++i) {
        arr_push(&srcs, ((struct render_light_src) {
            .pos = make_pt(rng_f64(&rng) * 48.0, rng_f64(&rng) * 30.0),
            .z = 1.8f,
            .radius = 4.5f + (float) rng_f64(&rng) * 3.5f,
            .source_radius = 0.35f,
            .center = make_rgba(255, 200, 120, 255),
            .intensity = 1.2f,
        }));
    }

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        render_light_walls_clear(rl);
        for (size_t i = 0; i < wall_n; ++i)
            render_light_wall(rl, walls.v[i]);
        render_light_srcs_clear(rl);
        for (size_t i = 0; i < light_n - 5U; ++i)
            render_light_add(rl, srcs.v[i]);
        render_light_dyn_clear(rl);
        for (size_t i = light_n - 5U; i < light_n; ++i)
            render_light_dyn_add(rl, srcs.v[i]);
        render_light_solve(rl);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        render_light_walls_clear(rl);
        for (size_t i = 0; i < wall_n; ++i)
            render_light_wall(rl, walls.v[i]);
        render_light_srcs_clear(rl);
        for (size_t i = 0; i < light_n - 5U; ++i)
            render_light_add(rl, srcs.v[i]);
        render_light_dyn_clear(rl);
        for (size_t i = light_n - 5U; i < light_n; ++i)
            render_light_dyn_add(rl, srcs.v[i]);
        render_light_solve(rl);
        sys_ts t1 = sys_now();
        bench_sink_u64(render_light_tex(rl));

        double dt = (double) (t1 - t0);
        arr_push(out, ((struct bench_sample) { .value_ns = dt, .cpu_ns = dt }));
    }
    bench_perf_disable(ctx);

    arr_free(&srcs);
    arr_free(&walls);
    render_light_free(rl);
    return true;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

static const struct bench_case cpu_assets_ui_cases[] = {
    { "assets_idx_open_50k",    "assets_ui", "ns", false, bench_assets_idx_open_50k },
    { "assets_query_fuzzy_50k", "assets_ui", "ns", false, bench_assets_query_fuzzy_50k },
    { "assets_query_tag_csr_50k","assets_ui","ns", false, bench_assets_query_tag_csr_50k },
    { "ui_layout_solve_deep",   "assets_ui", "ns", false, bench_ui_layout_solve_deep },
    { "ui_tree_walk_5k",        "assets_ui", "ns", false, bench_ui_tree_walk_5k },
    { "light_cull_50l_500w",    "assets_ui", "ns", false, bench_light_cull_50l_500w },
};

int main(int argc, char *const argv[])
{
    return bench_main("cpu_assets_ui", cpu_assets_ui_cases, array_len(cpu_assets_ui_cases), argc, argv);
}
