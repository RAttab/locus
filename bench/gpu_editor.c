/* gpu_editor.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "bench.h"
#include "scenes.h"
#include "io.h"
#include "session.h"
#include "ui.h"
#include "chrome.h"
#include "panels.h"
#include "editor.h"
#include "editor/render.h"


// -----------------------------------------------------------------------------
// host lifecycle & telemetry helpers
// -----------------------------------------------------------------------------

enum gpu_scene_kind : uint8_t
{
    gpu_scene_medium_cows = 0,
    gpu_scene_large_dungeon,
    gpu_scene_from_map,
};

static void gpu_host_event(void *)
{
    chrome_event();
}

static void gpu_host_render(void *)
{
    chrome_render();
}

static void gpu_record_frame(bench_sample_arr *out, double wall_ns)
{
    const struct engine_perf_frame *f = engine_perf_latest_ready();
    struct engine_vram_stats vram = engine_vram_snapshot(false);
    struct bench_sample s = {
        .value_ns = wall_ns,
        .vram_bytes = vram.total_bytes,
    };
    if (f) {
        s.cpu_ns = (double) f->total.cpu_ns;
        s.gpu_ns = (double) f->total.gpu_ns;
        s.counts = f->counts;
        memcpy(s.stage_cpu_ns, f->stage.cpu_ns, sizeof(s.stage_cpu_ns));
        memcpy(s.stage_gpu_ns, f->stage.gpu_ns, sizeof(s.stage_gpu_ns));
    }
    arr_push(out, s);
}

static bool gpu_setup(const struct bench_ctx *ctx, enum gpu_scene_kind sk)
{
    bool has_map = (sk == gpu_scene_from_map) && !str_empty(ctx->map_path);
    bool has_adir = !str_empty(ctx->assets_dir);
    struct str adir = has_adir
        ? ctx->assets_dir
        : ((!has_map && path_is_dir(str_lit("build/visual/assets")))
            ? str_lit("build/visual/assets")
            : str_nil());
    bool mount_user = has_map && !has_adir;

    if (!engine_init_headless((struct engine_headless_opts) {
            .size = make_dim(1280, 800),
            .scale = { 1.0f, 1.0f },
            .gpu = ctx->gpu,
            .drm_node = ctx->drm_node,
        }))
    {
        return false;
    }

    bench_record_gl_info();

    chrome_init((struct chrome_opts) {
        .user_cfg = false,
        .mount_user_assets = mount_user,
        .assets_dir = adir,
    });
    panels_register();
    editor_register();
    chrome_set_level_renderer(editor_render_level_image, nullptr);
    chrome_reset();
    engine_set_host((struct engine_host) {
        .event = gpu_host_event,
        .render = gpu_host_render,
        .close_req = chrome_close_req,
    });
    engine_perf_set_detailed(engine_perf_src_bench, true);

    if (has_map) {
        locus_cleanup(strbuf_free) struct strbuf sexp = {0};
        if (!bench_load_map_or_dump(ctx->map_path, &sexp)) {
            errf("unable to load map or dump '%.*s'", str_fmt(ctx->map_path));
            goto fail;
        }
        locus_cleanup(io_report_free) struct io_report rep = {0};
        if (!session_load_locus_mem(ctx->map_path, strbuf_str(&sexp), &rep)) {
            errf("failed parsing map '%.*s': %s", str_fmt(ctx->map_path),
                    rep.err.len ? strbuf_cstr(&rep.err) : "parse error");
            goto fail;
        }
    }
    else if (sk == gpu_scene_large_dungeon) {
        session_reset_map(bench_scene_large_dungeon(ctx->seed));
    }
    else {
        session_reset_map(bench_scene_medium_cows(ctx->seed));
    }

    session_set_lighting(true);
    engine_step();
    session_zoom_fit();
    engine_step();
    chrome_drain_assets();
    engine_perf_flush();
    return true;

  fail:
    engine_set_host((struct engine_host) {0});
    chrome_close();
    engine_close();
    return false;
}

static void gpu_teardown(void)
{
    editor_set_dyn_light(map_id_nil);
    engine_perf_set_detailed(engine_perf_src_bench, false);
    engine_set_host((struct engine_host) {0});
    chrome_close();
    engine_close();
}


// -----------------------------------------------------------------------------
// target selection helpers
// -----------------------------------------------------------------------------

static map_id gpu_find_or_add_light(void)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return map_id_nil;

    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        if (l->enabled && l->intensity > 0.0f) return l->id;
    }

    struct map_light fallback = map_light_default(map_light_point);
    fallback.pos = make_pt((double) m->grid.w * 0.5, (double) m->grid.h * 0.5);
    fallback.radius.outer = 6.0f;
    fallback.intensity = 1.4f;
    map_id id = session_add_light(lvl->id, &fallback);
    map_light_free(&fallback);
    return id;
}

static map_id gpu_find_or_add_object(void)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return map_id_nil;

    for (size_t i = 0; i < lvl->objects.len; ++i) {
        const struct map_object *obj = &lvl->objects.v[i];
        const struct map_layer *lyr = map_layer_c(m, obj->layer_id, nullptr);
        if (lyr && lyr->visible && lyr->printable && lyr->shadow_h > 0.0)
            return obj->id;
    }
    if (lvl->objects.len > 0) return lvl->objects.v[0].id;

    struct map_object obj = map_object_default();
    obj.pos = make_pt((double) m->grid.w * 0.5, (double) m->grid.h * 0.5);
    map_id id = session_add_object(lvl->active_layer, &obj);
    map_object_free(&obj);
    return id;
}

static void gpu_find_or_add_brush_area(
        map_id *out_layer, map_id *out_brush, map_id *out_area, struct bbox *out_box)
{
    const struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    assert(lvl);

    *out_layer = lvl->active_layer;
    *out_brush = (lvl->brushes.len > 0) ? lvl->brushes.v[0].id : map_id_nil;
    if (*out_brush == map_id_nil) {
        struct map_brush br = map_brush_default();
        *out_brush = session_add_brush(*out_layer, &br);
        map_brush_free(&br);
    }

    *out_area = (lvl->areas.len > 0) ? lvl->areas.v[0].id : map_id_nil;
    if (*out_area == map_id_nil) {
        struct map_area area = map_area_default();
        area.origin = make_pt(4.0, 4.0);
        struct map_curve ring = { .closed = true };
        map_curve_push(&ring, make_pt(4.0, 4.0));
        map_curve_push(&ring, make_pt(10.0, 4.0));
        map_curve_push(&ring, make_pt(10.0, 10.0));
        map_curve_push(&ring, make_pt(4.0, 10.0));
        (void) map_area_add_ring(&area, &ring);
        map_curve_free(&ring);
        *out_area = session_add_area(lvl->id, &area);
        map_area_free(&area);
    }

    const struct map_area *live_a = map_area_get_c(session_map(), *out_area);
    assert(live_a);
    *out_box = map_area_bounds(live_a);
}


// -----------------------------------------------------------------------------
// scenarios 1-7 (canvas & lighting)
// -----------------------------------------------------------------------------

static bool run_pan_lit(const struct bench_ctx *ctx, enum gpu_scene_kind sk, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, sk)) return false;

    struct pt base = session_cam_center();
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        double a = (double) w * 0.35;
        session_set_cam_center(make_pt(base.x + 2.5 * sin(a), base.y + 1.5 * cos(a)));
        engine_step();
        engine_perf_flush();
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        double a = (double) (it + ctx->warmup) * 0.35;
        sys_ts t0 = sys_now();
        session_set_cam_center(make_pt(base.x + 2.5 * sin(a), base.y + 1.5 * cos(a)));
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frame(out, (double) (t1 - t0));
    }
    bench_perf_disable(ctx);

    gpu_teardown();
    return true;
}

static bool run_zoom_lit(const struct bench_ctx *ctx, enum gpu_scene_kind sk, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, sk)) return false;

    double base_z = session_zoom();
    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        double z = base_z * (1.0 + 0.30 * sin((double) w * 0.4));
        session_set_zoom(z);
        engine_step();
        engine_perf_flush();
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        double z = base_z * (1.0 + 0.30 * sin((double) (it + ctx->warmup) * 0.4));
        sys_ts t0 = sys_now();
        session_set_zoom(z);
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frame(out, (double) (t1 - t0));
    }
    bench_perf_disable(ctx);

    gpu_teardown();
    return true;
}

static bool run_light_drag(const struct bench_ctx *ctx, enum gpu_scene_kind sk, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, sk)) return false;

    map_id lid = gpu_find_or_add_light();
    assert(lid != map_id_nil);
    session_select_set(&lid, 1);
    editor_set_dyn_light(lid);
    uint64_t ckey = hist_ckey(session_ckey_ns_light, 1);

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        double sign = (w & 1U) ? -1.0 : 1.0;
        editor_set_dyn_light(lid);
        (void) session_move_entities(&lid, 1, 0.25 * sign, 0.15 * sign, ckey);
        engine_step();
        engine_perf_flush();
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        double sign = (it & 1U) ? -1.0 : 1.0;
        sys_ts t0 = sys_now();
        editor_set_dyn_light(lid);
        (void) session_move_entities(&lid, 1, 0.25 * sign, 0.15 * sign, ckey);
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frame(out, (double) (t1 - t0));
    }
    bench_perf_disable(ctx);

    gpu_teardown();
    return true;
}

static bool run_object_move(const struct bench_ctx *ctx, enum gpu_scene_kind sk, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, sk)) return false;

    map_id oid = gpu_find_or_add_object();
    assert(oid != map_id_nil);
    session_select_set(&oid, 1);
    uint64_t ckey = hist_ckey(session_ckey_ns_object, 1);

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        double sign = (w & 1U) ? -1.0 : 1.0;
        (void) session_move_entities(&oid, 1, 0.25 * sign, 0.15 * sign, ckey);
        engine_step();
        engine_perf_flush();
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        double sign = (it & 1U) ? -1.0 : 1.0;
        sys_ts t0 = sys_now();
        (void) session_move_entities(&oid, 1, 0.25 * sign, 0.15 * sign, ckey);
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frame(out, (double) (t1 - t0));
    }
    bench_perf_disable(ctx);

    gpu_teardown();
    return true;
}

static bool run_static_hover_lit(
        const struct bench_ctx *ctx, enum gpu_scene_kind sk, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, sk)) return false;

    struct rect cr = session_canvas_rect();
    unit cx = cr.x + cr.w / 2;
    unit cy = cr.y + cr.h / 2;

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        double a = (double) w * 0.5;
        struct pos mp = make_pos(
                cx + (unit) llround(80.0 * cos(a)),
                cy + (unit) llround(60.0 * sin(a)));
        ev_inject_mouse(mp, true);
        engine_step();
        engine_perf_flush();
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        double a = (double) (it + ctx->warmup) * 0.5;
        struct pos mp = make_pos(
                cx + (unit) llround(80.0 * cos(a)),
                cy + (unit) llround(60.0 * sin(a)));
        sys_ts t0 = sys_now();
        ev_inject_mouse(mp, true);
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frame(out, (double) (t1 - t0));
    }
    bench_perf_disable(ctx);

    gpu_teardown();
    return true;
}

static bool run_cold_light_and_export(
        const struct bench_ctx *ctx, enum gpu_scene_kind sk, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, sk)) return false;

    const struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    assert(lvl);
    map_id layer_id = lvl->active_layer;
    struct bbox world_rect = map_grid_bounds(&m->grid);

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        (void) session_set_layer_visible(layer_id, false);
        (void) session_set_layer_visible(layer_id, true);
        engine_step();
        engine_perf_flush();
        locus_cleanup(image_free) struct image img = {0};
        (void) editor_render_level_image(
                nullptr, m, lvl->id, world_rect, make_dim(1024, 1024),
                true, true, false, &img);
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        (void) session_set_layer_visible(layer_id, false);
        (void) session_set_layer_visible(layer_id, true);
        engine_step();
        engine_perf_flush();
        locus_cleanup(image_free) struct image img = {0};
        bool ok = editor_render_level_image(
                nullptr, m, lvl->id, world_rect, make_dim(1024, 1024),
                true, true, false, &img);
        sys_ts t1 = sys_now();
        bench_sink_u64(ok ? img.w : 0U);
        gpu_record_frame(out, (double) (t1 - t0));
        if (!ok) {
            bench_perf_disable(ctx);
            gpu_teardown();
            return false;
        }
    }
    bench_perf_disable(ctx);

    gpu_teardown();
    return true;
}

static void gpu_run_brush_bool_step(
        map_id layer_id, map_id brush_id, map_id area_id,
        struct bbox abox, const struct map_curve *operand)
{
    double cx = 0.5 * (abox.x0 + abox.x1);
    double cy = 0.5 * (abox.y0 + abox.y1);
    struct map_brush_dab dab = {
        .mode = map_brush_paint,
        .radius = 1.6,
        .softness = 0.4,
        .strength = 0.85,
        .noise = 0.5,
    };

    if (session_brush_stroke_begin(layer_id, brush_id, nullptr, false) != map_id_nil) {
        for (size_t k = 0; k < 4; ++k) {
            double off = -0.9 + (double) k * 0.6;
            (void) session_brush_stroke_dab(make_pt(cx + off, cy + off * 0.5), &dab);
        }
        (void) session_brush_stroke_commit(str_lit("bench_brush"));
    }
    engine_step();

    (void) session_area_apply_bool(area_id, operand, map_area_bool_union);
    engine_step();
    engine_perf_flush();
}

static bool run_brush_and_area_bool(
        const struct bench_ctx *ctx, enum gpu_scene_kind sk, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, sk)) return false;

    map_id layer_id = map_id_nil, brush_id = map_id_nil, area_id = map_id_nil;
    struct bbox abox = {0};
    gpu_find_or_add_brush_area(&layer_id, &brush_id, &area_id, &abox);

    double cx = 0.5 * (abox.x0 + abox.x1);
    double cy = 0.5 * (abox.y0 + abox.y1);
    struct map_curve operand = { .closed = true };
    map_curve_push(&operand, make_pt(cx - 1.0, cy - 1.0));
    map_curve_push(&operand, make_pt(abox.x1 + 1.5, cy - 1.0));
    map_curve_push(&operand, make_pt(abox.x1 + 1.5, cy + 1.5));
    map_curve_push(&operand, make_pt(cx - 1.0, cy + 1.5));

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        gpu_run_brush_bool_step(layer_id, brush_id, area_id, abox, &operand);
        session_undo();
        session_undo();
        engine_step();
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        gpu_run_brush_bool_step(layer_id, brush_id, area_id, abox, &operand);
        sys_ts t1 = sys_now();
        gpu_record_frame(out, (double) (t1 - t0));

        session_undo();
        session_undo();
        engine_step();
    }
    bench_perf_disable(ctx);

    map_curve_free(&operand);
    gpu_teardown();
    return true;
}


// -----------------------------------------------------------------------------
// scenario 8: assets drawer scroll & search
// -----------------------------------------------------------------------------

static void gpu_type_cstr(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
}

static bool bench_assets_drawer_scroll_search(
        const struct bench_ctx *ctx, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, gpu_scene_medium_cows)) return false;

    chrome_show(chrome_view_assets);
    engine_step();
    chrome_drain_assets();
    engine_perf_flush();

    struct pos search_pos = {0}, clear_pos = {0}, grid_pos = {0};
    if (!chrome_elem_pos(chrome_view_assets, str_lit("assets_search"), &search_pos) ||
        !chrome_elem_pos(chrome_view_assets, str_lit("assets_grid"), &grid_pos))
    {
        err("assets drawer elements not found");
        gpu_teardown();
        return false;
    }
    bool has_clear = chrome_elem_pos(
            chrome_view_assets, str_lit("assets_search_clear"), &clear_pos);

    static const char *const queries[] = {
        "stone",
        "wood",
        "door",
        "torch",
    };

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        if (has_clear) {
            ev_inject_mouse(clear_pos, true);
            ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
            ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
            engine_step();
        }
        ev_inject_mouse(search_pos, true);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        gpu_type_cstr(queries[w % array_len(queries)]);
        engine_step();
        ev_inject_mouse(grid_pos, true);
        ev_inject_scroll(0.0, -3.0);
        engine_step();
        engine_perf_flush();
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        sys_ts t0 = sys_now();
        if (has_clear) {
            ev_inject_mouse(clear_pos, true);
            ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
            ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
            engine_step();
        }
        ev_inject_mouse(search_pos, true);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        gpu_type_cstr(queries[it % array_len(queries)]);
        engine_step();
        ev_inject_mouse(grid_pos, true);
        ev_inject_scroll(0.0, (it & 1U) ? 3.0 : -3.0);
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frame(out, (double) (t1 - t0));
    }
    bench_perf_disable(ctx);

    gpu_teardown();
    return true;
}


// -----------------------------------------------------------------------------
// case wrappers & main
// -----------------------------------------------------------------------------

#define GPU_CASE_WRAPPER(fn_, suffix_, sk_)                                     \
    static bool fn_##_##suffix_(const struct bench_ctx *ctx, bench_sample_arr *out) \
    {                                                                           \
        return fn_(ctx, (sk_), out);                                            \
    }

GPU_CASE_WRAPPER(run_pan_lit,               cows, gpu_scene_medium_cows)
GPU_CASE_WRAPPER(run_zoom_lit,              cows, gpu_scene_medium_cows)
GPU_CASE_WRAPPER(run_light_drag,            cows, gpu_scene_medium_cows)
GPU_CASE_WRAPPER(run_object_move,           cows, gpu_scene_medium_cows)
GPU_CASE_WRAPPER(run_static_hover_lit,      cows, gpu_scene_medium_cows)
GPU_CASE_WRAPPER(run_cold_light_and_export, cows, gpu_scene_medium_cows)
GPU_CASE_WRAPPER(run_brush_and_area_bool,   cows, gpu_scene_medium_cows)

GPU_CASE_WRAPPER(run_pan_lit,               dungeon, gpu_scene_large_dungeon)
GPU_CASE_WRAPPER(run_zoom_lit,              dungeon, gpu_scene_large_dungeon)
GPU_CASE_WRAPPER(run_light_drag,            dungeon, gpu_scene_large_dungeon)
GPU_CASE_WRAPPER(run_object_move,           dungeon, gpu_scene_large_dungeon)
GPU_CASE_WRAPPER(run_static_hover_lit,      dungeon, gpu_scene_large_dungeon)
GPU_CASE_WRAPPER(run_cold_light_and_export, dungeon, gpu_scene_large_dungeon)
GPU_CASE_WRAPPER(run_brush_and_area_bool,   dungeon, gpu_scene_large_dungeon)

GPU_CASE_WRAPPER(run_pan_lit,               map, gpu_scene_from_map)
GPU_CASE_WRAPPER(run_zoom_lit,              map, gpu_scene_from_map)
GPU_CASE_WRAPPER(run_light_drag,            map, gpu_scene_from_map)
GPU_CASE_WRAPPER(run_object_move,           map, gpu_scene_from_map)
GPU_CASE_WRAPPER(run_static_hover_lit,      map, gpu_scene_from_map)
GPU_CASE_WRAPPER(run_cold_light_and_export, map, gpu_scene_from_map)
GPU_CASE_WRAPPER(run_brush_and_area_bool,   map, gpu_scene_from_map)

static const struct bench_case gpu_editor_cases[] = {
    { "pan_lit",                    "medium_cows",   "ns", true, run_pan_lit_cows },
    { "zoom_lit",                   "medium_cows",   "ns", true, run_zoom_lit_cows },
    { "light_drag",                 "medium_cows",   "ns", true, run_light_drag_cows },
    { "object_move",                "medium_cows",   "ns", true, run_object_move_cows },
    { "static_hover_lit",           "medium_cows",   "ns", true, run_static_hover_lit_cows },
    { "cold_light_and_export",      "medium_cows",   "ns", true, run_cold_light_and_export_cows },
    { "brush_and_area_bool",        "medium_cows",   "ns", true, run_brush_and_area_bool_cows },

    { "pan_lit",                    "large_dungeon", "ns", true, run_pan_lit_dungeon },
    { "zoom_lit",                   "large_dungeon", "ns", true, run_zoom_lit_dungeon },
    { "light_drag",                 "large_dungeon", "ns", true, run_light_drag_dungeon },
    { "object_move",                "large_dungeon", "ns", true, run_object_move_dungeon },
    { "static_hover_lit",           "large_dungeon", "ns", true, run_static_hover_lit_dungeon },
    { "cold_light_and_export",      "large_dungeon", "ns", true, run_cold_light_and_export_dungeon },
    { "brush_and_area_bool",        "large_dungeon", "ns", true, run_brush_and_area_bool_dungeon },

    { "assets_drawer_scroll_search", "ui_drawer",    "ns", true, bench_assets_drawer_scroll_search },

    { "pan_lit",                    "map",           "ns", true, run_pan_lit_map },
    { "zoom_lit",                   "map",           "ns", true, run_zoom_lit_map },
    { "light_drag",                 "map",           "ns", true, run_light_drag_map },
    { "object_move",                "map",           "ns", true, run_object_move_map },
    { "static_hover_lit",           "map",           "ns", true, run_static_hover_lit_map },
    { "cold_light_and_export",      "map",           "ns", true, run_cold_light_and_export_map },
    { "brush_and_area_bool",        "map",           "ns", true, run_brush_and_area_bool_map },
};

int main(int argc, char *const argv[])
{
    return bench_main("gpu_editor", gpu_editor_cases, array_len(gpu_editor_cases), argc, argv);
}
