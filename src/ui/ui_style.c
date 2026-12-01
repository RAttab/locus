/* ui_style.c
   Rémi Attab (remi.attab@gmail.com), 30 Sep 2022
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

struct ui_style ui_st = { 0 };

void ui_style_init(void)
{
    struct ui_style *s = &ui_st;

    { // rgba
        s->rgba.fg = rgba_white();
        s->rgba.bg = rgba_nil();

        s->rgba.in = rgba_green();
        s->rgba.out = rgba_blue();
        s->rgba.work = rgba_yellow();

        s->rgba.error = rgba_red();
        s->rgba.warn = rgba_yellow();
        s->rgba.info = rgba_white();

        s->rgba.waiting = rgba_blue();
        s->rgba.working = rgba_yellow();

        s->rgba.active = rgba_green();
        s->rgba.disabled = rgba_gray(0x88);
        s->rgba.focus = make_rgba(0x66, 0xCC, 0xFF, 0xFF);

        s->rgba.carret = rgba_gray_a(0xCC, 0xCC);

        s->rgba.index.fg = rgba_gray(0xBB);
        s->rgba.index.bg = rgba_gray_a(0x44, 0x88);

        s->rgba.box.bg = rgba_black();
        s->rgba.box.border = rgba_gray(0x33);

        s->rgba.list.hover = rgba_gray_a(0xFF, 0x22);
        s->rgba.list.selected = rgba_gray_a(0xFF, 0x11);

        s->rgba.link.idle.fg = make_rgba(0x22, 0x22, 0xFF, 0xFF);
        s->rgba.link.idle.bg = s->rgba.bg;
        s->rgba.link.hover.fg = make_rgba(0x00, 0x00, 0xCC, 0xFF);
        s->rgba.link.hover.bg = s->rgba.bg;
        s->rgba.link.pressed.fg = make_rgba(0x00, 0x00, 0x66, 0xFF);
        s->rgba.link.pressed.bg = s->rgba.bg;

        s->rgba.map.sector = make_rgba(0x00, 0x33, 0x00, 0x88);
        s->rgba.map.area = make_rgba(0x00, 0x00, 0x33, 0x88);
        s->rgba.map.active.center = make_rgba(0x88, 0xFF, 0x88, 0x22);
        s->rgba.map.active.edge = make_rgba(0x88, 0xFF, 0x88, 0x77);
        s->rgba.map.active.arcs = 5;
    }

    { // font
        s->font.base = make_font(font_face_ui, 14);
        s->font.bold = make_font(font_face_ui_bold, 14);
        s->font.italic = make_font(font_face_ui_italic, 14);
        s->font.mono = make_font(font_face_mono, 14);
    }

    { // pad
        s->pad.box = make_dim(6, 2);
    }

    { // carret
        s->carret.blink = 300 * sys_msec;
    }

    ui_label_style_default(s);
    ui_button_style_default(s);
    ui_link_style_default(s);
    ui_tooltip_style_default(s);
    ui_scroll_style_default(s);
    ui_input_style_default(s);
    ui_tabs_style_default(s);
    ui_list_style_default(s);
    ui_tree_style_default(s);
    ui_panel_style_default(s);
}
