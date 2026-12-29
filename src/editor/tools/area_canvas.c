/* area_canvas.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void area_canvas_cancel_drag(void *ctx)
{
    struct area_tool *at = ctx;
    if (!at) return;
    at->drag.active = false;
    arr_clear(&at->drag.freehand);
    map_curve_arr_free(&at->brush.preview.curves);
    at->brush.preview.pts_len = 0;
    editor_curve_cancel_drag(&at->curve);
}

static bool area_canvas_effective_bool(
        const struct area_tool *at, const struct map_area *area,
        bool alt_held, enum map_area_bool_op *out_op)
{
    if (!area || (at->bool_mode == area_bool_new && !alt_held)) return false;

    if (alt_held) *out_op = map_area_bool_subtract;
    else if (at->bool_mode == area_bool_union) *out_op = map_area_bool_union;
    else if (at->bool_mode == area_bool_subtract) *out_op = map_area_bool_subtract;
    else *out_op = map_area_bool_intersect;
    return true;
}

static struct rgba area_canvas_preview_color(const struct area_tool *at, const struct map_area *area)
{
    enum map_area_bool_op op = map_area_bool_union;
    bool alt = ev_mods_has(ev_mods(), ev_mods_alt);
    if (!area_canvas_effective_bool(at, area, alt, &op)) return editor_st.area.preview.add;
    if (op == map_area_bool_subtract)  return editor_st.area.preview.sub;
    if (op == map_area_bool_intersect) return editor_st.area.preview.isect;
    return editor_st.area.preview.add;
}

static void area_canvas_draw_ring_poly_outline(
        render_layer layer, const struct map_curve_flat *flat, struct rgba col, float width)
{
    if (!flat || flat->pts.len < 2) return;
    for (size_t i = 0; i < flat->pts.len; ++i) {
        struct pos a = editor_world_to_screen(flat->pts.v[i]);
        struct pos b = editor_world_to_screen(flat->pts.v[(i + 1) % flat->pts.len]);
        render_line(layer, (struct line) { a, b }, (struct render_line_opts) {
            .a_fg = col, .width = width, .cap = render_cap_round,
        });
    }
}

static void area_canvas_draw_curves_preview(
        render_layer base, const struct map_curve *curves, size_t len,
        struct rect area_rect, struct rgba line_col)
{
    if (!curves || !len) return;
    locus_cleanup(poly_free) struct poly poly = {0};

    for (size_t i = 0; i < len; ++i) {
        locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
        if (!map_curve_flatten(&curves[i], editor_curve_canvas_tol, &flat) ||
            flat.pts.len < 3)
            continue;

        poly_add_ring(&poly, flat.pts.v, flat.pts.len, poly_ring_auto);
        area_canvas_draw_ring_poly_outline(
                base + 1, &flat, line_col, editor_st.area.preview.outline_w);
    }

    if (poly.rings.len > 0) {
        struct rgba wash = rgba_alpha(line_col, editor_st.area.preview.wash_alpha);
        render_poly(base, &poly, (struct render_poly_opts) {
            .color = wash, .area = editor_world_proj(area_rect),
        });
    }
}

static void area_canvas_commit_curves(
        struct area_tool *at, const struct map *m,
        const struct map_curve *curves, size_t len, bool alt_held)
{
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl || !curves || !len) return;

    const struct map_area *area = area_tool_active_area(at, m);
    enum map_area_bool_op bop = map_area_bool_union;
    if (area_canvas_effective_bool(at, area, alt_held, &bop)) {
        if (!editor_entity_unlocked(m, area->id)) {
            chrome_log(st_warn, "Target area layer is locked");
            return;
        }

        enum map_area_bool_status st = session_area_apply_bool_curves(
                area->id, curves, len, bop);
        if (st == map_area_bool_empty)
            chrome_log(st_warn, "Boolean result is empty");
        else if (st != map_area_bool_ok)
            chrome_log(st_error, "Area boolean operation failed");
        return;
    }
    if (at->inspect.active) return;

    struct map_area na = map_area_default();
    struct bbox cb = {0};
    bool has_cb = false;
    for (size_t i = 0; i < len; ++i) {
        if (!curves[i].closed || curves[i].pts.len < 3) continue;
        struct bbox rb = map_curve_bounds(&curves[i], 0.0);
        if (bbox_valid(rb)) {
            cb = has_cb ? bbox_union(cb, rb) : rb;
            has_cb = true;
        }
        (void) map_area_add_ring(&na, &curves[i]);
    }
    if (!na.rings.len) {
        map_area_free(&na);
        return;
    }
    na.origin = has_cb ? make_pt(cb.x0, cb.y0) : pt_nil();
    map_id id = session_add_area(lvl->id, &na);
    map_area_free(&na);

    if (id != map_id_nil) {
        at->active.op = map_id_nil;
        at->bool_mode = area_bool_union;
        session_select_set(&id, 1);
        area_tool_sync(at, 0);
    }
}

static struct map_area_brush_opts area_canvas_brush_opts(
        const struct area_tool *at, double ppc)
{
    double rdp_tol = f64_is_pos(ppc)
        ? locus_bound(1.5 / ppc, 0.008, 0.04)
        : 0.02;
    return (struct map_area_brush_opts) {
        .radius = at->brush.radius,
        .roughness = at->brush.roughness,
        .rdp_tol = locus_min(rdp_tol, 0.08 * at->brush.radius),
        .catmull_rom = at->brush.smooth,
    };
}

static void area_canvas_rebuild_brush_preview(struct area_tool *at, double ppc)
{
    if (!at->drag.freehand.len) {
        map_curve_arr_free(&at->brush.preview.curves);
        at->brush.preview.pts_len = 0;
        at->brush.preview.ppc = 0.0;
        return;
    }
    struct map_area_brush_opts bopts = area_canvas_brush_opts(at, ppc);
    if (!map_area_shape_brush(
            at->drag.freehand.v, at->drag.freehand.len, bopts, &at->brush.preview.curves))
    {
        map_curve_arr_free(&at->brush.preview.curves);
    }
    at->brush.preview.pts_len = at->drag.freehand.len;
    at->brush.preview.ppc = ppc;
}


// -----------------------------------------------------------------------------
// [All | Pick] target picking mode
// -----------------------------------------------------------------------------

static void area_canvas_toggle_pick_id(
        const struct map_area_op *op, const struct map_area_geom *geom,
        bool by_isl, uint32_t hit_id)
{
    locus_cleanup(map_area_op_free) struct map_area_op tmp = {0};
    if (op->target.mode == map_area_target_all) {
        for (size_t i = 0; i < geom->rings.len; ++i) {
            const struct map_area_ring_geom *rg = &geom->rings.v[i];
            if (by_isl && rg->is_hole) continue;
            uint32_t id = by_isl ? rg->island_id : rg->ring_id;
            if (id != hit_id) arr_push(&tmp.target.ring_ids, id);
        }
    }
    else {
        arr_copy(&tmp.target.ring_ids, &op->target.ring_ids);
        map_area_op_toggle_target(&tmp, hit_id);
    }
    (void) session_set_area_op_target(
            op->id, map_area_target_pick, tmp.target.ring_ids.v, tmp.target.ring_ids.len,
            str_lit("Toggle Area Target"));
}

static void area_canvas_pick_event(
        struct area_tool *at, const struct map *m, struct rect area_rect)
{
    if (ui_cmd_poll_scope(chrome_scope_editor_area_pick) == chrome_cmd_area_pick_done ||
        editor_right_clicked())
    {
        at->pick_hover_id = map_area_ring_nil;
        chrome_workspace_set_area_pick(false);
        return;
    }

    if (!ui_focus_is_text_input() && !ui_overlay_active()) {
        ev_foreach_key(ev) {
            if (ev->state == ev_state_down && ev->c == ev_key_return &&
                !(ev->mods & ui_shortcut_mod_mask))
            {
                ev_consume_key(ev);
                at->pick_hover_id = map_area_ring_nil;
                chrome_workspace_set_area_pick(false);
                return;
            }
        }
    }

    const struct map_area *area = nullptr;
    const struct map_area_op *op = (m && at->active.op)
        ? map_area_op_get_c(m, at->active.op, &area) : nullptr;
    if (!op || !area || area->id != at->active.area || !editor_entity_unlocked(m, op->id)) {
        at->pick_hover_id = map_area_ring_nil;
        chrome_workspace_set_area_pick(false);
        return;
    }

    const struct map_area_geom *geom = editor_active
        ? editor_cache_area_geom(editor_active, area, editor_curve_canvas_tol) : nullptr;
    if (!geom) return;

    struct pos mp = ev_mouse_pos();
    bool in_area = rect_contains(area_rect, mp) && !chrome_point_occluded(mp) && !ui_capture_any();
    at->pick_hover_id = map_area_ring_nil;
    if (!in_area) return;

    struct pt wp = editor_screen_to_world(mp);
    double ppc = editor_px_per_cell();
    bool by_isl = (op->kind == map_area_op_floor || op->kind == map_area_op_scatter);
    uint32_t hit = map_area_ring_nil;
    if (by_isl)
        (void) map_area_hit_island(geom, wp, &hit);
    else
        (void) map_area_hit_outline(geom, wp, locus_max(10.0 / ppc, 0.2), &hit, nullptr);
    at->pick_hover_id = hit;

    if (hit == map_area_ring_nil) return;
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);
        area_canvas_toggle_pick_id(op, geom, by_isl, hit);
        return;
    }
}

static void area_canvas_pick_render_island(
        const struct area_tool *at,
        const struct map_area_geom *geom,
        const struct map_area_op *op,
        size_t isl_ix,
        render_layer base,
        struct render_proj proj,
        struct poly *ip)
{
    const struct map_area_ring_geom *rg = &geom->rings.v[isl_ix];
    poly_clear(ip);
    if (rg->flat.pts.len >= 3)
        poly_add_ring(ip, rg->flat.pts.v, rg->flat.pts.len, poly_ring_outer);
    for (size_t h = 0; h < geom->rings.len; ++h) {
        const struct map_area_ring_geom *hg = &geom->rings.v[h];
        if (hg->is_hole && hg->parent_ix == isl_ix && hg->flat.pts.len >= 3)
            poly_add_ring(ip, hg->flat.pts.v, hg->flat.pts.len, poly_ring_hole);
    }

    bool inc = map_area_op_targets_ring(op, rg->island_id);
    bool hov = (rg->island_id == at->pick_hover_id);
    const typeof(editor_st.area.pick.island) *is = &editor_st.area.pick.island;
    const typeof(is->inc) *st = inc ? &is->inc : &is->exc;
    bool fill_ok = !geom->has_error || poly_clean(ip, ip);
    if (fill_ok && ip->rings.len > 0)
        render_poly(base, ip, (struct render_poly_opts) { .color = st->fill, .area = proj });

    const struct editor_stroke_style *edge = hov ? &is->hover : &st->edge;
    area_canvas_draw_ring_poly_outline(base + (hov ? 2 : 1), &rg->flat, edge->color, edge->width);
    for (size_t h = 0; h < geom->rings.len; ++h) {
        const struct map_area_ring_geom *hg = &geom->rings.v[h];
        if (hg->is_hole && hg->parent_ix == isl_ix)
            area_canvas_draw_ring_poly_outline(base + (hov ? 2 : 1), &hg->flat, edge->color, edge->width);
    }
}

static void area_canvas_pick_render(
        const struct area_tool *at, render_layer base, struct rect area_rect)
{
    const struct map *m = session_map();
    const struct map_area *area = nullptr;
    const struct map_area_op *op = (m && at->active.op)
        ? map_area_op_get_c(m, at->active.op, &area) : nullptr;
    if (!op || !area) return;

    const struct map_area_geom *geom = editor_active
        ? editor_cache_area_geom(editor_active, area, editor_curve_canvas_tol) : nullptr;
    if (!geom) return;

    bool by_isl = (op->kind == map_area_op_floor || op->kind == map_area_op_scatter);
    struct render_proj proj = editor_world_proj(area_rect);
    render_clip_push(area_rect);

    if (by_isl) {
        locus_cleanup(poly_free) struct poly ip = {0};
        for (size_t i = 0; i < geom->rings.len; ++i) {
            if (!geom->rings.v[i].is_hole)
                area_canvas_pick_render_island(at, geom, op, i, base, proj, &ip);
        }
    }
    else {
        const typeof(editor_st.area.pick.ring) *rs = &editor_st.area.pick.ring;
        for (size_t i = 0; i < geom->rings.len; ++i) {
            const struct map_area_ring_geom *rg = &geom->rings.v[i];
            bool inc = map_area_op_targets_ring(op, rg->ring_id);
            bool hov = (rg->ring_id == at->pick_hover_id);
            if (hov) {
                area_canvas_draw_ring_poly_outline(
                        base + 1, &rg->flat, rs->hover.color, rs->hover.width);
            }
            const struct editor_stroke_style *st = inc ? &rs->inc : &rs->exc;
            area_canvas_draw_ring_poly_outline(base + (hov ? 2 : 0), &rg->flat, st->color, st->width);
        }
    }

    render_clip_pop();
}

void editor_area_pick_canvas_event(struct rect area_rect)
{
    struct area_tool *at = area_tool_state();
    if (at) area_canvas_pick_event(at, session_map(), area_rect);
}

void editor_area_pick_canvas_render(render_layer base, struct rect area_rect)
{
    const struct area_tool *at = area_tool_state();
    if (at) area_canvas_pick_render(at, base, area_rect);
}


// -----------------------------------------------------------------------------
// canvas commands, shape drawing & multi-ring editing
// -----------------------------------------------------------------------------

static void area_canvas_toggle_catmull(
        struct area_tool *at, struct editor_curve_edit *ce)
{
    if (ce && ce->mode == editor_curve_edit && ce->entity_id != map_id_nil) {
        const struct map *m = session_map();
        if (!editor_curve_target_unlocked(m, ce)) {
            editor_curve_clear(ce);
            return;
        }
        if (ce->drag.active || ce->drag.pending)
            editor_curve_cancel_drag(ce);

        const struct map_curve *cur = editor_curve_target_get(ce);
        if (!cur) return;
        struct map_curve next = map_curve_clone(cur);
        if (map_curve_set_catmull(&next, !cur->catmull_rom)) {
            (void) editor_curve_target_commit(ce, &next, str_lit("Toggle Auto-Smooth"), 0);
            (void) editor_curve_sync_entity(ce);
            editor_render_invalidate();
        }
        map_curve_free(&next);
        return;
    }

    if (at->shape == area_shape_brush) {
        at->brush.smooth = !at->brush.smooth;
        if (at->drag.active && at->drag.shape == area_shape_brush) {
            area_canvas_rebuild_brush_preview(at, editor_px_per_cell());
            engine_redraw();
        }
        return;
    }

    at->catmull = !at->catmull;
    if (at->curve.mode == editor_curve_draw)
        editor_curve_set_draft_flags(&at->curve, true, at->catmull);
}

static bool area_tool_poll_cmds(
        struct area_tool *at, struct editor_curve_edit *ce, bool *out_cancel)
{
    if (out_cancel) *out_cancel = false;
    ui_cmd_t cmd = ui_cmd_poll_scope(chrome_scope_editor_area);
    if (!cmd) return false;

    bool inspect_idle = at->inspect.active && !at->inspect.bool_active;
    switch (cmd)
    {
    case chrome_cmd_area_shape_rect:     { area_tool_set_shape(at, area_shape_rect); break; }
    case chrome_cmd_area_shape_ellipse:  { area_tool_set_shape(at, area_shape_ellipse); break; }
    case chrome_cmd_area_shape_curve:    { area_tool_set_shape(at, area_shape_curve); break; }
    case chrome_cmd_area_shape_freehand: { area_tool_set_shape(at, area_shape_freehand); break; }
    case chrome_cmd_area_shape_brush:    { area_tool_set_shape(at, area_shape_brush); break; }
    case chrome_cmd_area_bool_new: {
        if (inspect_idle) return false;
        if (at->inspect.active) area_tool_set_inspect_bool(at, false, area_bool_new);
        else area_tool_set_bool(at, area_bool_new);
        break;
    }
    case chrome_cmd_area_bool_union: {
        if (at->inspect.active) area_tool_set_inspect_bool(at, true, area_bool_union);
        else area_tool_set_bool(at, area_bool_union);
        break;
    }
    case chrome_cmd_area_bool_subtract: {
        if (at->inspect.active) area_tool_set_inspect_bool(at, true, area_bool_subtract);
        else area_tool_set_bool(at, area_bool_subtract);
        break;
    }
    case chrome_cmd_area_bool_intersect: {
        if (at->inspect.active) area_tool_set_inspect_bool(at, true, area_bool_intersect);
        else area_tool_set_bool(at, area_bool_intersect);
        break;
    }
    case chrome_cmd_area_auto_smooth: { area_canvas_toggle_catmull(at, ce); break; }
    case chrome_cmd_area_cancel: {
        if (ui_focus_is_text_input()) return false;
        if (inspect_idle) {
            if (out_cancel) *out_cancel = true;
            return true;
        }
        if (at->drag.active) {
            area_canvas_cancel_drag(at);
        }
        else if (at->curve.mode == editor_curve_draw) {
            editor_curve_clear(&at->curve);
        }
        else if (at->inspect.active) {
            area_tool_set_inspect_bool(at, false, area_bool_new);
        }
        else if (at->curve.mode == editor_curve_edit) {
            if (at->curve.drag.active || at->curve.drag.pending)
                editor_curve_cancel_drag(&at->curve);
            else
                editor_curve_clear(&at->curve);
        }
        else {
            session_select_clear();
            at->bool_mode = area_bool_new;
            at->active.op = map_id_nil;
        }
        if (out_cancel) *out_cancel = true;
        break;
    }
    default: { return false; }
    }
    area_tool_sync(at, 0);
    return true;
}

static map_id area_canvas_hit_area(
        const struct map *m, struct pt world, double ppc, uint32_t *out_ring_id)
{
    if (out_ring_id) *out_ring_id = map_area_ring_nil;
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl || !editor_active) return map_id_nil;

    double tol = editor_curve_canvas_tol;
    double hit_r = f64_is_pos(ppc) ? locus_max(8.0 / ppc, 0.12) : 0.2;
    for (size_t i = lvl->areas.len; i-- > 0;) {
        const struct map_area *area = &lvl->areas.v[i];
        const struct map_area_geom *geom = editor_cache_area_geom(editor_active, area, tol);
        if (!geom || !bbox_contains(bbox_pad(geom->bounds, hit_r), world)) continue;

        uint32_t rid = map_area_ring_nil;
        if (map_area_hit_outline(geom, world, hit_r, &rid, nullptr)) {
            if (out_ring_id) *out_ring_id = rid;
            return area->id;
        }
        uint32_t isl_id = map_area_ring_nil;
        if (map_area_hit_island(geom, world, &isl_id))
            return area->id;
    }
    return map_id_nil;
}

static bool area_canvas_try_select_at(
        struct area_tool *at, const struct map *m, struct pt wp, double ppc)
{
    uint32_t hit_ring = map_area_ring_nil;
    map_id hit_id = area_canvas_hit_area(m, wp, ppc, &hit_ring);
    if (!hit_id) return false;

    session_select_set(&hit_id, 1);
    if (hit_ring != map_area_ring_nil && editor_entity_unlocked(m, hit_id))
        (void) editor_curve_bind_area_ring(&at->curve, hit_id, hit_ring);
    return true;
}

constexpr double area_brush_sample_px       = 6.0;
constexpr double area_freehand_sample_px    = 4.0;
constexpr size_t area_brush_throttle_pts    = 128;
constexpr size_t area_brush_throttle_stride = 4;

static void area_canvas_sample_drag_pt(
        struct area_tool *at, struct pos mp, struct pt wp, double step_px)
{
    double dx = (double) mp.x - (double) at->drag.px.last.x;
    double dy = (double) mp.y - (double) at->drag.px.last.y;
    if ((dx * dx + dy * dy) >= (step_px * step_px)) {
        arr_push(&at->drag.freehand, wp);
        at->drag.px.last = mp;
    }
}

struct area_drag_ctx
{
    struct area_tool *at;
    const struct map *m;
    struct pos mp;
    double ppc;
};

static void area_canvas_update_brush_drag(const struct area_drag_ctx *dc)
{
    struct area_tool *at = dc->at;
    struct pt wp = editor_screen_to_world(dc->mp);
    bool alt = ev_mods_has(ev_mods(), ev_mods_alt);

    area_canvas_sample_drag_pt(at, dc->mp, wp, area_brush_sample_px);
    if (at->drag.freehand.len != at->brush.preview.pts_len || at->brush.preview.ppc != dc->ppc) {
        bool throttle = (at->brush.preview.ppc == dc->ppc) &&
            (at->drag.freehand.len > area_brush_throttle_pts) &&
            ((at->drag.freehand.len - at->brush.preview.pts_len) < area_brush_throttle_stride);
        if (!throttle)
            area_canvas_rebuild_brush_preview(at, dc->ppc);
    }
    if (editor_left_released()) {
        if (at->drag.freehand.len > 0 &&
            pt_dist2(*arr_last(&at->drag.freehand), wp) > 1e-12)
        {
            arr_push(&at->drag.freehand, wp);
        }
        if (at->drag.freehand.len != at->brush.preview.pts_len || at->brush.preview.ppc != dc->ppc)
            area_canvas_rebuild_brush_preview(at, dc->ppc);
        if (at->brush.preview.curves.len > 0) {
            area_canvas_commit_curves(
                    at, dc->m, at->brush.preview.curves.v, at->brush.preview.curves.len, alt);
        }
        area_canvas_cancel_drag(at);
    }
}

static void area_canvas_update_freehand_drag(const struct area_drag_ctx *dc)
{
    struct area_tool *at = dc->at;
    struct pt wp = editor_screen_to_world(dc->mp);
    bool alt = ev_mods_has(ev_mods(), ev_mods_alt);
    constexpr double fh_step2 = area_freehand_sample_px * area_freehand_sample_px;

    area_canvas_sample_drag_pt(at, dc->mp, wp, area_freehand_sample_px);
    if (!editor_left_released()) return;

    double total_dx = (double) dc->mp.x - (double) at->drag.px.start.x;
    double total_dy = (double) dc->mp.y - (double) at->drag.px.start.y;
    bool is_click = (total_dx * total_dx + total_dy * total_dy) <= fh_step2
        && at->drag.freehand.len <= 2;
    if (is_click && !at->inspect.active) {
        at->drag.active = false;
        arr_clear(&at->drag.freehand);
        (void) area_canvas_try_select_at(at, dc->m, wp, dc->ppc);
        return;
    }

    arr_push(&at->drag.freehand, wp);
    locus_cleanup(map_curve_free) struct map_curve curve = {0};
    double tol = f64_is_pos(dc->ppc) ? locus_bound(4.0 / dc->ppc, 0.02, 0.25) : 0.08;
    if (map_area_shape_freehand(at->drag.freehand.v, at->drag.freehand.len, tol, &curve))
        area_canvas_commit_curves(at, dc->m, &curve, 1, alt);
    at->drag.active = false;
    arr_clear(&at->drag.freehand);
}

static void area_canvas_update_shape_drag(const struct area_drag_ctx *dc)
{
    struct area_tool *at = dc->at;
    if (editor_right_clicked() || ev_button_down(ev_button_right)) {
        area_canvas_cancel_drag(at);
        return;
    }

    if (at->drag.shape == area_shape_brush) {
        area_canvas_update_brush_drag(dc);
        return;
    }
    if (at->drag.shape == area_shape_freehand) {
        area_canvas_update_freehand_drag(dc);
        return;
    }

    struct pt wp = editor_screen_to_world(dc->mp);
    bool alt = ev_mods_has(ev_mods(), ev_mods_alt);
    at->drag.w.cur = editor_snap_curve_pt(dc->m, wp, map_id_nil, SIZE_MAX, dc->ppc).world;
    if (editor_left_released()) {
        constexpr double click_px2 = area_freehand_sample_px * area_freehand_sample_px;
        double dx = (double) dc->mp.x - (double) at->drag.px.start.x;
        double dy = (double) dc->mp.y - (double) at->drag.px.start.y;
        at->drag.active = false;
        if (!at->inspect.active && (dx * dx + dy * dy) <= click_px2) {
            (void) area_canvas_try_select_at(at, dc->m, wp, dc->ppc);
            return;
        }
        locus_cleanup(map_curve_free) struct map_curve curve = {0};
        bool ok = (at->drag.shape == area_shape_ellipse)
            ? map_area_shape_ellipse(at->drag.w.start, at->drag.w.cur, &curve)
            : map_area_shape_rect(at->drag.w.start, at->drag.w.cur, &curve);
        if (ok) area_canvas_commit_curves(at, dc->m, &curve, 1, alt);
    }
}

static bool area_canvas_try_ring_edit(
        struct area_tool *at, const struct map *m, const struct map_area *area,
        struct rect area_rect, double ppc)
{
    if (!area || !editor_entity_unlocked(m, area->id)) {
        if (at->curve.mode == editor_curve_edit) editor_curve_clear(&at->curve);
        return false;
    }
    if (ev_mods_has(ev_mods(), ev_mods_alt))
        return false;

    if (at->curve.mode == editor_curve_edit) {
        if (at->curve.entity_id != area->id || !editor_curve_target_unlocked(m, &at->curve)) {
            editor_curve_clear(&at->curve);
        }
        else {
            bool can = false;
            editor_curve_event(&at->curve, area_rect, nullptr, &can);
            if (can) return true;
            if (at->curve.drag.active || at->curve.drag.pending) return true;
            if (at->curve.hover.kind != editor_curve_hit_none) return true;
        }
    }

    struct pos mp = ev_mouse_pos();
    if (ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area_rect, mp))
        return false;

    bool left_down = false;
    ev_foreach_button(ev) {
        if (ev->button == ev_button_left && ev->state == ev_state_down) {
            left_down = true;
            break;
        }
    }
    if (!left_down) return false;

    // When in boolean mode and not already editing a ring, let drags starting on a
    // snapped corner/edge draw boolean shapes; a click-without-drag binds the ring
    // on release via area_canvas_try_select_at().
    if (at->bool_mode != area_bool_new && at->curve.mode != editor_curve_edit)
        return false;

    const struct map_area_geom *geom = editor_active
        ? editor_cache_area_geom(editor_active, area, editor_curve_canvas_tol) : nullptr;
    if (!geom) return false;

    uint32_t hit_ring = map_area_ring_nil;
    double hit_r = f64_is_pos(ppc) ? locus_max(8.0 / ppc, 0.12) : 0.2;
    if (!map_area_hit_outline(geom, editor_screen_to_world(mp), hit_r, &hit_ring, nullptr))
        return false;

    if (at->curve.mode != editor_curve_edit || at->curve.ring_id != hit_ring) {
        if (editor_curve_bind_area_ring(&at->curve, area->id, hit_ring))
            editor_curve_event(&at->curve, area_rect, nullptr, nullptr);
    }
    return at->curve.mode == editor_curve_edit &&
        (at->curve.hover.kind != editor_curve_hit_none ||
         at->curve.drag.active || at->curve.drag.pending);
}

static void area_canvas_draw_curve_event(
        struct area_tool *at, const struct map *m, struct rect area_rect)
{
    bool fin = false, can = false;
    editor_curve_event(&at->curve, area_rect, &fin, &can);
    if (can) {
        editor_curve_clear(&at->curve);
        return;
    }
    if (!fin) return;

    if (at->curve.draft.pts.len >= 3) {
        struct map_curve c = map_curve_clone(&at->curve.draft);
        c.closed = true;
        editor_curve_clear(&at->curve);
        area_canvas_commit_curves(at, m, &c, 1, ev_mods_has(ev_mods(), ev_mods_alt));
        map_curve_free(&c);
    }
    else {
        chrome_log(st_warn, "Area curve needs at least 3 points");
        editor_curve_clear(&at->curve);
    }
}

static void area_canvas_start_shape(const struct area_drag_ctx *dc)
{
    struct area_tool *at = dc->at;
    struct pt wp = editor_screen_to_world(dc->mp);
    if (!at->inspect.active && at->bool_mode != area_bool_new &&
        !area_tool_active_area(at, dc->m))
    {
        if (!area_canvas_try_select_at(at, dc->m, wp, dc->ppc))
            chrome_log(st_warn, "Click an Area to edit with booleans");
        return;
    }
    if (at->shape == area_shape_curve) {
        struct editor_snap_pt sp = editor_snap_curve_pt(dc->m, wp, map_id_nil, SIZE_MAX, dc->ppc);
        editor_curve_start_draw(&at->curve, sp.world, true);
        editor_curve_set_draft_flags(&at->curve, true, at->catmull);
        return;
    }

    if (at->curve.mode == editor_curve_edit) editor_curve_clear(&at->curve);
    at->drag.active = true;
    at->drag.shape = at->shape;
    at->drag.px.start = dc->mp;
    at->drag.px.last = dc->mp;
    if (at->shape == area_shape_freehand || at->shape == area_shape_brush) {
        arr_clear(&at->drag.freehand);
        arr_push(&at->drag.freehand, wp);
        if (at->shape == area_shape_brush)
            area_canvas_rebuild_brush_preview(at, dc->ppc);
    }
    else {
        struct pt sp = editor_snap_curve_pt(dc->m, wp, map_id_nil, SIZE_MAX, dc->ppc).world;
        at->drag.w.start = sp;
        at->drag.w.cur = sp;
    }
}

static void area_canvas_brush_wheel(struct area_tool *at, struct rect area_rect)
{
    if (at->shape != area_shape_brush || ui_focus_is_text_input() || ui_overlay_active())
        return;
    struct pos mp = ev_mouse_pos();
    if (ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area_rect, mp))
        return;

    bool changed = false;
    ev_foreach_scroll(ev) {
        if (ev_mods_has(ev->mods, ev_mods_ctrl) ||
            !isfinite(ev->dy) || ev->dy == 0.0)
        {
            continue;
        }

        if (ev_mods_has(ev->mods, ev_mods_shift)) {
            at->brush.roughness = locus_bound(
                    at->brush.roughness + 0.05 * ev->dy, 0.0, 1.0);
        }
        else {
            at->brush.radius = locus_bound(
                    at->brush.radius * pow(1.12, ev->dy),
                    area_brush_radius_min, area_brush_radius_max);
        }
        ev_consume_scroll(ev);
        changed = true;
    }
    if (changed) {
        area_tool_sync(at, 0);
        engine_redraw();
    }
}

static void area_canvas_shape_event(
        struct area_tool *at, const struct map *m, struct rect area_rect, bool allow_ring_edit)
{
    bool cancel = false;
    (void) area_tool_poll_cmds(at, &at->curve, &cancel);
    if (cancel) return;

    struct area_drag_ctx dc = {
        .at = at, .m = m, .mp = ev_mouse_pos(), .ppc = editor_px_per_cell(),
    };
    if (at->drag.active) {
        area_canvas_update_shape_drag(&dc);
        return;
    }

    if (at->curve.mode == editor_curve_draw) {
        area_canvas_draw_curve_event(at, m, area_rect);
        return;
    }

    area_canvas_brush_wheel(at, area_rect);

    if (allow_ring_edit) {
        const struct map_area *area = area_tool_active_area(at, m);
        if (area_canvas_try_ring_edit(at, m, area, area_rect, dc.ppc))
            return;
    }

    if (ui_capture_any() || chrome_point_occluded(dc.mp) || !rect_contains(area_rect, dc.mp))
        return;

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);
        area_canvas_start_shape(&dc);
        return;
    }
}

static void area_canvas_event(void *ctx, struct rect area_rect)
{
    struct area_tool *at = ctx;
    const struct map *m = session_map();
    if (at->inspect.active || !m) return;

    if (chrome_workspace_area_pick()) {
        area_canvas_pick_event(at, m, area_rect);
        return;
    }

    area_canvas_shape_event(at, m, area_rect, true);
}

static void area_canvas_render_drag(
        const struct area_tool *at, const struct map_area *area,
        render_layer base, struct rect area_rect, double ppc)
{
    struct rgba col = area_canvas_preview_color(at, area);
    render_clip_push(area_rect);
    if (at->drag.shape == area_shape_brush) {
        area_canvas_draw_curves_preview(
                base, at->brush.preview.curves.v, at->brush.preview.curves.len,
                area_rect, col);
    }
    else if (at->drag.shape == area_shape_freehand && at->drag.freehand.len >= 2) {
        const typeof(editor_st.area.preview) *ps = &editor_st.area.preview;
        for (size_t i = 0; i + 1 < at->drag.freehand.len; ++i) {
            render_line(base + 1, (struct line) {
                editor_world_to_screen(at->drag.freehand.v[i]),
                editor_world_to_screen(at->drag.freehand.v[i + 1]),
            }, (struct render_line_opts) {
                .a_fg = col, .width = ps->outline_w, .cap = render_cap_round,
            });
        }
        editor_curve_draw_dashed(base + 1,
                at->drag.freehand.v[at->drag.freehand.len - 1],
                at->drag.freehand.v[0],
                rgba_alpha(col, ps->close.alpha), ps->close.width, ppc);
    }
    else if (at->drag.shape == area_shape_rect || at->drag.shape == area_shape_ellipse) {
        locus_cleanup(map_curve_free) struct map_curve pv = {0};
        bool ok = (at->drag.shape == area_shape_ellipse)
            ? map_area_shape_ellipse(at->drag.w.start, at->drag.w.cur, &pv)
            : map_area_shape_rect(at->drag.w.start, at->drag.w.cur, &pv);
        if (ok) area_canvas_draw_curves_preview(base, &pv, 1, area_rect, col);
    }
    render_clip_pop();
}

static void area_canvas_render_impl(
        const struct area_tool *at, render_layer base, struct rect area_rect)
{
    if (chrome_workspace_area_pick()) {
        area_canvas_pick_render(at, base, area_rect);
        return;
    }

    const struct map *m = session_map();
    const struct map_area *area = area_tool_active_area(at, m);
    double ppc = editor_px_per_cell();

    if (at->drag.active) {
        area_canvas_render_drag(at, area, base, area_rect, ppc);
        return;
    }

    if (at->curve.mode == editor_curve_draw) {
        if (at->curve.draft.pts.len >= 3) {
            struct rgba col = area_canvas_preview_color(at, area);
            render_clip_push(area_rect);
            area_canvas_draw_curves_preview(base, &at->curve.draft, 1, area_rect, col);
            render_clip_pop();
        }
        editor_curve_render(&at->curve, base + 1, area_rect);
        return;
    }

    if (at->shape == area_shape_brush && at->curve.mode == editor_curve_idle &&
        (!at->inspect.active || at->inspect.bool_active))
    {
        struct pos mp = ev_mouse_pos();
        if (!ui_capture_any() && !chrome_point_occluded(mp) && rect_contains(area_rect, mp)) {
            struct rgba col = area_canvas_preview_color(at, area);
            double r_px = fmax(at->brush.radius * ppc, 2.0);
            render_clip_push(area_rect);
            render_circle(base, mp, r_px, (struct render_circle_opts) {
                .stroke = rgba_alpha(col, editor_st.area.preview.cursor.alpha),
                .stroke_width = editor_st.area.preview.outline_w,
            });
            render_circle(base, mp, editor_st.area.preview.cursor.dot_r, (struct render_circle_opts) {
                .center = col,
            });
            render_clip_pop();
        }
    }

    if (at->inspect.active) return;

    if (at->curve.mode == editor_curve_edit) {
        editor_curve_render(&at->curve, base, area_rect);
        editor_curve_tool_render_snap(&at->curve, base + 2, area_rect);
    }
    else if (at->shape != area_shape_brush) {
        editor_curve_tool_render_snap(&at->curve, base, area_rect);
    }
}

static void area_canvas_render(void *ctx, render_layer base, struct rect area_rect)
{
    const struct area_tool *at = ctx;
    if (at->inspect.active) return;
    area_canvas_render_impl(at, base, area_rect);
}

void editor_area_bool_canvas_event(struct rect area_rect)
{
    struct area_tool *at = area_tool_state();
    const struct map *m = session_map();
    if (!at || !at->inspect.active || !at->inspect.bool_active || !m) return;
    area_canvas_shape_event(at, m, area_rect, false);
}

void editor_area_bool_canvas_render(render_layer base, struct rect area_rect)
{
    const struct area_tool *at = area_tool_state();
    if (!at || !at->inspect.active || !at->inspect.bool_active) return;
    area_canvas_render_impl(at, base, area_rect);
}

void editor_area_bool_cancel_drag(void)
{
    struct area_tool *at = area_tool_state();
    if (!at || !at->inspect.active) return;
    area_canvas_cancel_drag(at);
    if (at->curve.mode == editor_curve_draw)
        editor_curve_clear(&at->curve);
}

bool editor_area_inspect_poll_cmds(struct editor_curve_edit *ce, bool *out_cancel)
{
    if (out_cancel) *out_cancel = false;
    struct area_tool *at = area_tool_state();
    if (!at || !at->inspect.active || at->inspect.bool_active) return false;
    return area_tool_poll_cmds(at, ce, out_cancel);
}

static void area_canvas_debug_dump(const void *raw, struct strbuf *out)
{
    static const char *shape_names[] = { "rect", "ellipse", "curve", "freehand", "brush" };
    static const char *bool_names[]  = { "new", "union", "subtract", "intersect" };
    const struct area_tool *at = raw;

    strbuf_fmt(out,
            "area_tool: shape=%s bool=%s area=0x%llx op=0x%llx inspecting=%d pick=%d drag=%d\n",
            shape_names[at->shape < area_shape_len ? at->shape : 0],
            bool_names[at->bool_mode < area_bool_len ? at->bool_mode : 0],
            (unsigned long long) at->active.area,
            (unsigned long long) at->active.op,
            (int) at->inspect.active,
            (int) chrome_workspace_area_pick(),
            (int) at->drag.active);
}
