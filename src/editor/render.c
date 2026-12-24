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
    ed->blur = (typeof(ed->blur)) {0};
}

static void editor_blur_ensure(struct editor *ed, struct rect area)
{
    struct engine_scale sc = engine_scale();
    struct dim half_vp = make_dim(
            locus_max((unit) 1, (unit) lround(0.5 * (double) area.w * sc.x)),
            locus_max((unit) 1, (unit) lround(0.5 * (double) area.h * sc.y)));

    if (!ed->blur.dst) {
        ed->blur.dst = render_target_alloc((struct render_target_opts) {
            .viewport = half_vp, .area = area, .scale = sc, .fmt = render_target_fmt_srgb8,
        });
        ed->blur.scratch = render_target_alloc((struct render_target_opts) {
            .viewport = half_vp, .area = area, .scale = sc, .fmt = render_target_fmt_srgb8,
        });
        ed->blur.vp = half_vp;
        return;
    }

    if (ed->blur.vp.w != half_vp.w || ed->blur.vp.h != half_vp.h ||
        !rect_eq(render_target_area(ed->blur.dst), area))
    {
        render_target_resize(ed->blur.dst, half_vp, area);
        render_target_resize(ed->blur.scratch, half_vp, area);
        ed->blur.vp = half_vp;
    }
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

static bool editor_render_bg_tex(
        render_layer layer,
        asset_id aid,
        struct str uri,
        uint32_t asset_w,
        uint32_t asset_h,
        double scale,
        struct rgba tint,
        struct bbox vis_world)
{
    if (!uri.len || bbox_empty(vis_world)) return false;

    struct assets_db *db = session_assets_db();
    if (!db) return false;

    asset_id id = aid ? aid : assets_uri_id(uri);
    struct assets_tex tex = assets_db_tex_get(db, id);
    if (!tex.tex) tex = assets_db_thumb_get(db, id, 0U);
    if (!tex.tex) return false;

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

            struct pos p0 = editor_world_to_screen(make_pt(x0, y0));
            struct pos p1 = editor_world_to_screen(make_pt(x1, y1));
            struct rect dst = make_rect(
                    p0.x, p0.y,
                    locus_max(p1.x - p0.x, (unit) 1), locus_max(p1.y - p0.y, (unit) 1));
            render_tex(layer, tex.tex, dst, (struct render_tex_opts) {
                .tint = tint, .uv = tex.uv,
            });
        }
    }
    return true;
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

static void editor_render_square_dashed(
        render_layer layer, const struct map_grid *g,
        int32_t c0, int32_t c1, int32_t r0, int32_t r1, int32_t sc0, int32_t sr0, int32_t step)
{
    struct render_line_opts lopts = {
        .a_fg = g->color, .width = editor_st.canvas.grid.width, .cap = render_cap_butt,
    };
    double d0 = 0.2 * (double) step, d1 = 0.8 * (double) step;
    int32_t rc0 = (r0 / step) * step;
    int32_t cc0 = (c0 / step) * step;

    for (int32_t c = sc0; c <= c1; c += step) {
        if (c == 0 || c == (int32_t) g->w) continue;
        for (int32_t r = rc0; r < r1; r += step) {
            struct pos a = editor_world_to_screen(make_pt((double) c, (double) r + d0));
            struct pos b = editor_world_to_screen(make_pt((double) c, (double) r + d1));
            render_line(layer, (struct line) { a, b }, lopts);
        }
    }
    for (int32_t r = sr0; r <= r1; r += step) {
        if (r == 0 || r == (int32_t) g->h) continue;
        for (int32_t c = cc0; c < c1; c += step) {
            struct pos a = editor_world_to_screen(make_pt((double) c + d0, (double) r));
            struct pos b = editor_world_to_screen(make_pt((double) c + d1, (double) r));
            render_line(layer, (struct line) { a, b }, lopts);
        }
    }
}

