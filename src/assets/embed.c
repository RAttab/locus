/* embed.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// embed store helpers
// -----------------------------------------------------------------------------

static void assets_embed_item_free(struct assets_embed_item *it)
{
    strbuf_free(&it->uri);
    strbuf_free(&it->name);
    arr_free(&it->links);
    arr_free(&it->bytes);
    *it = (struct assets_embed_item) {0};
}

static void assets_embed_store_free(struct assets_embed_store *s)
{
    for (size_t i = 0; i < s->items.len; ++i)
        assets_embed_item_free(&s->items.v[i]);
    arr_free(&s->items);
    htable_free(&s->by_id);
    *s = (struct assets_embed_store) {0};
}

static const struct assets_embed_item *assets_embed_find(
        const struct assets_embed_store *s, asset_id id)
{
    if (!s || id == asset_id_nil || !s->items.len) return nullptr;
    struct htable_ret r = htable_get(&s->by_id, id);
    return r.ok ? &s->items.v[r.value - 1U] : nullptr;
}

static struct cache_src assets_embed_cache_src(const struct assets_embed_item *em)
{
    return (struct cache_src) {
        .id = em->id,
        .embed = { .ptr = em->bytes.v, .len = em->bytes.len },
        .kind = em->kind,
        .flags = em->flags,
        .w = em->w,
        .h = em->h,
        .is_embed = true,
    };
}

static void assets_embed_evict_uncataloged(struct assets_db *db)
{
    for (size_t i = 0; i < db->embeds.items.len; ++i) {
        asset_id id = db->embeds.items.v[i].id;
        if (!assets_catalog_find(&db->catalog, id))
            assets_cache_evict_mem(&db->cache, id);
    }
}

static void assets_embed_copy_entry(
        const struct assets_embed_entry *src, asset_id id, struct assets_embed_item *dst)
{
    struct str stem = path_stem(src->uri);
    *dst = (struct assets_embed_item) {
        .id = id,
        .uri = strbuf_from(src->uri),
        .name = strbuf_from(stem.len ? stem : src->uri),
        .kind = src->kind < asset_kind_len ? src->kind : asset_kind_nil,
        .flags = src->flags,
        .w = src->w,
        .h = src->h,
        .color_override = src->color_override,
    };
    if (src->links && src->links_len) {
        arr_reserve(&dst->links, src->links_len);
        for (size_t k = 0; k < src->links_len; ++k) {
            const struct assets_embed_link *lk = &src->links[k];
            asset_id tid = assets_uri_id(lk->target_uri);
            if (tid == asset_id_nil || lk->kind >= asset_link_len) continue;
            arr_push(&dst->links, ((struct assets_link) {
                .target = tid,
                .kind = lk->kind,
            }));
        }
    }
    if (src->bytes && src->bytes_len) {
        arr_resize(&dst->bytes, src->bytes_len);
        memcpy(dst->bytes.v, src->bytes, src->bytes_len);
    }
}


// -----------------------------------------------------------------------------
// public embed, raw-read, & rel-lookup APIs
// -----------------------------------------------------------------------------

void assets_db_set_embeds(
        struct assets_db *db, const struct assets_embed_entry *entries, size_t len)
{
    assert(db);
    assert(entries || !len);

    if (len == 0) {
        assets_db_clear_embeds(db);
        return;
    }

    struct assets_embed_store next = {0};
    arr_reserve(&next.items, len);
    htable_reserve(&next.by_id, len);

    for (size_t i = 0; i < len; ++i) {
        const struct assets_embed_entry *src = &entries[i];
        if (str_empty(src->uri)) continue;
        asset_id id = assets_uri_id(src->uri);
        if (id == asset_id_nil) continue;

        uint64_t next_val = (uint64_t) next.items.len + 1U;
        if (!htable_put(&next.by_id, id, next_val).ok) continue;

        struct assets_embed_item item = {0};
        assets_embed_copy_entry(src, id, &item);
        arr_push(&next.items, item);
    }

    assets_embed_evict_uncataloged(db);
    assets_embed_store_free(&db->embeds);
    db->embeds = next;
    assets_embed_evict_uncataloged(db);
    db->gen++;
}

void assets_db_clear_embeds(struct assets_db *db)
{
    assert(db);
    if (!db->embeds.items.len) return;

    assets_embed_evict_uncataloged(db);
    assets_embed_store_free(&db->embeds);
    db->gen++;
}

bool assets_db_read_raw(const struct assets_db *db, asset_id id, u8_arr *out)
{
    assert(db && out);
    arr_clear(out);
    if (id == asset_id_nil) return false;

    const struct assets_entry_rec *e = assets_catalog_find(&db->catalog, id);
    if (e) {
        struct str path = assets_catalog_str(&db->catalog, e->disk_path);
        if (str_empty(path)) return false;

        if (e->flags & asset_flag_from_pack) {
            if (!e->pck.size || e->pck.size > file_read_default_max) return false;
            arr_resize(out, (size_t) e->pck.size);
            if (!file_read_range(path, e->pck.off, out->v, (size_t) e->pck.size)) {
                arr_clear(out);
                return false;
            }
            return true;
        }

        locus_cleanup(strbuf_free) struct strbuf buf = {0};
        if (!file_read_all(path, file_read_default_max, &buf) || !buf.len)
            return false;
        arr_resize(out, buf.len);
        memcpy(out->v, buf.str, buf.len);
        return true;
    }

    const struct assets_embed_item *em = assets_embed_find(&db->embeds, id);
    if (!em || !em->bytes.len) return false;
    arr_copy(out, &em->bytes);
    return true;
}

static void assets_catalog_fill_info(
        const struct assets_db *db, const struct assets_entry_rec *e, struct assets_info *out)
{
    const struct assets_pack_rec *p = &db->catalog.packs.v[e->pack_ix];
    *out = (struct assets_info) {
        .id = e->id,
        .uri = assets_catalog_str(&db->catalog, e->uri),
        .name = assets_catalog_str(&db->catalog, e->name),
        .rel_path = assets_catalog_str(&db->catalog, e->rel_path),
        .disk_path = assets_catalog_str(&db->catalog, e->disk_path),
        .pack = {
            .id = assets_catalog_str(&db->catalog, p->pack_id),
            .name = assets_catalog_str(&db->catalog, p->name),
            .author = assets_catalog_str(&db->catalog, p->author),
        },
        .w = e->w,
        .h = e->h,
        .kind = e->kind,
        .flags = e->flags,
        .favorite = hset_test(db->cfg.fav.set, e->id),
        .color_override = {
            .enabled = p->has_color != 0,
            .min_redness = p->color.min_redness,
            .red_tolerance = p->color.red_tolerance,
            .min_saturation = p->color.min_saturation,
        },
    };
}

bool assets_db_find_by_rel(
        const struct assets_db *db, struct str pack_id, struct str rel_path,
        struct assets_info *out)
{
    assert(db && out);
    *out = (struct assets_info) {0};
    rel_path = str_trim(rel_path);
    if (str_empty(rel_path)) return false;

    if (!str_empty(pack_id)) {
        for (uint32_t i = 0; i < db->catalog.entries.len; ++i) {
            const struct assets_entry_rec *e = &db->catalog.entries.v[i];
            if (e->rel_path.len != rel_path.len) continue;
            if (assets_catalog_pack_disabled(&db->catalog, e->pack_ix)) continue;
            const struct assets_pack_rec *p = &db->catalog.packs.v[e->pack_ix];
            if (!str_eq_ci(assets_catalog_str(&db->catalog, p->pack_id), pack_id)) continue;
            if (str_eq_ci(assets_catalog_str(&db->catalog, e->rel_path), rel_path)) {
                assets_catalog_fill_info(db, e, out);
                return true;
            }
        }
    }

    for (uint32_t i = 0; i < db->catalog.entries.len; ++i) {
        const struct assets_entry_rec *e = &db->catalog.entries.v[i];
        if (e->rel_path.len != rel_path.len) continue;
        if (assets_catalog_pack_disabled(&db->catalog, e->pack_ix)) continue;
        if (str_eq_ci(assets_catalog_str(&db->catalog, e->rel_path), rel_path)) {
            assets_catalog_fill_info(db, e, out);
            return true;
        }
    }
    return false;
}
