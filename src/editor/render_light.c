/* render_light.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// lifecycle & dirty tracking
// -----------------------------------------------------------------------------

constexpr float editor_light_overscan = 4.0f;

static void editor_light_rt_free(struct editor_light_rt *rt)
{
    if (!rt) return;
    render_light_free(rt->rl);
    render_target_free(rt->albedo);
    render_target_free(rt->roof.mask);
    render_target_free(rt->h_scratch);
    render_target_free(rt->h_blur);
    *rt = (struct editor_light_rt) {0};
}

void editor_light_free(struct editor *ed)
{
    if (!ed) return;
    editor_light_rt_free(&ed->light);
}

void editor_set_dyn_light(map_id id)
{
    if (!editor_active) return;
    if (editor_active->light.dyn_light_id == id) return;
    editor_active->light.dyn_light_id = id;
    editor_active->light.dirty.statics = true;
    editor_active->light.dirty.dyn = true;
    engine_redraw();
}

map_id editor_dyn_light(void)
{
    return editor_active ? editor_active->light.dyn_light_id : map_id_nil;
}

static void editor_light_dirty_all(struct editor_light_rt *rt)
{
    rt->dirty.albedo = true;
    rt->dirty.walls = true;
    rt->dirty.heights = true;
    rt->dirty.roof = true;
    rt->dirty.env = true;
    rt->dirty.quality = true;
    rt->dirty.statics = true;
    rt->dirty.dyn = true;
}

static void editor_light_apply_dom(
        struct editor_light_rt *rt,
        enum session_light_domain dom,
        bool allow_dyn_isolation)
{
    if (dom & session_light_dom_global) {
        editor_light_dirty_all(rt);
        return;
    }
    if (dom & session_light_dom_albedo)  rt->dirty.albedo = true;
    if (dom & session_light_dom_walls)   rt->dirty.walls = true;
    if (dom & session_light_dom_heights) rt->dirty.heights = true;
    if (dom & session_light_dom_roof)    rt->dirty.roof = true;
    if (dom & session_light_dom_env)     rt->dirty.env = true;
    if (dom & session_light_dom_lights) {
        rt->dirty.dyn = true;
        if (!allow_dyn_isolation || rt->dyn_light_id == map_id_nil)
            rt->dirty.statics = true;
    }
}

static void editor_blur_invalidate(struct editor *ed)
{
    if (!ed) return;
    ed->blur.cache.valid = false;
    if (ed->blur.light.rl) editor_light_dirty_all(&ed->blur.light);
}

static void editor_light_on_session_change(struct editor *ed, uint32_t dirty)
{
    if (!ed) return;
    struct editor_light_rt *rt = &ed->light;
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;

    map_id below_id = map_id_nil;
    if (m && lvl && strbuf_empty(&lvl->bg.asset.uri) && lvl->bg.blur_below) {
        size_t lvl_ix = map_level_index(m, lvl->id);
        if (lvl_ix > 0 && lvl_ix != SIZE_MAX)
            below_id = m->levels.v[lvl_ix - 1U].id;
    }

    if (dirty & session_topic_levels)
        rt->dyn_light_id = map_id_nil;

    if (rt->dyn_light_id != map_id_nil &&
        (!m || !lvl || !map_light_get_c(m, rt->dyn_light_id) ||
         map_entity_level_id(m, rt->dyn_light_id) != lvl->id))
    {
        rt->dyn_light_id = map_id_nil;
    }

    if (dirty & session_topic_map_meta) {
        editor_blur_invalidate(ed);
        editor_light_dirty_all(rt);
    }

    if (dirty & session_topic_catalog) {
        rt->dirty.albedo = true;
        rt->dirty.heights = true;
        rt->dirty.statics = true;
        rt->dirty.dyn = true;
        ed->blur.cache.valid = false;
        if (ed->blur.light.rl) {
            ed->blur.light.dirty.albedo = true;
            ed->blur.light.dirty.heights = true;
            ed->blur.light.dirty.statics = true;
            ed->blur.light.dirty.dyn = true;
        }
    }

    size_t edit_len = 0;
    const struct session_light_edit *edits = session_light_edits(&edit_len);
    for (size_t i = 0; i < edit_len; ++i) {
        const struct session_light_edit *e = &edits[i];
        if (!lvl || e->level_id == map_id_nil || e->level_id == lvl->id)
            editor_light_apply_dom(rt, e->domains, true);

        bool hit_blur = (e->level_id == map_id_nil) ||
            (below_id != map_id_nil && e->level_id == below_id) ||
            (ed->blur.cache.valid && e->level_id == ed->blur.cache.lvl_id);
        if (hit_blur) {
            if (e->domains & session_light_dom_global) {
                editor_blur_invalidate(ed);
            }
            else if (e->domains != session_light_dom_none) {
                ed->blur.cache.valid = false;
                if (ed->blur.light.rl)
                    editor_light_apply_dom(&ed->blur.light, e->domains, false);
            }
        }
    }

    if ((dirty & session_topic_entities) && edit_len == 0)
        editor_light_dirty_all(rt);

    if (dirty & session_topic_lights) {
        if (!lvl || !rt->last.has_env || !map_light_env_eq(&lvl->lighting, &rt->last.env)) {
            rt->dirty.env = true;
            rt->dirty.quality = true;
        }
        rt->dirty.dyn = true;
        if (rt->dyn_light_id == map_id_nil)
            rt->dirty.statics = true;
    }

    if (dirty & session_topic_viewport) {
        float lscale = session_light_scale();
        if (lscale != rt->last.scale) rt->dirty.quality = true;
        if (ed->blur.cache.valid && ed->blur.cache.lighting &&
            lscale != ed->blur.cache.light_scale)
        {
            ed->blur.cache.valid = false;
            if (ed->blur.light.rl) ed->blur.light.dirty.quality = true;
        }
    }
}

static struct render_proj editor_light_cam_world(struct rect area)
{
    double ppc = editor_px_per_cell();
    if (!f64_is_pos(ppc) || area.w <= 0 || area.h <= 0)
        return render_proj_nil();
    struct pt cam = session_cam_center();
    double cw = (double) area.w / ppc;
    double ch = (double) area.h / ppc;
    return make_render_proj(cam.x - 0.5 * cw, cam.y - 0.5 * ch, cw, ch);
}


// -----------------------------------------------------------------------------
// domain sync helpers
// -----------------------------------------------------------------------------

static struct render_light_opts editor_light_make_opts(
        const struct map_level *lvl, struct dim vp, struct render_proj cam_world, float scale)
{
    bool smooth = lvl->lighting.shadows.smooth_obj_edges;
    return (struct render_light_opts) {
        .viewport = vp,
        .world_area = cam_world,
        .scale = scale,
        .overscan = editor_light_overscan,
        .alpha_cut = smooth ? 0.50f : 0.20f,
        .disable_obj_shadows = !lvl->lighting.shadows.obj_shadows,
        .disable_contact_ao = !lvl->lighting.ao.enabled,
        .hard_wall_shadows = lvl->lighting.shadows.hard_walls,
        .crisp_obj_alpha = smooth,
        .soft_obj_shadows = lvl->lighting.shadows.soft_obj_shadows,
        .denoise_shadows = lvl->lighting.shadows.denoise_shadows,
        .max_march_steps = 64,
    };
}

struct editor_light_sync_opts
{
    struct engine_scale eng_scale;
    double vp_scale;
    double wall_ppc;
    float light_scale;
    bool allow_pick;
    bool track_async;
};

static struct render_proj editor_ctx_light_world(const struct editor_render_ctx *ctx)
{
    return ctx->use_proj_px ? ctx->world_proj : editor_light_cam_world(ctx->area);
}

static bool editor_light_ensure_targets(
        struct editor_light_rt *rt,
        const struct map_level *lvl,
        struct rect area,
        struct render_proj cam_world,
        struct editor_light_sync_opts opts)
{
    struct engine_scale sc = opts.eng_scale;
    if (!(sc.x > 0.0f)) sc.x = 1.0f;
    if (!(sc.y > 0.0f)) sc.y = 1.0f;
    struct dim want_px = make_dim(
            locus_max((unit) 1, (unit) lround(opts.vp_scale * (double) area.w * sc.x)),
            locus_max((unit) 1, (unit) lround(opts.vp_scale * (double) area.h * sc.y)));

    if (!rt->rl) {
        rt->albedo = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = area, .scale = sc, .fmt = render_target_fmt_srgb8,
            .vram_cat = engine_vram_lighting_rts,
        });
        rt->rl = render_light_alloc(
                editor_light_make_opts(lvl, want_px, cam_world, opts.light_scale));
        if (!rt->albedo || !rt->rl) {
            editor_light_rt_free(rt);
            return false;
        }
        rt->last.vp = want_px;
        rt->last.area = area;
        rt->last.eng_scale = sc;
        rt->last.cam_world = cam_world;
        rt->last.scale = opts.light_scale;
        rt->last.lvl_id = lvl->id;
        rt->last.obj_shadows = lvl->lighting.shadows.obj_shadows;
        rt->last.smooth_obj_edges = lvl->lighting.shadows.smooth_obj_edges;
        editor_light_dirty_all(rt);
        return true;
    }

    if (lvl->id != rt->last.lvl_id) {
        rt->last.lvl_id = lvl->id;
        rt->dyn_light_id = map_id_nil;
        rt->last.has_env = false;
        editor_light_dirty_all(rt);
    }

    if (lvl->lighting.shadows.obj_shadows && !rt->last.obj_shadows)
        rt->dirty.heights = true;
    rt->last.obj_shadows = lvl->lighting.shadows.obj_shadows;

    if (lvl->lighting.shadows.smooth_obj_edges != rt->last.smooth_obj_edges) {
        rt->dirty.heights = true;
        rt->dirty.quality = true;
        rt->last.smooth_obj_edges = lvl->lighting.shadows.smooth_obj_edges;
    }

    bool scale_changed = (sc.x != rt->last.eng_scale.x || sc.y != rt->last.eng_scale.y);
    bool vp_changed = (rt->last.vp.w != want_px.w || rt->last.vp.h != want_px.h ||
                       !rect_eq(rt->last.area, area));
    bool cam_changed = !render_proj_eq(rt->last.cam_world, cam_world);

    if (scale_changed) {
        render_target_free(rt->albedo);
        rt->albedo = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = area, .scale = sc, .fmt = render_target_fmt_srgb8,
            .vram_cat = engine_vram_lighting_rts,
        });
        if (!rt->albedo) {
            editor_light_rt_free(rt);
            return false;
        }
        rt->last.eng_scale = sc;
        rt->last.vp = want_px;
        rt->last.area = area;
        rt->dirty.albedo = true;
    }
    else if (vp_changed) {
        render_target_resize(rt->albedo, want_px, area);
        rt->last.vp = want_px;
        rt->last.area = area;
        rt->dirty.albedo = true;
    }
    if (vp_changed || cam_changed) {
        render_light_resize(rt->rl, want_px, cam_world);
        rt->last.cam_world = cam_world;
        rt->dirty.heights = true;
        rt->dirty.env = true;
        rt->dirty.statics = true;
        rt->dirty.dyn = true;
    }
    if (cam_changed) {
        double ppc = opts.wall_ppc;
        if (!f64_is_pos(rt->last.wall_ppc) ||
            fabs(ppc - rt->last.wall_ppc) > 0.25 * rt->last.wall_ppc)
        {
            rt->dirty.walls = true;
        }
    }
    if (fabsf(opts.light_scale - rt->last.scale) > 1e-6f) {
        rt->last.scale = opts.light_scale;
        rt->dirty.quality = true;
        rt->dirty.heights = true;
        rt->dirty.env = true;
    }
    return true;
}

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
    constexpr double roof_target_ppc = 64.0;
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

static bool editor_light_build_roof_mask(
        struct editor *ed,
        const struct map_level *lvl,
        struct render_target **mask_io,
        struct render_proj *out_area)
{
    *out_area = render_proj_nil();
    bool any_raw = false;
    struct bbox raw_bb = bbox_nil();
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *area = &lvl->areas.v[i];
        if (!area->roofed) continue;
        struct bbox rb = map_area_bounds(area);
        if (!bbox_valid(rb) || !f64_is_pos(rb.x1 - rb.x0) || !f64_is_pos(rb.y1 - rb.y0))
            continue;
        raw_bb = any_raw ? bbox_union(raw_bb, rb) : rb;
        any_raw = true;
    }
    if (!any_raw) return false;

    double tol = editor_curve_canvas_tol;

    locus_cleanup(editor_poly_arr_free) editor_poly_arr polys = {0};
    bool any_poly = false;
    struct bbox union_bb = bbox_nil();
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *area = &lvl->areas.v[i];
        if (!area->roofed) continue;
        const struct map_area_geom *geom = editor_cache_area_geom(ed, area, tol);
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
        union_bb = any_poly ? bbox_union(union_bb, pb) : pb;
        any_poly = true;
        arr_push(&polys, roof_poly);
    }
    if (!any_poly) return false;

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
        struct editor *ed, struct editor_light_rt *rt, const struct map_level *lvl)
{
    struct render_proj roof_area = render_proj_nil();
    if (!editor_light_build_roof_mask(ed, lvl, &rt->roof.mask, &roof_area)) {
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

static struct rgba editor_light_scale_glass(struct rgba tint, float op)
{
    float a = locus_bound(op, 0.0f, 1.0f);
    float keep = 1.0f - a;
    float tr = (1.0f + (srgb_u8_to_linear(tint.r) - 1.0f) * a) * keep;
    float tg = (1.0f + (srgb_u8_to_linear(tint.g) - 1.0f) * a) * keep;
    float tb = (1.0f + (srgb_u8_to_linear(tint.b) - 1.0f) * a) * keep;
    return make_rgba(
            linear_to_srgb_u8(tr),
            linear_to_srgb_u8(tg),
            linear_to_srgb_u8(tb),
            255);
}

static void editor_light_upload_walls(
        struct render_light *rl, const struct map_level *lvl, double ppc)
{
    locus_cleanup(arr_cleanup) map_light_wall_arr walls = {0};
    double tol = editor_curve_tol(ppc);
    map_level_extract_lights(lvl, true, tol, &walls);

    render_light_walls_clear(rl);
    for (size_t i = 0; i < walls.len; ++i) {
        const struct map_light_wall *w = &walls.v[i];
        if (w->opacity <= 0.0f) continue;
        bool is_solid = rgba_eq(w->tint, rgba_black()) && w->opacity >= 0.999f;
        struct rgba eff_tint = is_solid
            ? w->tint : editor_light_scale_glass(w->tint, w->opacity);
        render_light_wall(rl, (struct render_light_wall) {
            .a = w->a,
            .b = w->b,
            .height = w->height,
            .tint = eff_tint,
            .opacity = 1.0f,
            .bleed = w->bleed,
        });
    }
}

static void editor_light_sync_walls(
        struct editor_light_rt *rt, const struct map_level *lvl, double wall_ppc)
{
    editor_light_upload_walls(rt->rl, lvl, wall_ppc);
    rt->last.wall_ppc = wall_ppc;
    rt->dirty.walls = false;
}

static bool editor_light_layer_has_casters(
        const struct map *m, const struct map_layer *layer)
{
    for (size_t i = 0; i < layer->items.len; ++i) {
        map_id id = layer->items.v[i];
        enum map_kind kind = map_id_kind(id);
        if (kind == map_kind_object || kind == map_kind_path || kind == map_kind_brush)
            return true;
        if (kind == map_kind_area_op) {
            const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
            if (op && op->kind != map_area_op_wall) return true;
        }
    }
    return false;
}

static void editor_light_ensure_scratch_rt(
        struct render_target **target, struct dim h_vp, struct rect h_rect)
{
    if (!*target) {
        *target = render_target_alloc((struct render_target_opts) {
            .viewport = h_vp,
            .area = h_rect,
            .scale = { 1.0f, 1.0f },
            .fmt = render_target_fmt_rgba8,
            .vram_cat = engine_vram_lighting_rts,
        });
    }
    else if (render_target_viewport(*target).w != h_vp.w ||
             render_target_viewport(*target).h != h_vp.h)
    {
        render_target_resize(*target, h_vp, h_rect);
    }
}

static void editor_light_upload_heights(
        struct editor *ed, const struct map *m, const struct map_level *lvl,
        struct render_light *rl,
        struct render_target **h_scratch_io, struct render_target **h_blur_io)
{
    render_light_objs_clear(rl);
    if (!lvl->lighting.shadows.obj_shadows) return;

    struct dim h_vp = render_light_height_viewport(rl);
    struct render_proj pad_area = render_light_pad_area(rl);
    if (h_vp.w <= 0 || h_vp.h <= 0 || !f64_is_pos(pad_area.w) || !f64_is_pos(pad_area.h))
        return;

    struct rect h_rect = make_rect(0, 0, h_vp.w, h_vp.h);
    bool smooth = lvl->lighting.shadows.smooth_obj_edges;
    editor_light_ensure_scratch_rt(h_scratch_io, h_vp, h_rect);
    if (smooth) editor_light_ensure_scratch_rt(h_blur_io, h_vp, h_rect);

    struct bbox pad_bbox = make_bbox(
            pad_area.x, pad_area.y, pad_area.x + pad_area.w, pad_area.y + pad_area.h);
    double h_ppc = (double) h_vp.w / pad_area.w;
    double h_tol = editor_curve_canvas_tol;

    for (size_t li = 0; li < lvl->layers.len; ++li) {
        const struct map_layer *layer = &lvl->layers.v[li];
        if (!layer->visible || !layer->printable || !(layer->shadow_h > 0.0)) continue;
        if (!editor_light_layer_has_casters(m, layer)) continue;

        render_target_begin(*h_scratch_io, rgba_nil());
        {
            render_layer hl = render_layer_push(2);
            struct editor_render_ctx hctx = {
                .ed = ed,
                .m = m,
                .lvl = lvl,
                .area = h_rect,
                .vis = { .frame = h_rect, .world = pad_bbox },
                .world_proj = pad_area,
                .ppc = h_ppc,
                .tol = h_tol,
                .pass = editor_ent_heights_only,
                .only_layer_id = layer->id,
                .layers = { .base = hl, .hi = hl, .ov = hl },
                .use_proj_px = true,
            };
            editor_render_entities(&hctx);
            render_layer_pop();
        }
        render_target_end();

        if (smooth && *h_blur_io) {
            float blur_r = (float) locus_bound(0.025 * h_ppc, 1.5, 8.0);
            render_target_blur(*h_scratch_io, *h_scratch_io, *h_blur_io, blur_r);
        }

        render_light_obj_layer(rl, *h_scratch_io, pad_area, (float) layer->shadow_h, 1.0f);
    }
}

static void editor_light_sync_heights(
        struct editor *ed, struct editor_light_rt *rt,
        const struct map *m, const struct map_level *lvl)
{
    engine_perf_scope(engine_perf_stage_light_heights, true);
    engine_perf_count_light_domain(engine_perf_light_heights);
    editor_light_upload_heights(ed, m, lvl, rt->rl, &rt->h_scratch, &rt->h_blur);
    rt->dirty.heights = false;
}

static float editor_light_roof_height(const struct map_level *lvl)
{
    float best = 0.0f;
    bool has_roofed = false;
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        if (!a->roofed) continue;
        has_roofed = true;
        for (size_t oi = 0; oi < a->ops.len; ++oi) {
            const struct map_area_op *op = &a->ops.v[oi];
            if (op->kind != map_area_op_wall ||
                op->wall.light.mode == map_wall_light_none ||
                op->wall.light.height != map_wall_height_layer)
                continue;
            for (size_t li = 0; li < lvl->layers.len; ++li) {
                if (lvl->layers.v[li].id != op->layer_id) continue;
                if (!lvl->layers.v[li].visible) break;
                double h = lvl->layers.v[li].shadow_h;
                if (isfinite(h) && h > 0.0) best = fmaxf(best, (float) h);
                break;
            }
        }
    }
    if (!has_roofed) return 0.0f;
    return best > 0.0f ? best : 3.0f;
}

static void editor_light_apply_env(
        struct render_light *rl,
        const struct map_level *lvl,
        const struct render_target *roof_mask,
        struct render_proj roof_area,
        uint64_t roof_gen)
{
    const struct map_light_env *le = &lvl->lighting;
    render_light_set_env(rl, (struct render_light_env) {
        .ambient = {
            .out = {
                .color = le->ambient.out.color,
                .intensity = le->ambient.out.enabled ? le->ambient.out.intensity : 0.0f,
            },
            .in = {
                .color = le->ambient.in.color,
                .intensity = le->ambient.in.enabled ? le->ambient.in.intensity : 0.0f,
            },
        },
        .roof_mask = roof_mask,
        .roof_area = roof_area,
        .roof_gen = roof_gen,
        .roof_height = editor_light_roof_height(lvl),
        .sun = {
            .on = le->sun.enabled,
            .color = le->sun.color,
            .intensity = le->sun.intensity,
            .indoor_atten = 1.0f - le->sun.indoor,
            .azimuth = le->sun.azimuth,
            .elevation = le->sun.elevation,
            .angular_radius = le->sun.softness,
        },
        .ao = {
            .radius = le->ao.radius,
            .strength = le->ao.strength,
        },
    });
}

static void editor_light_sync_env(
        struct editor_light_rt *rt, const struct map_level *lvl)
{
    editor_light_apply_env(
            rt->rl, lvl, rt->roof.active ? rt->roof.mask : nullptr,
            rt->roof.area, rt->roof.active ? rt->roof.gen : 0U);
    rt->last.env = lvl->lighting;
    rt->last.has_env = true;
    rt->dirty.env = false;
}

static void editor_light_composite(
        render_layer layer,
        const struct render_light *rl,
        const struct render_target *albedo,
        struct rect area,
        const struct map_light_env *le)
{
    render_light_composite(
            layer, rl, albedo, area,
            (struct render_light_composite_opts) {
                .exposure = le->grade.exposure,
                .shoulder_knee = le->grade.knee,
                .shadow_desat = le->grade.shadow_desat,
                .shadow_floor = le->grade.shadow_floor,
                .band_soft = le->grade.band_soft,
                .style_bands = le->grade.bands,
                .scope = (enum render_light_band_scope) le->grade.scope,
            });
}

static struct assets_tex editor_light_resolve_cookie(
        const struct map_light *l, bool allow_pick, uint64_t *hash, bool *pending)
{
    struct assets_db *db = session_assets_db();
    if (!db) return (struct assets_tex) {0};

    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff = (allow_pick && session_pick_entity_asset(l->id, &pick_ref))
        ? &pick_ref : &l->cookie;
    if (strbuf_empty(&eff->uri)) return (struct assets_tex) {0};

    asset_id aid = eff->asset_id ? eff->asset_id : assets_uri_id(strbuf_str(&eff->uri));
    if (!aid) return (struct assets_tex) {0};

    struct assets_tex tex = assets_db_tex_get(db, aid);
    if (!tex.tex) tex = assets_db_thumb_get(db, aid, 0U);
    if (pending && tex.pending) *pending = true;

    if (hash) {
        *hash = hash_value(*hash, l->id);
        *hash = hash_value(*hash, aid);
        *hash = hash_value(*hash, tex.tex);
        *hash = hash_value(*hash, tex.uv);
    }
    return tex;
}

static uint8_t editor_light_effective_bands(
        const struct map_light *l, const struct map_light_env *env)
{
    if (l->style_bands >= 2U) return l->style_bands;
    if (l->style_bands == map_light_bands_off) return 0U;
    if (env->grade.scope == map_light_bands_lights && env->grade.bands >= 2U)
        return env->grade.bands;
    return 0U;
}

static struct render_light_src editor_light_make_src(
        const struct map_light *l, const struct map_light_env *env, struct assets_tex cookie)
{
    float falloff = 0.0f, halo = 0.0f;
    map_light_falloff_params(l->falloff, &falloff, &halo);

    return (struct render_light_src) {
        .pos = l->pos,
        .z = l->z,
        .radius = l->radius.outer,
        .core_radius = l->radius.core,
        .source_radius = l->radius.source,
        .falloff = falloff,
        .halo_falloff = halo,
        .angle = l->angle,
        .spread = (l->kind == map_light_cone) ? l->cone.spread : 0.0f,
        .cone_soft = (l->kind == map_light_cone) ? l->cone.soft : 0.0f,
        .center = l->color.center,
        .edge = l->color.edge,
        .intensity = l->intensity,
        .style_bands = editor_light_effective_bands(l, env),
        .band_soft = env->grade.band_soft,
        .cookie = { .tex = cookie.tex, .uv = cookie.uv },
    };
}

static uint64_t editor_light_hash_src(
        uint64_t h, const struct map_light *l, const struct map_light_env *env)
{
    uint8_t bands = editor_light_effective_bands(l, env);
    h = hash_value(h, l->id);
    h = hash_value(h, l->kind);
    h = hash_value(h, l->falloff);
    h = hash_value(h, bands);
    h = hash_value(h, env->grade.band_soft);
    h = hash_value(h, l->pos);
    h = hash_value(h, l->z);
    h = hash_value(h, l->radius);
    h = hash_value(h, l->intensity);
    h = hash_value(h, l->color);
    h = hash_value(h, l->angle);
    h = hash_value(h, l->cone);
    return h;
}

static bool editor_light_in_bbox(const struct map_light *l, struct bbox pad_bbox)
{
    if (bbox_empty(pad_bbox)) return true;
    double r = f64_is_pos((double) l->radius.outer) ? (double) l->radius.outer : 0.0;
    struct bbox lb = make_bbox(l->pos.x - r, l->pos.y - r, l->pos.x + r, l->pos.y + r);
    return bbox_intersects(lb, pad_bbox);
}

static void editor_light_sync_sources(
        struct editor_light_rt *rt, const struct map_level *lvl,
        struct bbox pad_bbox, bool allow_pick, bool track_async)
{
    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_tex_gen(db) : 0U;
    uint64_t pick_gen = allow_pick ? session_pick_gen() : 0U;
    if (!rt->dirty.statics && !rt->dirty.dyn && !rt->last.src.pending &&
        tex_gen == rt->last.src.tex_gen && pick_gen == rt->last.src.pick_gen)
    {
        return;
    }

    const struct map_light_env *env = &lvl->lighting;
    uint64_t cookie_hash = hash_init();
    uint64_t statics_hash = hash_init();
    bool any_pending = false;

    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        if (!l->enabled || !(l->intensity > 0.0f)) continue;
        if (!editor_light_in_bbox(l, pad_bbox)) continue;
        (void) editor_light_resolve_cookie(l, allow_pick, &cookie_hash, &any_pending);
        if (l->id != rt->dyn_light_id)
            statics_hash = editor_light_hash_src(statics_hash, l, env);
    }

    bool rebuild_statics = rt->dirty.statics;
    bool rebuild_dyn = rt->dirty.dyn;
    if (cookie_hash != rt->last.src.cookie_hash || any_pending != rt->last.src.pending) {
        rebuild_statics = true;
        rebuild_dyn = true;
        rt->last.src.cookie_hash = cookie_hash;
        rt->last.src.pending = any_pending;
    }
    if (statics_hash != rt->last.src.statics_hash) {
        rebuild_statics = true;
        rt->last.src.statics_hash = statics_hash;
    }

    if (!rebuild_statics && !rebuild_dyn) {
        rt->last.src.tex_gen = db ? assets_db_tex_gen(db) : 0U;
        rt->last.src.pick_gen = pick_gen;
        rt->last.src.pending = any_pending;
        if (any_pending && track_async) engine_redraw();
        return;
    }

    if (rebuild_statics) render_light_srcs_clear(rt->rl);
    if (rebuild_dyn)     render_light_dyn_clear(rt->rl);

    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        if (!l->enabled || !(l->intensity > 0.0f)) continue;
        if (!editor_light_in_bbox(l, pad_bbox)) continue;
        bool is_dyn = (l->id == rt->dyn_light_id);
        if ((is_dyn && !rebuild_dyn) || (!is_dyn && !rebuild_statics)) continue;

        struct assets_tex cookie = editor_light_resolve_cookie(l, allow_pick, nullptr, nullptr);
        struct render_light_src src = editor_light_make_src(l, env, cookie);
        if (is_dyn) render_light_dyn_add(rt->rl, src);
        else        render_light_add(rt->rl, src);
    }

    rt->dirty.statics = false;
    rt->dirty.dyn = false;
    rt->last.src.tex_gen = db ? assets_db_tex_gen(db) : 0U;
    rt->last.src.pick_gen = pick_gen;
    rt->last.src.pending = any_pending;
    if (any_pending && track_async) engine_redraw();
}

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

struct editor_light_heights_hash_ctx
{
    struct assets_db *db;
    const struct map *m;
    struct bbox pad_bbox;
    bool allow_pick;
    uint64_t hash;
    bool any_pending;
};

static void editor_light_hash_height_item(
        struct editor_light_heights_hash_ctx *hc, map_id id)
{
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_object) {
        const struct map_object *obj = map_object_get_c(hc->m, id);
        if (!obj) return;
        locus_cleanup(map_asset_ref_free) struct map_asset_ref pick = {0};
        const struct map_asset_ref *eff =
            (hc->allow_pick && session_pick_entity_asset(id, &pick)) ? &pick : &obj->asset;
        struct map_object eff_obj = *obj;
        eff_obj.asset = *eff;
        struct bbox ob = map_object_bounds(&eff_obj);
        if (!bbox_empty(ob) && !bbox_intersects(ob, hc->pad_bbox)) return;
        editor_light_hash_height_ref(hc->db, id, eff, &hc->hash, &hc->any_pending);
    }
    else if (kind == map_kind_path) {
        const struct map_path *path = map_path_get_c(hc->m, id);
        if (!path) return;
        locus_cleanup(map_asset_ref_free) struct map_asset_ref pick = {0};
        const struct map_asset_ref *eff =
            (hc->allow_pick && session_pick_entity_asset(id, &pick)) ? &pick : &path->style.asset;
        struct map_path eff_path = *path;
        eff_path.style.asset = *eff;
        struct bbox pb = map_path_bounds(&eff_path);
        if (!bbox_empty(pb) && !bbox_intersects(pb, hc->pad_bbox)) return;
        editor_light_hash_height_ref(hc->db, id, eff, &hc->hash, &hc->any_pending);
    }
    else if (kind == map_kind_brush) {
        const struct map_brush *br = map_brush_get_c(hc->m, id);
        if (!br || !br->chunks.len) return;
        struct bbox bb = map_brush_bounds(br);
        if (!bbox_empty(bb) && !bbox_intersects(bb, hc->pad_bbox)) return;
        locus_cleanup(map_asset_ref_free) struct map_asset_ref pick = {0};
        const struct map_asset_ref *eff =
            (hc->allow_pick && session_pick_entity_asset(id, &pick)) ? &pick : &br->asset;
        editor_light_hash_height_ref(hc->db, id, eff, &hc->hash, &hc->any_pending);
        hc->hash = hash_value(hc->hash, br->id);
        hc->hash = hash_value(hc->hash, br->gen);
        hc->hash = hash_value(hc->hash, eff->asset_id);
        hc->hash = hash_value(hc->hash, br->origin);
        hc->hash = hash_value(hc->hash, br->scale);
        hc->hash = hash_value(hc->hash, br->angle);
        hc->hash = hash_value(hc->hash, br->tint);
    }
    else if (kind == map_kind_area_op) {
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(hc->m, id, &area);
        if (!op || !area || op->kind == map_area_op_wall) return;
        struct bbox ab = map_area_op_bounds(area, op);
        if (!bbox_empty(ab) && !bbox_intersects(ab, hc->pad_bbox)) return;
        editor_light_hash_height_area_op(hc->db, op, hc->allow_pick, &hc->hash, &hc->any_pending);
    }
}

static void editor_light_check_heights_tex(
        struct editor_light_rt *rt, const struct map *m,
        const struct map_level *lvl, bool allow_pick)
{
    if (!lvl->lighting.shadows.obj_shadows) return;

    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_tex_gen(db) : 0U;
    uint64_t pick_gen = allow_pick ? session_pick_gen() : 0U;
    if (!rt->dirty.heights && !rt->last.heights.pending &&
        tex_gen == rt->last.heights.tex_gen &&
        pick_gen == rt->last.heights.pick_gen)
    {
        return;
    }

    struct render_proj pad_area = render_light_pad_area(rt->rl);
    if (!f64_is_pos(pad_area.w) || !f64_is_pos(pad_area.h)) return;

    struct editor_light_heights_hash_ctx hc = {
        .db = db,
        .m = m,
        .pad_bbox = make_bbox(
                pad_area.x, pad_area.y, pad_area.x + pad_area.w, pad_area.y + pad_area.h),
        .allow_pick = allow_pick,
        .hash = hash_init(),
    };

    for (size_t li = 0; li < lvl->layers.len; ++li) {
        const struct map_layer *layer = &lvl->layers.v[li];
        if (!layer->visible || !layer->printable || !(layer->shadow_h > 0.0)) continue;

        for (size_t ii = 0; ii < layer->items.len; ++ii)
            editor_light_hash_height_item(&hc, layer->items.v[ii]);
    }

    if (hc.hash != rt->last.heights.tex_hash || (rt->last.heights.pending && !hc.any_pending))
        rt->dirty.heights = true;
    rt->last.heights.tex_gen = db ? assets_db_tex_gen(db) : 0U;
    rt->last.heights.pick_gen = pick_gen;
    rt->last.heights.tex_hash = hc.hash;
    rt->last.heights.pending = hc.any_pending;
    if (hc.any_pending) engine_redraw();
}

static bool editor_light_sync_rt(
        const struct editor_render_ctx *ctx,
        struct editor_light_rt *rt,
        struct editor_light_sync_opts opts)
{
    struct render_proj cam_world = editor_ctx_light_world(ctx);
    if (!editor_light_ensure_targets(rt, ctx->lvl, ctx->area, cam_world, opts))
        return false;

    if (rt->dirty.quality) {
        render_light_set_quality(
                rt->rl, editor_light_make_opts(ctx->lvl, rt->last.vp, cam_world, opts.light_scale));
        rt->dirty.quality = false;
    }
    if (rt->dirty.roof)    editor_light_sync_roof(ctx->ed, rt, ctx->lvl);
    if (rt->dirty.walls)   editor_light_sync_walls(rt, ctx->lvl, opts.wall_ppc);
    if (opts.track_async)  editor_light_check_heights_tex(rt, ctx->m, ctx->lvl, opts.allow_pick);
    if (rt->dirty.heights) editor_light_sync_heights(ctx->ed, rt, ctx->m, ctx->lvl);
    if (rt->dirty.env)     editor_light_sync_env(rt, ctx->lvl);
    struct render_proj pad_area = render_light_pad_area(rt->rl);
    struct bbox pad_bbox = (f64_is_pos(pad_area.w) && f64_is_pos(pad_area.h))
        ? make_bbox(pad_area.x, pad_area.y, pad_area.x + pad_area.w, pad_area.y + pad_area.h)
        : bbox_nil();
    editor_light_sync_sources(rt, ctx->lvl, pad_bbox, opts.allow_pick, opts.track_async);

    render_light_solve(rt->rl);
    return true;
}
