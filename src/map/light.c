/* light.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static inline double map_light_marker_radius(const struct map_light *l)
{
    return locus_bound(
            fmax(map_light_marker_r, (double) l->radius.source),
            map_light_marker_r, 0.75);
}

static inline bool map_light_f32_range(float v, float lo, float hi)
{
    return isfinite(v) && v >= lo && v <= hi;
}

static bool map_light_amb_eq(
        const struct map_light_amb *a, const struct map_light_amb *b)
{
    return a->enabled == b->enabled
        && rgba_eq(a->color, b->color)
        && a->intensity == b->intensity;
}


// -----------------------------------------------------------------------------
// kind & environment API
// -----------------------------------------------------------------------------

struct str map_light_kind_str(enum map_light_kind kind)
{
    switch (kind)
    {
    case map_light_point: { return str_lit("point"); }
    case map_light_cone:  { return str_lit("cone"); }
    default:              { return str_lit("?"); }
    }
}

bool map_light_kind_parse(struct str s, enum map_light_kind *out)
{
    if (!out || !s.len) return false;
    for (enum map_light_kind k = 0; k < map_light_len; ++k) {
        if (str_eq_ci(s, map_light_kind_str(k))) {
            *out = k;
            return true;
        }
    }
    return false;
}

struct str map_light_falloff_str(enum map_light_falloff falloff)
{
    switch (falloff)
    {
    case map_light_falloff_smooth:   { return str_lit("smooth"); }
    case map_light_falloff_tabletop: { return str_lit("tabletop"); }
    case map_light_falloff_sharp:    { return str_lit("sharp"); }
    default:                         { return str_lit("?"); }
    }
}

bool map_light_falloff_parse(struct str s, enum map_light_falloff *out)
{
    if (!out || !s.len) return false;
    for (enum map_light_falloff f = 0; f < map_light_falloff_len; ++f) {
        if (str_eq_ci(s, map_light_falloff_str(f))) {
            *out = f;
            return true;
        }
    }
    return false;
}

void map_light_falloff_params(
        enum map_light_falloff falloff, float *out_core, float *out_halo)
{
    float core = map_light_falloff;
    float halo = map_light_halo_falloff;
    switch (falloff)
    {
    case map_light_falloff_smooth:   { core = map_light_falloff; halo = map_light_halo_falloff; break; }
    case map_light_falloff_tabletop: { core = 0.25f; halo = 0.60f; break; }
    case map_light_falloff_sharp:    { core = 1.80f; halo = 3.20f; break; }
    default:                         { assert(false); }
    }
    if (out_core) *out_core = core;
    if (out_halo) *out_halo = halo;
}

struct str map_light_band_scope_str(enum map_light_band_scope scope)
{
    switch (scope)
    {
    case map_light_bands_all:     { return str_lit("all"); }
    case map_light_bands_indoors: { return str_lit("indoors"); }
    case map_light_bands_lights:  { return str_lit("lights"); }
    default:                      { return str_lit("?"); }
    }
}

bool map_light_band_scope_parse(struct str s, enum map_light_band_scope *out)
{
    if (!out || !s.len) return false;
    for (enum map_light_band_scope sc = 0; sc < map_light_bands_scope_len; ++sc) {
        if (str_eq_ci(s, map_light_band_scope_str(sc))) {
            *out = sc;
            return true;
        }
    }
    return false;
}

struct map_light_env map_light_env_default(void)
{
    const struct map_light_preset *p = map_light_preset_get(map_light_preset_default_id);
    assert(p);
    return p->env;
}

bool map_light_env_eq(
        const struct map_light_env *a, const struct map_light_env *b)
{
    assert(a && b);
    return map_light_amb_eq(&a->ambient.out, &b->ambient.out)
        && map_light_amb_eq(&a->ambient.in, &b->ambient.in)
        && a->sun.enabled == b->sun.enabled
        && rgba_eq(a->sun.color, b->sun.color)
        && a->sun.intensity == b->sun.intensity
        && a->sun.indoor == b->sun.indoor
        && a->sun.azimuth == b->sun.azimuth
        && a->sun.elevation == b->sun.elevation
        && a->sun.softness == b->sun.softness
        && a->shadows.hard_walls == b->shadows.hard_walls
        && a->shadows.obj_shadows == b->shadows.obj_shadows
        && a->shadows.smooth_obj_edges == b->shadows.smooth_obj_edges
        && a->shadows.soft_obj_shadows == b->shadows.soft_obj_shadows
        && a->shadows.denoise_shadows == b->shadows.denoise_shadows
        && a->ao.enabled == b->ao.enabled
        && a->ao.radius == b->ao.radius
        && a->ao.strength == b->ao.strength
        && a->grade.exposure == b->grade.exposure
        && a->grade.knee == b->grade.knee
        && a->grade.shadow_desat == b->grade.shadow_desat
        && a->grade.shadow_floor == b->grade.shadow_floor
        && a->grade.band_soft == b->grade.band_soft
        && a->grade.bands == b->grade.bands
        && a->grade.scope == b->grade.scope;
}

bool map_light_env_valid(const struct map_light_env *env)
{
    if (!env) return false;
    if (!map_light_f32_range(env->ambient.out.intensity, 0.0f, map_light_max_intensity))
        return false;
    if (!map_light_f32_range(env->ambient.in.intensity, 0.0f, map_light_max_intensity))
        return false;
    if (!map_light_f32_range(env->sun.intensity, 0.0f, map_light_max_intensity))
        return false;
    if (!map_light_f32_range(env->sun.indoor, 0.0f, 1.0f))
        return false;
    if (!isfinite(env->sun.azimuth)) return false;
    if (!isfinite(env->sun.elevation) ||
        env->sun.elevation <= 0.0f || env->sun.elevation > 1.5707f)
        return false;
    if (!map_light_f32_range(env->sun.softness, 0.0f, 0.85f)) return false;
    if (!map_light_f32_range(env->ao.radius, 0.0f, map_light_max_ao_radius)) return false;
    if (!map_light_f32_range(env->ao.strength, 0.0f, 1.0f)) return false;
    if (!map_light_f32_range(env->grade.exposure, map_light_min_exposure, map_light_max_exposure))
        return false;
    if (!map_light_f32_range(env->grade.knee, map_light_min_knee, 1.0f))
        return false;
    if (!map_light_f32_range(env->grade.shadow_desat, 0.0f, 1.0f))
        return false;
    if (!map_light_f32_range(env->grade.shadow_floor, 0.0f, map_light_max_shadow_floor))
        return false;
    if (!map_light_f32_range(env->grade.band_soft, 0.0f, 1.0f))
        return false;
    if (env->grade.bands != 0U &&
        (env->grade.bands < 2U || env->grade.bands > map_light_max_bands))
        return false;
    if (env->grade.scope >= map_light_bands_scope_len)
        return false;
    return true;
}


// -----------------------------------------------------------------------------
// light entity API
// -----------------------------------------------------------------------------

struct map_light map_light_default(enum map_light_kind kind)
{
    assert(kind < map_light_len);
    return (struct map_light) {
        .kind = kind,
        .falloff = map_light_falloff_smooth,
        .enabled = true,
        .z = 1.8f,
        .radius = { .outer = 6.0f, .core = 1.5f, .source = 0.30f },
        .intensity = 1.25f,
        .color = {
            .center = make_rgba(255, 204, 128, 255),
            .edge = rgba_nil(),
        },
        .angle = 0.0f,
        .cone = { .spread = f32_pi * 0.25f, .soft = 0.15f },
    };
}

void map_light_free(struct map_light *l)
{
    if (!l) return;
    strbuf_free(&l->name);
    map_asset_ref_free(&l->cookie);
    *l = (struct map_light) {0};
}

struct map_light map_light_clone(const struct map_light *src)
{
    assert(src);
    struct map_light dst = {
        .id = src->id,
        .group_id = src->group_id,
        .spatial_node = src->spatial_node,
        .kind = src->kind,
        .falloff = src->falloff,
        .enabled = src->enabled,
        .style_bands = src->style_bands,
        .name = strbuf_clone(&src->name),
        .pos = src->pos,
        .z = src->z,
        .radius = src->radius,
        .intensity = src->intensity,
        .color = src->color,
        .angle = src->angle,
        .cone = src->cone,
    };
    map_asset_ref_copy(&dst.cookie, &src->cookie);
    return dst;
}

bool map_light_eq(const struct map_light *a, const struct map_light *b)
{
    assert(a && b);
    return a->group_id == b->group_id
        && a->kind == b->kind
        && a->falloff == b->falloff
        && a->enabled == b->enabled
        && a->style_bands == b->style_bands
        && str_eq(strbuf_str(&a->name), strbuf_str(&b->name))
        && map_asset_ref_eq(&a->cookie, &b->cookie)
        && pt_eq(a->pos, b->pos)
        && a->z == b->z
        && a->radius.outer == b->radius.outer
        && a->radius.core == b->radius.core
        && a->radius.source == b->radius.source
        && a->intensity == b->intensity
        && rgba_eq(a->color.center, b->color.center)
        && rgba_eq(a->color.edge, b->color.edge)
        && a->angle == b->angle
        && a->cone.spread == b->cone.spread
        && a->cone.soft == b->cone.soft;
}

bool map_light_valid(const struct map_light *l)
{
    if (!l || l->kind >= map_light_len || l->falloff >= map_light_falloff_len)
        return false;
    if (l->style_bands > map_light_max_bands)
        return false;
    if (!map_valid_opt_name(strbuf_str(&l->name))) return false;
    if (!map_asset_ref_valid(&l->cookie)) return false;
    if (!pt_finite(l->pos) || !isfinite(l->angle)) return false;
    if (!map_light_f32_range(l->z, 0.0f, map_light_max_z)) return false;
    if (!map_light_f32_range(l->radius.outer, map_light_min_radius, map_light_max_radius))
        return false;
    if (!isfinite(l->radius.core) || l->radius.core < 0.0f ||
        l->radius.core >= l->radius.outer)
        return false;
    if (!map_light_f32_range(l->radius.source, 0.0f, map_light_max_radius)) return false;
    if (!map_light_f32_range(l->intensity, 0.0f, map_light_max_intensity))
        return false;

    if (!isfinite(l->cone.spread) || !isfinite(l->cone.soft)) return false;
    float min_spread = (l->kind == map_light_cone) ? 0.0f : -1.0f;
    if (l->cone.spread <= min_spread || l->cone.spread < 0.0f || l->cone.spread >= f32_pi)
        return false;
    if (l->cone.soft < 0.0f || l->cone.soft > l->cone.spread) return false;

    double r = map_light_marker_radius(l);
    return bbox_valid(make_bbox(l->pos.x - r, l->pos.y - r, l->pos.x + r, l->pos.y + r));
}

struct bbox map_light_bounds(const struct map_light *l)
{
    if (!map_light_valid(l)) return map_bbox_invalid();
    double r = map_light_marker_radius(l);
    struct bbox bb = make_bbox(l->pos.x - r, l->pos.y - r, l->pos.x + r, l->pos.y + r);
    return bbox_valid(bb) ? bb : map_bbox_invalid();
}

bool map_light_contains(const struct map_light *l, struct pt world, double tol)
{
    if (!map_light_valid(l) || !pt_finite(world) || !isfinite(tol) || tol < 0.0)
        return false;
    return pt_dist(l->pos, world) <= map_light_marker_radius(l) + tol;
}

bool map_light_transform(
        struct map_light *l, struct pt pivot, double d_angle, double scale_factor)
{
    if (!map_light_valid(l) || !f64_is_pos(scale_factor)) return false;

    struct pt next_pos = l->pos;
    double next_angle = (double) l->angle;
    if (!geom_transform_pose(pivot, d_angle, scale_factor, &next_pos, &next_angle))
        return false;

    float next_outer = (float) locus_bound(
            (double) l->radius.outer * scale_factor,
            (double) map_light_min_radius, (double) map_light_max_radius);
    float next_core = (float) ((double) l->radius.core * scale_factor);
    if (!isfinite(next_core) || next_core >= next_outer)
        next_core = nextafterf(next_outer, 0.0f);
    double raw_source = (double) l->radius.source * scale_factor;
    float next_source = (float) locus_bound(raw_source, 0.0, (double) map_light_max_radius);

    struct map_light cand = *l;
    cand.pos = next_pos;
    cand.angle = (float) next_angle;
    cand.radius.outer = next_outer;
    cand.radius.core = next_core;
    cand.radius.source = next_source;
    if (!map_light_valid(&cand)) return false;

    l->pos = next_pos;
    l->angle = cand.angle;
    l->radius = cand.radius;
    return true;
}
