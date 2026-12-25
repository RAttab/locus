/* render_export.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// offscreen level tile & thumbnail rendering
// -----------------------------------------------------------------------------

static bool editor_export_blur_below(
        const struct editor_render_ctx *ctx,
        size_t lvl_ix,
        bool show_non_print,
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
    struct render_target *dst = render_target_alloc((struct render_target_opts) {
        .viewport = half_vp,
        .area = ctx->area,
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *scratch = render_target_alloc((struct render_target_opts) {
        .viewport = half_vp,
        .area = ctx->area,
        .fmt = render_target_fmt_srgb8,
    });
    if (!dst || !scratch) {
        render_target_free(dst);
        render_target_free(scratch);
        return false;
    }

    struct editor_render_ctx below = *ctx;
    below.lvl = &ctx->m->levels.v[lvl_ix - 1];
    below.pass = show_non_print ? editor_ent_all : editor_ent_lit_albedo;
    below.draw_overlays = false;

    render_target_begin(dst, editor_st.canvas.bg);
    {
        render_layer bl = render_layer_push(4);
        render_clip_push(below.vis.frame);
        render_rect(bl, below.vis.frame, (struct render_rect_opts) { .fill = editor_st.canvas.well });
        editor_render_level_bg(&below, bl + 1, nullptr);
        below.layers.base = bl + 2;
        below.layers.hi = bl + 2;
        below.layers.ov = bl + 2;
        editor_render_entities(&below);
        render_clip_pop();
        render_layer_pop();
    }
    render_target_end();

    render_target_blur(dst, dst, scratch, editor_st.canvas.blur.radius);
    render_target_free(scratch);

    if (!render_target_tex(dst)) {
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
        bool show_non_print)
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

    render_light_srcs_clear(rl);
    for (size_t i = 0; i < rctx->lvl->lights.len; ++i) {
        const struct map_light *l = &rctx->lvl->lights.v[i];
        if (!l->enabled || !(l->intensity > 0.0f)) continue;
        struct assets_tex cookie = editor_light_resolve_cookie(l, false, nullptr, nullptr);
        render_light_add(rl, editor_light_make_src(l, &rctx->lvl->lighting, cookie));
    }
    render_light_solve(rl);

    render_target_begin(albedo, editor_st.canvas.bg);
    if (rctx->vis.frame.w > 0 && rctx->vis.frame.h > 0) {
        render_layer al = render_layer_push(4);
        render_clip_push(rctx->vis.frame);
        render_rect(al, rctx->vis.frame, (struct render_rect_opts) { .fill = editor_st.canvas.well });
        if (blur_dst) {
            render_target_draw(al + 1, blur_dst, rctx->area,
                    (struct render_tex_opts) { .tint = editor_st.canvas.blur.tint });
        }
        editor_render_level_bg(rctx, al + 2, nullptr);

        struct editor_render_ctx alb = *rctx;
        alb.pass = editor_ent_lit_albedo;
        alb.draw_overlays = false;
        alb.layers = (typeof(alb.layers)) { .base = al + 3, .hi = al + 3, .ov = al + 3 };
        editor_render_entities(&alb);
        render_clip_pop();
        render_layer_pop();
    }
    render_target_end();

    render_target_begin(tile_rt, editor_st.canvas.bg);
    {
        render_layer l = render_layer_push(6);
        editor_light_composite(l, rl, albedo, rctx->area, &rctx->lvl->lighting);
        if (rctx->vis.frame.w > 0 && rctx->vis.frame.h > 0) {
            render_clip_push(rctx->vis.frame);
            if (show_grid) editor_render_grid(l + 1, rctx, &rctx->m->grid);
            if (show_non_print) {
                struct editor_render_ctx scr = *rctx;
                scr.pass = editor_ent_unlit_screen;
                scr.draw_overlays = false;
                scr.layers = (typeof(scr.layers)) { .base = l + 2, .hi = l + 3, .ov = l + 5 };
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

static void editor_export_render_unlit(
        const struct editor_render_ctx *rctx,
        struct render_target *tile_rt,
        const struct render_target *blur_dst,
        bool show_grid,
        bool show_non_print)
{
    render_target_begin(tile_rt, editor_st.canvas.bg);
    if (rctx->vis.frame.w > 0 && rctx->vis.frame.h > 0) {
        render_layer l = render_layer_push(6);
        render_clip_push(rctx->vis.frame);
        render_rect(l, rctx->vis.frame, (struct render_rect_opts) { .fill = editor_st.canvas.well });
        if (blur_dst) {
            render_target_draw(l + 1, blur_dst, rctx->area,
                    (struct render_tex_opts) { .tint = editor_st.canvas.blur.tint });
        }
        editor_render_level_bg(rctx, l + 2, nullptr);

        struct editor_render_ctx ectx = *rctx;
        ectx.pass = show_non_print ? editor_ent_all : editor_ent_lit_albedo;
        ectx.draw_overlays = false;
        ectx.layers = (typeof(ectx.layers)) { .base = l + 3, .hi = l + 3, .ov = l + 3 };
        editor_render_entities(&ectx);

        if (show_grid) editor_render_grid(l + 4, rctx, &rctx->m->grid);
        render_clip_pop();
        render_layer_pop();
    }
    render_target_end();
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
    double ppc = (double) px.w / ww;
    struct render_proj world_proj = make_render_proj(world_rect.x0, world_rect.y0, ww, wh);
    struct editor_render_ctx rctx = {
        .ed = ed,
        .m = m,
        .lvl = lvl,
        .area = area,
        .world_proj = world_proj,
        .ppc = ppc,
        .tol = editor_curve_tol(ppc),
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
    (void) editor_export_blur_below(&rctx, lvl_ix, show_non_print, &blur_dst);

    bool ok = true;
    if (show_lighting)
        ok = editor_export_render_lit(&rctx, tile_rt, blur_dst, show_grid, show_non_print);
    else
        editor_export_render_unlit(&rctx, tile_rt, blur_dst, show_grid, show_non_print);

    if (ok) *out = render_target_read(tile_rt);

    render_target_free(blur_dst);
    render_target_free(tile_rt);
    if (local_ed) {
        editor_mesh_cache_free(local_ed);
        mem_free(local_ed);
    }
    return ok && !image_is_nil(*out);
}

bool editor_render_map_thumb(
        const struct map *m, uint32_t max_px, u8_arr *out_webp)
{
    if (!engine_has_gl() || !m || !max_px || !out_webp) return false;
    arr_clear(out_webp);

    struct bbox bounds = map_grid_bounds(&m->grid);
    double bw = bounds.x1 - bounds.x0;
    double bh = bounds.y1 - bounds.y0;
    if (bbox_empty(bounds) || !f64_is_pos(bw) || !f64_is_pos(bh))
        return false;

    uint32_t cap = locus_min(max_px, (uint32_t) 4096);
    uint32_t src_w = (uint32_t) locus_bound(llround(bw * 1024.0), 1LL, (int64_t) (UINT32_MAX / 4096U));
    uint32_t src_h = (uint32_t) locus_bound(llround(bh * 1024.0), 1LL, (int64_t) (UINT32_MAX / 4096U));
    uint32_t dst_w = 0, dst_h = 0;
    image_fit_size(src_w, src_h, cap, cap, &dst_w, &dst_h);
    if (!dst_w || !dst_h) return false;

    map_id lvl_id = m->active_level;
    if (lvl_id == map_id_nil && m->levels.len > 0)
        lvl_id = m->levels.v[0].id;
    if (lvl_id == map_id_nil) return false;

    locus_cleanup(image_free) struct image img = {0};
    if (!editor_render_level_tile(
            nullptr, m, lvl_id, bounds,
            make_dim((unit) dst_w, (unit) dst_h),
            m->grid.visible && session_grid(),
            session_lighting(),
            false,
            &img))
        return false;

    locus_cleanup(image_buf_free) struct image_buf webp = image_encode(
            &img, (struct image_opts) { .format = image_format_webp, .quality = 85 });
    if (!webp.data || !webp.len) return false;

    arr_append(out_webp, webp.data, webp.len);
    return true;
}

[[maybe_unused]] static const io_tile_render_fn editor_tile_render_typecheck =
    &editor_render_level_tile;
