/* hist_entities.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// equality & copy helpers
// -----------------------------------------------------------------------------

static bool session_asset_ref_eq(const struct map_asset_ref *a, const struct map_asset_ref *b)
{
    return a->asset_id == b->asset_id
        && a->w == b->w && a->h == b->h
        && str_eq(strbuf_str(&a->uri), strbuf_str(&b->uri));
}

static bool session_path_end_eq(const struct path_end_opts *a, const struct path_end_opts *b)
{
    return a->style == b->style && a->mode == b->mode && a->len == b->len;
}

static bool session_path_eq(const struct map_path *a, const struct map_path *b)
{
    return str_eq(strbuf_str(&a->name), strbuf_str(&b->name))
        && session_asset_ref_eq(&a->asset, &b->asset)
        && map_curve_eq(&a->curve, &b->curve)
        && a->width == b->width && a->tex_scale == b->tex_scale
        && a->miter_limit == b->miter_limit && a->align == b->align
        && a->join == b->join && rgba_eq(a->tint, b->tint)
        && session_path_end_eq(&a->start_end, &b->start_end)
        && session_path_end_eq(&a->finish_end, &b->finish_end);
}

static bool session_wall_eq(const struct map_wall *a, const struct map_wall *b)
{
    return str_eq(strbuf_str(&a->name), strbuf_str(&b->name))
        && session_asset_ref_eq(&a->asset, &b->asset)
        && session_asset_ref_eq(&a->end_cap, &b->end_cap)
        && map_curve_eq(&a->curve, &b->curve)
        && a->thickness == b->thickness && a->tex_scale == b->tex_scale
        && a->miter_limit == b->miter_limit && a->align == b->align
        && a->join == b->join && a->height_mode == b->height_mode
        && a->light_mode == b->light_mode && a->flip == b->flip
        && a->end_caps == b->end_caps && rgba_eq(a->tint, b->tint)
        && rgba_eq(a->light_tint, b->light_tint) && a->light_opacity == b->light_opacity;
}

static bool session_portal_eq(const struct map_portal *a, const struct map_portal *b)
{
    return str_eq(strbuf_str(&a->name), strbuf_str(&b->name))
        && session_asset_ref_eq(&a->asset, &b->asset)
        && a->layer_id == b->layer_id
        && a->host_id == b->host_id && a->host_ring == b->host_ring
        && a->seg_ix == b->seg_ix && a->seg_t == b->seg_t
        && pt_eq(a->pos, b->pos) && a->angle == b->angle && a->width == b->width
        && a->flipped == b->flipped && a->light_state == b->light_state
        && rgba_eq(a->window_tint, b->window_tint)
        && a->window_opacity == b->window_opacity;
}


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
        extra = c->snap.path.curve.pts.len * sizeof(struct map_curve_pt)
            + c->snap.path.curve.segs.len * sizeof(struct map_curve_seg);
    }
    else if (c->kind == map_kind_wall) {
        extra = c->snap.wall.curve.pts.len * sizeof(struct map_curve_pt)
            + c->snap.wall.curve.segs.len * sizeof(struct map_curve_seg);
    }
    return sizeof(*c) + extra;
}

static const struct hist_ops session_hist_add_ops = {
    .apply = session_hist_add_apply,
    .revert = session_hist_add_revert,
    .free = session_hist_add_free,
    .size_bytes = session_hist_add_size,
};

map_id session_add_path(map_id layer_id, const struct map_path *src)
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
            session_topic_entities | session_topic_history, true))
    {
        return map_id_nil;
    }
    return c->id;
}

map_id session_add_wall(map_id layer_id, const struct map_wall *src)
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
            session_topic_entities | session_topic_history, true))
    {
        return map_id_nil;
    }
    return c->id;
}

map_id session_add_portal(map_id layer_id, const struct map_portal *src)
{
    if (!sess.map || !src || !map_portal_valid(src)) return map_id_nil;

    const struct map_wall *host = nullptr;
    if (src->host_id != map_id_nil) {
        host = map_wall_get_c(sess.map, src->host_id);
        if (!host || src->seg_ix >= map_curve_seg_count(&host->curve)) return map_id_nil;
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
// curve edits & vertex insert/delete
// -----------------------------------------------------------------------------

struct session_portal_anchor
{
    map_id id;
    uint32_t seg_ix;
    double seg_t;
};
typedef arr(struct session_portal_anchor) session_portal_anchor_arr;

struct session_hist_curve
{
    map_id id;
    struct map_curve prev, next;
    session_portal_anchor_arr prev_portals, next_portals;
};

static bool session_hist_curve_set(
        struct map *m, map_id id, const struct map_curve *curve,
        const struct session_portal_anchor *portals, size_t portals_len)
{
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_path) {
        struct map_path *p = map_path_get(m, id);
        if (!p) return false;
        map_curve_free(&p->curve);
        p->curve = map_curve_clone(curve);
        return map_entity_sync_spatial(m, id);
    }

    struct map_wall *w = map_wall_get(m, id);
    if (!w) return false;
    map_curve_free(&w->curve);
    w->curve = map_curve_clone(curve);
    for (size_t i = 0; i < portals_len; ++i) {
        struct map_portal *ptl = map_portal_get(m, portals[i].id);
        if (!ptl) return false;
        ptl->seg_ix = portals[i].seg_ix;
        ptl->seg_t = portals[i].seg_t;
    }
    return map_entity_sync_spatial(m, id);
}

static bool session_hist_curve_apply(void *raw, void *doc)
{
    struct session_hist_curve *c = raw;
    return session_hist_curve_set(
            doc, c->id, &c->next, c->next_portals.v, c->next_portals.len);
}

static bool session_hist_curve_revert(void *raw, void *doc)
{
    struct session_hist_curve *c = raw;
    return session_hist_curve_set(
            doc, c->id, &c->prev, c->prev_portals.v, c->prev_portals.len);
}

static size_t session_find_portal_anchor(
        const session_portal_anchor_arr *list, map_id id)
{
    for (size_t i = 0; i < list->len; ++i) {
        if (list->v[i].id == id) return i;
    }
    return SIZE_MAX;
}

static bool session_hist_curve_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_curve *p = prev_raw;
    struct session_hist_curve *n = next_raw;
    if (p->id != n->id) return false;

    map_curve_free(&p->next);
    p->next = n->next;
    n->next = (struct map_curve) {0};

    // Keep earliest prev_portals (first-write wins per portal ID).
    for (size_t i = 0; i < n->prev_portals.len; ++i) {
        if (session_find_portal_anchor(&p->prev_portals, n->prev_portals.v[i].id) == SIZE_MAX)
            arr_push(&p->prev_portals, n->prev_portals.v[i]);
    }

    // Merge latest next_portals (last-write wins per portal ID).
    for (size_t i = 0; i < n->next_portals.len; ++i) {
        size_t ix = session_find_portal_anchor(&p->next_portals, n->next_portals.v[i].id);
        if (ix != SIZE_MAX) p->next_portals.v[ix] = n->next_portals.v[i];
        else arr_push(&p->next_portals, n->next_portals.v[i]);
    }
    return true;
}

static void session_hist_curve_free(void *raw)
{
    struct session_hist_curve *c = raw;
    map_curve_free(&c->prev);
    map_curve_free(&c->next);
    arr_free(&c->prev_portals);
    arr_free(&c->next_portals);
    mem_free(c);
}

static size_t session_hist_curve_size(const void *raw)
{
    const struct session_hist_curve *c = raw;
    return sizeof(*c)
        + (c->prev.pts.len + c->next.pts.len) * sizeof(struct map_curve_pt)
        + (c->prev.segs.len + c->next.segs.len) * sizeof(struct map_curve_seg)
        + (c->prev_portals.len + c->next_portals.len) * sizeof(struct session_portal_anchor);
}

static const struct hist_ops session_hist_curve_ops = {
    .apply = session_hist_curve_apply,
    .revert = session_hist_curve_revert,
    .coalesce = session_hist_curve_coalesce,
    .free = session_hist_curve_free,
    .size_bytes = session_hist_curve_size,
};

static bool session_curve_bounds_ok(map_id id, const struct map_curve *curve)
{
    if (!map_curve_valid(curve)) return false;
    double pad = 0.0;
    if (map_id_kind(id) == map_kind_path) {
        const struct map_path *p = map_path_get_c(sess.map, id);
        if (!p) return false;
        pad = 0.5 * p->width * locus_max(p->miter_limit, 1.0);
    }
    else {
        const struct map_wall *w = map_wall_get_c(sess.map, id);
        if (!w) return false;
        pad = w->thickness * locus_max(w->miter_limit, 1.0);
    }
    return bbox_valid(map_curve_bounds(curve, pad));
}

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
            if (anchored.v[i]->seg_ix >= new_segs) { any_oob = true; break; }
        }
        if (!any_oob) return true;
    }

    locus_cleanup(map_curve_flat_free) struct map_curve_flat new_flat = {0};
    if (!map_curve_flatten(&c->next, 0.0, &new_flat)) return false;

    for (size_t i = 0; i < anchored.len; ++i) {
        const struct map_portal *ptl = anchored.v[i];
        struct map_portal_pose pose = {0};
        if (!map_portal_pose_eval(ptl, w, nullptr, &pose)) return false;

        arr_push(&c->prev_portals, ((struct session_portal_anchor) {
            ptl->id, ptl->seg_ix, ptl->seg_t }));
        struct map_portal tmp = *ptl;
        map_portal_remap_delete(&tmp, &new_flat, pose.base_center);
        arr_push(&c->next_portals, ((struct session_portal_anchor) {
            ptl->id, tmp.seg_ix, tmp.seg_t }));
    }
    return true;
}

bool session_set_entity_curve(
        map_id id, const struct map_curve *curve, struct str label, uint64_t coalesce_key)
{
    const struct map_curve *cur = map_entity_curve_c(sess.map, id);
    if (!cur || !curve || !session_curve_bounds_ok(id, curve)) return false;
    if (map_curve_eq(cur, curve)) return true;

    struct session_hist_curve *c = mem_alloc_t(c);
    c->id = id;
    c->prev = map_curve_clone(cur);
    c->next = map_curve_clone(curve);
    if (!session_remap_wall_portals_closest(c, id, true)) {
        session_hist_curve_free(c);
        return false;
    }

    struct str lbl = label.len ? label : str_lit("Edit Curve");
    return session_push_hist(
            &session_hist_curve_ops, c, lbl, coalesce_key, sizeof(*c),
            session_topic_entities | session_topic_history, true);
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
    hist_tx_begin(sess.hist, lbl);
    bool any_changed = false;
    bool ok = true;

    locus_cleanup(htable_free) struct htable seen = {0};
    for (size_t i = 0; i < len && ok; ++i) {
        map_id id = ids[i];
        if (!htable_put(&seen, id, 1).ok) continue;
        const struct map_wall *cur = map_wall_get_c(sess.map, id);
        if (!cur) { ok = false; break; }

        struct map_curve next = map_curve_clone(&cur->curve);
        bool valid = true;
        if (set_closed && !map_curve_set_closed(&next, closed)) valid = false;
        if (valid && set_catmull && !map_curve_set_catmull(&next, catmull)) valid = false;

        if (valid && !map_curve_eq(&cur->curve, &next)) {
            if (!session_curve_bounds_ok(id, &next)) {
                ok = false;
            }
            else {
                struct session_hist_curve *c = mem_alloc_t(c);
                c->id = id;
                c->prev = map_curve_clone(&cur->curve);
                c->next = next;
                next = (struct map_curve) {0};
                if (!session_remap_wall_portals_closest(c, id, true)) {
                    session_hist_curve_free(c);
                    ok = false;
                }
                else if (!session_push_hist(
                        &session_hist_curve_ops, c, lbl, 0, sizeof(*c), 0, false))
                {
                    ok = false;
                }
                else {
                    any_changed = true;
                }
            }
        }
        map_curve_free(&next);
    }

    if (!ok) {
        hist_tx_abort(sess.hist, sess.map);
        return false;
    }

    hist_id hid = hist_tx_end(sess.hist, 0);
    if (!hid) return false;
    if (any_changed)
        session_post_hist(session_topic_entities | session_topic_history);
    return true;
}

bool session_curve_insert_vert(
        map_id id, uint32_t seg_ix, double seg_t, size_t *out_vert_ix)
{
    const struct map_curve *cur = map_entity_curve_c(sess.map, id);
    if (!cur) return false;

    struct map_curve next = map_curve_clone(cur);
    size_t vert_ix = 0;
    if (!map_curve_insert_vert(&next, seg_ix, seg_t, &vert_ix) ||
        !session_curve_bounds_ok(id, &next))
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
        for (size_t i = 0; i < anchored.len; ++i) {
            const struct map_portal *ptl = anchored.v[i];
            arr_push(&c->prev_portals, ((struct session_portal_anchor) {
                ptl->id, ptl->seg_ix, ptl->seg_t }));
            struct map_portal tmp = *ptl;
            map_portal_remap_insert(&tmp, seg_ix, seg_t);
            arr_push(&c->next_portals, ((struct session_portal_anchor) {
                ptl->id, tmp.seg_ix, tmp.seg_t }));
        }
    }

    if (!session_push_hist(
            &session_hist_curve_ops, c, str_lit("Insert Vertex"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, true))
    {
        return false;
    }
    if (out_vert_ix) *out_vert_ix = vert_ix;
    return true;
}

bool session_curve_del_vert(map_id id, size_t vert_ix)
{
    const struct map_curve *cur = map_entity_curve_c(sess.map, id);
    if (!cur) return false;

    struct map_curve next = map_curve_clone(cur);
    if (!map_curve_del_vert(&next, vert_ix) || !session_curve_bounds_ok(id, &next)) {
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

    return session_push_hist(
            &session_hist_curve_ops, c, str_lit("Delete Vertex"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, true);
}
