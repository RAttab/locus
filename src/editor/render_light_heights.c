/* render_light_heights.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Shadow caster height hashing, async asset tracking, and shared height-map
// rasterization for both untiled offscreen export and tiled light cache baking.


// -----------------------------------------------------------------------------
// height asset hashing & async readiness
// -----------------------------------------------------------------------------

static void editor_light_hash_height_ref(
        struct assets_db *db, map_id id, const struct map_asset_ref *ref,
        uint64_t *hash, bool *pending)
{
    if (!db || !ref || strbuf_empty(&ref->uri)) return;
    asset_id aid = editor_ref_aid(ref);
    if (!aid) return;

    struct assets_tex tex = assets_db_tex_get(db, aid);
    if (tex.pending) *pending = true;
    *hash = hash_value(*hash, id);
    *hash = hash_value(*hash, aid);
    *hash = hash_value(*hash, tex.tex);
    *hash = hash_value(*hash, tex.uv);
}

static void editor_light_hash_height_area_op(
        struct assets_db *db, const struct map_area_op *op, bool allow_pick,
        uint64_t *hash, bool *pending)
{
    if (op->kind == map_area_op_floor) {
        locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_a = {0};
        locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_b = {0};
        bool picked = allow_pick && session_pick_area_op_asset(op->id, &pick_a, &pick_b);
        editor_light_hash_height_ref(
                db, op->id, picked ? &pick_a : &op->floor.asset, hash, pending);
        if (op->floor.border.enabled) {
            editor_light_hash_height_ref(
                    db, op->id, picked ? &pick_b : &op->floor.border.asset, hash, pending);
        }
    }
    else if (op->kind == map_area_op_path) {
        locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_a = {0};
        bool picked = allow_pick && session_pick_area_op_asset(op->id, &pick_a, nullptr);
        editor_light_hash_height_ref(
                db, op->id, picked ? &pick_a : &op->path.asset, hash, pending);
    }
    else if (op->kind == map_area_op_scatter) {
        const struct map_scatter_entry *pal = op->scatter.palette.v;
        size_t pal_len = op->scatter.palette.len;
        if (allow_pick &&
            session_picking_area_op(op->id) &&
            session_pick_kind() == session_pick_scatter_palette)
        {
            pal = session_pick_palette(&pal_len);
        }
        for (size_t i = 0; i < pal_len; ++i)
            editor_light_hash_height_ref(db, op->id, &pal[i].asset, hash, pending);
    }
}

static bool editor_light_layer_casts_height(
        const struct map *m, map_id layer_id)
{
    const struct map_layer *layer = map_layer_c(m, layer_id, nullptr);
    return layer && layer->visible && layer->printable && layer->shadow_h > 0.0;
}

static struct bbox editor_light_spatial_qbox(
        const struct map_level *lvl, struct bbox pad_bbox)
{
    if (!bbox_empty(pad_bbox)) return pad_bbox;
    return (lvl->spatial.root != bvh_nil)
        ? lvl->spatial.pool.v[lvl->spatial.root].box
        : bbox_nil();
}

struct editor_light_heights_hash_ctx
{
    struct assets_db *db;
    const struct map *m;
    bool allow_pick;
    uint64_t hash;
    bool any_pending;
};

static bool editor_light_heights_bvh_visit(
        bvh_node, struct bbox, uint64_t val, void *raw)
{
    struct editor_light_heights_hash_ctx *hc = raw;
    map_id id = (map_id) val;
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_object) {
        const struct map_object *obj = map_object_get_c(hc->m, id);
        if (!obj || !editor_light_layer_casts_height(hc->m, obj->layer_id)) return true;
        locus_cleanup(map_asset_ref_free) struct map_asset_ref pick = {0};
        const struct map_asset_ref *eff =
            (hc->allow_pick && session_pick_entity_asset(id, &pick)) ? &pick : &obj->asset;
        editor_light_hash_height_ref(hc->db, id, eff, &hc->hash, &hc->any_pending);
    }
    else if (kind == map_kind_path) {
        const struct map_path *path = map_path_get_c(hc->m, id);
        if (!path || !editor_light_layer_casts_height(hc->m, path->layer_id)) return true;
        locus_cleanup(map_asset_ref_free) struct map_asset_ref pick = {0};
        const struct map_asset_ref *eff =
            (hc->allow_pick && session_pick_entity_asset(id, &pick)) ? &pick : &path->style.asset;
        editor_light_hash_height_ref(hc->db, id, eff, &hc->hash, &hc->any_pending);
    }
    else if (kind == map_kind_area_op) {
        const struct map_area_op *op = map_area_op_get_c(hc->m, id, nullptr);
        if (!op || op->kind == map_area_op_wall ||
            !editor_light_layer_casts_height(hc->m, op->layer_id))
        {
            return true;
        }
        editor_light_hash_height_area_op(
                hc->db, op, hc->allow_pick, &hc->hash, &hc->any_pending);
    }
    return true;
}

static void editor_light_hash_height_brush(
        struct editor_light_heights_hash_ctx *hc, const struct map_brush *br)
{
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick = {0};
    const struct map_asset_ref *eff =
        (hc->allow_pick && session_pick_entity_asset(br->id, &pick)) ? &pick : &br->asset;
    editor_light_hash_height_ref(hc->db, br->id, eff, &hc->hash, &hc->any_pending);
    hc->hash = hash_value(hc->hash, br->id);
    hc->hash = hash_value(hc->hash, br->gen);
    hc->hash = hash_value(hc->hash, eff->asset_id);
    hc->hash = hash_value(hc->hash, br->origin);
    hc->hash = hash_value(hc->hash, br->scale);
    hc->hash = hash_value(hc->hash, br->angle);
    hc->hash = hash_value(hc->hash, br->tint);
}

bool editor_light_check_heights_tex(
        struct editor_light_rt *rt, const struct map *m,
        const struct map_level *lvl, struct bbox pad_bbox, bool allow_pick)
{
    if (!lvl->lighting.shadows.obj_shadows) return false;

    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_canvas_tex_gen(db) : 0U;
    uint64_t pick_gen = allow_pick ? session_pick_gen() : 0U;
    if (!rt->dirty.heights && !rt->last.heights.pending &&
        tex_gen == rt->last.heights.tex_gen &&
        pick_gen == rt->last.heights.pick_gen)
    {
        return false;
    }

    struct editor_light_heights_hash_ctx hc = {
        .db = db,
        .m = m,
        .allow_pick = allow_pick,
        .hash = hash_init(),
    };

    struct bbox qbox = editor_light_spatial_qbox(lvl, pad_bbox);
    if (!bbox_empty(qbox))
        (void) bvh_query_bbox(&lvl->spatial, qbox, editor_light_heights_bvh_visit, &hc);

    for (size_t i = 0; i < lvl->brushes.len; ++i) {
        const struct map_brush *br = &lvl->brushes.v[i];
        if (!br->chunks.len || !editor_light_layer_casts_height(m, br->layer_id))
            continue;
        if (!editor_brush_has_chunk_in_bbox(br, pad_bbox)) continue;
        editor_light_hash_height_brush(&hc, br);
    }

    bool changed = (hc.hash != rt->last.heights.tex_hash) ||
                   (rt->last.heights.pending && !hc.any_pending);
    if (changed) rt->dirty.heights = true;
    rt->last.heights.tex_gen = db ? assets_db_canvas_tex_gen(db) : 0U;
    rt->last.heights.pick_gen = pick_gen;
    rt->last.heights.tex_hash = hc.hash;
    rt->last.heights.pending = hc.any_pending;
    if (hc.any_pending) engine_redraw();
    return changed;
}


// -----------------------------------------------------------------------------
// shared height rasterization
// -----------------------------------------------------------------------------

struct editor_light_caster_probe
{
    const struct map *m;
    map_id layer_id;
    bool found;
};

static bool editor_light_caster_visit(
        bvh_node, struct bbox, uint64_t val, void *raw)
{
    struct editor_light_caster_probe *p = raw;
    map_id id = (map_id) val;
    enum map_kind kind = map_id_kind(id);

    if (kind == map_kind_object) {
        const struct map_object *obj = map_object_get_c(p->m, id);
        if (obj && obj->layer_id == p->layer_id) { p->found = true; return false; }
    }
    else if (kind == map_kind_path) {
        const struct map_path *path = map_path_get_c(p->m, id);
        if (path && path->layer_id == p->layer_id) { p->found = true; return false; }
    }
    else if (kind == map_kind_area_op) {
        const struct map_area_op *op = map_area_op_get_c(p->m, id, nullptr);
        if (op && op->kind != map_area_op_wall && op->layer_id == p->layer_id) {
            p->found = true;
            return false;
        }
    }
    return true;
}

bool editor_light_layer_has_casters(
        const struct map *m, const struct map_level *lvl,
        const struct map_layer *layer, struct bbox pad_bbox)
{
    if (!m || !lvl || !layer) return false;
    for (size_t i = 0; i < lvl->brushes.len; ++i) {
        const struct map_brush *br = &lvl->brushes.v[i];
        if (br->layer_id == layer->id && editor_brush_has_chunk_in_bbox(br, pad_bbox))
            return true;
    }

    struct bbox qbox = editor_light_spatial_qbox(lvl, pad_bbox);
    if (bbox_empty(qbox)) return false;

    struct editor_light_caster_probe probe = {
        .m = m,
        .layer_id = layer->id,
    };
    (void) bvh_query_bbox(&lvl->spatial, qbox, editor_light_caster_visit, &probe);
    return probe.found;
}

static bool editor_light_ensure_scratch_rt(
        struct render_target **target, struct dim h_vp, bool grow_only)
{
    if (!*target) {
        *target = render_target_alloc((struct render_target_opts) {
            .viewport = h_vp,
            .area = make_rect(0, 0, h_vp.w, h_vp.h),
            .scale = { 1.0f, 1.0f },
            .fmt = render_target_fmt_rgba8,
            .vram_cat = engine_vram_lighting_rts,
        });
        return *target != nullptr;
    }

    struct dim cur = render_target_viewport(*target);
    if (grow_only ? (cur.w < h_vp.w || cur.h < h_vp.h) : (cur.w != h_vp.w || cur.h != h_vp.h)) {
        struct dim next = grow_only
            ? make_dim(locus_max(cur.w, h_vp.w), locus_max(cur.h, h_vp.h))
            : h_vp;
        render_target_resize(*target, next, make_rect(0, 0, next.w, next.h));
    }
    return true;
}

struct editor_light_stamp_args
{
    struct editor *ed;
    struct editor_light_rt *rt;
    const struct map *m;
    const struct map_level *lvl;
    struct render_light *dst_rl;
    struct dim h_vp;
    struct render_proj pad_area;
    bool grow_only;
};

static void editor_light_stamp_single_layer(
        const struct editor_light_stamp_args *sa,
        const struct map_layer *layer,
        struct render_proj dst_area,
        struct bbox pad_bbox)
{
    struct dim cur_vp = render_target_viewport(sa->rt->h_scratch);
    struct rect cur_rect = make_rect(0, 0, cur_vp.w, cur_vp.h);
    struct rect h_rect = make_rect(0, 0, sa->h_vp.w, sa->h_vp.h);
    double h_ppc = (double) sa->h_vp.w / sa->pad_area.w;

    render_target_begin(sa->rt->h_scratch, rgba_nil());
    {
        render_layer hl = render_layer_push(2);
        render_clip_push(h_rect);
        struct editor_render_ctx hctx = {
            .ed = sa->ed,
            .m = sa->m,
            .lvl = sa->lvl,
            .area = cur_rect,
            .vis = { .frame = h_rect, .world = pad_bbox },
            .world_proj = dst_area,
            .ppc = h_ppc,
            .tol = editor_curve_canvas_tol,
            .pass = editor_ent_heights_only,
            .only_layer_id = layer->id,
            .layers = { .base = hl, .hi = hl, .ov = hl },
            .use_proj_px = true,
        };
        editor_render_entities(&hctx);
        render_clip_pop();
        render_layer_pop();
    }
    render_target_end();

    if (sa->lvl->lighting.shadows.smooth_obj_edges && sa->rt->h_blur) {
        float blur_r = (float) locus_bound(0.025 * h_ppc, 1.5, 8.0);
        render_target_blur(sa->rt->h_scratch, sa->rt->h_scratch, sa->rt->h_blur, blur_r);
    }
    render_light_obj_layer(sa->dst_rl, sa->rt->h_scratch, dst_area, (float) layer->shadow_h, 1.0f);
}

static void editor_light_stamp_layers(const struct editor_light_stamp_args *sa)
{
    if (sa->h_vp.w <= 0 || sa->h_vp.h <= 0 ||
        !f64_is_pos(sa->pad_area.w) || !f64_is_pos(sa->pad_area.h))
        return;

    struct bbox pad_bbox = make_bbox(
            sa->pad_area.x, sa->pad_area.y,
            sa->pad_area.x + sa->pad_area.w, sa->pad_area.y + sa->pad_area.h);
    bool any_layer = false;
    for (size_t li = 0; li < sa->lvl->layers.len; ++li) {
        const struct map_layer *layer = &sa->lvl->layers.v[li];
        if (layer->visible && layer->printable && layer->shadow_h > 0.0 &&
            editor_light_layer_has_casters(sa->m, sa->lvl, layer, pad_bbox))
        {
            any_layer = true;
            break;
        }
    }
    if (!any_layer) return;

    bool smooth = sa->lvl->lighting.shadows.smooth_obj_edges;
    if (!smooth && sa->rt->h_blur) {
        render_target_free(sa->rt->h_blur);
        sa->rt->h_blur = nullptr;
    }
    if (!editor_light_ensure_scratch_rt(&sa->rt->h_scratch, sa->h_vp, sa->grow_only)) return;
    if (smooth && !editor_light_ensure_scratch_rt(&sa->rt->h_blur, sa->h_vp, sa->grow_only)) return;

    struct dim cur_vp = render_target_viewport(sa->rt->h_scratch);
    struct render_proj dst_area = (cur_vp.w == sa->h_vp.w && cur_vp.h == sa->h_vp.h)
        ? sa->pad_area
        : make_render_proj(
                sa->pad_area.x, sa->pad_area.y,
                sa->pad_area.w * ((double) cur_vp.w / (double) sa->h_vp.w),
                sa->pad_area.h * ((double) cur_vp.h / (double) sa->h_vp.h));

    for (size_t li = 0; li < sa->lvl->layers.len; ++li) {
        const struct map_layer *layer = &sa->lvl->layers.v[li];
        if (!layer->visible || !layer->printable || !(layer->shadow_h > 0.0)) continue;
        if (!editor_light_layer_has_casters(sa->m, sa->lvl, layer, pad_bbox)) continue;
        editor_light_stamp_single_layer(sa, layer, dst_area, pad_bbox);
    }
}

static void editor_light_sync_heights(
        struct editor *ed, struct editor_light_rt *rt,
        const struct map *m, const struct map_level *lvl)
{
    engine_perf_scope(engine_perf_stage_light_heights, true);
    engine_perf_count_light_domain(engine_perf_light_heights);

    render_light_objs_clear(rt->rl);
    if (lvl->lighting.shadows.obj_shadows) {
        editor_light_stamp_layers(&(struct editor_light_stamp_args) {
            .ed = ed,
            .rt = rt,
            .m = m,
            .lvl = lvl,
            .dst_rl = rt->rl,
            .h_vp = render_light_height_viewport(rt->rl),
            .pad_area = render_light_pad_area(rt->rl),
            .grow_only = false,
        });
    }
    rt->dirty.heights = false;
}


// -----------------------------------------------------------------------------
// roof mask rasterization
// -----------------------------------------------------------------------------

typedef arr(struct poly) editor_poly_arr;

static void editor_poly_arr_free(editor_poly_arr *a)
{
    for (size_t i = 0; i < a->len; ++i) poly_free(&a->v[i]);
    arr_free(a);
}

static struct render_proj editor_light_roof_area(struct bbox bb)
{
    constexpr double roof_pad = 0.5;
    return make_render_proj(
            bb.x0 - roof_pad, bb.y0 - roof_pad,
            (bb.x1 - bb.x0) + 2.0 * roof_pad,
            (bb.y1 - bb.y0) + 2.0 * roof_pad);
}

static struct dim editor_light_roof_vp(struct render_proj roof_area)
{
    constexpr double roof_target_ppc = session_base_px_per_cell;
    constexpr unit roof_min_px = 64;
    constexpr unit roof_max_px = 2048;
    double max_dim = fmax(roof_area.w, roof_area.h);
    double ppc = roof_target_ppc;
    if (max_dim * ppc > (double) roof_max_px)
        ppc = (double) roof_max_px / max_dim;
    unit w = locus_bound((unit) lround(roof_area.w * ppc), roof_min_px, roof_max_px);
    unit h = locus_bound((unit) lround(roof_area.h * ppc), roof_min_px, roof_max_px);
    return make_dim(w, h);
}

static void editor_light_clear_roof(struct editor_light_rt *rt)
{
    if (rt->roof.active || !render_proj_is_nil(rt->roof.area)) {
        rt->roof.gen++;
        rt->dirty.env = true;
    }
    rt->roof.active = false;
    rt->roof.area = render_proj_nil();
    rt->dirty.roof = false;
}

static bool editor_light_collect_roof_polys(
        struct editor *ed, const struct map *m, const struct map_level *lvl,
        editor_poly_arr *out_polys, struct bbox *out_bb)
{
    bool any = false;
    *out_bb = bbox_nil();
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *area = &lvl->areas.v[i];
        if (!area->roofed) continue;
        struct bbox rb = map_area_bounds(area);
        if (!bbox_valid(rb) || !f64_is_pos(rb.x1 - rb.x0) || !f64_is_pos(rb.y1 - rb.y0))
            continue;
        const struct map_area_geom *geom = editor_cache_area_geom(
                ed, m, area, editor_curve_canvas_tol);
        if (!geom) continue;
        struct poly roof_poly = {0};
        if (!map_area_roof_poly(geom, &roof_poly) || !roof_poly.rings.len) {
            poly_free(&roof_poly);
            continue;
        }
        struct bbox pb = poly_bounds(&roof_poly);
        if (!bbox_valid(pb) || !f64_is_pos(pb.x1 - pb.x0) || !f64_is_pos(pb.y1 - pb.y0)) {
            poly_free(&roof_poly);
            continue;
        }
        *out_bb = any ? bbox_union(*out_bb, pb) : pb;
        any = true;
        arr_push(out_polys, roof_poly);
    }
    return any;
}

static bool editor_light_build_roof_mask(
        struct editor *ed,
        const struct map *m,
        const struct map_level *lvl,
        struct render_target **mask_io,
        struct render_proj *out_area)
{
    engine_perf_scope(engine_perf_stage_light_heights, true);
    *out_area = render_proj_nil();
    locus_cleanup(editor_poly_arr_free) editor_poly_arr polys = {0};
    struct bbox union_bb = bbox_nil();
    if (!editor_light_collect_roof_polys(ed, m, lvl, &polys, &union_bb))
        return false;

    struct render_proj roof_area = editor_light_roof_area(union_bb);
    struct dim roof_vp = editor_light_roof_vp(roof_area);
    struct rect roof_rect = make_rect(0, 0, roof_vp.w, roof_vp.h);
    if (!*mask_io) {
        *mask_io = render_target_alloc((struct render_target_opts) {
            .viewport = roof_vp, .area = roof_rect,
            .scale = { 1.0f, 1.0f }, .fmt = render_target_fmt_r8,
            .vram_cat = engine_vram_lighting_rts,
        });
    }
    else if (render_target_viewport(*mask_io).w != roof_vp.w ||
             render_target_viewport(*mask_io).h != roof_vp.h)
    {
        render_target_resize(*mask_io, roof_vp, roof_rect);
    }

    render_target_begin(*mask_io, rgba_black());
    {
        render_layer rl = render_layer_push(1);
        for (size_t i = 0; i < polys.len; ++i) {
            render_poly(rl, &polys.v[i], (struct render_poly_opts) {
                .color = rgba_white(),
                .area = roof_area,
            });
        }
        render_layer_pop();
    }
    render_target_end();

    *out_area = roof_area;
    return true;
}

static void editor_light_sync_roof(
        struct editor *ed, struct editor_light_rt *rt,
        const struct map *m, const struct map_level *lvl)
{
    struct render_proj roof_area = render_proj_nil();
    if (!editor_light_build_roof_mask(ed, m, lvl, &rt->roof.mask, &roof_area)) {
        editor_light_clear_roof(rt);
        return;
    }

    rt->roof.gen++;
    if (!rt->roof.active || !render_proj_eq(rt->roof.area, roof_area))
        rt->dirty.env = true;
    rt->roof.active = true;
    rt->roof.area = roof_area;
    rt->dirty.roof = false;
}
