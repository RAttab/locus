/* brush_ui.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// dynamic layer masks list
// -----------------------------------------------------------------------------

static void brush_free_mask_rows(brush_mask_row_arr *rows)
{
    for (size_t i = 0; i < rows->len; ++i) {
        struct brush_mask_row *r = rows->v[i];
        ui_button_free(&r->select);
        ui_button_free(&r->up);
        ui_button_free(&r->down);
        ui_button_free(&r->del);
        mem_free(r);
    }
    arr_free(rows);
}

static void brush_clear_mask_rows(struct brush_tool *bt)
{
    if (bt->nodes.masks.list != ui_node_nil) {
        ui_layout_rebuild(&bt->layout, bt->nodes.masks.list) {}
    }
    brush_free_mask_rows(&bt->masks.rows);
    strbuf_clear(&bt->masks.sig);
}

static struct str brush_mask_label(struct assets_db *db, const struct map_brush *br)
{
    if (!br) return str_lit("Terrain Brush");
    if (!strbuf_empty(&br->name)) return strbuf_str(&br->name);
    if (!strbuf_empty(&br->asset.uri))
        return editor_resolve_asset_label(db, &br->asset, nullptr);
    return str_lit("Terrain Brush");
}

static struct brush_mask_row *brush_mask_row_alloc(
        struct assets_db *db, const struct map_layer *lyr,
        const struct map_brush *br, size_t i, size_t item_ix)
{
    struct brush_mask_row *r = mem_alloc_t(r);
    r->brush_id = br->id;
    snprintf(r->id.sel,  sizeof(r->id.sel),  "mask_%zu", i);
    snprintf(r->id.up,   sizeof(r->id.up),   "mask_up_%zu", i);
    snprintf(r->id.down, sizeof(r->id.down), "mask_down_%zu", i);
    snprintf(r->id.del,  sizeof(r->id.del),  "mask_del_%zu", i);

    struct str lbl = brush_mask_label(db, br);
    r->select = ui_button(
            .str = editor_ui_str_copy(lbl),
            .icon = icon_paint,
            .icon_px = ui_icon_sm,
            .style = &ui_st.button.bare,
            .id = r->id.sel);
    r->select.align = ui_align_start;
    r->up = ui_button(
            .icon = icon_chevron_up, .icon_px = 12, .variant = ui_btn_toolbar,
            .id = r->id.up, .tooltip = "Move mask up");
    r->down = ui_button(
            .icon = icon_chevron_down, .icon_px = 12, .variant = ui_btn_toolbar,
            .id = r->id.down, .tooltip = "Move mask down");
    r->del = ui_button(
            .icon = icon_trash, .icon_px = 12, .variant = ui_btn_toolbar,
            .id = r->id.del, .tooltip = "Delete mask");

    ui_widget_disabled(&r->up, lyr->locked || item_ix + 1U >= lyr->items.len);
    ui_widget_disabled(&r->down, lyr->locked || item_ix == 0U);
    ui_widget_disabled(&r->del, lyr->locked);
    return r;
}

static void brush_sync_masks_list(
        struct brush_tool *bt, const struct map *m, const struct map_layer *lyr)
{
    struct assets_db *db = session_assets_db();
    locus_cleanup(arr_cleanup) arr(size_t) item_ixs = {0};

    if (m && lyr) {
        for (size_t ii = lyr->items.len; ii > 0; --ii) {
            if (map_id_kind(lyr->items.v[ii - 1U]) == map_kind_brush)
                arr_push(&item_ixs, ii - 1U);
        }
    }

    if (!item_ixs.len) {
        if (!str_eq(strbuf_str(&bt->masks.sig), str_lit("empty"))) {
            brush_mask_row_arr old = bt->masks.rows;
            bt->masks.rows = (brush_mask_row_arr) {0};
            ui_layout_rebuild(&bt->layout, bt->nodes.masks.list) {
                ui_item(&bt->ui.masks.empty, .w = ui_grow(1));
            }
            brush_free_mask_rows(&old);
            strbuf_set_cstr(&bt->masks.sig, "empty");
        }
        return;
    }

    locus_cleanup(strbuf_free) struct strbuf sig = {0};
    strbuf_fmt(&sig, "l=%llx:t=%llx:lk=%d",
            (unsigned long long) lyr->id,
            (unsigned long long) bt->target_id,
            (int) lyr->locked);

    for (size_t i = 0; i < item_ixs.len; ++i) {
        size_t item_ix = item_ixs.v[i];
        const struct map_brush *br = map_brush_get_c(m, lyr->items.v[item_ix]);
        if (!br) continue;
        struct str lbl = brush_mask_label(db, br);
        strbuf_fmt(&sig, "|%llx:%d:%d:%.*s",
                (unsigned long long) br->id,
                (int) (!lyr->locked && item_ix + 1U < lyr->items.len),
                (int) (!lyr->locked && item_ix > 0U),
                str_fmt(lbl));
    }

    if (str_eq(strbuf_str(&sig), strbuf_str(&bt->masks.sig))) return;

    brush_mask_row_arr old = bt->masks.rows;
    bt->masks.rows = (brush_mask_row_arr) {0};
    arr_reserve(&bt->masks.rows, item_ixs.len);

    ui_layout_rebuild(&bt->layout, bt->nodes.masks.list) {
        for (size_t i = 0; i < item_ixs.len; ++i) {
            size_t item_ix = item_ixs.v[i];
            const struct map_brush *br = map_brush_get_c(m, lyr->items.v[item_ix]);
            if (!br) continue;

            struct brush_mask_row *r = brush_mask_row_alloc(db, lyr, br, i, item_ix);
            bool active = (br->id == bt->target_id);
            arr_push(&bt->masks.rows, r);

            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .pad = make_dim(2, 1),
                   .align = ui_align_center,
                   .bg = active ? ui_st.select.bg : rgba_nil(),
                   .border = active ? ui_st.accent.border : rgba_nil(),
                   .radius = ui_radius_row)
            {
                ui_item(&r->select, .w = ui_grow(1));
                ui_item(&r->up, .w = ui_px(18));
                ui_item(&r->down, .w = ui_px(18));
                ui_item(&r->del, .w = ui_px(18));
            }
        }
    }
    brush_free_mask_rows(&old);
    strbuf_set(&bt->masks.sig, strbuf_str(&sig));
}


// -----------------------------------------------------------------------------
// widget initialization & layout build
// -----------------------------------------------------------------------------

static void brush_tool_init_widgets(struct brush_tool *bt)
{
    static const struct
    {
        enum icon_id icon;
        ui_cmd_t cmd;
        const char *id;
        const char *tip;
    } mode_specs[map_brush_mode_len] = {
        [map_brush_paint]  = { icon_paint,  chrome_cmd_brush_mode_paint,  "mode_paint",  "Paint mask"  },
        [map_brush_erase]  = { icon_eraser, chrome_cmd_brush_mode_erase,  "mode_erase",  "Erase mask"  },
        [map_brush_smooth] = { icon_blur,   chrome_cmd_brush_mode_smooth, "mode_smooth", "Smooth mask" },
    };

    for (size_t i = 0; i < map_brush_mode_len; ++i) {
        bt->ui.mode[i] = ui_button(
                .icon = mode_specs[i].icon, .icon_px = ui_icon_sm,
                .variant = ui_btn_toolbar, .toggle = true, .checked = (i == 0),
                .id = mode_specs[i].id, .tooltip = mode_specs[i].tip,
                .cmd = mode_specs[i].cmd);
    }

    bt->ui.erase.active = ui_button(
            .text = "Active", .variant = ui_btn_toolbar, .toggle = true, .checked = true,
            .id = "erase_active", .tooltip = "Erase only the targeted mask");
    bt->ui.erase.all = ui_button(
            .text = "All", .variant = ui_btn_toolbar, .toggle = true,
            .id = "erase_all", .tooltip = "Erase across all masks on the active layer");

    bt->ui.radius = ui_slider(
            .value = bt->dab.radius, .min = brush_radius_min, .max = brush_radius_max,
            .step = 0.05, .precision = 2, .log = true, .unit = " g", .id = "radius",
            .tooltip = "Brush radius (mouse wheel on canvas)");
    bt->ui.softness = ui_slider(
            .value = bt->dab.softness * 100.0, .min = 0.0, .max = 100.0,
            .step = 1.0, .precision = 0, .unit = "%", .id = "softness",
            .tooltip = "Edge falloff softness (Shift+Wheel on canvas)");
    bt->ui.strength = ui_slider(
            .value = bt->dab.strength * 100.0, .min = 1.0, .max = 100.0,
            .step = 1.0, .precision = 0, .unit = "%", .id = "strength",
            .tooltip = "Stroke opacity per dab (Alt+Wheel on canvas)");
    bt->ui.noise = ui_slider(
            .value = bt->dab.noise * 100.0, .min = 0.0, .max = 100.0,
            .step = 1.0, .precision = 0, .unit = "%", .id = "noise",
            .tooltip = "Organic edge breakup noise");

    bt->ui.masks.add = ui_button(
            .icon = icon_plus, .icon_px = ui_icon_sm, .variant = ui_btn_toolbar,
            .id = "mask_add", .tooltip = "New empty mask on active layer");
    bt->ui.masks.empty = ui_label(
            .text = "No masks on active layer.",
            .variant = ui_label_muted, .id = "masks_empty");
    bt->ui.masks.scroll = ui_scroll_new(ui_scroll_vert);

    bt->ui.asset = chrome_asset_slot(
            .kind = asset_kind_floor, .id = "brush_asset",
            .tooltip = "Select or audition floor texture");
    bt->ui.scale = ui_slider(
            .value = bt->defaults.scale, .min = 0.1, .max = 8.0,
            .step = 0.05, .precision = 2, .log = true, .unit = "x", .id = "scale");
    bt->ui.angle = ui_slider(
            .value = editor_rad_to_deg(bt->defaults.angle, true), .min = 0.0, .max = 360.0,
            .step = 15.0, .precision = 0, .unit = "\xc2\xb0", .id = "angle");
    bt->ui.tint = ui_color(
            .value = bt->defaults.tint, .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = "tint");
}

static void brush_tool_build_layout(struct brush_tool *bt)
{
    brush_tool_init_widgets(bt);

    ui_layout_tree_init(&bt->layout, nullptr);
    ui_layout_build_tree(&bt->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .handle = &bt->nodes.create) {
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_text("Mode", .variant = ui_label_small);
                    ui_spacer();
                    ui_row(.gap = ui_gap_xs, .pad = make_dim(2, 2), .align = ui_align_center,
                           .bg = ui_st.bg.well, .border = ui_st.border.base,
                           .radius = ui_radius_ctrl)
                    {
                        for (size_t i = 0; i < map_brush_mode_len; ++i)
                            ui_item(&bt->ui.mode[i]);
                    }
                }
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_text("Erase", .variant = ui_label_small);
                    ui_spacer();
                    ui_row(.gap = ui_gap_xs, .pad = make_dim(2, 2), .align = ui_align_center,
                           .bg = ui_st.bg.well, .border = ui_st.border.base,
                           .radius = ui_radius_ctrl)
                    {
                        ui_item(&bt->ui.erase.active);
                        ui_item(&bt->ui.erase.all);
                    }
                }
                ui_form(editor_st.panel.lbl_w.brush, .gap_y = ui_gap_xs) {
                    ui_field("Radius",   &bt->ui.radius);
                    ui_field("Softness", &bt->ui.softness);
                    ui_field("Strength", &bt->ui.strength);
                    ui_field("Noise",    &bt->ui.noise);
                }

                ui_rule(.pad = ui_gap_lg);

                ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                    ui_header("Layer Masks");
                    ui_spacer();
                    ui_item(&bt->ui.masks.add);
                }
                ui_col(.w = ui_grow(1),
                       .h = ui_len_clamp(ui_fit(), 0, editor_st.panel.brush_masks_max_h),
                       .gap = ui_gap_xs, .pad = make_dim(3, 3),
                       .bg = ui_st.bg.well, .border = ui_st.border.base,
                       .radius = ui_radius_ctrl, .scroll = &bt->ui.masks.scroll,
                       .handle = &bt->nodes.masks.list) {}

                ui_rule(.pad = ui_gap_lg);
            }

            ui_header("Material");
            ui_item(&bt->ui.asset, .w = ui_grow(1));
            ui_form(editor_st.panel.lbl_w.brush, .gap_y = ui_gap_xs) {
                ui_field("Scale", &bt->ui.scale);
                ui_field("Angle", &bt->ui.angle);
                ui_field("Tint",  &bt->ui.tint);
            }
        }
    }
}
