/* bundle_stamp.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/




// -----------------------------------------------------------------------------
// stamp
// -----------------------------------------------------------------------------

static map_id map_bundle_resolve_layer(
        const struct map_level *lvl, map_id src_layer_id, struct str layer_name,
        bool prefer_src, map_id fallback_id)
{
    if (prefer_src && src_layer_id != map_id_nil &&
        map_level_find_layer(lvl, src_layer_id))
        return src_layer_id;

    map_id hit = map_level_find_layer_by_name(lvl, layer_name, map_id_nil);
    if (hit != map_id_nil) return hit;

    static const struct { struct str a, b; } aliases[] = {
        { str_lit("Low Objects"),  str_lit("Low Props")  },
        { str_lit("Mid Objects"),  str_lit("Mid Props")  },
        { str_lit("Tall Objects"), str_lit("Tall Props") },
    };
    for (size_t i = 0; i < array_len(aliases); ++i) {
        struct str alt = str_nil();
        if (str_eq_ci(layer_name, aliases[i].a)) alt = aliases[i].b;
        else if (str_eq_ci(layer_name, aliases[i].b)) alt = aliases[i].a;
        if (alt.len) {
            hit = map_level_find_layer_by_name(lvl, alt, map_id_nil);
            if (hit != map_id_nil) return hit;
        }
    }
    return fallback_id;
}

static bool map_bundle_xform_pt(
        struct pt p, struct pt origin, struct map_bundle_stamp_opts opts,
        double scale, double ca, double sa, struct pt *out)
{
    if (!opts.flip.x && !opts.flip.y && scale == 1.0 && opts.angle == 0.0) {
        if (pt_eq(origin, opts.pos)) { *out = p; return true; }
        struct pt next = pt_add(p, pt_sub(opts.pos, origin));
        if (!pt_finite(next)) return false;
        *out = next;
        return true;
    }

    struct pt r = pt_sub(p, origin);
    if (opts.flip.x) r.x = -r.x;
    if (opts.flip.y) r.y = -r.y;
    r = pt_scale(r, scale);
    if (opts.angle != 0.0) r = pt_rot(r, ca, sa);
    struct pt next = pt_add(opts.pos, r);
    if (!pt_finite(next)) return false;
    *out = next;
    return true;
}

static bool map_bundle_xform_curve(
        struct map_curve *c, struct pt origin, struct map_bundle_stamp_opts opts,
        double scale)
{
    if (!map_curve_flip(c, origin, opts.flip.x, opts.flip.y)) return false;
    struct pt d = pt_sub(opts.pos, origin);
    if (!pt_finite(d) || !map_curve_shift(c, d.x, d.y)) return false;
    return map_curve_transform(c, opts.pos, opts.angle, scale);
}

static map_id map_bundle_stamp_leaf(
        struct map *m, const struct map_level *lvl,
        const struct map_bundle *b, const struct map_bundle_item *it,
        const map_id *new_ids, struct map_bundle_stamp_opts opts,
        double scale, double ca, double sa, map_id fallback_id)
{
    map_id layer_id = map_bundle_resolve_layer(
            lvl, it->src_layer_id, strbuf_str(&it->layer_name),
            opts.prefer_src_layer_id, fallback_id);
    bool flip_odd = (opts.flip.x != opts.flip.y);

    switch (it->kind)
    {
    case map_kind_object: {
        locus_cleanup(map_object_free) struct map_object o = map_object_clone(&it->object);
        if (!map_bundle_xform_pt(o.pos, b->origin, opts, scale, ca, sa, &o.pos))
            return map_id_nil;
        o.scale *= scale;
        if (opts.flip.x) { o.angle = -o.angle; o.flip.x = !o.flip.x; }
        if (opts.flip.y) { o.angle = -o.angle; o.flip.y = !o.flip.y; }
        o.angle += opts.angle;
        return map_add_object(m, layer_id, &o);
    }
    case map_kind_text: {
        locus_cleanup(map_text_free) struct map_text t = map_text_clone(&it->text);
        if (!map_bundle_xform_pt(t.pos, b->origin, opts, scale, ca, sa, &t.pos))
            return map_id_nil;
        double nsz = locus_bound(
                t.font.size * scale, map_text_min_size, map_text_max_size);
        double ratio = nsz / t.font.size;
        t.font.size = nsz;
        if (t.cached_dim.w > 0.0) t.cached_dim.w *= ratio;
        if (t.cached_dim.h > 0.0) t.cached_dim.h *= ratio;
        if (flip_odd) t.angle = -t.angle;
        t.angle += opts.angle;
        return map_add_text(m, layer_id, &t);
    }
    case map_kind_path: {
        locus_cleanup(map_path_free) struct map_path p = map_path_clone(&it->path);
        if (!map_bundle_xform_curve(&p.curve, b->origin, opts, scale))
            return map_id_nil;
        if (flip_odd) p.style.flip = !p.style.flip;
        return map_add_path(m, layer_id, &p);
    }
    case map_kind_wall: {
        locus_cleanup(map_wall_free) struct map_wall w = map_wall_clone(&it->wall);
        if (!map_bundle_xform_curve(&w.curve, b->origin, opts, scale))
            return map_id_nil;
        if (flip_odd) w.style.flip = !w.style.flip;
        return map_add_wall(m, layer_id, &w);
    }
    case map_kind_portal: {
        locus_cleanup(map_portal_free) struct map_portal p = map_portal_clone(&it->portal);
        p.scale *= scale;
        if (it->host_local_id == 0) {
            if (!map_bundle_xform_pt(p.pos, b->origin, opts, scale, ca, sa, &p.pos))
                return map_id_nil;
            if (opts.flip.x) { p.angle = f64_pi - p.angle; p.flipped = !p.flipped; }
            if (opts.flip.y) { p.angle = -p.angle; p.flipped = !p.flipped; }
            p.angle += opts.angle;
            return map_add_portal(m, layer_id, &p);
        }
        map_id host_new = new_ids[it->host_local_id];
        if (map_id_kind(host_new) == map_kind_area) {
            const struct map_area *area = map_area_get_c(m, host_new);
            if (!area || it->area_op_ix >= area->ops.len) return map_id_nil;
            host_new = area->ops.v[it->area_op_ix].id;
        }
        p.host.id = host_new;
        p.host.offset *= scale;
        if (flip_odd) { p.host.offset = -p.host.offset; p.flipped = !p.flipped; }
        return map_add_portal(m, layer_id, &p);
    }
    case map_kind_area: {
        locus_cleanup(map_area_free) struct map_area a = map_area_clone(&it->area);
        if (!map_bundle_xform_pt(a.origin, b->origin, opts, scale, ca, sa, &a.origin))
            return map_id_nil;
        for (size_t r = 0; r < a.rings.len; ++r) {
            if (!map_bundle_xform_curve(&a.rings.v[r].curve, b->origin, opts, scale))
                return map_id_nil;
        }
        for (size_t j = 0; j < a.ops.len; ++j) {
            struct map_area_op *op = &a.ops.v[j];
            op->layer_id = map_bundle_resolve_layer(
                    lvl, op->layer_id, strbuf_str(&it->op_layer_names.v[j]),
                    opts.prefer_src_layer_id, fallback_id);
            if (op->kind == map_area_op_floor) {
                if (flip_odd) {
                    op->floor.rotation = -op->floor.rotation;
                    op->floor.border.flip = !op->floor.border.flip;
                }
                op->floor.rotation += opts.angle;
            }
            else if (op->kind == map_area_op_wall && flip_odd) {
                op->wall.flip = !op->wall.flip;
            }
            else if (op->kind == map_area_op_path && flip_odd) {
                op->path.flip = !op->path.flip;
            }
        }
        return map_add_area(m, lvl->id, &a);
    }
    default: { return map_id_nil; }
    }
}

static void map_bundle_rollback(struct map *m, const map_id_arr *created)
{
    for (size_t i = created->len; i > 0; --i) {
        map_id id = created->v[i - 1];
        if (map_id_kind(id) == map_kind_group) (void) map_ungroup(m, id);
    }
    for (size_t i = created->len; i > 0; --i) {
        map_id id = created->v[i - 1];
        if (map_id_kind(id) == map_kind_portal) (void) map_del_entity(m, id);
    }
    for (size_t i = created->len; i > 0; --i) {
        map_id id = created->v[i - 1];
        enum map_kind k = map_id_kind(id);
        if (k != map_kind_group && k != map_kind_portal)
            (void) map_del_entity(m, id);
    }
}

static bool map_bundle_stamp_groups(
        struct map *m, const struct map_bundle *b, map_id lvl_id,
        struct map_bundle_stamp_opts opts, map_id *new_ids, map_id_arr *created,
        map_id_arr *out_top)
{
    for (size_t idx = b->items.len; idx > 0; --idx) {
        const struct map_bundle_item *it = &b->items.v[idx - 1];
        if (it->kind != map_kind_group) continue;

        locus_cleanup(arr_cleanup) map_id_arr mems = {0};
        for (size_t k = 0; k < b->items.len; ++k) {
            if (b->items.v[k].group_local_id == it->local_id)
                arr_push(&mems, new_ids[b->items.v[k].local_id]);
        }

        map_id gid = map_add_group(
                m, lvl_id, strbuf_str(&it->group.name), map_id_nil, mems.v, mems.len);
        if (gid == map_id_nil) return false;
        new_ids[it->local_id] = gid;
        arr_push(created, gid);
    }

    locus_cleanup(arr_cleanup) map_id_arr top_groupable = {0};
    for (size_t i = 0; i < b->items.len; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        if (it->group_local_id != 0) continue;
        map_id nid = new_ids[it->local_id];
        if (it->kind == map_kind_area) {
            arr_push(out_top, nid);
            continue;
        }
        if (it->kind == map_kind_portal && it->host_local_id != 0 &&
            b->items.v[it->host_local_id - 1].kind == map_kind_area)
            continue;
        arr_push(&top_groupable, nid);
    }

    bool single_root_group = (top_groupable.len == 1 &&
                              map_id_kind(top_groupable.v[0]) == map_kind_group);
    if (opts.wrap_as_group && single_root_group) {
        if (!strbuf_empty(&b->name)) {
            struct map_group *g = map_group_get(m, top_groupable.v[0]);
            if (g) strbuf_set(&g->name, strbuf_str(&b->name));
        }
        arr_push(out_top, top_groupable.v[0]);
    }
    else if (opts.wrap_as_group && top_groupable.len > 0) {
        map_id wrap_id = map_add_group(
                m, lvl_id, strbuf_str(&b->name), map_id_nil,
                top_groupable.v, top_groupable.len);
        if (wrap_id == map_id_nil) return false;
        arr_push(created, wrap_id);
        arr_push(out_top, wrap_id);
    }
    else {
        for (size_t i = 0; i < top_groupable.len; ++i)
            arr_push(out_top, top_groupable.v[i]);
    }

    if (opts.parent_group_id != map_id_nil && top_groupable.len > 0) {
        struct map_group *pg = map_group_get(m, opts.parent_group_id);
        if (!pg) return false;
        uint32_t pd = map_group_ancestor_depth(m, opts.parent_group_id);
        for (size_t i = 0; i < out_top->len; ++i) {
            map_id tid = out_top->v[i];
            if (map_id_kind(tid) == map_kind_area) continue;
            if (map_id_kind(tid) == map_kind_group) {
                uint32_t sh = map_group_subtree_height(m, tid, 0);
                if (pd + sh > map_group_max_depth) return false;
            }
        }
        for (size_t i = 0; i < out_top->len; ++i) {
            map_id tid = out_top->v[i];
            if (map_id_kind(tid) == map_kind_area) continue;
            map_id *gp = map_entity_group_ptr(m, tid);
            assert(gp);
            *gp = opts.parent_group_id;
            map_group_members_push_unique(pg, tid);
        }
        map_sync_group_chain_spatial(m, opts.parent_group_id);
    }
    return true;
}

bool map_bundle_stamp(
        struct map *m, const struct map_bundle *b,
        struct map_bundle_stamp_opts opts,
        map_id_arr *out_top_ids, map_id_arr *out_all_ids)
{
    assert(m);
    if (out_top_ids) arr_clear(out_top_ids);
    if (out_all_ids) arr_clear(out_all_ids);
    if (!b || !map_bundle_valid(b) || !pt_finite(opts.pos) || !isfinite(opts.angle))
        return false;

    double scale = (opts.scale == 0.0) ? 1.0 : opts.scale;
    if (!f64_is_pos(scale)) return false;

    struct map_level *lvl = map_active_level(m);
    if (!lvl) return false;

    map_id fallback_id = opts.fallback_layer_id
        ? opts.fallback_layer_id : lvl->active_layer;
    if (!map_level_find_layer(lvl, fallback_id)) return false;

    if (opts.parent_group_id != map_id_nil &&
        (map_id_kind(opts.parent_group_id) != map_kind_group ||
         map_entity_level_id(m, opts.parent_group_id) != lvl->id))
        return false;

    locus_cleanup(arr_cleanup) map_id_arr new_ids = {0};
    locus_cleanup(arr_cleanup) map_id_arr created = {0};
    locus_cleanup(arr_cleanup) map_id_arr top_ids = {0};
    arr_resize(&new_ids, b->items.len + 1);

    double ca = (opts.angle != 0.0) ? cos(opts.angle) : 1.0;
    double sa = (opts.angle != 0.0) ? sin(opts.angle) : 0.0;

    for (size_t i = 0; i < b->items.len; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        if (it->kind == map_kind_group) continue;
        map_id nid = map_bundle_stamp_leaf(
                m, lvl, b, it, new_ids.v, opts, scale, ca, sa, fallback_id);
        if (nid == map_id_nil) {
            map_bundle_rollback(m, &created);
            return false;
        }
        new_ids.v[it->local_id] = nid;
        arr_push(&created, nid);
    }

    if (!map_bundle_stamp_groups(
            m, b, lvl->id, opts, new_ids.v, &created, &top_ids))
    {
        map_bundle_rollback(m, &created);
        return false;
    }

    if (out_top_ids) arr_append(out_top_ids, top_ids.v, top_ids.len);
    if (out_all_ids) arr_append(out_all_ids, created.v, created.len);
    return true;
}
