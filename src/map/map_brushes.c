/* map_brushes.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// brush lookup & CRUD
// -----------------------------------------------------------------------------

struct map_brush *map_brush_get(struct map *m, map_id id)
{
    return (struct map_brush *) map_brush_get_c(m, id);
}

const struct map_brush *map_brush_get_c(const struct map *m, map_id id)
{
    assert(m);
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_brush, &lvl_ix, &ent_ix))
        return nullptr;
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    assert(ent_ix < lvl->brushes.len && lvl->brushes.v[ent_ix].id == id);
    return &lvl->brushes.v[ent_ix];
}

map_id map_add_brush(struct map *m, map_id layer_id, const struct map_brush *src)
{
    assert(m);
    if (!src || !map_brush_valid(src)) return map_id_nil;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &layer_ix)) return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_brush copy = map_brush_clone(src);
    copy.id = map_new_id(m, map_kind_brush);
    copy.layer_id = layer_id;

    size_t ent_ix = lvl->brushes.len;
    arr_push(&lvl->brushes, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    return copy.id;
}

bool map_restore_brush(struct map *m, const struct map_brush *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_brush)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_brush_valid(src)) return false;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, src->layer_id, &lvl_ix, &layer_ix)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_brush copy = map_brush_clone(src);

    size_t ent_ix = lvl->brushes.len;
    arr_push(&lvl->brushes, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    return true;
}

static bool map_del_brush_entity(struct map *m, map_id id)
{
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_brush, &lvl_ix, &ent_ix))
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_brush *br = &lvl->brushes.v[ent_ix];

    size_t lyr_lvl = 0, lyr_ix = 0;
    bool ok = map_lookup_layer_ix(m, br->layer_id, &lyr_lvl, &lyr_ix);
    assert(ok && lyr_lvl == lvl_ix);
    map_layer_remove_item(&lvl->layers.v[lyr_ix], id);
    (void) htable_del(&m->id_index, id);

    map_brush_free(br);
    size_t last = lvl->brushes.len - 1;
    if (ent_ix != last) {
        lvl->brushes.v[ent_ix] = lvl->brushes.v[last];
        map_index_put(m, lvl->brushes.v[ent_ix].id, map_pack_entity_ix(lvl_ix, ent_ix));
    }
    lvl->brushes.len--;
    return true;
}

static bool map_set_brush_layer(struct map *m, map_id id, map_id new_layer_id)
{
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_brush, &lvl_ix, &ent_ix))
        return false;
    size_t dst_lvl = 0, dst_layer = 0;
    if (!map_lookup_layer_ix(m, new_layer_id, &dst_lvl, &dst_layer) || dst_lvl != lvl_ix)
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_brush *br = &lvl->brushes.v[ent_ix];
    if (br->layer_id == new_layer_id) return true;

    size_t src_lvl = 0, src_layer = 0;
    bool ok = map_lookup_layer_ix(m, br->layer_id, &src_lvl, &src_layer);
    assert(ok && src_lvl == lvl_ix);
    map_layer_remove_item(&lvl->layers.v[src_layer], id);
    arr_push(&lvl->layers.v[dst_layer].items, id);
    br->layer_id = new_layer_id;
    return true;
}
