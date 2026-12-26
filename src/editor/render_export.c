/* render_export.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// offscreen level tile & thumbnail rendering
// -----------------------------------------------------------------------------

static void editor_export_render_scene(
        const struct editor_render_ctx *rctx,
        struct render_target *target,
        const struct render_target *blur_dst,
        enum editor_ent_pass pass,
        bool show_grid,
        bool draw_well,
        struct rgba clear)
{
    render_target_begin(target, clear);
    if (rctx->vis.frame.w > 0 && rctx->vis.frame.h > 0) {
        render_layer l = render_layer_push(5);
        render_clip_push(rctx->vis.frame);
        if (draw_well) {
            render_rect(l, rctx->vis.frame,
                    (struct render_rect_opts) { .fill = editor_st.canvas.well });
        }
        if (blur_dst) {
            render_target_draw(l + 1, blur_dst, rctx->area,
                    (struct render_tex_opts) { .tint = editor_st.canvas.blur.tint });
        }
        editor_render_level_bg(rctx, l + 2, nullptr);

        struct editor_render_ctx ectx = *rctx;
        ectx.pass = pass;
        ectx.draw_overlays = false;
        ectx.layers = (typeof(ectx.layers)) { .base = l + 3, .hi = l + 3, .ov = l + 3 };
        editor_render_entities(&ectx);

        if (show_grid) editor_render_grid(l + 4, rctx, &rctx->m->grid);
        render_clip_pop();
        render_layer_pop();
    }
    render_target_end();
}

static bool editor_export_render_lit(
        const struct editor_render_ctx *rctx,
        struct render_target *tile_rt,
        const struct render_target *blur_dst,
        bool show_grid,
        bool show_non_print,
        struct rgba clear);

static bool editor_export_blur_below(
        const struct editor_render_ctx *ctx,
        size_t lvl_ix,
        bool show_lighting,
        struct render_target **out_dst)
{
    *out_dst = nullptr;
    const struct map_level *lvl = ctx->lvl;
    if (!lvl || !strbuf_empty(&lvl->bg.asset.uri) || !lvl->bg.blur_below ||
        lvl_ix == 0 || ctx->vis.frame.w <= 0 || ctx->vis.frame.h <= 0)
    {
        return false;
    }

    struct dim half_vp = make_dim(
            locus_max((unit) 1, ctx->area.w / 2),
            locus_max((unit) 1, ctx->area.h / 2));
    struct rect half_area = make_rect(0, 0, half_vp.w, half_vp.h);
    struct rect rt_area = show_lighting ? half_area : ctx->area;
    struct render_target *dst = render_target_alloc((struct render_target_opts) {
        .viewport = half_vp,
        .area = rt_area,
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *scratch = render_target_alloc((struct render_target_opts) {
        .viewport = half_vp,
        .area = rt_area,
        .fmt = render_target_fmt_srgb8,
    });
    if (!dst || !scratch) {
        render_target_free(dst);
        render_target_free(scratch);
        return false;
    }

    struct editor_render_ctx below = *ctx;
    below.lvl = &ctx->m->levels.v[lvl_ix - 1];
    bool rendered = true;
    if (show_lighting) {
        below.area = half_area;
        double ppc_x = (double) half_vp.w / ctx->world_proj.w;
        double ppc_y = (double) half_vp.h / ctx->world_proj.h;
        below.ppc = fmin(ppc_x, ppc_y);
        below.tol = editor_curve_tol(fmax(ppc_x, ppc_y));
        struct bbox bounds = map_grid_bounds(&ctx->m->grid);
        struct pos fp0 = editor_ctx_world_to_screen(&below, make_pt(bounds.x0, bounds.y0));
        struct pos fp1 = editor_ctx_world_to_screen(&below, make_pt(bounds.x1, bounds.y1));
        struct rect frame = make_rect(
                fp0.x, fp0.y,
                locus_max(fp1.x - fp0.x, (unit) 0),
                locus_max(fp1.y - fp0.y, (unit) 0));
        below.vis.frame = rect_intersect(half_area, frame);
        rendered = editor_export_render_lit(&below, dst, nullptr, false, false, rgba_nil());
    }
    else {
        editor_export_render_scene(
                &below, dst, nullptr, editor_ent_lit_albedo,
                false, true, rgba_nil());
    }

    if (rendered) {
        render_target_blur(dst, dst, scratch, editor_st.canvas.blur.radius);
    }
    render_target_free(scratch);

    if (!rendered || !render_target_tex(dst)) {
        render_target_free(dst);
        return false;
    }
    *out_dst = dst;
    return true;
}

static bool editor_export_render_lit(
        const struct editor_render_ctx *rctx,
        struct render_target *tile_rt,
        const struct render_target *blur_dst,
        bool show_grid,
        bool show_non_print,
        struct rgba clear)
{
    struct dim px = rect_dim(rctx->area);
    struct render_light *rl = render_light_alloc(
            editor_light_make_opts(rctx->lvl, px, rctx->world_proj, 1.0f));
    if (!rl) return false;

    struct render_target *roof_mask = nullptr;
    struct render_target *h_scratch = nullptr;
    struct render_target *h_blur = nullptr;
    struct render_target *albedo = render_target_alloc((struct render_target_opts) {
        .viewport = px,
        .area = rctx->area,
        .fmt = render_target_fmt_srgb8,
    });
    if (!albedo) {
        render_light_free(rl);
        return false;
    }

    editor_light_upload_walls(rl, rctx->lvl, rctx->ppc);
    struct render_proj roof_area = render_proj_nil();
    bool has_roof = editor_light_build_roof_mask(rctx->ed, rctx->lvl, &roof_mask, &roof_area);
    editor_light_upload_heights(rctx->ed, rctx->m, rctx->lvl, rl, &h_scratch, &h_blur);
    editor_light_apply_env(rl, rctx->lvl, has_roof ? roof_mask : nullptr, roof_area);

    struct bbox light_vis = make_bbox(
            rctx->world_proj.x, rctx->world_proj.y,
            rctx->world_proj.x + rctx->world_proj.w,
            rctx->world_proj.y + rctx->world_proj.h);
    render_light_srcs_clear(rl);
    for (size_t i = 0; i < rctx->lvl->lights.len; ++i) {
        const struct map_light *l = &rctx->lvl->lights.v[i];
        if (!l->enabled || !(l->intensity > 0.0f)) continue;
        double r = (double) l->radius.outer;
        struct bbox lb = make_bbox(l->pos.x - r, l->pos.y - r, l->pos.x + r, l->pos.y + r);
        if (!bbox_intersects(light_vis, lb)) continue;
        struct assets_tex cookie = editor_light_resolve_cookie(l, false, nullptr, nullptr);
        render_light_add(rl, editor_light_make_src(l, &rctx->lvl->lighting, cookie));
    }
    render_light_solve(rl);

    editor_export_render_scene(
            rctx, albedo, nullptr, editor_ent_lit_albedo, false, !blur_dst, rgba_nil());

    render_target_begin(tile_rt, clear);
    {
        render_layer l = render_layer_push(8);
        if (blur_dst && rctx->vis.frame.w > 0 && rctx->vis.frame.h > 0) {
            render_clip_push(rctx->vis.frame);
            render_rect(l, rctx->vis.frame,
                    (struct render_rect_opts) { .fill = editor_st.canvas.well });
            render_target_draw(l + 1, blur_dst, rctx->area,
                    (struct render_tex_opts) { .tint = editor_st.canvas.blur.tint });
            render_clip_pop();
        }
        editor_light_composite(l + 2, rl, albedo, rctx->area, &rctx->lvl->lighting);
        if (rctx->vis.frame.w > 0 && rctx->vis.frame.h > 0) {
            render_clip_push(rctx->vis.frame);
            if (show_grid) editor_render_grid(l + 3, rctx, &rctx->m->grid);
            if (show_non_print) {
                struct editor_render_ctx scr = *rctx;
                scr.pass = editor_ent_unlit_screen;
                scr.draw_overlays = false;
                scr.layers = (typeof(scr.layers)) { .base = l + 4, .hi = l + 5, .ov = l + 7 };
                editor_render_entities(&scr);
            }
            render_clip_pop();
        }
        render_layer_pop();
    }
    render_target_end();

    render_target_free(albedo);
    render_target_free(h_blur);
    render_target_free(h_scratch);
    render_target_free(roof_mask);
    render_light_free(rl);
    return true;
}

bool editor_render_level_tile(
        void *ctx, const struct map *m, map_id level_id,
        struct bbox world_rect, struct dim px,
        bool show_grid, bool show_lighting, bool show_non_print,
        struct image *out)
{
    if (out) *out = (struct image) {0};
    if (!engine_has_gl() || !m || !out) return false;
    if (px.w <= 0 || px.h <= 0 || px.w > 4096 || px.h > 4096) return false;
    if (bbox_empty(world_rect)) return false;

    double ww = world_rect.x1 - world_rect.x0;
    double wh = world_rect.y1 - world_rect.y0;
    if (!f64_is_pos(ww) || !f64_is_pos(wh)) return false;

    size_t lvl_ix = map_level_index(m, level_id);
    if (lvl_ix == SIZE_MAX) return false;
    const struct map_level *lvl = &m->levels.v[lvl_ix];

    struct editor *local_ed = nullptr;
    struct editor *ed = ctx;
    if (!ed) {
        local_ed = mem_alloc_t(local_ed);
        ed = local_ed;
    }

    struct rect area = make_rect(0, 0, px.w, px.h);
    double ppc_x = (double) px.w / ww;
    double ppc_y = (double) px.h / wh;
    double ppc = fmin(ppc_x, ppc_y);
    struct render_proj world_proj = make_render_proj(world_rect.x0, world_rect.y0, ww, wh);
    struct editor_render_ctx rctx = {
        .ed = ed,
        .m = m,
        .lvl = lvl,
        .area = area,
        .world_proj = world_proj,
        .ppc = ppc,
        .tol = editor_curve_tol(fmax(ppc_x, ppc_y)),
        .use_proj_px = true,
    };

    struct bbox bounds = map_grid_bounds(&m->grid);
    struct pos fp0 = editor_ctx_world_to_screen(&rctx, make_pt(bounds.x0, bounds.y0));
    struct pos fp1 = editor_ctx_world_to_screen(&rctx, make_pt(bounds.x1, bounds.y1));
    struct rect frame = make_rect(
            fp0.x, fp0.y,
            locus_max(fp1.x - fp0.x, (unit) 0),
            locus_max(fp1.y - fp0.y, (unit) 0));
    rctx.vis.frame = rect_intersect(area, frame);
    rctx.vis.world = make_bbox(
            locus_max(world_rect.x0, bounds.x0), locus_max(world_rect.y0, bounds.y0),
            locus_min(world_rect.x1, bounds.x1), locus_min(world_rect.y1, bounds.y1));

    struct render_target *tile_rt = render_target_alloc((struct render_target_opts) {
        .viewport = px,
        .area = area,
        .fmt = render_target_fmt_srgb8,
    });
    if (!tile_rt) {
        if (local_ed) { editor_mesh_cache_free(local_ed); mem_free(local_ed); }
        return false;
    }

    struct render_target *blur_dst = nullptr;
    (void) editor_export_blur_below(&rctx, lvl_ix, show_lighting, &blur_dst);

    bool ok = true;
    if (show_lighting) {
        ok = editor_export_render_lit(
                &rctx, tile_rt, blur_dst, show_grid, show_non_print, editor_st.canvas.bg);
    }
    else {
        editor_export_render_scene(
                &rctx, tile_rt, blur_dst,
                show_non_print ? editor_ent_all : editor_ent_lit_albedo,
                show_grid, true, editor_st.canvas.bg);
    }

    if (ok) *out = render_target_read(tile_rt);

    render_target_free(blur_dst);
    render_target_free(tile_rt);
    if (local_ed) {
        editor_mesh_cache_free(local_ed);
        mem_free(local_ed);
    }
    return ok && !image_is_nil(*out);
}

[[maybe_unused]] static const io_tile_render_fn editor_tile_render_typecheck =
    &editor_render_level_tile;