static void editor_render_square_grid(
        render_layer layer, const struct map_grid *g, struct bbox vis)
{
    double s = editor_px_per_cell();
    bool is_pt_grid = (g->line == map_grid_line_crosshair || g->line == map_grid_line_dots);
    double min_px = is_pt_grid ? 12.0 : 8.0;

    int32_t step = 1;
    while ((double) step * s < min_px && step < 1024) step *= 2;

    int32_t c0 = locus_max((int32_t) 0, (int32_t) floor(vis.x0));
    int32_t c1 = locus_min((int32_t) g->w, (int32_t) ceil(vis.x1));
    int32_t r0 = locus_max((int32_t) 0, (int32_t) floor(vis.y0));
    int32_t r1 = locus_min((int32_t) g->h, (int32_t) ceil(vis.y1));

    int32_t sc0 = ((c0 + step - 1) / step) * step;
    int32_t sr0 = ((r0 + step - 1) / step) * step;

    if (g->line == map_grid_line_solid) {
        struct render_line_opts lopts = {
            .a_fg = g->color, .width = editor_st.canvas.grid.width, .cap = render_cap_butt,
        };
        for (int32_t c = sc0; c <= c1; c += step) {
            if (c == 0 || c == (int32_t) g->w) continue;
            struct pos a = editor_world_to_screen(make_pt((double) c, (double) r0));
            struct pos b = editor_world_to_screen(make_pt((double) c, (double) r1));
            render_line(layer, (struct line) { a, b }, lopts);
        }
        for (int32_t r = sr0; r <= r1; r += step) {
            if (r == 0 || r == (int32_t) g->h) continue;
            struct pos a = editor_world_to_screen(make_pt((double) c0, (double) r));
            struct pos b = editor_world_to_screen(make_pt((double) c1, (double) r));
            render_line(layer, (struct line) { a, b }, lopts);
        }
        return;
    }

    if (g->line == map_grid_line_dashed) {
        editor_render_square_dashed(layer, g, c0, c1, r0, r1, sc0, sr0, step);
        return;
    }

    unit arm = (unit) locus_bound(llround(s * (double) step * 0.14), 2, 6);
    for (int32_t r = sr0; r <= r1; r += step) {
        if (r == 0 || r == (int32_t) g->h) continue;
        for (int32_t c = sc0; c <= c1; c += step) {
            if (c == 0 || c == (int32_t) g->w) continue;
            struct pos p = editor_world_to_screen(make_pt((double) c, (double) r));
            editor_draw_grid_mark(layer, g, p, arm);
        }
    }
}

static void editor_draw_hex_edge(
        render_layer layer, const struct map_grid *g, struct pt a_w, struct pt b_w)
{
    struct render_line_opts lopts = {
        .a_fg = g->color, .width = editor_st.canvas.grid.width, .cap = render_cap_butt,
    };
    if (g->line == map_grid_line_dashed) {
        struct pt da = pt_lerp(a_w, b_w, 0.2);
        struct pt db = pt_lerp(a_w, b_w, 0.8);
        render_line(layer, (struct line) { editor_world_to_screen(da), editor_world_to_screen(db) }, lopts);
        return;
    }
    render_line(layer, (struct line) { editor_world_to_screen(a_w), editor_world_to_screen(b_w) }, lopts);
}

static void editor_render_hex_grid(
        render_layer layer, const struct map_grid *g, struct bbox vis)
{
    double s = editor_px_per_cell();
    if (s < 8.0) return;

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
                struct pos p = editor_world_to_screen(map_grid_cell_center(g, cell));
                editor_draw_grid_mark(layer, g, p, arm);
                continue;
            }

            struct pt v[6] = {0};
            map_grid_hex_vertices(g, cell, v);
            editor_draw_hex_edge(layer, g, v[0], v[1]);
            editor_draw_hex_edge(layer, g, v[1], v[2]);
            editor_draw_hex_edge(layer, g, v[2], v[3]);
            if (row == r0 || col == c0) editor_draw_hex_edge(layer, g, v[3], v[4]);
            if (row == r0 || col == c1) editor_draw_hex_edge(layer, g, v[4], v[5]);
            if (row == r0 || col == c1) editor_draw_hex_edge(layer, g, v[5], v[0]);
        }
    }
}

