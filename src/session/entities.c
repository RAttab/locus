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

    float mh = 0.0f;
    bool inf = false;
    enum session_light_domain dom = session_light_caster_dom(sess.map, layer_id, &mh, &inf);
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, layer_id),
        .domains = dom,
        .inf_height = inf,
        .max_h = mh,
        .box = map_path_bounds(src),
    });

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

    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, layer_id),
        .domains = session_light_wall_dom(sess.map, layer_id, true),
        .box = map_wall_bounds(src),
    });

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
    struct bbox pbb = map_portal_bounds(src, host);
    if (!bbox_valid(pbb)) return map_id_nil;

    struct session_hist_add_entity *c = mem_alloc_t(c);
    c->kind = map_kind_portal;
    c->layer_id = layer_id;
    c->snap.portal = map_portal_clone(src);

    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, layer_id),
        .domains = session_light_wall_dom(sess.map, layer_id, true),
        .box = pbb,
    });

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
        map_id id = c->items.v[i].id;
        session_val_track(id);
        if (map_id_kind(id) == map_kind_light) {
            const struct map_light *l = map_light_get_c(sess.map, id);
            struct bbox pbb = l ? session_light_reach_box(l) : map_entity_bounds(sess.map, id);
            struct bbox nbb = bbox_is_nil(pbb)
                ? bbox_nil()
                : make_bbox(pbb.x0 + dx, pbb.y0 + dy, pbb.x1 + dx, pbb.y1 + dy);
            struct bbox ubb = bbox_is_nil(pbb) ? bbox_nil() : bbox_union(pbb, nbb);
            session_record_ent_light_edit(sess.map, id, ubb);
            moved_light = true;
        }
        else {
            struct bbox pbb = map_entity_bounds(sess.map, id);
            struct bbox nbb = bbox_is_nil(pbb)
                ? bbox_nil()
                : make_bbox(pbb.x0 + dx, pbb.y0 + dy, pbb.x1 + dx, pbb.y1 + dy);
            struct bbox ubb = bbox_is_nil(pbb) ? bbox_nil() : bbox_union(pbb, nbb);
            session_record_ent_light_edit(sess.map, id, ubb);
            moved_non_light = true;
        }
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

