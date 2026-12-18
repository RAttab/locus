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

static void session_pick_clear(void)
{
    sess.assets.bg_pick.level_id = map_id_nil;
    sess.assets.bg_pick.asset_id = asset_id_nil;
    strbuf_clear(&sess.assets.bg_pick.uri);
    strbuf_clear(&sess.assets.bg_pick.name);
    strbuf_clear(&sess.assets.bg_pick.target_label);
    sess.assets.bg_pick.w = 0;
    sess.assets.bg_pick.h = 0;
    sess.assets.bg_pick.scale = 1.0;
    sess.assets.bg_pick.tint = rgba_white();
    sess.assets.bg_pick.has_asset = false;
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
// live-audition level bg pick
// -----------------------------------------------------------------------------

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
    sess.assets.bg_pick.level_id = lvl->id;
    sess.assets.bg_pick.scale = lvl->bg.scale;
    sess.assets.bg_pick.tint = lvl->bg.tint;
    sess.assets.bg_pick.has_asset = !strbuf_empty(&lvl->bg.asset.uri);
    if (sess.assets.bg_pick.has_asset) {
        struct str uri = strbuf_str(&lvl->bg.asset.uri);
        asset_id aid = lvl->bg.asset.asset_id ? lvl->bg.asset.asset_id : assets_uri_id(uri);
        sess.assets.bg_pick.asset_id = aid;
        strbuf_set(&sess.assets.bg_pick.uri, uri);
        sess.assets.bg_pick.w = lvl->bg.asset.w;
        sess.assets.bg_pick.h = lvl->bg.asset.h;

        struct assets_info info = {0};
        if (sess.assets.db && aid && assets_db_info(sess.assets.db, aid, &info))
            strbuf_set(&sess.assets.bg_pick.name, info.name);
        else
            strbuf_set(&sess.assets.bg_pick.name, uri);
    }

    size_t ix = map_level_index(sess.map, lvl->id);
    strbuf_setf(&sess.assets.bg_pick.target_label, "L%zu: %.*s \xc2\xb7 Floor",
            (ix == SIZE_MAX ? 0U : ix) + 1U, str_fmt(strbuf_str(&lvl->name)));

    session_assign_assets_ctx(session_assets_ctx_level_bg, asset_kind_floor);
    session_emit(topics);
    return true;
}

bool session_pick_preview_asset(asset_id aid)
{
    assert(sess.init);
    if (!sess.assets.bg_pick.level_id || !sess.assets.db || !aid) return false;

    struct assets_info info = {0};
    if (!assets_db_info(sess.assets.db, aid, &info)) return false;

    sess.assets.bg_pick.asset_id = aid;
    strbuf_set(&sess.assets.bg_pick.uri, info.uri);
    strbuf_set(&sess.assets.bg_pick.name, info.name);
    sess.assets.bg_pick.w = info.w;
    sess.assets.bg_pick.h = info.h;
    sess.assets.bg_pick.has_asset = true;

    session_emit(session_topic_pick);
    return true;
}

void session_pick_set_level_bg_props(double scale, struct rgba tint)
{
    assert(sess.init);
    if (!sess.assets.bg_pick.level_id || !f64_is_pos(scale)) return;

    sess.assets.bg_pick.scale = locus_bound(scale, 0.1, 8.0);
    sess.assets.bg_pick.tint = tint;
    session_emit(session_topic_pick);
}

bool session_pick_apply(void)
{
    assert(sess.init);
    if (!sess.assets.bg_pick.level_id || !sess.assets.bg_pick.has_asset) return false;

    map_id level_id = sess.assets.bg_pick.level_id;
    locus_cleanup(strbuf_free) struct strbuf uri = strbuf_clone(&sess.assets.bg_pick.uri);
    uint32_t w = sess.assets.bg_pick.w;
    uint32_t h = sess.assets.bg_pick.h;
    double scale = sess.assets.bg_pick.scale;
    struct rgba tint = sess.assets.bg_pick.tint;

    session_pick_clear();
    session_restore_tool_assets_ctx();

    uint32_t topics = session_topic_pick | session_topic_assets;
    const struct map_level *lvl = sess.map ? map_level_c(sess.map, level_id) : nullptr;
    if (lvl) {
        bool changed = false;
        (void) session_push_level_bg(
                level_id, strbuf_str(&uri), w, h, scale, tint, lvl->bg.blur_below, 0,
                false, &changed);
        if (changed) topics |= session_topic_levels | session_topic_history;
    }

    session_emit(topics);
    return true;
}

void session_pick_cancel(void)
{
    assert(sess.init);
    if (!sess.assets.bg_pick.level_id) return;

    session_pick_clear();
    session_restore_tool_assets_ctx();
    session_emit(session_topic_pick | session_topic_assets);
}

map_id session_picking_level_bg(void)
{
    return sess.assets.bg_pick.level_id;
}

bool session_pick_level_bg_preview(map_id level_id, struct session_pick_preview *out)
{
    if (out) *out = (struct session_pick_preview) {0};
    if (!level_id || sess.assets.bg_pick.level_id != level_id) return false;

    if (out) {
        *out = (struct session_pick_preview) {
            .has_asset = sess.assets.bg_pick.has_asset,
            .asset_id = sess.assets.bg_pick.asset_id,
            .name = strbuf_str(&sess.assets.bg_pick.name),
            .uri = strbuf_str(&sess.assets.bg_pick.uri),
            .w = sess.assets.bg_pick.w,
            .h = sess.assets.bg_pick.h,
            .scale = sess.assets.bg_pick.scale,
            .tint = sess.assets.bg_pick.tint,
        };
    }
    return true;
}

bool session_pick_active(void)
{
    return sess.assets.bg_pick.level_id != map_id_nil;
}

struct str session_pick_target_label(void)
{
    return sess.assets.bg_pick.level_id ? strbuf_str(&sess.assets.bg_pick.target_label) : str_nil();
}

bool session_pick_can_apply(void)
{
    return sess.assets.bg_pick.level_id != map_id_nil && sess.assets.bg_pick.has_asset;
}
