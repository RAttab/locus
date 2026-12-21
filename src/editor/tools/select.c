/* select.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & helpers
// -----------------------------------------------------------------------------

constexpr uint64_t select_coal_mask = (1ULL << 20) - 1ULL;
static uint64_t select_coal_seq = 1;

static uint64_t select_next_ckey(uint64_t tag)
{
    return (tag << 20) | ((select_coal_seq++) & select_coal_mask);
}

static void select_collect_unlocked_sel(const struct map *m, map_id_arr *out)
{
    if (!m) return;
    size_t n = session_select_count();
    const map_id *ids = session_select_ids();
    for (size_t i = 0; i < n; ++i) {
        if (editor_entity_unlocked(m, ids[i])) arr_push(out, ids[i]);
    }
}

static void select_delete_unlocked_sel(const struct map *m)
{
    if (!m || !session_select_count()) return;
    locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
    select_collect_unlocked_sel(m, &unlocked);
    if (unlocked.len)
        (void) session_del_entities(unlocked.v, unlocked.len);
}


// -----------------------------------------------------------------------------
// tabs, inspector header & sync
// -----------------------------------------------------------------------------

static void select_sync_tabs(struct select_tool *st)
{
    size_t n = session_select_count();
    if (st->ui.tabs.list.len >= 2 && n != st->last_tab_sel_count) {
        st->last_tab_sel_count = n;
        struct strbuf *sb = &st->ui.tabs.list.v[1].str;
        if (n > 0) strbuf_setf(sb, "Inspector (%zu)", n);
        else strbuf_set_cstr(sb, "Inspector");
        st->ui.tabs.update = true;
        ui_widget_dirty(&st->ui.tabs);
    }
    bool is_obj = (ui_tabs_selected(&st->ui.tabs) == select_tab_objects);
    ui_node_visible(&st->layout, st->nodes.objects, is_obj);
    ui_node_visible(&st->layout, st->nodes.inspector, !is_obj);
    ui_layout_tree_dirty(&st->layout);
}

static void select_sync_insp_limits(
        struct select_tool *st, const map_id *ids, size_t n)
{
    enum path_limit_level worst_lim = path_limit_ok;
    enum path_limit_flags lim_flags = path_limit_flag_none;
    size_t flagged_n = 0;
    for (size_t i = 0; i < n; ++i) {
        enum map_kind k = map_id_kind(ids[i]);
        if (k != map_kind_path && k != map_kind_wall) continue;
        enum path_limit_flags f = path_limit_flag_none;
        enum path_limit_level l = editor_entity_limit(ids[i], &f);
        if (l == path_limit_ok) continue;
        flagged_n++;
        lim_flags |= f;
        if (l > worst_lim) worst_lim = l;
    }
    ui_node_visible(&st->layout, st->nodes.insp.limit, worst_lim != path_limit_ok);
    if (worst_lim == path_limit_ok) return;

    st->ui.insp.limit.s = (worst_lim == path_limit_over)
        ? &ui_st.label.error : &ui_st.label.warn;
    struct strbuf *lsb = ui_set(&st->ui.insp.limit);
    if (n == 1) {
        editor_format_limit_reason(worst_lim, lim_flags, lsb);
    }
    else {
        strbuf_setf(lsb, "%zu %s %s geometry limits",
                flagged_n, flagged_n == 1 ? "item" : "items",
                worst_lim == path_limit_over ? "over" : "near");
    }
}

static void select_sync_insp_chips(
        struct select_tool *st, bool is_mixed, size_t np, size_t nw, size_t nd)
{
    ui_node_visible(&st->layout, st->nodes.insp.mixed, is_mixed);
    if (!is_mixed) return;
    strbuf_setf(ui_set(&st->ui.chips.paths), "Paths (%zu)", np);
    strbuf_setf(ui_set(&st->ui.chips.walls), "Walls (%zu)", nw);
    strbuf_setf(ui_set(&st->ui.chips.portals), "Portals (%zu)", nd);
    ui_widget_visible(&st->ui.chips.paths, np > 0);
    ui_widget_visible(&st->ui.chips.walls, nw > 0);
    ui_widget_visible(&st->ui.chips.portals, nd > 0);
}

static void select_sync_inspector_header(struct select_tool *st)
{
    size_t n = session_select_count();
    if (!n) {
        ui_node_visible(&st->layout, st->nodes.insp.empty, true);
        ui_node_visible(&st->layout, st->nodes.insp.body, false);
        ui_node_visible(&st->layout, st->nodes.insp.limit, false);
        ui_node_visible(&st->layout, st->nodes.insp.mixed, false);
        return;
    }

    ui_node_visible(&st->layout, st->nodes.insp.empty, false);
    ui_node_visible(&st->layout, st->nodes.insp.body, true);

    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    const map_id *ids = session_select_ids();

    size_t np = 0, nw = 0, nd = 0, non_hosted = 0, unlocked_non_hosted = 0;
    map_id common_lyr = map_id_nil;
    bool mixed_lyr = false;

    for (size_t i = 0; i < n; ++i) {
        enum map_kind k = map_id_kind(ids[i]);
        if (k == map_kind_path) np++;
        else if (k == map_kind_wall) nw++;
        else if (k == map_kind_portal) nd++;
        if (!m) continue;

        if (k == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(m, ids[i]);
            if (ptl && ptl->host.id != map_id_nil) continue;
        }
        map_id lid = map_entity_layer_id(m, ids[i]);
        if (lid) {
            non_hosted++;
            if (editor_layer_unlocked_visible(m, lid, false)) unlocked_non_hosted++;
            if (common_lyr == map_id_nil) common_lyr = lid;
            else if (common_lyr != lid) mixed_lyr = true;
        }
    }

    if (np == n) strbuf_setf(ui_set(&st->ui.insp.summary), "%zu Path%s", n, n == 1 ? "" : "s");
    else if (nw == n) strbuf_setf(ui_set(&st->ui.insp.summary), "%zu Wall%s", n, n == 1 ? "" : "s");
    else if (nd == n) strbuf_setf(ui_set(&st->ui.insp.summary), "%zu Portal%s", n, n == 1 ? "" : "s");
    else strbuf_setf(ui_set(&st->ui.insp.summary), "%zu items", n);

    bool has_unlocked = editor_any_unlocked(m, ids, n);
    ui_widget_disabled(&st->ui.insp.del, !has_unlocked);

    select_populate_layer_dropdown(&st->ui.insp.layer, lvl, false, true);
    ui_widget_disabled(&st->ui.insp.layer, unlocked_non_hosted == 0);
    (void) ui_dropdown_select(
            &st->ui.insp.layer, (non_hosted > 0 && !mixed_lyr) ? common_lyr : 0);

    select_sync_insp_limits(st, ids, n);
    select_sync_insp_chips(st, session_select_common_kind() == map_kind_nil, np, nw, nd);
}

static void select_switch_tab(struct select_tool *st, uint64_t tab)
{
    if (ui_tabs_selected(&st->ui.tabs) == tab) return;
    ui_tabs_select(&st->ui.tabs, tab);
    select_sync_tabs(st);
    select_sync_inspector_header(st);
    if (chrome_view_exists(chrome_view_tool)) {
        struct editor_tool_panel *tl = chrome_state(chrome_view_tool);
        if (tl) editor_tool_panel_sync(tl, 0);
    }
}

static void select_tool_sync(void *ctx, uint32_t)
{
    struct select_tool *st = ctx;
    if (st->curve.mode == editor_curve_edit &&
        (session_select_count() != 1 || session_select_ids()[0] != st->curve.entity_id))
    {
        editor_curve_clear(&st->curve);
    }
    select_sync_filters(st);
    select_sync_tabs(st);
    select_tree_sync(st);
    select_sync_inspector_header(st);
}

static enum session_tool select_tool_inspect_tool(const void *ctx)
{
    const struct select_tool *st = ctx;
    if (ui_tabs_selected(&st->ui.tabs) != select_tab_inspector || !session_select_count())
        return session_tool_select;

    switch (session_select_common_kind())
    {
    case map_kind_path:   { return session_tool_path; }
    case map_kind_wall:   { return session_tool_wall; }
    case map_kind_portal: { return session_tool_portal; }
    default:              { return session_tool_select; }
    }
}


// -----------------------------------------------------------------------------
// panel events & elem lookup
// -----------------------------------------------------------------------------

static void select_narrow_to_kind(enum map_kind kind)
{
    size_t n = session_select_count();
    const map_id *ids = session_select_ids();
    locus_cleanup(arr_cleanup) map_id_arr next = {0};
    for (size_t i = 0; i < n; ++i) {
        if (map_id_kind(ids[i]) == kind) arr_push(&next, ids[i]);
    }
    session_select_set(next.v, next.len);
}

static void select_focus_search(struct select_tool *st)
{
    select_switch_tab(st, select_tab_objects);
    ui_input_focus(&st->ui.search);
    ui_input_select_all(&st->ui.search);
}

static struct rect select_tool_panel_elem(void *ctx, struct str elem)
{
    struct select_tool *st = ctx;
    if (str_eq(elem, str_lit("tab_objects")) || str_eq(elem, str_lit("select.tab_objects")))
        return ui_tabs_tab_rect(&st->ui.tabs, select_tab_objects);
    if (str_eq(elem, str_lit("tab_inspector")) || str_eq(elem, str_lit("select.tab_inspector")))
        return ui_tabs_tab_rect(&st->ui.tabs, select_tab_inspector);
    return rect_nil();
}

static void select_tool_panel_elem_list(void *ctx, ui_id_arr *out)
{
    struct select_tool *st = ctx;
    if (!rect_is_nil(ui_tabs_tab_rect(&st->ui.tabs, select_tab_objects)))
        arr_push(out, "select.tab_objects");
    if (!rect_is_nil(ui_tabs_tab_rect(&st->ui.tabs, select_tab_inspector)))
        arr_push(out, "select.tab_inspector");
}

static void select_tool_panel_event(void *ctx)
{
    struct select_tool *st = ctx;
    select_filter_event(st);

    if (ui_tabs_event(&st->ui.tabs) == ui_tabs_ev_select) {
        select_sync_tabs(st);
        select_sync_inspector_header(st);
    }

    if (ui_tabs_selected(&st->ui.tabs) == select_tab_objects) {
        select_tree_event(st);
        return;
    }

    if (ui_button_event(&st->ui.insp.del)) {
        select_delete_unlocked_sel(session_map());
        return;
    }
    if (ui_dropdown_event(&st->ui.insp.layer)) {
        const struct map *m = session_map();
        map_id lid = (map_id) ui_dropdown_selected(&st->ui.insp.layer);
        if (lid && editor_layer_unlocked_visible(m, lid, false)) {
            locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
            select_collect_unlocked_sel(m, &unlocked);
            if (unlocked.len)
                (void) session_set_entities_layer(unlocked.v, unlocked.len, lid);
        }
    }
    if (ui_button_event(&st->ui.chips.paths))   select_narrow_to_kind(map_kind_path);
    if (ui_button_event(&st->ui.chips.walls))   select_narrow_to_kind(map_kind_wall);
    if (ui_button_event(&st->ui.chips.portals)) select_narrow_to_kind(map_kind_portal);
}


// -----------------------------------------------------------------------------
// canvas hit-testing & marquee
// -----------------------------------------------------------------------------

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
        const struct map_curve *curve, double width,
        struct pt world, double ppc, double tol_w)
{
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(curve, editor_curve_tol(ppc), &flat)) return false;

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
        if (kind == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(m, id);
            if (ptl && editor_select_passes_filter(st, m, id) &&
                select_hit_portal(ptl, nullptr, world, tol_w))
            {
                return id;
            }
        }
        else if (kind == map_kind_wall) {
            const struct map_wall *w = map_wall_get_c(m, id);
            if (!w) continue;
            arr_clear(&anchored);
            map_wall_portals_collect(m, id, &anchored);
            for (size_t pi = anchored.len; pi > 0; --pi) {
                const struct map_portal *ptl = anchored.v[pi - 1U];
                if (editor_select_passes_filter(st, m, ptl->id) &&
                    select_hit_portal(ptl, w, world, tol_w))
                {
                    return ptl->id;
                }
            }
        }
    }
    return map_id_nil;
}

static map_id select_pick_layer_kind(
        const struct select_tool *st, const struct map *m, const struct map_layer *lyr,
        enum map_kind want_kind, struct pt world, double ppc, double tol_w)
{
    for (size_t ii = lyr->items.len; ii > 0; --ii) {
        map_id id = lyr->items.v[ii - 1U];
        if (map_id_kind(id) != want_kind || !editor_select_passes_filter(st, m, id))
            continue;
        if (want_kind == map_kind_wall) {
            const struct map_wall *w = map_wall_get_c(m, id);
            if (w && select_hit_curve_strip(
                    &w->curve, map_wall_thickness(w), world, ppc, tol_w))
            {
                return id;
            }
        }
        else if (want_kind == map_kind_path) {
            const struct map_path *p = map_path_get_c(m, id);
            if (p && select_hit_curve_strip(&p->curve, map_path_width(p), world, ppc, tol_w))
                return id;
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

    for (size_t li = lvl->layers.len; li > 0; --li) {
        const struct map_layer *lyr = &lvl->layers.v[li - 1U];
        if (!lyr->visible || lyr->locked) continue;

        map_id hit = select_pick_layer_portals(st, m, lyr, world, tol_w);
        if (hit) return hit;
        hit = select_pick_layer_kind(st, m, lyr, map_kind_wall, world, ppc, tol_w);
        if (hit) return hit;
        hit = select_pick_layer_kind(st, m, lyr, map_kind_path, world, ppc, tol_w);
        if (hit) return hit;
    }
    return map_id_nil;
}

struct select_marquee_ctx
{
    const struct select_tool *st;
    const struct map *m;
    struct bbox box;
    map_id_arr hits;
};

static bool select_marquee_visit(bvh_node, struct bbox, uint64_t val, void *raw)
{
    struct select_marquee_ctx *ctx = raw;
    map_id id = (map_id) val;
    if (!editor_select_passes_filter(ctx->st, ctx->m, id)) return true;
    if (!editor_layer_unlocked_visible(ctx->m, map_entity_layer_id(ctx->m, id), true)) return true;

    struct bbox eb = select_entity_bounds(ctx->m, id);
    if (!bbox_empty(eb) && bbox_intersects(eb, ctx->box))
        arr_push(&ctx->hits, id);
    return true;
}


// -----------------------------------------------------------------------------
// canvas drags & keyboard commands
// -----------------------------------------------------------------------------

static void select_portal_drag_step(
        struct select_tool *st, const struct map *m, struct pt wp, double ppc)
{
    const struct map_portal *cur = map_portal_get_c(m, st->drag.portal.id);
    if (!cur) return;

    double snap_r = (ppc > 0.0) ? locus_max(18.0 / ppc, 0.5) : 0.5;
    map_id wall_id = map_id_nil;
    uint32_t ring_id = 0;
    struct map_curve_sample smp = {0};
    bool snap_wall = !ev_mods_has(ev_mods(), ev_mods_alt) &&
        editor_find_wall_snap(m, wp, snap_r, &wall_id, &ring_id, &smp);

    struct map_portal next = map_portal_clone(cur);
    if (snap_wall) {
        next.host.id = wall_id;
        next.host.ring = ring_id;
        next.host.seg_ix = smp.seg_ix;
        next.host.seg_t = smp.seg_t;
        map_id host_lyr = map_entity_layer_id(m, wall_id);
        if (host_lyr != map_id_nil) next.layer_id = host_lyr;
        (void) session_set_portals_props(
                &st->drag.portal.id, 1, &next, str_lit("Slide Portal"), st->drag.ckey);
    }
    else {
        if (cur->host.id != map_id_nil) {
            struct map_wall host_tmp = {0};
            const struct map_wall *host = nullptr;
            struct map_portal_pose pose = {0};
            if (editor_resolve_portal_host(m, cur, &host_tmp, &host) &&
                map_portal_pose_eval(cur, host, nullptr, &pose))
            {
                st->drag.portal.angle = pose.angle;
            }
        }
        next.host.id = map_id_nil;
        next.host.ring = 0;
        next.host.seg_ix = 0;
        next.host.seg_t = 0.0;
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
    double dx = (double) mp.x - (double) st->drag.start_px.x;
    double dy = (double) mp.y - (double) st->drag.start_px.y;
    if ((dx * dx + dy * dy) <= 16.0) {
        if (!st->drag.shift) session_select_clear();
        return;
    }

    const struct map_level *lvl = map_active_level_c(m);
    if (!lvl) return;

    struct pt a = st->drag.start_world;
    struct pt b = st->drag.cur_world;
    struct select_marquee_ctx ctx = {
        .st = st, .m = m,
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
        if (st->drag.kind == select_drag_move || st->drag.kind == select_drag_portal)
            session_coalesce_break();
        st->drag.kind = select_drag_none;
        st->drag.hit_id = map_id_nil;
        return;
    }

    struct pt wp = editor_screen_to_world(mp);
    double dx = (double) mp.x - (double) st->drag.start_px.x;
    double dy = (double) mp.y - (double) st->drag.start_px.y;
    bool moved = (dx * dx + dy * dy) > 16.0;

    if (st->drag.kind == select_drag_pending_move && moved)
        st->drag.kind = select_drag_move;

    if (st->drag.kind == select_drag_move) {
        struct pt d = editor_effective_snap()
            ? pt_sub(map_grid_snap(&m->grid, wp), map_grid_snap(&m->grid, st->drag.start_world))
            : pt_sub(wp, st->drag.start_world);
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

    if (st->drag.kind == select_drag_move || st->drag.kind == select_drag_portal)
        session_coalesce_break();
    else if (st->drag.kind == select_drag_pending_move && st->drag.hit_id != map_id_nil)
        session_select_set(&st->drag.hit_id, 1);
    else if (st->drag.kind == select_drag_marquee)
        select_finish_marquee(st, m, mp);

    st->drag.kind = select_drag_none;
    st->drag.hit_id = map_id_nil;
}

static void select_poll_canvas_cmds(struct select_tool *st, const struct map *m)
{
    switch (ui_cmd_poll_scope(chrome_scope_editor_select))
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
        if (st->curve.mode != editor_curve_idle) {
            if (st->curve.drag.active || st->curve.drag.pending)
                editor_curve_cancel_drag(&st->curve);
            else
                editor_curve_clear(&st->curve);
        }
        else if (st->drag.kind != select_drag_none) {
            if (st->drag.kind == select_drag_move || st->drag.kind == select_drag_portal)
                session_coalesce_break();
            st->drag.kind = select_drag_none;
            st->drag.hit_id = map_id_nil;
        }
        else {
            session_select_clear();
        }
        break;
    }
    default: { break; }
    }
}

static void select_handle_nudge_keys(const struct map *m)
{
    if (ui_focus_is_text_input() || ui_overlay_active() ||
        !editor_any_unlocked(m, session_select_ids(), session_select_count()))
    {
        return;
    }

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
            (map_id_kind(hit) == map_kind_path || map_id_kind(hit) == map_kind_wall))
        {
            session_select_set(&hit, 1);
            select_switch_tab(st, select_tab_inspector);
            (void) editor_curve_bind_entity(&st->curve, hit);
            return;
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
                st->drag.start_px = mp;
                st->drag.portal.id = hit;
                st->drag.portal.angle = ptl->angle;
                st->drag.ckey = select_next_ckey(select_ckey_portal);
                st->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
                return;
            }

            st->drag.kind = select_drag_pending_move;
            st->drag.hit_id = hit;
            st->drag.start_px = mp;
            st->drag.start_world = wp;
            st->drag.applied = pt_nil();
            st->drag.ckey = select_next_ckey(select_ckey_move);
            st->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
            return;
        }

        st->drag.kind = select_drag_marquee;
        st->drag.start_px = mp;
        st->drag.start_world = wp;
        st->drag.cur_world = wp;
        st->drag.shift = ev_mods_has(ev->mods, ev_mods_shift);
        st->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
        return;
    }
}

static void select_tool_canvas_event(void *ctx, struct rect area)
{
    struct select_tool *st = ctx;
    const struct map *m = session_map();
    if (!m) return;

    if (st->curve.mode == editor_curve_edit) {
        if (!editor_curve_target_unlocked(m, &st->curve))
            editor_curve_clear(&st->curve);
    }

    select_poll_canvas_cmds(st, m);

    if (st->curve.mode == editor_curve_edit) {
        bool can = false;
        editor_curve_event(&st->curve, area, nullptr, &can);
        if (can) { editor_curve_clear(&st->curve); return; }
        if (st->curve.drag.active || st->curve.drag.pending) return;
    }

    struct pos mp = ev_mouse_pos();
    double ppc = editor_px_per_cell();
    if (st->drag.kind != select_drag_none) { select_update_drag(st, m, mp, ppc); return; }
    select_handle_nudge_keys(m);

    if (!ui_capture_any() && !chrome_point_occluded(mp) && rect_contains(area, mp))
        select_canvas_click(st, m, mp, ppc);
}

static void select_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct select_tool *st = ctx;
    if (st->curve.mode == editor_curve_edit) editor_curve_render(&st->curve, base, area);
    if (st->drag.kind != select_drag_marquee) return;

    struct pt a = st->drag.start_world, b = st->drag.cur_world;
    struct pt tl = make_pt(locus_min(a.x, b.x), locus_min(a.y, b.y));
    struct pt br = make_pt(locus_max(a.x, b.x), locus_max(a.y, b.y));
    struct pos s0 = editor_world_to_screen(tl), s1 = editor_world_to_screen(br);
    struct rect mr = make_rect(s0.x, s0.y, s1.x - s0.x, s1.y - s0.y);

    render_clip_push(area);
    if (mr.w > 0 && mr.h > 0) {
        render_rect(base, mr, (struct render_rect_opts) {
            .fill = make_rgba(ui_st.accent.fg.r, ui_st.accent.fg.g, ui_st.accent.fg.b, 28),
        });
    }
    double ppc = editor_px_per_cell();
    struct pt tr = make_pt(br.x, tl.y), bl = make_pt(tl.x, br.y);
    editor_curve_draw_dashed(base + 1, tl, tr, ui_st.accent.fg, 1.5f, ppc);
    editor_curve_draw_dashed(base + 1, tr, br, ui_st.accent.fg, 1.5f, ppc);
    editor_curve_draw_dashed(base + 1, br, bl, ui_st.accent.fg, 1.5f, ppc);
    editor_curve_draw_dashed(base + 1, bl, tl, ui_st.accent.fg, 1.5f, ppc);
    render_clip_pop();
}


// -----------------------------------------------------------------------------
// lifecycle, build & vtable
// -----------------------------------------------------------------------------

static void *select_tool_init(enum session_tool)
{
    struct select_tool *st = mem_alloc_t(st);
    *st = (struct select_tool) {
        .kind_mask = select_kind_all,
        .layer_scope = select_layer_all,
        .nodes = {
            .objects = ui_node_nil,
            .inspector = ui_node_nil,
            .insp = {
                .empty = ui_node_nil,
                .body = ui_node_nil,
                .limit = ui_node_nil,
                .mixed = ui_node_nil,
            },
        },
        .ui = {
            .filter = {
                .kinds = {
                    ui_button(.icon = icon_curve, .toggle = true, .checked = true, .id = "filter_path", .tooltip = "Filter Paths (Alt+Click to solo)"),
                    ui_button(.icon = icon_wall, .toggle = true, .checked = true, .id = "filter_wall", .tooltip = "Filter Walls (Alt+Click to solo)"),
                    ui_button(.icon = icon_door, .toggle = true, .checked = true, .id = "filter_portal", .tooltip = "Filter Portals (Alt+Click to solo)"),
                },
                .reset = ui_button(.text = "Reset", .variant = ui_btn_ghost, .id = "filter_reset"),
                .layer = ui_dropdown(.id = "filter_layer"),
            },
            .tabs = ui_tabs(.id = "tabs"),
            .insp = {
                .empty = ui_label(.text = "Click an item on the canvas or pick from Objects.", .variant = ui_label_muted, .id = "insp_empty"),
                .summary = ui_label(.str = ui_str_buf_new(32), .variant = ui_label_bold, .id = "insp_summary"),
                .limit = ui_label(.str = ui_str_buf_new(48), .icon = icon_warn, .variant = ui_label_warn, .id = "insp_limit"),
                .layer = ui_dropdown(.placeholder = "Mixed layers...", .id = "insp_layer"),
                .del = ui_button(.icon = icon_trash, .variant = ui_btn_danger, .id = "insp_delete", .tooltip = "Delete selection (Delete)"),
            },
            .chips = {
                .paths = ui_button(.str = ui_str_buf_new(24), .icon = icon_curve, .id = "chip_paths"),
                .walls = ui_button(.str = ui_str_buf_new(24), .icon = icon_wall, .id = "chip_walls"),
                .portals = ui_button(.str = ui_str_buf_new(24), .icon = icon_door, .id = "chip_portals"),
            },
        },
    };
    strbuf_set_cstr(ui_tabs_add(&st->ui.tabs, select_tab_objects), "Objects");
    strbuf_set_cstr(ui_tabs_add(&st->ui.tabs, select_tab_inspector), "Inspector");
    ui_tabs_select(&st->ui.tabs, select_tab_objects);
    select_tree_init_widgets(st);

    ui_layout_tree_init(&st->layout, nullptr);
    ui_layout_build_tree(&st->layout) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm) {
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                for (size_t i = 0; i < 3; ++i) ui_item(&st->ui.filter.kinds[i]);
                ui_spacer();
                ui_item(&st->ui.filter.reset);
            }
            ui_form(44, .gap_y = ui_gap_xs) { ui_field("Layer", &st->ui.filter.layer); }
            ui_item(&st->ui.tabs, .w = ui_grow(1));

            select_tree_build_tab(st);

            ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .hidden = true, .handle = &st->nodes.inspector) {
                ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .handle = &st->nodes.insp.empty) {
                    ui_item(&st->ui.insp.empty, .w = ui_grow(1));
                }
                ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .hidden = true, .handle = &st->nodes.insp.body) {
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&st->ui.insp.summary);
                        ui_spacer();
                        ui_item(&st->ui.insp.del);
                    }
                    ui_form(44, .gap_y = ui_gap_xs) { ui_field("Layer", &st->ui.insp.layer); }
                    ui_row(.w = ui_grow(1), .hidden = true, .handle = &st->nodes.insp.limit) {
                        ui_item(&st->ui.insp.limit, .w = ui_grow(1));
                    }
                    ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true, .handle = &st->nodes.insp.mixed) {
                        ui_text("Narrow selection", .variant = ui_label_caption);
                        ui_item(&st->ui.chips.paths, .w = ui_grow(1));
                        ui_item(&st->ui.chips.walls, .w = ui_grow(1));
                        ui_item(&st->ui.chips.portals, .w = ui_grow(1));
                    }
                    ui_rule();
                }
            }
        }
    }
    return st;
}

static void select_tool_free(void *ctx)
{
    struct select_tool *st = ctx;
    if (!st) return;
    editor_curve_edit_free(&st->curve);
    select_tree_free_state(st);
    ui_layout_free_widgets(&st->layout);
    ui_layout_tree_free(&st->layout);
    mem_free(st);
}

static struct ui_layout_tree *select_tool_layout(void *ctx)
{
    return &((struct select_tool *) ctx)->layout;
}

static void select_tool_cancel_drag(void *ctx)
{
    struct select_tool *st = ctx;
    editor_curve_cancel_drag(&st->curve);
    if (st->drag.kind == select_drag_move || st->drag.kind == select_drag_portal)
        session_coalesce_break();
    st->drag.kind = select_drag_none;
    st->drag.hit_id = map_id_nil;
}

static void select_tool_exit(void *ctx)
{
    struct select_tool *st = ctx;
    editor_curve_clear(&st->curve);
    select_tool_cancel_drag(st);
}

const struct editor_tool_ops editor_select_tool_ops = {
    .topics = session_topic_levels
        | session_topic_layers
        | session_topic_entities
        | session_topic_selection
        | session_topic_assets,
    .init            = select_tool_init,
    .free            = select_tool_free,
    .exit            = select_tool_exit,
    .layout          = select_tool_layout,
    .sync            = select_tool_sync,
    .panel_event     = select_tool_panel_event,
    .panel_elem      = select_tool_panel_elem,
    .panel_elem_list = select_tool_panel_elem_list,
    .canvas_event    = select_tool_canvas_event,
    .canvas_render   = select_tool_canvas_render,
    .cancel_drag     = select_tool_cancel_drag,
    .inspect_tool    = select_tool_inspect_tool,
};