/* curve_edit.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// curve comparison & entity helpers
// -----------------------------------------------------------------------------

static uint64_t editor_curve_coal_seq = 1;

static uint64_t editor_curve_next_coalesce_key(map_id entity_id)
{
    return (entity_id << 20) | ((editor_curve_coal_seq++) & ((1ULL << 20) - 1ULL));
}

static void editor_curve_reflatten(struct editor_curve_edit *ce)
{
    double tol = editor_curve_tol(editor_px_per_cell());
    if (ce->draft.pts.len < 2 || !map_curve_flatten(&ce->draft, tol, &ce->flat))
        map_curve_flat_free(&ce->flat);
}

static bool editor_curve_sync_entity(struct editor_curve_edit *ce)
{
    const struct map_curve *src = map_entity_curve_c(session_map(), ce->entity_id);
    if (!src) return false;
    if (!map_curve_eq(&ce->draft, src)) {
        map_curve_free(&ce->draft);
        ce->draft = map_curve_clone(src);
        editor_curve_reflatten(ce);
    }
    ce->last_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    return true;
}

struct editor_curve_fillet
{
    struct pt ring;
    struct pt bis;
    struct { struct pt in, out; } tan;
    double r_max;
    double k;
};

static bool editor_curve_fillet_geom(
        const struct map_curve *c,
        size_t v_ix,
        double ppc,
        struct editor_curve_fillet *out)
{
    assert(out);
    double r_max = 0.0;
    struct pt bis = {0};
    if (!map_curve_fillet_max(c, v_ix, &r_max, &bis)) return false;
    if (r_max <= 1e-6 || pt_is_nil(bis)) return false;

    size_t n = c->pts.len;
    struct pt prev = c->pts.v[(v_ix + n - 1) % n].pos;
    struct pt corner = c->pts.v[v_ix].pos;
    struct pt next = c->pts.v[(v_ix + 1) % n].pos;
    struct pt u = pt_norm(pt_sub(prev, corner));
    struct pt v = pt_norm(pt_sub(next, corner));
    double one_plus_dot = 1.0 + pt_dot(u, v);
    double cross = fabs(pt_cross(u, v));
    if (one_plus_dot <= 1e-9 || cross <= 1e-6) return false;

    double tan_half = cross / one_plus_dot;
    double sin_alpha = tan_half / hypot(1.0, tan_half);
    if (sin_alpha <= 1e-9 || sin_alpha >= 1.0) return false;

    double k = (1.0 / sin_alpha) - 1.0;
    double f = c->pts.v[v_ix].fillet;
    double r_eff = (f > 1e-9) ? locus_min(f, r_max) : 0.0;
    double d_eff = r_eff / tan_half;
    double off = (r_eff > 1e-9) ? (r_eff * k) : (ppc > 0.0 ? (14.0 / ppc) : 0.25);

    *out = (struct editor_curve_fillet) {
        .ring = pt_madd(corner, bis, off),
        .bis = bis,
        .tan = {
            .in = pt_madd(corner, u, d_eff),
            .out = pt_madd(corner, v, d_eff),
        },
        .r_max = r_max,
        .k = k,
    };
    return true;
}


// -----------------------------------------------------------------------------
// lifecycle & binding
// -----------------------------------------------------------------------------

void editor_curve_clear(struct editor_curve_edit *ce)
{
    if (!ce) return;
    if (ce->entity_id && editor_curve_edit_entity() == ce->entity_id)
        editor_set_curve_edit_entity(map_id_nil);
    if (ce->drag.active && session_initialized())
        session_coalesce_break();
    map_curve_free(&ce->draft);
    map_curve_flat_free(&ce->flat);
    *ce = (struct editor_curve_edit) {0};
}

void editor_curve_edit_free(struct editor_curve_edit *ce)
{
    editor_curve_clear(ce);
}

void editor_curve_cancel_drag(struct editor_curve_edit *ce)
{
    if (!ce) return;
    if (ce->mode == editor_curve_draw) {
        ce->draw.pulling = false;
        return;
    }
    if (ce->mode != editor_curve_edit) return;

    bool was_dragging = ce->drag.active;
    ce->drag.pending = false;
    ce->drag.active = false;
    ce->hover_snap = (struct editor_snap_pt) {0};
    if (was_dragging && session_initialized())
        session_coalesce_break();
    if (session_initialized() && !editor_curve_sync_entity(ce))
        editor_curve_clear(ce);
    editor_render_invalidate();
}

static bool editor_curve_commit(
        struct editor_curve_edit *ce, struct str label,
        struct editor_curve_hit next_active, bool clear_hover)
{
    if (session_set_entity_curve(ce->entity_id, &ce->draft, label, 0)) {
        (void) editor_curve_sync_entity(ce);
        editor_curve_reflatten(ce);
        ce->active = next_active;
        if (clear_hover) ce->hover = (struct editor_curve_hit) {0};
        editor_render_invalidate();
        return true;
    }
    (void) editor_curve_sync_entity(ce);
    return false;
}

static bool editor_curve_del_handle(struct editor_curve_edit *ce, uint32_t seg_ix)
{
    if (seg_ix >= ce->draft.segs.len) return false;
    enum map_seg_kind k = ce->draft.segs.v[seg_ix].kind;
    if (k != map_seg_quad && k != map_seg_cubic) return false;

    if (ce->drag.active || ce->drag.pending)
        editor_curve_cancel_drag(ce);

    map_curve_reset_seg(&ce->draft, seg_ix);
    (void) editor_curve_commit(
            ce, str_lit("Remove Bezier"), (struct editor_curve_hit) {0}, true);
    return true;
}

bool editor_curve_del_selected_vert(struct editor_curve_edit *ce)
{
    if (!ce || ce->mode != editor_curve_edit) return false;
    const struct map *m = session_map();
    if (!m || !editor_layer_unlocked_visible(m, map_entity_layer_id(m, ce->entity_id), true))
        return false;

    // Pressing Delete/Backspace while hovering, selecting, or dragging a Bezier
    // handle removes the Bezier curve on that segment (straightens it to a line).
    if ((ce->drag.active || ce->drag.pending) && ce->active.kind == editor_curve_hit_handle)
        return editor_curve_del_handle(ce, ce->active.seg_ix);
    if (ce->drag.active || ce->drag.pending) return false;

    if (ce->hover.kind == editor_curve_hit_handle)
        return editor_curve_del_handle(ce, ce->hover.seg_ix);
    if (ce->active.kind == editor_curve_hit_handle)
        return editor_curve_del_handle(ce, ce->active.seg_ix);

    size_t v_ix = SIZE_MAX;
    if (ce->active.kind == editor_curve_hit_vert) v_ix = ce->active.vert_ix;
    else if (ce->hover.kind == editor_curve_hit_vert) v_ix = ce->hover.vert_ix;
    if (v_ix >= ce->draft.pts.len || ce->draft.pts.len <= 2) return false;

    if (session_curve_del_vert(ce->entity_id, v_ix)) {
        (void) editor_curve_sync_entity(ce);
        ce->active = (struct editor_curve_hit) {0};
        ce->hover = (struct editor_curve_hit) {0};
        editor_render_invalidate();
    }
    return true;
}

void editor_curve_start_draw(
        struct editor_curve_edit *ce, struct pt start_world, bool pull)
{
    assert(ce);
    editor_curve_clear(ce);
    ce->mode = editor_curve_draw;
    ce->draw.pulling = pull;
    ce->draw.pull_moved = false;
    ce->drag.start_px = ev_mouse_pos();
    ce->draw.cursor_world = start_world;
    ce->last_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    map_curve_push(&ce->draft, start_world);
}

void editor_curve_set_draft_flags(
        struct editor_curve_edit *ce, bool closed, bool catmull_rom)
{
    if (!ce || ce->mode != editor_curve_draw) return;
    bool closed_changed = (ce->draft.closed != closed);
    bool catmull_changed = (ce->draft.catmull_rom != catmull_rom);
    if (!closed_changed && !catmull_changed) return;

    ce->draft.closed = closed;
    ce->draft.catmull_rom = catmull_rom;
    if (catmull_rom) ce->draw.has_c1 = false;
    if (closed_changed && ce->draft.pts.len >= 2)
        ce->draft.segs.v[ce->draft.pts.len - 1] = (struct map_curve_seg) { .kind = map_seg_line };
    editor_curve_reflatten(ce);
}

bool editor_curve_bind_entity(struct editor_curve_edit *ce, map_id id)
{
    assert(ce);
    const struct map_curve *src = map_entity_curve_c(session_map(), id);
    if (!src) return false;

    editor_curve_clear(ce);
    ce->mode = editor_curve_edit;
    ce->entity_id = id;
    ce->draft = map_curve_clone(src);
    ce->last_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    editor_curve_reflatten(ce);
    editor_set_curve_edit_entity(id);
    return true;
}


// -----------------------------------------------------------------------------
// draw mode events
// -----------------------------------------------------------------------------

static void editor_curve_draw_pull(
        struct editor_curve_edit *ce, struct pos mp, struct pt raw_world, double ppc)
{
    if (ce->draft.catmull_rom) {
        if (editor_left_released()) {
            ce->draw.pulling = false;
            ce->draw.pull_moved = false;
        }
        return;
    }

    if (!ce->draw.pull_moved) {
        double dx = (double) (mp.x - ce->drag.start_px.x);
        double dy = (double) (mp.y - ce->drag.start_px.y);
        if (hypot(dx, dy) > 4.0) ce->draw.pull_moved = true;
    }

    size_t last = ce->draft.pts.len - 1;
    struct pt p = ce->draft.pts.v[last].pos;
    struct pt d = pt_sub(raw_world, p);

    if (ce->draw.pull_moved && pt_len(d) * ppc > 4.0) {
        ce->draw.c1 = pt_add(p, d);
        ce->draw.has_c1 = true;
        ce->draft.pts.v[last].smooth = true;
        if (last >= 1) {
            struct map_curve_seg *prev = &ce->draft.segs.v[last - 1];
            if (prev->kind != map_seg_cubic) {
                prev->kind = map_seg_cubic;
                prev->c1 = pt_lerp(ce->draft.pts.v[last - 1].pos, p, 1.0 / 3.0);
            }
            prev->c2 = pt_sub(p, d);
            editor_curve_reflatten(ce);
        }
    }

    if (editor_left_released()) {
        ce->draw.pulling = false;
        ce->draw.pull_moved = false;
    }
}

static bool editor_curve_draw_keys(
        struct editor_curve_edit *ce, bool *out_finished, bool *out_canceled)
{
    if (ui_overlay_active() || ui_focus_is_text_input()) return false;
    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;
        if (ev->c == ev_key_escape && ev->state == ev_state_down) {
            ev_consume_key(ev);
            *out_canceled = true;
            return true;
        }
        if (ev->c == ev_key_return && ev->state == ev_state_down) {
            ev_consume_key(ev);
            if (ce->draft.pts.len >= 2) *out_finished = true;
            return true;
        }
        if (ev->c == ev_key_backspace) {
            ev_consume_key(ev);
            if (ce->draft.pts.len <= 1) {
                *out_canceled = true;
                return true;
            }
            ce->draft.pts.len--;
            ce->draft.segs.len--;
            ce->draft.segs.v[ce->draft.segs.len - 1] =
                (struct map_curve_seg) { .kind = map_seg_line };
            ce->draw.has_c1 = false;
            ce->draw.pulling = false;
            editor_curve_reflatten(ce);
            return true;
        }
    }
    return false;
}

static void editor_curve_draw_click(
        struct editor_curve_edit *ce, bool *out_finished)
{
    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        if (ev->clicks >= 2) {
            if (ce->draft.pts.len >= 2) *out_finished = true;
            return;
        }

        if (ce->draw.close_hover && ce->draft.pts.len >= 2) {
            if (!map_curve_set_closed(&ce->draft, true)) return;
            if (ce->draw.has_c1) {
                size_t last = ce->draft.pts.len - 1;
                struct map_curve_seg *seg = &ce->draft.segs.v[last];
                seg->kind = map_seg_cubic;
                seg->c1 = ce->draw.c1;
                seg->c2 = (ce->draft.pts.v[0].smooth && ce->draft.segs.v[0].kind == map_seg_cubic)
                    ? pt_sub(pt_scale(ce->draft.pts.v[0].pos, 2.0), ce->draft.segs.v[0].c1)
                    : pt_lerp(ce->draft.pts.v[last].pos, ce->draft.pts.v[0].pos, 2.0 / 3.0);
                ce->draw.has_c1 = false;
            }
            editor_curve_reflatten(ce);
            *out_finished = true;
            return;
        }

        struct pt p = ce->draw.cursor_world;
        size_t prev_len = ce->draft.pts.len;
        if (prev_len == 0 || pt_dist2(p, ce->draft.pts.v[prev_len - 1].pos) > 1e-12) {
            map_curve_push(&ce->draft, p);
            if (ce->draw.has_c1 && prev_len >= 1) {
                struct map_curve_seg *seg = &ce->draft.segs.v[prev_len - 1];
                seg->kind = map_seg_cubic;
                seg->c1 = ce->draw.c1;
                seg->c2 = pt_lerp(ce->draft.pts.v[prev_len - 1].pos, p, 2.0 / 3.0);
            }
            ce->draw.has_c1 = false;
            editor_curve_reflatten(ce);
        }
        ce->draw.pulling = true;
        ce->draw.pull_moved = false;
        ce->drag.start_px = ev_mouse_pos();
        return;
    }
}

static void editor_curve_draw_event(
        struct editor_curve_edit *ce, const struct map *m, struct rect area,
        bool *out_finished, bool *out_canceled)
{
    if (editor_right_clicked()) {
        *out_canceled = true;
        return;
    }
    if (editor_curve_draw_keys(ce, out_finished, out_canceled)) return;

    struct pos mp = ev_mouse_pos();
    bool in_area = rect_contains(area, mp) && !chrome_point_occluded(mp);
    double ppc = editor_px_per_cell();
    struct pt raw_world = editor_screen_to_world(mp);

    if (!ce->draw.pulling && ce->draft.pts.len >= 2 && ppc > 0.0 &&
        pt_dist(raw_world, ce->draft.pts.v[0].pos) * ppc <= 10.0)
    {
        ce->draw.close_hover = true;
        ce->hover_snap = (struct editor_snap_pt) {
            .world = ce->draft.pts.v[0].pos, .snapped_vert = true,
        };
        ce->draw.cursor_world = ce->draft.pts.v[0].pos;
    }
    else {
        ce->draw.close_hover = false;
        ce->hover_snap = editor_snap_curve_pt(m, raw_world, map_id_nil, SIZE_MAX, ppc);
        ce->draw.cursor_world = ce->hover_snap.world;
    }

    if (ce->draw.pulling) {
        editor_curve_draw_pull(ce, mp, raw_world, ppc);
        return;
    }
    if (in_area && !ui_capture_any())
        editor_curve_draw_click(ce, out_finished);
}


// -----------------------------------------------------------------------------
// edit mode hit-testing & handle drags
// -----------------------------------------------------------------------------

static struct editor_curve_hit editor_curve_hit_handles(
        const struct editor_curve_edit *ce, struct pt mp_pt)
{
    struct editor_curve_hit best = {0};
    double best_d2 = 64.0; // 8px^2
    if (ce->draft.catmull_rom) return best;

    size_t seg_n = map_curve_seg_count(&ce->draft);
    for (size_t i = 0; i < seg_n; ++i) {
        const struct map_curve_seg *seg = &ce->draft.segs.v[i];
        if (seg->kind != map_seg_quad && seg->kind != map_seg_cubic) continue;

        double d1 = pt_dist2(mp_pt, session_world_to_screen_pt(seg->c1));
        if (d1 <= best_d2) {
            best_d2 = d1;
            best = (struct editor_curve_hit) {
                .kind = editor_curve_hit_handle,
                .seg_ix = (uint32_t) i, .handle_ix = 1, .world = seg->c1,
            };
        }
        if (seg->kind == map_seg_cubic) {
            double d2 = pt_dist2(mp_pt, session_world_to_screen_pt(seg->c2));
            if (d2 <= best_d2) {
                best_d2 = d2;
                best = (struct editor_curve_hit) {
                    .kind = editor_curve_hit_handle,
                    .seg_ix = (uint32_t) i, .handle_ix = 2, .world = seg->c2,
                };
            }
        }
    }
    return best;
}

static struct editor_curve_hit editor_curve_hit_verts(
        const struct editor_curve_edit *ce, struct pt mp_pt)
{
    struct editor_curve_hit best = {0};
    double best_d2 = 64.0;
    for (size_t i = 0; i < ce->draft.pts.len; ++i) {
        struct pt pos = ce->draft.pts.v[i].pos;
        double d2 = pt_dist2(mp_pt, session_world_to_screen_pt(pos));
        if (d2 <= best_d2) {
            best_d2 = d2;
            best = (struct editor_curve_hit) {
                .kind = editor_curve_hit_vert, .vert_ix = i, .world = pos,
            };
        }
    }
    return best;
}

static struct editor_curve_hit editor_curve_hit_fillets(
        const struct editor_curve_edit *ce, struct pt mp_pt, double ppc)
{
    struct editor_curve_hit best = {0};
    double best_d2 = 64.0;
    if (ce->draft.catmull_rom) return best;

    for (size_t i = 0; i < ce->draft.pts.len; ++i) {
        struct editor_curve_fillet fg = {0};
        if (!editor_curve_fillet_geom(&ce->draft, i, ppc, &fg)) continue;
        double d2 = pt_dist2(mp_pt, session_world_to_screen_pt(fg.ring));
        if (d2 <= best_d2) {
            best_d2 = d2;
            best = (struct editor_curve_hit) {
                .kind = editor_curve_hit_fillet, .vert_ix = i, .world = fg.ring,
            };
        }
    }
    return best;
}

static struct editor_curve_hit editor_curve_hit_mids(
        const struct editor_curve_edit *ce, struct pt mp_pt)
{
    struct editor_curve_hit best = {0};
    double best_d2 = 64.0;
    if (ce->draft.catmull_rom) return best;

    size_t seg_n = map_curve_seg_count(&ce->draft);
    for (size_t i = 0; i < seg_n; ++i) {
        double s = 0.0;
        struct map_curve_sample smp = {0};
        if (!map_curve_seg_to_arc(&ce->flat, (uint32_t) i, 0.5, &s) ||
            !map_curve_eval_arc(&ce->flat, s, &smp))
        {
            continue;
        }
        double d2 = pt_dist2(mp_pt, session_world_to_screen_pt(smp.pos));
        if (d2 <= best_d2) {
            best_d2 = d2;
            best = (struct editor_curve_hit) {
                .kind = editor_curve_hit_mid, .seg_ix = (uint32_t) i, .seg_t = 0.5,
                .world = smp.pos,
            };
        }
    }
    return best;
}

static struct editor_curve_hit editor_curve_hit_test(
        const struct editor_curve_edit *ce, struct pos mp, double ppc)
{
    struct pt mp_pt = make_pt((double) mp.x, (double) mp.y);

    struct editor_curve_hit h = editor_curve_hit_handles(ce, mp_pt);
    if (h.kind != editor_curve_hit_none) return h;

    h = editor_curve_hit_verts(ce, mp_pt);
    if (h.kind != editor_curve_hit_none) return h;

    h = editor_curve_hit_fillets(ce, mp_pt, ppc);
    if (h.kind != editor_curve_hit_none) return h;

    h = editor_curve_hit_mids(ce, mp_pt);
    if (h.kind != editor_curve_hit_none) return h;

    if (ppc > 0.0) {
        struct map_curve_sample smp = {0};
        double d2 = INFINITY;
        struct pt raw_world = editor_screen_to_world(mp);
        if (map_curve_closest(&ce->flat, raw_world, &smp, &d2) && sqrt(d2) * ppc <= 6.0) {
            return (struct editor_curve_hit) {
                .kind = editor_curve_hit_edge,
                .seg_ix = smp.seg_ix,
                .seg_t = smp.seg_t,
                .world = smp.pos,
            };
        }
    }
    return (struct editor_curve_hit) {0};
}

static double editor_curve_snap_bulge(
        const struct map *m,
        struct pt mid,
        struct pt n_left,
        double chord_len,
        struct pt raw_world,
        double ppc)
{
    double h = pt_dot(pt_sub(raw_world, mid), n_left);
    double b = locus_bound((2.0 * h) / chord_len, -4.0, 4.0);
    if (!editor_effective_snap()) return b;

    const double special[] = { 0.0, M_SQRT2 - 1.0, -(M_SQRT2 - 1.0), 1.0, -1.0 };
    double best_b = b;
    double best_px = 8.0;
    bool hit_special = false;
    for (size_t i = 0; i < array_len(special); ++i) {
        double h_sp = 0.5 * chord_len * special[i];
        double px = fabs(h - h_sp) * ppc;
        if (px <= best_px) {
            best_px = px;
            best_b = special[i];
            hit_special = true;
        }
    }
    if (hit_special) return best_b;

    struct pt snapped_w = map_grid_snap(&m->grid, raw_world);
    double h_snap = pt_dot(pt_sub(snapped_w, mid), n_left);
    double b_snap = locus_bound((2.0 * h_snap) / chord_len, -4.0, 4.0);
    return (fabs(b_snap) < 1e-4) ? 0.0 : b_snap;
}

static struct pt editor_curve_snap_handle(
        const struct map_curve *c, uint32_t seg_ix, uint8_t handle_ix, struct pt raw_world)
{
    size_t n = c->pts.len;
    size_t v_ix = (handle_ix == 1) ? seg_ix : ((seg_ix + 1) % n);
    struct pt anchor = c->pts.v[v_ix].pos;
    if (!editor_effective_snap()) return raw_world;

    struct pt d = pt_sub(raw_world, anchor);
    double len = pt_len(d);
    if (len <= 1e-9) return raw_world;
    struct pt dir = pt_scale(d, 1.0 / len);

    struct pt cands[12] = {0};
    size_t cand_n = 0;
    for (size_t k = 0; k < 8; ++k) {
        double a = (double) k * (M_PI * 0.25);
        cands[cand_n++] = make_pt(cos(a), sin(a));
    }

    if (c->closed || v_ix > 0) {
        struct pt t_in = pt_norm(pt_sub(anchor, c->pts.v[(v_ix + n - 1) % n].pos));
        if (!pt_is_nil(t_in)) {
            cands[cand_n++] = t_in;
            cands[cand_n++] = pt_scale(t_in, -1.0);
        }
    }
    if (c->closed || v_ix + 1 < n) {
        struct pt t_out = pt_norm(pt_sub(c->pts.v[(v_ix + 1) % n].pos, anchor));
        if (!pt_is_nil(t_out)) {
            cands[cand_n++] = t_out;
            cands[cand_n++] = pt_scale(t_out, -1.0);
        }
    }

    struct pt best_u = dir;
    double best_dot = -2.0;
    for (size_t i = 0; i < cand_n; ++i) {
        double dot = pt_dot(dir, cands[i]);
        if (dot > best_dot) {
            best_dot = dot;
            best_u = cands[i];
        }
    }
    return pt_madd(anchor, best_u, len);
}

static void editor_curve_apply_drag(
        struct editor_curve_edit *ce, const struct map *m, struct pt raw_world, double ppc)
{
    struct str label = str_lit("Edit Curve");
    ce->hover_snap = (struct editor_snap_pt) {0};

    switch (ce->active.kind)
    {
    case editor_curve_hit_vert: {
        struct editor_snap_pt sp = editor_snap_curve_pt(
                m, raw_world, ce->entity_id, ce->active.vert_ix, ppc);
        ce->hover_snap = sp;
        map_curve_move_vert(&ce->draft, ce->active.vert_ix, sp.world);
        label = str_lit("Move Vertex");
        break;
    }
    case editor_curve_hit_fillet: {
        struct editor_curve_fillet fg = {0};
        if (!editor_curve_fillet_geom(&ce->draft, ce->active.vert_ix, ppc, &fg))
            return;
        double proj = pt_dot(pt_sub(raw_world, ce->draft.pts.v[ce->active.vert_ix].pos), fg.bis);
        double r = (proj > 0.0 && fg.k > 1e-9) ? locus_bound(proj / fg.k, 0.0, fg.r_max) : 0.0;
        if (fabs(proj - fg.r_max * fg.k) * ppc <= 6.0) {
            r = fg.r_max;
        }
        else if (editor_effective_snap() && m->grid.snap.div > 0) {
            double step = 1.0 / (double) m->grid.snap.div;
            r = locus_bound(round(r / step) * step, 0.0, fg.r_max);
        }
        map_curve_set_fillet(&ce->draft, ce->active.vert_ix, r);
        label = str_lit("Fillet Corner");
        break;
    }
    case editor_curve_hit_mid: {
        size_t n = ce->draft.pts.len;
        struct pt p0 = ce->draft.pts.v[ce->active.seg_ix].pos;
        struct pt p1 = ce->draft.pts.v[(ce->active.seg_ix + 1) % n].pos;
        struct pt d = pt_sub(p1, p0);
        double len = pt_len(d);
        if (len <= 1e-9) return;
        struct pt n_left = pt_perp_left(pt_scale(d, 1.0 / len));
        double bulge = editor_curve_snap_bulge(
                m, pt_mid(p0, p1), n_left, len, raw_world, ppc);
        map_curve_set_bulge(&ce->draft, ce->active.seg_ix, bulge);
        label = str_lit("Bulge Segment");
        break;
    }
    case editor_curve_hit_edge: {
        map_curve_bend_cubic(&ce->draft, ce->active.seg_ix, ce->active.seg_t, raw_world);
        label = str_lit("Bend Curve");
        break;
    }
    case editor_curve_hit_handle: {
        struct pt pos = editor_curve_snap_handle(
                &ce->draft, ce->active.seg_ix, ce->active.handle_ix, raw_world);
        map_curve_move_handle(&ce->draft, ce->active.seg_ix, ce->active.handle_ix, pos, true);
        label = str_lit("Edit Handle");
        break;
    }
    default: { return; }
    }

    if (!session_set_entity_curve(ce->entity_id, &ce->draft, label, ce->drag.coalesce_key) ||
        !editor_curve_sync_entity(ce))
    {
        editor_curve_cancel_drag(ce);
        if (!map_entity_curve_c(session_map(), ce->entity_id))
            editor_curve_clear(ce);
        return;
    }
    editor_curve_reflatten(ce);
    editor_render_invalidate();
}

static bool editor_curve_edit_keys(
        struct editor_curve_edit *ce, bool *out_canceled)
{
    if (ui_overlay_active() || ui_focus_is_text_input()) return false;
    ev_foreach_key(ev) {
        if (ev->state != ev_state_down) continue;
        if (ev->c == ev_key_escape) {
            ev_consume_key(ev);
            if (ce->drag.active || ce->drag.pending) {
                editor_curve_cancel_drag(ce);
            }
            else {
                editor_curve_clear(ce);
                *out_canceled = true;
            }
            return true;
        }
        if ((ev->c == ev_key_delete || ev->c == ev_key_backspace) &&
            editor_curve_del_selected_vert(ce))
        {
            ev_consume_key(ev);
            return true;
        }
    }
    return false;
}

static void editor_curve_edit_dblclick(struct editor_curve_edit *ce)
{
    ce->drag.pending = false;
    switch (ce->hover.kind)
    {
    case editor_curve_hit_vert: {
        if (!map_curve_toggle_smooth(&ce->draft, ce->hover.vert_ix)) break;
        (void) editor_curve_commit(ce, str_lit("Toggle Smooth"), ce->hover, false);
        break;
    }
    case editor_curve_hit_mid: {
        map_curve_reset_seg(&ce->draft, ce->hover.seg_ix);
        struct editor_curve_hit next = {
            .kind = editor_curve_hit_edge, .seg_ix = ce->hover.seg_ix,
        };
        (void) editor_curve_commit(ce, str_lit("Straighten Segment"), next, false);
        break;
    }
    case editor_curve_hit_edge: {
        size_t new_v = 0;
        if (session_curve_insert_vert(
                ce->entity_id, ce->hover.seg_ix, ce->hover.seg_t, &new_v))
        {
            (void) editor_curve_sync_entity(ce);
            ce->active = (struct editor_curve_hit) {
                .kind = editor_curve_hit_vert, .vert_ix = new_v,
            };
            editor_render_invalidate();
        }
        break;
    }
    default: { break; }
    }
}

static void editor_curve_edit_click(struct editor_curve_edit *ce)
{
    if (ce->hover.kind == editor_curve_hit_none) return;

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        if (ev->clicks >= 2) {
            editor_curve_edit_dblclick(ce);
            return;
        }

        ce->drag.pending = true;
        ce->drag.start_px = ev_mouse_pos();
        ce->active = ce->hover;
        ce->last_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
        ce->drag.coalesce_key = editor_curve_next_coalesce_key(ce->entity_id);
        return;
    }
}

static void editor_curve_edit_event(
        struct editor_curve_edit *ce, const struct map *m, struct rect area,
        bool *out_canceled)
{
    hist_id cur_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    if ((ce->drag.active || ce->drag.pending) && cur_hist != ce->last_hist)
        editor_curve_cancel_drag(ce);

    if (!ce->drag.active && !ce->drag.pending && !editor_curve_sync_entity(ce)) {
        editor_curve_clear(ce);
        *out_canceled = true;
        return;
    }

    if (editor_right_clicked()) {
        if (ce->drag.active || ce->drag.pending) {
            editor_curve_cancel_drag(ce);
        }
        else {
            editor_curve_clear(ce);
            *out_canceled = true;
        }
        return;
    }

    if (editor_curve_edit_keys(ce, out_canceled)) return;

    struct pos mp = ev_mouse_pos();
    bool in_area = rect_contains(area, mp) && !chrome_point_occluded(mp);
    double ppc = editor_px_per_cell();

    if (ce->drag.pending || ce->drag.active) {
        if (ce->drag.pending) {
            double dx = (double) mp.x - (double) ce->drag.start_px.x;
            double dy = (double) mp.y - (double) ce->drag.start_px.y;
            if ((dx * dx + dy * dy) > 16.0) {
                ce->drag.pending = false;
                ce->drag.active = true;
            }
        }
        if (ce->drag.active) {
            editor_curve_apply_drag(ce, m, editor_screen_to_world(mp), ppc);
            if (ce->mode == editor_curve_idle) {
                *out_canceled = true;
                return;
            }
        }
        if (editor_left_released()) {
            if (ce->drag.active) {
                ce->drag.active = false;
                ce->hover_snap = (struct editor_snap_pt) {0};
                session_coalesce_break();
            }
            ce->drag.pending = false;
        }
        return;
    }

    ce->hover = in_area
        ? editor_curve_hit_test(ce, mp, ppc)
        : (struct editor_curve_hit) {0};
    if (in_area && !ui_capture_any())
        editor_curve_edit_click(ce);
}

void editor_curve_event(
        struct editor_curve_edit *ce, struct rect area,
        bool *out_finished, bool *out_canceled)
{
    assert(ce);
    if (out_finished) *out_finished = false;
    if (out_canceled) *out_canceled = false;
    if (ce->mode == editor_curve_idle) return;

    const struct map *m = session_map();
    if (!m) return;

    bool finished = false;
    bool canceled = false;
    if (ce->mode == editor_curve_draw)
        editor_curve_draw_event(ce, m, area, &finished, &canceled);
    else
        editor_curve_edit_event(ce, m, area, &canceled);

    if (out_finished) *out_finished = finished;
    if (out_canceled) *out_canceled = canceled;
}
