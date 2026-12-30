/* entities_del.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// reassign layer & cascade delete
// -----------------------------------------------------------------------------

struct session_layer_move_item { map_id id, prev_layer; };
struct session_layer_order_snap { map_id layer_id; map_id_arr items; };
typedef arr(struct session_layer_order_snap) session_layer_order_arr;
struct session_hist_ents_layer
{
    map_id next_layer;
    arr(struct session_layer_move_item) items;
    session_layer_order_arr prev_orders;
};

static void session_layer_orders_free(session_layer_order_arr *orders)
{
    for (size_t i = 0; i < orders->len; ++i)
        arr_free(&orders->v[i].items);
    arr_free(orders);
}

static void session_layer_orders_restore(struct map *m, const session_layer_order_arr *orders)
{
    for (size_t i = 0; i < orders->len; ++i) {
        const struct session_layer_order_snap *s = &orders->v[i];
        (void) map_layer_set_items_order(m, s->layer_id, s->items.v, s->items.len);
    }
}

static void session_layer_orders_snap_push(
        const struct map *m, map_id layer_id, session_layer_order_arr *out)
{
    const struct map_layer *lyr = map_layer_c(m, layer_id, nullptr);
    if (!lyr) return;
    struct session_layer_order_snap snap = { .layer_id = layer_id };
    arr_copy(&snap.items, &lyr->items);
    arr_push(out, snap);
}

static bool session_hist_ents_layer_apply(void *raw, void *doc)
{
    struct session_hist_ents_layer *c = raw;
    for (size_t i = 0; i < c->items.len; ++i) {
        if (!map_entity_set_layer(doc, c->items.v[i].id, c->next_layer)) {
            for (size_t j = i; j-- > 0; )
                (void) map_entity_set_layer(doc, c->items.v[j].id, c->items.v[j].prev_layer);
            session_layer_orders_restore(doc, &c->prev_orders);
            return false;
        }
    }
    return true;
}

static bool session_hist_ents_layer_revert(void *raw, void *doc)
{
    struct session_hist_ents_layer *c = raw;
    locus_cleanup(session_layer_orders_free) session_layer_order_arr pre_orders = {0};
    session_layer_orders_snap_push(doc, c->next_layer, &pre_orders);
    for (size_t i = 0; i < c->prev_orders.len; ++i)
        session_layer_orders_snap_push(doc, c->prev_orders.v[i].layer_id, &pre_orders);

    for (size_t i = c->items.len; i > 0; --i) {
        if (!map_entity_set_layer(doc, c->items.v[i - 1].id, c->items.v[i - 1].prev_layer)) {
            for (size_t j = i; j < c->items.len; ++j)
                (void) map_entity_set_layer(doc, c->items.v[j].id, c->next_layer);
            session_layer_orders_restore(doc, &pre_orders);
            return false;
        }
    }
    for (size_t i = 0; i < c->prev_orders.len; ++i) {
        const struct session_layer_order_snap *s = &c->prev_orders.v[i];
        if (!map_layer_set_items_order(doc, s->layer_id, s->items.v, s->items.len)) {
            for (size_t j = 0; j < c->items.len; ++j)
                (void) map_entity_set_layer(doc, c->items.v[j].id, c->next_layer);
            session_layer_orders_restore(doc, &pre_orders);
            return false;
        }
    }
    return true;
}

static void session_hist_ents_layer_free(void *raw)
{
    struct session_hist_ents_layer *c = raw;
    arr_free(&c->items);
    session_layer_orders_free(&c->prev_orders);
    mem_free(c);
}

static const struct hist_ops session_hist_ents_layer_ops = {
    .apply = session_hist_ents_layer_apply,
    .revert = session_hist_ents_layer_revert,
    .free = session_hist_ents_layer_free,
};

static bool session_push_entities_layer(
        const map_id *ids, size_t len, map_id layer_id, bool emit_now)
{
    if (!sess.map || !ids || !len) return false;
    const struct map_level *dst_lvl = nullptr;
    if (!map_layer_c(sess.map, layer_id, &dst_lvl)) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    locus_cleanup(htable_free) struct htable seen_layers = {0};
    struct session_hist_ents_layer *c = mem_alloc_t(c);
    c->next_layer = layer_id;
    bool saw_valid = false;

    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        enum map_kind kind = map_entity_kind(sess.map, id);
        if (kind == map_kind_nil) continue;
        saw_valid = true;
        if (!htable_put(&seen, id, 1).ok) continue;

        if (kind == map_kind_area || kind == map_kind_group || kind == map_kind_light)
            continue;
        if (kind == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(sess.map, id);
            if (!ptl || ptl->host.id != map_id_nil) continue;
        }

        map_id cur_layer = map_entity_layer_id(sess.map, id);
        const struct map_level *src_lvl = nullptr;
        const struct map_layer *src_lyr = map_layer_c(sess.map, cur_layer, &src_lvl);
        if (!src_lyr || src_lvl != dst_lvl) {
            session_hist_ents_layer_free(c);
            return false;
        }
        if (cur_layer != layer_id) {
            arr_push(&c->items, ((struct session_layer_move_item) { id, cur_layer }));
            if (htable_put(&seen_layers, cur_layer, 1).ok) {
                struct session_layer_order_snap snap = { .layer_id = cur_layer };
                arr_copy(&snap.items, &src_lyr->items);
                arr_push(&c->prev_orders, snap);
            }
        }
    }

    if (!saw_valid || !c->items.len) {
        session_hist_ents_layer_free(c);
        return saw_valid;
    }

    size_t mem_bytes = sizeof(*c)
        + c->items.len * sizeof(*c->items.v)
        + c->prev_orders.len * sizeof(*c->prev_orders.v);
    for (size_t i = 0; i < c->prev_orders.len; ++i)
        mem_bytes += c->prev_orders.v[i].items.len * sizeof(*c->prev_orders.v[i].items.v);

    session_delta_mark_begin();
    for (size_t i = 0; i < c->items.len; ++i) {
        map_id id = c->items.v[i].id;
        enum map_kind kind = map_entity_kind(sess.map, id);
        float mh = 0.0f;
        bool inf = false;
        enum session_light_domain dom = session_light_dom_none;
        if (kind == map_kind_wall) {
            const struct map_wall *w = map_wall_get_c(sess.map, id);
            enum map_wall_height wh = w ? w->style.light.height : map_wall_height_layer;
            dom = session_light_wall_dom(sess.map, c->items.v[i].prev_layer, wh, true, &mh, &inf)
                | session_light_wall_dom(sess.map, layer_id, wh, true, &mh, &inf);
        }
        else if (kind == map_kind_portal) {
            const struct map_portal *p = map_portal_get_c(sess.map, id);
            enum map_wall_height wh = session_portal_wall_height(sess.map, p);
            dom = session_light_wall_dom(sess.map, c->items.v[i].prev_layer, wh, true, &mh, &inf)
                | session_light_wall_dom(sess.map, layer_id, wh, true, &mh, &inf);
        }
        else if (kind == map_kind_text) {
            dom = session_light_dom_albedo;
        }
        else if (kind == map_kind_area_op) {
            const struct map_area_op *op = map_area_op_get_c(sess.map, id, nullptr);
            if (op) {
                struct map_area_op dst_op = *op;
                dst_op.layer_id = layer_id;
                dom = session_light_area_op_dom(sess.map, op, &mh, &inf)
                    | session_light_area_op_dom(sess.map, &dst_op, &mh, &inf);
            }
        }
        else {
            dom = session_light_caster_dom(sess.map, c->items.v[i].prev_layer, &mh, &inf)
                | session_light_caster_dom(sess.map, layer_id, &mh, &inf);
        }
        session_record_light_edit((struct session_light_edit) {
            .level_id = dst_lvl->id,
            .domains = dom,
            .inf_height = inf,
            .max_h = mh,
            .box = session_ent_light_bounds(sess.map, id),
        });
    }

    return session_push_hist(
            &session_hist_ents_layer_ops, c, str_lit("Move to Layer"), 0,
            mem_bytes,
            session_topic_entities | session_topic_history, emit_now);
}

bool session_set_entities_layer(const map_id *ids, size_t len, map_id layer_id)
{
    if (!sess.map || !ids || !len || !map_layer_c(sess.map, layer_id, nullptr))
        return false;
    session_brush_stroke_cancel_impl(true);
    return session_push_entities_layer(ids, len, layer_id, true);
}

static int session_cmp_area_op_snap(const void *pa, const void *pb)
{
    const struct session_area_op_snap *a = pa;
    const struct session_area_op_snap *b = pb;
    if (a->area_id != b->area_id) return (a->area_id < b->area_id) ? -1 : 1;
    if (a->op_ix != b->op_ix) return (a->op_ix < b->op_ix) ? -1 : 1;
    return 0;
}

static size_t session_area_op_find_ix(const struct map_area *area, map_id op_id)
{
    for (size_t i = 0; i < area->ops.len; ++i) {
        if (area->ops.v[i].id == op_id) return i;
    }
    return SIZE_MAX;
}

struct session_del_group_entry
{
    uint32_t depth;
    locus_pad(4);
    struct map_group group;
};
typedef arr(struct session_del_group_entry) session_del_group_arr;

struct session_hist_del_ents
{
    map_id level_id;
    map_brush_arr brushes;
    map_path_arr paths;
    map_wall_arr walls;
    map_portal_arr portals;
    map_object_arr objects;
    map_text_arr texts;
    map_light_arr lights;
    map_area_arr areas;
    session_area_op_snap_arr ops;
    session_del_group_arr groups;
    map_group_arr pruned_groups;
    session_layer_order_arr prev_orders;
};

static int session_del_cmp_group_depth(const void *pa, const void *pb)
{
    const struct session_del_group_entry *a = pa;
    const struct session_del_group_entry *b = pb;
    if (a->depth != b->depth) return (a->depth < b->depth) ? -1 : 1;
    if (a->group.id != b->group.id) return (a->group.id < b->group.id) ? -1 : 1;
    return 0;
}

static bool session_del_restore_empty_group(
        struct map *m, map_id level_id, const struct map_group *src)
{
    locus_cleanup(map_group_free) struct map_group copy = map_group_clone(src);
    arr_clear(&copy.members);
    return map_restore_group(m, level_id, &copy);
}

static bool session_hist_del_ents_apply(void *raw, void *doc)
{
    struct session_hist_del_ents *c = raw;
    struct map *m = doc;
    size_t n_portals = 0, n_ops = 0, n_areas = 0, n_walls = 0;
    size_t n_paths = 0, n_objs = 0, n_texts = 0, n_brushes = 0, n_lights = 0;
    size_t n_groups = 0, n_pruned = 0;

    for (; n_portals < c->portals.len; ++n_portals) {
        if (!map_del_entity(m, c->portals.v[n_portals].id)) goto fail;
    }
    for (; n_ops < c->ops.len; ++n_ops) {
        if (!map_del_entity(m, c->ops.v[n_ops].op.id)) goto fail;
    }
    for (; n_areas < c->areas.len; ++n_areas) {
        if (!map_del_entity(m, c->areas.v[n_areas].id)) goto fail;
    }
    for (; n_walls < c->walls.len; ++n_walls) {
        if (!map_del_entity(m, c->walls.v[n_walls].id)) goto fail;
    }
    for (; n_paths < c->paths.len; ++n_paths) {
        if (!map_del_entity(m, c->paths.v[n_paths].id)) goto fail;
    }
    for (; n_objs < c->objects.len; ++n_objs) {
        if (!map_del_entity(m, c->objects.v[n_objs].id)) goto fail;
    }
    for (; n_texts < c->texts.len; ++n_texts) {
        if (!map_del_entity(m, c->texts.v[n_texts].id)) goto fail;
    }
    for (; n_brushes < c->brushes.len; ++n_brushes) {
        if (!map_del_entity(m, c->brushes.v[n_brushes].id)) goto fail;
    }
    for (; n_lights < c->lights.len; ++n_lights) {
        if (!map_del_entity(m, c->lights.v[n_lights].id)) goto fail;
    }
    for (; n_groups < c->groups.len; ++n_groups) {
        size_t ix = c->groups.len - 1 - n_groups;
        if (!map_del_entity(m, c->groups.v[ix].group.id)) goto fail;
    }
    for (; n_pruned < c->pruned_groups.len; ++n_pruned) {
        if (!map_del_entity(m, c->pruned_groups.v[n_pruned].id)) goto fail;
    }
    return true;

fail:
    for (size_t i = n_pruned; i > 0; --i)
        (void) session_del_restore_empty_group(m, c->level_id, &c->pruned_groups.v[i - 1]);
    for (size_t i = n_groups; i > 0; --i) {
        size_t ix = c->groups.len - i;
        (void) session_del_restore_empty_group(m, c->level_id, &c->groups.v[ix].group);
    }
    for (size_t i = n_lights; i > 0; --i)
        (void) map_restore_light(m, c->level_id, &c->lights.v[i - 1]);
    for (size_t i = n_brushes; i > 0; --i)
        (void) map_restore_brush(m, &c->brushes.v[i - 1]);
    for (size_t i = n_texts; i > 0; --i)
        (void) map_restore_text(m, &c->texts.v[i - 1]);
    for (size_t i = n_objs; i > 0; --i)
        (void) map_restore_object(m, &c->objects.v[i - 1]);
    for (size_t i = n_paths; i > 0; --i)
        (void) map_restore_path(m, &c->paths.v[i - 1]);
    for (size_t i = n_walls; i > 0; --i)
        (void) map_restore_wall(m, &c->walls.v[i - 1]);
    for (size_t i = n_areas; i > 0; --i)
        (void) map_restore_area(m, c->level_id, &c->areas.v[i - 1]);
    for (size_t i = 0; i < n_ops; ++i) {
        const struct session_area_op_snap *s = &c->ops.v[i];
        if (map_restore_area_op(m, s->area_id, &s->op))
            (void) map_area_op_move(m, s->op.id, s->op_ix);
    }
    for (size_t i = n_portals; i > 0; --i)
        (void) map_restore_portal(m, &c->portals.v[i - 1]);
    session_layer_orders_restore(m, &c->prev_orders);
    return false;
}

static bool session_hist_del_ents_revert(void *raw, void *doc)
{
    struct session_hist_del_ents *c = raw;
    struct map *m = doc;
    size_t n_pruned = 0, n_groups = 0;
    size_t n_brushes = 0, n_paths = 0, n_walls = 0, n_objs = 0, n_texts = 0, n_lights = 0;
    size_t n_areas = 0, n_ops = 0, n_portals = 0;

    for (; n_pruned < c->pruned_groups.len; ++n_pruned) {
        const struct map_group *src =
            &c->pruned_groups.v[c->pruned_groups.len - 1 - n_pruned];
        if (!session_del_restore_empty_group(m, c->level_id, src)) goto fail;
    }
    for (; n_groups < c->groups.len; ++n_groups) {
        if (!session_del_restore_empty_group(
                m, c->level_id, &c->groups.v[n_groups].group))
            goto fail;
    }
    for (; n_brushes < c->brushes.len; ++n_brushes) {
        if (!map_restore_brush(m, &c->brushes.v[n_brushes])) goto fail;
    }
    for (; n_paths < c->paths.len; ++n_paths) {
        if (!map_restore_path(m, &c->paths.v[n_paths])) goto fail;
    }
    for (; n_walls < c->walls.len; ++n_walls) {
        if (!map_restore_wall(m, &c->walls.v[n_walls])) goto fail;
    }
    for (; n_objs < c->objects.len; ++n_objs) {
        if (!map_restore_object(m, &c->objects.v[n_objs])) goto fail;
    }
    for (; n_texts < c->texts.len; ++n_texts) {
        if (!map_restore_text(m, &c->texts.v[n_texts])) goto fail;
    }
    for (; n_lights < c->lights.len; ++n_lights) {
        if (!map_restore_light(m, c->level_id, &c->lights.v[n_lights])) goto fail;
    }
    for (; n_areas < c->areas.len; ++n_areas) {
        if (!map_restore_area(m, c->level_id, &c->areas.v[n_areas])) goto fail;
    }
    for (; n_ops < c->ops.len; ++n_ops) {
        const struct session_area_op_snap *s = &c->ops.v[n_ops];
        if (!map_restore_area_op(m, s->area_id, &s->op)) goto fail;
        if (!map_area_op_move(m, s->op.id, s->op_ix)) {
            n_ops++;
            goto fail;
        }
    }
    for (; n_portals < c->portals.len; ++n_portals) {
        if (!map_restore_portal(m, &c->portals.v[n_portals])) goto fail;
    }
    session_layer_orders_restore(m, &c->prev_orders);
    return true;

fail:
    for (size_t i = n_portals; i > 0; --i) (void) map_del_entity(m, c->portals.v[i - 1].id);
    for (size_t i = n_ops; i > 0; --i) (void) map_del_entity(m, c->ops.v[i - 1].op.id);
    for (size_t i = n_areas; i > 0; --i) (void) map_del_entity(m, c->areas.v[i - 1].id);
    for (size_t i = n_lights; i > 0; --i) (void) map_del_entity(m, c->lights.v[i - 1].id);
    for (size_t i = n_texts; i > 0; --i) (void) map_del_entity(m, c->texts.v[i - 1].id);
    for (size_t i = n_objs; i > 0; --i) (void) map_del_entity(m, c->objects.v[i - 1].id);
    for (size_t i = n_walls; i > 0; --i) (void) map_del_entity(m, c->walls.v[i - 1].id);
    for (size_t i = n_paths; i > 0; --i) (void) map_del_entity(m, c->paths.v[i - 1].id);
    for (size_t i = n_brushes; i > 0; --i) (void) map_del_entity(m, c->brushes.v[i - 1].id);
    for (size_t i = n_groups; i > 0; --i)
        (void) map_del_entity(m, c->groups.v[i - 1].group.id);
    for (size_t i = n_pruned; i > 0; --i) {
        size_t ix = c->pruned_groups.len - i;
        (void) map_del_entity(m, c->pruned_groups.v[ix].id);
    }
    return false;
}

static void session_hist_del_ents_free(void *raw)
{
    struct session_hist_del_ents *c = raw;
    session_delta_mark_begin();
    for (size_t i = 0; i < c->brushes.len; ++i) map_brush_free(&c->brushes.v[i]);
    for (size_t i = 0; i < c->paths.len; ++i) map_path_free(&c->paths.v[i]);
    for (size_t i = 0; i < c->walls.len; ++i) map_wall_free(&c->walls.v[i]);
    for (size_t i = 0; i < c->portals.len; ++i) map_portal_free(&c->portals.v[i]);
    for (size_t i = 0; i < c->objects.len; ++i) map_object_free(&c->objects.v[i]);
    for (size_t i = 0; i < c->texts.len; ++i) map_text_free(&c->texts.v[i]);
    for (size_t i = 0; i < c->lights.len; ++i) map_light_free(&c->lights.v[i]);
    for (size_t i = 0; i < c->areas.len; ++i) map_area_free(&c->areas.v[i]);
    for (size_t i = 0; i < c->ops.len; ++i) map_area_op_free(&c->ops.v[i].op);
    for (size_t i = 0; i < c->groups.len; ++i) map_group_free(&c->groups.v[i].group);
    for (size_t i = 0; i < c->pruned_groups.len; ++i)
        map_group_free(&c->pruned_groups.v[i]);
    arr_free(&c->brushes);
    arr_free(&c->paths);
    arr_free(&c->walls);
    arr_free(&c->portals);
    arr_free(&c->objects);
    arr_free(&c->texts);
    arr_free(&c->lights);
    arr_free(&c->areas);
    arr_free(&c->ops);
    arr_free(&c->groups);
    arr_free(&c->pruned_groups);
    session_layer_orders_free(&c->prev_orders);
    mem_free(c);
}

static const struct hist_ops session_hist_del_ents_ops = {
    .apply = session_hist_del_ents_apply,
    .revert = session_hist_del_ents_revert,
    .free = session_hist_del_ents_free,
};

static void session_del_collect_portals(
        struct session_hist_del_ents *c, struct htable *seen, const map_portal_ref_arr *refs)
{
    for (size_t j = 0; j < refs->len; ++j) {
        const struct map_portal *ptl = refs->v[j];
        if (htable_put(seen, ptl->id, 1).ok)
            arr_push(&c->portals, map_portal_clone(ptl));
    }
}

static bool session_del_collect_one(
        struct session_hist_del_ents *c, struct htable *seen, map_id id, uint32_t depth)
{
    enum map_kind kind = map_entity_kind(sess.map, id);
    if (kind == map_kind_nil || !htable_put(seen, id, 1).ok) return true;

    map_id lvl_id = map_entity_level_id(sess.map, id);
    if (!c->level_id) c->level_id = lvl_id;
    else if (lvl_id != c->level_id) return false;

    if (kind == map_kind_brush) {
        arr_push(&c->brushes, map_brush_clone(map_brush_get_c(sess.map, id)));
    }
    else if (kind == map_kind_path) {
        arr_push(&c->paths, map_path_clone(map_path_get_c(sess.map, id)));
    }
    else if (kind == map_kind_wall) {
        arr_push(&c->walls, map_wall_clone(map_wall_get_c(sess.map, id)));
    }
    else if (kind == map_kind_object) {
        arr_push(&c->objects, map_object_clone(map_object_get_c(sess.map, id)));
    }
    else if (kind == map_kind_text) {
        arr_push(&c->texts, map_text_clone(map_text_get_c(sess.map, id)));
    }
    else if (kind == map_kind_light) {
        arr_push(&c->lights, map_light_clone(map_light_get_c(sess.map, id)));
    }
    else if (kind == map_kind_area) {
        arr_push(&c->areas, map_area_clone(map_area_get_c(sess.map, id)));
    }
    else if (kind == map_kind_area_op) {
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(sess.map, id, &area);
        arr_push(&c->ops, ((struct session_area_op_snap) {
            .area_id = area->id,
            .op_ix = session_area_op_find_ix(area, id),
            .op = map_area_op_clone(op),
        }));
    }
    else if (kind == map_kind_group) {
        if (depth >= map_group_max_depth) return false;
        const struct map_group *g = map_group_get_c(sess.map, id);
        arr_push(&c->groups, ((struct session_del_group_entry) {
            .depth = map_group_ancestor_depth(sess.map, id),
            .group = map_group_clone(g),
        }));
        for (size_t k = 0; k < g->members.len; ++k) {
            if (!session_del_collect_one(c, seen, g->members.v[k], depth + 1))
                return false;
        }
    }
    else {
        arr_push(&c->portals, map_portal_clone(map_portal_get_c(sess.map, id)));
    }
    return true;
}

static void session_del_collect_pruned_groups(
        struct session_hist_del_ents *c, struct htable *seen)
{
    const struct map_level *lvl = map_level_c(sess.map, c->level_id);
    if (!lvl) return;

    bool progress = true;
    while (progress) {
        progress = false;
        for (size_t i = 0; i < lvl->groups.len; ++i) {
            const struct map_group *g = &lvl->groups.v[i];
            if (!g->members.len || htable_get(seen, g->id).ok) continue;

            bool all_gone = true;
            for (size_t j = 0; j < g->members.len; ++j) {
                if (!htable_get(seen, g->members.v[j]).ok) {
                    all_gone = false;
                    break;
                }
            }
            if (!all_gone) continue;
            (void) htable_put(seen, g->id, 1);
            arr_push(&c->pruned_groups, map_group_clone(g));
            progress = true;
        }
    }
}

static void session_del_snap_layer(
        struct htable *seen_layers, map_id lid, session_layer_order_arr *out)
{
    if (lid && htable_put(seen_layers, lid, 1).ok)
        session_layer_orders_snap_push(sess.map, lid, out);
}

bool session_del_entities(const map_id *ids, size_t len)
{
    if (!sess.map || !ids || !len) return false;
    session_brush_stroke_cancel_impl(true);

    locus_cleanup(htable_free) struct htable seen = {0};
    struct session_hist_del_ents *c = mem_alloc_t(c);

    for (size_t i = 0; i < len; ++i) {
        if (!session_del_collect_one(c, &seen, ids[i], 0)) {
            session_hist_del_ents_free(c);
            return false;
        }
    }

    // Drop individual ops whose parent area is already marked for deletion.
    for (size_t i = 0; i < c->ops.len; ) {
        if (htable_get(&seen, c->ops.v[i].area_id).ok) {
            map_area_op_free(&c->ops.v[i].op);
            arr_erase(&c->ops, i);
        }
        else {
            ++i;
        }
    }
    arr_sort(&c->ops, session_cmp_area_op_snap);
    arr_sort(&c->groups, session_del_cmp_group_depth);

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    for (size_t i = 0; i < c->walls.len; ++i) {
        map_wall_portals_collect(sess.map, c->walls.v[i].id, &anchored);
        session_del_collect_portals(c, &seen, &anchored);
    }
    for (size_t i = 0; i < c->areas.len; ++i) {
        map_area_portals_collect(sess.map, c->areas.v[i].id, &anchored);
        session_del_collect_portals(c, &seen, &anchored);
    }
    for (size_t i = 0; i < c->ops.len; ++i) {
        if (c->ops.v[i].op.kind != map_area_op_wall) continue;
        map_host_portals_collect(sess.map, c->ops.v[i].op.id, 0, &anchored);
        session_del_collect_portals(c, &seen, &anchored);
    }

    session_del_collect_pruned_groups(c, &seen);

    locus_cleanup(htable_free) struct htable seen_layers = {0};
    session_delta_mark_begin();
    for (size_t i = 0; i < c->brushes.len; ++i)
        session_del_snap_layer(&seen_layers, c->brushes.v[i].layer_id, &c->prev_orders);
    for (size_t i = 0; i < c->paths.len; ++i)
        session_del_snap_layer(&seen_layers, c->paths.v[i].layer_id, &c->prev_orders);
    for (size_t i = 0; i < c->walls.len; ++i)
        session_del_snap_layer(&seen_layers, c->walls.v[i].layer_id, &c->prev_orders);
    for (size_t i = 0; i < c->portals.len; ++i) {
        if (c->portals.v[i].host.id == map_id_nil)
            session_del_snap_layer(&seen_layers, c->portals.v[i].layer_id, &c->prev_orders);
    }
    for (size_t i = 0; i < c->objects.len; ++i)
        session_del_snap_layer(&seen_layers, c->objects.v[i].layer_id, &c->prev_orders);
    for (size_t i = 0; i < c->texts.len; ++i)
        session_del_snap_layer(&seen_layers, c->texts.v[i].layer_id, &c->prev_orders);
    for (size_t i = 0; i < c->ops.len; ++i)
        session_del_snap_layer(&seen_layers, c->ops.v[i].op.layer_id, &c->prev_orders);
    for (size_t i = 0; i < c->areas.len; ++i) {
        for (size_t j = 0; j < c->areas.v[i].ops.len; ++j)
            session_del_snap_layer(&seen_layers, c->areas.v[i].ops.v[j].layer_id, &c->prev_orders);
    }

    size_t total = c->brushes.len + c->paths.len + c->walls.len + c->portals.len
        + c->objects.len + c->texts.len + c->lights.len
        + c->areas.len + c->ops.len + c->groups.len;
    if (!total) {
        session_hist_del_ents_free(c);
        return false;
    }

    uint32_t topics = session_topic_entities | session_topic_history;
    if (c->lights.len > 0) topics |= session_topic_lights;

    session_delta_mark_begin();
    for (size_t i = 0; i < c->brushes.len; ++i)
        session_record_ent_light_edit(sess.map, c->brushes.v[i].id, bbox_nil());
    for (size_t i = 0; i < c->paths.len; ++i)
        session_record_ent_light_edit(sess.map, c->paths.v[i].id, bbox_nil());
    for (size_t i = 0; i < c->walls.len; ++i)
        session_record_ent_light_edit(sess.map, c->walls.v[i].id, bbox_nil());
    for (size_t i = 0; i < c->portals.len; ++i)
        session_record_ent_light_edit(sess.map, c->portals.v[i].id, bbox_nil());
    for (size_t i = 0; i < c->objects.len; ++i)
        session_record_ent_light_edit(sess.map, c->objects.v[i].id, bbox_nil());
    for (size_t i = 0; i < c->texts.len; ++i)
        session_record_ent_light_edit(sess.map, c->texts.v[i].id, bbox_nil());
    for (size_t i = 0; i < c->lights.len; ++i)
        session_record_ent_light_edit(sess.map, c->lights.v[i].id, bbox_nil());
    for (size_t i = 0; i < c->areas.len; ++i)
        session_record_ent_light_edit(sess.map, c->areas.v[i].id, bbox_nil());
    for (size_t i = 0; i < c->ops.len; ++i)
        session_record_ent_light_edit(sess.map, c->ops.v[i].op.id, bbox_nil());

    size_t brush_bytes = c->brushes.len * sizeof(*c->brushes.v);
    session_delta_mark_begin();
    for (size_t i = 0; i < c->brushes.len; ++i)
        brush_bytes += session_brush_mem_bytes(&c->brushes.v[i]);

    struct str lbl = total == 1 ? str_lit("Delete Entity") : str_lit("Delete Entities");
    return session_push_hist(
            &session_hist_del_ents_ops, c, lbl, 0,
            sizeof(*c) + brush_bytes + c->paths.len * sizeof(*c->paths.v)
                + c->walls.len * sizeof(*c->walls.v)
                + c->portals.len * sizeof(*c->portals.v)
                + c->objects.len * sizeof(*c->objects.v)
                + c->texts.len * sizeof(*c->texts.v)
                + c->lights.len * sizeof(*c->lights.v)
                + c->areas.len * sizeof(*c->areas.v)
                + c->ops.len * sizeof(*c->ops.v)
                + c->groups.len * sizeof(*c->groups.v)
                + c->pruned_groups.len * sizeof(*c->pruned_groups.v),
            topics, true);
}

