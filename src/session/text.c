/* text.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// add text
// -----------------------------------------------------------------------------

struct session_hist_add_text
{
    map_id layer_id, id;
    bool has_id;
    struct map_text snap;
};

static bool session_hist_add_text_apply(void *raw, void *doc)
{
    struct session_hist_add_text *c = raw;
    struct map *m = doc;
    if (c->has_id) return map_restore_text(m, &c->snap);

    c->id = map_add_text(m, c->layer_id, &c->snap);
    if (!c->id) return false;
    map_text_free(&c->snap);
    c->snap = map_text_clone(map_text_get_c(m, c->id));
    c->has_id = true;
    return true;
}

static bool session_hist_add_text_revert(void *raw, void *doc)
{
    struct session_hist_add_text *c = raw;
    return map_del_entity(doc, c->id);
}

static void session_hist_add_text_free(void *raw)
{
    struct session_hist_add_text *c = raw;
    map_text_free(&c->snap);
    mem_free(c);
}

static size_t session_hist_add_text_size(const void *raw)
{
    const struct session_hist_add_text *c = raw;
    return sizeof(*c) + c->snap.text.cap + c->snap.font.family.cap + c->snap.font.style.cap;
}

static const struct hist_ops session_hist_add_text_ops = {
    .apply = session_hist_add_text_apply,
    .revert = session_hist_add_text_revert,
    .free = session_hist_add_text_free,
    .size_bytes = session_hist_add_text_size,
};

map_id session_add_text(map_id layer_id, const struct map_text *src)
{
    if (!sess.map || !src || !map_text_valid(src)) return map_id_nil;
    if (!map_layer_c(sess.map, layer_id, nullptr) || !bbox_valid(map_text_bounds(src)))
        return map_id_nil;

    struct session_hist_add_text *c = mem_alloc_t(c);
    c->layer_id = layer_id;
    c->snap = map_text_clone(src);
    session_delta_mark_begin();
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, layer_id),
        .domains = session_light_dom_albedo,
        .box = map_text_bounds(src),
    });
    if (!session_push_hist(
            &session_hist_add_text_ops, c, str_lit("Add Text"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, true))
    {
        return map_id_nil;
    }
    return c->id;
}


// -----------------------------------------------------------------------------
// edit text props & dim sync
// -----------------------------------------------------------------------------

struct session_hist_texts_props
{
    size_t len;
    map_id *ids;
    struct { struct map_text *prev, *next; } snaps;
};

static bool session_apply_text_snap(struct map *m, map_id id, const struct map_text *src)
{
    struct map_text *dst = map_text_get(m, id);
    if (!dst) return false;
    bool tree_diff = !str_eq(strbuf_str(&dst->text), strbuf_str(&src->text));
    map_id saved_id = dst->id;
    map_id saved_layer = dst->layer_id;
    map_id saved_group = dst->group_id;
    bvh_node saved_node = dst->spatial_node;

    map_text_free(dst);
    *dst = map_text_clone(src);
    dst->id = saved_id;
    dst->layer_id = saved_layer;
    dst->group_id = saved_group;
    dst->spatial_node = saved_node;
    if (tree_diff) map_bump_tree_gen(m);
    return map_entity_sync_spatial(m, id);
}

static bool session_hist_texts_props_set(
        struct session_hist_texts_props *c, struct map *m, bool use_next)
{
    const struct map_text *src = use_next ? c->snaps.next : c->snaps.prev;
    const struct map_text *rollback = use_next ? c->snaps.prev : c->snaps.next;
    for (size_t i = 0; i < c->len; ++i) {
        if (!session_apply_text_snap(m, c->ids[i], &src[i])) {
            for (size_t j = i + 1; j-- > 0; )
                (void) session_apply_text_snap(m, c->ids[j], &rollback[j]);
            return false;
        }
    }
    return true;
}

static bool session_hist_texts_props_apply(void *raw, void *doc)
{
    return session_hist_texts_props_set(raw, doc, true);
}

static bool session_hist_texts_props_revert(void *raw, void *doc)
{
    return session_hist_texts_props_set(raw, doc, false);
}

static bool session_hist_texts_props_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_texts_props *p = prev_raw;
    struct session_hist_texts_props *n = next_raw;
    if (p->len != n->len) return false;
    if (memcmp(p->ids, n->ids, p->len * sizeof(*p->ids)) != 0) return false;

    for (size_t i = 0; i < p->len; ++i) map_text_free(&p->snaps.next[i]);
    mem_free(p->snaps.next);
    p->snaps.next = n->snaps.next;
    n->snaps.next = nullptr;
    return true;
}

static void session_hist_texts_props_free(void *raw)
{
    struct session_hist_texts_props *c = raw;
    for (size_t i = 0; i < c->len; ++i) {
        if (c->snaps.prev) map_text_free(&c->snaps.prev[i]);
        if (c->snaps.next) map_text_free(&c->snaps.next[i]);
    }
    mem_free(c->snaps.prev);
    mem_free(c->snaps.next);
    mem_free(c->ids);
    mem_free(c);
}

static const struct hist_ops session_hist_texts_props_ops = {
    .apply = session_hist_texts_props_apply,
    .revert = session_hist_texts_props_revert,
    .coalesce = session_hist_texts_props_coalesce,
    .free = session_hist_texts_props_free,
};

bool session_set_texts_props(
        const map_id *ids, size_t len, const struct map_text *vals,
        struct str label, uint64_t coalesce_key)
{
    if (!sess.map || !ids || !vals || !len) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    bool any_changed = false;
    for (size_t i = 0; i < len; ++i) {
        const struct map_text *cur = map_text_get_c(sess.map, ids[i]);
        if (!cur || !htable_put(&seen, ids[i], 1).ok) return false;
        if (!map_text_valid(&vals[i]) || !bbox_valid(map_text_bounds(&vals[i]))) return false;
        locus_cleanup(map_text_free) struct map_text probe = map_text_clone(&vals[i]);
        probe.layer_id = cur->layer_id;
        probe.group_id = cur->group_id;
        if (!map_text_eq(cur, &probe)) any_changed = true;
    }
    if (!any_changed) return true;

    struct session_hist_texts_props *c = mem_alloc_t(c);
    c->len = len;
    c->ids = mem_array_alloc_t(*c->ids, len);
    c->snaps.prev = mem_array_alloc_t(*c->snaps.prev, len);
    c->snaps.next = mem_array_alloc_t(*c->snaps.next, len);
    session_delta_mark_begin();
    for (size_t i = 0; i < len; ++i) {
        c->ids[i] = ids[i];
        c->snaps.prev[i] = map_text_clone(map_text_get_c(sess.map, ids[i]));
        c->snaps.next[i] = map_text_clone(&vals[i]);
        c->snaps.next[i].id = c->snaps.prev[i].id;
        c->snaps.next[i].layer_id = c->snaps.prev[i].layer_id;
        c->snaps.next[i].group_id = c->snaps.prev[i].group_id;
        c->snaps.next[i].spatial_node = c->snaps.prev[i].spatial_node;

        session_val_track(c->ids[i]);
        struct bbox b0 = map_text_bounds(&c->snaps.prev[i]);
        struct bbox b1 = map_text_bounds(&c->snaps.next[i]);
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, c->ids[i]),
            .domains = session_light_dom_albedo,
            .box = bbox_union(b0, b1),
        });
    }

    struct str lbl = label.len ? label : str_lit("Edit Text");
    return session_push_hist(
            &session_hist_texts_props_ops, c, lbl, coalesce_key,
            sizeof(*c) + len * 2 * sizeof(*c->snaps.prev),
            session_topic_entities | session_topic_history, true);
}

void session_sync_text_dim(map_id id, double w, double h)
{
    if (!sess.map || !id || !isfinite(w) || !isfinite(h) || w < 0.0 || h < 0.0)
        return;

    struct map_text *t = map_text_get(sess.map, id);
    if (!t) return;
    if (fabs(t->cached_dim.w - w) < 1e-6 && fabs(t->cached_dim.h - h) < 1e-6)
        return;

    struct map_text probe = *t;
    probe.cached_dim.w = w;
    probe.cached_dim.h = h;
    if (!bbox_valid(map_text_bounds(&probe))) return;

    t->cached_dim.w = w;
    t->cached_dim.h = h;
    (void) map_entity_sync_spatial(sess.map, id);
}
