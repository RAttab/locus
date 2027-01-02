/* scan_pack.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// dungeondraft classification
// -----------------------------------------------------------------------------

constexpr size_t scan_meta_max_bytes = (size_t) 16 << 20;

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

    static const struct { struct str prefix; enum asset_kind kind; } dd_prefixes[] = {
        { str_lit("textures/objects/"),         asset_kind_object },
        { str_lit("textures/paths/"),           asset_kind_path },
        { str_lit("textures/portals/"),         asset_kind_portal },
        { str_lit("textures/lights/"),          asset_kind_light },
        { str_lit("textures/terrain/"),         asset_kind_floor },
        { str_lit("textures/patterns/"),        asset_kind_floor },
        { str_lit("textures/tilesets/simple/"), asset_kind_floor },
    };

    if (str_starts_with_ci(rel, str_lit("textures/walls/"))) {
        kind = asset_kind_wall;
        if (str_ends_with_ci(stem, str_lit("_wall_end"))
         || str_ends_with_ci(stem, str_lit("_end")))
            flags |= asset_flag_wall_end;
    }
    else if (str_starts_with_ci(rel, str_lit("textures/caves/"))) {
        kind = str_contains_ci(stem, str_lit("wall")) ? asset_kind_wall : asset_kind_floor;
    }
    else if (str_starts_with_ci(rel, str_lit("textures/materials/"))) {
        kind = str_ends_with_ci(stem, str_lit("_border"))
            ? asset_kind_path : asset_kind_floor;
    }
    else {
        for (size_t i = 0; i < array_len(dd_prefixes); ++i) {
            if (str_starts_with_ci(rel, dd_prefixes[i].prefix)) {
                kind = dd_prefixes[i].kind;
                break;
            }
        }
    }

    *kind_out = kind;
    *flags_out = flags;
    return true;
}


// -----------------------------------------------------------------------------
// path normalization & pack metadata map
// -----------------------------------------------------------------------------

struct scan_path_meta
{
    arr(struct assets_str_ref) tags;
    bool colorable;
};

struct scan_pack_meta
{
    struct strbuf pool;
    arr(struct scan_path_meta) items;
    struct htable map; // str_hash_key(rel_lower) -> item_ix + 1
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
    raw = assets_pck_strip_scheme(raw);
    scan_norm_slashes(raw, out);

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

// Relies on 64-bit wyhash uniqueness at Locus's scale (see utils/hash.h).
static size_t scan_meta_lookup(const struct scan_pack_meta *m, struct str rel_lower)
{
    if (!rel_lower.len || !m->items.len) return SIZE_MAX;
    struct htable_ret r = htable_get(&m->map, str_hash_key(rel_lower));
    return r.ok ? (size_t) (r.value - 1U) : SIZE_MAX;
}

static struct scan_path_meta *scan_meta_upsert(
        struct scan_pack_meta *m, struct str rel_lower)
{
    if (!rel_lower.len) return nullptr;
    size_t ix = scan_meta_lookup(m, rel_lower);
    if (ix != SIZE_MAX) return &m->items.v[ix];

    struct scan_path_meta *it = arr_add(&m->items);
    (void) htable_put(&m->map, str_hash_key(rel_lower), (uint64_t) m->items.len);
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
        struct str cur = assets_pool_str(strbuf_str(&m->pool), it->tags.v[i]);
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
        scan_norm_slashes(pe->path, &norm);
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

static void scan_parse_color_override(
        const struct json_doc *doc, json_node_t root, struct scan_pack_hdr *hdr)
{
    json_node_t ov = json_obj_get(doc, root, str_lit("custom_color_overrides"));
    if (json_type(doc, ov) != json_obj) return;

    (void) json_get_bool(doc, ov, str_lit("enabled"), &hdr->color.enabled);
    double val = 0.0;
    if (json_get_f64(doc, ov, str_lit("min_redness"), &val) && isfinite(val))
        hdr->color.min_redness = (float) val;
    if (json_get_f64(doc, ov, str_lit("red_tolerance"), &val) && isfinite(val))
        hdr->color.red_tolerance = (float) val;
    if (json_get_f64(doc, ov, str_lit("min_saturation"), &val) && isfinite(val))
        hdr->color.min_saturation = (float) val;
}

static bool scan_parse_pack_json(
        const struct assets_pck *pck, struct str disk_path,
        struct scan_pack_hdr *hdr)
{
    const struct assets_pck_entry *pe = scan_find_pack_json(pck, &hdr->prefix);
    locus_cleanup(json_free) struct json_doc doc = {0};
    struct json_opts opts = { .quiet = true };
    if (pe && pe->size <= scan_meta_max_bytes
     && json_parse_opts(str_lit("pack.json"), assets_pck_entry_str(pe), opts, &doc)) {
        json_node_t root = json_root(&doc);
        struct str s = {0};
        if (json_get_str(&doc, root, str_lit("id"), &s)) {
            if (assets_str_has_ctrl(s)) return false;
            strbuf_set(&hdr->id, str_trim(s));
        }
        if (json_get_str(&doc, root, str_lit("name"), &s)) strbuf_set(&hdr->name, str_trim(s));
        if (json_get_str(&doc, root, str_lit("author"), &s)) strbuf_set(&hdr->author, str_trim(s));
        if (json_get_str(&doc, root, str_lit("version"), &s)) strbuf_set(&hdr->version, str_trim(s));
        scan_parse_color_override(&doc, root, hdr);
    }

    if (strbuf_empty(&hdr->id)) strbuf_set(&hdr->id, path_stem(disk_path));
    if (strbuf_empty(&hdr->id) || assets_str_has_ctrl(strbuf_str(&hdr->id)))
        return false;
    if (strbuf_empty(&hdr->name)) strbuf_set(&hdr->name, strbuf_str(&hdr->id));
    return true;
}

struct scan_tag_set_map
{
    arr(arr(struct str)) sets;
    struct htable by_tag;
};

static void scan_tag_set_map_free(struct scan_tag_set_map *m)
{
    for (size_t i = 0; i < m->sets.len; ++i)
        arr_free(&m->sets.v[i]);
    arr_free(&m->sets);
    htable_free(&m->by_tag);
}

// Relies on 64-bit wyhash uniqueness at Locus's scale (see utils/hash.h).
static size_t scan_tag_set_find(const struct scan_tag_set_map *m, struct str tag)
{
    struct htable_ret r = htable_get(&m->by_tag, str_hash_key_ci(tag));
    return r.ok ? (size_t) (r.value - 1U) : SIZE_MAX;
}

static void scan_tag_set_add(
        struct scan_tag_set_map *map, struct str tag, struct str set_name)
{
    tag = str_trim(tag);
    if (!tag.len) return;

    size_t ix = scan_tag_set_find(map, tag);
    if (ix == SIZE_MAX) {
        ix = map->sets.len;
        arr_add(&map->sets);
        (void) htable_put(&map->by_tag, str_hash_key_ci(tag), ix + 1U);
    }
    arr_push(&map->sets.v[ix], set_name);
}

static void scan_parse_tag_sets(
        const struct json_doc *doc, json_node_t root, struct scan_tag_set_map *map)
{
    json_node_t sets_obj = json_obj_get(doc, root, str_lit("sets"));
    if (json_type(doc, sets_obj) != json_obj) return;

    json_foreach(doc, sets_obj, set_node) {
        struct str set_name = str_trim(json_key(doc, set_node));
        if (!set_name.len) continue;

        json_foreach(doc, set_node, tag_node) {
            struct str tag = {0};
            if (json_as_str(doc, tag_node, &tag))
                scan_tag_set_add(map, tag, set_name);
        }
    }
}

static void scan_meta_add_tag_with_sets(
        struct scan_pack_meta *meta, struct str rel_lower,
        struct str tag, const struct scan_tag_set_map *set_map, size_t set_ix)
{
    scan_meta_add_tag(meta, rel_lower, tag);
    if (set_ix == SIZE_MAX) return;
    for (size_t k = 0; k < set_map->sets.v[set_ix].len; ++k)
        scan_meta_add_tag(meta, rel_lower, set_map->sets.v[set_ix].v[k]);
}

static void scan_parse_dd_tags_entry(
        const struct assets_pck_entry *pe, struct str prefix,
        struct scan_pack_meta *meta)
{
    if (pe->size > scan_meta_max_bytes) return;
    locus_cleanup(json_free) struct json_doc doc = {0};
    struct json_opts opts = { .quiet = true };
    if (!json_parse_opts(str_lit("default.dungeondraft_tags"), assets_pck_entry_str(pe), opts, &doc))
        return;

    json_node_t root = json_root(&doc);
    locus_cleanup(scan_tag_set_map_free) struct scan_tag_set_map set_map = {0};
    scan_parse_tag_sets(&doc, root, &set_map);

    json_node_t tags_obj = json_obj_get(&doc, root, str_lit("tags"));
    locus_cleanup(strbuf_free) struct strbuf norm = {0};
    json_foreach(&doc, tags_obj, tag_node) {
        struct str tag = str_trim(json_key(&doc, tag_node));
        if (!tag.len) continue;

        size_t set_ix = scan_tag_set_find(&set_map, tag);
        json_foreach(&doc, tag_node, path_node) {
            struct str raw_rel = {0};
            if (!json_as_str(&doc, path_node, &raw_rel)) continue;
            scan_norm_dd_rel(raw_rel, prefix, &norm);
            strbuf_to_lower(&norm);
            scan_meta_add_tag_with_sets(meta, strbuf_str(&norm), tag, &set_map, set_ix);
        }
    }
}

static void scan_parse_dd_colorable_entry(
        const struct assets_pck_entry *pe, struct str np, struct str prefix,
        struct scan_pack_meta *meta, struct strbuf *norm)
{
    if (pe->size > scan_meta_max_bytes) return;
    locus_cleanup(json_free) struct json_doc doc = {0};
    struct json_opts opts = { .quiet = true };
    if (!json_parse_opts(np, assets_pck_entry_str(pe), opts, &doc))
        return;

    json_node_t root = json_root(&doc);
    struct str type_str = {0}, tex_path = {0};
    if (json_get_str(&doc, root, str_lit("type"), &type_str)
     && str_eq_ci(str_trim(type_str), str_lit("custom_color"))
     && json_get_str(&doc, root, str_lit("path"), &tex_path)) {
        scan_norm_dd_rel(tex_path, prefix, norm);
        strbuf_to_lower(norm);
        struct scan_path_meta *it = scan_meta_upsert(meta, strbuf_str(norm));
        if (it) it->colorable = true;
    }
}

static void scan_parse_dd_meta(
        const struct assets_pck *pck, const struct scan_pack_hdr *hdr,
        struct scan_pack_meta *meta)
{
    struct str prefix = strbuf_str(&hdr->prefix);
    locus_cleanup(strbuf_free) struct strbuf norm = {0};
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    bool parsed_tags = false;

    for (size_t i = 0; i < pck->entries.len; ++i) {
        const struct assets_pck_entry *pe = &pck->entries.v[i];
        scan_norm_dd_rel(pe->path, prefix, &norm);
        struct str np = strbuf_str(&norm);

        if (!parsed_tags && str_eq_ci(np, str_lit("data/default.dungeondraft_tags"))) {
            parsed_tags = true;
            scan_parse_dd_tags_entry(pe, prefix, meta);
            continue;
        }

        bool is_wall = str_starts_with_ci(np, str_lit("data/walls/"))
                    && path_has_ext(np, str_lit("dungeondraft_wall"));
        bool is_tile = str_starts_with_ci(np, str_lit("data/tilesets/"))
                    && path_has_ext(np, str_lit("dungeondraft_tileset"));
        if (is_wall || is_tile)
            scan_parse_dd_colorable_entry(pe, np, prefix, meta, &scratch);
    }
}
