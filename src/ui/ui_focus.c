/* ui_focus.c
   Rémi Attab (remi.attab@gmail.com), 22 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// focus
// -----------------------------------------------------------------------------

constexpr size_t ui_focus_saved_cap = ui_overlay_cap + 2;

static struct
{
    struct ui_panel *panels;
    struct ui_panel *panel;
    struct ui_widget *element;
    struct
    {
        struct ui_widget *v[ui_focus_saved_cap];
        size_t len;
    } saved;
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
    ui_focus.saved.len = 0;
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

bool ui_focus_is_text_input(void)
{
    return ui_focus.element &&
           ui_focus.element->text_input &&
           ui_widget_active(ui_focus.element);
}

static bool ui_focus_text_wants_key(uint16_t key, enum ev_mods mods)
{
    if (key >= ' ' && key <= '~') {
        if (ev_mods_allows(mods, ev_mods_shift)) return true;
        if (mods == ev_mods_ctrl)
            return key == 'a' || key == 'c' || key == 'v' || key == 'x';
        return false;
    }

    if (key == ev_key_escape) return mods == ev_mods_nil;

    if (ev_mods_allows(mods, ev_mods_shift | ev_mods_ctrl)) {
        switch (key)
        {
        case ev_key_backspace:
        case ev_key_delete:
        case ev_key_return:
        case ev_key_left:
        case ev_key_right:
        case ev_key_up:
        case ev_key_down:
        case ev_key_home:
        case ev_key_end: { return true; }
        default:         { return false; }
        }
    }

    return false;
}

static bool ui_focus_nav_key(uint16_t key)
{
    switch (key)
    {
    case ev_key_up:
    case ev_key_down:
    case ev_key_left:
    case ev_key_right:
    case ev_key_home:
    case ev_key_end: { return true; }
    default:         { return false; }
    }
}

static bool ui_focus_page_key(uint16_t key)
{
    return key == ev_key_page_up || key == ev_key_page_down;
}

static bool ui_focus_widget_wants_nav(const struct ui_widget *w, uint16_t key)
{
    return (w->nav_keys && ui_focus_nav_key(key))
        || (w->page_keys && ui_focus_page_key(key));
}

bool ui_focus_wants_key(const struct ev_key *ev)
{
    if (!ev || ev->state == ev_state_up) return false;

    enum ev_mods mods = ev->mods & ui_shortcut_mod_mask;
    uint16_t key = ev->c < INT8_MAX ? (uint16_t) str_lower_case((char) ev->c) : ev->c;

    if (key == ev_key_tab && ev_mods_allows(mods, ev_mods_shift) && ui_focus.panel)
        return true;

    const struct ui_widget *elem = ui_focus.element;
    if (!elem || !ui_widget_active(elem)) {
        if (ui_focus.panel && ui_focus.panel->visible &&
            mods == ev_mods_nil && ui_focus_widget_wants_nav(&ui_focus.panel->w, key))
        {
            return true;
        }
        return false;
    }

    if (elem->text_input)
        return ui_focus_text_wants_key(key, mods);

    if (elem->tabbable && mods == ev_mods_nil &&
        (key == ev_key_space || key == ev_key_return)) {
        return true;
    }

    if ((ev_mods_allows(mods, ev_mods_shift) && ui_focus_widget_wants_nav(elem, key)) ||
        (ui_focus.panel && ui_focus.panel->visible &&
         mods == ev_mods_nil && ui_focus_widget_wants_nav(&ui_focus.panel->w, key)))
    {
        return true;
    }

    return false;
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
    const struct ui_layout_tree *sub = ui_node_active_sub(n);
    if (sub) return ui_focus_layout_has(sub, sub->root, elem);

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

void ui_focus_forget(void *elem)
{
    struct ui_widget *w = elem;
    if (!w) return;

    ui_focus_clear(w);
    size_t dst = 0;
    for (size_t i = 0; i < ui_focus.saved.len; ++i) {
        if (ui_focus.saved.v[i] != w)
            ui_focus.saved.v[dst++] = ui_focus.saved.v[i];
    }
    ui_focus.saved.len = dst;
}

static bool ui_focus_take_saved_elem(const struct ui_widget *elem)
{
    for (size_t i = ui_focus.saved.len; i > 0; --i) {
        if (ui_focus.saved.v[i - 1] != elem) continue;
        ui_focus.saved.v[i - 1] = ui_focus.saved.v[--ui_focus.saved.len];
        return true;
    }
    return false;
}

void ui_focus_save(struct ui_focus_saved *dst, const struct ui_panel *skip_panel)
{
    assert(dst);
    struct ui_panel *cur_panel = ui_focus.panel;
    struct ui_widget *cur_elem = ui_focus.element;
    if (!skip_panel || cur_panel != skip_panel) {
        *dst = (struct ui_focus_saved) {
            .panel = cur_panel,
            .elem = cur_elem,
        };
        if (!cur_panel && cur_elem && ui_focus.saved.len < ui_focus_saved_cap)
            ui_focus.saved.v[ui_focus.saved.len++] = cur_elem;
    }
}

void ui_focus_restore(struct ui_focus_saved *saved)
{
    assert(saved);
    struct ui_panel *prev_panel = saved->panel;
    struct ui_widget *prev_elem = saved->elem;
    *saved = (struct ui_focus_saved) {0};

    if (!prev_panel) {
        if (prev_elem && ui_focus_take_saved_elem(prev_elem) &&
            ui_widget_valid(prev_elem) && !prev_elem->panel &&
            ui_widget_active(prev_elem) && !ui_overlay_has_modal()) {
            ui_focus_acquire(nullptr, prev_elem);
        }
        return;
    }

    if (!ui_focus_panel_exists(prev_panel)) return;
    if (!ui_widget_valid(&prev_panel->w) || !prev_panel->visible) return;
    if (ui_overlay_has_modal() && ui_overlay_blocks_panel(prev_panel)) return;

    ui_focus_panel_acquire(prev_panel);
    if (prev_elem && ui_focus_elem_exists(prev_panel, prev_elem) &&
        ui_widget_valid(prev_elem) && prev_elem->panel == prev_panel &&
        ui_widget_active(prev_elem)) {
        ui_focus_acquire(prev_panel, prev_elem);
    }
}
