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
};

static struct chrome_style chrome_st;
static void chrome_style_init(void);
