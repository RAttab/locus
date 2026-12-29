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

bool map_bundle_xform_pt(
        struct pt p, struct pt origin, struct map_bundle_stamp_opts opts,
        double scale, double ca, double sa, struct pt *out)
{
    if (!out || !pt_finite(p) || !pt_finite(origin) || !pt_finite(opts.pos) ||
        !f64_is_pos(scale) || !isfinite(ca) || !isfinite(sa))
        return false;

    if (!opts.flip.x && !opts.flip.y && scale == 1.0 && opts.angle == 0.0) {
        if (pt_eq(origin, opts.pos)) { *out = p; return true; }
        struct pt next = pt_add(opts.pos, pt_sub(p, origin));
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

bool map_bundle_xform_curve(
        struct map_curve *c, struct pt origin, struct map_bundle_stamp_opts opts,
        double scale)
{
    if (!map_curve_valid(c) || !pt_finite(origin) || !pt_finite(opts.pos) ||
        !isfinite(opts.angle) || !f64_is_pos(scale))
        return false;
    if (!opts.flip.x && !opts.flip.y && scale == 1.0 && opts.angle == 0.0 &&
        pt_eq(origin, opts.pos))
        return true;

    double ca = (opts.angle != 0.0) ? cos(opts.angle) : 1.0;
    double sa = (opts.angle != 0.0) ? sin(opts.angle) : 0.0;
    bool flip_odd = (opts.flip.x != opts.flip.y);

    locus_cleanup(map_curve_free) struct map_curve copy = map_curve_clone(c);
    for (size_t i = 0; i < copy.pts.len; ++i) {
        if (!map_bundle_xform_pt(
                copy.pts.v[i].pos, origin, opts, scale, ca, sa, &copy.pts.v[i].pos))
            return false;
        if (copy.pts.v[i].fillet > 0.0) {
            double nf = copy.pts.v[i].fillet * scale;
            if (!isfinite(nf) || nf < 0.0) return false;
            copy.pts.v[i].fillet = nf;
        }
    }

    size_t seg_count = map_curve_seg_count(&copy);
    for (size_t i = 0; i < seg_count; ++i) {
        struct map_curve_seg *s = &copy.segs.v[i];
        if (s->kind == map_seg_bulge && flip_odd)
            s->bulge = -s->bulge;
        if ((s->kind == map_seg_quad || s->kind == map_seg_cubic) &&
            !map_bundle_xform_pt(s->c1, origin, opts, scale, ca, sa, &s->c1))
            return false;
        if (s->kind == map_seg_cubic &&
            !map_bundle_xform_pt(s->c2, origin, opts, scale, ca, sa, &s->c2))
            return false;
    }

    map_curve_free(c);
    *c = copy;
    copy = (struct map_curve) {0};
    return true;
}

struct map_bundle_stamp_ctx
{
    struct map *m;
    const struct map_level *lvl;
    const struct map_bundle *b;
    const map_id *new_ids;
    struct map_bundle_stamp_opts opts;
    double scale;
    double ca;
    double sa;
    map_id fallback_id;
    bool flip_odd;
};

static map_id map_bundle_stamp_portal(
        const struct map_bundle_stamp_ctx *sc,
        const struct map_bundle_item *it, map_id layer_id)
{
    locus_cleanup(map_portal_free) struct map_portal p = map_portal_clone(&it->portal);
    p.scale *= sc->scale;
    if (it->host_local_id == 0) {
        if (!map_bundle_xform_pt(
                p.pos, sc->b->origin, sc->opts, sc->scale, sc->ca, sc->sa, &p.pos))
            return map_id_nil;
        if (sc->opts.flip.x) { p.angle = f64_pi - p.angle; p.flipped = !p.flipped; }
        if (sc->opts.flip.y) { p.angle = -p.angle; p.flipped = !p.flipped; }
        p.angle += sc->opts.angle;
        return map_add_portal(sc->m, layer_id, &p);
    }

    map_id host_new = sc->new_ids[it->host_local_id];
    if (map_id_kind(host_new) == map_kind_area) {
        const struct map_area *area = map_area_get_c(sc->m, host_new);
        if (!area || it->area_op_ix >= area->ops.len) return map_id_nil;
        host_new = area->ops.v[it->area_op_ix].id;
    }
    p.host.id = host_new;
    p.host.offset *= sc->scale;
    if (sc->flip_odd) { p.host.offset = -p.host.offset; p.flipped = !p.flipped; }
    return map_add_portal(sc->m, layer_id, &p);
}

static map_id map_bundle_stamp_area(
        const struct map_bundle_stamp_ctx *sc, const struct map_bundle_item *it)
{
    locus_cleanup(map_area_free) struct map_area a = map_area_clone(&it->area);
    if (!map_bundle_xform_pt(
            a.origin, sc->b->origin, sc->opts, sc->scale, sc->ca, sc->sa, &a.origin))
        return map_id_nil;
    for (size_t r = 0; r < a.rings.len; ++r) {
        if (!map_bundle_xform_curve(
                &a.rings.v[r].curve, sc->b->origin, sc->opts, sc->scale))
            return map_id_nil;
    }
    for (size_t j = 0; j < a.ops.len; ++j) {
        struct map_area_op *op = &a.ops.v[j];
        op->layer_id = map_bundle_resolve_layer(
                sc->lvl, op->layer_id, strbuf_str(&it->op_layer_names.v[j]),
                sc->opts.prefer_src_layer_id, sc->fallback_id);
        if (op->kind == map_area_op_floor) {
            if (sc->flip_odd) {
                op->floor.rotation = -op->floor.rotation;
                op->floor.border.flip = !op->floor.border.flip;
            }
            op->floor.rotation += sc->opts.angle;
        }
        else if (op->kind == map_area_op_wall && sc->flip_odd) {
            op->wall.flip = !op->wall.flip;
        }
        else if (op->kind == map_area_op_path && sc->flip_odd) {
            op->path.flip = !op->path.flip;
        }
    }
    return map_add_area(sc->m, sc->lvl->id, &a);
}

static map_id map_bundle_stamp_leaf(
        const struct map_bundle_stamp_ctx *sc, const struct map_bundle_item *it)
{
    map_id layer_id = map_bundle_resolve_layer(
            sc->lvl, it->src_layer_id, strbuf_str(&it->layer_name),
            sc->opts.prefer_src_layer_id, sc->fallback_id);

    switch (it->kind)
    {
    case map_kind_object: {
        locus_cleanup(map_object_free) struct map_object o = map_object_clone(&it->object);
        if (!map_bundle_xform_pt(
                o.pos, sc->b->origin, sc->opts, sc->scale, sc->ca, sc->sa, &o.pos))
            return map_id_nil;
        o.scale *= sc->scale;
        if (sc->opts.flip.x) { o.angle = -o.angle; o.flip.x = !o.flip.x; }
        if (sc->opts.flip.y) { o.angle = -o.angle; o.flip.y = !o.flip.y; }
        o.angle += sc->opts.angle;
        return map_add_object(sc->m, layer_id, &o);
    }
    case map_kind_text: {
        locus_cleanup(map_text_free) struct map_text t = map_text_clone(&it->text);
        if (!map_bundle_xform_pt(
                t.pos, sc->b->origin, sc->opts, sc->scale, sc->ca, sc->sa, &t.pos))
            return map_id_nil;
        double nsz = locus_bound(
                t.font.size * sc->scale, map_text_min_size, map_text_max_size);
        double ratio = nsz / t.font.size;
        t.font.size = nsz;
        if (t.cached_dim.w > 0.0) t.cached_dim.w *= ratio;
        if (t.cached_dim.h > 0.0) t.cached_dim.h *= ratio;
        if (sc->flip_odd) t.angle = -t.angle;
        t.angle += sc->opts.angle;
        return map_add_text(sc->m, layer_id, &t);
    }
    case map_kind_light: {
        locus_cleanup(map_light_free) struct map_light l = map_light_clone(&it->light);
        if (!map_bundle_xform_pt(
                l.pos, sc->b->origin, sc->opts, sc->scale, sc->ca, sc->sa, &l.pos))
            return map_id_nil;
        double a = (double) l.angle;
        if (sc->opts.flip.x) a = f64_pi - a;
        if (sc->opts.flip.y) a = -a;
        a += sc->opts.angle;
        l.angle = (float) a;
        if (!isfinite(l.angle)) return map_id_nil;
        if (!map_light_transform(&l, l.pos, 0.0, sc->scale))
            return map_id_nil;
        return map_add_light(sc->m, sc->lvl->id, &l);
    }
    case map_kind_path: {
        locus_cleanup(map_path_free) struct map_path p = map_path_clone(&it->path);
        if (!map_bundle_xform_curve(&p.curve, sc->b->origin, sc->opts, sc->scale))
            return map_id_nil;
        if (sc->flip_odd) p.style.flip = !p.style.flip;
        return map_add_path(sc->m, layer_id, &p);
    }
    case map_kind_wall: {
        locus_cleanup(map_wall_free) struct map_wall w = map_wall_clone(&it->wall);
        if (!map_bundle_xform_curve(&w.curve, sc->b->origin, sc->opts, sc->scale))
            return map_id_nil;
        if (sc->flip_odd) w.style.flip = !w.style.flip;
        return map_add_wall(sc->m, layer_id, &w);
    }
    case map_kind_portal: { return map_bundle_stamp_portal(sc, it, layer_id); }
    case map_kind_area:   { return map_bundle_stamp_area(sc, it); }
    default:              { return map_id_nil; }
    }
}

static void map_bundle_rollback(struct map *m, const map_id_arr *created)
{
    // Groups were pushed parent-before-child; reverse order ungroups children first.
    for (size_t i = created->len; i > 0; --i) {
        map_id id = created->v[i - 1];
        if (map_id_kind(id) == map_kind_group) {
            bool ok = map_ungroup(m, id);
            assert(ok);
        }
    }
    for (size_t i = created->len; i > 0; --i) {
        map_id id = created->v[i - 1];
        if (map_id_kind(id) == map_kind_portal) {
            bool ok = map_del_entity(m, id);
            assert(ok);
        }
    }
    for (size_t i = created->len; i > 0; --i) {
        map_id id = created->v[i - 1];
        enum map_kind k = map_id_kind(id);
        if (k != map_kind_group && k != map_kind_portal) {
            bool ok = map_del_entity(m, id);
            assert(ok);
        }
    }
}

static bool map_bundle_item_is_top_groupable(
        const struct map_bundle *b, const struct map_bundle_item *it)
{
    if (it->group_local_id != 0 || it->kind == map_kind_area) return false;
    if (it->kind == map_kind_portal && it->host_local_id != 0 &&
        b->items.v[it->host_local_id - 1].kind == map_kind_area)
        return false;
    return true;
}

static void map_bundle_stamp_sync_groups(
        struct map *m, map_id lvl_id, map_id parent_group_id,
        const map_id_arr *created)
{
    struct map_level *lvl = map_level(m, lvl_id);
    assert(lvl);
    for (size_t i = created->len; i > 0; --i) {
        map_id id = created->v[i - 1];
        if (map_id_kind(id) != map_kind_group) continue;
        struct map_group *g = map_group_get(m, id);
        if (!g) continue;
        struct bbox bb = map_group_bounds(m, id);
        if (bbox_valid(bb))
            (void) bvh_update(&lvl->spatial, g->spatial_node, bb);
    }
    map_sync_group_chain_spatial(m, parent_group_id);
}

static void map_bundle_stamp_collect_top(
        const struct map_bundle *b, const map_id *new_ids,
        map_id wrap_id, map_id_arr *out_top)
{
    for (size_t i = 0; i < b->items.len; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        if (it->kind == map_kind_area)
            arr_push(out_top, new_ids[it->local_id]);
    }
    if (wrap_id != map_id_nil) {
        arr_push(out_top, wrap_id);
        return;
    }
    for (size_t i = 0; i < b->items.len; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        if (map_bundle_item_is_top_groupable(b, it))
            arr_push(out_top, new_ids[it->local_id]);
    }
}

static bool map_bundle_stamp_groups(
        struct map *m, const struct map_bundle *b, map_id lvl_id,
        struct map_bundle_stamp_opts opts, map_id *new_ids, map_id_arr *created,
        map_id_arr *out_top)
{
    size_t top_groupable_count = 0;
    size_t first_top_groupable_ix = 0;
    for (size_t i = 0; i < b->items.len; ++i) {
        if (!map_bundle_item_is_top_groupable(b, &b->items.v[i])) continue;
        if (top_groupable_count == 0) first_top_groupable_ix = i;
        top_groupable_count++;
    }

    bool single_root_group = (top_groupable_count == 1 &&
                              b->items.v[first_top_groupable_ix].kind == map_kind_group);
    map_id root_parent = opts.parent_group_id;
    map_id wrap_id = map_id_nil;

    if (opts.wrap_as_group && !single_root_group && top_groupable_count > 0) {
        wrap_id = map_add_group(
                m, lvl_id, strbuf_str(&b->name), opts.parent_group_id, nullptr, 0);
        if (wrap_id == map_id_nil) return false;
        arr_push(created, wrap_id);
        root_parent = wrap_id;
    }

    // Create groups top-down (items are ordered parent_local_id < local_id).
    for (size_t i = 0; i < b->items.len; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        if (it->kind != map_kind_group) continue;

        map_id parent_gid = it->group_local_id
            ? new_ids[it->group_local_id] : root_parent;
        struct str gname = (opts.wrap_as_group && single_root_group &&
                            it->group_local_id == 0 && !strbuf_empty(&b->name))
            ? strbuf_str(&b->name) : strbuf_str(&it->group.name);

        map_id gid = map_add_group(m, lvl_id, gname, parent_gid, nullptr, 0);
        if (gid == map_id_nil) return false;
        new_ids[it->local_id] = gid;
        arr_push(created, gid);
    }

    // Attach leaves to their resolved target groups.
    for (size_t i = 0; i < b->items.len; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        if (it->kind == map_kind_group || it->kind == map_kind_area) continue;
        if (it->kind == map_kind_portal && it->host_local_id != 0 &&
            b->items.v[it->host_local_id - 1].kind == map_kind_area)
            continue;

        map_id target_gid = it->group_local_id
            ? new_ids[it->group_local_id] : root_parent;
        if (target_gid == map_id_nil) continue;

        map_id nid = new_ids[it->local_id];
        map_id *gp = map_entity_group_ptr(m, nid);
        struct map_group *g = map_group_get(m, target_gid);
        assert(gp && g);
        *gp = target_gid;
        map_group_members_push_unique(g, nid);
    }

    // Validate hosted-portal group invariants after all leaves have their group_id.
    for (size_t i = 0; i < b->items.len; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        if (it->kind != map_kind_portal || it->host_local_id == 0) continue;
        const struct map_portal *ptl = map_portal_get_c(m, new_ids[it->local_id]);
        if (!ptl || ptl->group_id == map_id_nil) continue;
        if (!map_group_hosted_portal_ok(m, ptl, ptl->group_id)) return false;
    }

    map_bundle_stamp_sync_groups(m, lvl_id, opts.parent_group_id, created);
    map_bundle_stamp_collect_top(b, new_ids, wrap_id, out_top);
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

    struct map_bundle_stamp_ctx sc = {
        .m = m,
        .lvl = lvl,
        .b = b,
        .new_ids = new_ids.v,
        .opts = opts,
        .scale = scale,
        .ca = (opts.angle != 0.0) ? cos(opts.angle) : 1.0,
        .sa = (opts.angle != 0.0) ? sin(opts.angle) : 0.0,
        .fallback_id = fallback_id,
        .flip_odd = (opts.flip.x != opts.flip.y),
    };

    for (size_t i = 0; i < b->items.len; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        if (it->kind == map_kind_group) continue;
        map_id nid = map_bundle_stamp_leaf(&sc, it);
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
