/* light_preset.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// built-in lighting presets
// -----------------------------------------------------------------------------

static const struct map_light_preset map_light_presets[] = {
    {
        .id = map_light_preset_dawn,
        .key = str_lit("dawn"),
        .label = str_lit("Dawn"),
        .env = {
            .ambient = {
                .out = { .enabled = true, .color = { 168, 188, 232, 255 }, .intensity = 0.48f },
                .in  = { .enabled = true, .color = {  96,  80,  74, 255 }, .intensity = 0.28f },
            },
            .sun = {
                .enabled = true,
                .color = { 255, 196, 120, 255 },
                .intensity = 0.95f,
                .indoor = 0.65f,
                .azimuth = 0.45f,
                .elevation = 0.35f,
                .softness = 0.06f,
            },
            .shadows = {
                .hard_walls = false,
                .obj_shadows = true,
                .smooth_obj_edges = true,
                .soft_obj_shadows = true,
                .denoise_shadows = false,
            },
            .ao = { .enabled = true, .radius = 0.85f, .strength = 0.45f },
            .grade = { .exposure = 1.00f, .knee = 0.80f, .shadow_desat = 0.15f, .shadow_floor = 0.00f, .band_soft = map_light_default_band_soft, .bands = 0, .scope = map_light_bands_all },
        },
    },
    {
        .id = map_light_preset_day,
        .key = str_lit("day"),
        .label = str_lit("Day"),
        .env = {
            .ambient = {
                .out = { .enabled = true, .color = { 188, 212, 245, 255 }, .intensity = 0.58f },
                .in  = { .enabled = true, .color = { 104,  88,  80, 255 }, .intensity = 0.32f },
            },
            .sun = {
                .enabled = true,
                .color = { 255, 246, 224, 255 },
                .intensity = 1.15f,
                .indoor = 0.75f,
                .azimuth = 0.55f,
                .elevation = 0.85f,
                .softness = 0.04f,
            },
            .shadows = {
                .hard_walls = false,
                .obj_shadows = true,
                .smooth_obj_edges = true,
                .soft_obj_shadows = true,
                .denoise_shadows = false,
            },
            .ao = { .enabled = true, .radius = 0.85f, .strength = 0.45f },
            .grade = { .exposure = 1.00f, .knee = 0.80f, .shadow_desat = 0.00f, .shadow_floor = 0.00f, .band_soft = map_light_default_band_soft, .bands = 0, .scope = map_light_bands_all },
        },
    },
    {
        .id = map_light_preset_dusk,
        .key = str_lit("dusk"),
        .label = str_lit("Dusk"),
        .env = {
            .ambient = {
                .out = { .enabled = true, .color = { 166, 156, 224, 255 }, .intensity = 0.45f },
                .in  = { .enabled = true, .color = {  92,  74,  78, 255 }, .intensity = 0.26f },
            },
            .sun = {
                .enabled = true,
                .color = { 255, 148, 118, 255 },
                .intensity = 0.90f,
                .indoor = 0.65f,
                .azimuth = 2.65f,
                .elevation = 0.30f,
                .softness = 0.07f,
            },
            .shadows = {
                .hard_walls = false,
                .obj_shadows = true,
                .smooth_obj_edges = true,
                .soft_obj_shadows = true,
                .denoise_shadows = false,
            },
            .ao = { .enabled = true, .radius = 0.85f, .strength = 0.45f },
            .grade = { .exposure = 1.00f, .knee = 0.80f, .shadow_desat = 0.25f, .shadow_floor = 0.00f, .band_soft = map_light_default_band_soft, .bands = 0, .scope = map_light_bands_all },
        },
    },
    {
        .id = map_light_preset_night,
        .key = str_lit("night"),
        .label = str_lit("Night"),
        .env = {
            .ambient = {
                .out = { .enabled = true, .color = {  42,  58,  96, 255 }, .intensity = 0.25f },
                .in  = { .enabled = true, .color = {  22,  24,  32, 255 }, .intensity = 0.12f },
            },
            .sun = {
                .enabled = true,
                .color = { 182, 208, 255, 255 },
                .intensity = 0.35f,
                .indoor = 0.25f,
                .azimuth = 0.95f,
                .elevation = 0.65f,
                .softness = 0.05f,
            },
            .shadows = {
                .hard_walls = false,
                .obj_shadows = true,
                .smooth_obj_edges = true,
                .soft_obj_shadows = true,
                .denoise_shadows = false,
            },
            .ao = { .enabled = true, .radius = 0.90f, .strength = 0.55f },
            .grade = { .exposure = 1.00f, .knee = 0.80f, .shadow_desat = 0.45f, .shadow_floor = 0.02f, .band_soft = map_light_default_band_soft, .bands = 0, .scope = map_light_bands_all },
        },
    },
    {
        .id = map_light_preset_dungeon,
        .key = str_lit("dungeon"),
        .label = str_lit("Dungeon"),
        .env = {
            .ambient = {
                .out = { .enabled = true, .color = {  32,  38,  48, 255 }, .intensity = 0.15f },
                .in  = { .enabled = true, .color = {  28,  32,  40, 255 }, .intensity = 0.15f },
            },
            .sun = {
                .enabled = false,
                .color = { 255, 255, 255, 255 },
                .intensity = 0.0f,
                .indoor = 0.50f,
                .azimuth = 0.55f,
                .elevation = 0.85f,
                .softness = 0.04f,
            },
            .shadows = {
                .hard_walls = false,
                .obj_shadows = true,
                .smooth_obj_edges = true,
                .soft_obj_shadows = true,
                .denoise_shadows = false,
            },
            .ao = { .enabled = true, .radius = 1.00f, .strength = 0.60f },
            .grade = { .exposure = 1.05f, .knee = 0.75f, .shadow_desat = 0.30f, .shadow_floor = 0.02f, .band_soft = map_light_default_band_soft, .bands = 0, .scope = map_light_bands_all },
        },
    },
};
static_assert(array_len(map_light_presets) == map_light_preset_len - 1);

size_t map_light_preset_count(void)
{
    return array_len(map_light_presets);
}

const struct map_light_preset *map_light_preset_get(enum map_light_preset_id id)
{
    if (id <= map_light_preset_nil || id >= map_light_preset_len) return nullptr;
    return &map_light_presets[id - 1];
}

const struct map_light_preset *map_light_preset_at(size_t ix)
{
    if (ix >= array_len(map_light_presets)) return nullptr;
    return &map_light_presets[ix];
}

const struct map_light_preset *map_light_preset_find(struct str key)
{
    if (!key.len) return nullptr;
    for (size_t i = 0; i < array_len(map_light_presets); ++i) {
        if (str_eq_ci(key, map_light_presets[i].key))
            return &map_light_presets[i];
    }
    return nullptr;
}

const struct map_light_preset *map_light_preset_find_any(struct str name_or_key)
{
    if (!name_or_key.len) return nullptr;
    for (size_t i = 0; i < array_len(map_light_presets); ++i) {
        if (str_eq_ci(name_or_key, map_light_presets[i].key) ||
            str_eq_ci(name_or_key, map_light_presets[i].label))
        {
            return &map_light_presets[i];
        }
    }
    return nullptr;
}


// -----------------------------------------------------------------------------
// user lighting presets lifecycle
// -----------------------------------------------------------------------------

void map_light_preset_def_free(struct map_light_preset_def *def)
{
    if (!def) return;
    strbuf_free(&def->name);
    *def = (struct map_light_preset_def) {0};
}

void map_light_preset_def_arr_free(map_light_preset_def_arr *arr)
{
    if (!arr) return;
    for (size_t i = 0; i < arr->len; ++i)
        map_light_preset_def_free(&arr->v[i]);
    arr_free(arr);
}

struct map_light_preset_def map_light_preset_def_clone(
        const struct map_light_preset_def *src)
{
    assert(src);
    struct map_light_preset_def out = *src;
    out.name = strbuf_clone(&src->name);
    return out;
}

struct map_light_preset_def map_light_preset_def_from_builtin(
        enum map_light_preset_id id)
{
    const struct map_light_preset *p = map_light_preset_get(id);
    if (!p) p = map_light_preset_get(map_light_preset_default_id);
    assert(p);

    return (struct map_light_preset_def) {
        .name = strbuf_from(p->label),
        .env = p->env,
        .builtin = true,
    };
}

bool map_light_preset_is_builtin_name(struct str name)
{
    return map_light_preset_find_any(str_trim(name)) != nullptr;
}

bool map_light_preset_def_valid(const struct map_light_preset_def *def)
{
    if (!def) return false;
    struct str raw_name = strbuf_str(&def->name);
    if (!map_valid_name(raw_name) || !str_trim(raw_name).len) return false;
    return map_light_env_valid(&def->env);
}

bool map_light_preset_def_eq(
        const struct map_light_preset_def *a, const struct map_light_preset_def *b)
{
    if (!a || !b) return false;
    return map_light_env_eq(&a->env, &b->env);
}

void map_light_preset_cfg_free(struct map_light_preset_cfg *cfg)
{
    if (!cfg) return;
    strbuf_free(&cfg->default_name);
    map_light_preset_def_arr_free(&cfg->user);
    *cfg = (struct map_light_preset_cfg) {0};
}

void map_light_preset_cfg_copy(
        struct map_light_preset_cfg *dst, const struct map_light_preset_cfg *src)
{
    assert(dst && src);
    if (dst == src) return;

    map_light_preset_cfg_free(dst);
    dst->default_name = strbuf_clone(&src->default_name);
    arr_reserve(&dst->user, src->user.len);
    for (size_t i = 0; i < src->user.len; ++i)
        arr_push(&dst->user, map_light_preset_def_clone(&src->user.v[i]));
}

void map_light_preset_cfg_default(struct map_light_preset_cfg *out)
{
    assert(out);
    map_light_preset_cfg_free(out);
}

struct map_light_preset_def *map_light_preset_cfg_find_user(
        struct map_light_preset_cfg *cfg, struct str name)
{
    return (struct map_light_preset_def *) map_light_preset_cfg_find_user_c(cfg, name);
}

const struct map_light_preset_def *map_light_preset_cfg_find_user_c(
        const struct map_light_preset_cfg *cfg, struct str name)
{
    if (!cfg || !name.len) return nullptr;
    for (size_t i = 0; i < cfg->user.len; ++i) {
        if (str_eq_ci(strbuf_str(&cfg->user.v[i].name), name))
            return &cfg->user.v[i];
    }
    return nullptr;
}

struct map_light_preset_def map_light_preset_cfg_resolve_default(
        const struct map_light_preset_cfg *cfg)
{
    if (cfg && !strbuf_empty(&cfg->default_name)) {
        struct str def_name = strbuf_str(&cfg->default_name);
        const struct map_light_preset_def *u =
            map_light_preset_cfg_find_user_c(cfg, def_name);
        if (u) return map_light_preset_def_clone(u);

        const struct map_light_preset *p = map_light_preset_find_any(def_name);
        if (p) return map_light_preset_def_from_builtin(p->id);
    }
    return map_light_preset_def_from_builtin(map_light_preset_default_id);
}

bool map_light_preset_cfg_upsert(
        struct map_light_preset_cfg *cfg, const struct map_light_preset_def *def)
{
    assert(cfg && def);
    if (!map_light_preset_def_valid(def)) return false;

    struct str name = str_trim(strbuf_str(&def->name));
    if (!map_valid_name(name) || map_light_preset_is_builtin_name(name))
        return false;

    struct map_light_preset_def copy = map_light_preset_def_clone(def);
    strbuf_set(&copy.name, name);
    copy.builtin = false;

    struct map_light_preset_def *existing = map_light_preset_cfg_find_user(cfg, name);
    if (existing) {
        map_light_preset_def_free(existing);
        *existing = copy;
        return true;
    }

    if (cfg->user.len >= map_max_user_light_presets) {
        map_light_preset_def_free(&copy);
        return false;
    }
    arr_push(&cfg->user, copy);
    return true;
}

bool map_light_preset_cfg_remove(
        struct map_light_preset_cfg *cfg, struct str name)
{
    assert(cfg);
    if (!name.len) return false;

    for (size_t i = 0; i < cfg->user.len; ++i) {
        if (!str_eq_ci(strbuf_str(&cfg->user.v[i].name), name)) continue;
        bool was_default = str_eq_ci(strbuf_str(&cfg->default_name), name);
        map_light_preset_def_free(&cfg->user.v[i]);
        arr_erase(&cfg->user, i);
        if (was_default) strbuf_clear(&cfg->default_name);
        return true;
    }
    return false;
}


// -----------------------------------------------------------------------------
// (light-presets ...) codec
// -----------------------------------------------------------------------------

static bool map_light_preset_read_f32(
        struct reader *in, const char *field, float *out)
{
    double v = 0.0;
    if (!reader_f64(in, &v) || !reader_close(in)) return false;
    float fv = (float) v;
    if (!isfinite(fv)) {
        reader_errf(in, "invalid %s %g", field, v);
        return false;
    }
    *out = fv;
    return true;
}

static bool map_light_preset_read_amb(
        struct reader *in, struct strbuf *scratch, struct map_light_amb *out)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &out->enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("color"))) {
            if (!map_cfg_read_rgba(in, scratch, "ambient color", &out->color))
                return false;
        }
        else if (str_eq(key, str_lit("intensity"))) {
            if (!map_light_preset_read_f32(in, "ambient intensity", &out->intensity))
                return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_light_preset_read_sun(
        struct reader *in, struct strbuf *scratch, struct map_light_env *env)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &env->sun.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("color"))) {
            if (!map_cfg_read_rgba(in, scratch, "sun color", &env->sun.color))
                return false;
        }
        else if (str_eq(key, str_lit("intensity"))) {
            if (!map_light_preset_read_f32(in, "sun intensity", &env->sun.intensity))
                return false;
        }
        else if (str_eq(key, str_lit("indoor"))) {
            if (!map_light_preset_read_f32(in, "sun indoor", &env->sun.indoor))
                return false;
        }
        else if (str_eq(key, str_lit("azimuth"))) {
            if (!map_light_preset_read_f32(in, "sun azimuth", &env->sun.azimuth))
                return false;
        }
        else if (str_eq(key, str_lit("elevation"))) {
            if (!map_light_preset_read_f32(in, "sun elevation", &env->sun.elevation))
                return false;
        }
        else if (str_eq(key, str_lit("softness"))) {
            if (!map_light_preset_read_f32(in, "sun softness", &env->sun.softness))
                return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_light_preset_read_shadows_ao(
        struct reader *in, struct str key, struct map_light_env *env)
{
    if (str_eq(key, str_lit("shadows"))) {
        struct str sk = {0};
        while (reader_next_form(in, &sk)) {
            if (str_eq(sk, str_lit("hard-walls"))) {
                if (!reader_bool(in, &env->shadows.hard_walls) || !reader_close(in))
                    return false;
            }
            else if (str_eq(sk, str_lit("obj-shadows"))) {
                if (!reader_bool(in, &env->shadows.obj_shadows) || !reader_close(in))
                    return false;
            }
            else if (str_eq(sk, str_lit("smooth-obj-edges"))) {
                if (!reader_bool(in, &env->shadows.smooth_obj_edges) || !reader_close(in))
                    return false;
            }
            else if (str_eq(sk, str_lit("soft-obj-shadows"))) {
                if (!reader_bool(in, &env->shadows.soft_obj_shadows) || !reader_close(in))
                    return false;
            }
            else if (str_eq(sk, str_lit("denoise-shadows"))) {
                if (!reader_bool(in, &env->shadows.denoise_shadows) || !reader_close(in))
                    return false;
            }
            else if (!reader_skip_rest(in) || !reader_close(in)) {
                return false;
            }
        }
        return reader_ok(in) && reader_close(in);
    }

    struct str ak = {0};
    while (reader_next_form(in, &ak)) {
        if (str_eq(ak, str_lit("enabled"))) {
            if (!reader_bool(in, &env->ao.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(ak, str_lit("radius"))) {
            if (!map_light_preset_read_f32(in, "ao radius", &env->ao.radius))
                return false;
        }
        else if (str_eq(ak, str_lit("strength"))) {
            if (!map_light_preset_read_f32(in, "ao strength", &env->ao.strength))
                return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_light_preset_read_grade(
        struct reader *in, struct map_light_env *env)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("exposure"))) {
            if (!map_light_preset_read_f32(in, "grade exposure", &env->grade.exposure))
                return false;
        }
        else if (str_eq(key, str_lit("knee"))) {
            if (!map_light_preset_read_f32(in, "grade knee", &env->grade.knee))
                return false;
        }
        else if (str_eq(key, str_lit("shadow-desat"))) {
            if (!map_light_preset_read_f32(in, "grade shadow-desat", &env->grade.shadow_desat))
                return false;
        }
        else if (str_eq(key, str_lit("shadow-floor"))) {
            if (!map_light_preset_read_f32(in, "grade shadow-floor", &env->grade.shadow_floor))
                return false;
        }
        else if (str_eq(key, str_lit("bands"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in)) return false;
            if (v > UINT8_MAX) {
                reader_errf(in, "invalid grade bands %llu", (unsigned long long) v);
                return false;
            }
            env->grade.bands = (uint8_t) v;
        }
        else if (str_eq(key, str_lit("band-soft"))) {
            if (!map_light_preset_read_f32(in, "grade band-soft", &env->grade.band_soft))
                return false;
        }
        else if (str_eq(key, str_lit("band-scope"))) {
            struct str s = {0};
            if (!reader_sym(in, &s) || !reader_close(in) ||
                !map_light_band_scope_parse(s, &env->grade.scope))
            {
                reader_errf(in, "invalid grade band-scope");
                return false;
            }
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_light_preset_read_item(
        struct reader *in, struct map_light_preset_def *out)
{
    *out = (struct map_light_preset_def) { .env = map_light_env_default() };
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("name"))) {
            if (!map_preset_read_name(in, "invalid lighting preset name", &out->name))
                return false;
        }
        else if (str_eq(key, str_lit("ambient"))) {
            struct str ak = {0};
            while (reader_next_form(in, &ak)) {
                if (str_eq(ak, str_lit("out"))) {
                    if (!map_light_preset_read_amb(in, &scratch, &out->env.ambient.out))
                        return false;
                }
                else if (str_eq(ak, str_lit("in"))) {
                    if (!map_light_preset_read_amb(in, &scratch, &out->env.ambient.in))
                        return false;
                }
                else if (!reader_skip_rest(in) || !reader_close(in)) {
                    return false;
                }
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("sun"))) {
            if (!map_light_preset_read_sun(in, &scratch, &out->env)) return false;
        }
        else if (str_eq(key, str_lit("shadows")) || str_eq(key, str_lit("ao"))) {
            if (!map_light_preset_read_shadows_ao(in, key, &out->env)) return false;
        }
        else if (str_eq(key, str_lit("grade"))) {
            if (!map_light_preset_read_grade(in, &out->env)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (!map_light_preset_def_valid(out)) {
        reader_err(in, "invalid lighting preset parameters");
        return false;
    }
    if (map_light_preset_is_builtin_name(strbuf_str(&out->name))) {
        reader_err(in, "user lighting preset name collides with built-in preset");
        return false;
    }
    return true;
}

static bool map_light_preset_read_form(
        struct reader *in, struct map_light_preset_cfg *out)
{
    map_light_preset_cfg_default(out);
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("default"))) {
            if (!map_preset_read_name(
                    in, "invalid default lighting preset name", &out->default_name))
                return false;
        }
        else if (str_eq(key, str_lit("preset"))) {
            if (out->user.len >= map_max_user_light_presets) {
                reader_errf(in, "too many user lighting presets (max %zu)",
                        map_max_user_light_presets);
                return false;
            }
            locus_cleanup(map_light_preset_def_free) struct map_light_preset_def def = {0};
            if (!map_light_preset_read_item(in, &def)) return false;
            if (map_light_preset_cfg_find_user_c(out, strbuf_str(&def.name))) {
                reader_errf(in, "duplicate user lighting preset '%.*s'",
                        str_fmt_n(strbuf_str(&def.name), 64));
                return false;
            }
            arr_push(&out->user, def);
            def = (struct map_light_preset_def) {0};
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_light_preset_cfg_load_reader(
        struct reader *in, struct map_light_preset_cfg *out)
{
    locus_cleanup(map_light_preset_cfg_free) struct map_light_preset_cfg parsed = {0};
    bool found = false;
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("light-presets"))) {
            if (!map_light_preset_read_form(in, &parsed)) return false;
            found = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    if (!found) {
        map_light_preset_cfg_default(out);
        return true;
    }

    map_light_preset_cfg_free(out);
    *out = parsed;
    parsed = (struct map_light_preset_cfg) {0};
    return true;
}

bool map_light_preset_cfg_load_mem(
        struct map_light_preset_cfg *out, struct str name, struct str src)
{
    assert(out);
    if (!src.len) {
        map_light_preset_cfg_default(out);
        return true;
    }
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    if (!in || !map_light_preset_cfg_load_reader(in, out)) {
        map_light_preset_cfg_default(out);
        return false;
    }
    return true;
}

bool map_light_preset_cfg_load(
        struct map_light_preset_cfg *out, struct str path)
{
    assert(out);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = nullptr;
    bool missing = false;
    if (map_cfg_open_file(&cfg, path, &in, &missing)) {
        if (missing) {
            map_light_preset_cfg_default(out);
            return true;
        }
        if (map_light_preset_cfg_load_reader(in, out)) return true;
    }
    map_light_preset_cfg_default(out);
    return false;
}

static bool map_light_preset_cfg_validate(const struct map_light_preset_cfg *cfg)
{
    if (!cfg) return false;
    if (cfg->user.len > map_max_user_light_presets) {
        errf("too many user lighting presets: %zu", cfg->user.len);
        return false;
    }
    if (!strbuf_empty(&cfg->default_name)) {
        struct str def_raw = strbuf_str(&cfg->default_name);
        if (!map_valid_name(def_raw) || !str_trim(def_raw).len) {
            err("invalid default lighting preset name");
            return false;
        }
    }

    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct map_light_preset_def *d = &cfg->user.v[i];
        if (!map_light_preset_def_valid(d)) {
            errf("invalid user lighting preset at index %zu", i);
            return false;
        }
        struct str nm = str_trim(strbuf_str(&d->name));
        if (map_light_preset_is_builtin_name(nm)) {
            errf("user lighting preset '%.*s' collides with built-in",
                    str_fmt_n(nm, 64));
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            if (str_eq_ci(nm, str_trim(strbuf_str(&cfg->user.v[j].name)))) {
                errf("duplicate user lighting preset '%.*s'", str_fmt_n(nm, 64));
                return false;
            }
        }
    }
    return true;
}

static void map_light_preset_write_amb(
        struct writer *w, const char *key, const struct map_light_amb *amb)
{
    writer_open_nl(w);
    writer_sym_cstr(w, key);
    writer_field_bool(w, "enabled", amb->enabled);
    map_cfg_write_rgba(w, "color", amb->color);
    writer_field_f64(w, "intensity", (double) amb->intensity);
    writer_close(w);
}

static void map_light_preset_write_item(
        struct writer *w, const struct map_light_preset_def *d)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "preset");
    writer_field_str(w, "name", str_trim(strbuf_str(&d->name)));

    writer_open_nl(w);
    writer_sym_cstr(w, "ambient");
    map_light_preset_write_amb(w, "out", &d->env.ambient.out);
    map_light_preset_write_amb(w, "in", &d->env.ambient.in);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "sun");
    writer_field_bool(w, "enabled", d->env.sun.enabled);
    map_cfg_write_rgba(w, "color", d->env.sun.color);
    writer_field_f64(w, "intensity", (double) d->env.sun.intensity);
    writer_field_f64(w, "indoor", (double) d->env.sun.indoor);
    writer_field_f64(w, "azimuth", (double) d->env.sun.azimuth);
    writer_field_f64(w, "elevation", (double) d->env.sun.elevation);
    writer_field_f64(w, "softness", (double) d->env.sun.softness);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "shadows");
    writer_field_bool(w, "hard-walls", d->env.shadows.hard_walls);
    writer_field_bool(w, "obj-shadows", d->env.shadows.obj_shadows);
    writer_field_bool(w, "smooth-obj-edges", d->env.shadows.smooth_obj_edges);
    writer_field_bool(w, "soft-obj-shadows", d->env.shadows.soft_obj_shadows);
    writer_field_bool(w, "denoise-shadows", d->env.shadows.denoise_shadows);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "ao");
    writer_field_bool(w, "enabled", d->env.ao.enabled);
    writer_field_f64(w, "radius", (double) d->env.ao.radius);
    writer_field_f64(w, "strength", (double) d->env.ao.strength);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "grade");
    writer_field_f64(w, "exposure", (double) d->env.grade.exposure);
    writer_field_f64(w, "knee", (double) d->env.grade.knee);
    writer_field_f64(w, "shadow-desat", (double) d->env.grade.shadow_desat);
    writer_field_f64(w, "shadow-floor", (double) d->env.grade.shadow_floor);
    writer_field_u64(w, "bands", (uint64_t) d->env.grade.bands);
    writer_field_f64(w, "band-soft", (double) d->env.grade.band_soft);
    writer_field_sym(w, "band-scope", map_light_band_scope_str(d->env.grade.scope));
    writer_close(w);

    writer_close(w);
}

bool map_light_preset_cfg_save_mem(
        const struct map_light_preset_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    strbuf_clear(out);
    if (!map_light_preset_cfg_validate(cfg)) return false;

    locus_cleanup(config_close) struct config c = {0};
    struct writer *w = config_write_mem(&c, out);
    if (!w) return false;

    struct str def_name = strbuf_empty(&cfg->default_name)
        ? str_lit("Day") : str_trim(strbuf_str(&cfg->default_name));

    writer_open_form(w, "light-presets");
    writer_field_str(w, "default", def_name);
    for (size_t i = 0; i < cfg->user.len; ++i)
        map_light_preset_write_item(w, &cfg->user.v[i]);
    writer_close(w);
    return config_commit(&c);
}

bool map_light_preset_cfg_save(
        const struct map_light_preset_cfg *cfg, struct str path)
{
    assert(cfg);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!map_light_preset_cfg_save_mem(cfg, &form_buf)) return false;

    return config_splice_form(path, str_lit("light-presets"), strbuf_str(&form_buf));
}
