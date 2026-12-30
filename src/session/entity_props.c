/* entity_props.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// batch property updates
// -----------------------------------------------------------------------------

struct session_hist_props
{
    enum map_kind kind;
    size_t len;
    map_id *ids;
    union
    {
        struct map_path *paths;
        struct map_wall *walls;
        struct map_portal *portals;
    } prev, next;
};

static bool session_portal_geom_eq(
        const struct map_portal *a, const struct map_portal *b)
{
    return a->layer_id == b->layer_id
        && map_asset_ref_eq(&a->asset, &b->asset)
        && a->host.id == b->host.id
        && a->host.ring == b->host.ring
        && a->host.seg.ix == b->host.seg.ix
        && a->host.seg.t == b->host.seg.t
        && a->host.offset == b->host.offset
        && pt_eq(a->pos, b->pos)
        && a->angle == b->angle
        && a->scale == b->scale
        && a->flipped == b->flipped
        && a->cut.enabled == b->cut.enabled
        && a->cut.scale == b->cut.scale;
}

static bool session_portal_light_eq(
        const struct map_portal *a, const struct map_portal *b)
{
    return a->light.state == b->light.state
        && rgba_eq(a->light.tint, b->light.tint)
        && a->light.opacity == b->light.opacity;
}

static bool session_apply_path_snap(struct map *m, map_id id, const struct map_path *src)
{
    struct map_path *dst = map_path_get(m, id);
    if (!dst) return false;
    bool tree_diff = !str_eq(strbuf_str(&dst->name), strbuf_str(&src->name))
        || !map_asset_ref_eq(&dst->style.asset, &src->style.asset);
    map_id saved_id = dst->id;
    map_id saved_layer = dst->layer_id;
    map_id saved_group = dst->group_id;
    bvh_node saved_node = dst->spatial_node;

    map_path_free(dst);
    *dst = map_path_clone(src);
    dst->id = saved_id;
    dst->layer_id = saved_layer;
    dst->group_id = saved_group;
    dst->spatial_node = saved_node;
    if (tree_diff) map_bump_tree_gen(m);
    return map_entity_sync_spatial(m, id);
}

static bool session_apply_wall_snap(struct map *m, map_id id, const struct map_wall *src)
{
    struct map_wall *dst = map_wall_get(m, id);
    if (!dst) return false;
    bool tree_diff = !str_eq(strbuf_str(&dst->name), strbuf_str(&src->name))
        || !map_asset_ref_eq(&dst->style.asset, &src->style.asset);
    map_id saved_id = dst->id;
    map_id saved_layer = dst->layer_id;
    map_id saved_group = dst->group_id;
    bvh_node saved_node = dst->spatial_node;
    uint64_t saved_cut_gen = dst->cut_gen;

    map_wall_free(dst);
    *dst = map_wall_clone(src);
    dst->id = saved_id;
    dst->layer_id = saved_layer;
    dst->group_id = saved_group;
    dst->spatial_node = saved_node;
    dst->cut_gen = saved_cut_gen;
    if (tree_diff) map_bump_tree_gen(m);
    return map_entity_sync_spatial(m, id);
}

static bool session_apply_portal_snap(struct map *m, map_id id, const struct map_portal *src)
{
    struct map_portal *dst = map_portal_get(m, id);
    if (!dst) return false;
    if (dst->host.id == src->host.id && dst->layer_id == src->layer_id) {
        bool tree_diff = !str_eq(strbuf_str(&dst->name), strbuf_str(&src->name))
            || !map_asset_ref_eq(&dst->asset, &src->asset);
        bool geom_diff = !session_portal_geom_eq(dst, src);
        map_id saved_id = dst->id;
        map_id saved_group = dst->group_id;
        bvh_node saved_node = dst->spatial_node;
        map_portal_free(dst);
        *dst = map_portal_clone(src);
        dst->id = saved_id;
        dst->group_id = saved_group;
        dst->spatial_node = saved_node;
        if (tree_diff) map_bump_tree_gen(m);
        if (geom_diff && dst->host.id != map_id_nil)
            map_bump_cut_gen(m, dst->host.id);
        return map_entity_sync_spatial(m, id);
    }

    struct map_portal saved = map_portal_clone(dst);
    struct map_portal copy = map_portal_clone(src);
    copy.id = id;
    copy.group_id = dst->group_id;
    bool ok = false;
    if (map_del_entity(m, id)) {
        ok = map_restore_portal(m, &copy);
        if (!ok) (void) map_restore_portal(m, &saved);
    }
    map_portal_free(&copy);
    map_portal_free(&saved);
    return ok;
}

static bool session_apply_portal_snaps(
        struct map *m, const map_portal_arr *portals, size_t *out_applied)
{
    size_t applied = 0;
    for (size_t i = 0; i < portals->len; ++i) {
        if (!session_apply_portal_snap(m, portals->v[i].id, &portals->v[i])) {
            if (out_applied) *out_applied = applied;
            return false;
        }
        applied++;
    }
    if (out_applied) *out_applied = applied;
    return true;
}

static void session_rollback_portal_snaps(
        struct map *m, const map_portal_arr *revert_portals, size_t count)
{
    size_t n = locus_min(count, revert_portals->len);
    for (size_t i = n; i-- > 0; )
        (void) session_apply_portal_snap(m, revert_portals->v[i].id, &revert_portals->v[i]);
}

static struct map_portal session_portal_detach_clone(
        const struct map_portal *src, struct pt pos, double angle)
{
    struct map_portal next = map_portal_clone(src);
    next.host.id = map_id_nil;
    next.host.ring = 0;
    next.host.seg.ix = 0;
    next.host.seg.t = 0.0;
    next.pos = pos;
    next.angle = angle;
    return next;
}

static bool session_hist_props_apply_one(
        const struct session_hist_props *c, struct map *m, size_t i, bool use_next)
{
    map_id id = c->ids[i];
    if (c->kind == map_kind_path)
        return session_apply_path_snap(m, id, use_next ? &c->next.paths[i] : &c->prev.paths[i]);
    if (c->kind == map_kind_wall)
        return session_apply_wall_snap(m, id, use_next ? &c->next.walls[i] : &c->prev.walls[i]);
    return session_apply_portal_snap(m, id, use_next ? &c->next.portals[i] : &c->prev.portals[i]);
}

static bool session_hist_props_set(struct session_hist_props *c, struct map *m, bool use_next)
{
    for (size_t i = 0; i < c->len; ++i) {
        if (!session_hist_props_apply_one(c, m, i, use_next)) {
            for (size_t j = i + 1; j-- > 0; )
                (void) session_hist_props_apply_one(c, m, j, !use_next);
            return false;
        }
    }
    return true;
}

static bool session_hist_props_apply(void *raw, void *doc)
{
    return session_hist_props_set(raw, doc, true);
}

static bool session_hist_props_revert(void *raw, void *doc)
{
    return session_hist_props_set(raw, doc, false);
}

static bool session_hist_props_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_props *p = prev_raw;
    struct session_hist_props *n = next_raw;
    if (p->kind != n->kind || p->len != n->len) return false;
    if (memcmp(p->ids, n->ids, p->len * sizeof(*p->ids)) != 0) return false;

    if (p->kind == map_kind_path) {
        for (size_t i = 0; i < p->len; ++i) map_path_free(&p->next.paths[i]);
        mem_free(p->next.paths);
        p->next.paths = n->next.paths;
        n->next.paths = nullptr;
    }
    else if (p->kind == map_kind_wall) {
        for (size_t i = 0; i < p->len; ++i) map_wall_free(&p->next.walls[i]);
        mem_free(p->next.walls);
        p->next.walls = n->next.walls;
        n->next.walls = nullptr;
    }
    else {
        for (size_t i = 0; i < p->len; ++i) map_portal_free(&p->next.portals[i]);
        mem_free(p->next.portals);
        p->next.portals = n->next.portals;
        n->next.portals = nullptr;
    }
    return true;
}

static void session_hist_props_free(void *raw)
{
    struct session_hist_props *c = raw;
    if (c->kind == map_kind_path) {
        for (size_t i = 0; i < c->len; ++i) {
            if (c->prev.paths) map_path_free(&c->prev.paths[i]);
            if (c->next.paths) map_path_free(&c->next.paths[i]);
        }
        mem_free(c->prev.paths);
        mem_free(c->next.paths);
    }
    else if (c->kind == map_kind_wall) {
        for (size_t i = 0; i < c->len; ++i) {
            if (c->prev.walls) map_wall_free(&c->prev.walls[i]);
            if (c->next.walls) map_wall_free(&c->next.walls[i]);
        }
        mem_free(c->prev.walls);
        mem_free(c->next.walls);
    }
    else {
        for (size_t i = 0; i < c->len; ++i) {
            if (c->prev.portals) map_portal_free(&c->prev.portals[i]);
            if (c->next.portals) map_portal_free(&c->next.portals[i]);
        }
        mem_free(c->prev.portals);
        mem_free(c->next.portals);
    }
    mem_free(c->ids);
    mem_free(c);
}

static const struct hist_ops session_hist_props_ops = {
    .apply = session_hist_props_apply,
    .revert = session_hist_props_revert,
    .coalesce = session_hist_props_coalesce,
    .free = session_hist_props_free,
};

struct session_props_req
{
    const map_id *ids;
    size_t len;
    struct str label;
    uint64_t coalesce_key;
    bool emit_now;
};

static bool session_push_paths_props(
        const struct session_props_req *req, const struct map_path *vals,
        bool *changed_out)
{
    if (changed_out) *changed_out = false;
    if (!sess.map || !req->ids || !vals || !req->len) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    bool any_changed = false;
    for (size_t i = 0; i < req->len; ++i) {
        const struct map_path *cur = map_path_get_c(sess.map, req->ids[i]);
        if (!cur || !htable_put(&seen, req->ids[i], 1).ok) return false;
        if (!map_path_valid(&vals[i]) || !bbox_valid(map_path_bounds(&vals[i]))) return false;
        struct map_path probe = vals[i];
        probe.group_id = cur->group_id;
        if (!map_path_eq(cur, &probe)) any_changed = true;
    }
    if (!any_changed) return true;

    struct session_hist_props *c = mem_alloc_t(c);
    c->kind = map_kind_path;
    c->len = req->len;
    c->ids = mem_array_alloc_t(*c->ids, req->len);
    c->prev.paths = mem_array_alloc_t(*c->prev.paths, req->len);
    c->next.paths = mem_array_alloc_t(*c->next.paths, req->len);
    session_delta_mark_begin();
    for (size_t i = 0; i < req->len; ++i) {
        c->ids[i] = req->ids[i];
        c->prev.paths[i] = map_path_clone(map_path_get_c(sess.map, req->ids[i]));
        c->next.paths[i] = map_path_clone(&vals[i]);
        c->next.paths[i].id = c->prev.paths[i].id;
        c->next.paths[i].layer_id = c->prev.paths[i].layer_id;
        c->next.paths[i].group_id = c->prev.paths[i].group_id;
        c->next.paths[i].spatial_node = c->prev.paths[i].spatial_node;

        session_val_track(c->ids[i]);
        float mh = 0.0f;
        bool inf = false;
        enum session_light_domain dom = session_light_caster_dom(
                sess.map, c->prev.paths[i].layer_id, &mh, &inf);
        struct bbox b0 = map_path_bounds(&c->prev.paths[i]);
        struct bbox b1 = map_path_bounds(&c->next.paths[i]);
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, c->ids[i]),
            .domains = dom,
            .inf_height = inf,
            .max_h = mh,
            .box = bbox_union(b0, b1),
        });
    }

    struct str lbl = req->label.len ? req->label : str_lit("Edit Paths");
    bool ok = session_push_hist(
            &session_hist_props_ops, c, lbl, req->coalesce_key,
            sizeof(*c) + req->len * 2 * sizeof(*c->prev.paths),
            session_topic_entities | session_topic_history, req->emit_now);
    if (ok && changed_out) *changed_out = true;
    return ok;
}

static bool session_push_walls_props(
        const struct session_props_req *req, const struct map_wall *vals,
        bool *changed_out)
{
    if (changed_out) *changed_out = false;
    if (!sess.map || !req->ids || !vals || !req->len) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    bool any_changed = false;
    for (size_t i = 0; i < req->len; ++i) {
        const struct map_wall *cur = map_wall_get_c(sess.map, req->ids[i]);
        if (!cur || !htable_put(&seen, req->ids[i], 1).ok) return false;
        if (!map_wall_valid(&vals[i]) || !bbox_valid(map_wall_bounds(&vals[i]))) return false;
        size_t segs = map_curve_seg_count(&vals[i].curve);
        map_wall_portals_collect(sess.map, req->ids[i], &anchored);
        for (size_t j = 0; j < anchored.len; ++j) {
            if (anchored.v[j]->host.seg.ix >= segs) return false;
        }
        struct map_wall probe = vals[i];
        probe.group_id = cur->group_id;
        if (!map_wall_eq(cur, &probe)) any_changed = true;
    }
    if (!any_changed) return true;

    struct session_hist_props *c = mem_alloc_t(c);
    c->kind = map_kind_wall;
    c->len = req->len;
    c->ids = mem_array_alloc_t(*c->ids, req->len);
    c->prev.walls = mem_array_alloc_t(*c->prev.walls, req->len);
    c->next.walls = mem_array_alloc_t(*c->next.walls, req->len);
    locus_cleanup(arr_cleanup) arr(struct session_light_edit) prevs = {0};
    arr_reserve(&prevs, req->len);
    for (size_t i = 0; i < req->len; ++i) {
        c->ids[i] = req->ids[i];
        c->prev.walls[i] = map_wall_clone(map_wall_get_c(sess.map, req->ids[i]));
        c->next.walls[i] = map_wall_clone(&vals[i]);
        c->next.walls[i].id = c->prev.walls[i].id;
        c->next.walls[i].layer_id = c->prev.walls[i].layer_id;
        c->next.walls[i].group_id = c->prev.walls[i].group_id;
        c->next.walls[i].spatial_node = c->prev.walls[i].spatial_node;

        session_val_track(c->ids[i]);
        struct session_light_edit ed = {0};
        (void) session_capture_ent_light_edit(sess.map, c->ids[i], bbox_nil(), &ed);
        arr_push(&prevs, ed);
    }

    struct str lbl = req->label.len ? req->label : str_lit("Edit Walls");
    if (!session_push_hist(
            &session_hist_props_ops, c, lbl, req->coalesce_key,
            sizeof(*c) + req->len * 2 * sizeof(*c->prev.walls),
            0, false))
    {
        return false;
    }

    for (size_t i = 0; i < req->len; ++i)
        session_record_ent_light_merge(&prevs.v[i], sess.map, req->ids[i]);
    if (req->emit_now)
        session_emit_post_hist(session_topic_entities | session_topic_history);
    if (changed_out) *changed_out = true;
    return true;
}

static bool session_validate_portal_prop(
        const struct map_portal *cur, const struct map_portal *val, bool *changed)
{
    if (!map_portal_valid(val)) return false;
    const struct map_level *cur_lvl = nullptr;
    if (!map_layer_c(sess.map, cur->layer_id, &cur_lvl)) return false;

    struct map_portal probe = *val;
    probe.group_id = cur->group_id;
    struct map_wall host_tmp = {0};
    const struct map_wall *host = nullptr;
    if (probe.host.id != map_id_nil) {
        if (!map_resolve_portal_host(sess.map, &probe, &host_tmp, &host)) return false;
        const struct map_level *host_lvl = nullptr;
        if (!map_layer_c(sess.map, host->layer_id, &host_lvl) || host_lvl != cur_lvl)
            return false;
        probe.layer_id = host->layer_id;
    }
    else {
        probe.layer_id = probe.layer_id ? probe.layer_id : cur->layer_id;
        const struct map_level *dst_lvl = nullptr;
        if (!map_layer_c(sess.map, probe.layer_id, &dst_lvl) || dst_lvl != cur_lvl)
            return false;
    }
    if (!bbox_valid(map_portal_bounds(&probe, host))) return false;
    if (!map_portal_eq(cur, &probe)) *changed = true;
    return true;
}

static bool session_push_portals_props(
        const struct session_props_req *req, const struct map_portal *vals,
        bool *changed_out)
{
    if (changed_out) *changed_out = false;
    if (!sess.map || !req->ids || !vals || !req->len) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    bool any_changed = false;
    for (size_t i = 0; i < req->len; ++i) {
        const struct map_portal *cur = map_portal_get_c(sess.map, req->ids[i]);
        if (!cur || !htable_put(&seen, req->ids[i], 1).ok) return false;
        if (!session_validate_portal_prop(cur, &vals[i], &any_changed)) return false;
    }
    if (!any_changed) return true;

    struct session_hist_props *c = mem_alloc_t(c);
    c->kind = map_kind_portal;
    c->len = req->len;
    c->ids = mem_array_alloc_t(*c->ids, req->len);
    c->prev.portals = mem_array_alloc_t(*c->prev.portals, req->len);
    c->next.portals = mem_array_alloc_t(*c->next.portals, req->len);
    locus_cleanup(arr_cleanup) arr(struct session_light_edit) edits = {0};
    arr_reserve(&edits, req->len);
    for (size_t i = 0; i < req->len; ++i) {
        c->ids[i] = req->ids[i];
        c->prev.portals[i] = map_portal_clone(map_portal_get_c(sess.map, req->ids[i]));
        c->next.portals[i] = map_portal_clone(&vals[i]);
        c->next.portals[i].id = c->prev.portals[i].id;
        c->next.portals[i].group_id = c->prev.portals[i].group_id;
        c->next.portals[i].spatial_node = c->prev.portals[i].spatial_node;
        if (c->next.portals[i].host.id != map_id_nil) {
            c->next.portals[i].layer_id =
                map_entity_layer_id(sess.map, c->next.portals[i].host.id);
        }
        else if (!c->next.portals[i].layer_id) {
            c->next.portals[i].layer_id = c->prev.portals[i].layer_id;
        }

        session_val_track(c->ids[i]);
        bool geom_diff = !session_portal_geom_eq(&c->prev.portals[i], &c->next.portals[i]);
        bool light_diff = !session_portal_light_eq(&c->prev.portals[i], &c->next.portals[i]);
        enum map_wall_height wh_prev = session_portal_wall_height(sess.map, &c->prev.portals[i]);
        enum map_wall_height wh_next = session_portal_wall_height(sess.map, &c->next.portals[i]);
        float mh = 0.0f;
        bool inf = false;
        enum session_light_domain dom = session_light_dom_none;
        if (geom_diff) {
            dom = session_light_wall_dom(sess.map, c->prev.portals[i].layer_id, wh_prev, true, &mh, &inf)
                | session_light_wall_dom(sess.map, c->next.portals[i].layer_id, wh_next, true, &mh, &inf);
        }
        else if (light_diff) {
            dom = session_light_wall_dom(sess.map, c->next.portals[i].layer_id, wh_next, false, &mh, &inf);
        }
        struct bbox ed_box = bbox_nil();
        if (dom != session_light_dom_none) {
            struct bbox b0 = session_portal_light_bounds(sess.map, &c->prev.portals[i]);
            struct bbox b1 = session_portal_light_bounds(sess.map, &c->next.portals[i]);
            ed_box = (bbox_is_nil(b0) || bbox_is_nil(b1)) ? bbox_nil() : bbox_union(b0, b1);
        }
        arr_push(&edits, ((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, c->ids[i]),
            .domains = dom,
            .inf_height = inf,
            .max_h = mh,
            .box = ed_box,
        }));
    }

    struct str lbl = req->label.len ? req->label : str_lit("Edit Portals");
    if (!session_push_hist(
            &session_hist_props_ops, c, lbl, req->coalesce_key,
            sizeof(*c) + req->len * 2 * sizeof(*c->prev.portals),
            0, false))
    {
        return false;
    }

    for (size_t i = 0; i < req->len; ++i) {
        if (edits.v[i].domains == session_light_dom_none) continue;
        session_record_light_edit(edits.v[i]);
    }
    if (req->emit_now)
        session_emit_post_hist(session_topic_entities | session_topic_history);
    if (changed_out) *changed_out = true;
    return true;
}

bool session_set_paths_props(
        const map_id *ids, size_t len, const struct map_path *vals,
        struct str label, uint64_t coalesce_key)
{
    return session_push_paths_props(&(struct session_props_req) {
        .ids = ids, .len = len, .label = label,
        .coalesce_key = coalesce_key, .emit_now = true,
    }, vals, nullptr);
}

bool session_set_walls_props(
        const map_id *ids, size_t len, const struct map_wall *vals,
        struct str label, uint64_t coalesce_key)
{
    return session_push_walls_props(&(struct session_props_req) {
        .ids = ids, .len = len, .label = label,
        .coalesce_key = coalesce_key, .emit_now = true,
    }, vals, nullptr);
}

bool session_set_portals_props(
        const map_id *ids, size_t len, const struct map_portal *vals,
        struct str label, uint64_t coalesce_key)
{
    return session_push_portals_props(&(struct session_props_req) {
        .ids = ids, .len = len, .label = label,
        .coalesce_key = coalesce_key, .emit_now = true,
    }, vals, nullptr);
}
