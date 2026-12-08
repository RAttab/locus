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

static void ui_focus_detach_widgets(struct ui_panel *panel)
{
    struct ui_widget *w = panel->widgets.head;
    while (w) {
        struct ui_widget *next = w->focus.next;
        w->focus = (typeof(w->focus)) {0};
        w->panel = nullptr;
        w = next;
    }
    panel->widgets = (typeof(panel->widgets)) {0};
}

static struct ui_widget *ui_focus_list_step(
        struct ui_panel *panel, struct ui_widget *w, bool reverse)
{
    return reverse
        ? (w->focus.prev ? w->focus.prev : panel->widgets.tail)
        : (w->focus.next ? w->focus.next : panel->widgets.head);
}

void ui_focus_init(void)
{
    ui_focus = (typeof(ui_focus)) {0};
}

void ui_focus_close(void)
{
    struct ui_panel *p = ui_focus.panels;
    while (p) {
        struct ui_panel *next = p->link.next;
        ui_focus_detach_widgets(p);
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

void ui_focus_register(struct ui_panel *panel, void *elem)
{
    struct ui_widget *w = elem;
    assert(panel && ui_widget_valid(&panel->w));
    assert(ui_widget_valid(w) && !w->focus.registered);
    assert(!w->panel || w->panel == panel);

    if (ui_focus.element == w && ui_focus.panel != panel)
        ui_focus_forget(w);

    w->panel = panel;
    w->focus.registered = true;
    w->focus.prev = panel->widgets.tail;
    w->focus.next = nullptr;

    if (panel->widgets.tail) panel->widgets.tail->focus.next = w;
    else panel->widgets.head = w;
    panel->widgets.tail = w;
}

void ui_focus_register_n(struct ui_panel *panel, void *const *elems, size_t len)
{
    assert(panel && ui_widget_valid(&panel->w));
    assert(elems || !len);

    for (size_t i = 0; i < len; ++i)
        ui_focus_register(panel, elems[i]);
}

void ui_focus_unregister(void *elem)
{
    struct ui_widget *w = elem;
    if (!w) return;

    if (w->focus.registered) {
        assert(ui_widget_valid(w));
        struct ui_panel *panel = w->panel;
        assert(panel && ui_widget_valid(&panel->w));

        if (w->focus.prev) w->focus.prev->focus.next = w->focus.next;
        else panel->widgets.head = w->focus.next;

        if (w->focus.next) w->focus.next->focus.prev = w->focus.prev;
        else panel->widgets.tail = w->focus.prev;

        w->focus = (typeof(w->focus)) {0};
        w->panel = nullptr;
    }

    ui_focus_forget(w);
}

void ui_focus_unregister_n(void *const *elems, size_t len)
{
    assert(elems || !len);

    for (size_t i = 0; i < len; ++i)
        ui_focus_unregister(elems[i]);
}

bool ui_focus_cycle(struct ui_panel *panel, bool reverse)
{
    assert(panel && ui_widget_valid(&panel->w));
    if (!panel->w.visible) return false;

    if (panel->layout.root != ui_block_nil && panel->layout.nodes.len > 0) {
        struct ui_widget *cur = (ui_focus.panel == panel) ? ui_focus.element : nullptr;
        struct ui_widget *next = nullptr;
        if (ui_layout_focus_cycle(&panel->layout, cur, reverse, &next)) {
            ui_focus_acquire(panel, next);
            return true;
        }
        if (cur && !ui_widget_active(cur)) ui_focus_release(panel, cur);
        return false;
    }

    if (!panel->widgets.head) return false;

    struct ui_widget *cur = ui_focus.element;
    if (ui_focus.panel == panel && cur && cur->focus.registered && cur->panel == panel) {
        for (struct ui_widget *it = ui_focus_list_step(panel, cur, reverse);
             it != cur; it = ui_focus_list_step(panel, it, reverse)) {
            if (!ui_widget_active(it)) continue;
            ui_focus_acquire(panel, it);
            return true;
        }

        if (ui_widget_active(cur)) return true;
        ui_focus_release(panel, cur);
        return false;
    }

    struct ui_widget *start = reverse ? panel->widgets.tail : panel->widgets.head;
    for (struct ui_widget *it = start; it; it = reverse ? it->focus.prev : it->focus.next) {
        if (!ui_widget_active(it)) continue;
        ui_focus_acquire(panel, it);
        return true;
    }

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

    ui_focus_detach_widgets(panel);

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
        const struct ui_layout_tree *tree, ui_block ix, const struct ui_widget *elem)
{
    if (ix == ui_block_nil || ix >= tree->nodes.len) return false;
    const struct ui_node *n = &tree->nodes.v[ix];
    if (n->kind == ui_node_item && n->widget == elem) return true;
    if (n->scroll && &n->scroll->w == elem) return true;

    for (ui_block c = n->first_child; c != ui_block_nil; c = tree->nodes.v[c].next_sibling)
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

    for (const struct ui_widget *w = panel->widgets.head; w; w = w->focus.next)
        if (w == elem) return true;

    return ui_focus_layout_has(&panel->layout, panel->layout.root, elem);
}

void ui_focus_acquire(struct ui_panel *panel, void *elem)
{
    struct ui_widget *w = elem;
    if (!ui_widget_active(w)) return;

    if (panel) {
        assert(ui_widget_valid(&panel->w));
        panel->focus = w;
        if (!panel->w.visible) return;
        ui_focus.panel = panel;
        ui_focus.element = w;
        return;
    }

    ui_focus.panel = nullptr;
    ui_focus.element = w;
}

void ui_focus_release(struct ui_panel *panel, void *elem)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));

    if (panel && panel->focus == w)
        panel->focus = nullptr;

    if (ui_focus.element == w && ui_focus.panel == panel)
        ui_focus.element = nullptr;
}

void ui_focus_forget(void *elem)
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
    if (!panel->w.visible) return;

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
