/* lights.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// lighting preset selection & default tracking
// -----------------------------------------------------------------------------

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

static struct map_light_preset_def *panels_prefs_selected_user_light(
        struct panels_prefs *pr)
{
    if (!pr->light.sel.is_user ||
        pr->light.sel.user_ix >= pr->draft.light_presets.user.len)
        return nullptr;
    return &pr->draft.light_presets.user.v[pr->light.sel.user_ix];
}

static enum map_light_preset_id panels_prefs_effective_def_light_builtin(
        const struct panels_prefs *pr)
{
    if (pr->light.def.builtin_id > map_light_preset_nil &&
        pr->light.def.builtin_id < map_light_preset_len)
    {
        return pr->light.def.builtin_id;
    }
    return map_light_preset_default_id;
}

static bool panels_prefs_is_default_user_light(
        const struct panels_prefs *pr, size_t ix)
{
    return pr->light.def.is_user && pr->light.def.user_ix == ix;
}

static bool panels_prefs_is_default_builtin_light(
        const struct panels_prefs *pr, enum map_light_preset_id id)
{
    return !pr->light.def.is_user &&
        panels_prefs_effective_def_light_builtin(pr) == id;
}

static void panels_prefs_sync_light_default_name(struct panels_prefs *pr)
{
    if (pr->light.def.is_user &&
        pr->light.def.user_ix < pr->draft.light_presets.user.len)
    {
        struct str nm = str_trim(strbuf_str(
                &pr->draft.light_presets.user.v[pr->light.def.user_ix].name));
        strbuf_set(&pr->draft.light_presets.default_name, nm);
        return;
    }
    if (pr->light.def.builtin_id > map_light_preset_nil &&
        pr->light.def.builtin_id < map_light_preset_len)
    {
        const struct map_light_preset *b =
            map_light_preset_get(pr->light.def.builtin_id);
        if (b) {
            strbuf_set(&pr->draft.light_presets.default_name, b->label);
            return;
        }
    }
    strbuf_clear(&pr->draft.light_presets.default_name);
}

static void panels_prefs_sync_light_btns(struct panels_prefs *pr)
{
    bool can_add = pr->draft.light_presets.user.len < map_max_user_light_presets;
    const struct map_light_preset_def *u = panels_prefs_selected_user_light(pr);
    bool is_def = u
        ? panels_prefs_is_default_user_light(pr, pr->light.sel.user_ix)
        : panels_prefs_is_default_builtin_light(pr, pr->light.sel.builtin_id);
    bool has_sel = u ? (str_trim(strbuf_str(&u->name)).len > 0)
                     : (map_light_preset_get(pr->light.sel.builtin_id) != nullptr);

    ui_widget_disabled(&pr->ui.lights.add, !can_add);
    ui_widget_disabled(&pr->ui.lights.dup, !can_add);
    ui_widget_disabled(&pr->ui.lights.del, !u);
    ui_widget_disabled(&pr->ui.lights.def, !has_sel || is_def);
}

static void panels_prefs_rebuild_light_list(
        struct panels_prefs *pr, bool keep_scroll)
{
    uint64_t sel_id = pr->light.sel.is_user
        ? (uint64_t) (pr->light.sel.user_ix + 1U)
        : (panels_prefs_builtin_base + (uint64_t) pr->light.sel.builtin_id);

    ui_list_rebuild(&pr->ui.lights.list, sel_id, keep_scroll) {
        for (size_t i = 0; i < pr->draft.light_presets.user.len; ++i) {
            const struct map_light_preset_def *u = &pr->draft.light_presets.user.v[i];
            struct strbuf *sb = ui_list_add(&pr->ui.lights.list, (uint64_t) (i + 1U));
            if (panels_prefs_is_default_user_light(pr, i))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, strbuf_str(&u->name));
        }

        size_t n_builtin = map_light_preset_count();
        for (size_t i = 0; i < n_builtin; ++i) {
            const struct map_light_preset *b = map_light_preset_at(i);
            struct strbuf *sb = ui_list_add(
                    &pr->ui.lights.list, panels_prefs_builtin_base + (uint64_t) b->id);
            if (panels_prefs_is_default_builtin_light(pr, b->id))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, b->label);
        }
    }
    panels_prefs_sync_light_btns(pr);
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
        &pr->ui.lights.sun.azimuth.w,
        &pr->ui.lights.sun.elevation.w,
        &pr->ui.lights.sun.softness.w,
        &pr->ui.lights.shadows.hard_walls.w,
        &pr->ui.lights.shadows.obj_shadows.w,
        &pr->ui.lights.ao.on.w,
        &pr->ui.lights.ao.radius.w,
        &pr->ui.lights.ao.strength.w,
    };
    for (size_t i = 0; i < array_len(widgets); ++i)
        ui_widget_disabled(widgets[i], disabled);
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
    ui_slider_set(&ui->sun.azimuth, panels_prefs_light_rad_to_deg(env->sun.azimuth, true));
    ui_slider_set(&ui->sun.elevation, locus_bound(
            panels_prefs_light_rad_to_deg(env->sun.elevation, false), 5.0, 89.0));
    ui_slider_set(&ui->sun.softness, locus_bound(
            panels_prefs_light_rad_to_deg(env->sun.softness, false), 0.0, 25.0));

    ui_checkbox_set_checked(&ui->shadows.hard_walls, env->shadows.hard_walls);
    ui_checkbox_set_checked(&ui->shadows.obj_shadows, env->shadows.obj_shadows);

    ui_checkbox_set_checked(&ui->ao.on, env->ao.enabled);
    ui_slider_set(&ui->ao.radius, (double) env->ao.radius);
    ui_slider_set(&ui->ao.strength, (double) env->ao.strength);
}

static void panels_prefs_load_light_fields(struct panels_prefs *pr)
{
    ui_color_close_for_panel(ui_modal_panel(&pr->modal));
    const struct map_light_preset_def *u = panels_prefs_selected_user_light(pr);
    if (u) {
        ui_input_set_str(&pr->ui.lights.name, strbuf_str(&u->name));
        panels_prefs_set_light_fields_disabled(pr, false);
        panels_prefs_load_light_env(pr, &u->env);
    }
    else {
        pr->light.sel.is_user = false;
        if (pr->light.sel.builtin_id <= map_light_preset_nil ||
            pr->light.sel.builtin_id >= map_light_preset_len)
        {
            pr->light.sel.builtin_id = map_light_preset_default_id;
        }
        const struct map_light_preset *b = map_light_preset_get(pr->light.sel.builtin_id);
        assert(b);
        ui_input_set_str(&pr->ui.lights.name, b->label);
        panels_prefs_load_light_env(pr, &b->env);
        panels_prefs_set_light_fields_disabled(pr, true);
    }
    panels_prefs_sync_light_btns(pr);
}


// -----------------------------------------------------------------------------
// lighting preset actions, events & validation
// -----------------------------------------------------------------------------

static void panels_prefs_make_unique_light_name(
        const struct panels_prefs *pr, struct str base, struct strbuf *out)
{
    strbuf_set(out, str_utf8_trunc(base, map_name_max));
    if (!map_light_preset_is_builtin_name(strbuf_str(out)) &&
        !map_light_preset_cfg_find_user_c(&pr->draft.light_presets, strbuf_str(out)))
    {
        return;
    }

    for (unsigned n = 2; n < 1000; ++n) {
        struct str prefix = str_utf8_trunc(base, map_name_max - 6U);
        strbuf_setf(out, "%.*s %u", str_fmt(prefix), n);
        if (!map_light_preset_is_builtin_name(strbuf_str(out)) &&
            !map_light_preset_cfg_find_user_c(&pr->draft.light_presets, strbuf_str(out)))
        {
            return;
        }
    }
}

static void panels_prefs_add_light_preset(
        struct panels_prefs *pr, bool duplicate_selected)
{
    if (pr->draft.light_presets.user.len >= map_max_user_light_presets) return;

    locus_cleanup(map_light_preset_def_free) struct map_light_preset_def copy = {0};
    locus_cleanup(strbuf_free) struct strbuf name = {0};

    if (duplicate_selected) {
        const struct map_light_preset_def *u = panels_prefs_selected_user_light(pr);
        copy = u ? map_light_preset_def_clone(u)
                 : map_light_preset_def_from_builtin(pr->light.sel.builtin_id);
        locus_cleanup(strbuf_free) struct strbuf base = {0};
        struct str prefix = str_utf8_trunc(strbuf_str(&copy.name), map_name_max - 8U);
        strbuf_setf(&base, "%.*s Copy", str_fmt(prefix));
        panels_prefs_make_unique_light_name(pr, strbuf_str(&base), &name);
    }
    else {
        panels_prefs_sync_light_default_name(pr);
        copy = map_light_preset_cfg_resolve_default(&pr->draft.light_presets);
        panels_prefs_make_unique_light_name(pr, str_lit("Custom Lighting"), &name);
    }

    strbuf_set(&copy.name, strbuf_str(&name));
    copy.builtin = false;
    arr_push(&pr->draft.light_presets.user, copy);
    copy = (struct map_light_preset_def) {0};

    pr->light.sel.is_user = true;
    pr->light.sel.user_ix = pr->draft.light_presets.user.len - 1U;
    ui_scroll_to(&pr->ui.lights.scroll, 0, 0);
    panels_prefs_rebuild_light_list(pr, false);
    panels_prefs_load_light_fields(pr);
    ui_input_focus(&pr->ui.lights.name);
    ui_input_select_all(&pr->ui.lights.name);
}

static void panels_prefs_del_light_preset(struct panels_prefs *pr)
{
    if (!panels_prefs_selected_user_light(pr)) return;

    size_t ix = pr->light.sel.user_ix;
    map_light_preset_def_free(&pr->draft.light_presets.user.v[ix]);
    arr_erase(&pr->draft.light_presets.user, ix);

    if (pr->light.def.is_user) {
        if (pr->light.def.user_ix == ix)
            pr->light.def = (typeof(pr->light.def)) {0};
        else if (pr->light.def.user_ix > ix)
            pr->light.def.user_ix--;
    }
    panels_prefs_sync_light_default_name(pr);

    if (pr->draft.light_presets.user.len > 0) {
        if (pr->light.sel.user_ix >= pr->draft.light_presets.user.len)
            pr->light.sel.user_ix = pr->draft.light_presets.user.len - 1U;
    }
    else {
        pr->light.sel.is_user = false;
        pr->light.sel.builtin_id = panels_prefs_effective_def_light_builtin(pr);
    }

    panels_prefs_rebuild_light_list(pr, false);
    panels_prefs_load_light_fields(pr);
}

static void panels_prefs_set_default_light_preset(struct panels_prefs *pr)
{
    const struct map_light_preset_def *u = panels_prefs_selected_user_light(pr);
    if (u) {
        if (!str_trim(strbuf_str(&u->name)).len) return;
        pr->light.def = (typeof(pr->light.def)) {
            .is_user = true,
            .user_ix = pr->light.sel.user_ix,
        };
    }
    else {
        if (!map_light_preset_get(pr->light.sel.builtin_id)) return;
        pr->light.def = (typeof(pr->light.def)) {
            .builtin_id = pr->light.sel.builtin_id,
        };
    }
    panels_prefs_sync_light_default_name(pr);
    panels_prefs_rebuild_light_list(pr, true);
}

static bool panels_prefs_event_light_amb(
        struct ui_checkbox *on, struct ui_color *col,
        struct ui_slider *intensity, struct map_light_amb *dst)
{
    bool changed = false;
    if (ui_checkbox_event(on)) {
        dst->enabled = ui_checkbox_checked(on);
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
                locus_bound(ui_slider_value(&sun->softness), 0.0, 25.0));
        changed = true;
    }
    return changed;
}

static bool panels_prefs_event_light_fields(struct panels_prefs *pr)
{
    struct map_light_preset_def *u = panels_prefs_selected_user_light(pr);
    if (!u) return false;

    bool changed = false;
    auto ui = &pr->ui.lights;
    enum ui_input_ev nev = ui_input_poll(&ui->name);
    if (nev & ui_input_ev_changed) changed = true;
    struct str nstr = ui_input_str(&ui->name);
    if (!str_eq(strbuf_str(&u->name), nstr)) {
        strbuf_set(&u->name, str_utf8_trunc(nstr, map_name_max));
        if (panels_prefs_is_default_user_light(pr, pr->light.sel.user_ix))
            panels_prefs_sync_light_default_name(pr);
        panels_prefs_rebuild_light_list(pr, true);
    }

    changed |= panels_prefs_event_light_amb(
            &ui->amb.out.on, &ui->amb.out.color, &ui->amb.out.intensity,
            &u->env.ambient.out);
    changed |= panels_prefs_event_light_amb(
            &ui->amb.in.on, &ui->amb.in.color, &ui->amb.in.intensity,
            &u->env.ambient.in);
    changed |= panels_prefs_event_light_sun(pr, &u->env);

    if (ui_checkbox_event(&ui->shadows.hard_walls)) {
        u->env.shadows.hard_walls = ui_checkbox_checked(&ui->shadows.hard_walls);
        changed = true;
    }
    if (ui_checkbox_event(&ui->shadows.obj_shadows)) {
        u->env.shadows.obj_shadows = ui_checkbox_checked(&ui->shadows.obj_shadows);
        changed = true;
    }
    if (ui_checkbox_event(&ui->ao.on)) {
        u->env.ao.enabled = ui_checkbox_checked(&ui->ao.on);
        changed = true;
    }
    if (ui_slider_event(&ui->ao.radius)) {
        u->env.ao.radius = ui_slider_f32(&ui->ao.radius);
        changed = true;
    }
    if (ui_slider_event(&ui->ao.strength)) {
        u->env.ao.strength = ui_slider_f32(&ui->ao.strength);
        changed = true;
    }
    return changed;
}

static void panels_prefs_event_lights(struct panels_prefs *pr)
{
    bool changed = false;
    if (ui_button_event(&pr->ui.lights.add)) {
        panels_prefs_add_light_preset(pr, false);
        changed = true;
    }
    if (ui_button_event(&pr->ui.lights.dup)) {
        panels_prefs_add_light_preset(pr, true);
        changed = true;
    }
    if (ui_button_event(&pr->ui.lights.del)) {
        panels_prefs_del_light_preset(pr);
        changed = true;
    }
    if (ui_button_event(&pr->ui.lights.def)) {
        panels_prefs_set_default_light_preset(pr);
        changed = true;
    }

    uint64_t sel = ui_list_event(&pr->ui.lights.list);
    if (sel > 0) {
        changed = true;
        if (sel >= panels_prefs_builtin_base) {
            uint64_t bid = sel - panels_prefs_builtin_base;
            if (bid > map_light_preset_nil && bid < map_light_preset_len) {
                pr->light.sel.is_user = false;
                pr->light.sel.builtin_id = (enum map_light_preset_id) bid;
                panels_prefs_load_light_fields(pr);
            }
        }
        else if (sel <= pr->draft.light_presets.user.len) {
            pr->light.sel.is_user = true;
            pr->light.sel.user_ix = (size_t) (sel - 1U);
            panels_prefs_load_light_fields(pr);
        }
    }
    if (panels_prefs_event_light_fields(pr)) changed = true;
    if (changed) pr->save_err = nullptr;
}

static const char *panels_prefs_validate_lights(const struct panels_prefs *pr)
{
    for (size_t i = 0; i < pr->draft.light_presets.user.len; ++i) {
        const struct map_light_preset_def *u = &pr->draft.light_presets.user.v[i];
        struct str nm = str_trim(strbuf_str(&u->name));
        if (!map_valid_name(nm)) return "Lighting preset name required (1..128)";
        if (map_light_preset_is_builtin_name(nm))
            return "Lighting preset name conflicts with built-in";
        if (!map_light_preset_def_valid(u))
            return "Invalid lighting preset parameters";
        for (size_t j = 0; j < i; ++j) {
            if (str_eq_ci(nm, str_trim(strbuf_str(&pr->draft.light_presets.user.v[j].name))))
                return "Duplicate lighting preset name";
        }
    }
    return nullptr;
}

static void panels_prefs_open_lights(struct panels_prefs *pr)
{
    pr->light.def = (typeof(pr->light.def)) {0};

    struct str def = str_trim(strbuf_str(&pr->draft.light_presets.default_name));
    if (def.len) {
        bool matched_user = false;
        for (size_t i = 0; i < pr->draft.light_presets.user.len; ++i) {
            if (str_eq_ci(strbuf_str(&pr->draft.light_presets.user.v[i].name), def)) {
                pr->light.def.is_user = true;
                pr->light.def.user_ix = i;
                matched_user = true;
                break;
            }
        }
        if (!matched_user) {
            const struct map_light_preset *b = map_light_preset_find_any(def);
            if (b) pr->light.def.builtin_id = b->id;
        }
    }

    if (pr->light.def.is_user) {
        pr->light.sel = pr->light.def;
    }
    else {
        pr->light.sel = (typeof(pr->light.sel)) {
            .builtin_id = panels_prefs_effective_def_light_builtin(pr),
        };
    }

    ui_scroll_to(&pr->ui.lights.scroll, 0, 0);
    panels_prefs_rebuild_light_list(pr, false);
    panels_prefs_load_light_fields(pr);
}


// -----------------------------------------------------------------------------
// layout build
// -----------------------------------------------------------------------------

static void panels_prefs_build_lights_tab(struct panels_prefs *pr)
{
    auto ui = &pr->ui.lights;
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node.lights) {
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&ui->add);
            ui_item(&ui->dup);
            ui_item(&ui->del);
            ui_spacer();
            ui_item(&ui->def);
        }
        ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&ui->list, .w = ui_px(panels_prefs_list_w), .h = ui_grow(1));
            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
                   .scroll = &ui->scroll) {
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Preset Name", &ui->name);
                }
                ui_rule();
                ui_header("Outdoor Ambient");
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Enabled",    &ui->amb.out.on);
                    ui_field("Color",      &ui->amb.out.color);
                    ui_field("Brightness", &ui->amb.out.intensity);
                }
                ui_rule();
                ui_header("Indoor Ambient");
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Enabled",    &ui->amb.in.on);
                    ui_field("Color",      &ui->amb.in.color);
                    ui_field("Brightness", &ui->amb.in.intensity);
                }
                ui_rule();
                ui_header("Sun / Moon");
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Enabled",   &ui->sun.on);
                    ui_field("Color",     &ui->sun.color);
                    ui_field("Intensity", &ui->sun.intensity);
                    ui_field("Azimuth",   &ui->sun.azimuth);
                    ui_field("Elevation", &ui->sun.elevation);
                    ui_field("Softness",  &ui->sun.softness);
                }
                ui_rule();
                ui_header("Shadows");
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Hard Walls",     &ui->shadows.hard_walls);
                    ui_field("Object Shadows", &ui->shadows.obj_shadows);
                }
                ui_rule();
                ui_header("Contact AO");
                ui_form(panels_prefs_lbl_w) {
                    ui_field("Enabled",  &ui->ao.on);
                    ui_field("Radius",   &ui->ao.radius);
                    ui_field("Strength", &ui->ao.strength);
                }
            }
        }
    }
}
