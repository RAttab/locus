/* map_entities_ops.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// add / restore / delete
// -----------------------------------------------------------------------------

map_id map_add_path(struct map *m, map_id layer_id, const struct map_path *src)
{
    assert(m);
    if (!src || !map_path_valid(src)) return map_id_nil;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &layer_ix)) return map_id_nil;

    struct bbox bb = map_path_bounds(src);
    if (!bbox_valid(bb)) return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_path copy = map_path_clone(src);
    copy.id = map_new_id(m, map_kind_path);
    copy.layer_id = layer_id;
    copy.group_id = map_id_nil;
    copy.gen = ++m->edit_gen;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_path_free(&copy);
        return map_id_nil;
    }

    size_t ent_ix = lvl->paths.len;
    arr_push(&lvl->paths, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    m->tree_gen++;
    return copy.id;
}

map_id map_add_wall(struct map *m, map_id layer_id, const struct map_wall *src)
{
    assert(m);
    if (!src || !map_wall_valid(src)) return map_id_nil;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &layer_ix)) return map_id_nil;

    struct bbox bb = map_wall_bounds(src);
    if (!bbox_valid(bb)) return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_wall copy = map_wall_clone(src);
    copy.id = map_new_id(m, map_kind_wall);
    copy.layer_id = layer_id;
    copy.group_id = map_id_nil;
    copy.gen = ++m->edit_gen;
    copy.cut_gen = ++m->edit_gen;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_wall_free(&copy);
        return map_id_nil;
    }

    size_t ent_ix = lvl->walls.len;
    arr_push(&lvl->walls, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    m->tree_gen++;
    return copy.id;
}

bool map_resolve_portal_host(
        const struct map *m, const struct map_portal *ptl,
        struct map_wall *out_tmp, const struct map_wall **out_host)
{
    if (out_host) *out_host = nullptr;
    if (!m || !ptl || !out_tmp || !out_host || ptl->host.id == map_id_nil)
        return false;

    enum map_kind hk = map_id_kind(ptl->host.id);
    if (hk == map_kind_wall) {
        const struct map_wall *w = map_wall_get_c(m, ptl->host.id);
        if (!w || ptl->host.seg.ix >= map_curve_seg_count(&w->curve)) return false;
        *out_host = w;
        return true;
    }
    if (hk == map_kind_area_op) {
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(m, ptl->host.id, &area);
        if (!op || op->kind != map_area_op_wall) return false;
        if (!map_area_op_targets_ring(op, ptl->host.ring)) return false;
        const struct map_area_ring *ring = map_area_ring_find_c(area, ptl->host.ring);
        if (!ring || ptl->host.seg.ix >= map_curve_seg_count(&ring->curve)) return false;
        *out_tmp = map_area_op_wall_view(op, ring);
        *out_host = out_tmp;
        return true;
    }
    return false;
}

map_id map_add_portal(struct map *m, map_id layer_id, const struct map_portal *src)
{
    assert(m);
    if (!src || !map_portal_valid(src)) return map_id_nil;

    size_t lvl_ix = 0, layer_ix = 0;
    struct map_wall host_tmp = {0};
    const struct map_wall *host = nullptr;
    if (src->host.id != map_id_nil && !map_resolve_portal_host(m, src, &host_tmp, &host))
        return map_id_nil;

    map_id eff_layer = host ? host->layer_id : layer_id;
    if (!map_lookup_layer_ix(m, eff_layer, &lvl_ix, &layer_ix)) return map_id_nil;

    struct bbox bb = map_portal_bounds(src, host);
    if (!bbox_valid(bb)) return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_portal copy = map_portal_clone(src);
    copy.id = map_new_id(m, map_kind_portal);
    copy.layer_id = eff_layer;
    copy.group_id = map_id_nil;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_portal_free(&copy);
        return map_id_nil;
    }

    size_t ent_ix = lvl->portals.len;
    arr_push(&lvl->portals, copy);
    if (host == nullptr)
        arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    else
        map_bump_cut_gen(m, copy.host.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    m->tree_gen++;
    return copy.id;
}

bool map_restore_path(struct map *m, const struct map_path *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_path)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_path_valid(src)) return false;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, src->layer_id, &lvl_ix, &layer_ix)) return false;
    if (!map_restore_group_link_ok(m, lvl_ix, src->group_id, nullptr)) return false;

    struct bbox bb = map_path_bounds(src);
    if (!bbox_valid(bb)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_path copy = map_path_clone(src);
    copy.gen = ++m->edit_gen;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_path_free(&copy);
        return false;
    }

    size_t ent_ix = lvl->paths.len;
    arr_push(&lvl->paths, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    map_group_attach_restored(m, copy.group_id, copy.id);
    m->tree_gen++;
    return true;
}

bool map_restore_wall(struct map *m, const struct map_wall *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_wall)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_wall_valid(src)) return false;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, src->layer_id, &lvl_ix, &layer_ix)) return false;
    if (!map_restore_group_link_ok(m, lvl_ix, src->group_id, nullptr)) return false;

    struct bbox bb = map_wall_bounds(src);
    if (!bbox_valid(bb)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_wall copy = map_wall_clone(src);
    copy.gen = ++m->edit_gen;
    copy.cut_gen = ++m->edit_gen;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_wall_free(&copy);
        return false;
    }

    size_t ent_ix = lvl->walls.len;
    arr_push(&lvl->walls, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    map_group_attach_restored(m, copy.group_id, copy.id);
    m->tree_gen++;
    return true;
}

bool map_restore_portal(struct map *m, const struct map_portal *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_portal)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_portal_valid(src)) return false;

    size_t lvl_ix = 0, layer_ix = 0;
    struct map_wall host_tmp = {0};
    const struct map_wall *host = nullptr;
    if (src->host.id != map_id_nil && !map_resolve_portal_host(m, src, &host_tmp, &host))
        return false;
    if (host && src->layer_id != host->layer_id) return false;
    if (!map_lookup_layer_ix(m, src->layer_id, &lvl_ix, &layer_ix)) return false;
    if (!map_restore_group_link_ok(m, lvl_ix, src->group_id, src)) return false;

    struct bbox bb = map_portal_bounds(src, host);
    if (!bbox_valid(bb)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_portal copy = map_portal_clone(src);
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_portal_free(&copy);
        return false;
    }

    size_t ent_ix = lvl->portals.len;
    arr_push(&lvl->portals, copy);
    if (host == nullptr)
        arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    else
        map_bump_cut_gen(m, copy.host.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    map_group_attach_restored(m, copy.group_id, copy.id);
    m->tree_gen++;
    return true;
}

struct map_ent_del_desc
{
    size_t elem_size;
    struct {
        size_t arr;
        size_t id;
        size_t layer;
        size_t group;
        size_t spatial;
    } off;
    void (*free_fn)(void *ent);
    bool has_layer;
};

static bool map_del_simple_entity(
        struct map *m, map_id id, enum map_kind kind,
        const struct map_ent_del_desc *desc)
{
    assert(m && desc && desc->elem_size && desc->free_fn);
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, kind, &lvl_ix, &ent_ix))
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct { uint8_t *v; size_t len, cap; } arr = {0};
    static_assert(sizeof(arr) == sizeof(lvl->objects));
    memcpy(&arr, (uint8_t *) lvl + desc->off.arr, sizeof(arr));
    assert(ent_ix < arr.len);

    uint8_t *ent = arr.v + ent_ix * desc->elem_size;
    map_id group_id = map_id_nil;
    memcpy(&group_id, ent + desc->off.group, sizeof(group_id));

    bvh_node spatial_node = bvh_nil;
    memcpy(&spatial_node, ent + desc->off.spatial, sizeof(spatial_node));
    if (bvh_valid(&lvl->spatial, spatial_node))
        bvh_remove(&lvl->spatial, spatial_node);

    if (desc->has_layer) {
        map_id layer_id = map_id_nil;
        memcpy(&layer_id, ent + desc->off.layer, sizeof(layer_id));
        size_t lyr_lvl = 0, lyr_ix = 0;
        bool ok = map_lookup_layer_ix(m, layer_id, &lyr_lvl, &lyr_ix);
        assert(ok && lyr_lvl == lvl_ix);
        map_layer_remove_item(&lvl->layers.v[lyr_ix], id);
    }
    (void) htable_del(&m->id_index, id);

    desc->free_fn(ent);
    size_t last = arr.len - 1;
    if (ent_ix != last) {
        uint8_t *tail = arr.v + last * desc->elem_size;
        memcpy(ent, tail, desc->elem_size);
        map_id moved_id = map_id_nil;
        memcpy(&moved_id, ent + desc->off.id, sizeof(moved_id));
        map_index_put(m, moved_id, map_pack_entity_ix(lvl_ix, ent_ix));
    }
    arr.len--;
    memcpy((uint8_t *) lvl + desc->off.arr, &arr, sizeof(arr));

    map_group_detach_deleted(m, group_id, id);
    m->tree_gen++;
    return true;
}

static bool map_wall_has_portals(const struct map_level *lvl, map_id wall_id)
{
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        if (lvl->portals.v[i].host.id == wall_id) return true;
    }
    return false;
}

bool map_del_entity(struct map *m, map_id id)
{
    assert(m);
    enum map_kind kind = map_id_kind(id);
    if (!map_is_entity_kind(kind)) return false;
    if (kind == map_kind_brush) return map_del_brush_entity(m, id);
    if (kind == map_kind_area) return map_del_area_entity(m, id);
    if (kind == map_kind_area_op) return map_del_area_op(m, id);
    if (kind == map_kind_object) return map_del_object_entity(m, id);
    if (kind == map_kind_text) return map_del_text_entity(m, id);
    if (kind == map_kind_light) return map_del_light_entity(m, id);
    if (kind == map_kind_group) return map_del_group_entity(m, id);

    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, kind, &lvl_ix, &ent_ix)) return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];

    map_id layer_id = map_id_nil;
    map_id group_id = map_id_nil;
    map_id portal_host_id = map_id_nil;
    bvh_node node = bvh_nil;
    bool in_items = true;

    if (kind == map_kind_path) {
        layer_id = lvl->paths.v[ent_ix].layer_id;
        group_id = lvl->paths.v[ent_ix].group_id;
        node = lvl->paths.v[ent_ix].spatial_node;
    }
    else if (kind == map_kind_wall) {
        if (map_wall_has_portals(lvl, id)) return false;
        layer_id = lvl->walls.v[ent_ix].layer_id;
        group_id = lvl->walls.v[ent_ix].group_id;
        node = lvl->walls.v[ent_ix].spatial_node;
    }
    else {
        layer_id = lvl->portals.v[ent_ix].layer_id;
        group_id = lvl->portals.v[ent_ix].group_id;
        portal_host_id = lvl->portals.v[ent_ix].host.id;
        node = lvl->portals.v[ent_ix].spatial_node;
        in_items = (portal_host_id == map_id_nil);
    }

    if (bvh_valid(&lvl->spatial, node)) bvh_remove(&lvl->spatial, node);
    if (in_items) {
        size_t lyr_lvl = 0, lyr_ix = 0;
        bool ok = map_lookup_layer_ix(m, layer_id, &lyr_lvl, &lyr_ix);
        assert(ok && lyr_lvl == lvl_ix);
        map_layer_remove_item(&lvl->layers.v[lyr_ix], id);
    }
    (void) htable_del(&m->id_index, id);

    if (kind == map_kind_path) {
        map_path_free(&lvl->paths.v[ent_ix]);
        size_t last = lvl->paths.len - 1;
        if (ent_ix != last) {
            lvl->paths.v[ent_ix] = lvl->paths.v[last];
            map_index_put(m, lvl->paths.v[ent_ix].id, map_pack_entity_ix(lvl_ix, ent_ix));
        }
        lvl->paths.len--;
    }
    else if (kind == map_kind_wall) {
        map_wall_free(&lvl->walls.v[ent_ix]);
        size_t last = lvl->walls.len - 1;
        if (ent_ix != last) {
            lvl->walls.v[ent_ix] = lvl->walls.v[last];
            map_index_put(m, lvl->walls.v[ent_ix].id, map_pack_entity_ix(lvl_ix, ent_ix));
        }
        lvl->walls.len--;
    }
    else {
        map_portal_free(&lvl->portals.v[ent_ix]);
        size_t last = lvl->portals.len - 1;
        if (ent_ix != last) {
            lvl->portals.v[ent_ix] = lvl->portals.v[last];
            map_index_put(m, lvl->portals.v[ent_ix].id, map_pack_entity_ix(lvl_ix, ent_ix));
        }
        lvl->portals.len--;
        if (portal_host_id != map_id_nil)
            map_bump_cut_gen(m, portal_host_id);
    }
    map_group_detach_deleted(m, group_id, id);
    m->tree_gen++;
    return true;
}


// -----------------------------------------------------------------------------
// portals, spatial sync, layer reassignment & level lights
// -----------------------------------------------------------------------------

void map_wall_portals_collect(
        const struct map *m, map_id host_id, map_portal_ref_arr *out)
{
    assert(m && out);
    arr_clear(out);

    size_t lvl_ix = 0, wall_ix = 0;
    if (!map_lookup_entity_ix(m, host_id, map_kind_wall, &lvl_ix, &wall_ix))
        return;

    const struct map_level *lvl = &m->levels.v[lvl_ix];
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        if (lvl->portals.v[i].host.id == host_id)
            arr_push(out, &lvl->portals.v[i]);
    }
}

bool map_entity_sync_spatial(struct map *m, map_id id)
{
    assert(m);
    enum map_kind kind = map_id_kind(id);
    if (!map_is_entity_kind(kind)) return false;
    if (kind == map_kind_brush) return false;
    if (kind == map_kind_area) return map_sync_area_spatial(m, id);
    if (kind == map_kind_area_op) return map_sync_area_op_spatial(m, id);
    if (kind == map_kind_object) return map_sync_object_spatial(m, id);
    if (kind == map_kind_text) return map_sync_text_spatial(m, id);
    if (kind == map_kind_light) return map_sync_light_spatial(m, id);
    if (kind == map_kind_group) return map_sync_group_spatial(m, id);

    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, kind, &lvl_ix, &ent_ix)) return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];

    if (kind == map_kind_path) {
        struct map_path *p = &lvl->paths.v[ent_ix];
        struct bbox bb = map_path_bounds(p);
        if (!bbox_valid(bb)) return false;
        (void) bvh_update(&lvl->spatial, p->spatial_node, bb);
        p->gen = ++m->edit_gen;
        map_sync_group_chain_spatial(m, p->group_id);
        return true;
    }

    if (kind == map_kind_portal) {
        struct map_portal *ptl = &lvl->portals.v[ent_ix];
        struct map_wall host_tmp = {0};
        const struct map_wall *host = nullptr;
        if (ptl->host.id != map_id_nil &&
            !map_resolve_portal_host(m, ptl, &host_tmp, &host))
            return false;
        struct bbox bb = map_portal_bounds(ptl, host);
        if (!bbox_valid(bb)) return false;
        (void) bvh_update(&lvl->spatial, ptl->spatial_node, bb);
        if (ptl->host.id != map_id_nil) map_bump_cut_gen(m, ptl->host.id);
        map_sync_group_chain_spatial(m, ptl->group_id);
        return true;
    }

    struct map_wall *w = &lvl->walls.v[ent_ix];
    struct bbox bb = map_wall_bounds(w);
    if (!bbox_valid(bb)) return false;
    (void) bvh_update(&lvl->spatial, w->spatial_node, bb);
    w->gen = ++m->edit_gen;

    for (size_t i = 0; i < lvl->portals.len; ++i) {
        struct map_portal *ptl = &lvl->portals.v[i];
        if (ptl->host.id != id) continue;
        struct bbox pbb = map_portal_bounds(ptl, w);
        if (bbox_valid(pbb))
            (void) bvh_update(&lvl->spatial, ptl->spatial_node, pbb);
        map_sync_group_chain_spatial(m, ptl->group_id);
    }
    map_sync_group_chain_spatial(m, w->group_id);
    return true;
}

static bool map_move_layer_item(
        struct map *m, size_t lvl_ix, map_id id,
        map_id *layer_id, map_id new_layer_id)
{
    size_t dst_lvl = 0, dst_layer = 0;
    if (!map_lookup_layer_ix(m, new_layer_id, &dst_lvl, &dst_layer) || dst_lvl != lvl_ix)
        return false;
    if (*layer_id == new_layer_id) return true;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    size_t src_lvl = 0, src_layer = 0;
    bool ok = map_lookup_layer_ix(m, *layer_id, &src_lvl, &src_layer);
    assert(ok && src_lvl == lvl_ix);

    map_layer_remove_item(&lvl->layers.v[src_layer], id);
    arr_push(&lvl->layers.v[dst_layer].items, id);
    *layer_id = new_layer_id;
    return true;
}

bool map_entity_set_layer(struct map *m, map_id id, map_id new_layer_id)
{
    assert(m);
    enum map_kind kind = map_id_kind(id);
    if (!map_is_entity_kind(kind) || kind == map_kind_area ||
        kind == map_kind_group || kind == map_kind_light)
    {
        return false;
    }
    if (kind == map_kind_area_op) return map_set_area_op_layer(m, id, new_layer_id);

    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, kind, &lvl_ix, &ent_ix)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    map_id *layer_id = nullptr;
    switch (kind)
    {
    case map_kind_path:   { layer_id = &lvl->paths.v[ent_ix].layer_id; break; }
    case map_kind_wall:   { layer_id = &lvl->walls.v[ent_ix].layer_id; break; }
    case map_kind_brush:  { layer_id = &lvl->brushes.v[ent_ix].layer_id; break; }
    case map_kind_object: { layer_id = &lvl->objects.v[ent_ix].layer_id; break; }
    case map_kind_text:   { layer_id = &lvl->texts.v[ent_ix].layer_id; break; }
    case map_kind_portal:
    {
        if (lvl->portals.v[ent_ix].host.id != map_id_nil) return false;
        layer_id = &lvl->portals.v[ent_ix].layer_id;
        break;
    }
    default: { assert(false); return false; }
    }

    if (!map_move_layer_item(m, lvl_ix, id, layer_id, new_layer_id))
        return false;

    if (kind == map_kind_wall) {
        for (size_t i = 0; i < lvl->portals.len; ++i) {
            if (lvl->portals.v[i].host.id == id)
                lvl->portals.v[i].layer_id = new_layer_id;
        }
    }
    m->tree_gen++;
    return true;
}

static const struct map_layer *map_level_find_layer(
        const struct map_level *lvl, map_id layer_id)
{
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].id == layer_id) return &lvl->layers.v[i];
    }
    return nullptr;
}

void map_level_extract_lights(
        const struct map_level *lvl, bool printable_only, double tol,
        map_light_wall_arr *out)
{
    if (!lvl || !out) return;
    arr_clear(out);

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        const struct map_wall *w = &lvl->walls.v[i];
        const struct map_layer *l = map_level_find_layer(lvl, w->layer_id);
        if (!l || !l->visible || (printable_only && !l->printable)) continue;

        arr_clear(&anchored);
        for (size_t j = 0; j < lvl->portals.len; ++j) {
            if (lvl->portals.v[j].host.id == w->id)
                arr_push(&anchored, &lvl->portals.v[j]);
        }
        map_wall_extract_lights(w, l->shadow_h, anchored.v, anchored.len, tol, out);
    }

    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *area = &lvl->areas.v[i];
        for (size_t k = 0; k < area->ops.len; ++k) {
            const struct map_area_op *op = &area->ops.v[k];
            if (op->kind != map_area_op_wall) continue;
            const struct map_layer *l = map_level_find_layer(lvl, op->layer_id);
            if (!l || !l->visible || (printable_only && !l->printable)) continue;

            arr_clear(&anchored);
            for (size_t j = 0; j < lvl->portals.len; ++j) {
                if (lvl->portals.v[j].host.id == op->id)
                    arr_push(&anchored, &lvl->portals.v[j]);
            }
            map_area_wall_extract_lights(
                    area, op, l->shadow_h, anchored.v, anchored.len, tol, out);
        }
    }

    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *p = &lvl->portals.v[i];
        if (p->host.id != map_id_nil) continue;
        const struct map_layer *l = map_level_find_layer(lvl, p->layer_id);
        if (!l || !l->visible || (printable_only && !l->printable)) continue;
        map_portal_extract_freestanding_light(p, l->shadow_h, out);
    }
}


// -----------------------------------------------------------------------------
// intra-layer Z-order
// -----------------------------------------------------------------------------

static bool map_zorder_build_mask(
        const struct map_layer *layer, const map_id *ids, size_t len,
        struct bits *out_sel)
{
    size_t n = layer->items.len;
    bits_init(out_sel);
    bits_grow(out_sel, n);
    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        if (!id) return false;
        size_t pos = SIZE_MAX;
        for (size_t j = 0; j < n; ++j) {
            if (layer->items.v[j] == id) { pos = j; break; }
        }
        if (pos == SIZE_MAX || bits_test(out_sel, pos)) return false;
        bits_set(out_sel, pos);
    }
    return true;
}

static bool map_zorder_apply_extremum(
        struct map_layer *layer, const struct bits *sel, bool to_front)
{
    size_t n = layer->items.len;
    locus_cleanup(arr_cleanup) map_id_arr next = {0};
    arr_reserve(&next, n);

    if (!to_front) {
        for (size_t i = 0; i < n; ++i) {
            if (bits_test(sel, i)) arr_push(&next, layer->items.v[i]);
        }
        for (size_t i = 0; i < n; ++i) {
            if (!bits_test(sel, i)) arr_push(&next, layer->items.v[i]);
        }
    }
    else {
        for (size_t i = 0; i < n; ++i) {
            if (!bits_test(sel, i)) arr_push(&next, layer->items.v[i]);
        }
        for (size_t i = 0; i < n; ++i) {
            if (bits_test(sel, i)) arr_push(&next, layer->items.v[i]);
        }
    }

    if (memcmp(next.v, layer->items.v, n * sizeof(next.v[0])) == 0)
        return false;
    memcpy(layer->items.v, next.v, n * sizeof(next.v[0]));
    return true;
}

static bool map_zorder_apply_step(
        struct map_layer *layer, struct bits *sel, bool forward)
{
    size_t n = layer->items.len;
    bool changed = false;
    if (n < 2) return false;

    if (forward) {
        for (size_t i = n - 1; i > 0; --i) {
            size_t k = i - 1;
            if (!bits_test(sel, k) || bits_test(sel, k + 1)) continue;
            map_id tmp = layer->items.v[k];
            layer->items.v[k] = layer->items.v[k + 1];
            layer->items.v[k + 1] = tmp;
            bits_unset(sel, k);
            bits_set(sel, k + 1);
            changed = true;
        }
    }
    else {
        for (size_t i = 1; i < n; ++i) {
            if (!bits_test(sel, i) || bits_test(sel, i - 1)) continue;
            map_id tmp = layer->items.v[i];
            layer->items.v[i] = layer->items.v[i - 1];
            layer->items.v[i - 1] = tmp;
            bits_unset(sel, i);
            bits_set(sel, i - 1);
            changed = true;
        }
    }
    return changed;
}

bool map_layer_reorder_items(
        struct map *m, map_id layer_id, const map_id *ids, size_t len,
        enum map_zorder_op op)
{
    assert(m);
    if (!ids || !len || op > map_zorder_back) return false;

    struct map_layer *layer = map_layer(m, layer_id, nullptr);
    if (!layer || len > layer->items.len) return false;

    locus_cleanup(bits_free) struct bits sel = {0};
    if (!map_zorder_build_mask(layer, ids, len, &sel)) return false;

    if (op == map_zorder_front || op == map_zorder_back) {
        if (!map_zorder_apply_extremum(layer, &sel, op == map_zorder_front))
            return false;
        m->tree_gen++;
        return true;
    }
    if (!map_zorder_apply_step(layer, &sel, op == map_zorder_forward))
        return false;
    m->tree_gen++;
    return true;
}

bool map_layer_set_items_order(
        struct map *m, map_id layer_id, const map_id *items, size_t len)
{
    assert(m);
    struct map_layer *layer = map_layer(m, layer_id, nullptr);
    if (!layer || len != layer->items.len) return false;
    if (len == 0) return true;
    if (!items) return false;

    locus_cleanup(htable_free) struct htable cur = {0};
    for (size_t i = 0; i < len; ++i) {
        if (!layer->items.v[i] || !htable_put(&cur, layer->items.v[i], 1).ok)
            return false;
    }

    locus_cleanup(htable_free) struct htable seen = {0};
    for (size_t i = 0; i < len; ++i) {
        map_id id = items[i];
        if (!id || !htable_get(&cur, id).ok || !htable_put(&seen, id, 1).ok)
            return false;
    }

    if (items != layer->items.v)
        memmove(layer->items.v, items, len * sizeof(items[0]));
    m->tree_gen++;
    return true;
}

