/* objects.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// add object & edit object props
// -----------------------------------------------------------------------------

struct session_hist_add_object
{
    map_id layer_id, id;
    bool has_id;
    struct map_object snap;
};

static bool session_hist_add_object_apply(void *raw, void *doc)
{
    struct session_hist_add_object *c = raw;
    struct map *m = doc;
    if (c->has_id) return map_restore_object(m, &c->snap);

    c->id = map_add_object(m, c->layer_id, &c->snap);
    if (!c->id) return false;
    map_object_free(&c->snap);
    c->snap = map_object_clone(map_object_get_c(m, c->id));
    c->has_id = true;
    return true;
}

static bool session_hist_add_object_revert(void *raw, void *doc)
{
    struct session_hist_add_object *c = raw;
    return map_del_entity(doc, c->id);
}

static void session_hist_add_object_free(void *raw)
{
    struct session_hist_add_object *c = raw;
    map_object_free(&c->snap);
    mem_free(c);
}

static size_t session_hist_add_object_size(const void *raw)
{
    const struct session_hist_add_object *c = raw;
    return sizeof(*c) + c->snap.name.cap + c->snap.asset.uri.cap;
}

static const struct hist_ops session_hist_add_object_ops = {
    .apply = session_hist_add_object_apply,
    .revert = session_hist_add_object_revert,
    .free = session_hist_add_object_free,
    .size_bytes = session_hist_add_object_size,
};

static map_id session_push_add_object(
        map_id layer_id, const struct map_object *src, bool emit_now)
{
    if (!sess.map || !src || !map_object_valid(src)) return map_id_nil;
    if (!map_layer_c(sess.map, layer_id, nullptr) || !bbox_valid(map_object_bounds(src)))
        return map_id_nil;

    struct session_hist_add_object *c = mem_alloc_t(c);
    c->layer_id = layer_id;
    c->snap = map_object_clone(src);

    session_delta_mark_begin();
    float mh = 0.0f;
    bool inf = false;
    enum session_light_domain dom = session_light_caster_dom(sess.map, layer_id, &mh, &inf);
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, layer_id),
        .domains = dom,
        .inf_height = inf,
        .max_h = mh,
        .box = map_object_bounds(src),
    });

    if (!session_push_hist(
            &session_hist_add_object_ops, c, str_lit("Add Object"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, emit_now))
    {
        return map_id_nil;
    }
    return c->id;
}

map_id session_add_object(map_id layer_id, const struct map_object *src)
{
    return session_push_add_object(layer_id, src, true);
}

struct session_hist_objects_props
{
    size_t len;
    map_id *ids;
    struct { struct map_object *prev, *next; } snaps;
};

static bool session_apply_object_snap(
        struct map *m, map_id id, const struct map_object *src)
{
    struct map_object *dst = map_object_get(m, id);
    if (!dst) return false;
    bool tree_diff = !str_eq(strbuf_str(&dst->name), strbuf_str(&src->name))
        || !map_asset_ref_eq(&dst->asset, &src->asset);
    map_id saved_id = dst->id;
    map_id saved_layer = dst->layer_id;
    map_id saved_group = dst->group_id;
    bvh_node saved_node = dst->spatial_node;

    map_object_free(dst);
    *dst = map_object_clone(src);
    dst->id = saved_id;
    dst->layer_id = saved_layer;
    dst->group_id = saved_group;
    dst->spatial_node = saved_node;
    if (tree_diff) map_bump_tree_gen(m);
    return map_entity_sync_spatial(m, id);
}

static bool session_hist_objects_props_set(
        struct session_hist_objects_props *c, struct map *m, bool use_next)
{
    const struct map_object *src = use_next ? c->snaps.next : c->snaps.prev;
    const struct map_object *rollback = use_next ? c->snaps.prev : c->snaps.next;
    for (size_t i = 0; i < c->len; ++i) {
        if (!session_apply_object_snap(m, c->ids[i], &src[i])) {
            for (size_t j = i + 1; j-- > 0; )
                (void) session_apply_object_snap(m, c->ids[j], &rollback[j]);
            return false;
        }
    }
    return true;
}

static bool session_hist_objects_props_apply(void *raw, void *doc)
{
    return session_hist_objects_props_set(raw, doc, true);
}

static bool session_hist_objects_props_revert(void *raw, void *doc)
{
    return session_hist_objects_props_set(raw, doc, false);
}

static bool session_hist_objects_props_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_objects_props *p = prev_raw;
    struct session_hist_objects_props *n = next_raw;
    if (p->len != n->len) return false;
    if (memcmp(p->ids, n->ids, p->len * sizeof(*p->ids)) != 0) return false;

    for (size_t i = 0; i < p->len; ++i) map_object_free(&p->snaps.next[i]);
    mem_free(p->snaps.next);
    p->snaps.next = n->snaps.next;
    n->snaps.next = nullptr;
    return true;
}

static void session_hist_objects_props_free(void *raw)
{
    struct session_hist_objects_props *c = raw;
    for (size_t i = 0; i < c->len; ++i) {
        if (c->snaps.prev) map_object_free(&c->snaps.prev[i]);
        if (c->snaps.next) map_object_free(&c->snaps.next[i]);
    }
    mem_free(c->snaps.prev);
    mem_free(c->snaps.next);
    mem_free(c->ids);
    mem_free(c);
}

static const struct hist_ops session_hist_objects_props_ops = {
    .apply = session_hist_objects_props_apply,
    .revert = session_hist_objects_props_revert,
    .coalesce = session_hist_objects_props_coalesce,
    .free = session_hist_objects_props_free,
};

static bool session_push_objects_props(
        const map_id *ids, size_t len, const struct map_object *vals,
        struct str label, uint64_t coalesce_key, bool emit_now, bool *changed_out)
{
    if (changed_out) *changed_out = false;
    if (!sess.map || !ids || !vals || !len) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    bool any_changed = false;
    session_delta_mark_begin();
    for (size_t i = 0; i < len; ++i) {
        const struct map_object *cur = map_object_get_c(sess.map, ids[i]);
        if (!cur || !htable_put(&seen, ids[i], 1).ok) return false;
        if (!map_object_valid(&vals[i]) || !bbox_valid(map_object_bounds(&vals[i])))
            return false;
        locus_cleanup(map_object_free) struct map_object probe = map_object_clone(&vals[i]);
        probe.layer_id = cur->layer_id;
        probe.group_id = cur->group_id;
        if (!map_object_eq(cur, &probe)) any_changed = true;
    }
    if (!any_changed) return true;

    struct session_hist_objects_props *c = mem_alloc_t(c);
    c->len = len;
    c->ids = mem_array_alloc_t(*c->ids, len);
    c->snaps.prev = mem_array_alloc_t(*c->snaps.prev, len);
    c->snaps.next = mem_array_alloc_t(*c->snaps.next, len);
    session_delta_mark_begin();
    for (size_t i = 0; i < len; ++i) {
        c->ids[i] = ids[i];
        c->snaps.prev[i] = map_object_clone(map_object_get_c(sess.map, ids[i]));
        c->snaps.next[i] = map_object_clone(&vals[i]);
        c->snaps.next[i].id = c->snaps.prev[i].id;
        c->snaps.next[i].layer_id = c->snaps.prev[i].layer_id;
        c->snaps.next[i].group_id = c->snaps.prev[i].group_id;
        c->snaps.next[i].spatial_node = c->snaps.prev[i].spatial_node;

        session_val_track(c->ids[i]);
        session_delta_mark_begin();
    float mh = 0.0f;
        bool inf = false;
        enum session_light_domain dom = session_light_caster_dom(
                sess.map, c->snaps.prev[i].layer_id, &mh, &inf);
        struct bbox b0 = map_object_bounds(&c->snaps.prev[i]);
        struct bbox b1 = map_object_bounds(&c->snaps.next[i]);
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, c->ids[i]),
            .domains = dom,
            .inf_height = inf,
            .max_h = mh,
            .box = bbox_union(b0, b1),
        });
    }

    struct str lbl = label.len ? label : str_lit("Edit Objects");
    bool ok = session_push_hist(
            &session_hist_objects_props_ops, c, lbl, coalesce_key,
            sizeof(*c) + len * 2 * sizeof(*c->snaps.prev),
            session_topic_entities | session_topic_history, emit_now);
    if (ok && changed_out) *changed_out = true;
    return ok;
}

bool session_set_objects_props(
        const map_id *ids, size_t len, const struct map_object *vals,
        struct str label, uint64_t coalesce_key)
{
    return session_push_objects_props(ids, len, vals, label, coalesce_key, true, nullptr);
}


// -----------------------------------------------------------------------------
// transform entities (rotate / scale)
// -----------------------------------------------------------------------------

struct session_xform_snap
{
    union
    {
        struct map_object object;
        struct map_text text;
        struct map_light light;
        struct map_portal portal;
        struct map_path path;
        struct map_wall wall;
    };
};

struct session_xform_item
{
    map_id id;
    bool scale_host_offset;
    struct session_xform_snap prev, next;
};

struct session_hist_xform
{
    struct pt pivot;
    double d_angle;
    double scale_factor;
    bool applied_once;
    arr(struct session_xform_item) items;
};

static void session_xform_snap_free(enum map_kind kind, struct session_xform_snap *s)
{
    switch (kind)
    {
    case map_kind_object: { map_object_free(&s->object); break; }
    case map_kind_text:   { map_text_free(&s->text); break; }
    case map_kind_light:  { map_light_free(&s->light); break; }
    case map_kind_portal: { map_portal_free(&s->portal); break; }
    case map_kind_path:   { map_path_free(&s->path); break; }
    case map_kind_wall:   { map_wall_free(&s->wall); break; }
    default:              { break; }
    }
}

static bool session_xform_snap_capture(
        const struct map *m, map_id id, struct session_xform_snap *out)
{
    switch (map_id_kind(id))
    {
    case map_kind_object: {
        const struct map_object *o = map_object_get_c(m, id);
        if (!o) return false;
        out->object = map_object_clone(o);
        return true;
    }
    case map_kind_text: {
        const struct map_text *t = map_text_get_c(m, id);
        if (!t) return false;
        out->text = map_text_clone(t);
        return true;
    }
    case map_kind_light: {
        const struct map_light *l = map_light_get_c(m, id);
        if (!l) return false;
        out->light = map_light_clone(l);
        return true;
    }
    case map_kind_portal: {
        const struct map_portal *p = map_portal_get_c(m, id);
        if (!p) return false;
        out->portal = map_portal_clone(p);
        return true;
    }
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(m, id);
        if (!p) return false;
        out->path = map_path_clone(p);
        return true;
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(m, id);
        if (!w) return false;
        out->wall = map_wall_clone(w);
        return true;
    }
    default: { return false; }
    }
}

static bool session_xform_snap_apply(
        struct map *m, map_id id, const struct session_xform_snap *src)
{
    switch (map_id_kind(id))
    {
    case map_kind_object: { return session_apply_object_snap(m, id, &src->object); }
    case map_kind_text:   { return session_apply_text_snap(m, id, &src->text); }
    case map_kind_light:  { return session_apply_light_snap(m, id, &src->light); }
    case map_kind_portal: { return session_apply_portal_snap(m, id, &src->portal); }
    case map_kind_path:   { return session_apply_path_snap(m, id, &src->path); }
    case map_kind_wall:   { return session_apply_wall_snap(m, id, &src->wall); }
    default:              { return false; }
    }
}

static bool session_xform_scale_hosted_portal(
        struct map *m, map_id id, double scale_factor, bool scale_offset)
{
    struct map_portal *ptl = map_portal_get(m, id);
    if (!ptl || ptl->host.id == map_id_nil) return false;
    if (scale_factor == 1.0) return true;

    double ns = ptl->scale * scale_factor;
    double noff = scale_offset ? (ptl->host.offset * scale_factor) : ptl->host.offset;
    if (!f64_is_pos(ns) || !isfinite(noff)) return false;

    struct map_portal probe = map_portal_clone(ptl);
    probe.scale = ns;
    probe.host.offset = noff;
    struct map_wall host_tmp = {0};
    const struct map_wall *host = nullptr;
    bool ok = map_portal_valid(&probe)
        && map_resolve_portal_host(m, &probe, &host_tmp, &host)
        && bbox_valid(map_portal_bounds(&probe, host));
    map_portal_free(&probe);
    if (!ok) return false;

    ptl->scale = ns;
    ptl->host.offset = noff;
    return map_entity_sync_spatial(m, id);
}

static bool session_xform_first_apply(struct session_hist_xform *c, struct map *m)
{
    size_t done = 0;
    for (; done < c->items.len; ++done) {
        map_id id = c->items.v[done].id;
        bool ok = false;
        if (map_id_kind(id) == map_kind_portal &&
            c->items.v[done].prev.portal.host.id != map_id_nil)
        {
            ok = session_xform_scale_hosted_portal(
                    m, id, c->scale_factor, c->items.v[done].scale_host_offset);
        }
        else {
            ok = map_entity_transform(m, id, c->pivot, c->d_angle, c->scale_factor);
        }
        if (!ok) {
            for (size_t j = done; j-- > 0; )
                (void) session_xform_snap_apply(m, c->items.v[j].id, &c->items.v[j].prev);
            return false;
        }
    }

    for (size_t i = 0; i < c->items.len; ++i) {
        bool ok = session_xform_snap_capture(m, c->items.v[i].id, &c->items.v[i].next);
        assert(ok);
    }
    c->applied_once = true;
    return true;
}

static bool session_hist_xform_set(
        struct session_hist_xform *c, struct map *m, bool use_next)
{
    for (size_t i = 0; i < c->items.len; ++i) {
        const struct session_xform_snap *src =
            use_next ? &c->items.v[i].next : &c->items.v[i].prev;
        if (!session_xform_snap_apply(m, c->items.v[i].id, src)) {
            for (size_t j = i + 1; j-- > 0; ) {
                const struct session_xform_snap *rb =
                    use_next ? &c->items.v[j].prev : &c->items.v[j].next;
                (void) session_xform_snap_apply(m, c->items.v[j].id, rb);
            }
            return false;
        }
    }
    return true;
}

static bool session_hist_xform_apply(void *raw, void *doc)
{
    struct session_hist_xform *c = raw;
    if (!c->applied_once) return session_xform_first_apply(c, doc);
    return session_hist_xform_set(c, doc, true);
}

static bool session_hist_xform_revert(void *raw, void *doc)
{
    return session_hist_xform_set(raw, doc, false);
}

static bool session_hist_xform_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_xform *p = prev_raw;
    struct session_hist_xform *n = next_raw;
    if (p->items.len != n->items.len) return false;
    for (size_t i = 0; i < p->items.len; ++i) {
        if (p->items.v[i].id != n->items.v[i].id) return false;
    }
    for (size_t i = 0; i < p->items.len; ++i) {
        enum map_kind kind = map_id_kind(p->items.v[i].id);
        session_xform_snap_free(kind, &p->items.v[i].next);
        p->items.v[i].next = n->items.v[i].next;
        n->items.v[i].next = (struct session_xform_snap) {0};
    }
    return true;
}

static void session_hist_xform_free(void *raw)
{
    struct session_hist_xform *c = raw;
    for (size_t i = 0; i < c->items.len; ++i) {
        enum map_kind kind = map_id_kind(c->items.v[i].id);
        session_xform_snap_free(kind, &c->items.v[i].prev);
        if (c->applied_once) session_xform_snap_free(kind, &c->items.v[i].next);
    }
    arr_free(&c->items);
    mem_free(c);
}

static const struct hist_ops session_hist_xform_ops = {
    .apply = session_hist_xform_apply,
    .revert = session_hist_xform_revert,
    .coalesce = session_hist_xform_coalesce,
    .free = session_hist_xform_free,
};

static bool session_xform_leaf_supported(enum map_kind kind)
{
    return kind == map_kind_object || kind == map_kind_text ||
        kind == map_kind_light ||
        kind == map_kind_portal || kind == map_kind_path || kind == map_kind_wall;
}

static void session_xform_collect_leaf(
        struct htable *seen, map_id id, map_id_arr *non_portals, map_id_arr *portals)
{
    enum map_kind kind = map_entity_kind(sess.map, id);
    if (!session_xform_leaf_supported(kind) || session_entity_locked(id)) return;
    if (!htable_put(seen, id, 1).ok) return;
    arr_push(kind == map_kind_portal ? portals : non_portals, id);
}

bool session_transform_entities(
        const map_id *ids, size_t len, struct pt pivot,
        double d_angle, double scale_factor,
        struct str label, uint64_t coalesce_key)
{
    if (!sess.map || !ids || !len ||
        !pt_finite(pivot) || !isfinite(d_angle) || !f64_is_pos(scale_factor))
        return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    locus_cleanup(arr_cleanup) map_id_arr non_portals = {0};
    locus_cleanup(arr_cleanup) map_id_arr portals = {0};

    session_delta_mark_begin();
    for (size_t i = 0; i < len; ++i) {
        if (map_entity_kind(sess.map, ids[i]) == map_kind_group) {
            if (session_entity_locked(ids[i])) continue;
            map_group_collect_leaves(sess.map, ids[i], &leaves);
            for (size_t j = 0; j < leaves.len; ++j)
                session_xform_collect_leaf(&seen, leaves.v[j], &non_portals, &portals);
        }
        else {
            session_xform_collect_leaf(&seen, ids[i], &non_portals, &portals);
        }
    }

    if (!non_portals.len && !portals.len) return false;
    if (d_angle == 0.0 && scale_factor == 1.0) return true;

    struct session_hist_xform *c = mem_alloc_t(c);
    c->pivot = pivot;
    c->d_angle = d_angle;
    c->scale_factor = scale_factor;
    arr_reserve(&c->items, non_portals.len + portals.len);

    for (size_t i = 0; i < non_portals.len; ++i) {
        struct session_xform_item it = { .id = non_portals.v[i] };
        if (!session_xform_snap_capture(sess.map, it.id, &it.prev)) {
            session_hist_xform_free(c);
            return false;
        }
        arr_push(&c->items, it);
    }
    for (size_t i = 0; i < portals.len; ++i) {
        struct session_xform_item it = { .id = portals.v[i] };
        if (!session_xform_snap_capture(sess.map, it.id, &it.prev)) {
            session_hist_xform_free(c);
            return false;
        }
        it.scale_host_offset = it.prev.portal.host.id != map_id_nil
            && htable_get(&seen, it.prev.portal.host.id).ok;
        arr_push(&c->items, it);
    }

    uint32_t topics = session_topic_entities | session_topic_history;
    locus_cleanup(arr_cleanup) map_id_arr item_ids = {0};
    locus_cleanup(arr_cleanup) arr(struct session_light_edit) prevs = {0};
    arr_reserve(&item_ids, c->items.len);
    arr_reserve(&prevs, c->items.len);
    for (size_t i = 0; i < c->items.len; ++i) {
        map_id id = c->items.v[i].id;
        session_val_track(id);
        arr_push(&item_ids, id);
        struct session_light_edit ed = {0};
        (void) session_capture_ent_light_edit(sess.map, id, bbox_nil(), &ed);
        arr_push(&prevs, ed);
        if (map_id_kind(id) == map_kind_light)
            topics |= session_topic_lights;
    }

    struct str lbl = label.len ? label : str_lit("Transform Entities");
    if (!session_push_hist(
            &session_hist_xform_ops, c, lbl, coalesce_key,
            sizeof(*c) + c->items.len * sizeof(*c->items.v),
            0, false))
    {
        return false;
    }

    for (size_t i = 0; i < item_ids.len; ++i)
        session_record_ent_light_merge(&prevs.v[i], sess.map, item_ids.v[i]);
    session_emit_post_hist(topics);
    return true;
}


// -----------------------------------------------------------------------------
// intra-layer Z-order
// -----------------------------------------------------------------------------

struct session_zorder_layer
{
    map_id layer_id;
    map_id_arr prev, next;
};

struct session_hist_zorder
{
    arr(struct session_zorder_layer) layers;
};

static bool session_hist_zorder_set(
        struct session_hist_zorder *c, struct map *m, bool use_next)
{
    for (size_t i = 0; i < c->layers.len; ++i) {
        const struct session_zorder_layer *l = &c->layers.v[i];
        const map_id_arr *items = use_next ? &l->next : &l->prev;
        if (!map_layer_set_items_order(m, l->layer_id, items->v, items->len)) {
            for (size_t j = i; j-- > 0; ) {
                const struct session_zorder_layer *rl = &c->layers.v[j];
                const map_id_arr *rb = use_next ? &rl->prev : &rl->next;
                (void) map_layer_set_items_order(m, rl->layer_id, rb->v, rb->len);
            }
            return false;
        }
    }
    return true;
}

static bool session_hist_zorder_apply(void *raw, void *doc)
{
    return session_hist_zorder_set(raw, doc, true);
}

static bool session_hist_zorder_revert(void *raw, void *doc)
{
    return session_hist_zorder_set(raw, doc, false);
}

static void session_hist_zorder_free(void *raw)
{
    struct session_hist_zorder *c = raw;
    for (size_t i = 0; i < c->layers.len; ++i) {
        arr_free(&c->layers.v[i].prev);
        arr_free(&c->layers.v[i].next);
    }
    arr_free(&c->layers);
    mem_free(c);
}

static const struct hist_ops session_hist_zorder_ops = {
    .apply = session_hist_zorder_apply,
    .revert = session_hist_zorder_revert,
    .free = session_hist_zorder_free,
};

struct session_zorder_bucket
{
    map_id layer_id;
    map_id_arr ids;
};
typedef arr(struct session_zorder_bucket) session_zorder_bucket_arr;

static void session_zorder_push_leaf(
        struct htable *seen, session_zorder_bucket_arr *buckets, map_id id)
{
    enum map_kind kind = map_entity_kind(sess.map, id);
    if (kind == map_kind_nil || kind == map_kind_area) return;
    if (kind == map_kind_portal) {
        const struct map_portal *ptl = map_portal_get_c(sess.map, id);
        if (!ptl || ptl->host.id != map_id_nil) return;
    }
    if (session_entity_locked(id)) return;
    if (!htable_put(seen, id, 1).ok) return;

    map_id lid = map_entity_layer_id(sess.map, id);
    if (!lid) return;
    for (size_t i = 0; i < buckets->len; ++i) {
        if (buckets->v[i].layer_id == lid) {
            arr_push(&buckets->v[i].ids, id);
            return;
        }
    }
    struct session_zorder_bucket b = { .layer_id = lid };
    arr_push(&b.ids, id);
    arr_push(buckets, b);
}

static struct str session_zorder_label(enum map_zorder_op op)
{
    switch (op)
    {
    case map_zorder_forward:  { return str_lit("Bring Forward"); }
    case map_zorder_backward: { return str_lit("Send Backward"); }
    case map_zorder_front:    { return str_lit("Bring to Front"); }
    case map_zorder_back:     { return str_lit("Send to Back"); }
    default:                  { return str_lit("Reorder Z-Order"); }
    }
}

bool session_reorder_entities(
        const map_id *ids, size_t len, enum map_zorder_op op)
{
    if (!sess.map || !ids || !len || op > map_zorder_back) return false;
    session_brush_stroke_cancel_impl(true);

    locus_cleanup(htable_free) struct htable seen = {0};
    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    session_zorder_bucket_arr buckets = {0};

    session_delta_mark_begin();
    for (size_t i = 0; i < len; ++i) {
        if (map_entity_kind(sess.map, ids[i]) == map_kind_group) {
            if (session_entity_locked(ids[i])) continue;
            map_group_collect_leaves(sess.map, ids[i], &leaves);
            for (size_t j = 0; j < leaves.len; ++j)
                session_zorder_push_leaf(&seen, &buckets, leaves.v[j]);
        }
        else {
            session_zorder_push_leaf(&seen, &buckets, ids[i]);
        }
    }

    struct session_hist_zorder *c = mem_alloc_t(c);
    for (size_t i = 0; i < buckets.len; ++i) {
        const struct map_layer *l = map_layer_c(sess.map, buckets.v[i].layer_id, nullptr);
        if (!l) continue;
        locus_cleanup(arr_cleanup) map_id_arr prev = {0};
        arr_copy(&prev, &l->items);
        if (!map_layer_reorder_items(
                sess.map, buckets.v[i].layer_id,
                buckets.v[i].ids.v, buckets.v[i].ids.len, op))
            continue;

        struct session_zorder_layer zl = { .layer_id = buckets.v[i].layer_id };
        arr_copy(&zl.next, &l->items);
        zl.prev = prev;
        prev = (map_id_arr) {0};
        (void) map_layer_set_items_order(
                sess.map, zl.layer_id, zl.prev.v, zl.prev.len);
        arr_push(&c->layers, zl);
    }

    for (size_t i = 0; i < buckets.len; ++i) arr_free(&buckets.v[i].ids);
    arr_free(&buckets);

    if (!c->layers.len) {
        session_hist_zorder_free(c);
        return false;
    }

    session_delta_mark_begin();
    size_t mem_bytes = sizeof(*c) + c->layers.len * sizeof(*c->layers.v);
    for (size_t i = 0; i < c->layers.len; ++i) {
        mem_bytes += (c->layers.v[i].prev.len + c->layers.v[i].next.len) * sizeof(map_id);
        const struct map_layer *l = map_layer_c(sess.map, c->layers.v[i].layer_id, nullptr);
        if (l && l->visible && l->printable) {
            session_record_light_edit((struct session_light_edit) {
                .level_id = map_entity_level_id(sess.map, c->layers.v[i].layer_id),
                .domains = session_light_dom_albedo,
                .box = bbox_nil(),
            });
        }
    }

    return session_push_hist(
            &session_hist_zorder_ops, c, session_zorder_label(op), 0,
            mem_bytes,
            session_topic_entities | session_topic_history, true);
}

bool session_entity_is_movable_layer_item(const struct map *m, map_id id)
{
    if (!m || !id) return false;
    enum map_kind kind = map_entity_kind(m, id);
    if (kind == map_kind_brush || kind == map_kind_path || kind == map_kind_wall ||
        kind == map_kind_object || kind == map_kind_text)
        return true;
    if (kind == map_kind_portal) {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        return ptl && ptl->host.id == map_id_nil;
    }
    return false;
}

static bool session_push_layer_place_order(
        map_id target_layer_id,
        const map_id_arr *moved,
        const struct htable *moved_set,
        size_t insert_ix,
        bool *out_changed)
{
    *out_changed = false;
    const struct map_layer *l = map_layer_c(sess.map, target_layer_id, nullptr);
    if (!l) return false;

    size_t raw_ix = locus_min(insert_ix, l->items.len);
    size_t removed_below = 0;
    locus_cleanup(arr_cleanup) map_id_arr remaining = {0};
    arr_reserve(&remaining, l->items.len);

    for (size_t i = 0; i < l->items.len; ++i) {
        map_id id = l->items.v[i];
        if (htable_get(moved_set, id).ok) {
            if (i < raw_ix) removed_below++;
            continue;
        }
        arr_push(&remaining, id);
    }

    size_t adj_ix = raw_ix - removed_below;
    map_id_arr next = {0};
    arr_reserve(&next, remaining.len + moved->len);
    for (size_t i = 0; i < adj_ix; ++i) arr_push(&next, remaining.v[i]);
    for (size_t i = 0; i < moved->len; ++i) arr_push(&next, moved->v[i]);
    for (size_t i = adj_ix; i < remaining.len; ++i) arr_push(&next, remaining.v[i]);

    if (next.len == l->items.len &&
        memcmp(next.v, l->items.v, next.len * sizeof(next.v[0])) == 0)
    {
        arr_free(&next);
        return true;
    }

    struct session_zorder_layer zl = { .layer_id = target_layer_id, .next = next };
    arr_copy(&zl.prev, &l->items);

    struct session_hist_zorder *c = mem_alloc_t(c);
    arr_push(&c->layers, zl);
    size_t mem_bytes = sizeof(*c) + sizeof(*c->layers.v)
        + (zl.prev.len + zl.next.len) * sizeof(map_id);
    if (!session_push_hist(
            &session_hist_zorder_ops, c, str_lit("Reorder Z-Order"), 0,
            mem_bytes, 0, false))
        return false;

    *out_changed = true;
    return true;
}

bool session_move_entities_to_layer_pos(
        const map_id *ids, size_t len, map_id target_layer_id, size_t insert_ix)
{
    if (!sess.map || !sess.hist || !ids || !len) return false;
    const struct map_level *dst_lvl = nullptr;
    const struct map_layer *dst_lyr = map_layer_c(sess.map, target_layer_id, &dst_lvl);
    if (!dst_lyr || !dst_lvl || dst_lvl->id != sess.map->active_level || dst_lyr->locked)
        return false;

    session_brush_stroke_cancel_impl(true);
    dst_lyr = map_layer_c(sess.map, target_layer_id, &dst_lvl);
    if (!dst_lyr || !dst_lvl || dst_lvl->id != sess.map->active_level || dst_lyr->locked)
        return false;

    locus_cleanup(htable_free) struct htable moved_set = {0};
    locus_cleanup(arr_cleanup) map_id_arr moved = {0};
    locus_cleanup(arr_cleanup) map_id_arr need_layer = {0};

    session_delta_mark_begin();
    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        if (!session_entity_on_active_level(id) ||
            !session_entity_is_movable_layer_item(sess.map, id) ||
            session_entity_locked(id))
            continue;
        if (!htable_put(&moved_set, id, 1).ok) continue;
        arr_push(&moved, id);
        if (map_entity_layer_id(sess.map, id) != target_layer_id)
            arr_push(&need_layer, id);
    }
    if (!moved.len) return false;

    struct str lbl = need_layer.len
        ? str_lit("Move to Layer") : str_lit("Reorder Z-Order");
    session_tx_begin(lbl);

    if (need_layer.len &&
        !session_push_entities_layer(need_layer.v, need_layer.len, target_layer_id, false))
    {
        session_tx_abort();
        return false;
    }

    bool order_changed = false;
    if (!session_push_layer_place_order(
            target_layer_id, &moved, &moved_set, insert_ix, &order_changed))
    {
        session_tx_abort();
        return false;
    }

    bool any_changed = (need_layer.len > 0) || order_changed;
    if (!session_tx_end(0) || !any_changed) return false;

    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, target_layer_id),
        .domains = session_light_dom_global,
        .inf_height = true,
        .max_h = INFINITY,
        .box = bbox_nil(),
    });
    session_post_hist(session_topic_entities | session_topic_history);
    return true;
}
