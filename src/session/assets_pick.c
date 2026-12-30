/* assets_pick.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static uint32_t session_pick_begin_topics(void)
{
    uint32_t topics = session_topic_pick | session_topic_assets;
    if (sess.toggles.ruler) {
        sess.toggles.ruler = false;
        topics |= session_topic_viewport;
    }
    return topics;
}

static void session_pick_seed_asset(const struct map_asset_ref *ref)
{
    if (!ref || strbuf_empty(&ref->uri)) return;

    struct str uri = strbuf_str(&ref->uri);
    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(uri);
    sess.assets.pick.has_asset = true;
    sess.assets.pick.asset_id = aid;
    sess.assets.pick.initial_asset = aid;
    strbuf_set(&sess.assets.pick.uri, uri);
    sess.assets.pick.w = ref->w;
    sess.assets.pick.h = ref->h;

    struct assets_info info = {0};
    if (sess.assets.db && aid && assets_db_info(sess.assets.db, aid, &info))
        strbuf_set(&sess.assets.pick.name, info.name);
    else
        strbuf_set(&sess.assets.pick.name, uri);
}

struct session_pick_meta
{
    enum map_kind map_kind;
    enum session_assets_ctx ctx;
    const char *sg;
    const char *pl;
};

static const struct session_pick_meta *session_pick_entity_meta(enum asset_kind kind)
{
    static const struct session_pick_meta table[] = {
        [asset_kind_floor]  = { map_kind_brush,  session_assets_ctx_brush,  "Brush",  "Brushes" },
        [asset_kind_object] = { map_kind_object, session_assets_ctx_object, "Object", "Objects" },
        [asset_kind_path]   = { map_kind_path,   session_assets_ctx_path,   "Path",   "Paths"   },
        [asset_kind_wall]   = { map_kind_wall,   session_assets_ctx_wall,   "Wall",   "Walls"   },
        [asset_kind_portal] = { map_kind_portal, session_assets_ctx_portal, "Portal", "Portals" },
        [asset_kind_light]  = { map_kind_light,  session_assets_ctx_light,  "Light",  "Lights"  },
    };
    if (kind >= array_len(table) || table[kind].map_kind == map_kind_nil) return nullptr;
    return &table[kind];
}

static asset_id session_scatter_entry_aid(const struct map_scatter_entry *e)
{
    return e->asset.asset_id ? e->asset.asset_id : assets_uri_id(strbuf_str(&e->asset.uri));
}


// -----------------------------------------------------------------------------
// begin pick modes
// -----------------------------------------------------------------------------

bool session_pick_begin_level_bg(map_id level_id)
{
    assert(sess.init);
    const struct map_level *lvl = sess.map ? map_level_c(sess.map, level_id) : nullptr;
    if (!lvl) return false;

    uint32_t topics = session_pick_begin_topics();
    if (sess.assets.pick.kind != session_pick_nil)
        session_pick_record_light_edit();
    session_pick_clear();
    sess.assets.pick.kind = session_pick_level_bg;
    sess.assets.pick.gen++;
    sess.assets.pick.level_id = lvl->id;
    sess.assets.pick.scale = lvl->bg.scale;
    sess.assets.pick.tint = lvl->bg.tint;
    session_pick_seed_asset(&lvl->bg.asset);

    size_t ix = map_level_index(sess.map, lvl->id);
    strbuf_setf(&sess.assets.pick.target_label, "L%zu: %.*s \xc2\xb7 Floor",
            (ix == SIZE_MAX ? 0U : ix) + 1U, str_fmt(strbuf_str(&lvl->name)));

    session_assign_assets_ctx(session_assets_ctx_level_bg, asset_kind_floor);
    session_emit(topics);
    return true;
}

bool session_pick_begin_entities(const map_id *ids, size_t len, enum asset_kind kind)
{
    assert(sess.init);
    if (!sess.map || !ids || !len) return false;

    const struct session_pick_meta *meta = session_pick_entity_meta(kind);
    if (!meta) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    locus_cleanup(arr_cleanup) map_id_arr uniq = {0};
    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        if (map_id_kind(id) != meta->map_kind || !session_entity_on_active_level(id))
            return false;
        if (htable_put(&seen, id, 1).ok) arr_push(&uniq, id);
    }
    if (!uniq.len) return false;

    const struct map_asset_ref *first_ref = map_entity_asset_c(sess.map, uniq.v[0]);
    bool uniform = first_ref && !strbuf_empty(&first_ref->uri);
    for (size_t i = 1; uniform && i < uniq.len; ++i) {
        const struct map_asset_ref *ri = map_entity_asset_c(sess.map, uniq.v[i]);
        if (!ri || !str_eq(strbuf_str(&ri->uri), strbuf_str(&first_ref->uri)))
            uniform = false;
    }

    uint32_t topics = session_pick_begin_topics();
    if (sess.assets.pick.kind != session_pick_nil)
        session_pick_record_light_edit();
    session_pick_clear();
    sess.assets.pick.kind = session_pick_entity;
    sess.assets.pick.gen++;
    sess.assets.pick.level_id = sess.map->active_level;
    sess.assets.pick.ent_kind = kind;
    sess.assets.pick.entity_ids = uniq;
    uniq = (map_id_arr) {0};
    if (uniform) session_pick_seed_asset(first_ref);

    if (sess.assets.pick.entity_ids.len == 1)
        strbuf_set_cstr(&sess.assets.pick.target_label, meta->sg);
    else
        strbuf_setf(&sess.assets.pick.target_label, "%zu %s", sess.assets.pick.entity_ids.len, meta->pl);

    session_assign_assets_ctx(meta->ctx, kind);
    session_emit(topics);
    return true;
}

bool session_pick_begin_area_op(map_id op_id, enum asset_kind kind)
{
    assert(sess.init);
    if (!sess.map || !op_id || !session_entity_on_active_level(op_id)) return false;

    const struct map_area_op *op = map_area_op_get_c(sess.map, op_id, nullptr);
    if (!op) return false;

    enum session_assets_ctx ctx = session_assets_ctx_nil;
    const char *label = nullptr;
    const struct map_asset_ref *cur_ref = nullptr;
    const struct map_asset_ref *cur_linked = nullptr;
    if (op->kind == map_area_op_floor && kind == asset_kind_floor) {
        ctx = session_assets_ctx_area;
        label = "Area \xc2\xb7 Floor";
        cur_ref = &op->floor.asset;
        cur_linked = &op->floor.border.asset;
    }
    else if (op->kind == map_area_op_wall && kind == asset_kind_wall) {
        ctx = session_assets_ctx_wall;
        label = "Area \xc2\xb7 Wall";
        cur_ref = &op->wall.asset;
        cur_linked = &op->wall.end_cap.asset;
    }
    else if (op->kind == map_area_op_path && kind == asset_kind_path) {
        ctx = session_assets_ctx_path;
        label = "Area \xc2\xb7 Path";
        cur_ref = &op->path.asset;
    }
    else {
        return false;
    }

    uint32_t topics = session_pick_begin_topics();
    if (sess.assets.pick.kind != session_pick_nil)
        session_pick_record_light_edit();
    session_pick_clear();
    sess.assets.pick.kind = session_pick_area_op;
    sess.assets.pick.gen++;
    sess.assets.pick.level_id = sess.map->active_level;
    sess.assets.pick.op_id = op_id;
    sess.assets.pick.ent_kind = kind;
    session_pick_seed_asset(cur_ref);
    if (cur_linked) map_asset_ref_copy(&sess.assets.pick.linked_asset, cur_linked);
    strbuf_set_cstr(&sess.assets.pick.target_label, label);

    session_assign_assets_ctx(ctx, kind);
    session_emit(topics);
    return true;
}

bool session_pick_begin_scatter_palette(map_id op_id)
{
    assert(sess.init);
    if (!sess.map || !op_id || !session_entity_on_active_level(op_id)) return false;

    const struct map_area_op *op = map_area_op_get_c(sess.map, op_id, nullptr);
    if (!op || op->kind != map_area_op_scatter) return false;

    uint32_t topics = session_pick_begin_topics();
    if (sess.assets.pick.kind != session_pick_nil)
        session_pick_record_light_edit();
    session_pick_clear();
    sess.assets.pick.kind = session_pick_scatter_palette;
    sess.assets.pick.gen++;
    sess.assets.pick.level_id = sess.map->active_level;
    sess.assets.pick.op_id = op_id;
    sess.assets.pick.ent_kind = asset_kind_object;

    arr_reserve(&sess.assets.pick.palette, op->scatter.palette.len);
    for (size_t i = 0; i < op->scatter.palette.len; ++i) {
        struct map_scatter_entry e = { .weight = op->scatter.palette.v[i].weight };
        map_asset_ref_copy(&e.asset, &op->scatter.palette.v[i].asset);
        arr_push(&sess.assets.pick.palette, e);
    }
    strbuf_set_cstr(&sess.assets.pick.target_label, "Area \xc2\xb7 Scatter Palette");

    session_assign_assets_ctx(session_assets_ctx_object, asset_kind_object);
    session_emit(topics);
    return true;
}

bool session_pick_begin_stamp_set(void)
{
    assert(sess.init);

    uint32_t topics = session_pick_begin_topics();
    if (sess.assets.pick.kind != session_pick_nil)
        session_pick_record_light_edit();
    session_pick_clear();
    sess.assets.pick.kind = session_pick_stamp_set;
    sess.assets.pick.gen++;
    sess.assets.pick.ent_kind = asset_kind_object;

    if (sess.stamp_set.len) {
        arr_reserve(&sess.assets.pick.stamp_set, sess.stamp_set.len);
        arr_append(&sess.assets.pick.stamp_set, sess.stamp_set.v, sess.stamp_set.len);
    }
    strbuf_set_cstr(&sess.assets.pick.target_label, "Object \xc2\xb7 Stamp Set");

    session_assign_assets_ctx(session_assets_ctx_object, asset_kind_object);
    session_emit(topics);
    return true;
}


// -----------------------------------------------------------------------------
// preview, toggle, apply & cancel
// -----------------------------------------------------------------------------

static void session_pick_record_light_edit(void)
{
    enum session_pick_kind kind = sess.assets.pick.kind;
    if (kind == session_pick_level_bg) {
        session_record_light_edit((struct session_light_edit) {
            .level_id = sess.assets.pick.level_id,
            .domains = session_light_dom_albedo,
            .box = bbox_nil(),
        });
    }
    else if (kind == session_pick_area_op || kind == session_pick_scatter_palette) {
        session_record_ent_light_edit(sess.map, sess.assets.pick.op_id, bbox_nil());
    }
    else if (kind == session_pick_entity) {
        for (size_t i = 0; i < sess.assets.pick.entity_ids.len; ++i)
            session_record_ent_light_edit(sess.map, sess.assets.pick.entity_ids.v[i], bbox_nil());
    }
}

bool session_pick_preview_asset(asset_id aid)
{
    assert(sess.init);
    enum session_pick_kind kind = sess.assets.pick.kind;
    if (kind == session_pick_entity &&
        sess.assets.pick.ent_kind == asset_kind_light &&
        aid == asset_id_nil)
    {
        sess.assets.pick.asset_id = asset_id_nil;
        strbuf_clear(&sess.assets.pick.uri);
        strbuf_clear(&sess.assets.pick.name);
        sess.assets.pick.w = 0;
        sess.assets.pick.h = 0;
        sess.assets.pick.has_asset = true;
        sess.assets.pick.gen++;
        session_pick_record_light_edit();
        session_emit(session_topic_pick);
        return true;
    }
    if (kind == session_pick_nil ||
        kind == session_pick_scatter_palette ||
        kind == session_pick_stamp_set ||
        !sess.assets.db || !aid)
    {
        return false;
    }

    struct assets_info info = {0};
    if (!assets_db_info(sess.assets.db, aid, &info)) return false;
    uint32_t allowed = session_assets_allowed_kinds();
    if (allowed && !(allowed & asset_kind_bit(info.kind))) return false;
    if (info.kind == asset_kind_wall && (info.flags & asset_flag_wall_end)) return false;

    sess.assets.pick.asset_id = aid;
    strbuf_set(&sess.assets.pick.uri, info.uri);
    strbuf_set(&sess.assets.pick.name, info.name);
    sess.assets.pick.w = info.w;
    sess.assets.pick.h = info.h;
    sess.assets.pick.has_asset = true;

    if (kind == session_pick_area_op) {
        if (info.kind == asset_kind_floor)
            (void) session_resolve_floor_border(aid, &sess.assets.pick.linked_asset);
        else if (info.kind == asset_kind_wall)
            (void) session_resolve_wall_end(aid, &sess.assets.pick.linked_asset);
        else
            map_asset_ref_clear(&sess.assets.pick.linked_asset);
    }
    sess.assets.pick.gen++;
    session_pick_record_light_edit();

    session_emit(session_topic_pick);
    return true;
}

static bool session_pick_toggle_stamp_set(asset_id aid)
{
    for (size_t i = 0; i < sess.assets.pick.stamp_set.len; ++i) {
        if (sess.assets.pick.stamp_set.v[i] == aid) {
            arr_erase(&sess.assets.pick.stamp_set, i);
            sess.assets.pick.gen++;
            session_emit(session_topic_pick);
            return true;
        }
    }
    if (!sess.assets.db) return false;
    struct assets_info info = {0};
    if (!assets_db_info(sess.assets.db, aid, &info) || info.kind != asset_kind_object)
        return false;

    arr_push(&sess.assets.pick.stamp_set, aid);
    sess.assets.pick.gen++;
    session_emit(session_topic_pick);
    return true;
}

bool session_pick_toggle_asset(asset_id aid)
{
    assert(sess.init);
    if (!aid) return false;
    if (sess.assets.pick.kind == session_pick_stamp_set)
        return session_pick_toggle_stamp_set(aid);
    if (sess.assets.pick.kind != session_pick_scatter_palette)
        return false;

    bool found = false;
    for (size_t i = 0; i < sess.assets.pick.palette.len; ) {
        if (session_scatter_entry_aid(&sess.assets.pick.palette.v[i]) == aid) {
            map_asset_ref_free(&sess.assets.pick.palette.v[i].asset);
            arr_erase(&sess.assets.pick.palette, i);
            found = true;
        }
        else {
            ++i;
        }
    }
    if (!found) {
        if (!sess.assets.db) return false;
        struct assets_info info = {0};
        if (!assets_db_info(sess.assets.db, aid, &info) || info.kind != asset_kind_object)
            return false;

        struct map_scatter_entry e = { .weight = 1.0 };
        map_asset_ref_set(&e.asset, info.uri, info.w, info.h);
        arr_push(&sess.assets.pick.palette, e);
    }

    sess.assets.pick.gen++;
    session_pick_record_light_edit();
    session_emit(session_topic_pick);
    return true;
}

void session_pick_set_level_bg_props(double scale, struct rgba tint)
{
    assert(sess.init);
    if (sess.assets.pick.kind != session_pick_level_bg || !f64_is_pos(scale)) return;

    sess.assets.pick.scale = locus_bound(scale, 0.1, 8.0);
    sess.assets.pick.tint = tint;
    sess.assets.pick.gen++;
    session_pick_record_light_edit();
    session_emit(session_topic_pick);
}

struct session_pick_apply_ctx
{
    asset_id aid;
    struct str uri;
    uint32_t w, h;
    bool *changed;
};

static bool session_pick_apply_brushes(
        const map_id_arr *ids, const struct session_pick_apply_ctx *ctx)
{
    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    for (size_t i = 0; i < ids->len; ++i) {
        if (map_brush_get_c(sess.map, ids->v[i])) arr_push(&valid, ids->v[i]);
    }
    if (!valid.len) return false;

    struct session_brush_props props = {0};
    map_asset_ref_set(&props.asset, ctx->uri, ctx->w, ctx->h);
    bool ok = session_push_brushes_props(
            valid.v, valid.len, session_brush_prop_asset, &props,
            0, str_lit("Change Brush Asset"), false, ctx->changed);
    map_asset_ref_free(&props.asset);
    return ok;
}

static bool session_pick_apply_objects(
        const map_id_arr *ids, const struct session_pick_apply_ctx *ctx)
{
    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_object_arr vals = {0};
    for (size_t i = 0; i < ids->len; ++i) {
        const struct map_object *cur = map_object_get_c(sess.map, ids->v[i]);
        if (!cur) continue;
        struct map_object next = map_object_clone(cur);
        map_asset_ref_set(&next.asset, ctx->uri, ctx->w, ctx->h);
        arr_push(&valid, ids->v[i]);
        arr_push(&vals, next);
    }
    bool ok = valid.len
        && session_push_objects_props(
                valid.v, valid.len, vals.v, str_lit("Change Object Asset"), 0, false, ctx->changed);
    for (size_t i = 0; i < vals.len; ++i) map_object_free(&vals.v[i]);
    return ok;
}

static bool session_pick_apply_paths(
        const map_id_arr *ids, const struct session_pick_apply_ctx *ctx)
{
    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_path_arr vals = {0};
    for (size_t i = 0; i < ids->len; ++i) {
        const struct map_path *cur = map_path_get_c(sess.map, ids->v[i]);
        if (!cur) continue;
        struct map_path next = map_path_clone(cur);
        map_asset_ref_set(&next.style.asset, ctx->uri, ctx->w, ctx->h);
        arr_push(&valid, ids->v[i]);
        arr_push(&vals, next);
    }
    bool ok = valid.len
        && session_push_paths_props(&(struct session_props_req) {
            .ids = valid.v, .len = valid.len, .label = str_lit("Change Path Asset"),
        }, vals.v, ctx->changed);
    for (size_t i = 0; i < vals.len; ++i) map_path_free(&vals.v[i]);
    return ok;
}

static bool session_pick_apply_walls(
        const map_id_arr *ids, const struct session_pick_apply_ctx *ctx)
{
    locus_cleanup(map_asset_ref_free) struct map_asset_ref end_cap = {0};
    bool resolved_end = false;

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_wall_arr vals = {0};
    for (size_t i = 0; i < ids->len; ++i) {
        const struct map_wall *cur = map_wall_get_c(sess.map, ids->v[i]);
        if (!cur) continue;
        struct map_wall next = map_wall_clone(cur);
        map_asset_ref_set(&next.style.asset, ctx->uri, ctx->w, ctx->h);
        if (!str_eq(strbuf_str(&cur->style.asset.uri), ctx->uri)) {
            if (!resolved_end) {
                (void) session_resolve_wall_end(ctx->aid, &end_cap);
                resolved_end = true;
            }
            map_asset_ref_copy(&next.style.end_cap.asset, &end_cap);
        }
        arr_push(&valid, ids->v[i]);
        arr_push(&vals, next);
    }
    bool ok = valid.len
        && session_push_walls_props(&(struct session_props_req) {
            .ids = valid.v, .len = valid.len, .label = str_lit("Change Wall Asset"),
        }, vals.v, ctx->changed);
    for (size_t i = 0; i < vals.len; ++i) map_wall_free(&vals.v[i]);
    return ok;
}

static bool session_pick_apply_portals(
        const map_id_arr *ids, const struct session_pick_apply_ctx *ctx)
{
    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_portal_arr vals = {0};
    for (size_t i = 0; i < ids->len; ++i) {
        const struct map_portal *cur = map_portal_get_c(sess.map, ids->v[i]);
        if (!cur) continue;
        struct map_portal next = map_portal_clone(cur);
        map_asset_ref_set(&next.asset, ctx->uri, ctx->w, ctx->h);
        arr_push(&valid, ids->v[i]);
        arr_push(&vals, next);
    }
    bool ok = valid.len
        && session_push_portals_props(&(struct session_props_req) {
            .ids = valid.v, .len = valid.len, .label = str_lit("Change Portal Asset"),
        }, vals.v, ctx->changed);
    for (size_t i = 0; i < vals.len; ++i) map_portal_free(&vals.v[i]);
    return ok;
}

static bool session_pick_apply_lights(
        const map_id_arr *ids, const struct session_pick_apply_ctx *ctx)
{
    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_light_arr vals = {0};
    for (size_t i = 0; i < ids->len; ++i) {
        const struct map_light *cur = map_light_get_c(sess.map, ids->v[i]);
        if (!cur) continue;
        struct map_light next = map_light_clone(cur);
        map_asset_ref_set(&next.cookie, ctx->uri, ctx->w, ctx->h);
        arr_push(&valid, ids->v[i]);
        arr_push(&vals, next);
    }
    bool ok = valid.len
        && session_push_lights_props(
                valid.v, valid.len, vals.v, str_lit("Change Light Cookie"), 0, false, ctx->changed);
    for (size_t i = 0; i < vals.len; ++i) map_light_free(&vals.v[i]);
    return ok;
}

static bool session_pick_apply_area_op(
        map_id op_id, const struct map_asset_ref *linked,
        const struct session_pick_apply_ctx *ctx)
{
    const struct map_area_op *cur = map_area_op_get_c(sess.map, op_id, nullptr);
    if (!cur) return false;

    struct map_area_op next = map_area_op_clone(cur);
    struct str lbl = str_lit("Change Area Asset");
    if (cur->kind == map_area_op_floor) {
        map_asset_ref_set(&next.floor.asset, ctx->uri, ctx->w, ctx->h);
        map_asset_ref_copy(&next.floor.border.asset, linked);
        lbl = str_lit("Change Area Floor Asset");
    }
    else if (cur->kind == map_area_op_wall) {
        map_asset_ref_set(&next.wall.asset, ctx->uri, ctx->w, ctx->h);
        map_asset_ref_copy(&next.wall.end_cap.asset, linked);
        lbl = str_lit("Change Area Wall Asset");
    }
    else if (cur->kind == map_area_op_path) {
        map_asset_ref_set(&next.path.asset, ctx->uri, ctx->w, ctx->h);
        lbl = str_lit("Change Area Path Asset");
    }
    else {
        map_area_op_free(&next);
        return false;
    }

    bool ok = session_push_area_op_props(op_id, &next, lbl, 0, false, ctx->changed);
    map_area_op_free(&next);
    return ok;
}

static bool session_pick_apply_scatter(
        map_id op_id, const map_scatter_entry_arr *palette, bool *changed)
{
    const struct map_area_op *cur = map_area_op_get_c(sess.map, op_id, nullptr);
    if (!cur || cur->kind != map_area_op_scatter) return false;

    struct map_area_op next = map_area_op_clone(cur);
    for (size_t i = 0; i < next.scatter.palette.len; ++i)
        map_asset_ref_free(&next.scatter.palette.v[i].asset);
    arr_clear(&next.scatter.palette);
    arr_reserve(&next.scatter.palette, palette->len);
    for (size_t i = 0; i < palette->len; ++i) {
        struct map_scatter_entry e = { .weight = palette->v[i].weight };
        map_asset_ref_copy(&e.asset, &palette->v[i].asset);
        arr_push(&next.scatter.palette, e);
    }

    bool ok = session_push_area_op_props(
            op_id, &next, str_lit("Edit Scatter Palette"), 0, false, changed);
    map_area_op_free(&next);
    return ok;
}

bool session_pick_apply(void)
{
    assert(sess.init);
    if (!session_pick_can_apply()) return false;

    enum session_pick_kind kind = sess.assets.pick.kind;
    uint32_t topics = 0;
    bool ok = false;
    bool changed = false;

    struct session_pick_apply_ctx apply_ctx = {
        .aid = sess.assets.pick.asset_id,
        .uri = strbuf_str(&sess.assets.pick.uri),
        .w = sess.assets.pick.w,
        .h = sess.assets.pick.h,
        .changed = &changed,
    };

    if (kind == session_pick_level_bg) {
        map_id level_id = sess.assets.pick.level_id;
        const struct map_level *lvl = sess.map ? map_level_c(sess.map, level_id) : nullptr;
        ok = lvl && session_push_level_bg(&(struct session_level_bg_req) {
            .level_id = level_id, .uri = apply_ctx.uri,
            .w = apply_ctx.w, .h = apply_ctx.h,
            .scale = sess.assets.pick.scale, .tint = sess.assets.pick.tint,
            .blur_below = lvl->bg.blur_below,
        }, &changed);
        if (changed) topics |= session_topic_levels | session_topic_history;
    }
    else if (kind == session_pick_area_op && sess.map) {
        ok = session_pick_apply_area_op(
                sess.assets.pick.op_id, &sess.assets.pick.linked_asset, &apply_ctx);
        if (changed) topics |= session_topic_entities | session_topic_history;
    }
    else if (kind == session_pick_scatter_palette && sess.map) {
        ok = session_pick_apply_scatter(
                sess.assets.pick.op_id, &sess.assets.pick.palette, &changed);
        if (changed) topics |= session_topic_entities | session_topic_history;
    }
    else if (kind == session_pick_stamp_set) {
        session_stamp_set_set(
                sess.assets.pick.stamp_set.v, sess.assets.pick.stamp_set.len);
        ok = true;
    }
    else if (sess.map) {
        enum asset_kind ent_kind = sess.assets.pick.ent_kind;
        if (ent_kind == asset_kind_floor)
            ok = session_pick_apply_brushes(&sess.assets.pick.entity_ids, &apply_ctx);
        else if (ent_kind == asset_kind_object)
            ok = session_pick_apply_objects(&sess.assets.pick.entity_ids, &apply_ctx);
        else if (ent_kind == asset_kind_path)
            ok = session_pick_apply_paths(&sess.assets.pick.entity_ids, &apply_ctx);
        else if (ent_kind == asset_kind_wall)
            ok = session_pick_apply_walls(&sess.assets.pick.entity_ids, &apply_ctx);
        else if (ent_kind == asset_kind_portal)
            ok = session_pick_apply_portals(&sess.assets.pick.entity_ids, &apply_ctx);
        else if (ent_kind == asset_kind_light) {
            ok = session_pick_apply_lights(&sess.assets.pick.entity_ids, &apply_ctx);
            if (changed) topics |= session_topic_lights | session_topic_history;
        }
        if (ent_kind != asset_kind_light && changed)
            topics |= session_topic_entities | session_topic_history;
    }

    if (ok || !sess.map || !session_pick_targets_valid()) {
        if (!ok && sess.assets.pick.kind != session_pick_nil)
            session_pick_record_light_edit();
        session_pick_clear();
        session_restore_tool_assets_ctx();
        topics |= session_topic_pick | session_topic_assets;
    }

    session_emit(topics);
    return ok;
}

void session_pick_cancel(void)
{
    assert(sess.init);
    if (sess.assets.pick.kind == session_pick_nil) return;

    session_pick_record_light_edit();
    session_pick_clear();
    session_restore_tool_assets_ctx();
    session_emit(session_topic_pick | session_topic_assets);
}


// -----------------------------------------------------------------------------
// pick queries
// -----------------------------------------------------------------------------

enum session_pick_kind session_pick_kind(void)
{
    return sess.assets.pick.kind;
}

uint64_t session_pick_gen(void)
{
    return sess.assets.pick.gen;
}

map_id session_picking_level_bg(void)
{
    return sess.assets.pick.kind == session_pick_level_bg
        ? sess.assets.pick.level_id : map_id_nil;
}

bool session_picking_entity(map_id entity_id)
{
    if (sess.assets.pick.kind != session_pick_entity || !entity_id) return false;
    for (size_t i = 0; i < sess.assets.pick.entity_ids.len; ++i) {
        if (sess.assets.pick.entity_ids.v[i] == entity_id) return true;
    }
    return false;
}

bool session_picking_area_op(map_id op_id)
{
    return (sess.assets.pick.kind == session_pick_area_op ||
            sess.assets.pick.kind == session_pick_scatter_palette)
        && op_id && sess.assets.pick.op_id == op_id;
}

bool session_picking_portal_host(map_id host_id)
{
    if (sess.assets.pick.kind != session_pick_entity ||
        sess.assets.pick.ent_kind != asset_kind_portal ||
        !sess.map || host_id == map_id_nil)
        return false;
    for (size_t i = 0; i < sess.assets.pick.entity_ids.len; ++i) {
        const struct map_portal *ptl =
            map_portal_get_c(sess.map, sess.assets.pick.entity_ids.v[i]);
        if (ptl && ptl->host.id == host_id) return true;
    }
    return false;
}

const map_id *session_pick_entity_ids(size_t *out_len)
{
    assert(out_len);
    if (sess.assets.pick.kind != session_pick_entity) {
        *out_len = 0;
        return nullptr;
    }
    *out_len = sess.assets.pick.entity_ids.len;
    return sess.assets.pick.entity_ids.v;
}

map_id session_pick_area_op_id(void)
{
    if (sess.assets.pick.kind != session_pick_area_op &&
        sess.assets.pick.kind != session_pick_scatter_palette)
        return map_id_nil;
    return sess.assets.pick.op_id;
}

bool session_pick_has_asset(asset_id aid)
{
    if (!aid) return false;
    if (sess.assets.pick.kind == session_pick_stamp_set) {
        for (size_t i = 0; i < sess.assets.pick.stamp_set.len; ++i) {
            if (sess.assets.pick.stamp_set.v[i] == aid) return true;
        }
        return false;
    }
    if (sess.assets.pick.kind != session_pick_scatter_palette) return false;
    for (size_t i = 0; i < sess.assets.pick.palette.len; ++i) {
        if (session_scatter_entry_aid(&sess.assets.pick.palette.v[i]) == aid)
            return true;
    }
    return false;
}

const struct map_scatter_entry *session_pick_palette(size_t *out_len)
{
    if (sess.assets.pick.kind != session_pick_scatter_palette) {
        if (out_len) *out_len = 0;
        return nullptr;
    }
    if (out_len) *out_len = sess.assets.pick.palette.len;
    return sess.assets.pick.palette.v;
}

bool session_pick_preview(struct session_pick_preview *out)
{
    if (out) *out = (struct session_pick_preview) {0};
    if (sess.assets.pick.kind == session_pick_nil) return false;

    if (out) {
        *out = (struct session_pick_preview) {
            .has_asset = sess.assets.pick.has_asset,
            .asset_id = sess.assets.pick.asset_id,
            .initial_asset = sess.assets.pick.initial_asset,
            .name = strbuf_str(&sess.assets.pick.name),
            .uri = strbuf_str(&sess.assets.pick.uri),
            .w = sess.assets.pick.w,
            .h = sess.assets.pick.h,
            .scale = sess.assets.pick.scale,
            .tint = sess.assets.pick.tint,
        };
    }
    return true;
}

bool session_pick_level_bg_preview(map_id level_id, struct session_pick_preview *out)
{
    if (sess.assets.pick.kind != session_pick_level_bg ||
        !level_id || sess.assets.pick.level_id != level_id)
    {
        if (out) *out = (struct session_pick_preview) {0};
        return false;
    }
    return session_pick_preview(out);
}

bool session_pick_entity_asset(map_id entity_id, struct map_asset_ref *out)
{
    if (!session_picking_entity(entity_id) || !sess.assets.pick.has_asset) {
        if (out) map_asset_ref_clear(out);
        return false;
    }
    if (out) {
        map_asset_ref_set(
                out, strbuf_str(&sess.assets.pick.uri),
                sess.assets.pick.w, sess.assets.pick.h);
    }
    return true;
}

bool session_pick_area_op_asset(
        map_id op_id, struct map_asset_ref *out_asset, struct map_asset_ref *opt_out_linked)
{
    if (sess.assets.pick.kind != session_pick_area_op ||
        !op_id || sess.assets.pick.op_id != op_id || !sess.assets.pick.has_asset)
    {
        if (out_asset) map_asset_ref_clear(out_asset);
        if (opt_out_linked) map_asset_ref_clear(opt_out_linked);
        return false;
    }
    if (out_asset) {
        map_asset_ref_set(
                out_asset, strbuf_str(&sess.assets.pick.uri),
                sess.assets.pick.w, sess.assets.pick.h);
    }
    if (opt_out_linked)
        map_asset_ref_copy(opt_out_linked, &sess.assets.pick.linked_asset);
    return true;
}

bool session_pick_active(void)
{
    return sess.assets.pick.kind != session_pick_nil;
}

struct str session_pick_target_label(void)
{
    return (sess.assets.pick.kind != session_pick_nil)
        ? strbuf_str(&sess.assets.pick.target_label) : str_nil();
}

bool session_pick_can_apply(void)
{
    if (sess.assets.pick.kind == session_pick_nil) return false;
    if (sess.assets.pick.kind == session_pick_scatter_palette ||
        sess.assets.pick.kind == session_pick_stamp_set)
        return true;
    return sess.assets.pick.has_asset;
}
