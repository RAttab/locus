/* scan_pack.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared scan helpers & types
// -----------------------------------------------------------------------------

constexpr size_t scan_probe_bytes = 65536U;
constexpr size_t scan_meta_max_bytes = (size_t) 16 << 20;

struct scan_state
{
    const struct assets_cfg *cfg;
    const struct assets_catalog *prev;
    struct assets_scan_ctx *ctx;
    struct assets_catalog_builder *out;
    struct hset *seen_ids;
    struct htable prev_packs;
    struct htable prev_loose;
    uint8_t *probe_buf;
};

static inline bool scan_cancelled(struct assets_scan_ctx *ctx)
{
    return ctx && ctx->cancelled && ctx->cancelled(ctx->cancel_ctx);
}

static inline void scan_add_sources_done(struct assets_scan_ctx *ctx, uint32_t n)
{
    if (ctx && n) atomic_fetch_add_explicit(&ctx->sources_done, n, memory_order_relaxed);
}

static inline void scan_add_assets_done(struct assets_scan_ctx *ctx, uint32_t n)
{
    if (ctx && n) atomic_fetch_add_explicit(&ctx->assets_done, n, memory_order_relaxed);
}

static inline void scan_inc_packs_error(struct assets_scan_ctx *ctx)
{
    if (ctx) atomic_fetch_add_explicit(&ctx->packs_error, 1U, memory_order_relaxed);
}

static bool scan_is_image_ext(struct str path)
{
    return path_has_ext(path, str_lit("png"))
        || path_has_ext(path, str_lit("webp"))
        || path_has_ext(path, str_lit("jpg"))
        || path_has_ext(path, str_lit("jpeg"));
}

static bool scan_has_seg_ci(struct str rel, struct str seg)
{
    struct str it = rel, tok = {0};
    while (str_next_token(&it, '/', &tok)) {
        if (str_eq_ci(tok, seg)) return true;
    }
    return false;
}

static bool scan_path_is_colorable(struct str rel)
{
    if (scan_has_seg_ci(rel, str_lit("colorable"))) return true;
    return str_contains_ci(path_base(rel), str_lit("colorable"));
}

static bool scan_classify_dd(
        struct str rel, enum asset_kind *kind_out, enum asset_flags *flags_out)
{
    if (str_eq_ci(rel, str_lit("preview.png"))
     || str_eq_ci(rel, str_lit("textures/preview.png"))
     || scan_has_seg_ci(rel, str_lit("thumbnails")))
        return false;

    if (!str_starts_with_ci(rel, str_lit("textures/"))) return false;
    if (str_starts_with_ci(rel, str_lit("textures/roofs/"))) return false;
    if (str_starts_with_ci(rel, str_lit("textures/tilesets/smart"))) return false;

    struct str stem = path_stem(rel);
    enum asset_kind kind = asset_kind_object;
    enum asset_flags flags = scan_path_is_colorable(rel)
        ? asset_flag_colorable : asset_flag_nil;

    if (str_starts_with_ci(rel, str_lit("textures/objects/"))) {
        kind = asset_kind_object;
    }
    else if (str_starts_with_ci(rel, str_lit("textures/paths/"))) {
        kind = asset_kind_path;
    }
    else if (str_starts_with_ci(rel, str_lit("textures/walls/"))) {
        kind = asset_kind_wall;
        if (str_ends_with_ci(stem, str_lit("_wall_end"))
         || str_ends_with_ci(stem, str_lit("_end")))
            flags |= asset_flag_wall_end;
    }
    else if (str_starts_with_ci(rel, str_lit("textures/portals/"))) {
        kind = asset_kind_portal;
    }
    else if (str_starts_with_ci(rel, str_lit("textures/lights/"))) {
        kind = asset_kind_light;
    }
    else if (str_starts_with_ci(rel, str_lit("textures/terrain/"))
          || str_starts_with_ci(rel, str_lit("textures/patterns/"))
          || str_starts_with_ci(rel, str_lit("textures/tilesets/simple/"))) {
        kind = asset_kind_floor;
    }
    else if (str_starts_with_ci(rel, str_lit("textures/caves/"))) {
        kind = str_contains_ci(stem, str_lit("wall")) ? asset_kind_wall : asset_kind_floor;
    }
    else if (str_starts_with_ci(rel, str_lit("textures/materials/"))) {
        kind = str_ends_with_ci(stem, str_lit("_border"))
            ? asset_kind_path : asset_kind_floor;
    }

    *kind_out = kind;
    *flags_out = flags;
    return true;
}

static void scan_probe_fd(
        struct scan_state *st, int fd, uint64_t off, uint64_t size,
        uint32_t *w_out, uint32_t *h_out)
{
    *w_out = 0;
    *h_out = 0;
    if (fd < 0 || !size) return;

    size_t len = (size_t) locus_min(size, (uint64_t) scan_probe_bytes);
    if (!file_read_range_fd(fd, off, st->probe_buf, len)) return;

    struct image_info info = {0};
    if (!image_probe(st->probe_buf, len, &info)) return;
    *w_out = info.w;
    *h_out = info.h;
}


// -----------------------------------------------------------------------------
// path normalization & pack metadata map
// -----------------------------------------------------------------------------

struct scan_path_meta
{
    uint32_t key_off, key_len;
    arr(struct assets_str_ref) tags;
    bool colorable;
};

struct scan_pack_meta
{
    struct strbuf pool;
    arr(struct scan_path_meta) items;
    struct htable map; // assets_uri_id(rel_lower) -> item_ix + 1
};

static void scan_pack_meta_free(struct scan_pack_meta *m)
{
    for (size_t i = 0; i < m->items.len; ++i)
        arr_free(&m->items.v[i].tags);
    arr_free(&m->items);
    strbuf_free(&m->pool);
    htable_free(&m->map);
}

static void scan_norm_slashes(struct str raw, struct strbuf *out)
{
    strbuf_clear(out);
    strbuf_reserve(out, raw.len + 1U);

    bool prev_slash = true;
    for (size_t i = 0; i < raw.len; ++i) {
        char c = (raw.str[i] == '\\') ? '/' : raw.str[i];
        if (c == '/' && prev_slash) continue;
        prev_slash = (c == '/');
        strbuf_push(out, c);
    }
}

static void scan_norm_dd_rel(
        struct str raw, struct str pack_prefix, struct strbuf *out)
{
    scan_norm_slashes(str_strip_prefix(raw, str_lit("res://")), out);

    struct str s = strbuf_str(out);
    if (pack_prefix.len && str_starts_with_ci(s, pack_prefix)) {
        strbuf_erase(out, 0, pack_prefix.len);
        return;
    }

    if (!str_starts_with_ci(s, str_lit("packs/"))) return;
    struct str_split cut = str_cut_char(str_drop_head(s, 6U), '/');
    if (!cut.ok) return;

    struct str rest = cut.tail;
    if (str_starts_with_ci(rest, str_lit("textures/"))
     || str_starts_with_ci(rest, str_lit("data/"))
     || str_eq_ci(rest, str_lit("pack.json"))
     || str_eq_ci(rest, str_lit("preview.png"))
     || str_starts_with_ci(rest, str_lit("thumbnails/"))) {
        size_t drop = (size_t) (rest.str - s.str);
        strbuf_erase(out, 0, drop);
    }
}

static size_t scan_meta_lookup(const struct scan_pack_meta *m, struct str rel_lower)
{
    if (!rel_lower.len || !m->items.len) return SIZE_MAX;
    struct htable_ret r = htable_get(&m->map, assets_uri_id(rel_lower));
    if (!r.ok) return SIZE_MAX;

    size_t ix = (size_t) (r.value - 1U);
    const struct scan_path_meta *it = &m->items.v[ix];
    if (str_eq(make_str(m->pool.str + it->key_off, it->key_len), rel_lower))
        return ix;

    for (size_t i = 0; i < m->items.len; ++i) {
        it = &m->items.v[i];
        if (str_eq(make_str(m->pool.str + it->key_off, it->key_len), rel_lower))
            return i;
    }
    return SIZE_MAX;
}

static struct scan_path_meta *scan_meta_upsert(
        struct scan_pack_meta *m, struct str rel_lower)
{
    if (!rel_lower.len) return nullptr;
    size_t ix = scan_meta_lookup(m, rel_lower);
    if (ix != SIZE_MAX) return &m->items.v[ix];

    uint32_t off = (uint32_t) m->pool.len;
    strbuf_append(&m->pool, rel_lower);
    struct scan_path_meta *it = arr_add(&m->items);
    it->key_off = off;
    it->key_len = (uint32_t) rel_lower.len;
    (void) htable_put(&m->map, assets_uri_id(rel_lower), (uint64_t) m->items.len);
    return it;
}

static const struct scan_path_meta *scan_meta_find(
        const struct scan_pack_meta *m, struct str rel_lower)
{
    size_t ix = scan_meta_lookup(m, rel_lower);
    return ix != SIZE_MAX ? &m->items.v[ix] : nullptr;
}

static void scan_meta_add_tag(
        struct scan_pack_meta *m, struct str rel_lower, struct str tag)
{
    tag = str_trim(tag);
    if (!tag.len) return;

    struct scan_path_meta *it = scan_meta_upsert(m, rel_lower);
    if (!it) return;
    if (str_eq_ci(tag, str_lit("colorable"))) it->colorable = true;

    for (size_t i = 0; i < it->tags.len; ++i) {
        struct str cur = make_str(m->pool.str + it->tags.v[i].off, it->tags.v[i].len);
        if (str_eq_ci(cur, tag)) return;
    }

    uint32_t off = (uint32_t) m->pool.len;
    strbuf_append(&m->pool, tag);
    arr_push(&it->tags, (struct assets_str_ref) { .off = off, .len = (uint32_t) tag.len });
}


// -----------------------------------------------------------------------------
// pack.json, tags, walls, & tilesets parsing
// -----------------------------------------------------------------------------

struct scan_pack_hdr
{
    struct strbuf id;
    struct strbuf name;
    struct strbuf author;
    struct strbuf version;
    struct strbuf prefix;
    struct assets_color_override color;
};

static void scan_pack_hdr_free(struct scan_pack_hdr *h)
{
    strbuf_free(&h->id);
    strbuf_free(&h->name);
    strbuf_free(&h->author);
    strbuf_free(&h->version);
    strbuf_free(&h->prefix);
}

static const struct assets_pck_entry *scan_find_pack_json(
        const struct assets_pck *pck, struct strbuf *prefix_out)
{
    strbuf_clear(prefix_out);
    const struct assets_pck_entry *fallback = nullptr;
    locus_cleanup(strbuf_free) struct strbuf norm = {0};
    locus_cleanup(strbuf_free) struct strbuf fallback_prefix = {0};

    for (size_t i = 0; i < pck->entries.len; ++i) {
        const struct assets_pck_entry *pe = &pck->entries.v[i];
        scan_norm_slashes(assets_pck_entry_path(pck, pe), &norm);
        struct str p = strbuf_str(&norm);

        if (str_eq_ci(p, str_lit("pack.json"))) return pe;
        if (!fallback && str_ends_with_ci(p, str_lit("/pack.json"))) {
            fallback = pe;
            strbuf_set(&fallback_prefix, str_drop_tail(p, 9U));
        }
    }

    if (fallback) strbuf_set(prefix_out, strbuf_str(&fallback_prefix));
    return fallback;
}

static void scan_parse_pack_json(
        int fd, const struct assets_pck *pck, struct str disk_path,
        struct scan_pack_hdr *hdr)
{
    const struct assets_pck_entry *pe = scan_find_pack_json(pck, &hdr->prefix);
    if (pe) {
        locus_cleanup(strbuf_free) struct strbuf raw = {0};
        locus_cleanup(json_free) struct json_doc doc = {0};
        struct json_opts opts = { .quiet = true };
        if (assets_pck_extract_fd(fd, pe, scan_meta_max_bytes, &raw)
         && json_parse_opts(str_lit("pack.json"), strbuf_str(&raw), opts, &doc)) {
            json_node_t root = json_root(&doc);
            struct str s = {0};
            if (json_get_str(&doc, root, str_lit("id"), &s)) strbuf_set(&hdr->id, str_trim(s));
            if (json_get_str(&doc, root, str_lit("name"), &s)) strbuf_set(&hdr->name, str_trim(s));
            if (json_get_str(&doc, root, str_lit("author"), &s)) strbuf_set(&hdr->author, str_trim(s));
            if (json_get_str(&doc, root, str_lit("version"), &s)) strbuf_set(&hdr->version, str_trim(s));

            json_node_t ov = json_obj_get(&doc, root, str_lit("custom_color_overrides"));
            if (json_type(&doc, ov) == json_obj) {
                (void) json_get_bool(&doc, ov, str_lit("enabled"), &hdr->color.enabled);
                double val = 0.0;
                if (json_get_f64(&doc, ov, str_lit("min_redness"), &val) && isfinite(val))
                    hdr->color.min_redness = (float) val;
                if (json_get_f64(&doc, ov, str_lit("red_tolerance"), &val) && isfinite(val))
                    hdr->color.red_tolerance = (float) val;
                if (json_get_f64(&doc, ov, str_lit("min_saturation"), &val) && isfinite(val))
                    hdr->color.min_saturation = (float) val;
            }
        }
    }

    if (strbuf_empty(&hdr->id)) strbuf_set(&hdr->id, path_stem(disk_path));
    if (strbuf_empty(&hdr->name)) strbuf_set(&hdr->name, strbuf_str(&hdr->id));
}

struct scan_tag_set_map
{
    arr(struct assets_str_ref) tag_lower;
    arr(arr(struct str)) sets;
    struct strbuf pool;
    struct htable by_tag;
};

static inline struct str scan_tag_set_str(
        const struct scan_tag_set_map *m, size_t ix)
{
    struct assets_str_ref ref = m->tag_lower.v[ix];
    return make_str(m->pool.str + ref.off, ref.len);
}

static void scan_tag_set_map_free(struct scan_tag_set_map *m)
{
    for (size_t i = 0; i < m->sets.len; ++i)
        arr_free(&m->sets.v[i]);
    arr_free(&m->sets);
    arr_free(&m->tag_lower);
    strbuf_free(&m->pool);
    htable_free(&m->by_tag);
}

static size_t scan_tag_set_find(const struct scan_tag_set_map *m, struct str lower)
{
    struct htable_ret r = htable_get(&m->by_tag, assets_uri_id(lower));
    if (!r.ok) return SIZE_MAX;
    size_t ix = (size_t) (r.value - 1U);
    if (str_eq(scan_tag_set_str(m, ix), lower)) return ix;
    for (size_t i = 0; i < m->tag_lower.len; ++i) {
        if (str_eq(scan_tag_set_str(m, i), lower)) return i;
    }
    return SIZE_MAX;
}

static void scan_parse_tag_sets(
        const struct json_doc *doc, json_node_t root, struct scan_tag_set_map *map)
{
    json_node_t sets_obj = json_obj_get(doc, root, str_lit("sets"));
    if (json_type(doc, sets_obj) != json_obj) return;

    locus_cleanup(strbuf_free) struct strbuf lower = {0};
    json_foreach(doc, sets_obj, set_node) {
        struct str set_name = str_trim(json_key(doc, set_node));
        if (!set_name.len) continue;

        json_foreach(doc, set_node, tag_node) {
            struct str tag = {0};
            if (!json_as_str(doc, tag_node, &tag)) continue;
            tag = str_trim(tag);
            if (!tag.len) continue;

            strbuf_set(&lower, tag);
            strbuf_to_lower(&lower);
            size_t ix = scan_tag_set_find(map, strbuf_str(&lower));
            if (ix == SIZE_MAX) {
                uint32_t off = (uint32_t) map->pool.len;
                strbuf_append(&map->pool, strbuf_str(&lower));
                ix = map->tag_lower.len;
                arr_push(&map->tag_lower, (struct assets_str_ref) {
                    .off = off, .len = (uint32_t) lower.len,
                });
                arr_add(&map->sets);
                (void) htable_put(&map->by_tag, assets_uri_id(strbuf_str(&lower)), ix + 1U);
            }
            arr_push(&map->sets.v[ix], set_name);
        }
    }
}

static void scan_parse_dd_tags(
        int fd, const struct assets_pck *pck, const struct scan_pack_hdr *hdr,
        struct scan_pack_meta *meta)
{
    struct str prefix = strbuf_str(&hdr->prefix);
    locus_cleanup(strbuf_free) struct strbuf norm = {0};
    const struct assets_pck_entry *pe = nullptr;

    for (size_t i = 0; i < pck->entries.len; ++i) {
        scan_norm_dd_rel(assets_pck_entry_path(pck, &pck->entries.v[i]), prefix, &norm);
        if (str_eq_ci(strbuf_str(&norm), str_lit("data/default.dungeondraft_tags"))) {
            pe = &pck->entries.v[i];
            break;
        }
    }
    if (!pe) return;

    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    locus_cleanup(json_free) struct json_doc doc = {0};
    struct json_opts opts = { .quiet = true };
    if (!assets_pck_extract_fd(fd, pe, scan_meta_max_bytes, &raw)
     || !json_parse_opts(str_lit("default.dungeondraft_tags"), strbuf_str(&raw), opts, &doc))
        return;

    json_node_t root = json_root(&doc);
    locus_cleanup(scan_tag_set_map_free) struct scan_tag_set_map set_map = {0};
    scan_parse_tag_sets(&doc, root, &set_map);

    json_node_t tags_obj = json_obj_get(&doc, root, str_lit("tags"));
    locus_cleanup(strbuf_free) struct strbuf tag_lower = {0};
    json_foreach(&doc, tags_obj, tag_node) {
        struct str tag = str_trim(json_key(&doc, tag_node));
        if (!tag.len) continue;
        strbuf_set(&tag_lower, tag);
        strbuf_to_lower(&tag_lower);
        size_t set_ix = scan_tag_set_find(&set_map, strbuf_str(&tag_lower));

        json_foreach(&doc, tag_node, path_node) {
            struct str raw_rel = {0};
            if (!json_as_str(&doc, path_node, &raw_rel)) continue;
            scan_norm_dd_rel(raw_rel, prefix, &norm);
            strbuf_to_lower(&norm);
            scan_meta_add_tag(meta, strbuf_str(&norm), tag);
            if (set_ix != SIZE_MAX) {
                for (size_t k = 0; k < set_map.sets.v[set_ix].len; ++k)
                    scan_meta_add_tag(meta, strbuf_str(&norm), set_map.sets.v[set_ix].v[k]);
            }
        }
    }
}

static void scan_parse_dd_colorables(
        int fd, const struct assets_pck *pck, const struct scan_pack_hdr *hdr,
        struct scan_pack_meta *meta)
{
    struct str prefix = strbuf_str(&hdr->prefix);
    locus_cleanup(strbuf_free) struct strbuf norm = {0};
    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    locus_cleanup(json_free) struct json_doc doc = {0};
    struct json_opts opts = { .quiet = true };

    for (size_t i = 0; i < pck->entries.len; ++i) {
        const struct assets_pck_entry *pe = &pck->entries.v[i];
        scan_norm_dd_rel(assets_pck_entry_path(pck, pe), prefix, &norm);
        struct str np = strbuf_str(&norm);

        bool is_wall = str_starts_with_ci(np, str_lit("data/walls/"))
                    && path_has_ext(np, str_lit("dungeondraft_wall"));
        bool is_tile = str_starts_with_ci(np, str_lit("data/tilesets/"))
                    && path_has_ext(np, str_lit("dungeondraft_tileset"));
        if (!is_wall && !is_tile) continue;

        if (!assets_pck_extract_fd(fd, pe, scan_meta_max_bytes, &raw)
         || !json_parse_opts(np, strbuf_str(&raw), opts, &doc))
            continue;

        json_node_t root = json_root(&doc);
        struct str type_str = {0}, tex_path = {0};
        if (json_get_str(&doc, root, str_lit("type"), &type_str)
         && str_eq_ci(str_trim(type_str), str_lit("custom_color"))
         && json_get_str(&doc, root, str_lit("path"), &tex_path)) {
            scan_norm_dd_rel(tex_path, prefix, &norm);
            strbuf_to_lower(&norm);
            struct scan_path_meta *it = scan_meta_upsert(meta, strbuf_str(&norm));
            if (it) it->colorable = true;
        }
    }
}
