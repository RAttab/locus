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

enum gpu_scenario_kind : uint8_t
{
    gpu_scen_pan_lit = 0,
    gpu_scen_zoom_lit,
    gpu_scen_light_drag,
    gpu_scen_object_move,
    gpu_scen_static_hover_lit,
    gpu_scen_cold_light_and_export,
    gpu_scen_brush_and_area_bool,
};

#define gpu_case_arg(sk_, scen_) (((uint64_t) (sk_) << 8) | (uint64_t) (scen_))

static void gpu_host_event(void *)
{
    chrome_event();
}

static void gpu_host_render(void *)
{
    chrome_render();
}

static uint64_t gpu_latest_seq(void)
{
    const struct engine_perf_frame *f = engine_perf_latest_ready();
    return f ? f->seq : 0ULL;
}

static void gpu_record_frames_since(
        uint64_t prev_seq, double wall_ns, bench_sample_arr *out)
{
    engine_perf_flush();
    const struct engine_perf_frame *frames[engine_perf_hist_cap] = {0};
    size_t n = engine_perf_history(frames, engine_perf_hist_cap, true);

    struct engine_vram_stats vram = engine_vram_snapshot(false);
    struct bench_sample s = {
        .value_ns = wall_ns,
        .vram_bytes = vram.total_bytes,
    };

    for (size_t i = 0; i < n; ++i) {
        const struct engine_perf_frame *f = frames[i];
        if (f->seq <= prev_seq) continue;

        s.cpu_ns += (double) f->total.cpu_ns;
        s.gpu_ns += (double) f->total.gpu_ns;
        s.counts.render.draws += f->counts.render.draws;
        s.counts.render.quads += f->counts.render.quads;
        s.counts.render.tris += f->counts.render.tris;
        s.counts.cache.mesh_hits += f->counts.cache.mesh_hits;
        s.counts.cache.mesh_misses += f->counts.cache.mesh_misses;
        s.counts.cache.brush_uploads += f->counts.cache.brush_uploads;
        s.counts.light.walls = locus_max(s.counts.light.walls, f->counts.light.walls);
        s.counts.light.wall_idx = locus_max(s.counts.light.wall_idx, f->counts.light.wall_idx);
        s.counts.light.statics = locus_max(s.counts.light.statics, f->counts.light.statics);
        s.counts.light.dyns = locus_max(s.counts.light.dyns, f->counts.light.dyns);
        s.counts.light.dirty |= f->counts.light.dirty;
        for (size_t st = 0; st < engine_perf_stage_len; ++st) {
            s.stage.cpu_ns[st] += f->stage.cpu_ns[st];
            s.stage.gpu_ns[st] += f->stage.gpu_ns[st];
        }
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

struct gpu_brush_area_target
{
    map_id layer_id, brush_id, area_id;
    struct bbox box;
};

static struct gpu_brush_area_target gpu_find_or_add_brush_area(void)
{
    const struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    assert(lvl);

    struct gpu_brush_area_target t = {
        .layer_id = map_id_nil,
        .brush_id = map_id_nil,
        .area_id = (lvl->areas.len > 0) ? lvl->areas.v[0].id : map_id_nil,
    };

    for (size_t i = 0; i < lvl->brushes.len; ++i) {
        const struct map_brush *br = &lvl->brushes.v[i];
        const struct map_layer *lyr = map_layer_c(m, br->layer_id, nullptr);
        if (lyr && lyr->visible && !lyr->locked) {
            t.brush_id = br->id;
            t.layer_id = br->layer_id;
            break;
        }
    }

    if (t.brush_id == map_id_nil) {
        const struct map_layer *active = map_layer_c(m, lvl->active_layer, nullptr);
        if (active && active->visible && !active->locked) {
            t.layer_id = active->id;
        }
        else {
            for (size_t i = 0; i < lvl->layers.len; ++i) {
                if (lvl->layers.v[i].visible && !lvl->layers.v[i].locked) {
                    t.layer_id = lvl->layers.v[i].id;
                    break;
                }
            }
        }
        if (t.layer_id == map_id_nil) {
            t.layer_id = lvl->active_layer;
            (void) session_set_layer_visible(t.layer_id, true);
            (void) session_set_layer_locked(t.layer_id, false);
        }

        struct map_brush br = map_brush_default();
        br.asset = bench_scene_ref(
                "dd:locus.studio/textures/terrain/mossy_cobble.png", 256, 256);
        t.brush_id = session_add_brush(t.layer_id, &br);
        map_brush_free(&br);
        assert(t.brush_id != map_id_nil);
    }

    if (t.area_id == map_id_nil) {
        struct map_area area = map_area_default();
        area.origin = make_pt(4.0, 4.0);
        struct map_curve ring = { .closed = true };
        map_curve_push(&ring, make_pt(4.0, 4.0));
        map_curve_push(&ring, make_pt(10.0, 4.0));
        map_curve_push(&ring, make_pt(10.0, 10.0));
        map_curve_push(&ring, make_pt(4.0, 10.0));
        (void) map_area_add_ring(&area, &ring);
        map_curve_free(&ring);
        t.area_id = session_add_area(lvl->id, &area);
        map_area_free(&area);
        assert(t.area_id != map_id_nil);
    }

    const struct map_area *live_a = map_area_get_c(session_map(), t.area_id);
    assert(live_a);
    t.box = map_area_bounds(live_a);
    return t;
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
        uint64_t prev_seq = gpu_latest_seq();
        sys_ts t0 = sys_now();
        session_set_cam_center(make_pt(base.x + 2.5 * sin(a), base.y + 1.5 * cos(a)));
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frames_since(prev_seq, (double) (t1 - t0), out);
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
        uint64_t prev_seq = gpu_latest_seq();
        sys_ts t0 = sys_now();
        session_set_zoom(z);
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frames_since(prev_seq, (double) (t1 - t0), out);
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
        uint64_t prev_seq = gpu_latest_seq();
        sys_ts t0 = sys_now();
        editor_set_dyn_light(lid);
        (void) session_move_entities(&lid, 1, 0.25 * sign, 0.15 * sign, ckey);
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frames_since(prev_seq, (double) (t1 - t0), out);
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
        uint64_t prev_seq = gpu_latest_seq();
        sys_ts t0 = sys_now();
        (void) session_move_entities(&oid, 1, 0.25 * sign, 0.15 * sign, ckey);
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frames_since(prev_seq, (double) (t1 - t0), out);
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
        uint64_t prev_seq = gpu_latest_seq();
        sys_ts t0 = sys_now();
        ev_inject_mouse(mp, true);
        engine_step();
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frames_since(prev_seq, (double) (t1 - t0), out);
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
        uint64_t prev_seq = gpu_latest_seq();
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
        gpu_record_frames_since(prev_seq, (double) (t1 - t0), out);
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
        const struct gpu_brush_area_target *t, const struct map_curve *operand)
{
    double cx = 0.5 * (t->box.x0 + t->box.x1);
    double cy = 0.5 * (t->box.y0 + t->box.y1);
    struct map_brush_dab dab = {
        .mode = map_brush_paint,
        .radius = 1.6,
        .softness = 0.4,
        .strength = 0.85,
        .noise = 0.5,
    };

    map_id sid = session_brush_stroke_begin(t->layer_id, t->brush_id, nullptr, false);
    assert(sid != map_id_nil);
    for (size_t k = 0; k < 4; ++k) {
        double off = -0.9 + (double) k * 0.6;
        bool ok = session_brush_stroke_dab(make_pt(cx + off, cy + off * 0.5), &dab);
        assert(ok);
    }
    hist_id bh = session_brush_stroke_commit(str_lit("bench_brush"));
    assert(bh != hist_id_nil);
    engine_step();

    enum map_area_bool_status bst = session_area_apply_bool(
            t->area_id, operand, map_area_bool_union);
    assert(bst == map_area_bool_ok);
    engine_step();
}

static bool run_brush_and_area_bool(
        const struct bench_ctx *ctx, enum gpu_scene_kind sk, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, sk)) return false;

    struct gpu_brush_area_target target = gpu_find_or_add_brush_area();
    engine_step();
    engine_perf_flush();

    double cx = 0.5 * (target.box.x0 + target.box.x1);
    double cy = 0.5 * (target.box.y0 + target.box.y1);
    struct map_curve operand = { .closed = true };
    map_curve_push(&operand, make_pt(cx - 1.0, cy - 1.0));
    map_curve_push(&operand, make_pt(target.box.x1 + 1.5, cy - 1.0));
    map_curve_push(&operand, make_pt(target.box.x1 + 1.5, cy + 1.5));
    map_curve_push(&operand, make_pt(cx - 1.0, cy + 1.5));

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        hist_id mark = hist_current(session_hist());
        gpu_run_brush_bool_step(&target, &operand);
        session_jump_hist(mark);
        engine_step();
        engine_perf_flush();
    }

    for (uint32_t it = 0; it < ctx->iters; ++it) {
        hist_id mark = hist_current(session_hist());
        uint64_t prev_seq = gpu_latest_seq();
        bench_perf_enable(ctx);
        sys_ts t0 = sys_now();
        gpu_run_brush_bool_step(&target, &operand);
        engine_perf_flush();
        sys_ts t1 = sys_now();
        bench_perf_disable(ctx);
        gpu_record_frames_since(prev_seq, (double) (t1 - t0), out);

        session_jump_hist(mark);
        engine_step();
        engine_perf_flush();
    }

    map_curve_free(&operand);
    gpu_teardown();
    return true;
}


