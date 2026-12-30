/* ui.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"
#include "ui.h"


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

static bool bench_layout_solve_deep(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    engine_test_init(make_rect(0, 0, 1280, 800));
    ui_init();

    struct ui_layout_tree tree = {0};
    ui_layout_tree_init(&tree, nullptr);
    ui_build_deep_tree(&tree);

    constexpr size_t batch = 20;
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        for (size_t b = 0; b < batch; ++b) {
            ui_layout_tree_dirty(&tree);
            ui_layout_solve(&tree, make_rect(0, 0, 400 + (unit) (b * 4U), 780));
        }
        bench_sink_u64(tree.nodes.len);
    }

    ui_layout_tree_free(&tree);
    ui_close();
    engine_test_close();
    return true;
}

static bool bench_tree_walk_5k(const struct bench_ctx *ctx, bench_sample_arr *out)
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
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        arr_clear(&list);
        ui_layout_list_ids(&tree, &list);
        struct ui_widget *fw = ui_layout_find_id(&tree, str_lit("item_63"));
        struct rect r = ui_layout_elem_rect(&tree, str_lit("item_31"));
        bench_sink_u64(list.len + (uint64_t) r.w);
        bench_sink_ptr(fw);
    }

    arr_free(&list);
    ui_layout_tree_free(&tree);
    ui_close();
    engine_test_close();
    return true;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

static const struct bench_case ui_cases[] = {
    { .name = "layout_solve_deep", .group = "ui", .unit = "ns", .run = bench_layout_solve_deep },
    { .name = "tree_walk_5k",      .group = "ui", .unit = "ns", .run = bench_tree_walk_5k },
};

int main(int argc, char *const argv[])
{
    return bench_main("ui", ui_cases, array_len(ui_cases), argc, argv);
}
