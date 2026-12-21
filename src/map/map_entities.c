/* map_entities.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// indexing & internal helpers
// -----------------------------------------------------------------------------

static uint64_t map_pack_entity_ix(size_t lvl_ix, size_t ent_ix)
{
    return ((uint64_t) lvl_ix << 32) | (uint64_t) ent_ix;
}

static bool map_is_entity_kind(enum map_kind kind)
{
    return kind == map_kind_path || kind == map_kind_wall ||
        kind == map_kind_portal || kind == map_kind_area ||
        kind == map_kind_area_op;
}

static bool map_del_area_entity(struct map *m, map_id area_id);
static bool map_sync_area_spatial(struct map *m, map_id area_id);
static bool map_sync_area_op_spatial(struct map *m, map_id op_id);
static bool map_set_area_op_layer(struct map *m, map_id op_id, map_id new_layer_id);
static bool map_validate_bvh_area_leaf(
        const struct map_level *lvl, bvh_node leaf, map_id id, enum map_kind kind);
static bool map_validate_level_areas(
        const struct map *m, const struct map_level *lvl,
        size_t lvl_ix, bool check_index,
        struct htable *wall_op_map,
        struct htable *seen_ids, struct htable *item_layers, size_t *out_ids);

static bool map_lookup_area_op_ix(
        const struct map *m, map_id id,
        size_t *out_lvl_ix, size_t *out_area_ix, size_t *out_op_ix)
{
    if (!id || map_id_kind(id) != map_kind_area_op) return false;
    struct htable_ret r = htable_get(&m->id_index, id);
    if (!r.ok) return false;

    size_t lvl_ix = (size_t) (r.value >> 52);
    size_t area_ix = (size_t) ((r.value >> 20) & 0xFFFFFFFFULL);
    size_t op_ix = (size_t) (r.value & ((1ULL << 20) - 1ULL));
    assert(lvl_ix < m->levels.len);
    assert(area_ix < m->levels.v[lvl_ix].areas.len);
    assert(op_ix < m->levels.v[lvl_ix].areas.v[area_ix].ops.len);
    assert(m->levels.v[lvl_ix].areas.v[area_ix].ops.v[op_ix].id == id);

    *out_lvl_ix = lvl_ix;
    *out_area_ix = area_ix;
    *out_op_ix = op_ix;
    return true;
}

static bool map_lookup_entity_ix(
        const struct map *m, map_id id, enum map_kind want_kind,
        size_t *out_lvl_ix, size_t *out_ent_ix)
{
    if (!id || map_id_kind(id) != want_kind) return false;
    struct htable_ret r = htable_get(&m->id_index, id);
    if (!r.ok) return false;

    size_t lvl_ix = (size_t) u64_top(r.value);
    size_t ent_ix = (size_t) u64_bot(r.value);
    assert(lvl_ix < m->levels.len);

    *out_lvl_ix = lvl_ix;
    *out_ent_ix = ent_ix;
    return true;
}

static void map_reindex_entities(struct map *m, size_t lvl_ix)
{
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    for (size_t i = 0; i < lvl->paths.len; ++i)
        map_index_put(m, lvl->paths.v[i].id, map_pack_entity_ix(lvl_ix, i));
    for (size_t i = 0; i < lvl->walls.len; ++i)
        map_index_put(m, lvl->walls.v[i].id, map_pack_entity_ix(lvl_ix, i));
    for (size_t i = 0; i < lvl->portals.len; ++i)
        map_index_put(m, lvl->portals.v[i].id, map_pack_entity_ix(lvl_ix, i));
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        map_index_put(m, a->id, map_pack_entity_ix(lvl_ix, i));
        for (size_t j = 0; j < a->ops.len; ++j)
            map_index_put(m, a->ops.v[j].id, map_pack_area_op_ix(lvl_ix, i, j));
    }
}

static void map_unindex_entities(struct map *m, const struct map_level *lvl)
{
    for (size_t i = 0; i < lvl->paths.len; ++i)
        (void) htable_del(&m->id_index, lvl->paths.v[i].id);
    for (size_t i = 0; i < lvl->walls.len; ++i)
        (void) htable_del(&m->id_index, lvl->walls.v[i].id);
    for (size_t i = 0; i < lvl->portals.len; ++i)
        (void) htable_del(&m->id_index, lvl->portals.v[i].id);
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        (void) htable_del(&m->id_index, a->id);
        for (size_t j = 0; j < a->ops.len; ++j)
            (void) htable_del(&m->id_index, a->ops.v[j].id);
    }
}

static void map_layer_remove_item(struct map_layer *layer, map_id id)
{
    for (size_t i = 0; i < layer->items.len; ++i) {
        if (layer->items.v[i] == id) {
            arr_erase(&layer->items, i);
            return;
        }
    }
    assert(false);
}

static void map_del_layer_entities(struct map *m, struct map_level *lvl, map_id layer_id)
{
    for (size_t i = 0; i < lvl->portals.len; ) {
        if (lvl->portals.v[i].layer_id == layer_id) {
            bool ok = map_del_entity(m, lvl->portals.v[i].id);
            assert(ok);
        }
        else {
            ++i;
        }
    }
    for (size_t i = 0; i < lvl->walls.len; ) {
        if (lvl->walls.v[i].layer_id == layer_id) {
            bool ok = map_del_entity(m, lvl->walls.v[i].id);
            assert(ok);
        }
        else {
            ++i;
        }
    }
    for (size_t i = 0; i < lvl->paths.len; ) {
        if (lvl->paths.v[i].layer_id == layer_id) {
            bool ok = map_del_entity(m, lvl->paths.v[i].id);
            assert(ok);
        }
        else {
            ++i;
        }
    }
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        struct map_area *a = &lvl->areas.v[i];
        for (size_t j = 0; j < a->ops.len; ) {
            if (a->ops.v[j].layer_id == layer_id) {
                bool ok = map_del_area_op(m, a->ops.v[j].id);
                assert(ok);
            }
            else {
                ++j;
            }
        }
    }
}


// -----------------------------------------------------------------------------
// lookup & queries
// -----------------------------------------------------------------------------

enum map_kind map_entity_kind(const struct map *m, map_id id)
{
    assert(m);
    enum map_kind kind = map_id_kind(id);
    if (!map_is_entity_kind(kind)) return map_kind_nil;
    return htable_get(&m->id_index, id).ok ? kind : map_kind_nil;
}

bool map_entity_valid(const struct map *m, map_id id)
{
    return map_entity_kind(m, id) != map_kind_nil;
}

map_id map_entity_level_id(const struct map *m, map_id id)
{
    assert(m);
    if (!id) return map_id_nil;
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_level) return map_level_c(m, id) ? id : map_id_nil;
    if (kind == map_kind_layer) {
        const struct map_level *lvl = nullptr;
        return map_layer_c(m, id, &lvl) ? lvl->id : map_id_nil;
    }
    if (!map_is_entity_kind(kind)) return map_id_nil;

    struct htable_ret r = htable_get(&m->id_index, id);
    if (!r.ok) return map_id_nil;
    size_t lvl_ix = (kind == map_kind_area_op)
        ? (size_t) (r.value >> 52)
        : (size_t) u64_top(r.value);
    assert(lvl_ix < m->levels.len);
    return m->levels.v[lvl_ix].id;
}

map_id map_entity_layer_id(const struct map *m, map_id id)
{
    assert(m);
    switch (map_id_kind(id))
    {
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(m, id);
        return p ? p->layer_id : map_id_nil;
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(m, id);
        return w ? w->layer_id : map_id_nil;
    }
    case map_kind_portal: {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        return ptl ? ptl->layer_id : map_id_nil;
    }
    case map_kind_area_op: {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        return op ? op->layer_id : map_id_nil;
    }
    default: { return map_id_nil; }
    }
}

struct map_path *map_path_get(struct map *m, map_id id)
{
    return (struct map_path *) map_path_get_c(m, id);
}

const struct map_path *map_path_get_c(const struct map *m, map_id id)
{
    assert(m);
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_path, &lvl_ix, &ent_ix))
        return nullptr;
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    assert(ent_ix < lvl->paths.len && lvl->paths.v[ent_ix].id == id);
    return &lvl->paths.v[ent_ix];
}

struct map_wall *map_wall_get(struct map *m, map_id id)
{
    return (struct map_wall *) map_wall_get_c(m, id);
}

const struct map_wall *map_wall_get_c(const struct map *m, map_id id)
{
    assert(m);
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_wall, &lvl_ix, &ent_ix))
        return nullptr;
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    assert(ent_ix < lvl->walls.len && lvl->walls.v[ent_ix].id == id);
    return &lvl->walls.v[ent_ix];
}

struct map_portal *map_portal_get(struct map *m, map_id id)
{
    return (struct map_portal *) map_portal_get_c(m, id);
}

const struct map_portal *map_portal_get_c(const struct map *m, map_id id)
{
    assert(m);
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_portal, &lvl_ix, &ent_ix))
        return nullptr;
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    assert(ent_ix < lvl->portals.len && lvl->portals.v[ent_ix].id == id);
    return &lvl->portals.v[ent_ix];
}

struct map_curve *map_entity_curve(struct map *m, map_id id)
{
    return (struct map_curve *) map_entity_curve_c(m, id);
}

const struct map_curve *map_entity_curve_c(const struct map *m, map_id id)
{
    if (!m || !id) return nullptr;
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_path) {
        const struct map_path *p = map_path_get_c(m, id);
        return p ? &p->curve : nullptr;
    }
    if (kind == map_kind_wall) {
        const struct map_wall *w = map_wall_get_c(m, id);
        return w ? &w->curve : nullptr;
    }
    return nullptr;
}

bool map_entity_curve_bounds_ok(
        const struct map *m, map_id id, const struct map_curve *curve)
{
    if (!m || !id || !map_curve_valid(curve)) return false;
    double pad = 0.0;
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_path) {
        const struct map_path *p = map_path_get_c(m, id);
        if (!p) return false;
        pad = 0.5 * map_path_width(p) * map_join_miter_pad(p->style.join, p->style.miter_limit);
    }
    else if (kind == map_kind_wall) {
        const struct map_wall *w = map_wall_get_c(m, id);
        if (!w) return false;
        pad = 0.5 * map_wall_thickness(w) * map_join_miter_pad(w->style.join, w->style.miter_limit);
    }
    else {
        return false;
    }
    return bbox_valid(map_curve_bounds(curve, pad));
}

const struct map_asset_ref *map_entity_asset_c(const struct map *m, map_id id)
{
    if (!m || !id) return nullptr;
    switch (map_id_kind(id))
    {
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(m, id);
        return p ? &p->style.asset : nullptr;
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(m, id);
        return w ? &w->style.asset : nullptr;
    }
    case map_kind_portal: {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        return ptl ? &ptl->asset : nullptr;
    }
    case map_kind_area_op: {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        if (!op) return nullptr;
        if (op->kind == map_area_op_floor) return &op->floor.asset;
        if (op->kind == map_area_op_wall) return &op->wall.asset;
        if (op->kind == map_area_op_path) return &op->path.asset;
        if (op->kind == map_area_op_scatter && op->scatter.palette.len > 0)
            return &op->scatter.palette.v[0].asset;
        return nullptr;
    }
    default: { return nullptr; }
    }
}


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
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_path_free(&copy);
        return map_id_nil;
    }

    size_t ent_ix = lvl->paths.len;
    arr_push(&lvl->paths, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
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
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_wall_free(&copy);
        return map_id_nil;
    }

    size_t ent_ix = lvl->walls.len;
    arr_push(&lvl->walls, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    return copy.id;
}

static bool map_resolve_portal_host(
        const struct map *m, const struct map_portal *ptl,
        struct map_wall *out_tmp, const struct map_wall **out_host)
{
    *out_host = nullptr;
    if (ptl->host.id == map_id_nil) return true;

    enum map_kind hk = map_id_kind(ptl->host.id);
    if (hk == map_kind_wall) {
        const struct map_wall *w = map_wall_get_c(m, ptl->host.id);
        if (!w || ptl->host.seg_ix >= map_curve_seg_count(&w->curve)) return false;
        *out_host = w;
        return true;
    }
    if (hk == map_kind_area_op) {
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(m, ptl->host.id, &area);
        if (!op || op->kind != map_area_op_wall) return false;
        const struct map_area_ring *ring = map_area_ring_find_c(area, ptl->host.ring);
        if (!ring || ptl->host.seg_ix >= map_curve_seg_count(&ring->curve)) return false;
        *out_tmp = (struct map_wall) {
            .id = op->id,
            .layer_id = op->layer_id,
            .curve = ring->curve,
            .style = op->wall,
        };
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
    if (!map_resolve_portal_host(m, src, &host_tmp, &host)) return map_id_nil;

    map_id eff_layer = host ? host->layer_id : layer_id;
    if (!map_lookup_layer_ix(m, eff_layer, &lvl_ix, &layer_ix)) return map_id_nil;

    struct bbox bb = map_portal_bounds(src, host);
    if (!bbox_valid(bb)) return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_portal copy = map_portal_clone(src);
    copy.id = map_new_id(m, map_kind_portal);
    copy.layer_id = eff_layer;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_portal_free(&copy);
        return map_id_nil;
    }

    size_t ent_ix = lvl->portals.len;
    arr_push(&lvl->portals, copy);
    if (host == nullptr)
        arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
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

    struct bbox bb = map_path_bounds(src);
    if (!bbox_valid(bb)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_path copy = map_path_clone(src);
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_path_free(&copy);
        return false;
    }

    size_t ent_ix = lvl->paths.len;
    arr_push(&lvl->paths, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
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

    struct bbox bb = map_wall_bounds(src);
    if (!bbox_valid(bb)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_wall copy = map_wall_clone(src);
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_wall_free(&copy);
        return false;
    }

    size_t ent_ix = lvl->walls.len;
    arr_push(&lvl->walls, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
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
    if (!map_resolve_portal_host(m, src, &host_tmp, &host)) return false;
    if (host && src->layer_id != host->layer_id) return false;
    if (!map_lookup_layer_ix(m, src->layer_id, &lvl_ix, &layer_ix)) return false;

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
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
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
    if (kind == map_kind_area) return map_del_area_entity(m, id);
    if (kind == map_kind_area_op) return map_del_area_op(m, id);

    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, kind, &lvl_ix, &ent_ix)) return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];

    map_id layer_id = map_id_nil;
    bvh_node node = bvh_nil;
    bool in_items = true;

    if (kind == map_kind_path) {
        layer_id = lvl->paths.v[ent_ix].layer_id;
        node = lvl->paths.v[ent_ix].spatial_node;
    }
    else if (kind == map_kind_wall) {
        if (map_wall_has_portals(lvl, id)) return false;
        layer_id = lvl->walls.v[ent_ix].layer_id;
        node = lvl->walls.v[ent_ix].spatial_node;
    }
    else {
        layer_id = lvl->portals.v[ent_ix].layer_id;
        node = lvl->portals.v[ent_ix].spatial_node;
        in_items = (lvl->portals.v[ent_ix].host.id == map_id_nil);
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
    }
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
    if (kind == map_kind_area) return map_sync_area_spatial(m, id);
    if (kind == map_kind_area_op) return map_sync_area_op_spatial(m, id);

    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, kind, &lvl_ix, &ent_ix)) return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];

    if (kind == map_kind_path) {
        struct map_path *p = &lvl->paths.v[ent_ix];
        struct bbox bb = map_path_bounds(p);
        if (!bbox_valid(bb)) return false;
        (void) bvh_update(&lvl->spatial, p->spatial_node, bb);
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
        return true;
    }

    struct map_wall *w = &lvl->walls.v[ent_ix];
    struct bbox bb = map_wall_bounds(w);
    if (!bbox_valid(bb)) return false;
    (void) bvh_update(&lvl->spatial, w->spatial_node, bb);

    for (size_t i = 0; i < lvl->portals.len; ++i) {
        struct map_portal *ptl = &lvl->portals.v[i];
        if (ptl->host.id != id) continue;
        struct bbox pbb = map_portal_bounds(ptl, w);
        if (bbox_valid(pbb))
            (void) bvh_update(&lvl->spatial, ptl->spatial_node, pbb);
    }
    return true;
}

bool map_entity_set_layer(struct map *m, map_id id, map_id new_layer_id)
{
    assert(m);
    enum map_kind kind = map_id_kind(id);
    if (!map_is_entity_kind(kind) || kind == map_kind_area) return false;
    if (kind == map_kind_area_op) return map_set_area_op_layer(m, id, new_layer_id);

    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, kind, &lvl_ix, &ent_ix)) return false;

    size_t dst_lvl_ix = 0, dst_layer_ix = 0;
    if (!map_lookup_layer_ix(m, new_layer_id, &dst_lvl_ix, &dst_layer_ix)) return false;
    if (dst_lvl_ix != lvl_ix) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    map_id old_layer_id = map_id_nil;
    if (kind == map_kind_path) {
        old_layer_id = lvl->paths.v[ent_ix].layer_id;
    }
    else if (kind == map_kind_wall) {
        old_layer_id = lvl->walls.v[ent_ix].layer_id;
    }
    else {
        if (lvl->portals.v[ent_ix].host.id != map_id_nil) return false;
        old_layer_id = lvl->portals.v[ent_ix].layer_id;
    }

    if (old_layer_id == new_layer_id) return true;

    size_t src_lvl_ix = 0, src_layer_ix = 0;
    bool ok = map_lookup_layer_ix(m, old_layer_id, &src_lvl_ix, &src_layer_ix);
    assert(ok && src_lvl_ix == lvl_ix);

    map_layer_remove_item(&lvl->layers.v[src_layer_ix], id);
    arr_push(&lvl->layers.v[dst_layer_ix].items, id);

    if (kind == map_kind_path) {
        lvl->paths.v[ent_ix].layer_id = new_layer_id;
    }
    else if (kind == map_kind_portal) {
        lvl->portals.v[ent_ix].layer_id = new_layer_id;
    }
    else {
        lvl->walls.v[ent_ix].layer_id = new_layer_id;
        for (size_t i = 0; i < lvl->portals.len; ++i) {
            if (lvl->portals.v[i].host.id == id)
                lvl->portals.v[i].layer_id = new_layer_id;
        }
    }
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
                    area, nullptr, op, l->shadow_h, anchored.v, anchored.len, tol, out);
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
// validation
// -----------------------------------------------------------------------------

static bool map_validate_entity_id(
        const struct map *m, map_id id, enum map_kind kind,
        size_t lvl_ix, size_t ent_ix, bool check_index,
        struct htable *seen_ids, size_t *out_ids)
{
    if (!map_valid_id(m, id, kind)) return false;
    if (check_index) {
        struct htable_ret r = htable_get(&m->id_index, id);
        if (!r.ok || r.value != map_pack_entity_ix(lvl_ix, ent_ix)) return false;
        if (out_ids) (*out_ids)++;
        return true;
    }
    if (htable_get(&m->id_index, id).ok) return false;
    return htable_put(seen_ids, id, 1).ok;
}

static bool map_validate_bvh_leaf_entity(
        const struct map_level *lvl, bvh_node leaf, map_id id)
{
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_path) {
        for (size_t i = 0; i < lvl->paths.len; ++i) {
            if (lvl->paths.v[i].id == id)
                return lvl->paths.v[i].spatial_node == leaf;
        }
        return false;
    }
    if (kind == map_kind_wall) {
        for (size_t i = 0; i < lvl->walls.len; ++i) {
            if (lvl->walls.v[i].id == id)
                return lvl->walls.v[i].spatial_node == leaf;
        }
        return false;
    }
    if (kind == map_kind_portal) {
        for (size_t i = 0; i < lvl->portals.len; ++i) {
            if (lvl->portals.v[i].id == id)
                return lvl->portals.v[i].spatial_node == leaf;
        }
        return false;
    }
    if (kind == map_kind_area || kind == map_kind_area_op)
        return map_validate_bvh_area_leaf(lvl, leaf, id, kind);
    return true;
}

static bool map_validate_level_bvh_leaves(const struct map_level *lvl)
{
    for (size_t s = 1; s < lvl->spatial.pool.len; ++s) {
        const struct bvh_node_data *nd = &lvl->spatial.pool.v[s];
        if (nd->height != 0) continue;
        if (!map_validate_bvh_leaf_entity(lvl, (bvh_node) s, (map_id) nd->val))
            return false;
    }
    return true;
}

static bool map_validate_layer_items(
        const struct map_level *lvl, const struct htable *item_layers)
{
    locus_cleanup(htable_free) struct htable items_seen = {0};
    for (size_t j = 0; j < lvl->layers.len; ++j) {
        const struct map_layer *l = &lvl->layers.v[j];
        for (size_t k = 0; k < l->items.len; ++k) {
            map_id id = l->items.v[k];
            if (!id) return false;
            struct htable_ret ir = htable_get(item_layers, id);
            if (!ir.ok || ir.value != l->id) return false;
            if (!htable_put(&items_seen, id, 1).ok) return false;
        }
    }
    return items_seen.len == item_layers->len;
}

static bool map_validate_level_portals(
        const struct map *m, const struct map_level *lvl,
        size_t lvl_ix, bool check_index,
        const struct htable *wall_map,
        const struct htable *wall_op_map,
        struct htable *seen_ids, struct htable *item_layers, size_t *out_ids)
{
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *ptl = &lvl->portals.v[i];
        if (!map_validate_entity_id(
                m, ptl->id, map_kind_portal, lvl_ix, i, check_index, seen_ids, out_ids))
            return false;
        if (!map_portal_valid(ptl)) return false;
        if (!bvh_valid(&lvl->spatial, ptl->spatial_node) ||
            bvh_val(&lvl->spatial, ptl->spatial_node) != ptl->id)
            return false;

        if (ptl->host.id == map_id_nil) {
            if (!map_level_find_layer(lvl, ptl->layer_id)) return false;
            if (!htable_put(item_layers, ptl->id, ptl->layer_id).ok) return false;
            continue;
        }

        enum map_kind hk = map_id_kind(ptl->host.id);
        if (hk == map_kind_wall) {
            struct htable_ret wr = htable_get(wall_map, ptl->host.id);
            if (!wr.ok) return false;
            const struct map_wall *host = &lvl->walls.v[wr.value];
            if (ptl->layer_id != host->layer_id) return false;
            if (ptl->host.seg_ix >= map_curve_seg_count(&host->curve)) return false;
        }
        else if (hk == map_kind_area_op) {
            struct htable_ret wr = htable_get(wall_op_map, ptl->host.id);
            if (!wr.ok) return false;
            size_t area_ix = (size_t) u64_top(wr.value);
            size_t op_ix = (size_t) u64_bot(wr.value);
            const struct map_area *area = &lvl->areas.v[area_ix];
            const struct map_area_op *op = &area->ops.v[op_ix];
            if (ptl->layer_id != op->layer_id) return false;
            const struct map_area_ring *ring = map_area_ring_find_c(area, ptl->host.ring);
            if (!ring || ptl->host.seg_ix >= map_curve_seg_count(&ring->curve)) return false;
        }
        else {
            return false;
        }
    }
    return true;
}

static bool map_validate_level_entities(
        const struct map *m, const struct map_level *lvl,
        size_t lvl_ix, bool check_index, size_t *out_ids)
{
    if (!lvl->paths.len && !lvl->walls.len && !lvl->portals.len && !lvl->areas.len) {
        for (size_t j = 0; j < lvl->layers.len; ++j) {
            if (lvl->layers.v[j].items.len) return false;
        }
        return map_validate_level_bvh_leaves(lvl);
    }

    locus_cleanup(htable_free) struct htable seen_ids = {0};
    locus_cleanup(htable_free) struct htable wall_map = {0};
    locus_cleanup(htable_free) struct htable wall_op_map = {0};
    locus_cleanup(htable_free) struct htable item_layers = {0};

    if (!check_index) {
        if (!htable_put(&seen_ids, lvl->id, 1).ok) return false;
        for (size_t j = 0; j < lvl->layers.len; ++j) {
            if (!htable_put(&seen_ids, lvl->layers.v[j].id, 1).ok) return false;
        }
    }

    for (size_t i = 0; i < lvl->paths.len; ++i) {
        const struct map_path *p = &lvl->paths.v[i];
        if (!map_validate_entity_id(
                m, p->id, map_kind_path, lvl_ix, i, check_index, &seen_ids, out_ids))
            return false;
        if (!map_path_valid(p) || !map_level_find_layer(lvl, p->layer_id)) return false;
        if (!bvh_valid(&lvl->spatial, p->spatial_node) ||
            bvh_val(&lvl->spatial, p->spatial_node) != p->id)
            return false;
        if (!htable_put(&item_layers, p->id, p->layer_id).ok) return false;
    }

    for (size_t i = 0; i < lvl->walls.len; ++i) {
        const struct map_wall *w = &lvl->walls.v[i];
        if (!map_validate_entity_id(
                m, w->id, map_kind_wall, lvl_ix, i, check_index, &seen_ids, out_ids))
            return false;
        if (!map_wall_valid(w) || !map_level_find_layer(lvl, w->layer_id)) return false;
        if (!bvh_valid(&lvl->spatial, w->spatial_node) ||
            bvh_val(&lvl->spatial, w->spatial_node) != w->id)
            return false;
        if (!htable_put(&wall_map, w->id, i).ok) return false;
        if (!htable_put(&item_layers, w->id, w->layer_id).ok) return false;
    }

    if (!map_validate_level_areas(
            m, lvl, lvl_ix, check_index, &wall_op_map, &seen_ids, &item_layers, out_ids))
        return false;
    if (!map_validate_level_portals(
            m, lvl, lvl_ix, check_index, &wall_map, &wall_op_map,
            &seen_ids, &item_layers, out_ids))
        return false;
    if (!map_validate_layer_items(lvl, &item_layers)) return false;
    return map_validate_level_bvh_leaves(lvl);
}
