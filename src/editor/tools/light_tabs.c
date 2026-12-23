/* light_tabs.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// ambiance tab helpers & sync
// -----------------------------------------------------------------------------

static void light_amb_init_widgets(struct light_tool *lt)
{
    const struct map_light_env env = map_light_env_default();
    lt->ui.amb = (typeof(lt->ui.amb)) {
        .scroll = ui_scroll_new(ui_scroll_vert),
        .preset = {
            .list   = ui_dropdown(.placeholder = "Custom", .id = "light_preset"),
            .name   = ui_input(.placeholder = "Preset name...", .max_len = map_name_max, .id = "light_preset_name"),
            .save   = ui_button(.text = "Save", .icon = icon_file_save, .id = "light_preset_save", .tooltip = "Save current lighting as preset"),
            .manage = ui_button(.text = "Manage\xe2\x80\xa6", .icon = icon_settings, .id = "light_preset_manage", .tooltip = "Manage lighting presets in Preferences"),
        },
        .amb = {
            .out = {
                .on        = ui_checkbox(.text = "On", .checked = env.ambient.out.enabled, .id = "light_amb_out_on"),
                .color     = ui_color(.value = env.ambient.out.color, .alpha = false, .show_hex = true, .id = "light_amb_out_color"),
                .intensity = ui_slider(.value = env.ambient.out.intensity, .min = 0.0, .max = 4.0, .step = 0.05, .precision = 2, .id = "light_amb_out_intensity"),
            },
            .in = {
                .on        = ui_checkbox(.text = "On", .checked = env.ambient.in.enabled, .id = "light_amb_in_on"),
                .color     = ui_color(.value = env.ambient.in.color, .alpha = false, .show_hex = true, .id = "light_amb_in_color"),
                .intensity = ui_slider(.value = env.ambient.in.intensity, .min = 0.0, .max = 4.0, .step = 0.05, .precision = 2, .id = "light_amb_in_intensity"),
            },
        },
        .sun = {
            .on        = ui_checkbox(.text = "On", .checked = env.sun.enabled, .id = "light_sun_on"),
            .color     = ui_color(.value = env.sun.color, .alpha = false, .show_hex = true, .id = "light_sun_color"),
            .intensity = ui_slider(.value = env.sun.intensity, .min = 0.0, .max = 4.0, .step = 0.05, .precision = 2, .id = "light_sun_intensity"),
            .azimuth   = ui_slider(.value = editor_rad_to_deg(env.sun.azimuth, true), .min = 0.0, .max = 360.0, .step = 1.0, .precision = 0, .unit = "\xc2\xb0", .id = "light_sun_azimuth"),
            .elevation = ui_slider(.value = locus_bound(editor_rad_to_deg(env.sun.elevation, false), 5.0, 89.0), .min = 5.0, .max = 89.0, .step = 1.0, .precision = 0, .unit = "\xc2\xb0", .id = "light_sun_elevation"),
            .softness  = ui_slider(.value = locus_bound(editor_rad_to_deg(env.sun.softness, false), 0.0, 25.0), .min = 0.0, .max = 25.0, .step = 0.5, .precision = 1, .unit = "\xc2\xb0", .id = "light_sun_softness"),
        },
        .shadows = {
            .hard_walls  = ui_checkbox(.text = "Hard Walls", .checked = env.shadows.hard_walls, .id = "light_hard_walls"),
            .obj_shadows = ui_checkbox(.text = "Object Shadows", .checked = env.shadows.obj_shadows, .id = "light_obj_shadows"),
        },
        .ao = {
            .on       = ui_checkbox(.text = "On", .checked = env.ao.enabled, .id = "light_ao_on"),
            .radius   = ui_slider(.value = env.ao.radius, .min = 0.0, .max = 4.0, .step = 0.05, .precision = 2, .unit = "g", .id = "light_ao_radius"),
            .strength = ui_slider(.value = env.ao.strength, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_ao_strength"),
        },
    };
}

static void light_amb_build_layout(struct light_tool *lt)
{
    auto ui = &lt->ui.amb;
    ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1),
           .hidden = true, .scroll = &ui->scroll, .handle = &lt->nodes.ambiance)
    {
        ui_form(light_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Preset", &ui->preset.list);
        }
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&ui->preset.name, .w = ui_grow(1));
            ui_item(&ui->preset.save);
        }
        ui_item(&ui->preset.manage, .w = ui_grow(1));
        ui_rule();

        ui_header("Outdoor Ambient");
        ui_form(light_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Enabled",    &ui->amb.out.on);
            ui_field("Color",      &ui->amb.out.color);
            ui_field("Brightness", &ui->amb.out.intensity);
        }
        ui_rule();

        ui_header("Indoor Ambient");
        ui_form(light_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Enabled",    &ui->amb.in.on);
            ui_field("Color",      &ui->amb.in.color);
            ui_field("Brightness", &ui->amb.in.intensity);
        }
        ui_rule();

        ui_header("Sun / Moon");
        ui_form(light_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Enabled",   &ui->sun.on);
            ui_field("Color",     &ui->sun.color);
            ui_field("Intensity", &ui->sun.intensity);
            ui_field("Azimuth",   &ui->sun.azimuth);
            ui_field("Elevation", &ui->sun.elevation);
            ui_field("Softness",  &ui->sun.softness);
        }
        ui_rule();

        ui_header("Shadows & AO");
        ui_form(light_tool_lbl_w, .gap_y = ui_gap_xs) {
            ui_field("Walls",   &ui->shadows.hard_walls);
            ui_field("Objects", &ui->shadows.obj_shadows);
            ui_field("AO",      &ui->ao.on);
            ui_field("Radius",  &ui->ao.radius);
            ui_field("Strength", &ui->ao.strength);
        }
    }
}

static void light_amb_sync_presets(
        struct light_tool *lt, const struct map_light_env *env)
{
    auto dd = &lt->ui.amb.preset.list;
    ui_dropdown_clear(dd);

    uint64_t matched = 0;
    size_t nb = map_light_preset_count();
    for (size_t i = 0; i < nb; ++i) {
        const struct map_light_preset *b = map_light_preset_at(i);
        uint64_t id = (uint64_t) b->id;
        ui_dropdown_add(dd, (struct ui_dropdown_item) { .id = id, .str = b->label });
        if (!matched && env && map_light_env_eq(env, &b->env)) matched = id;
    }

    const struct map_light_preset_cfg *cfg = session_light_presets();
    if (cfg) {
        for (size_t i = 0; i < cfg->user.len; ++i) {
            uint64_t id = 1000ULL + (uint64_t) i;
            ui_dropdown_add(dd, (struct ui_dropdown_item) {
                .id = id,
                .str = strbuf_str(&cfg->user.v[i].name),
            });
            if (!matched && env && map_light_env_eq(env, &cfg->user.v[i].env))
                matched = id;
        }
    }

    (void) ui_dropdown_select(dd, matched);
}

static void light_amb_sync_save_btn(struct light_tool *lt)
{
    struct str nm = str_trim(ui_input_str(&lt->ui.amb.preset.name));
    bool ok = map_valid_name(nm) && !map_light_preset_is_builtin_name(nm);
    ui_widget_disabled(&lt->ui.amb.preset.save, !ok);
}

static void light_amb_sync(struct light_tool *lt, const struct map_level *lvl)
{
    if (!lvl) return;
    const struct map_light_env *env = &lvl->lighting;
    auto ui = &lt->ui.amb;

    light_amb_sync_presets(lt, env);
    light_amb_sync_save_btn(lt);

    ui_checkbox_set_checked(&ui->amb.out.on, env->ambient.out.enabled);
    if (!ui_color_is_open(&ui->amb.out.color))
        ui_color_set(&ui->amb.out.color, env->ambient.out.color);
    if (!ui_capture_is(&ui->amb.out.intensity.w))
        ui_slider_set(&ui->amb.out.intensity, (double) env->ambient.out.intensity);

    ui_checkbox_set_checked(&ui->amb.in.on, env->ambient.in.enabled);
    if (!ui_color_is_open(&ui->amb.in.color))
        ui_color_set(&ui->amb.in.color, env->ambient.in.color);
    if (!ui_capture_is(&ui->amb.in.intensity.w))
        ui_slider_set(&ui->amb.in.intensity, (double) env->ambient.in.intensity);

    ui_checkbox_set_checked(&ui->sun.on, env->sun.enabled);
    if (!ui_color_is_open(&ui->sun.color))
        ui_color_set(&ui->sun.color, env->sun.color);
    if (!ui_capture_is(&ui->sun.intensity.w))
        ui_slider_set(&ui->sun.intensity, (double) env->sun.intensity);
    if (!ui_capture_is(&ui->sun.azimuth.w))
        ui_slider_set(&ui->sun.azimuth, editor_rad_to_deg(env->sun.azimuth, true));
    if (!ui_capture_is(&ui->sun.elevation.w))
        ui_slider_set(&ui->sun.elevation, locus_bound(
                editor_rad_to_deg(env->sun.elevation, false), 5.0, 89.0));
    if (!ui_capture_is(&ui->sun.softness.w))
        ui_slider_set(&ui->sun.softness, locus_bound(
                editor_rad_to_deg(env->sun.softness, false), 0.0, 25.0));

    ui_checkbox_set_checked(&ui->shadows.hard_walls, env->shadows.hard_walls);
    ui_checkbox_set_checked(&ui->shadows.obj_shadows, env->shadows.obj_shadows);

    ui_checkbox_set_checked(&ui->ao.on, env->ao.enabled);
    if (!ui_capture_is(&ui->ao.radius.w))
        ui_slider_set(&ui->ao.radius, (double) env->ao.radius);
    if (!ui_capture_is(&ui->ao.strength.w))
        ui_slider_set(&ui->ao.strength, (double) env->ao.strength);
}

static bool light_amb_poll_slider(
        struct ui_slider *sl, map_id lvl_id, struct map_light_env *env,
        float *dst, bool is_rad, double min_deg, double max_deg,
        struct str label, uint64_t ckey)
{
    enum ui_slider_ev ev = ui_slider_poll(sl);
    if (ev & ui_slider_ev_changed) {
        double v = ui_slider_value(sl);
        if (is_rad) {
            if (max_deg >= 360.0 && v >= 360.0) v = 0.0;
            v = locus_bound(v, min_deg, max_deg);
            *dst = (float) (v * (M_PI / 180.0));
        }
        else {
            *dst = (float) v;
        }
        (void) session_set_level_lighting(lvl_id, env, label, ckey);
    }
    if (ev & ui_slider_ev_done) session_coalesce_break();
    return ev != ui_slider_ev_none;
}

static bool light_amb_poll_color(
        struct ui_color *col, map_id lvl_id, struct map_light_env *env,
        struct rgba *dst, struct str label, uint64_t ckey)
{
    enum ui_color_ev ev = ui_color_poll(col);
    if (ev & ui_color_ev_changed) {
        *dst = ui_color_value(col);
        (void) session_set_level_lighting(lvl_id, env, label, ckey);
    }
    if (ev & ui_color_ev_done) session_coalesce_break();
    return ev != ui_color_ev_none;
}

static void light_amb_event(struct light_tool *lt)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    auto ui = &lt->ui.amb;
    if (ui_dropdown_event(&ui->preset.list)) {
        uint64_t sel = ui_dropdown_selected(&ui->preset.list);
        const struct map_light_env *next = nullptr;
        if (sel > 0 && sel < map_light_preset_len) {
            const struct map_light_preset *b = map_light_preset_get((enum map_light_preset_id) sel);
            if (b) next = &b->env;
        }
        else if (sel >= 1000ULL) {
            size_t ix = (size_t) (sel - 1000ULL);
            const struct map_light_preset_cfg *cfg = session_light_presets();
            if (cfg && ix < cfg->user.len) next = &cfg->user.v[ix].env;
        }
        if (next)
            (void) session_set_level_lighting(lvl->id, next, str_lit("Apply Lighting Preset"), 0);
        return;
    }

    if (ui_input_poll(&ui->preset.name) & ui_input_ev_changed)
        light_amb_sync_save_btn(lt);

    if (ui_button_event(&ui->preset.save)) {
        struct str nm = str_trim(ui_input_str(&ui->preset.name));
        if (map_valid_name(nm) && !map_light_preset_is_builtin_name(nm)) {
            struct map_light_preset_def def = {
                .name = strbuf_from(nm),
                .env = lvl->lighting,
            };
            if (session_upsert_light_preset(&def)) {
                chrome_log(st_info, "Saved lighting preset \"%.*s\"", str_fmt(nm));
                ui_input_set_str(&ui->preset.name, str_nil());
                light_amb_sync_presets(lt, &lvl->lighting);
                light_amb_sync_save_btn(lt);
            }
            map_light_preset_def_free(&def);
        }
        return;
    }

    if (ui_button_event(&ui->preset.manage)) {
        chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_light_presets);
        return;
    }

    struct map_light_env env = lvl->lighting;
    if (ui_checkbox_event(&ui->amb.out.on)) {
        env.ambient.out.enabled = ui_checkbox_checked(&ui->amb.out.on);
        (void) session_set_level_lighting(lvl->id, &env, str_lit("Outdoor Ambient"), 0);
    }
    (void) light_amb_poll_color(
            &ui->amb.out.color, lvl->id, &env, &env.ambient.out.color,
            str_lit("Outdoor Ambient Color"), light_ckey_amb_out_col);
    (void) light_amb_poll_slider(
            &ui->amb.out.intensity, lvl->id, &env, &env.ambient.out.intensity,
            false, 0.0, 4.0, str_lit("Outdoor Brightness"), light_ckey_amb_out_int);

    if (ui_checkbox_event(&ui->amb.in.on)) {
        env.ambient.in.enabled = ui_checkbox_checked(&ui->amb.in.on);
        (void) session_set_level_lighting(lvl->id, &env, str_lit("Indoor Ambient"), 0);
    }
    (void) light_amb_poll_color(
            &ui->amb.in.color, lvl->id, &env, &env.ambient.in.color,
            str_lit("Indoor Ambient Color"), light_ckey_amb_in_col);
    (void) light_amb_poll_slider(
            &ui->amb.in.intensity, lvl->id, &env, &env.ambient.in.intensity,
            false, 0.0, 4.0, str_lit("Indoor Brightness"), light_ckey_amb_in_int);

    if (ui_checkbox_event(&ui->sun.on)) {
        env.sun.enabled = ui_checkbox_checked(&ui->sun.on);
        (void) session_set_level_lighting(lvl->id, &env, str_lit("Toggle Sun"), 0);
    }
    (void) light_amb_poll_color(
            &ui->sun.color, lvl->id, &env, &env.sun.color,
            str_lit("Sun Color"), light_ckey_sun_col);
    (void) light_amb_poll_slider(
            &ui->sun.intensity, lvl->id, &env, &env.sun.intensity,
            false, 0.0, 4.0, str_lit("Sun Intensity"), light_ckey_sun_int);
    (void) light_amb_poll_slider(
            &ui->sun.azimuth, lvl->id, &env, &env.sun.azimuth,
            true, 0.0, 360.0, str_lit("Sun Azimuth"), light_ckey_sun_az);
    (void) light_amb_poll_slider(
            &ui->sun.elevation, lvl->id, &env, &env.sun.elevation,
            true, 5.0, 89.0, str_lit("Sun Elevation"), light_ckey_sun_el);
    (void) light_amb_poll_slider(
            &ui->sun.softness, lvl->id, &env, &env.sun.softness,
            true, 0.0, 25.0, str_lit("Sun Softness"), light_ckey_sun_soft);

    if (ui_checkbox_event(&ui->shadows.hard_walls)) {
        env.shadows.hard_walls = ui_checkbox_checked(&ui->shadows.hard_walls);
        (void) session_set_level_lighting(lvl->id, &env, str_lit("Hard Walls"), 0);
    }
    if (ui_checkbox_event(&ui->shadows.obj_shadows)) {
        env.shadows.obj_shadows = ui_checkbox_checked(&ui->shadows.obj_shadows);
        (void) session_set_level_lighting(lvl->id, &env, str_lit("Object Shadows"), 0);
    }
    if (ui_checkbox_event(&ui->ao.on)) {
        env.ao.enabled = ui_checkbox_checked(&ui->ao.on);
        (void) session_set_level_lighting(lvl->id, &env, str_lit("Contact AO"), 0);
    }
    (void) light_amb_poll_slider(
            &ui->ao.radius, lvl->id, &env, &env.ao.radius,
            false, 0.0, 4.0, str_lit("AO Radius"), light_ckey_ao_rad);
    (void) light_amb_poll_slider(
            &ui->ao.strength, lvl->id, &env, &env.ao.strength,
            false, 0.0, 1.0, str_lit("AO Strength"), light_ckey_ao_str);
}


// -----------------------------------------------------------------------------
// layer heights tab
// -----------------------------------------------------------------------------

static void light_heights_free_rows(light_height_row_arr *rows)
{
    for (size_t i = 0; i < rows->len; ++i) {
        struct light_height_row *r = rows->v[i];
        if (ui_widget_valid(&r->slot.w)) ui_label_free(&r->slot);
        ui_label_free(&r->name);
        ui_slider_free(&r->h);
        ui_button_free(&r->inf);
        mem_free(r);
    }
    arr_free(rows);
}

static void light_heights_clear(struct light_tool *lt)
{
    if (lt->nodes.heights.list != ui_node_nil)
        ui_layout_rebuild(&lt->layout, lt->nodes.heights.list) {}
    light_heights_free_rows(&lt->ui.heights.rows);
    strbuf_clear(&lt->ui.heights.sig);
}

static struct light_height_row *light_height_row_make(
        const struct map_layer *l, size_t ix)
{
    struct light_height_row *r = mem_alloc_t(r);
    r->layer_id = l->id;
    snprintf(r->id.h, sizeof(r->id.h), "lh_h_%zu", ix);
    snprintf(r->id.inf, sizeof(r->id.inf), "lh_inf_%zu", ix);

    if (l->slot > 0) {
        char sbuf[8] = {0};
        snprintf(sbuf, sizeof(sbuf), "[%u]", l->slot == 10 ? 0U : l->slot);
        r->slot = ui_label(
                .str = editor_ui_str_copy(make_str_cstr(sbuf)),
                .variant = ui_label_mono_sm);
    }
    r->name = ui_label(
            .str = editor_ui_str_copy(strbuf_str(&l->name)),
            .variant = ui_label_small);

    bool inf = isinf(l->shadow_h);
    r->h = ui_slider(
            .value = inf ? 0.0 : locus_bound(l->shadow_h, 0.0, 6.0),
            .min = 0.0, .max = 6.0, .step = 0.1, .precision = 2,
            .unit = "g", .id = r->id.h);
    ui_widget_disabled(&r->h, inf);

    r->inf = ui_button(
            .text = "\xe2\x88\x9e", .variant = ui_btn_toolbar,
            .toggle = true, .checked = inf, .id = r->id.inf,
            .tooltip = "Infinite height (blocks all sunlight & elevated lights)");
    return r;
}

static void light_heights_sync(struct light_tool *lt, const struct map_level *lvl)
{
    if (!lvl) {
        light_heights_clear(lt);
        return;
    }

    size_t count = locus_min(lvl->layers.len, map_max_layers);
    locus_cleanup(strbuf_free) struct strbuf sig = {0};
    for (size_t vis = 0; vis < count; ++vis) {
        const struct map_layer *l = &lvl->layers.v[lvl->layers.len - 1U - vis];
        strbuf_fmt(&sig, "|%llx:%u:%.*s",
                (unsigned long long) l->id, l->slot, str_fmt(strbuf_str(&l->name)));
    }

    if (str_eq(strbuf_str(&sig), strbuf_str(&lt->ui.heights.sig)) &&
        lt->ui.heights.rows.len == count)
    {
        for (size_t vis = 0; vis < count; ++vis) {
            const struct map_layer *l = &lvl->layers.v[lvl->layers.len - 1U - vis];
            struct light_height_row *r = lt->ui.heights.rows.v[vis];
            bool inf = isinf(l->shadow_h);
            ui_button_set_checked(&r->inf, inf);
            ui_widget_disabled(&r->h, inf);
            if (!inf && !ui_capture_is(&r->h.w))
                ui_slider_set(&r->h, locus_bound(l->shadow_h, 0.0, 6.0));
        }
        return;
    }

    light_height_row_arr old = lt->ui.heights.rows;
    lt->ui.heights.rows = (light_height_row_arr) {0};
    arr_reserve(&lt->ui.heights.rows, count);

    ui_layout_rebuild(&lt->layout, lt->nodes.heights.list) {
        for (size_t vis = 0; vis < count; ++vis) {
            const struct map_layer *l = &lvl->layers.v[lvl->layers.len - 1U - vis];
            struct light_height_row *r = light_height_row_make(l, vis);
            arr_push(&lt->ui.heights.rows, r);

            ui_col(.w = ui_grow(1), .gap = ui_gap_xs) {
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    if (ui_widget_valid(&r->slot.w)) ui_item(&r->slot);
                    ui_item(&r->name, .w = ui_grow(1));
                    ui_item(&r->inf);
                }
                ui_item(&r->h, .w = ui_grow(1));
            }
        }
    }
    light_heights_free_rows(&old);
    strbuf_set(&lt->ui.heights.sig, strbuf_str(&sig));
}

static void light_heights_event(struct light_tool *lt)
{
    const struct map *m = session_map();
    if (!m) return;

    for (size_t i = 0; i < lt->ui.heights.rows.len; ++i) {
        struct light_height_row *r = lt->ui.heights.rows.v[i];
        const struct map_layer *l = map_layer_c(m, r->layer_id, nullptr);
        if (!l) continue;

        if (ui_button_event(&r->inf)) {
            bool inf = ui_button_checked(&r->inf);
            double next_h = inf ? INFINITY : ui_slider_value(&r->h);
            (void) session_set_layer_height(r->layer_id, next_h, 0);
        }

        enum ui_slider_ev hev = ui_slider_poll(&r->h);
        if (hev & ui_slider_ev_changed) {
            uint64_t ckey = hist_ckey(session_ckey_ns_light, light_ckey_layer_base + (uint32_t) i);
            (void) session_set_layer_height(r->layer_id, ui_slider_value(&r->h), ckey);
        }
        if (hev & ui_slider_ev_done) session_coalesce_break();
    }
}


// -----------------------------------------------------------------------------
// widget init & layout build
// -----------------------------------------------------------------------------

static void light_src_init_widgets(struct light_tool *lt, const struct map_light *def)
{
    lt->ui.src = (typeof(lt->ui.src)) {
        .kind = {
            .point = ui_button(.text = "Point", .variant = ui_btn_toolbar, .toggle = true, .checked = true, .id = "light_kind_point"),
            .cone  = ui_button(.text = "Cone",  .variant = ui_btn_toolbar, .toggle = true, .id = "light_kind_cone"),
        },
        .enabled   = ui_checkbox(.text = "Enabled", .checked = def->enabled, .id = "light_enabled"),
        .z         = ui_slider(.value = def->z, .min = 0.0, .max = (double) map_light_max_z, .step = 0.1, .precision = 2, .unit = "g", .id = "light_z"),
        .radius    = ui_slider(.value = def->radius.outer, .min = (double) map_light_min_radius, .max = 32.0, .step = 0.1, .precision = 2, .unit = "g", .id = "light_radius"),
        .core      = ui_slider(.value = def->radius.core, .min = 0.0, .max = 32.0, .step = 0.1, .precision = 2, .unit = "g", .id = "light_core"),
        .intensity = ui_slider(.value = def->intensity, .min = 0.0, .max = 6.0, .step = 0.05, .precision = 2, .id = "light_intensity"),
        .softness  = ui_slider(.value = def->radius.source, .min = 0.0, .max = 3.0, .step = 0.05, .precision = 2, .unit = "g", .id = "light_softness"),
        .color     = ui_color(.value = def->color.center, .alpha = false, .show_hex = true, .id = "light_color"),
        .edge      = {
            .on  = ui_checkbox(.text = "Rim", .checked = def->color.edge.a > 0, .id = "light_edge_on"),
            .col = ui_color(.value = def->color.center, .alpha = false, .show_hex = true, .id = "light_edge"),
        },
        .angle     = ui_slider(.value = 0.0, .min = 0.0, .max = 360.0, .step = 5.0, .precision = 0, .unit = "\xc2\xb0", .id = "light_angle"),
        .spread    = ui_slider(.value = editor_rad_to_deg(def->cone.spread, false), .min = 5.0, .max = 175.0, .step = 1.0, .precision = 0, .unit = "\xc2\xb0", .id = "light_spread"),
        .cone_soft = ui_slider(.value = editor_rad_to_deg(def->cone.soft, false), .min = 0.0, .max = 90.0, .step = 1.0, .precision = 0, .unit = "\xc2\xb0", .id = "light_cone_soft"),
        .cookie    = {
            .slot  = chrome_asset_slot(.kind = asset_kind_light, .id = "light_cookie", .tooltip = "Select light cookie texture"),
            .clear = ui_button(.text = "Clear", .variant = ui_btn_ghost, .id = "light_cookie_clear", .tooltip = "Remove cookie texture"),
        },
    };
}

static void light_tool_build_layout(struct light_tool *lt)
{
    auto s = &lt->ui.src;
    ui_layout_tree_init(&lt->layout, nullptr);
    ui_layout_build_tree(&lt->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_col(.w = ui_grow(1), .handle = &lt->nodes.tabs_bar) {
                ui_item(&lt->ui.tabs, .w = ui_grow(1));
            }

            ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .handle = &lt->nodes.sources) {
                ui_row(.w = ui_grow(1), .gap = 2, .pad = make_dim(2, 2), .align = ui_align_center,
                       .bg = ui_st.bg.well, .border = ui_st.border.base, .radius = ui_radius_ctrl)
                {
                    ui_item(&s->kind.point, .w = ui_grow(1));
                    ui_item(&s->kind.cone, .w = ui_grow(1));
                }
                ui_form(light_tool_lbl_w, .gap_y = ui_gap_xs) {
                    ui_field("State",     &s->enabled);
                    ui_field("Height (z)", &s->z);
                    ui_field("Radius",    &s->radius);
                    ui_field("Core",      &s->core);
                    ui_field("Intensity", &s->intensity);
                    ui_field("Softness",  &s->softness);
                    ui_field("Color",     &s->color);
                }
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center,
                       .hidden = true, .handle = &lt->nodes.edge_row)
                {
                    ui_item(&s->edge.on);
                    ui_item(&s->edge.col, .w = ui_grow(1));
                }
                ui_form(light_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true,
                        .handle = &lt->nodes.angle_row)
                {
                    ui_field("Angle", &s->angle);
                }
                ui_form(light_tool_lbl_w, .gap_y = ui_gap_xs, .hidden = true,
                        .handle = &lt->nodes.cone_rows)
                {
                    ui_field("Spread",    &s->spread);
                    ui_field("Edge Soft", &s->cone_soft);
                }
                ui_rule();
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&s->cookie.slot, .w = ui_grow(1));
                    ui_item(&s->cookie.clear);
                }
            }

            light_amb_build_layout(lt);

            ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1),
                   .hidden = true, .handle = &lt->nodes.heights.tab)
            {
                ui_text("Layer shadow heights (0 = flat, \xe2\x88\x9e = full wall):",
                        .variant = ui_label_caption);
                ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
                       .scroll = &lt->ui.heights.scroll,
                       .handle = &lt->nodes.heights.list) {}
            }
        }
    }
}

static void light_src_sync(
        struct light_tool *lt, const struct map *m, const map_id_arr *targets)
{
    const struct map_light *src = &lt->defaults;
    bool has_cookie = !strbuf_empty(&lt->defaults.cookie.uri);

    if (targets->len > 0 && m) {
        has_cookie = false;
        for (size_t i = 0; i < targets->len; ++i) {
            const struct map_light *l = map_light_get_c(m, targets->v[i]);
            if (!l) continue;
            if (src == &lt->defaults) src = l;
            if (!strbuf_empty(&l->cookie.uri)) has_cookie = true;
        }
    }

    auto s = &lt->ui.src;
    bool is_cone = (src->kind == map_light_cone);
    ui_button_set_checked(&s->kind.point, !is_cone);
    ui_button_set_checked(&s->kind.cone, is_cone);
    ui_checkbox_set_checked(&s->enabled, src->enabled);

    if (!ui_capture_is(&s->z.w))
        ui_slider_set(&s->z, locus_bound((double) src->z, 0.0, (double) map_light_max_z));
    if (!ui_capture_is(&s->radius.w))
        ui_slider_set(&s->radius, locus_bound((double) src->radius.outer, (double) map_light_min_radius, 32.0));

    s->core.max = locus_max(0.0, (double) src->radius.outer - 0.05);
    if (!ui_capture_is(&s->core.w))
        ui_slider_set(&s->core, locus_bound((double) src->radius.core, 0.0, s->core.max));
    if (!ui_capture_is(&s->intensity.w))
        ui_slider_set(&s->intensity, locus_bound((double) src->intensity, 0.0, 6.0));
    if (!ui_capture_is(&s->softness.w))
        ui_slider_set(&s->softness, locus_bound((double) src->radius.source, 0.0, 3.0));

    if (!ui_color_is_open(&s->color))
        ui_color_set(&s->color, src->color.center);

    bool show_edge_row = src->radius.core > 0.0f;
    bool edge_on = (src->color.edge.a > 0);
    ui_checkbox_set_checked(&s->edge.on, edge_on);
    if (!ui_color_is_open(&s->edge.col))
        ui_color_set(&s->edge.col, edge_on ? src->color.edge : src->color.center);
    ui_widget_visible(&s->edge.col, edge_on);
    ui_node_visible(&lt->layout, lt->nodes.edge_row, show_edge_row);

    bool show_angle = is_cone || has_cookie;
    if (!ui_capture_is(&s->angle.w))
        ui_slider_set(&s->angle, editor_rad_to_deg((double) src->angle, true));
    if (!ui_capture_is(&s->spread.w))
        ui_slider_set(&s->spread, locus_bound(editor_rad_to_deg((double) src->cone.spread, false), 5.0, 175.0));
    if (!ui_capture_is(&s->cone_soft.w))
        ui_slider_set(&s->cone_soft, locus_bound(editor_rad_to_deg((double) src->cone.soft, false), 0.0, 90.0));

    ui_node_visible(&lt->layout, lt->nodes.angle_row, show_angle);
    ui_node_visible(&lt->layout, lt->nodes.cone_rows, is_cone);

    editor_asset_slot_sync(
            &s->cookie.slot, "Cookie",
            targets->len > 0, targets->v, targets->len, &lt->defaults.cookie);
    ui_widget_disabled(&s->cookie.clear, !has_cookie);
}
