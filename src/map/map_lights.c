/* map_lights.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// light lookup & environment
// -----------------------------------------------------------------------------

struct map_light *map_light_get(struct map *m, map_id id)
{
    return (struct map_light *) map_light_get_c(m, id);
}

const struct map_light *map_light_get_c(const struct map *m, map_id id)
{
    assert(m);
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_light, &lvl_ix, &ent_ix))
        return nullptr;
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    assert(ent_ix < lvl->lights.len && lvl->lights.v[ent_ix].id == id);
    return &lvl->lights.v[ent_ix];
}

bool map_level_set_lighting(
        struct map *m, map_id level_id, const struct map_light_env *env)
{
    assert(m);
    if (!env || !map_light_env_valid(env)) return false;
    struct map_level *lvl = map_level(m, level_id);
    if (!lvl) return false;
    lvl->lighting = *env;
    return true;
}


// -----------------------------------------------------------------------------
// light CRUD & spatial sync
// -----------------------------------------------------------------------------

map_id map_add_light(
        struct map *m, map_id level_id, const struct map_light *src)
{
    assert(m);
    if (!src || !map_light_valid(src)) return map_id_nil;

    size_t lvl_ix = 0;
    if (!map_lookup_level_ix(m, level_id, &lvl_ix)) return map_id_nil;

    struct bbox bb = map_light_bounds(src);
    if (!bbox_valid(bb)) return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_light copy = map_light_clone(src);
    copy.id = map_new_id(m, map_kind_light);
    copy.group_id = map_id_nil;
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_light_free(&copy);
        return map_id_nil;
    }

    size_t ent_ix = lvl->lights.len;
    arr_push(&lvl->lights, copy);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    m->tree_gen++;
    return copy.id;
}

bool map_restore_light(
        struct map *m, map_id level_id, const struct map_light *src)
{
    assert(m && src);
    if (!map_valid_id(m, src->id, map_kind_light)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_light_valid(src)) return false;

    size_t lvl_ix = 0;
    if (!map_lookup_level_ix(m, level_id, &lvl_ix)) return false;
    if (!map_restore_group_link_ok(m, lvl_ix, src->group_id, nullptr)) return false;

    struct bbox bb = map_light_bounds(src);
    if (!bbox_valid(bb)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_light copy = map_light_clone(src);
    copy.spatial_node = bvh_insert(&lvl->spatial, bb, copy.id);
    if (copy.spatial_node == bvh_nil) {
        map_light_free(&copy);
        return false;
    }

    size_t ent_ix = lvl->lights.len;
    arr_push(&lvl->lights, copy);
    map_index_put(m, copy.id, map_pack_entity_ix(lvl_ix, ent_ix));
    map_group_attach_restored(m, copy.group_id, copy.id);
    m->tree_gen++;
    return true;
}

static void map_light_free_raw(void *p) { map_light_free(p); }

static bool map_del_light_entity(struct map *m, map_id id)
{
    static const struct map_ent_del_desc desc = {
        .elem_size = sizeof(struct map_light),
        .off = {
            .arr = offsetof(struct map_level, lights),
            .id = offsetof(struct map_light, id),
            .group = offsetof(struct map_light, group_id),
            .spatial = offsetof(struct map_light, spatial_node),
        },
        .free_fn = map_light_free_raw,
        .has_layer = false,
    };
    return map_del_simple_entity(m, id, map_kind_light, &desc);
}

static bool map_sync_light_spatial(struct map *m, map_id id)
{
    size_t lvl_ix = 0, ent_ix = 0;
    if (!map_lookup_entity_ix(m, id, map_kind_light, &lvl_ix, &ent_ix))
        return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    struct map_light *l = &lvl->lights.v[ent_ix];
    struct bbox bb = map_light_bounds(l);
    if (!bbox_valid(bb)) return false;
    (void) bvh_update(&lvl->spatial, l->spatial_node, bb);
    map_sync_group_chain_spatial(m, l->group_id);
    return true;
}
