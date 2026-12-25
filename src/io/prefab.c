/* prefab.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// metadata & directory
// -----------------------------------------------------------------------------

void io_prefab_meta_free(struct io_prefab_meta *meta)
{
    if (!meta) return;
    strbuf_free(&meta->name);
    strbuf_arr_free(&meta->tags);
    *meta = (struct io_prefab_meta) {0};
}

bool io_prefab_dir(struct strbuf *out)
{
    if (!out) return false;
    strbuf_clear(out);
    struct str home = path_home();
    if (str_empty(home)) return false;
    path_join(out, home, str_lit(".locus/prefabs"));
    return true;
}


// -----------------------------------------------------------------------------
// save
// -----------------------------------------------------------------------------

static bool io_bundle_uris_valid(const struct map_bundle *b)
{
    bool ok = true;
    for (size_t i = 0; i < b->items.len && ok; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        switch (it->kind)
        {
        case map_kind_object: {
            io_uri_check_cb(&ok, io_asset_slot_object, &it->object.asset, map_id_nil);
            break;
        }
        case map_kind_portal: {
            io_uri_check_cb(&ok, io_asset_slot_portal, &it->portal.asset, map_id_nil);
            break;
        }
        case map_kind_path: {
            io_uri_check_cb(&ok, io_asset_slot_path, &it->path.style.asset, map_id_nil);
            break;
        }
        case map_kind_wall: {
            io_uri_check_cb(&ok, io_asset_slot_wall, &it->wall.style.asset, map_id_nil);
            io_uri_check_cb(&ok, io_asset_slot_wall_end,
                    &it->wall.style.end_cap.asset, map_id_nil);
            break;
        }
        case map_kind_light: {
            io_uri_check_cb(&ok, io_asset_slot_light_cookie, &it->light.cookie, map_id_nil);
            break;
        }
        case map_kind_area: {
            io_area_visit_assets(&it->area, io_uri_check_cb, &ok);
            break;
        }
        default: { break; }
        }
    }
    return ok;
}

bool io_prefab_save_mem(
        const struct map_bundle *bundle, const uint8_t *thumb_webp, size_t thumb_len,
        struct strbuf *out)
{
    if (!out) return false;
    strbuf_clear(out);
    if (!bundle || !map_bundle_valid(bundle)) return false;
    if (thumb_len > 0 && !thumb_webp) return false;

    locus_cleanup(map_bundle_free) struct map_bundle norm = map_bundle_clone(bundle);
    if (!map_bundle_shift(&norm, -bundle->origin.x, -bundle->origin.y))
        return false;
    if (!io_bundle_uris_valid(&norm)) return false;

    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = config_write_mem(&cfg, out);
    if (!w) return false;

    writer_open_form(w, "prefab");
    writer_field_u64(w, "version", io_prefab_version);
    writer_field_str(w, "name", strbuf_str(&norm.name));

    writer_open_nl(w);
    writer_sym_cstr(w, "tags");
    for (size_t i = 0; i < norm.tags.len; ++i)
        writer_str(w, strbuf_str(&norm.tags.v[i]));
    writer_close(w);

    io_w_pt(w, "dim", make_pt(norm.dim.w, norm.dim.h));

    if (thumb_len > 0)
        writer_field_bytes(w, "thumb", thumb_webp, thumb_len);

    writer_open_nl(w);
    writer_sym_cstr(w, "items");
    for (size_t i = 0; i < norm.items.len; ++i)
        io_w_bundle_item(w, &norm.items.v[i]);
    writer_close(w);
    writer_close(w);

    return config_commit(&cfg);
}

bool io_prefab_save(
        struct str path, const struct map_bundle *bundle,
        const uint8_t *thumb_webp, size_t thumb_len)
{
    if (!path_is_valid(path)) return false;

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    if (!io_prefab_save_mem(bundle, thumb_webp, thumb_len, &buf))
        return false;
    if (buf.len > io_prefab_max_bytes) return false;

    struct str parent = path_parent(path);
    if (parent.len && !dir_create_all(parent)) return false;

    return file_write_atomic(path, buf.str, buf.len, false);
}


// -----------------------------------------------------------------------------
// load, probe, & thumb
// -----------------------------------------------------------------------------

static bool io_prefab_r_item(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct str key, struct map_bundle_item *it)
{
    locus_cleanup(io_sexpr_r_meta_free) struct io_sexpr_r_meta meta = {0};
    bool ok = false;

    if (str_eq(key, str_lit("object"))) {
        it->kind = map_kind_object;
        ok = io_r_object(ctx, in, &it->object, &meta);
    }
    else if (str_eq(key, str_lit("text"))) {
        it->kind = map_kind_text;
        ok = io_r_text(ctx, in, &it->text, &meta);
    }
    else if (str_eq(key, str_lit("light"))) {
        it->kind = map_kind_light;
        ok = io_r_light(ctx, in, &it->light, &meta);
    }
    else if (str_eq(key, str_lit("portal"))) {
        it->kind = map_kind_portal;
        ok = io_r_portal(ctx, in, &it->portal, &meta);
    }
    else if (str_eq(key, str_lit("path"))) {
        it->kind = map_kind_path;
        ok = io_r_path(ctx, in, &it->path, &meta);
    }
    else if (str_eq(key, str_lit("wall"))) {
        it->kind = map_kind_wall;
        ok = io_r_wall(ctx, in, &it->wall, &meta);
    }
    else if (str_eq(key, str_lit("area"))) {
        it->kind = map_kind_area;
        ok = io_r_area(ctx, in, &it->area, &meta);
    }
    else if (str_eq(key, str_lit("group"))) {
        it->kind = map_kind_group;
        ok = io_r_group(ctx, in, &it->group, &meta);
    }
    if (!ok) return false;

    it->local_id = meta.local_id;
    it->group_local_id = meta.group.local_id;
    it->host_local_id = meta.host.local_id;
    it->area_op_ix = meta.host.area_op_ix;
    it->layer_name = meta.layer.name;
    meta.layer.name = (struct strbuf) {0};
    it->op_layer_names = meta.op_layer_names;
    meta.op_layer_names = (strbuf_arr) {0};
    return true;
}

static bool io_prefab_r_items(struct reader *in, struct map_bundle *out)
{
    static const struct io_sexpr_r_ctx ctx = { .strict = true, .by_seq = false };
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        locus_cleanup(map_bundle_item_free) struct map_bundle_item it = {0};
        if (!io_prefab_r_item(&ctx, in, key, &it)) return false;
        arr_push(&out->items, it);
        it = (struct map_bundle_item) {0};
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_prefab_r_header_field(
        struct reader *in, struct str key,
        struct io_prefab_meta *meta, bool *has_dim)
{
    if (str_eq(key, str_lit("version"))) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || !reader_close(in) ||
            v == 0 || v > io_prefab_version)
            return false;
        meta->version = (uint32_t) v;
        return true;
    }
    if (str_eq(key, str_lit("name")))
        return io_r_str(in, map_name_max, &meta->name);
    if (str_eq(key, str_lit("tags"))) {
        strbuf_arr_free(&meta->tags);
        while (reader_more(in)) {
            locus_cleanup(strbuf_free) struct strbuf tag = {0};
            if (!reader_str(in, &tag)) return false;
            if (!map_valid_name(strbuf_str(&tag))) return false;
            arr_push(&meta->tags, tag);
            tag = (struct strbuf) {0};
        }
        return reader_ok(in) && reader_close(in);
    }
    if (str_eq(key, str_lit("dim"))) {
        struct pt d = {0};
        if (!io_r_pt(in, &d) || d.x < 0.0 || d.y < 0.0) return false;
        meta->dim.w = d.x;
        meta->dim.h = d.y;
        *has_dim = true;
        return true;
    }
    return false;
}

static struct reader *io_prefab_open_mem(
        struct config *cfg, struct str name, struct str src, struct strbuf *nbuf)
{
    if (!src.len || !src.str) return nullptr;
    strbuf_clear(nbuf);
    if (name.len) strbuf_set(nbuf, name);
    struct reader *in = config_read_mem(
            cfg, nbuf->len ? strbuf_cstr(nbuf) : "<prefab>", src.str, src.len);
    if (!in) return nullptr;
    struct str root = {0};
    if (!reader_next_form(in, &root) || !str_eq(root, str_lit("prefab")))
        return nullptr;
    return in;
}

bool io_prefab_load_mem(
        struct str name, struct str src, struct map_bundle *out)
{
    if (!out) return false;
    map_bundle_free(out);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = io_prefab_open_mem(&cfg, name, src, &nbuf);
    if (!in) return false;

    locus_cleanup(io_prefab_meta_free) struct io_prefab_meta meta = {0};
    locus_cleanup(map_bundle_free) struct map_bundle parsed = {0};
    bool has_dim = false, has_items = false;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("version")) || str_eq(key, str_lit("name")) ||
            str_eq(key, str_lit("tags")) || str_eq(key, str_lit("dim")))
        {
            if (!io_prefab_r_header_field(in, key, &meta, &has_dim)) return false;
        }
        else if (str_eq(key, str_lit("thumb"))) {
            locus_cleanup(arr_cleanup) u8_arr raw = {0};
            if (!reader_bytes_compat(in, &raw) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("items"))) {
            if (has_items || !io_prefab_r_items(in, &parsed)) return false;
            has_items = true;
        }
        else { return false; }
    }
    if (!reader_ok(in) || !reader_close(in) || !reader_peek_eof(in)) return false;

    parsed.name = meta.name;
    parsed.tags = meta.tags;
    parsed.dim.w = meta.dim.w;
    parsed.dim.h = meta.dim.h;
    meta.name = (struct strbuf) {0};
    meta.tags = (strbuf_arr) {0};
    if (meta.version == 0 || !has_dim || !has_items || !map_bundle_valid(&parsed))
        return false;

    *out = parsed;
    parsed = (struct map_bundle) {0};
    return true;
}

bool io_prefab_load(struct str path, struct map_bundle *out)
{
    if (!out) return false;
    map_bundle_free(out);
    if (!path_is_valid(path)) return false;

    locus_cleanup(strbuf_free) struct strbuf src = {0};
    if (!file_read_all(path, io_prefab_max_bytes, &src)) return false;
    return io_prefab_load_mem(path, strbuf_str(&src), out);
}

bool io_prefab_probe_mem(
        struct str name, struct str src, struct io_prefab_meta *out_meta)
{
    if (!out_meta) return false;
    io_prefab_meta_free(out_meta);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = io_prefab_open_mem(&cfg, name, src, &nbuf);
    if (!in) return false;

    locus_cleanup(io_prefab_meta_free) struct io_prefab_meta meta = {0};
    bool has_dim = false;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("version")) || str_eq(key, str_lit("name")) ||
            str_eq(key, str_lit("tags")) || str_eq(key, str_lit("dim")))
        {
            if (!io_prefab_r_header_field(in, key, &meta, &has_dim)) return false;
        }
        else if (str_eq(key, str_lit("thumb")) || str_eq(key, str_lit("items"))) {
            if (!reader_skip_rest(in) || !reader_close(in)) return false;
        }
        else { return false; }
    }
    if (!reader_ok(in) || !reader_close(in) || !reader_peek_eof(in)) return false;
    if (meta.version == 0 || !has_dim) return false;

    *out_meta = meta;
    meta = (struct io_prefab_meta) {0};
    return true;
}

bool io_prefab_read_thumb_mem(
        struct str name, struct str src, u8_arr *out_webp)
{
    if (!out_webp) return false;
    arr_clear(out_webp);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = io_prefab_open_mem(&cfg, name, src, &nbuf);
    if (!in) return false;

    uint32_t ver = 0;
    locus_cleanup(arr_cleanup) u8_arr webp = {0};
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("version"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in) ||
                v == 0 || v > io_prefab_version)
                return false;
            ver = (uint32_t) v;
        }
        else if (str_eq(key, str_lit("thumb"))) {
            if (!reader_bytes_compat(in, &webp) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("name")) || str_eq(key, str_lit("tags")) ||
                 str_eq(key, str_lit("dim")) || str_eq(key, str_lit("items")))
        {
            if (!reader_skip_rest(in) || !reader_close(in)) return false;
        }
        else { return false; }
    }
    if (!reader_ok(in) || !reader_close(in) || !reader_peek_eof(in) || ver == 0)
        return false;

    *out_webp = webp;
    webp = (u8_arr) {0};
    return true;
}
