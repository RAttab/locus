/* lights.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// lighting preset spec & field loading
// -----------------------------------------------------------------------------

static const struct panels_prefs_tab_spec panels_prefs_lights_spec;

static inline double panels_prefs_light_rad_to_deg(float rad, bool wrap_360)
{
    double deg = (double) rad * (180.0 / f64_pi);
    if (!wrap_360) return deg;
    deg = fmod(deg, 360.0);
    if (deg < 0.0) deg += 360.0;
    if (deg >= 360.0) deg = 0.0;
    return deg;
}

static inline float panels_prefs_light_deg_to_rad(double deg)
{
    return (float) (deg * (f64_pi / 180.0));
}

static size_t panels_prefs_light_user_len(const struct panels_prefs *pr)
{
    return pr->draft.light_presets.user.len;
}

static void *panels_prefs_light_user_at(struct panels_prefs *pr, size_t ix)
{
    return &pr->draft.light_presets.user.v[ix];
}

static void panels_prefs_light_user_erase(struct panels_prefs *pr, size_t ix)
{
    map_light_preset_def_free(&pr->draft.light_presets.user.v[ix]);
    arr_erase(&pr->draft.light_presets.user, ix);
}

static bool panels_prefs_light_user_valid(const void *p)
{
    return map_light_preset_def_valid(p);
}

static struct panels_prefs_builtin panels_prefs_light_builtin_at(size_t ix)
{
    const struct map_light_preset *b = map_light_preset_at(ix);
    return b ? (struct panels_prefs_builtin) { .id = b->id, .label = b->label }
             : (struct panels_prefs_builtin) {0};
}

static struct str panels_prefs_light_builtin_label(uint8_t id)
{
    const struct map_light_preset *b = map_light_preset_get((enum map_light_preset_id) id);
    return b ? b->label : str_nil();
}

static uint8_t panels_prefs_light_builtin_find(struct str name)
{
    const struct map_light_preset *b = map_light_preset_find_any(name);
    return b ? (uint8_t) b->id : 0;
}

static void panels_prefs_set_light_fields_disabled(
        struct panels_prefs *pr, bool disabled)
{
    struct ui_widget *widgets[] = {
        &pr->ui.lights.name.w,
        &pr->ui.lights.amb.out.on.w,
        &pr->ui.lights.amb.out.color.w,
        &pr->ui.lights.amb.out.intensity.w,
        &pr->ui.lights.amb.in.on.w,
        &pr->ui.lights.amb.in.color.w,
        &pr->ui.lights.amb.in.intensity.w,
        &pr->ui.lights.sun.on.w,
        &pr->ui.lights.sun.color.w,
        &pr->ui.lights.sun.intensity.w,
        &pr->ui.lights.sun.indoor.w,
        &pr->ui.lights.sun.azimuth.w,
        &pr->ui.lights.sun.elevation.w,
        &pr->ui.lights.sun.softness.w,
        &pr->ui.lights.shadows.hard_walls.w,
        &pr->ui.lights.shadows.obj_shadows.w,
        &pr->ui.lights.shadows.smooth_objs.w,
        &pr->ui.lights.shadows.soft_objs.w,
        &pr->ui.lights.shadows.denoise.w,
        &pr->ui.lights.ao.on.w,
        &pr->ui.lights.ao.radius.w,
        &pr->ui.lights.ao.strength.w,
        &pr->ui.lights.grade.exposure.w,
        &pr->ui.lights.grade.knee.w,
        &pr->ui.lights.grade.shadow.desat.w,
        &pr->ui.lights.grade.shadow.floor.w,
        &pr->ui.lights.grade.bands.count.w,
        &pr->ui.lights.grade.bands.scope.w,
        &pr->ui.lights.grade.bands.soft.w,
    };
    for (size_t i = 0; i < array_len(widgets); ++i)
        ui_widget_disabled(widgets[i], disabled);
}

static void panels_prefs_sync_light_disabled(
        struct panels_prefs *pr, bool read_only, const struct map_light_env *env)
{
    auto ui = &pr->ui.lights;

    bool out_dis = read_only || !env->ambient.out.enabled;
    ui_widget_disabled(&ui->amb.out.color, out_dis);
    ui_widget_disabled(&ui->amb.out.intensity, out_dis);

    bool in_dis = read_only || !env->ambient.in.enabled;
    ui_widget_disabled(&ui->amb.in.color, in_dis);
    ui_widget_disabled(&ui->amb.in.intensity, in_dis);

    bool sun_dis = read_only || !env->sun.enabled;
    ui_widget_disabled(&ui->sun.color, sun_dis);
    ui_widget_disabled(&ui->sun.intensity, sun_dis);
    ui_widget_disabled(&ui->sun.indoor, sun_dis);
    ui_widget_disabled(&ui->sun.azimuth, sun_dis);
    ui_widget_disabled(&ui->sun.elevation, sun_dis);
    ui_widget_disabled(&ui->sun.softness, sun_dis);

    bool sub_dis = read_only || !env->shadows.obj_shadows;
    ui_widget_disabled(&ui->shadows.smooth_objs, sub_dis);
    ui_widget_disabled(&ui->shadows.soft_objs, sub_dis);

    bool ao_dis = read_only || !env->ao.enabled;
    ui_widget_disabled(&ui->ao.radius, ao_dis);
    ui_widget_disabled(&ui->ao.strength, ao_dis);

    ui_widget_disabled(&ui->grade.bands.scope, read_only || env->grade.bands < 2U);
}

static void panels_prefs_load_light_env(
        struct panels_prefs *pr, const struct map_light_env *env)
{
    auto ui = &pr->ui.lights;

    ui_checkbox_set_checked(&ui->amb.out.on, env->ambient.out.enabled);
    ui_color_set(&ui->amb.out.color, env->ambient.out.color);
    ui_slider_set(&ui->amb.out.intensity, (double) env->ambient.out.intensity);

    ui_checkbox_set_checked(&ui->amb.in.on, env->ambient.in.enabled);
    ui_color_set(&ui->amb.in.color, env->ambient.in.color);
    ui_slider_set(&ui->amb.in.intensity, (double) env->ambient.in.intensity);

    ui_checkbox_set_checked(&ui->sun.on, env->sun.enabled);
    ui_color_set(&ui->sun.color, env->sun.color);
    ui_slider_set(&ui->sun.intensity, (double) env->sun.intensity);
    ui_slider_set(&ui->sun.indoor, (double) env->sun.indoor);
    ui_slider_set(&ui->sun.azimuth, panels_prefs_light_rad_to_deg(env->sun.azimuth, true));
    ui_slider_set(&ui->sun.elevation, locus_bound(
            panels_prefs_light_rad_to_deg(env->sun.elevation, false), 5.0, 89.0));
    ui_slider_set(&ui->sun.softness, locus_bound(
            panels_prefs_light_rad_to_deg(env->sun.softness, false), 0.0, 45.0));

    ui_checkbox_set_checked(&ui->shadows.hard_walls, env->shadows.hard_walls);
    ui_checkbox_set_checked(&ui->shadows.obj_shadows, env->shadows.obj_shadows);
    ui_checkbox_set_checked(&ui->shadows.smooth_objs, env->shadows.smooth_obj_edges);
    ui_checkbox_set_checked(&ui->shadows.soft_objs, env->shadows.soft_obj_shadows);
    ui_checkbox_set_checked(&ui->shadows.denoise, env->shadows.denoise_shadows);

    ui_checkbox_set_checked(&ui->ao.on, env->ao.enabled);
    ui_slider_set(&ui->ao.radius, (double) env->ao.radius);
    ui_slider_set(&ui->ao.strength, (double) env->ao.strength);

    ui_slider_set(&ui->grade.exposure, (double) env->grade.exposure);
    ui_slider_set(&ui->grade.knee, (double) env->grade.knee);
    ui_slider_set(&ui->grade.shadow.desat, (double) env->grade.shadow_desat);
    ui_slider_set(&ui->grade.shadow.floor, (double) env->grade.shadow_floor);
    (void) ui_dropdown_select(&ui->grade.bands.count,
            (env->grade.bands >= 2U && env->grade.bands <= map_light_max_bands)
                ? (uint64_t) env->grade.bands : 1U);
    (void) ui_dropdown_select(&ui->grade.bands.scope, (uint64_t) env->grade.scope + 1U);
    ui_slider_set(&ui->grade.bands.soft, (double) env->grade.band_soft);
}

static void panels_prefs_load_light_fields(struct panels_prefs *pr)
{
    ui_color_close_for_panel(ui_modal_panel(&pr->modal));
    const struct map_light_preset_def *u = panels_prefs_tab_selected_user(
            &panels_prefs_lights_spec, pr);
    if (u) {
        ui_input_set_str(&pr->ui.lights.name, strbuf_str(&u->name));
        panels_prefs_set_light_fields_disabled(pr, false);
        panels_prefs_load_light_env(pr, &u->env);
        panels_prefs_sync_light_disabled(pr, false, &u->env);
    }
    else {
        pr->light.sel.is_user = false;
        if (pr->light.sel.builtin_id <= map_light_preset_nil ||
            pr->light.sel.builtin_id >= map_light_preset_len)
        {
            pr->light.sel.builtin_id = map_light_preset_default_id;
        }
        const struct map_light_preset *b = map_light_preset_get(
                (enum map_light_preset_id) pr->light.sel.builtin_id);
        assert(b);
        ui_input_set_str(&pr->ui.lights.name, b->label);
        panels_prefs_load_light_env(pr, &b->env);
        panels_prefs_set_light_fields_disabled(pr, true);
    }
    panels_prefs_tab_sync_btns(&panels_prefs_lights_spec, pr);
}


// -----------------------------------------------------------------------------
// lighting preset actions, events & validation
// -----------------------------------------------------------------------------

static void panels_prefs_add_light_preset(
        struct panels_prefs *pr, bool duplicate_selected)
{
    if (pr->draft.light_presets.user.len >= map_max_user_light_presets) return;

    locus_cleanup(map_light_preset_def_free) struct map_light_preset_def copy = {0};
    locus_cleanup(strbuf_free) struct strbuf name = {0};

    if (duplicate_selected) {
        const struct map_light_preset_def *u = panels_prefs_tab_selected_user(
                &panels_prefs_lights_spec, pr);
        copy = u ? map_light_preset_def_clone(u)
                 : map_light_preset_def_from_builtin(
                         (enum map_light_preset_id) pr->light.sel.builtin_id);
        panels_prefs_tab_make_copy_name(
                &panels_prefs_lights_spec, pr, strbuf_str(&copy.name), &name);
    }
    else {
        panels_prefs_tab_sync_default_name(&panels_prefs_lights_spec, pr);
        copy = map_light_preset_cfg_resolve_default(&pr->draft.light_presets);
        panels_prefs_make_unique_name(
                &panels_prefs_lights_spec, pr, str_lit("Custom Lighting"), &name);
    }

    strbuf_set(&copy.name, strbuf_str(&name));
    copy.builtin = false;
    arr_push(&pr->draft.light_presets.user, copy);
    copy = (struct map_light_preset_def) {0};

    ui_scroll_to(&pr->ui.lights.scroll, 0, 0);
    panels_prefs_tab_finish_add(&panels_prefs_lights_spec, pr);
}

static_assert(offsetof(struct map_light_preset_def, name) == 0);
static const struct panels_prefs_tab_spec panels_prefs_lights_spec = {
    .off = {
        .state      = offsetof(struct panels_prefs, light),
        .ui         = offsetof(struct panels_prefs, ui.lights.tab),
        .def_name   = offsetof(struct panels_prefs, draft.light_presets.default_name),
        .name_input = offsetof(struct panels_prefs, ui.lights.name),
    },
    .user = {
        .max   = map_max_user_light_presets,
        .len   = panels_prefs_light_user_len,
        .at    = panels_prefs_light_user_at,
        .erase = panels_prefs_light_user_erase,
        .valid = panels_prefs_light_user_valid,
    },
    .builtin = {
        .len         = map_light_preset_len,
        .fallback_id = map_light_preset_default_id,
        .count       = map_light_preset_count,
        .at          = panels_prefs_light_builtin_at,
        .label       = panels_prefs_light_builtin_label,
        .find        = panels_prefs_light_builtin_find,
        .is_name     = map_light_preset_is_builtin_name,
    },
    .err = {
        .req     = "Lighting preset name required (1..128)",
        .builtin = "Lighting preset name conflicts with built-in",
        .invalid = "Invalid lighting preset parameters",
        .dup     = "Duplicate lighting preset name",
    },
    .fn = {
        .add         = panels_prefs_add_light_preset,
        .load_fields = panels_prefs_load_light_fields,
    },
};

static bool panels_prefs_event_light_amb(
        struct ui_checkbox *on, struct ui_color *col,
        struct ui_slider *intensity, struct map_light_amb *dst)
{
    bool changed = false;
    if (ui_checkbox_event(on)) {
        dst->enabled = ui_checkbox_checked(on);
        if (!dst->enabled && ui_color_is_open(col)) ui_color_close_popup();
        ui_widget_disabled(col, !dst->enabled);
        ui_widget_disabled(intensity, !dst->enabled);
        changed = true;
    }
    if (ui_color_event(col)) {
        dst->color = ui_color_value(col);
        changed = true;
    }
    if (ui_slider_event(intensity)) {
        dst->intensity = ui_slider_f32(intensity);
        changed = true;
    }
    return changed;
}

static bool panels_prefs_event_light_sun(
        struct panels_prefs *pr, struct map_light_env *env)
{
    bool changed = false;
    auto sun = &pr->ui.lights.sun;
    if (ui_checkbox_event(&sun->on)) {
        env->sun.enabled = ui_checkbox_checked(&sun->on);
        if (!env->sun.enabled && ui_color_is_open(&sun->color)) ui_color_close_popup();
        panels_prefs_sync_light_disabled(pr, false, env);
        changed = true;
    }
    if (ui_color_event(&sun->color)) {
        env->sun.color = ui_color_value(&sun->color);
        changed = true;
    }
    if (ui_slider_event(&sun->intensity)) {
        env->sun.intensity = ui_slider_f32(&sun->intensity);
        changed = true;
    }
    if (ui_slider_event(&sun->indoor)) {
        env->sun.indoor = ui_slider_f32(&sun->indoor);
        changed = true;
    }
    if (ui_slider_event(&sun->azimuth)) {
        double deg = ui_slider_value(&sun->azimuth);
        if (deg >= 360.0) {
            deg = 0.0;
            ui_slider_set(&sun->azimuth, 0.0);
        }
        env->sun.azimuth = panels_prefs_light_deg_to_rad(deg);
        changed = true;
    }
    if (ui_slider_event(&sun->elevation)) {
        env->sun.elevation = panels_prefs_light_deg_to_rad(
                locus_bound(ui_slider_value(&sun->elevation), 5.0, 89.0));
        changed = true;
    }
    if (ui_slider_event(&sun->softness)) {
        env->sun.softness = panels_prefs_light_deg_to_rad(
                locus_bound(ui_slider_value(&sun->softness), 0.0, 45.0));
        changed = true;
    }
    return changed;
}

static bool panels_prefs_event_light_fields(struct panels_prefs *pr)
{
    struct map_light_preset_def *u = panels_prefs_tab_selected_user(
            &panels_prefs_lights_spec, pr);
    if (!u) return false;

    bool changed = false;
    auto ui = &pr->ui.lights;
    enum ui_input_ev nev = ui_input_poll(&ui->name);
    if (nev & ui_input_ev_changed) changed = true;
    struct str nstr = ui_input_str(&ui->name);
    if (!str_eq(strbuf_str(&u->name), nstr)) {
        strbuf_set(&u->name, str_utf8_trunc(nstr, map_name_max));
        if (panels_prefs_tab_is_default_user(
                &panels_prefs_lights_spec, pr, pr->light.sel.user_ix))
        {
            panels_prefs_tab_sync_default_name(&panels_prefs_lights_spec, pr);
        }
        panels_prefs_tab_rebuild_list(&panels_prefs_lights_spec, pr, true);
    }

    changed |= panels_prefs_event_light_amb(
            &ui->amb.out.on, &ui->amb.out.color, &ui->amb.out.intensity,
            &u->env.ambient.out);
    changed |= panels_prefs_event_light_amb(
            &ui->amb.in.on, &ui->amb.in.color, &ui->amb.in.intensity,
            &u->env.ambient.in);
    changed |= panels_prefs_event_light_sun(pr, &u->env);

    const struct { struct ui_checkbox *cb; bool *dst; } checks[] = {
        { &ui->shadows.hard_walls,  &u->env.shadows.hard_walls       },
        { &ui->shadows.obj_shadows, &u->env.shadows.obj_shadows      },
        { &ui->shadows.smooth_objs, &u->env.shadows.smooth_obj_edges },
        { &ui->shadows.soft_objs,   &u->env.shadows.soft_obj_shadows },
        { &ui->shadows.denoise,     &u->env.shadows.denoise_shadows  },
        { &ui->ao.on,               &u->env.ao.enabled               },
    };
    for (size_t i = 0; i < array_len(checks); ++i) {
        if (!ui_checkbox_event(checks[i].cb)) continue;
        *checks[i].dst = ui_checkbox_checked(checks[i].cb);
        if (checks[i].cb == &ui->shadows.obj_shadows || checks[i].cb == &ui->ao.on)
            panels_prefs_sync_light_disabled(pr, false, &u->env);
        changed = true;
    }

    const struct { struct ui_slider *sl; float *dst; } sliders[] = {
        { &ui->ao.radius,          &u->env.ao.radius          },
        { &ui->ao.strength,        &u->env.ao.strength        },
        { &ui->grade.exposure,     &u->env.grade.exposure     },
        { &ui->grade.knee,         &u->env.grade.knee         },
        { &ui->grade.shadow.desat, &u->env.grade.shadow_desat },
        { &ui->grade.shadow.floor, &u->env.grade.shadow_floor },
        { &ui->grade.bands.soft,   &u->env.grade.band_soft    },
    };
    for (size_t i = 0; i < array_len(sliders); ++i) {
        if (!ui_slider_event(sliders[i].sl)) continue;
        *sliders[i].dst = ui_slider_f32(sliders[i].sl);
        changed = true;
    }
    if (ui_dropdown_event(&ui->grade.bands.count)) {
        uint64_t sel = ui_dropdown_selected(&ui->grade.bands.count);
        u->env.grade.bands = (sel >= 2U && sel <= map_light_max_bands)
            ? (uint8_t) sel : 0U;
        panels_prefs_sync_light_disabled(pr, false, &u->env);
        changed = true;
    }
    if (ui_dropdown_event(&ui->grade.bands.scope)) {
        uint64_t sel = ui_dropdown_selected(&ui->grade.bands.scope);
        if (sel >= 1U && sel <= (uint64_t) map_light_bands_scope_len) {
            u->env.grade.scope = (enum map_light_band_scope) (sel - 1U);
            changed = true;
        }
    }
    return changed;
}

static void panels_prefs_event_lights(struct panels_prefs *pr)
{
    bool changed = panels_prefs_tab_handle_events(&panels_prefs_lights_spec, pr);
    if (panels_prefs_event_light_fields(pr)) changed = true;
    if (changed) pr->save_err = nullptr;
}

static const char *panels_prefs_validate_lights(struct panels_prefs *pr)
{
    return panels_prefs_tab_validate(&panels_prefs_lights_spec, pr);
}


// -----------------------------------------------------------------------------
// layout build
// -----------------------------------------------------------------------------

static void panels_prefs_build_lights_tab(struct panels_prefs *pr)
{
    auto ui = &pr->ui.lights;
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node.lights) {
        panels_prefs_tab_build_toolbar(&ui->tab);
        ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&ui->tab.list, .w = ui_px(panels_st.prefs.list_w), .h = ui_grow(1));
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
                   .scroll = &ui->scroll) {
                ui_form(panels_st.prefs.lbl_w, .help_col = true) {
                    ui_field("Preset Name", &ui->name);
                }
                ui_rule();
                ui_header("Outdoor Ambient");
                ui_form(panels_st.prefs.lbl_w, .help_col = true) {
                    ui_field("Enabled",    &ui->amb.out.on);
                    ui_field("Color",      &ui->amb.out.color);
                    ui_field("Brightness", &ui->amb.out.intensity);
                }
                ui_rule();
                ui_header("Indoor Ambient");
                ui_form(panels_st.prefs.lbl_w, .help_col = true) {
                    ui_field("Enabled",    &ui->amb.in.on);
                    ui_field("Color",      &ui->amb.in.color);
                    ui_field("Brightness", &ui->amb.in.intensity);
                }
                ui_rule();
                ui_header("Sun / Moon");
                ui_form(panels_st.prefs.lbl_w, .help_col = true) {
                    ui_field("Enabled",   &ui->sun.on);
                    ui_field("Color",     &ui->sun.color);
                    ui_field("Intensity", &ui->sun.intensity);
                    ui_field("Indoor",    &ui->sun.indoor,
                            .help = "Multiplier for sunlight or moonlight entering roofed interiors through windows and doors (0.00 = blocked indoors, 1.00 = full outdoor strength).");
                    ui_field("Azimuth",   &ui->sun.azimuth);
                    ui_field("Elevation", &ui->sun.elevation);
                    ui_field("Softness",  &ui->sun.softness);
                }
                ui_rule();
                ui_header("Shadows");
                ui_form(panels_st.prefs.lbl_w) {
                    ui_field("Hard Walls",     &ui->shadows.hard_walls,
                            .help = "Switches wall shadows from soft area-light penumbras to crisp single-ray hard edges (slightly faster on GPU).");
                    ui_field("Object Shadows", &ui->shadows.obj_shadows,
                            .help = "Casts 2.5D shadows from visible printable layers whose shadow height is above 0.");
                    ui_text("Object Edges", .variant = ui_label_small);
                    ui_row(.gap = ui_gap_sm, .align = ui_align_center) {
                        ui_item(&ui->shadows.smooth_objs);
                        ui_item(&ui->shadows.soft_objs);
                        ui_help("Smooth pre-blurs painted sprite fringes before height stamping. Soft Penumbra traces 5 stratified rays per light for soft horizontal object shadows (enabled by default).");
                    }
                    ui_field("Lightmap",       &ui->shadows.denoise,
                            .help = "Applies a 2-pass edge-aware bilateral blur to the HDR lightmap, smoothing soft-shadow grain without bleeding across walls or object heights (moderate GPU cost).");
                }
                ui_rule();
                ui_header("Contact AO");
                ui_form(panels_st.prefs.lbl_w) {
                    ui_field("Enabled",  &ui->ao.on,
                            .help = "Darkens crevices where walls and tall objects meet the floor to ground props in the scene.");
                    ui_field("Radius",   &ui->ao.radius,
                            .help = "World-space reach in grid cells for contact ambient occlusion darkening around walls and tall objects.");
                    ui_field("Strength", &ui->ao.strength,
                            .help = "Maximum ambient darkening applied inside wall and object contact crevices.");
                }
                ui_rule();
                ui_header("Tone & Style");
                ui_form(panels_st.prefs.lbl_w) {
                    ui_field("Exposure",     &ui->grade.exposure,
                            .help = "Overall brightness multiplier applied to the lit scene before highlight compression.");
                    ui_field("Highlights",   &ui->grade.knee,
                            .help = "Soft-shoulder knee controlling when bright overlapping lights begin rolling off (lower values preserve saturated highlights; 1.00 = hard clamp).");
                    ui_field("Shadow Desat", &ui->grade.shadow.desat,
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
}
