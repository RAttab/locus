/* locus_write.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// embed tables & portable asset collection
// -----------------------------------------------------------------------------

static struct str io_embed_kind_str(uint8_t kind)
{
    static const struct str names[] = {
        [0] = str_lit("nil"),
        [1] = str_lit("object"),
        [2] = str_lit("floor"),
        [3] = str_lit("path"),
        [4] = str_lit("wall"),
        [5] = str_lit("portal"),
        [6] = str_lit("light"),
        [7] = str_lit("prefab"),
    };
    return kind < array_len(names) ? names[kind] : str_nil();
}

static struct str io_embed_link_str(uint8_t kind)
{
    switch (kind)
    {
    case 0:  { return str_lit("nil"); }
    case 1:  { return str_lit("wall-end"); }
    case 2:  { return str_lit("cave"); }
    case 3:  { return str_lit("material"); }
    default: { return str_nil(); }
    }
}

struct io_uri_set
{
    strbuf_arr uris;
    struct htable by_hash;
};

static void io_uri_set_free(struct io_uri_set *s)
{
    strbuf_arr_free(&s->uris);
    htable_free(&s->by_hash);
}

static void io_uri_set_push(struct io_uri_set *s, struct str uri)
{
    if (!uri.len) return;
    uint64_t h = str_hash_key(uri);
    struct htable_ret r = htable_get(&s->by_hash, h);
    if (r.ok) {
        if (str_eq(strbuf_str(&s->uris.v[r.value - 1]), uri)) return;
        if (strbuf_arr_find(&s->uris, uri, false) != SIZE_MAX) return;
    }
    arr_push(&s->uris, strbuf_from(uri));
    if (!r.ok) (void) htable_put(&s->by_hash, h, s->uris.len);
}

static void io_collect_level_uris(struct io_uri_set *s, const struct map_level *lvl)
{
    io_uri_set_push(s, strbuf_str(&lvl->bg.asset.uri));
    for (size_t i = 0; i < lvl->paths.len; ++i)
        io_uri_set_push(s, strbuf_str(&lvl->paths.v[i].style.asset.uri));
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        io_uri_set_push(s, strbuf_str(&lvl->walls.v[i].style.asset.uri));
        io_uri_set_push(s, strbuf_str(&lvl->walls.v[i].style.end_cap.asset.uri));
    }
    for (size_t i = 0; i < lvl->portals.len; ++i)
        io_uri_set_push(s, strbuf_str(&lvl->portals.v[i].asset.uri));
    for (size_t i = 0; i < lvl->objects.len; ++i)
        io_uri_set_push(s, strbuf_str(&lvl->objects.v[i].asset.uri));
    for (size_t i = 0; i < lvl->lights.len; ++i)
        io_uri_set_push(s, strbuf_str(&lvl->lights.v[i].cookie.uri));

    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        for (size_t k = 0; k < a->ops.len; ++k) {
            const struct map_area_op *op = &a->ops.v[k];
            if (op->kind == map_area_op_floor) {
                io_uri_set_push(s, strbuf_str(&op->floor.asset.uri));
                io_uri_set_push(s, strbuf_str(&op->floor.border.asset.uri));
            }
            else if (op->kind == map_area_op_wall) {
                io_uri_set_push(s, strbuf_str(&op->wall.asset.uri));
                io_uri_set_push(s, strbuf_str(&op->wall.end_cap.asset.uri));
            }
            else if (op->kind == map_area_op_path) {
                io_uri_set_push(s, strbuf_str(&op->path.asset.uri));
            }
            else if (op->kind == map_area_op_scatter) {
                for (size_t p = 0; p < op->scatter.palette.len; ++p)
                    io_uri_set_push(s, strbuf_str(&op->scatter.palette.v[p].asset.uri));
            }
        }
    }
}

static bool io_find_fallback_asset(
        const io_embed_asset_arr *fallback, struct str uri,
        struct io_embed_asset *out)
{
    if (!fallback) return false;
    for (size_t i = 0; i < fallback->len; ++i) {
        const struct io_embed_asset *fb = &fallback->v[i];
        if (fb->bytes.len > 0 && str_eq(strbuf_str(&fb->uri), uri)) {
            *out = io_embed_asset_clone(fb);
            return true;
        }
    }
    return false;
}

static void io_collect_portable_embeds(
        const struct map *m, struct io_locus_save_opts opts,
        io_embed_asset_arr *out, struct io_report *opt_out_rep)
{
    locus_cleanup(io_uri_set_free) struct io_uri_set set = {0};
    for (size_t i = 0; i < m->levels.len; ++i)
        io_collect_level_uris(&set, &m->levels.v[i]);

    for (size_t qi = 0; qi < set.uris.len; ++qi) {
        struct str uri = strbuf_str(&set.uris.v[qi]);
        locus_cleanup(io_embed_asset_free) struct io_embed_asset ea = {0};

        bool ok = opts.res && opts.res->read_asset &&
                  opts.res->read_asset(opts.res->ctx, uri, &ea);
        if (!ok || ea.bytes.len == 0) {
            io_embed_asset_free(&ea);
            ok = io_find_fallback_asset(opts.fallback, uri, &ea);
        }

        if (!ok || ea.bytes.len == 0) {
            if (opt_out_rep) {
                locus_cleanup(strbuf_free) struct strbuf msg = {0};
                strbuf_setf(&msg, "Missing asset '%.*s'", str_fmt_n(uri, 256));
                io_report_warn(opt_out_rep, io_warn_missing_asset, 1, strbuf_str(&msg));
            }
            continue;
        }

        if (strbuf_empty(&ea.uri)) strbuf_set(&ea.uri, uri);
        for (size_t k = 0; k < ea.links.len; ++k)
            io_uri_set_push(&set, strbuf_str(&ea.links.v[k].target_uri));

        arr_push(out, ea);
        ea = (struct io_embed_asset) {0};
    }
}


// -----------------------------------------------------------------------------
// section writers
// -----------------------------------------------------------------------------

static void io_w_grid(struct writer *w, const struct map_grid *g)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "grid");
    writer_field_sym(w, "kind", map_grid_kind_str(g->kind));
    writer_field_sym(w, "line", map_grid_line_str(g->line));
    writer_field_sym(w, "unit", map_unit_str(g->unit));

    writer_open_nl(w);
    writer_sym_cstr(w, "snap");
    writer_field_u64(w, "div", (uint64_t) g->snap.div);
    writer_field_u64(w, "hex", (uint64_t) g->snap.hex);
    writer_close(w);

    writer_field_bool(w, "visible", g->visible);
    writer_field_u64(w, "w", g->w);
    writer_field_u64(w, "h", g->h);
    writer_field_u64(w, "ppi", g->ppi);
    writer_field_f64(w, "cell-in", g->cell.in);
    writer_field_f64(w, "cell-scale", g->cell.scale);
    writer_field_rgba(w, "color", g->color);
    writer_close(w);
}

static void io_w_default_layers(struct writer *w, const map_layer_def_arr *defs)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "default-layers");
    for (size_t i = 0; i < defs->len; ++i) {
        const struct map_layer_def *d = &defs->v[i];
        writer_open_nl(w);
        writer_sym_cstr(w, "layer");
        writer_field_str(w, "name", strbuf_str(&d->name));
        if (isinf(d->shadow_h) && d->shadow_h > 0.0)
            writer_field_sym(w, "shadow-h", str_lit("inf"));
        else
            writer_field_f64(w, "shadow-h", d->shadow_h);
        writer_field_u64(w, "slot", d->slot);
        writer_field_bool(w, "visible", d->visible);
        writer_field_bool(w, "locked", d->locked);
        writer_field_bool(w, "printable", d->printable);
        writer_close(w);
    }
    writer_close(w);
}

static void io_w_layer(
        struct writer *w, const struct map *m, const struct map_layer *l)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "layer");
    writer_field_u64(w, "id", map_id_seq(l->id));
    writer_field_str(w, "name", strbuf_str(&l->name));
    if (isinf(l->shadow_h) && l->shadow_h > 0.0)
        writer_field_sym(w, "shadow-h", str_lit("inf"));
    else
        writer_field_f64(w, "shadow-h", l->shadow_h);
    writer_field_u64(w, "slot", l->slot);
    writer_field_bool(w, "visible", l->visible);
    writer_field_bool(w, "locked", l->locked);
    writer_field_bool(w, "printable", l->printable);

    writer_open_nl(w);
    writer_sym_cstr(w, "items");
    for (size_t i = 0; i < l->items.len; ++i) {
        map_id id = l->items.v[i];
        enum map_kind k = map_id_kind(id);
        writer_open_nl(w);
        if (k == map_kind_area_op) {
            const struct map_area *area = nullptr;
            const struct map_area_op *op = map_area_op_get_c(m, id, &area);
            assert(area && op);
            uint32_t op_ix = (uint32_t) (op - area->ops.v);
            writer_sym_cstr(w, "area-op");
            writer_u64(w, map_id_seq(area->id));
            writer_u64(w, op_ix);
        }
        else {
            writer_sym(w, map_kind_str(k));
            writer_u64(w, map_id_seq(id));
        }
        writer_close(w);
    }
    writer_close(w);
    writer_close(w);
}

static void io_w_level_entities(
        struct writer *w, const struct map *m, const struct map_level *lvl)
{
    const struct io_sexpr_w_meta meta = { .by_seq = true, .map = m };

    writer_open_nl(w);
    writer_sym_cstr(w, "paths");
    for (size_t i = 0; i < lvl->paths.len; ++i)
        io_w_path(w, &lvl->paths.v[i], &meta);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "walls");
    for (size_t i = 0; i < lvl->walls.len; ++i)
        io_w_wall(w, &lvl->walls.v[i], &meta);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "portals");
    for (size_t i = 0; i < lvl->portals.len; ++i)
        io_w_portal(w, &lvl->portals.v[i], &meta);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "objects");
    for (size_t i = 0; i < lvl->objects.len; ++i)
        io_w_object(w, &lvl->objects.v[i], &meta);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "texts");
    for (size_t i = 0; i < lvl->texts.len; ++i)
        io_w_text(w, &lvl->texts.v[i], &meta);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "lights");
    for (size_t i = 0; i < lvl->lights.len; ++i)
        io_w_light(w, &lvl->lights.v[i], &meta);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "groups");
    for (size_t i = 0; i < lvl->groups.len; ++i)
        io_w_group(w, &lvl->groups.v[i], &meta);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "areas");
    for (size_t i = 0; i < lvl->areas.len; ++i)
        io_w_area(w, &lvl->areas.v[i], &meta);
    writer_close(w);
}

static void io_w_level(
        struct writer *w, const struct map *m, const struct map_level *lvl)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "level");
    writer_field_u64(w, "id", map_id_seq(lvl->id));
    writer_field_str(w, "name", strbuf_str(&lvl->name));
    writer_field_u64(w, "active-layer", map_id_seq(lvl->active_layer));

    writer_open_nl(w);
    writer_sym_cstr(w, "bg");
    io_w_asset(w, "asset", &lvl->bg.asset);
    writer_field_rgba(w, "tint", lvl->bg.tint);
    writer_field_f64(w, "scale", lvl->bg.scale);
    writer_field_bool(w, "blur-below", lvl->bg.blur_below);
    writer_close(w);

    io_w_light_env(w, &lvl->lighting);

    writer_open_nl(w);
    writer_sym_cstr(w, "layers");
    for (size_t i = 0; i < lvl->layers.len; ++i)
        io_w_layer(w, m, &lvl->layers.v[i]);
    writer_close(w);

    io_w_level_entities(w, m, lvl);
    writer_close(w);
}

static void io_w_embedded_assets(struct writer *w, const io_embed_asset_arr *embeds)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "embedded-assets");
    for (size_t i = 0; i < embeds->len; ++i) {
        const struct io_embed_asset *ea = &embeds->v[i];
        writer_open_nl(w);
        writer_sym_cstr(w, "asset");
        writer_field_path(w, "uri", strbuf_str(&ea->uri));

        struct str kstr = io_embed_kind_str(ea->kind);
        if (kstr.len) writer_field_sym(w, "kind", kstr);
        else writer_field_u64(w, "kind", ea->kind);

        writer_field_u64(w, "flags", ea->flags);
        writer_field_u64(w, "w", ea->w);
        writer_field_u64(w, "h", ea->h);

        writer_open_nl(w);
        writer_sym_cstr(w, "color-override");
        writer_bool(w, ea->color_override.enabled);
        writer_f64(w, (double) ea->color_override.min_redness);
        writer_f64(w, (double) ea->color_override.red_tolerance);
        writer_f64(w, (double) ea->color_override.min_saturation);
        writer_close(w);

        writer_open_nl(w);
        writer_sym_cstr(w, "links");
        for (size_t j = 0; j < ea->links.len; ++j) {
            const struct io_embed_link *lk = &ea->links.v[j];
            struct str lstr = io_embed_link_str(lk->kind);
            writer_open_nl(w);
            if (lstr.len) writer_sym(w, lstr);
            else writer_u64(w, lk->kind);
            writer_path(w, strbuf_str(&lk->target_uri));
            writer_close(w);
        }
        writer_close(w);

        writer_field_bytes(w, "data", ea->bytes.v, ea->bytes.len);
        writer_close(w);
    }
    writer_close(w);
}


// -----------------------------------------------------------------------------
// public save API
// -----------------------------------------------------------------------------

bool io_locus_save_mem(
        const struct map *m, struct io_locus_save_opts opts,
        struct strbuf *out, struct io_report *opt_out_rep)
{
    if (opt_out_rep) io_report_free(opt_out_rep);
    if (!out) {
        io_report_set_err(opt_out_rep, str_lit("missing output buffer"));
        return false;
    }
    strbuf_clear(out);
    if (!m || !map_validate(m)) {
        io_report_set_err(opt_out_rep, str_lit("invalid map"));
        return false;
    }
    if (opts.thumb_len > 0 && !opts.thumb_webp) {
        io_report_set_err(opt_out_rep, str_lit("missing thumbnail buffer"));
        return false;
    }

    locus_cleanup(io_embed_asset_arr_free) io_embed_asset_arr embeds = {0};
    if (opts.portable) io_collect_portable_embeds(m, opts, &embeds, opt_out_rep);

    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = config_write_mem(&cfg, out);
    if (!w) {
        io_report_set_err(opt_out_rep, str_lit("failed to initialize S-expression writer"));
        return false;
    }

    writer_open_form(w, "locus-map");
    writer_field_u64(w, "version", io_locus_version);
    writer_field_str(w, "name", strbuf_str(&m->name));
    writer_field_u64(w, "next-id-seq", m->next_id_seq);
    writer_field_u64(w, "active-level", map_id_seq(m->active_level));
    writer_field_u64(w, "level-count", m->levels.len);
    writer_field_bool(w, "portable", opts.portable);
    io_w_grid(w, &m->grid);

    if (opts.thumb_len > 0)
        writer_field_bytes(w, "thumb", opts.thumb_webp, opts.thumb_len);

    if (m->default_layers.len > 0)
        io_w_default_layers(w, &m->default_layers);

    writer_open_nl(w);
    writer_sym_cstr(w, "levels");
    for (size_t i = 0; i < m->levels.len; ++i)
        io_w_level(w, m, &m->levels.v[i]);
    writer_close(w);

    if (opts.portable) io_w_embedded_assets(w, &embeds);
    writer_close(w);

    if (!config_commit(&cfg)) {
        io_report_set_err(opt_out_rep, str_lit("failed to commit S-expression buffer"));
        return false;
    }
    return true;
}

bool io_locus_save(
        struct str path, const struct map *m, struct io_locus_save_opts opts,
        struct io_report *opt_out_rep)
{
    if (opt_out_rep) io_report_free(opt_out_rep);
    if (!path_is_valid(path)) {
        io_report_set_err(opt_out_rep, str_lit("invalid output path"));
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    if (!io_locus_save_mem(m, opts, &buf, opt_out_rep)) return false;
    if (buf.len > io_locus_max_bytes) {
        io_report_set_err(opt_out_rep, str_lit("map exceeds maximum file size"));
        return false;
    }

    struct str parent = path_parent(path);
    if (parent.len && !dir_create_all(parent)) {
        io_report_set_err(opt_out_rep, str_lit("failed to create parent directory"));
        return false;
    }
    if (!file_write_atomic(path, buf.str, buf.len, true)) {
        io_report_set_err(opt_out_rep, str_lit("failed to write map file"));
        return false;
    }
    return true;
}
