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
    struct htable group_by_id;
    size_t *out_ids;
};

static void map_validate_ctx_free(struct map_validate_ctx *ctx)
{
    htable_free(&ctx->seen_ids);
    htable_free(&ctx->hosts.wall);
    htable_free(&ctx->hosts.wall_op);
    htable_free(&ctx->item_layers);
    htable_free(&ctx->group_by_id);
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

static bool map_validate_bvh_count(
        const struct map_level *lvl, size_t spatial_count)
{
    if (lvl->spatial.len == spatial_count) return true;
    if (lvl->spatial.len < spatial_count) return false;

    size_t syn_leaves = 0;
    for (size_t s = 1; s < lvl->spatial.pool.len; ++s) {
        const struct bvh_node_data *nd = &lvl->spatial.pool.v[s];
        if (nd->height == 0 && map_id_kind((map_id) nd->val) == map_kind_nil)
            syn_leaves++;
    }
    return spatial_count + syn_leaves == lvl->spatial.len;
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

static bool map_validate_group_anc(
        const struct map_level *lvl, const struct htable *group_by_id,
        map_id start_group_id, map_id target_group_id)
{
    map_id cur = start_group_id;
    for (uint32_t step = 0; cur != map_id_nil && step < map_group_max_depth; ++step) {
        if (cur == target_group_id) return true;
        struct htable_ret gr = htable_get(group_by_id, cur);
        if (!gr.ok) return false;
        cur = lvl->groups.v[gr.value].group_id;
    }
    return false;
}

static bool map_validate_member_parent(
        const struct htable *expected_parent, map_id id, map_id actual_group_id,
        size_t *matched)
{
    struct htable_ret r = htable_get(expected_parent, id);
    if (actual_group_id == map_id_nil) return !r.ok;
    if (!r.ok || r.value != actual_group_id) return false;
    (*matched)++;
    return true;
}

static bool map_validate_level_groups(struct map_validate_ctx *ctx)
{
    const struct map_level *lvl = ctx->lvl;
    locus_cleanup(htable_free) struct htable expected_parent = {0};

    for (size_t i = 0; i < lvl->groups.len; ++i) {
        const struct map_group *g = &lvl->groups.v[i];
        if (!map_validate_entity_id(ctx, g->id, map_kind_group, i))
            return false;
        if (!map_group_valid(g)) return false;
        if (!bvh_valid(&lvl->spatial, g->spatial_node) ||
            bvh_val(&lvl->spatial, g->spatial_node) != g->id)
            return false;
        if (!htable_put(&ctx->group_by_id, g->id, i).ok) return false;

        for (size_t j = 0; j < g->members.len; ++j) {
            if (!htable_put(&expected_parent, g->members.v[j], g->id).ok)
                return false;
        }
    }

    for (size_t i = 0; i < lvl->groups.len; ++i) {
        map_id cur = lvl->groups.v[i].id;
        uint32_t depth = 0;
        while (cur != map_id_nil) {
            if (++depth > map_group_max_depth) return false;
            struct htable_ret gr = htable_get(&ctx->group_by_id, cur);
            if (!gr.ok) return false;
            cur = lvl->groups.v[gr.value].group_id;
        }
    }

    size_t matched = 0;
    for (size_t i = 0; i < lvl->paths.len; ++i) {
        if (!map_validate_member_parent(
                &expected_parent, lvl->paths.v[i].id, lvl->paths.v[i].group_id, &matched))
            return false;
    }
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        if (!map_validate_member_parent(
                &expected_parent, lvl->walls.v[i].id, lvl->walls.v[i].group_id, &matched))
            return false;
    }
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        if (!map_validate_member_parent(
                &expected_parent, lvl->portals.v[i].id, lvl->portals.v[i].group_id, &matched))
            return false;
    }
    for (size_t i = 0; i < lvl->objects.len; ++i) {
        if (!map_validate_member_parent(
                &expected_parent, lvl->objects.v[i].id, lvl->objects.v[i].group_id, &matched))
            return false;
    }
    for (size_t i = 0; i < lvl->texts.len; ++i) {
        if (!map_validate_member_parent(
                &expected_parent, lvl->texts.v[i].id, lvl->texts.v[i].group_id, &matched))
            return false;
    }
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        if (!map_validate_member_parent(
                &expected_parent, lvl->lights.v[i].id, lvl->lights.v[i].group_id, &matched))
            return false;
    }
    for (size_t i = 0; i < lvl->groups.len; ++i) {
        if (!map_validate_member_parent(
                &expected_parent, lvl->groups.v[i].id, lvl->groups.v[i].group_id, &matched))
            return false;
    }
    return matched == expected_parent.len;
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
            if (ptl->host.seg.ix >= map_curve_seg_count(&host->curve)) return false;
            if (ptl->group_id != map_id_nil) {
                if (host->group_id == map_id_nil) return false;
                bool ok = map_validate_group_anc(
                              lvl, &ctx->group_by_id, host->group_id, ptl->group_id) ||
                          map_validate_group_anc(
                              lvl, &ctx->group_by_id, ptl->group_id, host->group_id);
                if (!ok) return false;
            }
        }
        else if (hk == map_kind_area_op) {
            if (ptl->group_id != map_id_nil) return false;
            struct htable_ret wr = htable_get(&ctx->hosts.wall_op, ptl->host.id);
            if (!wr.ok) return false;
            size_t area_ix = (size_t) u64_top(wr.value);
            size_t op_ix = (size_t) u64_bot(wr.value);
            const struct map_area *area = &lvl->areas.v[area_ix];
            const struct map_area_op *op = &area->ops.v[op_ix];
            if (ptl->layer_id != op->layer_id) return false;
            if (!map_area_op_targets_ring(op, ptl->host.ring)) return false;
            const struct map_area_ring *ring = map_area_ring_find_c(area, ptl->host.ring);
            if (!ring || ptl->host.seg.ix >= map_curve_seg_count(&ring->curve)) return false;
        }
        else {
            return false;
        }
    }
    return true;
}

