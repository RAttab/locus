/* bundle.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// lifecycle & validation
// -----------------------------------------------------------------------------

void map_bundle_item_free(struct map_bundle_item *it)
{
    if (!it) return;
    strbuf_free(&it->layer_name);
    strbuf_arr_free(&it->op_layer_names);
    switch (it->kind)
    {
    case map_kind_object: { map_object_free(&it->object); break; }
    case map_kind_path:   { map_path_free(&it->path); break; }
    case map_kind_wall:   { map_wall_free(&it->wall); break; }
    case map_kind_portal: { map_portal_free(&it->portal); break; }
    case map_kind_text:   { map_text_free(&it->text); break; }
    case map_kind_light:  { map_light_free(&it->light); break; }
    case map_kind_group:  { map_group_free(&it->group); break; }
    case map_kind_area:   { map_area_free(&it->area); break; }
    default:              { break; }
    }
    *it = (struct map_bundle_item) {0};
}

void map_bundle_free(struct map_bundle *b)
{
    if (!b) return;
    strbuf_free(&b->name);
    strbuf_arr_free(&b->tags);
    for (size_t i = 0; i < b->items.len; ++i)
        map_bundle_item_free(&b->items.v[i]);
    arr_free(&b->items);
    *b = (struct map_bundle) {0};
}

static struct map_bundle_item map_bundle_item_clone(const struct map_bundle_item *src)
{
    struct map_bundle_item dst = {
        .local_id = src->local_id,
        .kind = src->kind,
        .group_local_id = src->group_local_id,
        .host_local_id = src->host_local_id,
        .area_op_ix = src->area_op_ix,
        .src_layer_id = src->src_layer_id,
        .layer_name = strbuf_clone(&src->layer_name),
    };
    strbuf_arr_copy(&dst.op_layer_names, &src->op_layer_names);
    switch (src->kind)
    {
    case map_kind_object: { dst.object = map_object_clone(&src->object); break; }
    case map_kind_path:   { dst.path = map_path_clone(&src->path); break; }
    case map_kind_wall:   { dst.wall = map_wall_clone(&src->wall); break; }
    case map_kind_portal: { dst.portal = map_portal_clone(&src->portal); break; }
    case map_kind_text:   { dst.text = map_text_clone(&src->text); break; }
    case map_kind_light:  { dst.light = map_light_clone(&src->light); break; }
    case map_kind_group:  { dst.group = map_group_clone(&src->group); break; }
    case map_kind_area:   { dst.area = map_area_clone(&src->area); break; }
    default:              { assert(false); }
    }
    return dst;
}

struct map_bundle map_bundle_clone(const struct map_bundle *src)
{
    assert(src);
    struct map_bundle dst = {
        .name = strbuf_clone(&src->name),
        .origin = src->origin,
        .dim = src->dim,
    };
    strbuf_arr_copy(&dst.tags, &src->tags);
    arr_reserve(&dst.items, src->items.len);
    for (size_t i = 0; i < src->items.len; ++i)
        arr_push(&dst.items, map_bundle_item_clone(&src->items.v[i]));
    return dst;
}

static bool map_bundle_item_eq(
        const struct map_bundle_item *a, const struct map_bundle_item *b)
{
    if (a->local_id != b->local_id || a->kind != b->kind ||
        a->group_local_id != b->group_local_id ||
        a->host_local_id != b->host_local_id ||
        a->area_op_ix != b->area_op_ix ||
        a->src_layer_id != b->src_layer_id ||
        !str_eq(strbuf_str(&a->layer_name), strbuf_str(&b->layer_name)) ||
        a->op_layer_names.len != b->op_layer_names.len)
        return false;

    for (size_t i = 0; i < a->op_layer_names.len; ++i) {
        if (!str_eq(strbuf_str(&a->op_layer_names.v[i]),
                    strbuf_str(&b->op_layer_names.v[i])))
            return false;
    }

    switch (a->kind)
    {
    case map_kind_object: { return map_object_eq(&a->object, &b->object); }
    case map_kind_path:   { return map_path_eq(&a->path, &b->path); }
    case map_kind_wall:   { return map_wall_eq(&a->wall, &b->wall); }
    case map_kind_portal: { return map_portal_eq(&a->portal, &b->portal); }
    case map_kind_text:   { return map_text_eq(&a->text, &b->text); }
    case map_kind_light:  { return map_light_eq(&a->light, &b->light); }
    case map_kind_group:  { return map_group_eq(&a->group, &b->group); }
    case map_kind_area:   { return map_area_eq(&a->area, &b->area); }
    default:              { return false; }
    }
}

bool map_bundle_eq(const struct map_bundle *a, const struct map_bundle *b)
{
    assert(a && b);
    if (!str_eq(strbuf_str(&a->name), strbuf_str(&b->name)) ||
        !pt_eq(a->origin, b->origin) ||
        a->dim.w != b->dim.w || a->dim.h != b->dim.h ||
        a->tags.len != b->tags.len || a->items.len != b->items.len)
        return false;
    for (size_t i = 0; i < a->tags.len; ++i) {
        if (!str_eq(strbuf_str(&a->tags.v[i]), strbuf_str(&b->tags.v[i])))
            return false;
    }
    for (size_t i = 0; i < a->items.len; ++i) {
        if (!map_bundle_item_eq(&a->items.v[i], &b->items.v[i]))
            return false;
    }
    return true;
}

static bool map_bundle_group_anc(
        const struct map_bundle *b, uint32_t desc_g, uint32_t anc_g)
{
    for (uint32_t step = 0; desc_g != 0 && step < map_group_max_depth; ++step) {
        if (desc_g == anc_g) return true;
        desc_g = b->items.v[desc_g - 1].group_local_id;
    }
    return false;
}

static bool map_bundle_portal_valid(
        const struct map_bundle *b, const struct map_bundle_item *it)
{
    if (!map_portal_valid(&it->portal)) return false;
    if (it->portal.host.id != map_id_nil) return false;
    if (it->host_local_id == 0) return true;
    if (it->host_local_id >= it->local_id) return false;

    const struct map_bundle_item *h = &b->items.v[it->host_local_id - 1];
    if (h->kind == map_kind_wall) {
        if (it->group_local_id != 0) {
            if (h->group_local_id == 0) return false;
            if (!map_bundle_group_anc(b, h->group_local_id, it->group_local_id) &&
                !map_bundle_group_anc(b, it->group_local_id, h->group_local_id))
                return false;
        }
        return it->portal.host.seg.ix < map_curve_seg_count(&h->wall.curve);
    }
    if (h->kind == map_kind_area) {
        if (it->group_local_id != 0) return false;
        if (it->area_op_ix >= h->area.ops.len) return false;
        const struct map_area_op *op = &h->area.ops.v[it->area_op_ix];
        if (op->kind != map_area_op_wall) return false;
        const struct map_area_ring *ring =
            map_area_ring_find_c(&h->area, it->portal.host.ring);
        return ring && map_area_op_targets_ring(op, ring->id) &&
            it->portal.host.seg.ix < map_curve_seg_count(&ring->curve);
    }
    return false;
}

static bool map_bundle_item_valid(
        const struct map_bundle *b, size_t idx)
{
    const struct map_bundle_item *it = &b->items.v[idx];
    if (it->local_id != idx + 1) return false;
    if (it->group_local_id >= it->local_id) return false;
    if (it->group_local_id != 0) {
        if (b->items.v[it->group_local_id - 1].kind != map_kind_group) return false;
        if (it->kind == map_kind_area) return false;
    }

    switch (it->kind)
    {
    case map_kind_object: { return map_object_valid(&it->object); }
    case map_kind_path:   { return map_path_valid(&it->path); }
    case map_kind_wall:   { return map_wall_valid(&it->wall); }
    case map_kind_text:   { return map_text_valid(&it->text); }
    case map_kind_light:  { return map_light_valid(&it->light); }
    case map_kind_group: {
        if (!map_group_valid(&it->group)) return false;
        uint32_t d = 1;
        uint32_t g = it->group_local_id;
        while (g != 0) {
            if (++d > map_group_max_depth) return false;
            g = b->items.v[g - 1].group_local_id;
        }
        return true;
    }
    case map_kind_area: {
        return map_area_valid(&it->area) &&
            it->op_layer_names.len == it->area.ops.len;
    }
    case map_kind_portal: { return map_bundle_portal_valid(b, it); }
    default: { return false; }
    }
}

bool map_bundle_valid(const struct map_bundle *b)
{
    if (!b) return false;
    if (!map_valid_opt_name(strbuf_str(&b->name))) return false;
    if (!pt_finite(b->origin)) return false;
    if (!isfinite(b->dim.w) || b->dim.w < 0.0 ||
        !isfinite(b->dim.h) || b->dim.h < 0.0)
        return false;
    for (size_t i = 0; i < b->tags.len; ++i) {
        if (!map_valid_name(strbuf_str(&b->tags.v[i]))) return false;
    }
    if (!b->items.len) return false;
    for (size_t i = 0; i < b->items.len; ++i) {
        if (!map_bundle_item_valid(b, i)) return false;
    }
    return true;
}

static bool map_bundle_shift_item(
        struct map_bundle_item *it, struct pt delta, double dx, double dy)
{
    switch (it->kind)
    {
    case map_kind_object: {
        it->object.pos = pt_add(it->object.pos, delta);
        return pt_finite(it->object.pos);
    }
    case map_kind_text: {
        it->text.pos = pt_add(it->text.pos, delta);
        return pt_finite(it->text.pos);
    }
    case map_kind_light: {
        it->light.pos = pt_add(it->light.pos, delta);
        return pt_finite(it->light.pos);
    }
    case map_kind_portal: {
        if (it->host_local_id != 0) return true;
        it->portal.pos = pt_add(it->portal.pos, delta);
        return pt_finite(it->portal.pos);
    }
    case map_kind_path:  { return map_curve_shift(&it->path.curve, dx, dy); }
    case map_kind_wall:  { return map_curve_shift(&it->wall.curve, dx, dy); }
    case map_kind_area:  { return map_area_shift(&it->area, dx, dy); }
    case map_kind_group: { return true; }
    default:             { return false; }
    }
}

bool map_bundle_shift(struct map_bundle *b, double dx, double dy)
{
    if (!b || !f64_all_finite(dx, dy)) return false;
    if (dx == 0.0 && dy == 0.0) return true;

    struct pt delta = make_pt(dx, dy);
    struct pt next_origin = pt_add(b->origin, delta);
    if (!pt_finite(next_origin)) return false;

    locus_cleanup(map_bundle_free) struct map_bundle copy = map_bundle_clone(b);
    for (size_t i = 0; i < copy.items.len; ++i) {
        if (!map_bundle_shift_item(&copy.items.v[i], delta, dx, dy)) return false;
    }
    copy.origin = next_origin;
    map_bundle_free(b);
    *b = copy;
    copy = (struct map_bundle) {0};
    return true;
}


// -----------------------------------------------------------------------------
// capture
// -----------------------------------------------------------------------------

struct map_bundle_cap_ctx
{
    const struct map *m;
    const struct map_level *lvl;
    struct htable wanted;
    struct htable id_to_local;
    struct map_bundle *out;
};

static void map_bundle_cap_ctx_free(struct map_bundle_cap_ctx *ctx)
{
    htable_free(&ctx->wanted);
    htable_free(&ctx->id_to_local);
}

static void map_bundle_cap_mark_wall_portals(
        struct map_bundle_cap_ctx *ctx, map_id wall_id)
{
    for (size_t j = 0; j < ctx->lvl->portals.len; ++j) {
        if (ctx->lvl->portals.v[j].host.id == wall_id)
            (void) htable_put(&ctx->wanted, ctx->lvl->portals.v[j].id, 1);
    }
}

static void map_bundle_cap_mark_group(
        struct map_bundle_cap_ctx *ctx, map_id group_id, uint32_t depth)
{
    if (depth >= map_group_max_depth) return;
    const struct map_group *g = map_group_get_c(ctx->m, group_id);
    if (!g) return;
    (void) htable_put(&ctx->wanted, group_id, 1);

    for (size_t i = 0; i < g->members.len; ++i) {
        map_id mid = g->members.v[i];
        (void) htable_put(&ctx->wanted, mid, 1);
        if (map_id_kind(mid) == map_kind_group)
            map_bundle_cap_mark_group(ctx, mid, depth + 1);
        else if (map_id_kind(mid) == map_kind_wall)
            map_bundle_cap_mark_wall_portals(ctx, mid);
    }
}

static void map_bundle_cap_mark_area_portals(
        struct map_bundle_cap_ctx *ctx, map_id area_id)
{
    const struct map_area *a = map_area_get_c(ctx->m, area_id);
    for (size_t j = 0; j < ctx->lvl->portals.len; ++j) {
        map_id hid = ctx->lvl->portals.v[j].host.id;
        if (map_id_kind(hid) != map_kind_area_op) continue;
        for (size_t k = 0; k < a->ops.len; ++k) {
            if (a->ops.v[k].id == hid) {
                (void) htable_put(&ctx->wanted, ctx->lvl->portals.v[j].id, 1);
                break;
            }
        }
    }
}

static bool map_bundle_cap_collect(
        struct map_bundle_cap_ctx *ctx, const map_id *ids, size_t len,
        bool include_areas)
{
    map_id level_id = map_id_nil;
    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        enum map_kind kind = map_entity_kind(ctx->m, id);
        if (kind == map_kind_nil || kind == map_kind_area_op || kind == map_kind_brush)
            return false;
        if (kind == map_kind_area && !include_areas) continue;

        map_id lid = map_entity_level_id(ctx->m, id);
        if (level_id == map_id_nil) {
            level_id = lid;
            ctx->lvl = map_level_c(ctx->m, lid);
            if (!ctx->lvl) return false;
        }
        else if (lid != level_id) {
            return false;
        }

        if (kind == map_kind_group) {
            map_bundle_cap_mark_group(ctx, id, 0);
        }
        else if (kind == map_kind_wall) {
            (void) htable_put(&ctx->wanted, id, 1);
            map_bundle_cap_mark_wall_portals(ctx, id);
        }
        else if (kind == map_kind_area) {
            (void) htable_put(&ctx->wanted, id, 1);
            map_bundle_cap_mark_area_portals(ctx, id);
        }
        else {
            (void) htable_put(&ctx->wanted, id, 1);
        }
    }
    return ctx->wanted.len > 0;
}

static uint32_t map_bundle_cap_group_local(
        const struct map_bundle_cap_ctx *ctx, map_id group_id)
{
    if (group_id == map_id_nil) return 0;
    struct htable_ret r = htable_get(&ctx->id_to_local, group_id);
    return r.ok ? (uint32_t) r.value : 0;
}

static struct str map_bundle_layer_name(const struct map_level *lvl, map_id layer_id)
{
    const struct map_layer *l = map_level_find_layer(lvl, layer_id);
    return l ? strbuf_str(&l->name) : str_nil();
}

static void map_bundle_cap_push(
        struct map_bundle_cap_ctx *ctx, map_id doc_id, struct map_bundle_item it)
{
    uint32_t lid = (uint32_t) (ctx->out->items.len + 1);
    it.local_id = lid;
    arr_push(&ctx->out->items, it);
    (void) htable_put(&ctx->id_to_local, doc_id, lid);
}

static void map_bundle_cap_emit_group(
        struct map_bundle_cap_ctx *ctx, map_id group_id, uint32_t depth)
{
    if (depth >= map_group_max_depth) return;
    if (htable_get(&ctx->id_to_local, group_id).ok) return;
    const struct map_group *g = map_group_get_c(ctx->m, group_id);
    if (!g) return;

    struct map_bundle_item it = {
        .kind = map_kind_group,
        .group_local_id = map_bundle_cap_group_local(ctx, g->group_id),
        .group = { .name = strbuf_clone(&g->name) },
    };
    map_bundle_cap_push(ctx, group_id, it);

    for (size_t i = 0; i < g->members.len; ++i) {
        map_id mid = g->members.v[i];
        if (map_id_kind(mid) == map_kind_group &&
            htable_get(&ctx->wanted, mid).ok)
            map_bundle_cap_emit_group(ctx, mid, depth + 1);
    }
}

static void map_bundle_cap_emit_leaf(
        struct map_bundle_cap_ctx *ctx, map_id id)
{
    enum map_kind kind = map_id_kind(id);
    struct map_bundle_item it = {
        .kind = kind,
        .group_local_id = map_bundle_cap_group_local(ctx, map_entity_group_id(ctx->m, id)),
    };

    switch (kind)
    {
    case map_kind_object: {
        const struct map_object *o = map_object_get_c(ctx->m, id);
        it.src_layer_id = o->layer_id;
        strbuf_set(&it.layer_name, map_bundle_layer_name(ctx->lvl, o->layer_id));
        it.object = map_object_clone(o);
        it.object.id = it.object.layer_id = it.object.group_id = map_id_nil;
        it.object.spatial_node = bvh_nil;
        break;
    }
    case map_kind_text: {
        const struct map_text *t = map_text_get_c(ctx->m, id);
        it.src_layer_id = t->layer_id;
        strbuf_set(&it.layer_name, map_bundle_layer_name(ctx->lvl, t->layer_id));
        it.text = map_text_clone(t);
        it.text.id = it.text.layer_id = it.text.group_id = map_id_nil;
        it.text.spatial_node = bvh_nil;
        break;
    }
    case map_kind_light: {
        const struct map_light *l = map_light_get_c(ctx->m, id);
        it.light = map_light_clone(l);
        it.light.id = it.light.group_id = map_id_nil;
        it.light.spatial_node = bvh_nil;
        break;
    }
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(ctx->m, id);
        it.src_layer_id = p->layer_id;
        strbuf_set(&it.layer_name, map_bundle_layer_name(ctx->lvl, p->layer_id));
        it.path = map_path_clone(p);
        it.path.id = it.path.layer_id = it.path.group_id = map_id_nil;
        it.path.spatial_node = bvh_nil;
        break;
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(ctx->m, id);
        it.src_layer_id = w->layer_id;
        strbuf_set(&it.layer_name, map_bundle_layer_name(ctx->lvl, w->layer_id));
        it.wall = map_wall_clone(w);
        it.wall.id = it.wall.layer_id = it.wall.group_id = map_id_nil;
        it.wall.spatial_node = bvh_nil;
        break;
    }
    case map_kind_portal: {
        const struct map_portal *p = map_portal_get_c(ctx->m, id);
        it.src_layer_id = p->layer_id;
        strbuf_set(&it.layer_name, map_bundle_layer_name(ctx->lvl, p->layer_id));
        it.portal = map_portal_clone(p);
        it.portal.id = it.portal.layer_id = it.portal.group_id = map_id_nil;
        it.portal.spatial_node = bvh_nil;
        if (p->host.id != map_id_nil) {
            struct map_wall host_tmp = {0};
            const struct map_wall *host = nullptr;
            struct map_portal_pose pose = {0};
            if (map_resolve_portal_host(ctx->m, p, &host_tmp, &host) &&
                map_portal_pose_eval(p, host, nullptr, &pose))
            {
                it.portal.pos = pose.center;
                it.portal.angle = pose.angle;
            }
            it.portal.host = (typeof(it.portal.host)) {0};
        }
        break;
    }
    default: { assert(false); }
    }
    map_bundle_cap_push(ctx, id, it);
}

static void map_bundle_cap_emit_area(
        struct map_bundle_cap_ctx *ctx, const struct map_area *a)
{
    struct map_bundle_item it = {
        .kind = map_kind_area,
        .area = map_area_clone(a),
    };
    it.area.id = map_id_nil;
    it.area.spatial_node = bvh_nil;
    arr_reserve(&it.op_layer_names, it.area.ops.len);
    for (size_t j = 0; j < it.area.ops.len; ++j) {
        it.area.ops.v[j].id = map_id_nil;
        it.area.ops.v[j].spatial_node = bvh_nil;
        arr_push(&it.op_layer_names,
                strbuf_from(map_bundle_layer_name(ctx->lvl, a->ops.v[j].layer_id)));
    }
    map_bundle_cap_push(ctx, a->id, it);
}

static bool map_bundle_cap_emit_hosted_portal(
        struct map_bundle_cap_ctx *ctx, const struct map_portal *p)
{
    struct map_bundle_item it = {
        .kind = map_kind_portal,
        .group_local_id = map_bundle_cap_group_local(ctx, p->group_id),
        .src_layer_id = p->layer_id,
        .layer_name = strbuf_from(map_bundle_layer_name(ctx->lvl, p->layer_id)),
        .portal = map_portal_clone(p),
    };
    it.portal.id = it.portal.layer_id = it.portal.group_id = map_id_nil;
    it.portal.spatial_node = bvh_nil;

    if (map_id_kind(p->host.id) == map_kind_wall) {
        struct htable_ret hr = htable_get(&ctx->id_to_local, p->host.id);
        if (hr.ok) {
            it.host_local_id = (uint32_t) hr.value;
            if (it.group_local_id != 0) {
                const struct map_bundle_item *h = &ctx->out->items.v[it.host_local_id - 1];
                if (h->group_local_id == 0 ||
                    (!map_bundle_group_anc(ctx->out, h->group_local_id, it.group_local_id) &&
                     !map_bundle_group_anc(ctx->out, it.group_local_id, h->group_local_id)))
                {
                    it.group_local_id = h->group_local_id;
                }
            }
            it.portal.host.id = map_id_nil;
            it.portal.pos = pt_nil();
            it.portal.angle = 0.0;
            map_bundle_cap_push(ctx, p->id, it);
            return true;
        }
    }
    else if (map_id_kind(p->host.id) == map_kind_area_op) {
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(ctx->m, p->host.id, &area);
        if (area && op) {
            struct htable_ret hr = htable_get(&ctx->id_to_local, area->id);
            if (hr.ok) {
                it.host_local_id = (uint32_t) hr.value;
                it.area_op_ix = (uint32_t) (op - area->ops.v);
                it.portal.host.id = map_id_nil;
                it.portal.pos = pt_nil();
                it.portal.angle = 0.0;
                map_bundle_cap_push(ctx, p->id, it);
                return true;
            }
        }
    }

    // Host wall/area not in bundle: demote to freestanding using evaluated world pose.
    struct map_wall host_tmp = {0};
    const struct map_wall *host = nullptr;
    struct map_portal_pose pose = {0};
    if (!map_resolve_portal_host(ctx->m, p, &host_tmp, &host) ||
        !map_portal_pose_eval(p, host, nullptr, &pose))
    {
        map_bundle_item_free(&it);
        return false;
    }
    it.portal.host = (typeof(it.portal.host)) {0};
    it.portal.pos = pose.center;
    it.portal.angle = pose.angle;
    map_bundle_cap_push(ctx, p->id, it);
    return true;
}

static void map_bundle_cap_union_bounds(
        const struct map *m, map_id id, bool *any_bb, struct bbox *bb)
{
    struct bbox eb = map_entity_bounds(m, id);
    if (!bbox_valid(eb)) return;
    *bb = *any_bb ? bbox_union(*bb, eb) : eb;
    *any_bb = true;
}

bool map_bundle_capture(
        const struct map *m, const map_id *ids, size_t len,
        bool include_areas, struct map_bundle *out)
{
    if (!m || !out || !ids || !len) return false;
    map_bundle_free(out);

    locus_cleanup(map_bundle_cap_ctx_free) struct map_bundle_cap_ctx ctx = {
        .m = m,
        .out = out,
    };
    if (!map_bundle_cap_collect(&ctx, ids, len, include_areas))
        return false;

    for (size_t i = 0; i < ctx.lvl->groups.len; ++i) {
        const struct map_group *g = &ctx.lvl->groups.v[i];
        if (!htable_get(&ctx.wanted, g->id).ok) continue;
        if (g->group_id == map_id_nil || !htable_get(&ctx.wanted, g->group_id).ok)
            map_bundle_cap_emit_group(&ctx, g->id, 0);
    }

    bool any_bb = false;
    struct bbox bb = bbox_nil();

    for (size_t i = 0; i < ctx.lvl->areas.len; ++i) {
        const struct map_area *a = &ctx.lvl->areas.v[i];
        if (!htable_get(&ctx.wanted, a->id).ok) continue;
        map_bundle_cap_emit_area(&ctx, a);
        map_bundle_cap_union_bounds(m, a->id, &any_bb, &bb);
    }

    for (size_t l = 0; l < ctx.lvl->layers.len; ++l) {
        const struct map_layer *lyr = &ctx.lvl->layers.v[l];
        for (size_t j = 0; j < lyr->items.len; ++j) {
            map_id id = lyr->items.v[j];
            if (!htable_get(&ctx.wanted, id).ok) continue;
            if (map_id_kind(id) == map_kind_area_op) continue;
            map_bundle_cap_emit_leaf(&ctx, id);
            map_bundle_cap_union_bounds(m, id, &any_bb, &bb);
        }
    }

    for (size_t i = 0; i < ctx.lvl->lights.len; ++i) {
        const struct map_light *l = &ctx.lvl->lights.v[i];
        if (!htable_get(&ctx.wanted, l->id).ok) continue;
        map_bundle_cap_emit_leaf(&ctx, l->id);
        map_bundle_cap_union_bounds(m, l->id, &any_bb, &bb);
    }

    for (size_t i = 0; i < ctx.lvl->portals.len; ++i) {
        const struct map_portal *p = &ctx.lvl->portals.v[i];
        if (p->host.id == map_id_nil || !htable_get(&ctx.wanted, p->id).ok)
            continue;
        if (!map_bundle_cap_emit_hosted_portal(&ctx, p)) {
            map_bundle_free(out);
            return false;
        }
        map_bundle_cap_union_bounds(m, p->id, &any_bb, &bb);
    }

    if (any_bb) {
        out->origin = bbox_center(bb);
        out->dim.w = bbox_w(bb);
        out->dim.h = bbox_h(bb);
        if (!pt_finite(out->origin) || !isfinite(out->dim.w) || !isfinite(out->dim.h)) {
            map_bundle_free(out);
            return false;
        }
    }
    return out->items.len > 0;
}
