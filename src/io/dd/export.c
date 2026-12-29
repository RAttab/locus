/* export.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// export context & helpers
// -----------------------------------------------------------------------------

struct io_dd_export_ctx
{
    const struct map *m;
    const struct io_asset_resolver *res;
    struct io_report *rep;
    struct json_writer w;
    uint64_t next_node_id;
    bool ok;
    struct
    {
        strbuf_arr ids;
        struct htable seen;
    } packs;
    struct
    {
        bool group, cone, light_z, lossy_uri, hex_grid, brush;
        struct { bool pattern, outline; } hole;
        struct { bool rot, halo; } text;
    } warned;
};

static void io_dd_fail(struct io_dd_export_ctx *ctx, struct str msg)
{
    if (!ctx->ok) return;
    ctx->ok = false;
    io_report_set_err(ctx->rep, msg);
}

static bool io_dd_scale_px(struct io_dd_export_ctx *ctx, double v, double *out)
{
    double r = v * map_asset_ppc;
    if (!isfinite(r)) {
        io_dd_fail(ctx, str_lit("coordinate or dimension overflows Dungeondraft pixel range"));
        return false;
    }
    *out = r;
    return true;
}

static bool io_dd_scale_pt(struct io_dd_export_ctx *ctx, struct pt p, struct pt *out)
{
    struct pt r = pt_scale(p, map_asset_ppc);
    if (!pt_finite(r)) {
        io_dd_fail(ctx, str_lit("coordinate overflows Dungeondraft pixel range"));
        return false;
    }
    *out = r;
    return true;
}

static void io_dd_export_ctx_free(struct io_dd_export_ctx *ctx)
{
    strbuf_arr_free(&ctx->packs.ids);
    htable_free(&ctx->packs.seen);
}

static void io_dd_next_id(struct io_dd_export_ctx *ctx, struct strbuf *out)
{
    strbuf_setf(out, "%lx", ctx->next_node_id++);
}

static void io_dd_warn_kind_once(
        struct io_dd_export_ctx *ctx, bool *flag,
        enum io_warn_kind kind, const char *msg)
{
    if (*flag || !ctx->rep) return;
    *flag = true;
    io_report_warn(ctx->rep, kind, 1, make_str_cstr(msg));
}

static void io_dd_warn_once(
        struct io_dd_export_ctx *ctx, bool *flag, const char *msg)
{
    io_dd_warn_kind_once(ctx, flag, io_warn_lossy_export, msg);
}

static void io_dd_track_pack(struct io_dd_export_ctx *ctx, struct str pack_id)
{
    if (str_empty(pack_id)) return;
    uint64_t key = str_hash_key_ci(pack_id);
    struct htable_ret r = htable_get(&ctx->packs.seen, key);
    if (r.ok) {
        if (str_eq_ci(strbuf_str(&ctx->packs.ids.v[r.value - 1U]), pack_id)) return;
        if (strbuf_arr_find(&ctx->packs.ids, pack_id, true) != SIZE_MAX) return;
    }
    arr_push(&ctx->packs.ids, strbuf_from(pack_id));
    if (!r.ok) (void) htable_put(&ctx->packs.seen, key, ctx->packs.ids.len);
}

static void io_dd_prep_uri(
        struct io_dd_export_ctx *ctx, struct str raw, struct strbuf *out_uri)
{
    locus_cleanup(io_dd_uri_out_free) struct io_dd_uri_out u = {0};
    io_dd_export_uri(raw, &u);
    strbuf_set(out_uri, strbuf_str(&u.uri));
    if (!strbuf_empty(&u.pack_id))
        io_dd_track_pack(ctx, strbuf_str(&u.pack_id));
    if (u.lossy) {
        io_dd_warn_once(ctx, &ctx->warned.lossy_uri,
                "Non-Dungeondraft asset URIs exported verbatim");
    }
}

static void io_dd_scan_uri_pack(struct io_dd_export_ctx *ctx, struct str raw)
{
    locus_cleanup(io_dd_uri_out_free) struct io_dd_uri_out u = {0};
    io_dd_export_uri(raw, &u);
    if (!strbuf_empty(&u.pack_id))
        io_dd_track_pack(ctx, strbuf_str(&u.pack_id));
}

static void io_dd_collect_pack_cb(
        void *ctx, enum io_asset_slot slot, const struct map_asset_ref *ref, map_id)
{
    if (!ref || slot == io_asset_slot_bg || slot == io_asset_slot_brush ||
        slot == io_asset_slot_wall_end || slot == io_asset_slot_area_border)
    {
        return;
    }
    io_dd_scan_uri_pack(ctx, strbuf_str(&ref->uri));
}

static void io_dd_collect_packs(struct io_dd_export_ctx *ctx)
{
    for (size_t li = 0; li < ctx->m->levels.len; ++li)
        io_level_visit_assets(&ctx->m->levels.v[li], io_dd_collect_pack_cb, ctx);
}


// -----------------------------------------------------------------------------
// header & world metadata
// -----------------------------------------------------------------------------

static void io_dd_w_manifest_entry(
        struct io_dd_export_ctx *ctx, struct str pack_id)
{
    struct json_writer *w = &ctx->w;
    struct io_asset_pack_meta meta = {0};
    bool ok = ctx->res && ctx->res->pack_meta &&
              ctx->res->pack_meta(ctx->res->ctx, pack_id, &meta);

    json_w_obj_open(w);
    json_w_field_str(w, "name", ok && meta.name.len ? meta.name : pack_id);
    json_w_field_str(w, "id", ok && meta.id.len ? meta.id : pack_id);
    json_w_field_str(w, "version", ok && meta.version.len ? meta.version : str_lit("1.0"));
    json_w_field_str(w, "author", ok ? meta.author : str_lit(""));
    json_w_field_null(w, "keywords");
    json_w_field_bool(w, "allow_3rd_party_mapping_software_to_read", false);

    json_w_field_obj_open(w, "custom_color_overrides");
    json_w_field_bool(w, "enabled", ok ? meta.color_override.enabled : false);
    json_w_field_f64(w, "min_redness", ok ? (double) f32_finite_or(meta.color_override.min_redness, 0.0f) : 0.0);
    json_w_field_f64(w, "min_saturation", ok ? (double) f32_finite_or(meta.color_override.min_saturation, 0.0f) : 0.0);
    json_w_field_f64(w, "red_tolerance", ok ? (double) f32_finite_or(meta.color_override.red_tolerance, 0.0f) : 0.0);
    json_w_obj_close(w);
    json_w_obj_close(w);
}

static void io_dd_w_header(struct io_dd_export_ctx *ctx)
{
    struct json_writer *w = &ctx->w;
    json_w_field_obj_open(w, "header");
    json_w_field_cstr(w, "creation_build", "1.1.0.6");
    json_w_field_obj_open(w, "creation_date");
    json_w_field_i64(w, "year", 2026);
    json_w_field_i64(w, "month", 12);
    json_w_field_i64(w, "day", 25);
    json_w_field_i64(w, "weekday", 5);
    json_w_field_bool(w, "dst", false);
    json_w_field_i64(w, "hour", 0);
    json_w_field_i64(w, "minute", 0);
    json_w_field_i64(w, "second", 0);
    json_w_obj_close(w);
    json_w_field_bool(w, "uses_default_assets", true);

    json_w_field_arr_open(w, "asset_manifest");
    for (size_t i = 0; i < ctx->packs.ids.len; ++i)
        io_dd_w_manifest_entry(ctx, strbuf_str(&ctx->packs.ids.v[i]));
    json_w_arr_close(w);
    json_w_obj_close(w);
}


static void io_dd_w_walls(struct io_dd_export_ctx *, const struct map_level *);
static void io_dd_w_portals(struct io_dd_export_ctx *, const struct map_level *);
static void io_dd_w_paths(struct io_dd_export_ctx *, const struct map_level *);
static void io_dd_w_objects(struct io_dd_export_ctx *, const struct map_level *);
static void io_dd_w_patterns(struct io_dd_export_ctx *, const struct map_level *);
static void io_dd_w_lights(struct io_dd_export_ctx *, const struct map_level *);
static void io_dd_w_texts(struct io_dd_export_ctx *, const struct map_level *);

// -----------------------------------------------------------------------------
// level & world writer
// -----------------------------------------------------------------------------

static struct rgba io_dd_export_ambient(const struct map_light_env *env)
{
    if (!env->ambient.out.enabled) return rgba_black();
    struct rgba c = env->ambient.out.color;
    float inten = env->ambient.out.intensity;
    return make_rgba(
            linear_to_srgb_u8(srgb_u8_to_linear(c.r) * inten),
            linear_to_srgb_u8(srgb_u8_to_linear(c.g) * inten),
            linear_to_srgb_u8(srgb_u8_to_linear(c.b) * inten),
            255);
}

static void io_dd_w_level(
        struct io_dd_export_ctx *ctx, const struct map_level *lvl, size_t lvl_ix)
{
    struct json_writer *w = &ctx->w;
    if (lvl->groups.len > 0) {
        io_dd_warn_once(ctx, &ctx->warned.group,
                "Nested groups flattened on Dungeondraft export");
    }
    if (lvl->brushes.len > 0) {
        io_dd_warn_kind_once(ctx, &ctx->warned.brush, io_warn_unsupported_feature,
                "Terrain brush masks are not exported to Dungeondraft maps");
    }

    char idx_key[32] = {0};
    snprintf(idx_key, sizeof(idx_key), "%zu", lvl_ix);
    json_w_field_obj_open(w, idx_key);
    json_w_field_str(w, "label", strbuf_str(&lvl->name));

    json_w_field_obj_open(w, "environment");
    json_w_field_bool(w, "baked_lighting", true);
    io_dd_w_argb(w, "ambient_light", io_dd_export_ambient(&lvl->lighting));
    json_w_obj_close(w);

    json_w_field_obj_open(w, "layers");
    for (size_t i = 0; i < array_len(io_dd_std_layers); ++i) {
        json_w_field_cstr(w, io_dd_std_layers[i].key, io_dd_std_layers[i].name);
    }
    json_w_obj_close(w);

    json_w_field_arr_open(w, "shapes");
    json_w_arr_close(w);
    json_w_field_obj_open(w, "tiles");
    json_w_field_cstr(w, "cells", "PoolIntArray( )");
    json_w_obj_close(w);

    io_dd_w_patterns(ctx, lvl);
    io_dd_w_walls(ctx, lvl);
    io_dd_w_portals(ctx, lvl);
    if (!ctx->ok) return;

    json_w_field_obj_open(w, "cave");
    json_w_obj_close(w);
    json_w_field_obj_open(w, "terrain");
    json_w_field_bool(w, "enabled", false);
    json_w_obj_close(w);
    json_w_field_obj_open(w, "water");
    json_w_field_bool(w, "disable_border", false);
    json_w_obj_close(w);
    json_w_field_obj_open(w, "materials");
    json_w_obj_close(w);

    io_dd_w_paths(ctx, lvl);
    io_dd_w_objects(ctx, lvl);
    io_dd_w_lights(ctx, lvl);
    if (!ctx->ok) return;

    json_w_field_obj_open(w, "roofs");
    json_w_field_arr_open(w, "roofs");
    json_w_arr_close(w);
    json_w_obj_close(w);

    io_dd_w_texts(ctx, lvl);
    if (!ctx->ok) return;
    json_w_field_bool(w, "texts_vis", true);
    json_w_obj_close(w);
}

static void io_dd_w_world(struct io_dd_export_ctx *ctx)
{
    struct json_writer *w = &ctx->w;
    const struct map *m = ctx->m;
    if (m->grid.kind != map_grid_square) {
        io_dd_warn_once(ctx, &ctx->warned.hex_grid,
                "Hex grid exported as Dungeondraft square grid");
    }

    json_w_field_obj_open(w, "world");
    json_w_field_i64(w, "format", 3);
    json_w_field_u64(w, "width", m->grid.w);
    json_w_field_u64(w, "height", m->grid.h);
    json_w_field_cstr(w, "next_prefab_id", "0");

    json_w_field_obj_open(w, "grid");
    io_dd_w_argb(w, "color", m->grid.color);
    json_w_field_cstr(w, "texture", m->grid.line == map_grid_line_solid
            ? "res://textures/grid/line.png"
            : "res://textures/grid/dotted_line.png");
    json_w_obj_close(w);

    json_w_field_bool(w, "wall_shadow", true);
    json_w_field_bool(w, "object_shadow", true);
    json_w_field_bool(w, "trace_image_visible", false);
    json_w_field_obj_open(w, "embedded");
    json_w_obj_close(w);

    json_w_field_obj_open(w, "levels");
    for (size_t i = 0; i < m->levels.len && ctx->ok; ++i)
        io_dd_w_level(ctx, &m->levels.v[i], i);
    if (!ctx->ok) return;
    json_w_obj_close(w);

    char next_buf[24] = {0};
    snprintf(next_buf, sizeof(next_buf), "%lx", ctx->next_node_id);
    json_w_field_cstr(w, "next_node_id", next_buf);
    json_w_obj_close(w);
}


// -----------------------------------------------------------------------------
// public export API
// -----------------------------------------------------------------------------

bool io_dd_export_mem(
        const struct map *m, const struct io_asset_resolver *opt_res,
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

    locus_cleanup(io_dd_export_ctx_free) struct io_dd_export_ctx ctx = {
        .m = m,
        .res = opt_res,
        .rep = opt_out_rep,
        .next_node_id = 1,
        .ok = true,
    };
    io_dd_collect_packs(&ctx);

    json_writer_init(&ctx.w, out, true);
    json_w_obj_open(&ctx.w);
    io_dd_w_header(&ctx);
    io_dd_w_world(&ctx);
    if (!ctx.ok) {
        strbuf_clear(out);
        return false;
    }
    json_w_obj_close(&ctx.w);
    strbuf_push(out, '\n');
    return true;
}

bool io_dd_export(
        struct str path, const struct map *m,
        const struct io_asset_resolver *opt_res,
        bool backup, struct io_report *opt_out_rep)
{
    if (opt_out_rep) io_report_free(opt_out_rep);
    if (!path_is_valid(path)) {
        io_report_set_err(opt_out_rep, str_lit("invalid output path"));
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    if (!io_dd_export_mem(m, opt_res, &buf, opt_out_rep)) return false;
    if (buf.len > io_dd_max_bytes) {
        io_report_set_err(opt_out_rep, str_lit("map exceeds maximum file size"));
        return false;
    }

    struct str parent = path_parent(path);
    if (parent.len && !dir_create_all(parent)) {
        io_report_set_err(opt_out_rep, str_lit("failed to create parent directory"));
        return false;
    }
    if (!file_write_atomic(path, buf.str, buf.len, backup)) {
        io_report_set_err(opt_out_rep, str_lit("failed to write .dungeondraft_map file"));
        return false;
    }
    return true;
}

