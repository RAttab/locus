/* prefab_read.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

static bool map_prefab_r_scatter_op(
        struct reader *in, struct str key, struct map_area_scatter_op *sc)
{
    if (str_eq(key, str_lit("palette"))) {
        struct str ek = {0};
        while (reader_next_form(in, &ek)) {
            if (!str_eq(ek, str_lit("entry"))) return false;
            locus_cleanup(map_asset_ref_free) struct map_asset_ref asset = {0};
            double weight = 0.0;
            struct str fk = {0};
            while (reader_next_form(in, &fk)) {
                if (str_eq(fk, str_lit("asset"))) {
                    if (!map_prefab_r_asset(in, &asset)) return false;
                }
                else if (str_eq(fk, str_lit("weight"))) {
                    if (!map_prefab_r_f64(in, &weight) || !reader_close(in)) return false;
                }
                else { return false; }
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
            struct map_scatter_entry e = { .weight = weight };
            map_asset_ref_copy(&e.asset, &asset);
            arr_push(&sc->palette, e);
        }
        return reader_ok(in) && reader_close(in);
    }
    if (str_eq(key, str_lit("seed")))
        return reader_u64(in, &sc->seed) && reader_close(in);
    if (str_eq(key, str_lit("density")))
        return map_prefab_r_f64(in, &sc->density) && reader_close(in);
    if (str_eq(key, str_lit("spread")))
        return map_prefab_r_f64(in, &sc->spread) && reader_close(in);
    if (str_eq(key, str_lit("scale"))) {
        struct pt p = {0};
        if (!map_prefab_r_pt(in, &p)) return false;
        sc->scale.min = p.x;
        sc->scale.max = p.y;
        return true;
    }
    if (str_eq(key, str_lit("rot"))) {
        struct pt p = {0};
        if (!map_prefab_r_pt(in, &p)) return false;
        sc->rot.min = p.x;
        sc->rot.max = p.y;
        return true;
    }
    if (str_eq(key, str_lit("flip")))
        return reader_bool(in, &sc->flip.h) && reader_bool(in, &sc->flip.v) &&
               reader_close(in);
    if (str_eq(key, str_lit("contain")))
        return reader_bool(in, &sc->contain) && reader_close(in);
    if (str_eq(key, str_lit("tint")))
        return map_prefab_r_rgba(in, &sc->tint);
    if (str_eq(key, str_lit("custom-color")))
        return map_prefab_r_rgba(in, &sc->custom_color);
    if (str_eq(key, str_lit("margin")))
        return map_prefab_r_f64(in, &sc->margin) && reader_close(in);
    return false;
}

static bool map_prefab_r_floor_op(
        struct reader *in, struct str key, struct map_area_floor_op *fl)
{
    if (str_eq(key, str_lit("asset"))) return map_prefab_r_asset(in, &fl->asset);
    if (str_eq(key, str_lit("scale")))
        return map_prefab_r_f64(in, &fl->scale) && reader_close(in);
    if (str_eq(key, str_lit("rotation")))
        return map_prefab_r_f64(in, &fl->rotation) && reader_close(in);
    if (str_eq(key, str_lit("tint"))) return map_prefab_r_rgba(in, &fl->tint);
    if (!str_eq(key, str_lit("border"))) return false;

    struct str bk = {0};
    while (reader_next_form(in, &bk)) {
        if (str_eq(bk, str_lit("asset"))) {
            if (!map_prefab_r_asset(in, &fl->border.asset)) return false;
        }
        else if (str_eq(bk, str_lit("enabled"))) {
            if (!reader_bool(in, &fl->border.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(bk, str_lit("flip"))) {
            if (!reader_bool(in, &fl->border.flip) || !reader_close(in)) return false;
        }
        else if (str_eq(bk, str_lit("scale"))) {
            if (!map_prefab_r_f64(in, &fl->border.scale) || !reader_close(in)) return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_area_op_form(
        struct reader *in, struct map_area *area, strbuf_arr *op_layers)
{
    locus_cleanup(map_area_op_free) struct map_area_op op = {0};
    locus_cleanup(strbuf_free) struct strbuf layer_nm = {0};
    bool has_kind = false;
    bool has_target = false;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("kind"))) {
            if (has_kind) return false;
            struct str sk = {0};
            if (!reader_sym(in, &sk) || !reader_close(in)) return false;
            for (enum map_area_op_kind k = 0; k < map_area_op_len; ++k) {
                if (str_eq(sk, map_prefab_area_op_kind_str(k))) {
                    op = map_area_op_default(k);
                    has_kind = true;
                    break;
                }
            }
            if (!has_kind) return false;
        }
        else if (!has_kind) { return false; }
        else if (str_eq(key, str_lit("layer"))) {
            if (!map_prefab_r_str(in, map_name_max, &layer_nm)) return false;
        }
        else if (str_eq(key, str_lit("name"))) {
            if (!map_prefab_r_str(in, map_name_max, &op.name)) return false;
        }
        else if (str_eq(key, str_lit("target"))) {
            if (has_target) return false;
            has_target = true;
            struct str tm = {0};
            if (!reader_sym(in, &tm)) return false;
            if (str_eq(tm, str_lit("all"))) op.target.mode = map_area_target_all;
            else if (str_eq(tm, str_lit("pick"))) op.target.mode = map_area_target_pick;
            else return false;
            while (reader_more(in)) {
                uint32_t rid = 0;
                if (!map_prefab_r_u32(in, &rid)) return false;
                arr_push(&op.target.ring_ids, rid);
            }
            if (!reader_close(in)) return false;
        }
        else if (op.kind == map_area_op_floor) {
            if (!map_prefab_r_floor_op(in, key, &op.floor)) return false;
        }
        else if (op.kind == map_area_op_wall && str_eq(key, str_lit("style"))) {
            if (!map_prefab_r_wall_style(in, &op.wall)) return false;
        }
        else if (op.kind == map_area_op_path && str_eq(key, str_lit("style"))) {
            if (!map_prefab_r_path_style(in, &op.path)) return false;
        }
        else if (op.kind == map_area_op_scatter) {
            if (!map_prefab_r_scatter_op(in, key, &op.scatter)) return false;
        }
        else { return false; }
    }
    if (!has_kind || !reader_ok(in) || !reader_close(in)) return false;
    arr_push(&area->ops, op);
    op = (struct map_area_op) {0};
    arr_push(op_layers, layer_nm);
    layer_nm = (struct strbuf) {0};
    return true;
}

static bool map_prefab_r_area(struct reader *in, struct map_bundle_item *it)
{
    it->kind = map_kind_area;
    it->area = map_area_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("local-id"))) {
            if (!map_prefab_r_u32(in, &it->local_id) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("name"))) {
            if (!map_prefab_r_str(in, map_name_max, &it->area.name)) return false;
        }
        else if (str_eq(key, str_lit("next-ring-id"))) {
            if (!map_prefab_r_u32(in, &it->area.next_ring_id) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("roofed"))) {
            if (!reader_bool(in, &it->area.roofed) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("origin"))) {
            if (!map_prefab_r_pt(in, &it->area.origin)) return false;
        }
        else if (str_eq(key, str_lit("rings"))) {
            struct str rk = {0};
            while (reader_next_form(in, &rk)) {
                if (!str_eq(rk, str_lit("ring"))) return false;
                locus_cleanup(map_curve_free) struct map_curve cv = {0};
                uint32_t rid = 0;
                struct str fk = {0};
                while (reader_next_form(in, &fk)) {
                    if (str_eq(fk, str_lit("id"))) {
                        if (!map_prefab_r_u32(in, &rid) || !reader_close(in)) return false;
                    }
                    else if (str_eq(fk, str_lit("curve"))) {
                        if (!map_prefab_r_curve(in, &cv)) return false;
                    }
                    else { return false; }
                }
                if (!reader_ok(in) || !reader_close(in)) return false;
                arr_push(&it->area.rings, ((struct map_area_ring) { .id = rid, .curve = cv }));
                cv = (struct map_curve) {0};
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("ops"))) {
            struct str ok_key = {0};
            while (reader_next_form(in, &ok_key)) {
                if (!str_eq(ok_key, str_lit("op"))) return false;
                if (!map_prefab_r_area_op_form(in, &it->area, &it->op_layer_names))
                    return false;
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}


// -----------------------------------------------------------------------------
// top-level load, probe, & thumb
// -----------------------------------------------------------------------------

static bool map_prefab_r_items(struct reader *in, struct map_bundle *out)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        locus_cleanup(map_bundle_item_free) struct map_bundle_item it = {0};
        bool ok = false;
        if (str_eq(key, str_lit("object"))) { ok = map_prefab_r_object(in, &it); }
        else if (str_eq(key, str_lit("text"))) { ok = map_prefab_r_text(in, &it); }
        else if (str_eq(key, str_lit("light"))) { ok = map_prefab_r_light(in, &it); }
        else if (str_eq(key, str_lit("portal"))) { ok = map_prefab_r_portal(in, &it); }
        else if (str_eq(key, str_lit("path"))) { ok = map_prefab_r_path_or_wall(in, map_kind_path, &it); }
        else if (str_eq(key, str_lit("wall"))) { ok = map_prefab_r_path_or_wall(in, map_kind_wall, &it); }
        else if (str_eq(key, str_lit("area"))) { ok = map_prefab_r_area(in, &it); }
        else if (str_eq(key, str_lit("group"))) {
            it.kind = map_kind_group;
            struct str gk = {0};
            ok = true;
            while (reader_next_form(in, &gk)) {
                if (str_eq(gk, str_lit("local-id")) || str_eq(gk, str_lit("group")) ||
                    str_eq(gk, str_lit("name")))
                {
                    if (!map_prefab_r_item_meta(in, gk, &it, &it.group.name)) {
                        ok = false;
                        break;
                    }
                }
                else { ok = false; break; }
            }
            if (ok) ok = reader_ok(in) && reader_close(in);
        }
        if (!ok) return false;
        arr_push(&out->items, it);
        it = (struct map_bundle_item) {0};
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_header_field(
        struct reader *in, struct str key,
        struct map_prefab_meta *meta, bool *has_dim)
{
    if (str_eq(key, str_lit("version"))) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || !reader_close(in) ||
            v == 0 || v > map_prefab_version)
            return false;
        meta->version = (uint32_t) v;
        return true;
    }
    if (str_eq(key, str_lit("name")))
        return map_prefab_r_str(in, map_name_max, &meta->name);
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
        if (!map_prefab_r_pt(in, &d) || d.x < 0.0 || d.y < 0.0) return false;
        meta->dim.w = d.x;
        meta->dim.h = d.y;
        *has_dim = true;
        return true;
    }
    return false;
}

static struct reader *map_prefab_open_mem(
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

bool map_prefab_load_mem(
        struct str name, struct str src, struct map_bundle *out)
{
    if (!out) return false;
    map_bundle_free(out);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = map_prefab_open_mem(&cfg, name, src, &nbuf);
    if (!in) return false;

    locus_cleanup(map_prefab_meta_free) struct map_prefab_meta meta = {0};
    locus_cleanup(map_bundle_free) struct map_bundle parsed = {0};
    bool has_dim = false, has_items = false;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("version")) || str_eq(key, str_lit("name")) ||
            str_eq(key, str_lit("tags")) || str_eq(key, str_lit("dim")))
        {
            if (!map_prefab_r_header_field(in, key, &meta, &has_dim))
                return false;
        }
        else if (str_eq(key, str_lit("thumb"))) {
            locus_cleanup(strbuf_free) struct strbuf b64 = {0};
            locus_cleanup(arr_cleanup) u8_arr raw = {0};
            if (!reader_str(in, &b64) || !reader_close(in)) return false;
            if (!strbuf_empty(&b64) && !b64_decode(strbuf_str(&b64), &raw))
                return false;
        }
        else if (str_eq(key, str_lit("items"))) {
            if (has_items || !map_prefab_r_items(in, &parsed)) return false;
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

bool map_prefab_load(struct str path, struct map_bundle *out)
{
    if (!out) return false;
    map_bundle_free(out);
    if (!path_is_valid(path)) return false;

    locus_cleanup(strbuf_free) struct strbuf src = {0};
    if (!file_read_all(path, map_prefab_max_bytes, &src)) return false;
    return map_prefab_load_mem(path, strbuf_str(&src), out);
}

bool map_prefab_probe_mem(
        struct str name, struct str src, struct map_prefab_meta *out_meta)
{
    if (!out_meta) return false;
    map_prefab_meta_free(out_meta);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = map_prefab_open_mem(&cfg, name, src, &nbuf);
    if (!in) return false;

    locus_cleanup(map_prefab_meta_free) struct map_prefab_meta meta = {0};
    bool has_dim = false;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("version")) || str_eq(key, str_lit("name")) ||
            str_eq(key, str_lit("tags")) || str_eq(key, str_lit("dim")))
        {
            if (!map_prefab_r_header_field(in, key, &meta, &has_dim))
                return false;
        }
        else if (str_eq(key, str_lit("thumb")) || str_eq(key, str_lit("items"))) {
            if (!reader_skip_rest(in) || !reader_close(in)) return false;
        }
        else { return false; }
    }
    if (!reader_ok(in) || !reader_close(in) || !reader_peek_eof(in)) return false;
    if (meta.version == 0 || !has_dim) return false;

    *out_meta = meta;
    meta = (struct map_prefab_meta) {0};
    return true;
}

bool map_prefab_read_thumb_mem(
        struct str name, struct str src, u8_arr *out_webp)
{
    if (!out_webp) return false;
    arr_clear(out_webp);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = map_prefab_open_mem(&cfg, name, src, &nbuf);
    if (!in) return false;

    uint32_t ver = 0;
    locus_cleanup(arr_cleanup) u8_arr webp = {0};
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("version"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in) ||
                v == 0 || v > map_prefab_version)
                return false;
            ver = (uint32_t) v;
        }
        else if (str_eq(key, str_lit("thumb"))) {
            locus_cleanup(strbuf_free) struct strbuf b64 = {0};
            if (!reader_str(in, &b64) || !reader_close(in)) return false;
            if (!strbuf_empty(&b64) && !b64_decode(strbuf_str(&b64), &webp))
                return false;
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
