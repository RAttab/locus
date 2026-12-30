/* render.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers & blur targets
// -----------------------------------------------------------------------------

void editor_blur_free(struct editor *ed)
{
    if (!ed) return;
    render_target_free(ed->blur.dst);
    render_target_free(ed->blur.scratch);
    editor_light_rt_free(&ed->blur.light);
    ed->blur = (typeof(ed->blur)) {0};
}

static struct dim editor_blur_half_vp(struct rect area, struct engine_scale sc)
{
    return make_dim(
            locus_max((unit) 1, (unit) lround(0.5 * (double) area.w * sc.x)),
            locus_max((unit) 1, (unit) lround(0.5 * (double) area.h * sc.y)));
}

static bool editor_blur_ensure(struct editor *ed, struct rect area)
{
    struct engine_scale sc = engine_scale();
    struct dim half_vp = editor_blur_half_vp(area, sc);

    bool scale_changed = (sc.x != ed->blur.eng_scale.x || sc.y != ed->blur.eng_scale.y);
    if (!ed->blur.dst || !ed->blur.scratch || scale_changed) {
        render_target_free(ed->blur.dst);
        render_target_free(ed->blur.scratch);
        ed->blur.dst = render_target_alloc((struct render_target_opts) {
            .viewport = half_vp, .area = area, .scale = sc, .fmt = render_target_fmt_srgb8,
        });
        ed->blur.scratch = render_target_alloc((struct render_target_opts) {
            .viewport = half_vp, .area = area, .scale = sc, .fmt = render_target_fmt_srgb8,
        });
        if (!ed->blur.dst || !ed->blur.scratch) {
            render_target_free(ed->blur.dst);
            render_target_free(ed->blur.scratch);
            ed->blur.dst = nullptr;
            ed->blur.scratch = nullptr;
            return false;
        }
        ed->blur.vp = half_vp;
        ed->blur.eng_scale = sc;
        return true;
    }

    if (ed->blur.vp.w != half_vp.w || ed->blur.vp.h != half_vp.h ||
        !rect_eq(render_target_area(ed->blur.dst), area))
    {
        render_target_resize(ed->blur.dst, half_vp, area);
        render_target_resize(ed->blur.scratch, half_vp, area);
        ed->blur.vp = half_vp;
    }
    return true;
}

static struct bbox editor_vis_world(const struct map *m, struct rect vis_frame)
{
    struct pt a = editor_screen_to_world(make_pos(vis_frame.x, vis_frame.y));
    struct pt b = editor_screen_to_world(make_pos(vis_frame.x + vis_frame.w, vis_frame.y + vis_frame.h));
    struct bbox world = make_bbox(a.x, a.y, b.x, b.y);
    struct bbox bounds = map_grid_bounds(&m->grid);
    return make_bbox(
            locus_max(world.x0, bounds.x0), locus_max(world.y0, bounds.y0),
            locus_min(world.x1, bounds.x1), locus_min(world.y1, bounds.y1));
}

static void editor_ctx_init_vis(struct editor_render_ctx *ctx, struct rect *opt_frame)
{
    struct bbox bounds = map_grid_bounds(&ctx->m->grid);
    struct pos fp0 = editor_ctx_world_to_screen(ctx, make_pt(bounds.x0, bounds.y0));
    struct pos fp1 = editor_ctx_world_to_screen(ctx, make_pt(bounds.x1, bounds.y1));
    struct rect frame = make_rect(
            fp0.x, fp0.y,
            locus_max(fp1.x - fp0.x, (unit) 0),
            locus_max(fp1.y - fp0.y, (unit) 0));
    ctx->vis.frame = rect_intersect(ctx->area, frame);
    if (opt_frame) *opt_frame = frame;

    if (ctx->use_proj_px) {
        ctx->vis.world = make_bbox(
                locus_max(ctx->world_proj.x, bounds.x0),
                locus_max(ctx->world_proj.y, bounds.y0),
                locus_min(ctx->world_proj.x + ctx->world_proj.w, bounds.x1),
                locus_min(ctx->world_proj.y + ctx->world_proj.h, bounds.y1));
    }
    else {
        ctx->vis.world = editor_vis_world(ctx->m, ctx->vis.frame);
    }
}

static struct dim editor_pill_dim(const struct editor_pill_style *s, struct str text)
{
    struct dim td = font_measure(s->font, text);
    return make_dim(td.w + s->pad.w * 2, td.h + s->pad.h * 2);
}

static void editor_draw_pill(
        render_layer layer_bg, render_layer layer_fg,
        struct pos p, struct str text, const struct editor_pill_style *s)
{
    struct dim d = editor_pill_dim(s, text);
    struct rect box = make_rect(p.x, p.y, d.w, d.h);
    render_rect(layer_bg, box, (struct render_rect_opts) {
        .fill = s->bg,
        .stroke = s->border.color,
        .stroke_width = s->border.width,
        .radius = s->radius,
    });
    render_text(layer_fg, s->font, make_pos(box.x + s->pad.w, box.y + s->pad.h), text,
            (struct render_text_opts) { .fg = s->fg });
}


// -----------------------------------------------------------------------------
// level background & grid rendering
// -----------------------------------------------------------------------------

static void editor_render_bg_missing_tile(
        render_layer layer, struct rect dst, struct rgba tint)
{
    editor_render_missing_rect(layer, dst, 0.0f, 0.0f, tint.a);
    struct rgba hatch = editor_st.missing.hatch.color;
    hatch.a = editor_scale_alpha(hatch.a, tint.a);
    struct render_line_opts lopts = {
        .a_fg = hatch,
        .width = editor_st.missing.hatch.width,
        .cap = render_cap_butt,
    };
    render_line(layer, (struct line) {
        make_pos(dst.x, dst.y), make_pos(dst.x + dst.w, dst.y + dst.h),
    }, lopts);
    render_line(layer, (struct line) {
        make_pos(dst.x + dst.w, dst.y), make_pos(dst.x, dst.y + dst.h),
    }, lopts);
}

static bool editor_render_bg_tex(
        const struct editor_render_ctx *ctx,
        render_layer layer,
        asset_id aid,
        struct str uri,
        uint32_t asset_w,
        uint32_t asset_h,
        double scale,
        struct rgba tint)
{
    struct bbox vis_world = ctx->vis.world;
    if (!uri.len || bbox_empty(vis_world)) return false;

    struct assets_db *db = session_assets_db();
    if (!db) return false;

    asset_id id = aid ? aid : assets_uri_id(uri);
    struct assets_tex tex = assets_db_tex_get(db, id);
    if (!tex.tex) tex = assets_db_thumb_get(db, id, 0U);
    struct assets_info info = {0};
    bool missing = (!tex.tex && id && !assets_db_info(db, id, &info));
    if (!tex.tex && !missing) return false;

    uint32_t px_w = asset_w ? asset_w : (tex.w ? tex.w : (uint32_t) map_asset_ppc);
    uint32_t px_h = asset_h ? asset_h : (tex.h ? tex.h : (uint32_t) map_asset_ppc);

    double tile_w = locus_max(((double) px_w / map_asset_ppc) * scale, 0.1);
    double tile_h = locus_max(((double) px_h / map_asset_ppc) * scale, 0.1);
    if (!f64_is_pos(tile_w) || !f64_is_pos(tile_h))
        return false;

    while (((vis_world.x1 - vis_world.x0) / tile_w) *
           ((vis_world.y1 - vis_world.y0) / tile_h) > 4096.0)
    {
        tile_w *= 2.0;
        tile_h *= 2.0;
        if (!f64_all_finite(tile_w, tile_h)) return false;
    }

    int64_t c0 = (int64_t) floor(vis_world.x0 / tile_w);
    int64_t c1 = (int64_t) floor(vis_world.x1 / tile_w);
    int64_t r0 = (int64_t) floor(vis_world.y0 / tile_h);
    int64_t r1 = (int64_t) floor(vis_world.y1 / tile_h);

    for (int64_t r = r0; r <= r1; ++r) {
        for (int64_t c = c0; c <= c1; ++c) {
            double x0 = (double) c * tile_w;
            double y0 = (double) r * tile_h;
            double x1 = (double) (c + 1) * tile_w;
            double y1 = (double) (r + 1) * tile_h;
            if (!f64_all_finite(x0, y0) || !f64_all_finite(x1, y1)) continue;

            struct pos p0 = editor_ctx_world_to_screen(ctx, make_pt(x0, y0));
            struct pos p1 = editor_ctx_world_to_screen(ctx, make_pt(x1, y1));
            struct rect dst = make_rect(
                    p0.x, p0.y,
                    locus_max(p1.x - p0.x, (unit) 1), locus_max(p1.y - p0.y, (unit) 1));
            if (missing) {
                editor_render_bg_missing_tile(layer, dst, tint);
            }
            else {
                render_tex(layer, tex.tex, dst, (struct render_tex_opts) {
                    .tint = tint, .uv = tex.uv,
                });
            }
        }
    }
    return true;
}

static void editor_render_square_grid(
        render_layer layer, const struct editor_render_ctx *ctx, const struct map_grid *g)
{
    double s = (ctx && ctx->use_proj_px) ? ctx->ppc : editor_px_per_cell();
    bool is_pt_grid = (g->line == map_grid_line_crosshair || g->line == map_grid_line_dots);
    double min_px = is_pt_grid ? 12.0 : 8.0;

    int32_t step = 1;
    while ((double) step * s < min_px && step < 1024) step *= 2;

    float width = (g->line == map_grid_line_dots)
        ? (float) editor_st.canvas.grid.dot_sz
        : editor_st.canvas.grid.width;
    float mark = (g->line == map_grid_line_crosshair)
        ? (float) locus_bound(llround(s * (double) step * 0.14), 2, 6)
        : 0.6f;
    enum render_grid_style style = render_grid_solid;
    if (g->line == map_grid_line_dashed)         style = render_grid_dashed;
    else if (g->line == map_grid_line_dots)      style = render_grid_dots;
    else if (g->line == map_grid_line_crosshair) style = render_grid_crosshair;

    // Exclude outer map-border grid lines/marks (c == 0/w, r == 0/h) by insetting
    // the full map frame before clipping against the visible viewport.
    struct pos fp0 = editor_ctx_world_to_screen(ctx, make_pt(0.0, 0.0));
    struct pos fp1 = editor_ctx_world_to_screen(ctx, make_pt((double) g->w, (double) g->h));
    unit pad = (g->line == map_grid_line_crosshair)
        ? ((unit) mark + 1)
        : ((g->line == map_grid_line_dots)
            ? (editor_st.canvas.grid.dot_sz / 2 + 1)
            : (unit) ceilf(width));
    struct rect inner = make_rect(
            fp0.x + pad, fp0.y + pad,
            locus_max(fp1.x - fp0.x - 2 * pad, (unit) 0),
            locus_max(fp1.y - fp0.y - 2 * pad, (unit) 0));
    struct rect dst = rect_intersect(ctx->vis.frame, inner);
    if (dst.w <= 0 || dst.h <= 0) return;

    render_grid(layer, dst, (struct render_grid_opts) {
        .color = g->color,
        .origin = editor_ctx_world_to_screen_pt(ctx, make_pt(0.0, 0.0)),
        .step = (double) step * s,
        .width = width,
        .mark = mark,
        .style = style,
    });
}

static void editor_draw_grid_mark(
        render_layer layer, const struct map_grid *g, struct pos p, unit arm)
{
    if (g->line == map_grid_line_dots) {
        unit sz = editor_st.canvas.grid.dot_sz;
        render_rect(layer, make_rect(p.x - sz / 2, p.y - sz / 2, sz, sz),
                (struct render_rect_opts) { .fill = g->color });
        return;
    }

    struct render_line_opts lopts = {
        .a_fg = g->color, .width = editor_st.canvas.grid.width, .cap = render_cap_butt,
    };
    render_line(layer, (struct line) { make_pos(p.x - arm, p.y), make_pos(p.x + arm, p.y) }, lopts);
    render_line(layer, (struct line) { make_pos(p.x, p.y - arm), make_pos(p.x, p.y + arm) }, lopts);
}

static void editor_draw_hex_edge(
        render_layer layer, const struct editor_render_ctx *ctx,
        const struct map_grid *g, struct pt a_w, struct pt b_w)
{
    struct render_line_opts lopts = {
        .a_fg = g->color, .width = editor_st.canvas.grid.width, .cap = render_cap_butt,
    };
    if (g->line == map_grid_line_dashed) {
        struct pt da = pt_lerp(a_w, b_w, 0.2);
        struct pt db = pt_lerp(a_w, b_w, 0.8);
        render_line(layer, (struct line) {
            editor_ctx_world_to_screen(ctx, da),
            editor_ctx_world_to_screen(ctx, db),
        }, lopts);
        return;
    }
    render_line(layer, (struct line) {
        editor_ctx_world_to_screen(ctx, a_w),
        editor_ctx_world_to_screen(ctx, b_w),
    }, lopts);
}

static void editor_render_hex_grid(
        render_layer layer, const struct editor_render_ctx *ctx, const struct map_grid *g)
{
    double s = (ctx && ctx->use_proj_px) ? ctx->ppc : editor_px_per_cell();
    if (s < 8.0) return;

    struct bbox vis = ctx->vis.world;
    // `vis` is already clipped to the map frame [0, g->w] x [0, g->h] (and scissored
    // to `vis_frame`). Hex cells pack at sqrt(3)/2 along the staggered axis and overhang
    // by 0.5 on odd rows/cols, so cover the visible cell range without clamping to [0, g->w/h).
    struct map_cell tl = map_grid_pt_to_cell(g, make_pt(vis.x0, vis.y0));
    struct map_cell br = map_grid_pt_to_cell(g, make_pt(vis.x1, vis.y1));
    int64_t c0 = (int64_t) tl.col - 2;
    int64_t r0 = (int64_t) tl.row - 2;
    int64_t c1 = (int64_t) br.col + 2;
    int64_t r1 = (int64_t) br.row + 2;
    if (c1 < c0 || r1 < r0) return;
    if ((c1 - c0 + 1) * (r1 - r0 + 1) > 16384) return;

    unit arm = (unit) locus_bound(llround(s * 0.12), 2, 5);
    for (int64_t row = r0; row <= r1; ++row) {
        for (int64_t col = c0; col <= c1; ++col) {
            struct map_cell cell = make_map_cell((int32_t) col, (int32_t) row);
            if (g->line == map_grid_line_dots || g->line == map_grid_line_crosshair) {
                struct pos p = editor_ctx_world_to_screen(ctx, map_grid_cell_center(g, cell));
                editor_draw_grid_mark(layer, g, p, arm);
                continue;
            }

            struct pt v[6] = {0};
            map_grid_hex_vertices(g, cell, v);
            editor_draw_hex_edge(layer, ctx, g, v[0], v[1]);
            editor_draw_hex_edge(layer, ctx, g, v[1], v[2]);
            editor_draw_hex_edge(layer, ctx, g, v[2], v[3]);
            if (row == r0 || col == c0) editor_draw_hex_edge(layer, ctx, g, v[3], v[4]);
            if (row == r0 || col == c1) editor_draw_hex_edge(layer, ctx, g, v[4], v[5]);
            if (row == r0 || col == c1) editor_draw_hex_edge(layer, ctx, g, v[5], v[0]);
        }
    }
}

static void editor_render_grid(
        render_layer layer, const struct editor_render_ctx *ctx, const struct map_grid *g)
{
    if (!ctx || bbox_empty(ctx->vis.world)) return;
    if (g->kind == map_grid_square) editor_render_square_grid(layer, ctx, g);
    else editor_render_hex_grid(layer, ctx, g);
}

static void editor_render_level_bg(
        const struct editor_render_ctx *ctx,
        render_layer layer,
        const struct session_pick_preview *bg_preview)
{
    if (bg_preview && bg_preview->has_asset) {
        (void) editor_render_bg_tex(
                ctx, layer, bg_preview->asset_id, bg_preview->uri,
                bg_preview->w, bg_preview->h, bg_preview->scale, bg_preview->tint);
    }
    else if (ctx->lvl) {
        (void) editor_render_bg_tex(
                ctx, layer, ctx->lvl->bg.asset.asset_id, strbuf_str(&ctx->lvl->bg.asset.uri),
                ctx->lvl->bg.asset.w, ctx->lvl->bg.asset.h, ctx->lvl->bg.scale, ctx->lvl->bg.tint);
    }
}

struct editor_level_render_opts
{
    const struct render_target *blur_dst;
    const struct session_pick_preview *bg_preview;
    enum editor_ent_pass pass;
    bool draw_well;
    bool show_grid;
    bool show_non_print;
    bool draw_overlays;
};

static void editor_render_level_albedo(
        const struct editor_render_ctx *ctx,
        struct editor_light_rt *rt,
        const struct session_pick_preview *bg_preview,
        bool draw_well)
{
    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_tex_gen(db) : 0U;
    bool assets_pending = db && assets_db_pending(db);
    struct render_proj cam_world = editor_ctx_light_world(ctx);
    struct engine_scale sc = rt->last.eng_scale;
    map_id text_edit_id = !ctx->use_proj_px ? editor_text_edit_entity() : map_id_nil;
    uint64_t pick_gen = !ctx->use_proj_px ? session_pick_gen() : 0U;
    bool has_bg_preview = (bg_preview != nullptr);
    map_id lvl_id = ctx->lvl ? ctx->lvl->id : map_id_nil;

    bool stale_assets = rt->alb.cache.had_pending &&
                        (tex_gen != rt->alb.cache.tex_gen || !assets_pending);
    bool hit = !rt->dirty.albedo &&
               !stale_assets &&
               rt->alb.cache.valid &&
               render_target_tex(rt->albedo) != 0 &&
               rt->alb.cache.m == ctx->m &&
               rt->alb.cache.lvl_id == lvl_id &&
               rt->alb.cache.text_edit_id == text_edit_id &&
               rect_eq(rt->alb.cache.area, ctx->area) &&
               render_proj_eq(rt->alb.cache.cam_world, cam_world) &&
               rt->alb.cache.eng_scale.x == sc.x &&
               rt->alb.cache.eng_scale.y == sc.y &&
               rt->alb.cache.tex_gen == tex_gen &&
               rt->alb.cache.pick_gen == pick_gen &&
               rt->alb.cache.draw_well == draw_well &&
               rt->alb.cache.has_bg_preview == has_bg_preview;
    if (hit) return;

    engine_perf_scope(engine_perf_stage_albedo, true);
    render_target_begin(rt->albedo, rgba_nil());
    if (ctx->vis.frame.w > 0 && ctx->vis.frame.h > 0) {
        render_layer al = render_layer_push(3);
        render_clip_push(ctx->vis.frame);
        if (draw_well) {
            render_rect(al, ctx->vis.frame,
                    (struct render_rect_opts) { .fill = editor_st.canvas.well });
        }
        editor_render_level_bg(ctx, al + 1, bg_preview);

        if (ctx->lvl) {
            struct editor_render_ctx alb = *ctx;
            alb.pass = editor_ent_lit_albedo;
            alb.draw_overlays = false;
            alb.layers = (typeof(alb.layers)) { .base = al + 2, .hi = al + 2, .ov = al + 2 };
            editor_render_entities(&alb);
        }

        render_clip_pop();
        render_layer_pop();
    }
    render_target_end();

    rt->dirty.albedo = false;
    rt->alb.render_count++;
    rt->alb.cache = (typeof(rt->alb.cache)) {
        .m = ctx->m,
        .lvl_id = lvl_id,
        .text_edit_id = text_edit_id,
        .area = ctx->area,
        .cam_world = cam_world,
        .eng_scale = sc,
        .tex_gen = db ? assets_db_tex_gen(db) : 0U,
        .pick_gen = pick_gen,
        .draw_well = draw_well,
        .has_bg_preview = has_bg_preview,
        .had_pending = db && assets_db_pending(db),
        .valid = render_target_tex(rt->albedo) != 0,
    };
}

static void editor_render_level_unlit(
        const struct editor_render_ctx *ctx,
        render_layer base,
        struct editor_level_render_opts opts)
{
    if (ctx->vis.frame.w <= 0 || ctx->vis.frame.h <= 0) return;

    render_clip_push(ctx->vis.frame);
    if (opts.draw_well) {
        render_rect(base, ctx->vis.frame,
                (struct render_rect_opts) { .fill = editor_st.canvas.well });
    }
    if (opts.blur_dst && render_target_tex(opts.blur_dst)) {
        render_target_draw(base + 1, opts.blur_dst, ctx->area,
                (struct render_tex_opts) { .tint = editor_st.canvas.blur.tint });
    }

    editor_render_level_bg(ctx, base + 2, opts.bg_preview);

    if (ctx->lvl) {
        struct editor_render_ctx ectx = *ctx;
        ectx.pass = opts.pass;
        ectx.draw_overlays = opts.draw_overlays;
        ectx.layers = (typeof(ectx.layers)) {
            .base = base + 3, .hi = base + 4, .ov = base + 6,
        };
        editor_render_entities(&ectx);
    }

    if (opts.show_grid)
        editor_render_grid(base + 5, ctx, &ctx->m->grid);

    render_clip_pop();
}

static void editor_render_level_lit_composite(
        const struct editor_render_ctx *ctx,
        const struct editor_light_rt *rt,
        render_layer base,
        struct editor_level_render_opts opts)
{
    bool has_frame = ctx->vis.frame.w > 0 && ctx->vis.frame.h > 0;
    if (opts.blur_dst && render_target_tex(opts.blur_dst) && has_frame) {
        render_clip_push(ctx->vis.frame);
        render_rect(base, ctx->vis.frame,
                (struct render_rect_opts) { .fill = editor_st.canvas.well });
        render_target_draw(base + 1, opts.blur_dst, ctx->area,
                (struct render_tex_opts) { .tint = editor_st.canvas.blur.tint });
        render_clip_pop();
    }

    editor_light_composite(base + 2, rt->rl, rt->albedo, ctx->area, &ctx->lvl->lighting);

    if (has_frame) {
        render_clip_push(ctx->vis.frame);
        if (opts.show_grid)
            editor_render_grid(base + 3, ctx, &ctx->m->grid);

        if (opts.show_non_print || opts.draw_overlays) {
            struct editor_render_ctx scr = *ctx;
            scr.pass = editor_ent_unlit_screen;
            scr.draw_overlays = opts.draw_overlays;
            scr.layers = (typeof(scr.layers)) {
                .base = base + 4, .hi = base + 5, .ov = base + 6,
            };
            editor_render_entities(&scr);
        }
        render_clip_pop();
    }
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
    bool lit;
};

static bool editor_render_below_level(
        const struct editor_render_ctx *ctx,
        const struct map_level *below_lvl,
        struct editor_blur_render_opts opts)
{
    struct editor_render_ctx below = *ctx;
    below.lvl = below_lvl;
    below.pass = editor_ent_lit_albedo;
    below.draw_overlays = false;

    if (opts.lit) {
        if (!editor_light_sync_rt(&below, opts.light, opts.light_opts))
            return false;
        editor_render_level_albedo(&below, opts.light, nullptr, true);

        render_target_begin(opts.dst, rgba_nil());
        {
            render_layer bl = render_layer_push(1);
            editor_light_composite(bl, opts.light->rl, opts.light->albedo,
                    below.area, &below_lvl->lighting);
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

    render_target_blur(opts.dst, opts.dst, opts.scratch, editor_st.canvas.blur.radius);
    return render_target_tex(opts.dst) != 0;
}

static bool editor_prepare_below_blur(const struct editor_render_ctx *ctx, bool lit)
{
    const struct map_level *below_lvl = editor_blur_below_level(ctx);
    if (!below_lvl) return false;

    struct editor *ed = ctx->ed;
    if (!editor_blur_ensure(ed, ctx->area)) return false;

    struct render_proj cam_world = editor_light_cam_world(ctx->area);
    struct engine_scale sc = engine_scale();
    float lscale = lit ? session_light_scale() : 0.0f;
    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_tex_gen(db) : 0U;
    bool assets_pending = db && assets_db_pending(db);
    bool stale_assets = ed->blur.cache.had_pending &&
                        (tex_gen != ed->blur.cache.tex_gen || !assets_pending);

    bool hit = ed->blur.cache.valid &&
               !stale_assets &&
               render_target_tex(ed->blur.dst) != 0 &&
               ed->blur.cache.m == ctx->m &&
               ed->blur.cache.lvl_id == below_lvl->id &&
               rect_eq(ed->blur.cache.area, ctx->area) &&
               render_proj_eq(ed->blur.cache.cam_world, cam_world) &&
               ed->blur.cache.eng_scale.x == sc.x &&
               ed->blur.cache.eng_scale.y == sc.y &&
               ed->blur.cache.lighting == lit &&
               fabsf(ed->blur.cache.light_scale - lscale) <= 1e-6f;
    if (hit) return true;

    engine_perf_scope_exclusive(engine_perf_stage_blur_below, true);
    engine_perf_count_light_domain(engine_perf_light_blur);

    bool ok = editor_render_below_level(ctx, below_lvl, (struct editor_blur_render_opts) {
        .dst = ed->blur.dst,
        .scratch = ed->blur.scratch,
        .light = &ed->blur.light,
        .light_opts = {
            .eng_scale = sc,
            .vp_scale = 0.5,
            .wall_ppc = editor_px_per_cell(),
            .light_scale = lscale,
            .allow_pick = false,
            .track_async = true,
        },
        .lit = lit,
    });

    uint64_t end_tex_gen = db ? assets_db_tex_gen(db) : 0U;
    bool pending = (db && assets_db_pending(db)) ||
                   (lit && (ed->blur.light.last.src.pending ||
                            ed->blur.light.last.heights.pending));
    ed->blur.render_count++;
    ed->blur.cache = (typeof(ed->blur.cache)) {
        .m = ctx->m,
        .lvl_id = below_lvl->id,
        .area = ctx->area,
        .cam_world = cam_world,
        .eng_scale = sc,
        .tex_gen = end_tex_gen,
        .light_scale = lscale,
        .lighting = lit,
        .had_pending = pending,
        .valid = ok,
    };
    return ok;
}


// -----------------------------------------------------------------------------
// overlays: ruler, cursor coords & highlight
// -----------------------------------------------------------------------------

static void editor_render_ruler(
        const struct editor *ed, const struct map *m,
        render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (!session_ruler() || !ed->ruler_drag.has_measure) return;

    const typeof(editor_st.overlay.ruler) *rs = &editor_st.overlay.ruler;
    struct pos sa = editor_world_to_screen(ed->ruler_drag.start);
    struct pos sb = editor_world_to_screen(ed->ruler_drag.end);
    render_line(layer_bg, (struct line) { sa, sb }, (struct render_line_opts) {
        .a_fg = rs->line.color, .width = rs->line.width, .cap = render_cap_round,
    });
    struct render_circle_opts copts = {
        .center = rs->end.fill,
        .stroke = rs->end.stroke.color,
        .stroke_width = rs->end.stroke.width,
    };
    render_circle(layer_bg, sa, rs->end.radius, copts);
    render_circle(layer_bg, sb, rs->end.radius, copts);

    double cells = pt_dist(ed->ruler_drag.start, ed->ruler_drag.end);
    double dist = cells * m->grid.cell.scale;
    locus_cleanup(strbuf_free) struct strbuf lbl = {0};
    if (m->grid.unit == map_unit_cells) {
        strbuf_setf(&lbl, "%.1f cells", cells);
    }
    else {
        struct str u = map_unit_str(m->grid.unit);
        strbuf_setf(&lbl, "%.1f %.*s \xc2\xb7 %.1f cells", dist, str_fmt(u), cells);
    }

    struct dim pd = editor_pill_dim(&rs->pill, strbuf_str(&lbl));
    struct pos lp = make_pos(
            locus_bound((sa.x + sb.x) / 2 + 8, area.x + 4, locus_max(area.x + 4, area.x + area.w - pd.w - 4)),
            locus_bound((sa.y + sb.y) / 2 - pd.h - 8, area.y + 4, locus_max(area.y + 4, area.y + area.h - pd.h - 4)));
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&lbl), &rs->pill);
}

static void editor_render_coords(
        const struct map *m,
        render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (!session_coords_on_cursor()) return;
    struct pos mp = ev_mouse_pos();
    if (chrome_point_occluded(mp) || !rect_contains(area, mp)) return;

    const typeof(editor_st.overlay.coords) *cs = &editor_st.overlay.coords;
    struct render_line_opts copts = {
        .a_fg = cs->cross.color, .width = cs->cross.width, .cap = render_cap_butt,
    };
    render_line(layer_bg, (struct line) { make_pos(mp.x - cs->arm, mp.y), make_pos(mp.x + cs->arm, mp.y) }, copts);
    render_line(layer_bg, (struct line) { make_pos(mp.x, mp.y - cs->arm), make_pos(mp.x, mp.y + cs->arm) }, copts);

    struct map_cell cell = map_grid_pt_to_cell(&m->grid, editor_screen_to_world(mp));
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    map_grid_fmt_cell(cell, &buf);

    struct dim pd = editor_pill_dim(&cs->pill, strbuf_str(&buf));
    struct pos lp = make_pos(
            locus_bound(mp.x + 12, area.x + 4, locus_max(area.x + 4, area.x + area.w - pd.w - 4)),
            locus_bound(mp.y + 12, area.y + 4, locus_max(area.y + 4, area.y + area.h - pd.h - 4)));
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&buf), &cs->pill);
}

static void editor_render_highlight(
        const struct map *m, render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (!session_highlight_active()) return;
    const struct map_layer *layer = map_active_layer((struct map *) m);
    if (!layer) return;

    const struct editor_pill_style *ps = &editor_st.overlay.highlight.pill;
    locus_cleanup(strbuf_free) struct strbuf lbl = {0};
    strbuf_setf(&lbl, "Active: %.*s", str_fmt(strbuf_str(&layer->name)));
    struct dim pd = editor_pill_dim(ps, strbuf_str(&lbl));
    struct pos lp = make_pos(
            locus_max(area.x + 8, area.x + area.w - pd.w - 8),
            area.y + 8);
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&lbl), ps);
}

void editor_canvas_render(struct editor *ed, struct rect area)
{
    struct map *m = session_map();
    if (area.w <= 0 || area.h <= 0 || !m) return;
    editor_brush_gpu_track(ed, m);

    const struct map_level *lvl = map_active_level_c(m);
    struct editor_render_ctx rctx = {
        .ed = ed,
        .m = m,
        .lvl = lvl,
        .area = area,
        .draw_overlays = true,
    };
    struct rect frame = {0};
    editor_ctx_init_vis(&rctx, &frame);

    render_layer l = render_layer_push(1 + editor_level_layers + editor_tool_layers + 2);
    render_clip_push(area);

    render_rect(l, area, (struct render_rect_opts) { .fill = editor_st.canvas.bg });

    struct session_pick_preview bg_prev = {0};
    bool picking_lvl = lvl && session_pick_level_bg_preview(lvl->id, &bg_prev);
    bool preview_bg = picking_lvl && bg_prev.has_asset;

    struct editor_level_render_opts ropts = {
        .bg_preview = preview_bg ? &bg_prev : nullptr,
        .pass = editor_ent_all,
        .draw_well = true,
        .show_grid = session_grid() && m->grid.visible,
        .show_non_print = true,
        .draw_overlays = true,
    };

    if (session_lighting() && lvl) {
        if (!preview_bg && editor_prepare_below_blur(&rctx, true))
            ropts.blur_dst = ed->blur.dst;
        if (editor_light_sync_rt(&rctx, &ed->light, (struct editor_light_sync_opts) {
                .eng_scale = engine_scale(),
                .vp_scale = 1.0,
                .wall_ppc = editor_px_per_cell(),
                .light_scale = session_light_scale(),
                .allow_pick = true,
                .track_async = true,
            }))
        {
            editor_render_level_albedo(&rctx, &ed->light, ropts.bg_preview, !ropts.blur_dst);
            editor_render_level_lit_composite(&rctx, &ed->light, l + 1, ropts);
        }
    }
    else {
        if (!preview_bg && editor_prepare_below_blur(&rctx, false))
            ropts.blur_dst = ed->blur.dst;
        editor_render_level_unlit(&rctx, l + 1, ropts);
    }

    render_layer tool_base = l + 1 + editor_level_layers;
    struct editor_tool_slot *slot = editor_active_slot(ed);
    if (slot->ops && slot->ops->canvas.render)
        slot->ops->canvas.render(slot->state, tool_base, area);
    editor_text_edit_render(tool_base, area);

    render_layer ov = tool_base + editor_tool_layers;
    if (frame.w > 0 && frame.h > 0) {
        struct rgba frame_col = picking_lvl
            ? editor_st.canvas.frame.pick
            : (session_highlight_active()
                ? editor_st.canvas.frame.active
                : editor_st.canvas.frame.idle);
        render_rect(tool_base, frame, (struct render_rect_opts) {
            .stroke = frame_col,
            .stroke_width = editor_st.canvas.frame.width,
        });
    }

    editor_render_ruler(ed, m, ov, ov + 1, area);
    editor_render_coords(m, ov, ov + 1, area);
    editor_render_highlight(m, ov, ov + 1, area);

    render_clip_pop();
    render_layer_pop();
}


// -----------------------------------------------------------------------------
// offscreen level image rendering
// -----------------------------------------------------------------------------

static bool editor_export_blur_below(
        const struct editor_render_ctx *ctx,
        bool show_lighting,
        struct render_target **out_dst)
{
    *out_dst = nullptr;
    const struct map_level *below_lvl = editor_blur_below_level(ctx);
    if (!below_lvl) return false;

    struct engine_scale sc = { 1.0f, 1.0f };
    struct dim half_vp = editor_blur_half_vp(ctx->area, sc);
    struct render_target *dst = render_target_alloc((struct render_target_opts) {
        .viewport = half_vp,
        .area = ctx->area,
        .scale = sc,
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *scratch = render_target_alloc((struct render_target_opts) {
        .viewport = half_vp,
        .area = ctx->area,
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
            .light_scale = 1.0f,
            .allow_pick = false,
            .track_async = false,
        },
        .lit = show_lighting,
    });
    editor_light_rt_free(&light_rt);
    render_target_free(scratch);

    if (!ok) {
        render_target_free(dst);
        return false;
    }
    *out_dst = dst;
    return true;
}

static void editor_local_ed_free(struct editor *ed)
{
    if (!ed) return;
    editor_brush_gpu_free(ed);
    editor_mesh_cache_free(ed);
    editor_vis_cull_free(ed);
    mem_free(ed);
}

static bool editor_render_level_tile(
        const struct editor_render_ctx *rctx, struct render_target *tile_rt,
        bool show_lighting, struct editor_level_render_opts ropts)
{
    if (!show_lighting) {
        render_target_begin(tile_rt, editor_st.canvas.bg);
        {
            render_layer l = render_layer_push(editor_level_layers);
            editor_render_level_unlit(rctx, l, ropts);
            render_layer_pop();
        }
        render_target_end();
        return true;
    }

    struct editor_light_rt light_rt = {0};
    bool ok = editor_light_sync_rt(rctx, &light_rt, (struct editor_light_sync_opts) {
        .eng_scale = { 1.0f, 1.0f },
        .vp_scale = 1.0,
        .wall_ppc = rctx->ppc,
        .light_scale = 1.0f,
        .allow_pick = false,
        .track_async = false,
    });
    if (ok) {
        editor_render_level_albedo(rctx, &light_rt, nullptr, !ropts.blur_dst);
        render_target_begin(tile_rt, editor_st.canvas.bg);
        {
            render_layer l = render_layer_push(editor_level_layers);
            editor_render_level_lit_composite(rctx, &light_rt, l, ropts);
            render_layer_pop();
        }
        render_target_end();
    }
    editor_light_rt_free(&light_rt);
    return ok;
}

bool editor_render_level_image(
        void *ctx, const struct map *m, map_id level_id,
        struct bbox world_rect, struct dim px,
        bool show_grid, bool show_lighting, bool show_non_print,
        struct image *out)
{
    if (out) *out = (struct image) {0};
    if (!engine_has_gl() || !m || !out) return false;
    if (px.w <= 0 || px.h <= 0 || px.w > 4096 || px.h > 4096) return false;
    if (!f64_all_finite(world_rect.x0, world_rect.y0, world_rect.x1, world_rect.y1))
        return false;
    if (!isfinite((float) world_rect.x0) || !isfinite((float) world_rect.y0))
        return false;
    if (bbox_empty(world_rect)) return false;

    double ww = world_rect.x1 - world_rect.x0;
    double wh = world_rect.y1 - world_rect.y0;
    if (!f32_is_pos((float) ww) || !f32_is_pos((float) wh) ||
        !f32_is_pos((float) ((double) px.w / ww)) ||
        !f32_is_pos((float) ((double) px.h / wh)))
    {
        return false;
    }

    size_t lvl_ix = map_level_index(m, level_id);
    if (lvl_ix == SIZE_MAX) return false;
    const struct map_level *lvl = &m->levels.v[lvl_ix];

    struct editor *local_ed = nullptr;
    struct editor *ed = ctx;
    if (!ed) {
        local_ed = mem_alloc_t(local_ed);
        ed = local_ed;
    }
    bool was_tracked = false;
    if (!local_ed) {
        for (size_t i = 0; i < ed->brush_gpu.docs.len; ++i) {
            if (ed->brush_gpu.docs.v[i].m == m && ed->brush_gpu.docs.v[i].hook_map) {
                was_tracked = true;
                break;
            }
        }
    }

    struct rect area = make_rect(0, 0, px.w, px.h);
    double ppc_x = (double) px.w / ww;
    double ppc_y = (double) px.h / wh;
    struct editor_render_ctx rctx = {
        .ed = ed,
        .m = m,
        .lvl = lvl,
        .area = area,
        .world_proj = make_render_proj(world_rect.x0, world_rect.y0, ww, wh),
        .ppc = fmin(ppc_x, ppc_y),
        .tol = editor_curve_tol(fmax(ppc_x, ppc_y)),
        .use_proj_px = true,
    };
    editor_ctx_init_vis(&rctx, nullptr);

    struct render_target *tile_rt = render_target_alloc((struct render_target_opts) {
        .viewport = px,
        .area = area,
        .fmt = render_target_fmt_srgb8,
    });
    if (!tile_rt) {
        editor_local_ed_free(local_ed);
        return false;
    }

    // Isolate ed->cache when rendering a map other than the active session map
    // so matching map_id sequences across two live maps never alias cached meshes.
    bool swap_cache = (!local_ed && m != session_map());
    struct editor_mesh_cache saved_cache = {0};
    if (swap_cache) {
        saved_cache = ed->cache;
        ed->cache = (struct editor_mesh_cache) {0};
    }

    struct render_target *blur_dst = nullptr;
    (void) editor_export_blur_below(&rctx, show_lighting, &blur_dst);

    struct editor_level_render_opts ropts = {
        .blur_dst = blur_dst,
        .pass = show_non_print ? editor_ent_all : editor_ent_lit_albedo,
        .draw_well = true,
        .show_grid = show_grid,
        .show_non_print = show_non_print,
        .draw_overlays = false,
    };

    bool ok = editor_render_level_tile(&rctx, tile_rt, show_lighting, ropts);
    if (ok) *out = render_target_read(tile_rt);

    render_target_free(blur_dst);
    render_target_free(tile_rt);
    if (swap_cache) {
        editor_mesh_cache_free(ed);
        ed->cache = saved_cache;
    }
    if (local_ed) editor_local_ed_free(local_ed);
    else if (!was_tracked) editor_brush_gpu_drop_map(ed, m);
    return ok && !image_is_nil(*out);
}
