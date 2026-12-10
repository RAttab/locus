/* ui_capture.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// capture
// -----------------------------------------------------------------------------

static struct
{
    struct ui_widget *widget;
    enum ev_button_code button;
} ui_capture = {0};

void ui_capture_clear(void)
{
    ui_capture = (typeof(ui_capture)) {0};
}

void ui_capture_init(void)
{
    ui_capture_clear();
}

void ui_capture_close(void)
{
    ui_capture_clear();
}

void ui_capture_set(void *elem, enum ev_button_code btn)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));

    ui_capture.widget = w;
    ui_capture.button = btn;
}

void ui_capture_release(void *elem)
{
    if (!elem || ui_capture.widget != elem) return;
    ui_capture_clear();
}

void ui_capture_release_panel(const struct ui_panel *panel)
{
    if (!panel || !ui_capture.widget) return;
    if (ui_capture.widget == &panel->w || ui_capture.widget->panel == panel)
        ui_capture_release(ui_capture.widget);
}

bool ui_capture_is(const void *elem)
{
    return elem && ui_capture.widget == elem;
}

bool ui_capture_any(void)
{
    return ui_capture.widget != nullptr;
}

void *ui_capture_widget(void)
{
    return ui_capture.widget;
}

enum ev_button_code ui_capture_button(void)
{
    return ui_capture.button;
}
