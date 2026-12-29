/* style.h
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// chrome style singleton
// -----------------------------------------------------------------------------

struct chrome_hint_palette
{
    struct { struct rgba bg, border; } cap;
    struct { struct rgba key, conn, action; } fg;
};

struct chrome_style
{
    struct
    {
        unit default_w;
    } drawer;

    struct
    {
        unit w;
        struct { unit base, min; } btn;
        unit compact_h;
        unit menu_w;
    } rail;

    struct
    {
        unit h;
        struct { unit h, tog_w; } btn;
        unit zoom_menu_w;
        struct { unit min_w, max_w, max_h; } pop;
        struct
        {
            unit h, pad_x, mouse_px;
            struct { unit pad, px; } icon;
        } keycap;
        struct { unit tok, alt, act, item; } gap;
        struct { struct chrome_hint_palette base, pick; } hint;
    } status;

    struct
    {
        unit h, thumb, pad, min_w, checker_sz;
    } asset_slot;

    struct
    {
        struct { struct dim size, min; } modal;
    } shortcuts;

    struct
    {
        struct { unit compact, expanded; } w;
        unit margin, pad, btn_sz, row_h;
        struct { unit sz; float radius; } swatch;
        struct { unit h; struct rgba bg; } hdr;
        struct { unit compact_h, expanded_h, meta_h, pad; } hist;
        struct rgba bg, well_bg, border, bar_dim;
        struct { struct rgba ms8, ms16; unit dash, gap; } guide;
        struct
        {
            unit col_w;
            struct rgba col[engine_perf_stage_len];
        } stage;
        struct
        {
            unit h, pct_w, sz_w;
            struct rgba col[engine_vram_len];
        } vram;
    } perf_hud;
};

static struct chrome_style chrome_st;
static void chrome_style_init(void);
