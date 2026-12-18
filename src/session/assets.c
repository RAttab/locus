/* assets.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static bool session_push_level_bg(
        map_id level_id, struct str uri, uint32_t w, uint32_t h,
        double scale, struct rgba tint, bool blur_below, uint64_t coalesce_key,
        bool emit_now, bool *changed_out);
static bool session_push_paths_props(
        const map_id *ids, size_t len, const struct map_path *vals,
        struct str label, uint64_t coalesce_key, bool emit_now, bool *changed_out);
static bool session_push_walls_props(
        const map_id *ids, size_t len, const struct map_wall *vals,
        struct str label, uint64_t coalesce_key, bool emit_now, bool *changed_out);
static bool session_push_portals_props(
        const map_id *ids, size_t len, const struct map_portal *vals,
        struct str label, uint64_t coalesce_key, bool emit_now, bool *changed_out);

static void session_pick_clear(void)
{
    sess.assets.pick.kind = session_pick_nil;
    sess.assets.pick.level_id = map_id_nil;
    sess.assets.pick.ent_kind = asset_kind_nil;
    arr_free(&sess.assets.pick.entity_ids);
    sess.assets.pick.asset_id = asset_id_nil;
    strbuf_clear(&sess.assets.pick.uri);
    strbuf_clear(&sess.assets.pick.name);
    strbuf_clear(&sess.assets.pick.target_label);
    sess.assets.pick.w = 0;
    sess.assets.pick.h = 0;
    sess.assets.pick.scale = 1.0;
    sess.assets.pick.tint = rgba_white();
    sess.assets.pick.has_asset = false;
}

static const struct str session_assets_ctx_names[session_assets_ctx_len] = {
    [session_assets_ctx_nil]      = {0},
    [session_assets_ctx_area]     = str_lit("area"),
    [session_assets_ctx_brush]    = str_lit("brush"),
    [session_assets_ctx_path]     = str_lit("path"),
    [session_assets_ctx_wall]     = str_lit("wall"),
    [session_assets_ctx_portal]   = str_lit("portal"),
    [session_assets_ctx_object]   = str_lit("object"),
    [session_assets_ctx_light]    = str_lit("light"),
    [session_assets_ctx_level_bg] = str_lit("level_bg"),
};

static void session_assign_assets_ctx(enum session_assets_ctx ctx, enum asset_kind kind)
{
    sess.assets.assets_ctx = (ctx < session_assets_ctx_len) ? ctx : session_assets_ctx_nil;
    sess.assets.assets_default_kind = (kind < asset_kind_len) ? kind : asset_kind_nil;
}

static void session_restore_tool_assets_ctx(void)
{
    const struct session_tool_info *info = session_tool_info(sess.tool);
    if (info->assets_kind != asset_kind_nil)
        session_assign_assets_ctx(info->assets_ctx, info->assets_kind);
    else
        session_assign_assets_ctx(session_assets_ctx_nil, asset_kind_nil);
}


// -----------------------------------------------------------------------------
// assets db, tick, context & selection
// -----------------------------------------------------------------------------

void session_tick(void)
{
    if (!sess.init || !sess.assets.db) return;

    bool swapped = assets_db_poll(sess.assets.db);
    uint32_t gen = assets_db_gen(sess.assets.db);
    bool gen_changed = (gen != sess.assets.last_db_gen);
    if (gen_changed) sess.assets.last_db_gen = gen;

    uint32_t topics = 0;
    if (swapped) topics |= session_topic_assets;
    if (gen_changed) topics |= session_topic_assets | session_topic_catalog;
    session_emit(topics);
}

struct assets_db *session_assets_db(void)
{
    return sess.assets.db;
}

void session_set_assets_db(struct assets_db *owned)
{
    assert(sess.init);
    if (owned && owned == sess.assets.db) return;

    session_pick_clear();
    assets_db_free(sess.assets.db);
    sess.assets.db = owned
        ? owned
        : assets_db_alloc((struct assets_db_opts) { .no_default_root = true });
    assert(sess.assets.db);
    session_sync_gpu_budget();

    sess.assets.assets_ctx = session_assets_ctx_nil;
    sess.assets.assets_default_kind = asset_kind_nil;
    sess.assets.selected_asset = asset_id_nil;
    sess.assets.last_db_gen = assets_db_gen(sess.assets.db);

    session_emit(session_topic_assets
            | session_topic_catalog
            | session_topic_pick
            | session_topic_selection);
}

struct str session_assets_ctx_name(enum session_assets_ctx ctx)
{
    assert(ctx < session_assets_ctx_len);
    return session_assets_ctx_names[ctx];
}

void session_set_assets_ctx(enum session_assets_ctx ctx, enum asset_kind kind)
{
    assert(sess.init);
    enum session_assets_ctx norm_ctx =
        (ctx < session_assets_ctx_len) ? ctx : session_assets_ctx_nil;
    enum asset_kind norm_kind = (kind < asset_kind_len) ? kind : asset_kind_nil;
    if (sess.assets.assets_ctx == norm_ctx &&
        sess.assets.assets_default_kind == norm_kind)
    {
        return;
    }

    session_assign_assets_ctx(norm_ctx, norm_kind);
    uint32_t topics = session_topic_assets;
    if (sess.assets.selected_asset != asset_id_nil) {
        sess.assets.selected_asset = asset_id_nil;
        topics |= session_topic_selection;
    }
    session_emit(topics);
}

enum session_assets_ctx session_assets_ctx(void)
{
    return sess.assets.assets_ctx;
}

enum asset_kind session_assets_default_kind(void)
{
    return sess.assets.assets_default_kind;
}

asset_id session_selected_asset(void)
{
    return sess.assets.selected_asset;
}

void session_set_selected_asset(asset_id id)
{
    assert(sess.init);
    if (sess.assets.selected_asset == id) return;
    sess.assets.selected_asset = id;
    session_emit(session_topic_selection);
}


// -----------------------------------------------------------------------------
// live-audition pick & asset link helpers
// -----------------------------------------------------------------------------

bool session_resolve_wall_end(asset_id wall_aid, struct map_asset_ref *out)
{
    assert(out);
    map_asset_ref_clear(out);
    if (!sess.assets.db || !wall_aid) return false;

    struct assets_link links[16] = {0};
    size_t n = assets_db_links(sess.assets.db, wall_aid, links, array_len(links));
    size_t check_n = locus_min(n, array_len(links));
    for (size_t i = 0; i < check_n; ++i) {
        if (links[i].kind != asset_link_wall_end) continue;
        struct assets_info info = {0};
        if (!assets_db_info(sess.assets.db, links[i].target, &info)) continue;
        map_asset_ref_set(out, info.uri, info.w, info.h);
        return true;
    }
    return false;
}

static void session_pick_seed_asset(const struct map_asset_ref *ref)
{
    if (!ref || strbuf_empty(&ref->uri)) return;

    struct str uri = strbuf_str(&ref->uri);
    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(uri);
    sess.assets.pick.has_asset = true;
    sess.assets.pick.asset_id = aid;
    strbuf_set(&sess.assets.pick.uri, uri);
    sess.assets.pick.w = ref->w;
    sess.assets.pick.h = ref->h;

    struct assets_info info = {0};
    if (sess.assets.db && aid && assets_db_info(sess.assets.db, aid, &info))
        strbuf_set(&sess.assets.pick.name, info.name);
    else
        strbuf_set(&sess.assets.pick.name, uri);
}

static const struct map_asset_ref *session_pick_ent_ref(const struct map *m, map_id id)
{
    switch (map_id_kind(id))
    {
    case map_kind_path:   { return &map_path_get_c(m, id)->asset; }
    case map_kind_wall:   { return &map_wall_get_c(m, id)->asset; }
    case map_kind_portal: { return &map_portal_get_c(m, id)->asset; }
    default:              { return nullptr; }
    }
}

static bool session_pick_entity_meta(
        enum asset_kind kind, enum map_kind *out_mk, enum session_assets_ctx *out_ctx,
        const char **out_sg, const char **out_pl)
{
    switch (kind)
    {
    case asset_kind_path:
        *out_mk = map_kind_path;
        *out_ctx = session_assets_ctx_path;
        *out_sg = "Path";
        *out_pl = "Paths";
        return true;
    case asset_kind_wall:
        *out_mk = map_kind_wall;
        *out_ctx = session_assets_ctx_wall;
        *out_sg = "Wall";
        *out_pl = "Walls";
        return true;
    case asset_kind_portal:
        *out_mk = map_kind_portal;
        *out_ctx = session_assets_ctx_portal;
        *out_sg = "Portal";
        *out_pl = "Portals";
        return true;
    default:
        return false;
    }
}

bool session_pick_begin_level_bg(map_id level_id)
{
    assert(sess.init);
    const struct map_level *lvl = sess.map ? map_level_c(sess.map, level_id) : nullptr;
    if (!lvl) return false;

    uint32_t topics = session_topic_pick | session_topic_assets;
    if (sess.toggles.ruler) {
        sess.toggles.ruler = false;
        topics |= session_topic_viewport;
    }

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

    enum map_kind want_kind = map_kind_nil;
    enum session_assets_ctx ctx = session_assets_ctx_nil;
    const char *sg = nullptr;
    const char *pl = nullptr;
    if (!session_pick_entity_meta(kind, &want_kind, &ctx, &sg, &pl)) return false;

    locus_cleanup(htable_free) struct htable seen = {0};
    locus_cleanup(arr_cleanup) map_id_arr uniq = {0};
    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        if (map_id_kind(id) != want_kind || !session_entity_on_active_level(id))
            return false;
        if (htable_put(&seen, id, 1).ok) arr_push(&uniq, id);
    }
    if (!uniq.len) return false;

    const struct map_asset_ref *first_ref = session_pick_ent_ref(sess.map, uniq.v[0]);
    bool uniform = first_ref && !strbuf_empty(&first_ref->uri);
    for (size_t i = 1; uniform && i < uniq.len; ++i) {
        const struct map_asset_ref *ri = session_pick_ent_ref(sess.map, uniq.v[i]);
        if (!ri || !str_eq(strbuf_str(&ri->uri), strbuf_str(&first_ref->uri)))
            uniform = false;
    }

    uint32_t topics = session_topic_pick | session_topic_assets;
    if (sess.toggles.ruler) {
        sess.toggles.ruler = false;
        topics |= session_topic_viewport;
    }

    session_pick_clear();
    sess.assets.pick.kind = session_pick_entity;
    sess.assets.pick.gen++;
    sess.assets.pick.level_id = sess.map->active_level;
    sess.assets.pick.ent_kind = kind;
    sess.assets.pick.entity_ids = uniq;
    uniq = (map_id_arr) {0};
    if (uniform) session_pick_seed_asset(first_ref);

    if (sess.assets.pick.entity_ids.len == 1)
        strbuf_set_cstr(&sess.assets.pick.target_label, sg);
    else
        strbuf_setf(&sess.assets.pick.target_label, "%zu %s", sess.assets.pick.entity_ids.len, pl);

    session_assign_assets_ctx(ctx, kind);
    session_emit(topics);
    return true;
}

bool session_pick_preview_asset(asset_id aid)
{
    assert(sess.init);
    if (sess.assets.pick.kind == session_pick_nil || !sess.assets.db || !aid)
        return false;

    struct assets_info info = {0};
    if (!assets_db_info(sess.assets.db, aid, &info)) return false;

    sess.assets.pick.asset_id = aid;
    strbuf_set(&sess.assets.pick.uri, info.uri);
    strbuf_set(&sess.assets.pick.name, info.name);
    sess.assets.pick.w = info.w;
    sess.assets.pick.h = info.h;
    sess.assets.pick.has_asset = true;

    session_emit(session_topic_pick);
    return true;
}

void session_pick_set_level_bg_props(double scale, struct rgba tint)
{
    assert(sess.init);
    if (sess.assets.pick.kind != session_pick_level_bg || !f64_is_pos(scale)) return;

    sess.assets.pick.scale = locus_bound(scale, 0.1, 8.0);
    sess.assets.pick.tint = tint;
    session_emit(session_topic_pick);
}

static bool session_pick_apply_paths(
        const map_id_arr *ids, struct str uri, uint32_t w, uint32_t h, bool *changed)
{
    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_path_arr vals = {0};
    for (size_t i = 0; i < ids->len; ++i) {
        const struct map_path *cur = map_path_get_c(sess.map, ids->v[i]);
        if (!cur) continue;
        struct map_path next = map_path_clone(cur);
        map_asset_ref_set(&next.asset, uri, w, h);
        arr_push(&valid, ids->v[i]);
        arr_push(&vals, next);
    }
    bool ok = valid.len
        && session_push_paths_props(
                valid.v, valid.len, vals.v, str_lit("Change Path Asset"), 0, false, changed);
    for (size_t i = 0; i < vals.len; ++i) map_path_free(&vals.v[i]);
    return ok;
}

static bool session_pick_apply_walls(
        const map_id_arr *ids, asset_id aid, struct str uri, uint32_t w, uint32_t h, bool *changed)
{
    locus_cleanup(map_asset_ref_free) struct map_asset_ref end_cap = {0};
    (void) session_resolve_wall_end(aid, &end_cap);

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_wall_arr vals = {0};
    for (size_t i = 0; i < ids->len; ++i) {
        const struct map_wall *cur = map_wall_get_c(sess.map, ids->v[i]);
        if (!cur) continue;
        struct map_wall next = map_wall_clone(cur);
        map_asset_ref_set(&next.asset, uri, w, h);
        map_asset_ref_copy(&next.end_cap, &end_cap);
        arr_push(&valid, ids->v[i]);
        arr_push(&vals, next);
    }
    bool ok = valid.len
        && session_push_walls_props(
                valid.v, valid.len, vals.v, str_lit("Change Wall Asset"), 0, false, changed);
    for (size_t i = 0; i < vals.len; ++i) map_wall_free(&vals.v[i]);
    return ok;
}

static bool session_pick_apply_portals(
        const map_id_arr *ids, struct str uri, uint32_t w, uint32_t h, bool *changed)
{
    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_portal_arr vals = {0};
    for (size_t i = 0; i < ids->len; ++i) {
        const struct map_portal *cur = map_portal_get_c(sess.map, ids->v[i]);
        if (!cur) continue;
        struct map_portal next = map_portal_clone(cur);
        map_asset_ref_set(&next.asset, uri, w, h);
        arr_push(&valid, ids->v[i]);
        arr_push(&vals, next);
    }
    bool ok = valid.len
        && session_push_portals_props(
                valid.v, valid.len, vals.v, str_lit("Change Portal Asset"), 0, false, changed);
    for (size_t i = 0; i < vals.len; ++i) map_portal_free(&vals.v[i]);
    return ok;
}

bool session_pick_apply(void)
{
    assert(sess.init);
    if (sess.assets.pick.kind == session_pick_nil || !sess.assets.pick.has_asset)
        return false;

    enum session_pick_kind kind = sess.assets.pick.kind;
    enum asset_kind ent_kind = sess.assets.pick.ent_kind;
    map_id level_id = sess.assets.pick.level_id;
    asset_id aid = sess.assets.pick.asset_id;
    locus_cleanup(strbuf_free) struct strbuf uri = strbuf_clone(&sess.assets.pick.uri);
    uint32_t w = sess.assets.pick.w;
    uint32_t h = sess.assets.pick.h;
    double scale = sess.assets.pick.scale;
    struct rgba tint = sess.assets.pick.tint;
    locus_cleanup(arr_cleanup) map_id_arr entity_ids = sess.assets.pick.entity_ids;
    sess.assets.pick.entity_ids = (map_id_arr) {0};

    session_pick_clear();
    session_restore_tool_assets_ctx();

    uint32_t topics = session_topic_pick | session_topic_assets;
    bool ok = false;
    bool changed = false;

    if (kind == session_pick_level_bg) {
        const struct map_level *lvl = sess.map ? map_level_c(sess.map, level_id) : nullptr;
        ok = lvl && session_push_level_bg(
                level_id, strbuf_str(&uri), w, h, scale, tint, lvl->bg.blur_below, 0,
                false, &changed);
        if (changed) topics |= session_topic_levels | session_topic_history;
    }
    else if (sess.map) {
        struct str u = strbuf_str(&uri);
        if (ent_kind == asset_kind_path)
            ok = session_pick_apply_paths(&entity_ids, u, w, h, &changed);
        else if (ent_kind == asset_kind_wall)
            ok = session_pick_apply_walls(&entity_ids, aid, u, w, h, &changed);
        else if (ent_kind == asset_kind_portal)
            ok = session_pick_apply_portals(&entity_ids, u, w, h, &changed);
        if (changed) topics |= session_topic_entities | session_topic_history;
    }

    session_emit(topics);
    return ok;
}

void session_pick_cancel(void)
{
    assert(sess.init);
    if (sess.assets.pick.kind == session_pick_nil) return;

    session_pick_clear();
    session_restore_tool_assets_ctx();
    session_emit(session_topic_pick | session_topic_assets);
}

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

bool session_pick_preview(struct session_pick_preview *out)
{
    if (out) *out = (struct session_pick_preview) {0};
    if (sess.assets.pick.kind == session_pick_nil) return false;

    if (out) {
        *out = (struct session_pick_preview) {
            .has_asset = sess.assets.pick.has_asset,
            .asset_id = sess.assets.pick.asset_id,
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
    return sess.assets.pick.kind != session_pick_nil && sess.assets.pick.has_asset;
}
