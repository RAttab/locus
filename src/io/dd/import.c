/* import.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// import context & layer mapping
// -----------------------------------------------------------------------------

struct io_dd_layer_ref
{
    int64_t z;
    double shadow_h;
    struct strbuf name;
    map_id id;
};

struct io_dd_import_ctx
{
    struct map *m;
    struct map_level *lvl;
    const struct json_doc *doc;
    const struct io_asset_resolver *res;
    struct io_report *rep;
    arr(struct io_dd_layer_ref) layers;
    map_id walls_layer_id;
    map_id labels_layer_id;
};

static void io_dd_import_ctx_free(struct io_dd_import_ctx *ctx)
{
    for (size_t i = 0; i < ctx->layers.len; ++i)
        strbuf_free(&ctx->layers.v[i].name);
    arr_free(&ctx->layers);
}

static int io_dd_layer_ref_cmp(const void *pa, const void *pb)
{
    const struct io_dd_layer_ref *a = pa;
    const struct io_dd_layer_ref *b = pb;
    return (a->z > b->z) - (a->z < b->z);
}

static void io_dd_collect_layer_z(
        struct io_dd_import_ctx *ctx, json_node_t j_layers, int64_t z)
{
    for (size_t i = 0; i < ctx->layers.len; ++i) {
        if (ctx->layers.v[i].z == z) return;
    }

    locus_cleanup(strbuf_free) struct strbuf name = {0};
    char key_buf[32] = {0};
    snprintf(key_buf, sizeof(key_buf), "%ld", z);
    struct str dict_lbl = {0};
    if (json_get_str(ctx->doc, j_layers, make_str_cstr(key_buf), &dict_lbl)) {
        io_dd_sanitize_name(dict_lbl, "Layer", &name);
    }
    else {
        char def_lbl[32] = {0};
        snprintf(def_lbl, sizeof(def_lbl), "Layer %ld", z);
        strbuf_set_cstr(&name, def_lbl);
    }

    arr_push(&ctx->layers, ((struct io_dd_layer_ref) {
        .z = z,
        .shadow_h = io_dd_layer_shadow_h(z),
        .name = name,
    }));
    name = (struct strbuf) {0};
}

static void io_dd_scan_arr_layers(
        struct io_dd_import_ctx *ctx, json_node_t arr, json_node_t j_layers)
{
    if (json_type(ctx->doc, arr) != json_arr) return;
    json_foreach(ctx->doc, arr, item) {
        int64_t z = 100;
        (void) json_get_i64(ctx->doc, item, str_lit("layer"), &z);
        io_dd_collect_layer_z(ctx, j_layers, z);
    }
}

static map_id io_dd_find_layer_id(const struct io_dd_import_ctx *ctx, int64_t z)
{
    if (!ctx->layers.len)
        return (ctx->lvl && ctx->lvl->layers.len > 0) ? ctx->lvl->layers.v[0].id : map_id_nil;
    size_t best = 0;
    uint64_t best_dist = UINT64_MAX;
    for (size_t i = 0; i < ctx->layers.len; ++i) {
        int64_t lz = ctx->layers.v[i].z;
        if (lz == z) return ctx->layers.v[i].id;
        uint64_t dist = (lz >= z)
            ? ((uint64_t) lz - (uint64_t) z)
            : ((uint64_t) z - (uint64_t) lz);
        if (dist < best_dist) {
            best_dist = dist;
            best = i;
        }
    }
    return ctx->layers.v[best].id;
}

static bool io_dd_has_layer_z(const struct io_dd_import_ctx *ctx, int64_t z)
{
    for (size_t i = 0; i < ctx->layers.len; ++i) {
        if (ctx->layers.v[i].z == z) return true;
    }
    return false;
}

static void io_dd_trim_layers(
        struct io_dd_import_ctx *ctx, bool has_walls, bool has_texts)
{
    if (ctx->layers.len <= map_max_layers) return;

    size_t reserved = (has_walls ? 1U : 0U) + (has_texts ? 1U : 0U);
    size_t user_cap = map_max_layers - reserved;
    size_t user_kept = 0;
    size_t write_ix = 0;

    for (size_t i = 0; i < ctx->layers.len; ++i) {
        struct io_dd_layer_ref *lr = &ctx->layers.v[i];
        bool keep = (has_walls && lr->z == 500) || (has_texts && lr->z == 1000);
        if (!keep) {
            if (user_kept < user_cap) user_kept++;
            else {
                strbuf_free(&lr->name);
                continue;
            }
        }
        ctx->layers.v[write_ix++] = *lr;
    }

    size_t dropped = ctx->layers.len - write_ix;
    ctx->layers.len = write_ix;
    if (dropped > 0) {
        io_report_warn(ctx->rep, io_warn_unsupported_feature, (uint32_t) dropped,
                str_lit("Dungeondraft level exceeded 64 layers; excess layers merged into nearest layer"));
    }
}

static bool io_dd_setup_layers(
        struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_layers = json_obj_get(doc, j_lvl, str_lit("layers"));
    io_dd_scan_arr_layers(ctx, json_obj_get(doc, j_lvl, str_lit("patterns")), j_layers);
    io_dd_scan_arr_layers(ctx, json_obj_get(doc, j_lvl, str_lit("paths")), j_layers);
    io_dd_scan_arr_layers(ctx, json_obj_get(doc, j_lvl, str_lit("objects")), j_layers);

    json_node_t j_walls = json_obj_get(doc, j_lvl, str_lit("walls"));
    json_node_t j_portals = json_obj_get(doc, j_lvl, str_lit("portals"));
    json_node_t j_texts = json_obj_get(doc, j_lvl, str_lit("texts"));
    bool has_walls = (json_type(doc, j_walls) == json_arr && json_len(doc, j_walls) > 0)
        || (json_type(doc, j_portals) == json_arr && json_len(doc, j_portals) > 0);
    bool has_texts = (json_type(doc, j_texts) == json_arr && json_len(doc, j_texts) > 0);

    if (has_walls && !io_dd_has_layer_z(ctx, 500)) {
        arr_push(&ctx->layers, ((struct io_dd_layer_ref) {
            .z = 500, .shadow_h = INFINITY, .name = strbuf_from(str_lit("Walls")),
        }));
    }
    if (has_texts && !io_dd_has_layer_z(ctx, 1000)) {
        arr_push(&ctx->layers, ((struct io_dd_layer_ref) {
            .z = 1000, .shadow_h = 0.0, .name = strbuf_from(str_lit("Labels")),
        }));
    }
    if (!ctx->layers.len) {
        arr_push(&ctx->layers, ((struct io_dd_layer_ref) {
            .z = -100, .shadow_h = 0.0, .name = strbuf_from(str_lit("Floor")),
        }));
    }

    arr_sort(&ctx->layers, io_dd_layer_ref_cmp);
    io_dd_trim_layers(ctx, has_walls, has_texts);

    size_t old_count = ctx->lvl->layers.len;
    assert(old_count < map_max_layers);

    for (size_t i = 0; i < ctx->layers.len; ++i) {
        struct io_dd_layer_ref *lr = &ctx->layers.v[i];
        struct map_layer_def def = {
            .name = lr->name,
            .shadow_h = lr->shadow_h,
            .slot = (i < map_layer_slots) ? (uint8_t) (i + 1U) : 0U,
            .visible = true,
            .printable = true,
        };
        lr->id = map_add_layer(ctx->m, ctx->lvl->id, &def, ctx->lvl->layers.len);
        if (lr->id == map_id_nil) return false;
        if (lr->z == 500) ctx->walls_layer_id = lr->id;
        if (lr->z == 1000) ctx->labels_layer_id = lr->id;
        if (i == 0) {
            for (size_t k = 0; k < old_count; ++k)
                (void) map_del_layer(ctx->m, ctx->lvl->layers.v[0].id);
        }
    }

    ctx->lvl->active_layer = ctx->lvl->layers.v[0].id;
    if (ctx->walls_layer_id == map_id_nil) ctx->walls_layer_id = ctx->lvl->active_layer;
    if (ctx->labels_layer_id == map_id_nil) ctx->labels_layer_id = ctx->lvl->active_layer;
    return true;
}


// -----------------------------------------------------------------------------
// environment & unsupported-section warnings
// -----------------------------------------------------------------------------

static void io_dd_import_env(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    json_node_t j_env = json_obj_get(ctx->doc, j_lvl, str_lit("environment"));
    struct rgba amb = io_dd_get_argb(
            ctx->doc, j_env, str_lit("ambient_light"), rgba_white());

    // Dungeondraft modulates albedo in sRGB space; convert to linear HDR so
    // unlit regions match DD's visual brightness without washing out.
    float lr = srgb_u8_to_linear(amb.r);
    float lg = srgb_u8_to_linear(amb.g);
    float lb = srgb_u8_to_linear(amb.b);
    float inten = fmaxf(lr, fmaxf(lg, lb));
    struct rgba norm = rgba_white();
    if (inten > 1e-6f) {
        norm = make_rgba(
                linear_to_srgb_u8(lr / inten),
                linear_to_srgb_u8(lg / inten),
                linear_to_srgb_u8(lb / inten),
                255);
    }

    struct map_light_env env = map_light_env_default();
    env.sun.enabled = false;
    env.ao.strength = 0.25f;
    env.ambient.out = (struct map_light_amb) {
        .enabled = true,
        .color = norm,
        .intensity = inten,
    };
    env.ambient.in = env.ambient.out;
    (void) map_level_set_lighting(ctx->m, ctx->lvl->id, &env);
}

static bool io_dd_pool_bytes_nonzero(struct str s)
{
    s = str_trim(s);
    if (!str_starts_with(s, str_lit("PoolByteArray("))) return false;
    for (size_t i = 14; i < s.len; ++i) {
        if (s.str[i] >= '1' && s.str[i] <= '9') return true;
    }
    return false;
}

static bool io_dd_pool_ints_has_tile(struct str s)
{
    s = str_trim(s);
    if (!str_starts_with(s, str_lit("PoolIntArray(")) ||
        !str_ends_with(s, str_lit(")")))
        return false;

    struct str it = str_trim(str_slice(s, 13, s.len - 1));
    struct str tok = {0};
    while (str_next_token(&it, ',', &tok)) {
        int64_t val = -1;
        if (str_parse_i64(str_trim(tok), &val) && val != -1)
            return true;
    }
    return false;
}

static void io_dd_warn_unsupported(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    if (!ctx->rep) return;
    const struct json_doc *doc = ctx->doc;

    json_node_t terrain = json_obj_get(doc, j_lvl, str_lit("terrain"));
    bool t_on = false;
    if (json_get_bool(doc, terrain, str_lit("enabled"), &t_on) && t_on) {
        io_report_warn(ctx->rep, io_warn_unsupported_feature, 1,
                str_lit("Dungeondraft terrain splats are not yet imported"));
    }

    json_node_t water = json_obj_get(doc, j_lvl, str_lit("water"));
    if (json_len(doc, json_obj_get(doc, water, str_lit("polygons"))) > 0 ||
        json_len(doc, json_obj_get(doc, water, str_lit("tree"))) > 0)
    {
        io_report_warn(ctx->rep, io_warn_unsupported_feature, 1,
                str_lit("Dungeondraft water polygons are not yet imported"));
    }

    json_node_t cave = json_obj_get(doc, j_lvl, str_lit("cave"));
    struct str bmp = {0};
    if (json_get_str(doc, cave, str_lit("bitmap"), &bmp) &&
        io_dd_pool_bytes_nonzero(bmp))
    {
        io_report_warn(ctx->rep, io_warn_unsupported_feature, 1,
                str_lit("Dungeondraft caves are not yet imported"));
    }

    json_node_t roofs = json_obj_get(doc, j_lvl, str_lit("roofs"));
    if (json_len(doc, json_obj_get(doc, roofs, str_lit("roofs"))) > 0) {
        io_report_warn(ctx->rep, io_warn_unsupported_feature, 1,
                str_lit("Dungeondraft roofs are not yet imported"));
    }

    json_node_t mats = json_obj_get(doc, j_lvl, str_lit("materials"));
    if (json_len(doc, mats) > 0) {
        io_report_warn(ctx->rep, io_warn_unsupported_feature, 1,
                str_lit("Dungeondraft material layers are not yet imported"));
    }

    json_node_t tiles = json_obj_get(doc, j_lvl, str_lit("tiles"));
    struct str cells = {0};
    if (json_get_str(doc, tiles, str_lit("cells"), &cells) &&
        io_dd_pool_ints_has_tile(cells))
    {
        io_report_warn(ctx->rep, io_warn_unsupported_feature, 1,
                str_lit("Dungeondraft tiles are not yet imported"));
    }
}


static void io_dd_import_walls(struct io_dd_import_ctx *, json_node_t j_lvl);
static void io_dd_import_portals(struct io_dd_import_ctx *, json_node_t j_lvl);
static void io_dd_import_objects(struct io_dd_import_ctx *, json_node_t j_lvl);
static void io_dd_import_paths(struct io_dd_import_ctx *, json_node_t j_lvl);
static void io_dd_import_patterns(struct io_dd_import_ctx *, json_node_t j_lvl);
static void io_dd_import_lights(struct io_dd_import_ctx *, json_node_t j_lvl);
static void io_dd_import_texts(struct io_dd_import_ctx *, json_node_t j_lvl);

// -----------------------------------------------------------------------------
// level & document orchestration
// -----------------------------------------------------------------------------

struct io_dd_lvl_entry
{
    int64_t idx;
    json_node_t node;
};

static int io_dd_lvl_entry_cmp(const void *pa, const void *pb)
{
    const struct io_dd_lvl_entry *a = pa;
    const struct io_dd_lvl_entry *b = pb;
    return (a->idx > b->idx) - (a->idx < b->idx);
}

static bool io_dd_import_level(
        struct map *m, const struct io_asset_resolver *res, struct io_report *rep,
        const struct json_doc *doc, json_node_t j_lvl, size_t lvl_ix)
{
    if (json_type(doc, j_lvl) != json_obj) {
        io_report_set_err(rep, str_lit("invalid Dungeondraft level object"));
        return false;
    }

    char fallback[32] = {0};
    snprintf(fallback, sizeof(fallback), "Level %zu", lvl_ix + 1U);
    locus_cleanup(strbuf_free) struct strbuf lbl = {0};
    struct str raw_lbl = {0};
    if (json_get_str(doc, j_lvl, str_lit("label"), &raw_lbl))
        io_dd_sanitize_name(raw_lbl, fallback, &lbl);
    else
        strbuf_set_cstr(&lbl, fallback);

    map_id lvl_id = map_id_nil;
    if (lvl_ix == 0) {
        lvl_id = m->levels.v[0].id;
        if (!map_level_set_name(m, lvl_id, strbuf_str(&lbl))) return false;
    }
    else {
        lvl_id = map_add_level(m, strbuf_str(&lbl), m->levels.len);
        if (lvl_id == map_id_nil) return false;
    }

    locus_cleanup(io_dd_import_ctx_free) struct io_dd_import_ctx ctx = {
        .m = m,
        .lvl = map_level(m, lvl_id),
        .doc = doc,
        .res = res,
        .rep = rep,
    };
    if (!io_dd_setup_layers(&ctx, j_lvl)) return false;

    io_dd_import_env(&ctx, j_lvl);
    io_dd_import_patterns(&ctx, j_lvl);
    io_dd_import_paths(&ctx, j_lvl);
    io_dd_import_walls(&ctx, j_lvl);
    io_dd_import_portals(&ctx, j_lvl);
    io_dd_import_objects(&ctx, j_lvl);
    io_dd_import_lights(&ctx, j_lvl);
    io_dd_import_texts(&ctx, j_lvl);
    io_dd_warn_unsupported(&ctx, j_lvl);
    return true;
}

static struct map_grid io_dd_parse_grid(
        const struct json_doc *doc, json_node_t root, json_node_t world,
        uint32_t w, uint32_t h)
{
    struct map_grid grid = map_grid_default();
    grid.w = w;
    grid.h = h;
    grid.ppi = 256;
    grid.cell.in = 1.0;

    json_node_t j_grid = json_obj_get(doc, world, str_lit("grid"));
    grid.color = io_dd_get_argb(doc, j_grid, str_lit("color"), grid.color);
    struct str gtex = {0};
    if (json_get_str(doc, j_grid, str_lit("texture"), &gtex) &&
        str_contains_ci(gtex, str_lit("dotted")))
    {
        grid.line = map_grid_line_dashed;
    }
    else {
        grid.line = map_grid_line_solid;
    }

    json_node_t mod = json_obj_get(doc, root, str_lit("mod"));
    json_node_t snappy = json_obj_get(doc, mod, str_lit("snappy_mod"));
    bool custom_grid = false;
    if (json_get_bool(doc, snappy, str_lit("custom_grid_enabled"), &custom_grid) &&
        custom_grid)
    {
        json_node_t preset = json_obj_get(doc, snappy, str_lit("custom_preset"));
        int64_t geom = 0;
        if (json_get_i64(doc, preset, str_lit("active_geometry"), &geom)) {
            if (geom == 2) grid.kind = map_grid_hex_pointy;
            else if (geom == 1) grid.kind = map_grid_hex_flat;
        }
    }
    return grid;
}


// -----------------------------------------------------------------------------
// public import API
// -----------------------------------------------------------------------------

bool io_dd_import_mem(
        struct str name, struct str src,
        const struct io_asset_resolver *opt_res,
        struct map **out_map, struct io_report *opt_out_rep)
{
    if (opt_out_rep) io_report_free(opt_out_rep);
    if (!out_map) {
        io_report_set_err(opt_out_rep, str_lit("missing output map pointer"));
        return false;
    }
    *out_map = nullptr;
    if (str_empty(src)) {
        io_report_set_err(opt_out_rep, str_lit("empty .dungeondraft_map input"));
        return false;
    }

    locus_cleanup(json_free) struct json_doc doc = {0};
    struct json_opts jopts = { .strict = false, .quiet = true };
    if (!json_parse_opts(name.len ? name : str_lit("<dd>"), src, jopts, &doc)) {
        io_report_errf(opt_out_rep, "%zu:%zu: %s",
                doc.err.row, doc.err.col, doc.err.msg);
        return false;
    }

    json_node_t root = json_root(&doc);
    json_node_t world = json_obj_get(&doc, root, str_lit("world"));
    if (json_type(&doc, root) != json_obj || json_type(&doc, world) != json_obj) {
        io_report_set_err(opt_out_rep, str_lit("missing Dungeondraft 'world' object"));
        return false;
    }

    int64_t fmt = 0;
    if (!json_get_i64(&doc, world, str_lit("format"), &fmt) || fmt != 3) {
        io_report_set_err(opt_out_rep, str_lit("unsupported Dungeondraft format version"));
        return false;
    }

    int64_t w = 0, h = 0;
    if (!json_get_i64(&doc, world, str_lit("width"), &w) ||
        !json_get_i64(&doc, world, str_lit("height"), &h) ||
        w < 1 || w > (int64_t) map_grid_max_dim ||
        h < 1 || h > (int64_t) map_grid_max_dim)
    {
        io_report_set_err(opt_out_rep, str_lit("invalid Dungeondraft map dimensions"));
        return false;
    }

    json_node_t levels = json_obj_get(&doc, world, str_lit("levels"));
    if (json_type(&doc, levels) != json_obj || json_len(&doc, levels) == 0 ||
        json_len(&doc, levels) > map_max_levels)
    {
        io_report_set_err(opt_out_rep, str_lit("invalid Dungeondraft 'world.levels' object"));
        return false;
    }

    locus_cleanup(arr_cleanup) arr(struct io_dd_lvl_entry) lvl_list = {0};
    json_foreach(&doc, levels, it) {
        int64_t idx = 0;
        if (!str_parse_i64(json_key(&doc, it), &idx) || idx < 0) {
            io_report_set_err(opt_out_rep, str_lit("invalid Dungeondraft level index"));
            return false;
        }
        arr_push(&lvl_list, ((struct io_dd_lvl_entry) { .idx = idx, .node = it }));
    }
    arr_sort(&lvl_list, io_dd_lvl_entry_cmp);
    for (size_t i = 1; i < lvl_list.len; ++i) {
        if (lvl_list.v[i].idx == lvl_list.v[i - 1].idx) {
            io_report_set_err(opt_out_rep, str_lit("duplicate Dungeondraft level index"));
            return false;
        }
    }

    locus_cleanup(strbuf_free) struct strbuf map_name = {0};
    io_dd_sanitize_name(path_stem(name), "Imported Dungeondraft Map", &map_name);
    struct map_grid grid = io_dd_parse_grid(&doc, root, world, (uint32_t) w, (uint32_t) h);

    struct map *m = map_alloc((struct map_opts) {
        .name = strbuf_str(&map_name),
        .grid = grid,
    });
    if (!m) return false;

    for (size_t i = 0; i < lvl_list.len; ++i) {
        if (!io_dd_import_level(m, opt_res, opt_out_rep, &doc, lvl_list.v[i].node, i)) {
            map_free(m);
            if (opt_out_rep && strbuf_empty(&opt_out_rep->err))
                io_report_set_err(opt_out_rep, str_lit("failed to import Dungeondraft level"));
            return false;
        }
    }

    m->active_level = m->levels.v[0].id;
    if (!map_validate(m)) {
        map_free(m);
        io_report_set_err(opt_out_rep, str_lit("imported map failed validation"));
        return false;
    }

    *out_map = m;
    return true;
}

bool io_dd_import(
        struct str path, const struct io_asset_resolver *opt_res,
        struct map **out_map, struct io_report *opt_out_rep)
{
    if (opt_out_rep) io_report_free(opt_out_rep);
    if (!out_map) return false;
    *out_map = nullptr;
    if (!path_is_valid(path)) {
        io_report_set_err(opt_out_rep, str_lit("invalid .dungeondraft_map path"));
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf src = {0};
    if (!file_read_all(path, io_dd_max_bytes, &src)) {
        io_report_set_err(opt_out_rep, str_lit("failed to read .dungeondraft_map file"));
        return false;
    }
    return io_dd_import_mem(path, strbuf_str(&src), opt_res, out_map, opt_out_rep);
}

