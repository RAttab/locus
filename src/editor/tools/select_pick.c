/* select_pick.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers & canvas hit-testing
// -----------------------------------------------------------------------------

static uint32_t select_coal_seq = 1;

static uint64_t select_next_ckey(void)
{
    return hist_ckey(session_ckey_ns_select, select_coal_seq++);
}

static map_id select_active_group(const struct select_tool *st)
{
    return st->group_stack.len ? st->group_stack.v[st->group_stack.len - 1U] : map_id_nil;
}

static void select_set_group_stack_len(struct select_tool *st, size_t len)
{
    st->group_stack.len = len;
    chrome_workspace_set_group_edit(st->group_stack.len > 0);
}

static map_id select_resolve_pick_id(
        const struct select_tool *st, const struct map *m, map_id raw_id)
{
    if (!raw_id) return map_id_nil;
    map_id active_gid = select_active_group(st);

    if (active_gid == map_id_nil) {
        map_id top_gid = map_entity_top_group(m, raw_id);
        if (top_gid != map_id_nil)
            return editor_select_passes_filter(st, m, top_gid) ? top_gid : map_id_nil;
        return editor_select_passes_filter(st, m, raw_id) ? raw_id : map_id_nil;
    }

    map_id cur = raw_id;
    for (uint32_t step = 0; step < map_group_max_depth; ++step) {
        map_id parent = map_entity_group_id(m, cur);
        if (parent == active_gid)
            return editor_select_passes_filter(st, m, cur) ? cur : map_id_nil;
        if (parent == map_id_nil) return map_id_nil;
        cur = parent;
    }
    return map_id_nil;
}

static bool select_hit_portal(
        const struct map_portal *ptl, const struct map_wall *opt_host,
        struct pt world, double tol_w)
{
    struct map_portal_pose pose = {0};
    if (!map_portal_pose_eval(ptl, opt_host, nullptr, &pose)) return false;
    struct pt u = make_pt(cos(pose.angle), sin(pose.angle));
    struct pt d = pt_sub(world, pose.center);
    return fabs(pt_dot(d, u)) <= (0.5 * pose.width + tol_w)
        && fabs(pt_dot(d, pt_perp_left(u))) <= (0.5 * pose.thickness + tol_w);
}

static bool select_hit_curve_strip(
        const struct map_curve *curve, double width, struct pt world, double tol_w)
{
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(curve, editor_curve_canvas_tol, &flat)) return false;

    struct map_curve_sample smp = {0};
    if (!map_curve_closest(&flat, world, &smp, nullptr)) return false;

    double r = 0.5 * width + tol_w;
    return pt_dist2(world, smp.pos) <= (r * r);
}

static map_id select_pick_layer_portals(
        const struct select_tool *st, const struct map *m, const struct map_layer *lyr,
        struct pt world, double tol_w)
{
    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    for (size_t ii = lyr->items.len; ii > 0; --ii) {
        map_id id = lyr->items.v[ii - 1U];
        enum map_kind kind = map_id_kind(id);
        if (kind == map_kind_brush) continue;
        if (kind == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(m, id);
            map_id target = ptl ? select_resolve_pick_id(st, m, id) : map_id_nil;
            if (target && select_hit_portal(ptl, nullptr, world, tol_w)) return target;
        }
        else if (kind == map_kind_wall) {
            const struct map_wall *w = map_wall_get_c(m, id);
            if (!w) continue;
            arr_clear(&anchored);
            map_wall_portals_collect(m, id, &anchored);
            for (size_t pi = anchored.len; pi > 0; --pi) {
                const struct map_portal *ptl = anchored.v[pi - 1U];
                map_id target = select_resolve_pick_id(st, m, ptl->id);
                if (target && select_hit_portal(ptl, w, world, tol_w)) return target;
            }
        }
        else if (kind == map_kind_area_op) {
            const struct map_area *area = nullptr;
            const struct map_area_op *op = map_area_op_get_c(m, id, &area);
            if (!op || !area || op->kind != map_area_op_wall) continue;
            arr_clear(&anchored);
            map_host_portals_collect(m, op->id, 0, &anchored);
            for (size_t pi = anchored.len; pi > 0; --pi) {
                const struct map_portal *ptl = anchored.v[pi - 1U];
                map_id target = select_resolve_pick_id(st, m, ptl->id);
                if (!target) continue;
                struct map_wall host_tmp = {0};
                const struct map_wall *host = nullptr;
                if (map_resolve_portal_host(m, ptl, &host_tmp, &host) &&
                    select_hit_portal(ptl, host, world, tol_w))
                    return target;
            }
        }
    }
    return map_id_nil;
}

static map_id select_pick_layer_items(
        const struct select_tool *st, const struct map *m,
        const struct map_level *lvl, const struct map_layer *lyr,
        struct pt world, double tol_w)
{
    bool at_root = (select_active_group(st) == map_id_nil);

    for (size_t ii = lyr->items.len; ii > 0; --ii) {
        map_id id = lyr->items.v[ii - 1U];
        enum map_kind kind = map_id_kind(id);
        if (kind == map_kind_brush) continue;

        if (kind == map_kind_area_op) {
            if (!at_root || (st->kind_mask & select_kind_area) == 0 ||
                !select_tree_layer_in_scope(st, lvl, lyr->id))
                continue;
            const struct map_area *area = nullptr;
            const struct map_area_op *op = map_area_op_get_c(m, id, &area);
            if (!op || !area) continue;
            const struct map_area_geom *geom = editor_active
                ? editor_cache_area_geom(editor_active, m, area, editor_curve_canvas_tol) : nullptr;
            if (geom && map_area_op_contains(geom, op, world, tol_w)) return area->id;
            continue;
        }

        map_id target = select_resolve_pick_id(st, m, id);
        if (!target) continue;

        if (kind == map_kind_wall) {
            const struct map_wall *w = map_wall_get_c(m, id);
            if (w && select_hit_curve_strip(&w->curve, map_wall_thickness(w), world, tol_w))
                return target;
        }
        else if (kind == map_kind_path) {
            const struct map_path *p = map_path_get_c(m, id);
            if (p && select_hit_curve_strip(&p->curve, map_path_width(p), world, tol_w))
                return target;
        }
        else if (kind == map_kind_object) {
            const struct map_object *obj = map_object_get_c(m, id);
            if (obj && map_object_contains(obj, world, tol_w)) return target;
        }
        else if (kind == map_kind_text) {
            const struct map_text *txt = map_text_get_c(m, id);
            if (txt && map_text_contains(txt, world, tol_w)) return target;
        }
    }
    return map_id_nil;
}

static map_id select_pick_at(
        const struct select_tool *st, const struct map *m, struct pt world, double ppc)
{
    const struct map_level *lvl = map_active_level_c(m);
    if (!lvl || ppc <= 0.0) return map_id_nil;
    double tol_w = 8.0 / ppc;

    if ((st->kind_mask & select_kind_light) != 0) {
        for (size_t i = lvl->lights.len; i > 0; --i) {
            const struct map_light *l = &lvl->lights.v[i - 1U];
            map_id target = select_resolve_pick_id(st, m, l->id);
            if (target && map_light_contains(l, world, tol_w)) return target;
        }
    }

    for (size_t li = lvl->layers.len; li > 0; --li) {
        const struct map_layer *lyr = &lvl->layers.v[li - 1U];
        if (!lyr->visible || lyr->locked || !select_tree_layer_in_scope(st, lvl, lyr->id))
            continue;

        map_id hit = select_pick_layer_portals(st, m, lyr, world, tol_w);
        if (hit) return hit;
        hit = select_pick_layer_items(st, m, lvl, lyr, world, tol_w);
        if (hit) return hit;
    }

    if (select_active_group(st) == map_id_nil &&
        (st->kind_mask & select_kind_area) != 0 && st->layer_scope == select_layer_all)
    {
        for (size_t ai = lvl->areas.len; ai > 0; --ai) {
            const struct map_area *area = &lvl->areas.v[ai - 1U];
            if (area->ops.len > 0) continue;
            const struct map_area_geom *geom = editor_active
                ? editor_cache_area_geom(editor_active, m, area, editor_curve_canvas_tol) : nullptr;
            if (!geom) continue;
            if (map_area_hit_outline(geom, world, tol_w, nullptr, nullptr) ||
                map_area_hit_island(geom, world, nullptr))
                return area->id;
        }
    }
    return map_id_nil;
}


// -----------------------------------------------------------------------------
// marquee & drag updates
// -----------------------------------------------------------------------------

struct select_marquee_ctx
{
    const struct select_tool *st;
    const struct map *m;
    const struct map_level *lvl;
    struct bbox box;
    struct htable seen;
    map_id_arr hits;
};

static void select_marquee_try_add(
        struct select_marquee_ctx *ctx, struct bbox b, map_id target_id)
{
    if (!bbox_empty(b) && bbox_intersects(b, ctx->box) &&
        htable_put(&ctx->seen, target_id, 1).ok)
        arr_push(&ctx->hits, target_id);
}

static bool select_marquee_area_visible(
        const struct select_marquee_ctx *ctx, const struct map_area *area)
{
    if (!area->ops.len) return true;
    for (size_t i = 0; i < area->ops.len; ++i) {
        map_id lid = area->ops.v[i].layer_id;
        if (select_tree_layer_in_scope(ctx->st, ctx->lvl, lid) &&
            editor_layer_unlocked_visible(ctx->m, lid, true))
            return true;
    }
    return false;
}

static bool select_marquee_visit(bvh_node, struct bbox, uint64_t val, void *raw)
{
    struct select_marquee_ctx *ctx = raw;
    map_id id = (map_id) val;
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_group || kind == map_kind_brush) return true;

    bool at_root = (select_active_group(ctx->st) == map_id_nil);
    if (kind == map_kind_area_op) {
        if (!at_root || (ctx->st->kind_mask & select_kind_area) == 0) return true;
        map_id lid = map_entity_layer_id(ctx->m, id);
        if (!editor_layer_unlocked_visible(ctx->m, lid, true) ||
            !select_tree_layer_in_scope(ctx->st, ctx->lvl, lid))
            return true;
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(ctx->m, id, &area);
        if (op && area) select_marquee_try_add(ctx, map_area_op_bounds(area, op), area->id);
        return true;
    }

    if (kind == map_kind_area) {
        if (!at_root || !editor_select_passes_filter(ctx->st, ctx->m, id) ||
            !editor_entity_unlocked(ctx->m, id))
            return true;
        const struct map_area *area = map_area_get_c(ctx->m, id);
        if (area && select_marquee_area_visible(ctx, area))
            select_marquee_try_add(ctx, map_area_bounds(area), area->id);
        return true;
    }

    if (kind == map_kind_light) {
        map_id target = select_resolve_pick_id(ctx->st, ctx->m, id);
        if (target) select_marquee_try_add(ctx, map_entity_bounds(ctx->m, id), target);
        return true;
    }

    map_id lid = map_entity_layer_id(ctx->m, id);
    if (!editor_layer_unlocked_visible(ctx->m, lid, true) ||
        !select_tree_layer_in_scope(ctx->st, ctx->lvl, lid))
        return true;

    map_id target = select_resolve_pick_id(ctx->st, ctx->m, id);
    if (target) select_marquee_try_add(ctx, map_entity_bounds(ctx->m, id), target);
    return true;
}

static void select_portal_drag_step(
        struct select_tool *st, const struct map *m, struct pt wp, double ppc)
{
    const struct map_portal *cur = map_portal_get_c(m, st->drag.portal.id);
    if (!cur) return;

    double snap_r = (ppc > 0.0) ? locus_max(18.0 / ppc, 0.5) : 0.5;
    struct editor_wall_snap snap = {0};
    bool snap_wall = !ev_mods_has(ev_mods(), ev_mods_alt) &&
        editor_find_wall_snap(m, wp, snap_r, &snap);

    struct map_portal next = map_portal_clone(cur);
    if (snap_wall) {
        next.host.id = snap.wall_id;
        next.host.ring = snap.ring_id;
        next.host.seg = snap.smp.seg;
        map_id host_lyr = map_entity_layer_id(m, snap.wall_id);
        if (host_lyr != map_id_nil) next.layer_id = host_lyr;
        (void) session_set_portals_props(
                &st->drag.portal.id, 1, &next, str_lit("Slide Portal"), st->drag.ckey);
    }
    else {
        if (cur->host.id != map_id_nil) {
            struct map_wall host_tmp = {0};
            const struct map_wall *host = nullptr;
            struct map_portal_pose pose = {0};
            if (map_resolve_portal_host(m, cur, &host_tmp, &host) &&
                map_portal_pose_eval(cur, host, nullptr, &pose))
                st->drag.portal.angle = pose.angle;
        }
        next.host.id = map_id_nil;
        next.host.ring = 0;
        next.host.seg.ix = 0;
        next.host.seg.t = 0.0;
        next.pos = editor_effective_snap() ? map_grid_snap(&m->grid, wp) : wp;
        next.angle = st->drag.portal.angle;
        (void) session_set_portals_props(
                &st->drag.portal.id, 1, &next, str_lit("Detach Portal"), st->drag.ckey);
    }
    map_portal_free(&next);
}

static bool select_move_unlocked_sel(
        const struct map *m, double dx, double dy, uint64_t ckey)
{
    if (!session_select_count() || (dx == 0.0 && dy == 0.0)) return false;

    locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
    select_collect_unlocked_sel(m, &unlocked);
    if (!unlocked.len) return false;
    return session_move_entities(unlocked.v, unlocked.len, dx, dy, ckey);
}

static void select_finish_marquee(struct select_tool *st, const struct map *m, struct pos mp)
{
    double dx = (double) mp.x - (double) st->drag.start.px.x;
    double dy = (double) mp.y - (double) st->drag.start.px.y;
    if ((dx * dx + dy * dy) <= 16.0) {
        if (!st->drag.shift) {
            if (st->group_stack.len > 0)
                select_set_group_stack_len(st, st->group_stack.len - 1U);
            session_select_clear();
        }
        return;
    }

    const struct map_level *lvl = map_active_level_c(m);
    if (!lvl) return;

    struct pt a = st->drag.start.world;
    struct pt b = st->drag.cur_world;
    struct select_marquee_ctx ctx = {
        .st = st, .m = m, .lvl = lvl,
        .box = make_bbox(locus_min(a.x, b.x), locus_min(a.y, b.y),
                         locus_max(a.x, b.x), locus_max(a.y, b.y)),
    };
    (void) bvh_query_bbox(&lvl->spatial, ctx.box, select_marquee_visit, &ctx);

    if (st->drag.shift) {
        for (size_t i = 0; i < ctx.hits.len; ++i) session_select_add(ctx.hits.v[i]);
    }
    else {
        session_select_set(ctx.hits.v, ctx.hits.len);
    }
    htable_free(&ctx.seen);
    arr_free(&ctx.hits);
    if (session_select_count() > 0) select_switch_tab(st, select_tab_inspector);
}

static void select_update_drag(
        struct select_tool *st, const struct map *m, struct pos mp, double ppc)
{
    hist_id cur_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    bool stale_target = (st->drag.kind == select_drag_portal && !map_portal_get_c(m, st->drag.portal.id))
        || (st->drag.kind == select_drag_pending_move && map_entity_kind(m, st->drag.hit_id) == map_kind_nil);
    if (cur_hist != st->drag.hist || stale_target) {
        if (st->drag.kind == select_drag_move || st->drag.kind == select_drag_portal) {
            editor_set_dyn_light(map_id_nil);
            session_coalesce_break();
        }
        st->drag.kind = select_drag_none;
        st->drag.hit_id = map_id_nil;
        return;
    }

    struct pt wp = editor_screen_to_world(mp);
    double dx = (double) mp.x - (double) st->drag.start.px.x;
    double dy = (double) mp.y - (double) st->drag.start.px.y;
    bool moved = (dx * dx + dy * dy) > 16.0;

    if (st->drag.kind == select_drag_pending_move && moved) {
        st->drag.kind = select_drag_move;
        if (session_select_count() == 1 &&
            map_id_kind(session_select_ids()[0]) == map_kind_light &&
            editor_entity_unlocked(m, session_select_ids()[0]))
        {
            editor_set_dyn_light(session_select_ids()[0]);
        }
    }

    if (st->drag.kind == select_drag_move) {
        struct pt d = editor_effective_snap()
            ? pt_sub(map_grid_snap(&m->grid, wp), map_grid_snap(&m->grid, st->drag.start.world))
            : pt_sub(wp, st->drag.start.world);
        double sdx = d.x - st->drag.applied.x;
        double sdy = d.y - st->drag.applied.y;
        if ((sdx != 0.0 || sdy != 0.0) &&
            select_move_unlocked_sel(m, sdx, sdy, st->drag.ckey))
        {
            st->drag.applied = d;
            st->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
        }
    }
    else if (st->drag.kind == select_drag_portal && moved) {
        select_portal_drag_step(st, m, wp, ppc);
        st->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    }
    else if (st->drag.kind == select_drag_marquee) {
        st->drag.cur_world = wp;
    }

    if (!editor_left_released()) return;

    if (st->drag.kind == select_drag_move || st->drag.kind == select_drag_portal) {
        editor_set_dyn_light(map_id_nil);
        session_coalesce_break();
    }
    else if (st->drag.kind == select_drag_pending_move && st->drag.hit_id != map_id_nil)
        session_select_set(&st->drag.hit_id, 1);
    else if (st->drag.kind == select_drag_marquee)
        select_finish_marquee(st, m, mp);

    st->drag.kind = select_drag_none;
    st->drag.hit_id = map_id_nil;
}


// -----------------------------------------------------------------------------
// canvas commands, click & render
// -----------------------------------------------------------------------------

static void select_handle_cancel(struct select_tool *st)
{
    if (st->drag.kind != select_drag_none ||
        select_gizmo_dragging(st) ||
        editor_light_gizmo_dragging())
    {
        if (st->drag.kind == select_drag_move || st->drag.kind == select_drag_portal) {
            editor_set_dyn_light(map_id_nil);
            session_coalesce_break();
        }
        st->drag.kind = select_drag_none;
        st->drag.hit_id = map_id_nil;
        select_gizmo_cancel(st);
        editor_light_gizmo_cancel();
    }
    else if (st->curve.mode != editor_curve_idle) {
        if (st->curve.drag.active || st->curve.drag.pending)
            editor_curve_cancel_drag(&st->curve);
        else
            editor_curve_clear(&st->curve);
    }
    else if (st->group_stack.len > 0) {
        select_set_group_stack_len(st, st->group_stack.len - 1U);
        session_select_clear();
    }
    else {
        session_select_clear();
    }
}

static void select_collect_active_group_unlocked(
        const struct select_tool *st, const struct map *m, map_id active_gid, map_id_arr *out)
{
    const struct map_group *g = map_group_get_c(m, active_gid);
    if (!g) return;
    for (size_t i = 0; i < g->members.len; ++i) {
        map_id mid = g->members.v[i];
        if (editor_select_passes_filter(st, m, mid) && editor_entity_unlocked(m, mid))
            arr_push(out, mid);
    }
}

static void select_flip_selection(const struct map *m, bool vertical)
{
    size_t n = session_select_count();
    const map_id *ids = session_select_ids();
    if (!m || !ids || !n) return;

    locus_cleanup(arr_cleanup) map_id_arr obj_ids = {0}, path_ids = {0}, wall_ids = {0}, ptl_ids = {0};
    locus_cleanup(arr_cleanup) map_object_arr objs = {0};
    locus_cleanup(arr_cleanup) map_path_arr paths = {0};
    locus_cleanup(arr_cleanup) map_wall_arr walls = {0};
    locus_cleanup(arr_cleanup) map_portal_arr ptls = {0};

    for (size_t i = 0; i < n; ++i) {
        map_id id = ids[i];
        if (!editor_entity_unlocked(m, id)) continue;
        enum map_kind k = map_id_kind(id);
        if (k == map_kind_object) {
            const struct map_object *cur = map_object_get_c(m, id);
            if (!cur) continue;
            struct map_object next = map_object_clone(cur);
            if (vertical) next.flip.y = !next.flip.y;
            else next.flip.x = !next.flip.x;
            arr_push(&obj_ids, id);
            arr_push(&objs, next);
        }
        else if (!vertical && k == map_kind_path) {
            const struct map_path *cur = map_path_get_c(m, id);
            if (!cur) continue;
            struct map_path next = map_path_clone(cur);
            next.style.flip = !next.style.flip;
            arr_push(&path_ids, id);
            arr_push(&paths, next);
        }
        else if (!vertical && k == map_kind_wall) {
            const struct map_wall *cur = map_wall_get_c(m, id);
            if (!cur) continue;
            struct map_wall next = map_wall_clone(cur);
            next.style.flip = !next.style.flip;
            arr_push(&wall_ids, id);
            arr_push(&walls, next);
        }
        else if (!vertical && k == map_kind_portal) {
            const struct map_portal *cur = map_portal_get_c(m, id);
            if (!cur) continue;
            struct map_portal next = map_portal_clone(cur);
            next.flipped = !next.flipped;
            arr_push(&ptl_ids, id);
            arr_push(&ptls, next);
        }
    }

    if (obj_ids.len) {
        (void) session_set_objects_props(
                obj_ids.v, obj_ids.len, objs.v,
                vertical ? str_lit("Flip Object Vertical") : str_lit("Flip Object Horizontal"), 0);
    }
    if (path_ids.len)
        (void) session_set_paths_props(path_ids.v, path_ids.len, paths.v, str_lit("Flip Path"), 0);
    if (wall_ids.len)
        (void) session_set_walls_props(wall_ids.v, wall_ids.len, walls.v, str_lit("Flip Wall"), 0);
    if (ptl_ids.len)
        (void) session_set_portals_props(ptl_ids.v, ptl_ids.len, ptls.v, str_lit("Flip Portal"), 0);

    for (size_t i = 0; i < objs.len; ++i) map_object_free(&objs.v[i]);
    for (size_t i = 0; i < paths.len; ++i) map_path_free(&paths.v[i]);
    for (size_t i = 0; i < walls.len; ++i) map_wall_free(&walls.v[i]);
    for (size_t i = 0; i < ptls.len; ++i) map_portal_free(&ptls.v[i]);
}

static void select_poll_canvas_cmds(struct select_tool *st, const struct map *m)
{
    ui_cmd_t cmd = ui_cmd_poll_scope(chrome_scope_editor_select);
    if (!cmd) return;
    if (cmd != chrome_cmd_select_cancel &&
        (st->drag.kind != select_drag_none || select_gizmo_dragging(st) ||
         editor_light_gizmo_dragging() || st->curve.drag.active || st->curve.drag.pending))
    {
        return;
    }

    switch (cmd)
    {
    case chrome_cmd_select_search: {
        if (chrome_slot(chrome_slot_left) != chrome_view_tool)
            chrome_show_slot(chrome_view_tool, chrome_slot_left);
        select_focus_search(st);
        break;
    }
    case chrome_cmd_select_select_all: {
        if (ui_focus_is_text_input()) break;
        locus_cleanup(arr_cleanup) map_id_arr ids = {0};
        map_id active_gid = select_active_group(st);
        if (active_gid != map_id_nil)
            select_collect_active_group_unlocked(st, m, active_gid, &ids);
        else
            select_tree_collect_filtered_unlocked(st, m, map_id_nil, str_nil(), &ids);
        session_select_set(ids.v, ids.len);
        break;
    }
    case chrome_cmd_select_delete: {
        if (ui_focus_is_text_input()) break;
        if (st->curve.mode == editor_curve_edit) {
            (void) editor_curve_del_selected_vert(&st->curve);
            break;
        }
        select_delete_unlocked_sel(m);
        break;
    }
    case chrome_cmd_select_cancel: {
        select_handle_cancel(st);
        break;
    }
    case chrome_cmd_select_group: {
        if (ui_focus_is_text_input() || !session_select_count()) break;
        map_id gid = session_group_selection(str_lit("Group"), select_active_group(st));
        if (gid != map_id_nil) select_switch_tab(st, select_tab_inspector);
        break;
    }
    case chrome_cmd_select_ungroup: {
        if (ui_focus_is_text_input() || !session_select_count()) break;
        (void) session_ungroup_selection();
        break;
    }
    case chrome_cmd_select_z_forward:
    case chrome_cmd_select_z_backward:
    case chrome_cmd_select_z_front:
    case chrome_cmd_select_z_back: {
        if (ui_focus_is_text_input() || !session_select_count()) break;
        static_assert(chrome_cmd_select_z_backward - chrome_cmd_select_z_forward == map_zorder_backward);
        static_assert(chrome_cmd_select_z_front - chrome_cmd_select_z_forward == map_zorder_front);
        static_assert(chrome_cmd_select_z_back - chrome_cmd_select_z_forward == map_zorder_back);
        enum map_zorder_op op = (enum map_zorder_op) (cmd - chrome_cmd_select_z_forward);
        (void) session_reorder_entities(session_select_ids(), session_select_count(), op);
        break;
    }
    case chrome_cmd_select_flip_h:
    case chrome_cmd_select_flip_v: {
        if (ui_focus_is_text_input() || !session_select_count()) break;
        select_flip_selection(m, cmd == chrome_cmd_select_flip_v);
        break;
    }
    default: { break; }
    }
}

static void select_handle_nudge_keys(const struct map *m)
{
    if (ui_focus_is_text_input() || ui_overlay_active() ||
        !editor_any_unlocked(m, session_select_ids(), session_select_count()))
        return;

    double step = editor_effective_snap()
        ? (1.0 / (double) locus_max(m->grid.snap.div, (uint8_t) 1))
        : 0.1;

    ev_foreach_key(ev) {
        if (ev->state == ev_state_up || (ev->mods & ui_shortcut_mod_mask)) continue;
        double dx = (ev->c == ev_key_left) ? -step : ((ev->c == ev_key_right) ? step : 0.0);
        double dy = (ev->c == ev_key_up)   ? -step : ((ev->c == ev_key_down)  ? step : 0.0);
        if (dx == 0.0 && dy == 0.0) continue;
        ev_consume_key(ev);
        select_move_unlocked_sel(m, dx, dy, 0);
    }
}

static void select_enter_double_click(
        struct select_tool *st, const struct map *m, map_id hit, struct pt wp, double ppc)
{
    enum map_kind hk = map_id_kind(hit);
    if (hk == map_kind_group) {
        arr_push(&st->group_stack, hit);
        chrome_workspace_set_group_edit(true);
        session_select_clear();
        return;
    }
    if (hk == map_kind_path || hk == map_kind_wall) {
        session_select_set(&hit, 1);
        select_switch_tab(st, select_tab_inspector);
        (void) editor_curve_bind_entity(&st->curve, hit);
        return;
    }
    if (hk == map_kind_text) {
        session_select_set(&hit, 1);
        select_switch_tab(st, select_tab_inspector);
        editor_text_edit_begin(hit, false, true, wp);
        return;
    }
    if (hk != map_kind_area) return;

    const struct map_area *area = map_area_get_c(m, hit);
    const struct map_area_geom *geom = (editor_active && area)
        ? editor_cache_area_geom(editor_active, m, area, editor_curve_canvas_tol) : nullptr;
    uint32_t ring_id = map_area_ring_nil;
    if (geom &&
        !map_area_hit_outline(geom, wp, locus_max(12.0 / ppc, 0.25), &ring_id, nullptr))
    {
        (void) map_area_hit_island(geom, wp, &ring_id);
    }
    if (ring_id == map_area_ring_nil && area && area->rings.len)
        ring_id = area->rings.v[0].id;
    session_select_set(&hit, 1);
    select_switch_tab(st, select_tab_inspector);
    if (ring_id != map_area_ring_nil)
        (void) editor_curve_bind_area_ring(&st->curve, hit, ring_id);
}

static void select_canvas_click(
        struct select_tool *st, const struct map *m, struct pos mp, double ppc)
{
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        struct pt wp = editor_screen_to_world(mp);
        map_id hit = select_pick_at(st, m, wp, ppc);
        if (st->curve.mode == editor_curve_edit) editor_curve_clear(&st->curve);

        if (hit && ev->clicks >= 2 &&
            !ev_mods_has(ev->mods, ev_mods_shift) &&
            !ev_mods_has(ev_mods(), ev_mods_shift))
        {
            enum map_kind hk = map_id_kind(hit);
            if (hk == map_kind_group || hk == map_kind_path ||
                hk == map_kind_wall || hk == map_kind_area ||
                hk == map_kind_text)
            {
                select_enter_double_click(st, m, hit, wp, ppc);
                return;
            }
        }

        if (hit) {
            if (ev_mods_has(ev->mods, ev_mods_shift)) {
                session_select_toggle(hit);
                select_switch_tab(st, select_tab_inspector);
                return;
            }
            if (!session_is_selected(hit)) session_select_set(&hit, 1);
            select_switch_tab(st, select_tab_inspector);

            const struct map_portal *ptl =
                (session_select_count() == 1 && map_id_kind(hit) == map_kind_portal)
                ? map_portal_get_c(m, hit) : nullptr;
            if (ptl && ptl->host.id != map_id_nil) {
                st->drag.kind = select_drag_portal;
                st->drag.start.px = mp;
                st->drag.portal.id = hit;
                st->drag.portal.angle = ptl->angle;
                st->drag.ckey = select_next_ckey();
                st->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
                return;
            }

            st->drag.kind = select_drag_pending_move;
            st->drag.hit_id = hit;
            st->drag.start.px = mp;
            st->drag.start.world = wp;
            st->drag.applied = pt_nil();
            st->drag.ckey = select_next_ckey();
            st->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
            return;
        }

        st->drag.kind = select_drag_marquee;
        st->drag.start.px = mp;
        st->drag.start.world = wp;
        st->drag.cur_world = wp;
        st->drag.shift = ev_mods_has(ev->mods, ev_mods_shift);
        st->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
        return;
    }
}

static void select_cancel_local_drag(struct select_tool *st)
{
    editor_curve_cancel_drag(&st->curve);
    select_gizmo_cancel(st);
    editor_set_dyn_light(map_id_nil);
    editor_light_gizmo_cancel();
    if (st->drag.kind == select_drag_move || st->drag.kind == select_drag_portal)
        session_coalesce_break();
    st->drag.kind = select_drag_none;
    st->drag.hit_id = map_id_nil;
}

static void select_tool_canvas_event_step(
        struct select_tool *st, const struct map *m, struct rect area)
{
    if (chrome_workspace_area_pick()) {
        select_cancel_local_drag(st);
        editor_area_pick_canvas_event(area);
        return;
    }
    if (chrome_workspace_area_bool()) {
        select_cancel_local_drag(st);
        if (st->curve.mode == editor_curve_edit) editor_curve_clear(&st->curve);
        editor_area_bool_canvas_event(area);
        return;
    }

    if (st->curve.mode == editor_curve_edit &&
        !editor_curve_target_unlocked(m, &st->curve))
        editor_curve_clear(&st->curve);

    bool cancel = false;
    if (chrome_workspace_area_inspect() && editor_area_inspect_poll_cmds(&st->curve, &cancel)) {
        if (chrome_workspace_area_bool() || chrome_workspace_area_pick()) {
            select_cancel_local_drag(st);
            if (st->curve.mode == editor_curve_edit) editor_curve_clear(&st->curve);
        }
        if (cancel) select_handle_cancel(st);
        return;
    }

    select_poll_canvas_cmds(st, m);

    if (st->curve.mode == editor_curve_edit) {
        bool can = false;
        editor_curve_event(&st->curve, area, nullptr, &can);
        if (can) { editor_curve_clear(&st->curve); return; }
        if (st->curve.drag.active || st->curve.drag.pending) return;
    }
    else if (st->drag.kind == select_drag_none && editor_light_gizmo_event(area)) {
        editor_light_handle_wheel(area);
        return;
    }
    else if (select_gizmo_event(st, m, area)) {
        return;
    }

    editor_light_handle_wheel(area);

    struct pos mp = ev_mouse_pos();
    double ppc = editor_px_per_cell();
    if (st->drag.kind != select_drag_none) { select_update_drag(st, m, mp, ppc); return; }
    select_handle_nudge_keys(m);

    if (!ui_capture_any() && !chrome_point_occluded(mp) && rect_contains(area, mp))
        select_canvas_click(st, m, mp, ppc);
}

static void select_tool_canvas_event(void *ctx, struct rect area)
{
    struct select_tool *st = ctx;
    const struct map *m = session_map();
    if (!m) return;

    bool was_dragging = select_tool_is_dragging(st);
    select_tool_canvas_event_step(st, m, area);
    if (was_dragging && !select_tool_is_dragging(st))
        select_tree_sync(st);
}

static void select_render_group_isolation(
        const struct select_tool *st, const struct map *m,
        render_layer base, struct rect area)
{
    map_id active_gid = select_active_group(st);
    if (active_gid == map_id_nil || !m) return;

    struct bbox gb = map_group_bounds(m, active_gid);
    double ppc = editor_px_per_cell();
    if (!bbox_valid(gb) || bbox_empty(gb) || !f64_is_pos(ppc)) return;

    const typeof(editor_st.select.group_edit) *ge = &editor_st.select.group_edit;
    double pad = ge->pad / ppc;
    struct pos s0 = editor_world_to_screen(make_pt(gb.x0 - pad, gb.y0 - pad));
    struct pos s1 = editor_world_to_screen(make_pt(gb.x1 + pad, gb.y1 + pad));
    struct rect gr = make_rect(s0.x, s0.y, s1.x - s0.x, s1.y - s0.y);
    if (gr.w <= 0 || gr.h <= 0) return;

    render_clip_push(area);
    render_rect(base, gr, (struct render_rect_opts) {
        .stroke = ge->frame.color,
        .stroke_width = ge->frame.width,
        .dash = editor_dash_default(),
    });
    render_clip_pop();
}

static void select_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct select_tool *st = ctx;
    if (chrome_workspace_area_pick()) {
        editor_area_pick_canvas_render(base, area);
        return;
    }
    if (chrome_workspace_area_bool()) {
        editor_area_bool_canvas_render(base, area);
        return;
    }

    const struct map *m = session_map();
    select_render_group_isolation(st, m, base, area);
    if (st->kind_mask & select_kind_light)
        editor_light_render_markers(base, area);

    if (st->curve.mode == editor_curve_edit) {
        editor_curve_render(&st->curve, base, area);
    }
    else if (session_select_count() == 1 &&
             map_id_kind(session_select_ids()[0]) == map_kind_light)
    {
        editor_light_gizmo_render(base, area);
    }
    else {
        select_gizmo_render(st, m, base, area);
    }

    if (st->drag.kind != select_drag_marquee) return;

    struct pt a = st->drag.start.world, b = st->drag.cur_world;
    struct pt tl = make_pt(locus_min(a.x, b.x), locus_min(a.y, b.y));
    struct pt br = make_pt(locus_max(a.x, b.x), locus_max(a.y, b.y));
    struct pos s0 = editor_world_to_screen(tl), s1 = editor_world_to_screen(br);
    if (s0.x == s1.x && s0.y == s1.y) return;

    struct rect mr = make_rect(
            s0.x, s0.y,
            locus_max(s1.x - s0.x, (unit) 1),
            locus_max(s1.y - s0.y, (unit) 1));
    const typeof(editor_st.select.marquee) *ms = &editor_st.select.marquee;
    render_clip_push(area);
    render_rect(base, mr, (struct render_rect_opts) {
        .fill = ms->fill,
        .stroke = ms->border.color,
        .stroke_width = ms->border.width,
        .dash = editor_dash_default(),
    });
    render_clip_pop();
}
