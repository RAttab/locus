/* map.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"
#include "scenes.h"
#include "map.h"


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct map_area map_bench_make_holed_area(void)
{
    struct map_area area = map_area_default();
    area.origin = make_pt(2.0, 2.0);
    area.roofed = true;

    struct map_curve outer = { .closed = true };
    map_curve_push(&outer, make_pt(2.0, 2.0));
    map_curve_push(&outer, make_pt(26.0, 2.0));
    map_curve_push(&outer, make_pt(26.0, 24.0));
    map_curve_push(&outer, make_pt(16.0, 15.0));
    map_curve_push(&outer, make_pt(2.0, 24.0));
    outer.segs.v[1].kind = map_seg_bulge;
    outer.segs.v[1].bulge = 0.25;
    (void) map_area_add_ring(&area, &outer);
    map_curve_free(&outer);

    struct map_curve hole = { .closed = true };
    map_curve_push(&hole, make_pt(8.0, 6.0));
    map_curve_push(&hole, make_pt(16.0, 6.0));
    map_curve_push(&hole, make_pt(16.0, 12.0));
    map_curve_push(&hole, make_pt(8.0, 12.0));
    (void) map_area_add_ring(&area, &hole);
    map_curve_free(&hole);

    return area;
}


// -----------------------------------------------------------------------------
// curve & area benchmarks
// -----------------------------------------------------------------------------

static bool bench_curve_flatten(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct map_curve c = { .closed = false };
    constexpr size_t npts = 128;
    for (size_t i = 0; i < npts; ++i) {
        double px = (double) i * 0.75;
        double py = 4.0 * sin((double) i * 0.35);
        map_curve_push(&c, make_pt(px, py));
        if (i > 0) {
            struct map_curve_seg *seg = &c.segs.v[i - 1U];
            if ((i % 3U) == 0U) {
                seg->kind = map_seg_cubic;
                seg->c1 = make_pt(px - 0.5, py + 0.8);
                seg->c2 = make_pt(px - 0.25, py - 0.8);
            }
            else if ((i % 3U) == 1U) {
                seg->kind = map_seg_bulge;
                seg->bulge = 0.2;
            }
        }
    }

    struct map_curve_flat flat = {0};
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        bool ok = map_curve_flatten(&c, 0.005, &flat);
        bench_sink_u64(ok ? flat.pts.len : 0U);
    }

    map_curve_flat_free(&flat);
    map_curve_free(&c);
    return true;
}

static bool bench_area_build_floor_wall(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct map_area area = map_bench_make_holed_area();
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.floor.asset = bench_scene_ref("dd:locus.studio/textures/materials/mossy_cobble_tile.png", 256, 256);
    fop.floor.border.enabled = true;
    fop.floor.border.asset = bench_scene_ref("dd:locus.studio/textures/materials/mossy_cobble_border.png", 256, 64);

    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.wall.asset = bench_scene_ref("dd:locus.studio/textures/walls/stone_masonry.png", 256, 64);

    struct map_area_geom geom = {0};
    struct mesh fill = {0}, border = {0}, wall_mesh = {0};
    map_wall_cap_arr caps = {0};

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        bool ok = map_area_eval_geom(&area, 0.01, &geom)
               && map_area_build_floor(&area, &geom, &fop, 0.01, &fill, &border)
               && map_area_build_wall(&area, &geom, &wop, nullptr, 0, 0.01, &wall_mesh, &caps);
        bench_sink_u64(ok ? (fill.elems.len + border.elems.len + wall_mesh.elems.len) : 0U);
    }

    arr_free(&caps);
    mesh_free(&wall_mesh);
    mesh_free(&border);
    mesh_free(&fill);
    map_area_geom_free(&geom);
    map_area_op_free(&wop);
    map_area_op_free(&fop);
    map_area_free(&area);
    return true;
}

static bool bench_area_apply_bool(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct map_area area = map_bench_make_holed_area();
    struct map_curve op_curve = { .closed = true };
    map_curve_push(&op_curve, make_pt(18.0, 6.0));
    map_curve_push(&op_curve, make_pt(30.0, 6.0));
    map_curve_push(&op_curve, make_pt(30.0, 18.0));
    map_curve_push(&op_curve, make_pt(18.0, 18.0));

    struct map_portal ptl = map_portal_default();
    ptl.host.id = 1;
    ptl.host.ring = 1;
    ptl.host.seg = (struct map_seg_pos) { .ix = 0, .t = 0.5 };
    const struct map_portal *hosted[1] = { &ptl };

    struct map_area_bool_result res = {0};
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        bool ok = map_area_apply_bool(
                &area, &op_curve, map_area_bool_union, hosted, 1, 0.01, &res);
        bench_sink_u64(ok ? res.next.rings.len : 0U);
        bench_loop_pause(&lp);
        map_area_bool_result_free(&res);
    }

    map_portal_free(&ptl);
    map_curve_free(&op_curve);
    map_area_free(&area);
    return true;
}

static bool bench_area_build_scatter(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct map_area area = map_bench_make_holed_area();
    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    sop.scatter.seed = ctx->seed ? ctx->seed : 1ULL;
    sop.scatter.density = 2.5;

    static const char *const uris[] = {
        "dd:locus.studio/textures/objects/wooden_table.png",
        "dd:locus.studio/textures/objects/iron_brazier.png",
        "dd:locus.dungeon/textures/objects/stone_pillar.png",
    };
    for (size_t i = 0; i < array_len(uris); ++i) {
        arr_push(&sop.scatter.palette, ((struct map_scatter_entry) {
            .asset = bench_scene_ref(uris[i], 128, 128),
            .weight = 1.0,
        }));
    }

    struct map_area_geom geom = {0};
    assert(map_area_eval_geom(&area, 0.01, &geom));
    map_area_scatter_item_arr items = {0};

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        bool ok = map_area_build_scatter(&area, &geom, &sop, &items);
        bench_sink_u64(ok ? items.len : 0U);
    }

    arr_free(&items);
    map_area_geom_free(&geom);
    map_area_op_free(&sop);
    map_area_free(&area);
    return true;
}


// -----------------------------------------------------------------------------
// wall, brush & grid benchmarks
// -----------------------------------------------------------------------------

static bool bench_wall_split_and_lights(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct map_wall wall = map_wall_default();
    wall.id = make_map_id(map_kind_wall, 1);
    wall.style.asset = bench_scene_ref("dd:locus.studio/textures/walls/stone_masonry.png", 256, 64);

    constexpr size_t segs_n = 64;
    for (size_t i = 0; i <= segs_n; ++i) {
        double a = ((double) i / (double) segs_n) * 2.0 * M_PI * 0.85;
        double r = 10.0 + 1.5 * cos(a * 4.0);
        map_curve_push(&wall.curve, make_pt(r * cos(a), r * sin(a)));
    }

    constexpr size_t portal_n = 12;
    struct map_portal portals[portal_n] = {0};
    const struct map_portal *ptrs[portal_n] = {0};
    for (size_t i = 0; i < portal_n; ++i) {
        portals[i] = map_portal_default();
        portals[i].host.id = wall.id;
        portals[i].host.seg = (struct map_seg_pos) {
            .ix = (uint32_t) ((i * 5U + 2U) % segs_n),
            .t = 0.5,
        };
        portals[i].light.state = (i % 3U == 0U) ? map_portal_open : map_portal_window;
        portals[i].light.opacity = 0.35;
        ptrs[i] = &portals[i];
    }

    struct mesh mesh = {0};
    map_wall_cap_arr caps = {0};
    struct map_curve_flat flat = {0};
    map_light_wall_arr lwalls = {0};

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        arr_clear(&lwalls);
        bool ok = map_wall_build_split(&wall, ptrs, portal_n, 0.01, (struct map_wall_out) {
            .mesh = &mesh, .caps = &caps, .flat = &flat,
        });
        map_wall_extract_lights(&wall, 3.0, ptrs, portal_n, 0.01, &lwalls);
        bench_sink_u64(ok ? (mesh.elems.len + lwalls.len) : 0U);
    }

    arr_free(&lwalls);
    map_curve_flat_free(&flat);
    arr_free(&caps);
    mesh_free(&mesh);
    for (size_t i = 0; i < portal_n; ++i)
        map_portal_free(&portals[i]);
    map_wall_free(&wall);
    return true;
}

static bool bench_brush_dab_apply(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    enum map_brush_mode mode = (enum map_brush_mode) ctx->case_arg;
    constexpr size_t dabs = 100;
    struct map_brush seed_br = map_brush_default();
    seed_br.asset = bench_scene_ref("dd:locus.studio/textures/terrain/stone_flagstone.png", 256, 256);

    if (mode == map_brush_smooth) {
        struct map_brush_dab seed_dab = {
            .mode = map_brush_paint, .radius = 2.2, .softness = 0.5, .strength = 0.85, .noise = 0.6,
        };
        for (size_t i = 0; i < 64; ++i) {
            struct pt p = make_pt(6.0 + (double) (i % 8U) * 1.1, 6.0 + (double) (i / 8U) * 1.1);
            (void) map_brush_dab_apply(&seed_br, nullptr, p, &seed_dab);
        }
    }

    struct map_brush_dab dab = {
        .mode = mode,
        .radius = 1.8,
        .softness = 0.5,
        .strength = 0.75,
        .noise = (mode == map_brush_paint) ? 0.6 : 0.0,
    };

    struct map_brush br = map_brush_clone(&seed_br);
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        uint64_t ok_n = 0;
        for (size_t i = 0; i < dabs; ++i) {
            struct pt p = make_pt(7.0 + (double) (i % 10U) * 0.7, 7.0 + (double) (i / 10U) * 0.7);
            if (map_brush_dab_apply(&br, nullptr, p, &dab)) ok_n++;
        }
        bench_sink_u64(ok_n + br.chunks.len);
        bench_loop_pause(&lp);
        map_brush_free(&br);
        br = map_brush_clone(&seed_br);
    }

    map_brush_free(&br);
    map_brush_free(&seed_br);
    return true;
}

static bool bench_grid_snap_hex(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    constexpr size_t queries = 10000;
    struct map_grid grid = map_grid_default();
    grid.kind = map_grid_hex_pointy;
    grid.snap.hex = map_hex_snap_all;
    grid.w = 64;
    grid.h = 64;

    struct rng rng = make_rng(ctx->seed ^ 0x7777ULL);
    pt_arr pts = {0};
    arr_reserve(&pts, queries);
    for (size_t i = 0; i < queries; ++i)
        arr_push(&pts, make_pt(rng_f64(&rng) * 64.0, rng_f64(&rng) * 64.0));

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double acc = 0.0;
        for (size_t i = 0; i < queries; ++i) {
            struct pt sp = map_grid_snap(&grid, pts.v[i]);
            acc += sp.x + sp.y;
        }
        bench_sink_f64(acc);
    }

    arr_free(&pts);
    return true;
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

static const struct bench_case map_cases[] = {
    { .name = "curve_flatten",         .group = "map", .unit = "ns", .run = bench_curve_flatten },
    { .name = "area_build_floor_wall", .group = "map", .unit = "ns", .run = bench_area_build_floor_wall },
    { .name = "area_apply_bool",       .group = "map", .unit = "ns", .run = bench_area_apply_bool },
    { .name = "area_build_scatter",    .group = "map", .unit = "ns", .run = bench_area_build_scatter },
    { .name = "wall_split_and_lights", .group = "map", .unit = "ns", .run = bench_wall_split_and_lights },
    { .name = "brush_dab_paint_noise", .group = "map", .unit = "ns", .run = bench_brush_dab_apply, .arg = map_brush_paint },
    { .name = "brush_dab_smooth",      .group = "map", .unit = "ns", .run = bench_brush_dab_apply, .arg = map_brush_smooth },
    { .name = "grid_snap_hex",         .group = "map", .unit = "ns", .run = bench_grid_snap_hex },
};

int main(int argc, char *const argv[])
{
    return bench_main("map", map_cases, array_len(map_cases), argc, argv);
}
