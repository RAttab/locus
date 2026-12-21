/* area_ui.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// dynamic op stack rows
// -----------------------------------------------------------------------------

static void area_free_op_rows(area_op_row_arr *rows)
{
    for (size_t i = 0; i < rows->len; ++i) {
        struct area_op_row *r = rows->v[i];
        ui_button_free(&r->select);
        ui_label_free(&r->layer);
        ui_label_free(&r->target);
        ui_button_free(&r->up);
        ui_button_free(&r->down);
        ui_button_free(&r->del);
        mem_free(r);
    }
    arr_free(rows);
}

static void area_clear_op_rows(struct area_tool *at)
{
    if (at->nodes.ops_list != ui_node_nil) {
        ui_layout_rebuild(&at->layout, at->nodes.ops_list) {}
    }
    area_free_op_rows(&at->op_rows);
    strbuf_clear(&at->ops_sig);
}

static void area_sync_ops_list(
        struct area_tool *at,
        const struct map *m,
        const struct map_area *area,
        const struct map_area_geom *geom,
        bool area_unlocked)
{
    if (!area || !area->ops.len) {
        if (!str_eq(strbuf_str(&at->ops_sig), str_lit("empty"))) {
            area_op_row_arr old = at->op_rows;
            at->op_rows = (area_op_row_arr) {0};
            ui_layout_rebuild(&at->layout, at->nodes.ops_list) {
                ui_item(&at->ui.ops_empty, .w = ui_grow(1));
            }
            area_free_op_rows(&old);
            strbuf_set_cstr(&at->ops_sig, "empty");
        }
        return;
    }

    locus_cleanup(strbuf_free) struct strbuf sig = {0};
    strbuf_fmt(&sig, "a=%llx:op=%llx:r=%zu:u=%d",
            (unsigned long long) area->id,
            (unsigned long long) at->active_op_id,
            geom ? geom->rings.len : area->rings.len,
            (int) area_unlocked);
    for (size_t i = 0; i < area->ops.len; ++i) {
        const struct map_area_op *op = &area->ops.v[i];
        const struct map_layer *lyr = m ? map_layer_c(m, op->layer_id, nullptr) : nullptr;
        struct str lyr_name = lyr ? strbuf_str(&lyr->name) : str_lit("Layer");
        bool op_unlocked = editor_entity_unlocked(m, op->id);
        size_t tot = 0;
        size_t inc = area_op_target_counts(geom, op, &tot);
        strbuf_fmt(&sig, "|%llx:%llx:%d:%u:%zu/%zu:%.*s:%.*s",
                (unsigned long long) op->id,
                (unsigned long long) op->layer_id,
                (int) op_unlocked,
                (unsigned) op->target.mode,
                inc, tot,
                str_fmt(lyr_name),
                str_fmt(strbuf_str(&op->name)));
    }

    if (str_eq(strbuf_str(&sig), strbuf_str(&at->ops_sig))) return;

    area_op_row_arr old = at->op_rows;
    at->op_rows = (area_op_row_arr) {0};
    arr_reserve(&at->op_rows, area->ops.len);

    ui_layout_rebuild(&at->layout, at->nodes.ops_list) {
        for (size_t i = 0; i < area->ops.len; ++i) {
            const struct map_area_op *op = &area->ops.v[i];
            struct area_op_row *r = mem_alloc_t(r);
            r->op_id = op->id;
            snprintf(r->id_sel,  sizeof(r->id_sel),  "op_%zu", i);
            snprintf(r->id_up,   sizeof(r->id_up),   "op_up_%zu", i);
            snprintf(r->id_down, sizeof(r->id_down), "op_down_%zu", i);
            snprintf(r->id_del,  sizeof(r->id_del),  "op_del_%zu", i);

            struct str op_name = !strbuf_empty(&op->name)
                ? strbuf_str(&op->name)
                : make_str_cstr(area_op_kind_label(op->kind));
            const struct map_layer *lyr = m ? map_layer_c(m, op->layer_id, nullptr) : nullptr;
            struct str lyr_name = lyr ? strbuf_str(&lyr->name) : str_lit("Layer");
            bool op_unlocked = editor_entity_unlocked(m, op->id);
            bool active = (op->id == at->active_op_id);

            size_t tot = 0;
            size_t inc = area_op_target_counts(geom, op, &tot);
            struct ui_str tstr = ui_str_buf_new(24);
            if (op->target.mode == map_area_target_all)
                strbuf_set_cstr(&tstr.buf, "All");
            else
                strbuf_setf(&tstr.buf, "%zu/%zu", inc, tot);

            r->select = ui_button(
                    .str = area_ui_str_copy(op_name),
                    .icon = area_op_kind_icon(op->kind),
                    .variant = ui_btn_ghost,
                    .align = ui_align_start,
                    .id = r->id_sel);
            r->layer = ui_label(
                    .str = area_ui_str_copy(lyr_name),
                    .variant = ui_label_caption);
            r->target = ui_label(
                    .str = tstr,
                    .variant = ui_label_caption);
            r->up = ui_button(
                    .icon = icon_chevron_up, .variant = ui_btn_ghost,
                    .id = r->id_up, .tooltip = "Move extrusion up");
            r->down = ui_button(
                    .icon = icon_chevron_down, .variant = ui_btn_ghost,
                    .id = r->id_down, .tooltip = "Move extrusion down");
            r->del = ui_button(
                    .icon = icon_trash, .variant = ui_btn_ghost,
                    .id = r->id_del, .tooltip = "Delete extrusion");

            ui_widget_disabled(&r->up, !area_unlocked || i == 0);
            ui_widget_disabled(&r->down, !area_unlocked || i + 1 >= area->ops.len);
            ui_widget_disabled(&r->del, !op_unlocked);

            arr_push(&at->op_rows, r);

            ui_col(.w = ui_grow(1), .gap = 0, .pad = make_dim(4, 3),
                   .bg = active ? ui_st.select.bg : ui_st.bg.well,
                   .border = active ? ui_st.accent.border : ui_st.border.subtle,
                   .radius = ui_radius_row)
            {
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&r->select, .w = ui_grow(1));
                    ui_item(&r->up);
                    ui_item(&r->down);
                    ui_item(&r->del);
                }
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .pad = make_dim(4, 0),
                       .align = ui_align_center)
                {
                    ui_item(&r->layer);
                    ui_spacer();
                    ui_item(&r->target);
                }
            }
        }
    }
    area_free_op_rows(&old);
    strbuf_set(&at->ops_sig, strbuf_str(&sig));
}


// -----------------------------------------------------------------------------
// widget initialization
// -----------------------------------------------------------------------------

static void area_tool_init_header_widgets(struct area_tool *at)
{
    static const struct
    {
        enum icon_id icon;
        ui_cmd_t cmd;
        const char *id;
        const char *tip;
    } shape_specs[area_shape_len] = {
        [area_shape_rect]     = { icon_rect,   chrome_cmd_area_shape_rect,     "shape_rect",     "Rectangle (R)" },
        [area_shape_ellipse]  = { icon_circle, chrome_cmd_area_shape_ellipse,  "shape_ellipse",  "Ellipse (E)" },
        [area_shape_curve]    = { icon_curve,  chrome_cmd_area_shape_curve,    "shape_curve",    "Curve / Polygon (C)" },
        [area_shape_freehand] = { icon_brush,  chrome_cmd_area_shape_freehand, "shape_freehand", "Freehand (F)" },
    };
    static const struct
    {
        enum icon_id icon;
        ui_cmd_t cmd;
        const char *id;
        const char *tip;
    } bool_specs[area_bool_len] = {
        [area_bool_new]       = { icon_polygon,        chrome_cmd_area_bool_new,       "bool_new",       "New Area (1)" },
        [area_bool_union]     = { icon_bool_union,     chrome_cmd_area_bool_union,     "bool_union",     "Union (2)" },
        [area_bool_subtract]  = { icon_bool_subtract,  chrome_cmd_area_bool_subtract,  "bool_subtract",  "Subtract (3)" },
        [area_bool_intersect] = { icon_bool_intersect, chrome_cmd_area_bool_intersect, "bool_intersect", "Intersect (4)" },
    };
    static const struct { const char *text, *id, *tip; } add_specs[map_area_op_len] = {
        [map_area_op_floor]   = { "+ Floor",   "add_floor",   "Add Floor extrusion (Floor layer)" },
        [map_area_op_wall]    = { "+ Wall",    "add_wall",    "Add Wall extrusion (Walls layer)" },
        [map_area_op_path]    = { "+ Path",    "add_path",    "Add Path extrusion (Ground layer)" },
        [map_area_op_scatter] = { "+ Scatter", "add_scatter", "Add Scatter extrusion (Low Props layer)" },
    };

    for (size_t i = 0; i < area_shape_len; ++i) {
        at->ui.shape[i] = ui_button(
                .icon = shape_specs[i].icon, .toggle = true, .checked = (i == 0),
                .id = shape_specs[i].id, .tooltip = shape_specs[i].tip,
                .cmd = shape_specs[i].cmd);
    }
    for (size_t i = 0; i < area_bool_len; ++i) {
        at->ui.bool_btn[i] = ui_button(
                .icon = bool_specs[i].icon, .toggle = true, .checked = (i == 0),
                .id = bool_specs[i].id, .tooltip = bool_specs[i].tip,
                .cmd = bool_specs[i].cmd);
    }
    at->ui.empty_hint = ui_label(
            .text = "Draw a shape to create an Area.",
            .variant = ui_label_muted, .id = "empty_hint");
    at->ui.name = ui_input(.placeholder = "Area name...", .id = "area_name");
    at->ui.roofed = ui_button(
            .text = "Interior", .icon = icon_roof, .toggle = true,
            .id = "area_roofed", .tooltip = "Interior / Roofed area (ceiling mask)");
    at->ui.summary = ui_label(
            .str = ui_str_buf_new(40), .variant = ui_label_caption, .id = "area_summary");
    at->ui.error = ui_label(
            .text = "Self/ring intersection", .icon = icon_error,
            .variant = ui_label_error, .id = "area_error");
    for (size_t i = 0; i < map_area_op_len; ++i) {
        at->ui.add[i] = ui_button(
                .text = add_specs[i].text, .id = add_specs[i].id,
                .tooltip = add_specs[i].tip);
    }
    at->ui.ops_empty = ui_label(
            .text = "No extrusions — add Floor, Wall, Path, or Scatter.",
            .variant = ui_label_muted, .id = "ops_empty");
}

static void area_ops_init_widgets(struct area_tool *at)
{
    at->ui.op_hdr.layer = ui_dropdown(.id = "op_layer");
    at->ui.op_hdr.target_all = ui_button(
            .text = "All", .toggle = true, .id = "op_target_all",
            .tooltip = "Apply extrusion to all islands / rings");
    at->ui.op_hdr.target_pick = ui_button(
            .str = ui_str_buf_new(24), .toggle = true, .id = "op_target_pick",
            .tooltip = "Pick specific islands / rings on canvas");
    at->ui.op_hdr.bake = ui_button(
            .text = "Detach / Bake", .icon = icon_export, .id = "op_bake",
            .tooltip = "Convert extrusion into standalone editable entities");

    at->ui.floor.asset = chrome_asset_slot(
            .kind = asset_kind_floor, .id = "floor_asset",
            .tooltip = "Select or audition floor texture");
    at->ui.floor.scale = ui_slider(
            .value = 1.0, .min = 0.1, .max = 8.0, .step = 0.05,
            .precision = 2, .unit = "x", .id = "floor_scale");
    at->ui.floor.rot = ui_slider(
            .value = 0.0, .min = 0.0, .max = 360.0, .step = 15.0,
            .precision = 0, .unit = "\xc2\xb0", .id = "floor_rot");
    at->ui.floor.tint = ui_color(
            .value = rgba_white(), .alpha = true, .show_hex = true, .id = "floor_tint");
    at->ui.floor.border = ui_checkbox(.text = "Border", .checked = true, .id = "floor_border");
    at->ui.floor.border_name = ui_label(.str = ui_str_buf_new(48), .variant = ui_label_muted, .id = "floor_border_name");
    at->ui.floor.border_scale = ui_slider(
            .value = 1.0, .min = 0.1, .max = 8.0, .step = 0.05,
            .precision = 2, .unit = "x", .id = "floor_border_scale");
    at->ui.floor.border_flip = ui_checkbox(
            .text = "Flip", .id = "floor_border_flip",
            .tooltip = "Flip linked border orientation");

    at->ui.wall.asset = chrome_asset_slot(
            .kind = asset_kind_wall, .id = "wall_asset",
            .tooltip = "Select or audition wall texture");
    at->ui.wall.scale = ui_slider(
            .value = 1.0, .min = 0.1, .max = 8.0, .step = 0.05,
            .precision = 2, .unit = "x", .id = "wall_scale");
    at->ui.wall.flip = ui_checkbox(.text = "Flip", .id = "wall_flip");
    at->ui.wall.end_caps = ui_checkbox(.text = "End Caps", .checked = true, .id = "wall_end_caps");
    at->ui.wall.join = ui_dropdown(.items = path_join_items, .len = array_len(path_join_items), .selected = 1, .id = "wall_join");
    at->ui.wall.height = ui_dropdown(.items = wall_height_items, .len = array_len(wall_height_items), .selected = 1, .id = "wall_height");
    at->ui.wall.light = ui_dropdown(.items = wall_light_items, .len = array_len(wall_light_items), .selected = 1, .id = "wall_light");
    at->ui.wall.light_tint = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .id = "wall_light_tint");
    at->ui.wall.light_opacity = ui_slider(.value = 0.5, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "wall_light_opacity");
    at->ui.wall.tint = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .id = "wall_tint");

    at->ui.path.asset = chrome_asset_slot(
            .kind = asset_kind_path, .id = "path_asset",
            .tooltip = "Select or audition path texture");
    at->ui.path.scale = ui_slider(
            .value = 1.0, .min = 0.1, .max = 8.0, .step = 0.05,
            .precision = 2, .unit = "x", .id = "path_scale");
    at->ui.path.join = ui_dropdown(.items = path_join_items, .len = array_len(path_join_items), .selected = 1, .id = "path_join");
    at->ui.path.tint = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .id = "path_tint");
    at->ui.path.flip = ui_checkbox(.text = "Flip", .id = "path_flip");

    at->ui.scatter.pal_empty = ui_label(.text = "Empty palette — add objects.", .variant = ui_label_muted, .id = "pal_empty");
    at->ui.scatter.edit_palette = ui_button(
            .text = "+ Edit Palette", .icon = icon_plus, .toggle = true,
            .id = "scatter_edit_palette", .tooltip = "Toggle objects in scatter palette");
    at->ui.scatter.seed = ui_input(.mono = true, .id = "scatter_seed");
    at->ui.scatter.reroll = ui_button(.icon = icon_refresh, .id = "scatter_reroll", .tooltip = "Reroll seed");
    at->ui.scatter.density = ui_slider(.value = 0.5, .min = map_area_scatter_min_density, .max = map_area_scatter_max_density, .step = 0.05, .precision = 2, .id = "scatter_density");
    at->ui.scatter.spread = ui_slider(.value = 0.85, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "scatter_spread");
    at->ui.scatter.scale.min = ui_slider(.value = 0.85, .min = 0.1, .max = 8.0, .step = 0.05, .precision = 2, .unit = "x", .id = "scatter_scale_min");
    at->ui.scatter.scale.max = ui_slider(.value = 1.15, .min = 0.1, .max = 8.0, .step = 0.05, .precision = 2, .unit = "x", .id = "scatter_scale_max");
    at->ui.scatter.rot.min = ui_slider(.value = 0.0, .min = 0.0, .max = 360.0, .step = 15.0, .precision = 0, .unit = "\xc2\xb0", .id = "scatter_rot_min");
    at->ui.scatter.rot.max = ui_slider(.value = 360.0, .min = 0.0, .max = 360.0, .step = 15.0, .precision = 0, .unit = "\xc2\xb0", .id = "scatter_rot_max");
    at->ui.scatter.flip.h = ui_checkbox(.text = "Flip H", .id = "scatter_flip_h");
    at->ui.scatter.flip.v = ui_checkbox(.text = "Flip V", .id = "scatter_flip_v");
    at->ui.scatter.tint = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .id = "scatter_tint");
    at->ui.scatter.margin = ui_slider(.value = 0.0, .min = -2.0, .max = 2.0, .step = 0.05, .precision = 2, .unit = " g", .id = "scatter_margin");
}


// -----------------------------------------------------------------------------
// layout build
// -----------------------------------------------------------------------------

static void area_ops_build_inspector(struct area_tool *at)
{
    ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .hidden = true, .handle = &at->nodes.op_header) {
        ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) { ui_field("Layer", &at->ui.op_hdr.layer); }
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_text("Target", .variant = ui_label_small);
            ui_spacer();
            ui_item(&at->ui.op_hdr.target_all);
            ui_item(&at->ui.op_hdr.target_pick);
        }
        ui_row(.w = ui_grow(1), .hidden = true, .handle = &at->nodes.op_bake) {
            ui_item(&at->ui.op_hdr.bake, .w = ui_grow(1));
        }
    }

    ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .hidden = true, .handle = &at->nodes.floor) {
        ui_item(&at->ui.floor.asset, .w = ui_grow(1));
        ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Scale", &at->ui.floor.scale);
            ui_field("Rot",   &at->ui.floor.rot);
            ui_field("Tint",  &at->ui.floor.tint);
        }
        ui_rule();
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&at->ui.floor.border);
            ui_spacer();
            ui_item(&at->ui.floor.border_name);
        }
        ui_col(.gap = ui_gap_xs, .w = ui_grow(1), .hidden = true, .handle = &at->nodes.floor_border_ctrls) {
            ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) {
                ui_field("B.Scale", &at->ui.floor.border_scale);
            }
            ui_row(.w = ui_grow(1)) { ui_item(&at->ui.floor.border_flip); }
        }
    }

    ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .hidden = true, .handle = &at->nodes.wall) {
        ui_item(&at->ui.wall.asset, .w = ui_grow(1));
        ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) { ui_field("Scale", &at->ui.wall.scale); }
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
            ui_item(&at->ui.wall.flip);
            ui_item(&at->ui.wall.end_caps);
        }
        ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Join",   &at->ui.wall.join);
            ui_field("Height", &at->ui.wall.height);
            ui_field("Light",  &at->ui.wall.light);
        }
        ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &at->nodes.wall_light_trans) {
            ui_field("L.Tint",  &at->ui.wall.light_tint);
            ui_field("Opacity", &at->ui.wall.light_opacity);
        }
        ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) { ui_field("Tint", &at->ui.wall.tint); }
    }

    ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .hidden = true, .handle = &at->nodes.path) {
        ui_item(&at->ui.path.asset, .w = ui_grow(1));
        ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Scale", &at->ui.path.scale);
            ui_field("Join",  &at->ui.path.join);
            ui_field("Tint",  &at->ui.path.tint);
        }
        ui_row(.w = ui_grow(1)) { ui_item(&at->ui.path.flip); }
    }

    ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .hidden = true, .handle = &at->nodes.scatter) {
        ui_col(.gap = ui_gap_xs, .w = ui_grow(1), .handle = &at->nodes.scatter_palette) {}
        ui_item(&at->ui.scatter.edit_palette, .w = ui_grow(1));
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_text("Seed", .variant = ui_label_small);
            ui_item(&at->ui.scatter.seed, .w = ui_grow(1));
            ui_item(&at->ui.scatter.reroll);
        }
        ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Density", &at->ui.scatter.density);
            ui_field("Spread",  &at->ui.scatter.spread);
            ui_field("S.Min",   &at->ui.scatter.scale.min);
            ui_field("S.Max",   &at->ui.scatter.scale.max);
            ui_field("R.Min",   &at->ui.scatter.rot.min);
            ui_field("R.Max",   &at->ui.scatter.rot.max);
        }
        ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
            ui_item(&at->ui.scatter.flip.h);
            ui_item(&at->ui.scatter.flip.v);
        }
        ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Tint",   &at->ui.scatter.tint);
            ui_field("Margin", &at->ui.scatter.margin);
        }
    }
}

static void area_tool_build_layout(struct area_tool *at)
{
    area_tool_init_header_widgets(at);
    area_ops_init_widgets(at);

    ui_layout_tree_init(&at->layout, nullptr);
    ui_layout_build_tree(&at->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_col(.gap = ui_gap_xs, .w = ui_grow(1), .handle = &at->nodes.create_strip) {
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_text("Shape", .variant = ui_label_small);
                    ui_spacer();
                    for (size_t i = 0; i < area_shape_len; ++i)
                        ui_item(&at->ui.shape[i]);
                }
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_text("Bool", .variant = ui_label_small);
                    ui_spacer();
                    for (size_t i = 0; i < area_bool_len; ++i)
                        ui_item(&at->ui.bool_btn[i]);
                }
                ui_rule();
            }

            ui_row(.w = ui_grow(1), .handle = &at->nodes.empty_hint) {
                ui_item(&at->ui.empty_hint, .w = ui_grow(1));
            }

            ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .hidden = true,
                   .handle = &at->nodes.area_props)
            {
                ui_form(area_tool_lbl_w, .gap_y = ui_gap_xs) {
                    ui_field("Name", &at->ui.name);
                }
                ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                    ui_item(&at->ui.roofed);
                    ui_spacer();
                    ui_item(&at->ui.summary);
                }
                ui_row(.w = ui_grow(1), .hidden = true, .handle = &at->nodes.area_error) {
                    ui_item(&at->ui.error, .w = ui_grow(1));
                }
                ui_rule();
                ui_grid(2, .w = ui_grow(1), .gap = ui_gap_xs, .gap_y = ui_gap_xs,
                        .cols = { ui_grow(1), ui_grow(1) })
                {
                    for (size_t i = 0; i < map_area_op_len; ++i)
                        ui_item(&at->ui.add[i], .w = ui_grow(1));
                }
                ui_header("Extrusions");
                ui_col(.gap = ui_gap_xs, .w = ui_grow(1), .handle = &at->nodes.ops_list) {}
                ui_rule();
                area_ops_build_inspector(at);
            }
        }
    }
}
