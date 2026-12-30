/* lights.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// level lighting environment
// -----------------------------------------------------------------------------

struct session_hist_level_lighting
{
    map_id level_id;
    struct map_light_env prev, next;
};

static bool session_hist_level_lighting_apply(void *raw, void *doc)
{
    const struct session_hist_level_lighting *c = raw;
    return map_level_set_lighting(doc, c->level_id, &c->next);
}

static bool session_hist_level_lighting_revert(void *raw, void *doc)
{
    const struct session_hist_level_lighting *c = raw;
    return map_level_set_lighting(doc, c->level_id, &c->prev);
}

static bool session_hist_level_lighting_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_level_lighting *p = prev_raw;
    const struct session_hist_level_lighting *n = next_raw;
    if (p->level_id != n->level_id) return false;
    p->next = n->next;
    return true;
}

static const struct hist_ops session_hist_level_lighting_ops = {
    .apply = session_hist_level_lighting_apply,
    .revert = session_hist_level_lighting_revert,
    .coalesce = session_hist_level_lighting_coalesce,
    .free = mem_free,
};

bool session_set_level_lighting(
        map_id level_id, const struct map_light_env *env,
        struct str label, uint64_t coalesce_key)
{
    if (!sess.map || !env || !map_light_env_valid(env)) return false;
    const struct map_level *lvl = map_level_c(sess.map, level_id);
    if (!lvl) return false;
    if (map_light_env_eq(&lvl->lighting, env)) return true;

    struct session_hist_level_lighting *c = mem_alloc_t(c);
    *c = (struct session_hist_level_lighting) {
        .level_id = level_id,
        .prev = lvl->lighting,
        .next = *env,
    };
    session_delta_mark_begin();
    session_record_light_edit((struct session_light_edit) {
        .level_id = level_id,
        .domains = session_light_dom_env,
        .box = bbox_nil(),
    });
    struct str lbl = label.len ? label : str_lit("Level Lighting");
    return session_push_hist(
            &session_hist_level_lighting_ops, c, lbl, coalesce_key, sizeof(*c),
            session_topic_lights | session_topic_history, true);
}


// -----------------------------------------------------------------------------
// add light & edit light props
// -----------------------------------------------------------------------------

struct session_hist_add_light
{
    map_id level_id, id;
    bool has_id;
    struct map_light snap;
};

static bool session_hist_add_light_apply(void *raw, void *doc)
{
    struct session_hist_add_light *c = raw;
    struct map *m = doc;
    if (c->has_id) return map_restore_light(m, c->level_id, &c->snap);

    c->id = map_add_light(m, c->level_id, &c->snap);
    if (!c->id) return false;
    map_light_free(&c->snap);
    c->snap = map_light_clone(map_light_get_c(m, c->id));
    c->has_id = true;
    return true;
}

static bool session_hist_add_light_revert(void *raw, void *doc)
{
    struct session_hist_add_light *c = raw;
    return map_del_entity(doc, c->id);
}

static void session_hist_add_light_free(void *raw)
{
    struct session_hist_add_light *c = raw;
    map_light_free(&c->snap);
    mem_free(c);
}

static size_t session_hist_add_light_size(const void *raw)
{
    const struct session_hist_add_light *c = raw;
    return sizeof(*c) + c->snap.name.cap + c->snap.cookie.uri.cap;
}

static const struct hist_ops session_hist_add_light_ops = {
    .apply = session_hist_add_light_apply,
    .revert = session_hist_add_light_revert,
    .free = session_hist_add_light_free,
    .size_bytes = session_hist_add_light_size,
};

map_id session_add_light(map_id level_id, const struct map_light *src)
{
    if (!sess.map || !src || !map_light_valid(src)) return map_id_nil;
    if (!map_level_c(sess.map, level_id) || !bbox_valid(map_light_bounds(src)))
        return map_id_nil;

    struct session_hist_add_light *c = mem_alloc_t(c);
    c->level_id = level_id;
    c->snap = map_light_clone(src);
    session_delta_mark_begin();
    session_record_light_edit((struct session_light_edit) {
        .level_id = level_id,
        .domains = session_light_dom_lights,
        .box = session_light_reach_box(src),
    });
    if (!session_push_hist(
            &session_hist_add_light_ops, c, str_lit("Add Light"), 0, sizeof(*c),
            session_topic_lights | session_topic_history, true))
    {
        return map_id_nil;
    }
    return c->id;
}

struct session_hist_lights_props
{
    size_t len;
    map_id *ids;
    struct { struct map_light *prev, *next; } snaps;
};

static bool session_apply_light_snap(
        struct map *m, map_id id, const struct map_light *src)
{
    struct map_light *dst = map_light_get(m, id);
    if (!dst) return false;
    bool tree_diff = !str_eq(strbuf_str(&dst->name), strbuf_str(&src->name))
        || !map_asset_ref_eq(&dst->cookie, &src->cookie);
    bool sync_spatial = !pt_eq(dst->pos, src->pos) || dst->radius.source != src->radius.source;
    map_id saved_id = dst->id;
    map_id saved_group = dst->group_id;
    bvh_node saved_node = dst->spatial_node;

    map_light_free(dst);
    *dst = map_light_clone(src);
    dst->id = saved_id;
    dst->group_id = saved_group;
    dst->spatial_node = saved_node;
    if (tree_diff) map_bump_tree_gen(m);
    return !sync_spatial || map_entity_sync_spatial(m, id);
}

static bool session_hist_lights_props_set(
        struct session_hist_lights_props *c, struct map *m, bool use_next)
{
    const struct map_light *src = use_next ? c->snaps.next : c->snaps.prev;
    const struct map_light *rollback = use_next ? c->snaps.prev : c->snaps.next;
    for (size_t i = 0; i < c->len; ++i) {
        if (!session_apply_light_snap(m, c->ids[i], &src[i])) {
            for (size_t j = i; j-- > 0; )
                (void) session_apply_light_snap(m, c->ids[j], &rollback[j]);
            return false;
        }
    }
    return true;
}

static bool session_hist_lights_props_apply(void *raw, void *doc)
{
    return session_hist_lights_props_set(raw, doc, true);
}

static bool session_hist_lights_props_revert(void *raw, void *doc)
{
    return session_hist_lights_props_set(raw, doc, false);
}

static bool session_hist_lights_props_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_lights_props *p = prev_raw;
    struct session_hist_lights_props *n = next_raw;
    if (p->len != n->len) return false;
    if (memcmp(p->ids, n->ids, p->len * sizeof(*p->ids)) != 0) return false;

    for (size_t i = 0; i < p->len; ++i) map_light_free(&p->snaps.next[i]);
    mem_free(p->snaps.next);
    p->snaps.next = n->snaps.next;
    n->snaps.next = nullptr;
    return true;
}

static void session_hist_lights_props_free(void *raw)
{
    struct session_hist_lights_props *c = raw;
    for (size_t i = 0; i < c->len; ++i) {
        if (c->snaps.prev) map_light_free(&c->snaps.prev[i]);
        if (c->snaps.next) map_light_free(&c->snaps.next[i]);
    }
    mem_free(c->snaps.prev);
    mem_free(c->snaps.next);
    mem_free(c->ids);
    mem_free(c);
}

static size_t session_hist_lights_props_size(const void *raw)
{
    const struct session_hist_lights_props *c = raw;
    size_t extra = c->len * (sizeof(*c->ids) + 2U * sizeof(*c->snaps.prev));
    for (size_t i = 0; i < c->len; ++i) {
        if (c->snaps.prev)
            extra += c->snaps.prev[i].name.cap + c->snaps.prev[i].cookie.uri.cap;
        if (c->snaps.next)
            extra += c->snaps.next[i].name.cap + c->snaps.next[i].cookie.uri.cap;
    }
    return sizeof(*c) + extra;
}

static const struct hist_ops session_hist_lights_props_ops = {
    .apply = session_hist_lights_props_apply,
    .revert = session_hist_lights_props_revert,
    .coalesce = session_hist_lights_props_coalesce,
    .free = session_hist_lights_props_free,
    .size_bytes = session_hist_lights_props_size,
};

static bool session_push_lights_props(
        const map_id *ids, size_t len, const struct map_light *vals,
        struct str label, uint64_t coalesce_key, bool emit_now, bool *changed_out)
{
    if (changed_out) *changed_out = false;
    if (!sess.map || !ids || !vals || !len) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    bool any_changed = false;
    for (size_t i = 0; i < len; ++i) {
        const struct map_light *cur = map_light_get_c(sess.map, ids[i]);
        if (!cur || !htable_put(&seen, ids[i], 1).ok) return false;
        if (!map_light_valid(&vals[i]) || !bbox_valid(map_light_bounds(&vals[i])))
            return false;
        locus_cleanup(map_light_free) struct map_light probe = map_light_clone(&vals[i]);
        probe.group_id = cur->group_id;
        if (!map_light_eq(cur, &probe)) any_changed = true;
    }
    if (!any_changed) return true;

    struct session_hist_lights_props *c = mem_alloc_t(c);
    c->len = len;
    c->ids = mem_array_alloc_t(*c->ids, len);
    c->snaps.prev = mem_array_alloc_t(*c->snaps.prev, len);
    c->snaps.next = mem_array_alloc_t(*c->snaps.next, len);
    session_delta_mark_begin();
    for (size_t i = 0; i < len; ++i) {
        c->ids[i] = ids[i];
        c->snaps.prev[i] = map_light_clone(map_light_get_c(sess.map, ids[i]));
        c->snaps.next[i] = map_light_clone(&vals[i]);
        c->snaps.next[i].id = c->snaps.prev[i].id;
        c->snaps.next[i].group_id = c->snaps.prev[i].group_id;
        c->snaps.next[i].spatial_node = c->snaps.prev[i].spatial_node;

        session_val_track(c->ids[i]);
        struct bbox b0 = session_light_reach_box(&c->snaps.prev[i]);
        struct bbox b1 = session_light_reach_box(&c->snaps.next[i]);
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, c->ids[i]),
            .domains = session_light_dom_lights,
            .box = bbox_union(b0, b1),
        });
    }

    struct str lbl = label.len ? label : str_lit("Edit Lights");
    bool ok = session_push_hist(
            &session_hist_lights_props_ops, c, lbl, coalesce_key,
            sizeof(*c) + len * 2 * sizeof(*c->snaps.prev),
            session_topic_lights | session_topic_history, emit_now);
    if (ok && changed_out) *changed_out = true;
    return ok;
}

bool session_set_lights_props(
        const map_id *ids, size_t len, const struct map_light *vals,
        struct str label, uint64_t coalesce_key)
{
    return session_push_lights_props(ids, len, vals, label, coalesce_key, true, nullptr);
}
