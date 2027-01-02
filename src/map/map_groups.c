/* map_groups.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/



// -----------------------------------------------------------------------------
// group queries & bounds
// -----------------------------------------------------------------------------

map_id map_entity_group_id(const struct map *m, map_id id)
{
    assert(m);
    if (!id) return map_id_nil;
    map_id *ptr = map_entity_group_ptr((struct map *) m, id);
    return ptr ? *ptr : map_id_nil;
}

map_id map_entity_top_group(const struct map *m, map_id id)
{
    assert(m);
    map_id cur = map_entity_group_id(m, id);
    if (cur == map_id_nil)
        return (map_id_kind(id) == map_kind_group && map_group_get_c(m, id)) ? id : map_id_nil;

    for (uint32_t step = 0; step < map_group_max_depth; ++step) {
        map_id next = map_entity_group_id(m, cur);
        if (next == map_id_nil) return cur;
        cur = next;
    }
    return cur;
}

bool map_entity_in_group(const struct map *m, map_id id, map_id group_id)
{
    assert(m);
    if (!id || !group_id || map_id_kind(group_id) != map_kind_group)
        return false;
    if (!map_group_get_c(m, group_id)) return false;

    map_id cur = map_entity_group_id(m, id);
    for (uint32_t step = 0; cur != map_id_nil && step < map_group_max_depth; ++step) {
        if (cur == group_id) return true;
        cur = map_entity_group_id(m, cur);
    }
    return false;
}

static void map_group_collect_rec(
        const struct map *m, map_id group_id, uint32_t depth,
        struct htable *seen, map_id_arr *out)
{
    if (depth >= map_group_max_depth) return;
    if (!group_id || !htable_put(seen, group_id, 1).ok) return;
    const struct map_group *g = map_group_get_c(m, group_id);
    if (!g) return;

    for (size_t i = 0; i < g->members.len; ++i) {
        map_id mid = g->members.v[i];
        if (!mid) continue;
        if (map_id_kind(mid) == map_kind_group) {
            map_group_collect_rec(m, mid, depth + 1, seen, out);
            continue;
        }
        if (htable_put(seen, mid, 1).ok)
            arr_push(out, mid);
    }
}

void map_group_collect_leaves(
        const struct map *m, map_id group_id, map_id_arr *out)
{
    assert(m && out);
    arr_clear(out);
    if (!group_id || map_id_kind(group_id) != map_kind_group) return;
    locus_cleanup(htable_free) struct htable seen = {0};
    map_group_collect_rec(m, group_id, 0, &seen, out);
}

struct bbox map_entity_bounds(const struct map *m, map_id id)
{
    assert(m);
    switch (map_id_kind(id))
    {
    case map_kind_brush: {
        const struct map_brush *br = map_brush_get_c(m, id);
        if (!br || !br->chunks.len) return map_bbox_invalid();
        struct bbox bb = map_brush_bounds(br);
        return bbox_valid(bb) ? bb : map_bbox_invalid();
    }
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(m, id);
        return p ? map_path_bounds(p) : map_bbox_invalid();
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(m, id);
        return w ? map_wall_bounds(w) : map_bbox_invalid();
    }
    case map_kind_portal: {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        if (!ptl) return map_bbox_invalid();
        struct map_wall host_tmp = {0};
        const struct map_wall *host = nullptr;
        if (ptl->host.id != map_id_nil &&
            !map_resolve_portal_host(m, ptl, &host_tmp, &host))
            return map_bbox_invalid();
        return map_portal_bounds(ptl, host);
    }
    case map_kind_object: {
        const struct map_object *o = map_object_get_c(m, id);
        return o ? map_object_bounds(o) : map_bbox_invalid();
    }
    case map_kind_text: {
        const struct map_text *t = map_text_get_c(m, id);
        return t ? map_text_bounds(t) : map_bbox_invalid();
    }
    case map_kind_light: {
        const struct map_light *l = map_light_get_c(m, id);
        return l ? map_light_bounds(l) : map_bbox_invalid();
    }
    case map_kind_group: { return map_group_bounds(m, id); }
    case map_kind_area: {
        const struct map_area *a = map_area_get_c(m, id);
        return a ? map_area_bounds(a) : map_bbox_invalid();
    }
    case map_kind_area_op: {
        const struct map_area *a = nullptr;
        const struct map_area_op *op = map_area_op_get_c(m, id, &a);
        return (a && op) ? map_area_op_bounds(a, op) : map_bbox_invalid();
    }
    default: { return map_bbox_invalid(); }
    }
}

struct bbox map_group_bounds(const struct map *m, map_id group_id)
{
    assert(m);
    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    map_group_collect_leaves(m, group_id, &leaves);
    if (!leaves.len) return map_bbox_invalid();

    bool any = false;
    struct bbox bb = map_bbox_invalid();
    for (size_t i = 0; i < leaves.len; ++i) {
        struct bbox eb = map_entity_bounds(m, leaves.v[i]);
        if (!bbox_valid(eb)) continue;
        bb = any ? bbox_union(bb, eb) : eb;
        any = true;
    }
    return any ? bb : map_bbox_invalid();
}


// -----------------------------------------------------------------------------
// group CRUD (add, restore, ungroup)
// -----------------------------------------------------------------------------

uint32_t map_group_ancestor_depth(const struct map *m, map_id group_id)
{
    uint32_t d = 0;
    map_id cur = group_id;
    while (cur != map_id_nil) {
        if (d >= map_group_max_depth) return map_group_max_depth + 1;
        const struct map_group *g = map_group_get_c(m, cur);
        if (!g) return map_group_max_depth + 1;
        d++;
        cur = g->group_id;
    }
    return d;
}

static uint32_t map_group_subtree_height(
        const struct map *m, map_id group_id, uint32_t guard)
{
    if (guard > map_group_max_depth) return map_group_max_depth + 1;
    const struct map_group *g = map_group_get_c(m, group_id);
    if (!g) return map_group_max_depth + 1;
    uint32_t h = 1;
    for (size_t i = 0; i < g->members.len; ++i) {
        if (map_id_kind(g->members.v[i]) != map_kind_group) continue;
        uint32_t ch = map_group_subtree_height(m, g->members.v[i], guard + 1);
        if (ch > map_group_max_depth) return map_group_max_depth + 1;
        if (1 + ch > h) h = 1 + ch;
    }
    return h;
}

static bool map_id_list_contains_entity(
        const struct map *m, const map_id *ids, size_t len, map_id target_id)
{
    for (size_t i = 0; i < len; ++i) {
        if (ids[i] == target_id) return true;
        if (map_id_kind(ids[i]) == map_kind_group &&
            map_entity_in_group(m, target_id, ids[i]))
            return true;
    }
    return false;
}

static bool map_validate_group_members(
        const struct map *m, map_id level_id, map_id parent_group_id,
        const map_id *member_ids, size_t member_len, uint32_t parent_depth)
{
    if (member_len > 0 && !member_ids) return false;
    locus_cleanup(htable_free) struct htable seen = {0};

    for (size_t i = 0; i < member_len; ++i) {
        map_id mid = member_ids[i];
        enum map_kind mk = map_id_kind(mid);
        if (!mid || mid == parent_group_id || !map_kind_groupable(mk))
            return false;
        if (map_entity_level_id(m, mid) != level_id) return false;
        if (map_entity_group_id(m, mid) != parent_group_id) return false;
        if (!htable_put(&seen, mid, 1).ok) return false;

        if (mk == map_kind_group) {
            uint32_t sh = map_group_subtree_height(m, mid, 0);
            if (parent_depth + 1 + sh > map_group_max_depth) return false;
        }
        else if (mk == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(m, mid);
            if (!ptl) return false;
            if (ptl->host.id != map_id_nil) {
                if (map_id_kind(ptl->host.id) != map_kind_wall) return false;
                bool in_batch = map_id_list_contains_entity(
                        m, member_ids, member_len, ptl->host.id);
                const struct map_wall *hw = map_wall_get_c(m, ptl->host.id);
                bool in_anc = hw && hw->group_id != map_id_nil &&
                    (hw->group_id == parent_group_id ||
                     map_entity_in_group(m, parent_group_id, hw->group_id));
                if (!in_batch && !in_anc) return false;
            }
        }
        else if (mk == map_kind_wall) {
            locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
            map_wall_portals_collect(m, mid, &anchored);
            for (size_t j = 0; j < anchored.len; ++j) {
                const struct map_portal *ptl = anchored.v[j];
                if (ptl->group_id == map_id_nil) continue;
                bool ok = ptl->group_id == parent_group_id
                    || map_entity_in_group(m, parent_group_id, ptl->group_id)
                    || map_id_list_contains_entity(m, member_ids, member_len, ptl->id);
                if (!ok) return false;
            }
        }
    }
    return true;
}

static bool map_insert_group_common(
        struct map *m, size_t lvl_ix, struct map_group *copy)
{
    struct map_level *lvl = &m->levels.v[lvl_ix];
    copy->spatial_node = bvh_insert(&lvl->spatial, bbox_nil(), copy->id);
    if (copy->spatial_node == bvh_nil) return false;

    size_t grp_ix = lvl->groups.len;
    arr_push(&lvl->groups, *copy);
    *copy = (struct map_group) {0};

    struct map_group *installed = &lvl->groups.v[grp_ix];
    map_index_put(m, installed->id, map_pack_entity_ix(lvl_ix, grp_ix));

    struct map_group *parent = (installed->group_id != map_id_nil)
        ? map_group_get(m, installed->group_id) : nullptr;
    for (size_t i = 0; i < installed->members.len; ++i) {
        map_id mid = installed->members.v[i];
        map_id *gp = map_entity_group_ptr(m, mid);
        assert(gp);
        *gp = installed->id;
        if (parent) map_group_members_erase(parent, mid);
    }
    if (parent) map_group_members_push_unique(parent, installed->id);

    (void) map_sync_group_spatial(m, installed->id);
    m->tree_gen++;
    return true;
}

map_id map_add_group(
        struct map *m, map_id level_id, struct str name,
        map_id parent_group_id, const map_id *member_ids, size_t member_len)
{
    assert(m);
    if (!map_valid_opt_name(name)) return map_id_nil;
    size_t lvl_ix = 0;
    if (!map_lookup_level_ix(m, level_id, &lvl_ix)) return map_id_nil;

    if (parent_group_id != map_id_nil &&
        map_entity_level_id(m, parent_group_id) != level_id)
        return map_id_nil;

    uint32_t parent_depth = map_group_ancestor_depth(m, parent_group_id);
    if (parent_depth + 1 > map_group_max_depth) return map_id_nil;
    if (!map_validate_group_members(
            m, level_id, parent_group_id, member_ids, member_len, parent_depth))
        return map_id_nil;

    locus_cleanup(map_group_free) struct map_group g = {
        .id = map_new_id(m, map_kind_group),
        .group_id = parent_group_id,
        .name = strbuf_from(name),
    };
    if (member_len > 0) arr_append(&g.members, member_ids, member_len);

    map_id id = g.id;
    if (!map_insert_group_common(m, lvl_ix, &g)) return map_id_nil;
    return id;
}

bool map_restore_group(
        struct map *m, map_id level_id, const struct map_group *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_group)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_group_valid(src)) return false;

    size_t lvl_ix = 0;
    if (!map_lookup_level_ix(m, level_id, &lvl_ix)) return false;

    if (src->group_id != map_id_nil &&
        (map_id_kind(src->group_id) != map_kind_group ||
         map_entity_level_id(m, src->group_id) != level_id))
        return false;

    uint32_t parent_depth = map_group_ancestor_depth(m, src->group_id);
    if (parent_depth + 1 > map_group_max_depth) return false;
    if (!map_validate_group_members(
            m, level_id, src->group_id, src->members.v, src->members.len, parent_depth))
        return false;

    locus_cleanup(map_group_free) struct map_group copy = map_group_clone(src);
    return map_insert_group_common(m, lvl_ix, &copy);
}

bool map_ungroup(struct map *m, map_id group_id)
{
    assert(m);
    size_t lvl_ix = 0, grp_ix = 0;
    if (!map_lookup_entity_ix(m, group_id, map_kind_group, &lvl_ix, &grp_ix))
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_group *g = &lvl->groups.v[grp_ix];
    map_id parent_id = g->group_id;

    // Disallow ungrouping any group where a direct wall member hosts a portal
    // sitting inside a descendant sub-group (child sub-group must ungroup first).
    for (size_t i = 0; i < g->members.len; ++i) {
        if (map_id_kind(g->members.v[i]) != map_kind_wall) continue;
        map_id wid = g->members.v[i];
        for (size_t j = 0; j < lvl->portals.len; ++j) {
            const struct map_portal *ptl = &lvl->portals.v[j];
            if (ptl->host.id != wid || ptl->group_id == map_id_nil) continue;
            if (ptl->group_id != group_id && map_entity_in_group(m, ptl->id, group_id))
                return false;
        }
    }

    struct map_group *parent = (parent_id != map_id_nil)
        ? map_group_get(m, parent_id) : nullptr;
    if (parent) map_group_members_erase(parent, group_id);

    for (size_t i = 0; i < g->members.len; ++i) {
        map_id mid = g->members.v[i];
        map_id *gp = map_entity_group_ptr(m, mid);
        assert(gp);
        *gp = parent_id;
        if (parent) map_group_members_push_unique(parent, mid);
    }

    map_remove_group_slot(m, lvl_ix, grp_ix);
    map_sync_group_chain_spatial(m, parent_id);
    m->tree_gen++;
    return true;
}


// -----------------------------------------------------------------------------
// entity transform
// -----------------------------------------------------------------------------

struct map_leaf_xform
{
    map_id group_id;
    struct pt pivot;
    double d_angle;
    double scale_factor;
};

static bool map_portal_transform_leaf_ok(
        const struct map *m, map_id id, const struct map_leaf_xform *xf)
{
    const struct map_portal *ptl = map_portal_get_c(m, id);
    if (!ptl) return false;
    locus_cleanup(map_portal_free) struct map_portal tmp = map_portal_clone(ptl);

    if (ptl->host.id != map_id_nil) {
        if (xf->group_id == map_id_nil) return false;
        tmp.scale *= xf->scale_factor;
        tmp.host.offset *= xf->scale_factor;
        if (!map_portal_valid(&tmp)) return false;
        if (map_entity_in_group(m, ptl->host.id, xf->group_id)) return true;

        struct map_wall host_tmp = {0};
        const struct map_wall *host = nullptr;
        return map_resolve_portal_host(m, &tmp, &host_tmp, &host) &&
               bbox_valid(map_portal_bounds(&tmp, host));
    }

    if (!geom_transform_pose(xf->pivot, xf->d_angle, xf->scale_factor, &tmp.pos, &tmp.angle))
        return false;
    tmp.scale *= xf->scale_factor;
    return map_portal_valid(&tmp) && bbox_valid(map_portal_bounds(&tmp, nullptr));
}

static bool map_wall_transform_leaf_ok(
        const struct map *m, map_id id, const struct map_leaf_xform *xf)
{
    const struct map_wall *w = map_wall_get_c(m, id);
    if (!w) return false;
    locus_cleanup(map_wall_free) struct map_wall tmp = map_wall_clone(w);
    if (!map_curve_transform(&tmp.curve, xf->pivot, xf->d_angle, xf->scale_factor) ||
        !bbox_valid(map_wall_bounds(&tmp)))
        return false;

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    map_wall_portals_collect(m, id, &anchored);
    for (size_t i = 0; i < anchored.len; ++i) {
        const struct map_portal *ptl = anchored.v[i];
        if (xf->group_id != map_id_nil && xf->scale_factor != 1.0 &&
            map_entity_in_group(m, ptl->id, xf->group_id))
        {
            locus_cleanup(map_portal_free) struct map_portal p_tmp = map_portal_clone(ptl);
            p_tmp.scale *= xf->scale_factor;
            p_tmp.host.offset *= xf->scale_factor;
            if (!map_portal_valid(&p_tmp) || !bbox_valid(map_portal_bounds(&p_tmp, &tmp)))
                return false;
        }
        else if (!bbox_valid(map_portal_bounds(ptl, &tmp))) {
            return false;
        }
    }
    return true;
}

static bool map_entity_transform_leaf_ok(
        const struct map *m, map_id id, const struct map_leaf_xform *xf)
{
    switch (map_id_kind(id))
    {
    case map_kind_object: {
        const struct map_object *o = map_object_get_c(m, id);
        if (!o) return false;
        locus_cleanup(map_object_free) struct map_object tmp = map_object_clone(o);
        return map_object_transform(&tmp, xf->pivot, xf->d_angle, xf->scale_factor);
    }
    case map_kind_text: {
        const struct map_text *t = map_text_get_c(m, id);
        if (!t) return false;
        locus_cleanup(map_text_free) struct map_text tmp = map_text_clone(t);
        return map_text_transform(&tmp, xf->pivot, xf->d_angle, xf->scale_factor);
    }
    case map_kind_light: {
        const struct map_light *l = map_light_get_c(m, id);
        if (!l) return false;
        locus_cleanup(map_light_free) struct map_light tmp = map_light_clone(l);
        return map_light_transform(&tmp, xf->pivot, xf->d_angle, xf->scale_factor);
    }
    case map_kind_portal: {
        return map_portal_transform_leaf_ok(m, id, xf);
    }
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(m, id);
        if (!p) return false;
        locus_cleanup(map_path_free) struct map_path tmp = map_path_clone(p);
        return map_curve_transform(&tmp.curve, xf->pivot, xf->d_angle, xf->scale_factor)
            && bbox_valid(map_path_bounds(&tmp));
    }
    case map_kind_wall: {
        return map_wall_transform_leaf_ok(m, id, xf);
    }
    default: { return false; }
    }
}

static bool map_entity_transform_leaf_apply(
        struct map *m, map_id id, const struct map_leaf_xform *xf)
{
    switch (map_id_kind(id))
    {
    case map_kind_object: {
        struct map_object *o = map_object_get(m, id);
        if (!o || !map_object_transform(o, xf->pivot, xf->d_angle, xf->scale_factor))
            return false;
        return map_entity_sync_spatial(m, id);
    }
    case map_kind_text: {
        struct map_text *t = map_text_get(m, id);
        if (!t || !map_text_transform(t, xf->pivot, xf->d_angle, xf->scale_factor))
            return false;
        return map_entity_sync_spatial(m, id);
    }
    case map_kind_light: {
        struct map_light *l = map_light_get(m, id);
        if (!l || !map_light_transform(l, xf->pivot, xf->d_angle, xf->scale_factor))
            return false;
        return map_entity_sync_spatial(m, id);
    }
    case map_kind_portal: {
        struct map_portal *ptl = map_portal_get(m, id);
        if (!ptl) return false;
        if (ptl->host.id != map_id_nil) {
            if (xf->group_id == map_id_nil) return false;
            if (xf->scale_factor == 1.0) return true;
            double ns = ptl->scale * xf->scale_factor;
            double noff = ptl->host.offset * xf->scale_factor;
            if (!f64_is_pos(ns) || !isfinite(noff)) return false;
            ptl->scale = ns;
            ptl->host.offset = noff;
            map_bump_cut_gen(m, ptl->host.id);
            return map_entity_sync_spatial(m, id);
        }
        struct pt pos = ptl->pos;
        double angle = ptl->angle;
        if (!geom_transform_pose(xf->pivot, xf->d_angle, xf->scale_factor, &pos, &angle))
            return false;
        double scale = ptl->scale * xf->scale_factor;
        if (!f64_is_pos(scale)) return false;
        ptl->pos = pos;
        ptl->angle = angle;
        ptl->scale = scale;
        return map_entity_sync_spatial(m, id);
    }
    case map_kind_path: {
        struct map_path *p = map_path_get(m, id);
        if (!p || !map_curve_transform(&p->curve, xf->pivot, xf->d_angle, xf->scale_factor))
            return false;
        return map_entity_sync_spatial(m, id);
    }
    case map_kind_wall: {
        struct map_wall *w = map_wall_get(m, id);
        if (!w || !map_curve_transform(&w->curve, xf->pivot, xf->d_angle, xf->scale_factor))
            return false;
        return map_entity_sync_spatial(m, id);
    }
    default: { return false; }
    }
}

bool map_entity_transform(
        struct map *m, map_id id, struct pt pivot,
        double d_angle, double scale_factor)
{
    assert(m);
    if (!id || !pt_finite(pivot) || !isfinite(d_angle) || !f64_is_pos(scale_factor))
        return false;

    enum map_kind kind = map_id_kind(id);
    if (kind != map_kind_group) {
        struct map_leaf_xform xf = {
            .group_id = map_id_nil,
            .pivot = pivot,
            .d_angle = d_angle,
            .scale_factor = scale_factor,
        };
        if (!map_entity_transform_leaf_ok(m, id, &xf)) return false;
        return map_entity_transform_leaf_apply(m, id, &xf);
    }

    if (!map_group_get_c(m, id)) return false;
    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    map_group_collect_leaves(m, id, &leaves);
    if (!leaves.len) return true;

    struct map_leaf_xform xf = {
        .group_id = id,
        .pivot = pivot,
        .d_angle = d_angle,
        .scale_factor = scale_factor,
    };
    for (size_t i = 0; i < leaves.len; ++i) {
        if (!map_entity_transform_leaf_ok(m, leaves.v[i], &xf)) return false;
    }

    // Apply non-portals (including walls) first, then portals so hosted portal
    // BVH sync sees both the transformed wall curve and scaled portal size.
    for (size_t i = 0; i < leaves.len; ++i) {
        if (map_id_kind(leaves.v[i]) == map_kind_portal) continue;
        bool ok = map_entity_transform_leaf_apply(m, leaves.v[i], &xf);
        assert(ok);
    }
    for (size_t i = 0; i < leaves.len; ++i) {
        if (map_id_kind(leaves.v[i]) != map_kind_portal) continue;
        bool ok = map_entity_transform_leaf_apply(m, leaves.v[i], &xf);
        assert(ok);
    }
    return true;
}
