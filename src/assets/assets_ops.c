/* assets_ops.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// query & metadata
// -----------------------------------------------------------------------------

void assets_query(
        const struct assets_db *db, struct assets_query_opts opts, struct assets_query_res *out)
{
    assert(db && out);
    assets_catalog_query(&db->catalog, &db->cfg, opts, out);
}

void assets_db_matching_tags(
        const struct assets_db *db, struct assets_query_opts opts, strbuf_arr *out)
{
    assert(db && out);
    assets_catalog_matching_tags(&db->catalog, &db->cfg, opts, out);
}

void assets_db_matching_packs(
        const struct assets_db *db, struct assets_query_opts opts, strbuf_arr *out)
{
    assert(db && out);
    assets_catalog_matching_packs(&db->catalog, &db->cfg, opts, out);
}

bool assets_db_info(
        const struct assets_db *db, asset_id id, struct assets_info *out)
{
    assert(db && out);
    *out = (struct assets_info) {0};
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (e) {
        assets_catalog_fill_info(db, e, out);
        return true;
    }

    const struct assets_embed_item *em = assets_embed_find(&db->embeds, id);
    if (!em) return false;

    *out = (struct assets_info) {
        .id = em->id,
        .uri = strbuf_str(&em->uri),
        .name = strbuf_str(&em->name),
        .w = em->w,
        .h = em->h,
        .kind = em->kind,
        .flags = em->flags,
        .favorite = hset_test(db->cfg.fav.set, em->id),
        .color_override = em->color_override,
    };
    return true;
}

static bool assets_entry_has_tag(
        const struct assets_catalog *cat, const struct assets_entry_rec *e, struct str tag)
{
    for (uint32_t i = 0; i < e->tags.len; ++i) {
        if (str_eq_ci(assets_catalog_entry_tag(cat, e, i), tag)) return true;
    }
    return false;
}

static size_t assets_append_user_tags(
        const struct assets_db *db, const struct assets_entry_rec *e, asset_id id,
        size_t start, struct str *out, size_t cap, bool *out_user_flags)
{
    struct htable_ret r = htable_get(&db->cfg.user_tags.map, id);
    if (!r.ok) return start;

    const struct assets_user_tag_cfg *ut = &db->cfg.user_tags.list.v[r.value - 1U];
    size_t total = start;
    for (size_t i = 0; i < ut->tags.len; ++i) {
        struct str t = strbuf_str(&ut->tags.v[i]);
        if (assets_entry_has_tag(&db->catalog, e, t)) continue;
        if (total < cap) {
            out[total] = t;
            if (out_user_flags) out_user_flags[total] = true;
        }
        total++;
    }
    return total;
}

bool assets_db_has_tag(const struct assets_db *db, asset_id id, struct str tag)
{
    assert(db);
    tag = str_trim(tag);
    if (str_empty(tag)) return false;

    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return false;
    if (assets_entry_has_tag(&db->catalog, e, tag)) return true;

    struct htable_ret r = htable_get(&db->cfg.user_tags.map, id);
    if (!r.ok) return false;

    const struct assets_user_tag_cfg *ut = &db->cfg.user_tags.list.v[r.value - 1U];
    return strbuf_arr_find(&ut->tags, tag, true) != SIZE_MAX;
}

size_t assets_db_user_tags(
        const struct assets_db *db, asset_id id, struct str *out, size_t cap)
{
    assert(db);
    assert(out || !cap);
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return 0;
    return assets_append_user_tags(db, e, id, 0, out, cap, nullptr);
}

size_t assets_db_asset_tags(
        const struct assets_db *db, asset_id id,
        struct str *out, size_t cap, bool *out_user_flags)
{
    assert(db);
    assert(out || !cap);
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return 0;

    size_t total = 0;
    for (uint32_t i = 0; i < e->tags.len; ++i) {
        struct str t = assets_catalog_entry_tag(&db->catalog, e, i);
        if (total < cap) {
            out[total] = t;
            if (out_user_flags) out_user_flags[total] = false;
        }
        total++;
    }
    return assets_append_user_tags(db, e, id, total, out, cap, out_user_flags);
}

size_t assets_db_links(
        const struct assets_db *db, asset_id id, struct assets_link *out, size_t cap)
{
    assert(db);
    assert(out || !cap);
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (e) {
        size_t copy_n = locus_min((size_t) e->links.len, cap);
        if (copy_n)
            memcpy(out, &db->catalog.links.v[e->links.off], copy_n * sizeof(*out));
        return e->links.len;
    }

    const struct assets_embed_item *em = assets_embed_find(&db->embeds, id);
    if (!em) return 0;

    size_t copy_n = locus_min(em->links.len, cap);
    if (copy_n)
        memcpy(out, em->links.v, copy_n * sizeof(*out));
    return em->links.len;
}

size_t assets_db_pack_count(const struct assets_db *db)
{
    assert(db);
    return db->catalog.packs.len;
}

bool assets_db_pack_at(
        const struct assets_db *db, size_t ix, struct assets_pack_info *out)
{
    assert(db && out);
    *out = (struct assets_pack_info) {0};
    if (ix >= db->catalog.packs.len) return false;

    const struct assets_pack_rec *p = &db->catalog.packs.v[ix];
    *out = (struct assets_pack_info) {
        .pack_id = assets_catalog_str(&db->catalog, p->pack_id),
        .name = assets_catalog_str(&db->catalog, p->name),
        .author = assets_catalog_str(&db->catalog, p->author),
        .version = assets_catalog_str(&db->catalog, p->version),
        .disk_path = assets_catalog_str(&db->catalog, p->disk_path),
        .entry_count = p->entry_count,
        .is_pack_file = p->is_pack_file != 0,
        .disabled = assets_catalog_pack_disabled(&db->catalog, (uint32_t) ix),
        .color_override = {
            .enabled = p->has_color != 0,
            .min_redness = p->color.min_redness,
            .red_tolerance = p->color.red_tolerance,
            .min_saturation = p->color.min_saturation,
        },
    };
    return true;
}

size_t assets_db_tag_count(const struct assets_db *db)
{
    assert(db);
    return db->catalog.tags.len;
}

struct str assets_db_tag_at(const struct assets_db *db, size_t ix)
{
    assert(db);
    if (ix >= db->catalog.tags.len) return str_nil();
    return assets_catalog_str(&db->catalog, db->catalog.tags.v[ix]);
}


// -----------------------------------------------------------------------------
// config & user mutations
// -----------------------------------------------------------------------------

const struct assets_cfg *assets_db_cfg(const struct assets_db *db)
{
    assert(db);
    return &db->cfg;
}

static size_t assets_db_find_root_ix_by_path(const struct assets_db *db, struct str path)
{
    if (!path_is_valid(path)) return SIZE_MAX;

    locus_cleanup(strbuf_free) struct strbuf norm_target = {0};
    (void) assets_norm_root_path(path, &norm_target);

    locus_cleanup(strbuf_free) struct strbuf norm_cur = {0};
    for (size_t i = 0; i < db->cfg.roots.len; ++i) {
        (void) assets_norm_root_path(strbuf_str(&db->cfg.roots.v[i].path), &norm_cur);
        if (str_eq(strbuf_str(&norm_target), strbuf_str(&norm_cur)))
            return i;
    }
    return SIZE_MAX;
}

struct str assets_db_find_root_by_path(const struct assets_db *db, struct str path)
{
    assert(db);
    size_t ix = assets_db_find_root_ix_by_path(db, path);
    return ix != SIZE_MAX ? strbuf_str(&db->cfg.roots.v[ix].id) : str_nil();
}

static void assets_make_root_id(
        const struct assets_cfg *cfg, struct str path, struct strbuf *out)
{
    strbuf_clear(out);
    struct str base = path_base(path);
    for (size_t i = 0; i < base.len; ++i) {
        char c = str_lower_case(base.str[i]);
        if (str_is_alnum(c) || c == '_' || c == '-') strbuf_push(out, c);
        else if (c == ' ' || c == '.') strbuf_push(out, '_');
    }
    if (strbuf_empty(out)) strbuf_set(out, str_lit("root"));
    if (assets_cfg_find_root(cfg, strbuf_str(out)) == SIZE_MAX) return;

    locus_cleanup(strbuf_free) struct strbuf stem = strbuf_clone(out);
    for (uint32_t suffix = 2U; ; ++suffix) {
        strbuf_setf(out, "%.*s_%u", str_fmt_n(strbuf_str(&stem), 64), suffix);
        if (assets_cfg_find_root(cfg, strbuf_str(out)) == SIZE_MAX) return;
    }
}

static bool assets_db_persist_cfg(struct assets_db *db)
{
    db->flush.dirty = false;
    db->flush.dirty_ts = 0;
    if (db->read_only || strbuf_empty(&db->paths.cfg)) return true;
    return assets_cfg_save(&db->cfg, strbuf_str(&db->paths.cfg));
}

static bool assets_db_touch_cfg(struct assets_db *db)
{
    db->gen++;
    return assets_db_persist_cfg(db);
}

void assets_db_flush_cfg(struct assets_db *db)
{
    assert(db);
    if (!db->flush.dirty) return;
    (void) assets_db_persist_cfg(db);
}

bool assets_db_add_root(
        struct assets_db *db, struct str path, enum asset_kind default_kind)
{
    assert(db);
    if (!path_is_valid(path) || default_kind >= asset_kind_len) return false;

    size_t ix = assets_db_find_root_ix_by_path(db, path);
    if (ix != SIZE_MAX) {
        db->cfg.roots.v[ix].default_kind = default_kind;
        db->cfg.roots.v[ix].enabled = true;
        return assets_db_touch_cfg(db);
    }

    locus_cleanup(strbuf_free) struct strbuf norm_new = {0};
    (void) assets_norm_root_path(path, &norm_new);

    struct assets_root_cfg root = {
        .path = strbuf_from(path),
        .default_kind = default_kind,
        .enabled = true,
        .implicit = false,
    };
    assets_make_root_id(&db->cfg, strbuf_str(&norm_new), &root.id);
    arr_push(&db->cfg.roots, root);
    return assets_db_touch_cfg(db);
}

bool assets_db_remove_root(struct assets_db *db, struct str id)
{
    assert(db);
    size_t ix = assets_cfg_find_root(&db->cfg, id);
    if (ix == SIZE_MAX || db->cfg.roots.v[ix].implicit) return false;

    assets_root_cfg_free(&db->cfg.roots.v[ix]);
    arr_erase(&db->cfg.roots, ix);
    return assets_db_touch_cfg(db);
}

bool assets_db_set_root_kind(
        struct assets_db *db, struct str id, enum asset_kind kind)
{
    assert(db);
    if (kind >= asset_kind_len) return false;
    size_t ix = assets_cfg_find_root(&db->cfg, id);
    if (ix == SIZE_MAX) return false;

    db->cfg.roots.v[ix].default_kind = kind;
    return assets_db_touch_cfg(db);
}

bool assets_db_set_pack_disabled(
        struct assets_db *db, struct str pack_id, bool disabled)
{
    assert(db);
    if (str_empty(pack_id)) return false;
    assets_cfg_set_pack_disabled(&db->cfg, pack_id, disabled);
    assets_catalog_apply_cfg(&db->catalog, &db->cfg);
    return assets_db_touch_cfg(db);
}

bool assets_db_toggle_favorite(struct assets_db *db, asset_id id)
{
    assert(db);
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return false;

    bool fav = assets_cfg_toggle_favorite(
            &db->cfg, id, assets_catalog_str(&db->catalog, e->uri));
    (void) assets_db_persist_cfg(db);
    return fav;
}

bool assets_db_is_favorite_pack(const struct assets_db *db, struct str pack_id)
{
    assert(db);
    return assets_cfg_is_favorite_pack(&db->cfg, pack_id);
}

bool assets_db_toggle_favorite_pack(struct assets_db *db, struct str pack_id)
{
    assert(db);
    if (str_empty(pack_id)) return false;

    bool fav = assets_cfg_toggle_favorite_pack(&db->cfg, pack_id);
    (void) assets_db_persist_cfg(db);
    return fav;
}

bool assets_db_is_favorite_tag(const struct assets_db *db, struct str tag)
{
    assert(db);
    return assets_cfg_is_favorite_tag(&db->cfg, tag);
}

bool assets_db_toggle_favorite_tag(struct assets_db *db, struct str tag)
{
    assert(db);
    tag = str_trim(tag);
    if (!tag.len) return false;

    bool fav = assets_cfg_toggle_favorite_tag(&db->cfg, tag);
    (void) assets_db_persist_cfg(db);
    return fav;
}

bool assets_db_set_user_tags(
        struct assets_db *db, asset_id id, const struct str *tags, size_t len)
{
    assert(db);
    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (!e) return false;

    assets_cfg_set_user_tags(
            &db->cfg, id, assets_catalog_str(&db->catalog, e->uri), tags, len);
    return assets_db_touch_cfg(db);
}

void assets_db_set_tile_size(struct assets_db *db, unit tile_size)
{
    assert(db);
    if (tile_size < 0 || db->cfg.tile_size == tile_size) return;
    db->cfg.tile_size = tile_size;
    db->flush.dirty = true;
    db->flush.dirty_ts = sys_now();
    engine_wake_at(u64_saturate_add(db->flush.dirty_ts, cfg_flush_delay));
}

void assets_db_set_ui_cfg(struct assets_db *db, const struct assets_ui_cfg *ui)
{
    assets_db_set_ui_profile(db, str_nil(), ui);
}

void assets_db_set_ui_profile(
        struct assets_db *db, struct str context, const struct assets_ui_cfg *ui)
{
    assert(db && ui);
    assets_cfg_set_ui_for(&db->cfg, context, ui);
    db->flush.dirty = true;
    db->flush.dirty_ts = sys_now();
    engine_wake_at(u64_saturate_add(db->flush.dirty_ts, cfg_flush_delay));
}
