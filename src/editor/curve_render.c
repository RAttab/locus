/* curve_render.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static bool editor_curve_seg_in_list(
        const uint32_t *segs, size_t len, uint32_t seg_ix)
{
    for (size_t i = 0; i < len; ++i) {
        if (segs[i] == seg_ix) return true;
    }
    return false;
}

static enum path_limit_level editor_flat_edge_level(
        const struct map_curve_flat *geom,
        const struct map_curve_flat *diag,
        const uint32_t *cross_hits,
        size_t cross_len,
        size_t e)
{
    if (!diag) return path_limit_ok;
    if (e < diag->edge.limit.len && diag->edge.limit.v[e] != path_limit_ok)
        return diag->edge.limit.v[e];
    if (geom && e < geom->edge.seg.len) {
        uint32_t seg_ix = geom->edge.seg.v[e];
        if (editor_curve_seg_in_list(diag->self_hits.v, diag->self_hits.len, seg_ix) ||
            editor_curve_seg_in_list(cross_hits, cross_len, seg_ix))
            return path_limit_over;
    }
    return path_limit_ok;
}

static void editor_draw_flat_limits_ex(
        render_layer layer,
        const struct map_curve_flat *geom,
        const struct map_curve_flat *diag,
        const uint32_t *cross_hits,
        size_t cross_len)
{
    if (!geom || !diag) return;
    for (size_t e = 0; e < geom->edge.seg.len; ++e) {
        enum path_limit_level lvl = editor_flat_edge_level(geom, diag, cross_hits, cross_len, e);
        if (lvl == path_limit_ok) continue;
        struct pos a = editor_world_to_screen(geom->pts.v[e]);
        struct pos b = editor_world_to_screen(geom->pts.v[(e + 1) % geom->pts.len]);
        const struct editor_stroke_style *ls = (lvl == path_limit_over)
            ? &editor_st.curve.limit.over : &editor_st.curve.limit.warn;
        render_line(layer, (struct line) { a, b }, (struct render_line_opts) {
            .a_fg = ls->color,
            .width = ls->width,
            .cap = render_cap_round,
        });
    }
}

static void editor_draw_flat_limits(
        render_layer layer, const struct map_curve_flat *geom, const struct map_curve_flat *diag)
{
    editor_draw_flat_limits_ex(layer, geom, diag, nullptr, 0);
}

static void editor_draw_flat_casing(
        render_layer layer, const struct map_curve_flat *geom, float width)
{
    if (!geom || geom->pts.len < 2) return;
    struct rgba casing = editor_st.curve.line.casing.color;
    for (size_t e = 0; e < geom->edge.seg.len; ++e) {
        struct pos a = editor_world_to_screen(geom->pts.v[e]);
        struct pos b = editor_world_to_screen(geom->pts.v[(e + 1) % geom->pts.len]);
        render_line(layer, (struct line) { a, b }, (struct render_line_opts) {
            .a_fg = casing, .width = width, .cap = render_cap_round,
        });
    }
}

static void editor_draw_flat_centerline_ex(
        render_layer layer, render_layer limit_layer,
        const struct map_curve_flat *geom, const struct map_curve_flat *diag,
        const uint32_t *cross_hits, size_t cross_len,
        struct rgba col, float width)
{
    if (!geom || !diag) return;
    for (size_t e = 0; e < geom->edge.seg.len; ++e) {
        if (editor_flat_edge_level(geom, diag, cross_hits, cross_len, e) != path_limit_ok)
            continue;
        struct pos a = editor_world_to_screen(geom->pts.v[e]);
        struct pos b = editor_world_to_screen(geom->pts.v[(e + 1) % geom->pts.len]);
        render_line(layer, (struct line) { a, b }, (struct render_line_opts) {
            .a_fg = col, .width = width, .cap = render_cap_round,
        });
    }
    editor_draw_flat_limits_ex(limit_layer, geom, diag, cross_hits, cross_len);
}

static void editor_draw_flat_centerline(
        render_layer layer, render_layer limit_layer,
        const struct map_curve_flat *geom, const struct map_curve_flat *diag,
        struct rgba col, float width)
{
    editor_draw_flat_centerline_ex(layer, limit_layer, geom, diag, nullptr, 0, col, width);
}

void editor_curve_draw_dashed(
        render_layer layer, struct pt a_w, struct pt b_w,
        struct rgba color, float width, double ppc)
{
    if (!pt_finite(a_w) || !pt_finite(b_w) || !f64_is_pos(ppc)) return;
    double len_px = pt_dist(a_w, b_w) * ppc;
    if (!isfinite(len_px) || len_px < 1.0) return;

    double step_px = editor_st.dash.step_px;
    size_t n = (size_t) locus_bound(ceil(len_px / step_px), 1.0, 128.0);
    struct render_line_opts opts = {
        .a_fg = color, .width = width, .cap = render_cap_butt,
    };
    for (size_t i = 0; i < n; ++i) {
        double t0 = (double) i / (double) n;
        double t1 = ((double) i + editor_st.dash.duty) / (double) n;
        struct pos sa = editor_world_to_screen(pt_lerp(a_w, b_w, t0));
        struct pos sb = editor_world_to_screen(pt_lerp(a_w, b_w, locus_min(t1, 1.0)));
        render_line(layer, (struct line) { sa, sb }, opts);
    }
}

static void editor_curve_draw_ring_outline(
        render_layer layer,
        const struct map_curve_flat *flat,
        struct rgba color,
        float width,
        double ppc)
{
    if (!flat || flat->pts.len < 2) return;
    size_t seg_n = flat->edge.seg.len;
    for (size_t e = 0; e < seg_n; ++e) {
        struct pt a = flat->pts.v[e];
        struct pt b = flat->pts.v[(e + 1) % flat->pts.len];
        if (pt_dist(a, b) * ppc >= editor_st.dash.step_px) {
            editor_curve_draw_dashed(layer, a, b, color, width, ppc);
        }
        else {
            render_line(layer, (struct line) {
                editor_world_to_screen(a), editor_world_to_screen(b),
            }, (struct render_line_opts) {
                .a_fg = color, .width = width, .cap = render_cap_round,
            });
        }
    }
}

static void editor_curve_render_centerline(
        const struct editor_curve_edit *ce, render_layer base, double ppc)
{
    const struct map_curve_flat *diag = &ce->flat;
    const uint32_t *cross_hits = nullptr;
    size_t cross_len = 0;

    if (ce->mode == editor_curve_edit && ce->entity_id != map_id_nil && ce->ring_id > 0) {
        const struct map *m = session_map();
        const struct map_area *area = m ? map_area_get_c(m, ce->entity_id) : nullptr;
        const struct map_area_geom *geom = (editor_active && area)
            ? editor_cache_area_geom(editor_active, area, editor_curve_tol(ppc))
            : nullptr;

        if (area) {
            const struct editor_stroke_style *sib = &editor_st.curve.line.sibling;
            for (size_t i = 0; i < area->rings.len; ++i) {
                const struct map_area_ring *ring = &area->rings.v[i];
                if (ring->id == ce->ring_id) continue;
                const struct map_area_ring_geom *rg = map_area_geom_find_ring(geom, ring->id);
                if (rg) {
                    editor_curve_draw_ring_outline(base, &rg->flat, sib->color, sib->width, ppc);
                }
                else {
                    locus_cleanup(map_curve_flat_free) struct map_curve_flat sib_flat = {0};
                    if (map_curve_flatten(&ring->curve, editor_curve_tol(ppc), &sib_flat))
                        editor_curve_draw_ring_outline(base, &sib_flat, sib->color, sib->width, ppc);
                }
            }
        }

        const struct map_area_ring_geom *rg = map_area_geom_find_ring(geom, ce->ring_id);
        if (rg) {
            if (rg->flat.edge.seg.len == ce->flat.edge.seg.len)
                diag = &rg->flat;
            cross_hits = rg->cross_hits.v;
            cross_len = rg->cross_hits.len;
        }
    }
    else if (ce->mode == editor_curve_edit && ce->entity_id != map_id_nil) {
        const struct map_curve_flat *ent_diag = editor_entity_flat(ce->entity_id);
        if (ent_diag && ent_diag->edge.seg.len == ce->flat.edge.seg.len)
            diag = ent_diag;
    }

    const typeof(editor_st.curve.line) *ls = &editor_st.curve.line;
    editor_draw_flat_casing(base, &ce->flat, ls->casing.width);
    editor_draw_flat_centerline_ex(
            base, base + 1, &ce->flat, diag, cross_hits, cross_len,
            ls->active.color, ls->active.width);

    if (ce->mode != editor_curve_draw || ce->draw.pulling || !ce->draft.pts.len)
        return;

    struct pt p0 = ce->draft.pts.v[ce->draft.pts.len - 1].pos;
    struct pt p1 = ce->draw.cursor_world;
    if (!ce->draw.has_c1) {
        editor_curve_draw_dashed(base, p0, p1, ls->preview.color, ls->preview.width, ppc);
        return;
    }

    locus_cleanup(arr_cleanup) pt_arr tmp = {0};
    arr_push(&tmp, p0);
    curve_cubic_to(&tmp, p0, ce->draw.c1, pt_lerp(p0, p1, 2.0 / 3.0), p1,
            editor_curve_tol(ppc));
    for (size_t i = 0; i + 1 < tmp.len; ++i) {
        render_line(base, (struct line) {
            editor_world_to_screen(tmp.v[i]),
            editor_world_to_screen(tmp.v[i + 1]),
        }, (struct render_line_opts) {
            .a_fg = ls->preview.color, .width = ls->preview.width, .cap = render_cap_round,
        });
    }
}

static void editor_curve_draw_handle(
        render_layer layer_arm, render_layer layer_dot,
        struct pos anchor, struct pos h_pos, bool hi)
{
    const typeof(editor_st.curve.handle) *hs = &editor_st.curve.handle;
    const struct editor_handle_state *st = hi ? &hs->hover : &hs->idle;
    render_line(layer_arm, (struct line) { anchor, h_pos }, (struct render_line_opts) {
        .a_fg = hs->casing.color, .width = hs->casing.width, .cap = render_cap_butt,
    });
    render_line(layer_arm, (struct line) { anchor, h_pos }, (struct render_line_opts) {
        .a_fg = st->arm, .width = hs->arm_w, .cap = render_cap_butt,
    });
    render_circle(layer_dot, h_pos, st->halo.radius, (struct render_circle_opts) {
        .center = st->halo.fill,
    });
    render_circle(layer_dot, h_pos, st->dot.radius, (struct render_circle_opts) {
        .center = st->dot.fill,
        .stroke = st->dot.stroke.color,
        .stroke_width = st->dot.stroke.width,
    });
}

static void editor_curve_render_handles(
        const struct editor_curve_edit *ce, render_layer base)
{
    if (ce->draft.catmull_rom) return;
    if (ce->mode == editor_curve_draw) {
        if (!ce->draft.pts.len) return;
        size_t last = ce->draft.pts.len - 1;
        struct pos anchor = editor_world_to_screen(ce->draft.pts.v[last].pos);
        if (ce->draw.has_c1)
            editor_curve_draw_handle(base, base + 2, anchor, editor_world_to_screen(ce->draw.c1), true);
        if (last >= 1 && ce->draft.segs.v[last - 1].kind == map_seg_cubic) {
            editor_curve_draw_handle(
                    base, base + 2, anchor,
                    editor_world_to_screen(ce->draft.segs.v[last - 1].c2), false);
        }
        return;
    }

    size_t n = ce->draft.pts.len;
    size_t seg_n = map_curve_seg_count(&ce->draft);
    for (size_t i = 0; i < seg_n; ++i) {
        const struct map_curve_seg *seg = &ce->draft.segs.v[i];
        if (seg->kind != map_seg_quad && seg->kind != map_seg_cubic) continue;

        struct pos p0 = editor_world_to_screen(ce->draft.pts.v[i].pos);
        struct pos p1 = editor_world_to_screen(ce->draft.pts.v[(i + 1) % n].pos);
        bool h1_hi = (ce->hover.kind == editor_curve_hit_handle &&
                      ce->hover.seg_ix == i && ce->hover.handle_ix == 1) ||
                     (ce->active.kind == editor_curve_hit_handle &&
                      ce->active.seg_ix == i && ce->active.handle_ix == 1);
        editor_curve_draw_handle(base, base + 2, p0, editor_world_to_screen(seg->c1), h1_hi);

        if (seg->kind == map_seg_quad) {
            const struct editor_stroke_style *qt = &editor_st.curve.handle.quad_tan;
            render_line(base, (struct line) { p1, editor_world_to_screen(seg->c1) },
                    (struct render_line_opts) { .a_fg = qt->color, .width = qt->width });
        }
        else {
            bool h2_hi = (ce->hover.kind == editor_curve_hit_handle &&
                          ce->hover.seg_ix == i && ce->hover.handle_ix == 2) ||
                         (ce->active.kind == editor_curve_hit_handle &&
                          ce->active.seg_ix == i && ce->active.handle_ix == 2);
            editor_curve_draw_handle(base, base + 2, p1, editor_world_to_screen(seg->c2), h2_hi);
        }
    }
}

static void editor_curve_render_fillets(
        const struct editor_curve_edit *ce, render_layer base, double ppc)
{
    if (ce->mode != editor_curve_edit || ce->draft.catmull_rom) return;

    const typeof(editor_st.curve.fillet) *fs = &editor_st.curve.fillet;

    for (size_t i = 0; i < ce->draft.pts.len; ++i) {
        struct editor_curve_fillet fg = {0};
        if (!editor_curve_fillet_geom(&ce->draft, i, ppc, &fg)) continue;

        if (ce->draft.pts.v[i].fillet > 1e-9) {
            struct pt corner = ce->draft.pts.v[i].pos;
            editor_curve_draw_dashed(base, fg.tan.in, corner, fs->ghost.color, fs->ghost.width, ppc);
            editor_curve_draw_dashed(base, corner, fg.tan.out, fs->ghost.color, fs->ghost.width, ppc);
        }

        bool hi = (ce->hover.kind == editor_curve_hit_fillet && ce->hover.vert_ix == i) ||
                  (ce->active.kind == editor_curve_hit_fillet && ce->active.vert_ix == i);
        const struct editor_fillet_state *st = hi ? &fs->hover : &fs->idle;
        struct pos fp = editor_world_to_screen(fg.ring);
        render_circle(base + 1, fp, st->halo.radius, (struct render_circle_opts) {
            .inner_radius = st->halo.inner_r,
            .center = st->halo.fill,
        });
        render_circle(base + 1, fp, st->ring.radius, (struct render_circle_opts) {
            .inner_radius = st->ring.inner_r,
            .center = st->ring.fill,
            .stroke = st->ring.stroke.color,
            .stroke_width = st->ring.stroke.width,
        });
    }
}

static bool editor_curve_edge_is_focused(
        const struct editor_curve_edit *ce, uint32_t seg_ix)
{
    if ((ce->hover.kind == editor_curve_hit_mid || ce->hover.kind == editor_curve_hit_edge) &&
        ce->hover.seg_ix == seg_ix)
        return true;
    if ((ce->active.kind == editor_curve_hit_mid || ce->active.kind == editor_curve_hit_edge) &&
        ce->active.seg_ix == seg_ix)
        return true;
    return false;
}

static void editor_curve_render_midpoints(
        const struct editor_curve_edit *ce, render_layer base)
{
    if (ce->mode != editor_curve_edit || ce->draft.catmull_rom) return;

    const typeof(editor_st.curve.mid) *ms = &editor_st.curve.mid;
    double hide_d2 = ms->hide_edge_px * ms->hide_edge_px;
    size_t n = ce->draft.pts.len;
    size_t seg_n = map_curve_seg_count(&ce->draft);
    for (size_t i = 0; i < seg_n; ++i) {
        bool focused = editor_curve_edge_is_focused(ce, (uint32_t) i);
        if (!focused) {
            struct pos pa = editor_world_to_screen(ce->draft.pts.v[i].pos);
            struct pos pb = editor_world_to_screen(ce->draft.pts.v[(i + 1) % n].pos);
            double dx = (double) (pb.x - pa.x);
            double dy = (double) (pb.y - pa.y);
            if (dx * dx + dy * dy < hide_d2) continue;
        }

        double s = 0.0;
        struct map_curve_sample smp = {0};
        if (!map_curve_seg_to_arc(&ce->flat, (uint32_t) i, 0.5, &s) ||
            !map_curve_eval_arc(&ce->flat, s, &smp))
        {
            continue;
        }
        struct pos mp = editor_world_to_screen(smp.pos);
        bool hi = (ce->hover.kind == editor_curve_hit_mid && ce->hover.seg_ix == i) ||
                  (ce->active.kind == editor_curve_hit_mid && ce->active.seg_ix == i);
        const struct editor_mid_state *st = hi ? &ms->hover : (focused ? &ms->focused : &ms->idle);
        if (st->halo.half > 0) {
            unit halo = st->halo.half;
            render_rect(base + 1, make_rect(mp.x - halo, mp.y - halo, halo * 2, halo * 2),
                    (struct render_rect_opts) {
                        .fill = st->halo.fill,
                        .angle = (float) (M_PI * 0.25),
                    });
        }
        unit half = st->box.half;
        render_rect(base + 1, make_rect(mp.x - half, mp.y - half, half * 2, half * 2),
                (struct render_rect_opts) {
                    .fill = st->box.fill,
                    .stroke = st->box.stroke.color,
                    .stroke_width = st->box.stroke.width,
                    .angle = (float) (M_PI * 0.25),
                });
    }
}

static void editor_curve_draw_dot(render_layer layer, struct pos p, const struct editor_dot_style *ds)
{
    render_circle(layer, p, ds->radius, (struct render_circle_opts) {
        .inner_radius = ds->inner_r,
        .center = ds->fill,
        .stroke = ds->stroke.color,
        .stroke_width = ds->stroke.width,
    });
}

static void editor_curve_draw_snap_pt(render_layer layer, struct editor_snap_pt snap)
{
    if (!snap.snapped_vert && !snap.snapped_grid) return;
    struct pos p = editor_world_to_screen(snap.world);
    editor_curve_draw_dot(layer, p,
            snap.snapped_vert ? &editor_st.curve.snap.vert : &editor_st.curve.snap.grid);
}

static void editor_curve_render_verts_and_snap(
        const struct editor_curve_edit *ce, render_layer base)
{
    for (size_t i = 0; i < ce->draft.pts.len; ++i) {
        struct pos vp = editor_world_to_screen(ce->draft.pts.v[i].pos);
        bool hi = (ce->mode == editor_curve_edit) &&
                  ((ce->hover.kind == editor_curve_hit_vert && ce->hover.vert_ix == i) ||
                   (ce->active.kind == editor_curve_hit_vert && ce->active.vert_ix == i));
        const struct editor_vert_state *vs = hi
            ? &editor_st.curve.vert.hover : &editor_st.curve.vert.idle;
        unit halo = vs->halo.half;
        render_rect(base + 2, make_rect(vp.x - halo, vp.y - halo, halo * 2, halo * 2),
                (struct render_rect_opts) {
                    .fill = vs->halo.fill,
                    .radius = vs->halo.radius,
                });
        unit half = vs->box.half;
        render_rect(base + 2, make_rect(vp.x - half, vp.y - half, half * 2, half * 2),
                (struct render_rect_opts) {
                    .fill = vs->box.fill,
                    .stroke = vs->box.stroke.color,
                    .stroke_width = vs->box.stroke.width,
                    .radius = vs->box.radius,
                });
    }

    if (ce->mode == editor_curve_draw && ce->draw.close_hover && ce->draft.pts.len >= 2) {
        struct pos p0 = editor_world_to_screen(ce->draft.pts.v[0].pos);
        editor_curve_draw_dot(base + 2, p0, &editor_st.curve.snap.close);
    }

    bool show_snap = (ce->mode == editor_curve_draw) ||
        (ce->mode == editor_curve_edit && ce->drag.active && ce->active.kind == editor_curve_hit_vert);
    if (show_snap) editor_curve_draw_snap_pt(base + 2, ce->hover_snap);
}

void editor_curve_render(
        const struct editor_curve_edit *ce, render_layer base, struct rect area)
{
    assert(ce);
    if (ce->mode == editor_curve_idle || !ce->draft.pts.len) return;
    if (area.w <= 0 || area.h <= 0) return;

    double ppc = editor_px_per_cell();
    render_clip_push(area);
    editor_curve_render_centerline(ce, base, ppc);
    editor_curve_render_handles(ce, base);
    editor_curve_render_fillets(ce, base, ppc);
    editor_curve_render_midpoints(ce, base);
    editor_curve_render_verts_and_snap(ce, base);
    render_clip_pop();
}

void editor_curve_tool_render_snap(
        const struct editor_curve_edit *ce, render_layer base, struct rect area)
{
    if (!ce || ce->mode == editor_curve_draw) return;
    if (ce->mode == editor_curve_edit &&
        (ce->drag.active || ce->drag.pending || ce->hover.kind != editor_curve_hit_none))
    {
        return;
    }
    struct pos mp = ev_mouse_pos();
    if (chrome_point_occluded(mp) || !rect_contains(area, mp)) return;

    const struct map *m = session_map();
    if (!m) return;
    struct editor_snap_pt sp = editor_snap_curve_pt(
            m, editor_screen_to_world(mp), map_id_nil, SIZE_MAX, editor_px_per_cell());
    editor_curve_draw_snap_pt(base, sp);
}
