/* map_entities.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// indexing & internal helpers
// -----------------------------------------------------------------------------

static bool map_is_entity_kind(enum map_kind kind)
{
    return kind == map_kind_brush || kind == map_kind_path ||
        kind == map_kind_wall || kind == map_kind_portal ||
        kind == map_kind_object || kind == map_kind_group ||
        kind == map_kind_text || kind == map_kind_light ||
        kind == map_kind_area || kind == map_kind_area_op;
}

struct map_area_op_ix
{
    size_t lvl_ix;
    size_t area_ix;
    size_t op_ix;
};

static bool map_del_area_entity(struct map *m, map_id area_id);
static bool map_sync_area_spatial(struct map *m, map_id area_id);
static bool map_sync_area_op_spatial(struct map *m, map_id op_id);
static bool map_set_area_op_layer(struct map *m, map_id op_id, map_id new_layer_id);

static bool map_del_brush_entity(struct map *m, map_id id);
static bool map_set_brush_layer(struct map *m, map_id id, map_id new_layer_id);

static bool map_del_object_entity(struct map *m, map_id id);
static bool map_del_text_entity(struct map *m, map_id id);
static bool map_del_light_entity(struct map *m, map_id id);
static bool map_del_group_entity(struct map *m, map_id id);
static bool map_sync_object_spatial(struct map *m, map_id id);
static bool map_sync_text_spatial(struct map *m, map_id id);
static bool map_sync_light_spatial(struct map *m, map_id id);
static bool map_sync_group_spatial(struct map *m, map_id id);
static void map_sync_group_chain_spatial(struct map *m, map_id group_id);
static bool map_set_object_layer(struct map *m, map_id id, map_id new_layer_id);
static bool map_set_text_layer(struct map *m, map_id id, map_id new_layer_id);
static bool map_restore_group_link_ok(
        const struct map *m, size_t lvl_ix, map_id group_id,
        const struct map_portal *opt_ptl);
static void map_group_attach_restored(
        struct map *m, map_id group_id, map_id member_id);
static void map_group_detach_deleted(
        struct map *m, map_id group_id, map_id member_id);

static bool map_lookup_area_op_ix(
        const struct map *m, map_id id, struct map_area_op_ix *out)
{
    if (!id || map_id_kind(id) != map_kind_area_op) return false;
    struct htable_ret r = htable_get(&m->id_index, id);
    if (!r.ok) return false;

    size_t lvl_ix = (size_t) (r.value >> map_area_op_lvl_shift);
    size_t area_ix = (size_t) ((r.value >> map_area_op_area_shift) & map_area_op_area_mask);
    size_t op_ix = (size_t) (r.value & map_area_op_ix_mask);
    assert(lvl_ix < m->levels.len);
    assert(area_ix < m->levels.v[lvl_ix].areas.len);
    assert(op_ix < m->levels.v[lvl_ix].areas.v[area_ix].ops.len);
    assert(m->levels.v[lvl_ix].areas.v[area_ix].ops.v[op_ix].id == id);

    *out = (struct map_area_op_ix) {
        .lvl_ix = lvl_ix,
        .area_ix = area_ix,
        .op_ix = op_ix,
    };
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
    for (size_t i = 0; i < lvl->objects.len; ++i)
        map_index_put(m, lvl->objects.v[i].id, map_pack_entity_ix(lvl_ix, i));
    for (size_t i = 0; i < lvl->texts.len; ++i)
        map_index_put(m, lvl->texts.v[i].id, map_pack_entity_ix(lvl_ix, i));
    for (size_t i = 0; i < lvl->lights.len; ++i)
        map_index_put(m, lvl->lights.v[i].id, map_pack_entity_ix(lvl_ix, i));
    for (size_t i = 0; i < lvl->groups.len; ++i)
        map_index_put(m, lvl->groups.v[i].id, map_pack_entity_ix(lvl_ix, i));
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        map_index_put(m, a->id, map_pack_entity_ix(lvl_ix, i));
        for (size_t j = 0; j < a->ops.len; ++j)
            map_index_put(m, a->ops.v[j].id, map_pack_area_op_ix(lvl_ix, i, j));
    }
    for (size_t i = 0; i < lvl->brushes.len; ++i)
        map_index_put(m, lvl->brushes.v[i].id, map_pack_entity_ix(lvl_ix, i));
}

static void map_unindex_entities(struct map *m, const struct map_level *lvl)
{
    for (size_t i = 0; i < lvl->paths.len; ++i)
        (void) htable_del(&m->id_index, lvl->paths.v[i].id);
    for (size_t i = 0; i < lvl->walls.len; ++i)
        (void) htable_del(&m->id_index, lvl->walls.v[i].id);
    for (size_t i = 0; i < lvl->portals.len; ++i)
        (void) htable_del(&m->id_index, lvl->portals.v[i].id);
    for (size_t i = 0; i < lvl->objects.len; ++i)
        (void) htable_del(&m->id_index, lvl->objects.v[i].id);
    for (size_t i = 0; i < lvl->texts.len; ++i)
        (void) htable_del(&m->id_index, lvl->texts.v[i].id);
    for (size_t i = 0; i < lvl->lights.len; ++i)
        (void) htable_del(&m->id_index, lvl->lights.v[i].id);
    for (size_t i = 0; i < lvl->groups.len; ++i)
        (void) htable_del(&m->id_index, lvl->groups.v[i].id);
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        (void) htable_del(&m->id_index, a->id);
        for (size_t j = 0; j < a->ops.len; ++j)
            (void) htable_del(&m->id_index, a->ops.v[j].id);
    }
    for (size_t i = 0; i < lvl->brushes.len; ++i)
        (void) htable_del(&m->id_index, lvl->brushes.v[i].id);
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
    for (size_t i = 0; i < lvl->objects.len; ) {
        if (lvl->objects.v[i].layer_id == layer_id) {
            bool ok = map_del_entity(m, lvl->objects.v[i].id);
            assert(ok);
        }
        else {
            ++i;
        }
    }
    for (size_t i = 0; i < lvl->texts.len; ) {
        if (lvl->texts.v[i].layer_id == layer_id) {
            bool ok = map_del_entity(m, lvl->texts.v[i].id);
            assert(ok);
        }
        else {
            ++i;
        }
    }
    for (size_t i = 0; i < lvl->brushes.len; ) {
        if (lvl->brushes.v[i].layer_id == layer_id) {
            bool ok = map_del_entity(m, lvl->brushes.v[i].id);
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
        ? (size_t) (r.value >> map_area_op_lvl_shift)
        : (size_t) u64_top(r.value);
    assert(lvl_ix < m->levels.len);
    return m->levels.v[lvl_ix].id;
}

map_id map_entity_layer_id(const struct map *m, map_id id)
{
    assert(m);
    switch (map_id_kind(id))
    {
    case map_kind_brush: {
        const struct map_brush *br = map_brush_get_c(m, id);
        return br ? br->layer_id : map_id_nil;
    }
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
    case map_kind_object: {
        const struct map_object *obj = map_object_get_c(m, id);
        return obj ? obj->layer_id : map_id_nil;
    }
    case map_kind_text: {
        const struct map_text *txt = map_text_get_c(m, id);
        return txt ? txt->layer_id : map_id_nil;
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
    case map_kind_brush: {
        const struct map_brush *br = map_brush_get_c(m, id);
        return br ? &br->asset : nullptr;
    }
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
    case map_kind_object: {
        const struct map_object *obj = map_object_get_c(m, id);
        return obj ? &obj->asset : nullptr;
    }
    case map_kind_light: {
        const struct map_light *l = map_light_get_c(m, id);
        return l ? &l->cookie : nullptr;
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
    copy.group_id = map_id_nil;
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
    copy.group_id = map_id_nil;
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
    if (!map_restore_group_link_ok(m, lvl_ix, src->group_id, nullptr)) return false;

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
    map_group_attach_restored(m, copy.group_id, copy.id);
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
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    map_group_attach_restored(m, copy.group_id, copy.id);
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
    map_group_detach_deleted(m, group_id, id);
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
        map_sync_group_chain_spatial(m, ptl->group_id);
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
        map_sync_group_chain_spatial(m, ptl->group_id);
    }
    map_sync_group_chain_spatial(m, w->group_id);
    return true;
}

bool map_entity_set_layer(struct map *m, map_id id, map_id new_layer_id)
{
    assert(m);
    enum map_kind kind = map_id_kind(id);
    if (!map_is_entity_kind(kind) || kind == map_kind_area ||
        kind == map_kind_group || kind == map_kind_light)
        return false;
    if (kind == map_kind_brush) return map_set_brush_layer(m, id, new_layer_id);
    if (kind == map_kind_area_op) return map_set_area_op_layer(m, id, new_layer_id);
    if (kind == map_kind_object) return map_set_object_layer(m, id, new_layer_id);
    if (kind == map_kind_text) return map_set_text_layer(m, id, new_layer_id);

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

    if (op == map_zorder_front || op == map_zorder_back)
        return map_zorder_apply_extremum(layer, &sel, op == map_zorder_front);
    return map_zorder_apply_step(layer, &sel, op == map_zorder_forward);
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
    return true;
}
