/* select_gizmo.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// OBB computation & handle geometry
// -----------------------------------------------------------------------------

constexpr double select_gizmo_corner_hit_r = 7.0;
constexpr double select_gizmo_rot_hit_r    = 8.0;
constexpr double select_gizmo_min_scale    = 0.05;
constexpr double select_gizmo_max_scale    = 20.0;

struct select_gizmo_obb
{
    struct pt center;
    double hw, hh, angle;
    struct pt ux, uy;
    struct pt corners[4];
    struct pt top_mid, rot_pos;
};

static uint64_t select_next_ckey(void);
static void select_collect_unlocked_sel(const struct map *, map_id_arr *out);

static bool select_gizmo_entity_eligible(const struct map *m, map_id id)
{
    if (!editor_entity_unlocked(m, id)) return false;
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_object || kind == map_kind_group || kind == map_kind_text)
        return true;
    if (kind == map_kind_portal) {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        return ptl && ptl->host.id == map_id_nil;
    }
    return false;
}

static bool select_gizmo_compute_obb(
        const struct select_tool *st, const struct map *m,
        double ppc, struct select_gizmo_obb *out)
{
    if (!m || !f64_is_pos(ppc) || st->curve.mode != editor_curve_idle || editor_text_editing())
        return false;

    size_t n = session_select_count();
    const map_id *ids = session_select_ids();
    if (!n || !ids) return false;

    for (size_t i = 0; i < n; ++i) {
        if (!select_gizmo_entity_eligible(m, ids[i])) return false;
    }

    const typeof(editor_st.select.gizmo) *gs = &editor_st.select.gizmo;
    double min_h = gs->min_half / ppc;
    struct pt center = pt_nil();
    double hw = 0.0, hh = 0.0, angle = 0.0;

    if (n == 1) {
        enum map_kind kind = map_id_kind(ids[0]);
        if (kind == map_kind_object) {
            const struct map_object *o = map_object_get_c(m, ids[0]);
            if (!o) return false;
            center = o->pos;
            hw = fmax(0.5 * map_object_width(o), min_h);
            hh = fmax(0.5 * map_object_height(o), min_h);
            angle = o->angle;
        }
        else if (kind == map_kind_text) {
            const struct map_text *t = map_text_get_c(m, ids[0]);
            if (!t) return false;
            double tw = 0.0, th = 0.0;
            if (!map_text_box_size(t, &tw, &th)) return false;
            center = t->pos;
            hw = fmax(0.5 * tw, min_h);
            hh = fmax(0.5 * th, min_h);
            angle = t->angle;
        }
        else if (kind == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(m, ids[0]);
            if (!ptl) return false;
            struct map_portal_pose pose = {0};
            if (!map_portal_pose_eval(ptl, nullptr, nullptr, &pose)) return false;
            center = pose.center;
            hw = fmax(0.5 * pose.width, min_h);
            hh = fmax(0.5 * pose.thickness, min_h);
            angle = pose.angle;
        }
        else {
            struct bbox bb = map_group_bounds(m, ids[0]);
            if (!bbox_valid(bb) || bbox_empty(bb)) return false;
            center = bbox_center(bb);
            hw = fmax(0.5 * bbox_w(bb), min_h);
            hh = fmax(0.5 * bbox_h(bb), min_h);
        }
    }
    else {
        struct bbox bb = bbox_nil();
        bool any = false;
        for (size_t i = 0; i < n; ++i) {
            struct bbox eb = map_entity_bounds(m, ids[i]);
            if (!bbox_valid(eb) || bbox_empty(eb)) continue;
            bb = any ? bbox_union(bb, eb) : eb;
            any = true;
        }
        if (!any) return false;
        center = bbox_center(bb);
        hw = fmax(0.5 * bbox_w(bb), min_h);
        hh = fmax(0.5 * bbox_h(bb), min_h);
    }

    double ca = cos(angle), sa = sin(angle);
    struct pt ux = make_pt(ca, sa);
    struct pt uy = make_pt(-sa, ca);
    struct pt dx = pt_scale(ux, hw);
    struct pt dy = pt_scale(uy, hh);

    *out = (struct select_gizmo_obb) {
        .center = center,
        .hw = hw,
        .hh = hh,
        .angle = angle,
        .ux = ux,
        .uy = uy,
        .corners = {
            pt_sub(pt_sub(center, dx), dy),
            pt_sub(pt_add(center, dx), dy),
            pt_add(pt_add(center, dx), dy),
            pt_add(pt_sub(center, dx), dy),
        },
        .top_mid = pt_sub(center, dy),
        .rot_pos = pt_sub(pt_sub(center, dy), pt_scale(uy, gs->rot.stem / ppc)),
    };
    return true;
}

static uint8_t select_gizmo_hit_test(const struct select_gizmo_obb *obb, struct pos mp)
{
    struct pos rot_s = editor_world_to_screen(obb->rot_pos);
    double rdx = (double) mp.x - (double) rot_s.x;
    double rdy = (double) mp.y - (double) rot_s.y;
    if ((rdx * rdx + rdy * rdy) <= select_gizmo_rot_hit_r * select_gizmo_rot_hit_r)
        return 5U;

    for (size_t i = 0; i < 4; ++i) {
        struct pos cs = editor_world_to_screen(obb->corners[i]);
        double dx = (double) mp.x - (double) cs.x;
        double dy = (double) mp.y - (double) cs.y;
        if ((dx * dx + dy * dy) <= select_gizmo_corner_hit_r * select_gizmo_corner_hit_r)
            return (uint8_t) (i + 1U);
    }
    return 0;
}


// -----------------------------------------------------------------------------
// drag lifecycle & interaction
// -----------------------------------------------------------------------------

static bool select_gizmo_dragging(const struct select_tool *st)
{
    return st->gizmo.drag_kind != select_gizmo_none;
}

static void select_gizmo_cancel(struct select_tool *st)
{
    if (st->gizmo.drag_kind != select_gizmo_none)
        session_coalesce_break();
    st->gizmo.drag_kind = select_gizmo_none;
    st->gizmo.hover_part = 0;
}

static void select_gizmo_compute_scale_bounds(
        const struct map *m, double *out_lo, double *out_hi)
{
    double lo = select_gizmo_min_scale;
    double hi = select_gizmo_max_scale;

    locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
    select_collect_unlocked_sel(m, &unlocked);

    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    for (size_t i = 0; i < unlocked.len; ++i) {
        map_id id = unlocked.v[i];
        arr_clear(&leaves);
        if (map_id_kind(id) == map_kind_group)
            map_group_collect_leaves(m, id, &leaves);
        else
            arr_push(&leaves, id);

        for (size_t j = 0; j < leaves.len; ++j) {
            map_id lid = leaves.v[j];
            enum map_kind k = map_id_kind(lid);
            if (k == map_kind_text) {
                const struct map_text *t = map_text_get_c(m, lid);
                if (t && f64_is_pos(t->font.size)) {
                    lo = fmax(lo, fmin(1.0, map_text_min_size / t->font.size));
                    hi = fmin(hi, fmax(1.0, map_text_max_size / t->font.size));
                }
            }
            else if (k == map_kind_object) {
                const struct map_object *o = map_object_get_c(m, lid);
                if (o && f64_is_pos(o->scale)) {
                    lo = fmax(lo, fmin(1.0, 0.1 / o->scale));
                    hi = fmin(hi, fmax(1.0, 8.0 / o->scale));
                }
            }
        }
    }
    *out_lo = lo;
    *out_hi = fmax(lo, hi);
}

static bool select_gizmo_apply(
        struct select_tool *st, const struct map *m,
        double d_angle, double scale_factor, struct str label)
{
    locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
    select_collect_unlocked_sel(m, &unlocked);
    if (!unlocked.len) return false;

    if (!session_transform_entities(
            unlocked.v, unlocked.len, st->gizmo.pivot,
            d_angle, scale_factor, label, st->gizmo.ckey))
        return false;

    st->gizmo.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    return true;
}

static void select_gizmo_step_scale(struct select_tool *st, const struct map *m, struct pos mp)
{
    struct pt wp = editor_screen_to_world(mp);
    double proj = pt_dot(pt_sub(wp, st->gizmo.pivot), st->gizmo.diag_dir);
    double target_scale = locus_bound(
            proj / st->gizmo.start_dist,
            st->gizmo.scale_limit.lo, st->gizmo.scale_limit.hi);
    double step_scale = target_scale / st->gizmo.applied.scale;
    if (fabs(step_scale - 1.0) <= 1e-6) return;

    if (select_gizmo_apply(st, m, 0.0, step_scale, str_lit("Scale Selection")))
        st->gizmo.applied.scale = target_scale;
}

static void select_gizmo_step_rotate(struct select_tool *st, const struct map *m, struct pos mp)
{
    struct pt d = pt_sub(editor_screen_to_world(mp), st->gizmo.pivot);
    if (hypot(d.x, d.y) <= 1e-6) return;

    double cur_ang = atan2(d.y, d.x);
    double step = cur_ang - st->gizmo.prev_mouse_ang;
    while (step > M_PI) step -= 2.0 * M_PI;
    while (step < -M_PI) step += 2.0 * M_PI;
    st->gizmo.prev_mouse_ang = cur_ang;
    st->gizmo.raw_da += step;

    double target_da = st->gizmo.raw_da;
    if (editor_effective_snap()) {
        double snapped = round((st->gizmo.base_angle + target_da) / editor_rot_snap_rad) * editor_rot_snap_rad;
        target_da = snapped - st->gizmo.base_angle;
    }

    double delta = target_da - st->gizmo.applied.da;
    if (fabs(delta) <= 1e-6) return;

    if (select_gizmo_apply(st, m, delta, 1.0, str_lit("Rotate Selection")))
        st->gizmo.applied.da = target_da;
}

static void select_gizmo_update_drag(struct select_tool *st, const struct map *m, struct pos mp)
{
    hist_id cur_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    if (cur_hist != st->gizmo.hist || !session_select_count()) {
        select_gizmo_cancel(st);
        return;
    }

    if (st->gizmo.drag_kind == select_gizmo_scale)
        select_gizmo_step_scale(st, m, mp);
    else if (st->gizmo.drag_kind == select_gizmo_rotate)
        select_gizmo_step_rotate(st, m, mp);

    engine_set_cursor(engine_cursor_hand);

    if (editor_left_released()) {
        session_coalesce_break();
        st->gizmo.drag_kind = select_gizmo_none;
    }
}

static bool select_gizmo_event(struct select_tool *st, const struct map *m, struct rect area)
{
    struct pos mp = ev_mouse_pos();
    if (st->gizmo.drag_kind != select_gizmo_none) {
        select_gizmo_update_drag(st, m, mp);
        return true;
    }

    double ppc = editor_px_per_cell();
    struct select_gizmo_obb obb = {0};
    if (!select_gizmo_compute_obb(st, m, ppc, &obb) ||
        ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area, mp))
    {
        st->gizmo.hover_part = 0;
        return false;
    }

    uint8_t part = select_gizmo_hit_test(&obb, mp);
    st->gizmo.hover_part = part;
    if (!part) return false;

    engine_set_cursor(engine_cursor_hand);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        st->gizmo.ckey = select_next_ckey();
        st->gizmo.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;

        if (part == 5U) {
            struct pt d = pt_sub(editor_screen_to_world(mp), obb.center);
            double ang = atan2(d.y, d.x);
            st->gizmo.drag_kind = select_gizmo_rotate;
            st->gizmo.pivot = obb.center;
            st->gizmo.base_angle = obb.angle;
            st->gizmo.prev_mouse_ang = ang;
            st->gizmo.raw_da = 0.0;
            st->gizmo.applied.da = 0.0;
        }
        else {
            uint8_t corner = (uint8_t) (part - 1U);
            struct pt pivot = ev_mods_has(ev->mods, ev_mods_alt)
                ? obb.corners[(corner + 2U) % 4U]
                : obb.center;
            struct pt diff = pt_sub(obb.corners[corner], pivot);
            double dist = hypot(diff.x, diff.y);
            if (dist <= 1e-6) return false;

            st->gizmo.drag_kind = select_gizmo_scale;
            st->gizmo.active_corner = corner;
            st->gizmo.pivot = pivot;
            st->gizmo.diag_dir = pt_scale(diff, 1.0 / dist);
            st->gizmo.start_dist = dist;
            st->gizmo.applied.scale = 1.0;
            select_gizmo_compute_scale_bounds(
                    m, &st->gizmo.scale_limit.lo, &st->gizmo.scale_limit.hi);
        }
        return true;
    }

    return false;
}


// -----------------------------------------------------------------------------
// gizmo & readout rendering
// -----------------------------------------------------------------------------

static void select_gizmo_render_pill(
        const struct select_tool *st, render_layer layer_bg, render_layer layer_fg, struct rect area)
{
    if (st->gizmo.drag_kind == select_gizmo_none) return;

    locus_cleanup(strbuf_free) struct strbuf lbl = {0};
    if (st->gizmo.drag_kind == select_gizmo_scale) {
        strbuf_setf(&lbl, "%.2fx", st->gizmo.applied.scale);
    }
    else {
        double deg = fmod(st->gizmo.applied.da * (180.0 / M_PI), 360.0);
        if (deg > 180.0) deg -= 360.0;
        if (deg < -180.0) deg += 360.0;
        strbuf_setf(&lbl, "%+.0f\xc2\xb0", deg);
    }

    const struct editor_pill_style *ps = &editor_st.overlay.ruler.pill;
    struct dim pd = editor_pill_dim(ps, strbuf_str(&lbl));
    struct pos mp = ev_mouse_pos();
    struct pos lp = make_pos(
            locus_bound(mp.x + 14, area.x + 4, locus_max(area.x + 4, area.x + area.w - pd.w - 4)),
            locus_bound(mp.y - pd.h - 10, area.y + 4, locus_max(area.y + 4, area.y + area.h - pd.h - 4)));
    editor_draw_pill(layer_bg, layer_fg, lp, strbuf_str(&lbl), ps);
}

static void select_gizmo_render_rot_snaps(
        const struct select_tool *st, const struct select_gizmo_obb *obb,
        render_layer layer)
{
    if (st->gizmo.drag_kind != select_gizmo_rotate || !editor_effective_snap()) return;

    const typeof(editor_st.select.gizmo.snap) *ss = &editor_st.select.gizmo.snap;
    struct pos sc = editor_world_to_screen(obb->center);
    struct pos sr = editor_world_to_screen(obb->rot_pos);
    double r_px = hypot((double) (sr.x - sc.x), (double) (sr.y - sc.y));
    if (r_px < ss->min_r) return;

    render_circle(layer, sc, r_px, (struct render_circle_opts) {
        .stroke = ss->ring.color,
        .stroke_width = ss->ring.width,
    });

    double cur_deg = editor_rad_to_deg(st->gizmo.base_angle + st->gizmo.applied.da, true);
    long cur_ix = lround(cur_deg / 15.0) % 24L;
    if (cur_ix < 0) cur_ix += 24L;

    for (long i = 0; i < 24L; ++i) {
        // Stem points up (-90 deg) at angle == 0; align ticks with the handle orbit.
        double rad = ((double) i * editor_rot_snap_rad) - M_PI_2;
        double ux = cos(rad), uy = sin(rad);
        bool cardinal = (i % 6L) == 0;
        bool diagonal = (i % 3L) == 0 && !cardinal;
        bool active = (i == cur_ix);
        double tick_in = cardinal ? ss->tick.in.cardinal
            : (diagonal ? ss->tick.in.diagonal : ss->tick.in.minor);
        double tick_out = active ? ss->tick.out.active : ss->tick.out.idle;

        struct pos p0 = make_pos(
                sc.x + (unit) lround(ux * (r_px - tick_in)),
                sc.y + (unit) lround(uy * (r_px - tick_in)));
        struct pos p1 = make_pos(
                sc.x + (unit) lround(ux * (r_px + tick_out)),
                sc.y + (unit) lround(uy * (r_px + tick_out)));
        struct editor_stroke_style ts = active ? ss->active
            : (cardinal ? ss->cardinal : (diagonal ? ss->diagonal : ss->minor));
        render_line(layer, (struct line) { p0, p1 }, (struct render_line_opts) {
            .a_fg = ts.color,
            .width = ts.width,
            .cap = render_cap_round,
        });
    }
}

static void select_gizmo_render(
        const struct select_tool *st, const struct map *m, render_layer base, struct rect area)
{
    double ppc = editor_px_per_cell();
    struct select_gizmo_obb obb = {0};
    if (!select_gizmo_compute_obb(st, m, ppc, &obb)) return;

    const typeof(editor_st.select.gizmo) *gs = &editor_st.select.gizmo;

    render_clip_push(area);
    select_gizmo_render_rot_snaps(st, &obb, base);

    struct pos sc[4] = {0};
    for (size_t i = 0; i < 4; ++i) sc[i] = editor_world_to_screen(obb.corners[i]);
    struct pos stop_mid = editor_world_to_screen(obb.top_mid);
    struct pos srot = editor_world_to_screen(obb.rot_pos);

    struct render_line_opts lopts = {
        .a_fg = editor_st.select.outline.color,
        .width = editor_st.select.outline.width,
        .cap = render_cap_butt,
    };
    for (size_t i = 0; i < 4; ++i)
        render_line(base, (struct line) { sc[i], sc[(i + 1U) % 4U] }, lopts);
    render_line(base, (struct line) { stop_mid, srot }, lopts);

    for (size_t i = 0; i < 4; ++i) {
        bool hot = (st->gizmo.hover_part == i + 1U) ||
            (st->gizmo.drag_kind == select_gizmo_scale && st->gizmo.active_corner == i);
        const struct editor_box_style *cs = hot ? &gs->corner.hover : &gs->corner.idle;
        struct rect cr = make_rect(
                sc[i].x - cs->half,
                sc[i].y - cs->half,
                cs->half * 2 + 1,
                cs->half * 2 + 1);
        render_rect(base + 1, cr, (struct render_rect_opts) {
            .fill = cs->fill,
            .stroke = cs->stroke.color,
            .stroke_width = cs->stroke.width,
            .radius = cs->radius,
        });
    }

    bool rot_hot = (st->gizmo.hover_part == 5U) || (st->gizmo.drag_kind == select_gizmo_rotate);
    const struct editor_dot_style *rs = rot_hot ? &gs->rot.hover : &gs->rot.idle;
    render_circle(base + 1, srot, rs->radius, (struct render_circle_opts) {
        .center = rs->fill,
        .stroke = rs->stroke.color,
        .stroke_width = rs->stroke.width,
    });
    render_circle(base + 2, srot, rs->inner_r, (struct render_circle_opts) {
        .center = rs->stroke.color,
    });

    select_gizmo_render_pill(st, base + 1, base + 2, area);
    render_clip_pop();
}
