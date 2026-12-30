/* utils.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"
#include "scenes.h"
#include "io.h"


// -----------------------------------------------------------------------------
// avlx instantiation
// -----------------------------------------------------------------------------

static inline int bench_avl_cmp(const uint64_t *a, const uint64_t *b, void *)
{
    if (*a < *b) return -1;
    if (*a > *b) return 1;
    return 0;
}

#define avlx_name bench_avl
#define avlx_type uint64_t
#define avlx_ctx  void *
#define avlx_cmp  bench_avl_cmp
#include "utils/avlx.h"


// -----------------------------------------------------------------------------
// containers
// -----------------------------------------------------------------------------

static bool bench_htable_churn_50k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 50000;
    struct rng rng = make_rng(ctx->seed ^ 0x1010ULL);
    arr(uint64_t) keys = {0};
    arr_reserve(&keys, count);
    for (size_t i = 0; i < count; ++i)
        arr_push(&keys, rng_step(&rng) | 1ULL);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        struct htable ht = {0};
        uint64_t acc = 0;
        for (size_t i = 0; i < count; ++i)
            (void) htable_put(&ht, keys.v[i], i + 1U);
        for (size_t i = 0; i < count; ++i) {
            struct htable_ret r = htable_get(&ht, keys.v[i]);
            if (r.ok) acc += r.value;
        }
        for (size_t i = 0; i < count; ++i) {
            struct htable_ret r = htable_get(&ht, keys.v[i] ^ 0x55AA55AA55AAULL);
            if (r.ok) acc += r.value;
        }
        for (size_t i = 0; i < count / 5U; ++i)
            (void) htable_del(&ht, keys.v[i * 5U]);
        bench_sink_u64(acc + ht.len);
        bench_loop_pause(&lp);
        htable_free(&ht);
    }

    arr_free(&keys);
    return true;
}

static bool bench_hset_ops_20k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 20000;
    struct rng rng = make_rng(ctx->seed ^ 0x2020ULL);
    arr(uint64_t) keys_a = {0};
    arr(uint64_t) keys_b = {0};
    arr_reserve(&keys_a, count);
    arr_reserve(&keys_b, count);
    for (size_t i = 0; i < count; ++i) {
        uint64_t ka = rng_step(&rng) | 1ULL;
        arr_push(&keys_a, ka);
        arr_push(&keys_b, (i & 1U) ? ka : (rng_step(&rng) | 1ULL));
    }

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        struct hset *a = hset_alloc(count);
        struct hset *b = hset_alloc(count);
        for (size_t i = 0; i < count; ++i) {
            a = hset_put(a, keys_a.v[i]);
            b = hset_put(b, keys_b.v[i]);
        }
        struct hset *u = hset_union(a, b);
        struct hset *inter = hset_intersect(a, b);
        struct hset *diff = hset_diff(a, b);
        bench_sink_u64(u->len + inter->len + diff->len);
        bench_loop_pause(&lp);
        hset_free(diff);
        hset_free(inter);
        hset_free(u);
        hset_free(b);
        hset_free(a);
    }

    arr_free(&keys_b);
    arr_free(&keys_a);
    return true;
}

static bool bench_avlx_churn_20k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 20000;
    struct rng rng = make_rng(ctx->seed ^ 0x3030ULL);
    arr(uint64_t) keys = {0};
    arr(uint32_t) handles = {0};
    arr_reserve(&keys, count);
    arr_resize(&handles, count);
    for (size_t i = 0; i < count; ++i)
        arr_push(&keys, rng_step(&rng));

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        struct bench_avl t = {0};
        uint64_t acc = 0;
        for (size_t i = 0; i < count; ++i)
            handles.v[i] = bench_avl_insert(&t, keys.v[i], nullptr);
        for (size_t i = 0; i < count; ++i) {
            uint32_t u = bench_avl_lower_bound(&t, &keys.v[i], nullptr);
            if (u) acc += *bench_avl_cval(&t, u);
        }
        for (size_t i = 0; i < count; i += 2U)
            bench_avl_erase(&t, handles.v[i]);
        bench_sink_u64(acc + t.len);
        bench_loop_pause(&lp);
        bench_avl_free(&t);
    }

    arr_free(&handles);
    arr_free(&keys);
    return true;
}


// -----------------------------------------------------------------------------
// s-expression, json, strings, base64 & image codecs
// -----------------------------------------------------------------------------

static bool bench_sexp_tokenize_locus(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct map *m = bench_scene_large_dungeon(ctx->seed);
    locus_cleanup(strbuf_free) struct strbuf sexp = {0};
    bool saved = io_locus_save_mem(
            m, (struct io_locus_save_opts) { .portable = false }, &sexp, nullptr);
    map_free(m);
    if (!saved) return false;

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        struct tokenizer tok = {0};
        token_init(&tok, "dungeon.locus", sexp.str, sexp.len);
        struct token t = {0};
        uint64_t count = 0;
        while (token_next(&tok, &t) && t.type != token_nil)
            count += (uint64_t) t.type;
        bench_sink_u64(count);
    }
    return true;
}

static bool bench_sexp_write_f64_50k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 50000;
    struct rng rng = make_rng(ctx->seed ^ 0x4040ULL);
    arr(double) vals = {0};
    arr_reserve(&vals, count);
    for (size_t i = 0; i < count; ++i)
        arr_push(&vals, (rng_f64(&rng) - 0.5) * 1000.0);

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        strbuf_clear(&buf);
        struct config cfg = {0};
        struct writer *w = config_write_mem(&cfg, &buf);
        writer_open_form(w, "pts");
        for (size_t i = 0; i < count; i += 2U) {
            writer_open(w);
            writer_f64(w, vals.v[i]);
            writer_f64(w, vals.v[i + 1U]);
            writer_close(w);
        }
        writer_close_nl(w);
        bool ok = config_commit(&cfg);
        config_close(&cfg);
        bench_sink_u64(ok ? buf.len : 0U);
    }

    arr_free(&vals);
    return true;
}

static void utils_build_json_payload(struct strbuf *out)
{
    struct json_writer jw = {0};
    json_writer_init(&jw, out, false);
    json_w_obj_open(&jw);
    json_w_field_u64(&jw, "version", 3);
    json_w_field_arr_open(&jw, "objects");
    for (size_t i = 0; i < 1500; ++i) {
        json_w_obj_open(&jw);
        json_w_field_u64(&jw, "id", i + 1U);
        json_w_field_cstr(&jw, "uri", "dd:locus.studio/textures/objects/wooden_table.png");
        json_w_field_f64(&jw, "x", (double) (i % 60U) * 1.25 + 0.125);
        json_w_field_f64(&jw, "y", (double) (i / 60U) * 1.50 + 0.25);
        json_w_field_f64(&jw, "rot", (double) (i % 36U) * 0.1745329);
        json_w_field_bool(&jw, "shadow", (i % 3U) != 0U);
        json_w_obj_close(&jw);
    }
    json_w_arr_close(&jw);
    json_w_obj_close(&jw);
}

static bool bench_json_parse_write_large(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    locus_cleanup(strbuf_free) struct strbuf src = {0};
    utils_build_json_payload(&src);
    locus_cleanup(strbuf_free) struct strbuf dst = {0};

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        struct json_doc doc = {0};
        bool ok = json_parse(strbuf_str(&src), &doc);
        strbuf_clear(&dst);
        if (ok) json_write(&doc, json_root(&doc), &dst);
        bench_sink_u64(ok ? (doc.nodes.len + dst.len) : 0U);
        bench_loop_pause(&lp);
        json_free(&doc);
        if (!ok) return false;
    }
    return true;
}

static bool bench_str_fuzzy_osa_50k(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t count = 50000;
    static const char *const adjs[] = {
        "ancient", "mossy", "gilded", "broken", "weathered", "ornate", "iron", "stone",
    };
    static const char *const nouns[] = {
        "pillar", "brazier", "torch", "flagstone", "table", "archway", "lantern", "statue",
    };

    struct rng rng = make_rng(ctx->seed ^ 0x5050ULL);
    locus_cleanup(strbuf_free) struct strbuf pool = {0};
    arr(uint32_t) offs = {0};
    arr(uint32_t) lens = {0};
    arr_reserve(&offs, count);
    arr_reserve(&lens, count);

    for (size_t i = 0; i < count; ++i) {
        uint32_t off = (uint32_t) pool.len;
        const char *adj = adjs[rng_uni(&rng, 0, array_len(adjs))];
        const char *noun = nouns[rng_uni(&rng, 0, array_len(nouns))];
        strbuf_fmt(&pool, "%s_%s_%02zu", adj, noun, i % 100U);
        arr_push(&offs, off);
        arr_push(&lens, (uint32_t) (pool.len - off));
    }

    struct str query = str_lit("ancient_pilar");
    uint64_t qmask = str_alnum_mask_ci(query);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        uint64_t acc = 0;
        for (size_t i = 0; i < count; ++i) {
            struct str cand = make_str(pool.str + offs.v[i], lens.v[i]);
            uint64_t cmask = str_alnum_mask_ci(cand);
            if (u64_pop(qmask & ~cmask) <= 2U)
                acc += str_osa_dist_ci(query, cand, 3U);
            acc += str_hash_ci(cand) & 1ULL;
        }
        bench_sink_u64(acc);
    }

    arr_free(&lens);
    arr_free(&offs);
    return true;
}

static bool bench_b64_codec_1m(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t raw_len = 1024U * 1024U;
    u8_arr raw = {0};
    arr_resize(&raw, raw_len);
    struct rng rng = make_rng(ctx->seed ^ 0x6060ULL);
    for (size_t i = 0; i < raw_len; ++i)
        raw.v[i] = (uint8_t) rng_step(&rng);

    locus_cleanup(strbuf_free) struct strbuf enc = {0};
    u8_arr dec = {0};
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        b64_encode(raw.v, raw.len, &enc);
        bool ok = b64_decode(strbuf_str(&enc), &dec);
        bench_sink_u64(ok ? (enc.len + dec.len) : 0U);
        if (!ok) {
            arr_free(&dec);
            arr_free(&raw);
            return false;
        }
    }

    arr_free(&dec);
    arr_free(&raw);
    return true;
}

static bool bench_image_downscale_webp(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr uint32_t dim = 512;
    struct image src = image_new(dim, dim);
    for (uint32_t y = 0; y < dim; ++y) {
        for (uint32_t x = 0; x < dim; ++x) {
            uint8_t r = (uint8_t) ((x * 255U) / dim);
            uint8_t g = (uint8_t) ((y * 255U) / dim);
            uint8_t b = (uint8_t) (((x ^ y) * 3U) & 255U);
            uint8_t a = ((x - 256U) * (x - 256U) + (y - 256U) * (y - 256U) < 220U * 220U)
                ? 255U : 0U;
            *image_at(&src, x, y) = make_rgba(r, g, b, a);
        }
    }

    struct image_buf webp = image_encode(&src, (struct image_opts) {
        .format = image_format_webp,
        .quality = 85,
    });
    image_free(&src);
    if (!webp.data || !webp.len) return false;

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        struct image dec = image_decode(webp.data, webp.len);
        struct image thumb = image_downscale(&dec, 128, 128);
        bench_sink_u64((uint64_t) thumb.w * (uint64_t) thumb.h);
        bench_loop_pause(&lp);
        image_free(&thumb);
        image_free(&dec);
    }

    image_buf_free(&webp);
    return true;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

static const struct bench_case utils_cases[] = {
    { .name = "htable_churn_50k",      .group = "utils", .unit = "ns", .run = bench_htable_churn_50k },
    { .name = "hset_ops_20k",          .group = "utils", .unit = "ns", .run = bench_hset_ops_20k },
    { .name = "avlx_churn_20k",        .group = "utils", .unit = "ns", .run = bench_avlx_churn_20k },
    { .name = "sexp_tokenize_locus",   .group = "utils", .unit = "ns", .run = bench_sexp_tokenize_locus },
    { .name = "sexp_write_f64_50k",    .group = "utils", .unit = "ns", .run = bench_sexp_write_f64_50k },
    { .name = "json_parse_write_large",.group = "utils", .unit = "ns", .run = bench_json_parse_write_large },
    { .name = "str_fuzzy_osa_50k",     .group = "utils", .unit = "ns", .run = bench_str_fuzzy_osa_50k },
    { .name = "b64_codec_1m",          .group = "utils", .unit = "ns", .run = bench_b64_codec_1m },
    { .name = "image_downscale_webp",  .group = "utils", .unit = "ns", .run = bench_image_downscale_webp },
};

int main(int argc, char *const argv[])
{
    return bench_main("utils", utils_cases, array_len(utils_cases), argc, argv);
}
