/* ui.c
   Rémi Attab (remi.attab@gmail.com), 10 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

void ui_init(void)
{
    ui_panel_ev_reset();
    ui_style_init();
    ui_scope_init();
    ui_cmd_init();
    ui_focus_init();
    ui_clipboard_init();
    ui_tooltip_init();
    ui_overlay_init();
    ui_capture_init();
    ui_menu_init();
    ui_color_init();
}

void ui_close(void)
{
    ui_color_close();
    ui_menu_close();
    ui_capture_close();
    ui_overlay_close();
    ui_tooltip_close();
    ui_clipboard_close();
    ui_focus_close();
    ui_cmd_close();
    ui_scope_close();
    ui_layout_close();
    ui_panel_ev_reset();
}