static void editor_render_grid(
        render_layer layer, const struct map_grid *g, struct bbox vis)
{
    if (bbox_empty(vis)) return;
    if (g->kind == map_grid_square) editor_render_square_grid(layer, g, vis);
    else editor_render_hex_grid(layer, g, vis);
}

static void editor_render_level_bg(
        const struct editor_render_ctx *ctx,
        render_layer layer,
        const struct session_pick_preview *bg_preview)
{
    if (bg_preview && bg_preview->has_asset) {
        (void) editor_render_bg_tex(
                layer, bg_preview->asset_id, bg_preview->uri,
                bg_preview->w, bg_preview->h, bg_preview->scale, bg_preview->tint,
                ctx->vis.world);
    }
    else if (ctx->lvl) {
        (void) editor_render_bg_tex(
                layer, ctx->lvl->bg.asset.asset_id, strbuf_str(&ctx->lvl->bg.asset.uri),
                ctx->lvl->bg.asset.w, ctx->lvl->bg.asset.h, ctx->lvl->bg.scale, ctx->lvl->bg.tint,
                ctx->vis.world);
    }
}

static void editor_render_level(
        const struct editor_render_ctx *ctx,
        render_layer base,
        bool fill_well,
        const struct session_pick_preview *bg_preview)
{
    if (ctx->vis.frame.w <= 0 || ctx->vis.frame.h <= 0) return;

    render_clip_push(ctx->vis.frame);

    if (fill_well)
        render_rect(base, ctx->vis.frame, (struct render_rect_opts) { .fill = editor_st.canvas.well });

    editor_render_level_bg(ctx, base + 1, bg_preview);

    if (ctx->lvl) {
        struct editor_render_ctx ectx = *ctx;
        ectx.layers.base = base + 2;
        ectx.layers.hi = base + 3;
        ectx.layers.ov = base + 5;
        editor_render_entities(&ectx);
    }

    if (session_grid() && ctx->m->grid.visible)
        editor_render_grid(base + 4, &ctx->m->grid, ctx->vis.world);

    render_clip_pop();
}

static bool editor_prepare_below_blur(const struct editor_render_ctx *ctx)
{
    const struct map_level *lvl = ctx->lvl;
    size_t lvl_ix = lvl ? map_level_index(ctx->m, lvl->id) : SIZE_MAX;
    if (!lvl || !strbuf_empty(&lvl->bg.asset.uri) || !lvl->bg.blur_below ||
        lvl_ix == 0 || lvl_ix == SIZE_MAX || ctx->vis.frame.w <= 0 || ctx->vis.frame.h <= 0)
    {
        return false;
    }

    struct editor_render_ctx below = *ctx;
    below.lvl = &ctx->m->levels.v[lvl_ix - 1];
    below.draw_overlays = false;
    editor_blur_ensure(ctx->ed, ctx->area);

    render_target_begin(ctx->ed->blur.dst, rgba_nil());
    {
        render_layer bl = render_layer_push(editor_level_layers);
        editor_render_level(&below, bl, true, nullptr);
        render_layer_pop();
    }
    render_target_end();

    render_target_blur(
            ctx->ed->blur.dst, ctx->ed->blur.dst, ctx->ed->blur.scratch,
            editor_st.canvas.blur.radius);

    return render_target_tex(ctx->ed->blur.dst) != 0;
}

