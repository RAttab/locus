/* assets.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static void session_pick_clear(void)
{
    sess.assets.pick.kind = session_pick_nil;
    sess.assets.pick.level_id = map_id_nil;
    sess.assets.pick.op_id = map_id_nil;
    sess.assets.pick.ent_kind = asset_kind_nil;
    arr_free(&sess.assets.pick.entity_ids);
    sess.assets.pick.asset_id = asset_id_nil;
    sess.assets.pick.initial_asset = asset_id_nil;
    strbuf_clear(&sess.assets.pick.uri);
    strbuf_clear(&sess.assets.pick.name);
    strbuf_clear(&sess.assets.pick.target_label);
    sess.assets.pick.w = 0;
    sess.assets.pick.h = 0;
    sess.assets.pick.scale = 1.0;
    sess.assets.pick.tint = rgba_white();
    sess.assets.pick.has_asset = false;
    map_asset_ref_free(&sess.assets.pick.linked_asset);
    for (size_t i = 0; i < sess.assets.pick.palette.len; ++i)
        map_asset_ref_free(&sess.assets.pick.palette.v[i].asset);
    arr_free(&sess.assets.pick.palette);
    arr_free(&sess.assets.pick.stamp_set);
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
    sess.assets.ctx = (ctx < session_assets_ctx_len) ? ctx : session_assets_ctx_nil;
    sess.assets.default_kind = (kind < asset_kind_len) ? kind : asset_kind_nil;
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
// assets db, tick, context, selection & link resolution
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

    if (sess.assets.pick.kind != session_pick_nil)
        session_pick_record_light_edit();
    session_pick_clear();
    assets_db_free(sess.assets.db);
    sess.assets.db = owned
        ? owned
        : assets_db_alloc((struct assets_db_opts) { .no_default_root = true });
    assert(sess.assets.db);
    session_sync_gpu_policy();

    sess.assets.ctx = session_assets_ctx_nil;
    sess.assets.default_kind = asset_kind_nil;
    sess.assets.selected = asset_id_nil;
    session_mount_file_embeds();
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
    if (sess.assets.ctx == norm_ctx &&
        sess.assets.default_kind == norm_kind)
    {
        return;
    }

    session_assign_assets_ctx(norm_ctx, norm_kind);
    uint32_t topics = session_topic_assets;
    if (sess.assets.selected != asset_id_nil) {
        sess.assets.selected = asset_id_nil;
        topics |= session_topic_selection;
    }
    session_emit(topics);
}

enum session_assets_ctx session_assets_ctx(void)
{
    return sess.assets.ctx;
}

enum asset_kind session_assets_default_kind(void)
{
    return sess.assets.default_kind;
}

uint32_t session_asset_kind_mask(enum asset_kind slot_kind)
{
    if (slot_kind == asset_kind_portal)
        return asset_kind_bit(asset_kind_portal) | asset_kind_bit(asset_kind_object);
    return asset_kind_bit(slot_kind);
}

uint32_t session_assets_allowed_kinds(void)
{
    if (sess.assets.pick.kind != session_pick_nil) {
        switch (sess.assets.pick.kind)
        {
        case session_pick_level_bg:        { return asset_kind_bit(asset_kind_floor); }
        case session_pick_scatter_palette:
        case session_pick_stamp_set:       { return asset_kind_bit(asset_kind_object); }
        case session_pick_area_op:         { return asset_kind_bit(sess.assets.pick.ent_kind); }
        case session_pick_entity:          { return session_asset_kind_mask(sess.assets.pick.ent_kind); }
        default:                           { return 0U; }
        }
    }

    switch (sess.assets.ctx)
    {
    case session_assets_ctx_nil:      { return 0U; }
    case session_assets_ctx_object: {
        return asset_kind_bit(asset_kind_object) | asset_kind_bit(asset_kind_prefab);
    }
    case session_assets_ctx_portal: {
        return session_asset_kind_mask(asset_kind_portal);
    }
    case session_assets_ctx_brush:
    case session_assets_ctx_area:
    case session_assets_ctx_level_bg: { return asset_kind_bit(asset_kind_floor); }
    case session_assets_ctx_path:     { return asset_kind_bit(asset_kind_path); }
    case session_assets_ctx_wall:     { return asset_kind_bit(asset_kind_wall); }
    case session_assets_ctx_light:    { return asset_kind_bit(asset_kind_light); }
    default:                          { return session_asset_kind_mask(sess.assets.default_kind); }
    }
}

asset_id session_selected_asset(void)
{
    return sess.assets.selected;
}

void session_set_selected_asset(asset_id id)
{
    assert(sess.init);
    if (sess.assets.selected == id) return;
    sess.assets.selected = id;
    session_emit(session_topic_selection);
}

static bool session_resolve_link(
        asset_id aid,
        enum asset_link_kind link_kind,
        enum asset_kind target_kind,
        struct map_asset_ref *out)
{
    assert(out);
    map_asset_ref_clear(out);
    if (!sess.assets.db || !aid) return false;

    struct assets_link links[16] = {0};
    size_t n = assets_db_links(sess.assets.db, aid, links, array_len(links));
    size_t check_n = locus_min(n, array_len(links));
    for (size_t i = 0; i < check_n; ++i) {
        if (links[i].kind != link_kind) continue;
        struct assets_info info = {0};
        if (!assets_db_info(sess.assets.db, links[i].target, &info)) continue;
        if (target_kind != asset_kind_nil && info.kind != target_kind) continue;
        map_asset_ref_set(out, info.uri, info.w, info.h);
        return true;
    }
    return false;
}

bool session_resolve_wall_end(asset_id wall_aid, struct map_asset_ref *out)
{
    return session_resolve_link(wall_aid, asset_link_wall_end, asset_kind_wall, out);
}

bool session_resolve_floor_border(asset_id floor_aid, struct map_asset_ref *out)
{
    return session_resolve_link(floor_aid, asset_link_material, asset_kind_path, out);
}


// -----------------------------------------------------------------------------
// stamp set
// -----------------------------------------------------------------------------

bool session_stamp_set_toggle(asset_id id)
{
    assert(sess.init);
    if (id == asset_id_nil) return false;

    for (size_t i = 0; i < sess.stamp_set.len; ++i) {
        if (sess.stamp_set.v[i] == id) {
            arr_erase(&sess.stamp_set, i);
            session_emit(session_topic_assets);
            return false;
        }
    }

    arr_push(&sess.stamp_set, id);
    session_emit(session_topic_assets);
    return true;
}

void session_stamp_set_clear(void)
{
    assert(sess.init);
    if (!sess.stamp_set.len) return;
    arr_clear(&sess.stamp_set);
    session_emit(session_topic_assets);
}

bool session_stamp_set_has(asset_id id)
{
    if (id == asset_id_nil) return false;
    for (size_t i = 0; i < sess.stamp_set.len; ++i) {
        if (sess.stamp_set.v[i] == id) return true;
    }
    return false;
}

const asset_id *session_stamp_set_ids(size_t *out_len)
{
    if (out_len) *out_len = sess.stamp_set.len;
    return sess.stamp_set.v;
}

void session_stamp_set_set(const asset_id *ids, size_t len)
{
    assert(sess.init);
    if (len && !ids) return;

    locus_cleanup(htable_free) struct htable seen = {0};
    locus_cleanup(arr_cleanup) arr(asset_id) next = {0};
    for (size_t i = 0; i < len; ++i) {
        asset_id id = ids[i];
        if (id == asset_id_nil || !htable_put(&seen, id, 1).ok) continue;
        arr_push(&next, id);
    }

    if (next.len == sess.stamp_set.len &&
        (!next.len || memcmp(next.v, sess.stamp_set.v, next.len * sizeof(*next.v)) == 0))
    {
        return;
    }

    arr_clear(&sess.stamp_set);
    arr_append(&sess.stamp_set, next.v, next.len);
    session_emit(session_topic_assets);
}
