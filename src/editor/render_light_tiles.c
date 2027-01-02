/* render_light_tiles.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Live editor tiled static lightmap cache: regional & ray-corridor invalidation
// from session_light_edits(), dyn_light_id isolation, tile height stamping,
// and progressive time-sliced sync.


static void editor_blur_invalidate(struct editor *);
static void editor_blur_on_session_edit(
        struct editor *, map_id below_id, const struct session_light_edit *);


// -----------------------------------------------------------------------------
// dynamic light isolation & regional invalidation helpers
// -----------------------------------------------------------------------------

static void editor_light_invalidate_light_id(
        struct editor_light_rt *rt, const struct map *m, map_id id)
{
    if (!rt->cache || id == map_id_nil) return;
    const struct map_light *l = m ? map_light_get_c(m, id) : nullptr;
    if (l) {
        render_light_cache_invalidate_box(rt->cache, editor_light_disk_bbox(l), false);
    }
    else   render_light_cache_invalidate_all(rt->cache, false);
}

void editor_set_dyn_light(map_id id)
{
    if (!editor_active) return;
    struct editor_light_rt *rt = &editor_active->light;
    map_id prev = rt->dyn_light_id;
    if (prev == id) return;

    const struct map *m = session_map();
    editor_light_invalidate_light_id(rt, m, prev);
    editor_light_invalidate_light_id(rt, m, id);

    rt->dyn_light_id = id;
    rt->dirty.statics = true;
    rt->dirty.dyn = true;
    engine_redraw();
}

map_id editor_dyn_light(void)
{
    return editor_active ? editor_active->light.dyn_light_id : map_id_nil;
}

void editor_set_live_budget(bool enable)
{
    if (!editor_active) return;
    editor_active->light.force_live_budget = enable;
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

static struct bbox editor_light_sun_sweep(
        const struct map_light_env *le, struct bbox box, float h)
{
    if (!le->sun.enabled || !(le->sun.intensity > 0.0f) || !(h > 0.0f))
        return box;
    double az = (double) le->sun.azimuth;
    double vx = cos(az);
    double vy = sin(az);
    double tan_elev = fmax((double) tanf(le->sun.elevation), 1e-3);
    double pen_slope = (le->sun.softness > 1e-5f) ? (double) tanf(le->sun.softness) : 0.0;
    double slope_min = fmax(tan_elev - pen_slope, 1e-4);
    double s_max = (double) h / slope_min;
    return bbox_union(box, bbox_pad(bbox_shift(box, vx * s_max, vy * s_max),
            s_max * pen_slope + 1e-2));
}

static struct bbox editor_light_wedge_box(
        struct pt lpos, float r_src, float r_out, struct bbox occl)
{
    struct bbox disk = make_bbox(
            lpos.x - (double) r_out, lpos.y - (double) r_out,
            lpos.x + (double) r_out, lpos.y + (double) r_out);
    struct bbox src_pad = (r_src > 0.0f) ? bbox_pad(occl, (double) r_src) : occl;
    if (bbox_contains(src_pad, lpos))
        return disk;

    struct pt corners[4] = {
        make_pt(src_pad.x0, src_pad.y0),
        make_pt(src_pad.x1, src_pad.y0),
        make_pt(src_pad.x1, src_pad.y1),
        make_pt(src_pad.x0, src_pad.y1),
    };
    struct bbox out = occl;
    double ref_a = atan2(
            0.5 * (src_pad.y0 + src_pad.y1) - lpos.y,
            0.5 * (src_pad.x0 + src_pad.x1) - lpos.x);
    double a_min = 0.0, a_max = 0.0;

    for (size_t i = 0; i < array_len(corners); ++i) {
        struct pt d = pt_sub(corners[i], lpos);
        double len = pt_len(d);
        if (!f64_is_pos(len)) continue;
        struct pt proj = pt_madd(lpos, d, (double) r_out / len);
        out = bbox_union(out, make_bbox(proj.x, proj.y, proj.x, proj.y));

        double da = atan2(d.y, d.x) - ref_a;
        while (da > M_PI) da -= 2.0 * M_PI;
        while (da < -M_PI) da += 2.0 * M_PI;
        if (i == 0 || da < a_min) a_min = da;
        if (i == 0 || da > a_max) a_max = da;
    }

    static constexpr double cardinals[4] = { 0.0, M_PI * 0.5, M_PI, -M_PI * 0.5 };
    for (size_t i = 0; i < array_len(cardinals); ++i) {
        double da = cardinals[i] - ref_a;
        while (da > M_PI) da -= 2.0 * M_PI;
        while (da < -M_PI) da += 2.0 * M_PI;
        if (da >= a_min && da <= a_max) {
            struct pt cp = make_pt(
                    lpos.x + (double) r_out * cos(cardinals[i]),
                    lpos.y + (double) r_out * sin(cardinals[i]));
            out = bbox_union(out, make_bbox(cp.x, cp.y, cp.x, cp.y));
        }
    }

    return make_bbox(
            fmax(out.x0, disk.x0), fmax(out.y0, disk.y0),
            fmin(out.x1, disk.x1), fmin(out.y1, disk.y1));
}

static bool editor_light_portal_wall_reach(
        const struct map *m, const struct map_level *lvl,
        struct bbox qbox, bool *found_io, float *out_h)
{
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *p = &lvl->portals.v[i];
        const struct map_wall *host = p->host.id ? map_wall_get_c(m, p->host.id) : nullptr;
        if (!bbox_intersects(map_portal_bounds(p, host), qbox)) continue;
        const struct map_layer *l = map_layer_c(m, p->layer_id, nullptr);
        if (!l || !l->visible || !l->printable || p->light.state == map_portal_open)
            continue;
        *found_io = true;

        enum map_wall_height mh = map_wall_height_layer;
        if (host) {
            mh = host->style.light.height;
        }
        else if (p->host.id != map_id_nil && map_id_kind(p->host.id) == map_kind_area_op) {
            const struct map_area_op *op = map_area_op_get_c(m, p->host.id, nullptr);
            if (op && op->kind == map_area_op_wall) mh = op->wall.light.height;
        }
        if (mh == map_wall_height_infinite || isinf(l->shadow_h)) return true;
        if (l->shadow_h > 0.0) *out_h = fmaxf(*out_h, (float) l->shadow_h);
    }
    return false;
}

static bool editor_light_wall_reach_height(
        const struct map *m, const struct map_level *lvl,
        struct bbox box, float *out_h)
{
    *out_h = 0.0f;
    bool found = false;
    struct bbox qbox = bbox_pad(box, 1e-2);

    for (size_t i = 0; i < lvl->walls.len; ++i) {
        const struct map_wall *w = &lvl->walls.v[i];
        if (!bbox_intersects(map_wall_bounds(w), qbox)) continue;
        const struct map_layer *l = map_layer_c(m, w->layer_id, nullptr);
        if (!l || !l->visible || !l->printable) continue;
        found = true;
        if (w->style.light.height == map_wall_height_infinite || isinf(l->shadow_h))
            return true;
        if (l->shadow_h > 0.0) *out_h = fmaxf(*out_h, (float) l->shadow_h);
    }
    if (editor_light_portal_wall_reach(m, lvl, qbox, &found, out_h))
        return true;

    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        if (!bbox_intersects(map_area_bounds(a), qbox)) continue;
        for (size_t oi = 0; oi < a->ops.len; ++oi) {
            const struct map_area_op *op = &a->ops.v[oi];
            if (op->kind != map_area_op_wall || op->wall.light.mode == map_wall_light_none)
                continue;
            const struct map_layer *l = map_layer_c(m, op->layer_id, nullptr);
            if (!l || !l->visible || !l->printable) continue;
            found = true;
            if (op->wall.light.height == map_wall_height_infinite || isinf(l->shadow_h))
                return true;
            if (l->shadow_h > 0.0) *out_h = fmaxf(*out_h, (float) l->shadow_h);
        }
    }
    return !found;
}

static void editor_light_invalidate_local_wedges(
        struct editor_light_rt *rt, const struct map_level *lvl, struct bbox box)
{
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        if (!l->enabled || !(l->intensity > 0.0f) || l->id == rt->dyn_light_id)
            continue;
        if (!bbox_intersects(editor_light_disk_bbox(l), box)) continue;
        struct bbox wedge = editor_light_wedge_box(
                l->pos, l->radius.source, l->radius.outer, box);
        render_light_cache_invalidate_box(rt->cache, wedge, false);
    }
}

static void editor_light_invalidate_wall_edit(
        struct editor_light_rt *rt,
        const struct map *m,
        const struct map_level *lvl,
        struct bbox box,
        const struct session_light_edit *e)
{
    struct bbox base = (lvl->lighting.ao.enabled && lvl->lighting.ao.radius > 0.0f)
        ? bbox_pad(box, (double) lvl->lighting.ao.radius)
        : box;
    render_light_cache_invalidate_box(rt->cache, base, false);
    editor_light_invalidate_local_wedges(rt, lvl, box);

    if (!lvl->lighting.sun.enabled || !(lvl->lighting.sun.intensity > 0.0f)) return;

    float fin_h = e->max_h;
    bool is_inf = e->inf_height;
    if (!is_inf && !(fin_h > 0.0f))
        is_inf = editor_light_wall_reach_height(m, lvl, box, &fin_h);

    if (is_inf) {
        double az = (double) lvl->lighting.sun.azimuth;
        struct pt sun_dir = make_pt(cos(az), sin(az));
        double pen_slope = (lvl->lighting.sun.softness > 1e-5f)
            ? (double) tanf(lvl->lighting.sun.softness) : 0.0;
        render_light_cache_invalidate_ray_corridor(
                rt->cache, box, sun_dir, pen_slope, bbox_nil());
    }
    else if (fin_h > 0.0f) {
        float roof_h = locus_max(rt->last.roof_height, editor_light_roof_height(lvl));
        struct bbox sun_box = editor_light_sun_sweep(
                &lvl->lighting, box, fmaxf(fin_h, roof_h));
        render_light_cache_invalidate_box(rt->cache, sun_box, false);
    }
}

static void editor_light_invalidate_heights_edit(
        struct editor_light_rt *rt,
        const struct map_level *lvl,
        const struct session_light_edit *e,
        bool has_box)
{
    if (!has_box) {
        render_light_cache_invalidate_all(rt->cache, true);
        return;
    }

    double pad = (double) editor_light_overscan;
    if (lvl->lighting.ao.enabled)
        pad = fmax(pad, (double) lvl->lighting.ao.radius);
    struct bbox reach = bbox_pad(e->box, pad);
    if (lvl->lighting.sun.enabled && lvl->lighting.sun.intensity > 0.0f) {
        if (e->inf_height) {
            double az = (double) lvl->lighting.sun.azimuth;
            double pen_slope = (lvl->lighting.sun.softness > 1e-5f)
                ? (double) tanf(lvl->lighting.sun.softness) : 0.0;
            render_light_cache_invalidate_ray_corridor(
                    rt->cache, e->box, make_pt(cos(az), sin(az)), pen_slope, bbox_nil());
        }
        else if (e->max_h > 0.0f) {
            reach = bbox_union(reach,
                    editor_light_sun_sweep(&lvl->lighting, e->box, e->max_h));
        }
    }
    editor_light_invalidate_local_wedges(rt, lvl, e->box);
    render_light_cache_invalidate_box(rt->cache, reach, true);
}

static void editor_light_invalidate_lights_edit(
        struct editor_light_rt *rt,
        const struct session_light_edit *e,
        bool has_box,
        bool allow_dyn_isolation)
{
    if (!allow_dyn_isolation || rt->dyn_light_id == map_id_nil) {
        if (has_box) render_light_cache_invalidate_box(rt->cache, e->box, false);
        else         render_light_cache_invalidate_all(rt->cache, false);
        return;
    }

    if (!has_box) rt->pending_light.all = true;
    else if (!bbox_valid(rt->pending_light.box) || bbox_empty(rt->pending_light.box))
        rt->pending_light.box = e->box;
    else
        rt->pending_light.box = bbox_union(rt->pending_light.box, e->box);
}

static void editor_light_invalidate_edit(
        struct editor_light_rt *rt,
        const struct map *m,
        const struct map_level *lvl,
        const struct session_light_edit *e,
        bool allow_dyn_isolation)
{
    editor_light_apply_dom(rt, e->domains, allow_dyn_isolation);
    if (!rt->cache) return;

    if ((e->domains & session_light_dom_global) || !lvl) {
        bool dh = (e->domains & (session_light_dom_global | session_light_dom_heights)) != 0;
        render_light_cache_invalidate_all(rt->cache, dh);
        return;
    }

    bool has_box = bbox_valid(e->box) && !bbox_empty(e->box);
    if (e->domains & session_light_dom_roof) {
        if (!has_box) {
            render_light_cache_invalidate_all(rt->cache, false);
        }
        else {
            float rh = locus_max(rt->last.roof_height, editor_light_roof_height(lvl));
            render_light_cache_invalidate_box(
                    rt->cache, editor_light_sun_sweep(&lvl->lighting, e->box, rh), false);
        }
    }

    if (e->domains & session_light_dom_walls) {
        if (!has_box) render_light_cache_invalidate_all(rt->cache, false);
        else          editor_light_invalidate_wall_edit(rt, m, lvl, e->box, e);
    }

    if (e->domains & session_light_dom_heights)
        editor_light_invalidate_heights_edit(rt, lvl, e, has_box);

    if (e->domains & session_light_dom_lights)
        editor_light_invalidate_lights_edit(rt, e, has_box, allow_dyn_isolation);
}

static void editor_light_dirty_catalog(struct editor *ed)
{
    struct editor_light_rt *rt = &ed->light;
    rt->dirty.albedo = true;
    rt->dirty.heights = true;
    rt->dirty.statics = true;
    rt->dirty.dyn = true;
    if (rt->cache) render_light_cache_invalidate_all(rt->cache, true);

    ed->blur.cache.valid = false;
    if (!ed->blur.light.cache && !ed->blur.light.rl) return;
    ed->blur.light.dirty.albedo = true;
    ed->blur.light.dirty.heights = true;
    ed->blur.light.dirty.statics = true;
    ed->blur.light.dirty.dyn = true;
    if (ed->blur.light.cache)
        render_light_cache_invalidate_all(ed->blur.light.cache, true);
}

static void editor_light_dirty_coarse_topics(struct editor *ed, uint32_t dirty)
{
    struct editor_light_rt *rt = &ed->light;
    bool albedo_dirty = (dirty & (session_topic_entities |
                                  session_topic_layers |
                                  session_topic_levels |
                                  session_topic_pick)) != 0;
    if (albedo_dirty) {
        editor_light_dirty_all(rt);
        editor_blur_invalidate(ed);
    }
    else {
        rt->dirty.env = true;
        rt->dirty.quality = true;
        rt->dirty.statics = true;
        rt->dirty.dyn = true;
        rt->pending_light.all = true;
        if (ed->blur.light.cache || ed->blur.light.rl) {
            ed->blur.light.dirty.env = true;
            ed->blur.light.dirty.quality = true;
            ed->blur.light.dirty.statics = true;
            ed->blur.light.dirty.dyn = true;
            ed->blur.light.pending_light.all = true;
            if (ed->blur.light.cache)
                render_light_cache_invalidate_all(ed->blur.light.cache, false);
            ed->blur.cache.valid = false;
        }
    }
    if (rt->cache) render_light_cache_invalidate_all(rt->cache, albedo_dirty);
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

    if (dirty & session_topic_levels) rt->dyn_light_id = map_id_nil;
    if (rt->dyn_light_id != map_id_nil &&
        (!m || !lvl || !map_light_get_c(m, rt->dyn_light_id) ||
         map_entity_level_id(m, rt->dyn_light_id) != lvl->id))
    {
        rt->dyn_light_id = map_id_nil;
    }

    if (dirty & session_topic_map_meta) {
        editor_blur_invalidate(ed);
        editor_light_dirty_all(rt);
        if (rt->cache) render_light_cache_invalidate_all(rt->cache, true);
    }
    if (dirty & session_topic_catalog) editor_light_dirty_catalog(ed);

    size_t edit_len = 0;
    const struct session_light_edit *edits = session_light_edits(&edit_len);
    for (size_t i = 0; i < edit_len; ++i) {
        const struct session_light_edit *e = &edits[i];
        if (!lvl || e->level_id == map_id_nil || e->level_id == lvl->id)
            editor_light_invalidate_edit(rt, m, lvl, e, true);
        editor_blur_on_session_edit(ed, below_id, e);
    }

    constexpr uint32_t coarse_mask =
        session_topic_entities | session_topic_layers |
        session_topic_lights | session_topic_levels | session_topic_pick;
    if (edit_len == 0 && (dirty & coarse_mask))
        editor_light_dirty_coarse_topics(ed, dirty);

    if ((dirty & (session_topic_lights | session_topic_layers | session_topic_entities)) &&
        ui_capture_any() && !ed->pan.active)
    {
        void *w = ui_capture_widget();
        if (w) ed->quality.ui_drag_widget = w;
    }

    if (dirty & session_topic_lights) {
        if (!lvl || !rt->last.has_env || !map_light_env_eq(&lvl->lighting, &rt->last.env)) {
            rt->dirty.env = true;
            rt->dirty.quality = true;
        }
        rt->dirty.dyn = true;
        if (rt->dyn_light_id == map_id_nil) rt->dirty.statics = true;
    }

    if (!(dirty & session_topic_viewport)) return;

    struct editor_light_tier_params base =
        editor_light_tier_defaults(editor_light_resolve_tier(session_light_quality()));
    if (!editor_light_tier_params_eq(base, rt->last.q))
        rt->dirty.quality = true;
    if (ed->blur.cache.valid && ed->blur.cache.lighting &&
        !editor_light_tier_params_eq(base, ed->blur.cache.q))
    {
        ed->blur.cache.valid = false;
        if (ed->blur.light.rl || ed->blur.light.cache)
            ed->blur.light.dirty.quality = true;
    }
}


// -----------------------------------------------------------------------------
// tile height stamping callback & cache sync
// -----------------------------------------------------------------------------

struct editor_light_stamp_ctx
{
    struct editor *ed;
    struct editor_light_rt *rt;
    const struct map *m;
    const struct map_level *lvl;
};

static void editor_light_stamp_tile_cb(
        struct render_light *baker, struct render_proj pad_area, void *raw)
{
    struct editor_light_stamp_ctx *sc = raw;
    if (!sc->lvl->lighting.shadows.obj_shadows) return;
    engine_perf_scope(engine_perf_stage_light_heights, true);
    engine_perf_count_light_domain(engine_perf_light_heights);
    editor_light_stamp_layers(&(struct editor_light_stamp_args) {
        .ed = sc->ed,
        .rt = sc->rt,
        .m = sc->m,
        .lvl = sc->lvl,
        .dst_rl = baker,
        .h_vp = render_light_height_viewport(baker),
        .pad_area = pad_area,
        .grow_only = false,
    });
    struct assets_db *db = session_assets_db();
    if (db && assets_db_canvas_pending(db)) {
        sc->rt->heights_pending_bake = true;
        engine_redraw();
    }
}

static bool editor_light_ensure_cache(
        const struct editor_render_ctx *ctx,
        struct editor_light_rt *rt,
        struct dim want_px,
        struct render_proj cam_world,
        struct editor_light_sync_opts opts)
{
    bool live_budget = !opts.sync_cache && (rt->force_live_budget || !engine_is_headless());
    bool high_gpu = (opts.quality.base_tier == engine_gpu_tier_high)
        && !engine_gl_info().is_software;
    sys_ts cpu_b = live_budget ? 8ULL * sys_msec : 0ULL;
    sys_ts gpu_b = live_budget ? (high_gpu ? 14ULL * sys_msec : 10ULL * sys_msec) : 0ULL;

    if (!rt->cache) {
        rt->cache = render_light_cache_alloc((struct render_light_cache_opts) {
            .max_layers = opts.cache_layers,
            .base_ppc = (float) session_base_px_per_cell,
            .overscan = editor_light_overscan,
            .cpu_budget = cpu_b,
            .gpu_budget = gpu_b,
            .quality = editor_light_make_opts(ctx->lvl, want_px, cam_world, opts.quality),
        });
        if (!rt->cache) return false;
        rt->last.lvl_id = ctx->lvl->id;
        rt->last.q = opts.quality;
        rt->last.obj_shadows = ctx->lvl->lighting.shadows.obj_shadows;
        rt->last.smooth_obj_edges = ctx->lvl->lighting.shadows.smooth_obj_edges;
        editor_light_dirty_all(rt);
        return true;
    }

    render_light_cache_set_budget(rt->cache, cpu_b, gpu_b);
    return true;
}

static void editor_light_sync_cache_async(
        const struct editor_render_ctx *ctx,
        struct editor_light_rt *rt,
        struct render_proj cam_world,
        bool allow_pick)
{
    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_canvas_tex_gen(db) : 0U;
    bool still_pending = db && assets_db_canvas_pending(db);
    if (rt->heights_pending_bake &&
        (tex_gen != rt->last.heights.tex_gen || !still_pending))
    {
        render_light_cache_invalidate_all(rt->cache, true);
        rt->last.heights.tex_gen = tex_gen;
        if (!still_pending) rt->heights_pending_bake = false;
    }
    if (rt->heights_pending_bake) engine_redraw();

    struct bbox pad_bbox = make_bbox(
            cam_world.x - editor_light_overscan, cam_world.y - editor_light_overscan,
            cam_world.x + cam_world.w + editor_light_overscan,
            cam_world.y + cam_world.h + editor_light_overscan);
    if (editor_light_check_heights_tex(rt, ctx->m, ctx->lvl, pad_bbox, allow_pick))
        render_light_cache_invalidate_box(rt->cache, pad_bbox, true);
}

static void editor_light_release_idle_scratch(struct editor_light_rt *rt)
{
    constexpr uint32_t scratch_idle_release_frames = 60U;
    uint64_t baked_now = render_light_cache_baked_count(rt->cache);
    if (baked_now != rt->last.baked_count || render_light_cache_pending(rt->cache) > 0U) {
        rt->last.baked_count = baked_now;
        rt->last.idle_frames = 0U;
        return;
    }
    if ((rt->h_scratch || rt->h_blur) &&
        ++rt->last.idle_frames >= scratch_idle_release_frames)
    {
        render_target_free(rt->h_scratch);
        render_target_free(rt->h_blur);
        rt->h_scratch = nullptr;
        rt->h_blur = nullptr;
        rt->last.idle_frames = 0U;
    }
}

static bool editor_light_sync_cache(
        const struct editor_render_ctx *ctx,
        struct editor_light_rt *rt,
        struct editor_light_sync_opts opts)
{
    struct render_proj cam_world = editor_ctx_light_world(ctx);
    struct engine_scale sc = opts.eng_scale;
    struct dim want_px = editor_light_want_px(ctx->area, opts.vp_scale, &sc);

    if (!editor_light_ensure_albedo(rt, ctx->area, want_px, sc) ||
        !editor_light_ensure_cache(ctx, rt, want_px, cam_world, opts))
    {
        editor_light_rt_free(rt);
        return false;
    }

    editor_light_track_level_flags(rt, ctx->lvl, opts.quality, true);
    rt->last.cam_world = cam_world;
    if (rt->dirty.quality) {
        render_light_cache_set_quality(rt->cache, (struct render_light_cache_opts) {
            .base_ppc = (float) session_base_px_per_cell,
            .overscan = editor_light_overscan,
            .quality = editor_light_make_opts(ctx->lvl, want_px, cam_world, opts.quality),
        });
        rt->dirty.quality = false;
    }

    if (rt->dirty.roof) editor_light_sync_roof(ctx->ed, rt, ctx->lvl);
    if (rt->dirty.walls)
        editor_light_sync_walls_to(rt, ctx->lvl, editor_curve_canvas_tol, opts.wall_ppc, true);
    if (opts.track_async) editor_light_sync_cache_async(ctx, rt, cam_world, opts.allow_pick);
    rt->dirty.heights = false;

    if (rt->dirty.env) editor_light_sync_env_to(rt, ctx->lvl, true);
    struct bbox cookie_pad = bbox_pad(
            make_bbox(
                    cam_world.x, cam_world.y,
                    cam_world.x + cam_world.w, cam_world.y + cam_world.h),
            (double) editor_light_overscan);
    editor_light_sync_sources_to(&(struct editor_light_src_sync) {
        .rt = rt,
        .lvl = ctx->lvl,
        .pad_bbox = cookie_pad,
        .allow_pick = opts.allow_pick,
        .use_cache = true,
    }, opts.track_async);

    double raw_ppc = ((double) want_px.w / cam_world.w) * (double) opts.quality.scale;
    double max_ppc = 2.0 * session_base_px_per_cell * (double) opts.quality.scale;
    bool live_budget = !opts.sync_cache && (rt->force_live_budget || !engine_is_headless());
    struct bbox map_pf = (ctx->m && ctx->m->grid.w > 0 && ctx->m->grid.h > 0)
        ? make_bbox(-1.0, -1.0, (double) ctx->m->grid.w + 1.0, (double) ctx->m->grid.h + 1.0)
        : bbox_nil();
    struct editor_light_stamp_ctx stamp_ctx = {
        .ed = ctx->ed, .rt = rt, .m = ctx->m, .lvl = ctx->lvl,
    };
    struct render_light_cache_view view = {
        .viewport = want_px,
        .world_area = cam_world,
        .focus_world = make_pt(cam_world.x + 0.5 * cam_world.w, cam_world.y + 0.5 * cam_world.h),
        .prefetch = {
            .bounds = map_pf,
            .idle = live_budget && !editor_light_is_holding(ctx->ed),
        },
        .target_ppc = (float) fmin(raw_ppc, max_ppc),
        .defer_lod = live_budget,
    };
    render_light_cache_solve(rt->cache, view, editor_light_stamp_tile_cb, &stamp_ctx);
    editor_light_release_idle_scratch(rt);
    return true;
}
