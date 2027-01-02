/* read_map.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// post-load resolution, BVH rebuild, & validation
// -----------------------------------------------------------------------------

static map_id io_locus_resolve_area_op(
        const struct map_level *lvl, const struct htable *op_by_seq,
        uint64_t area_seq, uint32_t op_ix)
{
    if (!area_seq) return map_id_nil;
    if (op_by_seq->cap > 0U) {
        struct htable_ret r = htable_get(op_by_seq, area_seq);
        if (!r.ok) return map_id_nil;
        const struct map_area *a = &lvl->areas.v[r.value - 1U];
        return (op_ix < a->ops.len) ? a->ops.v[op_ix].id : map_id_nil;
    }

    map_id aid = make_map_id(map_kind_area, area_seq);
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        if (lvl->areas.v[i].id != aid) continue;
        if (op_ix >= lvl->areas.v[i].ops.len) return map_id_nil;
        return lvl->areas.v[i].ops.v[op_ix].id;
    }
    return map_id_nil;
}

static bool io_locus_resolve_level_refs(
        struct map_level *lvl, const struct io_locus_lvl_pending *pend)
{
    locus_cleanup(htable_free) struct htable op_by_seq = {0};
    if (lvl->areas.len > 4U) {
        htable_reserve(&op_by_seq, lvl->areas.len);
        for (size_t i = 0; i < lvl->areas.len; ++i) {
            uint64_t seq = map_id_seq(lvl->areas.v[i].id);
            if (!seq || !htable_put(&op_by_seq, seq, (uint64_t) i + 1U).ok)
                return false;
        }
    }

    for (size_t i = 0; i < pend->ptl_hosts.len; ++i) {
        const struct io_locus_ptl_host_pending *ph = &pend->ptl_hosts.v[i];
        map_id op_id = io_locus_resolve_area_op(
                lvl, &op_by_seq, ph->area_seq, ph->op_ix);
        if (op_id == map_id_nil) return false;
        lvl->portals.v[ph->ptl_ix].host.id = op_id;
    }

    assert(lvl->layers.len == pend->layers.len);
    for (size_t j = 0; j < lvl->layers.len; ++j) {
        const struct io_locus_layer_pending *lp = &pend->layers.v[j];
        if (!lp->has_items) continue;
        arr_reserve(&lvl->layers.v[j].items, lp->items.len);
        for (size_t k = 0; k < lp->items.len; ++k) {
            const struct io_locus_item_ref *ref = &lp->items.v[k];
            map_id id = ref->is_area_op
                ? io_locus_resolve_area_op(lvl, &op_by_seq, ref->area_seq, ref->op_ix)
                : ref->id;
            if (id == map_id_nil) return false;
            arr_push(&lvl->layers.v[j].items, id);
        }
    }
    return true;
}

struct io_locus_bvh_plan
{
    arr(struct bvh_bulk_item) items;
    arr(bvh_node *) targets;
};

static void io_locus_bvh_plan_free(struct io_locus_bvh_plan *p)
{
    arr_free(&p->items);
    arr_free(&p->targets);
}

static bool io_locus_bvh_push(
        struct io_locus_bvh_plan *plan, struct bbox bb, map_id id, bvh_node *target)
{
    if (!bbox_valid(bb)) return false;
    arr_push(&plan->items, ((struct bvh_bulk_item) { .box = bb, .val = id }));
    arr_push(&plan->targets, target);
    return true;
}

static bool io_locus_build_level_bvh(struct map *m, struct map_level *lvl)
{
    size_t total = lvl->paths.len + lvl->walls.len + lvl->objects.len +
        lvl->texts.len + lvl->lights.len + lvl->areas.len +
        lvl->portals.len + lvl->groups.len;
    for (size_t i = 0; i < lvl->areas.len; ++i)
        total += lvl->areas.v[i].ops.len;
    if (!total) {
        bvh_clear(&lvl->spatial);
        return true;
    }

    locus_cleanup(io_locus_bvh_plan_free) struct io_locus_bvh_plan plan = {0};
    arr_reserve(&plan.items, total);
    arr_reserve(&plan.targets, total);

    for (size_t i = 0; i < lvl->paths.len; ++i) {
        struct map_path *p = &lvl->paths.v[i];
        if (!io_locus_bvh_push(&plan, map_path_bounds(p), p->id, &p->spatial_node))
            return false;
    }
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        struct map_wall *w = &lvl->walls.v[i];
        if (!io_locus_bvh_push(&plan, map_wall_bounds(w), w->id, &w->spatial_node))
            return false;
    }
    for (size_t i = 0; i < lvl->objects.len; ++i) {
        struct map_object *o = &lvl->objects.v[i];
        if (!io_locus_bvh_push(&plan, map_object_bounds(o), o->id, &o->spatial_node))
            return false;
    }
    for (size_t i = 0; i < lvl->texts.len; ++i) {
        struct map_text *t = &lvl->texts.v[i];
        if (!io_locus_bvh_push(&plan, map_text_bounds(t), t->id, &t->spatial_node))
            return false;
    }
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        struct map_light *l = &lvl->lights.v[i];
        if (!io_locus_bvh_push(&plan, map_light_bounds(l), l->id, &l->spatial_node))
            return false;
    }
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        struct map_area *a = &lvl->areas.v[i];
        if (!io_locus_bvh_push(&plan, map_area_bounds(a), a->id, &a->spatial_node))
            return false;
        for (size_t j = 0; j < a->ops.len; ++j) {
            struct map_area_op *op = &a->ops.v[j];
            if (!io_locus_bvh_push(
                    &plan, map_area_op_bounds(a, op), op->id, &op->spatial_node))
                return false;
        }
    }
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        struct map_portal *ptl = &lvl->portals.v[i];
        struct map_wall host_tmp = {0};
        const struct map_wall *host = nullptr;
        if (ptl->host.id != map_id_nil &&
            !map_resolve_portal_host(m, ptl, &host_tmp, &host))
            return false;
        if (!io_locus_bvh_push(
                &plan, map_portal_bounds(ptl, host), ptl->id, &ptl->spatial_node))
            return false;
    }
    for (size_t i = 0; i < lvl->groups.len; ++i) {
        struct map_group *g = &lvl->groups.v[i];
        struct bbox bb = map_group_bounds(m, g->id);
        if (!io_locus_bvh_push(
                &plan, bbox_valid(bb) ? bb : bbox_nil(), g->id, &g->spatial_node))
            return false;
    }

    locus_cleanup(arr_cleanup) arr(bvh_node) nodes = {0};
    arr_resize(&nodes, plan.items.len);
    bvh_build_bulk(&lvl->spatial, plan.items.v, plan.items.len, nodes.v);
    for (size_t i = 0; i < plan.items.len; ++i) {
        if (nodes.v[i] == bvh_nil) return false;
        *plan.targets.v[i] = nodes.v[i];
    }
    return true;
}

static bool io_locus_assemble_map(
        struct map *m, const io_locus_lvl_pending_arr *pend,
        uint64_t active_lvl_seq, struct io_report *rep)
{
    if (m->levels.len == 0 || m->levels.len > map_max_levels) {
        io_report_set_err(rep, str_lit("invalid level count"));
        return false;
    }
    if (m->default_layers.len == 0)
        map_layer_cfg_default(&m->default_layers);

    m->active_level = active_lvl_seq
        ? make_map_id(map_kind_level, active_lvl_seq) : m->levels.v[0].id;

    uint64_t max_seq = 0;
    for (size_t i = 0; i < m->levels.len; ++i) {
        if (!io_locus_resolve_level_refs(&m->levels.v[i], &pend->v[i]) ||
            !map_index_rebuild_level(m, i, &max_seq))
        {
            io_report_set_err(rep, str_lit("invalid or duplicate entity IDs"));
            return false;
        }
    }

    if (max_seq + 1 > m->next_id_seq) m->next_id_seq = max_seq + 1;
    if (m->next_id_seq == 0 || m->next_id_seq > map_id_seq_mask + 1) {
        io_report_set_err(rep, str_lit("invalid next-id-seq"));
        return false;
    }

    for (size_t i = 0; i < m->levels.len; ++i) {
        if (!io_locus_build_level_bvh(m, &m->levels.v[i])) {
            io_report_set_err(rep, str_lit("failed to rebuild spatial index"));
            return false;
        }
    }

    if (!map_validate(m)) {
        io_report_set_err(rep, str_lit("loaded map failed validation"));
        return false;
    }
    return true;
}


// -----------------------------------------------------------------------------
// public load & probe API
// -----------------------------------------------------------------------------

void io_locus_meta_free(struct io_locus_meta *meta)
{
    if (!meta) return;
    strbuf_free(&meta->name);
    *meta = (struct io_locus_meta) {0};
}

void io_locus_load_out_free(struct io_locus_load_out *out)
{
    if (!out) return;
    map_free(out->map);
    io_embed_asset_arr_free(&out->embeds);
    strbuf_free(&out->export_cfg.preset);
    *out = (struct io_locus_load_out) {0};
}

static struct reader *io_locus_open_mem(
        struct config *cfg, struct str name, struct str src,
        struct strbuf *nbuf, struct io_report *rep)
{
    if (!src.len || !src.str) {
        io_report_set_err(rep, str_lit("empty .locus input"));
        return nullptr;
    }
    strbuf_clear(nbuf);
    if (name.len) strbuf_set(nbuf, name);
    const char *cname = nbuf->len ? strbuf_cstr(nbuf) : "<locus>";
    struct reader *in = config_read_mem(cfg, cname, src.str, src.len);
    if (!in) return nullptr;
    token_init_err(
            &in->tok, cname, src.str, src.len,
            rep ? io_locus_tok_err : nullptr, rep);

    struct str root = {0};
    if (!reader_next_form(in, &root) || !str_eq(root, str_lit("locus-map"))) {
        if (rep && strbuf_empty(&rep->err))
            io_report_set_err(rep, str_lit("expected (locus-map ...) root form"));
        return nullptr;
    }
    return in;
}

struct io_locus_load_state
{
    struct io_locus_load_out parsed;
    io_locus_lvl_pending_arr pend;
    uint32_t ver;
    uint64_t active_lvl_seq;
    bool has_grid;
    bool has_palette;
    bool has_levels;
};

static void io_locus_load_state_free(struct io_locus_load_state *st)
{
    io_locus_load_out_free(&st->parsed);
    io_locus_pending_free(&st->pend);
}

static bool io_locus_r_export(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct io_locus_export *out)
{
    strbuf_clear(&out->preset);
    out->opts = io_print_opts_default();
    out->has_opts = false;

    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("preset"))) {
            if (!io_r_str(in, map_name_max, &out->preset)) return false;
            continue;
        }
        bool matched = false;
        if (!io_print_opts_read_field(in, key, &out->opts, &matched))
            return false;
        if (!matched && !io_r_skip_unknown(ctx, in, key))
            return false;
    }
    if (!reader_ok(in) || !reader_close(in)) return false;
    if (!io_print_opts_valid(&out->opts)) {
        io_report_set_err(ctx->rep, str_lit("invalid (export ...) parameters"));
        return false;
    }
    out->has_opts = true;
    return true;
}

static bool io_locus_r_levels(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct io_locus_load_state *st)
{
    if (st->has_levels) return false;
    st->has_levels = true;
    struct map *m = st->parsed.map;
    struct str lk = {0};
    while (reader_next_form(in, &lk)) {
        if (str_eq(lk, str_lit("level"))) {
            if (m->levels.len >= map_max_levels) return false;
            locus_cleanup(map_level_free) struct map_level lvl = {0};
            locus_cleanup(io_locus_lvl_pending_free) struct io_locus_lvl_pending lp = {0};
            if (!io_locus_r_level(ctx, in, &lvl, &lp)) return false;
            arr_push(&m->levels, lvl);
            arr_push(&st->pend, lp);
            lvl = (struct map_level) {0};
            lp = (struct io_locus_lvl_pending) {0};
        }
        else if (!io_r_skip_unknown(ctx, in, lk)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_locus_r_top_field(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct str key,
        struct io_locus_load_state *st)
{
    struct map *m = st->parsed.map;
    if (str_eq(key, str_lit("version"))) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || !reader_close(in)) return false;
        if (v == 0 || v > io_locus_version) {
            io_report_errf(ctx->rep, "unsupported .locus version %lu (max %u)",
                    v, io_locus_version);
            return false;
        }
        st->ver = (uint32_t) v;
        return true;
    }
    if (str_eq(key, str_lit("name")))
        return io_r_str(in, map_name_max, &m->name);
    if (str_eq(key, str_lit("next-id-seq"))) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || !reader_close(in) ||
            v == 0 || v > map_id_seq_mask + 1)
            return false;
        m->next_id_seq = v;
        return true;
    }
    if (str_eq(key, str_lit("active-level")))
        return io_r_seq(in, &st->active_lvl_seq) && reader_close(in);
    if (str_eq(key, str_lit("level-count")))
        return reader_skip_rest(in) && reader_close(in);
    if (str_eq(key, str_lit("portable")))
        return reader_bool(in, &st->parsed.portable) && reader_close(in);
    if (str_eq(key, str_lit("grid"))) {
        st->has_grid = true;
        return io_locus_r_grid(ctx, in, &m->grid);
    }
    if (str_eq(key, str_lit("palette"))) {
        st->has_palette = true;
        return io_locus_r_palette(ctx, in, &m->palette);
    }
    if (str_eq(key, str_lit("export")))
        return io_locus_r_export(ctx, in, &st->parsed.export_cfg);
    if (str_eq(key, str_lit("thumb"))) {
        locus_cleanup(arr_cleanup) u8_arr raw = {0};
        return reader_bytes_compat(in, &raw) && reader_close(in);
    }
    if (str_eq(key, str_lit("default-layers")))
        return reader_skip_rest(in) && reader_close(in);
    if (str_eq(key, str_lit("levels")))
        return io_locus_r_levels(ctx, in, st);
    if (str_eq(key, str_lit("embedded-assets"))) {
        if (st->parsed.had_embeds) return false;
        st->parsed.had_embeds = true;
        return io_locus_r_embedded_assets(ctx, in, &st->parsed.embeds);
    }
    return io_r_skip_unknown(ctx, in, key);
}

bool io_locus_load_mem(
        struct str name, struct str src,
        struct io_locus_load_out *out, struct io_report *opt_out_rep)
{
    if (opt_out_rep) io_report_free(opt_out_rep);
    if (!out) {
        io_report_set_err(opt_out_rep, str_lit("missing output struct"));
        return false;
    }
    io_locus_load_out_free(out);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = io_locus_open_mem(&cfg, name, src, &nbuf, opt_out_rep);
    if (!in) return false;

    uint64_t brush_decoded_px = 0;
    struct io_sexpr_r_ctx ctx = {
        .strict = false,
        .by_seq = true,
        .rep = opt_out_rep,
        .brush_decoded_px = &brush_decoded_px,
    };
    locus_cleanup(io_locus_load_state_free) struct io_locus_load_state st = {
        .parsed = { .map = mem_alloc_t(st.parsed.map) },
    };
    st.parsed.map->grid = map_grid_default();
    st.parsed.map->next_id_seq = 1;

    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (!io_locus_r_top_field(&ctx, in, key, &st)) {
            if (opt_out_rep && strbuf_empty(&opt_out_rep->err))
                io_report_errf(opt_out_rep, "invalid form (%.*s ...)", str_fmt_n(key, 64));
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in) || !reader_peek_eof(in)) {
        if (opt_out_rep && strbuf_empty(&opt_out_rep->err))
            io_report_set_err(opt_out_rep, str_lit("malformed or trailing data"));
        return false;
    }
    if (st.ver == 0 || !st.has_grid) {
        io_report_set_err(opt_out_rep, str_lit("missing required .locus header fields"));
        return false;
    }
    if (!st.has_palette)
        st.parsed.map->palette = map_palette_default();
    if (!io_locus_assemble_map(st.parsed.map, &st.pend, st.active_lvl_seq, opt_out_rep))
        return false;

    *out = st.parsed;
    st.parsed = (struct io_locus_load_out) {0};
    return true;
}

bool io_locus_load(
        struct str path, struct io_locus_load_out *out, struct io_report *opt_out_rep)
{
    if (opt_out_rep) io_report_free(opt_out_rep);
    if (!out) {
        io_report_set_err(opt_out_rep, str_lit("missing output struct"));
        return false;
    }
    io_locus_load_out_free(out);
    if (!path_is_valid(path)) {
        io_report_set_err(opt_out_rep, str_lit("invalid .locus path"));
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf src = {0};
    if (!file_read_all(path, io_locus_max_bytes, &src)) {
        io_report_set_err(opt_out_rep, str_lit("failed to read .locus file"));
        return false;
    }
    return io_locus_load_mem(path, strbuf_str(&src), out, opt_out_rep);
}

bool io_locus_probe_mem(
        struct str name, struct str src,
        struct io_locus_meta *out_meta, u8_arr *opt_out_thumb_webp)
{
    if (!out_meta) return false;
    io_locus_meta_free(out_meta);
    if (opt_out_thumb_webp) arr_clear(opt_out_thumb_webp);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = io_locus_open_mem(&cfg, name, src, &nbuf, nullptr);
    if (!in) return false;

    static const struct io_sexpr_r_ctx ctx = { .strict = false, .by_seq = true };
    locus_cleanup(io_locus_meta_free) struct io_locus_meta meta = {0};
    locus_cleanup(arr_cleanup) u8_arr thumb = {0};
    bool has_grid = false, saw_levels = false, broke_early = false;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("levels"))) {
            saw_levels = true;
            if (meta.version != 0 && has_grid) {
                broke_early = true;
                break;
            }
            if (!reader_skip_rest(in) || !reader_close(in)) return false;
            continue;
        }
        if (str_eq(key, str_lit("version"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in) ||
                v == 0 || v > io_locus_version)
                return false;
            meta.version = (uint32_t) v;
        }
        else if (str_eq(key, str_lit("name"))) {
            if (!io_r_str(in, map_name_max, &meta.name)) return false;
        }
        else if (str_eq(key, str_lit("level-count"))) {
            if (!io_r_u32(in, &meta.level_count) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("portable"))) {
            if (!reader_bool(in, &meta.portable) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("grid"))) {
            if (!io_locus_r_grid(&ctx, in, &meta.grid)) return false;
            has_grid = true;
        }
        else if (str_eq(key, str_lit("thumb"))) {
            if (!reader_bytes_compat(in, &thumb) || !reader_close(in)) return false;
            meta.has_thumb = thumb.len > 0;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }

    if (!broke_early && (!reader_ok(in) || !reader_close(in) || !reader_peek_eof(in)))
        return false;
    if (!reader_ok(in) || !saw_levels || meta.version == 0 || !has_grid)
        return false;

    *out_meta = meta;
    meta = (struct io_locus_meta) {0};
    if (opt_out_thumb_webp) {
        *opt_out_thumb_webp = thumb;
        thumb = (u8_arr) {0};
    }
    return true;
}

bool io_locus_probe(
        struct str path,
        struct io_locus_meta *out_meta, u8_arr *opt_out_thumb_webp)
{
    if (!out_meta) return false;
    io_locus_meta_free(out_meta);
    if (opt_out_thumb_webp) arr_clear(opt_out_thumb_webp);
    if (!path_is_valid(path)) return false;

    bool is_reg = false;
    if (!file_stat_regular(path, &is_reg) || !is_reg) return false;

    locus_cleanup(mfile_close) struct mfile mf = {0};
    if (!mfile_open_opt(path, true, &mf)) return false;
    if (mf.len == 0 || mf.len > io_locus_max_bytes) return false;
    return io_locus_probe_mem(path, mfile_str(mf), out_meta, opt_out_thumb_webp);
}
