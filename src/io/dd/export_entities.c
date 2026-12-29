/* export_entities.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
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


// -----------------------------------------------------------------------------
// entities & area bakes
// -----------------------------------------------------------------------------

static void io_dd_w_portal_obj(
        struct io_dd_export_ctx *ctx, const struct map_portal *ptl,
        struct pt pos, double angle,
        uint32_t pt_ix, struct str wall_node_id, double wdist)
{
    struct pt pos_px = {0};
    double radius_px = 0.0;
    if (!io_dd_scale_pt(ctx, pos, &pos_px) ||
        !io_dd_scale_px(ctx, 0.5 * map_portal_width(ptl), &radius_px))
    {
        return;
    }

    struct json_writer *w = &ctx->w;
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    locus_cleanup(strbuf_free) struct strbuf nid = {0};
    io_dd_prep_uri(ctx, strbuf_str(&ptl->asset.uri), &uri);
    io_dd_next_id(ctx, &nid);

    json_w_obj_open(w);
    io_dd_w_vec2(w, "position", pos_px);
    json_w_field_f64(w, "rotation", angle);
    io_dd_w_vec2(w, "scale", make_pt(1.0, 1.0));
    io_dd_w_vec2(w, "direction", make_pt(cos(angle), sin(angle)));
    json_w_field_str(w, "texture", strbuf_str(&uri));
    json_w_field_f64(w, "radius", radius_px);
    json_w_field_u64(w, "point_index", pt_ix);
    json_w_field_str(w, "wall_id", wall_node_id);
    json_w_field_f64(w, "wall_distance", wdist);
    json_w_field_bool(w, "closed", ptl->light.state != map_portal_open);
    json_w_field_str(w, "node_id", strbuf_str(&nid));
    json_w_obj_close(w);
}

static void io_dd_w_wall_portal(
        struct io_dd_export_ctx *ctx, const struct map_portal *ptl,
        const struct map_wall *host, const struct map_curve_flat *flat,
        struct str wall_node_id)
{
    struct map_portal_pose pose = {0};
    if (!map_portal_pose_eval(ptl, host, flat, &pose)) return;

    uint32_t pt_ix = ptl->host.seg.ix;
    double wdist = (double) ptl->host.seg.ix + ptl->host.seg.t;
    double s = 0.0;
    if (flat && flat->edge.seg.len > 0 &&
        map_curve_seg_to_arc(flat, ptl->host.seg.ix, ptl->host.seg.t, &s))
    {
        for (size_t e = 0; e < flat->edge.seg.len; ++e) {
            double s0 = flat->arc_s.v[e];
            double s1 = flat->arc_s.v[e + 1U];
            if (s <= s1 || e + 1U == flat->edge.seg.len) {
                double span = s1 - s0;
                double t = (span > 1e-12) ? locus_bound((s - s0) / span, 0.0, 1.0) : 0.0;
                pt_ix = (uint32_t) e;
                wdist = (double) e + t;
                break;
            }
        }
    }

    io_dd_w_portal_obj(
            ctx, ptl, pose.base_center, pose.angle, pt_ix, wall_node_id, wdist);
}

static void io_dd_w_one_wall(
        struct io_dd_export_ctx *ctx, const struct map_wall *wall,
        const struct map_portal *const *ptls, size_t ptls_len)
{
    if (!ctx->ok) return;
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(&wall->curve, 0.0, &flat) ||
        flat.pts.len < 2)
        return;

    locus_cleanup(arr_cleanup) pt_arr px_pts = {0};
    arr_reserve(&px_pts, flat.pts.len);
    for (size_t i = 0; i < flat.pts.len; ++i) {
        struct pt px = {0};
        if (!io_dd_scale_pt(ctx, flat.pts.v[i], &px)) return;
        arr_push(&px_pts, px);
    }

    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    locus_cleanup(strbuf_free) struct strbuf nid = {0};
    io_dd_prep_uri(ctx, strbuf_str(&wall->style.asset.uri), &uri);
    io_dd_next_id(ctx, &nid);

    int64_t joint = (wall->style.join == path_join_bevel) ? 1
        : (wall->style.join == path_join_round ? 2 : 0);

    struct json_writer *w = &ctx->w;
    json_w_obj_open(w);
    io_dd_w_vec2_arr(w, "points", px_pts.v, px_pts.len);
    json_w_field_str(w, "texture", strbuf_str(&uri));
    io_dd_w_argb(w, "color", wall->style.tint);
    json_w_field_bool(w, "loop", wall->curve.closed);
    json_w_field_i64(w, "type", 1);
    json_w_field_i64(w, "joint", joint);
    json_w_field_bool(w, "normalize_uv", true);
    json_w_field_bool(w, "shadow", wall->style.light.mode != map_wall_light_none);
    json_w_field_str(w, "node_id", strbuf_str(&nid));

    json_w_field_arr_open(w, "portals");
    for (size_t i = 0; i < ptls_len && ctx->ok; ++i)
        io_dd_w_wall_portal(ctx, ptls[i], wall, &flat, strbuf_str(&nid));
    if (!ctx->ok) return;
    json_w_arr_close(w);
    json_w_obj_close(w);
}

static void io_dd_w_baked_wall(
        struct io_dd_export_ctx *ctx,
        const struct map_area_bake_wall_result *baked, size_t wi)
{
    locus_cleanup(arr_cleanup) map_portal_ref_arr w_ptls = {0};
    for (size_t pi = 0; pi < baked->portals.len; ++pi) {
        if (baked->portals.v[pi].wall_ix != wi) continue;
        const struct map_portal *p = map_portal_get_c(
                ctx->m, baked->portals.v[pi].portal_id);
        if (p) arr_push(&w_ptls, p);
    }
    io_dd_w_one_wall(ctx, &baked->walls.v[wi], w_ptls.v, w_ptls.len);
}

static void io_dd_w_area_walls(
        struct io_dd_export_ctx *ctx, const struct map_area *area,
        const map_portal_ref_arr *hosted)
{
    for (size_t oi = 0; oi < area->ops.len && ctx->ok; ++oi) {
        const struct map_area_op *op = &area->ops.v[oi];
        if (op->kind != map_area_op_wall) continue;

        locus_cleanup(map_area_bake_wall_result_free)
        struct map_area_bake_wall_result baked = {0};
        if (!map_area_bake_wall(area, op, hosted->v, hosted->len, &baked))
            continue;

        for (size_t wi = 0; wi < baked.walls.len && ctx->ok; ++wi)
            io_dd_w_baked_wall(ctx, &baked, wi);
    }
}

static void io_dd_w_walls(struct io_dd_export_ctx *ctx, const struct map_level *lvl)
{
    if (!ctx->ok) return;
    json_w_field_arr_open(&ctx->w, "walls");
    locus_cleanup(arr_cleanup) map_portal_ref_arr hosted = {0};

    for (size_t i = 0; i < lvl->walls.len && ctx->ok; ++i) {
        const struct map_wall *wall = &lvl->walls.v[i];
        map_wall_portals_collect(ctx->m, wall->id, &hosted);
        io_dd_w_one_wall(ctx, wall, hosted.v, hosted.len);
    }

    for (size_t ai = 0; ai < lvl->areas.len && ctx->ok; ++ai) {
        const struct map_area *area = &lvl->areas.v[ai];
        map_area_portals_collect(ctx->m, area->id, &hosted);
        io_dd_w_area_walls(ctx, area, &hosted);
    }
    if (ctx->ok) json_w_arr_close(&ctx->w);
}

static void io_dd_w_portals(struct io_dd_export_ctx *ctx, const struct map_level *lvl)
{
    if (!ctx->ok) return;
    struct json_writer *w = &ctx->w;
    json_w_field_arr_open(w, "portals");
    for (size_t i = 0; i < lvl->portals.len && ctx->ok; ++i) {
        const struct map_portal *ptl = &lvl->portals.v[i];
        if (ptl->host.id != map_id_nil) continue;
        io_dd_w_portal_obj(
                ctx, ptl, ptl->pos, ptl->angle, 0U, str_lit("ffffffff"), 0.0);
    }
    if (ctx->ok) json_w_arr_close(w);
}

static bool io_dd_curve_has_handles(const struct map_curve *c)
{
    size_t seg_count = map_curve_seg_count(c);
    for (size_t i = 0; i < c->pts.len; ++i) {
        if (c->pts.v[i].fillet > 0.0) return true;
    }
    for (size_t i = 0; i < seg_count; ++i) {
        if (c->segs.v[i].kind != map_seg_line) return true;
    }
    return false;
}

static void io_dd_w_one_path(
        struct io_dd_export_ctx *ctx, const struct map_level *lvl,
        const struct map_path *p)
{
    if (!ctx->ok) return;
    locus_cleanup(arr_cleanup) pt_arr world_pts = {0};
    bool smooth = p->curve.catmull_rom;
    if (io_dd_curve_has_handles(&p->curve)) {
        locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
        if (!map_curve_flatten(&p->curve, 0.0, &flat) ||
            flat.pts.len < 2)
            return;
        arr_append(&world_pts, flat.pts.v, flat.pts.len);
        smooth = false;
    }
    else {
        if (p->curve.pts.len < 2) return;
        arr_reserve(&world_pts, p->curve.pts.len);
        for (size_t i = 0; i < p->curve.pts.len; ++i)
            arr_push(&world_pts, p->curve.pts.v[i].pos);
    }

    struct pt origin_px = {0};
    double width_px = 0.0;
    if (!io_dd_scale_pt(ctx, world_pts.v[0], &origin_px) ||
        !io_dd_scale_px(ctx, map_path_width(p), &width_px))
    {
        return;
    }

    locus_cleanup(arr_cleanup) pt_arr scaled_pts = {0};
    arr_reserve(&scaled_pts, world_pts.len);
    bool rel_ok = true;
    for (size_t i = 0; i < world_pts.len; ++i) {
        struct pt px = {0};
        if (!io_dd_scale_pt(ctx, world_pts.v[i], &px)) return;
        arr_push(&scaled_pts, px);
        if (rel_ok && !pt_finite(pt_sub(px, origin_px))) rel_ok = false;
    }

    // If subtracting origin_px overflows (e.g. points spanning ±1e308 px),
    // keep position at (0, 0) and emit unshifted absolute pixel coordinates.
    if (!rel_ok) origin_px = make_pt(0.0, 0.0);
    else {
        for (size_t i = 0; i < scaled_pts.len; ++i)
            scaled_pts.v[i] = pt_sub(scaled_pts.v[i], origin_px);
    }

    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    locus_cleanup(strbuf_free) struct strbuf nid = {0};
    io_dd_prep_uri(ctx, strbuf_str(&p->style.asset.uri), &uri);
    io_dd_next_id(ctx, &nid);

    struct json_writer *w = &ctx->w;
    json_w_obj_open(w);
    io_dd_w_vec2(w, "position", origin_px);
    json_w_field_f64(w, "rotation", 0.0);
    io_dd_w_vec2(w, "scale", make_pt(1.0, 1.0));
    io_dd_w_vec2_arr(w, "edit_points", scaled_pts.v, scaled_pts.len);
    json_w_field_f64(w, "smoothness", smooth ? 1.0 : 0.0);
    json_w_field_str(w, "texture", strbuf_str(&uri));
    json_w_field_f64(w, "width", width_px);
    json_w_field_i64(w, "layer", io_dd_export_layer_z(lvl, p->layer_id));
    json_w_field_bool(w, "fade_in", p->style.ends.start.style == path_end_fade);
    json_w_field_bool(w, "fade_out", p->style.ends.end.style == path_end_fade);
    json_w_field_bool(w, "grow", p->style.ends.start.style == path_end_triangle);
    json_w_field_bool(w, "shrink", p->style.ends.end.style == path_end_triangle);
    json_w_field_bool(w, "block_light", false);
    json_w_field_bool(w, "loop", p->curve.closed);
    json_w_field_str(w, "node_id", strbuf_str(&nid));
    json_w_obj_close(w);
}

static void io_dd_w_paths(struct io_dd_export_ctx *ctx, const struct map_level *lvl)
{
    if (!ctx->ok) return;
    json_w_field_arr_open(&ctx->w, "paths");
    for (size_t i = 0; i < lvl->paths.len && ctx->ok; ++i)
        io_dd_w_one_path(ctx, lvl, &lvl->paths.v[i]);

    for (size_t ai = 0; ai < lvl->areas.len && ctx->ok; ++ai) {
        const struct map_area *area = &lvl->areas.v[ai];
        for (size_t oi = 0; oi < area->ops.len && ctx->ok; ++oi) {
            const struct map_area_op *op = &area->ops.v[oi];
            if (op->kind != map_area_op_path) continue;
            locus_cleanup(arr_cleanup) map_path_arr baked = {0};
            if (!map_area_bake_path(area, op, &baked)) continue;
            for (size_t pi = 0; pi < baked.len; ++pi) {
                if (ctx->ok) io_dd_w_one_path(ctx, lvl, &baked.v[pi]);
                map_path_free(&baked.v[pi]);
            }
        }
    }
    if (ctx->ok) json_w_arr_close(&ctx->w);
}

static void io_dd_w_one_object(
        struct io_dd_export_ctx *ctx, const struct map_level *lvl,
        const struct map_object *o)
{
    if (!ctx->ok) return;
    struct pt pos_px = {0};
    if (!io_dd_scale_pt(ctx, o->pos, &pos_px)) return;

    struct json_writer *w = &ctx->w;
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    locus_cleanup(strbuf_free) struct strbuf nid = {0};
    io_dd_prep_uri(ctx, strbuf_str(&o->asset.uri), &uri);
    io_dd_next_id(ctx, &nid);

    double sx = o->scale;
    double sy = o->flip.y ? -o->scale : o->scale;

    json_w_obj_open(w);
    io_dd_w_vec2(w, "position", pos_px);
    json_w_field_f64(w, "rotation", o->angle);
    io_dd_w_vec2(w, "scale", make_pt(sx, sy));
    json_w_field_bool(w, "mirror", o->flip.x);
    json_w_field_str(w, "texture", strbuf_str(&uri));
    if (o->custom_color.a > 0)
        io_dd_w_argb(w, "custom_color", o->custom_color);
    json_w_field_i64(w, "layer", io_dd_export_layer_z(lvl, o->layer_id));
    json_w_field_bool(w, "shadow", true);
    json_w_field_bool(w, "block_light", false);
    json_w_field_str(w, "node_id", strbuf_str(&nid));
    json_w_obj_close(w);
}

static void io_dd_w_objects(struct io_dd_export_ctx *ctx, const struct map_level *lvl)
{
    if (!ctx->ok) return;
    json_w_field_arr_open(&ctx->w, "objects");
    for (size_t i = 0; i < lvl->objects.len && ctx->ok; ++i)
        io_dd_w_one_object(ctx, lvl, &lvl->objects.v[i]);

    for (size_t ai = 0; ai < lvl->areas.len && ctx->ok; ++ai) {
        const struct map_area *area = &lvl->areas.v[ai];
        bool geom_ready = false;
        locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};

        for (size_t oi = 0; oi < area->ops.len && ctx->ok; ++oi) {
            const struct map_area_op *op = &area->ops.v[oi];
            if (op->kind != map_area_op_scatter) continue;
            if (!geom_ready) {
                if (!map_area_eval_geom(area, 0.0, &geom)) break;
                geom_ready = true;
            }

            locus_cleanup(arr_cleanup) map_object_arr baked = {0};
            if (!map_area_bake_scatter(area, &geom, op, &baked)) continue;
            for (size_t bi = 0; bi < baked.len; ++bi) {
                if (ctx->ok) io_dd_w_one_object(ctx, lvl, &baked.v[bi]);
                map_object_free(&baked.v[bi]);
            }
        }
    }
    if (ctx->ok) json_w_arr_close(&ctx->w);
}

