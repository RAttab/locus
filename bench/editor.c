/* editor.c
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
    gpu_scen_pan_unlit,
    gpu_scen_zoom_lit,
    gpu_scen_zoom_lod_lit,
    gpu_scen_zoom_live_lit,
    gpu_scen_light_drag,
    gpu_scen_light_drag_zoomed,
    gpu_scen_light_drag_commit,
    gpu_scen_sun_drag,
    gpu_scen_portal_toggle,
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

static bool gpu_setup(
        const struct bench_ctx *ctx, enum gpu_scene_kind sk, struct dim vp)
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
            .size = vp,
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
    editor_set_live_budget(false);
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

static map_id gpu_find_or_add_portal(void)
{
    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return map_id_nil;

    for (size_t i = 0; i < lvl->portals.len; ++i) {
        if (lvl->portals.v[i].host.id != map_id_nil)
            return lvl->portals.v[i].id;
    }
    if (lvl->portals.len > 0) return lvl->portals.v[0].id;

    struct map_portal p = map_portal_default();
    p.pos = make_pt((double) m->grid.w * 0.5, (double) m->grid.h * 0.5);
    if (lvl->walls.len > 0) {
        p.host.id = lvl->walls.v[0].id;
        p.host.seg = (struct map_seg_pos) { .ix = 0, .t = 0.5 };
    }
    map_id id = session_add_portal(lvl->active_layer, &p);
    map_portal_free(&p);
    return id;
}

struct gpu_brush_area_target
{
    map_id layer_id, brush_id, area_id;
    struct bbox box;
};

static map_id gpu_ensure_unlocked_layer(
        const struct map *m, const struct map_level *lvl)
{
    const struct map_layer *active = map_layer_c(m, lvl->active_layer, nullptr);
    if (active && active->visible && !active->locked) return active->id;

    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].visible && !lvl->layers.v[i].locked)
            return lvl->layers.v[i].id;
    }

    map_id id = lvl->active_layer;
    (void) session_set_layer_visible(id, true);
    (void) session_set_layer_locked(id, false);
    return id;
}

static struct gpu_brush_area_target gpu_find_or_add_brush_area(void)
{
    const struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    assert(lvl);

    struct gpu_brush_area_target t = {
        .layer_id = gpu_ensure_unlocked_layer(m, lvl),
        .area_id = (lvl->areas.len > 0) ? lvl->areas.v[0].id : map_id_nil,
    };

    // Always allocate a fresh empty brush so paint dabs never saturate on --map scenes.
    struct map_brush br = map_brush_default();
    br.asset = bench_scene_ref(
            "dd:locus.studio/textures/terrain/mossy_cobble.png", 256, 256);
    t.brush_id = session_add_brush(t.layer_id, &br);
    map_brush_free(&br);
    assert(t.brush_id != map_id_nil);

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
// canvas & lighting scenarios
// -----------------------------------------------------------------------------

static void gpu_run_pan_loop(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct pt base = session_cam_center();
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double a = (double) lp.step * 0.35;
        session_set_cam_center(make_pt(base.x + 2.5 * sin(a), base.y + 1.5 * cos(a)));
        engine_step();
    }
}

static bool run_pan_lit(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    gpu_run_pan_loop(ctx, out);
    return true;
}

static bool run_zoom_lit(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    double base_z = session_zoom();
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double z = base_z * (1.0 + 0.30 * sin((double) lp.step * 0.4));
        session_set_zoom(z);
        engine_step();
    }
    return true;
}

static bool run_zoom_lod_lit(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    // Full exponential multi-LOD zoom sweep (<=0.35x -> >=6.0x) crossing all
    // Po2 LOD thresholds (k = -2 -> -1 -> 0 -> +1) in synchronous bake mode so
    // full tile-rebake / height-blur throughput is measured directly.
    double base_z = session_zoom();
    double z_lo = fmin(base_z * 0.6, 0.35);
    double z_hi = fmax(base_z * 8.0, 6.0);
    double ratio = z_hi / fmax(z_lo, 0.05);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double phase = 0.5 - 0.5 * cos((double) lp.step * 0.55);
        session_set_zoom(z_lo * pow(ratio, phase));
        engine_step();
    }
    return true;
}

static bool run_zoom_live_lit(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    // Real-world 1440p interactive wheel-zoom burst (0.4x -> 6.5x) with live
    // time-slicing and 150ms zoom-settle LOD deferral enabled.
    editor_set_live_budget(true);
    engine_step();
    engine_perf_flush();

    double base_z = session_zoom();
    double z_lo = fmin(base_z * 0.7, 0.4);
    double z_hi = fmax(base_z * 8.5, 6.5);
    double ratio = z_hi / fmax(z_lo, 0.05);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double phase = 0.5 - 0.5 * cos((double) lp.step * 0.35);
        session_set_zoom(z_lo * pow(ratio, phase));
        engine_step();
    }
    return true;
}

static bool run_light_drag(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    map_id lid = gpu_find_or_add_light();
    assert(lid != map_id_nil);
    session_select_set(&lid, 1);
    editor_set_dyn_light(lid);
    uint64_t ckey = hist_ckey(session_ckey_ns_light, 1);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double sign = (lp.step & 1U) ? -1.0 : 1.0;
        editor_set_dyn_light(lid);
        (void) session_move_entities(&lid, 1, 0.25 * sign, 0.15 * sign, ckey);
        engine_step();
    }
    return true;
}

static bool run_light_drag_zoomed(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    // Real-world 1440p deep-zoom (6.5x, ~416 dip/cell) live light drag with
    // live budget active: catches uncapped dyn.rl resolution/height-RT bloat.
    map_id lid = gpu_find_or_add_light();
    assert(lid != map_id_nil);
    const struct map_light *l = map_light_get_c(session_map(), lid);
    assert(l);

    editor_set_live_budget(true);
    session_set_cam_center(l->pos);
    session_set_zoom(6.5);
    session_select_set(&lid, 1);
    engine_step();
    editor_set_dyn_light(lid);
    engine_step();
    engine_perf_flush();
    uint64_t ckey = hist_ckey(session_ckey_ns_light, 3);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double sign = (lp.step & 1U) ? -1.0 : 1.0;
        editor_set_dyn_light(lid);
        (void) session_move_entities(&lid, 1, 0.12 * sign, 0.08 * sign, ckey);
        engine_step();
    }
    return true;
}

static bool run_light_drag_commit(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    // Complete light-edit lifecycle (isolate -> drag -> commit/release) at
    // 2.0x zoom (LOD k = +1) measuring start/end static tile rebake cost.
    map_id lid = gpu_find_or_add_light();
    assert(lid != map_id_nil);
    const struct map_light *l = map_light_get_c(session_map(), lid);
    assert(l);

    editor_set_live_budget(true);
    session_set_cam_center(l->pos);
    session_set_zoom(2.0);
    session_select_set(&lid, 1);
    engine_step();
    engine_perf_flush();
    uint64_t ckey = hist_ckey(session_ckey_ns_light, 4);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double sign = (lp.step & 1U) ? -1.0 : 1.0;
        editor_set_dyn_light(lid);
        (void) session_move_entities(&lid, 1, 0.20 * sign, 0.12 * sign, ckey);
        engine_step();
        editor_set_dyn_light(map_id_nil);
        engine_step();
    }
    return true;
}

static bool run_object_move(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    map_id oid = gpu_find_or_add_object();
    assert(oid != map_id_nil);
    session_select_set(&oid, 1);
    uint64_t ckey = hist_ckey(session_ckey_ns_object, 1);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double sign = (lp.step & 1U) ? -1.0 : 1.0;
        (void) session_move_entities(&oid, 1, 0.25 * sign, 0.15 * sign, ckey);
        engine_step();
    }
    return true;
}

static bool run_static_hover_lit(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    struct rect cr = session_canvas_rect();
    unit cx = cr.x + cr.w / 2;
    unit cy = cr.y + cr.h / 2;

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        double a = (double) lp.step * 0.5;
        struct pos mp = make_pos(
                cx + (unit) llround(80.0 * cos(a)),
                cy + (unit) llround(60.0 * sin(a)));
        ev_inject_mouse(mp, true);
        engine_step();
    }
    return true;
}

static bool run_cold_light_and_export(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    const struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    assert(lvl);
    map_id layer_id = lvl->active_layer;
    struct bbox world_rect = map_grid_bounds(&m->grid);

    bool ok = true;
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        (void) session_set_layer_visible(layer_id, false);
        (void) session_set_layer_visible(layer_id, true);
        engine_step();
        engine_perf_flush();
        struct image img = {0};
        ok = editor_render_level_image(
                nullptr, m, lvl->id, world_rect, make_dim(1024, 1024),
                true, true, false, &img);
        bench_sink_u64(ok ? img.w : 0U);
        bench_loop_pause(&lp);
        image_free(&img);
        if (!ok) break;
    }
    return ok;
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

static bool run_brush_and_area_bool(const struct bench_ctx *ctx, bench_sample_arr *out)
{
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

    hist_id mark = hist_current(session_hist());
    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        gpu_run_brush_bool_step(&target, &operand);
        bench_loop_pause(&lp);
        session_jump_hist(mark);
        engine_step();
    }

    map_curve_free(&operand);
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
    if (!gpu_setup(ctx, gpu_scene_medium_cows, make_dim(1280, 800))) return false;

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

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        gpu_assets_drawer_step(
                &ui, queries[lp.step % array_len(queries)], (lp.step & 1U) ? 3.0 : -3.0);
    }

    gpu_teardown();
    return true;
}


// -----------------------------------------------------------------------------
// dispatcher & main
// -----------------------------------------------------------------------------

static bool run_pan_unlit(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    session_set_lighting(false);
    engine_step();
    engine_perf_flush();
    gpu_run_pan_loop(ctx, out);
    return true;
}

static bool run_sun_drag(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    const struct map *m = session_map();
    const struct map_level *lvl = map_active_level_c(m);
    assert(lvl);
    map_id lvl_id = lvl->id;
    struct map_light_env env = lvl->lighting;
    env.sun.enabled = true;
    if (env.sun.intensity <= 0.0f) env.sun.intensity = 1.0f;
    float base_az = env.sun.azimuth;
    uint64_t ckey = hist_ckey(session_ckey_ns_light, 2);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        env.sun.azimuth = base_az + (float) (lp.step + 1U) * 0.08f;
        (void) session_set_level_lighting(lvl_id, &env, str_lit("bench_sun"), ckey);
        engine_step();
    }
    return true;
}

static bool run_portal_toggle(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    map_id pid = gpu_find_or_add_portal();
    assert(pid != map_id_nil);
    const struct map_portal *cur = map_portal_get_c(session_map(), pid);
    assert(cur);
    struct map_portal prop = map_portal_clone(cur);
    uint64_t ckey = hist_ckey(session_ckey_ns_portal, 1);

    locus_cleanup(bench_loop_end) struct bench_loop lp = bench_loop_begin(ctx, out);
    while (bench_loop_next(&lp)) {
        prop.light.state = (lp.step & 1U) ? map_portal_closed : map_portal_open;
        (void) session_set_portals_props(&pid, 1, &prop, str_lit("bench_portal"), ckey);
        engine_step();
    }

    map_portal_free(&prop);
    return true;
}

static bool bench_blur_below_pan(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    if (!gpu_setup(ctx, gpu_scene_medium_cows, make_dim(1280, 800))) return false;

    map_id upper_id = session_add_level(str_lit("Upper Floor"), 1);
    assert(upper_id != map_id_nil);
    assert(session_set_active_level(upper_id));
    (void) session_set_level_bg(
            upper_id, str_nil(), 0, 0, 1.0, rgba_white(), true, 0);

    const struct map_level *lvl = map_active_level_c(session_map());
    assert(lvl);
    struct map_wall w = map_wall_default();
    w.style.asset = bench_scene_ref("dd:locus.studio/textures/walls/stone_masonry.png", 256, 64);
    map_curve_push(&w.curve, make_pt(10.0, 8.0));
    map_curve_push(&w.curve, make_pt(26.0, 8.0));
    map_curve_push(&w.curve, make_pt(26.0, 18.0));
    (void) session_add_wall(lvl->active_layer, &w);
    map_wall_free(&w);

    for (size_t i = 0; i < 4; ++i) {
        struct map_light l = map_light_default(map_light_point);
        l.pos = make_pt(13.0 + (double) i * 3.5, 13.0);
        l.radius.outer = 6.5f;
        l.intensity = 1.3f;
        (void) session_add_light(upper_id, &l);
        map_light_free(&l);
    }

    engine_step();
    engine_perf_flush();
    gpu_run_pan_loop(ctx, out);
    gpu_teardown();
    return true;
}

static bool bench_gpu_scenario(const struct bench_ctx *ctx, bench_sample_arr *out)
{
    enum gpu_scene_kind sk = (enum gpu_scene_kind) ((ctx->case_arg >> 8) & 0xFFU);
    enum gpu_scenario_kind scen = (enum gpu_scenario_kind) (ctx->case_arg & 0xFFU);
    bool hi_res = (scen == gpu_scen_zoom_live_lit || scen == gpu_scen_light_drag_zoomed);
    struct dim vp = hi_res ? make_dim(2560, 1440) : make_dim(1280, 800);
    if (!gpu_setup(ctx, sk, vp)) return false;

    bool ok = false;
    switch (scen)
    {
    case gpu_scen_pan_lit:               { ok = run_pan_lit(ctx, out); break; }
    case gpu_scen_pan_unlit:             { ok = run_pan_unlit(ctx, out); break; }
    case gpu_scen_zoom_lit:              { ok = run_zoom_lit(ctx, out); break; }
    case gpu_scen_zoom_lod_lit:          { ok = run_zoom_lod_lit(ctx, out); break; }
    case gpu_scen_zoom_live_lit:         { ok = run_zoom_live_lit(ctx, out); break; }
    case gpu_scen_light_drag:            { ok = run_light_drag(ctx, out); break; }
    case gpu_scen_light_drag_zoomed:     { ok = run_light_drag_zoomed(ctx, out); break; }
    case gpu_scen_light_drag_commit:     { ok = run_light_drag_commit(ctx, out); break; }
    case gpu_scen_sun_drag:              { ok = run_sun_drag(ctx, out); break; }
    case gpu_scen_portal_toggle:         { ok = run_portal_toggle(ctx, out); break; }
    case gpu_scen_object_move:           { ok = run_object_move(ctx, out); break; }
    case gpu_scen_static_hover_lit:      { ok = run_static_hover_lit(ctx, out); break; }
    case gpu_scen_cold_light_and_export: { ok = run_cold_light_and_export(ctx, out); break; }
    case gpu_scen_brush_and_area_bool:   { ok = run_brush_and_area_bool(ctx, out); break; }
    default:                             { break; }
    }

    gpu_teardown();
    return ok;
}

#define gpu_scene_cases(grp_, sk_, map_) \
    { .name = "pan_lit",               .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_pan_lit) }, \
    { .name = "pan_unlit",             .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_pan_unlit) }, \
    { .name = "zoom_lit",              .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_zoom_lit) }, \
    { .name = "zoom_lod_lit",          .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_zoom_lod_lit) }, \
    { .name = "zoom_live_lit",         .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_zoom_live_lit) }, \
    { .name = "light_drag",            .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_light_drag) }, \
    { .name = "light_drag_zoomed",     .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_light_drag_zoomed) }, \
    { .name = "light_drag_commit",     .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_light_drag_commit) }, \
    { .name = "sun_drag",              .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_sun_drag) }, \
    { .name = "portal_toggle",         .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_portal_toggle) }, \
    { .name = "object_move",           .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_object_move) }, \
    { .name = "static_hover_lit",      .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_static_hover_lit) }, \
    { .name = "cold_light_and_export", .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_cold_light_and_export) }, \
    { .name = "brush_and_area_bool",   .group = (grp_), .unit = "ns", .is_gpu = true, .needs_map = (map_), .run = bench_gpu_scenario, .arg = gpu_case_arg((sk_), gpu_scen_brush_and_area_bool) }

static const struct bench_case editor_cases[] = {
    gpu_scene_cases("medium_cows",   gpu_scene_medium_cows,   false),
    { .name = "blur_below_pan",             .group = "medium_cows",   .unit = "ns", .is_gpu = true, .run = bench_blur_below_pan },
    gpu_scene_cases("large_dungeon", gpu_scene_large_dungeon, false),
    { .name = "assets_drawer_scroll_search", .group = "ui_drawer",    .unit = "ns", .is_gpu = true, .run = bench_assets_drawer_scroll_search },
    gpu_scene_cases("map",           gpu_scene_from_map,      true),
};
#undef gpu_scene_cases

int main(int argc, char *const argv[])
{
    return bench_main("editor", editor_cases, array_len(editor_cases), argc, argv);
}
