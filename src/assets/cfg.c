/* cfg.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static void assets_root_cfg_free(struct assets_root_cfg *r)
{
    if (!r) return;
    strbuf_free(&r->id);
    strbuf_free(&r->path);
    *r = (struct assets_root_cfg) {0};
}

static void assets_user_tag_cfg_free(struct assets_user_tag_cfg *u)
{
    if (!u) return;
    strbuf_free(&u->uri);
    for (size_t i = 0; i < u->tags.len; ++i)
        strbuf_free(&u->tags.v[i]);
    arr_free(&u->tags);
    *u = (struct assets_user_tag_cfg) {0};
}

static size_t assets_cfg_find_root(const struct assets_cfg *cfg, struct str id)
{
    for (size_t i = 0; i < cfg->roots.len; ++i) {
        if (str_eq(strbuf_str(&cfg->roots.v[i].id), id)) return i;
    }
    return SIZE_MAX;
}

static void assets_cfg_upsert_root(
        struct assets_cfg *cfg, const struct assets_root_cfg *root)
{
    size_t ix = assets_cfg_find_root(cfg, strbuf_str(&root->id));
    if (ix == SIZE_MAX) {
        struct assets_root_cfg copy = {
            .id = strbuf_clone(&root->id),
            .path = strbuf_clone(&root->path),
            .default_kind = root->default_kind,
            .enabled = root->enabled,
            .implicit = root->implicit,
        };
        arr_push(&cfg->roots, copy);
        return;
    }

    struct assets_root_cfg *dst = &cfg->roots.v[ix];
    strbuf_set(&dst->path, strbuf_str(&root->path));
    dst->default_kind = root->default_kind;
    dst->enabled = root->enabled;
    dst->implicit = dst->implicit || root->implicit;
}

static void assets_cfg_preserve_implicit(
        struct assets_cfg *dst, const struct assets_cfg *prev)
{
    const struct assets_root_cfg *imp = nullptr;
    for (size_t i = 0; i < prev->roots.len; ++i) {
        if (prev->roots.v[i].implicit) { imp = &prev->roots.v[i]; break; }
    }
    if (!imp) return;

    size_t ix = assets_cfg_find_root(dst, strbuf_str(&imp->id));
    if (ix != SIZE_MAX) {
        dst->roots.v[ix].implicit = true;
        return;
    }

    (void) arr_grow(&dst->roots, 1);
    if (dst->roots.len)
        memmove(dst->roots.v + 1, dst->roots.v, dst->roots.len * sizeof(*dst->roots.v));
    dst->roots.len++;
    dst->roots.v[0] = (struct assets_root_cfg) {
        .id = strbuf_clone(&imp->id),
        .path = strbuf_clone(&imp->path),
        .default_kind = imp->default_kind,
        .enabled = imp->enabled,
        .implicit = true,
    };
}


// -----------------------------------------------------------------------------
// reader
// -----------------------------------------------------------------------------

static bool assets_cfg_read_root_field(
        struct reader *in, struct str key, struct assets_root_cfg *root)
{
    if (str_eq(key, str_lit("id")))
        return reader_str(in, &root->id) && reader_close(in);
    if (str_eq(key, str_lit("path")))
        return reader_str(in, &root->path) && reader_close(in);
    if (str_eq(key, str_lit("enabled")))
        return reader_bool(in, &root->enabled) && reader_close(in);

    if (str_eq(key, str_lit("kind"))) {
        locus_cleanup(strbuf_free) struct strbuf scratch = {0};
        struct str kind_str = {0};
        if (!reader_sym_or_str(in, &kind_str, &scratch) || !reader_close(in))
            return false;
        enum asset_kind kind = asset_kind_parse(kind_str);
        if (kind == asset_kind_nil && !str_eq_ci(kind_str, str_lit("nil"))) {
            reader_errf(in, "invalid root kind '%.*s'", str_fmt_n(kind_str, 64));
            return false;
        }
        root->default_kind = kind;
        return true;
    }

    return reader_skip_rest(in) && reader_close(in);
}

static bool assets_cfg_read_root(struct reader *in, struct assets_cfg *cfg)
{
    locus_cleanup(assets_root_cfg_free) struct assets_root_cfg root = { .enabled = true };
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (!assets_cfg_read_root_field(in, key, &root)) return false;
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (strbuf_empty(&root.id) || strbuf_empty(&root.path)) {
        reader_err(in, "root entry missing required id or path");
        return false;
    }

    assets_cfg_upsert_root(cfg, &root);
    return true;
}

static bool assets_cfg_read_roots(struct reader *in, struct assets_cfg *cfg)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("root"))) {
            if (!assets_cfg_read_root(in, cfg)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool assets_cfg_read_disabled(struct reader *in, struct assets_cfg *cfg)
{
    locus_cleanup(strbuf_free) struct strbuf pack = {0};
    while (reader_more(in)) {
        if (!reader_str(in, &pack)) return false;
        if (!strbuf_empty(&pack))
            assets_cfg_set_pack_disabled(cfg, strbuf_str(&pack), true);
    }
    return reader_ok(in) && reader_close(in);
}

static bool assets_cfg_read_favorites(struct reader *in, struct assets_cfg *cfg)
{
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    while (reader_more(in)) {
        if (!reader_str(in, &uri)) return false;
        if (strbuf_empty(&uri)) continue;

        asset_id id = assets_uri_id(strbuf_str(&uri));
        if (!hset_test(cfg->favorites, id)) {
            cfg->favorites = hset_put(cfg->favorites, id);
            arr_push(&cfg->favorite_uris, strbuf_clone(&uri));
        }
    }
    return reader_ok(in) && reader_close(in);
}

typedef typeof(((struct assets_user_tag_cfg *) nullptr)->tags) assets_tag_arr;

static void assets_cfg_free_tag_arr(assets_tag_arr *tags)
{
    for (size_t i = 0; i < tags->len; ++i)
        strbuf_free(&tags->v[i]);
    arr_free(tags);
}

static bool assets_cfg_read_asset_tags(struct reader *in, struct assets_cfg *cfg)
{
    if (!reader_more(in)) {
        reader_err(in, "expected asset URI in (asset ...)");
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    if (!reader_str(in, &uri)) return false;
    if (strbuf_empty(&uri)) {
        reader_err(in, "empty asset URI in user_tags");
        return false;
    }

    locus_cleanup(assets_cfg_free_tag_arr) assets_tag_arr bufs = {0};
    locus_cleanup(strbuf_free) struct strbuf tag = {0};
    while (reader_more(in)) {
        if (!reader_str(in, &tag)) return false;
        if (!strbuf_empty(&tag)) arr_push(&bufs, strbuf_clone(&tag));
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    locus_cleanup(arr_cleanup) arr(struct str) views = {0};
    arr_reserve(&views, bufs.len);
    for (size_t i = 0; i < bufs.len; ++i)
        arr_push(&views, strbuf_str(&bufs.v[i]));

    struct str u = strbuf_str(&uri);
    assets_cfg_set_user_tags(cfg, assets_uri_id(u), u, views.v, views.len);
    return true;
}

static bool assets_cfg_read_user_tags(struct reader *in, struct assets_cfg *cfg)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("asset"))) {
            if (!assets_cfg_read_asset_tags(in, cfg)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool assets_cfg_read_assets_key(
        struct reader *in, struct str key, struct assets_cfg *cfg)
{
    if (str_eq(key, str_lit("version"))) {
        uint64_t ver = 0;
        if (!reader_u64(in, &ver) || !reader_close(in)) return false;
        if (ver != 1U) {
            reader_errf(in, "unsupported assets config version %lu", ver);
            return false;
        }
        return true;
    }
    if (str_eq(key, str_lit("tile_size"))) {
        int64_t ts = 0;
        if (!reader_i64(in, &ts) || !reader_close(in)) return false;
        if (ts < 0) {
            reader_errf(in, "negative tile_size %ld", ts);
            return false;
        }
        cfg->tile_size = (unit) ts;
        return true;
    }
    if (str_eq(key, str_lit("roots"))) return assets_cfg_read_roots(in, cfg);
    if (str_eq(key, str_lit("disabled_packs"))) return assets_cfg_read_disabled(in, cfg);
    if (str_eq(key, str_lit("favorites"))) return assets_cfg_read_favorites(in, cfg);
    if (str_eq(key, str_lit("user_tags"))) return assets_cfg_read_user_tags(in, cfg);

    return reader_skip_rest(in) && reader_close(in);
}

static bool assets_cfg_read_assets_form(struct reader *in, struct assets_cfg *cfg)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (!assets_cfg_read_assets_key(in, key, cfg)) return false;
    }
    return reader_ok(in) && reader_close(in);
}

static bool assets_cfg_load_reader(struct assets_cfg *cfg, struct reader *in)
{
    locus_cleanup(assets_cfg_free) struct assets_cfg tmp = {0};
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("assets"))) {
            if (!assets_cfg_read_assets_form(in, &tmp)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    assets_cfg_preserve_implicit(&tmp, cfg);
    assets_cfg_free(cfg);
    *cfg = tmp;
    tmp = (struct assets_cfg) {0};
    return true;
}


// -----------------------------------------------------------------------------
// writer
// -----------------------------------------------------------------------------

static void assets_cfg_write_body(const struct assets_cfg *cfg, struct writer *w)
{
    writer_open_form(w, "assets");
    writer_field_u64(w, "version", 1U);
    writer_field_i64(w, "tile_size", cfg->tile_size);

    if (cfg->roots.len) {
        writer_open_nl(w);
        writer_sym_cstr(w, "roots");
        for (size_t i = 0; i < cfg->roots.len; ++i) {
            const struct assets_root_cfg *r = &cfg->roots.v[i];
            writer_open_nl(w);
            writer_sym_cstr(w, "root");
            writer_field_str(w, "id", strbuf_str(&r->id));
            writer_field_str(w, "path", strbuf_str(&r->path));
            writer_field_sym(w, "kind", make_str_cstr(asset_kind_str(r->default_kind)));
            writer_field_bool(w, "enabled", r->enabled);
            writer_close_nl(w);
        }
        writer_close_nl(w);
    }

    if (cfg->disabled_packs.len) {
        writer_open_nl(w);
        writer_sym_cstr(w, "disabled_packs");
        for (size_t i = 0; i < cfg->disabled_packs.len; ++i)
            writer_str(w, strbuf_str(&cfg->disabled_packs.v[i]));
        writer_close(w);
    }

    if (cfg->favorite_uris.len) {
        writer_open_nl(w);
        writer_sym_cstr(w, "favorites");
        for (size_t i = 0; i < cfg->favorite_uris.len; ++i)
            writer_str(w, strbuf_str(&cfg->favorite_uris.v[i]));
        writer_close(w);
    }

    if (cfg->user_tags.len) {
        writer_open_nl(w);
        writer_sym_cstr(w, "user_tags");
        for (size_t i = 0; i < cfg->user_tags.len; ++i) {
            const struct assets_user_tag_cfg *u = &cfg->user_tags.v[i];
            writer_open_nl(w);
            writer_sym_cstr(w, "asset");
            writer_str(w, strbuf_str(&u->uri));
            for (size_t t = 0; t < u->tags.len; ++t)
                writer_str(w, strbuf_str(&u->tags.v[t]));
            writer_close(w);
        }
        writer_close_nl(w);
    }

    writer_close_nl(w);
}


// -----------------------------------------------------------------------------
// public API
// -----------------------------------------------------------------------------

void assets_cfg_init(struct assets_cfg *cfg, struct str default_root)
{
    assert(cfg);
    *cfg = (struct assets_cfg) {0};

    if (!str_empty(default_root)) {
        struct assets_root_cfg root = {
            .id = strbuf_from(str_lit("default")),
            .path = strbuf_from(default_root),
            .default_kind = asset_kind_object,
            .enabled = true,
            .implicit = true,
        };
        arr_push(&cfg->roots, root);
    }
}

void assets_cfg_free(struct assets_cfg *cfg)
{
    if (!cfg) return;

    for (size_t i = 0; i < cfg->roots.len; ++i)
        assets_root_cfg_free(&cfg->roots.v[i]);
    arr_free(&cfg->roots);

    for (size_t i = 0; i < cfg->disabled_packs.len; ++i)
        strbuf_free(&cfg->disabled_packs.v[i]);
    arr_free(&cfg->disabled_packs);

    for (size_t i = 0; i < cfg->favorite_uris.len; ++i)
        strbuf_free(&cfg->favorite_uris.v[i]);
    arr_free(&cfg->favorite_uris);

    hset_free(cfg->favorites);

    for (size_t i = 0; i < cfg->user_tags.len; ++i)
        assets_user_tag_cfg_free(&cfg->user_tags.v[i]);
    arr_free(&cfg->user_tags);

    htable_free(&cfg->user_tag_map);
    *cfg = (struct assets_cfg) {0};
}

bool assets_cfg_load(struct assets_cfg *cfg, struct str path)
{
    assert(cfg);
    if (!path_is_valid(path)) {
        errno = EINVAL;
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    locus_cleanup(config_close) struct config c = {0};
    struct reader *in = config_read(&c, strbuf_cstr(&cpath));
    if (!in) return false;

    return assets_cfg_load_reader(cfg, in);
}

bool assets_cfg_load_mem(struct assets_cfg *cfg, struct str name, struct str src)
{
    assert(cfg);
    assert(src.str || !src.len);

    locus_cleanup(strbuf_free) struct strbuf cname = {0};
    if (!str_empty(name)) strbuf_set(&cname, name);

    locus_cleanup(config_close) struct config c = {0};
    struct reader *in = config_read_mem(&c,
            cname.len ? strbuf_cstr(&cname) : "<mem>",
            src.str ? src.str : "", src.len);
    if (!in) return false;

    return assets_cfg_load_reader(cfg, in);
}

bool assets_cfg_save(const struct assets_cfg *cfg, struct str path)
{
    assert(cfg);
    if (!path_is_valid(path)) {
        errno = EINVAL;
        return false;
    }

    if (!dir_create_all(path_parent(path))) {
        errf_errno("unable to create parent dir for '%.*s'", str_fmt_n(path, 256));
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    locus_cleanup(config_close) struct config c = {0};
    struct writer *w = config_write(&c, strbuf_cstr(&cpath));
    if (!w) return false;

    assets_cfg_write_body(cfg, w);
    return config_commit(&c);
}

bool assets_cfg_save_mem(const struct assets_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    locus_cleanup(config_close) struct config c = {0};
    struct writer *w = config_write_mem(&c, out);
    if (!w) return false;

    assets_cfg_write_body(cfg, w);
    return config_commit(&c);
}

bool assets_cfg_is_pack_disabled(const struct assets_cfg *cfg, struct str pack_id)
{
    assert(cfg);
    if (str_empty(pack_id)) return false;
    for (size_t i = 0; i < cfg->disabled_packs.len; ++i) {
        if (str_eq(strbuf_str(&cfg->disabled_packs.v[i]), pack_id))
            return true;
    }
    return false;
}

void assets_cfg_set_pack_disabled(
        struct assets_cfg *cfg, struct str pack_id, bool disabled)
{
    assert(cfg);
    if (str_empty(pack_id)) return;

    size_t ix = SIZE_MAX;
    for (size_t i = 0; i < cfg->disabled_packs.len; ++i) {
        if (str_eq(strbuf_str(&cfg->disabled_packs.v[i]), pack_id)) {
            ix = i;
            break;
        }
    }

    if (disabled && ix == SIZE_MAX) {
        arr_push(&cfg->disabled_packs, strbuf_from(pack_id));
    }
    else if (!disabled && ix != SIZE_MAX) {
        strbuf_free(&cfg->disabled_packs.v[ix]);
        arr_erase(&cfg->disabled_packs, ix);
    }
}

bool assets_cfg_toggle_favorite(struct assets_cfg *cfg, asset_id id, struct str uri)
{
    assert(cfg && id != asset_id_nil);

    if (hset_test(cfg->favorites, id)) {
        (void) hset_del(cfg->favorites, id);
        for (size_t i = 0; i < cfg->favorite_uris.len; ++i) {
            if (assets_uri_id(strbuf_str(&cfg->favorite_uris.v[i])) == id) {
                strbuf_free(&cfg->favorite_uris.v[i]);
                arr_erase(&cfg->favorite_uris, i);
                break;
            }
        }
        return false;
    }

    cfg->favorites = hset_put(cfg->favorites, id);
    if (!str_empty(uri)) arr_push(&cfg->favorite_uris, strbuf_from(uri));
    return true;
}

void assets_cfg_set_user_tags(
        struct assets_cfg *cfg, asset_id id, struct str uri, const struct str *tags, size_t len)
{
    assert(cfg && id != asset_id_nil);

    locus_cleanup(assets_cfg_free_tag_arr) assets_tag_arr clean = {0};
    for (size_t i = 0; i < len; ++i) {
        struct str t = str_trim(tags[i]);
        if (str_empty(t)) continue;
        bool dup = false;
        for (size_t j = 0; j < clean.len; ++j) {
            if (str_eq(strbuf_str(&clean.v[j]), t)) { dup = true; break; }
        }
        if (!dup) arr_push(&clean, strbuf_from(t));
    }

    struct htable_ret r = htable_get(&cfg->user_tag_map, id);
    if (!clean.len) {
        if (!r.ok) return;
        size_t ix = (size_t) (r.value - 1U);
        assets_user_tag_cfg_free(&cfg->user_tags.v[ix]);
        (void) htable_del(&cfg->user_tag_map, id);
        arr_erase(&cfg->user_tags, ix);
        for (size_t i = ix; i < cfg->user_tags.len; ++i)
            (void) htable_xchg(&cfg->user_tag_map, cfg->user_tags.v[i].id, i + 1U);
        return;
    }

    if (r.ok) {
        struct assets_user_tag_cfg *u = &cfg->user_tags.v[r.value - 1U];
        if (!str_empty(uri)) strbuf_set(&u->uri, uri);
        assets_cfg_free_tag_arr(&u->tags);
        u->tags = clean;
        clean = (typeof(clean)) {0};
        return;
    }

    struct assets_user_tag_cfg entry = {
        .id = id,
        .uri = strbuf_from(uri),
        .tags = clean,
    };
    clean = (typeof(clean)) {0};
    arr_push(&cfg->user_tags, entry);
    (void) htable_put(&cfg->user_tag_map, id, cfg->user_tags.len);
}
