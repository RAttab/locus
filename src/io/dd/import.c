/* import.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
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


// -----------------------------------------------------------------------------
// entity importers
// -----------------------------------------------------------------------------

static void io_dd_parse_portal_common(
        struct io_dd_import_ctx *ctx, json_node_t j_ptl, struct map_portal *p)
{
    const struct json_doc *doc = ctx->doc;
    struct str tex = {0};
    if (json_get_str(doc, j_ptl, str_lit("texture"), &tex))
        io_dd_import_uri(tex, ctx->res, &p->asset);

    double radius = 0.0;
    if (json_get_f64(doc, j_ptl, str_lit("radius"), &radius) && f64_is_pos(radius)) {
        double s = (p->asset.w > 0)
            ? (2.0 * radius / (double) p->asset.w)
            : (2.0 * radius / map_asset_ppc);
        p->scale = f64_is_pos(s) ? s : 1.0;
    }

    bool closed = true;
    (void) json_get_bool(doc, j_ptl, str_lit("closed"), &closed);
    p->light.state = closed ? map_portal_closed : map_portal_open;
    p->cut.enabled = true;
}

static void io_dd_import_wall_portals(
        struct io_dd_import_ctx *ctx, json_node_t j_wall,
        map_id wall_id, const struct map_wall *wall)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_ptls = json_obj_get(doc, j_wall, str_lit("portals"));
    if (json_type(doc, j_ptls) != json_arr || json_len(doc, j_ptls) == 0) return;

    size_t seg_count = map_curve_seg_count(&wall->curve);
    if (!seg_count) return;

    bool flat_ok = false;
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};

    json_foreach(doc, j_ptls, j_ptl) {
        locus_cleanup(map_portal_free) struct map_portal p = map_portal_default();
        io_dd_parse_portal_common(ctx, j_ptl, &p);
        p.host.id = wall_id;

        int64_t pt_ix = -1;
        double wdist = 0.0;
        bool has_wdist = json_get_i64(doc, j_ptl, str_lit("point_index"), &pt_ix) &&
            pt_ix >= 0 && (size_t) pt_ix < seg_count &&
            json_get_f64(doc, j_ptl, str_lit("wall_distance"), &wdist) &&
            isfinite(wdist);
        double rel = has_wdist ? (wdist - (double) pt_ix) : 0.0;
        if (has_wdist && rel >= -1e-4 && rel <= 1.0 + 1e-4) {
            p.host.seg.ix = (uint32_t) pt_ix;
            p.host.seg.t = locus_bound(rel, 0.0, 1.0);
        }
        else {
            struct str pos_s = {0};
            struct pt pos_px = {0};
            if (!flat_ok)
                flat_ok = map_curve_flatten(&wall->curve, 0.0, &flat);
            if (flat_ok && json_get_str(doc, j_ptl, str_lit("position"), &pos_s) &&
                io_dd_parse_vec2(pos_s, &pos_px))
            {
                struct map_curve_sample smp = {0};
                double d2 = 0.0;
                struct pt wp = pt_scale(pos_px, 1.0 / map_asset_ppc);
                if (map_curve_closest(&flat, wp, &smp, &d2))
                    p.host.seg = smp.seg;
            }
        }

        if (map_portal_valid(&p))
            (void) map_add_portal(ctx->m, wall->layer_id, &p);
    }
}

static void io_dd_import_walls(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_walls = json_obj_get(doc, j_lvl, str_lit("walls"));
    if (json_type(doc, j_walls) != json_arr) return;

    locus_cleanup(arr_cleanup) pt_arr pts = {0};
    json_foreach(doc, j_walls, j_wall) {
        struct str pts_s = {0};
        if (!json_get_str(doc, j_wall, str_lit("points"), &pts_s) ||
            !io_dd_parse_vec2_arr(pts_s, &pts) || pts.len < 2)
            continue;

        bool loop = false;
        (void) json_get_bool(doc, j_wall, str_lit("loop"), &loop);
        if (loop && pts.len > 2 &&
            pt_dist2(pts.v[0], pts.v[pts.len - 1]) <= 1e-6)
        {
            pts.len--;
        }
        if (pts.len < 3) loop = false;

        locus_cleanup(map_wall_free) struct map_wall w = map_wall_default();
        w.curve.closed = loop;
        for (size_t i = 0; i < pts.len; ++i)
            map_curve_push(&w.curve, pt_scale(pts.v[i], 1.0 / map_asset_ppc));

        int64_t joint = 0;
        if (json_get_i64(doc, j_wall, str_lit("joint"), &joint)) {
            if (joint == 1) w.style.join = path_join_bevel;
            else if (joint == 2) w.style.join = path_join_round;
            else w.style.join = path_join_miter;
        }

        bool shadow = true;
        (void) json_get_bool(doc, j_wall, str_lit("shadow"), &shadow);
        w.style.light.mode = shadow ? map_wall_light_opaque : map_wall_light_none;
        w.style.tint = io_dd_get_argb(doc, j_wall, str_lit("color"), rgba_white());

        struct str tex = {0};
        if (json_get_str(doc, j_wall, str_lit("texture"), &tex))
            io_dd_import_uri(tex, ctx->res, &w.style.asset);

        if (!map_wall_valid(&w)) continue;
        map_id wid = map_add_wall(ctx->m, ctx->walls_layer_id, &w);
        if (wid != map_id_nil) {
            const struct map_wall *added = map_wall_get_c(ctx->m, wid);
            if (added) io_dd_import_wall_portals(ctx, j_wall, wid, added);
        }
    }
}

static void io_dd_import_portals(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_ptls = json_obj_get(doc, j_lvl, str_lit("portals"));
    if (json_type(doc, j_ptls) != json_arr) return;

    json_foreach(doc, j_ptls, j_ptl) {
        struct str wall_id = {0};
        if (json_get_str(doc, j_ptl, str_lit("wall_id"), &wall_id) &&
            !str_empty(wall_id) && !str_eq_ci(wall_id, str_lit("ffffffff")))
        {
            continue;
        }

        struct str pos_s = {0};
        struct pt pos_px = {0};
        if (!json_get_str(doc, j_ptl, str_lit("position"), &pos_s) ||
            !io_dd_parse_vec2(pos_s, &pos_px))
            continue;

        locus_cleanup(map_portal_free) struct map_portal p = map_portal_default();
        io_dd_parse_portal_common(ctx, j_ptl, &p);
        p.pos = pt_scale(pos_px, 1.0 / map_asset_ppc);

        double rot = 0.0;
        if (json_get_f64(doc, j_ptl, str_lit("rotation"), &rot) && isfinite(rot))
            p.angle = rot;

        if (map_portal_valid(&p))
            (void) map_add_portal(ctx->m, ctx->walls_layer_id, &p);
    }
}

static void io_dd_import_objects(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_objs = json_obj_get(doc, j_lvl, str_lit("objects"));
    if (json_type(doc, j_objs) != json_arr) return;

    json_foreach(doc, j_objs, j_obj) {
        struct str pos_s = {0};
        struct pt pos_px = {0};
        if (!json_get_str(doc, j_obj, str_lit("position"), &pos_s) ||
            !io_dd_parse_vec2(pos_s, &pos_px))
            continue;

        locus_cleanup(map_object_free) struct map_object o = map_object_default();
        o.pos = pt_scale(pos_px, 1.0 / map_asset_ppc);

        double rot = 0.0;
        if (json_get_f64(doc, j_obj, str_lit("rotation"), &rot) && isfinite(rot))
            o.angle = rot;

        struct str sc_s = {0};
        struct pt sc = make_pt(1.0, 1.0);
        if (json_get_str(doc, j_obj, str_lit("scale"), &sc_s))
            (void) io_dd_parse_vec2(sc_s, &sc);

        double mag = 0.5 * (fabs(sc.x) + fabs(sc.y));
        o.scale = f64_is_pos(mag) ? mag : 1.0;

        bool mirror = false;
        (void) json_get_bool(doc, j_obj, str_lit("mirror"), &mirror);
        o.flip.x = mirror ^ (sc.x < 0.0);
        o.flip.y = (sc.y < 0.0);

        o.custom_color = io_dd_get_argb(
                doc, j_obj, str_lit("custom_color"), rgba_nil());

        struct str tex = {0};
        if (json_get_str(doc, j_obj, str_lit("texture"), &tex))
            io_dd_import_uri(tex, ctx->res, &o.asset);

        int64_t layer_z = 100;
        (void) json_get_i64(doc, j_obj, str_lit("layer"), &layer_z);
        map_id lid = io_dd_find_layer_id(ctx, layer_z);
        if (map_object_valid(&o))
            (void) map_add_object(ctx->m, lid, &o);
    }
}

static void io_dd_transform_pts(
        const struct json_doc *doc, json_node_t j_obj, const char *rot_key,
        const pt_arr *pts, struct map_curve *out)
{
    struct pt origin = {0}, sc = make_pt(1.0, 1.0);
    struct str pos_s = {0}, sc_s = {0};
    if (json_get_str(doc, j_obj, str_lit("position"), &pos_s))
        (void) io_dd_parse_vec2(pos_s, &origin);
    if (json_get_str(doc, j_obj, str_lit("scale"), &sc_s))
        (void) io_dd_parse_vec2(sc_s, &sc);

    double rot = 0.0;
    if (!json_get_f64(doc, j_obj, make_str_cstr(rot_key), &rot) || !isfinite(rot))
        rot = 0.0;
    double ca = cos(rot), sa = sin(rot);

    for (size_t i = 0; i < pts->len; ++i) {
        struct pt sp = make_pt(pts->v[i].x * sc.x, pts->v[i].y * sc.y);
        struct pt rp = (rot != 0.0) ? pt_rot(sp, ca, sa) : sp;
        map_curve_push(out, pt_scale(pt_add(origin, rp), 1.0 / map_asset_ppc));
    }
}

static void io_dd_import_paths(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_paths = json_obj_get(doc, j_lvl, str_lit("paths"));
    if (json_type(doc, j_paths) != json_arr) return;

    locus_cleanup(arr_cleanup) pt_arr pts = {0};
    json_foreach(doc, j_paths, j_path) {
        struct str pts_s = {0};
        if (!json_get_str(doc, j_path, str_lit("edit_points"), &pts_s) ||
            !io_dd_parse_vec2_arr(pts_s, &pts) || pts.len < 2)
            continue;

        bool loop = false;
        (void) json_get_bool(doc, j_path, str_lit("loop"), &loop);
        if (loop && pts.len > 2 && pt_dist2(pts.v[0], pts.v[pts.len - 1]) <= 1e-6)
            pts.len--;
        if (pts.len < 3) loop = false;

        locus_cleanup(map_path_free) struct map_path p = map_path_default();
        p.curve.closed = loop;
        double smooth = 0.0;
        if (json_get_f64(doc, j_path, str_lit("smoothness"), &smooth) && isfinite(smooth))
            p.curve.catmull_rom = (smooth > 0.0);

        io_dd_transform_pts(doc, j_path, "rotation", &pts, &p.curve);

        bool fade_in = false, fade_out = false, grow = false, shrink = false;
        (void) json_get_bool(doc, j_path, str_lit("fade_in"), &fade_in);
        (void) json_get_bool(doc, j_path, str_lit("fade_out"), &fade_out);
        (void) json_get_bool(doc, j_path, str_lit("grow"), &grow);
        (void) json_get_bool(doc, j_path, str_lit("shrink"), &shrink);
        p.style.ends.start.style = grow ? path_end_triangle
            : (fade_in ? path_end_fade : path_end_none);
        p.style.ends.end.style = shrink ? path_end_triangle
            : (fade_out ? path_end_fade : path_end_none);

        struct str tex = {0};
        if (json_get_str(doc, j_path, str_lit("texture"), &tex))
            io_dd_import_uri(tex, ctx->res, &p.style.asset);

        double width = 0.0;
        if (json_get_f64(doc, j_path, str_lit("width"), &width) && f64_is_pos(width)) {
            double s = (p.style.asset.h > 0)
                ? (width / (double) p.style.asset.h)
                : (width / (map_path_fallback_width * map_asset_ppc));
            p.style.scale = f64_is_pos(s) ? s : 1.0;
        }

        int64_t layer_z = 100;
        (void) json_get_i64(doc, j_path, str_lit("layer"), &layer_z);
        map_id lid = io_dd_find_layer_id(ctx, layer_z);
        if (map_path_valid(&p))
            (void) map_add_path(ctx->m, lid, &p);
    }
}

static void io_dd_import_patterns(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_pats = json_obj_get(doc, j_lvl, str_lit("patterns"));
    if (json_type(doc, j_pats) != json_arr) return;

    locus_cleanup(arr_cleanup) pt_arr pts = {0};
    json_foreach(doc, j_pats, j_pat) {
        struct str pts_s = {0};
        if (!json_get_str(doc, j_pat, str_lit("points"), &pts_s) ||
            !io_dd_parse_vec2_arr(pts_s, &pts) || pts.len < 3)
            continue;

        if (pts.len > 3 && pt_dist2(pts.v[0], pts.v[pts.len - 1]) <= 1e-6)
            pts.len--;
        if (pts.len < 3) continue;

        locus_cleanup(map_curve_free) struct map_curve ring = { .closed = true };
        io_dd_transform_pts(doc, j_pat, "shape_rotation", &pts, &ring);
        if (!map_curve_valid(&ring)) continue;

        locus_cleanup(map_area_free) struct map_area area = map_area_default();
        if (map_area_add_ring(&area, &ring) == map_area_ring_nil) continue;

        locus_cleanup(map_area_op_free) struct map_area_op op =
            map_area_op_default(map_area_op_floor);
        struct str tex = {0};
        if (json_get_str(doc, j_pat, str_lit("texture"), &tex))
            io_dd_import_uri(tex, ctx->res, &op.floor.asset);

        op.floor.tint = io_dd_get_argb(doc, j_pat, str_lit("color"), rgba_white());
        double trot = 0.0;
        if (json_get_f64(doc, j_pat, str_lit("rotation"), &trot) && isfinite(trot))
            op.floor.rotation = trot;

        bool outline = false;
        (void) json_get_bool(doc, j_pat, str_lit("outline"), &outline);
        op.floor.border.enabled = outline;

        int64_t layer_z = 100;
        (void) json_get_i64(doc, j_pat, str_lit("layer"), &layer_z);
        op.layer_id = io_dd_find_layer_id(ctx, layer_z);

        arr_push(&area.ops, op);
        op = (struct map_area_op) {0};

        if (map_area_valid(&area))
            (void) map_add_area(ctx->m, ctx->lvl->id, &area);
    }
}

static bool io_dd_is_stock_light_tex(struct str tex)
{
    return str_eq_ci(tex, str_lit("res://textures/lights/point.png")) ||
           str_eq_ci(tex, str_lit("res://textures/lights/soft.png")) ||
           str_eq_ci(tex, str_lit("res://textures/lights/fragments.png")) ||
           str_ends_with_ci(tex, str_lit("/point.png")) ||
           str_ends_with_ci(tex, str_lit("/soft.png")) ||
           str_ends_with_ci(tex, str_lit("/fragments.png"));
}

static void io_dd_import_lights(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_lights = json_obj_get(doc, j_lvl, str_lit("lights"));
    if (json_type(doc, j_lights) != json_arr) return;

    json_foreach(doc, j_lights, j_light) {
        struct str pos_s = {0};
        struct pt pos_px = {0};
        if (!json_get_str(doc, j_light, str_lit("position"), &pos_s) ||
            !io_dd_parse_vec2(pos_s, &pos_px))
            continue;

        locus_cleanup(map_light_free) struct map_light l =
            map_light_default(map_light_point);
        l.pos = pt_scale(pos_px, 1.0 / map_asset_ppc);
        l.z = 2.5f;
        l.falloff = map_light_falloff_smooth;

        double rot = 0.0;
        if (json_get_f64(doc, j_light, str_lit("rotation"), &rot) && isfinite(rot)) {
            double norm = fmod(rot, 2.0 * f64_pi);
            if (isfinite(norm)) l.angle = (float) norm;
        }

        struct str tex = {0};
        if (json_get_str(doc, j_light, str_lit("texture"), &tex) &&
            !str_empty(tex) && !io_dd_is_stock_light_tex(tex))
        {
            io_dd_import_uri(tex, ctx->res, &l.cookie);
        }

        double range = 0.0;
        if (json_get_f64(doc, j_light, str_lit("range"), &range) && isfinite(range)) {
            l.radius.outer = (float) locus_bound(
                    range, (double) map_light_min_radius, (double) map_light_max_radius);
        }
        l.radius.core = l.radius.outer * 0.25f;

        l.color.center = io_dd_get_argb(doc, j_light, str_lit("color"), rgba_white());

        double inten = 1.0;
        if (json_get_f64(doc, j_light, str_lit("intensity"), &inten) && isfinite(inten)) {
            double scaled = inten * io_dd_light_gain(l.color.center);
            l.intensity = (float) locus_bound(
                    scaled, 0.0, (double) map_light_max_intensity);
        }

        bool shadows = true;
        if (json_get_bool(doc, j_light, str_lit("shadows"), &shadows) && !shadows &&
            ctx->rep)
        {
            io_report_warn(ctx->rep, io_warn_unsupported_feature, 1,
                    str_lit("Dungeondraft non-shadow light imported as shadow-casting"));
        }

        if (map_light_valid(&l))
            (void) map_add_light(ctx->m, ctx->lvl->id, &l);
    }
}

static void io_dd_import_texts(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_texts = json_obj_get(doc, j_lvl, str_lit("texts"));
    if (json_type(doc, j_texts) != json_arr) return;

    json_foreach(doc, j_texts, j_text) {
        struct str pos_s = {0};
        struct pt pos_px = {0};
        if (!json_get_str(doc, j_text, str_lit("position"), &pos_s) ||
            !io_dd_parse_vec2(pos_s, &pos_px))
            continue;

        locus_cleanup(map_text_free) struct map_text t = map_text_default();
        t.pos = pt_scale(pos_px, 1.0 / map_asset_ppc);
        t.halo.enabled = false;

        struct str txt = {0};
        if (json_get_str(doc, j_text, str_lit("text"), &txt)) {
            for (size_t i = 0; i < txt.len && t.text.len < map_text_max_bytes; ++i) {
                if (txt.str[i] != '\0') strbuf_push(&t.text, txt.str[i]);
            }
            struct str clamped = str_utf8_trunc(strbuf_str(&t.text), map_text_max_bytes);
            strbuf_trunc(&t.text, clamped.len);
        }

        struct str fname = {0};
        if (json_get_str(doc, j_text, str_lit("font_name"), &fname))
            io_dd_sanitize_name(fname, "IBM Plex Sans", &t.font.family);

        double fsize = 32.0;
        if (json_get_f64(doc, j_text, str_lit("font_size"), &fsize) && isfinite(fsize)) {
            t.font.size = locus_bound(
                    fsize / 64.0, map_text_min_size, map_text_max_size);
        }

        t.color = io_dd_get_argb(doc, j_text, str_lit("font_color"), t.color);

        int64_t bshape = 0;
        (void) json_get_i64(doc, j_text, str_lit("box_shape"), &bshape);
        t.box.enabled = (bshape != 0);
        t.box.radius = (bshape == 2) ? 0.45 : 0.0;
        t.box.fill = io_dd_get_argb(
                doc, j_text, str_lit("box_background_color"), t.box.fill);
        t.box.border = io_dd_get_argb(
                doc, j_text, str_lit("box_border_color"), t.box.border);

        double bw = 0.0;
        if (json_get_f64(doc, j_text, str_lit("box_border_width"), &bw) &&
            isfinite(bw) && bw >= 0.0)
        {
            t.box.border_w = locus_bound(bw / 64.0, 0.0, 1024.0);
        }

        if (map_text_valid(&t))
            (void) map_add_text(ctx->m, ctx->labels_layer_id, &t);
    }
}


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
