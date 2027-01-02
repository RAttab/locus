/* layers.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static map_id session_find_slot_owner(
        const struct map_level *lvl, uint8_t slot, map_id skip_id)
{
    if (!slot) return map_id_nil;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        const struct map_layer *l = &lvl->layers.v[i];
        if (l->id != skip_id && l->slot == slot) return l->id;
    }
    return map_id_nil;
}


// -----------------------------------------------------------------------------
// layers add / delete / move / rename
// -----------------------------------------------------------------------------

struct session_area_op_snap
{
    map_id area_id;
    size_t op_ix;
    struct map_area_op op;
};
typedef arr(struct session_area_op_snap) session_area_op_snap_arr;

struct session_hist_layer_op
{
    bool is_del;
    map_id level_id, layer_id, prev_active;
    struct { map_id id; uint8_t slot; } displaced;
    size_t at_ix;
    struct map_layer_def def;
    struct
    {
        bool valid;
        struct map_layer layer;
        map_id_arr items;
        map_brush_arr brushes;
        map_path_arr paths;
        map_wall_arr walls;
        map_portal_arr portals;
        map_object_arr objects;
        map_text_arr texts;
        map_group_arr pruned_groups;
        session_area_op_snap_arr area_ops;
    } saved;
};

static void session_layer_ent_free(struct session_hist_layer_op *c)
{
    arr_free(&c->saved.items);
    for (size_t i = 0; i < c->saved.brushes.len; ++i) map_brush_free(&c->saved.brushes.v[i]);
    arr_free(&c->saved.brushes);
    for (size_t i = 0; i < c->saved.paths.len; ++i) map_path_free(&c->saved.paths.v[i]);
    arr_free(&c->saved.paths);
    for (size_t i = 0; i < c->saved.walls.len; ++i) map_wall_free(&c->saved.walls.v[i]);
    arr_free(&c->saved.walls);
    for (size_t i = 0; i < c->saved.portals.len; ++i) map_portal_free(&c->saved.portals.v[i]);
    arr_free(&c->saved.portals);
    for (size_t i = 0; i < c->saved.objects.len; ++i) map_object_free(&c->saved.objects.v[i]);
    arr_free(&c->saved.objects);
    for (size_t i = 0; i < c->saved.texts.len; ++i) map_text_free(&c->saved.texts.v[i]);
    arr_free(&c->saved.texts);
    for (size_t i = 0; i < c->saved.pruned_groups.len; ++i)
        map_group_free(&c->saved.pruned_groups.v[i]);
    arr_free(&c->saved.pruned_groups);
    for (size_t i = 0; i < c->saved.area_ops.len; ++i) map_area_op_free(&c->saved.area_ops.v[i].op);
    arr_free(&c->saved.area_ops);
}

static void session_layer_ent_snapshot(
        struct session_hist_layer_op *c, const struct map_level *lvl, const struct map_layer *l)
{
    session_layer_ent_free(c);
    arr_copy(&c->saved.items, &l->items);

    for (size_t i = 0; i < lvl->brushes.len; ++i) {
        if (lvl->brushes.v[i].layer_id == l->id)
            arr_push(&c->saved.brushes, map_brush_clone(&lvl->brushes.v[i]));
    }
    for (size_t i = 0; i < lvl->paths.len; ++i) {
        if (lvl->paths.v[i].layer_id == l->id)
            arr_push(&c->saved.paths, map_path_clone(&lvl->paths.v[i]));
    }
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        if (lvl->walls.v[i].layer_id == l->id)
            arr_push(&c->saved.walls, map_wall_clone(&lvl->walls.v[i]));
    }
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        if (lvl->portals.v[i].layer_id == l->id)
            arr_push(&c->saved.portals, map_portal_clone(&lvl->portals.v[i]));
    }
    for (size_t i = 0; i < lvl->objects.len; ++i) {
        if (lvl->objects.v[i].layer_id == l->id)
            arr_push(&c->saved.objects, map_object_clone(&lvl->objects.v[i]));
    }
    for (size_t i = 0; i < lvl->texts.len; ++i) {
        if (lvl->texts.v[i].layer_id == l->id)
            arr_push(&c->saved.texts, map_text_clone(&lvl->texts.v[i]));
    }
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        for (size_t j = 0; j < a->ops.len; ++j) {
            if (a->ops.v[j].layer_id != l->id) continue;
            arr_push(&c->saved.area_ops, ((struct session_area_op_snap) {
                .area_id = a->id,
                .op_ix = j,
                .op = map_area_op_clone(&a->ops.v[j]),
            }));
        }
    }
}

static bool session_layer_restore_item(struct session_hist_layer_op *c, struct map *m, map_id id)
{
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_brush) {
        for (size_t i = 0; i < c->saved.brushes.len; ++i) {
            if (c->saved.brushes.v[i].id == id)
                return map_restore_brush(m, &c->saved.brushes.v[i]);
        }
        return false;
    }
    if (kind == map_kind_path) {
        for (size_t i = 0; i < c->saved.paths.len; ++i) {
            if (c->saved.paths.v[i].id == id)
                return map_restore_path(m, &c->saved.paths.v[i]);
        }
        return false;
    }
    if (kind == map_kind_wall) {
        for (size_t i = 0; i < c->saved.walls.len; ++i) {
            if (c->saved.walls.v[i].id == id)
                return map_restore_wall(m, &c->saved.walls.v[i]);
        }
        return false;
    }
    if (kind == map_kind_portal) {
        for (size_t i = 0; i < c->saved.portals.len; ++i) {
            if (c->saved.portals.v[i].id == id)
                return map_restore_portal(m, &c->saved.portals.v[i]);
        }
        return false;
    }
    if (kind == map_kind_object) {
        for (size_t i = 0; i < c->saved.objects.len; ++i) {
            if (c->saved.objects.v[i].id == id)
                return map_restore_object(m, &c->saved.objects.v[i]);
        }
        return false;
    }
    if (kind == map_kind_text) {
        for (size_t i = 0; i < c->saved.texts.len; ++i) {
            if (c->saved.texts.v[i].id == id)
                return map_restore_text(m, &c->saved.texts.v[i]);
        }
        return false;
    }
    if (kind == map_kind_area_op) {
        for (size_t i = 0; i < c->saved.area_ops.len; ++i) {
            const struct session_area_op_snap *s = &c->saved.area_ops.v[i];
            if (s->op.id == id)
                return map_restore_area_op(m, s->area_id, &s->op);
        }
        return false;
    }
    return false;
}

static void session_layer_rollback_pruned(
        const struct session_hist_layer_op *c, struct map *m, size_t n_pruned)
{
    if (!n_pruned) return;
    size_t start = c->saved.pruned_groups.len - n_pruned;
    for (size_t i = start; i < c->saved.pruned_groups.len; ++i)
        (void) map_del_entity(m, c->saved.pruned_groups.v[i].id);
}

static bool session_layer_ent_restore(
        struct session_hist_layer_op *c, struct map *m, size_t *out_pruned)
{
    size_t n_pruned = 0;
    for (size_t i = c->saved.pruned_groups.len; i-- > 0; ) {
        locus_cleanup(map_group_free) struct map_group g =
            map_group_clone(&c->saved.pruned_groups.v[i]);
        arr_clear(&g.members);
        if (!map_restore_group(m, c->level_id, &g)) {
            if (out_pruned) *out_pruned = n_pruned;
            return false;
        }
        n_pruned++;
    }
    if (out_pruned) *out_pruned = n_pruned;
    for (size_t i = 0; i < c->saved.items.len; ++i) {
        if (!session_layer_restore_item(c, m, c->saved.items.v[i]))
            return false;
    }
    // Restore exact op_ix Z-order in ascending op_ix order before re-attaching hosted portals.
    for (size_t i = 0; i < c->saved.area_ops.len; ++i) {
        const struct session_area_op_snap *s = &c->saved.area_ops.v[i];
        if (!map_area_op_move(m, s->op.id, s->op_ix))
            return false;
    }
    for (size_t i = 0; i < c->saved.portals.len; ++i) {
        if (c->saved.portals.v[i].host.id != map_id_nil &&
            !map_restore_portal(m, &c->saved.portals.v[i]))
        {
            return false;
        }
    }
    session_layer_ent_free(c);
    return true;
}

static void session_layer_collect_cand_groups(
        const struct session_hist_layer_op *c, map_id_arr *out)
{
    for (size_t i = 0; i < c->saved.paths.len; ++i) {
        if (c->saved.paths.v[i].group_id) arr_push(out, c->saved.paths.v[i].group_id);
    }
    for (size_t i = 0; i < c->saved.walls.len; ++i) {
        if (c->saved.walls.v[i].group_id) arr_push(out, c->saved.walls.v[i].group_id);
    }
    for (size_t i = 0; i < c->saved.portals.len; ++i) {
        if (c->saved.portals.v[i].group_id) arr_push(out, c->saved.portals.v[i].group_id);
    }
    for (size_t i = 0; i < c->saved.objects.len; ++i) {
        if (c->saved.objects.v[i].group_id) arr_push(out, c->saved.objects.v[i].group_id);
    }
    for (size_t i = 0; i < c->saved.texts.len; ++i) {
        if (c->saved.texts.v[i].group_id) arr_push(out, c->saved.texts.v[i].group_id);
    }
}

static void session_layer_prune_empty_groups(
        struct map *m, const map_id_arr *cands, map_group_arr *pruned)
{
    for (size_t i = 0; i < cands->len; ++i) {
        map_id cur = cands->v[i];
        while (cur != map_id_nil) {
            const struct map_group *g = map_group_get_c(m, cur);
            if (!g || g->members.len > 0) break;
            map_id parent = g->group_id;
            arr_push(pruned, map_group_clone(g));
            bool ok = map_del_entity(m, cur);
            assert(ok);
            cur = parent;
        }
    }
}

static bool session_layer_snapshot_and_del(
        struct session_hist_layer_op *c, struct map *m,
        const struct map_level *lvl, const struct map_layer *l)
{
    map_layer_free(&c->saved.layer);
    c->saved.layer = map_layer_clone(l);
    session_layer_ent_snapshot(c, lvl, l);
    locus_cleanup(arr_cleanup) map_id_arr cand = {0};
    session_layer_collect_cand_groups(c, &cand);
    if (!map_del_layer(m, c->layer_id)) {
        map_layer_free(&c->saved.layer);
        session_layer_ent_free(c);
        c->saved.valid = false;
        return false;
    }
    c->saved.valid = true;
    session_layer_prune_empty_groups(m, &cand, &c->saved.pruned_groups);
    return true;
}

static bool session_hist_layer_apply(void *raw, void *doc)
{
    struct session_hist_layer_op *c = raw;
    struct map *m = doc;

    if (c->is_del) {
        struct map_level *lvl = nullptr;
        const struct map_layer *l = map_layer_c(m, c->layer_id, (const struct map_level **) &lvl);
        if (!l) return false;
        c->level_id = lvl->id;
        c->at_ix = map_layer_index(lvl, c->layer_id);
        c->prev_active = lvl->active_layer;
        return session_layer_snapshot_and_del(c, m, lvl, l);
    }

    struct map_level *lvl = map_level(m, c->level_id);
    if (!lvl) return false;
    c->prev_active = lvl->active_layer;
    uint8_t want_slot = c->saved.valid ? c->saved.layer.slot : c->def.slot;
    c->displaced.id = session_find_slot_owner(lvl, want_slot, c->layer_id);
    c->displaced.slot = c->displaced.id ? want_slot : 0;

    if (c->saved.valid) {
        if (!map_restore_layer(m, c->level_id, &c->saved.layer, c->at_ix)) return false;
        size_t n_pruned = 0;
        if (!session_layer_ent_restore(c, m, &n_pruned)) {
            (void) map_del_layer(m, c->layer_id);
            session_layer_rollback_pruned(c, m, n_pruned);
            if (c->displaced.id) (void) map_layer_set_slot(m, c->displaced.id, c->displaced.slot);
            return false;
        }
        map_layer_free(&c->saved.layer);
        c->saved.valid = false;
    }
    else {
        c->layer_id = map_add_layer(m, c->level_id, &c->def, c->at_ix);
        if (!c->layer_id) return false;
    }
    (void) map_set_active_layer(m, c->layer_id);
    return true;
}

static bool session_hist_layer_revert(void *raw, void *doc)
{
    struct session_hist_layer_op *c = raw;
    struct map *m = doc;

    if (c->is_del) {
        const struct map_level *lvl = map_level_c(m, c->level_id);
        map_id displaced_id = lvl
            ? session_find_slot_owner(lvl, c->saved.layer.slot, c->layer_id) : map_id_nil;
        if (!map_restore_layer(m, c->level_id, &c->saved.layer, c->at_ix)) return false;
        size_t n_pruned = 0;
        if (!session_layer_ent_restore(c, m, &n_pruned)) {
            (void) map_del_layer(m, c->layer_id);
            session_layer_rollback_pruned(c, m, n_pruned);
            if (displaced_id) (void) map_layer_set_slot(m, displaced_id, c->saved.layer.slot);
            return false;
        }
        map_layer_free(&c->saved.layer);
        c->saved.valid = false;
        if (c->prev_active && map_layer(m, c->prev_active, nullptr))
            (void) map_set_active_layer(m, c->prev_active);
        return true;
    }

    struct map_level *lvl = nullptr;
    const struct map_layer *l = map_layer_c(m, c->layer_id, (const struct map_level **) &lvl);
    if (!l) return false;
    c->at_ix = map_layer_index(lvl, c->layer_id);
    if (!session_layer_snapshot_and_del(c, m, lvl, l)) return false;
    if (c->displaced.id) (void) map_layer_set_slot(m, c->displaced.id, c->displaced.slot);
    if (c->prev_active && map_layer(m, c->prev_active, nullptr))
        (void) map_set_active_layer(m, c->prev_active);
    return true;
}

static void session_hist_layer_free(void *raw)
{
    struct session_hist_layer_op *c = raw;
    map_layer_def_free(&c->def);
    session_layer_ent_free(c);
    if (c->saved.valid) map_layer_free(&c->saved.layer);
    mem_free(c);
}

static const struct hist_ops session_hist_layer_ops = {
    .apply = session_hist_layer_apply,
    .revert = session_hist_layer_revert,
    .free = session_hist_layer_free,
};

map_id session_add_layer(map_id level_id, const struct map_layer_def *def, size_t at_ix)
{
    if (!sess.map) return map_id_nil;
    const struct map_level *lvl = map_level_c(sess.map, level_id);
    if (!lvl || !def || lvl->layers.len >= map_max_layers) return map_id_nil;
    if (!map_valid_name(strbuf_str(&def->name))) return map_id_nil;
    if (isnan(def->shadow_h) || def->shadow_h < 0.0 || def->slot > map_layer_slots)
        return map_id_nil;

    struct session_hist_layer_op *c = mem_alloc_t(c);
    *c = (struct session_hist_layer_op) {
        .level_id = level_id,
        .at_ix = locus_min(at_ix, lvl->layers.len),
        .def = {
            .name = strbuf_clone(&def->name),
            .shadow_h = def->shadow_h == 0.0 ? 0.0 : def->shadow_h,
            .slot = def->slot,
            .visible = def->visible, .locked = def->locked, .printable = def->printable,
        },
    };
    if (!session_push_hist(
            &session_hist_layer_ops, c, str_lit("Add Layer"), 0, sizeof(*c),
            session_topic_layers | session_topic_history, true))
    {
        return map_id_nil;
    }
    return map_level_c(sess.map, level_id)->active_layer;
}

bool session_del_layer(map_id layer_id)
{
    if (!sess.map) return false;
    const struct map_level *lvl = nullptr;
    const struct map_layer *l = map_layer_c(sess.map, layer_id, &lvl);
    if (!l || lvl->layers.len <= 1) return false;

    session_brush_stroke_cancel_impl(true);
    l = map_layer_c(sess.map, layer_id, &lvl);
    if (!l || lvl->layers.len <= 1) return false;

    uint32_t topics = session_topic_layers | session_topic_history;
    if (l->items.len > 0) topics |= session_topic_entities;

    struct session_hist_layer_op *c = mem_alloc_t(c);
    *c = (struct session_hist_layer_op) { .is_del = true, .layer_id = layer_id };
    if (l->items.len > 0) {
        session_delta_mark_begin();
        session_record_light_edit((struct session_light_edit) {
            .level_id = lvl->id,
            .domains = session_light_dom_global,
            .inf_height = true,
            .max_h = INFINITY,
            .box = bbox_nil(),
        });
    }
    return session_push_hist(
            &session_hist_layer_ops, c, str_lit("Delete Layer"), 0, sizeof(*c),
            topics, true);
}

bool session_move_layer(map_id layer_id, size_t to_ix)
{
    if (!sess.map) return false;
    const struct map_level *lvl = nullptr;
    if (!map_layer_c(sess.map, layer_id, &lvl)) return false;

    size_t from_ix = map_layer_index(lvl, layer_id);
    to_ix = locus_min(to_ix, lvl->layers.len - 1);
    if (from_ix == to_ix) return true;

    struct session_hist_move *c = mem_alloc_t(c);
    *c = (struct session_hist_move) { .id = layer_id, .from_ix = from_ix, .to_ix = to_ix };
    session_delta_mark_begin();
    session_record_light_edit((struct session_light_edit) {
        .level_id = lvl->id,
        .domains = session_light_dom_albedo,
        .box = bbox_nil(),
    });
    return session_push_hist(
            &session_hist_move_ops, c, str_lit("Move Layer"), 0, sizeof(*c),
            session_topic_layers | session_topic_history, true);
}

bool session_rename_layer(map_id layer_id, struct str name)
{
    if (!sess.map || !map_valid_name(name)) return false;
    const struct map_layer *l = map_layer_c(sess.map, layer_id, nullptr);
    if (!l) return false;
    if (str_eq(strbuf_str(&l->name), name)) return true;

    struct session_hist_rename *c = mem_alloc_t(c);
    c->target_id = layer_id;
    c->prev = strbuf_clone(&l->name);
    c->next = strbuf_from(name);
    return session_push_hist(
            &session_hist_rename_ops, c, str_lit("Rename Layer"), 0, sizeof(*c),
            session_topic_layers | session_topic_history, true);
}


// -----------------------------------------------------------------------------
// layer properties (slot, height, flags) & active layer
// -----------------------------------------------------------------------------

enum session_hist_layer_prop : uint8_t
{
    session_hist_prop_slot = 0,
    session_hist_prop_height,
    session_hist_prop_visible,
    session_hist_prop_locked,
    session_hist_prop_printable,
};

struct session_hist_layer_val
{
    enum session_hist_layer_prop prop;
    map_id layer_id, displaced_id;
    union { double f64; uint8_t u8; bool b; } prev, next;
};

static bool session_hist_layer_val_set(
        struct map *m, struct session_hist_layer_val *c, bool apply)
{
    switch (c->prop)
    {
    case session_hist_prop_slot: {
        uint8_t val = apply ? c->next.u8 : c->prev.u8;
        if (!map_layer_set_slot(m, c->layer_id, val)) return false;
        if (!apply && c->displaced_id)
            (void) map_layer_set_slot(m, c->displaced_id, c->next.u8);
        return true;
    }
    case session_hist_prop_height: {
        return map_layer_set_height(m, c->layer_id, apply ? c->next.f64 : c->prev.f64);
    }
    case session_hist_prop_visible: {
        return map_layer_set_visible(m, c->layer_id, apply ? c->next.b : c->prev.b);
    }
    case session_hist_prop_locked: {
        return map_layer_set_locked(m, c->layer_id, apply ? c->next.b : c->prev.b);
    }
    case session_hist_prop_printable: {
        return map_layer_set_printable(m, c->layer_id, apply ? c->next.b : c->prev.b);
    }
    default: { assert(false); return false; }
    }
}

static bool session_hist_layer_val_apply(void *raw, void *doc)
{
    return session_hist_layer_val_set(doc, raw, true);
}

static bool session_hist_layer_val_revert(void *raw, void *doc)
{
    return session_hist_layer_val_set(doc, raw, false);
}

static bool session_hist_layer_val_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_layer_val *p = prev_raw;
    struct session_hist_layer_val *n = next_raw;
    if (p->prop != n->prop || p->layer_id != n->layer_id) return false;
    p->next = n->next;
    return true;
}

static const struct hist_ops session_hist_layer_val_ops = {
    .apply = session_hist_layer_val_apply,
    .revert = session_hist_layer_val_revert,
    .coalesce = session_hist_layer_val_coalesce,
    .free = mem_free,
};

bool session_set_layer_slot(map_id layer_id, uint8_t slot)
{
    if (!sess.map) return false;
    const struct map_level *lvl = nullptr;
    const struct map_layer *l = map_layer_c(sess.map, layer_id, &lvl);
    if (!l || slot > map_layer_slots) return false;
    if (l->slot == slot) return true;

    struct session_hist_layer_val *c = mem_alloc_t(c);
    *c = (struct session_hist_layer_val) {
        .prop = session_hist_prop_slot, .layer_id = layer_id,
        .displaced_id = session_find_slot_owner(lvl, slot, layer_id),
        .prev = { .u8 = l->slot }, .next = { .u8 = slot },
    };
    return session_push_hist(
            &session_hist_layer_val_ops, c, str_lit("Layer Slot"), 0, sizeof(*c),
            session_topic_layers | session_topic_history, true);
}

bool session_set_layer_height(map_id layer_id, double shadow_h, uint64_t coalesce_key)
{
    if (!sess.map) return false;
    const struct map_layer *l = map_layer_c(sess.map, layer_id, nullptr);
    if (!l || isnan(shadow_h) || shadow_h < 0.0) return false;

    double norm_h = shadow_h == 0.0 ? 0.0 : shadow_h;
    if (l->shadow_h == norm_h) return true;

    struct session_hist_layer_val *c = mem_alloc_t(c);
    *c = (struct session_hist_layer_val) {
        .prop = session_hist_prop_height, .layer_id = layer_id,
        .prev = { .f64 = l->shadow_h }, .next = { .f64 = norm_h },
    };
    if (l->visible && l->printable) {
        session_delta_mark_begin();
        float h0 = isinf(l->shadow_h) ? 0.0f : (float) l->shadow_h;
        float h1 = isinf(norm_h) ? 0.0f : (float) norm_h;
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, layer_id),
            .domains = session_light_dom_heights | session_light_dom_walls | session_light_dom_env,
            .inf_height = isinf(norm_h) || isinf(l->shadow_h),
            .max_h = locus_max(h0, h1),
            .box = bbox_nil(),
        });
    }
    return session_push_hist(
            &session_hist_layer_val_ops, c, str_lit("Layer Height"), coalesce_key, sizeof(*c),
            session_topic_layers | session_topic_history, true);
}

static bool session_set_layer_flag(
        map_id layer_id, enum session_hist_layer_prop prop, bool next_val, struct str label)
{
    if (!sess.map) return false;
    const struct map_layer *l = map_layer_c(sess.map, layer_id, nullptr);
    if (!l) return false;

    bool cur = (prop == session_hist_prop_visible) ? l->visible
        : (prop == session_hist_prop_locked ? l->locked : l->printable);
    if (cur == next_val) return true;

    struct session_hist_layer_val *c = mem_alloc_t(c);
    *c = (struct session_hist_layer_val) {
        .prop = prop, .layer_id = layer_id,
        .prev = { .b = cur }, .next = { .b = next_val },
    };
    if (prop == session_hist_prop_visible || prop == session_hist_prop_printable) {
        session_delta_mark_begin();
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, layer_id),
            .domains = session_light_dom_albedo | session_light_dom_walls
                | session_light_dom_heights | session_light_dom_roof,
            .inf_height = isinf(l->shadow_h),
            .max_h = isinf(l->shadow_h) ? 0.0f : (float) l->shadow_h,
            .box = bbox_nil(),
        });
    }
    return session_push_hist(
            &session_hist_layer_val_ops, c, label, 0, sizeof(*c),
            session_topic_layers | session_topic_history, true);
}

bool session_set_layer_visible(map_id layer_id, bool visible)
{
    return session_set_layer_flag(
            layer_id, session_hist_prop_visible, visible, str_lit("Layer Visibility"));
}

bool session_set_layer_locked(map_id layer_id, bool locked)
{
    if (!sess.map) return false;
    const struct map_layer *l = map_layer_c(sess.map, layer_id, nullptr);
    if (!l) return false;
    if (l->locked == locked) return true;
    session_brush_stroke_cancel_impl(true);
    return session_set_layer_flag(
            layer_id, session_hist_prop_locked, locked, str_lit("Layer Lock"));
}

bool session_set_layer_printable(map_id layer_id, bool printable)
{
    return session_set_layer_flag(
            layer_id, session_hist_prop_printable, printable, str_lit("Layer Printable"));
}

bool session_set_active_layer(map_id layer_id)
{
    if (!sess.map) return false;
    struct map_level *lvl = map_active_level(sess.map);
    if (lvl && lvl->active_layer == layer_id) return true;
    if (!map_set_active_layer(sess.map, layer_id)) return false;
    session_emit(session_topic_layers);
    return true;
}
