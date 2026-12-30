/* areas.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// heap byte accounting helpers
// -----------------------------------------------------------------------------

static size_t session_curve_heap_bytes(const struct map_curve *c)
{
    return c->pts.len * sizeof(*c->pts.v) + c->segs.len * sizeof(*c->segs.v);
}

static size_t session_portal_heap_bytes(const struct map_portal *p)
{
    return p->name.len + p->asset.uri.len;
}

static size_t session_portals_arr_heap_bytes(const map_portal_arr *ps)
{
    size_t bytes = ps->len * sizeof(*ps->v);
    for (size_t i = 0; i < ps->len; ++i)
        bytes += session_portal_heap_bytes(&ps->v[i]);
    return bytes;
}

static size_t session_area_op_heap_bytes(const struct map_area_op *op)
{
    size_t bytes = op->name.len + op->target.ring_ids.len * sizeof(*op->target.ring_ids.v);
    switch (op->kind)
    {
    case map_area_op_floor: {
        bytes += op->floor.asset.uri.len + op->floor.border.asset.uri.len;
        break;
    }
    case map_area_op_wall: {
        bytes += op->wall.asset.uri.len + op->wall.end_cap.asset.uri.len;
        break;
    }
    case map_area_op_path: {
        bytes += op->path.asset.uri.len;
        break;
    }
    case map_area_op_scatter: {
        bytes += op->scatter.palette.len * sizeof(*op->scatter.palette.v);
        for (size_t i = 0; i < op->scatter.palette.len; ++i)
            bytes += op->scatter.palette.v[i].asset.uri.len;
        break;
    }
    default: { break; }
    }
    return bytes;
}

static size_t session_area_heap_bytes(const struct map_area *a)
{
    size_t bytes = a->name.len
        + a->rings.len * sizeof(*a->rings.v)
        + a->ops.len * sizeof(*a->ops.v);
    for (size_t i = 0; i < a->rings.len; ++i)
        bytes += session_curve_heap_bytes(&a->rings.v[i].curve);
    for (size_t i = 0; i < a->ops.len; ++i)
        bytes += session_area_op_heap_bytes(&a->ops.v[i]);
    return bytes;
}


// -----------------------------------------------------------------------------
// area add & props
// -----------------------------------------------------------------------------

struct session_hist_add_area
{
    map_id level_id, id;
    bool has_id;
    struct map_area snap;
};

static bool session_hist_add_area_apply(void *raw, void *doc)
{
    struct session_hist_add_area *c = raw;
    struct map *m = doc;

    if (c->has_id) return map_restore_area(m, c->level_id, &c->snap);

    c->id = map_add_area(m, c->level_id, &c->snap);
    if (!c->id) return false;
    map_area_free(&c->snap);
    c->snap = map_area_clone(map_area_get_c(m, c->id));
    c->has_id = true;
    return true;
}

static bool session_hist_add_area_revert(void *raw, void *doc)
{
    struct session_hist_add_area *c = raw;
    return map_del_entity(doc, c->id);
}

static void session_hist_add_area_free(void *raw)
{
    struct session_hist_add_area *c = raw;
    map_area_free(&c->snap);
    mem_free(c);
}

static size_t session_hist_add_area_size(const void *raw)
{
    const struct session_hist_add_area *c = raw;
    return sizeof(*c) + session_area_heap_bytes(&c->snap);
}

static const struct hist_ops session_hist_add_area_ops = {
    .apply = session_hist_add_area_apply,
    .revert = session_hist_add_area_revert,
    .free = session_hist_add_area_free,
    .size_bytes = session_hist_add_area_size,
};

map_id session_add_area(map_id level_id, const struct map_area *src)
{
    if (!sess.map || !src || !map_area_valid(src)) return map_id_nil;
    if (!map_level_c(sess.map, level_id) || !bbox_valid(map_area_bounds(src)))
        return map_id_nil;

    for (size_t i = 0; i < src->ops.len; ++i) {
        const struct map_level *op_lvl = nullptr;
        if (!map_layer_c(sess.map, src->ops.v[i].layer_id, &op_lvl) || op_lvl->id != level_id)
            return map_id_nil;
        if (!session_area_op_bounds_ok(src, &src->ops.v[i]))
            return map_id_nil;
    }

    struct session_hist_add_area *c = mem_alloc_t(c);
    c->level_id = level_id;
    c->snap = map_area_clone(src);

    session_delta_mark_begin();
    float mh = 0.0f;
    bool inf = false;
    enum session_light_domain dom = session_light_area_dom(sess.map, src, &mh, &inf);
    session_record_light_edit((struct session_light_edit) {
        .level_id = level_id,
        .domains = dom,
        .inf_height = inf,
        .max_h = mh,
        .box = map_area_bounds(src),
    });

    if (!session_push_hist(
            &session_hist_add_area_ops, c, str_lit("Add Area"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, true))
    {
        return map_id_nil;
    }
    return c->id;
}

struct session_hist_area_props
{
    map_id area_id;
    struct { struct strbuf name; bool roofed; } prev, next;
};

static bool session_hist_area_props_set(struct session_hist_area_props *c, struct map *m, bool use_next)
{
    struct map_area *a = map_area_get(m, c->area_id);
    if (!a) return false;
    struct str next_name = strbuf_str(use_next ? &c->next.name : &c->prev.name);
    bool next_roofed = use_next ? c->next.roofed : c->prev.roofed;
    bool name_diff = !str_eq(strbuf_str(&a->name), next_name);
    bool roof_diff = (a->roofed != next_roofed);
    strbuf_set(&a->name, next_name);
    a->roofed = next_roofed;
    if (name_diff) map_bump_tree_gen(m);
    if (roof_diff) a->gen = ++m->edit_gen;
    return true;
}

static bool session_hist_area_props_apply(void *raw, void *doc)
{
    return session_hist_area_props_set(raw, doc, true);
}

static bool session_hist_area_props_revert(void *raw, void *doc)
{
    return session_hist_area_props_set(raw, doc, false);
}

static void session_hist_area_props_free(void *raw)
{
    struct session_hist_area_props *c = raw;
    strbuf_free(&c->prev.name);
    strbuf_free(&c->next.name);
    mem_free(c);
}

static size_t session_hist_area_props_size(const void *raw)
{
    const struct session_hist_area_props *c = raw;
    return sizeof(*c) + c->prev.name.len + c->next.name.len;
}

static const struct hist_ops session_hist_area_props_ops = {
    .apply = session_hist_area_props_apply,
    .revert = session_hist_area_props_revert,
    .free = session_hist_area_props_free,
    .size_bytes = session_hist_area_props_size,
};

bool session_set_area_props(map_id area_id, struct str name, bool roofed)
{
    if (!sess.map || !map_valid_opt_name(name)) return false;
    const struct map_area *a = map_area_get_c(sess.map, area_id);
    if (!a) return false;
    if (str_eq(strbuf_str(&a->name), name) && a->roofed == roofed) return true;

    struct session_hist_area_props *c = mem_alloc_t(c);
    c->area_id = area_id;
    c->prev.name = strbuf_clone(&a->name);
    c->prev.roofed = a->roofed;
    c->next.name = strbuf_from(name);
    c->next.roofed = roofed;
    if (a->roofed != roofed) {
        session_delta_mark_begin();
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, area_id),
            .domains = session_light_dom_roof | session_light_dom_albedo,
            .box = map_area_bounds(a),
        });
    }
    return session_push_hist(
            &session_hist_area_props_ops, c, str_lit("Area Properties"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, true);
}


// -----------------------------------------------------------------------------
// area ring curve editing & vertex insert/delete
// -----------------------------------------------------------------------------

struct session_hist_area_ring
{
    map_id area_id;
    uint32_t ring_id;
    struct map_curve prev, next;
    struct session_portal_anchors portals;
};

static bool session_hist_area_ring_set(struct session_hist_area_ring *c, struct map *m, bool use_next)
{
    struct map_area *a = map_area_get(m, c->area_id);
    if (!a) return false;
    struct map_area_ring *r = map_area_ring_find(a, c->ring_id);
    if (!r) return false;

    const session_portal_anchor_arr *anchors = use_next ? &c->portals.next : &c->portals.prev;
    locus_cleanup(arr_cleanup) session_portal_anchor_arr saved_portals = {0};
    arr_reserve(&saved_portals, anchors->len);

    struct map_curve saved_curve = r->curve;
    r->curve = map_curve_clone(use_next ? &c->next : &c->prev);

    for (size_t i = 0; i < anchors->len; ++i) {
        struct map_portal *ptl = map_portal_get(m, anchors->v[i].id);
        if (!ptl) goto fail;
        arr_push(&saved_portals, ((struct session_portal_anchor) {
            ptl->id, ptl->host.seg }));
        ptl->host.seg = anchors->v[i].seg;
    }
    if (!map_entity_sync_spatial(m, c->area_id)) goto fail;

    if (anchors->len > 0) {
        for (size_t i = 0; i < anchors->len; ++i) {
            const struct map_portal *ptl = map_portal_get_c(m, anchors->v[i].id);
            if (ptl && ptl->host.id != map_id_nil)
                map_bump_cut_gen(m, ptl->host.id);
        }
    }
    map_bump_tree_gen(m);
    map_curve_free(&saved_curve);
    return true;

fail:
    map_curve_free(&r->curve);
    r->curve = saved_curve;
    for (size_t i = saved_portals.len; i-- > 0; ) {
        struct map_portal *ptl = map_portal_get(m, saved_portals.v[i].id);
        if (ptl) {
            ptl->host.seg.ix = saved_portals.v[i].seg.ix;
            ptl->host.seg.t = saved_portals.v[i].seg.t;
        }
    }
    (void) map_entity_sync_spatial(m, c->area_id);
    return false;
}

static bool session_hist_area_ring_apply(void *raw, void *doc)
{
    return session_hist_area_ring_set(raw, doc, true);
}

static bool session_hist_area_ring_revert(void *raw, void *doc)
{
    return session_hist_area_ring_set(raw, doc, false);
}

static bool session_hist_area_ring_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_area_ring *p = prev_raw;
    struct session_hist_area_ring *n = next_raw;
    if (p->area_id != n->area_id || p->ring_id != n->ring_id) return false;
    session_hist_curve_merge_delta(&p->next, &n->next, &p->portals, &n->portals);
    return true;
}

static void session_hist_area_ring_free(void *raw)
{
    struct session_hist_area_ring *c = raw;
    map_curve_free(&c->prev);
    map_curve_free(&c->next);
    arr_free(&c->portals.prev);
    arr_free(&c->portals.next);
    mem_free(c);
}

static size_t session_hist_area_ring_size(const void *raw)
{
    const struct session_hist_area_ring *c = raw;
    return sizeof(*c)
        + session_curve_heap_bytes(&c->prev)
        + session_curve_heap_bytes(&c->next)
        + (c->portals.prev.len + c->portals.next.len) * sizeof(*c->portals.prev.v);
}

static const struct hist_ops session_hist_area_ring_ops = {
    .apply = session_hist_area_ring_apply,
    .revert = session_hist_area_ring_revert,
    .coalesce = session_hist_area_ring_coalesce,
    .free = session_hist_area_ring_free,
    .size_bytes = session_hist_area_ring_size,
};

static bool session_remap_ring_portals_closest(
        struct session_hist_area_ring *c,
        const struct map_area *area,
        const struct map_area_ring *ring,
        bool only_oob)
{
    size_t new_segs = map_curve_seg_count(&c->next);
    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    locus_cleanup(map_curve_flat_free) struct map_curve_flat old_flat = {0};
    locus_cleanup(map_curve_flat_free) struct map_curve_flat new_flat = {0};
    bool flats_ready = false;

    for (size_t k = 0; k < area->ops.len; ++k) {
        const struct map_area_op *op = &area->ops.v[k];
        if (op->kind != map_area_op_wall) continue;
        map_host_portals_collect(sess.map, op->id, ring->id, &anchored);
        if (!anchored.len) continue;

        if (only_oob) {
            bool any_oob = false;
            for (size_t i = 0; i < anchored.len; ++i) {
                if (anchored.v[i]->host.seg.ix >= new_segs) { any_oob = true; break; }
            }
            if (!any_oob) continue;
        }

        if (!flats_ready) {
            if (!map_curve_flatten(&ring->curve, 0.0, &old_flat) ||
                !map_curve_flatten(&c->next, 0.0, &new_flat))
                return false;
            flats_ready = true;
        }

        struct map_wall tmp_wall = map_area_op_wall_view(op, ring);
        for (size_t i = 0; i < anchored.len; ++i) {
            const struct map_portal *ptl = anchored.v[i];
            struct map_portal_pose pose = {0};
            if (!map_portal_pose_eval(ptl, &tmp_wall, &old_flat, &pose)) return false;

            arr_push(&c->portals.prev, ((struct session_portal_anchor) {
                ptl->id, ptl->host.seg }));
            struct map_portal tmp = *ptl;
            map_portal_remap_delete(&tmp, &new_flat, pose.base_center);
            arr_push(&c->portals.next, ((struct session_portal_anchor) {
                ptl->id, tmp.host.seg }));
        }
    }
    return true;
}

static bool session_validate_area_portal_bounds(
        const struct map_area *area, const struct map_portal *ptl)
{
    if (!map_portal_valid(ptl)) return false;
    if (ptl->host.id == map_id_nil)
        return bbox_valid(map_portal_bounds(ptl, nullptr));

    const struct map_area_op *op = nullptr;
    for (size_t i = 0; i < area->ops.len; ++i) {
        if (area->ops.v[i].id == ptl->host.id) { op = &area->ops.v[i]; break; }
    }
    if (!op || op->kind != map_area_op_wall || !map_area_op_targets_ring(op, ptl->host.ring))
        return false;

    const struct map_area_ring *ring = map_area_ring_find_c(area, ptl->host.ring);
    if (!ring || ptl->host.seg.ix >= map_curve_seg_count(&ring->curve))
        return false;

    struct map_wall host_tmp = map_area_op_wall_view(op, ring);
    return bbox_valid(map_portal_bounds(ptl, &host_tmp));
}

static bool session_area_ring_validate_candidate(
        const struct map_area *area,
        uint32_t ring_id,
        const struct map_curve *next_curve,
        const session_portal_anchor_arr *next_portals)
{
    locus_cleanup(map_area_free) struct map_area probe = map_area_clone(area);
    struct map_area_ring *pr = map_area_ring_find(&probe, ring_id);
    if (!pr) return false;
    map_curve_free(&pr->curve);
    pr->curve = map_curve_clone(next_curve);

    if (!map_area_valid(&probe) || !bbox_valid(map_area_bounds(&probe)))
        return false;
    for (size_t i = 0; i < probe.ops.len; ++i) {
        if (!session_area_op_bounds_ok(&probe, &probe.ops.v[i]))
            return false;
    }

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    for (size_t k = 0; k < probe.ops.len; ++k) {
        if (probe.ops.v[k].kind != map_area_op_wall) continue;
        map_host_portals_collect(sess.map, probe.ops.v[k].id, ring_id, &anchored);
        for (size_t i = 0; i < anchored.len; ++i) {
            struct map_portal p = *anchored.v[i];
            size_t ix = session_find_portal_anchor(next_portals, p.id);
            if (ix != SIZE_MAX) {
                p.host.seg.ix = next_portals->v[ix].seg.ix;
                p.host.seg.t = next_portals->v[ix].seg.t;
            }
            if (!session_validate_area_portal_bounds(&probe, &p))
                return false;
        }
    }
    return true;
}

bool session_set_area_ring_curve(
        map_id area_id, uint32_t ring_id, const struct map_curve *curve,
        struct str label, uint64_t coalesce_key)
{
    if (!sess.map || !curve || !curve->closed || curve->pts.len < 3 || !map_curve_valid(curve))
        return false;
    const struct map_area *area = map_area_get_c(sess.map, area_id);
    const struct map_area_ring *ring = map_area_ring_find_c(area, ring_id);
    if (!ring || !bbox_valid(map_curve_bounds(curve, 0.0))) return false;
    if (map_curve_eq(&ring->curve, curve)) return true;

    struct session_hist_area_ring *c = mem_alloc_t(c);
    c->area_id = area_id;
    c->ring_id = ring_id;
    c->prev = map_curve_clone(&ring->curve);
    c->next = map_curve_clone(curve);
    if (!session_remap_ring_portals_closest(c, area, ring, true) ||
        !session_area_ring_validate_candidate(area, ring_id, &c->next, &c->portals.next))
    {
        session_hist_area_ring_free(c);
        return false;
    }

    session_val_track(area_id);
    for (size_t i = 0; i < c->portals.next.len; ++i)
        session_val_track(c->portals.next.v[i].id);

    struct session_light_edit prev = {0};
    (void) session_capture_ent_light_edit(sess.map, area_id, bbox_nil(), &prev);

    struct str lbl = label.len ? label : str_lit("Edit Area Curve");
    if (!session_push_hist(
            &session_hist_area_ring_ops, c, lbl, coalesce_key, sizeof(*c), 0, false))
    {
        return false;
    }

    session_record_ent_light_merge(&prev, sess.map, area_id);
    session_emit_post_hist(session_topic_entities | session_topic_history);
    return true;
}

bool session_area_ring_insert_vert(
        map_id area_id, uint32_t ring_id, uint32_t seg_ix, double seg_t, size_t *out_vert_ix)
{
    if (!sess.map) return false;
    const struct map_area *area = map_area_get_c(sess.map, area_id);
    const struct map_area_ring *ring = map_area_ring_find_c(area, ring_id);
    if (!ring) return false;

    struct map_curve next = map_curve_clone(&ring->curve);
    size_t vert_ix = 0;
    if (!map_curve_insert_vert(&next, seg_ix, seg_t, &vert_ix) ||
        !bbox_valid(map_curve_bounds(&next, 0.0)))
    {
        map_curve_free(&next);
        return false;
    }

    struct session_hist_area_ring *c = mem_alloc_t(c);
    c->area_id = area_id;
    c->ring_id = ring_id;
    c->prev = map_curve_clone(&ring->curve);
    c->next = next;

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    for (size_t k = 0; k < area->ops.len; ++k) {
        if (area->ops.v[k].kind != map_area_op_wall) continue;
        map_host_portals_collect(sess.map, area->ops.v[k].id, ring_id, &anchored);
        session_collect_insert_portals(&anchored, seg_ix, seg_t, &c->portals);
    }

    if (!session_area_ring_validate_candidate(area, ring_id, &c->next, &c->portals.next)) {
        session_hist_area_ring_free(c);
        return false;
    }

    struct session_light_edit prev = {0};
    (void) session_capture_ent_light_edit(sess.map, area_id, bbox_nil(), &prev);

    if (!session_push_hist(
            &session_hist_area_ring_ops, c, str_lit("Insert Area Vertex"), 0, sizeof(*c),
            0, false))
    {
        return false;
    }
    session_record_ent_light_merge(&prev, sess.map, area_id);
    session_emit_post_hist(session_topic_entities | session_topic_history);
    if (out_vert_ix) *out_vert_ix = vert_ix;
    return true;
}

bool session_area_ring_del_vert(map_id area_id, uint32_t ring_id, size_t vert_ix)
{
    if (!sess.map) return false;
    const struct map_area *area = map_area_get_c(sess.map, area_id);
    const struct map_area_ring *ring = map_area_ring_find_c(area, ring_id);
    if (!ring || ring->curve.pts.len <= 3) return false;

    struct map_curve next = map_curve_clone(&ring->curve);
    if (!map_curve_del_vert(&next, vert_ix) || !next.closed || next.pts.len < 3 ||
        !map_curve_valid(&next) || !bbox_valid(map_curve_bounds(&next, 0.0)))
    {
        map_curve_free(&next);
        return false;
    }

    struct session_hist_area_ring *c = mem_alloc_t(c);
    c->area_id = area_id;
    c->ring_id = ring_id;
    c->prev = map_curve_clone(&ring->curve);
    c->next = next;
    if (!session_remap_ring_portals_closest(c, area, ring, false) ||
        !session_area_ring_validate_candidate(area, ring_id, &c->next, &c->portals.next))
    {
        session_hist_area_ring_free(c);
        return false;
    }

    struct session_light_edit prev = {0};
    (void) session_capture_ent_light_edit(sess.map, area_id, bbox_nil(), &prev);

    if (!session_push_hist(
            &session_hist_area_ring_ops, c, str_lit("Delete Area Vertex"), 0, sizeof(*c),
            0, false))
    {
        return false;
    }
    session_record_ent_light_merge(&prev, sess.map, area_id);
    session_emit_post_hist(session_topic_entities | session_topic_history);
    return true;
}


// -----------------------------------------------------------------------------
// area boolean op
// -----------------------------------------------------------------------------

struct session_area_bool_snap
{
    uint32_t next_ring_id;
    map_area_ring_arr rings;
    arr(arr(uint32_t)) targets;
    map_portal_arr portals;
};

struct session_hist_area_bool
{
    map_id area_id;
    struct session_area_bool_snap prev, next;
};

static void session_area_bool_snap_free(struct session_area_bool_snap *s)
{
    for (size_t i = 0; i < s->rings.len; ++i)
        map_curve_free(&s->rings.v[i].curve);
    arr_free(&s->rings);
    for (size_t i = 0; i < s->targets.len; ++i)
        arr_free(&s->targets.v[i]);
    arr_free(&s->targets);
    for (size_t i = 0; i < s->portals.len; ++i)
        map_portal_free(&s->portals.v[i]);
    arr_free(&s->portals);
}

static void session_area_bool_snap_area(
        struct session_area_bool_snap *dst, const struct map_area *src)
{
    dst->next_ring_id = src->next_ring_id;
    arr_reserve(&dst->rings, src->rings.len);
    for (size_t i = 0; i < src->rings.len; ++i) {
        arr_push(&dst->rings, ((struct map_area_ring) {
            .id = src->rings.v[i].id,
            .curve = map_curve_clone(&src->rings.v[i].curve),
        }));
    }
    arr_resize(&dst->targets, src->ops.len);
    for (size_t i = 0; i < src->ops.len; ++i)
        arr_copy(&dst->targets.v[i], &src->ops.v[i].target.ring_ids);
}

static void session_area_bool_apply_area_snap(
        struct map_area *a, const struct session_area_bool_snap *s)
{
    for (size_t i = 0; i < a->rings.len; ++i)
        map_curve_free(&a->rings.v[i].curve);
    arr_clear(&a->rings);
    arr_reserve(&a->rings, s->rings.len);
    for (size_t i = 0; i < s->rings.len; ++i) {
        arr_push(&a->rings, ((struct map_area_ring) {
            .id = s->rings.v[i].id,
            .curve = map_curve_clone(&s->rings.v[i].curve),
        }));
    }
    a->next_ring_id = s->next_ring_id;
    for (size_t i = 0; i < a->ops.len; ++i)
        arr_copy(&a->ops.v[i].target.ring_ids, &s->targets.v[i]);
}

static size_t session_area_bool_snap_bytes(const struct session_area_bool_snap *s)
{
    size_t bytes = s->rings.len * sizeof(*s->rings.v)
        + s->targets.len * sizeof(*s->targets.v)
        + session_portals_arr_heap_bytes(&s->portals);
    for (size_t i = 0; i < s->rings.len; ++i)
        bytes += session_curve_heap_bytes(&s->rings.v[i].curve);
    for (size_t i = 0; i < s->targets.len; ++i)
        bytes += s->targets.v[i].len * sizeof(*s->targets.v[i].v);
    return bytes;
}

static bool session_hist_area_bool_set(
        struct session_hist_area_bool *c, struct map *m, bool use_next)
{
    struct map_area *a = map_area_get(m, c->area_id);
    const struct session_area_bool_snap *s = use_next ? &c->next : &c->prev;
    const struct session_area_bool_snap *r = use_next ? &c->prev : &c->next;
    if (!a || a->ops.len != s->targets.len || a->ops.len != r->targets.len ||
        s->portals.len != r->portals.len)
    {
        return false;
    }

    session_area_bool_apply_area_snap(a, s);
    size_t applied = 0;
    if (!session_apply_portal_snaps(m, &s->portals, &applied)) {
        session_area_bool_apply_area_snap(a, r);
        session_rollback_portal_snaps(m, &r->portals, applied);
        (void) map_entity_sync_spatial(m, c->area_id);
        return false;
    }
    if (!map_entity_sync_spatial(m, c->area_id)) {
        session_area_bool_apply_area_snap(a, r);
        session_rollback_portal_snaps(m, &r->portals, r->portals.len);
        (void) map_entity_sync_spatial(m, c->area_id);
        return false;
    }
    for (size_t i = 0; i < s->portals.len; ++i) {
        if (s->portals.v[i].host.id != map_id_nil)
            map_bump_cut_gen(m, s->portals.v[i].host.id);
    }
    map_bump_tree_gen(m);
    return true;
}

static bool session_hist_area_bool_apply(void *raw, void *doc)
{
    return session_hist_area_bool_set(raw, doc, true);
}

static bool session_hist_area_bool_revert(void *raw, void *doc)
{
    return session_hist_area_bool_set(raw, doc, false);
}

static void session_hist_area_bool_free(void *raw)
{
    struct session_hist_area_bool *c = raw;
    session_area_bool_snap_free(&c->prev);
    session_area_bool_snap_free(&c->next);
    mem_free(c);
}

static size_t session_hist_area_bool_size(const void *raw)
{
    const struct session_hist_area_bool *c = raw;
    return sizeof(*c)
        + session_area_bool_snap_bytes(&c->prev)
        + session_area_bool_snap_bytes(&c->next);
}

static const struct hist_ops session_hist_area_bool_ops = {
    .apply = session_hist_area_bool_apply,
    .revert = session_hist_area_bool_revert,
    .free = session_hist_area_bool_free,
    .size_bytes = session_hist_area_bool_size,
};

enum map_area_bool_status session_area_apply_bool_curves(
        map_id area_id, const struct map_curve *operands, size_t operand_len,
        enum map_area_bool_op op)
{
    if (!sess.map || !operands || !operand_len) return map_area_bool_invalid;
    const struct map_area *area = map_area_get_c(sess.map, area_id);
    if (!area) return map_area_bool_invalid;

    locus_cleanup(arr_cleanup) map_portal_ref_arr hosted = {0};
    map_area_portals_collect(sess.map, area_id, &hosted);

    locus_cleanup(map_area_bool_result_free) struct map_area_bool_result res = {0};
    if (!map_area_apply_bool_curves(
            area, operands, operand_len, op, hosted.v, hosted.len, 0.0, &res))
    {
        return res.status;
    }

    if (!map_area_valid(&res.next)) return map_area_bool_invalid;
    if (!bbox_valid(map_area_bounds(&res.next))) return map_area_bool_overflow;
    for (size_t i = 0; i < res.next.ops.len; ++i) {
        if (!session_area_op_bounds_ok(&res.next, &res.next.ops.v[i]))
            return map_area_bool_overflow;
    }

    struct session_hist_area_bool *c = mem_alloc_t(c);
    c->area_id = area_id;
    session_area_bool_snap_area(&c->prev, area);
    session_area_bool_snap_area(&c->next, &res.next);

    for (size_t i = 0; i < res.portal_maps.len; ++i) {
        const struct map_area_portal_remap *pm = &res.portal_maps.v[i];
        const struct map_portal *cur_p = map_portal_get_c(sess.map, pm->portal_id);
        if (!cur_p) continue;
        arr_push(&c->prev.portals, map_portal_clone(cur_p));

        struct map_portal next_p;
        if (pm->detached) {
            next_p = session_portal_detach_clone(cur_p, pm->detach.pos, pm->detach.angle);
        }
        else {
            next_p = map_portal_clone(cur_p);
            next_p.host.ring = pm->host.ring;
            next_p.host.seg.ix = pm->host.seg.ix;
            next_p.host.seg.t = pm->host.seg.t;
        }
        if (!session_validate_area_portal_bounds(&res.next, &next_p)) {
            map_portal_free(&next_p);
            session_hist_area_bool_free(c);
            return map_area_bool_overflow;
        }
        arr_push(&c->next.portals, next_p);
    }

    struct session_light_edit prev = {0};
    (void) session_capture_ent_light_edit(sess.map, area_id, bbox_nil(), &prev);

    locus_cleanup(arr_cleanup) map_id_arr detached_portals = {0};
    for (size_t i = 0; i < c->next.portals.len; ++i) {
        if (c->next.portals.v[i].host.id == map_id_nil)
            arr_push(&detached_portals, c->next.portals.v[i].id);
    }

    static const struct str bool_labels[] = {
        [map_area_bool_union]     = str_lit("Area Union"),
        [map_area_bool_subtract]  = str_lit("Area Subtract"),
        [map_area_bool_intersect] = str_lit("Area Intersect"),
    };
    struct str lbl = (op <= map_area_bool_intersect) ? bool_labels[op] : str_lit("Area Boolean");
    if (!session_push_hist(
            &session_hist_area_bool_ops, c, lbl, 0, sizeof(*c), 0, false))
    {
        return map_area_bool_invalid;
    }

    session_record_ent_light_merge(&prev, sess.map, area_id);
    for (size_t i = 0; i < detached_portals.len; ++i)
        session_record_ent_light_edit(sess.map, detached_portals.v[i], bbox_nil());
    session_emit_post_hist(session_topic_entities | session_topic_history);
    return map_area_bool_ok;
}

enum map_area_bool_status session_area_apply_bool(
        map_id area_id, const struct map_curve *operand, enum map_area_bool_op op)
{
    return session_area_apply_bool_curves(area_id, operand, operand ? 1 : 0, op);
}