static bool map_light_tight_ok(const struct map_level *lvl, const struct map_light *l)
{
    struct bbox eb = map_light_bounds(l);
    struct bbox nb = lvl->spatial.pool.v[l->spatial_node].tight;
    double tol = fmax(
            1e-12, 16.0 * DBL_EPSILON * fmax(1.0, fmax(bbox_max_abs(eb), bbox_max_abs(nb))));
    return fabs(nb.x0 - eb.x0) <= tol && fabs(nb.y0 - eb.y0) <= tol &&
           fabs(nb.x1 - eb.x1) <= tol && fabs(nb.y1 - eb.y1) <= tol;
}

static bool map_validate_level_lights(struct map_validate_ctx *ctx)
{
    const struct map_level *lvl = ctx->lvl;
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        if (!map_validate_entity_id(ctx, l->id, map_kind_light, i))
            return false;
        if (!map_light_valid(l)) return false;
        if (!bvh_valid(&lvl->spatial, l->spatial_node) ||
            bvh_val(&lvl->spatial, l->spatial_node) != l->id)
            return false;
        if (!map_light_tight_ok(lvl, l))
            return false;
    }
    return true;
}

static bool map_validate_spatial_item(
        struct map_validate_ctx *ctx, map_id id, enum map_kind kind, size_t ix,
        map_id layer_id, bvh_node node, bool valid)
{
    if (!map_validate_entity_id(ctx, id, kind, ix)) return false;
    if (!valid || !map_level_find_layer(ctx->lvl, layer_id)) return false;
    if (!bvh_valid(&ctx->lvl->spatial, node) ||
        bvh_val(&ctx->lvl->spatial, node) != id)
        return false;
    return htable_put(&ctx->item_layers, id, layer_id).ok;
}