// -----------------------------------------------------------------------------
// scenario 8: assets drawer scroll & search
// -----------------------------------------------------------------------------

struct gpu_assets_drawer_ui
{
    struct pos search_pos;
    struct pos clear_pos;
    struct pos grid_pos;
    bool has_clear;
};

static void gpu_type_cstr(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
}

static void gpu_assets_drawer_step(
        const struct gpu_assets_drawer_ui *ui, const char *query, double scroll_y)
{
    if (ui->has_clear) {
        ev_inject_mouse(ui->clear_pos, true);
        ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
        ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
        engine_step();
    }
    ev_inject_mouse(ui->search_pos, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    gpu_type_cstr(query);
    engine_step();
    ev_inject_mouse(ui->grid_pos, true);
    ev_inject_scroll(0.0, scroll_y);
    engine_step();
}

static bool bench_assets_drawer_scroll_search(
        const struct bench_ctx *ctx, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, gpu_scene_medium_cows)) return false;

    chrome_show(chrome_view_assets);
    engine_step();
    chrome_drain_assets();
    engine_perf_flush();

    struct gpu_assets_drawer_ui ui = {0};
    if (!chrome_elem_pos(chrome_view_assets, str_lit("assets_search"), &ui.search_pos) ||
        !chrome_elem_pos(chrome_view_assets, str_lit("assets_grid"), &ui.grid_pos))
    {
        err("assets drawer elements not found");
        gpu_teardown();
        return false;
    }
    ui.has_clear = chrome_elem_pos(
            chrome_view_assets, str_lit("assets_search_clear"), &ui.clear_pos);

    static const char *const queries[] = {
        "stone",
        "wood",
        "door",
        "torch",
    };

    for (uint32_t w = 0; w < ctx->warmup; ++w) {
        gpu_assets_drawer_step(&ui, queries[w % array_len(queries)], -3.0);
        engine_perf_flush();
    }

    bench_perf_enable(ctx);
    for (uint32_t it = 0; it < ctx->iters; ++it) {
        uint64_t prev_seq = gpu_latest_seq();
        sys_ts t0 = sys_now();
        gpu_assets_drawer_step(
                &ui, queries[it % array_len(queries)], (it & 1U) ? 3.0 : -3.0);
        engine_perf_flush();
        sys_ts t1 = sys_now();
        gpu_record_frames_since(prev_seq, (double) (t1 - t0), out);
    }
    bench_perf_disable(ctx);

    gpu_teardown();
    return true;
}


