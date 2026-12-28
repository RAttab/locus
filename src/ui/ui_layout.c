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

static const char *ui_layout_slab_cat(
        struct ui_str_slab **head, struct str a, struct str b)
{
    size_t need = 0;
    assert(!ckd_add(&need, a.len, b.len) && !ckd_add(&need, need, (size_t) 1));

    struct ui_str_slab *s = *head;
    if (!s || s->cap - s->len < need) {
        size_t cap = locus_max(ui_str_slab_cap, need);
        s = mem_struct_alloc_t(s, s->data[0], cap);
        s->cap = cap;
        s->next = *head;
        *head = s;
    }

    char *dst = s->data + s->len;
    if (a.len) memcpy(dst, a.str, a.len);
    if (b.len) memcpy(dst + a.len, b.str, b.len);
    dst[a.len + b.len] = '\0';
    s->len += need;
    return dst;
}

static const char *ui_layout_intern_cat(
        struct ui_layout_tree *tree, struct str a, struct str b)
{
    return ui_layout_slab_cat(&tree->slabs.id, a, b);
}

static void ui_layout_sync_mount_node(
        struct ui_layout_tree *tree, ui_node ix, struct ui_panel *panel, struct str prefix);

static void ui_layout_collect_host_prefix(
        const struct ui_layout_tree *tree, struct strbuf *out)
{
    const char *parts[ui_layout_depth_cap] = {0};
    size_t n = 0;
    for (const struct ui_layout_tree *t = tree; t && t->host.tree; t = t->host.tree) {
        assert(t->host.node < t->host.tree->nodes.len);
        const char *p = t->host.tree->nodes.v[t->host.node].prefix;
        if (p && p[0] != '\0') {
            assert(n < array_len(parts));
            parts[n++] = p;
        }
    }
    for (size_t i = n; i > 0; --i)
        strbuf_append(out, make_str_cstr(parts[i - 1]));
}

static void ui_layout_sync_mount(struct ui_layout_tree *tree)
{
    if (!tree) return;
    struct ui_panel *panel = tree->host.tree ? tree->host.tree->panel : tree->panel;
    tree->panel = panel;

    locus_cleanup(strbuf_free) struct strbuf pfx = {0};
    ui_layout_collect_host_prefix(tree, &pfx);

    ui_str_slab_free_all(&tree->slabs.mount);
    if (tree->root != ui_node_nil && tree->nodes.len)
        ui_layout_sync_mount_node(tree, tree->root, panel, strbuf_str(&pfx));
}

static void ui_layout_sync_mount_node(
        struct ui_layout_tree *tree, ui_node ix, struct ui_panel *panel, struct str prefix)
{
    if (ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    struct ui_node *n = &tree->nodes.v[ix];

    if (n->kind == ui_node_item && ui_widget_valid(n->ref.widget)) {
        n->ref.widget->panel = panel;
        if (prefix.len && n->local.id && n->local.id[0] != '\0') {
            n->mounted.id = ui_layout_slab_cat(
                    &tree->slabs.mount, prefix, make_str_cstr(n->local.id));
            n->mounted.swatch = (n->local.swatch && n->local.swatch[0] != '\0')
                ? ui_layout_slab_cat(
                        &tree->slabs.mount, prefix, make_str_cstr(n->local.swatch))
                : nullptr;
            n->mounted.popover = (n->local.popover && n->local.popover[0] != '\0')
                ? ui_layout_slab_cat(
                        &tree->slabs.mount, prefix, make_str_cstr(n->local.popover))
                : nullptr;
        }
        else {
            n->mounted = n->local;
        }
        return;
    }

    if (n->ref.scroll && ui_widget_valid(&n->ref.scroll->w))
        n->ref.scroll->w.panel = panel;

    if (n->kind == ui_node_subtree && n->ref.sub) {
        ui_layout_sync_mount(n->ref.sub);
        return;
    }

    ui_node_foreach_child(tree, n, c)
        ui_layout_sync_mount_node(tree, c, panel, prefix);
}

static void ui_layout_attach_sublayout(
        struct ui_layout_tree *parent, ui_node mount_ix, struct ui_layout_tree *sub)
{
    assert(parent && mount_ix < parent->nodes.len);
    assert(parent->nodes.v[mount_ix].kind == ui_node_subtree);
    if (!sub) return;

    if (sub->host.tree) ui_layout_tree_detach(sub);
    for (const struct ui_layout_tree *t = parent; t; t = t->host.tree)
        assert(t != sub);

