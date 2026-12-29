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

static bool map_del_object_entity(struct map *m, map_id id);
static bool map_del_text_entity(struct map *m, map_id id);
static bool map_del_light_entity(struct map *m, map_id id);
static bool map_del_group_entity(struct map *m, map_id id);
static bool map_sync_object_spatial(struct map *m, map_id id);
static bool map_sync_text_spatial(struct map *m, map_id id);
static bool map_sync_light_spatial(struct map *m, map_id id);
static bool map_sync_group_spatial(struct map *m, map_id id);
static void map_sync_group_chain_spatial(struct map *m, map_id group_id);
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

