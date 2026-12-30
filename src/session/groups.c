/* groups.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// add group, group selection, ungroup & rename
// -----------------------------------------------------------------------------

struct session_hist_add_group
{
    map_id level_id, parent_group_id, id;
    bool has_id;
    struct strbuf name;
    map_id_arr members;
    struct map_group snap;
};

static bool session_hist_add_group_apply(void *raw, void *doc)
{
    struct session_hist_add_group *c = raw;
    struct map *m = doc;
    if (c->has_id) return map_restore_group(m, c->level_id, &c->snap);

    c->id = map_add_group(
            m, c->level_id, strbuf_str(&c->name), c->parent_group_id,
            c->members.v, c->members.len);
    if (!c->id) return false;
    c->snap = map_group_clone(map_group_get_c(m, c->id));
    c->has_id = true;
    return true;
}

static bool session_hist_add_group_revert(void *raw, void *doc)
{
    struct session_hist_add_group *c = raw;
    return map_ungroup(doc, c->id);
}

static void session_hist_add_group_free(void *raw)
{
    struct session_hist_add_group *c = raw;
    strbuf_free(&c->name);
    arr_free(&c->members);
    map_group_free(&c->snap);
    mem_free(c);
}

static const struct hist_ops session_hist_add_group_ops = {
    .apply = session_hist_add_group_apply,
    .revert = session_hist_add_group_revert,
    .free = session_hist_add_group_free,
};

static map_id session_push_add_group(
        map_id level_id, struct str name, map_id parent_group_id,
        const map_id *member_ids, size_t member_len, bool emit_now)
{
    if (!sess.map || !map_valid_opt_name(name)) return map_id_nil;

    struct session_hist_add_group *c = mem_alloc_t(c);
    c->level_id = level_id;
    c->parent_group_id = parent_group_id;
    c->name = strbuf_from(name);
    if (member_len > 0) arr_append(&c->members, member_ids, member_len);

    if (!session_push_hist(
            &session_hist_add_group_ops, c, str_lit("Group"), 0,
            sizeof(*c) + member_len * sizeof(*member_ids),
            session_topic_entities | session_topic_history, emit_now))
    {
        return map_id_nil;
    }
    return c->id;
}

static bool session_group_entity_in_set(const struct htable *set, map_id entity_id)
{
    if (htable_get(set, entity_id).ok) return true;
    for (map_id cur = map_entity_group_id(sess.map, entity_id);
         cur != map_id_nil;
         cur = map_entity_group_id(sess.map, cur))
    {
        if (htable_get(set, cur).ok) return true;
    }
    return false;
}

static bool session_group_wall_in_set(
        const struct htable *set, map_id wall_id, map_id parent_group_id)
{
    if (session_group_entity_in_set(set, wall_id)) return true;
    const struct map_wall *hw = map_wall_get_c(sess.map, wall_id);
    if (!hw || hw->group_id == map_id_nil) return false;
    return hw->group_id == parent_group_id ||
        map_entity_in_group(sess.map, parent_group_id, hw->group_id);
}

static bool session_group_wall_movable(
        const struct htable *set, map_id wall_id, map_id parent_group_id)
{
    locus_cleanup(arr_cleanup) map_portal_ref_arr hosted = {0};
    map_wall_portals_collect(sess.map, wall_id, &hosted);
    for (size_t j = 0; j < hosted.len; ++j) {
        const struct map_portal *ptl = hosted.v[j];
        if (ptl->group_id == map_id_nil || ptl->group_id == parent_group_id)
            continue;
        if (parent_group_id != map_id_nil &&
            map_entity_in_group(sess.map, parent_group_id, ptl->group_id))
            continue;
        if (!session_group_entity_in_set(set, ptl->id)) return false;
    }
    return true;
}

static bool session_ids_contain_light(const map_id *ids, size_t len)
{
    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    for (size_t i = 0; i < len; ++i) {
        enum map_kind k = map_entity_kind(sess.map, ids[i]);
        if (k == map_kind_light) return true;
        if (k != map_kind_group) continue;
        arr_clear(&leaves);
        map_group_collect_leaves(sess.map, ids[i], &leaves);
        for (size_t j = 0; j < leaves.len; ++j) {
            if (map_id_kind(leaves.v[j]) == map_kind_light) return true;
        }
    }
    return false;
}

map_id session_group_selection(struct str name, map_id parent_group_id)
{
    if (!sess.map || !sess.sel.len || !map_valid_opt_name(name)) return map_id_nil;
    if (parent_group_id != map_id_nil) {
        if (!session_entity_on_active_level(parent_group_id) ||
            map_id_kind(parent_group_id) != map_kind_group ||
            session_entity_locked(parent_group_id))
            return map_id_nil;
    }

    locus_cleanup(htable_free) struct htable in_batch = {0};
    locus_cleanup(arr_cleanup) map_id_arr raw = {0};

    for (size_t i = 0; i < sess.sel.len; ++i) {
        map_id id = sess.sel.v[i];
        enum map_kind kind = map_entity_kind(sess.map, id);
        if (!map_kind_groupable(kind) || !session_entity_on_active_level(id)) continue;
        if (session_entity_locked(id)) continue;
        if (map_entity_group_id(sess.map, id) != parent_group_id) continue;
        if (htable_put(&in_batch, id, 1).ok) arr_push(&raw, id);
    }

    // Reject walls hosting portals in descendant groups not moving into the new group.
    size_t write_ix = 0;
    for (size_t i = 0; i < raw.len; ++i) {
        map_id id = raw.v[i];
        if (map_id_kind(id) == map_kind_wall &&
            !session_group_wall_movable(&in_batch, id, parent_group_id))
        {
            (void) htable_del(&in_batch, id);
            continue;
        }
        raw.v[write_ix++] = id;
    }
    raw.len = write_ix;

    // Hosted portals follow their host walls into the new group.
    locus_cleanup(arr_cleanup) map_portal_ref_arr hosted = {0};
    size_t base_n = raw.len;
    for (size_t i = 0; i < base_n; ++i) {
        if (map_id_kind(raw.v[i]) != map_kind_wall) continue;
        map_wall_portals_collect(sess.map, raw.v[i], &hosted);
        for (size_t j = 0; j < hosted.len; ++j) {
            const struct map_portal *ptl = hosted.v[j];
            if (ptl->group_id != parent_group_id || session_entity_locked(ptl->id))
                continue;
            if (htable_put(&in_batch, ptl->id, 1).ok) arr_push(&raw, ptl->id);
        }
    }

    locus_cleanup(arr_cleanup) map_id_arr members = {0};
    for (size_t i = 0; i < raw.len; ++i) {
        map_id id = raw.v[i];
        if (map_id_kind(id) == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(sess.map, id);
            if (!ptl) continue;
            if (ptl->host.id != map_id_nil &&
                !session_group_wall_in_set(&in_batch, ptl->host.id, parent_group_id))
                continue;
        }
        arr_push(&members, id);
    }

    if (!members.len) return map_id_nil;
    bool has_lights = session_ids_contain_light(members.v, members.len);
    map_id gid = session_push_add_group(
            sess.map->active_level, name, parent_group_id,
            members.v, members.len, false);
    if (!gid) return map_id_nil;

    arr_clear(&sess.sel);
    arr_push(&sess.sel, gid);
    session_post_hist(
            session_topic_entities | session_topic_history | session_topic_selection |
            (has_lights ? session_topic_lights : 0));
    return gid;
}

struct session_hist_ungroup
{
    map_id level_id, group_id;
    struct map_group snap;
};

static bool session_hist_ungroup_apply(void *raw, void *doc)
{
    struct session_hist_ungroup *c = raw;
    struct map *m = doc;
    const struct map_group *g = map_group_get_c(m, c->group_id);
    if (!g) return false;
    map_group_free(&c->snap);
    c->snap = map_group_clone(g);
    return map_ungroup(m, c->group_id);
}

static bool session_hist_ungroup_revert(void *raw, void *doc)
{
    struct session_hist_ungroup *c = raw;
    return map_restore_group(doc, c->level_id, &c->snap);
}

static void session_hist_ungroup_free(void *raw)
{
    struct session_hist_ungroup *c = raw;
    map_group_free(&c->snap);
    mem_free(c);
}

static const struct hist_ops session_hist_ungroup_ops = {
    .apply = session_hist_ungroup_apply,
    .revert = session_hist_ungroup_revert,
    .free = session_hist_ungroup_free,
};

struct session_ungroup_item
{
    map_id id;
    uint32_t depth;
};

static int session_ungroup_cmp_desc(const void *pa, const void *pb)
{
    const struct session_ungroup_item *a = pa;
    const struct session_ungroup_item *b = pb;
    if (a->depth != b->depth) return (a->depth > b->depth) ? -1 : 1;
    if (a->id != b->id) return (a->id < b->id) ? -1 : 1;
    return 0;
}

bool session_ungroup_selection(void)
{
    if (!sess.map || !sess.hist || !sess.sel.len) return false;

    locus_cleanup(htable_free) struct htable ungrouped_set = {0};
    locus_cleanup(arr_cleanup) arr(struct session_ungroup_item) targets = {0};

    for (size_t i = 0; i < sess.sel.len; ++i) {
        map_id id = sess.sel.v[i];
        if (map_id_kind(id) != map_kind_group || !session_entity_on_active_level(id))
            continue;
        if (session_entity_locked(id) || !htable_put(&ungrouped_set, id, 1).ok)
            continue;
        arr_push(&targets, ((struct session_ungroup_item) {
            .id = id,
            .depth = map_group_ancestor_depth(sess.map, id),
        }));
    }
    if (!targets.len) return false;

    arr_sort(&targets, session_ungroup_cmp_desc);

    locus_cleanup(htable_free) struct htable child_seen = {0};
    locus_cleanup(arr_cleanup) map_id_arr children = {0};
    for (size_t i = 0; i < targets.len; ++i) {
        const struct map_group *g = map_group_get_c(sess.map, targets.v[i].id);
        for (size_t j = 0; g && j < g->members.len; ++j) {
            map_id mid = g->members.v[j];
            if (htable_get(&ungrouped_set, mid).ok) continue;
            if (htable_put(&child_seen, mid, 1).ok) arr_push(&children, mid);
        }
    }

    hist_tx_begin(sess.hist, str_lit("Ungroup"));
    for (size_t i = 0; i < targets.len; ++i) {
        struct session_hist_ungroup *c = mem_alloc_t(c);
        c->level_id = sess.map->active_level;
        c->group_id = targets.v[i].id;
        if (!session_push_hist(
                &session_hist_ungroup_ops, c, str_lit("Ungroup"), 0,
                sizeof(*c), 0, false))
        {
            hist_tx_abort(sess.hist, sess.map);
            return false;
        }
    }
    if (!hist_tx_end(sess.hist, 0)) return false;

    arr_clear(&sess.sel);
    for (size_t i = 0; i < children.len; ++i) {
        if (session_entity_on_active_level(children.v[i]))
            arr_push(&sess.sel, children.v[i]);
    }
    bool has_lights = session_ids_contain_light(sess.sel.v, sess.sel.len);
    session_post_hist(
            session_topic_entities | session_topic_history | session_topic_selection |
            (has_lights ? session_topic_lights : 0));
    return true;
}

struct session_hist_rename_group
{
    map_id group_id;
    struct strbuf prev, next;
};

static bool session_hist_rename_group_set(
        struct session_hist_rename_group *c, struct map *m, bool use_next)
{
    struct map_group *g = map_group_get(m, c->group_id);
    if (!g) return false;
    struct str next_name = strbuf_str(use_next ? &c->next : &c->prev);
    bool diff = !str_eq(strbuf_str(&g->name), next_name);
    strbuf_set(&g->name, next_name);
    if (diff) map_bump_tree_gen(m);
    return true;
}

static bool session_hist_rename_group_apply(void *raw, void *doc)
{
    return session_hist_rename_group_set(raw, doc, true);
}

static bool session_hist_rename_group_revert(void *raw, void *doc)
{
    return session_hist_rename_group_set(raw, doc, false);
}

static void session_hist_rename_group_free(void *raw)
{
    struct session_hist_rename_group *c = raw;
    strbuf_free(&c->prev);
    strbuf_free(&c->next);
    mem_free(c);
}

static const struct hist_ops session_hist_rename_group_ops = {
    .apply = session_hist_rename_group_apply,
    .revert = session_hist_rename_group_revert,
    .free = session_hist_rename_group_free,
};

bool session_rename_group(map_id group_id, struct str name)
{
    if (!sess.map || !map_valid_opt_name(name)) return false;
    const struct map_group *g = map_group_get_c(sess.map, group_id);
    if (!g) return false;
    if (str_eq(strbuf_str(&g->name), name)) return true;

    struct session_hist_rename_group *c = mem_alloc_t(c);
    c->group_id = group_id;
    c->prev = strbuf_clone(&g->name);
    c->next = strbuf_from(name);
    return session_push_hist(
            &session_hist_rename_group_ops, c, str_lit("Rename Group"), 0,
            sizeof(*c) + c->prev.cap + c->next.cap,
            session_topic_entities | session_topic_history, true);
}


// -----------------------------------------------------------------------------
// bundle stamp (prefabs, paste & duplicate)
// -----------------------------------------------------------------------------

struct session_stamp_snap
{
    map_id id;
    enum map_kind kind;
    locus_pad(7);
    union
    {
        struct map_object object;
        struct map_text text;
        struct map_light light;
        struct map_path path;
        struct map_wall wall;
        struct map_portal portal;
        struct map_area area;
        struct map_group group;
    };
};

struct session_hist_stamp
{
    struct map_bundle bundle;
    struct map_bundle_stamp_opts opts;
    map_id level_id;
    bool has_snaps;
    map_id_arr top_ids;
    map_id_arr all_ids;
    arr(struct session_stamp_snap) snaps;
};

static void session_stamp_snap_free(struct session_stamp_snap *s)
{
    switch (s->kind)
    {
    case map_kind_object: { map_object_free(&s->object); break; }
    case map_kind_text:   { map_text_free(&s->text); break; }
    case map_kind_light:  { map_light_free(&s->light); break; }
    case map_kind_path:   { map_path_free(&s->path); break; }
    case map_kind_wall:   { map_wall_free(&s->wall); break; }
    case map_kind_portal: { map_portal_free(&s->portal); break; }
    case map_kind_area:   { map_area_free(&s->area); break; }
    case map_kind_group:  { map_group_free(&s->group); break; }
    default:              { break; }
    }
}

static bool session_stamp_capture_one(
        const struct map *m, map_id id, struct session_stamp_snap *out)
{
    out->id = id;
    out->kind = map_id_kind(id);
    switch (out->kind)
    {
    case map_kind_object: { out->object = map_object_clone(map_object_get_c(m, id)); return true; }
    case map_kind_text:   { out->text = map_text_clone(map_text_get_c(m, id)); return true; }
    case map_kind_light:  { out->light = map_light_clone(map_light_get_c(m, id)); return true; }
    case map_kind_path:   { out->path = map_path_clone(map_path_get_c(m, id)); return true; }
    case map_kind_wall:   { out->wall = map_wall_clone(map_wall_get_c(m, id)); return true; }
    case map_kind_portal: { out->portal = map_portal_clone(map_portal_get_c(m, id)); return true; }
    case map_kind_area:   { out->area = map_area_clone(map_area_get_c(m, id)); return true; }
    case map_kind_group:  { out->group = map_group_clone(map_group_get_c(m, id)); return true; }
    default:              { return false; }
    }
}

static bool session_stamp_restore_one(
        struct map *m, map_id level_id, const struct session_stamp_snap *s)
{
    switch (s->kind)
    {
    case map_kind_object: { return map_restore_object(m, &s->object); }
    case map_kind_text:   { return map_restore_text(m, &s->text); }
    case map_kind_light:  { return map_restore_light(m, level_id, &s->light); }
    case map_kind_path:   { return map_restore_path(m, &s->path); }
    case map_kind_wall:   { return map_restore_wall(m, &s->wall); }
    case map_kind_portal: { return map_restore_portal(m, &s->portal); }
    case map_kind_area:   { return map_restore_area(m, level_id, &s->area); }
    case map_kind_group:  { return session_del_restore_empty_group(m, level_id, &s->group); }
    default:              { return false; }
    }
}

static bool session_hist_stamp_apply(void *raw, void *doc)
{
    struct session_hist_stamp *c = raw;
    struct map *m = doc;

    if (!c->has_snaps) {
        if (!map_bundle_stamp(m, &c->bundle, c->opts, &c->top_ids, &c->all_ids))
            return false;
        c->level_id = map_active_level_c(m)->id;
        arr_reserve(&c->snaps, c->all_ids.len);
        for (size_t i = 0; i < c->all_ids.len; ++i) {
            struct session_stamp_snap s = {0};
            bool ok = session_stamp_capture_one(m, c->all_ids.v[i], &s);
            assert(ok);
            arr_push(&c->snaps, s);
        }
        c->has_snaps = true;
        return true;
    }

    // Restore groups outermost-first (creation order), then leaves in creation order.
    size_t rest_groups_end = 0;
    size_t rest_leaves_end = 0;
    for (size_t i = 0; i < c->snaps.len; ++i) {
        if (c->snaps.v[i].kind != map_kind_group) continue;
        if (!session_stamp_restore_one(m, c->level_id, &c->snaps.v[i])) goto fail;
        rest_groups_end = i + 1;
    }
    for (size_t i = 0; i < c->snaps.len; ++i) {
        if (c->snaps.v[i].kind == map_kind_group) continue;
        if (!session_stamp_restore_one(m, c->level_id, &c->snaps.v[i])) goto fail;
        rest_leaves_end = i + 1;
    }
    return true;

fail:
    for (size_t i = rest_leaves_end; i > 0; --i) {
        if (c->snaps.v[i - 1].kind == map_kind_group) continue;
        (void) map_del_entity(m, c->snaps.v[i - 1].id);
    }
    for (size_t i = rest_groups_end; i > 0; --i) {
        if (c->snaps.v[i - 1].kind != map_kind_group) continue;
        (void) map_del_entity(m, c->snaps.v[i - 1].id);
    }
    return false;
}

static bool session_hist_stamp_revert(void *raw, void *doc)
{
    struct session_hist_stamp *c = raw;
    struct map *m = doc;

    // Delete leaves in reverse creation order (hosted portals before host walls/areas),
    // then groups in reverse creation order (innermost before wrapper).
    size_t del_leaves_from = c->snaps.len;
    size_t del_groups_from = c->snaps.len;
    for (size_t i = c->snaps.len; i > 0; --i) {
        if (c->snaps.v[i - 1].kind == map_kind_group) continue;
        if (!map_del_entity(m, c->snaps.v[i - 1].id)) goto fail;
        del_leaves_from = i - 1;
    }
    for (size_t i = c->snaps.len; i > 0; --i) {
        if (c->snaps.v[i - 1].kind != map_kind_group) continue;
        if (!map_del_entity(m, c->snaps.v[i - 1].id)) goto fail;
        del_groups_from = i - 1;
    }
    return true;

fail:
    for (size_t i = del_groups_from; i < c->snaps.len; ++i) {
        if (c->snaps.v[i].kind != map_kind_group) continue;
        (void) session_stamp_restore_one(m, c->level_id, &c->snaps.v[i]);
    }
    for (size_t i = del_leaves_from; i < c->snaps.len; ++i) {
        if (c->snaps.v[i].kind == map_kind_group) continue;
        (void) session_stamp_restore_one(m, c->level_id, &c->snaps.v[i]);
    }
    return false;
}

static void session_hist_stamp_free(void *raw)
{
    struct session_hist_stamp *c = raw;
    map_bundle_free(&c->bundle);
    arr_free(&c->top_ids);
    arr_free(&c->all_ids);
    for (size_t i = 0; i < c->snaps.len; ++i)
        session_stamp_snap_free(&c->snaps.v[i]);
    arr_free(&c->snaps);
    mem_free(c);
}

static const struct hist_ops session_hist_stamp_ops = {
    .apply = session_hist_stamp_apply,
    .revert = session_hist_stamp_revert,
    .free = session_hist_stamp_free,
};

static bool session_push_stamp_bundle(
        const struct map_bundle *bundle, struct map_bundle_stamp_opts opts,
        struct str label, map_id_arr *out_top_ids, bool *out_has_lights)
{
    if (!sess.map || !bundle || !map_bundle_valid(bundle)) return false;

    struct session_hist_stamp *c = mem_alloc_t(c);
    c->bundle = map_bundle_clone(bundle);
    c->opts = opts;
    if (!session_push_hist(
            &session_hist_stamp_ops, c, label, 0,
            sizeof(*c) + bundle->items.len * sizeof(*bundle->items.v),
            0, false))
    {
        return false;
    }
    bool any_lights = false;
    for (size_t i = 0; i < c->snaps.len; ++i) {
        if (c->snaps.v[i].kind == map_kind_light) any_lights = true;
        if (c->snaps.v[i].kind != map_kind_group)
            session_record_ent_light_edit(sess.map, c->snaps.v[i].id, bbox_nil());
    }
    if (out_has_lights) *out_has_lights = any_lights;
    if (out_top_ids) {
        arr_clear(out_top_ids);
        arr_append(out_top_ids, c->top_ids.v, c->top_ids.len);
    }
    return true;
}

map_id session_stamp_prefab(
        const struct map_bundle *bundle, struct map_bundle_stamp_opts opts)
{
    opts.wrap_as_group = true;
    locus_cleanup(arr_cleanup) map_id_arr top_ids = {0};
    bool has_lights = false;
    if (!session_push_stamp_bundle(
            bundle, opts, str_lit("Stamp Prefab"), &top_ids, &has_lights))
        return map_id_nil;

    map_id group_id = map_id_nil;
    for (size_t i = 0; i < top_ids.len; ++i) {
        if (map_id_kind(top_ids.v[i]) == map_kind_group) {
            group_id = top_ids.v[i];
            break;
        }
    }

    arr_clear(&sess.sel);
    if (group_id != map_id_nil)
        arr_push(&sess.sel, group_id);
    else
        arr_append(&sess.sel, top_ids.v, top_ids.len);

    session_post_hist(
            session_topic_entities | session_topic_history | session_topic_selection |
            (has_lights ? session_topic_lights : 0));
    return group_id;
}
