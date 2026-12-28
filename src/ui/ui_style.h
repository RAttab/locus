/* ui_style.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// metrics, spacing & radii
// -----------------------------------------------------------------------------

constexpr unit ui_ctrl_h       = 26;
constexpr unit ui_row_h        = 24;
constexpr unit ui_bar_h        = 26;
constexpr unit ui_toolbar_h    = 32;
constexpr unit ui_status_h     = 24;
constexpr unit ui_rail_w       = 38;
constexpr unit ui_rail_btn_sz  = 28;
constexpr unit ui_check_box    = 14;
constexpr unit ui_progress_h   = 6;
constexpr unit ui_scroll_w     = 6;
constexpr unit ui_splitter_hit = 6;
constexpr unit ui_splitter_vis = 1;
constexpr unit ui_icon_sm      = 14;
constexpr unit ui_icon_md      = 16;

constexpr float ui_radius_ctrl  = 3.0f;
constexpr float ui_radius_panel = 3.0f;
constexpr float ui_radius_popup = 4.0f;
constexpr float ui_radius_row   = 2.0f;

constexpr unit ui_gap_xs = 2;
constexpr unit ui_gap_sm = 4;
constexpr unit ui_gap_md = 6;
constexpr unit ui_gap_lg = 10;

constexpr struct dim ui_pad_panel = { .w = 8, .h = 8 };
constexpr struct dim ui_pad_ctrl  = { .w = 8, .h = 4 };
constexpr struct dim ui_pad_menu  = { .w = 4, .h = 4 };
constexpr struct dim ui_pad_well  = { .w = 3, .h = 3 };

constexpr sys_ts ui_carret_blink = 500 * sys_msec;


// -----------------------------------------------------------------------------
// widget style structs
// -----------------------------------------------------------------------------

struct ui_label_style
{
    struct font_spec font;
    struct rgba fg, bg, disabled;
    unit icon_px, gap;
};

struct ui_button_state
{
    struct font_spec font;
    struct rgba fg, bg, border;
};

struct ui_button_style
{
    unit height;
    struct dim pad;
    float radius;
    unit icon_px, gap;
    enum ui_align align;
    struct ui_button_state idle, hover, pressed, disabled;
};

struct ui_link_style
{
    struct font_spec font;
    struct { struct rgba fg, bg; } idle, hover, pressed, disabled;
};

struct ui_tooltip_style
{
    struct font_spec font;
    struct rgba fg, bg, border;
    struct dim pad;
    float radius;
};

struct ui_scroll_style
{
    struct rgba bg;
    struct { struct rgba idle, hover; } thumb;
    unit width, min_thumb, pad;
    float radius;
};

struct ui_input_style
{
    unit height;
    struct dim pad;
    float radius;
    struct font_spec font;
    struct rgba fg, placeholder, bg, select;
    struct { struct rgba idle, focus; } border;
    struct { struct rgba fg, bg; } disabled;
    struct { struct rgba fg; sys_ts blink; } carret;
};

struct ui_row_style { struct font_spec font; struct rgba fg, bg; };

struct ui_list_style
{
    struct { unit h; float radius; } row;
    struct dim pad;
    float radius;
    struct rgba bg, border;
    struct ui_row_style idle, hover, selected, selected_hover;
    struct
    {
        struct { unit inset, h; struct rgba color; } line;
        struct { unit w, h; float radius; } cap;
    } drop;
};

struct ui_table_style
{
    struct { unit h; float radius; } row;
    struct dim pad;
    float radius;
    struct font_spec mono_font;
    struct rgba bg, border, sep, fg_muted;
    struct
    {
        unit h;
        struct font_spec font;
        struct rgba bg, hover, fg, active, sort_icon;
    } header;
    struct ui_row_style idle, hover, selected, selected_hover;
};

struct ui_tree_style
{
    struct { unit h; float radius; } row;
    unit indent;
    struct dim pad;
    float radius;
    struct rgba bg, border;
    struct ui_row_style idle, hover, selected, selected_hover;
    struct
    {
        struct { unit inset, h; struct rgba color; } line;
        struct { unit w, h; float radius; } cap;
        struct { struct rgba fill, border; float stroke_w; } into;
    } drop;
};

struct ui_tile_grid_style
{
    unit gap;
    struct dim pad;
    float radius;
    struct font_spec font;
    struct rgba bg, placeholder_fg;
    struct { float w; struct rgba idle, focus; } border;
    struct
    {
        unit sz;
        struct rgba bg, hover, border;
        struct { struct rgba bg, border; } sel;
    } tile;
    struct { unit sz; struct rgba a, b; } checker;
    struct { unit h; struct rgba fg; } label;
    struct { unit sz; struct rgba bg; } badge;
    struct { unit h; struct rgba fg; } progress;
};

struct ui_tabs_style
{
    unit height;
    struct dim pad;
    struct font_spec font, bold;
    struct rgba bg, border, hover, pressed, accent;
    struct { struct rgba base, active; } fg;
};

struct ui_checkbox_style
{
    unit height, box_sz, gap;
    float radius;
    struct font_spec font;
    struct { struct rgba fg, bg, border, check; } unchecked, checked, disabled;
    struct { struct rgba fg, border; } hover;
};

struct ui_sep_style
{
    unit thickness, inset, pad, section_pad;
    struct rgba color;
};

struct ui_section_style
{
    unit height, icon_px, gap;
    struct dim pad;
    float radius;
    struct font_spec font;
    struct { struct rgba fg, bg, icon; } idle, hover, pressed, active, disabled;
};

struct ui_progress_style
{
    unit height;
    float radius;
    float indet_frac;
    sys_ts period;
    struct rgba bg, border, fill;
};

struct ui_splitter_style
{
    unit hit_w, vis_w;
    struct rgba idle, hover, drag;
};

struct ui_slider_style
{
    unit height;
    struct dim pad;
    float radius;
    struct font_spec font;
    struct rgba fg, bg;
    struct { struct font_spec font; struct rgba fg; } unit;
    struct { struct rgba bg, edge; } fill;
    struct { struct rgba idle, hover, focus; } border;
    struct { struct rgba fg, bg, fill; } disabled;
};

struct ui_menu_style
{
    unit icon_px, gap, min_w;
    struct dim pad;
    float radius;
    struct font_spec font, shortcut_font;
    struct rgba bg, border, check;
    struct { unit h; struct dim pad; float radius; struct rgba hover; } row;
    struct { unit h; struct rgba color; } sep;
    struct { struct rgba base, hover, disabled, danger, shortcut, icon; } fg;
};

struct ui_dropdown_style
{
    unit height, icon_px, gap, min_w;
    struct dim pad;
    float radius;
    struct font_spec font;
    struct rgba placeholder;
    struct { struct rgba fg, bg, border, chevron; } idle, hover, open, disabled;
};

struct ui_color_style
{
    unit swatch_sz, gap;
    float radius;
    struct { struct rgba idle, hover, focus; } border;
    struct { unit sz; struct rgba a, b; } checker;
    struct
    {
        struct dim sv, pad;
        unit bar_h;
        float radius;
        struct { unit sz; float radius; } preset;
        struct rgba bg, border;
    } pop;
    struct { struct rgba bg, border; } slot_empty;
    struct { struct rgba outer, inner; } reticle;
};

struct ui_panel_style
{
    struct dim pad;
    unit bar_h;
    float radius;
    struct rgba bg, border;
    struct { struct font_spec font; struct rgba fg, bg, border; } head, focused;
    struct { unit hit_w, vis_w; struct rgba hover, drag; } resize;
};

struct ui_modal_style
{
    struct ui_panel_style panel;
    struct dim default_size;
    struct dim min_size;
    unit max_margin;
};

struct ui_dialog_style
{
    struct dim confirm_size;
    unit body_gap, btn_gap;
};

struct ui_file_dialog_style
{
    struct dim default_size;
    struct dim wide_size;
    struct dim min_size;
    struct { unit w, min, max; } places;
    unit preview_w;
    unit art_max_sz;
    unit badge_pad_y;
    unit row_h;
    unit gap, bar_gap;
};


// -----------------------------------------------------------------------------
// style singleton
// -----------------------------------------------------------------------------

extern struct ui_style
{
    struct
    {
        struct rgba canvas, well, panel, header;
        struct { struct rgba base, hover, pressed, disabled; } ctrl;
        struct rgba backdrop;
    } bg;
    
    struct { struct rgba base, strong, muted, disabled, inverse; } fg;
    struct { struct rgba subtle, base, strong, focus; } border;
    struct { struct rgba fg, bg, border, wash; } accent;
    struct { struct rgba bg, hover; } select;
    struct { struct rgba bg, hover, border; } primary;
    struct { struct rgba ok, warn, error; } status;
    struct { struct rgba fg, bg, hover; struct { struct rgba base, muted; } border; } pick;
    struct { struct rgba bg, border; } warn;
    struct { struct rgba bg, border; } danger;

    struct { struct font_spec base, bold, small, header, caption, mono, mono_sm; } font; // style: flat

    struct // style: flat
    {
        struct ui_label_style base, bold, muted, small, header, caption;
        struct ui_label_style mono, mono_sm;
        struct ui_label_style ok, warn, error, pick;
    } label;
    
    struct { struct ui_button_style base, primary, ghost, danger, active, toolbar, bare, rail; } button;
    struct { struct ui_input_style base, mono; } input;

    struct ui_link_style link;
    struct ui_tooltip_style tooltip;
    struct ui_scroll_style scroll;
    struct ui_list_style list;
    struct ui_table_style table;
    struct ui_tree_style tree;
    struct { struct ui_tile_grid_style base, pick; } tile_grid;
    struct ui_tabs_style tabs;
    struct ui_checkbox_style checkbox;
    struct ui_sep_style sep;
    struct ui_section_style section;
    struct ui_progress_style progress;
    struct ui_splitter_style splitter;
    struct ui_slider_style slider;
    struct ui_menu_style menu;
    struct ui_dropdown_style dropdown;
    struct ui_color_style color;
    struct { struct ui_panel_style docked, docked_pick, framed, menu; } panel;
    struct ui_modal_style modal;
    struct ui_dialog_style dialog;
    struct ui_file_dialog_style file_dialog;

} ui_st;

void ui_style_init(void);
