/* assets.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"
#include "scenes.h"
#include "assets.h"


// -----------------------------------------------------------------------------
// assets catalog benchmarks
// -----------------------------------------------------------------------------

static bool bench_idx_open_50k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 50000;
    locus_cleanup(strbuf_free) struct strbuf blob = {0};
    if (!bench_build_synthetic_assets_idx(ctx->seed, count, &blob)) return false;

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        struct assets_catalog cat = {0};
        bool ok = assets_idx_open_mem(blob.str, blob.len, &cat);
        bench_sink_u64(ok ? cat.entries.len : 0U);
        bench_loop_pause(&lp);
        assets_catalog_free(&cat);
        if (!ok) return false;
    }
    return true;
}

struct bench_assets_50k
{
    struct strbuf blob;
    struct assets_catalog cat;
    struct assets_cfg cfg;
};

static void bench_assets_50k_free(struct bench_assets_50k *a)
{
    assets_cfg_free(&a->cfg);
    assets_catalog_free(&a->cat);
    strbuf_free(&a->blob);
}

static bool bench_assets_50k_init(uint64_t seed, struct bench_assets_50k *out)
{
    if (!bench_build_synthetic_assets_idx(seed, 50000, &out->blob)) return false;
    if (!assets_idx_open_mem(out->blob.str, out->blob.len, &out->cat)) return false;
    assets_cfg_init(&out->cfg, str_nil());
    return true;
}

static bool bench_query_fuzzy_50k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    locus_cleanup(bench_assets_50k_free) struct bench_assets_50k a = {0};
    if (!bench_assets_50k_init(ctx->seed, &a)) return false;

    static const char *const terms[] = {
        "ancient pilar",
        "stone torhc -broken",
        "gilded brazir",
        "mossy flagstone",
    };

    struct assets_query_res res = {0};
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        uint64_t hits = 0;
        for (size_t q = 0; q < array_len(terms); ++q) {
            struct assets_query_opts opts = {
                .text = make_str_cstr(terms[q]),
                .fuzzy_threshold = 0.65f,
            };
            assets_catalog_query(&a.cat, &a.cfg, opts, &res);
            hits += res.ids.len;
        }
        bench_sink_u64(hits);
    }

    assets_query_res_free(&res);
    return true;
}

static bool bench_query_tag_csr_50k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    locus_cleanup(bench_assets_50k_free) struct bench_assets_50k a = {0};
    if (!bench_assets_50k_init(ctx->seed, &a)) return false;

    static const struct str tag_sets[][3] = {
        { str_lit("stone"), str_lit("dungeon"), str_lit("ruin") },
        { str_lit("wood"),  str_lit("tavern"),  str_lit("chair") },
        { str_lit("metal"), str_lit("torch"),   str_lit("glow") },
    };

    struct assets_query_res res = {0};
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        uint64_t hits = 0;
        for (size_t s = 0; s < array_len(tag_sets); ++s) {
            struct assets_query_opts opts = {
                .tags = tag_sets[s],
                .tags_len = 3,
                .pack_id = str_lit("pack_00"),
            };
            assets_catalog_query(&a.cat, &a.cfg, opts, &res);
            hits += res.ids.len;
        }
        bench_sink_u64(hits);
    }

    assets_query_res_free(&res);
    return true;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

static const struct bench_case assets_cases[] = {
    { .name = "idx_open_50k",      .group = "assets", .unit = "ns", .run = bench_idx_open_50k },
    { .name = "query_fuzzy_50k",   .group = "assets", .unit = "ns", .run = bench_query_fuzzy_50k },
    { .name = "query_tag_csr_50k", .group = "assets", .unit = "ns", .run = bench_query_tag_csr_50k },
};

int main(int argc, char *const argv[])
{
    return bench_main("assets", assets_cases, array_len(assets_cases), argc, argv);
}
