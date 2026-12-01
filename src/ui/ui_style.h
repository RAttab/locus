/* ui_style.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

extern struct ui_style
{
    struct
    {
        struct rgba fg, bg;
        struct rgba in, out, work;
        struct rgba error, warn, info;
        struct rgba waiting, working;
        struct rgba active, disabled, focus;
        struct rgba carret;
        struct { struct rgba fg, bg; } index;
        struct { struct rgba bg, border, hover; } box;
        struct { struct rgba hover, selected; } list;
        struct { struct { struct rgba fg, bg; } idle, hover, pressed; } link;

        struct {
            struct rgba sector, area;
            struct { struct rgba center, edge; size_t arcs; } active;
        } map;

    } rgba;

    struct { struct font_spec base, bold, italic, mono; } font;
    struct { struct dim box; } pad;
    struct { sys_ts blink; } carret;

    struct
    {
        struct ui_label_style base, bold;
        struct ui_label_style index;
        struct ui_label_style in, out, work;
        struct ui_label_style active, waiting, error;
        struct ui_label_style required;
    } label;

    struct
    {
        struct ui_button_style base;
        struct ui_button_style line;
        struct { struct ui_button_style close, open; } list;
    } button;

    struct { struct ui_input_style base, line; } input;

    struct ui_link_style link;
    struct ui_tooltip_style tooltip;
    struct ui_scroll_style scroll;
    struct ui_list_style list;
    struct ui_tree_style tree;
    struct ui_tabs_style tabs;
    struct ui_panel_style panel;

} ui_st;

void ui_style_init(void);
