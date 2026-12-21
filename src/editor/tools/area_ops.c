/* area_ops.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & coalesce keys
// -----------------------------------------------------------------------------

constexpr uint64_t area_op_ckey_fscale  = 0x41524501ULL;
constexpr uint64_t area_op_ckey_frot    = 0x41524502ULL;
constexpr uint64_t area_op_ckey_ftint   = 0x41524503ULL;
constexpr uint64_t area_op_ckey_fbscale = 0x41524504ULL;
constexpr uint64_t area_op_ckey_wscale  = 0x41524505ULL;
constexpr uint64_t area_op_ckey_wtint   = 0x41524506ULL;
constexpr uint64_t area_op_ckey_wltint  = 0x41524507ULL;
constexpr uint64_t area_op_ckey_wlop    = 0x41524508ULL;
constexpr uint64_t area_op_ckey_pscale  = 0x41524509ULL;
constexpr uint64_t area_op_ckey_ptint   = 0x4152450AULL;
constexpr uint64_t area_op_ckey_sdens   = 0x4152450BULL;
constexpr uint64_t area_op_ckey_sspread = 0x4152450CULL;
constexpr uint64_t area_op_ckey_ssmin   = 0x4152450DULL;
constexpr uint64_t area_op_ckey_ssmax   = 0x4152450EULL;
constexpr uint64_t area_op_ckey_srmin   = 0x4152450FULL;
constexpr uint64_t area_op_ckey_srmax   = 0x41524510ULL;
constexpr uint64_t area_op_ckey_stint   = 0x41524511ULL;
constexpr uint64_t area_op_ckey_smargin = 0x41524512ULL;
constexpr uint64_t area_op_ckey_palw    = 0x41524513ULL;


// -----------------------------------------------------------------------------
// helpers & scatter palette dynamic strip
// -----------------------------------------------------------------------------

static double area_rad_to_deg(double rad)
{
    double deg = fmod(rad * (180.0 / M_PI), 360.0);
    if (deg < 0.0) deg += 360.0;
    if (deg >= 360.0 && rad < 2.0 * M_PI - 1e-9) deg = 0.0;
    return locus_bound(deg, 0.0, 360.0);
}

static double area_deg_to_rad(double deg)
{
    return locus_bound(deg, 0.0, 360.0) * (M_PI / 180.0);
}

static void area_free_pal_rows(area_pal_row_arr *rows)
{
    for (size_t i = 0; i < rows->len; ++i) {
        struct area_pal_row *r = rows->v[i];
        ui_label_free(&r->name);
        ui_slider_free(&r->weight);
        ui_button_free(&r->del);
        mem_free(r);
    }
    arr_free(rows);
}

static void area_ops_clear_palette(struct area_tool *at)
{
    if (at->nodes.scatter_palette != ui_node_nil) {
        ui_layout_rebuild(&at->layout, at->nodes.scatter_palette) {}
    }
    area_free_pal_rows(&at->pal_rows);
    strbuf_clear(&at->pal_sig);
}

static struct str area_ops_asset_name(struct assets_db *db, const struct map_asset_ref *ref)
{
    if (!ref || strbuf_empty(&ref->uri)) return str_lit("Asset");
    struct str uri = strbuf_str(&ref->uri);
    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(uri);
    struct assets_info info = {0};
    if (db && aid && assets_db_info(db, aid, &info) && info.name.len)
        return info.name;
    return editor_uri_basename(uri);
}

static void area_ops_sync_palette(
        struct area_tool *at, const struct map_area_op *op, bool unlocked)
{
    if (!op || op->kind != map_area_op_scatter) {
        area_ops_clear_palette(at);
        return;
    }

    if (!op->scatter.palette.len) {
        if (!str_eq(strbuf_str(&at->pal_sig), str_lit("empty"))) {
            area_pal_row_arr old = at->pal_rows;
            at->pal_rows = (area_pal_row_arr) {0};
            ui_layout_rebuild(&at->layout, at->nodes.scatter_palette) {
                ui_item(&at->ui.scatter.pal_empty, .w = ui_grow(1));
            }
            area_free_pal_rows(&old);
            strbuf_set_cstr(&at->pal_sig, "empty");
        }
        return;
    }

    bool picking = session_picking_area_op(op->id);
    locus_cleanup(strbuf_free) struct strbuf sig = {0};
    strbuf_fmt(&sig, "op=%llx:u=%d:p=%d", (unsigned long long) op->id, (int) unlocked, (int) picking);
    for (size_t i = 0; i < op->scatter.palette.len; ++i) {
        strbuf_fmt(&sig, "|%.*s", str_fmt(strbuf_str(&op->scatter.palette.v[i].asset.uri)));
    }

    if (str_eq(strbuf_str(&sig), strbuf_str(&at->pal_sig))) {
        for (size_t i = 0; i < at->pal_rows.len && i < op->scatter.palette.len; ++i) {
            if (!ui_capture_is(&at->pal_rows.v[i]->weight.w)) {
                ui_slider_set(&at->pal_rows.v[i]->weight,
                        locus_bound(op->scatter.palette.v[i].weight, 0.0, 10.0));
            }
        }
        return;
    }

    struct assets_db *db = session_assets_db();
    area_pal_row_arr old = at->pal_rows;
    at->pal_rows = (area_pal_row_arr) {0};
    arr_reserve(&at->pal_rows, op->scatter.palette.len);

    ui_layout_rebuild(&at->layout, at->nodes.scatter_palette) {
        for (size_t i = 0; i < op->scatter.palette.len; ++i) {
            const struct map_scatter_entry *se = &op->scatter.palette.v[i];
            struct area_pal_row *r = mem_alloc_t(r);
            r->ix = i;
            snprintf(r->id_weight, sizeof(r->id_weight), "pal_weight_%zu", i);
            snprintf(r->id_del, sizeof(r->id_del), "pal_del_%zu", i);

            r->name = ui_label(
                    .str = area_ui_str_copy(area_ops_asset_name(db, &se->asset)),
                    .icon = icon_stamp,
                    .variant = ui_label_small);
            r->weight = ui_slider(
                    .value = locus_bound(se->weight, 0.0, 10.0),
                    .min = 0.0, .max = 10.0, .step = 0.1, .precision = 1,
                    .id = r->id_weight, .tooltip = "Relative scatter weight");
            r->del = ui_button(
                    .icon = icon_close, .variant = ui_btn_ghost,
                    .id = r->id_del, .tooltip = "Remove from palette");

            ui_widget_disabled(&r->weight, !unlocked || picking);
            ui_widget_disabled(&r->del, !unlocked || picking);
            arr_push(&at->pal_rows, r);

            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&r->name, .w = ui_grow(1));
                ui_item(&r->weight, .w = ui_px(56));
                ui_item(&r->del);
            }
        }
    }
    area_free_pal_rows(&old);
    strbuf_set(&at->pal_sig, strbuf_str(&sig));
}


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

    editor_op_asset_slot_sync(
            &at->ui.floor.asset, "Floor", op->id, &op->floor.asset, nullptr);
    ui_widget_disabled(&at->ui.floor.scale, !unlocked);
    ui_widget_disabled(&at->ui.floor.rot, !unlocked);
    ui_widget_disabled(&at->ui.floor.tint, !unlocked);
    ui_widget_disabled(&at->ui.floor.border, !unlocked);

    ui_slider_set(&at->ui.floor.scale, locus_bound(op->floor.scale, 0.1, 8.0));
    if (!ui_capture_is(&at->ui.floor.rot.w))
        ui_slider_set(&at->ui.floor.rot, area_rad_to_deg(op->floor.rotation));
    if (!ui_color_is_open(&at->ui.floor.tint))
        ui_color_set(&at->ui.floor.tint, op->floor.tint);

    ui_checkbox_set_checked(&at->ui.floor.border, op->floor.border.enabled);
    bool has_border = !strbuf_empty(&bref->uri);
    if (has_border) {
        struct str bname = area_ops_asset_name(session_assets_db(), bref);
        strbuf_set(ui_set(&at->ui.floor.border_name), bname);
        at->ui.floor.border_name.s = &ui_st.label.small;
    }
    else {
        strbuf_set_cstr(ui_set(&at->ui.floor.border_name), "No linked border");
        at->ui.floor.border_name.s = &ui_st.label.muted;
    }

    bool show_bctrls = has_border && op->floor.border.enabled;
    ui_node_visible(&at->layout, at->nodes.floor_border_ctrls, show_bctrls);
    ui_widget_disabled(&at->ui.floor.border_scale, !unlocked || !show_bctrls);
    ui_widget_disabled(&at->ui.floor.border_flip, !unlocked || !show_bctrls);
    ui_slider_set(&at->ui.floor.border_scale, locus_bound(op->floor.border.scale, 0.1, 8.0));
    ui_button_set_checked(&at->ui.floor.border_flip, op->floor.border.flip);
}

static void area_ops_sync_wall(
        struct area_tool *at, const struct map_area_op *op, bool unlocked)
{
    editor_op_asset_slot_sync(
            &at->ui.wall.asset, "Wall", op->id, &op->wall.asset, nullptr);
    ui_widget_disabled(&at->ui.wall.scale, !unlocked);
    ui_widget_disabled(&at->ui.wall.flip, !unlocked);
    ui_widget_disabled(&at->ui.wall.end_caps, !unlocked);
    ui_widget_disabled(&at->ui.wall.join, !unlocked);
    ui_widget_disabled(&at->ui.wall.height, !unlocked);
    ui_widget_disabled(&at->ui.wall.light, !unlocked);
    ui_widget_disabled(&at->ui.wall.light_tint, !unlocked);
    ui_widget_disabled(&at->ui.wall.light_opacity, !unlocked);
    ui_widget_disabled(&at->ui.wall.tint, !unlocked);

    ui_slider_set(&at->ui.wall.scale, locus_bound(op->wall.scale, 0.1, 8.0));
    ui_checkbox_set_checked(&at->ui.wall.flip, op->wall.flip);
    ui_checkbox_set_checked(&at->ui.wall.end_caps, op->wall.end_cap.enabled);
    (void) ui_dropdown_select(&at->ui.wall.join, (uint64_t) op->wall.join + 1U);
    (void) ui_dropdown_select(&at->ui.wall.height, (uint64_t) op->wall.light.height + 1U);
    (void) ui_dropdown_select(&at->ui.wall.light, (uint64_t) op->wall.light.mode + 1U);
    if (!ui_color_is_open(&at->ui.wall.light_tint))
        ui_color_set(&at->ui.wall.light_tint, op->wall.light.tint);
    ui_slider_set(&at->ui.wall.light_opacity, locus_bound(op->wall.light.opacity, 0.0, 1.0));
    if (!ui_color_is_open(&at->ui.wall.tint))
        ui_color_set(&at->ui.wall.tint, op->wall.tint);
    ui_node_visible(&at->layout, at->nodes.wall_light_trans,
            op->wall.light.mode == map_wall_light_translucent);
}

static void area_ops_sync_path(
        struct area_tool *at, const struct map_area_op *op, bool unlocked)
{
    editor_op_asset_slot_sync(
            &at->ui.path.asset, "Path", op->id, &op->path.asset, nullptr);
    ui_widget_disabled(&at->ui.path.scale, !unlocked);
    ui_widget_disabled(&at->ui.path.join, !unlocked);
    ui_widget_disabled(&at->ui.path.tint, !unlocked);
    ui_widget_disabled(&at->ui.path.flip, !unlocked);

    ui_slider_set(&at->ui.path.scale, locus_bound(op->path.scale, 0.1, 8.0));
    (void) ui_dropdown_select(&at->ui.path.join, (uint64_t) op->path.join + 1U);
    if (!ui_color_is_open(&at->ui.path.tint))
        ui_color_set(&at->ui.path.tint, op->path.tint);
    ui_checkbox_set_checked(&at->ui.path.flip, op->path.flip);
}

static void area_ops_sync_scatter(
        struct area_tool *at, const struct map_area_op *op, bool unlocked)
{
    area_ops_sync_palette(at, op, unlocked);
    bool picking = session_picking_area_op(op->id);
    ui_button_set_checked(&at->ui.scatter.edit_palette,
            picking && session_pick_kind() == session_pick_scatter_palette);
    ui_widget_disabled(&at->ui.scatter.edit_palette, !unlocked);

    if (ui_focus_element() == &at->ui.scatter.seed.w && !at->foc_seed_op)
        at->foc_seed_op = op->id;
    else if (ui_focus_element() != &at->ui.scatter.seed.w)
        (void) ui_input_syncf(&at->ui.scatter.seed, "%llu", (unsigned long long) op->scatter.seed);

    ui_widget_disabled(&at->ui.scatter.seed, !unlocked);
    ui_widget_disabled(&at->ui.scatter.reroll, !unlocked);
    ui_widget_disabled(&at->ui.scatter.density, !unlocked);
    ui_widget_disabled(&at->ui.scatter.spread, !unlocked);
    ui_widget_disabled(&at->ui.scatter.scale_min, !unlocked);
    ui_widget_disabled(&at->ui.scatter.scale_max, !unlocked);
    ui_widget_disabled(&at->ui.scatter.rot_min, !unlocked);
    ui_widget_disabled(&at->ui.scatter.rot_max, !unlocked);
    ui_widget_disabled(&at->ui.scatter.flip_h, !unlocked);
    ui_widget_disabled(&at->ui.scatter.flip_v, !unlocked);
    ui_widget_disabled(&at->ui.scatter.tint, !unlocked);
    ui_widget_disabled(&at->ui.scatter.margin, !unlocked);

    ui_slider_set(&at->ui.scatter.density,
            locus_bound(op->scatter.density, map_area_scatter_min_density, map_area_scatter_max_density));
    ui_slider_set(&at->ui.scatter.spread, locus_bound(op->scatter.spread, 0.0, 1.0));
    ui_slider_set(&at->ui.scatter.scale_min, locus_bound(op->scatter.scale.min, 0.1, 8.0));
    ui_slider_set(&at->ui.scatter.scale_max, locus_bound(op->scatter.scale.max, 0.1, 8.0));
    if (!ui_capture_is(&at->ui.scatter.rot_min.w))
        ui_slider_set(&at->ui.scatter.rot_min, area_rad_to_deg(op->scatter.rot.min));
    if (!ui_capture_is(&at->ui.scatter.rot_max.w))
        ui_slider_set(&at->ui.scatter.rot_max, area_rad_to_deg(op->scatter.rot.max));
    ui_checkbox_set_checked(&at->ui.scatter.flip_h, op->scatter.flip.h);
    ui_checkbox_set_checked(&at->ui.scatter.flip_v, op->scatter.flip.v);
    if (!ui_color_is_open(&at->ui.scatter.tint))
        ui_color_set(&at->ui.scatter.tint, op->scatter.tint);
    ui_slider_set(&at->ui.scatter.margin, locus_bound(op->scatter.margin, -2.0, 2.0));
}

static void area_ops_sync(
        struct area_tool *at,
        const struct map *m,
        const struct map_area *area,
        const struct map_area_geom *geom)
{
    const struct map_area_op *op = (m && area && at->active_op_id)
        ? map_area_op_get_c(m, at->active_op_id, nullptr) : nullptr;
    if (!op) {
        ui_node_visible(&at->layout, at->nodes.op_header, false);
        ui_node_visible(&at->layout, at->nodes.floor, false);
        ui_node_visible(&at->layout, at->nodes.wall, false);
        ui_node_visible(&at->layout, at->nodes.path, false);
        ui_node_visible(&at->layout, at->nodes.scatter, false);
        area_ops_clear_palette(at);
        at->foc_seed_op = map_id_nil;
        return;
    }

    if (at->foc_seed_op && at->foc_seed_op != op->id) {
        ui_widget_deactivate(&at->ui.scatter.seed.w);
        at->foc_seed_op = map_id_nil;
    }

    bool unlocked = editor_entity_unlocked(m, op->id);
    const struct map_level *lvl = map_active_level_c(m);

    ui_node_visible(&at->layout, at->nodes.op_header, true);
    editor_populate_layer_dropdown(&at->ui.op_hdr.layer, lvl, false, true);
    (void) ui_dropdown_select(&at->ui.op_hdr.layer, op->layer_id);
    ui_widget_disabled(&at->ui.op_hdr.layer, !unlocked);

    size_t tot = 0;
    size_t inc = area_op_target_counts(geom, op, &tot);
    strbuf_setf(ui_set(&at->ui.op_hdr.target_pick), "Pick (%zu/%zu)", inc, tot);
    bool picking = chrome_workspace_area_pick();
    ui_button_set_checked(&at->ui.op_hdr.target_all,
            op->target.mode == map_area_target_all && !picking);
    ui_button_set_checked(&at->ui.op_hdr.target_pick,
            picking || op->target.mode == map_area_target_pick);
    ui_widget_disabled(&at->ui.op_hdr.target_all, !unlocked);
    ui_widget_disabled(&at->ui.op_hdr.target_pick, !unlocked);

    bool can_bake = (op->kind == map_area_op_wall || op->kind == map_area_op_path);
    ui_node_visible(&at->layout, at->nodes.op_bake, can_bake);
    ui_widget_disabled(&at->ui.op_hdr.bake, !unlocked || !can_bake);

    ui_node_visible(&at->layout, at->nodes.floor,   op->kind == map_area_op_floor);
    ui_node_visible(&at->layout, at->nodes.wall,    op->kind == map_area_op_wall);
    ui_node_visible(&at->layout, at->nodes.path,    op->kind == map_area_op_path);
    ui_node_visible(&at->layout, at->nodes.scatter, op->kind == map_area_op_scatter);

    switch (op->kind)
    {
    case map_area_op_floor:   { area_ops_clear_palette(at); area_ops_sync_floor(at, op, unlocked); break; }
    case map_area_op_wall:    { area_ops_clear_palette(at); area_ops_sync_wall(at, op, unlocked); break; }
    case map_area_op_path:    { area_ops_clear_palette(at); area_ops_sync_path(at, op, unlocked); break; }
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
        next->floor.rotation = area_deg_to_rad(ui_slider_value(&at->ui.floor.rot));
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Floor Rotation"), area_op_ckey_frot);
    }
    if (rev & ui_slider_ev_done) session_coalesce_break();

    enum ui_color_ev cev = ui_color_poll(&at->ui.floor.tint);
    if (cev & ui_color_ev_changed) {
        next->floor.tint = ui_color_value(&at->ui.floor.tint);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Floor Tint"), area_op_ckey_ftint);
    }
    if (cev & ui_color_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&at->ui.floor.border)) {
        next->floor.border.enabled = ui_checkbox_checked(&at->ui.floor.border);
        (void) session_set_area_op_props(op->id, next, str_lit("Toggle Floor Border"), 0);
        area_tool_sync(at, 0);
    }

    enum ui_slider_ev bsev = ui_slider_poll(&at->ui.floor.border_scale);
    if (bsev & ui_slider_ev_changed) {
        next->floor.border.scale = ui_slider_value(&at->ui.floor.border_scale);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Border Scale"), area_op_ckey_fbscale);
    }
    if (bsev & ui_slider_ev_done) session_coalesce_break();

    if (ui_button_event(&at->ui.floor.border_flip)) {
        next->floor.border.flip = !op->floor.border.flip;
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

    if (ui_checkbox_event(&at->ui.wall.flip)) {
        next->wall.flip = ui_checkbox_checked(&at->ui.wall.flip);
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
    if (ui_dropdown_event(&at->ui.wall.light)) {
        next->wall.light.mode = (enum map_wall_light) (ui_dropdown_selected(&at->ui.wall.light) - 1U);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Wall Light"), 0);
        area_tool_sync(at, 0);
    }

    enum ui_color_ev lcev = ui_color_poll(&at->ui.wall.light_tint);
    if (lcev & ui_color_ev_changed) {
        next->wall.light.tint = ui_color_value(&at->ui.wall.light_tint);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Wall Light Tint"), area_op_ckey_wltint);
    }
    if (lcev & ui_color_ev_done) session_coalesce_break();

    enum ui_slider_ev loev = ui_slider_poll(&at->ui.wall.light_opacity);
    if (loev & ui_slider_ev_changed) {
        next->wall.light.opacity = ui_slider_value(&at->ui.wall.light_opacity);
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

    if (ui_checkbox_event(&at->ui.path.flip)) {
        next->path.flip = ui_checkbox_checked(&at->ui.path.flip);
        (void) session_set_area_op_props(op->id, next, str_lit("Flip Area Path"), 0);
    }
}

static void area_ops_scatter_event(
        struct area_tool *at, const struct map_area_op *op, struct map_area_op *next)
{
    if (ui_button_event(&at->ui.scatter.edit_palette)) {
        if (session_picking_area_op(op->id)) session_pick_cancel();
        else (void) chrome_workspace_begin_scatter_palette_pick(op->id);
        return;
    }

    size_t del_ix = SIZE_MAX;
    for (size_t i = 0; i < at->pal_rows.len; ++i) {
        struct area_pal_row *r = at->pal_rows.v[i];
        enum ui_slider_ev wev = ui_slider_poll(&r->weight);
        if ((wev & ui_slider_ev_changed) && i < next->scatter.palette.len) {
            next->scatter.palette.v[i].weight = ui_slider_value(&r->weight);
            (void) session_set_area_op_props(op->id, next, str_lit("Edit Scatter Weight"), area_op_ckey_palw);
        }
        if (wev & ui_slider_ev_done) session_coalesce_break();
        if (ui_button_event(&r->del)) del_ix = i;
    }
    if (del_ix < next->scatter.palette.len) {
        map_asset_ref_free(&next->scatter.palette.v[del_ix].asset);
        arr_erase(&next->scatter.palette, del_ix);
        (void) session_set_area_op_props(op->id, next, str_lit("Remove Scatter Asset"), 0);
        return;
    }

    enum ui_input_ev seed_ev = ui_input_poll(&at->ui.scatter.seed);
    if (seed_ev & (ui_input_ev_submitted | ui_input_ev_blurred)) {
        uint64_t val = 0;
        if (ui_input_get_u64(&at->ui.scatter.seed, &val)) {
            next->scatter.seed = val ? val : 1ULL;
            (void) session_set_area_op_props(op->id, next, str_lit("Edit Scatter Seed"), 0);
        }
        else {
            (void) ui_input_syncf(&at->ui.scatter.seed, "%llu", (unsigned long long) op->scatter.seed);
        }
        at->foc_seed_op = map_id_nil;
    }
    else if (seed_ev & ui_input_ev_cancelled) {
        (void) ui_input_syncf(&at->ui.scatter.seed, "%llu", (unsigned long long) op->scatter.seed);
        at->foc_seed_op = map_id_nil;
    }

    if (ui_button_event(&at->ui.scatter.reroll)) {
        struct rng r = make_rng(op->scatter.seed);
        uint64_t ns = rng_step(&r);
        next->scatter.seed = ns ? ns : 1ULL;
        (void) session_set_area_op_props(op->id, next, str_lit("Reroll Scatter Seed"), 0);
    }

    struct { struct ui_slider *sl; double *dst; double *other; bool is_min; uint64_t ckey; const char *lbl; } sliders[] = {
        { &at->ui.scatter.density,   &next->scatter.density,   nullptr,                 false, area_op_ckey_sdens,   "Edit Scatter Density"   },
        { &at->ui.scatter.spread,    &next->scatter.spread,    nullptr,                 false, area_op_ckey_sspread, "Edit Scatter Spread"    },
        { &at->ui.scatter.scale_min, &next->scatter.scale.min, &next->scatter.scale.max, true, area_op_ckey_ssmin,   "Edit Scatter Scale"     },
        { &at->ui.scatter.scale_max, &next->scatter.scale.max, &next->scatter.scale.min, false, area_op_ckey_ssmax,  "Edit Scatter Scale"     },
        { &at->ui.scatter.margin,    &next->scatter.margin,    nullptr,                 false, area_op_ckey_smargin, "Edit Scatter Margin"    },
    };
    for (size_t i = 0; i < array_len(sliders); ++i) {
        enum ui_slider_ev ev = ui_slider_poll(sliders[i].sl);
        if (ev & ui_slider_ev_changed) {
            *sliders[i].dst = ui_slider_value(sliders[i].sl);
            if (sliders[i].other) {
                if (sliders[i].is_min && *sliders[i].other < *sliders[i].dst) *sliders[i].other = *sliders[i].dst;
                if (!sliders[i].is_min && *sliders[i].other > *sliders[i].dst) *sliders[i].other = *sliders[i].dst;
            }
            (void) session_set_area_op_props(op->id, next, make_str_cstr(sliders[i].lbl), sliders[i].ckey);
        }
        if (ev & ui_slider_ev_done) session_coalesce_break();
    }

    enum ui_slider_ev rmin_ev = ui_slider_poll(&at->ui.scatter.rot_min);
    if (rmin_ev & ui_slider_ev_changed) {
        next->scatter.rot.min = area_deg_to_rad(ui_slider_value(&at->ui.scatter.rot_min));
        if (next->scatter.rot.max < next->scatter.rot.min) next->scatter.rot.max = next->scatter.rot.min;
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Scatter Rotation"), area_op_ckey_srmin);
    }
    if (rmin_ev & ui_slider_ev_done) session_coalesce_break();

    enum ui_slider_ev rmax_ev = ui_slider_poll(&at->ui.scatter.rot_max);
    if (rmax_ev & ui_slider_ev_changed) {
        next->scatter.rot.max = area_deg_to_rad(ui_slider_value(&at->ui.scatter.rot_max));
        if (next->scatter.rot.min > next->scatter.rot.max) next->scatter.rot.min = next->scatter.rot.max;
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Scatter Rotation"), area_op_ckey_srmax);
    }
    if (rmax_ev & ui_slider_ev_done) session_coalesce_break();

    if (ui_checkbox_event(&at->ui.scatter.flip_h)) {
        next->scatter.flip.h = ui_checkbox_checked(&at->ui.scatter.flip_h);
        (void) session_set_area_op_props(op->id, next, str_lit("Toggle Scatter Flip H"), 0);
    }
    if (ui_checkbox_event(&at->ui.scatter.flip_v)) {
        next->scatter.flip.v = ui_checkbox_checked(&at->ui.scatter.flip_v);
        (void) session_set_area_op_props(op->id, next, str_lit("Toggle Scatter Flip V"), 0);
    }

    enum ui_color_ev cev = ui_color_poll(&at->ui.scatter.tint);
    if (cev & ui_color_ev_changed) {
        next->scatter.tint = ui_color_value(&at->ui.scatter.tint);
        (void) session_set_area_op_props(op->id, next, str_lit("Edit Scatter Tint"), area_op_ckey_stint);
    }
    if (cev & ui_color_ev_done) session_coalesce_break();
}

static void area_ops_panel_event(struct area_tool *at, const struct map *m)
{
    const struct map_area_op *op = (m && at->active_op_id)
        ? map_area_op_get_c(m, at->active_op_id, nullptr) : nullptr;
    if (!op || !editor_entity_unlocked(m, op->id)) return;

    if (ui_dropdown_event(&at->ui.op_hdr.layer)) {
        map_id lid = (map_id) ui_dropdown_selected(&at->ui.op_hdr.layer);
        if (lid && editor_layer_unlocked_visible(m, lid, false))
            (void) session_set_entities_layer(&op->id, 1, lid);
        return;
    }

    if (ui_button_event(&at->ui.op_hdr.target_all)) {
        chrome_workspace_set_area_pick(false);
        if (op->target.mode != map_area_target_all)
            (void) session_set_area_op_target(op->id, map_area_target_all, nullptr, 0, str_lit("Target All Rings"));
        area_tool_sync(at, 0);
        return;
    }

    if (ui_button_event(&at->ui.op_hdr.target_pick)) {
        chrome_workspace_set_area_pick(!chrome_workspace_area_pick());
        area_tool_sync(at, 0);
        return;
    }

    if (ui_button_event(&at->ui.op_hdr.bake)) {
        chrome_workspace_set_area_pick(false);
        locus_cleanup(arr_cleanup) map_id_arr baked = {0};
        if (session_detach_area_op(op->id, &baked) && baked.len)
            session_select_set(baked.v, baked.len);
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
