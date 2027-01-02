/* io.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// embed mount & asset resolver
// -----------------------------------------------------------------------------

static_assert((uint8_t) io_embed_kind_nil == (uint8_t) asset_kind_nil);
static_assert((uint8_t) io_embed_kind_object == (uint8_t) asset_kind_object);
static_assert((uint8_t) io_embed_kind_floor == (uint8_t) asset_kind_floor);
static_assert((uint8_t) io_embed_kind_path == (uint8_t) asset_kind_path);
static_assert((uint8_t) io_embed_kind_wall == (uint8_t) asset_kind_wall);
static_assert((uint8_t) io_embed_kind_portal == (uint8_t) asset_kind_portal);
static_assert((uint8_t) io_embed_kind_light == (uint8_t) asset_kind_light);
static_assert((uint8_t) io_embed_kind_prefab == (uint8_t) asset_kind_prefab);
static_assert((uint8_t) io_embed_kind_len == (uint8_t) asset_kind_len);

static_assert((uint8_t) io_embed_flag_nil == (uint8_t) asset_flag_nil);
static_assert((uint8_t) io_embed_flag_colorable == (uint8_t) asset_flag_colorable);
static_assert((uint8_t) io_embed_flag_wall_end == (uint8_t) asset_flag_wall_end);
static_assert((uint8_t) io_embed_flag_from_pack == (uint8_t) asset_flag_from_pack);

static_assert((uint8_t) io_embed_link_nil == (uint8_t) asset_link_nil);
static_assert((uint8_t) io_embed_link_wall_end == (uint8_t) asset_link_wall_end);
static_assert((uint8_t) io_embed_link_cave == (uint8_t) asset_link_cave);
static_assert((uint8_t) io_embed_link_material == (uint8_t) asset_link_material);
static_assert((uint8_t) io_embed_link_len == (uint8_t) asset_link_len);

static void session_mount_file_embeds(void)
{
    if (!sess.assets.db) return;
    if (!sess.file.embeds.len) {
        assets_db_clear_embeds(sess.assets.db);
        sess.assets.last_db_gen = assets_db_gen(sess.assets.db);
        return;
    }

    locus_cleanup(arr_cleanup) arr(struct assets_embed_entry) entries = {0};
    locus_cleanup(arr_cleanup) arr(struct assets_embed_link) links = {0};

    size_t total_links = 0;
    for (size_t i = 0; i < sess.file.embeds.len; ++i)
        total_links += sess.file.embeds.v[i].links.len;
    if (total_links) arr_reserve(&links, total_links);
    arr_reserve(&entries, sess.file.embeds.len);

    for (size_t i = 0; i < sess.file.embeds.len; ++i) {
        const struct io_embed_asset *ea = &sess.file.embeds.v[i];
        size_t link_off = links.len;
        for (size_t k = 0; k < ea->links.len; ++k) {
            arr_push(&links, ((struct assets_embed_link) {
                .kind = (enum asset_link_kind) ea->links.v[k].kind,
                .target_uri = strbuf_str(&ea->links.v[k].target_uri),
            }));
        }
        arr_push(&entries, ((struct assets_embed_entry) {
            .uri = strbuf_str(&ea->uri),
            .kind = (enum asset_kind) ea->kind,
            .flags = (enum asset_flags) ea->flags,
            .w = ea->w,
            .h = ea->h,
            .color_override = {
                .enabled = ea->color_override.enabled,
                .min_redness = ea->color_override.min_redness,
                .red_tolerance = ea->color_override.red_tolerance,
                .min_saturation = ea->color_override.min_saturation,
            },
            .links = ea->links.len ? &links.v[link_off] : nullptr,
            .links_len = ea->links.len,
            .bytes = ea->bytes.v,
            .bytes_len = ea->bytes.len,
        }));
    }

    assets_db_set_embeds(sess.assets.db, entries.v, entries.len);
    sess.assets.last_db_gen = assets_db_gen(sess.assets.db);
}

static bool session_res_read_asset(
        void *, struct str uri, struct io_embed_asset *out)
{
    if (!out) return false;
    io_embed_asset_free(out);
    struct assets_db *db = sess.assets.db;
    if (!db || str_empty(uri)) return false;

    asset_id aid = assets_uri_id(uri);
    struct assets_info info = {0};
    if (!aid || !assets_db_info(db, aid, &info)) return false;
    if (!assets_db_read_raw(db, aid, &out->bytes) || !out->bytes.len) {
        io_embed_asset_free(out);
        return false;
    }

    strbuf_set(&out->uri, info.uri.len ? info.uri : uri);
    out->kind = (enum io_embed_kind) info.kind;
    out->flags = (enum io_embed_flags) info.flags;
    out->w = info.w;
    out->h = info.h;
    out->color_override.enabled = info.color_override.enabled;
    out->color_override.min_redness = info.color_override.min_redness;
    out->color_override.red_tolerance = info.color_override.red_tolerance;
    out->color_override.min_saturation = info.color_override.min_saturation;

    struct assets_link stack_links[16] = {0};
    locus_cleanup(arr_cleanup) arr(struct assets_link) heap_links = {0};
    size_t n = assets_db_links(db, aid, stack_links, array_len(stack_links));
    const struct assets_link *lk_ptr = stack_links;
    size_t lk_n = n;
    if (n > array_len(stack_links)) {
        arr_resize(&heap_links, n);
        lk_n = assets_db_links(db, aid, heap_links.v, n);
        lk_ptr = heap_links.v;
    }
    for (size_t i = 0; i < lk_n; ++i) {
        struct assets_info linfo = {0};
        if (!assets_db_info(db, lk_ptr[i].target, &linfo) || str_empty(linfo.uri))
            continue;
        arr_push(&out->links, ((struct io_embed_link) {
            .kind = (enum io_embed_link_kind) lk_ptr[i].kind,
            .target_uri = strbuf_from(linfo.uri),
        }));
    }
    return true;
}

static bool session_res_resolve_dd(
        void *, struct str pack_id, struct str rel_path,
        struct io_dd_asset_match *out)
{
    struct assets_db *db = sess.assets.db;
    if (!db || !out || !out->uri) return false;
    struct assets_info info = {0};
    if (!assets_db_find_by_rel(db, pack_id, rel_path, &info)) return false;
    strbuf_set(out->uri, info.uri);
    out->w = info.w;
    out->h = info.h;
    return true;
}

static bool session_res_pack_meta(
        void *, struct str pack_id, struct io_asset_pack_meta *out)
{
    if (out) *out = (struct io_asset_pack_meta) {0};
    struct assets_db *db = sess.assets.db;
    if (!db || !out || str_empty(pack_id)) return false;

    size_t count = assets_db_pack_count(db);
    for (size_t i = 0; i < count; ++i) {
        struct assets_pack_info p = {0};
        if (!assets_db_pack_at(db, i, &p)) continue;
        if (!str_eq_ci(p.pack_id, pack_id)) continue;
        *out = (struct io_asset_pack_meta) {
            .id = p.pack_id,
            .name = p.name,
            .author = p.author,
            .version = p.version,
            .color_override = {
                .enabled = p.color_override.enabled,
                .min_redness = p.color_override.min_redness,
                .red_tolerance = p.color_override.red_tolerance,
                .min_saturation = p.color_override.min_saturation,
            },
        };
        return true;
    }
    return false;
}

struct io_asset_resolver session_asset_resolver(void)
{
    return (struct io_asset_resolver) {
        .read_asset = session_res_read_asset,
        .resolve_dd = session_res_resolve_dd,
        .pack_meta = session_res_pack_meta,
    };
}


// -----------------------------------------------------------------------------
// document file metadata, load, & save
// -----------------------------------------------------------------------------

struct str session_file_path(void)
{
    return strbuf_str(&sess.file.path);
}

bool session_is_portable(void)
{
    return sess.file.portable.cur;
}

const io_embed_asset_arr *session_embeds(void)
{
    return &sess.file.embeds;
}

void session_set_file_path(struct str path)
{
    assert(sess.init);
    if (str_eq(strbuf_str(&sess.file.path), path)) return;
    strbuf_set(&sess.file.path, path);
    session_emit(session_topic_map_meta);
}

void session_set_portable(bool portable)
{
    assert(sess.init);
    if (sess.file.portable.cur == portable) return;
    sess.file.portable.cur = portable;
    session_emit(session_topic_map_meta | session_topic_history);
}

static void session_adopt_loaded_map(
        struct map *owned, struct str hist_label, bool mark_saved,
        struct str opt_path, struct io_locus_load_out *opt_locus)
{
    assert(owned && map_validate(owned));

    session_brush_stroke_cancel_impl(false);
    hist_free(sess.hist);
    map_free(sess.map);
    sess.map = owned;
    if (sess.default_layers.len > 0)
        map_layer_def_arr_copy(&sess.map->default_layers, &sess.default_layers);
    sess.hist = hist_alloc((struct hist_opts) { .root_label = hist_label });
    if (mark_saved) hist_mark_saved(sess.hist);
    else hist_clear_saved(sess.hist);
    sess.clipboard.level_id = map_id_nil;
    session_export_state_clear(&sess.file.export_cfg.cur);
    session_export_state_clear(&sess.file.export_cfg.saved);

    arr_clear(&sess.sel);
    if (sess.assets.pick.kind != session_pick_nil) {
        session_pick_clear();
        session_restore_tool_assets_ctx();
    }

    if (!str_empty(opt_path)) {
        if (!str_eq(strbuf_str(&sess.file.path), opt_path))
            strbuf_set(&sess.file.path, opt_path);
    }
    else {
        strbuf_clear(&sess.file.path);
    }

    io_embed_asset_arr_free(&sess.file.embeds);
    if (opt_locus) {
        sess.file.embeds = opt_locus->embeds;
        opt_locus->embeds = (io_embed_asset_arr) {0};
        sess.file.portable.cur = opt_locus->portable || opt_locus->had_embeds;
        if (opt_locus->export_cfg.has_opts) {
            sess.file.export_cfg.cur.has_opts = true;
            sess.file.export_cfg.cur.opts = opt_locus->export_cfg.opts;
            strbuf_set(&sess.file.export_cfg.cur.preset,
                    strbuf_str(&opt_locus->export_cfg.preset));
            session_export_state_copy(
                    &sess.file.export_cfg.saved, &sess.file.export_cfg.cur);
        }
    }
    else {
        sess.file.portable.cur = false;
    }
    sess.file.portable.saved = sess.file.portable.cur;

    session_mount_file_embeds();
    session_cam_fit();
    session_val_reset();
    session_clear_dirty();
    session_emit(session_topic_all);
}

bool session_load_locus_mem(struct str name, struct str src, struct io_report *opt_out_rep)
{
    assert(sess.init);
    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded = {0};
    if (!io_locus_load_mem(name, src, &loaded, opt_out_rep))
        return false;
    struct map *m = loaded.map;
    loaded.map = nullptr;
    session_adopt_loaded_map(m, str_lit("Load Map"), true, str_nil(), &loaded);
    return true;
}

bool session_load_locus(struct str path, struct io_report *opt_out_rep)
{
    assert(sess.init);
    locus_cleanup(io_locus_load_out_free) struct io_locus_load_out loaded = {0};
    if (!io_locus_load(path, &loaded, opt_out_rep))
        return false;
    struct map *m = loaded.map;
    loaded.map = nullptr;
    session_adopt_loaded_map(m, str_lit("Load Map"), true, path, &loaded);
    return true;
}

static void session_fill_save_export(
        struct io_print_opts *storage, struct io_locus_save_opts *opts)
{
    if (sess.file.export_cfg.cur.has_opts) {
        *storage = sess.file.export_cfg.cur.opts;
        opts->export_cfg.opts = storage;
        opts->export_cfg.preset = strbuf_str(&sess.file.export_cfg.cur.preset);
        return;
    }

    struct str linked = strbuf_str(&sess.file.export_cfg.cur.preset);
    struct str key = str_nil();
    if (io_export_preset_cfg_find_any(&sess.export_presets, linked, &key, storage)) {
        opts->export_cfg.opts = storage;
        opts->export_cfg.preset = key;
    }
}

bool session_save_locus_mem(
        bool portable, const uint8_t *thumb_webp, size_t thumb_len,
        struct strbuf *out, struct io_report *opt_out_rep)
{
    assert(sess.init);
    if (!sess.map) {
        io_report_set_err(opt_out_rep, str_lit("no active map"));
        return false;
    }
    struct io_asset_resolver res = session_asset_resolver();
    struct io_print_opts export_opts = {0};
    struct io_locus_save_opts opts = {
        .portable = portable,
        .no_backup = !sess.prefs.backup_on_save,
        .thumb_webp = thumb_webp,
        .thumb_len = thumb_len,
        .res = &res,
        .fallback = &sess.file.embeds,
    };
    session_fill_save_export(&export_opts, &opts);
    return io_locus_save_mem(sess.map, opts, out, opt_out_rep);
}

bool session_save_locus(
        struct str path, bool portable, const uint8_t *thumb_webp, size_t thumb_len,
        struct io_report *opt_out_rep)
{
    assert(sess.init);
    if (!sess.map) {
        io_report_set_err(opt_out_rep, str_lit("no active map"));
        return false;
    }
    struct io_asset_resolver res = session_asset_resolver();
    struct io_print_opts export_opts = {0};
    locus_cleanup(io_embed_asset_arr_free) io_embed_asset_arr saved_embeds = {0};
    struct io_locus_save_opts opts = {
        .portable = portable,
        .no_backup = !sess.prefs.backup_on_save,
        .thumb_webp = thumb_webp,
        .thumb_len = thumb_len,
        .res = &res,
        .fallback = &sess.file.embeds,
        .out_embeds = portable ? &saved_embeds : nullptr,
    };
    session_fill_save_export(&export_opts, &opts);
    if (!io_locus_save(path, sess.map, opts, opt_out_rep))
        return false;

    if (portable) {
        io_embed_asset_arr_free(&sess.file.embeds);
        sess.file.embeds = saved_embeds;
        saved_embeds = (io_embed_asset_arr) {0};
        session_mount_file_embeds();
    }
    if (!str_eq(strbuf_str(&sess.file.path), path))
        strbuf_set(&sess.file.path, path);
    sess.file.portable.cur = portable;
    sess.file.portable.saved = portable;
    session_export_state_copy(&sess.file.export_cfg.saved, &sess.file.export_cfg.cur);
    if (sess.hist) hist_mark_saved(sess.hist);
    session_emit(session_topic_map_meta | session_topic_history);
    return true;
}

bool session_import_dd(struct str path, struct io_report *opt_rep)
{
    assert(sess.init);
    struct io_asset_resolver res = session_asset_resolver();
    struct map *imported = nullptr;
    if (!io_dd_import(path, &res, &imported, opt_rep))
        return false;

    session_adopt_loaded_map(
            imported, str_lit("Import Dungeondraft"), false, str_nil(), nullptr);
    return true;
}

bool session_export_dd(struct str path, struct io_report *opt_rep)
{
    assert(sess.init);
    if (!sess.map) {
        io_report_set_err(opt_rep, str_lit("no active map"));
        return false;
    }
    struct io_asset_resolver res = session_asset_resolver();
    return io_dd_export(path, sess.map, &res, sess.prefs.backup_on_save, opt_rep);
}


// -----------------------------------------------------------------------------
// missing asset collection
// -----------------------------------------------------------------------------

void session_missing_asset_arr_free(session_missing_asset_arr *arr)
{
    if (!arr) return;
    for (size_t i = 0; i < arr->len; ++i) {
        strbuf_free(&arr->v[i].uri);
        arr_free(&arr->v[i].entities);
    }
    arr_free(arr);
}

struct session_missing_ctx
{
    const struct assets_db *db;
    session_missing_asset_arr *out;
    struct htable by_uri;
};

static struct session_missing_asset *session_missing_find_or_add(
        struct session_missing_ctx *ctx, struct str uri)
{
    uint64_t key = str_hash_key(uri);
    struct htable_ret r = htable_get(&ctx->by_uri, key);
    if (r.ok) {
        struct session_missing_asset *cand = &ctx->out->v[r.value - 1U];
        if (str_eq(strbuf_str(&cand->uri), uri)) return cand;
        for (size_t i = 0; i < ctx->out->len; ++i) {
            if (str_eq(strbuf_str(&ctx->out->v[i].uri), uri))
                return &ctx->out->v[i];
        }
    }

    struct session_missing_asset *entry = arr_add(ctx->out);
    entry->uri = strbuf_from(uri);
    if (!r.ok) (void) htable_put(&ctx->by_uri, key, ctx->out->len);
    return entry;
}

static void session_missing_check_ref(
        struct session_missing_ctx *ctx, const struct map_asset_ref *ref, map_id ent_id)
{
    if (!ref || strbuf_empty(&ref->uri)) return;
    struct str uri = strbuf_str(&ref->uri);
    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(uri);
    struct assets_info info = {0};
    if (aid && assets_db_info(ctx->db, aid, &info)) return;

    struct session_missing_asset *entry = session_missing_find_or_add(ctx, uri);
    entry->count++;
    if (ent_id == map_id_nil) return;
    for (size_t i = 0; i < entry->entities.len; ++i) {
        if (entry->entities.v[i] == ent_id) return;
    }
    arr_push(&entry->entities, ent_id);
}

static void session_missing_visit_cb(
        void *ctx, enum io_asset_slot, const struct map_asset_ref *ref, map_id ent_id)
{
    session_missing_check_ref(ctx, ref, ent_id);
}

static int session_missing_cmp(const void *a_raw, const void *b_raw)
{
    const struct session_missing_asset *a = a_raw;
    const struct session_missing_asset *b = b_raw;
    return str_cmp(strbuf_str(&a->uri), strbuf_str(&b->uri));
}

void session_collect_missing_assets(session_missing_asset_arr *out)
{
    assert(out);
    session_missing_asset_arr_free(out);
    if (!sess.map || !sess.assets.db) return;

    const struct map_level *lvl = map_active_level_c(sess.map);
    if (!lvl) return;

    struct session_missing_ctx ctx = { .db = sess.assets.db, .out = out };
    io_level_visit_assets(lvl, session_missing_visit_cb, &ctx);

    htable_free(&ctx.by_uri);
    arr_sort(out, session_missing_cmp);
}
