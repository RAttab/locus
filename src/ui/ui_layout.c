/* ui_layout.c
   Rémi Attab (remi.attab@gmail.com), 11 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/

static inline ui_node ui_node_next_visible(
        const struct ui_layout_tree *tree, ui_node c)
{
    while (c != ui_node_nil && !tree->nodes.v[c].visible)
        c = tree->nodes.v[c].tree.next;
    return c;
}

#define ui_node_foreach_child(tree_, n_, c_)                            \
    for (ui_node c_ = (n_)->tree.first; c_ != ui_node_nil;              \
         c_ = (tree_)->nodes.v[c_].tree.next)

#define ui_node_foreach_visible_child(tree_, n_, c_)                    \
    for (ui_node c_ = ui_node_next_visible((tree_), (n_)->tree.first);  \
         c_ != ui_node_nil;                                             \
         c_ = ui_node_next_visible((tree_), (tree_)->nodes.v[c_].tree.next))

static void ui_builder_close(void);
static void ui_node_deactivate(struct ui_layout_tree *tree, ui_node ix);
static void ui_layout_detach_subtree(struct ui_layout_tree *tree, ui_node ix);
static void ui_layout_solve_close(void);


// -----------------------------------------------------------------------------
// id slabs & tree lifecycle
// -----------------------------------------------------------------------------

constexpr size_t ui_str_slab_cap = 1024;

struct ui_str_slab
{
    struct ui_str_slab *next;
    size_t len, cap;
    char data[];
};

static void ui_str_slab_free_all(struct ui_str_slab **head)
{
    struct ui_str_slab *s = *head;
    while (s) {
        struct ui_str_slab *next = s->next;
        mem_free(s);
        s = next;
    }
    *head = nullptr;
}

static const char *ui_layout_intern_cat(
        struct ui_layout_tree *tree, struct str a, struct str b)
{
    size_t need = 0;
    assert(!ckd_add(&need, a.len, b.len) && !ckd_add(&need, need, (size_t) 1));

    struct ui_str_slab *s = tree->id_slabs;
    if (!s || s->cap - s->len < need) {
        size_t cap = locus_max(ui_str_slab_cap, need);
        s = mem_struct_alloc_t(s, s->data[0], cap);
        s->cap = cap;
        s->next = tree->id_slabs;
        tree->id_slabs = s;
    }

    char *dst = s->data + s->len;
    if (a.len) memcpy(dst, a.str, a.len);
    if (b.len) memcpy(dst + a.len, b.str, b.len);
    dst[a.len + b.len] = '\0';
    s->len += need;
    return dst;
}

void ui_layout_tree_init(struct ui_layout_tree *tree, struct ui_panel *panel)
{
    assert(tree);
    *tree = (struct ui_layout_tree) {
        .root = ui_node_nil,
        .dirty = true,
        .panel = panel,
    };
}

void ui_layout_tree_free(struct ui_layout_tree *tree)
{
    if (!tree) return;
    ui_layout_tree_clear(tree);
    ui_str_slab_free_all(&tree->id_slabs);
    arr_free(&tree->nodes);
    *tree = (struct ui_layout_tree) { .root = ui_node_nil };
}

void ui_layout_tree_clear(struct ui_layout_tree *tree)
{
    assert(tree);
    if (tree->root != ui_node_nil && tree->nodes.len) {
        ui_node_deactivate(tree, tree->root);
        ui_layout_detach_subtree(tree, tree->root);
    }
    arr_clear(&tree->nodes);
    ui_str_slab_free_all(&tree->id_slabs);
    tree->root = ui_node_nil;
    tree->area = rect_nil();
    tree->dirty = true;
}

void ui_layout_tree_dirty(struct ui_layout_tree *tree)
{
    if (tree) tree->dirty = true;
}

void ui_layout_close(void)
{
    ui_layout_solve_close();
    ui_builder_close();
}


// -----------------------------------------------------------------------------
// nodes & visibility
// -----------------------------------------------------------------------------

static void ui_node_deactivate(struct ui_layout_tree *tree, ui_node ix)
{
    struct ui_node *n = &tree->nodes.v[ix];
    if (n->kind == ui_node_item)
        ui_widget_deactivate(n->ref.widget);
    if (n->ref.scroll)
        ui_widget_deactivate(&n->ref.scroll->w);

    ui_node_foreach_child(tree, n, c) {
        ui_node_deactivate(tree, c);
    }
}

void ui_layout_deactivate(struct ui_layout_tree *tree)
{
    if (!tree || tree->root == ui_node_nil || !tree->nodes.len) return;
    ui_tooltip_unset();
    ui_node_deactivate(tree, tree->root);
}

void ui_node_visible(struct ui_layout_tree *tree, ui_node ix, bool visible)
{
    if (!tree || ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    if (tree->nodes.v[ix].visible == visible) return;

    tree->nodes.v[ix].visible = visible;
    tree->dirty = true;
    if (!visible) ui_node_deactivate(tree, ix);
}

bool ui_node_is_visible(const struct ui_layout_tree *tree, ui_node ix)
{
    if (!tree || ix == ui_node_nil) return false;
    assert(ix < tree->nodes.len);

    for (ui_node it = ix; it != ui_node_nil; it = tree->nodes.v[it].tree.parent) {
        if (!tree->nodes.v[it].visible) return false;
    }
    return true;
}

void ui_node_set_w(struct ui_layout_tree *tree, ui_node ix, struct ui_len w)
{
    if (!tree || ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    tree->nodes.v[ix].box.w = w;
    tree->dirty = true;
}

void ui_node_set_h(struct ui_layout_tree *tree, ui_node ix, struct ui_len h)
{
    if (!tree || ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    tree->nodes.v[ix].box.h = h;
    tree->dirty = true;
}

void ui_node_set_gap(struct ui_layout_tree *tree, ui_node ix, unit gap)
{
    if (!tree || ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    tree->nodes.v[ix].box.gap = gap;
    tree->dirty = true;
}

bool ui_node_parent_kind(
        const struct ui_layout_tree *tree, ui_node ix, enum ui_node_kind *out)
{
    if (!tree || ix == ui_node_nil) return false;
    assert(ix < tree->nodes.len);
    ui_node parent = tree->nodes.v[ix].tree.parent;
    if (parent == ui_node_nil) return false;
    assert(parent < tree->nodes.len);
    if (out) *out = tree->nodes.v[parent].kind;
    return true;
}

struct rect ui_node_rect(const struct ui_layout_tree *tree, ui_node ix)
{
    assert(tree && ix < tree->nodes.len);
    return tree->nodes.v[ix].out.rect;
}

struct rect ui_node_clip_rect(
        const struct ui_layout_tree *tree, ui_node ix, struct rect r)
{
    if (!tree || ix == ui_node_nil || r.w <= 0 || r.h <= 0) return rect_nil();
    assert(ix < tree->nodes.len);

    for (ui_node it = ix; it != ui_node_nil; it = tree->nodes.v[it].tree.parent) {
        const struct ui_node *n = &tree->nodes.v[it];
        if (!n->visible) return rect_nil();
        if (!n->ref.scroll) continue;

        r = rect_intersect(r, ui_scroll_viewport(n->ref.scroll));
        if (rect_is_nil(r)) return rect_nil();
    }
    return r;
}


// -----------------------------------------------------------------------------
// event, render & walkers
// -----------------------------------------------------------------------------

static void ui_layout_event_node(const struct ui_layout_tree *tree, ui_node ix)
{
    const struct ui_node *n = &tree->nodes.v[ix];
    if (!n->visible) return;

    if (n->kind == ui_node_item) {
        struct ui_widget *w = n->ref.widget;
        if (w->ops && w->ops->event) w->ops->event(w);
        return;
    }

    ui_node_foreach_child(tree, n, c) {
        ui_layout_event_node(tree, c);
    }
}

void ui_layout_event(struct ui_layout_tree *tree)
{
    if (!tree || tree->root == ui_node_nil || !tree->nodes.len) return;
    ui_layout_event_node(tree, tree->root);
}

static void ui_layout_scroll_event_node(const struct ui_layout_tree *tree, ui_node ix)
{
    const struct ui_node *n = &tree->nodes.v[ix];
    if (!n->visible) return;

    // Post-order so nested scroll containers claim wheel/drag before ancestors.
    ui_node_foreach_child(tree, n, c) {
        ui_layout_scroll_event_node(tree, c);
    }

    if (n->ref.scroll) (void) ui_scroll_event(n->ref.scroll);
}

void ui_layout_scroll_event(struct ui_layout_tree *tree)
{
    if (!tree || tree->root == ui_node_nil || !tree->nodes.len) return;
    ui_layout_scroll_event_node(tree, tree->root);
}

static void ui_layout_render_node(const struct ui_layout_tree *tree, ui_node ix)
{
    const struct ui_node *n = &tree->nodes.v[ix];
    if (!n->visible) return;

    if (n->kind == ui_node_item) {
        struct ui_widget *w = n->ref.widget;
        if (w->ops && w->ops->render) w->ops->render(w);
        return;
    }

    bool has_bg = !rgba_is_nil(n->box.bg) || !rgba_is_nil(n->box.border);
    bool pushed = false;
    if (has_bg && n->out.rect.w > 0 && n->out.rect.h > 0) {
        render_layer l = render_layer_push(1);
        render_rect(l, n->out.rect, (struct render_rect_opts) {
            .fill = n->box.bg,
            .stroke = n->box.border,
            .stroke_width = rgba_is_nil(n->box.border) ? 0.0f : 1.0f,
            .radius = n->box.radius,
        });
        pushed = true;
    }

    if (n->ref.scroll) render_clip_push(ui_scroll_viewport(n->ref.scroll));

    ui_node_foreach_child(tree, n, c) {
        ui_layout_render_node(tree, c);
    }

    if (n->ref.scroll) {
        render_clip_pop();
        ui_scroll_render(n->ref.scroll);
    }

    if (pushed) render_layer_pop();
}

void ui_layout_render(struct ui_layout_tree *tree, struct rect area)
{
    assert(tree);
    ui_layout_solve(tree, area);
    if (tree->root == ui_node_nil || !tree->nodes.len) return;

    ui_layout_render_node(tree, tree->root);
}

static bool ui_node_matches_id(const struct ui_node *n, struct str id)
{
    return (n->id && str_eq(make_str_cstr(n->id), id)) ||
           (n->swatch_id && str_eq(make_str_cstr(n->swatch_id), id)) ||
           (n->popover_id && str_eq(make_str_cstr(n->popover_id), id));
}

static struct rect ui_layout_color_swatch_rect(const struct ui_widget *w)
{
    const struct ui_color *c = (const struct ui_color *) w;
    return rect_intersect(ui_color_swatch_rect(c), ui_widget_visible_rect(w));
}

static struct rect ui_layout_color_popover_rect(const struct ui_widget *w)
{
    const struct ui_color *c = (const struct ui_color *) w;
    return ui_color_is_open(c) ? ui_color_popover_rect() : rect_nil();
}

static ui_node ui_layout_find_id_walk(
        const struct ui_layout_tree *tree, ui_node ix, struct str id)
{
    if (ix == ui_node_nil) return ui_node_nil;
    assert(ix < tree->nodes.len);

    const struct ui_node *n = &tree->nodes.v[ix];
    if (n->kind == ui_node_item && ui_node_matches_id(n, id))
        return ix;

    ui_node_foreach_child(tree, n, c) {
        ui_node hit = ui_layout_find_id_walk(tree, c, id);
        if (hit != ui_node_nil) return hit;
    }
    return ui_node_nil;
}

ui_node ui_layout_find_id_node(const struct ui_layout_tree *tree, struct str id)
{
    if (!tree || !id.len || tree->root == ui_node_nil || !tree->nodes.len)
        return ui_node_nil;
    return ui_layout_find_id_walk(tree, tree->root, id);
}

struct ui_widget *ui_layout_find_id(const struct ui_layout_tree *tree, struct str id)
{
    ui_node ix = ui_layout_find_id_node(tree, id);
    return ix != ui_node_nil ? tree->nodes.v[ix].ref.widget : nullptr;
}

static void ui_layout_list_ids_walk(
        const struct ui_layout_tree *tree, ui_node ix, ui_id_arr *out)
{
    if (ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);

    const struct ui_node *n = &tree->nodes.v[ix];
    if (!n->visible) return;

    if (n->kind == ui_node_item) {
        const struct ui_widget *w = n->ref.widget;
        if (n->id && n->id[0] != '\0') {
            struct rect r = ui_widget_visible_rect(w);
            if (r.w > 0 && r.h > 0) arr_push(out, n->id);
        }
        if (n->swatch_id) {
            struct rect sr = ui_layout_color_swatch_rect(w);
            if (sr.w > 0 && sr.h > 0) arr_push(out, n->swatch_id);
        }
        if (n->popover_id) {
            struct rect pr = ui_layout_color_popover_rect(w);
            if (pr.w > 0 && pr.h > 0) arr_push(out, n->popover_id);
        }
        return;
    }

    ui_node_foreach_child(tree, n, c)
        ui_layout_list_ids_walk(tree, c, out);
}

void ui_layout_list_ids(const struct ui_layout_tree *tree, ui_id_arr *out)
{
    assert(out);
    if (!tree || tree->root == ui_node_nil || !tree->nodes.len) return;
    ui_layout_list_ids_walk(tree, tree->root, out);
}

struct rect ui_layout_elem_rect(const struct ui_layout_tree *tree, struct str id)
{
    ui_node ix = ui_layout_find_id_node(tree, id);
    if (ix == ui_node_nil) return rect_nil();

    const struct ui_node *n = &tree->nodes.v[ix];
    const struct ui_widget *w = n->ref.widget;
    if (n->swatch_id && str_eq(make_str_cstr(n->swatch_id), id))
        return ui_layout_color_swatch_rect(w);
    if (n->popover_id && str_eq(make_str_cstr(n->popover_id), id))
        return ui_node_is_visible(tree, ix) ? ui_layout_color_popover_rect(w) : rect_nil();
    return ui_widget_visible_rect(w);
}

static struct ui_widget *ui_layout_hover_node(
        const struct ui_layout_tree *tree, ui_node ix)
{
    const struct ui_node *n = &tree->nodes.v[ix];
    if (!n->visible) return nullptr;

    if (n->kind == ui_node_item) {
        struct ui_widget *w = n->ref.widget;
        if ((!ui_str_empty(&w->tooltip) || w->cmd) && ui_widget_hover(w))
            return w;
        return nullptr;
    }

    struct ui_widget *best = nullptr;
    ui_node_foreach_child(tree, n, c) {
        struct ui_widget *hit = ui_layout_hover_node(tree, c);
        if (hit) best = hit;
    }
    return best;
}

void ui_layout_hover_tooltip(const struct ui_layout_tree *tree)
{
    if (!tree || tree->root == ui_node_nil || !tree->nodes.len) return;
    if (tree->area.w <= 0 || tree->area.h <= 0) return;

    struct ui_widget *hit = ui_layout_hover_node(tree, tree->root);
    if (hit)
        ui_tooltip_set_cmd(ui_widget_visible_rect(hit), ui_str_s(ui_str_str(&hit->tooltip)), hit->cmd);
    else if (ev_mouse_in(tree->area))
        ui_tooltip_unset();
}

static void ui_layout_free_node_widgets(struct ui_layout_tree *tree, ui_node ix)
{
    if (ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    struct ui_node *n = &tree->nodes.v[ix];

    ui_node_foreach_child(tree, n, c) {
        ui_layout_free_node_widgets(tree, c);
    }

    if (n->kind == ui_node_item) {
        struct ui_widget *w = n->ref.widget;
        bool owned = n->owned;
        n->ref.widget = nullptr;
        n->owned = false;
        if (ui_widget_valid(w)) {
            if (w->ops && w->ops->free) w->ops->free(w);
            else ui_widget_free(w);
        }
        if (owned) mem_free(w);
    }
    else if (n->ref.scroll) {
        struct ui_scroll *sc = n->ref.scroll;
        n->ref.scroll = nullptr;
        if (ui_widget_valid(&sc->w)) ui_scroll_free(sc);
    }
    n->id = n->swatch_id = n->popover_id = n->prefix = nullptr;
}

void ui_layout_free_widgets(struct ui_layout_tree *tree)
{
    if (!tree || tree->root == ui_node_nil || !tree->nodes.len) return;
    ui_layout_free_node_widgets(tree, tree->root);
    tree->root = ui_node_nil;
    ui_layout_tree_clear(tree);
}

struct ui_focus_scan
{
    struct ui_widget *cur;
    struct ui_widget *first;
    struct ui_widget *last;
    struct ui_widget *prev_of_cur;
    struct ui_widget *next_of_cur;
    bool seen_cur;
};

static void ui_layout_focus_walk(
        const struct ui_layout_tree *tree, ui_node ix, struct ui_focus_scan *st)
{
    const struct ui_node *n = &tree->nodes.v[ix];
    if (!n->visible) return;

    if (n->kind == ui_node_item) {
        struct ui_widget *w = n->ref.widget;
        if (w->disabled || !w->tabbable) return;

        if (!st->first) st->first = w;
        if (st->seen_cur && !st->next_of_cur) st->next_of_cur = w;
        if (w == st->cur) {
            st->seen_cur = true;
            st->prev_of_cur = st->last;
        }
        st->last = w;
        return;
    }

    ui_node_foreach_child(tree, n, c) {
        ui_layout_focus_walk(tree, c, st);
    }
}

bool ui_layout_focus_cycle(
        const struct ui_layout_tree *tree,
        struct ui_widget *cur,
        bool reverse,
        struct ui_widget **out)
{
    assert(out);
    *out = nullptr;
    if (!tree || tree->root == ui_node_nil || !tree->nodes.len) return false;

    struct ui_focus_scan st = { .cur = cur };
    ui_layout_focus_walk(tree, tree->root, &st);
    if (!st.first) return false;

    if (!cur || !st.seen_cur)
        *out = reverse ? st.last : st.first;
    else if (!reverse)
        *out = st.next_of_cur ? st.next_of_cur : st.first;
    else
        *out = st.prev_of_cur ? st.prev_of_cur : st.last;

    return true;
}