static bool map_validate_level_entities(
        const struct map *m, const struct map_level *lvl,
        size_t lvl_ix, bool check_index, size_t *out_ids)
{
    if (!lvl->brushes.len && !lvl->paths.len && !lvl->walls.len &&
        !lvl->portals.len && !lvl->objects.len && !lvl->texts.len &&
        !lvl->lights.len && !lvl->groups.len && !lvl->areas.len)
    {
        for (size_t j = 0; j < lvl->layers.len; ++j) {
            if (lvl->layers.v[j].items.len) return false;
        }
        return map_validate_bvh_count(lvl, 0);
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
        if (!map_validate_spatial_item(
                &ctx, p->id, map_kind_path, i, p->layer_id, p->spatial_node, map_path_valid(p)))
            return false;
    }

    for (size_t i = 0; i < lvl->walls.len; ++i) {
        const struct map_wall *w = &lvl->walls.v[i];
        if (!map_validate_spatial_item(
                &ctx, w->id, map_kind_wall, i, w->layer_id, w->spatial_node, map_wall_valid(w)))
            return false;
        if (!htable_put(&ctx.hosts.wall, w->id, i).ok) return false;
    }

    for (size_t i = 0; i < lvl->objects.len; ++i) {
        const struct map_object *o = &lvl->objects.v[i];
        if (!map_validate_spatial_item(
                &ctx, o->id, map_kind_object, i, o->layer_id, o->spatial_node, map_object_valid(o)))
            return false;
    }

    for (size_t i = 0; i < lvl->texts.len; ++i) {
        const struct map_text *t = &lvl->texts.v[i];
        if (!map_validate_spatial_item(
                &ctx, t->id, map_kind_text, i, t->layer_id, t->spatial_node, map_text_valid(t)))
            return false;
    }

    for (size_t i = 0; i < lvl->brushes.len; ++i) {
        const struct map_brush *br = &lvl->brushes.v[i];
        if (!map_validate_entity_id(&ctx, br->id, map_kind_brush, i))
            return false;
        if (!map_brush_valid(br) || !map_level_find_layer(lvl, br->layer_id))
            return false;
        if (!htable_put(&ctx.item_layers, br->id, br->layer_id).ok) return false;
    }

    if (!map_validate_level_lights(&ctx)) return false;
    if (!map_validate_level_groups(&ctx)) return false;
    if (!map_validate_level_areas(&ctx)) return false;
    if (!map_validate_level_portals(&ctx)) return false;
    if (!map_validate_layer_items(&ctx)) return false;

    size_t spatial_count = lvl->paths.len + lvl->walls.len + lvl->portals.len
        + lvl->objects.len + lvl->texts.len + lvl->lights.len
        + lvl->groups.len + lvl->areas.len;
    for (size_t i = 0; i < lvl->areas.len; ++i)
        spatial_count += lvl->areas.v[i].ops.len;
    return map_validate_bvh_count(lvl, spatial_count);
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
    if (!map_light_env_valid(&lvl->lighting)) return false;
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
    if (!map_palette_valid(&m->palette, false)) return false;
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

static bool map_validate_ent_group_link(
        const struct map *m, const struct map_level *lvl,
        map_id ent_id, map_id group_id)
{
    if (group_id == map_id_nil) return true;
    struct htable_ret r = htable_get(&m->id_index, group_id);
    if (!r.ok) return false;
    size_t glvl = (size_t) u64_top(r.value);
    size_t gix = (size_t) u64_bot(r.value);
    if (glvl >= m->levels.len || &m->levels.v[glvl] != lvl || gix >= lvl->groups.len)
        return false;
    const struct map_group *g = &lvl->groups.v[gix];
    if (g->id != group_id) return false;
    for (size_t i = 0; i < g->members.len; ++i) {
        if (g->members.v[i] == ent_id)
            return map_group_ancestor_depth(m, group_id) <= map_group_max_depth;
    }
    return false;
}

static bool map_validate_ent_portal_host(
        const struct map *m, const struct map_level *lvl, const struct map_portal *ptl)
{
    if (ptl->host.id == map_id_nil)
        return map_level_find_layer(lvl, ptl->layer_id) != nullptr;

    enum map_kind hk = map_id_kind(ptl->host.id);
    if (hk == map_kind_wall) {
        const struct map_wall *host = map_wall_get_c(m, ptl->host.id);
        if (!host || map_entity_level_id(m, ptl->host.id) != lvl->id) return false;
        if (ptl->layer_id != host->layer_id) return false;
        if (ptl->host.seg.ix >= map_curve_seg_count(&host->curve)) return false;
        if (ptl->group_id != map_id_nil) {
            if (host->group_id == map_id_nil) return false;
            if (!map_entity_in_group(m, host->id, ptl->group_id) &&
                !map_entity_in_group(m, ptl->group_id, host->group_id) &&
                host->group_id != ptl->group_id)
                return false;
        }
        return true;
    }
    if (hk == map_kind_area_op) {
        if (ptl->group_id != map_id_nil) return false;
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(m, ptl->host.id, &area);
        if (!op || !area || map_entity_level_id(m, area->id) != lvl->id) return false;
        if (op->kind != map_area_op_wall || ptl->layer_id != op->layer_id) return false;
        if (!map_area_op_targets_ring(op, ptl->host.ring)) return false;
        const struct map_area_ring *ring = map_area_ring_find_c(area, ptl->host.ring);
        return ring && ptl->host.seg.ix < map_curve_seg_count(&ring->curve);
    }
    return false;
}

static bool map_validate_ent_area(
        const struct map *m, const struct map_level *lvl,
        size_t lvl_ix, size_t area_ix, const struct map_area *a)
{
    if (!map_area_valid(a)) return false;
    if (!bvh_valid(&lvl->spatial, a->spatial_node) ||
        bvh_val(&lvl->spatial, a->spatial_node) != a->id)
        return false;
    if (area_ix > map_area_op_area_mask || a->ops.len > map_area_op_ix_mask)
        return false;
    for (size_t j = 0; j < a->ops.len; ++j) {
        const struct map_area_op *op = &a->ops.v[j];
        if (!map_valid_id(m, op->id, map_kind_area_op)) return false;
        struct htable_ret r = htable_get(&m->id_index, op->id);
        if (!r.ok || r.value != map_pack_area_op_ix(lvl_ix, area_ix, j))
            return false;
        if (!map_area_op_valid(op) || !map_level_find_layer(lvl, op->layer_id))
            return false;
        if (!bvh_valid(&lvl->spatial, op->spatial_node) ||
            bvh_val(&lvl->spatial, op->spatial_node) != op->id)
            return false;
    }
    return true;
}

bool map_validate_entity(const struct map *m, map_id id)
{
    if (!m || !id) return false;
    if (!map_grid_valid(&m->grid) || !map_palette_valid(&m->palette, false)) return false;
    if (m->levels.len < 1 || m->levels.len > map_max_levels) return false;
    if (m->next_id_seq == 0 || m->next_id_seq > map_id_seq_mask + 1) return false;

    enum map_kind kind = map_id_kind(id);
    if (!map_is_entity_kind(kind) || !map_valid_id(m, id, kind)) return false;

    struct htable_ret r = htable_get(&m->id_index, id);
    if (!r.ok) return false;

    if (kind == map_kind_area_op) {
        size_t lvl_ix = (size_t) (r.value >> map_area_op_lvl_shift);
        size_t area_ix = (size_t) ((r.value >> map_area_op_area_shift) & map_area_op_area_mask);
        size_t op_ix = (size_t) (r.value & map_area_op_ix_mask);
        if (lvl_ix >= m->levels.len) return false;
        const struct map_level *lvl = &m->levels.v[lvl_ix];
        if (area_ix >= lvl->areas.len) return false;
        const struct map_area *area = &lvl->areas.v[area_ix];
        if (op_ix >= area->ops.len) return false;
        const struct map_area_op *op = &area->ops.v[op_ix];
        return op->id == id && map_area_op_valid(op) &&
               map_level_find_layer(lvl, op->layer_id) != nullptr &&
               bvh_valid(&lvl->spatial, op->spatial_node) &&
               bvh_val(&lvl->spatial, op->spatial_node) == op->id;
    }

    size_t lvl_ix = (size_t) u64_top(r.value);
    size_t ent_ix = (size_t) u64_bot(r.value);
    if (lvl_ix >= m->levels.len) return false;
    const struct map_level *lvl = &m->levels.v[lvl_ix];

    switch (kind)
    {
    case map_kind_path: {
        if (ent_ix >= lvl->paths.len) return false;
        const struct map_path *p = &lvl->paths.v[ent_ix];
        return p->id == id && map_path_valid(p) &&
               map_level_find_layer(lvl, p->layer_id) != nullptr &&
               bvh_valid(&lvl->spatial, p->spatial_node) &&
               bvh_val(&lvl->spatial, p->spatial_node) == id &&
               map_validate_ent_group_link(m, lvl, id, p->group_id);
    }
    case map_kind_wall: {
        if (ent_ix >= lvl->walls.len) return false;
        const struct map_wall *w = &lvl->walls.v[ent_ix];
        return w->id == id && map_wall_valid(w) &&
               map_level_find_layer(lvl, w->layer_id) != nullptr &&
               bvh_valid(&lvl->spatial, w->spatial_node) &&
               bvh_val(&lvl->spatial, w->spatial_node) == id &&
               map_validate_ent_group_link(m, lvl, id, w->group_id);
    }
    case map_kind_portal: {
        if (ent_ix >= lvl->portals.len) return false;
        const struct map_portal *ptl = &lvl->portals.v[ent_ix];
        return ptl->id == id && map_portal_valid(ptl) &&
               bvh_valid(&lvl->spatial, ptl->spatial_node) &&
               bvh_val(&lvl->spatial, ptl->spatial_node) == id &&
               map_validate_ent_portal_host(m, lvl, ptl) &&
               map_validate_ent_group_link(m, lvl, id, ptl->group_id);
    }
    case map_kind_object: {
        if (ent_ix >= lvl->objects.len) return false;
        const struct map_object *o = &lvl->objects.v[ent_ix];
        return o->id == id && map_object_valid(o) &&
               map_level_find_layer(lvl, o->layer_id) != nullptr &&
               bvh_valid(&lvl->spatial, o->spatial_node) &&
               bvh_val(&lvl->spatial, o->spatial_node) == id &&
               map_validate_ent_group_link(m, lvl, id, o->group_id);
    }
    case map_kind_text: {
        if (ent_ix >= lvl->texts.len) return false;
        const struct map_text *t = &lvl->texts.v[ent_ix];
        return t->id == id && map_text_valid(t) &&
               map_level_find_layer(lvl, t->layer_id) != nullptr &&
               bvh_valid(&lvl->spatial, t->spatial_node) &&
               bvh_val(&lvl->spatial, t->spatial_node) == id &&
               map_validate_ent_group_link(m, lvl, id, t->group_id);
    }
    case map_kind_light: {
        if (ent_ix >= lvl->lights.len) return false;
        const struct map_light *l = &lvl->lights.v[ent_ix];
        return l->id == id && map_light_valid(l) &&
               bvh_valid(&lvl->spatial, l->spatial_node) &&
               bvh_val(&lvl->spatial, l->spatial_node) == id &&
               map_light_tight_ok(lvl, l) &&
               map_validate_ent_group_link(m, lvl, id, l->group_id);
    }
    case map_kind_group: {
        if (ent_ix >= lvl->groups.len) return false;
        const struct map_group *g = &lvl->groups.v[ent_ix];
        if (g->id != id || !map_group_valid(g) ||
            !bvh_valid(&lvl->spatial, g->spatial_node) ||
            bvh_val(&lvl->spatial, g->spatial_node) != id ||
            map_group_ancestor_depth(m, id) > map_group_max_depth ||
            !map_validate_ent_group_link(m, lvl, id, g->group_id))
            return false;
        for (size_t i = 0; i < g->members.len; ++i) {
            map_id mid = g->members.v[i];
            if (!map_entity_valid(m, mid) ||
                map_entity_level_id(m, mid) != lvl->id ||
                map_entity_group_id(m, mid) != g->id)
                return false;
        }
        return true;
    }
    case map_kind_area: {
        if (ent_ix >= lvl->areas.len) return false;
        const struct map_area *a = &lvl->areas.v[ent_ix];
        return a->id == id && map_validate_ent_area(m, lvl, lvl_ix, ent_ix, a);
    }
    case map_kind_brush: {
        if (ent_ix >= lvl->brushes.len) return false;
        const struct map_brush *br = &lvl->brushes.v[ent_ix];
        return br->id == id && map_brush_valid(br) &&
               map_level_find_layer(lvl, br->layer_id) != nullptr;
    }
    default: { return false; }
    }
}
