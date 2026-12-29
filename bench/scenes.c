/* scenes.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "scenes.h"


// -----------------------------------------------------------------------------
// asset ref & curve helpers
// -----------------------------------------------------------------------------

static struct map_asset_ref scene_ref(const char *uri_cstr, uint32_t w, uint32_t h)
{
    struct str uri = make_str_cstr(uri_cstr);
    struct map_asset_ref ref = {
        .asset_id = map_asset_uri_id(uri),
        .w = w,
        .h = h,
    };
    strbuf_set(&ref.uri, uri);
    return ref;
}

static struct map_curve scene_rect_curve(double x, double y, double w, double h)
{
    struct map_curve c = { .closed = true };
    map_curve_push(&c, make_pt(x, y));
    map_curve_push(&c, make_pt(x + w, y));
    map_curve_push(&c, make_pt(x + w, y + h));
    map_curve_push(&c, make_pt(x, y + h));
    return c;
}

static void scene_add_room_walls(
        struct map *m, map_id layer_id,
        double x, double y, double w, double h,
        const char *wall_uri, map_id *out_walls)
{
    struct pt corners[4] = {
        make_pt(x, y),
        make_pt(x + w, y),
        make_pt(x + w, y + h),
        make_pt(x, y + h),
    };
    for (size_t i = 0; i < 4; ++i) {
        struct map_wall wall = map_wall_default();
        wall.style.asset = scene_ref(wall_uri, 256, 64);
        map_curve_push(&wall.curve, corners[i]);
        map_curve_push(&wall.curve, corners[(i + 1U) % 4U]);
        map_id wid = map_add_wall(m, layer_id, &wall);
        map_wall_free(&wall);
        assert(wid != map_id_nil);
        if (out_walls) out_walls[i] = wid;
    }
}

static void scene_add_hosted_portal(
        struct map *m, map_id layer_id, map_id wall_id, double t,
        enum map_portal_light light_state, const char *uri_cstr)
{
    struct map_portal ptl = map_portal_default();
    ptl.asset = scene_ref(uri_cstr, 256, 64);
    ptl.host.id = wall_id;
    ptl.host.seg = (struct map_seg_pos) { .ix = 0, .t = t };
    ptl.light.state = light_state;
    ptl.light.opacity = (light_state == map_portal_window) ? 0.35 : 1.0;
    map_id pid = map_add_portal(m, layer_id, &ptl);
    map_portal_free(&ptl);
    assert(pid != map_id_nil);
}

static void scene_add_light_pt(
        struct map *m, map_id lvl_id, struct rng *rng,
        double x, double y, float outer, float z, struct rgba col)
{
    struct map_light l = map_light_default(map_light_point);
    l.pos = make_pt(x, y);
    l.z = z;
    l.radius.outer = outer;
    l.radius.core = outer * 0.35f;
    l.radius.source = 0.25f + (float) rng_f64(rng) * 0.4f;
    l.intensity = 1.1f + (float) rng_f64(rng) * 0.6f;
    l.color.center = col;
    l.color.edge = make_rgba(col.r, (uint8_t) (col.g / 2U), (uint8_t) (col.b / 2U), 255);
    map_id lid = map_add_light(m, lvl_id, &l);
    map_light_free(&l);
    assert(lid != map_id_nil);
}

static void scene_add_object(
        struct map *m, map_id layer_id, struct rng *rng,
        double x, double y, const char *uri_cstr, uint32_t w, uint32_t h)
{
    struct map_object obj = map_object_default();
    obj.asset = scene_ref(uri_cstr, w, h);
    obj.pos = make_pt(x, y);
    obj.angle = rng_f64(rng) * 2.0 * M_PI;
    obj.scale = 0.75 + rng_f64(rng) * 0.6;
    map_id oid = map_add_object(m, layer_id, &obj);
    map_object_free(&obj);
    assert(oid != map_id_nil);
}

static void scene_add_path(
        struct map *m, map_id layer_id, struct rng *rng,
        double x0, double y0, double dx, double dy, size_t pts_n,
        const char *uri_cstr)
{
    struct map_path path = map_path_default();
    path.style.asset = scene_ref(uri_cstr, 256, 128);
    path.curve.catmull_rom = true;
    for (size_t i = 0; i < pts_n; ++i) {
        double t = (double) i / (double) locus_max(pts_n - 1U, (size_t) 1U);
        double jx = (rng_f64(rng) - 0.5) * 0.8;
        double jy = (rng_f64(rng) - 0.5) * 0.8;
        map_curve_push(&path.curve, make_pt(x0 + dx * t + jx, y0 + dy * t + jy));
    }
    map_id pid = map_add_path(m, layer_id, &path);
    map_path_free(&path);
    assert(pid != map_id_nil);
}

static void scene_add_roofed_area(
        struct map *m, map_id lvl_id, map_id floor_layer_id, map_id wall_layer_id,
        double x, double y, double w, double h,
        const char *floor_uri, const char *wall_uri)
{
    struct map_area area = map_area_default();
    area.roofed = true;
    area.origin = make_pt(x, y);
    struct map_curve ring = scene_rect_curve(x, y, w, h);
    (void) map_area_add_ring(&area, &ring);
    map_curve_free(&ring);
    map_id aid = map_add_area(m, lvl_id, &area);
    map_area_free(&area);
    assert(aid != map_id_nil);

    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.floor.asset = scene_ref(floor_uri, 256, 256);
    assert(map_add_area_op(m, aid, floor_layer_id, &fop) != map_id_nil);
    map_area_op_free(&fop);

    if (wall_uri && wall_layer_id != map_id_nil) {
        struct map_area_op wop = map_area_op_default(map_area_op_wall);
        wop.wall.asset = scene_ref(wall_uri, 256, 64);
        assert(map_add_area_op(m, aid, wall_layer_id, &wop) != map_id_nil);
        map_area_op_free(&wop);
    }
}

static void scene_paint_brush(
        struct map *m, map_id layer_id, struct rng *rng,
        const char *uri_cstr, double x0, double y0, double x1, double y1,
        size_t steps, double radius)
{
    struct map_brush br = map_brush_default();
    br.asset = scene_ref(uri_cstr, 256, 256);
    map_id bid = map_add_brush(m, layer_id, &br);
    map_brush_free(&br);
    assert(bid != map_id_nil);

    struct map_brush *live = map_brush_get(m, bid);
    assert(live);

    struct map_brush_dab dab = {
        .mode = map_brush_paint,
        .radius = radius,
        .softness = 0.45,
        .strength = 0.85,
        .noise = 0.4,
    };
    double acc = 0.0;
    struct pt prev = make_pt(x0, y0);
    for (size_t i = 0; i <= steps; ++i) {
        double t = (double) i / (double) locus_max(steps, (size_t) 1U);
        struct pt cur = make_pt(
                x0 + (x1 - x0) * t + (rng_f64(rng) - 0.5) * 0.6,
                y0 + (y1 - y0) * t + (rng_f64(rng) - 0.5) * 0.6);
        if (i == 0) (void) map_brush_dab_apply(live, nullptr, cur, &dab);
        else        (void) map_brush_stroke_seg(live, nullptr, prev, cur, &dab, &acc);
        prev = cur;
    }
}

static struct map *scene_alloc_grid(
        const char *name, uint32_t w, uint32_t h,
        const double *heights, size_t heights_len,
        map_id *out_lvl_id, map_id *out_layers)
{
    struct map_grid grid = map_grid_default();
    grid.w = w;
    grid.h = h;
    grid.ppi = 300;
    grid.visible = true;

    struct map *m = map_alloc((struct map_opts) {
        .name = make_str_cstr(name),
        .grid = grid,
    });
    assert(m);

    struct map_level *lvl = map_active_level(m);
    assert(lvl && lvl->layers.len >= 1);
    *out_lvl_id = lvl->id;

    // Ensure exact number of shadow-casting layers requested.
    while (lvl->layers.len > 1) {
        map_id lid = lvl->layers.v[lvl->layers.len - 1U].id;
        assert(map_del_layer(m, lid));
    }
    assert(map_layer_set_height(m, lvl->layers.v[0].id, heights[0]));
    out_layers[0] = lvl->layers.v[0].id;

    for (size_t i = 1; i < heights_len; ++i) {
        struct map_layer_def def = {
            .shadow_h = heights[i],
            .visible = true,
            .printable = true,
        };
        strbuf_setf(&def.name, "Layer %zu", i + 1U);
        out_layers[i] = map_add_layer(m, lvl->id, &def, i);
        map_layer_def_free(&def);
        assert(out_layers[i] != map_id_nil);
    }
    assert(map_set_active_layer(m, out_layers[1 < heights_len ? 1 : 0]));
    return m;
}


// -----------------------------------------------------------------------------
// synthetic map scenes
// -----------------------------------------------------------------------------

struct map *bench_scene_small_lit(uint64_t seed)
{
    struct rng rng = make_rng(seed);
    static constexpr double heights[] = { 0.0, 1.0, 2.5, 3.0 };
    map_id lvl_id = map_id_nil;
    map_id layers[4] = {0};
    struct map *m = scene_alloc_grid("small_lit", 16, 12, heights, 4, &lvl_id, layers);

    struct map_level *lvl = map_level(m, lvl_id);
    map_level_set_bg(
            lvl, str_lit("dd:locus.studio/textures/terrain/mossy_cobble.png"),
            256, 256, 1.0, rgba_white(), false);
    lvl->lighting.shadows.obj_shadows = true;
    lvl->lighting.shadows.soft_obj_shadows = true;
    lvl->lighting.shadows.smooth_obj_edges = true;
    lvl->lighting.ao.enabled = true;

    scene_add_roofed_area(
            m, lvl_id, layers[0], map_id_nil, 4.0, 3.0, 8.0, 6.0,
            "dd:locus.studio/textures/materials/mossy_cobble_tile.png", nullptr);

    map_id walls[4] = {0};
    scene_add_room_walls(
            m, layers[2], 4.0, 3.0, 8.0, 6.0,
            "dd:locus.studio/textures/walls/stone_masonry.png", walls);
    scene_add_hosted_portal(
            m, layers[2], walls[0], 0.5, map_portal_window,
            "dd:locus.studio/textures/portals/arched_window.png");
    scene_add_hosted_portal(
            m, layers[2], walls[2], 0.5, map_portal_closed,
            "dd:locus.studio/textures/portals/oak_door.png");

    scene_add_path(
            m, layers[0], &rng, 1.0, 10.5, 14.0, -1.5, 8,
            "dd:locus.studio/textures/paths/cobble_road.png");

    static const char *const objs[] = {
        "dd:locus.studio/textures/objects/wooden_table.png",
        "dd:locus.studio/textures/objects/iron_brazier.png",
        "dd:locus.studio/textures/objects/colorable/velvet_chair.png",
    };
    for (size_t i = 0; i < 25; ++i) {
        double x = 1.5 + rng_f64(&rng) * 13.0;
        double y = 1.5 + rng_f64(&rng) * 9.0;
        scene_add_object(m, layers[1 + (i % 2U)], &rng, x, y, objs[i % array_len(objs)], 128, 128);
    }

    for (size_t i = 0; i < 4; ++i) {
        double lx = 3.0 + (double) (i % 2U) * 10.0;
        double ly = 3.0 + (double) (i / 2U) * 6.0;
        scene_add_light_pt(m, lvl_id, &rng, lx, ly, 5.5f, 1.5f, make_rgba(255, 190, 110, 255));
    }
    return m;
}

struct map *bench_scene_medium_cows(uint64_t seed)
{
    struct rng rng = make_rng(seed);
    static constexpr double heights[] = { 0.5, 1.0, 2.5, 3.0, 3.5 };
    map_id lvl_id = map_id_nil;
    map_id layers[5] = {0};
    struct map *m = scene_alloc_grid("medium_cows", 23, 16, heights, 5, &lvl_id, layers);

    // Add second level to mirror 2-level Cows workspace.
    map_id lvl2_id = map_add_level(m, str_lit("Upper"), 1);
    assert(lvl2_id != map_id_nil);
    assert(map_set_active_level(m, lvl_id));

    struct map_level *lvl = map_level(m, lvl_id);
    map_level_set_bg(
            lvl, str_lit("dd:locus.studio/textures/terrain/mossy_cobble.png"),
            256, 256, 1.0, rgba_white(), false);
    lvl->lighting.ambient.out.enabled = true;
    lvl->lighting.ambient.out.color = make_rgba(166, 156, 224, 255);
    lvl->lighting.ambient.out.intensity = 0.45f;
    lvl->lighting.ambient.in.enabled = true;
    lvl->lighting.ambient.in.color = make_rgba(92, 74, 78, 255);
    lvl->lighting.ambient.in.intensity = 0.26f;
    lvl->lighting.sun.enabled = true;
    lvl->lighting.sun.color = make_rgba(255, 148, 118, 255);
    lvl->lighting.sun.intensity = 0.90f;
    lvl->lighting.sun.indoor = 0.65f;
    lvl->lighting.sun.azimuth = 2.65f;
    lvl->lighting.sun.elevation = 0.30f;
    lvl->lighting.sun.softness = 0.07f;
    lvl->lighting.shadows.hard_walls = false;
    lvl->lighting.shadows.obj_shadows = true;
    lvl->lighting.shadows.smooth_obj_edges = true;
    lvl->lighting.shadows.soft_obj_shadows = true;
    lvl->lighting.ao.enabled = true;
    lvl->lighting.ao.radius = 0.85f;
    lvl->lighting.ao.strength = 0.45f;

    scene_add_roofed_area(
            m, lvl_id, layers[0], map_id_nil, 11.0, 2.5, 9.5, 7.5,
            "dd:locus.studio/textures/materials/mossy_cobble_tile.png", nullptr);

    map_id walls[4] = {0};
    scene_add_room_walls(
            m, layers[2], 11.0, 2.5, 9.5, 7.5,
            "dd:locus.studio/textures/walls/stone_masonry.png", walls);
    for (size_t w = 0; w < 4; ++w) {
        scene_add_hosted_portal(
                m, layers[2], walls[w], 0.25, map_portal_window,
                "dd:locus.studio/textures/portals/arched_window.png");
        scene_add_hosted_portal(
                m, layers[2], walls[w], 0.75, map_portal_window,
                "dd:locus.studio/textures/portals/arched_window.png");
    }
    scene_add_hosted_portal(
            m, layers[2], walls[3], 0.5, map_portal_closed,
            "dd:locus.studio/textures/portals/oak_door.png");

    scene_add_path(
            m, layers[0], &rng, 1.0, 12.0, 20.0, -3.5, 10,
            "dd:locus.studio/textures/paths/cobble_road.png");
    scene_add_path(
            m, layers[0], &rng, 2.0, 3.5, 7.0, 10.0, 9,
            "dd:locus.studio/textures/paths/river_stream.png");

    static const char *const brush_uris[] = {
        "dd:locus.studio/textures/terrain/stone_flagstone.png",
        "dd:locus.studio/textures/terrain/mossy_cobble.png",
    };
    for (size_t b = 0; b < 4; ++b) {
        scene_paint_brush(
                m, layers[b % 2U], &rng, brush_uris[b % 2U],
                2.0 + (double) b * 4.5, 2.0, 5.0 + (double) b * 4.2, 13.5, 10, 1.4);
    }

    static const char *const objs[] = {
        "dd:locus.studio/textures/objects/wooden_table.png",
        "dd:locus.studio/textures/objects/iron_brazier.png",
        "dd:locus.studio/textures/objects/colorable/velvet_chair.png",
        "dd:locus.studio/textures/objects/colorable/heraldic_banner.png",
    };
    for (size_t i = 0; i < 52; ++i) {
        double x = 1.5 + rng_f64(&rng) * 20.0;
        double y = 1.5 + rng_f64(&rng) * 13.0;
        scene_add_object(m, layers[i % 5U], &rng, x, y, objs[i % array_len(objs)], 128, 128);
    }

    for (size_t i = 0; i < 17; ++i) {
        double lx = 1.5 + rng_f64(&rng) * 20.0;
        double ly = 1.5 + rng_f64(&rng) * 13.0;
        struct rgba col = (i % 3U == 0U)
            ? make_rgba(232, 74, 28, 255)
            : make_rgba(255, 180, 95, 255);
        scene_add_light_pt(m, lvl_id, &rng, lx, ly, 4.5f, 1.8f, col);
    }
    return m;
}

struct map *bench_scene_large_dungeon(uint64_t seed)
{
    struct rng rng = make_rng(seed);
    static constexpr double heights[] = { 0.5, 1.0, 2.0, 3.0, 4.0 };
    map_id lvl_id = map_id_nil;
    map_id layers[5] = {0};
    struct map *m = scene_alloc_grid("large_dungeon", 60, 60, heights, 5, &lvl_id, layers);

    struct map_level *lvl = map_level(m, lvl_id);
    map_level_set_bg(
            lvl, str_lit("dd:locus.dungeon/textures/terrain/basalt_floor.png"),
            256, 256, 1.0, rgba_white(), false);
    lvl->lighting.ambient.out.enabled = true;
    lvl->lighting.ambient.out.intensity = 0.25f;
    lvl->lighting.ambient.in.enabled = true;
    lvl->lighting.ambient.in.intensity = 0.18f;
    lvl->lighting.sun.enabled = true;
    lvl->lighting.sun.intensity = 0.6f;
    lvl->lighting.shadows.obj_shadows = true;
    lvl->lighting.shadows.soft_obj_shadows = true;
    lvl->lighting.shadows.smooth_obj_edges = true;
    lvl->lighting.ao.enabled = true;
    lvl->lighting.ao.radius = 0.9f;
    lvl->lighting.ao.strength = 0.4f;

    // 32 rooms -> 128 wall segments + doors/windows + 8 roofed areas.
    for (size_t ry = 0; ry < 4; ++ry) {
        for (size_t rx = 0; rx < 8; ++rx) {
            double x = 3.0 + (double) rx * 7.0;
            double y = 3.0 + (double) ry * 14.0;
            double w = 5.2, h = 10.5;
            if (((rx + ry) & 1U) == 0U && ry < 2) {
                scene_add_roofed_area(
                        m, lvl_id, layers[0], map_id_nil, x, y, w, h,
                        "dd:locus.dungeon/textures/terrain/basalt_floor.png", nullptr);
            }
            map_id walls[4] = {0};
            scene_add_room_walls(
                    m, layers[2], x, y, w, h,
                    "dd:locus.dungeon/textures/walls/obsidian_wall.png", walls);
            scene_add_hosted_portal(
                    m, layers[2], walls[0], 0.5, map_portal_window,
                    "dd:locus.studio/textures/portals/arched_window.png");
            scene_add_hosted_portal(
                    m, layers[2], walls[2], 0.5, map_portal_closed,
                    "dd:locus.dungeon/textures/portals/rune_door.png");
        }
    }

    for (size_t p = 0; p < 6; ++p) {
        scene_add_path(
                m, layers[0], &rng, 2.0, 6.0 + (double) p * 9.0, 56.0, 2.0, 14,
                "dd:locus.dungeon/textures/paths/lava_crack.png");
    }

    for (size_t b = 0; b < 6; ++b) {
        scene_paint_brush(
                m, layers[b % 2U], &rng, "dd:locus.studio/textures/terrain/stone_flagstone.png",
                4.0 + (double) b * 9.0, 4.0, 8.0 + (double) b * 8.0, 54.0, 16, 2.2);
    }

    static const char *const objs[] = {
        "dd:locus.dungeon/textures/objects/stone_pillar.png",
        "dd:locus.studio/textures/objects/wooden_table.png",
        "dd:locus.studio/textures/objects/iron_brazier.png",
        "dd:locus.studio/textures/objects/colorable/velvet_chair.png",
    };
    for (size_t i = 0; i < 520; ++i) {
        double x = 1.5 + rng_f64(&rng) * 57.0;
        double y = 1.5 + rng_f64(&rng) * 57.0;
        scene_add_object(m, layers[i % 5U], &rng, x, y, objs[i % array_len(objs)], 128, 128);
    }

    for (size_t i = 0; i < 56; ++i) {
        double lx = 3.0 + rng_f64(&rng) * 54.0;
        double ly = 3.0 + rng_f64(&rng) * 54.0;
        if ((i % 4U) == 0U) {
            struct map_light cone = map_light_default(map_light_cone);
            cone.pos = make_pt(lx, ly);
            cone.z = 2.0f;
            cone.radius.outer = 7.0f;
            cone.radius.core = 2.5f;
            cone.intensity = 1.4f;
            cone.angle = (float) (rng_f64(&rng) * 2.0 * M_PI);
            cone.cone.spread = 0.55f;
            cone.cone.soft = 0.15f;
            cone.color.center = make_rgba(140, 210, 255, 255);
            cone.color.edge = make_rgba(70, 120, 220, 255);
            assert(map_add_light(m, lvl_id, &cone) != map_id_nil);
            map_light_free(&cone);
        }
        else {
            scene_add_light_pt(
                    m, lvl_id, &rng, lx, ly, 6.5f, 1.8f,
                    make_rgba(255, 165, 90, 255));
        }
    }
    return m;
}

struct map *bench_scene_brush_heavy(uint64_t seed)
{
    struct rng rng = make_rng(seed);
    static constexpr double heights[] = { 0.0, 1.0, 2.0, 3.0 };
    map_id lvl_id = map_id_nil;
    map_id layers[4] = {0};
    struct map *m = scene_alloc_grid("brush_heavy", 40, 40, heights, 4, &lvl_id, layers);

    static const char *const brush_uris[] = {
        "dd:locus.studio/textures/terrain/stone_flagstone.png",
        "dd:locus.studio/textures/terrain/mossy_cobble.png",
        "dd:locus.dungeon/textures/terrain/basalt_floor.png",
    };
    for (size_t b = 0; b < 6; ++b) {
        scene_paint_brush(
                m, layers[b % 3U], &rng, brush_uris[b % array_len(brush_uris)],
                2.0, 4.0 + (double) b * 5.5, 38.0, 5.0 + (double) b * 5.5, 36, 2.6);
    }

    // Multi-ring concave areas with holes.
    for (size_t a = 0; a < 3; ++a) {
        double ox = 4.0 + (double) a * 11.0;
        double oy = 6.0;
        struct map_area area = map_area_default();
        area.origin = make_pt(ox, oy);
        struct map_curve outer = { .closed = true };
        map_curve_push(&outer, make_pt(ox, oy));
        map_curve_push(&outer, make_pt(ox + 9.0, oy));
        map_curve_push(&outer, make_pt(ox + 9.0, oy + 24.0));
        map_curve_push(&outer, make_pt(ox + 5.0, oy + 14.0));
        map_curve_push(&outer, make_pt(ox, oy + 24.0));
        (void) map_area_add_ring(&area, &outer);
        map_curve_free(&outer);

        struct map_curve hole = scene_rect_curve(ox + 2.0, oy + 3.0, 4.0, 5.0);
        (void) map_area_add_ring(&area, &hole);
        map_curve_free(&hole);

        map_id aid = map_add_area(m, lvl_id, &area);
        map_area_free(&area);
        assert(aid != map_id_nil);

        struct map_area_op fop = map_area_op_default(map_area_op_floor);
        fop.floor.asset = scene_ref("dd:locus.studio/textures/materials/mossy_cobble_tile.png", 256, 256);
        assert(map_add_area_op(m, aid, layers[0], &fop) != map_id_nil);
        map_area_op_free(&fop);
    }
    return m;
}


// -----------------------------------------------------------------------------
// map / debug dump extraction & synthetic assets.idx
// -----------------------------------------------------------------------------

static bool scene_extract_locus_map(struct str src, struct strbuf *out_sexp)
{
    size_t pos = 0;
    while (pos < src.len) {
        size_t hit = str_find(str_drop_head(src, pos), str_lit("(locus-map"));
        if (hit == SIZE_MAX) return false;
        size_t abs_pos = pos + hit;
        bool at_bol = (abs_pos == 0 || src.str[abs_pos - 1U] == '\n');
        if (at_bol) {
            pos = abs_pos;
            break;
        }
        pos = abs_pos + 1U;
    }
    if (pos >= src.len) return false;

    size_t depth = 0;
    bool in_str = false;
    bool in_comment = false;
    size_t end = SIZE_MAX;

    for (size_t i = pos; i < src.len; ++i) {
        char c = src.str[i];
        if (in_comment) {
            if (c == '\n') in_comment = false;
            continue;
        }
        if (in_str) {
            if (c == '\\' && i + 1U < src.len) { ++i; continue; }
            if (c == '"') in_str = false;
            continue;
        }
        if (c == ';') { in_comment = true; continue; }
        if (c == '"') { in_str = true; continue; }
        if (c == '(') { depth++; continue; }
        if (c == ')') {
            if (depth == 0) return false;
            depth--;
            if (depth == 0) {
                end = i + 1U;
                break;
            }
        }
    }

    if (end == SIZE_MAX || depth != 0) return false;
    strbuf_set(out_sexp, str_slice(src, pos, end));
    return true;
}

bool bench_load_map_or_dump(struct str path, struct strbuf *out_sexp)
{
    assert(out_sexp);
    strbuf_clear(out_sexp);
    if (str_empty(path)) return false;

    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    if (!file_read_all(path, file_read_default_max, &raw)) return false;

    struct str view = strbuf_str(&raw);
    if (str_starts_with(view, str_lit("timestamp:")))
        return scene_extract_locus_map(view, out_sexp);

    strbuf_set(out_sexp, view);
    return true;
}

bool bench_build_synthetic_assets_idx(
        uint64_t seed, size_t count, struct strbuf *out_idx)
{
    assert(out_idx);
    strbuf_clear(out_idx);
    if (!count) return false;

    struct rng rng = make_rng(seed);
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};

    constexpr size_t pack_n = 12;
    static const char *const tag_words[] = {
        "stone", "wood", "brick", "moss", "dungeon", "tavern", "forest",
        "water", "metal", "glow", "ruin", "arcane", "floor", "wall",
        "door", "window", "torch", "table", "chair", "crate", "pillar",
        "cobble", "marble", "crimson",
    };
    static const char *const nouns[] = {
        "pillar", "torch", "crate", "table", "chair", "barrel", "chest",
        "altar", "statue", "brazier", "banner", "rug", "arch", "slab",
        "cobble", "flagstone",
    };
    static const char *const adjs[] = {
        "ancient", "broken", "ornate", "mossy", "iron", "wooden", "stone",
        "gilded", "dark", "carved", "weathered", "polished",
    };
    static constexpr enum asset_kind kinds[] = {
        asset_kind_object, asset_kind_floor, asset_kind_path,
        asset_kind_wall, asset_kind_portal, asset_kind_light,
    };

    uint32_t tag_ids[array_len(tag_words)] = {0};
    for (size_t i = 0; i < array_len(tag_words); ++i)
        tag_ids[i] = assets_builder_intern_tag(&b, make_str_cstr(tag_words[i]));

    arr_reserve(&b.packs, pack_n);
    uint32_t pack_counts[pack_n] = {0};
    for (size_t p = 0; p < pack_n; ++p) {
        char pid[32] = {0}, pname[48] = {0}, ppath[64] = {0};
        snprintf(pid, sizeof(pid), "pack_%02zu", p);
        snprintf(pname, sizeof(pname), "Synthetic Pack %zu", p);
        snprintf(ppath, sizeof(ppath), "/synthetic/pack_%02zu.dungeondraft_pack", p);
        arr_push(&b.packs, ((struct assets_pack_rec) {
            .pack_id = assets_builder_add_str(&b, make_str_cstr(pid)),
            .name = assets_builder_add_str(&b, make_str_cstr(pname)),
            .author = assets_builder_add_str(&b, str_lit("Locus Bench")),
            .version = assets_builder_add_str(&b, str_lit("1.0")),
            .disk_path = assets_builder_add_str(&b, make_str_cstr(ppath)),
            .root_ix = 0,
            .is_pack_file = 1,
        }));
    }

    arr_reserve(&b.entries, count);
    arr_reserve(&b.asset_tags, count * 3U);

    for (size_t i = 0; i < count; ++i) {
        uint32_t pix = (uint32_t) (i % pack_n);
        enum asset_kind kind = kinds[i % array_len(kinds)];
        const char *adj = adjs[rng_uni(&rng, 0, array_len(adjs))];
        const char *noun = nouns[rng_uni(&rng, 0, array_len(nouns))];

        char name[64] = {0}, rel[96] = {0}, uri[128] = {0};
        struct str kind_s = asset_kind_str(kind);
        snprintf(name, sizeof(name), "%s_%s_%05zu", adj, noun, i);
        snprintf(rel, sizeof(rel), "textures/%.*s/%s.png", str_fmt(kind_s), name);
        snprintf(uri, sizeof(uri), "dd:pack_%02u/textures/%.*s/%s.png",
                pix, str_fmt(kind_s), name);

        uint32_t t0 = (uint32_t) (i % array_len(tag_words));
        uint32_t t1 = (uint32_t) ((t0 + 1U + rng_uni(&rng, 0, array_len(tag_words) - 1U))
                % array_len(tag_words));
        uint32_t tag_off = (uint32_t) b.asset_tags.len;
        arr_push(&b.asset_tags, tag_ids[t0]);
        arr_push(&b.asset_tags, tag_ids[t1]);

        struct str uri_s = make_str_cstr(uri);
        arr_push(&b.entries, ((struct assets_entry_rec) {
            .id = assets_uri_id(uri_s),
            .uri = assets_builder_add_str(&b, uri_s),
            .name = assets_builder_add_str(&b, make_str_cstr(name)),
            .rel_path = assets_builder_add_str(&b, make_str_cstr(rel)),
            .disk_path = b.packs.v[pix].disk_path,
            .pck = { .off = 1024ULL + i * 512ULL, .size = 512ULL },
            .pack_ix = pix,
            .w = 256,
            .h = 256,
            .tags = { .off = tag_off, .len = 2 },
            .kind = kind,
            .flags = asset_flag_from_pack | ((i % 4U == 0U) ? asset_flag_colorable : 0),
        }));
        pack_counts[pix]++;
    }

    for (size_t p = 0; p < pack_n; ++p)
        b.packs.v[p].entry_count = pack_counts[p];

    return assets_idx_encode(&b, out_idx);
}
