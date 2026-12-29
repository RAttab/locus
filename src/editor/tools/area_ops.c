/* area_ops.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & coalesce keys
// -----------------------------------------------------------------------------

enum area_op_ckey : uint64_t
{
    area_op_ckey_fscale = hist_ckey(session_ckey_ns_area, 1),
    area_op_ckey_frot,
    area_op_ckey_ftint,
    area_op_ckey_fbscale,
    area_op_ckey_wscale,
    area_op_ckey_wtint,
    area_op_ckey_wltint,
    area_op_ckey_wlop,
    area_op_ckey_pscale,
    area_op_ckey_ptint,
    area_op_ckey_sdens,
    area_op_ckey_sspread,
    area_op_ckey_ssmin,
    area_op_ckey_ssmax,
    area_op_ckey_srmin,
    area_op_ckey_srmax,
    area_op_ckey_stint,
    area_op_ckey_sccolor,
    area_op_ckey_smargin,
    area_op_ckey_palw,
};


// -----------------------------------------------------------------------------
// sync
// -----------------------------------------------------------------------------

static void area_ops_sync_floor(
        struct area_tool *at, const struct map_area_op *op, bool unlocked)
{
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_asset = {0};
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_linked = {0};
    bool picking = session_pick_area_op_asset(op->id, &pick_asset, &pick_linked);
    const struct map_asset_ref *bref = picking ? &pick_linked : &op->floor.border.asset;

    editor_op_asset_slot_sync(&at->ui.floor.asset, "Floor", op->id, &op->floor.asset);
    ui_widget_disabled(&at->ui.floor.scale, !unlocked);
    ui_widget_disabled(&at->ui.floor.rot, !unlocked);
    ui_widget_disabled(&at->ui.floor.tint, !unlocked);
    ui_widget_disabled(&at->ui.floor.border.enabled, !unlocked);

    ui_slider_set(&at->ui.floor.scale, locus_bound(op->floor.scale, 0.1, 8.0));
    if (!ui_capture_is(&at->ui.floor.rot.w))
        ui_slider_set(&at->ui.floor.rot, editor_rad_to_deg(op->floor.rotation, true));
    if (!ui_color_is_open(&at->ui.floor.tint))
        ui_color_set(&at->ui.floor.tint, op->floor.tint);

    ui_checkbox_set_checked(&at->ui.floor.border.enabled, op->floor.border.enabled);
    bool has_border = !strbuf_empty(&bref->uri);
    ui_node_visible(&at->layout, at->nodes.floor.border.sec, has_border);
    if (has_border) {
        struct str bname = editor_resolve_asset_label(session_assets_db(), bref, nullptr);
        strbuf_set(ui_set(&at->ui.floor.border.name), bname);
    }

    bool show_bctrls = has_border && op->floor.border.enabled;
    ui_node_visible(&at->layout, at->nodes.floor.border.ctrls, show_bctrls);
    ui_widget_disabled(&at->ui.floor.border.scale, !unlocked || !show_bctrls);
    ui_widget_disabled(&at->ui.floor.border.flip, !unlocked || !show_bctrls);
    ui_slider_set(&at->ui.floor.border.scale, locus_bound(op->floor.border.scale, 0.1, 8.0));
    ui_button_set_checked(&at->ui.floor.border.flip, op->floor.border.flip);
}

static void area_ops_sync_wall(
        struct area_tool *at, const struct map_area_op *op, bool unlocked)
{
    editor_op_asset_slot_sync(&at->ui.wall.asset, "Wall", op->id, &op->wall.asset);
    ui_widget_disabled(&at->ui.wall.scale, !unlocked);
    ui_widget_disabled(&at->ui.wall.flip, !unlocked);
    ui_widget_disabled(&at->ui.wall.end_caps, !unlocked);
    ui_widget_disabled(&at->ui.wall.join, !unlocked);
    ui_widget_disabled(&at->ui.wall.height, !unlocked);
    ui_widget_disabled(&at->ui.wall.light.mode, !unlocked);
    ui_widget_disabled(&at->ui.wall.light.tint, !unlocked);
    ui_widget_disabled(&at->ui.wall.light.opacity, !unlocked);
    ui_widget_disabled(&at->ui.wall.tint, !unlocked);

    ui_slider_set(&at->ui.wall.scale, locus_bound(op->wall.scale, 0.1, 8.0));
    ui_button_set_checked(&at->ui.wall.flip, op->wall.flip);
    ui_checkbox_set_checked(&at->ui.wall.end_caps, op->wall.end_cap.enabled);
    (void) ui_dropdown_select(&at->ui.wall.join, (uint64_t) op->wall.join + 1U);
    (void) ui_dropdown_select(&at->ui.wall.height, (uint64_t) op->wall.light.height + 1U);
    (void) ui_dropdown_select(&at->ui.wall.light.mode, (uint64_t) op->wall.light.mode + 1U);
    if (!ui_color_is_open(&at->ui.wall.light.tint))
        ui_color_set(&at->ui.wall.light.tint, op->wall.light.tint);
    ui_slider_set(&at->ui.wall.light.opacity, locus_bound(op->wall.light.opacity, 0.0, 1.0));
    if (!ui_color_is_open(&at->ui.wall.tint))
        ui_color_set(&at->ui.wall.tint, op->wall.tint);
    ui_node_visible(&at->layout, at->nodes.wall.light_trans,
            op->wall.light.mode == map_wall_light_translucent);
}

static void area_ops_sync_path(
        struct area_tool *at, const struct map_area_op *op, bool unlocked)
{
    editor_op_asset_slot_sync(&at->ui.path.asset, "Path", op->id, &op->path.asset);
    ui_widget_disabled(&at->ui.path.scale, !unlocked);
    ui_widget_disabled(&at->ui.path.join, !unlocked);
    ui_widget_disabled(&at->ui.path.tint, !unlocked);
    ui_widget_disabled(&at->ui.path.flip, !unlocked);

    ui_slider_set(&at->ui.path.scale, locus_bound(op->path.scale, 0.1, 8.0));
    (void) ui_dropdown_select(&at->ui.path.join, (uint64_t) op->path.join + 1U);
    if (!ui_color_is_open(&at->ui.path.tint))
        ui_color_set(&at->ui.path.tint, op->path.tint);
    ui_button_set_checked(&at->ui.path.flip, op->path.flip);
}

static bool area_ops_scatter_has_colorable(const struct map_area_op *op)
{
    struct assets_db *db = session_assets_db();
    if (!db || !op || op->kind != map_area_op_scatter) return false;
    for (size_t i = 0; i < op->scatter.palette.len; ++i) {
        if (editor_ref_is_colorable(db, &op->scatter.palette.v[i].asset, nullptr))
            return true;
    }
    return false;
}

static void area_ops_sync_scatter(
        struct area_tool *at, const struct map_area_op *op, bool unlocked)
{
    bool picking = session_picking_area_op(op->id);
    editor_palette_ui_sync(
            &at->pal, &at->layout, at->nodes.scatter.palette,
            op->scatter.palette.v, op->scatter.palette.len,
            (struct editor_palette_sync_opts) {
                .owner_id = op->id,
                .enabled = unlocked,
                .picking = picking,
                .show_weights = true,
                .show_empty = true,
            });
    ui_button_set_checked(&at->ui.scatter.pal.edit,
            picking && session_pick_kind() == session_pick_scatter_palette);
    ui_widget_disabled(&at->ui.scatter.pal.edit, !unlocked);

    if (ui_focus_element() == &at->ui.scatter.seed.w && !at->foc.seed_op)
        at->foc.seed_op = op->id;
    else if (ui_focus_element() != &at->ui.scatter.seed.w)
        (void) ui_input_syncf(&at->ui.scatter.seed, "%llu", (unsigned long long) op->scatter.seed);

    ui_widget_disabled(&at->ui.scatter.seed, !unlocked);
    ui_widget_disabled(&at->ui.scatter.reroll, !unlocked);
    ui_widget_disabled(&at->ui.scatter.density, !unlocked);
    ui_widget_disabled(&at->ui.scatter.spread, !unlocked);
    ui_widget_disabled(&at->ui.scatter.margin, !unlocked);
    ui_widget_disabled(&at->ui.scatter.contain, !unlocked);

    ui_slider_set(&at->ui.scatter.density,
            locus_bound(op->scatter.density, map_area_scatter_min_density, map_area_scatter_max_density));
    ui_slider_set(&at->ui.scatter.spread, locus_bound(op->scatter.spread, 0.0, 1.0));
    editor_scatter_ui_sync(
            &at->ui.scatter.params, &at->layout,
            (struct editor_scatter_vals) {
                .scale = { op->scatter.scale.min, op->scatter.scale.max },
                .rot = { op->scatter.rot.min, op->scatter.rot.max },
                .flip = { op->scatter.flip.h, op->scatter.flip.v },
                .tint = op->scatter.tint,
                .custom_color = op->scatter.custom_color,
            },
            unlocked, area_ops_scatter_has_colorable(op));
    ui_slider_set(&at->ui.scatter.margin, locus_bound(op->scatter.margin, -2.0, 2.0));
    ui_checkbox_set_checked(&at->ui.scatter.contain, op->scatter.contain);
}

static void area_ops_sync(
        struct area_tool *at,
        const struct map *m,
        const struct map_area *area,
        const struct map_area_geom *geom)
{
    const struct map_area_op *op = (m && area && at->active.op)
        ? map_area_op_get_c(m, at->active.op, nullptr) : nullptr;
    if (!op) {
        ui_node_visible(&at->layout, at->nodes.op.header, false);
        ui_node_visible(&at->layout, at->nodes.floor.root, false);
        ui_node_visible(&at->layout, at->nodes.wall.root, false);
        ui_node_visible(&at->layout, at->nodes.path, false);
        ui_node_visible(&at->layout, at->nodes.scatter.root, false);
        editor_palette_ui_clear(&at->pal, &at->layout, at->nodes.scatter.palette);
        if (at->foc.seed_op) {
            ui_widget_deactivate(&at->ui.scatter.seed.w);
            at->foc.seed_op = map_id_nil;
        }
        return;
    }

    if (at->foc.seed_op && at->foc.seed_op != op->id) {
        ui_widget_deactivate(&at->ui.scatter.seed.w);
        at->foc.seed_op = map_id_nil;
    }

    bool unlocked = editor_entity_unlocked(m, op->id);
    const struct map_level *lvl = map_active_level_c(m);

    ui_node_visible(&at->layout, at->nodes.op.header, true);
    at->ui.op_hdr.title.icon.id = area_op_kind_icon(op->kind);
    strbuf_setf(ui_set(&at->ui.op_hdr.title), "%s Settings", area_op_kind_label(op->kind));
    editor_populate_layer_dropdown(&at->ui.op_hdr.layer, lvl, false, true);
    (void) ui_dropdown_select(&at->ui.op_hdr.layer, op->layer_id);
    ui_widget_disabled(&at->ui.op_hdr.layer, !unlocked);

    size_t tot = 0;
    size_t inc = area_op_target_counts(geom, op, &tot);
    strbuf_setf(ui_set(&at->ui.op_hdr.target.pick), "Pick (%zu/%zu)", inc, tot);
    bool picking = chrome_workspace_area_pick();
    ui_button_set_checked(&at->ui.op_hdr.target.all,
            op->target.mode == map_area_target_all && !picking);
    ui_button_set_checked(&at->ui.op_hdr.target.pick,
            picking || op->target.mode == map_area_target_pick);
    ui_widget_disabled(&at->ui.op_hdr.target.all, !unlocked);
    ui_widget_disabled(&at->ui.op_hdr.target.pick, !unlocked);

    bool can_bake = (op->kind == map_area_op_wall ||
                     op->kind == map_area_op_path ||
                     op->kind == map_area_op_scatter);
    bool bake_enabled = unlocked &&
        (op->kind != map_area_op_scatter || op->scatter.palette.len > 0);
    ui_node_visible(&at->layout, at->nodes.op.bake, can_bake);
    ui_widget_disabled(&at->ui.op_hdr.bake, !bake_enabled);

    ui_node_visible(&at->layout, at->nodes.floor.root,   op->kind == map_area_op_floor);
    ui_node_visible(&at->layout, at->nodes.wall.root,    op->kind == map_area_op_wall);
    ui_node_visible(&at->layout, at->nodes.path,         op->kind == map_area_op_path);
    ui_node_visible(&at->layout, at->nodes.scatter.root, op->kind == map_area_op_scatter);

    if (op->kind != map_area_op_scatter)
        editor_palette_ui_clear(&at->pal, &at->layout, at->nodes.scatter.palette);

    switch (op->kind)
    {
    case map_area_op_floor:   { area_ops_sync_floor(at, op, unlocked); break; }
    case map_area_op_wall:    { area_ops_sync_wall(at, op, unlocked); break; }
    case map_area_op_path:    { area_ops_sync_path(at, op, unlocked); break; }
    case map_area_op_scatter: { area_ops_sync_scatter(at, op, unlocked); break; }
    default:                  { break; }
    }
}


// -----------------------------------------------------------------------------
// events
// -----------------------------------------------------------------------------

static void area_ops_floor_event(
        struct area_tool *at, const struct map_area_op *op, struct map_area_op *next)
{
    editor_op_asset_slot_event(&at->ui.floor.asset, asset_kind_floor, op->id);

    enum ui_slider_ev sev = ui_slider_poll(&at->ui.floor.scale);
    if (sev & ui_slider_ev_changed) {
        next->floor.scale = ui_slider_value(&at->ui.floor.scale);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Floor Scale"), area_op_ckey_fscale);
    }
    if (sev & ui_slider_ev_done) session_coalesce_break();

    enum ui_slider_ev rev = ui_slider_poll(&at->ui.floor.rot);
    if (rev & ui_slider_ev_changed) {
        next->floor.rotation = editor_deg_to_rad(ui_slider_value(&at->ui.floor.rot));
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Floor Rotation"), area_op_ckey_frot);
    }
    if (rev & ui_slider_ev_done) session_coalesce_break();

    enum ui_color_ev cev = ui_color_poll(&at->ui.floor.tint);
    if (cev & ui_color_ev_changed) {
        next->floor.tint = ui_color_value(&at->ui.floor.tint);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Floor Tint"), area_op_ckey_ftint);
    }
    if (cev & ui_color_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&at->ui.floor.border.enabled)) {
        next->floor.border.enabled = ui_checkbox_checked(&at->ui.floor.border.enabled);
        (void) session_set_area_op_props(op->id, next, str_lit("Toggle Floor Border"), 0);
        area_tool_sync(at, 0);
    }

    enum ui_slider_ev bsev = ui_slider_poll(&at->ui.floor.border.scale);
    if (bsev & ui_slider_ev_changed) {
        next->floor.border.scale = ui_slider_value(&at->ui.floor.border.scale);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Border Scale"), area_op_ckey_fbscale);
    }
    if (bsev & ui_slider_ev_done) session_coalesce_break();

    if (ui_button_event(&at->ui.floor.border.flip)) {
        next->floor.border.flip = ui_button_checked(&at->ui.floor.border.flip);
        (void) session_set_area_op_props(op->id, next, str_lit("Flip Floor Border"), 0);
    }
}

static void area_ops_wall_event(
        struct area_tool *at, const struct map_area_op *op, struct map_area_op *next)
{
    editor_op_asset_slot_event(&at->ui.wall.asset, asset_kind_wall, op->id);

    enum ui_slider_ev sev = ui_slider_poll(&at->ui.wall.scale);
    if (sev & ui_slider_ev_changed) {
        next->wall.scale = ui_slider_value(&at->ui.wall.scale);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Wall Scale"), area_op_ckey_wscale);
    }
    if (sev & ui_slider_ev_done) session_coalesce_break();

    if (ui_button_event(&at->ui.wall.flip)) {
        next->wall.flip = ui_button_checked(&at->ui.wall.flip);
        (void) session_set_area_op_props(op->id, next, str_lit("Flip Area Wall"), 0);
    }
    if (ui_checkbox_event(&at->ui.wall.end_caps)) {
        next->wall.end_cap.enabled = ui_checkbox_checked(&at->ui.wall.end_caps);
        (void) session_set_area_op_props(op->id, next, str_lit("Toggle End Caps"), 0);
    }
    if (ui_dropdown_event(&at->ui.wall.join)) {
        next->wall.join = (enum path_join) (ui_dropdown_selected(&at->ui.wall.join) - 1U);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Wall Join"), 0);
    }
    if (ui_dropdown_event(&at->ui.wall.height)) {
        next->wall.light.height = (enum map_wall_height) (ui_dropdown_selected(&at->ui.wall.height) - 1U);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Wall Height"), 0);
    }
    if (ui_dropdown_event(&at->ui.wall.light.mode)) {
        next->wall.light.mode = (enum map_wall_light) (ui_dropdown_selected(&at->ui.wall.light.mode) - 1U);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Wall Light"), 0);
        area_tool_sync(at, 0);
    }

    enum ui_color_ev lcev = ui_color_poll(&at->ui.wall.light.tint);
    if (lcev & ui_color_ev_changed) {
        next->wall.light.tint = ui_color_value(&at->ui.wall.light.tint);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Wall Light Tint"), area_op_ckey_wltint);
    }
    if (lcev & ui_color_ev_done) session_coalesce_break();

    enum ui_slider_ev loev = ui_slider_poll(&at->ui.wall.light.opacity);
    if (loev & ui_slider_ev_changed) {
        next->wall.light.opacity = ui_slider_value(&at->ui.wall.light.opacity);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Wall Opacity"), area_op_ckey_wlop);
    }
    if (loev & ui_slider_ev_done) session_coalesce_break();

    enum ui_color_ev cev = ui_color_poll(&at->ui.wall.tint);
    if (cev & ui_color_ev_changed) {
        next->wall.tint = ui_color_value(&at->ui.wall.tint);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Wall Tint"), area_op_ckey_wtint);
    }
    if (cev & ui_color_ev_done) session_coalesce_break();
}

static void area_ops_path_event(
        struct area_tool *at, const struct map_area_op *op, struct map_area_op *next)
{
    editor_op_asset_slot_event(&at->ui.path.asset, asset_kind_path, op->id);

    enum ui_slider_ev sev = ui_slider_poll(&at->ui.path.scale);
    if (sev & ui_slider_ev_changed) {
        next->path.scale = ui_slider_value(&at->ui.path.scale);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Path Scale"), area_op_ckey_pscale);
    }
    if (sev & ui_slider_ev_done) session_coalesce_break();

    if (ui_dropdown_event(&at->ui.path.join)) {
        next->path.join = (enum path_join) (ui_dropdown_selected(&at->ui.path.join) - 1U);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Path Join"), 0);
    }

    enum ui_color_ev cev = ui_color_poll(&at->ui.path.tint);
    if (cev & ui_color_ev_changed) {
        next->path.tint = ui_color_value(&at->ui.path.tint);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Path Tint"), area_op_ckey_ptint);
    }
    if (cev & ui_color_ev_done) session_coalesce_break();

    if (ui_button_event(&at->ui.path.flip)) {
        next->path.flip = ui_button_checked(&at->ui.path.flip);
        (void) session_set_area_op_props(op->id, next, str_lit("Flip Area Path"), 0);
    }
}

static void area_ops_scatter_params_event(
        struct area_tool *at, const struct map_area_op *op, struct map_area_op *next)
{
    struct editor_scatter_vals sv = {
        .scale = { next->scatter.scale.min, next->scatter.scale.max },
        .rot = { next->scatter.rot.min, next->scatter.rot.max },
        .flip = { next->scatter.flip.h, next->scatter.flip.v },
        .tint = next->scatter.tint,
        .custom_color = next->scatter.custom_color,
    };
    struct editor_scatter_ev sev = editor_scatter_ui_event(&at->ui.scatter.params, &sv);
    if (sev.changed) {
        next->scatter.scale.min = sv.scale.min;
        next->scatter.scale.max = sv.scale.max;
        next->scatter.rot.min = sv.rot.min;
        next->scatter.rot.max = sv.rot.max;
        next->scatter.flip.h = sv.flip.h;
        next->scatter.flip.v = sv.flip.v;
        next->scatter.tint = sv.tint;
        next->scatter.custom_color = sv.custom_color;

        static const struct { uint64_t ckey; const char *lbl; } meta[] = {
            [editor_scatter_field_scale_min]    = { area_op_ckey_ssmin,   "Edit Scatter Scale"        },
            [editor_scatter_field_scale_max]    = { area_op_ckey_ssmax,   "Edit Scatter Scale"        },
            [editor_scatter_field_rot_min]      = { area_op_ckey_srmin,   "Edit Scatter Rotation"     },
            [editor_scatter_field_rot_max]      = { area_op_ckey_srmax,   "Edit Scatter Rotation"     },
            [editor_scatter_field_flip_h]       = { 0,                    "Toggle Scatter Flip H"     },
            [editor_scatter_field_flip_v]       = { 0,                    "Toggle Scatter Flip V"     },
            [editor_scatter_field_tint]         = { area_op_ckey_stint,   "Edit Scatter Tint"         },
            [editor_scatter_field_custom_color] = { area_op_ckey_sccolor, "Edit Scatter Custom Color" },
        };
        if (sev.field > editor_scatter_field_none && sev.field < array_len(meta)) {
            (void) session_set_area_op_props(
                    op->id, next, make_str_cstr(meta[sev.field].lbl), meta[sev.field].ckey);
        }
    }
    if (sev.done) session_coalesce_break();
}

static void area_ops_scatter_event(
        struct area_tool *at, const struct map_area_op *op, struct map_area_op *next)
{
    if (ui_button_event(&at->ui.scatter.pal.edit)) {
        if (session_picking_area_op(op->id)) session_pick_cancel();
        else (void) chrome_workspace_begin_scatter_palette_pick(op->id);
        return;
    }

    struct editor_palette_ev pev = editor_palette_ui_event(&at->pal);
    if (pev.weight.changed && pev.weight.ix < next->scatter.palette.len) {
        next->scatter.palette.v[pev.weight.ix].weight = pev.weight.val;
        (void) session_set_area_op_props(
                op->id, next, str_lit("Edit Scatter Weight"), area_op_ckey_palw);
    }
    if (pev.weight.done) session_coalesce_break();
    if (pev.remove_ix < next->scatter.palette.len) {
        map_asset_ref_free(&next->scatter.palette.v[pev.remove_ix].asset);
        arr_erase(&next->scatter.palette, pev.remove_ix);
        (void) session_set_area_op_props(op->id, next, str_lit("Remove Scatter Asset"), 0);
        return;
    }

    enum ui_input_ev seed_ev = ui_input_poll(&at->ui.scatter.seed);
    if (seed_ev & (ui_input_ev_submitted | ui_input_ev_blurred)) {
        uint64_t val = 0;
        if (ui_input_get_u64(&at->ui.scatter.seed, &val)) {
            uint64_t next_seed = val ? val : 1ULL;
            next->scatter.seed = next_seed;
            (void) session_set_area_op_props(op->id, next, str_lit("Edit Scatter Seed"), 0);
            ui_input_setf(&at->ui.scatter.seed, "%llu", (unsigned long long) next_seed);
        }
        else {
            ui_input_setf(&at->ui.scatter.seed, "%llu", (unsigned long long) op->scatter.seed);
        }
        at->foc.seed_op = map_id_nil;
    }
    else if (seed_ev & ui_input_ev_cancelled) {
        ui_input_setf(&at->ui.scatter.seed, "%llu", (unsigned long long) op->scatter.seed);
        at->foc.seed_op = map_id_nil;
    }

    if (ui_button_event(&at->ui.scatter.reroll)) {
        struct rng r = make_rng(op->scatter.seed);
        uint64_t ns = rng_step(&r);
        next->scatter.seed = ns ? ns : 1ULL;
        (void) session_set_area_op_props(op->id, next, str_lit("Reroll Scatter Seed"), 0);
    }

    struct
    {
        struct ui_slider *sl;
        double *dst;
        uint64_t ckey;
        struct str lbl;
    } sliders[] = {
        { &at->ui.scatter.density, &next->scatter.density, area_op_ckey_sdens,   str_lit("Edit Scatter Density") },
        { &at->ui.scatter.spread,  &next->scatter.spread,  area_op_ckey_sspread, str_lit("Edit Scatter Spread")  },
        { &at->ui.scatter.margin,  &next->scatter.margin,  area_op_ckey_smargin, str_lit("Edit Scatter Margin")  },
    };
    for (size_t i = 0; i < array_len(sliders); ++i) {
        enum ui_slider_ev ev = ui_slider_poll(sliders[i].sl);
        if (ev & ui_slider_ev_changed) {
            *sliders[i].dst = ui_slider_value(sliders[i].sl);
            (void) session_set_area_op_props(op->id, next, sliders[i].lbl, sliders[i].ckey);
        }
        if (ev & ui_slider_ev_done) session_coalesce_break();
    }

    area_ops_scatter_params_event(at, op, next);

    if (ui_checkbox_event(&at->ui.scatter.contain)) {
        next->scatter.contain = ui_checkbox_checked(&at->ui.scatter.contain);
        (void) session_set_area_op_props(op->id, next, str_lit("Toggle Scatter Keep Inside"), 0);
    }
}

static void area_ops_panel_event(struct area_tool *at, const struct map *m)
{
    const struct map_area_op *op = (m && at->active.op)
        ? map_area_op_get_c(m, at->active.op, nullptr) : nullptr;
    if (!op || !editor_entity_unlocked(m, op->id)) return;

    if (ui_dropdown_event(&at->ui.op_hdr.layer)) {
        map_id lid = (map_id) ui_dropdown_selected(&at->ui.op_hdr.layer);
        if (lid && editor_layer_unlocked_visible(m, lid, false))
            (void) session_set_entities_layer(&op->id, 1, lid);
        return;
    }

    if (ui_button_event(&at->ui.op_hdr.target.all)) {
        chrome_workspace_set_area_pick(false);
        if (op->target.mode != map_area_target_all)
            (void) session_set_area_op_target(op->id, map_area_target_all, nullptr, 0, str_lit("Target All Rings"));
        area_tool_sync(at, 0);
        return;
    }

    if (ui_button_event(&at->ui.op_hdr.target.pick)) {
        chrome_workspace_set_area_pick(!chrome_workspace_area_pick());
        area_tool_sync(at, 0);
        return;
    }

    if (ui_button_event(&at->ui.op_hdr.bake)) {
        chrome_workspace_set_area_pick(false);
        if (session_picking_area_op(op->id)) session_pick_cancel();
        enum map_area_op_kind kind = op->kind;
        locus_cleanup(arr_cleanup) map_id_arr baked = {0};
        if (session_detach_area_op(op->id, &baked) && baked.len) {
            session_select_set(baked.v, baked.len);
            if (kind == map_area_op_scatter)
                chrome_log(st_info, "Baked scatter into object group");
            else
                chrome_log(st_info, "Baked %s extrusion", area_op_kind_label(kind));
        }
        return;
    }

    locus_cleanup(map_area_op_free) struct map_area_op next = map_area_op_clone(op);
    switch (op->kind)
    {
    case map_area_op_floor:   { area_ops_floor_event(at, op, &next); break; }
    case map_area_op_wall:    { area_ops_wall_event(at, op, &next); break; }
    case map_area_op_path:    { area_ops_path_event(at, op, &next); break; }
    case map_area_op_scatter: { area_ops_scatter_event(at, op, &next); break; }
    default:                  { break; }
    }
}
