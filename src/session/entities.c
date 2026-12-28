/* entities.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// add entity
// -----------------------------------------------------------------------------

struct session_hist_add_entity
{
    enum map_kind kind;
    map_id layer_id;
    map_id id;
    bool has_id;
    union
    {
        struct map_path path;
        struct map_wall wall;
        struct map_portal portal;
    } snap;
};

static bool session_hist_add_apply(void *raw, void *doc)
{
    struct session_hist_add_entity *c = raw;
    struct map *m = doc;

    if (c->has_id) {
        if (c->kind == map_kind_path)   return map_restore_path(m, &c->snap.path);
        if (c->kind == map_kind_wall)   return map_restore_wall(m, &c->snap.wall);
        return map_restore_portal(m, &c->snap.portal);
    }

    if (c->kind == map_kind_path) {
        c->id = map_add_path(m, c->layer_id, &c->snap.path);
        if (!c->id) return false;
        map_path_free(&c->snap.path);
        c->snap.path = map_path_clone(map_path_get_c(m, c->id));
    }
    else if (c->kind == map_kind_wall) {
        c->id = map_add_wall(m, c->layer_id, &c->snap.wall);
        if (!c->id) return false;
        map_wall_free(&c->snap.wall);
        c->snap.wall = map_wall_clone(map_wall_get_c(m, c->id));
    }
    else {
        c->id = map_add_portal(m, c->layer_id, &c->snap.portal);
        if (!c->id) return false;
        map_portal_free(&c->snap.portal);
        c->snap.portal = map_portal_clone(map_portal_get_c(m, c->id));
    }
    c->has_id = true;
    return true;
}

static bool session_hist_add_revert(void *raw, void *doc)
{
    struct session_hist_add_entity *c = raw;
    return map_del_entity(doc, c->id);
}

static void session_hist_add_free(void *raw)
{
    struct session_hist_add_entity *c = raw;
    if (c->kind == map_kind_path)   map_path_free(&c->snap.path);
    if (c->kind == map_kind_wall)   map_wall_free(&c->snap.wall);
    if (c->kind == map_kind_portal) map_portal_free(&c->snap.portal);
    mem_free(c);
}

static size_t session_hist_add_size(const void *raw)
{
    const struct session_hist_add_entity *c = raw;
    size_t extra = 0;
    if (c->kind == map_kind_path) {
        extra = c->snap.path.curve.pts.len * sizeof(*c->snap.path.curve.pts.v)
            + c->snap.path.curve.segs.len * sizeof(*c->snap.path.curve.segs.v);
    }
    else if (c->kind == map_kind_wall) {
        extra = c->snap.wall.curve.pts.len * sizeof(*c->snap.wall.curve.pts.v)
            + c->snap.wall.curve.segs.len * sizeof(*c->snap.wall.curve.segs.v);
    }
    return sizeof(*c) + extra;
}

static const struct hist_ops session_hist_add_ops = {
    .apply = session_hist_add_apply,
    .revert = session_hist_add_revert,
    .free = session_hist_add_free,
    .size_bytes = session_hist_add_size,
};

static map_id session_push_add_path(map_id layer_id, const struct map_path *src, bool emit_now)
{
    if (!sess.map || !src || !map_path_valid(src)) return map_id_nil;
    if (!map_layer_c(sess.map, layer_id, nullptr) || !bbox_valid(map_path_bounds(src)))
        return map_id_nil;

    struct session_hist_add_entity *c = mem_alloc_t(c);
    c->kind = map_kind_path;
    c->layer_id = layer_id;
    c->snap.path = map_path_clone(src);
    if (!session_push_hist(
            &session_hist_add_ops, c, str_lit("Add Path"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, emit_now))
    {
        return map_id_nil;
    }
    return c->id;
}

static map_id session_push_add_wall(map_id layer_id, const struct map_wall *src, bool emit_now)
{
    if (!sess.map || !src || !map_wall_valid(src)) return map_id_nil;
    if (!map_layer_c(sess.map, layer_id, nullptr) || !bbox_valid(map_wall_bounds(src)))
        return map_id_nil;

    struct session_hist_add_entity *c = mem_alloc_t(c);
    c->kind = map_kind_wall;
    c->layer_id = layer_id;
    c->snap.wall = map_wall_clone(src);
    if (!session_push_hist(
            &session_hist_add_ops, c, str_lit("Add Wall"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, emit_now))
    {
        return map_id_nil;
    }
    return c->id;
}

map_id session_add_path(map_id layer_id, const struct map_path *src)
{
    return session_push_add_path(layer_id, src, true);
}

map_id session_add_wall(map_id layer_id, const struct map_wall *src)
{
    return session_push_add_wall(layer_id, src, true);
}

map_id session_add_portal(map_id layer_id, const struct map_portal *src)
{
    if (!sess.map || !src || !map_portal_valid(src)) return map_id_nil;

    struct map_wall host_tmp = {0};
    const struct map_wall *host = nullptr;
    if (src->host.id != map_id_nil) {
        if (!map_resolve_portal_host(sess.map, src, &host_tmp, &host)) return map_id_nil;
        layer_id = host->layer_id;
    }
    else if (!map_layer_c(sess.map, layer_id, nullptr)) {
        return map_id_nil;
    }
    if (!bbox_valid(map_portal_bounds(src, host))) return map_id_nil;

    struct session_hist_add_entity *c = mem_alloc_t(c);
    c->kind = map_kind_portal;
    c->layer_id = layer_id;
    c->snap.portal = map_portal_clone(src);
    if (!session_push_hist(
            &session_hist_add_ops, c, str_lit("Add Portal"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, true))
    {
        return map_id_nil;
    }
    return c->id;
}


// -----------------------------------------------------------------------------
// move entities
// -----------------------------------------------------------------------------

struct session_move_area
{
    struct pt origin;
    arr(struct map_curve) curves;
};

static void session_move_area_free(struct session_move_area *a)
{
    for (size_t i = 0; i < a->curves.len; ++i)
        map_curve_free(&a->curves.v[i]);
    arr_free(&a->curves);
    *a = (struct session_move_area) {0};
}

static struct session_move_area session_move_area_snap(const struct map_area *a)
{
    struct session_move_area dst = { .origin = a->origin };
    arr_reserve(&dst.curves, a->rings.len);
    for (size_t i = 0; i < a->rings.len; ++i)
        arr_push(&dst.curves, map_curve_clone(&a->rings.v[i].curve));
    return dst;
}

struct session_move_item
{
    map_id id;
    union
    {
        struct map_curve curve;
        struct pt pos;
        struct session_move_area area;
    } prev, next;
};

struct session_hist_move_ents
{
    arr(struct session_move_item) items;
};

static bool session_area_op_bounds_ok(
        const struct map_area *area, const struct map_area_op *op)
{
    struct bbox abb = map_area_bounds(area);
    if (!bbox_valid(abb)) return false;
    struct bbox obb = map_area_op_bounds(area, op);
    if (!bbox_valid(obb)) return false;
    if (bbox_is_nil(obb) && (op->kind != map_area_op_floor || !bbox_is_nil(abb)))
        return false;
    return true;
}

static bool session_move_item_apply(
        struct map *m, const struct session_move_item *it, bool use_next)
{
    enum map_kind kind = map_id_kind(it->id);
    if (kind == map_kind_path) {
        struct map_path *p = map_path_get(m, it->id);
        if (!p) return false;
        map_curve_free(&p->curve);
        p->curve = map_curve_clone(use_next ? &it->next.curve : &it->prev.curve);
        return true;
    }
    if (kind == map_kind_wall) {
        struct map_wall *w = map_wall_get(m, it->id);
        if (!w) return false;
        map_curve_free(&w->curve);
        w->curve = map_curve_clone(use_next ? &it->next.curve : &it->prev.curve);
        return true;
    }
    if (kind == map_kind_area) {
        struct map_area *a = map_area_get(m, it->id);
        const struct session_move_area *src = use_next ? &it->next.area : &it->prev.area;
        if (!a || a->rings.len != src->curves.len) return false;
        a->origin = src->origin;
        for (size_t k = 0; k < a->rings.len; ++k) {
            map_curve_free(&a->rings.v[k].curve);
            a->rings.v[k].curve = map_curve_clone(&src->curves.v[k]);
        }
        return true;
    }
    if (kind == map_kind_object) {
        struct map_object *o = map_object_get(m, it->id);
        if (!o) return false;
        o->pos = use_next ? it->next.pos : it->prev.pos;
        return true;
    }
    if (kind == map_kind_text) {
        struct map_text *t = map_text_get(m, it->id);
        if (!t) return false;
        t->pos = use_next ? it->next.pos : it->prev.pos;
        return true;
    }
    if (kind == map_kind_light) {
        struct map_light *l = map_light_get(m, it->id);
        if (!l) return false;
        l->pos = use_next ? it->next.pos : it->prev.pos;
        return true;
    }

    struct map_portal *ptl = map_portal_get(m, it->id);
    if (!ptl) return false;
    ptl->pos = use_next ? it->next.pos : it->prev.pos;
    return true;
}

static bool session_hist_move_ents_set(struct session_hist_move_ents *c, struct map *m, bool use_next)
{
    size_t rollback_n = 0;
    for (size_t i = 0; i < c->items.len; ++i) {
        const struct session_move_item *it = &c->items.v[i];
        if (!session_move_item_apply(m, it, use_next)) {
            rollback_n = i;
            goto fail;
        }
        if (!map_entity_sync_spatial(m, it->id)) {
            rollback_n = i + 1;
            goto fail;
        }
    }
    return true;

fail:
    for (size_t j = rollback_n; j-- > 0; ) {
        const struct session_move_item *it = &c->items.v[j];
        if (session_move_item_apply(m, it, !use_next))
            (void) map_entity_sync_spatial(m, it->id);
    }
    return false;
}

static bool session_hist_move_ents_apply(void *raw, void *doc)
{
    return session_hist_move_ents_set(raw, doc, true);
}

static bool session_hist_move_ents_revert(void *raw, void *doc)
{
    return session_hist_move_ents_set(raw, doc, false);
}

static bool session_hist_move_ents_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_move_ents *p = prev_raw;
    struct session_hist_move_ents *n = next_raw;
    if (p->items.len != n->items.len) return false;
    for (size_t i = 0; i < p->items.len; ++i) {
        if (p->items.v[i].id != n->items.v[i].id) return false;
    }
    for (size_t i = 0; i < p->items.len; ++i) {
        enum map_kind kind = map_id_kind(p->items.v[i].id);
        if (kind == map_kind_portal || kind == map_kind_object ||
            kind == map_kind_text || kind == map_kind_light)
        {
            p->items.v[i].next.pos = n->items.v[i].next.pos;
        }
        else if (kind == map_kind_area) {
            session_move_area_free(&p->items.v[i].next.area);
            p->items.v[i].next.area = n->items.v[i].next.area;
            n->items.v[i].next.area = (struct session_move_area) {0};
        }
        else {
            map_curve_free(&p->items.v[i].next.curve);
            p->items.v[i].next.curve = n->items.v[i].next.curve;
            n->items.v[i].next.curve = (struct map_curve) {0};
        }
    }
    return true;
}

static void session_hist_move_ents_free(void *raw)
{
    struct session_hist_move_ents *c = raw;
    for (size_t i = 0; i < c->items.len; ++i) {
        enum map_kind kind = map_id_kind(c->items.v[i].id);
        if (kind == map_kind_area) {
            session_move_area_free(&c->items.v[i].prev.area);
            session_move_area_free(&c->items.v[i].next.area);
        }
        else if (kind != map_kind_portal && kind != map_kind_object &&
                 kind != map_kind_text && kind != map_kind_light)
        {
            map_curve_free(&c->items.v[i].prev.curve);
            map_curve_free(&c->items.v[i].next.curve);
        }
    }
    arr_free(&c->items);
    mem_free(c);
}

static const struct hist_ops session_hist_move_ents_ops = {
    .apply = session_hist_move_ents_apply,
    .revert = session_hist_move_ents_revert,
    .coalesce = session_hist_move_ents_coalesce,
    .free = session_hist_move_ents_free,
};

static bool session_move_collect_area(
        struct session_hist_move_ents *c, map_id id, double dx, double dy)
{
    const struct map_area *area = map_area_get_c(sess.map, id);
    if (!area) return true;

    locus_cleanup(map_area_free) struct map_area shifted = map_area_clone(area);
    if (!map_area_shift(&shifted, dx, dy) || !bbox_valid(map_area_bounds(&shifted)))
        return false;

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    for (size_t k = 0; k < shifted.ops.len; ++k) {
        const struct map_area_op *op = &shifted.ops.v[k];
        if (!session_area_op_bounds_ok(&shifted, op)) return false;
        if (op->kind != map_area_op_wall) continue;
        map_host_portals_collect(sess.map, op->id, 0, &anchored);
        for (size_t j = 0; j < anchored.len; ++j) {
            const struct map_portal *ptl = anchored.v[j];
            const struct map_area_ring *ring =
                map_area_ring_find_c(&shifted, ptl->host.ring);
            if (!ring) return false;
            struct map_wall wall_view = map_area_op_wall_view(op, ring);
            if (!bbox_valid(map_portal_bounds(ptl, &wall_view))) return false;
        }
    }
    arr_push(&c->items, ((struct session_move_item) {
        .id = id,
        .prev.area = session_move_area_snap(area),
        .next.area = session_move_area_snap(&shifted),
    }));
    return true;
}

static bool session_move_collect_leaf(
        struct session_hist_move_ents *c, struct htable *seen,
        map_id id, double dx, double dy, bool *saw_valid)
{
    enum map_kind kind = map_entity_kind(sess.map, id);
    if (kind == map_kind_nil) return true;
    *saw_valid = true;
    if (!htable_put(seen, id, 1).ok) return true;
    if (kind == map_kind_area_op || kind == map_kind_brush) return true;

    if (kind == map_kind_area)
        return session_move_collect_area(c, id, dx, dy);

    if (kind == map_kind_portal) {
        const struct map_portal *ptl = map_portal_get_c(sess.map, id);
        if (!ptl || ptl->host.id != map_id_nil) return true;
        struct pt next_pos = pt_add(ptl->pos, make_pt(dx, dy));
        struct map_portal probe = *ptl;
        probe.pos = next_pos;
        if (!pt_finite(next_pos) || !bbox_valid(map_portal_bounds(&probe, nullptr)))
            return false;
        arr_push(&c->items, ((struct session_move_item) {
            .id = id, .prev.pos = ptl->pos, .next.pos = next_pos,
        }));
        return true;
    }

    if (kind == map_kind_object) {
        const struct map_object *obj = map_object_get_c(sess.map, id);
        if (!obj) return true;
        struct pt next_pos = pt_add(obj->pos, make_pt(dx, dy));
        struct map_object probe = *obj;
        probe.pos = next_pos;
        if (!pt_finite(next_pos) || !bbox_valid(map_object_bounds(&probe)))
            return false;
        arr_push(&c->items, ((struct session_move_item) {
            .id = id, .prev.pos = obj->pos, .next.pos = next_pos,
        }));
        return true;
    }

    if (kind == map_kind_text) {
        const struct map_text *txt = map_text_get_c(sess.map, id);
        if (!txt) return true;
        struct pt next_pos = pt_add(txt->pos, make_pt(dx, dy));
        struct map_text probe = *txt;
        probe.pos = next_pos;
        if (!pt_finite(next_pos) || !bbox_valid(map_text_bounds(&probe)))
            return false;
        arr_push(&c->items, ((struct session_move_item) {
            .id = id, .prev.pos = txt->pos, .next.pos = next_pos,
        }));
        return true;
    }

    if (kind == map_kind_light) {
        const struct map_light *l = map_light_get_c(sess.map, id);
        if (!l) return true;
        struct pt next_pos = pt_add(l->pos, make_pt(dx, dy));
        struct map_light probe = *l;
        probe.pos = next_pos;
        if (!pt_finite(next_pos) || !bbox_valid(map_light_bounds(&probe)))
            return false;
        arr_push(&c->items, ((struct session_move_item) {
            .id = id, .prev.pos = l->pos, .next.pos = next_pos,
        }));
        return true;
    }

    const struct map_curve *cur = map_entity_curve_c(sess.map, id);
    struct map_curve shifted = map_curve_clone(cur);
    if (!map_curve_shift(&shifted, dx, dy) ||
        !map_entity_curve_bounds_ok(sess.map, id, &shifted))
    {
        map_curve_free(&shifted);
        return false;
    }
    arr_push(&c->items, ((struct session_move_item) {
        .id = id, .prev.curve = map_curve_clone(cur), .next.curve = shifted,
    }));
    return true;
}

bool session_move_entities(
        const map_id *ids, size_t len, double dx, double dy, uint64_t coalesce_key)
{
    if (!sess.map || !ids || !len || !isfinite(dx) || !isfinite(dy)) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    struct session_hist_move_ents *c = mem_alloc_t(c);
    bool saw_valid = false;

    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        if (map_entity_kind(sess.map, id) == map_kind_group) {
            saw_valid = true;
            map_group_collect_leaves(sess.map, id, &leaves);
            for (size_t j = 0; j < leaves.len; ++j) {
                if (!session_move_collect_leaf(c, &seen, leaves.v[j], dx, dy, &saw_valid)) {
                    session_hist_move_ents_free(c);
                    return false;
                }
            }
            continue;
        }
        if (!session_move_collect_leaf(c, &seen, id, dx, dy, &saw_valid)) {
            session_hist_move_ents_free(c);
            return false;
        }
    }

    if (!saw_valid || !c->items.len || (dx == 0.0 && dy == 0.0)) {
        session_hist_move_ents_free(c);
        return saw_valid;
    }

    bool moved_non_light = false;
    bool moved_light = false;
    for (size_t i = 0; i < c->items.len; ++i) {
        if (map_id_kind(c->items.v[i].id) == map_kind_light)
            moved_light = true;
        else
            moved_non_light = true;
    }

    uint32_t topics = session_topic_history;
    if (moved_non_light) topics |= session_topic_entities;
    if (moved_light) topics |= session_topic_lights;

    struct str lbl = c->items.len == 1 ? str_lit("Move Entity") : str_lit("Move Entities");
    return session_push_hist(
            &session_hist_move_ents_ops, c, lbl, coalesce_key,
            sizeof(*c) + c->items.len * sizeof(*c->items.v),
            topics, true);
}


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

    return session_push_hist(
            &session_hist_ents_layer_ops, c, str_lit("Move to Layer"), 0,
            mem_bytes,
            session_topic_entities | session_topic_history, emit_now);
}

bool session_set_entities_layer(const map_id *ids, size_t len, map_id layer_id)
{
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

static uint32_t session_del_group_depth(const struct map *m, map_id group_id)
{
    uint32_t d = 0;
    const struct map_group *g = map_group_get_c(m, group_id);
    while (g && g->group_id != map_id_nil && d < map_group_max_depth) {
        d++;
        g = map_group_get_c(m, g->group_id);
    }
    return d;
}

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
            .depth = session_del_group_depth(sess.map, id),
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

bool session_del_entities(const map_id *ids, size_t len)
{
    if (!sess.map || !ids || !len) return false;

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
    for (size_t i = 0; i < c->brushes.len; ++i) {
        map_id lid = c->brushes.v[i].layer_id;
        if (lid && htable_put(&seen_layers, lid, 1).ok)
            session_layer_orders_snap_push(sess.map, lid, &c->prev_orders);
    }
    for (size_t i = 0; i < c->paths.len; ++i) {
        map_id lid = c->paths.v[i].layer_id;
        if (lid && htable_put(&seen_layers, lid, 1).ok)
            session_layer_orders_snap_push(sess.map, lid, &c->prev_orders);
    }
    for (size_t i = 0; i < c->walls.len; ++i) {
        map_id lid = c->walls.v[i].layer_id;
        if (lid && htable_put(&seen_layers, lid, 1).ok)
            session_layer_orders_snap_push(sess.map, lid, &c->prev_orders);
    }
    for (size_t i = 0; i < c->portals.len; ++i) {
        if (c->portals.v[i].host.id != map_id_nil) continue;
        map_id lid = c->portals.v[i].layer_id;
        if (lid && htable_put(&seen_layers, lid, 1).ok)
            session_layer_orders_snap_push(sess.map, lid, &c->prev_orders);
    }
    for (size_t i = 0; i < c->objects.len; ++i) {
        map_id lid = c->objects.v[i].layer_id;
        if (lid && htable_put(&seen_layers, lid, 1).ok)
            session_layer_orders_snap_push(sess.map, lid, &c->prev_orders);
    }
    for (size_t i = 0; i < c->texts.len; ++i) {
        map_id lid = c->texts.v[i].layer_id;
        if (lid && htable_put(&seen_layers, lid, 1).ok)
            session_layer_orders_snap_push(sess.map, lid, &c->prev_orders);
    }
    for (size_t i = 0; i < c->ops.len; ++i) {
        map_id lid = c->ops.v[i].op.layer_id;
        if (lid && htable_put(&seen_layers, lid, 1).ok)
            session_layer_orders_snap_push(sess.map, lid, &c->prev_orders);
    }
    for (size_t i = 0; i < c->areas.len; ++i) {
        for (size_t j = 0; j < c->areas.v[i].ops.len; ++j) {
            map_id lid = c->areas.v[i].ops.v[j].layer_id;
            if (lid && htable_put(&seen_layers, lid, 1).ok)
                session_layer_orders_snap_push(sess.map, lid, &c->prev_orders);
        }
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

    size_t brush_bytes = c->brushes.len * sizeof(*c->brushes.v);
    for (size_t i = 0; i < c->brushes.len; ++i) {
        brush_bytes += c->brushes.v[i].chunks.len
            * (sizeof(*c->brushes.v[i].chunks.v) + sizeof(*c->brushes.v[i].chunks.v[0]));
    }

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
