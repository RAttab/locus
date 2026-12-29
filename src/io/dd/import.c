/* import.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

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
        bool loop = false;
        if (!io_dd_read_points(doc, j_path, str_lit("edit_points"), &pts, &loop))
            continue;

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
        if (!io_dd_read_points(doc, j_pat, str_lit("points"), &pts, nullptr))
            continue;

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
        struct pt pos = {0};
        if (!io_dd_read_pos(doc, j_light, &pos)) continue;

        locus_cleanup(map_light_free) struct map_light l =
            map_light_default(map_light_point);
        l.pos = pos;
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
        struct pt pos = {0};
        if (!io_dd_read_pos(doc, j_text, &pos)) continue;

        locus_cleanup(map_text_free) struct map_text t = map_text_default();
        t.pos = pos;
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

