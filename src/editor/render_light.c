/* render_light.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// Shared lighting helpers (targets, roof masks, walls, env, light sources,
// compositing) and untiled render_light sync for offscreen export.


// -----------------------------------------------------------------------------
// constants, lifecycle & shared dirty helpers
// -----------------------------------------------------------------------------

constexpr float editor_light_overscan = 4.0f;

static void editor_light_rt_free(struct editor_light_rt *rt)
{
    if (!rt) return;
    render_light_free(rt->rl);
    render_light_cache_free(rt->cache);
    render_target_free(rt->albedo);
    render_target_free(rt->roof.mask);
    render_target_free(rt->h_scratch);
    render_target_free(rt->h_blur);
    *rt = (struct editor_light_rt) {0};
}

void editor_light_free(struct editor *ed)
{
    if (ed) editor_light_rt_free(&ed->light);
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

static struct render_light_opts editor_light_make_opts(
        const struct map_level *lvl, struct dim vp,
        struct render_proj cam_world, struct editor_light_tier_params q)
{
    bool smooth = lvl->lighting.shadows.smooth_obj_edges;
    return (struct render_light_opts) {
        .viewport = vp,
        .world_area = cam_world,
        .scale = q.scale,
        .overscan = editor_light_overscan,
        .alpha_cut = smooth ? 0.50f : 0.20f,
        .disable_obj_shadows = !lvl->lighting.shadows.obj_shadows,
        .disable_contact_ao = !lvl->lighting.ao.enabled,
        .hard_wall_shadows = q.force_hard_walls || lvl->lighting.shadows.hard_walls,
        .crisp_obj_alpha = smooth,
        .soft_obj_shadows = q.allow_soft_objs && lvl->lighting.shadows.soft_obj_shadows,
        .denoise_shadows = q.allow_denoise && lvl->lighting.shadows.denoise_shadows,
        .fast_ao = q.fast_ao,
        .max_march_steps = q.max_march_steps,
        .roof_sun_taps = q.roof_sun_taps,
        .max_transit_steps = q.max_transit_steps,
    };
}

struct editor_light_sync_opts
{
    struct engine_scale eng_scale;
    double vp_scale;
    double wall_ppc;
    struct editor_light_tier_params quality;
    bool allow_pick;
    bool track_async;
    uint32_t cache_layers;
    bool sync_cache;
};

static struct render_proj editor_ctx_light_world(const struct editor_render_ctx *ctx)
{
    return ctx->use_proj_px ? ctx->world_proj : editor_light_cam_world(ctx->area);
}

static struct dim editor_light_want_px(
        struct rect area, double vp_scale, struct engine_scale *sc_io)
{
    if (!(sc_io->x > 0.0f)) sc_io->x = 1.0f;
    if (!(sc_io->y > 0.0f)) sc_io->y = 1.0f;
    return make_dim(
            locus_max((unit) 1, (unit) lround(vp_scale * (double) area.w * sc_io->x)),
            locus_max((unit) 1, (unit) lround(vp_scale * (double) area.h * sc_io->y)));
}

static bool editor_light_ensure_albedo(
        struct editor_light_rt *rt,
        struct rect area,
        struct dim want_px,
        struct engine_scale sc)
{
    bool scale_changed = (sc.x != rt->last.eng_scale.x || sc.y != rt->last.eng_scale.y);
    bool vp_changed = (rt->last.vp.w != want_px.w || rt->last.vp.h != want_px.h ||
                       !rect_eq(rt->last.area, area));

    if (!rt->albedo || scale_changed) {
        render_target_free(rt->albedo);
        rt->albedo = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = area, .scale = sc, .fmt = render_target_fmt_srgb8,
            .vram_cat = engine_vram_lighting_rts,
        });
        if (!rt->albedo) return false;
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
    return true;
}

static float editor_light_roof_height(const struct map_level *);

static void editor_light_track_level_flags(
        struct editor_light_rt *rt, const struct map_level *lvl,
        struct editor_light_tier_params q, bool use_cache)
{
    if (lvl->id != rt->last.lvl_id) {
        rt->last.lvl_id = lvl->id;
        rt->dyn_light_id = map_id_nil;
        rt->last.has_env = false;
        rt->heights_pending_bake = false;
        editor_light_dirty_all(rt);
        if (use_cache && rt->cache) render_light_cache_invalidate_all(rt->cache, true);
    }

    float roof_height = editor_light_roof_height(lvl);
    if (roof_height != rt->last.roof_height) {
        rt->dirty.env = true;
        rt->last.roof_height = roof_height;
    }

    if (!rt->last.has_env || !map_light_env_eq(&lvl->lighting, &rt->last.env)) {
        const struct map_light_env *prev = &rt->last.env;
        const struct map_light_env *cur = &lvl->lighting;
        rt->dirty.env = true;
        rt->dirty.quality = true;
        if (!rt->last.has_env ||
            cur->grade.bands != prev->grade.bands ||
            cur->grade.scope != prev->grade.scope ||
            cur->grade.band_soft != prev->grade.band_soft)
        {
            rt->dirty.statics = true;
            rt->dirty.dyn = true;
            rt->pending_light.all = true;
        }
        rt->last.env = *cur;
        rt->last.has_env = true;
    }

    if (lvl->lighting.shadows.obj_shadows != rt->last.obj_shadows) {
        if (use_cache || lvl->lighting.shadows.obj_shadows) rt->dirty.heights = true;
        if (use_cache) rt->dirty.quality = true;
        rt->last.obj_shadows = lvl->lighting.shadows.obj_shadows;
    }

    if (lvl->lighting.shadows.smooth_obj_edges != rt->last.smooth_obj_edges) {
        rt->dirty.heights = true;
        rt->dirty.quality = true;
        rt->last.smooth_obj_edges = lvl->lighting.shadows.smooth_obj_edges;
    }

    if (!editor_light_tier_params_eq(q, rt->last.q)) {
        rt->last.q = q;
        rt->dirty.quality = true;
        if (!use_cache) {
            rt->dirty.heights = true;
            rt->dirty.env = true;
        }
    }
}

static bool editor_light_ensure_targets(
        struct editor_light_rt *rt,
        const struct map_level *lvl,
        struct rect area,
        struct render_proj cam_world,
        struct editor_light_sync_opts opts)
{
    struct engine_scale sc = opts.eng_scale;
    struct dim want_px = editor_light_want_px(area, opts.vp_scale, &sc);

    if (!rt->rl) {
        if (!editor_light_ensure_albedo(rt, area, want_px, sc)) {
            editor_light_rt_free(rt);
            return false;
        }
        rt->rl = render_light_alloc(
                editor_light_make_opts(lvl, want_px, cam_world, opts.quality));
        if (!rt->rl) {
            editor_light_rt_free(rt);
            return false;
        }
        rt->last.cam_world = cam_world;
        rt->last.q = opts.quality;
        rt->last.lvl_id = lvl->id;
        rt->last.obj_shadows = lvl->lighting.shadows.obj_shadows;
        rt->last.smooth_obj_edges = lvl->lighting.shadows.smooth_obj_edges;
        editor_light_dirty_all(rt);
        return true;
    }

    editor_light_track_level_flags(rt, lvl, opts.quality, false);

    bool vp_changed = (rt->last.vp.w != want_px.w || rt->last.vp.h != want_px.h ||
                       !rect_eq(rt->last.area, area));
    bool cam_changed = !render_proj_eq(rt->last.cam_world, cam_world);

    if (!editor_light_ensure_albedo(rt, area, want_px, sc)) {
        editor_light_rt_free(rt);
        return false;
    }
    if (vp_changed || cam_changed) {
        render_light_resize(rt->rl, want_px, cam_world);
        rt->last.cam_world = cam_world;
        rt->dirty.heights = true;
        rt->dirty.env = true;
        rt->dirty.statics = true;
        rt->dirty.dyn = true;
    }
    if (cam_changed && (!f64_is_pos(rt->last.wall_ppc) ||
        fabs(opts.wall_ppc - rt->last.wall_ppc) > 0.25 * rt->last.wall_ppc))
    {
        rt->dirty.walls = true;
    }
    return true;
}


// -----------------------------------------------------------------------------
// walls
// -----------------------------------------------------------------------------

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

static struct render_light_wall editor_light_convert_wall(const struct map_light_wall *w)
{
    bool is_solid = rgba_eq(w->tint, rgba_black()) && w->opacity >= 0.999f;
    struct rgba eff_tint = is_solid
        ? w->tint : editor_light_scale_glass(w->tint, w->opacity);
    return (struct render_light_wall) {
        .a = w->a,
        .b = w->b,
        .height = w->height,
        .tint = eff_tint,
        .opacity = 1.0f,
        .bleed = w->bleed,
    };
}

static void editor_light_sync_walls_to(
        struct editor_light_rt *rt, const struct map_level *lvl,
        double tol, double wall_ppc, bool use_cache)
{
    locus_cleanup(arr_cleanup) map_light_wall_arr walls = {0};
    map_level_extract_lights(lvl, true, tol, &walls);

    if (use_cache) render_light_cache_walls_clear(rt->cache);
    else           render_light_walls_clear(rt->rl);

    for (size_t i = 0; i < walls.len; ++i) {
        if (walls.v[i].opacity <= 0.0f) continue;
        struct render_light_wall w = editor_light_convert_wall(&walls.v[i]);
        if (use_cache) render_light_cache_wall(rt->cache, w);
        else           render_light_wall(rt->rl, w);
    }
    rt->last.wall_ppc = wall_ppc;
    rt->dirty.walls = false;
}


// -----------------------------------------------------------------------------
// env, composite & sources
// -----------------------------------------------------------------------------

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

static struct render_light_env editor_light_build_env(
        const struct map_level *lvl,
        const struct render_target *roof_mask,
        struct render_proj roof_area,
        uint64_t roof_gen)
{
    const struct map_light_env *le = &lvl->lighting;
    return (struct render_light_env) {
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
    };
}

static void editor_light_sync_env_to(
        struct editor_light_rt *rt, const struct map_level *lvl, bool use_cache)
{
    struct render_light_env env = editor_light_build_env(
            lvl, rt->roof.active ? rt->roof.mask : nullptr,
            rt->roof.area, rt->roof.active ? rt->roof.gen : 0U);
    if (use_cache) render_light_cache_set_env(rt->cache, env);
    else           render_light_set_env(rt->rl, env);
    rt->last.env = lvl->lighting;
    rt->last.has_env = true;
    rt->last.roof_height = env.roof_height;
    rt->dirty.env = false;
}

static struct render_light_composite_opts editor_light_comp_opts(const struct map_light_env *le)
{
    return (struct render_light_composite_opts) {
        .exposure = le->grade.exposure,
        .shoulder_knee = le->grade.knee,
        .shadow_desat = le->grade.shadow_desat,
        .shadow_floor = le->grade.shadow_floor,
        .band_soft = le->grade.band_soft,
        .style_bands = le->grade.bands,
        .scope = (enum render_light_band_scope) le->grade.scope,
    };
}

static void editor_light_composite_rt(
        render_layer layer,
        const struct editor_light_rt *rt,
        const struct render_target *albedo,
        struct rect area,
        const struct map_light_env *le)
{
    struct render_light_composite_opts opts = editor_light_comp_opts(le);
    if (rt->cache) render_light_cache_composite(layer, rt->cache, albedo, area, opts);
    else           render_light_composite(layer, rt->rl, albedo, area, opts);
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

static void editor_light_push_sources(
        struct editor_light_rt *rt, const struct map_level *lvl,
        struct bbox pad_bbox, bool allow_pick,
        bool rebuild_statics, bool rebuild_dyn, bool use_cache)
{
    if (rebuild_statics) {
        if (use_cache) render_light_cache_srcs_clear(rt->cache);
        else           render_light_srcs_clear(rt->rl);
    }
    if (rebuild_dyn) {
        if (use_cache) render_light_cache_dyn_clear(rt->cache);
        else           render_light_dyn_clear(rt->rl);
    }

    const struct map_light_env *env = &lvl->lighting;
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        if (!l->enabled || !(l->intensity > 0.0f)) continue;
        if (!use_cache && !editor_light_in_bbox(l, pad_bbox)) continue;

        bool is_dyn = (l->id == rt->dyn_light_id);
        if ((is_dyn && !rebuild_dyn) || (!is_dyn && !rebuild_statics)) continue;

        struct assets_tex cookie = editor_light_resolve_cookie(l, allow_pick, nullptr, nullptr);
        struct render_light_src src = editor_light_make_src(l, env, cookie);
        if (use_cache) {
            if (is_dyn) render_light_cache_dyn_add(rt->cache, src);
            else        render_light_cache_add(rt->cache, src);
        }
        else {
            if (is_dyn) render_light_dyn_add(rt->rl, src);
            else        render_light_add(rt->rl, src);
        }
    }
    rt->dirty.statics = false;
    rt->dirty.dyn = false;
}

static void editor_light_sync_sources_to(
        struct editor_light_rt *rt, const struct map_level *lvl,
        struct bbox pad_bbox, bool allow_pick, bool track_async, bool use_cache)
{
    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_tex_gen(db) : 0U;
    uint64_t pick_gen = allow_pick ? session_pick_gen() : 0U;
    if (!rt->dirty.statics && !rt->dirty.dyn && !rt->last.src.pending &&
        tex_gen == rt->last.src.tex_gen && pick_gen == rt->last.src.pick_gen &&
        !rt->pending_light.all && !bbox_valid(rt->pending_light.box))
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
        if (!use_cache && !editor_light_in_bbox(l, pad_bbox)) continue;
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
        if (use_cache) render_light_cache_invalidate_all(rt->cache, false);
    }
    if (statics_hash != rt->last.src.statics_hash) {
        rebuild_statics = true;
        rt->last.src.statics_hash = statics_hash;
        if (use_cache) {
            if (rt->pending_light.all) {
                render_light_cache_invalidate_all(rt->cache, false);
            }
            else if (bbox_valid(rt->pending_light.box) && !bbox_empty(rt->pending_light.box)) {
                render_light_cache_invalidate_box(rt->cache, rt->pending_light.box, false);
            }
        }
    }
    rt->pending_light = (typeof(rt->pending_light)) {0};

    if (rebuild_statics || rebuild_dyn) {
        editor_light_push_sources(
                rt, lvl, pad_bbox, allow_pick, rebuild_statics, rebuild_dyn, use_cache);
    }

    rt->last.src.tex_gen = db ? assets_db_tex_gen(db) : 0U;
    rt->last.src.pick_gen = pick_gen;
    rt->last.src.pending = any_pending;
    if (any_pending && track_async) engine_redraw();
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
                rt->rl, editor_light_make_opts(ctx->lvl, rt->last.vp, cam_world, opts.quality));
        rt->dirty.quality = false;
    }
    if (rt->dirty.roof) editor_light_sync_roof(ctx->ed, rt, ctx->lvl);
    if (rt->dirty.walls) {
        editor_light_sync_walls_to(
                rt, ctx->lvl, editor_curve_tol(opts.wall_ppc), opts.wall_ppc, false);
    }

    struct render_proj pad_area = render_light_pad_area(rt->rl);
    struct bbox pad_bbox = (f64_is_pos(pad_area.w) && f64_is_pos(pad_area.h))
        ? make_bbox(pad_area.x, pad_area.y, pad_area.x + pad_area.w, pad_area.y + pad_area.h)
        : bbox_nil();
    if (opts.track_async)
        (void) editor_light_check_heights_tex(rt, ctx->m, ctx->lvl, pad_bbox, opts.allow_pick);
    if (rt->dirty.heights) editor_light_sync_heights(ctx->ed, rt, ctx->m, ctx->lvl);
    if (rt->dirty.env)     editor_light_sync_env_to(rt, ctx->lvl, false);
    editor_light_sync_sources_to(
            rt, ctx->lvl, pad_bbox, opts.allow_pick, opts.track_async, false);

    render_light_solve(rt->rl);
    return true;
}
