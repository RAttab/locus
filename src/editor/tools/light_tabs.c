/* light_tabs.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// ambiance tab helpers & sync
// -----------------------------------------------------------------------------

constexpr uint64_t light_user_preset_base = 1000ULL;

static const struct ui_dropdown_item light_falloff_items[map_light_falloff_len] = {
    { .id = map_light_falloff_smooth + 1U,   .text = "Smooth"   },
    { .id = map_light_falloff_tabletop + 1U, .text = "Tabletop" },
    { .id = map_light_falloff_sharp + 1U,    .text = "Sharp"    },
};

static const struct ui_dropdown_item light_band_items[] = {
    { .id = 1, .text = "Off"     },
    { .id = 2, .text = "2 Bands" },
    { .id = 3, .text = "3 Bands" },
    { .id = 4, .text = "4 Bands" },
    { .id = 5, .text = "5 Bands" },
    { .id = 6, .text = "6 Bands" },
};

static const struct ui_dropdown_item light_band_scope_items[map_light_bands_scope_len] = {
    { .id = map_light_bands_all + 1U,     .text = "All"          },
    { .id = map_light_bands_indoors + 1U, .text = "Indoors"      },
    { .id = map_light_bands_lights + 1U,  .text = "Local Lights" },
};

static const struct ui_dropdown_item light_src_band_items[] = {
    { .id = 1, .text = "Default" },
    { .id = 2, .text = "Off"     },
    { .id = 3, .text = "2 Bands" },
    { .id = 4, .text = "3 Bands" },
    { .id = 5, .text = "4 Bands" },
    { .id = 6, .text = "5 Bands" },
    { .id = 7, .text = "6 Bands" },
};

static uint64_t light_bands_to_dropdown(uint8_t bands)
{
    return (bands >= 2U && bands <= map_light_max_bands) ? (uint64_t) bands : 1U;
}

static void light_amb_init_widgets(struct light_tool *lt)
{
    const struct map_light_env env = map_light_env_default();
    lt->ui.amb = (typeof(lt->ui.amb)) {
        .scroll = ui_scroll_new(ui_scroll_vert),
        .sec = {
            .amb = {
                .out = ui_section_w(.text = "Outdoor Ambient", .open = false, .id = "light_sec_amb_out"),
                .in  = ui_section_w(.text = "Indoor Ambient",  .open = false, .id = "light_sec_amb_in"),
            },
            .sun     = ui_section_w(.text = "Sun / Moon",      .open = false, .id = "light_sec_sun"),
            .shadows = ui_section_w(.text = "Shadows & AO",    .open = false, .id = "light_sec_shadows"),
            .tone    = ui_section_w(.text = "Tone & Style",    .open = false, .id = "light_sec_tone"),
        },
        .preset = {
            .list   = ui_dropdown(.placeholder = "Custom", .id = "light_preset"),
            .name   = ui_input(.placeholder = "Preset name...", .max_len = map_name_max, .id = "light_preset_name"),
            .save   = ui_button(.text = "Save", .icon = icon_file_save, .id = "light_preset_save", .tooltip = "Save current lighting as preset"),
            .manage = ui_button(.text = "Manage\xe2\x80\xa6", .icon = icon_settings, .id = "light_preset_manage", .tooltip = "Manage lighting presets in Preferences"),
        },
        .amb = {
            .out = {
                .on        = ui_checkbox(.text = "On", .checked = env.ambient.out.enabled, .id = "light_amb_out_on"),
                .color     = ui_color(.value = env.ambient.out.color, .alpha = false, .show_hex = true, .palette = ui_color_palette_light, .id = "light_amb_out_color"),
                .intensity = ui_slider(.value = env.ambient.out.intensity, .min = 0.0, .max = (double) map_light_max_intensity, .step = 0.05, .precision = 2, .id = "light_amb_out_intensity"),
            },
            .in = {
                .on        = ui_checkbox(.text = "On", .checked = env.ambient.in.enabled, .id = "light_amb_in_on"),
                .color     = ui_color(.value = env.ambient.in.color, .alpha = false, .show_hex = true, .palette = ui_color_palette_light, .id = "light_amb_in_color"),
                .intensity = ui_slider(.value = env.ambient.in.intensity, .min = 0.0, .max = (double) map_light_max_intensity, .step = 0.05, .precision = 2, .id = "light_amb_in_intensity"),
            },
        },
        .sun = {
            .on        = ui_checkbox(.text = "On", .checked = env.sun.enabled, .id = "light_sun_on"),
            .color     = ui_color(.value = env.sun.color, .alpha = false, .show_hex = true, .palette = ui_color_palette_light, .id = "light_sun_color"),
            .intensity = ui_slider(.value = env.sun.intensity, .min = 0.0, .max = (double) map_light_max_intensity, .step = 0.05, .precision = 2, .id = "light_sun_intensity"),
            .indoor    = ui_slider(.value = env.sun.indoor, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_sun_indoor"),
            .azimuth   = ui_slider(.value = editor_rad_to_deg(env.sun.azimuth, true), .min = 0.0, .max = 360.0, .step = 1.0, .precision = 0, .unit = "\xc2\xb0", .id = "light_sun_azimuth"),
            .elevation = ui_slider(.value = locus_bound(editor_rad_to_deg(env.sun.elevation, false), 5.0, 89.0), .min = 5.0, .max = 89.0, .step = 1.0, .precision = 0, .unit = "\xc2\xb0", .id = "light_sun_elevation"),
            .softness  = ui_slider(.value = locus_bound(editor_rad_to_deg(env.sun.softness, false), 0.0, 45.0), .min = 0.0, .max = 45.0, .step = 0.5, .precision = 1, .unit = "\xc2\xb0", .id = "light_sun_softness"),
        },
        .shadows = {
            .hard_walls  = ui_checkbox(.text = "Hard Walls", .checked = env.shadows.hard_walls, .id = "light_hard_walls"),
            .obj_shadows = ui_checkbox(.text = "Object Shadows", .checked = env.shadows.obj_shadows, .id = "light_obj_shadows"),
            .smooth_objs = ui_checkbox(.text = "Smooth", .checked = env.shadows.smooth_obj_edges, .id = "light_smooth_objs"),
            .soft_objs   = ui_checkbox(.text = "Soft Penumbra", .checked = env.shadows.soft_obj_shadows, .id = "light_soft_objs"),
            .denoise     = ui_checkbox(.text = "Denoise", .checked = env.shadows.denoise_shadows, .id = "light_denoise_objs"),
        },
        .ao = {
            .on       = ui_checkbox(.text = "On", .checked = env.ao.enabled, .id = "light_ao_on"),
            .radius   = ui_slider(.value = env.ao.radius, .min = 0.0, .max = 4.0, .step = 0.05, .precision = 2, .unit = "g", .id = "light_ao_radius"),
            .strength = ui_slider(.value = env.ao.strength, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_ao_strength"),
        },
        .grade = {
            .exposure = ui_slider(.value = env.grade.exposure, .min = (double) map_light_min_exposure, .max = (double) map_light_max_exposure, .step = 0.05, .precision = 2, .id = "light_exposure"),
            .knee     = ui_slider(.value = env.grade.knee, .min = (double) map_light_min_knee, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_knee"),
            .shadow   = {
                .desat = ui_slider(.value = env.grade.shadow_desat, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_shadow_desat"),
                .floor = ui_slider(.value = env.grade.shadow_floor, .min = 0.0, .max = (double) map_light_max_shadow_floor, .step = 0.01, .precision = 2, .id = "light_shadow_floor"),
            },
            .bands    = {
                .count = ui_dropdown(.items = light_band_items, .len = array_len(light_band_items), .selected = light_bands_to_dropdown(env.grade.bands), .id = "light_style_bands"),
                .scope = ui_dropdown(.items = light_band_scope_items, .len = array_len(light_band_scope_items), .selected = (uint64_t) env.grade.scope + 1U, .id = "light_band_scope"),
                .soft  = ui_slider(.value = env.grade.band_soft, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_band_soft"),
            },
        },
    };
}

static void light_amb_build_layout(struct light_tool *lt)
{
    auto ui = &lt->ui.amb;
    ui_col(.gap = ui_gap_xs, .w = ui_grow(1), .h = ui_grow(1),
           .hidden = true, .scroll = &ui->scroll, .handle = &lt->nodes.ambiance)
    {
        ui_form(editor_st.panel.lbl_w.light, .gap_y = ui_gap_xs) {
            ui_field("Preset", &ui->preset.list);
        }
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&ui->preset.name, .w = ui_grow(1));
            ui_item(&ui->preset.save);
        }
        ui_item(&ui->preset.manage, .w = ui_grow(1));
        ui_rule();

        ui_section(&ui->sec.amb.out, .gap = ui_gap_xs,
                .help = "Base sky/environment light applied to open areas outside roofed polygons. Turn off or set brightness to 0 for pitch-black darkness.")
        {
            ui_form(editor_st.panel.lbl_w.light, .gap_y = ui_gap_xs, .help_col = true) {
                ui_field("Enabled",    &ui->amb.out.on);
                ui_field("Color",      &ui->amb.out.color);
                ui_field("Brightness", &ui->amb.out.intensity);
            }
        }
        ui_rule();

        ui_section(&ui->sec.amb.in, .gap = ui_gap_xs,
                .help = "Base fill light inside areas marked Roofed, letting interiors stay dimly lit or dark independently of outdoor sky light.")
        {
            ui_form(editor_st.panel.lbl_w.light, .gap_y = ui_gap_xs, .help_col = true) {
                ui_field("Enabled",    &ui->amb.in.on);
                ui_field("Color",      &ui->amb.in.color);
                ui_field("Brightness", &ui->amb.in.intensity);
            }
        }
        ui_rule();

        ui_section(&ui->sec.sun, .gap = ui_gap_xs,
                .help = "Directional global light casting parallel shadows across outdoor areas; blocked by roofed polygons.")
        {
            ui_form(editor_st.panel.lbl_w.light, .gap_y = ui_gap_xs, .help_col = true) {
                ui_field("Enabled",   &ui->sun.on);
                ui_field("Color",     &ui->sun.color);
                ui_field("Intensity", &ui->sun.intensity);
                ui_field("Indoor",    &ui->sun.indoor,
                        .help = "Multiplier for sunlight or moonlight entering roofed interiors through windows and doors (0.00 = blocked indoors, 1.00 = full outdoor strength).");
                ui_field("Azimuth",   &ui->sun.azimuth,
                        .help = "Compass direction sunlight travels across the map in degrees.");
                ui_field("Elevation", &ui->sun.elevation,
                        .help = "Height of the sun or moon above the horizon; low angles cast long dramatic shadows.");
                ui_field("Softness",  &ui->sun.softness,
                        .help = "Angular size of the sun/moon disc; larger values soften outdoor shadows.");
            }
        }
        ui_rule();

        ui_section(&ui->sec.shadows, .gap = ui_gap_xs) {
            ui_form(editor_st.panel.lbl_w.light, .gap_y = ui_gap_xs) {
                ui_field("Walls",     &ui->shadows.hard_walls,
                        .help = "Switches wall shadows from soft area-light penumbras to crisp single-ray hard edges (slightly faster on GPU).");
                ui_field("Objects",   &ui->shadows.obj_shadows,
                        .help = "Casts 2.5D shadows from visible printable layers whose shadow height is above 0.");
                ui_field("Edges",     &ui->shadows.smooth_objs,
                        .help = "Pre-blurs and thresholds object silhouettes before height stamping to remove jagged painted sprite fringes and shadow streaks.");
                ui_field("",          &ui->shadows.soft_objs,
                        .help = "Traces 5 stratified rays per light for soft, wide horizontal object penumbras. Enabled by default; turning off gives sharper shadows at lower GPU cost.");
                ui_field("Lightmap",  &ui->shadows.denoise,
                        .help = "Applies a 2-pass edge-aware bilateral blur to the HDR lightmap, smoothing soft-shadow grain without bleeding across walls or object heights (moderate GPU cost).");
                ui_field("AO",        &ui->ao.on,
                        .help = "Darkens crevices where walls and tall objects meet the floor to ground props in the scene.");
                ui_field("Radius",    &ui->ao.radius,
                        .help = "World-space reach in grid cells for contact ambient occlusion darkening around walls and tall objects.");
                ui_field("Strength",  &ui->ao.strength,
                        .help = "Maximum ambient darkening applied inside wall and object contact crevices.");
            }
        }
        ui_rule();

        ui_section(&ui->sec.tone, .gap = ui_gap_xs) {
            ui_form(editor_st.panel.lbl_w.light, .gap_y = ui_gap_xs) {
                ui_field("Exposure",     &ui->grade.exposure,
                        .help = "Overall brightness multiplier applied to the lit scene before highlight compression.");
                ui_field("Highlights",   &ui->grade.knee,
                        .help = "Soft-shoulder knee controlling when bright overlapping lights begin rolling off (lower values preserve saturated highlights; 1.00 = hard clamp).");
                ui_field("Desaturation", &ui->grade.shadow.desat,
                        .help = "Purkinje effect that desaturates and cool-tints deep shadows while keeping brightly lit areas vivid\xe2\x80\x94ideal for night, moonlight, and dungeon moods.");
                ui_field("Shadow Floor", &ui->grade.shadow.floor,
                        .help = "Minimum light floor kept in deep shadows so grid lines and floor textures stay readable even in unlit corners.");
                ui_field("Style Bands",  &ui->grade.bands.count,
                        .help = "Quantizes light falloff into cel/watercolor tiers while keeping floor textures sharp (Off = smooth continuous lighting).");
                ui_field("Band Scope",   &ui->grade.bands.scope,
                        .help = "Where global Style Bands apply.\nAll: entire lit scene.\nIndoors: roofed areas only, leaving outdoors smooth.\nLocal Lights: individual light sources only (Sun/Moon and ambient stay smooth).");
                ui_field("Band Soft",    &ui->grade.bands.soft,
                        .help = "Transition width between style bands (0.00 = crisp cel-shaded rings, 1.00 = soft watercolor washes). Applies to both global and per-light bands.");
            }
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
            uint64_t id = light_user_preset_base + (uint64_t) i;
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

static void light_amb_sync_rgb_src(
        struct ui_checkbox *on, struct ui_color *col, struct ui_slider *intensity,
        bool enabled, struct rgba color, float intens)
{
    ui_checkbox_set_checked(on, enabled);
    if (!enabled && ui_color_is_open(col))
        ui_color_close_popup();
    if (!ui_color_is_open(col))
        ui_color_set(col, color);
    if (!ui_capture_is(&intensity->w))
        ui_slider_set(intensity, (double) intens);
    ui_widget_disabled(col, !enabled);
    ui_widget_disabled(intensity, !enabled);
}

static void light_amb_sync(struct light_tool *lt, const struct map_level *lvl)
{
    if (!lvl) return;
    const struct map_light_env *env = &lvl->lighting;
    auto ui = &lt->ui.amb;

    light_amb_sync_presets(lt, env);
    light_amb_sync_save_btn(lt);

    light_amb_sync_rgb_src(
            &ui->amb.out.on, &ui->amb.out.color, &ui->amb.out.intensity,
            env->ambient.out.enabled, env->ambient.out.color, env->ambient.out.intensity);
    light_amb_sync_rgb_src(
            &ui->amb.in.on, &ui->amb.in.color, &ui->amb.in.intensity,
            env->ambient.in.enabled, env->ambient.in.color, env->ambient.in.intensity);
    light_amb_sync_rgb_src(
            &ui->sun.on, &ui->sun.color, &ui->sun.intensity,
            env->sun.enabled, env->sun.color, env->sun.intensity);

    if (!ui_capture_is(&ui->sun.indoor.w))
        ui_slider_set(&ui->sun.indoor, (double) env->sun.indoor);
    if (!ui_capture_is(&ui->sun.azimuth.w))
        ui_slider_set(&ui->sun.azimuth, editor_rad_to_deg(env->sun.azimuth, true));
    if (!ui_capture_is(&ui->sun.elevation.w))
        ui_slider_set(&ui->sun.elevation, locus_bound(
                editor_rad_to_deg(env->sun.elevation, false), 5.0, 89.0));
    if (!ui_capture_is(&ui->sun.softness.w))
        ui_slider_set(&ui->sun.softness, locus_bound(
                editor_rad_to_deg(env->sun.softness, false), 0.0, 45.0));
    ui_widget_disabled(&ui->sun.indoor, !env->sun.enabled);
    ui_widget_disabled(&ui->sun.azimuth, !env->sun.enabled);
    ui_widget_disabled(&ui->sun.elevation, !env->sun.enabled);
    ui_widget_disabled(&ui->sun.softness, !env->sun.enabled);

    ui_checkbox_set_checked(&ui->shadows.hard_walls, env->shadows.hard_walls);
    ui_checkbox_set_checked(&ui->shadows.obj_shadows, env->shadows.obj_shadows);
    ui_checkbox_set_checked(&ui->shadows.smooth_objs, env->shadows.smooth_obj_edges);
    ui_checkbox_set_checked(&ui->shadows.soft_objs, env->shadows.soft_obj_shadows);
    ui_checkbox_set_checked(&ui->shadows.denoise, env->shadows.denoise_shadows);
    ui_widget_disabled(&ui->shadows.smooth_objs, !env->shadows.obj_shadows);
    ui_widget_disabled(&ui->shadows.soft_objs, !env->shadows.obj_shadows);

    ui_checkbox_set_checked(&ui->ao.on, env->ao.enabled);
    if (!ui_capture_is(&ui->ao.radius.w))
        ui_slider_set(&ui->ao.radius, (double) env->ao.radius);
    if (!ui_capture_is(&ui->ao.strength.w))
        ui_slider_set(&ui->ao.strength, (double) env->ao.strength);
    ui_widget_disabled(&ui->ao.radius, !env->ao.enabled);
    ui_widget_disabled(&ui->ao.strength, !env->ao.enabled);

    if (!ui_capture_is(&ui->grade.exposure.w))
        ui_slider_set(&ui->grade.exposure, (double) env->grade.exposure);
    if (!ui_capture_is(&ui->grade.knee.w))
        ui_slider_set(&ui->grade.knee, (double) env->grade.knee);
    if (!ui_capture_is(&ui->grade.shadow.desat.w))
        ui_slider_set(&ui->grade.shadow.desat, (double) env->grade.shadow_desat);
    if (!ui_capture_is(&ui->grade.shadow.floor.w))
        ui_slider_set(&ui->grade.shadow.floor, (double) env->grade.shadow_floor);
    (void) ui_dropdown_select(&ui->grade.bands.count, light_bands_to_dropdown(env->grade.bands));
    (void) ui_dropdown_select(&ui->grade.bands.scope, (uint64_t) env->grade.scope + 1U);
    ui_widget_disabled(&ui->grade.bands.scope, env->grade.bands < 2U);
    if (!ui_capture_is(&ui->grade.bands.soft.w))
        ui_slider_set(&ui->grade.bands.soft, (double) env->grade.band_soft);
}

struct light_amb_ctx
{
    map_id lvl_id;
    struct map_light_env env;
};

static void light_amb_poll_checkbox(
        struct ui_checkbox *cb, struct light_amb_ctx *ctx, bool *dst, struct str label)
{
    if (!ui_checkbox_event(cb)) return;
    *dst = ui_checkbox_checked(cb);
    (void) session_set_level_lighting(ctx->lvl_id, &ctx->env, label, 0);
}

static void light_amb_poll_slider(
        struct ui_slider *sl, struct light_amb_ctx *ctx,
        float *dst, struct str label, uint64_t ckey)
{
    enum ui_slider_ev ev = ui_slider_poll(sl);
    if (ev & ui_slider_ev_changed) {
        *dst = ui_slider_f32(sl);
        (void) session_set_level_lighting(ctx->lvl_id, &ctx->env, label, ckey);
    }
    if (ev & ui_slider_ev_done) session_coalesce_break();
}

static void light_amb_poll_angle(
        struct ui_slider *sl, struct light_amb_ctx *ctx,
        float *dst, double min_deg, double max_deg,
        struct str label, uint64_t ckey)
{
    enum ui_slider_ev ev = ui_slider_poll(sl);
    if (ev & ui_slider_ev_changed) {
        double v = ui_slider_value(sl);
        if (max_deg >= 360.0 && v >= 360.0) v = 0.0;
        *dst = (float) editor_deg_to_rad(locus_bound(v, min_deg, max_deg));
        (void) session_set_level_lighting(ctx->lvl_id, &ctx->env, label, ckey);
    }
    if (ev & ui_slider_ev_done) session_coalesce_break();
}

static void light_amb_poll_color(
        struct ui_color *col, struct light_amb_ctx *ctx,
        struct rgba *dst, struct str label, uint64_t ckey)
{
    enum ui_color_ev ev = ui_color_poll(col);
    if (ev & ui_color_ev_changed) {
        *dst = ui_color_value(col);
        (void) session_set_level_lighting(ctx->lvl_id, &ctx->env, label, ckey);
    }
    if (ev & ui_color_ev_done) session_coalesce_break();
}

static void light_amb_apply_preset(struct light_tool *lt, map_id lvl_id)
{
    uint64_t sel = ui_dropdown_selected(&lt->ui.amb.preset.list);
    const struct map_light_env *next = nullptr;
    if (sel > 0 && sel < map_light_preset_len) {
        const struct map_light_preset *b = map_light_preset_get((enum map_light_preset_id) sel);
        if (b) next = &b->env;
    }
    else if (sel >= light_user_preset_base) {
        size_t ix = (size_t) (sel - light_user_preset_base);
        const struct map_light_preset_cfg *cfg = session_light_presets();
        if (cfg && ix < cfg->user.len) next = &cfg->user.v[ix].env;
    }
    if (next)
        (void) session_set_level_lighting(lvl_id, next, str_lit("Apply Lighting Preset"), 0);
}

static void light_amb_save_preset(struct light_tool *lt, const struct map_level *lvl)
{
    struct str nm = str_trim(ui_input_str(&lt->ui.amb.preset.name));
    if (!map_valid_name(nm) || map_light_preset_is_builtin_name(nm)) return;

    struct map_light_preset_def def = {
        .name = strbuf_from(nm),
        .env = lvl->lighting,
    };
    if (session_upsert_light_preset(&def)) {
        chrome_log(st_info, "Saved lighting preset \"%.*s\"", str_fmt(nm));
        ui_input_set_str(&lt->ui.amb.preset.name, str_nil());
        light_amb_sync_presets(lt, &lvl->lighting);
        light_amb_sync_save_btn(lt);
    }
    map_light_preset_def_free(&def);
}

static void light_amb_event(struct light_tool *lt)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    auto ui = &lt->ui.amb;
    if ((!ui_section_open(&ui->sec.amb.out) && ui_color_is_open(&ui->amb.out.color)) ||
        (!ui_section_open(&ui->sec.amb.in) && ui_color_is_open(&ui->amb.in.color)) ||
        (!ui_section_open(&ui->sec.sun) && ui_color_is_open(&ui->sun.color)))
    {
        ui_color_close_popup();
    }

    if (ui_dropdown_event(&ui->preset.list))
        light_amb_apply_preset(lt, lvl->id);
    if (ui_input_poll(&ui->preset.name) & ui_input_ev_changed)
        light_amb_sync_save_btn(lt);
    if (ui_button_event(&ui->preset.save))
        light_amb_save_preset(lt, lvl);
    if (ui_button_event(&ui->preset.manage))
        chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_light_presets);

    struct light_amb_ctx ctx = { .lvl_id = lvl->id, .env = lvl->lighting };
    light_amb_poll_checkbox(&ui->amb.out.on, &ctx, &ctx.env.ambient.out.enabled, str_lit("Outdoor Ambient"));
    light_amb_poll_color(&ui->amb.out.color, &ctx, &ctx.env.ambient.out.color, str_lit("Outdoor Ambient Color"), light_ckey_amb_out_col);
    light_amb_poll_slider(&ui->amb.out.intensity, &ctx, &ctx.env.ambient.out.intensity, str_lit("Outdoor Brightness"), light_ckey_amb_out_int);

    light_amb_poll_checkbox(&ui->amb.in.on, &ctx, &ctx.env.ambient.in.enabled, str_lit("Indoor Ambient"));
    light_amb_poll_color(&ui->amb.in.color, &ctx, &ctx.env.ambient.in.color, str_lit("Indoor Ambient Color"), light_ckey_amb_in_col);
    light_amb_poll_slider(&ui->amb.in.intensity, &ctx, &ctx.env.ambient.in.intensity, str_lit("Indoor Brightness"), light_ckey_amb_in_int);

    light_amb_poll_checkbox(&ui->sun.on, &ctx, &ctx.env.sun.enabled, str_lit("Toggle Sun"));
    light_amb_poll_color(&ui->sun.color, &ctx, &ctx.env.sun.color, str_lit("Sun Color"), light_ckey_sun_col);
    light_amb_poll_slider(&ui->sun.intensity, &ctx, &ctx.env.sun.intensity, str_lit("Sun Intensity"), light_ckey_sun_int);
    light_amb_poll_slider(&ui->sun.indoor, &ctx, &ctx.env.sun.indoor, str_lit("Indoor Sun"), light_ckey_sun_indoor);
    light_amb_poll_angle(&ui->sun.azimuth, &ctx, &ctx.env.sun.azimuth, 0.0, 360.0, str_lit("Sun Azimuth"), light_ckey_sun_az);
    light_amb_poll_angle(&ui->sun.elevation, &ctx, &ctx.env.sun.elevation, 5.0, 89.0, str_lit("Sun Elevation"), light_ckey_sun_el);
    light_amb_poll_angle(&ui->sun.softness, &ctx, &ctx.env.sun.softness, 0.0, 45.0, str_lit("Sun Softness"), light_ckey_sun_soft);

    light_amb_poll_checkbox(&ui->shadows.hard_walls, &ctx, &ctx.env.shadows.hard_walls, str_lit("Hard Walls"));
    light_amb_poll_checkbox(&ui->shadows.obj_shadows, &ctx, &ctx.env.shadows.obj_shadows, str_lit("Object Shadows"));
    light_amb_poll_checkbox(&ui->shadows.smooth_objs, &ctx, &ctx.env.shadows.smooth_obj_edges, str_lit("Smooth Object Edges"));
    light_amb_poll_checkbox(&ui->shadows.soft_objs, &ctx, &ctx.env.shadows.soft_obj_shadows, str_lit("Soft Object Shadows"));
    light_amb_poll_checkbox(&ui->shadows.denoise, &ctx, &ctx.env.shadows.denoise_shadows, str_lit("Denoise Shadows"));
    light_amb_poll_checkbox(&ui->ao.on, &ctx, &ctx.env.ao.enabled, str_lit("Contact AO"));
    light_amb_poll_slider(&ui->ao.radius, &ctx, &ctx.env.ao.radius, str_lit("AO Radius"), light_ckey_ao_rad);
    light_amb_poll_slider(&ui->ao.strength, &ctx, &ctx.env.ao.strength, str_lit("AO Strength"), light_ckey_ao_str);

    light_amb_poll_slider(&ui->grade.exposure, &ctx, &ctx.env.grade.exposure, str_lit("Exposure"), light_ckey_exposure);
    light_amb_poll_slider(&ui->grade.knee, &ctx, &ctx.env.grade.knee, str_lit("Highlights"), light_ckey_knee);
    light_amb_poll_slider(&ui->grade.shadow.desat, &ctx, &ctx.env.grade.shadow_desat, str_lit("Shadow Desaturation"), light_ckey_shadow_desat);
    light_amb_poll_slider(&ui->grade.shadow.floor, &ctx, &ctx.env.grade.shadow_floor, str_lit("Shadow Floor"), light_ckey_shadow_floor);
    if (ui_dropdown_event(&ui->grade.bands.count)) {
        uint64_t sel = ui_dropdown_selected(&ui->grade.bands.count);
        ctx.env.grade.bands = (sel >= 2U && sel <= map_light_max_bands) ? (uint8_t) sel : 0U;
        (void) session_set_level_lighting(lvl->id, &ctx.env, str_lit("Style Bands"), 0);
    }
    if (ui_dropdown_event(&ui->grade.bands.scope)) {
        uint64_t sel = ui_dropdown_selected(&ui->grade.bands.scope);
        if (sel >= 1U && sel <= (uint64_t) map_light_bands_scope_len) {
            ctx.env.grade.scope = (enum map_light_band_scope) (sel - 1U);
            (void) session_set_level_lighting(lvl->id, &ctx.env, str_lit("Band Scope"), 0);
        }
    }
    light_amb_poll_slider(&ui->grade.bands.soft, &ctx, &ctx.env.grade.band_soft, str_lit("Band Softness"), light_ckey_band_soft);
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

            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                if (ui_widget_valid(&r->slot.w)) ui_item(&r->slot);
                ui_item(&r->name, .w = ui_grow(1));
                ui_item(&r->h, .w = ui_px(96));
                ui_item(&r->inf);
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
            uint64_t ckey = light_ckey_layer_base + (uint32_t) i;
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
        .scroll = ui_scroll_new(ui_scroll_vert),
        .kind = {
            .point = ui_button(.text = "Point", .variant = ui_btn_toolbar, .toggle = true, .checked = true, .id = "light_kind_point"),
            .cone  = ui_button(.text = "Cone",  .variant = ui_btn_toolbar, .toggle = true, .id = "light_kind_cone"),
        },
        .enabled   = ui_checkbox(.text = "Enabled", .checked = def->enabled, .id = "light_enabled"),
        .z         = ui_slider(.value = def->z, .min = 0.0, .max = (double) map_light_max_z, .step = 0.1, .precision = 2, .unit = "g", .id = "light_z"),
        .radius    = ui_slider(.value = def->radius.outer, .min = (double) map_light_min_radius, .max = (double) map_light_max_radius, .step = 0.1, .precision = 2, .unit = "g", .id = "light_radius"),
        .core      = ui_slider(.value = def->radius.core, .min = 0.0, .max = (double) map_light_max_radius, .step = 0.1, .precision = 2, .unit = "g", .id = "light_core"),
        .falloff   = ui_dropdown(.items = light_falloff_items, .len = array_len(light_falloff_items), .selected = (uint64_t) def->falloff + 1U, .id = "light_falloff"),
        .bands     = ui_dropdown(.items = light_src_band_items, .len = array_len(light_src_band_items), .selected = (uint64_t) def->style_bands + 1U, .id = "light_src_bands"),
        .intensity = ui_slider(.value = def->intensity, .min = 0.0, .max = (double) map_light_max_intensity, .step = 0.05, .precision = 2, .id = "light_intensity"),
        .softness  = ui_slider(.value = def->radius.source, .min = 0.0, .max = 6.0, .step = 0.05, .precision = 2, .unit = "g", .id = "light_softness"),
        .color     = ui_color(.value = def->color.center, .alpha = false, .show_hex = true, .palette = ui_color_palette_light, .id = "light_color"),
        .edge      = {
            .on  = ui_checkbox(.text = "Rim", .checked = def->color.edge.a > 0, .id = "light_edge_on"),
            .col = ui_color(.value = def->color.center, .alpha = false, .show_hex = true, .palette = ui_color_palette_light, .id = "light_edge"),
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

            ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1),
                   .scroll = &s->scroll, .handle = &lt->nodes.sources)
            {
                ui_row(.w = ui_grow(1), .gap = 2, .pad = make_dim(2, 2), .align = ui_align_center,
                       .bg = ui_st.bg.well, .border = ui_st.border.base, .radius = ui_radius_ctrl)
                {
                    ui_item(&s->kind.point, .w = ui_grow(1));
                    ui_item(&s->kind.cone, .w = ui_grow(1));
                }
                ui_form(editor_st.panel.lbl_w.light, .gap_y = ui_gap_xs, .help_col = true) {
                    ui_field("State",      &s->enabled);
                    ui_field("Height (z)", &s->z,
                            .help = "Elevation above the floor in grid cells. Higher lights shine over low props and cast shorter shadows; press Shift+Wheel over a light to adjust.");
                    ui_field("Radius",     &s->radius,
                            .help = "Maximum horizontal reach of the light in grid cells. Alt+Wheel over a light adjusts radius directly.");
                    ui_field("Core",       &s->core,
                            .help = "Inner bright-light radius for tabletop bright/dim illumination zones (0 = single smooth zone).");
                    ui_field("Falloff",    &s->falloff,
                            .help = "Controls how quickly light fades from center to edge.\nSmooth: natural soft gradient.\nTabletop: wide bright zone with crisp roll-off.\nSharp: tight hotspot with rapid atmospheric fade.");
                    ui_field("Bands",      &s->bands,
                            .help = "Per-light stylized falloff bands (leaving Sun/Moon and object shadows smooth).\nDefault: follows Ambiance when Band Scope is Local Lights.\nOff: always smooth.\n2-6 Bands: forces concentric cel/watercolor light rings on this light.");
                    ui_field("Intensity",  &s->intensity,
                            .help = "Brightness multiplier for the light source. Values above 1.0 push into HDR highlights compressed by Tone & Style.");
                    ui_field("Softness",   &s->softness,
                            .help = "Physical size of the light emitter in grid cells. 0 produces razor-sharp shadows; larger values widen soft shadow penumbras.");
                    ui_field("Color",      &s->color);
                }
                ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center,
                       .hidden = true, .handle = &lt->nodes.edge_row)
                {
                    ui_item(&s->edge.on, .w = ui_px(editor_st.panel.lbl_w.light));
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&s->edge.col, .w = ui_grow(1));
                        ui_help("Optional secondary tint blended along the outer dim-light halo (for example, cool blue outer edge around a warm fire).");
                    }
                }
                ui_form(editor_st.panel.lbl_w.light, .gap_y = ui_gap_xs, .hidden = true,
                        .help_col = true, .handle = &lt->nodes.angle_row)
                {
                    ui_field("Angle", &s->angle);
                }
                ui_form(editor_st.panel.lbl_w.light, .gap_y = ui_gap_xs, .hidden = true,
                        .help_col = true, .handle = &lt->nodes.cone_rows)
                {
                    ui_field("Spread",    &s->spread,
                            .help = "Cone half-angle for directional spotlights and lanterns.");
                    ui_field("Edge Soft", &s->cone_soft,
                            .help = "Angular edge feathering along the sides of a directional light cone.");
                }
                ui_rule();
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&s->cookie.slot, .w = ui_grow(1));
                    ui_item(&s->cookie.clear);
                    ui_help("Projected RGB light pattern (window panes, stained glass, foliage canopy) tinted and rotated with the light.");
                }
            }

            light_amb_build_layout(lt);

            ui_col(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1),
                   .hidden = true, .handle = &lt->nodes.heights.tab)
            {
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_text("Layer shadow heights:", .variant = ui_label_caption);
                    ui_spacer();
                    ui_help("Each printable layer stamps its art into the 2.5D shadow height buffer. 0 = flat floor (casts no shadows); finite heights cast proportional shadows; \xe2\x88\x9e blocks all sunlight and elevated lights.");
                }
                ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_xs,
                       .pad = make_dim(4, 4), .bg = ui_st.bg.well,
                       .border = ui_st.border.base, .radius = ui_radius_ctrl,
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
        ui_slider_set(&s->radius, locus_bound(
                (double) src->radius.outer,
                (double) map_light_min_radius, (double) map_light_max_radius));

    s->core.max = (double) light_max_core(src->radius.outer);
    if (!ui_capture_is(&s->core.w))
        ui_slider_set(&s->core, locus_bound((double) src->radius.core, 0.0, s->core.max));
    (void) ui_dropdown_select(&s->falloff, (uint64_t) src->falloff + 1U);
    (void) ui_dropdown_select(&s->bands, (uint64_t) src->style_bands + 1U);
    if (!ui_capture_is(&s->intensity.w))
        ui_slider_set(&s->intensity, locus_bound((double) src->intensity, 0.0, (double) map_light_max_intensity));
    if (!ui_capture_is(&s->softness.w))
        ui_slider_set(&s->softness, locus_bound((double) src->radius.source, 0.0, 6.0));

    if (!ui_color_is_open(&s->color))
        ui_color_set(&s->color, src->color.center);

    bool show_edge_row = src->radius.core > 0.0f;
    bool edge_on = (src->color.edge.a > 0);
    if ((!show_edge_row || !edge_on) && ui_color_is_open(&s->edge.col))
        ui_color_close_popup();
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
