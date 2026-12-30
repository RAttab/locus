/* curves.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// curve edits & vertex insert/delete
// -----------------------------------------------------------------------------

struct session_portal_anchor
{
    map_id id;
    struct map_seg_pos seg;
};
typedef arr(struct session_portal_anchor) session_portal_anchor_arr;

struct session_portal_anchors
{
    session_portal_anchor_arr prev, next;
};

struct session_hist_curve
{
    map_id id;
    struct map_curve prev, next;
    struct session_portal_anchors portals;
};

static bool session_hist_curve_set(
        struct map *m, map_id id, const struct map_curve *curve,
        const struct session_portal_anchor *portals, size_t portals_len)
{
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_path) {
        struct map_path *p = map_path_get(m, id);
        if (!p) return false;
        bool tree_diff = p->curve.pts.len != curve->pts.len
            || p->curve.closed != curve->closed
            || p->curve.catmull_rom != curve->catmull_rom;
        struct map_curve old_curve = p->curve;
        p->curve = map_curve_clone(curve);
        if (!map_entity_sync_spatial(m, id)) {
            map_curve_free(&p->curve);
            p->curve = old_curve;
            return false;
        }
        map_curve_free(&old_curve);
        if (tree_diff) map_bump_tree_gen(m);
        return true;
    }

    struct map_wall *w = map_wall_get(m, id);
    if (!w) return false;
    bool tree_diff = w->curve.pts.len != curve->pts.len
        || w->curve.closed != curve->closed
        || w->curve.catmull_rom != curve->catmull_rom;
    locus_cleanup(arr_cleanup) session_portal_anchor_arr old_portals = {0};
    arr_reserve(&old_portals, portals_len);
    for (size_t i = 0; i < portals_len; ++i) {
        const struct map_portal *ptl = map_portal_get_c(m, portals[i].id);
        if (!ptl) return false;
        arr_push(&old_portals, ((struct session_portal_anchor) {
            ptl->id, ptl->host.seg }));
    }

    struct map_curve old_curve = w->curve;
    w->curve = map_curve_clone(curve);
    for (size_t i = 0; i < portals_len; ++i) {
        struct map_portal *ptl = map_portal_get(m, portals[i].id);
        ptl->host.seg.ix = portals[i].seg.ix;
        ptl->host.seg.t = portals[i].seg.t;
    }
    if (!map_entity_sync_spatial(m, id)) {
        map_curve_free(&w->curve);
        w->curve = old_curve;
        for (size_t i = 0; i < old_portals.len; ++i) {
            struct map_portal *ptl = map_portal_get(m, old_portals.v[i].id);
            ptl->host.seg.ix = old_portals.v[i].seg.ix;
            ptl->host.seg.t = old_portals.v[i].seg.t;
        }
        return false;
    }
    map_curve_free(&old_curve);
    if (portals_len > 0) map_bump_cut_gen(m, id);
    if (tree_diff) map_bump_tree_gen(m);
    return true;
}

static bool session_hist_curve_apply(void *raw, void *doc)
{
    struct session_hist_curve *c = raw;
    return session_hist_curve_set(
            doc, c->id, &c->next, c->portals.next.v, c->portals.next.len);
}

static bool session_hist_curve_revert(void *raw, void *doc)
{
    struct session_hist_curve *c = raw;
    return session_hist_curve_set(
            doc, c->id, &c->prev, c->portals.prev.v, c->portals.prev.len);
}

static size_t session_find_portal_anchor(
        const session_portal_anchor_arr *list, map_id id)
{
    for (size_t i = 0; i < list->len; ++i) {
        if (list->v[i].id == id) return i;
    }
    return SIZE_MAX;
}

static void session_hist_curve_merge_delta(
        struct map_curve *dst_next, struct map_curve *src_next,
        struct session_portal_anchors *dst, const struct session_portal_anchors *src)
{
    map_curve_free(dst_next);
    *dst_next = *src_next;
    *src_next = (struct map_curve) {0};

    // Keep earliest prev anchors (first-write wins per portal ID).
    for (size_t i = 0; i < src->prev.len; ++i) {
        if (session_find_portal_anchor(&dst->prev, src->prev.v[i].id) == SIZE_MAX)
            arr_push(&dst->prev, src->prev.v[i]);
    }

    // Merge latest next anchors (last-write wins per portal ID).
    for (size_t i = 0; i < src->next.len; ++i) {
        size_t ix = session_find_portal_anchor(&dst->next, src->next.v[i].id);
        if (ix != SIZE_MAX) dst->next.v[ix] = src->next.v[i];
        else arr_push(&dst->next, src->next.v[i]);
    }
}

static bool session_hist_curve_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_curve *p = prev_raw;
    struct session_hist_curve *n = next_raw;
    if (p->id != n->id) return false;
    session_hist_curve_merge_delta(&p->next, &n->next, &p->portals, &n->portals);
    return true;
}

static void session_hist_curve_free(void *raw)
{
    struct session_hist_curve *c = raw;
    map_curve_free(&c->prev);
    map_curve_free(&c->next);
    arr_free(&c->portals.prev);
    arr_free(&c->portals.next);
    mem_free(c);
}

static size_t session_hist_curve_size(const void *raw)
{
    const struct session_hist_curve *c = raw;
    return sizeof(*c)
        + (c->prev.pts.len + c->next.pts.len) * sizeof(*c->prev.pts.v)
        + (c->prev.segs.len + c->next.segs.len) * sizeof(*c->prev.segs.v)
        + (c->portals.prev.len + c->portals.next.len) * sizeof(*c->portals.prev.v);
}

static const struct hist_ops session_hist_curve_ops = {
    .apply = session_hist_curve_apply,
    .revert = session_hist_curve_revert,
    .coalesce = session_hist_curve_coalesce,
    .free = session_hist_curve_free,
    .size_bytes = session_hist_curve_size,
};

static bool session_remap_wall_portals_closest(
        struct session_hist_curve *c, map_id wall_id, bool only_oob)
{
    if (map_id_kind(wall_id) != map_kind_wall) return true;
    const struct map_wall *w = map_wall_get_c(sess.map, wall_id);
    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    map_wall_portals_collect(sess.map, wall_id, &anchored);
    if (!anchored.len) return true;

    if (only_oob) {
        size_t new_segs = map_curve_seg_count(&c->next);
        bool any_oob = false;
        for (size_t i = 0; i < anchored.len; ++i) {
            if (anchored.v[i]->host.seg.ix >= new_segs) { any_oob = true; break; }
        }
        if (!any_oob) return true;
    }

    locus_cleanup(map_curve_flat_free) struct map_curve_flat new_flat = {0};
    if (!map_curve_flatten(&c->next, 0.0, &new_flat)) return false;

    for (size_t i = 0; i < anchored.len; ++i) {
        const struct map_portal *ptl = anchored.v[i];
        struct map_portal_pose pose = {0};
        if (!map_portal_pose_eval(ptl, w, nullptr, &pose)) return false;

        arr_push(&c->portals.prev, ((struct session_portal_anchor) {
            ptl->id, ptl->host.seg }));
        struct map_portal tmp = *ptl;
        map_portal_remap_delete(&tmp, &new_flat, pose.base_center);
        arr_push(&c->portals.next, ((struct session_portal_anchor) {
            ptl->id, tmp.host.seg }));
    }
    return true;
}

bool session_set_entity_curve(
        map_id id, const struct map_curve *curve, struct str label, uint64_t coalesce_key)
{
    const struct map_curve *cur = map_entity_curve_c(sess.map, id);
    if (!cur || !curve || !map_entity_curve_bounds_ok(sess.map, id, curve)) return false;
    if (map_curve_eq(cur, curve)) return true;

    struct session_hist_curve *c = mem_alloc_t(c);
    c->id = id;
    c->prev = map_curve_clone(cur);
    c->next = map_curve_clone(curve);
    if (!session_remap_wall_portals_closest(c, id, true)) {
        session_hist_curve_free(c);
        return false;
    }

    session_val_track(id);
    for (size_t i = 0; i < c->portals.next.len; ++i)
        session_val_track(c->portals.next.v[i].id);

    struct session_light_edit prev = {0};
    (void) session_capture_ent_light_edit(sess.map, id, bbox_nil(), &prev);

    struct str lbl = label.len ? label : str_lit("Edit Curve");
    if (!session_push_hist(
            &session_hist_curve_ops, c, lbl, coalesce_key, sizeof(*c), 0, false))
    {
        return false;
    }

    session_record_ent_light_merge(&prev, sess.map, id);
    session_emit_post_hist(session_topic_entities | session_topic_history);
    return true;
}

bool session_set_walls_curve_flags(
        const map_id *ids, size_t len,
        bool set_closed, bool closed,
        bool set_catmull, bool catmull,
        struct str label)
{
    if (!sess.map || !sess.hist || !ids || !len) return false;
    if (!set_closed && !set_catmull) return true;

    struct str lbl = label.len ? label : str_lit("Edit Walls");
    session_tx_begin(lbl);
    bool any_changed = false;
    bool ok = true;

    locus_cleanup(htable_free) struct htable seen = {0};
    for (size_t i = 0; i < len && ok; ++i) {
        map_id id = ids[i];
        const struct map_wall *cur = map_wall_get_c(sess.map, id);
        if (!cur) { ok = false; break; }
        if (!htable_put(&seen, id, 1).ok) continue;

        locus_cleanup(map_curve_free) struct map_curve next = map_curve_clone(&cur->curve);
        if (set_closed && !map_curve_set_closed(&next, closed)) continue;
        if (set_catmull && !map_curve_set_catmull(&next, catmull)) continue;
        if (map_curve_eq(&cur->curve, &next)) continue;

        if (!map_entity_curve_bounds_ok(sess.map, id, &next)) { ok = false; break; }

        struct session_hist_curve *c = mem_alloc_t(c);
        c->id = id;
        c->prev = map_curve_clone(&cur->curve);
        c->next = next;
        next = (struct map_curve) {0};
        if (!session_remap_wall_portals_closest(c, id, true)) {
            session_hist_curve_free(c);
            ok = false;
            break;
        }

        struct session_light_edit prev = {0};
        (void) session_capture_ent_light_edit(sess.map, id, bbox_nil(), &prev);
        if (!session_push_hist(&session_hist_curve_ops, c, lbl, 0, sizeof(*c), 0, false)) {
            ok = false;
            break;
        }
        session_record_ent_light_merge(&prev, sess.map, id);
        any_changed = true;
    }

    if (!ok) {
        session_tx_abort();
        return false;
    }

    hist_id hid = session_tx_end(0);
    if (!hid) return false;
    if (any_changed)
        session_post_hist(session_topic_entities | session_topic_history);
    return true;
}

static void session_collect_insert_portals(
        const map_portal_ref_arr *anchored, uint32_t seg_ix, double seg_t,
        struct session_portal_anchors *out)
{
    for (size_t i = 0; i < anchored->len; ++i) {
        const struct map_portal *ptl = anchored->v[i];
        arr_push(&out->prev, ((struct session_portal_anchor) {
            ptl->id, ptl->host.seg }));
        struct map_portal tmp = *ptl;
        map_portal_remap_insert(&tmp, seg_ix, seg_t);
        arr_push(&out->next, ((struct session_portal_anchor) {
            ptl->id, tmp.host.seg }));
    }
}

bool session_curve_insert_vert(
        map_id id, uint32_t seg_ix, double seg_t, size_t *out_vert_ix)
{
    const struct map_curve *cur = map_entity_curve_c(sess.map, id);
    if (!cur) return false;

    struct map_curve next = map_curve_clone(cur);
    size_t vert_ix = 0;
    if (!map_curve_insert_vert(&next, seg_ix, seg_t, &vert_ix) ||
        !map_entity_curve_bounds_ok(sess.map, id, &next))
    {
        map_curve_free(&next);
        return false;
    }

    struct session_hist_curve *c = mem_alloc_t(c);
    c->id = id;
    c->prev = map_curve_clone(cur);
    c->next = next;

    if (map_id_kind(id) == map_kind_wall) {
        locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
        map_wall_portals_collect(sess.map, id, &anchored);
        session_collect_insert_portals(&anchored, seg_ix, seg_t, &c->portals);
    }

    struct session_light_edit prev = {0};
    (void) session_capture_ent_light_edit(sess.map, id, bbox_nil(), &prev);

    if (!session_push_hist(
            &session_hist_curve_ops, c, str_lit("Insert Vertex"), 0, sizeof(*c), 0, false))
    {
        return false;
    }
    session_record_ent_light_merge(&prev, sess.map, id);
    session_emit_post_hist(session_topic_entities | session_topic_history);
    if (out_vert_ix) *out_vert_ix = vert_ix;
    return true;
}

bool session_curve_del_vert(map_id id, size_t vert_ix)
{
    const struct map_curve *cur = map_entity_curve_c(sess.map, id);
    if (!cur) return false;

    struct map_curve next = map_curve_clone(cur);
    if (!map_curve_del_vert(&next, vert_ix) ||
        !map_entity_curve_bounds_ok(sess.map, id, &next))
    {
        map_curve_free(&next);
        return false;
    }

    struct session_hist_curve *c = mem_alloc_t(c);
    c->id = id;
    c->prev = map_curve_clone(cur);
    c->next = next;
    if (!session_remap_wall_portals_closest(c, id, false)) {
        session_hist_curve_free(c);
        return false;
    }

    struct session_light_edit prev = {0};
    (void) session_capture_ent_light_edit(sess.map, id, bbox_nil(), &prev);

    if (!session_push_hist(
            &session_hist_curve_ops, c, str_lit("Delete Vertex"), 0, sizeof(*c), 0, false))
    {
        return false;
    }
    session_record_ent_light_merge(&prev, sess.map, id);
    session_emit_post_hist(session_topic_entities | session_topic_history);
    return true;
}
