/* light_gizmo.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// gizmo state & hit testing
// -----------------------------------------------------------------------------

constexpr double light_gizmo_hit_r     = 10.0;
constexpr double light_gizmo_min_cone  = 5.0 * (M_PI / 180.0);
constexpr double light_gizmo_max_cone  = 175.0 * (M_PI / 180.0);

enum light_gizmo_part : uint8_t
{
    light_gizmo_none = 0,
    light_gizmo_bulb,
    light_gizmo_aim,
    light_gizmo_spread_pos,
    light_gizmo_spread_neg,
    light_gizmo_radius,
    light_gizmo_core,
    light_gizmo_ground,
};

struct light_gizmo_state
{
    enum light_gizmo_part drag_part;
    enum light_gizmo_part hover_part;
    map_id target_id;
    struct { struct pos px; struct pt pos; float z; } start;
    struct pt applied_delta;
    uint64_t ckey;
    hist_id hist;
};

static struct light_gizmo_state light_gizmo = {0};
static uint32_t light_gizmo_coal_seq = 1000;

static uint64_t light_gizmo_next_ckey(void)
{
    return hist_ckey(session_ckey_ns_light, light_gizmo_coal_seq++);
}

static const struct map_light *light_gizmo_single_selected(const struct map *m)
{
    if (!m || session_select_count() != 1) return nullptr;
    map_id id = session_select_ids()[0];
    if (map_id_kind(id) != map_kind_light) return nullptr;
    const struct map_light *l = map_light_get_c(m, id);
    if (!l || map_entity_level_id(m, id) != m->active_level) return nullptr;
    return l;
}

static struct pos light_gizmo_bulb_screen(const struct map_light *l, double ppc)
{
    struct pos gs = editor_world_to_screen(l->pos);
    double stem_px = (double) l->z * ppc * editor_st.light.stem.z_px_per_cell;
    return make_pos(gs.x, gs.y - (unit) llround(stem_px));
}

static struct pt light_gizmo_polar(struct pt origin, double r, double angle)
{
    return make_pt(origin.x + r * cos(angle), origin.y + r * sin(angle));
}

static bool light_gizmo_hit_px(struct pos a, struct pos b, double rad)
{
    double dx = (double) a.x - (double) b.x;
    double dy = (double) a.y - (double) b.y;
    return (dx * dx + dy * dy) <= (rad * rad);
}

static enum light_gizmo_part light_gizmo_hit_test(
        const struct map_light *l, struct pos mp, double ppc, bool allow_ground)
{
    if (light_gizmo_hit_px(mp, light_gizmo_bulb_screen(l, ppc), light_gizmo_hit_r))
        return light_gizmo_bulb;

    if (l->kind == map_light_cone) {
        struct pt aim_w = light_gizmo_polar(l->pos, l->radius.outer, l->angle);
        if (light_gizmo_hit_px(mp, editor_world_to_screen(aim_w), light_gizmo_hit_r))
            return light_gizmo_aim;

        struct pt sp_p = light_gizmo_polar(l->pos, l->radius.outer, l->angle + l->cone.spread);
        if (light_gizmo_hit_px(mp, editor_world_to_screen(sp_p), light_gizmo_hit_r))
            return light_gizmo_spread_pos;

        struct pt sp_n = light_gizmo_polar(l->pos, l->radius.outer, l->angle - l->cone.spread);
        if (light_gizmo_hit_px(mp, editor_world_to_screen(sp_n), light_gizmo_hit_r))
            return light_gizmo_spread_neg;
    }
    else {
        struct pt rad_w = light_gizmo_polar(l->pos, l->radius.outer, l->angle);
        if (light_gizmo_hit_px(mp, editor_world_to_screen(rad_w), light_gizmo_hit_r))
            return light_gizmo_radius;
    }

    if (l->radius.core > 0.05f && (double) l->radius.core * ppc >= 8.0) {
        struct pt core_w = light_gizmo_polar(l->pos, l->radius.core, l->angle + M_PI);
        if (light_gizmo_hit_px(mp, editor_world_to_screen(core_w), light_gizmo_hit_r))
            return light_gizmo_core;
    }

    if (allow_ground) {
        double gr = fmax(light_gizmo_hit_r, map_light_marker_r * ppc);
        if (light_gizmo_hit_px(mp, editor_world_to_screen(l->pos), gr))
            return light_gizmo_ground;
    }
    return light_gizmo_none;
}

static map_id light_pick_marker_at(const struct map *m, struct pt world, double ppc)
{
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl || !f64_is_pos(ppc)) return map_id_nil;
    double tol_w = 8.0 / ppc;
    for (size_t i = lvl->lights.len; i > 0; --i) {
        const struct map_light *l = &lvl->lights.v[i - 1U];
        if (map_light_contains(l, world, tol_w)) return l->id;
    }
    return map_id_nil;
}


// -----------------------------------------------------------------------------
// drag updates & events
// -----------------------------------------------------------------------------

void editor_light_gizmo_cancel(void)
{
    if (light_gizmo.drag_part != light_gizmo_none) {
        session_coalesce_break();
        editor_set_dyn_light(map_id_nil);
    }
    light_gizmo = (struct light_gizmo_state) {0};
}

static void light_gizmo_start_xy(map_id id, struct pos mp)
{
    const struct map *m = session_map();
    const struct map_light *l = m ? map_light_get_c(m, id) : nullptr;
    if (!l) return;

    light_gizmo = (struct light_gizmo_state) {
        .drag_part = light_gizmo_ground,
        .target_id = id,
        .start = { .px = mp, .pos = l->pos, .z = l->z },
        .ckey = light_gizmo_next_ckey(),
        .hist = session_hist() ? hist_current(session_hist()) : hist_id_nil,
    };
    editor_set_dyn_light(id);
}

static void light_gizmo_apply_prop(
        struct light_gizmo_state *gz, const struct map_light *next, struct str label)
{
    if (session_set_lights_props(&gz->target_id, 1, next, label, gz->ckey))
        gz->hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
}

static void light_gizmo_step_drag(
        struct light_gizmo_state *gz, const struct map *m,
        const struct map_light *cur, struct pos mp, double ppc)
{
    struct pt wp = editor_screen_to_world(mp);
    if (gz->drag_part == light_gizmo_ground) {
        struct pt d = editor_effective_snap()
            ? pt_sub(map_grid_snap(&m->grid, wp), map_grid_snap(&m->grid, editor_screen_to_world(gz->start.px)))
            : pt_sub(wp, editor_screen_to_world(gz->start.px));
        double sdx = d.x - gz->applied_delta.x;
        double sdy = d.y - gz->applied_delta.y;
        if ((sdx != 0.0 || sdy != 0.0) &&
            session_move_entities(&gz->target_id, 1, sdx, sdy, gz->ckey))
        {
            gz->applied_delta = d;
            gz->hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
        }
        return;
    }

    struct map_light next = map_light_clone(cur);
    if (gz->drag_part == light_gizmo_bulb) {
        double dz = (double) (gz->start.px.y - mp.y) / (ppc * editor_st.light.stem.z_px_per_cell);
        next.z = (float) locus_bound((double) gz->start.z + dz, 0.0, (double) map_light_max_z);
        light_gizmo_apply_prop(gz, &next, str_lit("Adjust Light Height"));
    }
    else if (gz->drag_part == light_gizmo_aim || gz->drag_part == light_gizmo_radius) {
        struct pt d = pt_sub(wp, cur->pos);
        double dist = hypot(d.x, d.y);
        next.radius.outer = (float) locus_bound(
                dist, (double) map_light_min_radius, (double) map_light_max_radius);
        if (next.radius.core >= next.radius.outer)
            next.radius.core = fmaxf(0.0f, next.radius.outer - 0.05f);
        if (gz->drag_part == light_gizmo_aim && dist > 1e-6) {
            double ang = atan2(d.y, d.x);
            if (ang < 0.0) ang += 2.0 * M_PI;
            next.angle = (float) ang;
        }
        light_gizmo_apply_prop(
                gz, &next,
                gz->drag_part == light_gizmo_aim
                    ? str_lit("Aim Cone Light") : str_lit("Resize Light Radius"));
    }
    else if (gz->drag_part == light_gizmo_spread_pos || gz->drag_part == light_gizmo_spread_neg) {
        struct pt d = pt_sub(wp, cur->pos);
        if (hypot(d.x, d.y) > 1e-6) {
            double diff = atan2(d.y, d.x) - (double) cur->angle;
            while (diff > M_PI) diff -= 2.0 * M_PI;
            while (diff < -M_PI) diff += 2.0 * M_PI;
            next.cone.spread = (float) locus_bound(
                    fabs(diff), light_gizmo_min_cone, light_gizmo_max_cone);
            if (next.cone.soft > next.cone.spread)
                next.cone.soft = next.cone.spread;
            light_gizmo_apply_prop(gz, &next, str_lit("Adjust Cone Spread"));
        }
    }
    else if (gz->drag_part == light_gizmo_core) {
        double dist = pt_dist(wp, cur->pos);
        float max_core = fmaxf(0.0f, cur->radius.outer - 0.05f);
        next.radius.core = (float) locus_bound(dist, 0.0, (double) max_core);
        light_gizmo_apply_prop(gz, &next, str_lit("Resize Light Core"));
    }
    map_light_free(&next);
}

static bool light_gizmo_event_ex(struct rect area, bool allow_ground)
{
    const struct map *m = session_map();
    if (!m) return false;

    struct pos mp = ev_mouse_pos();
    double ppc = editor_px_per_cell();
    if (light_gizmo.drag_part != light_gizmo_none) {
        hist_id cur_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
        const struct map_light *cur = map_light_get_c(m, light_gizmo.target_id);
        if (cur_hist != light_gizmo.hist || !cur || !session_is_selected(cur->id)) {
            editor_light_gizmo_cancel();
            return false;
        }
        light_gizmo_step_drag(&light_gizmo, m, cur, mp, ppc);
        engine_set_cursor(engine_cursor_hand);
        if (editor_left_released()) {
            session_coalesce_break();
            editor_set_dyn_light(map_id_nil);
            light_gizmo.drag_part = light_gizmo_none;
        }
        return true;
    }

    const struct map_light *l = light_gizmo_single_selected(m);
    if (!l || ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area, mp)) {
        light_gizmo.hover_part = light_gizmo_none;
        return false;
    }

    enum light_gizmo_part part = light_gizmo_hit_test(l, mp, ppc, allow_ground);
    if (part == light_gizmo_ground && ev_mods_has(ev_mods(), ev_mods_shift))
        part = light_gizmo_none;
    light_gizmo.hover_part = part;
    if (part == light_gizmo_none) return false;

    engine_set_cursor(engine_cursor_hand);
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        light_gizmo = (struct light_gizmo_state) {
            .drag_part = part,
            .hover_part = part,
            .target_id = l->id,
            .start = { .px = mp, .pos = l->pos, .z = l->z },
            .ckey = light_gizmo_next_ckey(),
            .hist = session_hist() ? hist_current(session_hist()) : hist_id_nil,
        };
        editor_set_dyn_light(l->id);
        return true;
    }
    return false;
}

bool editor_light_gizmo_event(struct rect area)
{
    return light_gizmo_event_ex(area, true);
}

void editor_light_gizmo_render(render_layer base, struct rect area)
{
    const struct map *m = session_map();
    const struct map_light *l = light_gizmo_single_selected(m);
    double ppc = editor_px_per_cell();
    if (!l || !f64_is_pos(ppc)) return;

    render_clip_push(area);
    const typeof(editor_st.light) *ls = &editor_st.light;
    struct pos gs = editor_world_to_screen(l->pos);
    struct pos bs = light_gizmo_bulb_screen(l, ppc);

    // Cone wedge or dashed radius & core rings
    if (l->kind == map_light_cone) {
        render_circle(base, gs, (double) l->radius.outer * ppc, (struct render_circle_opts) {
            .center = ls->gizmo.cone.fill,
            .edge = ls->gizmo.cone.fill,
            .stroke = ls->gizmo.cone.outline.color,
            .stroke_width = ls->gizmo.cone.outline.width,
            .angle = l->angle,
            .spread = l->cone.spread,
        });
    }

    size_t segs = (size_t) locus_bound(ceil(2.0 * M_PI * (double) l->radius.outer * ppc / 10.0), 16.0, 96.0);
    for (size_t i = 0; i < segs; i += 2U) {
        double a0 = (2.0 * M_PI * (double) i) / (double) segs;
        double a1 = (2.0 * M_PI * (double) (i + 1U)) / (double) segs;
        struct pos p0 = editor_world_to_screen(light_gizmo_polar(l->pos, l->radius.outer, a0));
        struct pos p1 = editor_world_to_screen(light_gizmo_polar(l->pos, l->radius.outer, a1));
        render_line(base, (struct line) { p0, p1 }, (struct render_line_opts) {
            .a_fg = ls->gizmo.radius.color,
            .width = ls->gizmo.radius.width,
            .cap = render_cap_butt,
        });
    }

    if (l->radius.core > 0.05f && (double) l->radius.core * ppc >= 8.0) {
        size_t csegs = (size_t) locus_bound(ceil(2.0 * M_PI * (double) l->radius.core * ppc / 8.0), 12.0, 64.0);
        for (size_t i = 0; i < csegs; i += 2U) {
            double a0 = (2.0 * M_PI * (double) i) / (double) csegs;
            double a1 = (2.0 * M_PI * (double) (i + 1U)) / (double) csegs;
            struct pos p0 = editor_world_to_screen(light_gizmo_polar(l->pos, l->radius.core, a0));
            struct pos p1 = editor_world_to_screen(light_gizmo_polar(l->pos, l->radius.core, a1));
            render_line(base, (struct line) { p0, p1 }, (struct render_line_opts) {
                .a_fg = ls->gizmo.core.color,
                .width = ls->gizmo.core.width,
                .cap = render_cap_butt,
            });
        }
    }

    // Elevation stem & 1g/2g/3g ticks
    if (bs.y != gs.y) {
        render_line(base, (struct line) { gs, bs }, (struct render_line_opts) {
            .a_fg = ls->stem.line.color,
            .width = ls->stem.line.width,
            .cap = render_cap_round,
        });
        for (double tg = 1.0; tg <= 3.0; tg += 1.0) {
            if ((double) l->z + 1e-6 < tg) break;
            unit ty = gs.y - (unit) llround(tg * ppc * ls->stem.z_px_per_cell);
            unit th = (unit) llround(ls->stem.tick_half_px);
            render_line(base, (struct line) { make_pos(gs.x - th, ty), make_pos(gs.x + th, ty) },
                    (struct render_line_opts) {
                        .a_fg = ls->stem.tick.color,
                        .width = ls->stem.tick.width,
                        .cap = render_cap_butt,
                    });
        }
    }

    // Handles
    if (l->kind == map_light_cone) {
        struct { enum light_gizmo_part p; double ang; } ch[3] = {
            { light_gizmo_aim,        (double) l->angle },
            { light_gizmo_spread_pos, (double) l->angle + (double) l->cone.spread },
            { light_gizmo_spread_neg, (double) l->angle - (double) l->cone.spread },
        };
        for (size_t i = 0; i < 3; ++i) {
            struct pos hp = editor_world_to_screen(light_gizmo_polar(l->pos, l->radius.outer, ch[i].ang));
            bool hot = (light_gizmo.hover_part == ch[i].p || light_gizmo.drag_part == ch[i].p);
            const struct editor_dot_style *ds = hot ? &ls->gizmo.hover : &ls->gizmo.idle;
            render_circle(base + 1, hp, ds->radius, (struct render_circle_opts) {
                .center = ds->fill, .stroke = ds->stroke.color, .stroke_width = ds->stroke.width,
            });
            render_circle(base + 2, hp, ds->inner_r, (struct render_circle_opts) {
                .center = ds->stroke.color,
            });
        }
    }
    else {
        struct pos rp = editor_world_to_screen(light_gizmo_polar(l->pos, l->radius.outer, l->angle));
        bool hot = (light_gizmo.hover_part == light_gizmo_radius || light_gizmo.drag_part == light_gizmo_radius);
        const struct editor_dot_style *ds = hot ? &ls->gizmo.hover : &ls->gizmo.idle;
        render_circle(base + 1, rp, ds->radius, (struct render_circle_opts) {
            .center = ds->fill, .stroke = ds->stroke.color, .stroke_width = ds->stroke.width,
        });
        render_circle(base + 2, rp, ds->inner_r, (struct render_circle_opts) {
            .center = ds->stroke.color,
        });
    }

    if (l->radius.core > 0.05f && (double) l->radius.core * ppc >= 8.0) {
        struct pos cp = editor_world_to_screen(light_gizmo_polar(l->pos, l->radius.core, l->angle + M_PI));
        bool hot = (light_gizmo.hover_part == light_gizmo_core || light_gizmo.drag_part == light_gizmo_core);
        const struct editor_dot_style *ds = hot ? &ls->gizmo.hover : &ls->gizmo.idle;
        render_circle(base + 1, cp, ds->radius, (struct render_circle_opts) {
            .center = ds->fill, .stroke = ds->stroke.color, .stroke_width = ds->stroke.width,
        });
    }

    // Elevated bulb + z pill
    bool bulb_hot = (light_gizmo.hover_part == light_gizmo_bulb || light_gizmo.drag_part == light_gizmo_bulb);
    const struct editor_dot_style *bds = bulb_hot ? &ls->bulb.hover : &ls->bulb.idle;
    render_circle(base + 1, bs, bds->radius, (struct render_circle_opts) {
        .center = bds->fill, .stroke = bds->stroke.color, .stroke_width = bds->stroke.width,
    });
    render_circle(base + 2, bs, bds->inner_r, (struct render_circle_opts) {
        .center = bds->stroke.color,
    });

    char zbuf[24] = {0};
    snprintf(zbuf, sizeof(zbuf), "z: %.2f", l->z);
    struct str zstr = make_str_cstr(zbuf);
    struct dim pd = editor_pill_dim(&ls->bulb.z_pill, zstr);
    struct pos lp = make_pos(
            locus_bound(bs.x + 12, area.x + 4, locus_max(area.x + 4, area.x + area.w - pd.w - 4)),
            locus_bound(bs.y - pd.h / 2, area.y + 4, locus_max(area.y + 4, area.y + area.h - pd.h - 4)));
    editor_draw_pill(base + 1, base + 2, lp, zstr, &ls->bulb.z_pill);

    render_clip_pop();
}

void editor_light_render_markers(render_layer base, struct rect area)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl || !lvl->lights.len) return;

    const typeof(editor_st.light.marker) *ms = &editor_st.light.marker;
    render_clip_push(area);
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        struct pos sp = editor_world_to_screen(l->pos);
        if (!rect_contains(area, sp)) continue;

        bool sel = session_is_selected(l->id);
        uint8_t amul = l->enabled ? 255 : ms->muted_alpha;

        struct rgba ring_col = sel ? ms->ring.sel.color : ms->ring.idle.color;
        ring_col.a = editor_scale_alpha(ring_col.a, amul);
        struct rgba dot_col = l->color.center;
        dot_col.a = editor_scale_alpha(dot_col.a, amul);
        struct rgba cross_col = ms->cross.line.color;
        cross_col.a = editor_scale_alpha(cross_col.a, amul);

        render_circle(base, sp, ms->ring.r, (struct render_circle_opts) {
            .stroke = ring_col,
            .stroke_width = sel ? ms->ring.sel.width : ms->ring.idle.width,
        });
        render_circle(base, sp, ms->dot_r, (struct render_circle_opts) {
            .center = dot_col,
        });

        unit arm = (unit) llround(ms->cross.arm);
        struct render_line_opts copts = {
            .a_fg = cross_col, .width = ms->cross.line.width, .cap = render_cap_butt,
        };
        render_line(base, (struct line) { make_pos(sp.x - arm, sp.y), make_pos(sp.x + arm, sp.y) }, copts);
        render_line(base, (struct line) { make_pos(sp.x, sp.y - arm), make_pos(sp.x, sp.y + arm) }, copts);
    }
    render_clip_pop();
}

void editor_light_handle_wheel(struct rect area)
{
    const struct map *m = session_map();
    const struct map_light *cur = light_gizmo_single_selected(m);
    if (!cur) return;

    struct pos mp = ev_mouse_pos();
    if (ui_capture_any() || ui_focus_is_text_input() || ui_overlay_active() ||
        chrome_point_occluded(mp) || !rect_contains(area, mp))
    {
        return;
    }

    ev_foreach_scroll(ev) {
        if (ev->dy == 0.0) continue;
        bool ctrl  = ev_mods_has(ev->mods, ev_mods_ctrl);
        bool shift = ev_mods_has(ev->mods, ev_mods_shift);
        bool alt   = ev_mods_has(ev->mods, ev_mods_alt);
        if (ctrl || (!shift && !alt)) continue;

        struct map_light next = map_light_clone(cur);
        if (shift) {
            double step = alt ? 0.05 : 0.25;
            next.z = (float) locus_bound((double) cur->z + ev->dy * step, 0.0, (double) map_light_max_z);
            (void) session_set_lights_props(
                    &cur->id, 1, &next, str_lit("Adjust Light Height"), light_ckey_wheel_z);
        }
        else {
            next.radius.outer = (float) locus_bound(
                    (double) cur->radius.outer + ev->dy * 0.5,
                    (double) map_light_min_radius, (double) map_light_max_radius);
            if (next.radius.core >= next.radius.outer)
                next.radius.core = fmaxf(0.0f, next.radius.outer - 0.05f);
            (void) session_set_lights_props(
                    &cur->id, 1, &next, str_lit("Resize Light Radius"), light_ckey_wheel_rad);
        }
        map_light_free(&next);
        cur = light_gizmo_single_selected(session_map());
        ev_consume_scroll(ev);
        if (!cur) break;
    }
}
