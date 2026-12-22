/* map_validate.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// validation context & helpers
// -----------------------------------------------------------------------------

struct map_validate_ctx
{
    const struct map *m;
    const struct map_level *lvl;
    size_t lvl_ix;
    bool check_index;
    struct htable seen_ids;
    struct { struct htable wall, wall_op; } hosts;
    struct htable item_layers;
    size_t *out_ids;
};

static void map_validate_ctx_free(struct map_validate_ctx *ctx)
{
    htable_free(&ctx->seen_ids);
    htable_free(&ctx->hosts.wall);
    htable_free(&ctx->hosts.wall_op);
    htable_free(&ctx->item_layers);
}

static bool map_validate_entity_id(
        struct map_validate_ctx *ctx, map_id id, enum map_kind kind, size_t ent_ix)
{
    if (!map_valid_id(ctx->m, id, kind)) return false;
    if (ctx->check_index) {
        struct htable_ret r = htable_get(&ctx->m->id_index, id);
        if (!r.ok || r.value != map_pack_entity_ix(ctx->lvl_ix, ent_ix))
            return false;
        if (ctx->out_ids) (*ctx->out_ids)++;
        return true;
    }
    if (htable_get(&ctx->m->id_index, id).ok) return false;
    return htable_put(&ctx->seen_ids, id, 1).ok;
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

static bool map_validate_layer_items(struct map_validate_ctx *ctx)
{
    locus_cleanup(htable_free) struct htable items_seen = {0};
    for (size_t j = 0; j < ctx->lvl->layers.len; ++j) {
        const struct map_layer *l = &ctx->lvl->layers.v[j];
        for (size_t k = 0; k < l->items.len; ++k) {
            map_id id = l->items.v[k];
            if (!id) return false;
            struct htable_ret ir = htable_get(&ctx->item_layers, id);
            if (!ir.ok || ir.value != l->id) return false;
            if (!htable_put(&items_seen, id, 1).ok) return false;
        }
    }
    return items_seen.len == ctx->item_layers.len;
}

static bool map_validate_level_areas(struct map_validate_ctx *ctx)
{
    const struct map *m = ctx->m;
    const struct map_level *lvl = ctx->lvl;

    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        if (!map_validate_entity_id(ctx, a->id, map_kind_area, i))
            return false;
        if (!map_area_valid(a)) return false;
        if (!bvh_valid(&lvl->spatial, a->spatial_node) ||
            bvh_val(&lvl->spatial, a->spatial_node) != a->id)
            return false;

        for (size_t j = 0; j < a->ops.len; ++j) {
            const struct map_area_op *op = &a->ops.v[j];
            if (!map_valid_id(m, op->id, map_kind_area_op)) return false;
            if (ctx->check_index) {
                if (i > map_area_op_area_mask || j > map_area_op_ix_mask)
                    return false;
                struct htable_ret r = htable_get(&m->id_index, op->id);
                if (!r.ok || r.value != map_pack_area_op_ix(ctx->lvl_ix, i, j))
                    return false;
                if (ctx->out_ids) (*ctx->out_ids)++;
            }
            else {
                if (htable_get(&m->id_index, op->id).ok) return false;
                if (!htable_put(&ctx->seen_ids, op->id, 1).ok) return false;
            }
            if (!map_area_op_valid(op) || !map_level_find_layer(lvl, op->layer_id))
                return false;
            if (!bvh_valid(&lvl->spatial, op->spatial_node) ||
                bvh_val(&lvl->spatial, op->spatial_node) != op->id)
                return false;
            if (!htable_put(&ctx->item_layers, op->id, op->layer_id).ok) return false;
            if (op->kind == map_area_op_wall) {
                if (!htable_put(&ctx->hosts.wall_op, op->id, ((uint64_t) i << 32) | j).ok)
                    return false;
            }
        }
    }
    return true;
}

static bool map_validate_level_portals(struct map_validate_ctx *ctx)
{
    const struct map_level *lvl = ctx->lvl;

    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *ptl = &lvl->portals.v[i];
        if (!map_validate_entity_id(ctx, ptl->id, map_kind_portal, i))
            return false;
        if (!map_portal_valid(ptl)) return false;
        if (!bvh_valid(&lvl->spatial, ptl->spatial_node) ||
            bvh_val(&lvl->spatial, ptl->spatial_node) != ptl->id)
            return false;

        if (ptl->host.id == map_id_nil) {
            if (!map_level_find_layer(lvl, ptl->layer_id)) return false;
            if (!htable_put(&ctx->item_layers, ptl->id, ptl->layer_id).ok) return false;
            continue;
        }

        enum map_kind hk = map_id_kind(ptl->host.id);
        if (hk == map_kind_wall) {
            struct htable_ret wr = htable_get(&ctx->hosts.wall, ptl->host.id);
            if (!wr.ok) return false;
            const struct map_wall *host = &lvl->walls.v[wr.value];
            if (ptl->layer_id != host->layer_id) return false;
            if (ptl->host.seg_ix >= map_curve_seg_count(&host->curve)) return false;
        }
        else if (hk == map_kind_area_op) {
            struct htable_ret wr = htable_get(&ctx->hosts.wall_op, ptl->host.id);
            if (!wr.ok) return false;
            size_t area_ix = (size_t) u64_top(wr.value);
            size_t op_ix = (size_t) u64_bot(wr.value);
            const struct map_area *area = &lvl->areas.v[area_ix];
            const struct map_area_op *op = &area->ops.v[op_ix];
            if (ptl->layer_id != op->layer_id) return false;
            if (!map_area_op_targets_ring(op, ptl->host.ring)) return false;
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

    locus_cleanup(map_validate_ctx_free) struct map_validate_ctx ctx = {
        .m = m,
        .lvl = lvl,
        .lvl_ix = lvl_ix,
        .check_index = check_index,
        .out_ids = out_ids,
    };

    if (!check_index) {
        if (!htable_put(&ctx.seen_ids, lvl->id, 1).ok) return false;
        for (size_t j = 0; j < lvl->layers.len; ++j) {
            if (!htable_put(&ctx.seen_ids, lvl->layers.v[j].id, 1).ok) return false;
        }
    }

    for (size_t i = 0; i < lvl->paths.len; ++i) {
        const struct map_path *p = &lvl->paths.v[i];
        if (!map_validate_entity_id(&ctx, p->id, map_kind_path, i))
            return false;
        if (!map_path_valid(p) || !map_level_find_layer(lvl, p->layer_id)) return false;
        if (!bvh_valid(&lvl->spatial, p->spatial_node) ||
            bvh_val(&lvl->spatial, p->spatial_node) != p->id)
            return false;
        if (!htable_put(&ctx.item_layers, p->id, p->layer_id).ok) return false;
    }

    for (size_t i = 0; i < lvl->walls.len; ++i) {
        const struct map_wall *w = &lvl->walls.v[i];
        if (!map_validate_entity_id(&ctx, w->id, map_kind_wall, i))
            return false;
        if (!map_wall_valid(w) || !map_level_find_layer(lvl, w->layer_id)) return false;
        if (!bvh_valid(&lvl->spatial, w->spatial_node) ||
            bvh_val(&lvl->spatial, w->spatial_node) != w->id)
            return false;
        if (!htable_put(&ctx.hosts.wall, w->id, i).ok) return false;
        if (!htable_put(&ctx.item_layers, w->id, w->layer_id).ok) return false;
    }

    if (!map_validate_level_areas(&ctx)) return false;
    if (!map_validate_level_portals(&ctx)) return false;
    if (!map_validate_layer_items(&ctx)) return false;
    return map_validate_level_bvh_leaves(lvl);
}


// -----------------------------------------------------------------------------
// map_validate
// -----------------------------------------------------------------------------

static bool map_validate_layer(
        const struct map *m, const struct map_layer *layer,
        size_t lvl_ix, size_t layer_ix, uint32_t *slot_mask)
{
    if (!map_valid_layer_fields(m, layer, slot_mask)) return false;

    struct htable_ret r = htable_get(&m->id_index, layer->id);
    return r.ok && r.value == map_pack_layer_ix(lvl_ix, layer_ix);
}

static bool map_validate_level(
        const struct map *m, const struct map_level *lvl,
        size_t lvl_ix, size_t *out_ids)
{
    if (!map_valid_id(m, lvl->id, map_kind_level)) return false;
    if (!map_valid_name(strbuf_str(&lvl->name))) return false;
    if (!f64_is_pos(lvl->bg.scale)) return false;
    if (lvl->layers.len < 1 || lvl->layers.len > map_max_layers) return false;
    if (!bvh_validate(&lvl->spatial)) return false;

    struct htable_ret r = htable_get(&m->id_index, lvl->id);
    if (!r.ok || r.value != map_pack_level_ix(lvl_ix)) return false;
    (*out_ids)++;

    uint32_t slot_mask = 0;
    bool found_active = false;
    for (size_t j = 0; j < lvl->layers.len; ++j) {
        if (!map_validate_layer(m, &lvl->layers.v[j], lvl_ix, j, &slot_mask))
            return false;
        if (lvl->layers.v[j].id == lvl->active_layer)
            found_active = true;
        (*out_ids)++;
    }
    if (!found_active) return false;
    return map_validate_level_entities(m, lvl, lvl_ix, true, out_ids);
}

bool map_validate(const struct map *m)
{
    if (!m) return false;
    if (!map_grid_valid(&m->grid)) return false;
    if (m->levels.len < 1 || m->levels.len > map_max_levels) return false;
    if (m->next_id_seq == 0 || m->next_id_seq > map_id_seq_mask + 1) return false;

    size_t expected_ids = 0;
    bool found_active_lvl = false;
    for (size_t i = 0; i < m->levels.len; ++i) {
        if (!map_validate_level(m, &m->levels.v[i], i, &expected_ids))
            return false;
        if (m->levels.v[i].id == m->active_level)
            found_active_lvl = true;
    }
    return found_active_lvl && m->id_index.len == expected_ids;
}
