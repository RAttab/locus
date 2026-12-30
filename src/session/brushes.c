/* brushes.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// add brush
// -----------------------------------------------------------------------------

struct session_hist_add_brush
{
    map_id layer_id, id;
    bool has_id;
    struct map_brush snap;
};

static bool session_hist_add_brush_apply(void *raw, void *doc)
{
    struct session_hist_add_brush *c = raw;
    struct map *m = doc;
    if (c->has_id) return map_restore_brush(m, &c->snap);

    c->id = map_add_brush(m, c->layer_id, &c->snap);
    if (!c->id) return false;
    map_brush_free(&c->snap);
    c->snap = map_brush_clone(map_brush_get_c(m, c->id));
    c->has_id = true;
    return true;
}

static bool session_hist_add_brush_revert(void *raw, void *doc)
{
    struct session_hist_add_brush *c = raw;
    return map_del_entity(doc, c->id);
}

static void session_hist_add_brush_free(void *raw)
{
    struct session_hist_add_brush *c = raw;
    map_brush_free(&c->snap);
    mem_free(c);
}

static size_t session_hist_add_brush_size(const void *raw)
{
    const struct session_hist_add_brush *c = raw;
    return sizeof(*c) + session_brush_mem_bytes(&c->snap);
}

static const struct hist_ops session_hist_add_brush_ops = {
    .apply = session_hist_add_brush_apply,
    .revert = session_hist_add_brush_revert,
    .free = session_hist_add_brush_free,
    .size_bytes = session_hist_add_brush_size,
};

map_id session_add_brush(map_id layer_id, const struct map_brush *src)
{
    if (!sess.map || !src || !map_brush_valid(src)) return map_id_nil;
    if (!map_layer_c(sess.map, layer_id, nullptr)) return map_id_nil;
    if (src->chunks.len > 0 && !bbox_valid(map_brush_bounds(src))) return map_id_nil;

    struct session_hist_add_brush *c = mem_alloc_t(c);
    c->layer_id = layer_id;
    c->snap = map_brush_clone(src);

    session_delta_mark_begin();
    float mh = 0.0f;
    bool inf = false;
    enum session_light_domain dom = session_light_caster_dom(sess.map, layer_id, &mh, &inf);
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, layer_id),
        .domains = dom,
        .inf_height = inf,
        .max_h = mh,
        .box = src->chunks.len ? map_brush_bounds(src) : bbox_nil(),
    });

    if (!session_push_hist(
            &session_hist_add_brush_ops, c, str_lit("Add Brush"), 0, sizeof(*c),
            session_topic_entities | session_topic_history, true))
    {
        return map_id_nil;
    }
    return c->id;
}


// -----------------------------------------------------------------------------
// edit brush props
// -----------------------------------------------------------------------------

struct session_brush_meta_snap
{
    struct strbuf name;
    struct map_asset_ref asset;
    double scale;
    double angle;
    struct rgba tint;
};

struct session_hist_brushes_props
{
    size_t len;
    map_id *ids;
    struct { struct session_brush_meta_snap *prev, *next; } snaps;
};

static struct session_brush_meta_snap session_brush_meta_capture(const struct map_brush *b)
{
    struct session_brush_meta_snap s = {
        .name = strbuf_clone(&b->name),
        .scale = b->scale,
        .angle = b->angle,
        .tint = b->tint,
    };
    map_asset_ref_copy(&s.asset, &b->asset);
    return s;
}

static struct session_brush_meta_snap session_brush_meta_clone(
        const struct session_brush_meta_snap *src)
{
    struct session_brush_meta_snap s = {
        .name = strbuf_clone(&src->name),
        .scale = src->scale,
        .angle = src->angle,
        .tint = src->tint,
    };
    map_asset_ref_copy(&s.asset, &src->asset);
    return s;
}

static void session_brush_meta_free(struct session_brush_meta_snap *s)
{
    strbuf_free(&s->name);
    map_asset_ref_free(&s->asset);
    *s = (struct session_brush_meta_snap) {0};
}

static bool session_apply_brush_meta(
        struct map *m, map_id id, const struct session_brush_meta_snap *src)
{
    struct map_brush *dst = map_brush_get(m, id);
    if (!dst) return false;
    bool tree_diff = !str_eq(strbuf_str(&dst->name), strbuf_str(&src->name))
        || !map_asset_ref_eq(&dst->asset, &src->asset);
    strbuf_set(&dst->name, strbuf_str(&src->name));
    map_asset_ref_copy(&dst->asset, &src->asset);
    dst->scale = src->scale;
    dst->angle = src->angle;
    dst->tint = src->tint;
    m->edit_gen = dst->gen = locus_max(dst->gen, m->edit_gen) + 1U;
    if (tree_diff) map_bump_tree_gen(m);
    return true;
}

static bool session_hist_brushes_props_set(
        struct session_hist_brushes_props *c, struct map *m, bool use_next)
{
    const struct session_brush_meta_snap *src = use_next ? c->snaps.next : c->snaps.prev;
    const struct session_brush_meta_snap *rollback = use_next ? c->snaps.prev : c->snaps.next;
    for (size_t i = 0; i < c->len; ++i) {
        if (!session_apply_brush_meta(m, c->ids[i], &src[i])) {
            for (size_t j = i; j-- > 0; )
                (void) session_apply_brush_meta(m, c->ids[j], &rollback[j]);
            return false;
        }
    }
    return true;
}

static bool session_hist_brushes_props_apply(void *raw, void *doc)
{
    return session_hist_brushes_props_set(raw, doc, true);
}

static bool session_hist_brushes_props_revert(void *raw, void *doc)
{
    return session_hist_brushes_props_set(raw, doc, false);
}

static bool session_hist_brushes_props_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_brushes_props *p = prev_raw;
    struct session_hist_brushes_props *n = next_raw;
    if (p->len != n->len) return false;
    if (memcmp(p->ids, n->ids, p->len * sizeof(*p->ids)) != 0) return false;

    for (size_t i = 0; i < p->len; ++i) session_brush_meta_free(&p->snaps.next[i]);
    mem_free(p->snaps.next);
    p->snaps.next = n->snaps.next;
    n->snaps.next = nullptr;
    return true;
}

static void session_hist_brushes_props_free(void *raw)
{
    struct session_hist_brushes_props *c = raw;
    for (size_t i = 0; i < c->len; ++i) {
        if (c->snaps.prev) session_brush_meta_free(&c->snaps.prev[i]);
        if (c->snaps.next) session_brush_meta_free(&c->snaps.next[i]);
    }
    mem_free(c->snaps.prev);
    mem_free(c->snaps.next);
    mem_free(c->ids);
    mem_free(c);
}

static size_t session_hist_brushes_props_size(const void *raw)
{
    const struct session_hist_brushes_props *c = raw;
    size_t extra = c->len * (sizeof(*c->ids) + 2U * sizeof(*c->snaps.prev));
    for (size_t i = 0; i < c->len; ++i) {
        if (c->snaps.prev)
            extra += c->snaps.prev[i].name.cap + c->snaps.prev[i].asset.uri.cap;
        if (c->snaps.next)
            extra += c->snaps.next[i].name.cap + c->snaps.next[i].asset.uri.cap;
    }
    return sizeof(*c) + extra;
}

static const struct hist_ops session_hist_brushes_props_ops = {
    .apply = session_hist_brushes_props_apply,
    .revert = session_hist_brushes_props_revert,
    .coalesce = session_hist_brushes_props_coalesce,
    .free = session_hist_brushes_props_free,
    .size_bytes = session_hist_brushes_props_size,
};

static bool session_brush_props_valid(
        enum session_brush_prop_mask mask, const struct session_brush_props *props)
{
    if ((mask & session_brush_prop_name) && !map_valid_opt_name(props->name))
        return false;
    if ((mask & session_brush_prop_asset) && !map_asset_ref_valid(&props->asset))
        return false;
    if ((mask & session_brush_prop_scale) && !f64_is_pos(props->scale))
        return false;
    if ((mask & session_brush_prop_angle) && !isfinite(props->angle))
        return false;
    return true;
}

static bool session_brush_props_changed(
        const struct map_brush *cur, enum session_brush_prop_mask mask,
        const struct session_brush_props *props)
{
    if ((mask & session_brush_prop_name) &&
        !str_eq(strbuf_str(&cur->name), props->name))
        return true;
    if ((mask & session_brush_prop_asset) &&
        !map_asset_ref_eq(&cur->asset, &props->asset))
        return true;
    if ((mask & session_brush_prop_scale) && cur->scale != props->scale)
        return true;
    if ((mask & session_brush_prop_angle) && cur->angle != props->angle)
        return true;
    if ((mask & session_brush_prop_tint) && !rgba_eq(cur->tint, props->tint))
        return true;
    return false;
}

static void session_brush_meta_apply_props(
        struct session_brush_meta_snap *dst, enum session_brush_prop_mask mask,
        const struct session_brush_props *props)
{
    if (mask & session_brush_prop_name)  strbuf_set(&dst->name, props->name);
    if (mask & session_brush_prop_asset) map_asset_ref_copy(&dst->asset, &props->asset);
    if (mask & session_brush_prop_scale) dst->scale = props->scale;
    if (mask & session_brush_prop_angle) dst->angle = props->angle;
    if (mask & session_brush_prop_tint)  dst->tint = props->tint;
}

static bool session_push_brushes_props(
        const map_id *ids, size_t len, enum session_brush_prop_mask mask,
        const struct session_brush_props *props,
        uint64_t coalesce_key, struct str label,
        bool emit_now, bool *changed_out)
{
    if (changed_out) *changed_out = false;
    if (!sess.map || !ids || !len || !props) return false;
    if (!session_brush_props_valid(mask, props)) return false;

    if (sess.brush_stroke.active && sess.brush_stroke.created.id != map_id_nil) {
        for (size_t i = 0; i < len; ++i) {
            if (ids[i] == sess.brush_stroke.created.id) {
                session_brush_stroke_cancel_impl(true);
                break;
            }
        }
    }

    locus_cleanup(htable_free) struct htable seen = {0};
    bool any_changed = false;
    for (size_t i = 0; i < len; ++i) {
        const struct map_brush *cur = map_brush_get_c(sess.map, ids[i]);
        if (!cur || !htable_put(&seen, ids[i], 1).ok) return false;
        if (session_brush_props_changed(cur, mask, props)) any_changed = true;
    }
    if (!any_changed) return true;

    struct session_hist_brushes_props *c = mem_alloc_t(c);
    c->len = len;
    c->ids = mem_array_alloc_t(*c->ids, len);
    c->snaps.prev = mem_array_alloc_t(*c->snaps.prev, len);
    c->snaps.next = mem_array_alloc_t(*c->snaps.next, len);
    session_delta_mark_begin();
    for (size_t i = 0; i < len; ++i) {
        c->ids[i] = ids[i];
        c->snaps.prev[i] = session_brush_meta_capture(map_brush_get_c(sess.map, ids[i]));
        c->snaps.next[i] = session_brush_meta_clone(&c->snaps.prev[i]);
        session_brush_meta_apply_props(&c->snaps.next[i], mask, props);

        session_val_track(c->ids[i]);
        const struct map_brush *cur = map_brush_get_c(sess.map, c->ids[i]);
        float mh = 0.0f;
        bool inf = false;
        enum session_light_domain dom = session_light_caster_dom(
                sess.map, cur->layer_id, &mh, &inf);
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, c->ids[i]),
            .domains = dom,
            .inf_height = inf,
            .max_h = mh,
            .box = cur->chunks.len ? map_brush_bounds(cur) : bbox_nil(),
        });
    }

    struct str lbl = label.len ? label : str_lit("Edit Brushes");
    bool ok = session_push_hist(
            &session_hist_brushes_props_ops, c, lbl, coalesce_key, sizeof(*c),
            session_topic_entities | session_topic_history, emit_now);
    if (ok && changed_out) *changed_out = true;
    return ok;
}

bool session_set_brushes_props(
        const map_id *ids, size_t len, enum session_brush_prop_mask mask,
        const struct session_brush_props *props,
        uint64_t coalesce_key, struct str label)
{
    return session_push_brushes_props(
            ids, len, mask, props, coalesce_key, label, true, nullptr);
}


// -----------------------------------------------------------------------------
// live brush stroke & atomic XOR+RLE history
// -----------------------------------------------------------------------------

struct session_brush_delta_item
{
    map_id brush_id;
    struct map_brush_delta delta;
};

struct session_hist_brush_stroke
{
    struct { map_id id; struct map_brush snap; } created;
    arr(struct session_brush_delta_item) items;
};

static bool session_hist_brush_stroke_apply(void *raw, void *doc)
{
    struct session_hist_brush_stroke *c = raw;
    struct map *m = doc;

    if (c->created.id != map_id_nil && !map_restore_brush(m, &c->created.snap))
        return false;

    size_t i = 0;
    for (; i < c->items.len; ++i) {
        struct map_brush *br = map_brush_get(m, c->items.v[i].brush_id);
        if (!br || !map_brush_delta_apply(br, &c->items.v[i].delta)) goto fail;
    }
    return true;

fail:
    for (size_t j = i; j-- > 0; ) {
        if (c->items.v[j].brush_id == c->created.id) continue;
        struct map_brush *br = map_brush_get(m, c->items.v[j].brush_id);
        if (br) (void) map_brush_delta_apply(br, &c->items.v[j].delta);
    }
    if (c->created.id != map_id_nil) (void) map_del_entity(m, c->created.id);
    return false;
}

static bool session_hist_brush_stroke_revert(void *raw, void *doc)
{
    struct session_hist_brush_stroke *c = raw;
    struct map *m = doc;

    size_t rollback_from = c->items.len;
    for (size_t i = c->items.len; i > 0; --i) {
        size_t ix = i - 1;
        if (c->items.v[ix].brush_id == c->created.id) continue;
        struct map_brush *br = map_brush_get(m, c->items.v[ix].brush_id);
        if (!br || !map_brush_delta_apply(br, &c->items.v[ix].delta)) {
            rollback_from = i;
            goto fail;
        }
    }
    if (c->created.id != map_id_nil && !map_del_entity(m, c->created.id)) {
        rollback_from = 0;
        goto fail;
    }
    return true;

fail:
    for (size_t j = rollback_from; j < c->items.len; ++j) {
        if (c->items.v[j].brush_id == c->created.id) continue;
        struct map_brush *br = map_brush_get(m, c->items.v[j].brush_id);
        if (br) (void) map_brush_delta_apply(br, &c->items.v[j].delta);
    }
    return false;
}

static void session_hist_brush_stroke_free(void *raw)
{
    struct session_hist_brush_stroke *c = raw;
    if (c->created.id != map_id_nil) map_brush_free(&c->created.snap);
    for (size_t i = 0; i < c->items.len; ++i)
        map_brush_delta_free(&c->items.v[i].delta);
    arr_free(&c->items);
    mem_free(c);
}

static size_t session_hist_brush_stroke_size(const void *raw)
{
    const struct session_hist_brush_stroke *c = raw;
    size_t total = sizeof(*c) + c->items.cap * sizeof(*c->items.v);
    if (c->created.id != map_id_nil)
        total += session_brush_mem_bytes(&c->created.snap);
    for (size_t i = 0; i < c->items.len; ++i)
        total += map_brush_delta_bytes(&c->items.v[i].delta);
    return total;
}

static const struct hist_ops session_hist_brush_stroke_ops = {
    .apply = session_hist_brush_stroke_apply,
    .revert = session_hist_brush_stroke_revert,
    .free = session_hist_brush_stroke_free,
    .size_bytes = session_hist_brush_stroke_size,
};

static void session_brush_stroke_clear_buffers(void)
{
    map_brush_free(&sess.brush_stroke.created.snap);
    for (size_t i = 0; i < sess.brush_stroke.targets.len; ++i)
        map_brush_stroke_free(&sess.brush_stroke.targets.v[i].stroke);
    arr_free(&sess.brush_stroke.targets);
    sess.brush_stroke = (typeof(sess.brush_stroke)) {0};
}

static void session_brush_stroke_cancel_impl(bool emit)
{
    if (!sess.init || !sess.brush_stroke.active) return;

    bool need_emit = emit &&
        (sess.brush_stroke.created.id != map_id_nil || sess.brush_stroke.dirty);

    if (sess.map) {
        if (sess.brush_stroke.created.id != map_id_nil) {
            (void) map_del_entity(sess.map, sess.brush_stroke.created.id);
        }
        else {
            for (size_t i = 0; i < sess.brush_stroke.targets.len; ++i) {
                struct session_brush_stroke_target *t = &sess.brush_stroke.targets.v[i];
                struct map_brush *br = map_brush_get(sess.map, t->brush_id);
                if (br) map_brush_stroke_rollback(br, &t->stroke);
            }
        }
    }

    map_id cancel_layer = sess.brush_stroke.layer_id;
    session_brush_stroke_clear_buffers();
    if (need_emit) {
        assert(map_validate(sess.map));
        float mh = 0.0f;
        bool inf = false;
        enum session_light_domain dom = session_light_caster_dom(
                sess.map, cancel_layer, &mh, &inf);
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, cancel_layer),
            .domains = dom,
            .inf_height = inf,
            .max_h = mh,
            .box = bbox_nil(),
        });
        session_emit(session_topic_entities);
    }
}

void session_brush_stroke_cancel(void)
{
    session_brush_stroke_cancel_impl(true);
}

bool session_brush_stroke_active(void)
{
    return sess.init && sess.brush_stroke.active;
}

static bool session_brush_layer_editable(map_id layer_id, const struct map_layer **out_lyr)
{
    const struct map_level *lvl = nullptr;
    const struct map_layer *lyr = map_layer_c(sess.map, layer_id, &lvl);
    if (!lyr || !lvl || lvl->id != sess.map->active_level || lyr->locked)
        return false;
    if (out_lyr) *out_lyr = lyr;
    return true;
}

map_id session_brush_stroke_begin(
        map_id layer_id, map_id opt_brush_id,
        const struct map_brush *opt_create_src, bool all_layer_masks)
{
    if (!sess.init || !sess.map) return map_id_nil;

    if (all_layer_masks) {
        if (opt_brush_id != map_id_nil || opt_create_src != nullptr)
            return map_id_nil;
        const struct map_layer *lyr = nullptr;
        if (!session_brush_layer_editable(layer_id, &lyr)) return map_id_nil;
        bool has_brush = false;
        map_id created_id = sess.brush_stroke.active ? sess.brush_stroke.created.id : map_id_nil;
        for (size_t i = 0; i < lyr->items.len; ++i) {
            map_id id = lyr->items.v[i];
            if (map_id_kind(id) == map_kind_brush && id != created_id) {
                has_brush = true;
                break;
            }
        }
        if (!has_brush) return map_id_nil;

        if (sess.brush_stroke.active) session_brush_stroke_cancel_impl(true);
        lyr = map_layer_c(sess.map, layer_id, nullptr);
        if (!lyr) return map_id_nil;
        for (size_t i = 0; i < lyr->items.len; ++i) {
            map_id id = lyr->items.v[i];
            if (map_id_kind(id) != map_kind_brush) continue;
            arr_push(&sess.brush_stroke.targets, ((struct session_brush_stroke_target) {
                .brush_id = id,
            }));
        }
        if (!sess.brush_stroke.targets.len) return map_id_nil;

        sess.brush_stroke.active = true;
        sess.brush_stroke.layer_id = layer_id;
        return sess.brush_stroke.targets.v[0].brush_id;
    }

    if (opt_brush_id != map_id_nil) {
        if (sess.brush_stroke.active && opt_brush_id == sess.brush_stroke.created.id)
            return map_id_nil;
        const struct map_brush *br = map_brush_get_c(sess.map, opt_brush_id);
        if (!br) return map_id_nil;
        if (layer_id != map_id_nil && br->layer_id != layer_id) return map_id_nil;
        if (!session_brush_layer_editable(br->layer_id, nullptr)) return map_id_nil;

        if (sess.brush_stroke.active) session_brush_stroke_cancel_impl(true);
        br = map_brush_get_c(sess.map, opt_brush_id);
        if (!br) return map_id_nil;

        arr_push(&sess.brush_stroke.targets, ((struct session_brush_stroke_target) {
            .brush_id = opt_brush_id,
        }));
        sess.brush_stroke.active = true;
        sess.brush_stroke.layer_id = br->layer_id;
        return opt_brush_id;
    }

    if (!opt_create_src || !map_brush_valid(opt_create_src)) return map_id_nil;
    if (opt_create_src->chunks.len > 0 && !bbox_valid(map_brush_bounds(opt_create_src)))
        return map_id_nil;
    if (!session_brush_layer_editable(layer_id, nullptr)) return map_id_nil;

    if (sess.brush_stroke.active) session_brush_stroke_cancel_impl(true);

    map_id created = map_add_brush(sess.map, layer_id, opt_create_src);
    if (!created) return map_id_nil;

    arr_push(&sess.brush_stroke.targets, ((struct session_brush_stroke_target) {
        .brush_id = created,
    }));
    sess.brush_stroke.active = true;
    sess.brush_stroke.layer_id = layer_id;
    sess.brush_stroke.created.id = created;
    sess.brush_stroke.created.snap = map_brush_clone(map_brush_get_c(sess.map, created));

    session_emit(session_topic_entities);
    return created;
}

bool session_brush_stroke_dab(struct pt world, const struct map_brush_dab *dab)
{
    if (!sess.init || !sess.map || !sess.brush_stroke.active || !dab) return false;

    for (size_t i = 0; i < sess.brush_stroke.targets.len; ++i) {
        if (!map_brush_get(sess.map, sess.brush_stroke.targets.v[i].brush_id))
            return false;
    }

    bool any_changed = false;
    bool ok = true;
    for (size_t i = 0; i < sess.brush_stroke.targets.len; ++i) {
        struct session_brush_stroke_target *t = &sess.brush_stroke.targets.v[i];
        struct map_brush *br = map_brush_get(sess.map, t->brush_id);
        uint64_t gen_before = br->gen;
        ok = map_brush_dab_apply(br, &t->stroke, world, dab);
        if (br->gen != gen_before) any_changed = true;
        if (!ok) break;
    }

    if (any_changed) {
        sess.brush_stroke.dirty = true;
        float mh = 0.0f;
        bool inf = false;
        enum session_light_domain dom = session_light_caster_dom(
                sess.map, sess.brush_stroke.layer_id, &mh, &inf);
        double r = locus_max(dab->radius, 0.5);
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, sess.brush_stroke.layer_id),
            .domains = dom,
            .inf_height = inf,
            .max_h = mh,
            .box = make_bbox(world.x - r, world.y - r, world.x + r, world.y + r),
        });
        session_emit(session_topic_entities);
    }
    return ok;
}

bool session_brush_stroke_seg(
        struct pt from, struct pt to, const struct map_brush_dab *dab, double *acc_dist)
{
    if (!sess.init || !sess.map || !sess.brush_stroke.active || !dab) return false;

    double start_acc = acc_dist ? *acc_dist : 0.0;
    if (!isfinite(start_acc) || start_acc < 0.0) return false;

    for (size_t i = 0; i < sess.brush_stroke.targets.len; ++i) {
        if (!map_brush_get(sess.map, sess.brush_stroke.targets.v[i].brush_id))
            return false;
    }

    double end_acc = start_acc;
    bool any_changed = false;
    bool ok = true;
    for (size_t i = 0; i < sess.brush_stroke.targets.len; ++i) {
        struct session_brush_stroke_target *t = &sess.brush_stroke.targets.v[i];
        struct map_brush *br = map_brush_get(sess.map, t->brush_id);
        uint64_t gen_before = br->gen;
        double target_acc = start_acc;
        ok = map_brush_stroke_seg(br, &t->stroke, from, to, dab, &target_acc);
        if (br->gen != gen_before) any_changed = true;
        if (!ok) break;
        end_acc = target_acc;
    }

    if (ok && acc_dist) *acc_dist = end_acc;
    if (any_changed) {
        sess.brush_stroke.dirty = true;
        float mh = 0.0f;
        bool inf = false;
        enum session_light_domain dom = session_light_caster_dom(
                sess.map, sess.brush_stroke.layer_id, &mh, &inf);
        double r = locus_max(dab->radius, 0.5);
        struct pt pts[2] = { from, to };
        struct bbox seg_bb = bbox_pad(bbox_from_pts(pts, 2), r);
        session_record_light_edit((struct session_light_edit) {
            .level_id = map_entity_level_id(sess.map, sess.brush_stroke.layer_id),
            .domains = dom,
            .inf_height = inf,
            .max_h = mh,
            .box = seg_bb,
        });
        session_emit(session_topic_entities);
    }
    return ok;
}

hist_id session_brush_stroke_commit(struct str label)
{
    if (!sess.init || !sess.map || !sess.hist || !sess.brush_stroke.active)
        return hist_id_nil;

    if (sess.brush_stroke.created.id != map_id_nil) {
        struct map_brush *br = map_brush_get(sess.map, sess.brush_stroke.created.id);
        if (br) (void) map_brush_prune_empty(br);
        if (!br || br->chunks.len == 0) {
            map_id tmp_id = sess.brush_stroke.created.id;
            session_brush_stroke_clear_buffers();
            if (br) (void) map_del_entity(sess.map, tmp_id);
            assert(map_validate(sess.map));
            session_emit(session_topic_entities);
            return hist_id_nil;
        }
    }

    struct session_hist_brush_stroke *c = mem_alloc_t(c);

    for (size_t i = 0; i < sess.brush_stroke.targets.len; ++i) {
        struct session_brush_stroke_target *t = &sess.brush_stroke.targets.v[i];
        struct map_brush *br = map_brush_get(sess.map, t->brush_id);
        if (!br) goto fail;
        (void) map_brush_prune_empty(br);

        struct map_brush_delta delta = {0};
        if (!map_brush_stroke_finish(br, &t->stroke, &delta)) {
            map_brush_delta_free(&delta);
            goto fail;
        }
        if (!map_brush_delta_empty(&delta)) {
            arr_push(&c->items, ((struct session_brush_delta_item) {
                .brush_id = t->brush_id,
                .delta = delta,
            }));
        }
        else {
            map_brush_delta_free(&delta);
        }
    }

    map_id stroke_layer = sess.brush_stroke.layer_id;
    c->created.id = sess.brush_stroke.created.id;
    c->created.snap = sess.brush_stroke.created.snap;
    sess.brush_stroke.created.snap = (struct map_brush) {0};
    session_brush_stroke_clear_buffers();

    if (c->created.id == map_id_nil && c->items.len == 0) {
        session_hist_brush_stroke_free(c);
        return hist_id_nil;
    }

    session_delta_mark_begin();
    float mh = 0.0f;
    bool inf = false;
    enum session_light_domain dom = session_light_caster_dom(
            sess.map, stroke_layer, &mh, &inf);
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, stroke_layer),
        .domains = dom,
        .inf_height = inf,
        .max_h = mh,
        .box = bbox_nil(),
    });

    struct str lbl = label.len ? label : str_lit("Brush Stroke");
    return session_push_hist_applied(
            &session_hist_brush_stroke_ops, c, lbl, 0, sizeof(*c),
            session_topic_entities | session_topic_history, true);

fail:
    session_hist_brush_stroke_free(c);
    session_brush_stroke_cancel_impl(true);
    return hist_id_nil;
}
