/* io.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"
#include "scenes.h"
#include "map.h"
#include "io.h"


// -----------------------------------------------------------------------------
// serialization benchmarks
// -----------------------------------------------------------------------------

static bool bench_locus_save_load_mem(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct map *m = bench_scene_large_dungeon(ctx->seed);
    struct strbuf sexp = {0};

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        struct io_locus_load_out lout = {0};
        bool ok = io_locus_save_mem(
                m, (struct io_locus_save_opts) { .portable = false }, &sexp, nullptr)
            && io_locus_load_mem(
                str_lit("dungeon.locus"), strbuf_str(&sexp), &lout, nullptr);
        bench_sink_u64(ok ? (sexp.len + (lout.map ? lout.map->next_id_seq : 0U)) : 0U);
        bench_loop_pause(&lp);
        io_locus_load_out_free(&lout);
    }

    strbuf_free(&sexp);
    map_free(m);
    return true;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

static const struct bench_case io_cases[] = {
    { .name = "locus_save_load_mem", .group = "io", .unit = "ns", .run = bench_locus_save_load_mem },
};

int main(int argc, char *const argv[])
{
    return bench_main("io", io_cases, array_len(io_cases), argc, argv);
}
