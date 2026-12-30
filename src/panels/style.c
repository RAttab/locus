/* style.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// panels style initialization
// -----------------------------------------------------------------------------

static void panels_style_init(void)
{
    panels_st = (struct panels_style) {
        .map = {
            .drawer = { .w = 288, .min_w = 244, .max_w = 420 },
            .lbl_w = 76,
        },
        .scene = {
            .drawer = { .w = 260, .min_w = 220, .max_w = 460 },
            .lbl_w = 56,
            .levels_h = 102,
            .missing_max_h = 102,
            .tree_min_h = 72,
        },
        .history = {
            .drawer = { .w = 260, .min_w = 220, .max_w = 440 },
            .bm_max_h = 102,
            .graph = {
                .lane = { .dx = 12, .pad_x = 12 },
                .spine_w = 2.0f,
                .branch_w = 1.5f,
                .saved_stroke_w = 1.5f,
                .cur_r = 4.5,
                .node_r = 3.5,
            },
        },
        .assets = {
            .drawer = { .w = 396, .min_w = 280, .max_w = 640 },
            .tile = { .base = 88, .min = 48, .max = 144, .sz_w = 84 },
            .fuzzy_w = 76,
            .filter = {
                .h = 160,
                .min_h = 72,
                .max_h = 560,
                .base_reserve = 310,
                .pick_reserve = 60,
                .sec_chrome = 52,
            },
            .preview = {
                .cap = 640,
                .min_w = 240,
                .min_art = 96,
                .placeholder_px = 32,
                .floor = { .art = 64, .card_w = 120 },
                .max_pct = { 65, 75 },
                .art_border = { 1, 1 },
            },
            .libs = {
                .modal = { .size = make_dim(680, 560), .min = make_dim(480, 400) },
                .kind_w = 96,
                .filter_w = 200,
                .prog_w = 130,
            },
            .tags = { .size = make_dim(360, 154), .min = make_dim(280, 136) },
        },
        .new_map = {
            .modal = { .size = make_dim(480, 442), .min = make_dim(400, 300) },
            .grid_h = 346,
            .print_h = 442,
            .save_row_h = 34,
            .lbl_w = 104,
        },
        .prefs = {
            .modal = { .size = make_dim(760, 560), .min = make_dim(660, 460) },
            .lbl_w = 104,
            .gen_lbl_w = 128,
            .list_w = 230,
        },
        .export = {
            .modal = { .size = make_dim(850, 700), .min = make_dim(720, 500) },
            .lbl_w = 104,
            .preview = { .w = 344, .min_h = 220 },
        },
        .showcase = {
            .drawer = { .w = 340, .min_w = 240, .max_w = 640 },
            .palette = { .init = 220, .min = 100, .max = 420 },
        },
    };
}
