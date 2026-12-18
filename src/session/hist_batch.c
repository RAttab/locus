/* hist_batch.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// move entities
// -----------------------------------------------------------------------------

struct session_move_item
{
    map_id id;
    union { struct map_curve curve; struct pt pos; } prev, next;
};

struct session_hist_move_ents
{
    arr(struct session_move_item) items;
};

static bool session_hist_move_ents_set(struct session_hist_move_ents *c, struct map *m, bool use_next)
{
    for (size_t i = 0; i < c->items.len; ++i) {
        const struct session_move_item *it = &c->items.v[i];
        enum map_kind kind = map_id_kind(it->id);
        if (kind == map_kind_path) {
            struct map_path *p = map_path_get(m, it->id);
            if (!p) return false;
            map_curve_free(&p->curve);
            p->curve = map_curve_clone(use_next ? &it->next.curve : &it->prev.curve);
        }
        else if (kind == map_kind_wall) {
            struct map_wall *w = map_wall_get(m, it->id);
            if (!w) return false;
            map_curve_free(&w->curve);
            w->curve = map_curve_clone(use_next ? &it->next.curve : &it->prev.curve);
        }
        else {
            struct map_portal *ptl = map_portal_get(m, it->id);
            if (!ptl) return false;
            ptl->pos = use_next ? it->next.pos : it->prev.pos;
        }
        if (!map_entity_sync_spatial(m, it->id)) return false;
    }
    return true;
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
        if (kind == map_kind_portal) {
            p->items.v[i].next.pos = n->items.v[i].next.pos;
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
        if (map_id_kind(c->items.v[i].id) != map_kind_portal) {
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

bool session_move_entities(
        const map_id *ids, size_t len, double dx, double dy, uint64_t coalesce_key)
{
    if (!sess.map || !ids || !len || !isfinite(dx) || !isfinite(dy)) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    struct session_hist_move_ents *c = mem_alloc_t(c);
    bool saw_valid = false;

    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        enum map_kind kind = map_entity_kind(sess.map, id);
        if (kind == map_kind_nil) continue;
        saw_valid = true;
        if (!htable_put(&seen, id, 1).ok) continue;

        if (kind == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(sess.map, id);
            if (!ptl || ptl->host_id != map_id_nil) continue;
            struct pt next_pos = pt_add(ptl->pos, make_pt(dx, dy));
            if (!pt_finite(next_pos)) {
                session_hist_move_ents_free(c);
                return false;
            }
            arr_push(&c->items, ((struct session_move_item) {
                .id = id, .prev.pos = ptl->pos, .next.pos = next_pos,
            }));
        }
        else {
            const struct map_curve *cur = map_entity_curve_c(sess.map, id);
            struct map_curve shifted = map_curve_clone(cur);
            map_curve_shift(&shifted, dx, dy);
            if (!session_curve_bounds_ok(id, &shifted)) {
                map_curve_free(&shifted);
                session_hist_move_ents_free(c);
                return false;
            }
            arr_push(&c->items, ((struct session_move_item) {
                .id = id, .prev.curve = map_curve_clone(cur), .next.curve = shifted,
            }));
        }
    }

    if (!saw_valid || !c->items.len || (dx == 0.0 && dy == 0.0)) {
        session_hist_move_ents_free(c);
        return saw_valid;
    }

    struct str lbl = c->items.len == 1 ? str_lit("Move Entity") : str_lit("Move Entities");
    return session_push_hist(
            &session_hist_move_ents_ops, c, lbl, coalesce_key,
            sizeof(*c) + c->items.len * sizeof(struct session_move_item),
            session_topic_entities | session_topic_history, true);
}


// -----------------------------------------------------------------------------
// reassign layer & cascade delete
// -----------------------------------------------------------------------------

struct session_layer_move_item { map_id id, prev_layer; };
struct session_hist_ents_layer
{
    map_id next_layer;
    arr(struct session_layer_move_item) items;
};

static bool session_hist_ents_layer_apply(void *raw, void *doc)
{
    struct session_hist_ents_layer *c = raw;
    for (size_t i = 0; i < c->items.len; ++i) {
        if (!map_entity_set_layer(doc, c->items.v[i].id, c->next_layer)) return false;
    }
    return true;
}

static bool session_hist_ents_layer_revert(void *raw, void *doc)
{
    struct session_hist_ents_layer *c = raw;
    for (size_t i = c->items.len; i > 0; --i) {
        if (!map_entity_set_layer(doc, c->items.v[i - 1].id, c->items.v[i - 1].prev_layer))
            return false;
    }
    return true;
}

static void session_hist_ents_layer_free(void *raw)
{
    struct session_hist_ents_layer *c = raw;
    arr_free(&c->items);
    mem_free(c);
}

static const struct hist_ops session_hist_ents_layer_ops = {
    .apply = session_hist_ents_layer_apply,
    .revert = session_hist_ents_layer_revert,
    .free = session_hist_ents_layer_free,
};

bool session_set_entities_layer(const map_id *ids, size_t len, map_id layer_id)
{
    if (!sess.map || !ids || !len) return false;
    const struct map_level *dst_lvl = nullptr;
    if (!map_layer_c(sess.map, layer_id, &dst_lvl)) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    struct session_hist_ents_layer *c = mem_alloc_t(c);
    c->next_layer = layer_id;
    bool saw_valid = false;

    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        enum map_kind kind = map_entity_kind(sess.map, id);
        if (kind == map_kind_nil) continue;
        saw_valid = true;
        if (!htable_put(&seen, id, 1).ok) continue;

        if (kind == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(sess.map, id);
            if (!ptl || ptl->host_id != map_id_nil) continue;
        }

        map_id cur_layer = map_entity_layer_id(sess.map, id);
        const struct map_level *src_lvl = nullptr;
        if (!map_layer_c(sess.map, cur_layer, &src_lvl) || src_lvl != dst_lvl) {
            session_hist_ents_layer_free(c);
            return false;
        }
        if (cur_layer != layer_id)
            arr_push(&c->items, ((struct session_layer_move_item) { id, cur_layer }));
    }

    if (!saw_valid || !c->items.len) {
        session_hist_ents_layer_free(c);
        return saw_valid;
    }

    return session_push_hist(
            &session_hist_ents_layer_ops, c, str_lit("Move to Layer"), 0,
            sizeof(*c) + c->items.len * sizeof(struct session_layer_move_item),
            session_topic_entities | session_topic_history, true);
}

struct session_hist_del_ents
{
    map_path_arr paths;
    map_wall_arr walls;
    map_portal_arr portals;
};

static bool session_hist_del_ents_apply(void *raw, void *doc)
{
    struct session_hist_del_ents *c = raw;
    struct map *m = doc;
    for (size_t i = 0; i < c->portals.len; ++i) {
        if (!map_del_entity(m, c->portals.v[i].id)) return false;
    }
    for (size_t i = 0; i < c->walls.len; ++i) {
        if (!map_del_entity(m, c->walls.v[i].id)) return false;
    }
    for (size_t i = 0; i < c->paths.len; ++i) {
        if (!map_del_entity(m, c->paths.v[i].id)) return false;
    }
    return true;
}

static bool session_hist_del_ents_revert(void *raw, void *doc)
{
    struct session_hist_del_ents *c = raw;
    struct map *m = doc;
    for (size_t i = 0; i < c->paths.len; ++i) {
        if (!map_restore_path(m, &c->paths.v[i])) return false;
    }
    for (size_t i = 0; i < c->walls.len; ++i) {
        if (!map_restore_wall(m, &c->walls.v[i])) return false;
    }
    for (size_t i = 0; i < c->portals.len; ++i) {
        if (!map_restore_portal(m, &c->portals.v[i])) return false;
    }
    return true;
}

static void session_hist_del_ents_free(void *raw)
{
    struct session_hist_del_ents *c = raw;
    for (size_t i = 0; i < c->paths.len; ++i) map_path_free(&c->paths.v[i]);
    for (size_t i = 0; i < c->walls.len; ++i) map_wall_free(&c->walls.v[i]);
    for (size_t i = 0; i < c->portals.len; ++i) map_portal_free(&c->portals.v[i]);
    arr_free(&c->paths);
    arr_free(&c->walls);
    arr_free(&c->portals);
    mem_free(c);
}

static const struct hist_ops session_hist_del_ents_ops = {
    .apply = session_hist_del_ents_apply,
    .revert = session_hist_del_ents_revert,
    .free = session_hist_del_ents_free,
};

bool session_del_entities(const map_id *ids, size_t len)
{
    if (!sess.map || !ids || !len) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    struct session_hist_del_ents *c = mem_alloc_t(c);

    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        enum map_kind kind = map_entity_kind(sess.map, id);
        if (kind == map_kind_nil || !htable_put(&seen, id, 1).ok) continue;

        if (kind == map_kind_path)
            arr_push(&c->paths, map_path_clone(map_path_get_c(sess.map, id)));
        else if (kind == map_kind_wall)
            arr_push(&c->walls, map_wall_clone(map_wall_get_c(sess.map, id)));
        else
            arr_push(&c->portals, map_portal_clone(map_portal_get_c(sess.map, id)));
    }

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    for (size_t i = 0; i < c->walls.len; ++i) {
        map_wall_portals_collect(sess.map, c->walls.v[i].id, &anchored);
        for (size_t j = 0; j < anchored.len; ++j) {
            const struct map_portal *ptl = anchored.v[j];
            if (htable_put(&seen, ptl->id, 1).ok)
                arr_push(&c->portals, map_portal_clone(ptl));
        }
    }

    size_t total = c->paths.len + c->walls.len + c->portals.len;
    if (!total) {
        session_hist_del_ents_free(c);
        return false;
    }

    struct str lbl = total == 1 ? str_lit("Delete Entity") : str_lit("Delete Entities");
    return session_push_hist(
            &session_hist_del_ents_ops, c, lbl, 0,
            sizeof(*c) + total * sizeof(struct map_wall),
            session_topic_entities | session_topic_history, true);
}