static void editor_draw_below_blur(const struct editor_render_ctx *ctx, render_layer layer)
{
    if (!render_target_tex(ctx->ed->blur.dst)) return;
    render_clip_push(ctx->vis.frame);
    render_target_draw(layer, ctx->ed->blur.dst, ctx->area,
            (struct render_tex_opts) { .tint = editor_st.canvas.blur.tint });
    render_clip_pop();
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

static void editor_render_lit_canvas(
        struct editor *ed,
        const struct editor_render_ctx *rctx,
        render_layer base,
        const struct session_pick_preview *opt_bg_prev)
{
    bool has_blur = !opt_bg_prev && editor_prepare_below_blur(rctx);
    struct render_proj cam_world = editor_light_cam_world(rctx->area);
    editor_light_sync(ed, rctx->m, rctx->lvl, rctx->area, cam_world);

    render_target_begin(ed->light.albedo, rgba_nil());
    if (rctx->vis.frame.w > 0 && rctx->vis.frame.h > 0) {
        render_layer al = render_layer_push(4);
        render_clip_push(rctx->vis.frame);
        render_rect(al, rctx->vis.frame, (struct render_rect_opts) { .fill = editor_st.canvas.well });
        if (has_blur) editor_draw_below_blur(rctx, al + 1);
        editor_render_level_bg(rctx, al + 2, opt_bg_prev);

        struct editor_render_ctx alb = *rctx;
        alb.pass = editor_ent_lit_albedo;
        alb.draw_overlays = false;
        alb.layers.base = al + 3;
        alb.layers.hi = al + 3;
        alb.layers.ov = al + 3;
        editor_render_entities(&alb);

        render_clip_pop();
        render_layer_pop();
    }
    render_target_end();

    const struct map_light_env *le = &rctx->lvl->lighting;
    render_light_composite(
            base + 1, ed->light.rl, ed->light.albedo, rctx->area,
            (struct render_light_composite_opts) {
                .exposure = le->grade.exposure,
                .shoulder_knee = le->grade.knee,
                .shadow_desat = le->grade.shadow_desat,
                .shadow_floor = le->grade.shadow_floor,
                .band_soft = le->grade.band_soft,
                .style_bands = le->grade.bands,
                .scope = (enum render_light_band_scope) le->grade.scope,
            });

    if (rctx->vis.frame.w > 0 && rctx->vis.frame.h > 0) {
        render_clip_push(rctx->vis.frame);
        if (session_grid() && rctx->m->grid.visible)
            editor_render_grid(base + 2, &rctx->m->grid, rctx->vis.world);

        struct editor_render_ctx scr = *rctx;
        scr.pass = editor_ent_unlit_screen;
        scr.draw_overlays = true;
        scr.layers.base = base + 3;
        scr.layers.hi = base + 4;
        scr.layers.ov = base + 6;
        editor_render_entities(&scr);
        render_clip_pop();
    }
}

void editor_canvas_render(struct editor *ed, struct rect area)
{
    const struct map *m = session_map();
    if (area.w <= 0 || area.h <= 0 || !m) return;

    const struct map_grid *g = &m->grid;
    struct pos fp0 = editor_world_to_screen(make_pt(0.0, 0.0));
    struct pos fp1 = editor_world_to_screen(make_pt((double) g->w, (double) g->h));
    struct rect frame = make_rect(
            fp0.x, fp0.y,
            locus_max(fp1.x - fp0.x, (unit) 0),
            locus_max(fp1.y - fp0.y, (unit) 0));
    struct rect vis_frame = rect_intersect(area, frame);
    struct bbox vis_world = editor_vis_world(m, vis_frame);

    render_layer l = render_layer_push(2 + editor_level_layers + editor_tool_layers + 2);
    render_clip_push(area);

    render_rect(l, area, (struct render_rect_opts) { .fill = editor_st.canvas.bg });

    const struct map_level *lvl = map_active_level_c(m);
    struct editor_render_ctx rctx = {
        .ed = ed,
        .m = m,
        .lvl = lvl,
        .area = area,
        .vis = { .frame = vis_frame, .world = vis_world },
        .draw_overlays = true,
    };
    struct session_pick_preview bg_prev = {0};
    bool picking_lvl = lvl && session_pick_level_bg_preview(lvl->id, &bg_prev);
    bool preview_bg = picking_lvl && bg_prev.has_asset;

    if (session_lighting() && lvl) {
        editor_render_lit_canvas(ed, &rctx, l, preview_bg ? &bg_prev : nullptr);
    }
    else {
        if (vis_frame.w > 0 && vis_frame.h > 0)
            render_rect(l, vis_frame, (struct render_rect_opts) { .fill = editor_st.canvas.well });
        if (!preview_bg && editor_prepare_below_blur(&rctx))
            editor_draw_below_blur(&rctx, l + 1);
        editor_render_level(&rctx, l + 2, false, preview_bg ? &bg_prev : nullptr);
    }

    render_layer tool_base = l + 2 + editor_level_layers;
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
