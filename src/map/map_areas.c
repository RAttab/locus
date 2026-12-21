/* map_areas.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// lookup & layer matching
// -----------------------------------------------------------------------------

map_id map_level_find_layer_by_name(
        const struct map_level *lvl, struct str name, map_id fallback_id)
{
    assert(lvl);
    if (!name.len) return fallback_id;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (str_eq_ci(strbuf_str(&lvl->layers.v[i].name), name))
            return lvl->layers.v[i].id;
    }
    return fallback_id;
}

struct map_area *map_area_get(struct map *m, map_id id)
{
    return (struct map_area *) map_area_get_c(m, id);
}

const struct map_area *map_area_get_c(const struct map *m, map_id id)
{
    assert(m);
    size_t lvl_ix = 0, area_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_area, &lvl_ix, &area_ix))
        return nullptr;
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    assert(area_ix < lvl->areas.len && lvl->areas.v[area_ix].id == id);
    return &lvl->areas.v[area_ix];
}

struct map_area_op *map_area_op_get(
        struct map *m, map_id id, struct map_area **out_area)
{
    const struct map_area *ca = nullptr;
    const struct map_area_op *cop = map_area_op_get_c(m, id, out_area ? &ca : nullptr);
    if (out_area) *out_area = (struct map_area *) ca;
    return (struct map_area_op *) cop;
}

const struct map_area_op *map_area_op_get_c(
        const struct map *m, map_id id, const struct map_area **out_area)
{
    assert(m);
    if (out_area) *out_area = nullptr;
    size_t lvl_ix = 0, area_ix = 0, op_ix = 0;
    if (!map_lookup_area_op_ix(m, id, &lvl_ix, &area_ix, &op_ix))
        return nullptr;
    const struct map_area *area = &m->levels.v[lvl_ix].areas.v[area_ix];
    if (out_area) *out_area = area;
    return &area->ops.v[op_ix];
}


// -----------------------------------------------------------------------------
// add, restore, delete, & move
// -----------------------------------------------------------------------------

static void map_reindex_area_ops(
        struct map *m, size_t lvl_ix, size_t area_ix, size_t from_op)
{
    const struct map_area *area = &m->levels.v[lvl_ix].areas.v[area_ix];
    for (size_t j = from_op; j < area->ops.len; ++j)
        map_index_put(m, area->ops.v[j].id, map_pack_area_op_ix(lvl_ix, area_ix, j));
}

static bool map_insert_area_common(
        struct map *m, size_t lvl_ix, struct map_area *copy)
{
    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct bbox abb = map_area_bounds(copy);
    if (!bbox_valid(abb)) return false;

    for (size_t j = 0; j < copy->ops.len; ++j) {
        size_t lyr_lvl = 0, lyr_ix = 0;
        if (!map_lookup_layer_ix(m, copy->ops.v[j].layer_id, &lyr_lvl, &lyr_ix) ||
            lyr_lvl != lvl_ix)
            return false;
        if (!bbox_valid(map_area_op_bounds(copy, &copy->ops.v[j]))) return false;
    }

    copy->spatial_node = bvh_insert(&lvl->spatial, abb, copy->id);
    if (copy->spatial_node == bvh_nil) return false;

    for (size_t j = 0; j < copy->ops.len; ++j) {
        struct map_area_op *op = &copy->ops.v[j];
        struct bbox obb = map_area_op_bounds(copy, op);
        op->spatial_node = bvh_insert(&lvl->spatial, obb, op->id);
        if (op->spatial_node == bvh_nil) {
            for (size_t k = 0; k < j; ++k)
                bvh_remove(&lvl->spatial, copy->ops.v[k].spatial_node);
            bvh_remove(&lvl->spatial, copy->spatial_node);
            return false;
        }
    }

    size_t area_ix = lvl->areas.len;
    arr_push(&lvl->areas, *copy);
    *copy = (struct map_area) {0};

    struct map_area *installed = &lvl->areas.v[area_ix];
    map_index_put(m, installed->id, map_pack_entity_ix(lvl_ix, area_ix));
    for (size_t j = 0; j < installed->ops.len; ++j) {
        struct map_area_op *op = &installed->ops.v[j];
        size_t lyr_lvl = 0, lyr_ix = 0;
        bool ok = map_lookup_layer_ix(m, op->layer_id, &lyr_lvl, &lyr_ix);
        assert(ok && lyr_lvl == lvl_ix);
        arr_push(&lvl->layers.v[lyr_ix].items, op->id);
        map_index_put(m, op->id, map_pack_area_op_ix(lvl_ix, area_ix, j));
    }
    return true;
}

map_id map_add_area(struct map *m, map_id level_id, const struct map_area *src)
{
    assert(m);
    if (!src || !map_area_valid(src)) return map_id_nil;

    size_t lvl_ix = 0;
    if (!map_lookup_level_ix(m, level_id, &lvl_ix)) return map_id_nil;

    locus_cleanup(map_area_free) struct map_area copy = map_area_clone(src);
    copy.id = map_new_id(m, map_kind_area);
    for (size_t j = 0; j < copy.ops.len; ++j)
        copy.ops.v[j].id = map_new_id(m, map_kind_area_op);

    map_id id = copy.id;
    if (!map_insert_area_common(m, lvl_ix, &copy)) return map_id_nil;
    return id;
}

bool map_restore_area(struct map *m, map_id level_id, const struct map_area *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_area)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_area_valid(src)) return false;

    size_t lvl_ix = 0;
    if (!map_lookup_level_ix(m, level_id, &lvl_ix)) return false;

    for (size_t j = 0; j < src->ops.len; ++j) {
        map_id oid = src->ops.v[j].id;
        if (!map_valid_id(m, oid, map_kind_area_op)) return false;
        if (htable_get(&m->id_index, oid).ok) return false;
        for (size_t k = 0; k < j; ++k) {
            if (src->ops.v[k].id == oid) return false;
        }
    }

    locus_cleanup(map_area_free) struct map_area copy = map_area_clone(src);
    return map_insert_area_common(m, lvl_ix, &copy);
}

map_id map_add_area_op(
        struct map *m, map_id area_id, map_id layer_id, const struct map_area_op *src)
{
    assert(m);
    if (!src || !map_area_op_valid(src)) return map_id_nil;

    size_t lvl_ix = 0, area_ix = 0;
    if (!map_lookup_entity_ix(m, area_id, map_kind_area, &lvl_ix, &area_ix))
        return map_id_nil;

    size_t dst_lvl = 0, dst_layer = 0;
    if (!map_lookup_layer_ix(m, layer_id, &dst_lvl, &dst_layer) || dst_lvl != lvl_ix)
        return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_area *area = &lvl->areas.v[area_ix];
    struct bbox bb = map_area_op_bounds(area, src);
    if (!bbox_valid(bb)) return map_id_nil;

    struct map_area_op copy = map_area_op_clone(src);
    copy.id = map_new_id(m, map_kind_area_op);
    copy.layer_id = layer_id;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_area_op_free(&copy);
        return map_id_nil;
    }

    size_t op_ix = area->ops.len;
    arr_push(&area->ops, copy);
    arr_push(&lvl->layers.v[dst_layer].items, copy.id);
    map_index_put(m, copy.id, map_pack_area_op_ix(lvl_ix, area_ix, op_ix));
    return copy.id;
}

bool map_restore_area_op(
        struct map *m, map_id area_id, const struct map_area_op *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_area_op)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_area_op_valid(src)) return false;

    size_t lvl_ix = 0, area_ix = 0;
    if (!map_lookup_entity_ix(m, area_id, map_kind_area, &lvl_ix, &area_ix))
        return false;

    size_t dst_lvl = 0, dst_layer = 0;
    if (!map_lookup_layer_ix(m, src->layer_id, &dst_lvl, &dst_layer) || dst_lvl != lvl_ix)
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_area *area = &lvl->areas.v[area_ix];
    struct bbox bb = map_area_op_bounds(area, src);
    if (!bbox_valid(bb)) return false;

    struct map_area_op copy = map_area_op_clone(src);
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_area_op_free(&copy);
        return false;
    }

    size_t op_ix = area->ops.len;
    arr_push(&area->ops, copy);
    arr_push(&lvl->layers.v[dst_layer].items, copy.id);
    map_index_put(m, copy.id, map_pack_area_op_ix(lvl_ix, area_ix, op_ix));
    return true;
}

bool map_del_area_op(struct map *m, map_id op_id)
{
    assert(m);
    size_t lvl_ix = 0, area_ix = 0, op_ix = 0;
    if (!map_lookup_area_op_ix(m, op_id, &lvl_ix, &area_ix, &op_ix)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    if (map_wall_has_portals(lvl, op_id)) return false;

    struct map_area *area = &lvl->areas.v[area_ix];
    struct map_area_op *op = &area->ops.v[op_ix];

    if (bvh_valid(&lvl->spatial, op->spatial_node))
        bvh_remove(&lvl->spatial, op->spatial_node);

    size_t lyr_lvl = 0, lyr_ix = 0;
    bool ok = map_lookup_layer_ix(m, op->layer_id, &lyr_lvl, &lyr_ix);
    assert(ok && lyr_lvl == lvl_ix);
    map_layer_remove_item(&lvl->layers.v[lyr_ix], op_id);
    (void) htable_del(&m->id_index, op_id);

    map_area_op_free(op);
    arr_erase(&area->ops, op_ix);
    map_reindex_area_ops(m, lvl_ix, area_ix, op_ix);
    return true;
}

static bool map_del_area_entity(struct map *m, map_id area_id)
{
    size_t lvl_ix = 0, area_ix = 0;
    if (!map_lookup_entity_ix(m, area_id, map_kind_area, &lvl_ix, &area_ix))
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_area *area = &lvl->areas.v[area_ix];
    for (size_t j = 0; j < area->ops.len; ++j) {
        if (map_wall_has_portals(lvl, area->ops.v[j].id)) return false;
    }

    while (area->ops.len > 0) {
        bool ok = map_del_area_op(m, area->ops.v[area->ops.len - 1].id);
        assert(ok);
    }

    if (bvh_valid(&lvl->spatial, area->spatial_node))
        bvh_remove(&lvl->spatial, area->spatial_node);
    (void) htable_del(&m->id_index, area_id);
    map_area_free(area);

    size_t last = lvl->areas.len - 1;
    if (area_ix != last) {
        lvl->areas.v[area_ix] = lvl->areas.v[last];
        map_index_put(m, lvl->areas.v[area_ix].id, map_pack_entity_ix(lvl_ix, area_ix));
        map_reindex_area_ops(m, lvl_ix, area_ix, 0);
    }
    lvl->areas.len--;
    return true;
}

bool map_area_op_move(struct map *m, map_id op_id, size_t to_ix)
{
    assert(m);
    size_t lvl_ix = 0, area_ix = 0, from_ix = 0;
    if (!map_lookup_area_op_ix(m, op_id, &lvl_ix, &area_ix, &from_ix)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_area *area = &lvl->areas.v[area_ix];
    if (to_ix >= area->ops.len) to_ix = area->ops.len - 1;
    if (from_ix == to_ix) return true;

    map_id layer_id = area->ops.v[from_ix].layer_id;
    arr_move(&area->ops, from_ix, to_ix);
    map_reindex_area_ops(m, lvl_ix, area_ix, locus_min(from_ix, to_ix));

    size_t lyr_lvl = 0, lyr_ix = 0;
    bool ok = map_lookup_layer_ix(m, layer_id, &lyr_lvl, &lyr_ix);
    assert(ok && lyr_lvl == lvl_ix);

    struct map_layer *layer = &lvl->layers.v[lyr_ix];
    locus_cleanup(arr_cleanup) arr(size_t) slots = {0};
    locus_cleanup(arr_cleanup) map_id_arr ids = {0};

    for (size_t j = 0; j < area->ops.len; ++j) {
        if (area->ops.v[j].layer_id == layer_id)
            arr_push(&ids, area->ops.v[j].id);
    }
    for (size_t s = 0; s < layer->items.len; ++s) {
        map_id item = layer->items.v[s];
        for (size_t k = 0; k < ids.len; ++k) {
            if (item == ids.v[k]) { arr_push(&slots, s); break; }
        }
    }
    assert(slots.len == ids.len);
    for (size_t k = 0; k < slots.len; ++k)
        layer->items.v[slots.v[k]] = ids.v[k];
    return true;
}


// -----------------------------------------------------------------------------
// spatial sync, layer cascade, portals, & validation helpers
// -----------------------------------------------------------------------------

static void map_sync_host_portals(
        const struct map *m, struct map_level *lvl, map_id host_id)
{
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        struct map_portal *ptl = &lvl->portals.v[i];
        if (ptl->host.id != host_id) continue;
        struct map_wall host_tmp = {0};
        const struct map_wall *host = nullptr;
        if (!map_resolve_portal_host(m, ptl, &host_tmp, &host)) continue;
        struct bbox pbb = map_portal_bounds(ptl, host);
        if (bbox_valid(pbb))
            (void) bvh_update(&lvl->spatial, ptl->spatial_node, pbb);
    }
}

static bool map_sync_area_op_spatial(struct map *m, map_id op_id)
{
    size_t lvl_ix = 0, area_ix = 0, op_ix = 0;
    if (!map_lookup_area_op_ix(m, op_id, &lvl_ix, &area_ix, &op_ix)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    const struct map_area *area = &lvl->areas.v[area_ix];
    struct map_area_op *op = &lvl->areas.v[area_ix].ops.v[op_ix];

    struct bbox bb = map_area_op_bounds(area, op);
    if (!bbox_valid(bb)) return false;
    (void) bvh_update(&lvl->spatial, op->spatial_node, bb);
    if (op->kind == map_area_op_wall)
        map_sync_host_portals(m, lvl, op->id);
    return true;
}

static bool map_sync_area_spatial(struct map *m, map_id area_id)
{
    size_t lvl_ix = 0, area_ix = 0;
    if (!map_lookup_entity_ix(m, area_id, map_kind_area, &lvl_ix, &area_ix))
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_area *area = &lvl->areas.v[area_ix];
    struct bbox bb = map_area_bounds(area);
    if (!bbox_valid(bb)) return false;
    (void) bvh_update(&lvl->spatial, area->spatial_node, bb);

    for (size_t j = 0; j < area->ops.len; ++j) {
        struct map_area_op *op = &area->ops.v[j];
        struct bbox obb = map_area_op_bounds(area, op);
        if (bbox_valid(obb))
            (void) bvh_update(&lvl->spatial, op->spatial_node, obb);
        if (op->kind == map_area_op_wall)
            map_sync_host_portals(m, lvl, op->id);
    }
    return true;
}

static bool map_set_area_op_layer(
        struct map *m, map_id op_id, map_id new_layer_id)
{
    size_t lvl_ix = 0, area_ix = 0, op_ix = 0;
    if (!map_lookup_area_op_ix(m, op_id, &lvl_ix, &area_ix, &op_ix)) return false;

    size_t dst_lvl = 0, dst_layer = 0;
    if (!map_lookup_layer_ix(m, new_layer_id, &dst_lvl, &dst_layer) || dst_lvl != lvl_ix)
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_area_op *op = &lvl->areas.v[area_ix].ops.v[op_ix];
    if (op->layer_id == new_layer_id) return true;

    size_t src_lvl = 0, src_layer = 0;
    bool ok = map_lookup_layer_ix(m, op->layer_id, &src_lvl, &src_layer);
    assert(ok && src_lvl == lvl_ix);

    map_layer_remove_item(&lvl->layers.v[src_layer], op_id);
    arr_push(&lvl->layers.v[dst_layer].items, op_id);
    op->layer_id = new_layer_id;

    if (op->kind == map_area_op_wall) {
        for (size_t i = 0; i < lvl->portals.len; ++i) {
            if (lvl->portals.v[i].host.id == op_id)
                lvl->portals.v[i].layer_id = new_layer_id;
        }
    }
    return true;
}

void map_host_portals_collect(
        const struct map *m, map_id host_id, uint32_t ring_id,
        map_portal_ref_arr *out)
{
    assert(m && out);
    arr_clear(out);

    size_t lvl_ix = 0, ent_ix = 0, area_ix = 0, op_ix = 0;
    enum map_kind hk = map_id_kind(host_id);
    if (hk == map_kind_wall) {
        if (!map_lookup_entity_ix(m, host_id, map_kind_wall, &lvl_ix, &ent_ix))
            return;
    }
    else if (hk == map_kind_area_op) {
        if (!map_lookup_area_op_ix(m, host_id, &lvl_ix, &area_ix, &op_ix))
            return;
    }
    else {
        return;
    }

    const struct map_level *lvl = &m->levels.v[lvl_ix];
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *p = &lvl->portals.v[i];
        if (p->host.id == host_id && (ring_id == 0 || p->host.ring == ring_id))
            arr_push(out, p);
    }
}

void map_area_portals_collect(
        const struct map *m, map_id area_id, map_portal_ref_arr *out)
{
    assert(m && out);
    arr_clear(out);

    size_t lvl_ix = 0, area_ix = 0;
    if (!map_lookup_entity_ix(m, area_id, map_kind_area, &lvl_ix, &area_ix))
        return;

    const struct map_level *lvl = &m->levels.v[lvl_ix];
    const struct map_area *area = &lvl->areas.v[area_ix];
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *p = &lvl->portals.v[i];
        if (map_id_kind(p->host.id) != map_kind_area_op) continue;
        for (size_t k = 0; k < area->ops.len; ++k) {
            if (area->ops.v[k].id == p->host.id) {
                arr_push(out, p);
                break;
            }
        }
    }
}

static bool map_validate_bvh_area_leaf(
        const struct map_level *lvl, bvh_node leaf, map_id id, enum map_kind kind)
{
    if (kind == map_kind_area) {
        for (size_t i = 0; i < lvl->areas.len; ++i) {
            if (lvl->areas.v[i].id == id)
                return lvl->areas.v[i].spatial_node == leaf;
        }
        return false;
    }
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        for (size_t j = 0; j < a->ops.len; ++j) {
            if (a->ops.v[j].id == id)
                return a->ops.v[j].spatial_node == leaf;
        }
    }
    return false;
}

static bool map_validate_level_areas(
        const struct map *m, const struct map_level *lvl,
        size_t lvl_ix, bool check_index,
        struct htable *wall_op_map,
        struct htable *seen_ids, struct htable *item_layers, size_t *out_ids)
{
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        if (!map_validate_entity_id(
                m, a->id, map_kind_area, lvl_ix, i, check_index, seen_ids, out_ids))
            return false;
        if (!map_area_valid(a)) return false;
        if (!bvh_valid(&lvl->spatial, a->spatial_node) ||
            bvh_val(&lvl->spatial, a->spatial_node) != a->id)
            return false;

        for (size_t j = 0; j < a->ops.len; ++j) {
            const struct map_area_op *op = &a->ops.v[j];
            if (!map_valid_id(m, op->id, map_kind_area_op)) return false;
            if (check_index) {
                struct htable_ret r = htable_get(&m->id_index, op->id);
                if (!r.ok || r.value != map_pack_area_op_ix(lvl_ix, i, j))
                    return false;
                if (out_ids) (*out_ids)++;
            }
            else {
                if (htable_get(&m->id_index, op->id).ok) return false;
                if (!htable_put(seen_ids, op->id, 1).ok) return false;
            }
            if (!map_area_op_valid(op) || !map_level_find_layer(lvl, op->layer_id))
                return false;
            if (!bvh_valid(&lvl->spatial, op->spatial_node) ||
                bvh_val(&lvl->spatial, op->spatial_node) != op->id)
                return false;
            if (!htable_put(item_layers, op->id, op->layer_id).ok) return false;
            if (op->kind == map_area_op_wall) {
                if (!htable_put(wall_op_map, op->id, ((uint64_t) i << 32) | j).ok)
                    return false;
            }
        }
    }
    return true;
}
