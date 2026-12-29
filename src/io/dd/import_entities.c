/* import_entities.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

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

static bool io_dd_read_points(
        const struct json_doc *doc, json_node_t node, struct str key,
        pt_arr *out_pts, bool *opt_out_loop)
{
    struct str pts_s = {0};
    size_t min_pts = opt_out_loop ? 2 : 3;
    if (!json_get_str(doc, node, key, &pts_s) ||
        !io_dd_parse_vec2_arr(pts_s, out_pts) || out_pts->len < min_pts)
    {
        return false;
    }

    bool loop = true;
    if (opt_out_loop) {
        loop = false;
        (void) json_get_bool(doc, node, str_lit("loop"), &loop);
    }
    if (loop && out_pts->len > min_pts &&
        pt_dist2(out_pts->v[0], out_pts->v[out_pts->len - 1]) <= 1e-6)
    {
        out_pts->len--;
    }
    if (opt_out_loop) {
        if (out_pts->len < 3) loop = false;
        *opt_out_loop = loop;
    }
    return out_pts->len >= min_pts;
}

static bool io_dd_read_pos(
        const struct json_doc *doc, json_node_t node, struct pt *out_pos)
{
    struct str pos_s = {0};
    struct pt pos_px = {0};
    if (!json_get_str(doc, node, str_lit("position"), &pos_s) ||
        !io_dd_parse_vec2(pos_s, &pos_px))
    {
        return false;
    }
    *out_pos = pt_scale(pos_px, 1.0 / map_asset_ppc);
    return true;
}

static void io_dd_import_walls(struct io_dd_import_ctx *ctx, json_node_t j_lvl)
{
    const struct json_doc *doc = ctx->doc;
    json_node_t j_walls = json_obj_get(doc, j_lvl, str_lit("walls"));
    if (json_type(doc, j_walls) != json_arr) return;

    locus_cleanup(arr_cleanup) pt_arr pts = {0};
    json_foreach(doc, j_walls, j_wall) {
        bool loop = false;
        if (!io_dd_read_points(doc, j_wall, str_lit("points"), &pts, &loop))
            continue;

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

        struct pt pos = {0};
        if (!io_dd_read_pos(doc, j_ptl, &pos)) continue;

        locus_cleanup(map_portal_free) struct map_portal p = map_portal_default();
        io_dd_parse_portal_common(ctx, j_ptl, &p);
        p.pos = pos;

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
        struct pt pos = {0};
        if (!io_dd_read_pos(doc, j_obj, &pos)) continue;

        locus_cleanup(map_object_free) struct map_object o = map_object_default();
        o.pos = pos;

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

