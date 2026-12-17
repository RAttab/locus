/* render.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


constexpr render_layer editor_level_layers = 3;
constexpr render_layer editor_tool_layers  = 4;


// -----------------------------------------------------------------------------
// helpers & blur targets
// -----------------------------------------------------------------------------

static void editor_blur_free(struct editor *ed)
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

static struct bbox editor_vis_world(const struct editor *ed, const struct map *m, struct rect vis_frame)
{
    struct pt a = editor_screen_to_world(ed, make_pos(vis_frame.x, vis_frame.y));
    struct pt b = editor_screen_to_world(ed, make_pos(vis_frame.x + vis_frame.w, vis_frame.y + vis_frame.h));
    struct bbox world = make_bbox(a.x, a.y, b.x, b.y);
    struct bbox bounds = map_grid_bounds(&m->grid);
    return make_bbox(
            locus_max(world.x0, bounds.x0), locus_max(world.y0, bounds.y0),
            locus_min(world.x1, bounds.x1), locus_min(world.y1, bounds.y1));
}

static void editor_draw_pill(
        render_layer layer_bg, render_layer layer_fg,
        struct pos p, struct str text,
        struct rgba fill, struct rgba stroke, struct rgba fg)
{
    struct font_spec font = ui_st.font.mono_sm;
    struct dim td = font_measure(font, text);
    struct rect box = make_rect(p.x, p.y, td.w + ui_gap_md * 2, td.h + ui_gap_sm * 2);
    render_rect(layer_bg, box, (struct render_rect_opts) {
        .fill = fill, .stroke = stroke, .stroke_width = 1.0f, .radius = ui_radius_ctrl,
    });
    render_text(layer_fg, font, make_pos(box.x + ui_gap_md, box.y + ui_gap_sm), text,
            (struct render_text_opts) { .fg = fg });
}


// -----------------------------------------------------------------------------
// level background & grid rendering
// -----------------------------------------------------------------------------

static bool editor_render_bg_tex(
        const struct editor *ed,
        const struct map *m,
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
    struct assets_tex tex = assets_db_preview_get(db, id);
    if (!tex.tex) tex = assets_db_thumb_get(db, id, 1U);
    if (!tex.tex) return false;

    uint32_t px_w = asset_w ? asset_w : (tex.w ? tex.w : 256U);
    uint32_t px_h = asset_h ? asset_h : (tex.h ? tex.h : 256U);
    double ppc_px = (double) m->grid.ppi * m->grid.cell_in;
    if (!f64_is_pos(ppc_px)) return false;

    double tile_w = locus_max(((double) px_w / ppc_px) * scale, 0.1);
    double tile_h = locus_max(((double) px_h / ppc_px) * scale, 0.1);
    if (!f64_all_finite(tile_w, tile_h) || tile_w <= 0.0 || tile_h <= 0.0)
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

            struct pos p0 = editor_world_to_screen(ed, make_pt(x0, y0));
            struct pos p1 = editor_world_to_screen(ed, make_pt(x1, y1));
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
        render_rect(layer, make_rect(p.x - 1, p.y - 1, 2, 2),
                (struct render_rect_opts) { .fill = g->color });
        return;
    }

    struct render_line_opts lopts = {
        .a_fg = g->color, .width = 1.0f, .cap = render_cap_butt,
    };
    render_line(layer, (struct line) { make_pos(p.x - arm, p.y), make_pos(p.x + arm, p.y) }, lopts);
    render_line(layer, (struct line) { make_pos(p.x, p.y - arm), make_pos(p.x, p.y + arm) }, lopts);
}

static void editor_render_square_dashed(
        const struct editor *ed, render_layer layer, const struct map_grid *g,
        int32_t c0, int32_t c1, int32_t r0, int32_t r1, int32_t sc0, int32_t sr0, int32_t step)
{
    struct render_line_opts lopts = { .a_fg = g->color, .width = 1.0f, .cap = render_cap_butt };
    double d0 = 0.2 * (double) step, d1 = 0.8 * (double) step;
    int32_t rc0 = (r0 / step) * step;
    int32_t cc0 = (c0 / step) * step;

    for (int32_t c = sc0; c <= c1; c += step) {
        if (c == 0 || c == (int32_t) g->w) continue;
        for (int32_t r = rc0; r < r1; r += step) {
            struct pos a = editor_world_to_screen(ed, make_pt((double) c, (double) r + d0));
            struct pos b = editor_world_to_screen(ed, make_pt((double) c, (double) r + d1));
            render_line(layer, (struct line) { a, b }, lopts);
        }
    }
    for (int32_t r = sr0; r <= r1; r += step) {
        if (r == 0 || r == (int32_t) g->h) continue;
        for (int32_t c = cc0; c < c1; c += step) {
            struct pos a = editor_world_to_screen(ed, make_pt((double) c + d0, (double) r));
            struct pos b = editor_world_to_screen(ed, make_pt((double) c + d1, (double) r));
            render_line(layer, (struct line) { a, b }, lopts);
        }
    }
}

static void editor_render_square_grid(
        const struct editor *ed, render_layer layer, const struct map_grid *g, struct bbox vis)
{
    double s = editor_px_per_cell(ed);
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
        struct render_line_opts lopts = { .a_fg = g->color, .width = 1.0f, .cap = render_cap_butt };
        for (int32_t c = sc0; c <= c1; c += step) {
            if (c == 0 || c == (int32_t) g->w) continue;
            struct pos a = editor_world_to_screen(ed, make_pt((double) c, (double) r0));
            struct pos b = editor_world_to_screen(ed, make_pt((double) c, (double) r1));
            render_line(layer, (struct line) { a, b }, lopts);
        }
        for (int32_t r = sr0; r <= r1; r += step) {
            if (r == 0 || r == (int32_t) g->h) continue;
            struct pos a = editor_world_to_screen(ed, make_pt((double) c0, (double) r));
            struct pos b = editor_world_to_screen(ed, make_pt((double) c1, (double) r));
            render_line(layer, (struct line) { a, b }, lopts);
        }
        return;
    }

    if (g->line == map_grid_line_dashed) {
        editor_render_square_dashed(ed, layer, g, c0, c1, r0, r1, sc0, sr0, step);
        return;
    }

    unit arm = (unit) locus_bound(llround(s * (double) step * 0.14), 2, 6);
    for (int32_t r = sr0; r <= r1; r += step) {
        if (r == 0 || r == (int32_t) g->h) continue;
        for (int32_t c = sc0; c <= c1; c += step) {
            if (c == 0 || c == (int32_t) g->w) continue;
            struct pos p = editor_world_to_screen(ed, make_pt((double) c, (double) r));
            editor_draw_grid_mark(layer, g, p, arm);
        }
    }
}

static void editor_draw_hex_edge(
        const struct editor *ed, render_layer layer,
        const struct map_grid *g, struct pt a_w, struct pt b_w)
{
    if (g->line == map_grid_line_dashed) {
        struct pt da = pt_lerp(a_w, b_w, 0.2);
        struct pt db = pt_lerp(a_w, b_w, 0.8);
        render_line(layer, (struct line) { editor_world_to_screen(ed, da), editor_world_to_screen(ed, db) },
                (struct render_line_opts) { .a_fg = g->color, .width = 1.0f, .cap = render_cap_butt });
        return;
    }
    render_line(layer, (struct line) { editor_world_to_screen(ed, a_w), editor_world_to_screen(ed, b_w) },
            (struct render_line_opts) { .a_fg = g->color, .width = 1.0f, .cap = render_cap_butt });
}

static void editor_render_hex_grid(
        const struct editor *ed, render_layer layer, const struct map_grid *g, struct bbox vis)
{
    double s = editor_px_per_cell(ed);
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
                struct pos p = editor_world_to_screen(ed, map_grid_cell_center(g, cell));
                editor_draw_grid_mark(layer, g, p, arm);
                continue;
            }

            struct pt v[6] = {0};
            map_grid_hex_vertices(g, cell, v);
            editor_draw_hex_edge(ed, layer, g, v[0], v[1]);
            editor_draw_hex_edge(ed, layer, g, v[1], v[2]);
            editor_draw_hex_edge(ed, layer, g, v[2], v[3]);
            if (row == r0 || col == c0) editor_draw_hex_edge(ed, layer, g, v[3], v[4]);
            if (row == r0 || col == c1) editor_draw_hex_edge(ed, layer, g, v[4], v[5]);
            if (row == r0 || col == c1) editor_draw_hex_edge(ed, layer, g, v[5], v[0]);
        }
    }
}

static void editor_render_grid(
        const struct editor *ed, render_layer layer, const struct map_grid *g, struct bbox vis)
{
    if (bbox_empty(vis)) return;
    if (g->kind == map_grid_square) editor_render_square_grid(ed, layer, g, vis);
    else editor_render_hex_grid(ed, layer, g, vis);
}

static void editor_render_level(
        const struct editor *ed,
        const struct map *m,
        const struct map_level *lvl,
        render_layer base,
        struct rect vis_frame,
        struct bbox vis_world,
        bool fill_well,
        const struct session_pick_preview *bg_preview)
{
    if (vis_frame.w <= 0 || vis_frame.h <= 0) return;

    render_clip_push(vis_frame);

    if (fill_well)
        render_rect(base, vis_frame, (struct render_rect_opts) { .fill = ui_st.bg.well });

    if (bg_preview && bg_preview->has_asset) {
        (void) editor_render_bg_tex(
                ed, m, base + 1, bg_preview->asset_id, bg_preview->uri,
                bg_preview->w, bg_preview->h, bg_preview->scale, bg_preview->tint,
                vis_world);
    }
    else if (lvl) {
        (void) editor_render_bg_tex(
                ed, m, base + 1, lvl->bg.asset.asset_id, strbuf_str(&lvl->bg.asset.uri),
                lvl->bg.asset.w, lvl->bg.asset.h, lvl->bg.scale, lvl->bg.tint,
                vis_world);
    }

    if (session_grid() && m->grid.visible)
        editor_render_grid(ed, base + 2, &m->grid, vis_world);

    render_clip_pop();
}

static void editor_render_below_blur(
        struct editor *ed,
        const struct map *m,
        render_layer layer,
        struct rect area,
        struct rect vis_frame,
        struct bbox vis_world)
{
    const struct map_level *lvl = map_active_level_c(m);
    size_t lvl_ix = lvl ? map_level_index(m, lvl->id) : SIZE_MAX;
    if (!lvl || !strbuf_empty(&lvl->bg.asset.uri) || !lvl->bg.blur_below ||
        lvl_ix == 0 || lvl_ix == SIZE_MAX || vis_frame.w <= 0 || vis_frame.h <= 0)
    {
        return;
    }

    const struct map_level *below = &m->levels.v[lvl_ix - 1];
    editor_blur_ensure(ed, area);

    render_target_begin(ed->blur.dst, rgba_nil());
    {
        render_layer bl = render_layer_push(editor_level_layers);
        editor_render_level(ed, m, below, bl, vis_frame, vis_world, true, nullptr);
        render_layer_pop();
    }
    render_target_end();

    render_target_blur(ed->blur.dst, ed->blur.dst, ed->blur.scratch, 4.0f);

    if (render_target_tex(ed->blur.dst)) {
        render_clip_push(vis_frame);
        render_target_draw(layer, ed->blur.dst, area,
                (struct render_tex_opts) { .tint = make_rgba(255, 255, 255, 140) });
        render_clip_pop();
    }
}


// -----------------------------------------------------------------------------
// overlays: ruler, cursor coords & highlight
// -----------------------------------------------------------------------------

static void editor_render_ruler(
        const struct editor *ed, const struct map *m,
        render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (!session_ruler() || !ed->ruler_drag.has_measure) return;

    struct pos sa = editor_world_to_screen(ed, ed->ruler_drag.start);
    struct pos sb = editor_world_to_screen(ed, ed->ruler_drag.end);
    render_line(layer_bg, (struct line) { sa, sb }, (struct render_line_opts) {
        .a_fg = ui_st.accent.fg, .width = 2.0f, .cap = render_cap_round,
    });
    struct render_circle_opts copts = {
        .center = ui_st.accent.fg, .stroke = ui_st.bg.canvas, .stroke_width = 1.5f,
    };
    render_circle(layer_bg, sa, 4.0, copts);
    render_circle(layer_bg, sb, 4.0, copts);

    double cells = pt_dist(ed->ruler_drag.start, ed->ruler_drag.end);
    double dist = cells * m->grid.cell_scale;
    locus_cleanup(strbuf_free) struct strbuf lbl = {0};
    if (m->grid.unit == map_unit_cells) {
        strbuf_setf(&lbl, "%.1f cells", cells);
    }
    else {
        struct str u = map_unit_str(m->grid.unit);
        strbuf_setf(&lbl, "%.1f %.*s \xc2\xb7 %.1f cells", dist, str_fmt(u), cells);
    }

    struct dim td = font_measure(ui_st.font.mono_sm, strbuf_str(&lbl));
    unit pw = td.w + ui_gap_md * 2;
    unit ph = td.h + ui_gap_sm * 2;
    struct pos lp = make_pos(
            locus_bound((sa.x + sb.x) / 2 + 8, area.x + 4, locus_max(area.x + 4, area.x + area.w - pw - 4)),
            locus_bound((sa.y + sb.y) / 2 - ph - 8, area.y + 4, locus_max(area.y + 4, area.y + area.h - ph - 4)));
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&lbl),
            ui_st.bg.panel, ui_st.accent.border, ui_st.fg.strong);
}

static void editor_render_coords(
        const struct editor *ed, const struct map *m,
        render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (!session_coords_on_cursor()) return;
    struct pos mp = ev_mouse_pos();
    if (ux_point_occluded(mp) || !rect_contains(area, mp)) return;

    struct render_line_opts copts = { .a_fg = ui_st.fg.muted, .width = 1.0f, .cap = render_cap_butt };
    render_line(layer_bg, (struct line) { make_pos(mp.x - 8, mp.y), make_pos(mp.x + 8, mp.y) }, copts);
    render_line(layer_bg, (struct line) { make_pos(mp.x, mp.y - 8), make_pos(mp.x, mp.y + 8) }, copts);

    struct map_cell cell = map_grid_pt_to_cell(&m->grid, editor_screen_to_world(ed, mp));
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    map_grid_fmt_cell(cell, &buf);

    struct dim td = font_measure(ui_st.font.mono_sm, strbuf_str(&buf));
    unit pw = td.w + ui_gap_md * 2;
    unit ph = td.h + ui_gap_sm * 2;
    struct pos lp = make_pos(
            locus_bound(mp.x + 12, area.x + 4, locus_max(area.x + 4, area.x + area.w - pw - 4)),
            locus_bound(mp.y + 12, area.y + 4, locus_max(area.y + 4, area.y + area.h - ph - 4)));
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&buf),
            ui_st.bg.panel, ui_st.border.base, ui_st.fg.base);
}

static void editor_render_highlight(
        const struct map *m, render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (!session_highlight_active()) return;
    const struct map_layer *layer = map_active_layer((struct map *) m);
    if (!layer) return;

    locus_cleanup(strbuf_free) struct strbuf lbl = {0};
    strbuf_setf(&lbl, "Active: %.*s", str_fmt(strbuf_str(&layer->name)));
    struct dim td = font_measure(ui_st.font.mono_sm, strbuf_str(&lbl));
    unit pw = td.w + ui_gap_md * 2;
    struct pos lp = make_pos(
            locus_max(area.x + 8, area.x + area.w - pw - 8),
            area.y + 8);
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&lbl),
            ui_st.accent.bg, ui_st.accent.border, ui_st.fg.strong);
}

static void editor_canvas_render(struct editor *ed, struct rect area)
{
    const struct map *m = session_map();
    if (area.w <= 0 || area.h <= 0 || !m) return;

    const struct map_grid *g = &m->grid;
    struct pos fp0 = editor_world_to_screen(ed, make_pt(0.0, 0.0));
    struct pos fp1 = editor_world_to_screen(ed, make_pt((double) g->w, (double) g->h));
    struct rect frame = make_rect(
            fp0.x, fp0.y,
            locus_max(fp1.x - fp0.x, (unit) 0),
            locus_max(fp1.y - fp0.y, (unit) 0));
    struct rect vis_frame = rect_intersect(area, frame);
    struct bbox vis_world = editor_vis_world(ed, m, vis_frame);

    render_layer l = render_layer_push(2 + editor_level_layers + editor_tool_layers + 2);
    render_clip_push(area);

    render_rect(l, area, (struct render_rect_opts) { .fill = ui_st.bg.canvas });
    if (vis_frame.w > 0 && vis_frame.h > 0)
        render_rect(l, vis_frame, (struct render_rect_opts) { .fill = ui_st.bg.well });

    const struct map_level *lvl = map_active_level_c(m);
    struct session_pick_preview bg_prev = {0};
    bool picking_lvl = lvl && session_pick_level_bg_preview(lvl->id, &bg_prev);
    bool preview_bg = picking_lvl && bg_prev.has_asset;

    if (!preview_bg)
        editor_render_below_blur(ed, m, l + 1, area, vis_frame, vis_world);

    editor_render_level(ed, m, lvl, l + 2, vis_frame, vis_world, false,
            preview_bg ? &bg_prev : nullptr);

    render_layer tool_base = l + 2 + editor_level_layers;
    struct editor_tool_slot *slot = editor_active_slot(ed);
    if (slot->ops && slot->ops->canvas_render)
        slot->ops->canvas_render(slot->state, tool_base, area);

    render_layer ov = tool_base + editor_tool_layers;
    if (frame.w > 0 && frame.h > 0) {
        struct rgba frame_col = picking_lvl
            ? ui_st.pick.border
            : (session_highlight_active() ? ui_st.accent.border : ui_st.border.strong);
        render_rect(tool_base, frame, (struct render_rect_opts) {
            .stroke = frame_col,
            .stroke_width = 1.0f,
        });
    }

    editor_render_ruler(ed, m, ov, ov + 1, area);
    editor_render_coords(ed, m, ov, ov + 1, area);
    editor_render_highlight(m, ov, ov + 1, area);

    render_clip_pop();
    render_layer_pop();
}
