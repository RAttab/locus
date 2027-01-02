/* test/map/light_test.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void light_cleanup_map(struct map **m)
{
    map_free(*m);
}

static void light_cleanup_hist(struct hist_tree **h)
{
    hist_free(*h);
}

static struct map_light light_make_sample(
        enum map_light_kind kind, struct str name, struct pt pos, float z)
{
    struct map_light l = map_light_default(kind);
    strbuf_set(&l.name, name);
    map_asset_ref_set(&l.cookie, str_lit("pack://cookies/grate.png"), 256, 256);
    l.pos = pos;
    l.z = z;
    l.radius.outer = 8.0f;
    l.radius.core = 2.0f;
    l.radius.source = 0.5f;
    l.intensity = 1.75f;
    l.color.center = make_rgba(255, 220, 160, 255);
    l.color.edge = make_rgba(255, 110, 40, 255);
    l.angle = 0.5f;
    if (kind == map_light_cone) {
        l.cone.spread = 0.8f;
        l.cone.soft = 0.2f;
    }
    return l;
}


// -----------------------------------------------------------------------------
// light & env lifecycle, bounds, contains, & transform
// -----------------------------------------------------------------------------

static void t_light_lifecycle_and_validation(void)
{
    // Kind str/parse.
    expect_str_eq(map_light_kind_str(map_light_point).str, "point");
    expect_str_eq(map_light_kind_str(map_light_cone).str, "cone");
    enum map_light_kind k = map_light_point;
    expect(map_light_kind_parse(str_lit("CONE"), &k));
    expect_eq(k, map_light_cone);
    expect(map_light_kind_parse(str_lit("Point"), &k));
    expect_eq(k, map_light_point);
    expect(!map_light_kind_parse(str_lit(""), &k));
    expect(!map_light_kind_parse(str_lit("area"), &k));
    expect(!map_light_kind_parse(str_lit("point"), nullptr));

    // Falloff str/parse/params.
    expect_str_eq(map_light_falloff_str(map_light_falloff_smooth).str, "smooth");
    expect_str_eq(map_light_falloff_str(map_light_falloff_tabletop).str, "tabletop");
    expect_str_eq(map_light_falloff_str(map_light_falloff_sharp).str, "sharp");
    enum map_light_falloff f = map_light_falloff_smooth;
    expect(map_light_falloff_parse(str_lit("TABLETOP"), &f));
    expect_eq(f, map_light_falloff_tabletop);
    expect(map_light_falloff_parse(str_lit("Sharp"), &f));
    expect_eq(f, map_light_falloff_sharp);
    expect(!map_light_falloff_parse(str_lit(""), &f));
    expect(!map_light_falloff_parse(str_lit("linear"), &f));
    expect(!map_light_falloff_parse(str_lit("smooth"), nullptr));
    float fc = 0.0f, fh = 0.0f;
    map_light_falloff_params(map_light_falloff_tabletop, &fc, &fh);
    expect_near((double) fc, 0.25, 1e-6);
    expect_near((double) fh, 0.60, 1e-6);
    map_light_falloff_params(map_light_falloff_sharp, &fc, &fh);
    expect_near((double) fc, 1.80, 1e-6);
    expect_near((double) fh, 3.20, 1e-6);

    // Env default matches Day preset & validates bounds.
    struct map_light_env env = map_light_env_default();
    const struct map_light_preset *day = map_light_preset_get(map_light_preset_day);
    require_not_null(day);
    expect(map_light_env_valid(&env));
    expect(map_light_env_eq(&env, &day->env));

    struct map_light_env bad_env = env;
    expect(!map_light_env_valid(nullptr));
    bad_env.ambient.out.intensity = -0.1f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.ambient.in.intensity = map_light_max_intensity + 0.1f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.sun.intensity = NAN;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.sun.azimuth = INFINITY;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.sun.elevation = 0.0f;
    expect(!map_light_env_valid(&bad_env));
    bad_env.sun.elevation = 1.6f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.sun.softness = 0.785398f; // 45 deg valid
    expect(map_light_env_valid(&bad_env));
    bad_env.sun.softness = 0.85f;
    expect(map_light_env_valid(&bad_env));
    bad_env.sun.softness = 0.86f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.ao.radius = -0.01f;
    expect(!map_light_env_valid(&bad_env));
    bad_env.ao.radius = map_light_max_ao_radius;
    expect(map_light_env_valid(&bad_env));
    bad_env.ao.radius = map_light_max_ao_radius + 0.1f;
    expect(!map_light_env_valid(&bad_env));
    bad_env.ao.radius = 1e38f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.ao.strength = 1.05f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.grade.exposure = 0.24f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.grade.exposure = 2.51f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.grade.knee = 0.19f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.grade.knee = 1.01f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.grade.shadow_desat = -0.01f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.grade.shadow_floor = 0.51f;
    expect(!map_light_env_valid(&bad_env));
    bad_env = env;
    bad_env.grade.bands = 1;
    expect(!map_light_env_valid(&bad_env));
    bad_env.grade.bands = 7;
    expect(!map_light_env_valid(&bad_env));
    bad_env.grade.bands = 4;
    expect(map_light_env_valid(&bad_env));
    bad_env.sun.indoor = -0.01f;
    expect(!map_light_env_valid(&bad_env));
    bad_env.sun.indoor = 1.01f;
    expect(!map_light_env_valid(&bad_env));
    bad_env.sun.indoor = 0.35f;
    expect(map_light_env_valid(&bad_env));
    bad_env.grade.band_soft = -0.01f;
    expect(!map_light_env_valid(&bad_env));
    bad_env.grade.band_soft = 1.01f;
    expect(!map_light_env_valid(&bad_env));
    bad_env.grade.band_soft = 0.50f;
    bad_env.grade.scope = map_light_bands_scope_len;
    expect(!map_light_env_valid(&bad_env));
    bad_env.grade.scope = map_light_bands_indoors;
    expect(map_light_env_valid(&bad_env));

    enum map_light_band_scope sc = map_light_bands_all;
    expect(map_light_band_scope_parse(str_lit("all"), &sc) && sc == map_light_bands_all);
    expect(map_light_band_scope_parse(str_lit("indoors"), &sc) && sc == map_light_bands_indoors);
    expect(map_light_band_scope_parse(str_lit("lights"), &sc) && sc == map_light_bands_lights);
    expect(!map_light_band_scope_parse(str_lit("nope"), &sc));
    expect_str_eq(map_light_band_scope_str(map_light_bands_indoors).str, "indoors");
    expect_str_eq(map_light_band_scope_str(map_light_bands_lights).str, "lights");

    // Light defaults, clone, eq.
    locus_cleanup(map_light_free) struct map_light def_p = map_light_default(map_light_point);
    locus_cleanup(map_light_free) struct map_light def_c = map_light_default(map_light_cone);
    expect(map_light_valid(&def_p));
    expect(map_light_valid(&def_c));
    expect_eq(def_p.falloff, map_light_falloff_smooth);
    expect_eq(def_p.style_bands, map_light_bands_inherit);
    expect(def_p.enabled);
    expect_near((double) def_p.z, 1.8, 1e-6);
    expect_near((double) def_p.radius.outer, 6.0, 1e-6);
    expect_near((double) def_p.radius.core, 1.5, 1e-6);
    expect_near((double) def_p.radius.source, 0.30, 1e-6);
    expect_near((double) def_p.intensity, 1.25, 1e-6);
    expect(rgba_eq(def_p.color.center, make_rgba(255, 204, 128, 255)));
    expect(rgba_is_nil(def_p.color.edge));

    locus_cleanup(map_light_free) struct map_light l =
        light_make_sample(map_light_cone, str_lit("Torch"), make_pt(10.0, 20.0), 2.5f);
    expect(map_light_valid(&l));

    locus_cleanup(map_light_free) struct map_light cl = map_light_clone(&l);
    cl.id = make_map_id(map_kind_light, 99);
    cl.spatial_node = 12;
    expect(map_light_eq(&l, &cl));
    cl.style_bands = 5U;
    expect(map_light_valid(&cl));
    expect(!map_light_eq(&l, &cl));
    cl.style_bands = map_light_max_bands + 1U;
    expect(!map_light_valid(&cl));
    cl.style_bands = l.style_bands;
    cl.group_id = make_map_id(map_kind_group, 5);
    expect(!map_light_eq(&l, &cl));
    cl.group_id = l.group_id;
    cl.falloff = map_light_falloff_sharp;
    expect(!map_light_eq(&l, &cl));
    cl.falloff = map_light_falloff_len;
    expect(!map_light_valid(&cl));
    cl.falloff = l.falloff;
    cl.z = 3.0f;
    expect(!map_light_eq(&l, &cl));

    // Tight marker bounds: clamped to [map_light_marker_r (0.4), 0.75].
    l.radius.source = 0.1f;
    struct bbox bb = map_light_bounds(&l);
    expect_near(bb.x0, 10.0 - map_light_marker_r, 1e-12);
    expect_near(bb.x1, 10.0 + map_light_marker_r, 1e-12);
    expect(map_light_contains(&l, make_pt(10.3, 20.0), 0.0));
    expect(!map_light_contains(&l, make_pt(10.3, 20.3), 0.0)); // dist = 0.424 > 0.4
    expect(map_light_contains(&l, make_pt(10.3, 20.3), 0.05));

    l.radius.source = 0.6f;
    bb = map_light_bounds(&l);
    expect_near(bbox_w(bb), 1.2, 1e-6);

    l.radius.source = 4.0f;
    bb = map_light_bounds(&l);
    expect_near(bbox_w(bb), 1.5, 1e-12);

    // Transform: rotates/scales pos around pivot, rotates angle, scales radii, preserves z!
    l.pos = make_pt(12.0, 10.0);
    l.angle = 0.25f;
    l.z = 2.5f;
    l.radius.outer = 10.0f;
    l.radius.core = 4.0f;
    l.radius.source = 0.5f;
    expect(map_light_transform(&l, make_pt(10.0, 10.0), 0.5 * f64_pi, 2.0));
    expect_near(l.pos.x, 10.0, 1e-9);
    expect_near(l.pos.y, 14.0, 1e-9);
    expect_near((double) l.angle, 0.25 + 0.5 * f64_pi, 1e-5);
    expect_near((double) l.radius.outer, 20.0, 1e-6);
    expect_near((double) l.radius.core, 8.0, 1e-6);
    expect_near((double) l.radius.source, 1.0, 1e-6);
    expect_near((double) l.z, 2.5, 0.0); // z must remain unchanged!

    // Transform clamps outer and keeps core < outer.
    l.radius.outer = 40.0f;
    l.radius.core = 35.0f;
    expect(map_light_transform(&l, make_pt(10.0, 14.0), 0.0, 4.0));
    expect_near((double) l.radius.outer, (double) map_light_max_radius, 1e-6);
    expect_lt(l.radius.core, l.radius.outer);
    expect(map_light_valid(&l));

    // Transform clamps source radius to map_light_max_radius on large scale_factor.
    l.radius.outer = 10.0f;
    l.radius.core = 2.0f;
    l.radius.source = map_light_max_radius * 0.5f;
    expect(map_light_transform(&l, make_pt(10.0, 14.0), 0.0, 4.0));
    expect_near((double) l.radius.source, (double) map_light_max_radius, 1e-6);
    expect(map_light_valid(&l));

    // Validation rejections.
    expect(!map_light_valid(nullptr));
    map_light_free(nullptr);
    map_light_free(&cl);
    cl = map_light_clone(&l);

    struct {
        float *ptr;
        float bad;
    } bad_f32[] = {
        { &cl.z, -0.1f },
        { &cl.z, map_light_max_z + 0.1f },
        { &cl.z, NAN },
        { &cl.radius.outer, map_light_min_radius * 0.5f },
        { &cl.radius.outer, map_light_max_radius + 1.0f },
        { &cl.radius.core, -0.1f },
        { &cl.radius.core, cl.radius.outer },
        { &cl.radius.source, -0.1f },
        { &cl.radius.source, map_light_max_radius + 0.1f },
        { &cl.radius.source, 1e38f },
        { &cl.intensity, -0.1f },
        { &cl.intensity, map_light_max_intensity + 0.1f },
        { &cl.angle, INFINITY },
        { &cl.cone.spread, 0.0f },
        { &cl.cone.spread, f32_pi },
        { &cl.cone.soft, -0.1f },
        { &cl.cone.soft, cl.cone.spread + 0.1f },
    };
    for (size_t i = 0; i < array_len(bad_f32); ++i) {
        locus_cleanup(map_light_free) struct map_light tmp = map_light_clone(&l);
        ptrdiff_t off = (uint8_t *) bad_f32[i].ptr - (uint8_t *) &cl;
        float *dst = (float *) ((uint8_t *) &tmp + off);
        *dst = bad_f32[i].bad;
        expect(!map_light_valid(&tmp));
    }

    // spread == 0.0f is valid for point lights when soft == 0.0f, invalid for cone.
    cl.kind = map_light_point;
    cl.cone.spread = 0.0f;
    cl.cone.soft = 0.0f;
    expect(map_light_valid(&cl));
    cl.kind = map_light_cone;
    expect(!map_light_valid(&cl));
    cl.kind = map_light_len;
    expect(!map_light_valid(&cl));
    cl.kind = map_light_point;
    cl.pos.x = NAN;
    expect(!map_light_valid(&cl));
    expect(!bbox_valid(map_light_bounds(&cl)));
    expect(!map_light_contains(&cl, make_pt(0, 0), 0.0));
}


// -----------------------------------------------------------------------------
// map CRUD, level lighting, groups, resize, & validation
// -----------------------------------------------------------------------------

static void t_light_map_crud_groups_resize(void)
{
    locus_cleanup(light_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    const struct map_light_preset *day = map_light_preset_get(map_light_preset_day);
    const struct map_light_preset *night = map_light_preset_get(map_light_preset_night);
    require(day && night);
    expect(map_light_env_eq(&lvl->lighting, &day->env));

    // Level lighting setter + invalid rejections.
    expect(map_level_set_lighting(m, lvl->id, &night->env));
    expect(map_light_env_eq(&lvl->lighting, &night->env));
    struct map_light_env bad_env = night->env;
    bad_env.sun.elevation = 0.0f;
    expect(!map_level_set_lighting(m, lvl->id, &bad_env));
    expect(!map_level_set_lighting(m, map_id_nil, &day->env));

    // Light CRUD (level-scoped: layer_id is nil, set_layer returns false).
    locus_cleanup(map_light_free) struct map_light l0 =
        light_make_sample(map_light_point, str_lit("Brazier"), make_pt(2.0, 3.0), 1.5f);
    map_id lid0 = map_add_light(m, lvl->id, &l0);
    require(expect_ne(lid0, map_id_nil));
    expect_eq(map_entity_kind(m, lid0), map_kind_light);
    expect(map_entity_valid(m, lid0));
    expect_eq(map_entity_level_id(m, lid0), lvl->id);
    expect_eq(map_entity_layer_id(m, lid0), map_id_nil);
    expect(!map_entity_set_layer(m, lid0, lvl->layers.v[0].id));
    const struct map_asset_ref *aref = map_entity_asset_c(m, lid0);
    require_not_null(aref);
    expect_str_eq(strbuf_cstr(&aref->uri), "pack://cookies/grate.png");

    // Cross-layer group: object on layer 3 + level-scoped light.
    map_id lyr_obj = lvl->layers.v[3].id;
    locus_cleanup(map_object_free) struct map_object obj = map_object_default();
    obj.pos = make_pt(6.0, 3.0);
    map_id oid = map_add_object(m, lyr_obj, &obj);
    require(expect_ne(oid, map_id_nil));

    map_id mems[2] = { oid, lid0 };
    map_id gid = map_add_group(m, lvl->id, str_lit("SconceSet"), map_id_nil, mems, 2);
    require(expect_ne(gid, map_id_nil));
    expect_eq(map_entity_group_id(m, lid0), gid);
    expect(map_entity_in_group(m, lid0, gid));
    expect(map_validate(m));

    // Group transform rotates/scales both object and light, preserving light->z.
    expect(map_entity_transform(m, gid, make_pt(2.0, 3.0), 0.5 * f64_pi, 2.0));
    const struct map_light *gl = map_light_get_c(m, lid0);
    require_not_null(gl);
    expect_near((double) gl->z, 1.5, 0.0);
    expect_near((double) gl->radius.outer, 16.0, 1e-6);
    expect(map_validate(m));

    // Snapshot light, delete, and restore into group.
    locus_cleanup(map_light_free) struct map_light snap = map_light_clone(gl);
    expect(map_del_entity(m, lid0));
    expect_null(map_light_get(m, lid0));
    expect_eq(map_group_get_c(m, gid)->members.len, 1UL);
    expect(map_validate(m));

    expect(map_restore_light(m, lvl->id, &snap));
    expect(!map_restore_light(m, lvl->id, &snap)); // Duplicate ID rejected
    expect_eq(map_group_get_c(m, gid)->members.len, 2UL);
    expect(map_validate(m));

    // Bit-exact map_hist_resize undo/redo with sub-ULP light coords.
    locus_cleanup(light_cleanup_hist) struct hist_tree *hist =
        hist_alloc((struct hist_opts) { .root_label = str_lit("Open") });
    require_not_null(hist);

    struct map_light *ml = map_light_get(m, lid0);
    require_not_null(ml);
    struct pt orig_pos = make_pt(1e-12, -1e-12);
    ml->pos = orig_pos;
    expect(map_entity_sync_spatial(m, lid0));
    struct bbox orig_bb = bvh_bbox(&lvl->spatial, ml->spatial_node);
    expect(map_validate(m));

    expect_ne(map_hist_resize(m, hist, 1000, 500, 0, 0), hist_id_nil);
    expect_near(ml->pos.x, 1000.0 + 1e-12, 1e-9);
    expect(map_validate(m));

    expect(hist_undo(hist, m));
    expect_mem_eq(&ml->pos, &orig_pos, sizeof(orig_pos));
    struct bbox got_bb = bvh_bbox(&lvl->spatial, ml->spatial_node);
    expect_mem_eq(&got_bb, &orig_bb, sizeof(orig_bb));
    expect(map_validate(m));

    expect(hist_redo(hist, m));
    expect(map_validate(m));

    // map_validate catches light placed in layer->items or broken lighting/BVH/group.
    arr_push(&lvl->layers.v[0].items, lid0);
    expect(!map_validate(m));
    lvl->layers.v[0].items.len--;
    expect(map_validate(m));

    lvl->lighting.sun.elevation = 0.0f;
    expect(!map_validate(m));
    lvl->lighting = day->env;
    expect(map_validate(m));

    struct pt saved_p = ml->pos;
    ml->pos.x += 5.0; // Desynced from BVH tight box!
    expect(!map_validate(m));
    ml->pos = saved_p;
    expect(map_validate(m));
}


// -----------------------------------------------------------------------------
// bundle capture / stamp with lights
// -----------------------------------------------------------------------------

static void t_light_bundle_with_lights(void)
{
    locus_cleanup(light_cleanup_map) struct map *m = map_alloc((struct map_opts) {0});
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);

    locus_cleanup(map_light_free) struct map_light l =
        light_make_sample(map_light_cone, str_lit("Sconce"), make_pt(10.0, 10.0), 2.2f);
    l.angle = 0.25f;
    map_id lid = map_add_light(m, lvl->id, &l);

    locus_cleanup(map_object_free) struct map_object o = map_object_default();
    o.pos = make_pt(12.0, 10.0);
    map_id oid = map_add_object(m, lvl->layers.v[3].id, &o);

    map_id gid = map_add_group(m, lvl->id, str_lit("LightRig"), map_id_nil,
                               (map_id[]) { oid, lid }, 2);
    require(lid && oid && gid);

    locus_cleanup(map_bundle_free) struct map_bundle b = {0};
    expect(map_bundle_capture(m, &gid, 1, false, &b));
    strbuf_set_cstr(&b.name, "Sconce Rig");
    expect(map_bundle_valid(&b));
    expect_eq(b.items.len, 3UL); // group, object, light

    // Stamp with flip.x, rotation, and scale: angle = pi - 0.25 + 0.5*pi; z preserved!
    locus_cleanup(arr_cleanup) map_id_arr top_ids = {0};
    locus_cleanup(arr_cleanup) map_id_arr all_ids = {0};
    expect(map_bundle_stamp(m, &b, (struct map_bundle_stamp_opts) {
        .pos = make_pt(25.0, 25.0),
        .angle = 0.5 * f64_pi,
        .scale = 2.0,
        .flip = { .x = true },
    }, &top_ids, &all_ids));
    expect_eq(top_ids.len, 1UL);
    expect_eq(all_ids.len, 3UL);
    expect(map_validate(m));

    bool saw_light = false;
    for (size_t i = 0; i < all_ids.len; ++i) {
        if (map_id_kind(all_ids.v[i]) != map_kind_light) continue;
        const struct map_light *sl = map_light_get_c(m, all_ids.v[i]);
        require_not_null(sl);
        expect_near((double) sl->z, 2.2, 1e-6);
        expect_near((double) sl->radius.outer, 16.0, 1e-6);
        expect_near((double) sl->radius.core, 4.0, 1e-6);
        expect_near((double) sl->radius.source, 1.0, 1e-6);
        float want_angle = (float) (f64_pi - 0.25 + 0.5 * f64_pi);
        expect_near((double) sl->angle, (double) want_angle, 1e-5);
        saw_light = true;
    }
    expect(saw_light);
}


// -----------------------------------------------------------------------------
// lighting presets & prefs light-scale
// -----------------------------------------------------------------------------

static void t_light_presets_and_prefs(void)
{
    // 5 built-in presets: Dawn, Day, Dusk, Night, Dungeon.
    expect_eq(map_light_preset_count(), 5UL);
    for (size_t i = 0; i < map_light_preset_count(); ++i) {
        const struct map_light_preset *p = map_light_preset_at(i);
        require_not_null(p);
        expect(map_light_env_valid(&p->env));
        expect(p->env.shadows.soft_obj_shadows);
        expect(map_light_preset_find(p->key) == p);
        expect(map_light_preset_find_any(p->label) == p);
        expect(map_light_preset_is_builtin_name(p->label));
    }
    expect(map_light_preset_get(map_light_preset_nil) == nullptr);
    expect(map_light_preset_at(5) == nullptr);

    const struct map_light_preset *dungeon = map_light_preset_find(str_lit("dungeon"));
    require_not_null(dungeon);
    expect(!dungeon->env.sun.enabled);
    expect(!dungeon->env.shadows.hard_walls);
    expect(dungeon->env.shadows.obj_shadows);
    expect(dungeon->env.shadows.smooth_obj_edges);
    expect(dungeon->env.shadows.soft_obj_shadows);
    expect(!dungeon->env.shadows.denoise_shadows);
    expect(dungeon->env.ao.enabled);

    struct map_light_env env_cmp = dungeon->env;
    expect(map_light_env_eq(&env_cmp, &dungeon->env));
    env_cmp.shadows.smooth_obj_edges = false;
    expect(!map_light_env_eq(&env_cmp, &dungeon->env));
    env_cmp = dungeon->env;
    env_cmp.shadows.soft_obj_shadows = false;
    expect(!map_light_env_eq(&env_cmp, &dungeon->env));
    env_cmp = dungeon->env;
    env_cmp.shadows.denoise_shadows = true;
    expect(!map_light_env_eq(&env_cmp, &dungeon->env));
    env_cmp = dungeon->env;
    env_cmp.grade.bands = 3;
    expect(!map_light_env_eq(&env_cmp, &dungeon->env));

    // User presets CRUD + 64 limit + built-in collision rejection.
    locus_cleanup(map_light_preset_cfg_free) struct map_light_preset_cfg cfg = {0};
    map_light_preset_cfg_default(&cfg);

    locus_cleanup(map_light_preset_def_free) struct map_light_preset_def res_def =
        map_light_preset_cfg_resolve_default(&cfg);
    expect(res_def.builtin);
    expect_str_eq(strbuf_cstr(&res_def.name), "Day");

    locus_cleanup(map_light_preset_def_free) struct map_light_preset_def collide =
        map_light_preset_def_from_builtin(map_light_preset_dawn);
    expect(!map_light_preset_cfg_upsert(&cfg, &collide)); // Built-in name rejected
    strbuf_set_cstr(&collide.name, " day ");
    expect(!map_light_preset_cfg_upsert(&cfg, &collide)); // Trimmed CI collision rejected

    for (size_t i = 0; i < map_max_user_light_presets; ++i) {
        locus_cleanup(map_light_preset_def_free) struct map_light_preset_def u =
            map_light_preset_def_from_builtin(map_light_preset_dusk);
        strbuf_clear(&u.name);
        strbuf_fmt(&u.name, "Mood %zu", i);
        u.env.ao.strength = 0.25f + (float) i * 0.005f;
        expect(map_light_preset_cfg_upsert(&cfg, &u));
    }
    expect_eq(cfg.user.len, map_max_user_light_presets);

    // 65th distinct user preset fails, updating existing succeeds.
    locus_cleanup(map_light_preset_def_free) struct map_light_preset_def extra =
        map_light_preset_def_from_builtin(map_light_preset_night);
    strbuf_set_cstr(&extra.name, "Extra 65");
    expect(!map_light_preset_cfg_upsert(&cfg, &extra));
    strbuf_set_cstr(&extra.name, "Mood 0");
    extra.env.sun.intensity = 2.5f;
    extra.env.sun.indoor = 0.30f;
    extra.env.shadows.smooth_obj_edges = false;
    extra.env.shadows.soft_obj_shadows = false;
    extra.env.shadows.denoise_shadows = true;
    extra.env.grade = (typeof(extra.env.grade)) {
        .exposure = 1.35f, .knee = 0.65f,
        .shadow_desat = 0.40f, .shadow_floor = 0.08f,
        .band_soft = 0.55f, .bands = 4, .scope = map_light_bands_indoors,
    };
    expect(map_light_preset_cfg_upsert(&cfg, &extra));

    strbuf_set_cstr(&cfg.default_name, "Mood 0");
    map_light_preset_def_free(&res_def);
    res_def = map_light_preset_cfg_resolve_default(&cfg);
    expect(!res_def.builtin);
    expect_near((double) res_def.env.sun.intensity, 2.5, 1e-6);
    expect(!res_def.env.shadows.smooth_obj_edges);
    expect(!res_def.env.shadows.soft_obj_shadows);
    expect(res_def.env.shadows.denoise_shadows);
    expect_eq(res_def.env.grade.bands, 4U);
    expect_eq(res_def.env.grade.scope, map_light_bands_indoors);
    expect_near((double) res_def.env.grade.band_soft, 0.55, 1e-5);

    // Save/load round-trip & file splice preserving unrelated forms.
    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    expect(map_light_preset_cfg_save_mem(&cfg, &saved));

    locus_cleanup(map_light_preset_cfg_free) struct map_light_preset_cfg loaded = {0};
    expect(map_light_preset_cfg_load_mem(&loaded, str_lit("<lp>"), strbuf_str(&saved)));
    expect_str_eq(strbuf_cstr(&loaded.default_name), "Mood 0");
    expect_eq(loaded.user.len, map_max_user_light_presets);
    expect(map_light_preset_def_eq(&loaded.user.v[0], &cfg.user.v[0]));
    expect(!loaded.user.v[0].env.shadows.smooth_obj_edges);
    expect(!loaded.user.v[0].env.shadows.soft_obj_shadows);
    expect(loaded.user.v[0].env.shadows.denoise_shadows);
    expect_near((double) loaded.user.v[0].env.grade.exposure, 1.35, 1e-5);
    expect_near((double) loaded.user.v[0].env.sun.indoor, 0.30, 1e-5);
    expect_near((double) loaded.user.v[0].env.grade.knee, 0.65, 1e-5);
    expect_near((double) loaded.user.v[0].env.grade.shadow_desat, 0.40, 1e-5);
    expect_near((double) loaded.user.v[0].env.grade.shadow_floor, 0.08, 1e-5);
    expect_eq(loaded.user.v[0].env.grade.bands, 4U);
    expect_eq(loaded.user.v[0].env.grade.scope, map_light_bands_indoors);
    expect_near((double) loaded.user.v[0].env.grade.band_soft, 0.55, 1e-5);

    // Backward compat: omitted smooth-obj-edges/soft-obj-shadows/denoise-shadows/grade default cleanly.
    locus_cleanup(map_light_preset_cfg_free) struct map_light_preset_cfg legacy = {0};
    expect(map_light_preset_cfg_load_mem(&legacy, str_lit("<legacy>"),
            str_lit("(light-presets (preset (name \"Legacy\") (shadows (hard-walls true) (obj-shadows true))))")));
    require(expect_eq(legacy.user.len, 1U));
    expect(legacy.user.v[0].env.shadows.hard_walls);
    expect(legacy.user.v[0].env.shadows.obj_shadows);
    expect(legacy.user.v[0].env.shadows.smooth_obj_edges);
    expect(legacy.user.v[0].env.shadows.soft_obj_shadows);
    expect(!legacy.user.v[0].env.shadows.denoise_shadows);
    expect_near((double) legacy.user.v[0].env.grade.exposure, 1.0, 1e-6);
    expect_near((double) legacy.user.v[0].env.sun.indoor, 0.75, 1e-6);
    expect_near((double) legacy.user.v[0].env.grade.knee, 0.80, 1e-6);
    expect_near((double) legacy.user.v[0].env.grade.shadow_desat, 0.0, 1e-6);
    expect_near((double) legacy.user.v[0].env.grade.shadow_floor, 0.0, 1e-6);
    expect_eq(legacy.user.v[0].env.grade.bands, 0U);
    expect_eq(legacy.user.v[0].env.grade.scope, map_light_bands_all);
    expect_near((double) legacy.user.v[0].env.grade.band_soft, (double) map_light_default_band_soft, 1e-6);

    // Remove clears default_name when default user preset is deleted.
    expect(map_light_preset_cfg_remove(&loaded, str_lit("Mood 0")));
    expect(strbuf_empty(&loaded.default_name));
    expect(!map_light_preset_cfg_remove(&loaded, str_lit("Mood 0")));

    // Disk splice preserves unrelated forms.
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("locus_lp_XXXXXX");
    require(dir.ok);
    char cfg_path[PATH_MAX];
    test_join_path(cfg_path, sizeof(cfg_path), dir.path, "locus.cfg");
    struct str path_str = make_str_cstr(cfg_path);
    struct str seed = str_lit("(window (w 1280))\n(prefs (gpu-cache-mb 256))\n");
    expect(file_write_atomic(path_str, seed.str, seed.len, true));
    expect(map_light_preset_cfg_save(&loaded, path_str));

    locus_cleanup(strbuf_free) struct strbuf disk = {0};
    expect(file_read_all(path_str, 65536, &disk));
    expect(str_contains(strbuf_str(&disk), str_lit("(window (w 1280))")));
    expect(str_contains(strbuf_str(&disk), str_lit("(prefs (gpu-cache-mb 256))")));

    locus_cleanup(map_light_preset_cfg_free) struct map_light_preset_cfg disk_lp = {0};
    expect(map_light_preset_cfg_load(&disk_lp, path_str));
    expect_eq(disk_lp.user.len, loaded.user.len);

    // Prefs light-quality + draft-mode & legacy light-scale migration.
    struct map_prefs_cfg prefs = {0};
    expect(map_prefs_cfg_load_mem(&prefs, str_lit("<old>"),
            str_lit("(prefs (gpu-cache-mb 512))")));
    expect_eq(prefs.light_quality, map_light_quality_auto);
    expect_eq(prefs.draft_mode, map_draft_auto);

    expect(map_prefs_cfg_load_mem(&prefs, str_lit("<legacy_low>"),
            str_lit("(prefs (light-scale 0.25))")));
    expect_eq(prefs.light_quality, map_light_quality_low);

    expect(map_prefs_cfg_load_mem(&prefs, str_lit("<legacy_med>"),
            str_lit("(prefs (light-scale 0.5))")));
    expect_eq(prefs.light_quality, map_light_quality_medium);

    expect(map_prefs_cfg_load_mem(&prefs, str_lit("<legacy_auto>"),
            str_lit("(prefs (light-scale 1.0))")));
    expect_eq(prefs.light_quality, map_light_quality_auto);

    // Explicit light-quality takes precedence over legacy light-scale in any order.
    expect(map_prefs_cfg_load_mem(&prefs, str_lit("<explicit_before>"),
            str_lit("(prefs (light-quality high) (light-scale 0.25))")));
    expect_eq(prefs.light_quality, map_light_quality_high);

    expect(map_prefs_cfg_load_mem(&prefs, str_lit("<explicit_after>"),
            str_lit("(prefs (light-scale 0.25) (light-quality high))")));
    expect_eq(prefs.light_quality, map_light_quality_high);

    test_stderr_clear();
    expect(!map_prefs_cfg_load_mem(&prefs, str_lit("<bad_ls>"),
            str_lit("(prefs (light-scale 0))")));
    expect_eq(prefs.light_quality, map_light_quality_auto);

    expect(!map_prefs_cfg_load_mem(&prefs, str_lit("<bad_lq>"),
            str_lit("(prefs (light-quality ultra))")));
    expect_eq(prefs.light_quality, map_light_quality_auto);

    expect(!map_prefs_cfg_load_mem(&prefs, str_lit("<bad_dm>"),
            str_lit("(prefs (draft-mode always))")));
    expect_eq(prefs.draft_mode, map_draft_auto);
    test_stderr_clear();
}

static void t_color_palettes_and_collector(void)
{
    expect_eq(map_palette_preset_count(), 6U);
    for (size_t i = 0; i < map_palette_preset_count(); ++i) {
        const struct map_palette_preset *p = map_palette_preset_at(i);
        require_not_null(p);
        expect_eq(p->len, 16U);
        expect(map_palette_is_builtin_name(p->label));
        expect(map_palette_is_builtin_name(p->key));
    }

    locus_cleanup(map_palette_cfg_free) struct map_palette_cfg cfg = {0};
    map_palette_cfg_default(&cfg);

    locus_cleanup(map_palette_free) struct map_palette def =
        map_palette_cfg_resolve_default(&cfg);
    expect_str_eq(strbuf_cstr(&def.name), "Tabletop Classics");
    expect_eq(def.colors.len, 16U);

    // Built-in name collision rejected; valid user palette accepted.
    locus_cleanup(map_palette_free) struct map_palette collide =
        map_palette_from_builtin(map_palette_preset_dungeon);
    expect(!map_palette_cfg_upsert(&cfg, &collide));

    locus_cleanup(map_palette_free) struct map_palette u = {
        .name = strbuf_from(str_lit("Crypt Swatches")),
    };
    arr_push(&u.colors, make_rgba(0x11, 0x22, 0x33, 0xFF));
    arr_push(&u.colors, make_rgba(0xAA, 0xBB, 0xCC, 0x80));
    expect(map_palette_cfg_upsert(&cfg, &u));
    strbuf_set_cstr(&cfg.default_name, "Crypt Swatches");

    // Round-trip (color-palettes ...) via memory & disk splice.
    locus_cleanup(strbuf_free) struct strbuf saved = {0};
    expect(map_palette_cfg_save_mem(&cfg, &saved));
    locus_cleanup(map_palette_cfg_free) struct map_palette_cfg loaded = {0};
    expect(map_palette_cfg_load_mem(&loaded, str_lit("<pal>"), strbuf_str(&saved)));
    expect_eq(loaded.user.len, 1U);
    expect(map_palette_eq(&loaded.user.v[0], &u));
    expect_str_eq(strbuf_cstr(&loaded.default_name), "Crypt Swatches");

    locus_cleanup(map_palette_free) struct map_palette resolved =
        map_palette_cfg_resolve_default(&loaded);
    expect(map_palette_eq(&resolved, &u));

    // Reject empty, >32 swatch, duplicate CI, or invalid default palette configs.
    test_stderr_clear();
    expect(!map_palette_cfg_load_mem(&loaded, str_lit("<bad_pal>"),
            str_lit("(color-palettes (palette (name \"Empty\") (colors)))")));
    expect(!map_palette_cfg_load_mem(&loaded, str_lit("<dup_pal>"),
            str_lit("(color-palettes (palette (name \"Dup\") (colors #112233FF))"
                    " (palette (name \"dup\") (colors #445566FF)))")));
    static const char nul_def[] = "(color-palettes (default \"a\0b\"))";
    expect(!map_palette_cfg_load_mem(&loaded, str_lit("<nul_def>"),
            make_str(nul_def, sizeof(nul_def) - 1)));
    expect(!map_palette_cfg_load_mem(&loaded, str_lit("<blank_def>"),
            str_lit("(color-palettes (default \"   \"))")));
    test_stderr_clear();

    // Save rejects invalid default_name (NUL / > map_name_max) and duplicate/builtin-colliding user names.
    locus_cleanup(map_palette_cfg_free) struct map_palette_cfg bad_cfg = {0};
    map_palette_cfg_copy(&bad_cfg, &cfg);
    strbuf_set(&bad_cfg.default_name, make_str("a\0b", 3));
    expect(!map_palette_cfg_save_mem(&bad_cfg, &saved));

    char long_def[map_name_max + 2] = {0};
    memset(long_def, 'x', sizeof(long_def) - 1);
    strbuf_set_cstr(&bad_cfg.default_name, long_def);
    expect(!map_palette_cfg_save_mem(&bad_cfg, &saved));

    strbuf_clear(&bad_cfg.default_name);
    arr_push(&bad_cfg.user, map_palette_clone(&u));
    strbuf_set_cstr(&bad_cfg.user.v[bad_cfg.user.len - 1].name, "crypt swatches");
    expect(!map_palette_cfg_save_mem(&bad_cfg, &saved));

    strbuf_set_cstr(&bad_cfg.user.v[bad_cfg.user.len - 1].name, "dungeon");
    expect(!map_palette_cfg_save_mem(&bad_cfg, &saved));
    test_stderr_clear();

    // Removing the default user palette clears default_name.
    expect(map_palette_cfg_load_mem(&loaded, str_lit("<pal>"),
            str_lit("(color-palettes (default \"Crypt Swatches\")"
                    " (palette (name \"Crypt Swatches\") (colors #112233FF)))")));
    expect(map_palette_cfg_remove(&loaded, str_lit("crypt swatches")));
    expect_eq(loaded.user.len, 0U);
    expect(strbuf_empty(&loaded.default_name));

    // Used-color collector skips neutral white tints and deduplicates.
    struct map *m = map_alloc((struct map_opts) { .name = str_lit("Colors") });
    require_not_null(m);
    struct map_level *lvl = map_active_level(m);
    map_id lyr = lvl->layers.v[0].id;

    locus_cleanup(map_object_free) struct map_object obj = map_object_default();
    obj.pos = make_pt(2.0, 2.0);
    obj.tint = rgba_white(); // neutral -> skipped
    obj.custom_color = make_rgba(0xDE, 0xAD, 0xBE, 0xFF);
    expect_ne(map_add_object(m, lyr, &obj), map_id_nil);

    locus_cleanup(map_text_free) struct map_text txt = map_text_default();
    strbuf_set_cstr(&txt.text, "Note");
    txt.pos = make_pt(4.0, 4.0);
    txt.color = make_rgba(0x12, 0x34, 0x56, 0xFF);
    txt.halo.enabled = false;
    expect_ne(map_add_text(m, lyr, &txt), map_id_nil);

    locus_cleanup(arr_cleanup) map_rgba_arr used = {0};
    arr_push(&used, make_rgba(0xDE, 0xAD, 0xBE, 0xFF)); // pre-existing -> deduped
    size_t added = map_collect_used_colors(m, map_palette_max_colors, &used);
    expect_eq(added, 2U); // txt.color + m->grid.color
    expect_eq(used.len, 3U);
    expect(rgba_eq(used.v[1], make_rgba(0x12, 0x34, 0x56, 0xFF)));
    map_free(m);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case light_tests[] = {
    test_case(light_lifecycle_and_validation),
    test_case(light_map_crud_groups_resize),
    test_case(light_bundle_with_lights),
    test_case(light_presets_and_prefs),
    test_case(color_palettes_and_collector),
};
