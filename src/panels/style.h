/* style.h
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// primitive panel metric structs
// -----------------------------------------------------------------------------

struct panels_drawer_dim
{
    unit w, min_w, max_w;
};

struct panels_modal_dim
{
    struct dim size, min;
};


// -----------------------------------------------------------------------------
// panels style singleton
// -----------------------------------------------------------------------------

struct panels_style
{
    struct
    {
        struct panels_drawer_dim drawer;
        unit lbl_w;
    } map;

    struct
    {
        struct panels_drawer_dim drawer;
        unit lbl_w, levels_h, missing_max_h, tree_min_h;
    } scene;

    struct
    {
        struct panels_drawer_dim drawer;
        unit bm_max_h;
        struct
        {
            struct { unit dx, pad_x; } lane;
            float spine_w, branch_w, saved_stroke_w;
            double cur_r, node_r;
        } graph;
    } history;

    struct
    {
        struct panels_drawer_dim drawer;
        struct { unit base, min, max, sz_w; } tile;
        unit fuzzy_w;
        struct
        {
            unit h, min_h, max_h;
            unit base_reserve, pick_reserve, sec_chrome;
        } filter;
        struct
        {
            unit cap, min_w, min_art, placeholder_px;
            struct { unit art, card_w; } floor;
            struct dim max_pct, art_border;
        } preview;
        struct
        {
            struct panels_modal_dim modal;
            unit kind_w, filter_w, prog_w;
        } libs;
        struct panels_modal_dim tags;
    } assets;

    struct
    {
        struct panels_modal_dim modal;
        unit grid_h, print_h, save_row_h, lbl_w;
    } new_map;

    struct
    {
        struct panels_modal_dim modal;
        unit lbl_w, gen_lbl_w, list_w;
    } prefs;

    struct
    {
        struct panels_modal_dim modal;
        unit lbl_w;
        struct { unit w, min_h; } preview;
    } export;

    struct
    {
        struct panels_drawer_dim drawer;
        struct { unit init, min, max; } palette;
    } showcase;
};

static struct panels_style panels_st;
static void panels_style_init(void);
