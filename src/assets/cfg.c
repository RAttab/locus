/* cfg.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static bool assets_cfg_read_ui(struct reader *in, struct assets_ui_cfg *ui);
static bool assets_cfg_read_ui_profiles(struct reader *in, struct assets_cfg *cfg);
static void assets_cfg_write_ui(struct writer *w, const struct assets_ui_cfg *ui);
static void assets_cfg_write_ui_profiles(struct writer *w, const struct assets_cfg *cfg);
static void assets_ui_profile_free(struct assets_ui_profile *p);

static bool assets_norm_root_path(struct str raw, struct strbuf *out)
{
    strbuf_clear(out);
    locus_cleanup(strbuf_free) struct strbuf exp = {0};
    bool ok = path_expand_home(&exp, raw);
    path_normalize(out, ok ? strbuf_str(&exp) : raw);
    return ok;
}

static struct assets_root_cfg assets_root_cfg_clone(const struct assets_root_cfg *r)
{
    return (struct assets_root_cfg) {
        .id = strbuf_clone(&r->id),
        .path = strbuf_clone(&r->path),
        .default_kind = r->default_kind,
        .enabled = r->enabled,
        .implicit = r->implicit,
    };
}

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
    strbuf_arr_free(&u->tags);
    *u = (struct assets_user_tag_cfg) {0};
}

static void assets_cfg_push_unique_tag(strbuf_arr *dst, struct str raw)
{
    struct str t = str_trim(raw);
    if (!str_empty(t)) (void) strbuf_arr_push_unique(dst, t, true);
}

static bool assets_cfg_toggle_str(strbuf_arr *list, struct str item, bool ci)
{
    if (ci) item = str_trim(item);
    if (str_empty(item)) return false;

    size_t ix = strbuf_arr_find(list, item, ci);
    if (ix != SIZE_MAX) {
        strbuf_arr_erase(list, ix);
        return false;
    }

    arr_push(list, strbuf_from(item));
    return true;
}

static void assets_cfg_apply_user_tags(
        struct assets_cfg *cfg, asset_id id, struct str uri, strbuf_arr *clean)
{
    assert(cfg && id != asset_id_nil);
    struct htable_ret r = htable_get(&cfg->user_tags.map, id);
    if (!clean->len) {
        if (!r.ok) return;
        size_t ix = (size_t) (r.value - 1U);
        assets_user_tag_cfg_free(&cfg->user_tags.list.v[ix]);
        (void) htable_del(&cfg->user_tags.map, id);
        arr_erase(&cfg->user_tags.list, ix);
        for (size_t i = ix; i < cfg->user_tags.list.len; ++i)
            (void) htable_xchg(&cfg->user_tags.map, cfg->user_tags.list.v[i].id, i + 1U);
        return;
    }

    if (r.ok) {
        struct assets_user_tag_cfg *u = &cfg->user_tags.list.v[r.value - 1U];
        if (!str_empty(uri)) strbuf_set(&u->uri, uri);
        strbuf_arr_free(&u->tags);
        u->tags = *clean;
        *clean = (strbuf_arr) {0};
        return;
    }

    struct assets_user_tag_cfg entry = {
        .id = id,
        .uri = strbuf_from(uri),
        .tags = *clean,
    };
    *clean = (strbuf_arr) {0};
    arr_push(&cfg->user_tags.list, entry);
    (void) htable_put(&cfg->user_tags.map, id, cfg->user_tags.list.len);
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
        arr_push(&cfg->roots, assets_root_cfg_clone(root));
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

    arr_insert(&dst->roots, 0, assets_root_cfg_clone(imp));
}


// -----------------------------------------------------------------------------
// reader
// -----------------------------------------------------------------------------

static bool assets_cfg_read_str_list(struct reader *in, strbuf_arr *dst, bool ci)
{
    locus_cleanup(strbuf_free) struct strbuf item = {0};
    while (reader_more(in)) {
        if (!reader_str(in, &item)) return false;
        struct str s = ci ? str_trim(strbuf_str(&item)) : strbuf_str(&item);
        if (!str_empty(s)) (void) strbuf_arr_push_unique(dst, s, ci);
    }
    return reader_ok(in) && reader_close(in);
}

static bool assets_cfg_read_kind(
        struct reader *in, const char *ctx, enum asset_kind *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str kind_str = {0};
    if (!reader_sym_or_str(in, &scratch, &kind_str) || !reader_close(in))
        return false;

    enum asset_kind kind = asset_kind_parse(kind_str);
    if (kind == asset_kind_nil
     && !str_eq_ci(kind_str, str_lit("nil"))
     && !str_eq_ci(kind_str, str_lit("pack"))) {
        reader_errf(in, "invalid %s kind '%.*s'", ctx, str_fmt_n(kind_str, 64));
        return false;
    }
    *out = kind;
    return true;
}

static bool assets_cfg_read_root_field(
        struct reader *in, struct str key, struct assets_root_cfg *root)
{
    if (str_eq(key, str_lit("id")))
        return reader_str(in, &root->id) && reader_close(in);
    if (str_eq(key, str_lit("path")))
        return reader_str(in, &root->path) && reader_close(in);
    if (str_eq(key, str_lit("enabled")))
        return reader_bool(in, &root->enabled) && reader_close(in);
    if (str_eq(key, str_lit("kind")))
        return assets_cfg_read_kind(in, "root", &root->default_kind);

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
    if (assets_str_has_ctrl(strbuf_str(&root.id))) {
        reader_err(in, "root id contains control character");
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

static bool assets_cfg_read_favorites(struct reader *in, struct assets_cfg *cfg)
{
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    while (reader_more(in)) {
        if (!reader_str(in, &uri)) return false;
        if (strbuf_empty(&uri)) continue;

        asset_id id = assets_uri_id(strbuf_str(&uri));
        if (!hset_test(cfg->fav.set, id)) {
            cfg->fav.set = hset_put(cfg->fav.set, id);
            arr_push(&cfg->fav.uris, strbuf_clone(&uri));
        }
    }
    return reader_ok(in) && reader_close(in);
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

    locus_cleanup(strbuf_arr_free) strbuf_arr clean = {0};
    locus_cleanup(strbuf_free) struct strbuf tag = {0};
    while (reader_more(in)) {
        if (!reader_str(in, &tag)) return false;
        assets_cfg_push_unique_tag(&clean, strbuf_str(&tag));
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    struct str u = strbuf_str(&uri);
    assets_cfg_apply_user_tags(cfg, assets_uri_id(u), u, &clean);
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
    if (str_eq(key, str_lit("disabled_packs")))
        return assets_cfg_read_str_list(in, &cfg->disabled_packs, false);
    if (str_eq(key, str_lit("favorites"))) return assets_cfg_read_favorites(in, cfg);
    if (str_eq(key, str_lit("favorite_packs")))
        return assets_cfg_read_str_list(in, &cfg->fav.packs, false);
    if (str_eq(key, str_lit("favorite_tags")))
        return assets_cfg_read_str_list(in, &cfg->fav.tags, true);
    if (str_eq(key, str_lit("user_tags"))) return assets_cfg_read_user_tags(in, cfg);
    if (str_eq(key, str_lit("ui"))) return assets_cfg_read_ui(in, &cfg->ui);
    if (str_eq(key, str_lit("ui-profiles"))) return assets_cfg_read_ui_profiles(in, cfg);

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

static void assets_cfg_write_str_list(
        struct writer *w, const char *key, const strbuf_arr *list)
{
    if (!list->len) return;
    writer_open_nl(w);
    writer_sym_cstr(w, key);
    for (size_t i = 0; i < list->len; ++i)
        writer_str(w, strbuf_str(&list->v[i]));
    writer_close(w);
}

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
            writer_field_sym(w, "kind", asset_kind_str(r->default_kind));
            writer_field_bool(w, "enabled", r->enabled);
            writer_close_nl(w);
        }
        writer_close_nl(w);
    }

    assets_cfg_write_str_list(w, "disabled_packs", &cfg->disabled_packs);
    assets_cfg_write_str_list(w, "favorites", &cfg->fav.uris);
    assets_cfg_write_str_list(w, "favorite_packs", &cfg->fav.packs);
    assets_cfg_write_str_list(w, "favorite_tags", &cfg->fav.tags);

    if (cfg->user_tags.list.len) {
        writer_open_nl(w);
        writer_sym_cstr(w, "user_tags");
        for (size_t i = 0; i < cfg->user_tags.list.len; ++i) {
            const struct assets_user_tag_cfg *u = &cfg->user_tags.list.v[i];
            writer_open_nl(w);
            writer_sym_cstr(w, "asset");
            writer_str(w, strbuf_str(&u->uri));
            for (size_t t = 0; t < u->tags.len; ++t)
                writer_str(w, strbuf_str(&u->tags.v[t]));
            writer_close(w);
        }
        writer_close_nl(w);
    }

    assets_cfg_write_ui(w, &cfg->ui);
    assets_cfg_write_ui_profiles(w, cfg);
    writer_close_nl(w);
}


// -----------------------------------------------------------------------------
// public API
// -----------------------------------------------------------------------------

void assets_cfg_init(struct assets_cfg *cfg, struct str default_root)
{
    assert(cfg);
    *cfg = (struct assets_cfg) {0};
    if (str_empty(default_root)) return;

    struct assets_root_cfg root = {
        .id = strbuf_from(str_lit("default")),
        .path = strbuf_from(default_root),
        .default_kind = asset_kind_nil,
        .enabled = true,
        .implicit = true,
    };
    arr_push(&cfg->roots, root);
}

void assets_cfg_free(struct assets_cfg *cfg)
{
    if (!cfg) return;

    for (size_t i = 0; i < cfg->roots.len; ++i)
        assets_root_cfg_free(&cfg->roots.v[i]);
    arr_free(&cfg->roots);

    strbuf_arr_free(&cfg->disabled_packs);
    strbuf_arr_free(&cfg->fav.uris);
    strbuf_arr_free(&cfg->fav.packs);
    strbuf_arr_free(&cfg->fav.tags);

    hset_free(cfg->fav.set);

    for (size_t i = 0; i < cfg->user_tags.list.len; ++i)
        assets_user_tag_cfg_free(&cfg->user_tags.list.v[i]);
    arr_free(&cfg->user_tags.list);

    htable_free(&cfg->user_tags.map);
    assets_ui_cfg_free(&cfg->ui);
    for (size_t i = 0; i < cfg->profiles.len; ++i)
        assets_ui_profile_free(&cfg->profiles.v[i]);
    arr_free(&cfg->profiles);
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
    return !str_empty(pack_id) && strbuf_arr_find(&cfg->disabled_packs, pack_id, false) != SIZE_MAX;
}

void assets_cfg_set_pack_disabled(
        struct assets_cfg *cfg, struct str pack_id, bool disabled)
{
    assert(cfg);
    if (str_empty(pack_id)) return;

    size_t ix = strbuf_arr_find(&cfg->disabled_packs, pack_id, false);
    if (disabled && ix == SIZE_MAX)
        arr_push(&cfg->disabled_packs, strbuf_from(pack_id));
    else if (!disabled && ix != SIZE_MAX)
        strbuf_arr_erase(&cfg->disabled_packs, ix);
}

bool assets_cfg_toggle_favorite(struct assets_cfg *cfg, asset_id id, struct str uri)
{
    assert(cfg && id != asset_id_nil);

    if (hset_test(cfg->fav.set, id)) {
        (void) hset_del(cfg->fav.set, id);
        for (size_t i = 0; i < cfg->fav.uris.len; ++i) {
            if (assets_uri_id(strbuf_str(&cfg->fav.uris.v[i])) == id) {
                strbuf_arr_erase(&cfg->fav.uris, i);
                break;
            }
        }
        return false;
    }

    cfg->fav.set = hset_put(cfg->fav.set, id);
    if (!str_empty(uri)) arr_push(&cfg->fav.uris, strbuf_from(uri));
    return true;
}

bool assets_cfg_is_favorite_pack(const struct assets_cfg *cfg, struct str pack_id)
{
    assert(cfg);
    return !str_empty(pack_id) && strbuf_arr_find(&cfg->fav.packs, pack_id, false) != SIZE_MAX;
}

bool assets_cfg_toggle_favorite_pack(struct assets_cfg *cfg, struct str pack_id)
{
    assert(cfg);
    return assets_cfg_toggle_str(&cfg->fav.packs, pack_id, false);
}

bool assets_cfg_is_favorite_tag(const struct assets_cfg *cfg, struct str tag)
{
    assert(cfg);
    tag = str_trim(tag);
    return !str_empty(tag) && strbuf_arr_find(&cfg->fav.tags, tag, true) != SIZE_MAX;
}

bool assets_cfg_toggle_favorite_tag(struct assets_cfg *cfg, struct str tag)
{
    assert(cfg);
    return assets_cfg_toggle_str(&cfg->fav.tags, tag, true);
}

void assets_cfg_set_user_tags(
        struct assets_cfg *cfg, asset_id id, struct str uri, const struct str *tags, size_t len)
{
    assert(cfg && id != asset_id_nil);

    locus_cleanup(strbuf_arr_free) strbuf_arr clean = {0};
    for (size_t i = 0; i < len; ++i)
        assets_cfg_push_unique_tag(&clean, tags[i]);

    assets_cfg_apply_user_tags(cfg, id, uri, &clean);
}

const struct assets_ui_cfg *assets_cfg_ui_for(
        const struct assets_cfg *cfg, struct str context)
{
    assert(cfg);
    if (!context.len) return &cfg->ui;
    for (size_t i = 0; i < cfg->profiles.len; ++i) {
        if (str_eq(strbuf_str(&cfg->profiles.v[i].context), context))
            return &cfg->profiles.v[i].ui;
    }
    return nullptr;
}

void assets_cfg_set_ui_for(
        struct assets_cfg *cfg, struct str context, const struct assets_ui_cfg *ui)
{
    assert(cfg && ui);
    if (!context.len) {
        assets_ui_cfg_copy(&cfg->ui, ui);
        return;
    }
    assert(!str_has_char(context, '\0'));

    for (size_t i = 0; i < cfg->profiles.len; ++i) {
        if (str_eq(strbuf_str(&cfg->profiles.v[i].context), context)) {
            assets_ui_cfg_copy(&cfg->profiles.v[i].ui, ui);
            return;
        }
    }

    struct assets_ui_profile entry = { .context = strbuf_from(context) };
    assets_ui_cfg_copy(&entry.ui, ui);
    arr_push(&cfg->profiles, entry);
}
