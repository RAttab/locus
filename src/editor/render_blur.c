/* render_blur.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// 1.5x overscan world-anchored below-level blur cache (backed by a lazy
// 32-layer render_light_cache on multi-level maps) and untiled export blur.


static void editor_render_level_albedo(
        const struct editor_render_ctx *, struct editor_light_rt *,
        const struct session_pick_preview *, bool draw_well);
static void editor_render_level_unlit(
        const struct editor_render_ctx *, render_layer, struct editor_level_render_opts);


// -----------------------------------------------------------------------------
// lifecycle & session invalidation
// -----------------------------------------------------------------------------

void editor_blur_free(struct editor *ed)
{
    if (!ed) return;
    render_target_free(ed->blur.dst);
    render_target_free(ed->blur.scratch);
    editor_light_rt_free(&ed->blur.light);
    ed->blur = (typeof(ed->blur)) {0};
}

static void editor_blur_invalidate(struct editor *ed)
{
    if (!ed) return;
    ed->blur.cache.valid = false;
    if (ed->blur.light.rl || ed->blur.light.cache) {
        editor_light_dirty_all(&ed->blur.light);
        if (ed->blur.light.cache)
            render_light_cache_invalidate_all(ed->blur.light.cache, true);
    }
}

static void editor_blur_on_session_edit(
        struct editor *ed, map_id below_id, const struct session_light_edit *e)
{
    bool hit_blur = (e->level_id == map_id_nil) ||
        (below_id != map_id_nil && e->level_id == below_id) ||
        (ed->blur.cache.valid && e->level_id == ed->blur.cache.lvl_id);
    if (!hit_blur) return;

    if (e->domains & session_light_dom_global) {
        editor_blur_invalidate(ed);
        return;
    }
    if (e->domains == session_light_dom_none) return;

    ed->blur.cache.valid = false;
    if (ed->blur.light.cache || ed->blur.light.rl) {
        const struct map *m = session_map();
        const struct map_level *blvl = (m && ed->blur.cache.lvl_id)
            ? map_level_c(m, ed->blur.cache.lvl_id)
            : (m && below_id ? map_level_c(m, below_id) : nullptr);
        editor_light_invalidate_edit(&ed->blur.light, m, blvl, e, false);
    }
}


// -----------------------------------------------------------------------------
// targets & level rendering
// -----------------------------------------------------------------------------

static struct dim editor_blur_half_vp(struct rect area, struct engine_scale sc)
{
    return make_dim(
            locus_max((unit) 1, (unit) lround(0.5 * (double) area.w * sc.x)),
            locus_max((unit) 1, (unit) lround(0.5 * (double) area.h * sc.y)));
}

struct editor_blur_geom
{
    struct dim half, margin, ov_vp;
};

static struct editor_blur_geom editor_blur_overscan_geom(
        struct rect area, struct engine_scale sc)
{
    struct dim half = editor_blur_half_vp(area, sc);
    struct dim margin = make_dim((half.w + 3) / 4, (half.h + 3) / 4);
    return (struct editor_blur_geom) {
        .half = half,
        .margin = margin,
        .ov_vp = make_dim(half.w + 2 * margin.w, half.h + 2 * margin.h),
    };
}

static struct rect editor_blur_overscan_area(
        struct rect area, struct engine_scale sc)
{
    struct editor_blur_geom g = editor_blur_overscan_geom(area, sc);
    return make_rect(
            0, 0,
            locus_max((unit) 1, (unit) lround((double) g.ov_vp.w / (0.5 * sc.x))),
            locus_max((unit) 1, (unit) lround((double) g.ov_vp.h / (0.5 * sc.y))));
}

static bool editor_blur_ensure(
        struct editor *ed, struct rect area, bool *out_resized)
{
    *out_resized = false;
    struct engine_scale sc = engine_scale();
    struct editor_blur_geom g = editor_blur_overscan_geom(area, sc);
    struct rect ov_area = editor_blur_overscan_area(area, sc);

    bool scale_changed = (sc.x != ed->blur.eng_scale.x || sc.y != ed->blur.eng_scale.y);
    if (!ed->blur.dst || !ed->blur.scratch || scale_changed) {
        render_target_free(ed->blur.dst);
        render_target_free(ed->blur.scratch);
        ed->blur.dst = render_target_alloc((struct render_target_opts) {
            .viewport = g.ov_vp, .area = ov_area, .scale = sc, .fmt = render_target_fmt_srgb8,
        });
        ed->blur.scratch = render_target_alloc((struct render_target_opts) {
            .viewport = g.ov_vp, .area = ov_area, .scale = sc, .fmt = render_target_fmt_srgb8,
        });
        if (!ed->blur.dst || !ed->blur.scratch) {
            render_target_free(ed->blur.dst);
            render_target_free(ed->blur.scratch);
            ed->blur.dst = nullptr;
            ed->blur.scratch = nullptr;
            return false;
        }
        ed->blur.vp = g.ov_vp;
        ed->blur.eng_scale = sc;
        *out_resized = true;
        return true;
    }

    if (ed->blur.vp.w != g.ov_vp.w || ed->blur.vp.h != g.ov_vp.h ||
        !rect_eq(render_target_area(ed->blur.dst), ov_area))
    {
        render_target_resize(ed->blur.dst, g.ov_vp, ov_area);
        render_target_resize(ed->blur.scratch, g.ov_vp, ov_area);
        ed->blur.vp = g.ov_vp;
        *out_resized = true;
    }
    return true;
}

static const struct map_level *editor_blur_below_level(const struct editor_render_ctx *ctx)
{
    const struct map_level *lvl = ctx ? ctx->lvl : nullptr;
    if (!lvl || !strbuf_empty(&lvl->bg.asset.uri) || !lvl->bg.blur_below ||
        ctx->vis.frame.w <= 0 || ctx->vis.frame.h <= 0)
    {
        return nullptr;
    }
    size_t lvl_ix = map_level_index(ctx->m, lvl->id);
    if (lvl_ix == 0 || lvl_ix == SIZE_MAX) return nullptr;
    return &ctx->m->levels.v[lvl_ix - 1];
}

struct editor_blur_render_opts
{
    struct render_target *dst;
    struct render_target *scratch;
    struct editor_light_rt *light;
    struct editor_light_sync_opts light_opts;
    struct render_proj world_proj;
    double ppc;
    bool lit;
    bool use_cache;
};

static bool editor_render_below_level(
        const struct editor_render_ctx *ctx,
        const struct map_level *below_lvl,
        struct editor_blur_render_opts opts)
{
    struct editor_render_ctx below = *ctx;
    below.lvl = below_lvl;
    below.area = render_target_area(opts.dst);
    below.world_proj = opts.world_proj;
    below.ppc = opts.ppc;
    below.tol = editor_curve_tol(opts.ppc);
    below.pass = editor_ent_lit_albedo;
    below.draw_overlays = false;
    below.use_proj_px = true;
    editor_ctx_init_vis(&below, nullptr);

    if (opts.lit) {
        bool ok = opts.use_cache
            ? editor_light_sync_cache(&below, opts.light, opts.light_opts)
            : editor_light_sync_rt(&below, opts.light, opts.light_opts);
        if (!ok) return false;
        editor_render_level_albedo(&below, opts.light, nullptr, true);

        render_target_begin(opts.dst, rgba_nil());
        {
            render_layer bl = render_layer_push(1);
            editor_light_composite_rt(
                    bl, opts.light, opts.light->albedo, below.area, &below_lvl->lighting);
            render_layer_pop();
        }
        render_target_end();
    }
    else {
        render_target_begin(opts.dst, rgba_nil());
        {
            render_layer bl = render_layer_push(editor_level_layers);
            editor_render_level_unlit(&below, bl, (struct editor_level_render_opts) {
                .pass = editor_ent_lit_albedo,
                .draw_well = true,
            });
            render_layer_pop();
        }
        render_target_end();
    }

    engine_perf_scope(engine_perf_stage_blur_below, true);
    render_target_blur(opts.dst, opts.dst, opts.scratch, editor_st.canvas.blur.radius);
    return render_target_tex(opts.dst) != 0;
}

static struct uv editor_blur_sub_uv(
        struct render_proj cam_world, struct render_proj blur_world)
{
    double rx0 = (cam_world.x - blur_world.x) / blur_world.w;
    double ry0 = (cam_world.y - blur_world.y) / blur_world.h;
    double rx1 = (cam_world.x + cam_world.w - blur_world.x) / blur_world.w;
    double ry1 = (cam_world.y + cam_world.h - blur_world.y) / blur_world.h;
    return make_uv((float) rx0, (float) (1.0 - ry0), (float) rx1, (float) (1.0 - ry1));
}

struct editor_blur_key
{
    const struct map_level *below_lvl;
    struct render_proj cam_world;
    double cur_ppc;
    struct engine_scale sc;
    struct editor_light_tier_params q;
    uint64_t tex_gen;
    bool lit;
    bool assets_pending;
};

static bool editor_blur_cache_hit(
        const struct editor_render_ctx *ctx, const struct editor_blur_key *key)
{
    struct editor *ed = ctx->ed;
    if (!ed->blur.cache.valid || !render_target_tex(ed->blur.dst)) return false;
    bool stale_assets = ed->blur.cache.had_pending &&
                        (key->tex_gen != ed->blur.cache.tex_gen || !key->assets_pending);
    if (stale_assets ||
        ed->blur.cache.m != ctx->m ||
        ed->blur.cache.lvl_id != key->below_lvl->id ||
        !rect_eq(ed->blur.cache.area, ctx->area) ||
        ed->blur.cache.eng_scale.x != key->sc.x ||
        ed->blur.cache.eng_scale.y != key->sc.y ||
        ed->blur.cache.lighting != key->lit ||
        (key->lit && !editor_light_tier_params_eq(ed->blur.cache.q, key->q)))
    {
        return false;
    }

    if (!(ed->blur.cache.blur.ppc > 0.0) || !(ed->blur.cache.ppc > 0.0))
        return false;

    struct render_proj bw = ed->blur.cache.blur.world;
    double pad = -(double) editor_st.canvas.blur.radius / ed->blur.cache.blur.ppc;
    struct bbox safe = bbox_pad(make_bbox(bw.x, bw.y, bw.x + bw.w, bw.y + bw.h), pad);
    if (key->cam_world.x < safe.x0 || key->cam_world.y < safe.y0 ||
        key->cam_world.x + key->cam_world.w > safe.x1 ||
        key->cam_world.y + key->cam_world.h > safe.y1)
    {
        return false;
    }

    if (fabs(key->cur_ppc - ed->blur.cache.ppc) <= 1e-6 * ed->blur.cache.ppc)
        return true;
    if (fabs(key->cur_ppc - ed->blur.cache.ppc) <= 0.20 * ed->blur.cache.ppc)
        return engine_wake_pending(ed->blur.zoom_ts, 120ULL * sys_msec, sys_now());
    return false;
}

static bool editor_prepare_below_blur(
        const struct editor_render_ctx *ctx, bool lit,
        struct editor_light_tier_params q, struct uv *out_uv)
{
    *out_uv = uv_fbo();
    const struct map_level *below_lvl = editor_blur_below_level(ctx);
    if (!below_lvl) return false;

    struct editor *ed = ctx->ed;
    bool resized = false;
    if (!editor_blur_ensure(ed, ctx->area, &resized)) return false;

    struct render_proj cam_world = editor_light_cam_world(ctx->area);
    struct engine_scale sc = engine_scale();
    struct editor_light_tier_params use_q = lit ? q : (struct editor_light_tier_params) {0};
    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_canvas_tex_gen(db) : 0U;
    bool assets_pending = db && assets_db_canvas_pending(db);

    double cur_ppc = editor_px_per_cell();
    if (fabs(cur_ppc - ed->blur.last_zoom_ppc) > 1e-6) {
        ed->blur.last_zoom_ppc = cur_ppc;
        ed->blur.zoom_ts = sys_now();
    }

    struct editor_blur_key key = {
        .below_lvl = below_lvl,
        .cam_world = cam_world,
        .cur_ppc = cur_ppc,
        .sc = sc,
        .q = use_q,
        .tex_gen = tex_gen,
        .lit = lit,
        .assets_pending = assets_pending,
    };
    if (!resized && editor_blur_cache_hit(ctx, &key)) {
        *out_uv = editor_blur_sub_uv(cam_world, ed->blur.cache.blur.world);
        return true;
    }

    engine_perf_scope_exclusive(engine_perf_stage_blur_below, true);
    engine_perf_count_light_domain(engine_perf_light_blur);

    struct editor_blur_geom g = editor_blur_overscan_geom(ctx->area, sc);
    double tx_w = cam_world.w / (double) g.half.w;
    double tx_h = cam_world.h / (double) g.half.h;
    struct render_proj blur_world = make_render_proj(
            cam_world.x - (double) g.margin.w * tx_w,
            cam_world.y - (double) g.margin.h * tx_h,
            (double) g.ov_vp.w * tx_w,
            (double) g.ov_vp.h * tx_h);

    bool ok = editor_render_below_level(ctx, below_lvl, (struct editor_blur_render_opts) {
        .dst = ed->blur.dst,
        .scratch = ed->blur.scratch,
        .light = &ed->blur.light,
        .light_opts = {
            .eng_scale = sc, .vp_scale = 0.5, .wall_ppc = cur_ppc,
            .quality = use_q, .allow_pick = false, .track_async = true,
            .cache_layers = 32U, .sync_cache = true,
        },
        .world_proj = blur_world,
        .ppc = cur_ppc,
        .lit = lit,
        .use_cache = true,
    });

    uint64_t end_tex_gen = db ? assets_db_canvas_tex_gen(db) : 0U;
    bool pending = (db && assets_db_canvas_pending(db)) ||
                   (lit && (ed->blur.light.last.src.pending ||
                            ed->blur.light.last.heights.pending ||
                            ed->blur.light.heights_pending_bake));
    ed->blur.render_count++;
    ed->blur.cache = (typeof(ed->blur.cache)) {
        .m = ctx->m,
        .lvl_id = below_lvl->id,
        .area = ctx->area,
        .cam_world = cam_world,
        .blur = { .world = blur_world, .ppc = (double) ed->blur.vp.w / blur_world.w },
        .eng_scale = sc,
        .tex_gen = end_tex_gen,
        .ppc = cur_ppc,
        .q = use_q,
        .lighting = lit,
        .had_pending = pending,
        .valid = ok,
    };

    *out_uv = editor_blur_sub_uv(cam_world, blur_world);
    return ok;
}

static bool editor_export_blur_below(
        const struct editor_render_ctx *ctx,
        bool show_lighting,
        struct render_target **out_dst,
        struct uv *out_uv)
{
    *out_dst = nullptr;
    *out_uv = uv_fbo();
    const struct map_level *below_lvl = editor_blur_below_level(ctx);
    if (!below_lvl) return false;

    struct engine_scale sc = { 1.0f, 1.0f };
    struct dim half_vp = editor_blur_half_vp(ctx->area, sc);
    unit margin = (unit) ceil(3.0 * (double) editor_st.canvas.blur.radius);
    struct dim ov_vp = make_dim(half_vp.w + 2 * margin, half_vp.h + 2 * margin);
    struct rect ov_area = make_rect(
            0, 0,
            locus_max((unit) 1, (unit) lround((double) ov_vp.w / 0.5)),
            locus_max((unit) 1, (unit) lround((double) ov_vp.h / 0.5)));

    double tx_w = ctx->world_proj.w / (double) half_vp.w;
    double tx_h = ctx->world_proj.h / (double) half_vp.h;
    struct render_proj blur_world = make_render_proj(
            ctx->world_proj.x - (double) margin * tx_w,
            ctx->world_proj.y - (double) margin * tx_h,
            (double) ov_vp.w * tx_w,
            (double) ov_vp.h * tx_h);

    struct render_target *dst = render_target_alloc((struct render_target_opts) {
        .viewport = ov_vp,
        .area = ov_area,
        .scale = sc,
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *scratch = render_target_alloc((struct render_target_opts) {
        .viewport = ov_vp,
        .area = ov_area,
        .scale = sc,
        .fmt = render_target_fmt_srgb8,
    });
    if (!dst || !scratch) {
        render_target_free(dst);
        render_target_free(scratch);
        return false;
    }

    struct editor_light_rt light_rt = {0};
    bool ok = editor_render_below_level(ctx, below_lvl, (struct editor_blur_render_opts) {
        .dst = dst,
        .scratch = scratch,
        .light = &light_rt,
        .light_opts = {
            .eng_scale = sc,
            .vp_scale = 0.5,
            .wall_ppc = ctx->ppc,
            .quality = editor_light_oracle_quality(),
            .allow_pick = false,
            .track_async = false,
        },
        .world_proj = blur_world,
        .ppc = ctx->ppc,
        .lit = show_lighting,
        .use_cache = false,
    });
    editor_light_rt_free(&light_rt);
    render_target_free(scratch);

    if (!ok) {
        render_target_free(dst);
        return false;
    }
    *out_dst = dst;
    *out_uv = editor_blur_sub_uv(ctx->world_proj, blur_world);
    return true;
}
