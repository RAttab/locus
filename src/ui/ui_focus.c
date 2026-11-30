/* ui_focus.c
   Rémi Attab (remi.attab@gmail.com), 22 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// focus
// -----------------------------------------------------------------------------

static struct
{
    struct ui_panel *panel;
    void *element;
    struct ui_panel *panels;
} ui_focus = {0};


void ui_focus_init(void)
{
    ui_focus = (typeof(ui_focus)) {0};
}

void ui_focus_close(void)
{
    struct ui_panel *p = ui_focus.panels;
    while (p) {
        struct ui_panel *next = p->link.next;
        p->link = (typeof(p->link)) {0};
        p->focus = nullptr;
        p = next;
    }

    ui_focus = (typeof(ui_focus)) {0};
}

void ui_focus_reset(void)
{
    ui_focus.panel = nullptr;
    ui_focus.element = nullptr;
    for (struct ui_panel *p = ui_focus.panels; p; p = p->link.next)
        p->focus = nullptr;
}


struct ui_panel *ui_focus_panel(void)
{
    return ui_focus.panel;
}

void *ui_focus_element(void)
{
    return ui_focus.element;
}


void ui_focus_panel_register(struct ui_panel *panel)
{
    assert(panel);
    assert(!panel->link.prev && !panel->link.next && ui_focus.panels != panel);

    panel->link.prev = nullptr;
    panel->link.next = ui_focus.panels;
    if (ui_focus.panels) ui_focus.panels->link.prev = panel;
    ui_focus.panels = panel;
}

void ui_focus_panel_unregister(struct ui_panel *panel)
{
    assert(panel);

    if (panel->link.prev || ui_focus.panels == panel) {
        if (panel->link.prev) panel->link.prev->link.next = panel->link.next;
        else ui_focus.panels = panel->link.next;

        if (panel->link.next) panel->link.next->link.prev = panel->link.prev;
        panel->link = (typeof(panel->link)) {0};
    }

    panel->focus = nullptr;
    if (ui_focus.panel == panel) {
        ui_focus.panel = nullptr;
        ui_focus.element = nullptr;
    }
}


void ui_focus_acquire(struct ui_panel *panel, void *element)
{
    assert(element);

    if (panel) {
        panel->focus = element;
        if (!panel->visible) return;
        ui_focus.panel = panel;
        ui_focus.element = element;
        return;
    }

    ui_focus.panel = nullptr;
    ui_focus.element = element;
}

void ui_focus_release(struct ui_panel *panel, void *element)
{
    assert(element);

    if (panel && panel->focus == element)
        panel->focus = nullptr;

    if (ui_focus.element == element && ui_focus.panel == panel)
        ui_focus.element = nullptr;
}

void ui_focus_forget(void *element)
{
    if (!element) return;

    for (struct ui_panel *p = ui_focus.panels; p; p = p->link.next)
        if (p->focus == element) p->focus = nullptr;

    if (ui_focus.element == element)
        ui_focus.element = nullptr;
}


void ui_focus_panel_acquire(struct ui_panel *panel)
{
    assert(panel);
    if (!panel->visible) return;

    ui_focus.panel = panel;
    ui_focus.element = panel->focus;
}

void ui_focus_panel_release(struct ui_panel *panel)
{
    assert(panel);
    if (ui_focus.panel != panel) return;

    ui_focus.panel = nullptr;
    ui_focus.element = nullptr;
}
