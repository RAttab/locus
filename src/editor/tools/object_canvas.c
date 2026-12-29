/* object_canvas.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// canvas events & render
// -----------------------------------------------------------------------------

static void object_tool_handle_keys(struct object_tool *ot)
{
    switch (ui_cmd_poll_scope(chrome_scope_editor_object))
    {
    case chrome_cmd_object_flip_h: {
        if (ot->var.active) break;
        ot->defaults.flip.x = !ot->defaults.flip.x;
        ot->next.flip.x = ot->defaults.flip.x;
        ui_button_set_checked(&ot->ui.flip.h, ot->defaults.flip.x);
        break;
    }
    case chrome_cmd_object_flip_v: {
        if (ot->var.active) break;
        ot->defaults.flip.y = !ot->defaults.flip.y;
        ot->next.flip.y = ot->defaults.flip.y;
        ui_button_set_checked(&ot->ui.flip.v, ot->defaults.flip.y);
        break;
    }
    case chrome_cmd_object_reroll: {
        if (!ot->var.active) break;
        object_tool_roll_next(ot, false);
        object_tool_sync(ot, 0);
        break;
    }
    default: { break; }
    }

    if (ui_focus_is_text_input() || ui_overlay_active()) return;
    ev_foreach_key(ev) {
        if (ev->state != ev_state_down || (ev->mods & ui_shortcut_mod_mask)) continue;
        if (ev->c == ev_key_escape) {
            ev_consume_key(ev);
            if (ot->drag.active) ot->drag.active = false;
            else chrome_workspace_set_tool(session_tool_select, false);
        }
    }
}

static void object_tool_handle_wheel(struct object_tool *ot)
{
    if (ot->var.active) return;

    ev_foreach_scroll(ev) {
        if (ev_mods_has(ev->mods, ev_mods_ctrl) || ev->dy == 0.0) continue;

        if (ev_mods_has(ev->mods, ev_mods_alt)) {
            ot->defaults.scale = locus_bound(ot->defaults.scale + ev->dy * 0.1, 0.1, 8.0);
            ot->next.scale = ot->defaults.scale;
            ui_slider_set(&ot->ui.scale, ot->defaults.scale);
        }
        else {
            double step = ev_mods_has(ev->mods, ev_mods_shift)
                ? (M_PI / 180.0) : editor_rot_snap_rad;
            ot->defaults.angle = fmod(ot->defaults.angle + ev->dy * step, 2.0 * M_PI);
            if (ot->defaults.angle < 0.0) ot->defaults.angle += 2.0 * M_PI;
            ot->next.angle = ot->defaults.angle;
            ui_slider_set(&ot->ui.angle, editor_rad_to_deg(ot->defaults.angle, true));
        }
        ev_consume_scroll(ev);
    }
}

static double object_tool_base_radius(const struct object_tool *ot)
{
    if (ot->prefab.valid && !ot->var.active)
        return 0.5 * fmax(fmax(ot->prefab.bundle.dim.w, ot->prefab.bundle.dim.h), 1.0);

    struct assets_db *db = session_assets_db();
    uint32_t w_px = ot->defaults.asset.w;
    uint32_t h_px = ot->defaults.asset.h;
    if (ot->next.asset != asset_id_nil && db) {
        struct assets_info info = {0};
        if (assets_db_info(db, ot->next.asset, &info)) {
            w_px = info.w;
            h_px = info.h;
        }
    }
    double nw = map_asset_natural_dim(w_px, map_object_fallback_dim);
    double nh = map_asset_natural_dim(h_px, map_object_fallback_dim);
    return 0.5 * fmax(fmax(nw, nh), 1.0);
}

static struct map_object object_tool_build_stamp_obj(
        const struct object_tool *ot, struct pt pos, double angle, double scale)
{
    struct map_object obj = map_object_clone(&ot->defaults);
    struct assets_db *db = session_assets_db();
    if (ot->next.asset != asset_id_nil && db) {
        struct assets_info info = {0};
        if (assets_db_info(db, ot->next.asset, &info) && info.kind == asset_kind_object)
            map_asset_ref_set(&obj.asset, info.uri, info.w, info.h);
    }
    obj.pos = pos;
    obj.angle = angle;
    obj.scale = scale;
    obj.flip.x = ot->next.flip.x;
    obj.flip.y = ot->next.flip.y;
    return obj;
}

static void object_tool_commit_stamp(struct object_tool *ot, map_id layer_id)
{
    if (ot->prefab.valid && !ot->var.active) {
        struct map_bundle_stamp_opts opts = {
            .pos = ot->drag.center_w,
            .angle = ot->drag.angle,
            .scale = ot->drag.scale,
            .flip = { ot->next.flip.x, ot->next.flip.y },
            .wrap_as_group = true,
            .fallback_layer_id = layer_id,
        };
        (void) session_stamp_prefab(&ot->prefab.bundle, opts);
        object_tool_roll_next(ot, true);
        return;
    }

    struct map_object obj = object_tool_build_stamp_obj(
            ot, ot->drag.center_w, ot->drag.angle, ot->drag.scale);
    map_id id = session_add_object(layer_id, &obj);
    map_object_free(&obj);
    if (id != map_id_nil) session_select_set(&id, 1);

    object_tool_roll_next(ot, true);
    object_tool_sync(ot, 0);
}

static void object_tool_drag_update(
        struct object_tool *ot, const struct map *m, struct pos mp)
{
    hist_id cur_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    const struct map_layer *lyr = map_active_layer((struct map *) m);
    if (cur_hist != ot->drag.hist || !lyr || lyr->locked || !lyr->visible) {
        ot->drag.active = false;
        return;
    }

    double dx = (double) mp.x - (double) ot->drag.start_px.x;
    double dy = (double) mp.y - (double) ot->drag.start_px.y;
    if ((dx * dx + dy * dy) > 100.0) {
        ot->drag.moved = true;
        struct pt d = pt_sub(editor_screen_to_world(mp), ot->drag.center_w);
        double dist = hypot(d.x, d.y);
        if (dist > 1e-6) {
            double ang = atan2(d.y, d.x);
            if (ang < 0.0) ang += 2.0 * M_PI;
            if (editor_effective_snap()) {
                ang = round(ang / editor_rot_snap_rad) * editor_rot_snap_rad;
                ang = fmod(ang, 2.0 * M_PI);
                if (ang < 0.0) ang += 2.0 * M_PI;
            }
            ot->drag.angle = ang;
        }
        double smin = ot->var.active
            ? locus_min(ot->var.vals.scale.min, ot->var.vals.scale.max) : 0.1;
        double smax = ot->var.active
            ? locus_max(ot->var.vals.scale.min, ot->var.vals.scale.max) : 8.0;
        ot->drag.scale = locus_bound(dist / object_tool_base_radius(ot), smin, smax);
    }
    else {
        ot->drag.moved = false;
        ot->drag.angle = ot->next.angle;
        ot->drag.scale = ot->next.scale;
    }

    if (editor_left_released()) {
        object_tool_commit_stamp(ot, lyr->id);
        ot->drag.active = false;
    }
}

static void object_tool_canvas_event(void *ctx, struct rect area)
{
    struct object_tool *ot = ctx;
    const struct map *m = session_map();
    if (ot->inspect.active || !m) return;

    object_tool_handle_keys(ot);

    struct pos mp = ev_mouse_pos();
    if (ot->drag.active) { object_tool_drag_update(ot, m, mp); return; }

    bool in_area = rect_contains(area, mp) && !chrome_point_occluded(mp) && !ui_capture_any();
    if (!in_area) { ot->has_hover = false; return; }

    struct pt wp = editor_screen_to_world(mp);
    ot->hover_pos = editor_effective_snap() ? map_grid_snap(&m->grid, wp) : wp;
    ot->has_hover = true;

    object_tool_handle_wheel(ot);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        const struct map_layer *lyr = map_active_layer((struct map *) m);
        if (!lyr || lyr->locked) { chrome_log(st_warn, "Active layer is locked"); return; }
        if (!lyr->visible) { chrome_log(st_warn, "Active layer is hidden"); return; }

        if (ot->var.active) {
            size_t set_len = 0;
            (void) session_stamp_set_ids(&set_len);
            if (!set_len) {
                chrome_log(st_warn, "Add an object to the palette first");
                return;
            }
        }
        else if (ot->prefab.id != asset_id_nil && !ot->prefab.valid) {
            chrome_log(st_warn, "Failed to load selected prefab");
            return;
        }

        ot->drag.active = true;
        ot->drag.moved = false;
        ot->drag.start_px = mp;
        ot->drag.center_w = ot->hover_pos;
        ot->drag.angle = ot->next.angle;
        ot->drag.scale = ot->next.scale;
        ot->drag.hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
        return;
    }
}

static void object_tool_canvas_render(void *ctx, render_layer base, struct rect area)
{
    struct object_tool *ot = ctx;
    const struct map *m = session_map();
    if (ot->inspect.active || (!ot->has_hover && !ot->drag.active) || !m) return;

    struct pt pos = ot->drag.active ? ot->drag.center_w : ot->hover_pos;
    double angle = ot->drag.active ? ot->drag.angle : ot->next.angle;
    double scale = ot->drag.active ? ot->drag.scale : ot->next.scale;

    render_clip_push(area);
    if (ot->prefab.valid && !ot->var.active) {
        struct map_bundle_stamp_opts opts = {
            .pos = pos,
            .angle = angle,
            .scale = scale,
            .flip = { ot->next.flip.x, ot->next.flip.y },
        };
        editor_draw_bundle_preview(base, &ot->prefab.bundle, opts);
    }
    else if (ot->var.active ? (ot->next.asset != asset_id_nil) : (ot->prefab.id == asset_id_nil)) {
        struct map_object ghost = object_tool_build_stamp_obj(ot, pos, angle, scale);
        editor_draw_object_preview(base, &ghost);
        map_object_free(&ghost);
    }
    render_clip_pop();
}

