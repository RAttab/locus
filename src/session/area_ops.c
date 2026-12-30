/* area_ops.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// area op CRUD & reorder
// -----------------------------------------------------------------------------

struct session_hist_add_area_op
{
    map_id area_id, layer_id, id;
    bool has_id;
    struct map_area_op snap;
};

static bool session_hist_add_area_op_apply(void *raw, void *doc)
{
    struct session_hist_add_area_op *c = raw;
    struct map *m = doc;

    if (c->has_id) return map_restore_area_op(m, c->area_id, &c->snap);

    c->id = map_add_area_op(m, c->area_id, c->layer_id, &c->snap);
    if (!c->id) return false;
    map_area_op_free(&c->snap);
    c->snap = map_area_op_clone(map_area_op_get_c(m, c->id, nullptr));
    c->has_id = true;
    return true;
}

static bool session_hist_add_area_op_revert(void *raw, void *doc)
{
    struct session_hist_add_area_op *c = raw;
    return map_del_area_op(doc, c->id);
}

static void session_hist_add_area_op_free(void *raw)
{
    struct session_hist_add_area_op *c = raw;
    map_area_op_free(&c->snap);
    mem_free(c);
}

static size_t session_hist_add_area_op_size(const void *raw)
{
    const struct session_hist_add_area_op *c = raw;
    return sizeof(*c) + session_area_op_heap_bytes(&c->snap);
}

static const struct hist_ops session_hist_add_area_op_ops = {
    .apply = session_hist_add_area_op_apply,
    .revert = session_hist_add_area_op_revert,
    .free = session_hist_add_area_op_free,
    .size_bytes = session_hist_add_area_op_size,
};

map_id session_add_area_op(map_id area_id, map_id layer_id, const struct map_area_op *src)
{
    if (!sess.map || !src || !map_area_op_valid(src)) return map_id_nil;
    const struct map_area *area = map_area_get_c(sess.map, area_id);
    if (!area || map_entity_level_id(sess.map, area_id) != map_entity_level_id(sess.map, layer_id))
        return map_id_nil;
    if (!map_layer_c(sess.map, layer_id, nullptr) || !session_area_op_bounds_ok(area, src))
        return map_id_nil;

    struct session_hist_add_area_op *c = mem_alloc_t(c);
    c->area_id = area_id;
    c->layer_id = layer_id;
    c->snap = map_area_op_clone(src);

    session_delta_mark_begin();
    float mh = 0.0f;
    bool inf = false;
    struct map_area_op probe = *src;
    probe.layer_id = layer_id;
    enum session_light_domain dom = session_light_area_op_dom(sess.map, &probe, &mh, &inf);
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, area_id),
        .domains = dom,
        .inf_height = inf,
        .max_h = mh,
        .box = map_area_op_bounds(area, src),
    });

    if (!session_push_hist(
            &session_hist_add_area_op_ops, c, str_lit("Add Area Op"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, true))
    {
        return map_id_nil;
    }
    return c->id;
}

struct session_hist_del_area_op
{
    map_id area_id;
    size_t op_ix;
    struct map_area_op op;
    map_portal_arr portals;
};

static bool session_hist_del_area_op_apply(void *raw, void *doc)
{
    struct session_hist_del_area_op *c = raw;
    struct map *m = doc;
    for (size_t i = 0; i < c->portals.len; ++i) {
        if (!map_del_entity(m, c->portals.v[i].id)) return false;
    }
    return map_del_area_op(m, c->op.id);
}

static bool session_hist_del_area_op_revert(void *raw, void *doc)
{
    struct session_hist_del_area_op *c = raw;
    struct map *m = doc;
    if (!map_restore_area_op(m, c->area_id, &c->op)) return false;
    if (!map_area_op_move(m, c->op.id, c->op_ix)) {
        (void) map_del_area_op(m, c->op.id);
        return false;
    }
    for (size_t i = 0; i < c->portals.len; ++i) {
        if (!map_restore_portal(m, &c->portals.v[i])) {
            for (size_t k = i; k > 0; --k)
                (void) map_del_entity(m, c->portals.v[k - 1].id);
            (void) map_del_area_op(m, c->op.id);
            return false;
        }
    }
    return true;
}

static void session_hist_del_area_op_free(void *raw)
{
    struct session_hist_del_area_op *c = raw;
    map_area_op_free(&c->op);
    for (size_t i = 0; i < c->portals.len; ++i)
        map_portal_free(&c->portals.v[i]);
    arr_free(&c->portals);
    mem_free(c);
}

static size_t session_hist_del_area_op_size(const void *raw)
{
    const struct session_hist_del_area_op *c = raw;
    return sizeof(*c)
        + session_area_op_heap_bytes(&c->op)
        + session_portals_arr_heap_bytes(&c->portals);
}

static const struct hist_ops session_hist_del_area_op_ops = {
    .apply = session_hist_del_area_op_apply,
    .revert = session_hist_del_area_op_revert,
    .free = session_hist_del_area_op_free,
    .size_bytes = session_hist_del_area_op_size,
};

static bool session_push_del_area_op(map_id op_id, bool emit_now)
{
    if (!sess.map) return false;
    const struct map_area *area = nullptr;
    const struct map_area_op *op = map_area_op_get_c(sess.map, op_id, &area);
    if (!op || !area) return false;

    struct session_hist_del_area_op *c = mem_alloc_t(c);
    c->area_id = area->id;
    c->op_ix = session_area_op_find_ix(area, op_id);
    c->op = map_area_op_clone(op);

    if (op->kind == map_area_op_wall) {
        locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
        map_host_portals_collect(sess.map, op_id, 0, &anchored);
        for (size_t i = 0; i < anchored.len; ++i)
            arr_push(&c->portals, map_portal_clone(anchored.v[i]));
    }

    session_delta_mark_begin();
    session_record_ent_light_edit(sess.map, op_id, bbox_nil());

    return session_push_hist(
            &session_hist_del_area_op_ops, c, str_lit("Delete Area Op"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, emit_now);
}

bool session_del_area_op(map_id op_id)
{
    return session_push_del_area_op(op_id, true);
}

struct session_hist_move_area_op { map_id op_id; size_t from_ix, to_ix; };

static bool session_hist_move_area_op_apply(void *raw, void *doc)
{
    struct session_hist_move_area_op *c = raw;
    return map_area_op_move(doc, c->op_id, c->to_ix);
}

static bool session_hist_move_area_op_revert(void *raw, void *doc)
{
    struct session_hist_move_area_op *c = raw;
    return map_area_op_move(doc, c->op_id, c->from_ix);
}

static const struct hist_ops session_hist_move_area_op_ops = {
    .apply = session_hist_move_area_op_apply,
    .revert = session_hist_move_area_op_revert,
    .free = mem_free,
};

bool session_move_area_op(map_id op_id, size_t to_ix)
{
    if (!sess.map) return false;
    const struct map_area *area = nullptr;
    if (!map_area_op_get_c(sess.map, op_id, &area)) return false;

    size_t from_ix = session_area_op_find_ix(area, op_id);
    if (from_ix == SIZE_MAX) return false;
    to_ix = locus_min(to_ix, area->ops.len - 1);
    if (from_ix == to_ix) return true;

    struct session_hist_move_area_op *c = mem_alloc_t(c);
    *c = (struct session_hist_move_area_op) { .op_id = op_id, .from_ix = from_ix, .to_ix = to_ix };
    session_delta_mark_begin();
    session_record_ent_light_edit(sess.map, op_id, bbox_nil());
    return session_push_hist(
            &session_hist_move_area_op_ops, c, str_lit("Reorder Area Op"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, true);
}


// -----------------------------------------------------------------------------
// area op props, target & detach
// -----------------------------------------------------------------------------

struct session_hist_area_op_props
{
    map_id op_id;
    struct map_area_op prev, next;
    struct { map_portal_arr prev, next; } portals;
};

static void session_area_op_copy_state(
        struct map *m, struct map_area_op *dst, const struct map_area_op *src)
{
    bool tree_diff = !str_eq(strbuf_str(&dst->name), strbuf_str(&src->name))
        || dst->target.mode != src->target.mode
        || dst->target.ring_ids.len != src->target.ring_ids.len;
    if (!tree_diff && dst->target.ring_ids.len) {
        tree_diff = memcmp(dst->target.ring_ids.v, src->target.ring_ids.v,
                dst->target.ring_ids.len * sizeof(dst->target.ring_ids.v[0])) != 0;
    }
    if (!tree_diff && dst->kind == map_area_op_floor)
        tree_diff = !map_asset_ref_eq(&dst->floor.asset, &src->floor.asset);
    else if (!tree_diff && dst->kind == map_area_op_wall)
        tree_diff = !map_asset_ref_eq(&dst->wall.asset, &src->wall.asset);
    else if (!tree_diff && dst->kind == map_area_op_path)
        tree_diff = !map_asset_ref_eq(&dst->path.asset, &src->path.asset);

    map_id saved_id = dst->id;
    map_id saved_layer = dst->layer_id;
    bvh_node saved_node = dst->spatial_node;
    uint64_t saved_cut_gen = dst->cut_gen;

    map_area_op_free(dst);
    *dst = map_area_op_clone(src);
    dst->id = saved_id;
    dst->layer_id = saved_layer;
    dst->spatial_node = saved_node;
    dst->cut_gen = saved_cut_gen;
    if (tree_diff) map_bump_tree_gen(m);
}

static bool session_hist_area_op_props_set(
        struct session_hist_area_op_props *c, struct map *m, bool use_next)
{
    struct map_area *area = nullptr;
    struct map_area_op *dst = map_area_op_get(m, c->op_id, &area);
    if (!dst || !area) return false;

    const struct map_area_op *target_op = use_next ? &c->next : &c->prev;
    const struct map_area_op *revert_op = use_next ? &c->prev : &c->next;
    const map_portal_arr *portals = use_next ? &c->portals.next : &c->portals.prev;
    const map_portal_arr *revert_portals = use_next ? &c->portals.prev : &c->portals.next;

    if (portals->len != revert_portals->len) return false;

    session_area_op_copy_state(m, dst, target_op);
    size_t applied = 0;
    if (!session_apply_portal_snaps(m, portals, &applied)) {
        session_area_op_copy_state(m, dst, revert_op);
        session_rollback_portal_snaps(m, revert_portals, applied);
        (void) map_entity_sync_spatial(m, c->op_id);
        return false;
    }
    if (!map_entity_sync_spatial(m, c->op_id)) {
        session_area_op_copy_state(m, dst, revert_op);
        session_rollback_portal_snaps(m, revert_portals, revert_portals->len);
        (void) map_entity_sync_spatial(m, c->op_id);
        return false;
    }
    return true;
}

static bool session_hist_area_op_props_apply(void *raw, void *doc)
{
    return session_hist_area_op_props_set(raw, doc, true);
}

static bool session_hist_area_op_props_revert(void *raw, void *doc)
{
    return session_hist_area_op_props_set(raw, doc, false);
}

static bool session_hist_area_op_props_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_area_op_props *p = prev_raw;
    struct session_hist_area_op_props *n = next_raw;
    if (p->op_id != n->op_id || p->portals.prev.len || n->portals.prev.len)
        return false;
    map_area_op_free(&p->next);
    p->next = n->next;
    n->next = (struct map_area_op) {0};
    return true;
}

static void session_hist_area_op_props_free(void *raw)
{
    struct session_hist_area_op_props *c = raw;
    map_area_op_free(&c->prev);
    map_area_op_free(&c->next);
    for (size_t i = 0; i < c->portals.prev.len; ++i) map_portal_free(&c->portals.prev.v[i]);
    for (size_t i = 0; i < c->portals.next.len; ++i) map_portal_free(&c->portals.next.v[i]);
    arr_free(&c->portals.prev);
    arr_free(&c->portals.next);
    mem_free(c);
}

static size_t session_hist_area_op_props_size(const void *raw)
{
    const struct session_hist_area_op_props *c = raw;
    return sizeof(*c)
        + session_area_op_heap_bytes(&c->prev)
        + session_area_op_heap_bytes(&c->next)
        + session_portals_arr_heap_bytes(&c->portals.prev)
        + session_portals_arr_heap_bytes(&c->portals.next);
}

static const struct hist_ops session_hist_area_op_props_ops = {
    .apply = session_hist_area_op_props_apply,
    .revert = session_hist_area_op_props_revert,
    .coalesce = session_hist_area_op_props_coalesce,
    .free = session_hist_area_op_props_free,
    .size_bytes = session_hist_area_op_props_size,
};

static bool session_push_area_op_props(
        map_id op_id, const struct map_area_op *val,
        struct str label, uint64_t coalesce_key, bool emit_now, bool *changed_out)
{
    if (changed_out) *changed_out = false;
    if (!sess.map || !val) return false;

    const struct map_area *area = nullptr;
    const struct map_area_op *cur = map_area_op_get_c(sess.map, op_id, &area);
    if (!cur || !area || val->kind != cur->kind || !map_area_op_valid(val))
        return false;
    if (!session_area_op_bounds_ok(area, val))
        return false;
    if (map_area_op_eq(cur, val)) return true;

    struct session_hist_area_op_props *c = mem_alloc_t(c);
    c->op_id = op_id;
    c->prev = map_area_op_clone(cur);
    c->next = map_area_op_clone(val);
    c->next.id = cur->id;
    c->next.layer_id = cur->layer_id;
    c->next.spatial_node = cur->spatial_node;

    if (cur->kind == map_area_op_wall) {
        locus_cleanup(arr_cleanup) map_portal_ref_arr hosted = {0};
        map_host_portals_collect(sess.map, op_id, 0, &hosted);
        for (size_t i = 0; i < hosted.len; ++i) {
            const struct map_portal *ptl = hosted.v[i];
            if (map_area_op_targets_ring(val, ptl->host.ring)) {
                const struct map_area_ring *ring = map_area_ring_find_c(area, ptl->host.ring);
                if (!ring) {
                    session_hist_area_op_props_free(c);
                    return false;
                }
                struct map_wall wall_view = map_area_op_wall_view(val, ring);
                if (!bbox_valid(map_portal_bounds(ptl, &wall_view))) {
                    session_hist_area_op_props_free(c);
                    return false;
                }
                continue;
            }

            struct map_wall host_tmp = {0};
            const struct map_wall *host = nullptr;
            struct map_portal_pose pose = {0};
            if (!map_resolve_portal_host(sess.map, ptl, &host_tmp, &host) ||
                !map_portal_pose_eval(ptl, host, nullptr, &pose))
            {
                session_hist_area_op_props_free(c);
                return false;
            }

            struct map_portal next_p = session_portal_detach_clone(
                    ptl, pose.base_center, pose.angle);
            if (!map_portal_valid(&next_p) || !bbox_valid(map_portal_bounds(&next_p, nullptr))) {
                map_portal_free(&next_p);
                session_hist_area_op_props_free(c);
                return false;
            }
            arr_push(&c->portals.prev, map_portal_clone(ptl));
            arr_push(&c->portals.next, next_p);
        }
    }

    struct session_light_edit prev = {0};
    (void) session_capture_ent_light_edit(sess.map, op_id, bbox_nil(), &prev);

    locus_cleanup(arr_cleanup) map_id_arr detached_portals = {0};
    arr_reserve(&detached_portals, c->portals.next.len);
    session_val_track(op_id);
    for (size_t i = 0; i < c->portals.next.len; ++i) {
        map_id pid = c->portals.next.v[i].id;
        session_val_track(pid);
        arr_push(&detached_portals, pid);
    }

    struct str lbl = label.len ? label : str_lit("Edit Area Op");
    if (!session_push_hist(
            &session_hist_area_op_props_ops, c, lbl, coalesce_key, sizeof(*c), 0, false))
    {
        return false;
    }

    session_record_ent_light_merge(&prev, sess.map, op_id);
    for (size_t i = 0; i < detached_portals.len; ++i)
        session_record_ent_light_edit(sess.map, detached_portals.v[i], bbox_nil());
    if (emit_now)
        session_emit_post_hist(session_topic_entities | session_topic_history);
    if (changed_out) *changed_out = true;
    return true;
}

bool session_set_area_op_props(
        map_id op_id, const struct map_area_op *val,
        struct str label, uint64_t coalesce_key)
{
    return session_push_area_op_props(op_id, val, label, coalesce_key, true, nullptr);
}

bool session_set_area_op_target(
        map_id op_id, enum map_area_target_mode mode,
        const uint32_t *ring_ids, size_t len, struct str label)
{
    if (!sess.map || mode > map_area_target_pick || (len && !ring_ids)) return false;
    const struct map_area *area = nullptr;
    const struct map_area_op *cur = map_area_op_get_c(sess.map, op_id, &area);
    if (!cur || !area) return false;

    locus_cleanup(map_area_op_free) struct map_area_op next = map_area_op_clone(cur);
    next.target.mode = mode;
    arr_clear(&next.target.ring_ids);
    for (size_t i = 0; i < len; ++i) {
        uint32_t rid = ring_ids[i];
        if (!map_area_ring_find_c(area, rid)) return false;
        bool dup = false;
        for (size_t j = 0; j < next.target.ring_ids.len; ++j) {
            if (next.target.ring_ids.v[j] == rid) { dup = true; break; }
        }
        if (!dup) arr_push(&next.target.ring_ids, rid);
    }
    struct str lbl = label.len ? label : str_lit("Area Op Target");
    return session_push_area_op_props(op_id, &next, lbl, 0, true, nullptr);
}

static bool session_detach_wall_op_tx(
        const struct map_area *area, const struct map_area_op *op,
        map_id_arr *baked_ids)
{
    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    map_host_portals_collect(sess.map, op->id, 0, &anchored);

    locus_cleanup(map_area_bake_wall_result_free) struct map_area_bake_wall_result bake = {0};
    if (!map_area_bake_wall(area, op, anchored.v, anchored.len, &bake)) return false;

    for (size_t i = 0; i < bake.walls.len; ++i) {
        map_id wid = session_push_add_wall(op->layer_id, &bake.walls.v[i], false);
        if (!wid) return false;
        arr_push(baked_ids, wid);
    }

    if (bake.portals.len > 0) {
        locus_cleanup(arr_cleanup) map_id_arr pids = {0};
        locus_cleanup(arr_cleanup) map_portal_arr pvals = {0};
        for (size_t i = 0; i < bake.portals.len; ++i) {
            const struct map_area_bake_portal *bp = &bake.portals.v[i];
            const struct map_portal *cur_p = map_portal_get_c(sess.map, bp->portal_id);
            if (!cur_p || bp->wall_ix >= baked_ids->len) {
                for (size_t k = 0; k < pvals.len; ++k) map_portal_free(&pvals.v[k]);
                return false;
            }
            struct map_portal np = map_portal_clone(cur_p);
            np.host.id = baked_ids->v[bp->wall_ix];
            np.host.ring = 0;
            np.host.seg.ix = bp->seg.ix;
            np.host.seg.t = bp->seg.t;
            arr_push(&pids, bp->portal_id);
            arr_push(&pvals, np);
        }
        bool ok = session_push_portals_props(&(struct session_props_req) {
            .ids = pids.v, .len = pids.len, .label = str_lit("Detach Wall Op"),
        }, pvals.v, nullptr);
        for (size_t k = 0; k < pvals.len; ++k) map_portal_free(&pvals.v[k]);
        if (!ok) return false;
    }

    return session_push_del_area_op(op->id, false);
}

static bool session_detach_path_op_tx(
        const struct map_area *area, const struct map_area_op *op,
        map_id_arr *baked_ids)
{
    locus_cleanup(arr_cleanup) map_path_arr paths = {0};
    if (!map_area_bake_path(area, op, &paths)) return false;

    for (size_t i = 0; i < paths.len; ++i) {
        map_id pid = session_push_add_path(op->layer_id, &paths.v[i], false);
        if (!pid) {
            for (size_t k = 0; k < paths.len; ++k) map_path_free(&paths.v[k]);
            return false;
        }
        arr_push(baked_ids, pid);
    }
    for (size_t k = 0; k < paths.len; ++k) map_path_free(&paths.v[k]);

    return session_push_del_area_op(op->id, false);
}

static bool session_detach_scatter_op_tx(
        const struct map_area *area, const struct map_area_op *op,
        map_id_arr *baked_ids)
{
    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    if (!map_area_eval_geom(area, 0.0, &geom)) return false;

    map_object_arr objs = {0};
    bool ok = map_area_bake_scatter(area, &geom, op, &objs);
    if (!ok || !objs.len) {
        for (size_t i = 0; i < objs.len; ++i) map_object_free(&objs.v[i]);
        arr_free(&objs);
        return false;
    }

    locus_cleanup(arr_cleanup) map_id_arr obj_ids = {0};
    arr_reserve(&obj_ids, objs.len);
    for (size_t i = 0; i < objs.len; ++i) {
        map_id oid = session_push_add_object(op->layer_id, &objs.v[i], false);
        if (!oid) {
            for (size_t k = 0; k < objs.len; ++k) map_object_free(&objs.v[k]);
            arr_free(&objs);
            return false;
        }
        arr_push(&obj_ids, oid);
    }
    for (size_t k = 0; k < objs.len; ++k) map_object_free(&objs.v[k]);
    arr_free(&objs);

    map_id lvl_id = map_entity_level_id(sess.map, area->id);
    struct str gname = strbuf_empty(&op->name)
        ? str_lit("Scatter") : strbuf_str(&op->name);
    map_id gid = session_push_add_group(
            lvl_id, gname, map_id_nil, obj_ids.v, obj_ids.len, false);
    if (!gid) return false;

    if (!session_push_del_area_op(op->id, false)) return false;
    arr_push(baked_ids, gid);
    return true;
}

bool session_detach_area_op(map_id op_id, map_id_arr *opt_out_ids)
{
    if (!sess.map || !sess.hist) return false;
    const struct map_area *area = nullptr;
    const struct map_area_op *op = map_area_op_get_c(sess.map, op_id, &area);
    if (!op || !area) return false;
    if (op->kind != map_area_op_wall && op->kind != map_area_op_path &&
        op->kind != map_area_op_scatter)
        return false;

    enum map_area_op_kind kind = op->kind;
    struct str lbl = (kind == map_area_op_wall) ? str_lit("Detach Wall Op")
        : (kind == map_area_op_path ? str_lit("Detach Path Op") : str_lit("Detach Scatter Op"));
    session_tx_begin(lbl);

    locus_cleanup(arr_cleanup) map_id_arr baked_ids = {0};
    bool ok = false;
    if (kind == map_area_op_wall)
        ok = session_detach_wall_op_tx(area, op, &baked_ids);
    else if (kind == map_area_op_path)
        ok = session_detach_path_op_tx(area, op, &baked_ids);
    else
        ok = session_detach_scatter_op_tx(area, op, &baked_ids);

    if (!ok) {
        session_tx_abort();
        return false;
    }
    if (!session_tx_end(0)) return false;

    if (opt_out_ids) {
        arr_clear(opt_out_ids);
        arr_append(opt_out_ids, baked_ids.v, baked_ids.len);
    }

    uint32_t topics = session_topic_entities | session_topic_history;
    if (kind == map_area_op_scatter && baked_ids.len) {
        arr_clear(&sess.sel);
        arr_append(&sess.sel, baked_ids.v, baked_ids.len);
        topics |= session_topic_selection;
    }
    session_post_hist(topics);
    return true;
}