// -----------------------------------------------------------------------------
// dispatcher & main
// -----------------------------------------------------------------------------

static bool bench_gpu_scenario(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    enum gpu_scene_kind sk = (enum gpu_scene_kind) ((ctx->case_arg >> 8) & 0xFFU);
    enum gpu_scenario_kind scen = (enum gpu_scenario_kind) (ctx->case_arg & 0xFFU);

    switch (scen)
    {
    case gpu_scen_pan_lit:               return run_pan_lit(ctx, sk, out);
    case gpu_scen_zoom_lit:              return run_zoom_lit(ctx, sk, out);
    case gpu_scen_light_drag:            return run_light_drag(ctx, sk, out);
    case gpu_scen_object_move:           return run_object_move(ctx, sk, out);
    case gpu_scen_static_hover_lit:      return run_static_hover_lit(ctx, sk, out);
    case gpu_scen_cold_light_and_export: return run_cold_light_and_export(ctx, sk, out);
    case gpu_scen_brush_and_area_bool:   return run_brush_and_area_bool(ctx, sk, out);
    default:                             return false;
    }
}

static const struct bench_case gpu_editor_cases[] = {
    { "pan_lit",                    "medium_cows",   "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_medium_cows, gpu_scen_pan_lit) },
    { "zoom_lit",                   "medium_cows",   "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_medium_cows, gpu_scen_zoom_lit) },
    { "light_drag",                 "medium_cows",   "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_medium_cows, gpu_scen_light_drag) },
    { "object_move",                "medium_cows",   "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_medium_cows, gpu_scen_object_move) },
    { "static_hover_lit",           "medium_cows",   "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_medium_cows, gpu_scen_static_hover_lit) },
    { "cold_light_and_export",      "medium_cows",   "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_medium_cows, gpu_scen_cold_light_and_export) },
    { "brush_and_area_bool",        "medium_cows",   "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_medium_cows, gpu_scen_brush_and_area_bool) },

    { "pan_lit",                    "large_dungeon", "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_large_dungeon, gpu_scen_pan_lit) },
    { "zoom_lit",                   "large_dungeon", "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_large_dungeon, gpu_scen_zoom_lit) },
    { "light_drag",                 "large_dungeon", "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_large_dungeon, gpu_scen_light_drag) },
    { "object_move",                "large_dungeon", "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_large_dungeon, gpu_scen_object_move) },
    { "static_hover_lit",           "large_dungeon", "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_large_dungeon, gpu_scen_static_hover_lit) },
    { "cold_light_and_export",      "large_dungeon", "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_large_dungeon, gpu_scen_cold_light_and_export) },
    { "brush_and_area_bool",        "large_dungeon", "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_large_dungeon, gpu_scen_brush_and_area_bool) },

    { "assets_drawer_scroll_search", "ui_drawer",    "ns", true, bench_assets_drawer_scroll_search, 0 },

    { "pan_lit",                    "map",           "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_from_map, gpu_scen_pan_lit) },
    { "zoom_lit",                   "map",           "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_from_map, gpu_scen_zoom_lit) },
    { "light_drag",                 "map",           "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_from_map, gpu_scen_light_drag) },
    { "object_move",                "map",           "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_from_map, gpu_scen_object_move) },
    { "static_hover_lit",           "map",           "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_from_map, gpu_scen_static_hover_lit) },
    { "cold_light_and_export",      "map",           "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_from_map, gpu_scen_cold_light_and_export) },
    { "brush_and_area_bool",        "map",           "ns", true, bench_gpu_scenario, gpu_case_arg(gpu_scene_from_map, gpu_scen_brush_and_area_bool) },
};

int main(int argc, char *const argv[])
{
    return bench_main("gpu_editor", gpu_editor_cases, array_len(gpu_editor_cases), argc, argv);
}