    parent->nodes.v[mount_ix].ref.sub = sub;
    sub->host.tree = parent;
    sub->host.node = mount_ix;
    ui_layout_sync_mount(sub);
    ui_layout_tree_dirty(parent);
}

void ui_layout_tree_detach(struct ui_layout_tree *sub)
{
    if (!sub || !sub->host.tree) return;

    struct ui_layout_tree *parent = sub->host.tree;
    ui_node mount_ix = sub->host.node;
    assert(mount_ix < parent->nodes.len);
    assert(parent->nodes.v[mount_ix].kind == ui_node_subtree);

    ui_layout_deactivate(sub);
    if (parent->nodes.v[mount_ix].ref.sub == sub)
        parent->nodes.v[mount_ix].ref.sub = nullptr;
    sub->host.tree = nullptr;
    sub->host.node = ui_node_nil;
    sub->panel = nullptr;
    ui_layout_sync_mount(sub);
    ui_layout_tree_dirty(parent);
}

void ui_layout_set_sublayout(
        struct ui_layout_tree *tree, ui_node node, struct ui_layout_tree *sub)
{
    assert(tree && node < tree->nodes.len);
    struct ui_node *n = &tree->nodes.v[node];
    assert(n->kind == ui_node_subtree);

    if (n->ref.sub == sub) return;
    if (n->ref.sub) ui_layout_tree_detach(n->ref.sub);
    if (sub) ui_layout_attach_sublayout(tree, node, sub);
    ui_layout_tree_dirty(tree);
}

void ui_layout_tree_init(struct ui_layout_tree *tree, struct ui_panel *panel)
{
    assert(tree);
    *tree = (struct ui_layout_tree) {
        .root = ui_node_nil,
        .dirty = true,
        .panel = panel,
        .host = { .node = ui_node_nil },
    };
}

void ui_layout_tree_free(struct ui_layout_tree *tree)
{
    if (!tree) return;
    ui_layout_tree_detach(tree);
    ui_layout_tree_clear(tree);
    ui_str_slab_free_all(&tree->slabs.id);
    ui_str_slab_free_all(&tree->slabs.mount);
    arr_free(&tree->nodes);
    *tree = (struct ui_layout_tree) { .root = ui_node_nil, .host = { .node = ui_node_nil } };
}

void ui_layout_tree_clear(struct ui_layout_tree *tree)
{
    assert(tree);
    if (tree->root != ui_node_nil && tree->nodes.len) {
        ui_node_deactivate(tree, tree->root);
        ui_layout_detach_subtree(tree, tree->root);
    }
    arr_clear(&tree->nodes);
    ui_str_slab_free_all(&tree->slabs.id);
    ui_str_slab_free_all(&tree->slabs.mount);
    tree->root = ui_node_nil;
    tree->area = rect_nil();
    ui_layout_tree_dirty(tree);
}

void ui_layout_tree_dirty(struct ui_layout_tree *tree)
{
    for (struct ui_layout_tree *t = tree; t; t = t->host.tree)
        t->dirty = true;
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
    struct ui_layout_tree *sub = ui_node_active_sub(n);
    if (sub) {
        ui_node_deactivate(sub, sub->root);
        return;
    }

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
    ui_layout_tree_dirty(tree);
    if (!visible) ui_node_deactivate(tree, ix);
}

bool ui_node_is_visible(const struct ui_layout_tree *tree, ui_node ix)
{
    if (!tree || ix == ui_node_nil) return false;
    while (tree && ix != ui_node_nil) {
        assert(ix < tree->nodes.len);
        if (!tree->nodes.v[ix].visible) return false;
        ui_node next = tree->nodes.v[ix].tree.parent;
        if (next == ui_node_nil && tree->host.tree) {
            ix = tree->host.node;
            tree = tree->host.tree;
        }
        else {
            ix = next;
        }
    }
    return true;
}

void ui_node_set_w(struct ui_layout_tree *tree, ui_node ix, struct ui_len w)
{
    if (!tree || ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    tree->nodes.v[ix].box.w = w;
    ui_layout_tree_dirty(tree);
}

void ui_node_set_h(struct ui_layout_tree *tree, ui_node ix, struct ui_len h)
{
    if (!tree || ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    tree->nodes.v[ix].box.h = h;
    ui_layout_tree_dirty(tree);
}

void ui_node_set_gap(struct ui_layout_tree *tree, ui_node ix, unit gap)
{
    if (!tree || ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    tree->nodes.v[ix].box.gap.x = gap;
    ui_layout_tree_dirty(tree);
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

    bool self = true;
    while (tree && ix != ui_node_nil) {
        assert(ix < tree->nodes.len);
        const struct ui_node *n = &tree->nodes.v[ix];
        if (!n->visible) return rect_nil();
        // A container's own ui_scroll widget owns the track outside its viewport;
        // only clip against strict ancestor scroll containers.
        if (!self && n->ref.scroll) {
            r = rect_intersect(r, ui_scroll_viewport(n->ref.scroll));
            if (rect_is_nil(r)) return rect_nil();
        }
        self = false;
        ui_node next = n->tree.parent;
        if (next == ui_node_nil && tree->host.tree) {
            ix = tree->host.node;
            tree = tree->host.tree;
        }
        else {
            ix = next;
        }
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
    if (n->kind == ui_node_subtree) {
        const struct ui_layout_tree *sub = ui_node_active_sub(n);
        if (sub) ui_layout_event_node(sub, sub->root);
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
    if (n->kind == ui_node_subtree) {
        const struct ui_layout_tree *sub = ui_node_active_sub(n);
        if (sub) ui_layout_scroll_event_node(sub, sub->root);
    }
    else {
        ui_node_foreach_child(tree, n, c) {
            ui_layout_scroll_event_node(tree, c);
        }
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

    if (n->kind == ui_node_subtree) {
        const struct ui_layout_tree *sub = ui_node_active_sub(n);
        if (sub) ui_layout_render_node(sub, sub->root);
    }
    else {
        ui_node_foreach_child(tree, n, c) {
            ui_layout_render_node(tree, c);
        }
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
    return (n->local.id && str_eq(make_str_cstr(n->local.id), id)) ||
           (n->local.swatch && str_eq(make_str_cstr(n->local.swatch), id)) ||
           (n->local.popover && str_eq(make_str_cstr(n->local.popover), id));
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
        const struct ui_layout_tree *tree, ui_node ix, struct str id,
        const struct ui_layout_tree **out_tree, struct str *out_id)
{
    if (ix == ui_node_nil) return ui_node_nil;
    assert(ix < tree->nodes.len);

    const struct ui_node *n = &tree->nodes.v[ix];
    if (n->kind == ui_node_item && ui_node_matches_id(n, id)) {
        if (out_tree) *out_tree = tree;
        if (out_id) *out_id = id;
        return ix;
    }
    if (n->kind == ui_node_subtree) {
        const struct ui_layout_tree *sub = ui_node_active_sub(n);
        if (!sub) return ui_node_nil;
        struct str sub_id = id;
        if (n->prefix && n->prefix[0] != '\0') {
            struct str pfx = make_str_cstr(n->prefix);
            if (!str_starts_with(id, pfx)) return ui_node_nil;
            sub_id = str_drop_head(id, pfx.len);
        }
        return ui_layout_find_id_walk(sub, sub->root, sub_id, out_tree, out_id);
    }

    ui_node_foreach_child(tree, n, c) {
        ui_node hit = ui_layout_find_id_walk(tree, c, id, out_tree, out_id);
        if (hit != ui_node_nil) return hit;
    }
    return ui_node_nil;
}

ui_node ui_layout_find_id_node(const struct ui_layout_tree *tree, struct str id)
{
    if (!tree || !id.len || tree->root == ui_node_nil || !tree->nodes.len)
        return ui_node_nil;
    const struct ui_layout_tree *hit_tree = nullptr;
    ui_node hit = ui_layout_find_id_walk(tree, tree->root, id, &hit_tree, nullptr);
    return (hit != ui_node_nil && hit_tree == tree) ? hit : ui_node_nil;
}

struct ui_widget *ui_layout_find_id(const struct ui_layout_tree *tree, struct str id)
{
    if (!tree || !id.len || tree->root == ui_node_nil || !tree->nodes.len)
        return nullptr;
    const struct ui_layout_tree *hit_tree = nullptr;
    ui_node ix = ui_layout_find_id_walk(tree, tree->root, id, &hit_tree, nullptr);
    return (ix != ui_node_nil && hit_tree) ? hit_tree->nodes.v[ix].ref.widget : nullptr;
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
        const char *nid = n->mounted.id;
        const char *sid = n->mounted.swatch;
        const char *pid = n->mounted.popover;
        if (nid && nid[0] != '\0') {
            struct rect r = ui_widget_visible_rect(w);
            if (r.w > 0 && r.h > 0) arr_push(out, nid);
        }
        if (sid && sid[0] != '\0') {
            struct rect sr = ui_layout_color_swatch_rect(w);
            if (sr.w > 0 && sr.h > 0) arr_push(out, sid);
        }
        if (pid && pid[0] != '\0') {
            struct rect pr = ui_layout_color_popover_rect(w);
            if (pr.w > 0 && pr.h > 0) arr_push(out, pid);
        }
        return;
    }
    if (n->kind == ui_node_subtree) {
        const struct ui_layout_tree *sub = ui_node_active_sub(n);
        if (sub) ui_layout_list_ids_walk(sub, sub->root, out);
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

static void ui_layout_visit_sections_walk(
        struct ui_layout_tree *tree, ui_node ix, ui_section_visit_fn fn, void *ctx)
{
    if (ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);

    struct ui_node *n = &tree->nodes.v[ix];
    if (n->kind == ui_node_item) {
        struct ui_section *sec = ui_section_from_widget(n->ref.widget);
        if (!sec) return;
        const char *id = (n->mounted.id && n->mounted.id[0] != '\0')
            ? n->mounted.id : sec->w.id;
        if (id && id[0] != '\0')
            fn(ctx, make_str_cstr(id), sec);
        return;
    }
    if (n->kind == ui_node_subtree) {
        struct ui_layout_tree *sub = ui_node_active_sub(n);
        if (sub) ui_layout_visit_sections_walk(sub, sub->root, fn, ctx);
        return;
    }

    ui_node_foreach_child(tree, n, c)
        ui_layout_visit_sections_walk(tree, c, fn, ctx);
}

void ui_layout_visit_sections(
        struct ui_layout_tree *tree, ui_section_visit_fn fn, void *ctx)
{
    assert(fn);
    if (!tree || tree->root == ui_node_nil || !tree->nodes.len) return;
    ui_layout_visit_sections_walk(tree, tree->root, fn, ctx);
}

struct rect ui_layout_elem_rect(const struct ui_layout_tree *tree, struct str id)
{
    if (!tree || !id.len || tree->root == ui_node_nil || !tree->nodes.len)
        return rect_nil();
    const struct ui_layout_tree *hit_tree = nullptr;
    struct str local_id = str_nil();
    ui_node ix = ui_layout_find_id_walk(tree, tree->root, id, &hit_tree, &local_id);
    if (ix == ui_node_nil || !hit_tree) return rect_nil();

    const struct ui_node *n = &hit_tree->nodes.v[ix];
    const struct ui_widget *w = n->ref.widget;
    if (n->local.swatch && str_eq(make_str_cstr(n->local.swatch), local_id))
        return ui_layout_color_swatch_rect(w);
    if (n->local.popover && str_eq(make_str_cstr(n->local.popover), local_id))
        return ui_node_is_visible(hit_tree, ix) ? ui_layout_color_popover_rect(w) : rect_nil();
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
    if (n->kind == ui_node_subtree) {
        const struct ui_layout_tree *sub = ui_node_active_sub(n);
        return sub ? ui_layout_hover_node(sub, sub->root) : nullptr;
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
    if (hit) {
        struct rect r = ui_widget_visible_rect(hit);
        struct ui_str tip = ui_str_s(ui_str_str(&hit->tooltip));
        if (hit->help_tooltip) ui_tooltip_set_help(r, tip);
        else ui_tooltip_set_cmd(r, tip, hit->cmd);
    }
    else if (ev_mouse_in(tree->area)) {
        ui_tooltip_unset();
    }
}

static void ui_layout_free_node_widgets(struct ui_layout_tree *tree, ui_node ix)
{
    if (ix == ui_node_nil) return;
    assert(ix < tree->nodes.len);
    struct ui_node *n = &tree->nodes.v[ix];

    ui_node_foreach_child(tree, n, c) {
        ui_layout_free_node_widgets(tree, c);
    }

    if (n->kind == ui_node_subtree && n->ref.sub) {
        ui_layout_tree_detach(n->ref.sub);
        n->ref.sub = nullptr;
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
    n->prefix = nullptr;
    n->local = (typeof(n->local)) {0};
    n->mounted = (typeof(n->mounted)) {0};
}

void ui_layout_free_widgets(struct ui_layout_tree *tree)
{
    if (!tree) return;
    ui_layout_tree_detach(tree);
    if (tree->root == ui_node_nil || !tree->nodes.len) return;
    ui_layout_free_node_widgets(tree, tree->root);
    tree->root = ui_node_nil;
    ui_layout_tree_clear(tree);
}

struct ui_focus_scan
{
    struct ui_widget *first;
    struct ui_widget *last;
    struct
    {
        struct ui_widget *w;
        struct ui_widget *prev;
        struct ui_widget *next;
        bool seen;
    } cur;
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
        if (st->cur.seen && !st->cur.next) st->cur.next = w;
        if (w == st->cur.w) {
            st->cur.seen = true;
            st->cur.prev = st->last;
        }
        st->last = w;
        return;
    }
    if (n->kind == ui_node_subtree) {
        const struct ui_layout_tree *sub = ui_node_active_sub(n);
        if (sub) ui_layout_focus_walk(sub, sub->root, st);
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

    struct ui_focus_scan st = { .cur.w = cur };
    ui_layout_focus_walk(tree, tree->root, &st);
    if (!st.first) return false;

    if (!cur || !st.cur.seen)
        *out = reverse ? st.last : st.first;
    else if (!reverse)
        *out = st.cur.next ? st.cur.next : st.first;
    else
        *out = st.cur.prev ? st.cur.prev : st.last;

    return true;
}
