/* ui_focus.c
   Rémi Attab (remi.attab@gmail.com), 22 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// focus
// -----------------------------------------------------------------------------

static struct
{
    struct ui_panel *panels;
    struct ui_panel *panel;
    struct ui_widget *element;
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

bool ui_focus_cycle(struct ui_panel *panel, bool reverse)
{
    assert(panel && ui_widget_valid(&panel->w));
    if (!panel->visible) return false;
    if (panel->layout.root == ui_node_nil || !panel->layout.nodes.len) return false;

    struct ui_widget *cur = (ui_focus.panel == panel) ? ui_focus.element : nullptr;
    struct ui_widget *next = nullptr;
    if (ui_layout_focus_cycle(&panel->layout, cur, reverse, &next)) {
        ui_focus_acquire(panel, next);
        return true;
    }
    if (cur && !ui_widget_active(cur)) ui_focus_clear(cur);
    return false;
}

void ui_focus_panel_register(struct ui_panel *panel)
{
    assert(panel && ui_widget_valid(&panel->w));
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

static bool ui_focus_layout_has(
        const struct ui_layout_tree *tree, ui_node ix, const struct ui_widget *elem)
{
    if (ix == ui_node_nil) return false;
    assert(ix < tree->nodes.len);
    const struct ui_node *n = &tree->nodes.v[ix];
    if (n->kind == ui_node_item && n->ref.widget == elem) return true;
    if (n->ref.scroll && &n->ref.scroll->w == elem) return true;

    ui_node_foreach_child(tree, n, c)
        if (ui_focus_layout_has(tree, c, elem)) return true;

    return false;
}

bool ui_focus_panel_exists(const struct ui_panel *panel)
{
    if (!panel) return false;
    for (const struct ui_panel *p = ui_focus.panels; p; p = p->link.next)
        if (p == panel) return true;
    return false;
}

bool ui_focus_elem_exists(const struct ui_panel *panel, const struct ui_widget *elem)
{
    if (!panel || !elem) return false;
    if (!ui_focus_panel_exists(panel)) return false;

    return ui_focus_layout_has(&panel->layout, panel->layout.root, elem);
}

void ui_focus_acquire(struct ui_panel *panel, void *elem)
{
    struct ui_widget *w = elem;
    if (!ui_widget_active(w)) return;

    if (panel) {
        assert(ui_widget_valid(&panel->w));
        panel->focus = w;
        if (!panel->visible) return;
        ui_focus.panel = panel;
        ui_focus.element = w;
        return;
    }

    ui_focus.panel = nullptr;
    ui_focus.element = w;
}

void ui_focus_clear(void *elem)
{
    struct ui_widget *w = elem;
    if (!w) return;

    for (struct ui_panel *p = ui_focus.panels; p; p = p->link.next)
        if (p->focus == w) p->focus = nullptr;

    if (ui_focus.element == w)
        ui_focus.element = nullptr;
}

void ui_focus_panel_acquire(struct ui_panel *panel)
{
    assert(panel && ui_widget_valid(&panel->w));
    if (!panel->visible) return;

    if (panel->focus && !ui_widget_active(panel->focus))
        panel->focus = nullptr;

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
