/* map_objects.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// object, text, & group lookup
// -----------------------------------------------------------------------------

struct map_object *map_object_get(struct map *m, map_id id)
{
    return (struct map_object *) map_object_get_c(m, id);
}

const struct map_object *map_object_get_c(const struct map *m, map_id id)
{
    assert(m);
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_object, &lvl_ix, &ent_ix))
        return nullptr;
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    assert(ent_ix < lvl->objects.len && lvl->objects.v[ent_ix].id == id);
    return &lvl->objects.v[ent_ix];
}

struct map_text *map_text_get(struct map *m, map_id id)
{
    return (struct map_text *) map_text_get_c(m, id);
}

const struct map_text *map_text_get_c(const struct map *m, map_id id)
{
    assert(m);
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_text, &lvl_ix, &ent_ix))
        return nullptr;
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    assert(ent_ix < lvl->texts.len && lvl->texts.v[ent_ix].id == id);
    return &lvl->texts.v[ent_ix];
}

struct map_group *map_group_get(struct map *m, map_id id)
{
    return (struct map_group *) map_group_get_c(m, id);
}

const struct map_group *map_group_get_c(const struct map *m, map_id id)
{
    assert(m);
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_group, &lvl_ix, &ent_ix))
        return nullptr;
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    assert(ent_ix < lvl->groups.len && lvl->groups.v[ent_ix].id == id);
    return &lvl->groups.v[ent_ix];
}


// -----------------------------------------------------------------------------
// group membership & hierarchy helpers
// -----------------------------------------------------------------------------

static map_id *map_entity_group_ptr(struct map *m, map_id id)
{
    switch (map_id_kind(id))
    {
    case map_kind_path:   { auto e = map_path_get(m, id);   return e ? &e->group_id : nullptr; }
    case map_kind_wall:   { auto e = map_wall_get(m, id);   return e ? &e->group_id : nullptr; }
    case map_kind_portal: { auto e = map_portal_get(m, id); return e ? &e->group_id : nullptr; }
    case map_kind_object: { auto e = map_object_get(m, id); return e ? &e->group_id : nullptr; }
    case map_kind_text:   { auto e = map_text_get(m, id);   return e ? &e->group_id : nullptr; }
    case map_kind_light:  { auto e = map_light_get(m, id);  return e ? &e->group_id : nullptr; }
    case map_kind_group:  { auto e = map_group_get(m, id);  return e ? &e->group_id : nullptr; }
    default:              { return nullptr; }
    }
}

static void map_group_members_erase(struct map_group *g, map_id member_id)
{
    for (size_t i = 0; i < g->members.len; ++i) {
        if (g->members.v[i] == member_id) {
            arr_erase(&g->members, i);
            return;
        }
    }
}

static void map_group_members_push_unique(struct map_group *g, map_id member_id)
{
    for (size_t i = 0; i < g->members.len; ++i) {
        if (g->members.v[i] == member_id) return;
    }
    arr_push(&g->members, member_id);
}

static void map_sync_group_chain_spatial(struct map *m, map_id group_id)
{
    for (uint32_t step = 0; group_id != map_id_nil && step < map_group_max_depth; ++step) {
        size_t lvl_ix = 0, grp_ix = 0;
        if (!map_lookup_entity_ix(m, group_id, map_kind_group, &lvl_ix, &grp_ix))
            return;
        struct map_level *lvl = &m->levels.v[lvl_ix];
        struct map_group *g = &lvl->groups.v[grp_ix];
        struct bbox bb = map_group_bounds(m, g->id);
        if (bbox_valid(bb))
            (void) bvh_update(&lvl->spatial, g->spatial_node, bb);
        group_id = g->group_id;
    }
}

static bool map_sync_group_spatial(struct map *m, map_id id)
{
    size_t lvl_ix = 0, grp_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_group, &lvl_ix, &grp_ix))
        return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_group *g = &lvl->groups.v[grp_ix];
    struct bbox bb = map_group_bounds(m, id);
    if (!bbox_valid(bb)) return false;
    (void) bvh_update(&lvl->spatial, g->spatial_node, bb);
    map_sync_group_chain_spatial(m, g->group_id);
    return true;
}

static bool map_group_hosted_portal_ok(
        const struct map *m, const struct map_portal *ptl, map_id group_id)
{
    if (!ptl || ptl->host.id == map_id_nil) return true;
    if (map_id_kind(ptl->host.id) != map_kind_wall) return false;
    const struct map_wall *host = map_wall_get_c(m, ptl->host.id);
    if (!host || host->group_id == map_id_nil) return false;
    return host->group_id == group_id
        || map_entity_in_group(m, host->id, group_id)
        || map_entity_in_group(m, group_id, host->group_id);
}

static bool map_restore_group_link_ok(
        const struct map *m, size_t lvl_ix, map_id group_id,
        const struct map_portal *opt_ptl)
{
    if (group_id == map_id_nil) return true;
    size_t g_lvl = 0, g_ix = 0;
    if (!map_lookup_entity_ix(m, group_id, map_kind_group, &g_lvl, &g_ix))
        return false;
    if (g_lvl != lvl_ix) return false;
    if (opt_ptl && !map_group_hosted_portal_ok(m, opt_ptl, group_id))
        return false;
    return true;
}

static void map_group_attach_restored(
        struct map *m, map_id group_id, map_id member_id)
{
    if (group_id == map_id_nil) return;
    struct map_group *g = map_group_get(m, group_id);
    if (!g) return;
    map_group_members_push_unique(g, member_id);
    map_sync_group_chain_spatial(m, group_id);
}

static void map_group_detach_deleted(
        struct map *m, map_id group_id, map_id member_id)
{
    if (group_id == map_id_nil) return;
    struct map_group *g = map_group_get(m, group_id);
    if (!g) return;
    map_group_members_erase(g, member_id);
    map_sync_group_chain_spatial(m, group_id);
}


// -----------------------------------------------------------------------------
// object & text CRUD
// -----------------------------------------------------------------------------

map_id map_add_object(struct map *m, map_id layer_id, const struct map_object *src)
{
    assert(m);
    if (!src || !map_object_valid(src)) return map_id_nil;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &layer_ix)) return map_id_nil;

    struct bbox bb = map_object_bounds(src);
    if (!bbox_valid(bb)) return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_object copy = map_object_clone(src);
    copy.id = map_new_id(m, map_kind_object);
    copy.layer_id = layer_id;
    copy.group_id = map_id_nil;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_object_free(&copy);
        return map_id_nil;
    }

    size_t ent_ix = lvl->objects.len;
    arr_push(&lvl->objects, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    return copy.id;
}

map_id map_add_text(struct map *m, map_id layer_id, const struct map_text *src)
{
    assert(m);
    if (!src || !map_text_valid(src)) return map_id_nil;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &layer_ix)) return map_id_nil;

    struct bbox bb = map_text_bounds(src);
    if (!bbox_valid(bb)) return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_text copy = map_text_clone(src);
    copy.id = map_new_id(m, map_kind_text);
    copy.layer_id = layer_id;
    copy.group_id = map_id_nil;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_text_free(&copy);
        return map_id_nil;
    }

    size_t ent_ix = lvl->texts.len;
    arr_push(&lvl->texts, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    return copy.id;
}

bool map_restore_object(struct map *m, const struct map_object *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_object)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_object_valid(src)) return false;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, src->layer_id, &lvl_ix, &layer_ix)) return false;
    if (!map_restore_group_link_ok(m, lvl_ix, src->group_id, nullptr)) return false;

    struct bbox bb = map_object_bounds(src);
    if (!bbox_valid(bb)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_object copy = map_object_clone(src);
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_object_free(&copy);
        return false;
    }

    size_t ent_ix = lvl->objects.len;
    arr_push(&lvl->objects, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    map_group_attach_restored(m, copy.group_id, copy.id);
    return true;
}

bool map_restore_text(struct map *m, const struct map_text *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_text)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_text_valid(src)) return false;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, src->layer_id, &lvl_ix, &layer_ix)) return false;
    if (!map_restore_group_link_ok(m, lvl_ix, src->group_id, nullptr)) return false;

    struct bbox bb = map_text_bounds(src);
    if (!bbox_valid(bb)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_text copy = map_text_clone(src);
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_text_free(&copy);
        return false;
    }

    size_t ent_ix = lvl->texts.len;
    arr_push(&lvl->texts, copy);
    arr_push(&lvl->layers.v[layer_ix].items, copy.id);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    map_group_attach_restored(m, copy.group_id, copy.id);
    return true;
}

static bool map_del_object_entity(struct map *m, map_id id)
{
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_object, &lvl_ix, &ent_ix))
        return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_object *o = &lvl->objects.v[ent_ix];
    map_id layer_id = o->layer_id;
    map_id group_id = o->group_id;

    if (bvh_valid(&lvl->spatial, o->spatial_node))
        bvh_remove(&lvl->spatial, o->spatial_node);

    size_t lyr_lvl = 0, lyr_ix = 0;
    bool ok = map_lookup_layer_ix(m, layer_id, &lyr_lvl, &lyr_ix);
    assert(ok && lyr_lvl == lvl_ix);
    map_layer_remove_item(&lvl->layers.v[lyr_ix], id);
    (void) htable_del(&m->id_index, id);

    map_object_free(o);
    size_t last = lvl->objects.len - 1;
    if (ent_ix != last) {
        lvl->objects.v[ent_ix] = lvl->objects.v[last];
        map_index_put(m, lvl->objects.v[ent_ix].id, map_pack_entity_ix(lvl_ix, ent_ix));
    }
    lvl->objects.len--;
    map_group_detach_deleted(m, group_id, id);
    return true;
}

static bool map_del_text_entity(struct map *m, map_id id)
{
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_text, &lvl_ix, &ent_ix))
        return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_text *t = &lvl->texts.v[ent_ix];
    map_id layer_id = t->layer_id;
    map_id group_id = t->group_id;

    if (bvh_valid(&lvl->spatial, t->spatial_node))
        bvh_remove(&lvl->spatial, t->spatial_node);

    size_t lyr_lvl = 0, lyr_ix = 0;
    bool ok = map_lookup_layer_ix(m, layer_id, &lyr_lvl, &lyr_ix);
    assert(ok && lyr_lvl == lvl_ix);
    map_layer_remove_item(&lvl->layers.v[lyr_ix], id);
    (void) htable_del(&m->id_index, id);

    map_text_free(t);
    size_t last = lvl->texts.len - 1;
    if (ent_ix != last) {
        lvl->texts.v[ent_ix] = lvl->texts.v[last];
        map_index_put(m, lvl->texts.v[ent_ix].id, map_pack_entity_ix(lvl_ix, ent_ix));
    }
    lvl->texts.len--;
    map_group_detach_deleted(m, group_id, id);
    return true;
}

static bool map_del_group_entity(struct map *m, map_id id)
{
    size_t lvl_ix = 0, grp_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_group, &lvl_ix, &grp_ix))
        return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_group *g = &lvl->groups.v[grp_ix];
    if (g->members.len > 0) return false;

    map_id parent_id = g->group_id;
    if (bvh_valid(&lvl->spatial, g->spatial_node))
        bvh_remove(&lvl->spatial, g->spatial_node);
    (void) htable_del(&m->id_index, id);

    map_group_free(g);
    size_t last = lvl->groups.len - 1;
    if (grp_ix != last) {
        lvl->groups.v[grp_ix] = lvl->groups.v[last];
        map_index_put(m, lvl->groups.v[grp_ix].id, map_pack_entity_ix(lvl_ix, grp_ix));
    }
    lvl->groups.len--;
    map_group_detach_deleted(m, parent_id, id);
    return true;
}

static bool map_sync_object_spatial(struct map *m, map_id id)
{
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_object, &lvl_ix, &ent_ix))
        return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_object *o = &lvl->objects.v[ent_ix];
    struct bbox bb = map_object_bounds(o);
    if (!bbox_valid(bb)) return false;
    (void) bvh_update(&lvl->spatial, o->spatial_node, bb);
    map_sync_group_chain_spatial(m, o->group_id);
    return true;
}

static bool map_sync_text_spatial(struct map *m, map_id id)
{
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_text, &lvl_ix, &ent_ix))
        return false;
    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_text *t = &lvl->texts.v[ent_ix];
    struct bbox bb = map_text_bounds(t);
    if (!bbox_valid(bb)) return false;
    (void) bvh_update(&lvl->spatial, t->spatial_node, bb);
    map_sync_group_chain_spatial(m, t->group_id);
    return true;
}

static bool map_set_object_layer(struct map *m, map_id id, map_id new_layer_id)
{
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_object, &lvl_ix, &ent_ix))
        return false;
    size_t dst_lvl = 0, dst_layer = 0;
    if (!map_lookup_layer_ix(m, new_layer_id, &dst_lvl, &dst_layer) || dst_lvl != lvl_ix)
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_object *o = &lvl->objects.v[ent_ix];
    if (o->layer_id == new_layer_id) return true;

    size_t src_lvl = 0, src_layer = 0;
    bool ok = map_lookup_layer_ix(m, o->layer_id, &src_lvl, &src_layer);
    assert(ok && src_lvl == lvl_ix);
    map_layer_remove_item(&lvl->layers.v[src_layer], id);
    arr_push(&lvl->layers.v[dst_layer].items, id);
    o->layer_id = new_layer_id;
    return true;
}

static bool map_set_text_layer(struct map *m, map_id id, map_id new_layer_id)
{
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_text, &lvl_ix, &ent_ix))
        return false;
    size_t dst_lvl = 0, dst_layer = 0;
    if (!map_lookup_layer_ix(m, new_layer_id, &dst_lvl, &dst_layer) || dst_lvl != lvl_ix)
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_text *t = &lvl->texts.v[ent_ix];
    if (t->layer_id == new_layer_id) return true;

    size_t src_lvl = 0, src_layer = 0;
    bool ok = map_lookup_layer_ix(m, t->layer_id, &src_lvl, &src_layer);
    assert(ok && src_lvl == lvl_ix);
    map_layer_remove_item(&lvl->layers.v[src_layer], id);
    arr_push(&lvl->layers.v[dst_layer].items, id);
    t->layer_id = new_layer_id;
    return true;
}

