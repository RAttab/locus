/* render_light.c
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// lifecycle & dirty tracking
// -----------------------------------------------------------------------------

constexpr float editor_light_overscan = 4.0f;

void editor_light_free(struct editor *ed)
{
    if (!ed) return;
    render_light_free(ed->light.rl);
    render_target_free(ed->light.albedo);
    render_target_free(ed->light.roof_mask);
    render_target_free(ed->light.h_scratch);
    ed->light = (struct editor_light_rt) {0};
}

void editor_set_dyn_light(map_id id)
{
    if (!editor_active) return;
    if (editor_active->light.dyn_light_id == id) return;
    editor_active->light.dyn_light_id = id;
    editor_active->light.dirty.statics = true;
    editor_active->light.dirty.dyn = true;
    engine_redraw();
}

map_id editor_dyn_light(void)
{
    return editor_active ? editor_active->light.dyn_light_id : map_id_nil;
}

static void editor_light_dirty_all(struct editor_light_rt *rt)
{
    rt->dirty.walls = true;
    rt->dirty.heights = true;
    rt->dirty.roof = true;
    rt->dirty.env = true;
    rt->dirty.quality = true;
    rt->dirty.statics = true;
    rt->dirty.dyn = true;
}

static void editor_light_on_session_change(struct editor *ed, uint32_t dirty)
{
    if (!ed) return;
    struct editor_light_rt *rt = &ed->light;

    constexpr uint32_t scene_topics = session_topic_entities
        | session_topic_layers
        | session_topic_levels
        | session_topic_map_meta
        | session_topic_pick;

    if (dirty & session_topic_levels)
        rt->dyn_light_id = map_id_nil;

    if (dirty & scene_topics) {
        rt->dirty.walls = true;
        rt->dirty.heights = true;
        rt->dirty.roof = true;
        rt->dirty.env = true;
        rt->dirty.statics = true;
        rt->dirty.dyn = true;
    }

    if (dirty & session_topic_lights) {
        const struct map *m = session_map();
        const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
        rt->dirty.env = true;
        rt->dirty.quality = true;

        if (rt->dyn_light_id != map_id_nil &&
            (!m || !lvl || !map_light_get_c(m, rt->dyn_light_id) ||
             map_entity_level_id(m, rt->dyn_light_id) != lvl->id))
        {
            rt->dyn_light_id = map_id_nil;
            rt->dirty.statics = true;
            rt->dirty.dyn = true;
        }
        else if (rt->dyn_light_id == map_id_nil || !lvl ||
                 lvl->lights.len != rt->last.lights_len)
        {
            rt->dirty.statics = true;
            rt->dirty.dyn = true;
        }
        else {
            rt->dirty.dyn = true;
        }
    }

    if ((dirty & session_topic_viewport) && session_light_scale() != rt->last.scale)
        rt->dirty.quality = true;
}

static struct render_proj editor_light_cam_world(struct rect area)
{
    double ppc = editor_px_per_cell();
    if (!f64_is_pos(ppc) || area.w <= 0 || area.h <= 0)
        return render_proj_nil();
    struct pt cam = session_cam_center();
    double cw = (double) area.w / ppc;
    double ch = (double) area.h / ppc;
    return make_render_proj(cam.x - 0.5 * cw, cam.y - 0.5 * ch, cw, ch);
}


// -----------------------------------------------------------------------------
// domain sync helpers
// -----------------------------------------------------------------------------

static struct render_light_opts editor_light_make_opts(
        const struct map_level *lvl, struct dim vp, struct render_proj cam_world, float scale)
{
    return (struct render_light_opts) {
        .viewport = vp,
        .world_area = cam_world,
        .scale = scale,
        .overscan = editor_light_overscan,
        .disable_obj_shadows = !lvl->lighting.shadows.obj_shadows,
        .disable_contact_ao = !lvl->lighting.ao.enabled,
        .hard_wall_shadows = lvl->lighting.shadows.hard_walls,
    };
}

static void editor_light_ensure_targets(
        struct editor_light_rt *rt,
        const struct map_level *lvl,
        struct rect area,
        struct render_proj cam_world,
        float scale)
{
    struct engine_scale sc = engine_scale();
    struct dim want_px = make_dim(
            locus_max((unit) 1, (unit) lround((double) area.w * sc.x)),
            locus_max((unit) 1, (unit) lround((double) area.h * sc.y)));

    if (!rt->rl) {
        rt->albedo = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = area, .scale = sc, .fmt = render_target_fmt_srgb8,
        });
        rt->roof_mask = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = area, .scale = sc, .fmt = render_target_fmt_r8,
        });
        rt->rl = render_light_alloc(editor_light_make_opts(lvl, want_px, cam_world, scale));
        rt->last.vp = want_px;
        rt->last.area = area;
        rt->last.cam_world = cam_world;
        rt->last.scale = scale;
        rt->last.lvl_id = lvl->id;
        rt->last.lights_len = lvl->lights.len;
        rt->last.obj_shadows = lvl->lighting.shadows.obj_shadows;
        editor_light_dirty_all(rt);
        return;
    }

    if (lvl->id != rt->last.lvl_id) {
        rt->last.lvl_id = lvl->id;
        rt->last.lights_len = lvl->lights.len;
        rt->dyn_light_id = map_id_nil;
        editor_light_dirty_all(rt);
    }

    if (lvl->lighting.shadows.obj_shadows && !rt->last.obj_shadows)
        rt->dirty.heights = true;
    rt->last.obj_shadows = lvl->lighting.shadows.obj_shadows;

    bool vp_changed = (rt->last.vp.w != want_px.w || rt->last.vp.h != want_px.h ||
                       !rect_eq(rt->last.area, area));
    bool cam_changed = !render_proj_eq(rt->last.cam_world, cam_world);

    if (vp_changed) {
        render_target_resize(rt->albedo, want_px, area);
        render_target_resize(rt->roof_mask, want_px, area);
        rt->last.vp = want_px;
        rt->last.area = area;
    }
    if (vp_changed || cam_changed) {
        render_light_resize(rt->rl, want_px, cam_world);
        rt->last.cam_world = cam_world;
        rt->dirty.roof = true;
        rt->dirty.heights = true;
        rt->dirty.env = true;
    }
    if (cam_changed) {
        double ppc = editor_px_per_cell();
        if (!f64_is_pos(rt->last.wall_ppc) ||
            fabs(ppc - rt->last.wall_ppc) > 0.25 * rt->last.wall_ppc)
        {
            rt->dirty.walls = true;
        }
    }
    if (fabsf(scale - rt->last.scale) > 1e-6f) {
        rt->last.scale = scale;
        rt->dirty.quality = true;
        rt->dirty.heights = true;
    }
}

static void editor_light_sync_roof(
        struct editor *ed, const struct map_level *lvl, struct render_proj cam_world)
{
    struct editor_light_rt *rt = &ed->light;
    double tol = editor_curve_tol(editor_px_per_cell());
    locus_cleanup(poly_free) struct poly roof_poly = {0};

    render_target_begin(rt->roof_mask, rgba_black());
    {
        render_layer rl = render_layer_push(1);
        for (size_t i = 0; i < lvl->areas.len; ++i) {
            const struct map_area *area = &lvl->areas.v[i];
            if (!area->roofed) continue;
            const struct map_area_geom *geom = editor_cache_area_geom(ed, area, tol);
            if (!geom) continue;
            if (!map_area_roof_poly(geom, &roof_poly) || !roof_poly.rings.len) continue;
            render_poly(rl, &roof_poly, (struct render_poly_opts) {
                .color = rgba_white(),
                .area = cam_world,
            });
        }
        render_layer_pop();
    }
    render_target_end();
    rt->dirty.roof = false;
}

static void editor_light_sync_walls(
        struct editor_light_rt *rt, const struct map_level *lvl)
{
    locus_cleanup(arr_cleanup) map_light_wall_arr walls = {0};
    double ppc = editor_px_per_cell();
    double tol = editor_curve_tol(ppc);
    map_level_extract_lights(lvl, true, tol, &walls);

    render_light_walls_clear(rt->rl);
    for (size_t i = 0; i < walls.len; ++i) {
        const struct map_light_wall *w = &walls.v[i];
        render_light_wall(rt->rl, (struct render_light_wall) {
            .a = w->a,
            .b = w->b,
            .height = w->height,
            .tint = w->tint,
            .opacity = w->opacity,
            .bleed = w->bleed,
        });
    }
    rt->last.wall_ppc = ppc;
    rt->dirty.walls = false;
}

static bool editor_light_layer_has_casters(
        const struct map *m, const struct map_layer *layer)
{
    for (size_t i = 0; i < layer->items.len; ++i) {
        map_id id = layer->items.v[i];
        enum map_kind kind = map_id_kind(id);
        if (kind == map_kind_object || kind == map_kind_path) return true;
        if (kind == map_kind_area_op) {
            const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
            if (op && op->kind != map_area_op_wall) return true;
        }
    }
    return false;
}

static void editor_light_sync_heights(
        struct editor *ed, const struct map *m, const struct map_level *lvl)
{
    struct editor_light_rt *rt = &ed->light;
    render_light_objs_clear(rt->rl);

    if (!lvl->lighting.shadows.obj_shadows) {
        rt->dirty.heights = false;
        return;
    }

    struct dim h_vp = render_light_height_viewport(rt->rl);
    struct render_proj pad_area = render_light_pad_area(rt->rl);
    if (h_vp.w <= 0 || h_vp.h <= 0 || !f64_is_pos(pad_area.w) || !f64_is_pos(pad_area.h)) {
        rt->dirty.heights = false;
        return;
    }

    struct rect h_rect = make_rect(0, 0, h_vp.w, h_vp.h);
    if (!rt->h_scratch) {
        rt->h_scratch = render_target_alloc((struct render_target_opts) {
            .viewport = h_vp,
            .area = h_rect,
            .scale = { 1.0f, 1.0f },
            .fmt = render_target_fmt_rgba8,
        });
    }
    else if (render_target_viewport(rt->h_scratch).w != h_vp.w ||
             render_target_viewport(rt->h_scratch).h != h_vp.h)
    {
        render_target_resize(rt->h_scratch, h_vp, h_rect);
    }

    struct bbox pad_bbox = make_bbox(
            pad_area.x, pad_area.y, pad_area.x + pad_area.w, pad_area.y + pad_area.h);
    double h_ppc = (double) h_vp.w / pad_area.w;
    double h_tol = editor_curve_tol(h_ppc);

    for (size_t li = 0; li < lvl->layers.len; ++li) {
        const struct map_layer *layer = &lvl->layers.v[li];
        if (!layer->visible || !layer->printable || !(layer->shadow_h > 0.0)) continue;
        if (!editor_light_layer_has_casters(m, layer)) continue;

        render_target_begin(rt->h_scratch, rgba_nil());
        {
            render_layer hl = render_layer_push(2);
            struct editor_render_ctx hctx = {
                .ed = ed,
                .m = m,
                .lvl = lvl,
                .area = h_rect,
                .vis = { .frame = h_rect, .world = pad_bbox },
                .world_proj = pad_area,
                .ppc = h_ppc,
                .tol = h_tol,
                .pass = editor_ent_heights_only,
                .only_layer_id = layer->id,
                .layers = { .base = hl, .hi = hl, .ov = hl },
                .use_proj_px = true,
            };
            editor_render_entities(&hctx);
            render_layer_pop();
        }
        render_target_end();

        render_light_obj_layer(rt->rl, rt->h_scratch, pad_area, (float) layer->shadow_h, 1.0f);
    }

    rt->dirty.heights = false;
}

static void editor_light_sync_env(
        struct editor_light_rt *rt, const struct map_level *lvl, struct render_proj cam_world)
{
    const struct map_light_env *le = &lvl->lighting;
    render_light_set_env(rt->rl, (struct render_light_env) {
        .ambient = {
            .out = {
                .color = le->ambient.out.color,
                .intensity = le->ambient.out.enabled ? le->ambient.out.intensity : 0.0f,
            },
            .in = {
                .color = le->ambient.in.color,
                .intensity = le->ambient.in.enabled ? le->ambient.in.intensity : 0.0f,
            },
        },
        .roof_mask = rt->roof_mask,
        .roof_area = cam_world,
        .sun = {
            .on = le->sun.enabled,
            .color = le->sun.color,
            .intensity = le->sun.intensity,
            .azimuth = le->sun.azimuth,
            .elevation = le->sun.elevation,
            .angular_radius = le->sun.softness,
        },
        .ao = {
            .radius = le->ao.radius,
            .strength = le->ao.strength,
        },
    });
    rt->dirty.env = false;
}

static struct assets_tex editor_light_resolve_cookie(
        const struct map_light *l, uint64_t *hash, bool *pending)
{
    struct assets_db *db = session_assets_db();
    if (!db) return (struct assets_tex) {0};

    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff = session_pick_entity_asset(l->id, &pick_ref)
        ? &pick_ref : &l->cookie;
    if (strbuf_empty(&eff->uri)) return (struct assets_tex) {0};

    asset_id aid = eff->asset_id ? eff->asset_id : assets_uri_id(strbuf_str(&eff->uri));
    if (!aid) return (struct assets_tex) {0};

    struct assets_tex tex = assets_db_tex_get(db, aid);
    if (!tex.tex) tex = assets_db_thumb_get(db, aid, 0U);
    if (pending && tex.pending) *pending = true;

    if (hash) {
        *hash = hash_value(*hash, l->id);
        *hash = hash_value(*hash, aid);
        *hash = hash_value(*hash, tex.tex);
        *hash = hash_value(*hash, tex.uv);
    }
    return tex;
}

static struct render_light_src editor_light_make_src(
        const struct map_light *l, struct assets_tex cookie)
{
    return (struct render_light_src) {
        .pos = l->pos,
        .z = l->z,
        .radius = l->radius.outer,
        .core_radius = l->radius.core,
        .source_radius = l->radius.source,
        .falloff = map_light_falloff,
        .halo_falloff = map_light_halo_falloff,
        .angle = l->angle,
        .spread = (l->kind == map_light_cone) ? l->cone.spread : 0.0f,
        .cone_soft = (l->kind == map_light_cone) ? l->cone.soft : 0.0f,
        .center = l->color.center,
        .edge = l->color.edge,
        .intensity = l->intensity,
        .cookie = { .tex = cookie.tex, .uv = cookie.uv },
    };
}

static void editor_light_sync_sources(
        struct editor_light_rt *rt, const struct map_level *lvl)
{
    uint64_t cookie_hash = hash_init();
    bool any_pending = false;

    // Scan every lit frame so GPU LRU evictions and async uploads invalidate both buckets.
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        if (!l->enabled || !(l->intensity > 0.0f)) continue;
        (void) editor_light_resolve_cookie(l, &cookie_hash, &any_pending);
    }

    bool rebuild_statics = rt->dirty.statics;
    bool rebuild_dyn = rt->dirty.dyn;
    if (cookie_hash != rt->last.cookie_hash || any_pending != rt->last.pending_cookies) {
        rebuild_statics = true;
        rebuild_dyn = true;
        rt->last.cookie_hash = cookie_hash;
        rt->last.pending_cookies = any_pending;
    }

    rt->last.lights_len = lvl->lights.len;

    if (!rebuild_statics && !rebuild_dyn) {
        if (any_pending) engine_redraw();
        return;
    }

    if (rebuild_statics) render_light_srcs_clear(rt->rl);
    if (rebuild_dyn)     render_light_dyn_clear(rt->rl);

    for (size_t i = 0; i < lvl->lights.len; ++i) {
        const struct map_light *l = &lvl->lights.v[i];
        if (!l->enabled || !(l->intensity > 0.0f)) continue;
        bool is_dyn = (l->id == rt->dyn_light_id);
        if ((is_dyn && !rebuild_dyn) || (!is_dyn && !rebuild_statics)) continue;

        struct assets_tex cookie = editor_light_resolve_cookie(l, nullptr, nullptr);
        if (is_dyn) render_light_dyn_add(rt->rl, editor_light_make_src(l, cookie));
        else        render_light_add(rt->rl, editor_light_make_src(l, cookie));
    }

    rt->dirty.statics = false;
    rt->dirty.dyn = false;
    if (any_pending) engine_redraw();
}

static void editor_light_sync(
        struct editor *ed,
        const struct map *m,
        const struct map_level *lvl,
        struct rect area,
        struct render_proj cam_world)
{
    struct editor_light_rt *rt = &ed->light;
    float scale = session_light_scale();
    editor_light_ensure_targets(rt, lvl, area, cam_world, scale);

    if (rt->dirty.quality) {
        render_light_set_quality(
                rt->rl, editor_light_make_opts(lvl, rt->last.vp, cam_world, scale));
        rt->dirty.quality = false;
    }
    if (rt->dirty.roof)    editor_light_sync_roof(ed, lvl, cam_world);
    if (rt->dirty.walls)   editor_light_sync_walls(rt, lvl);
    if (rt->dirty.heights) editor_light_sync_heights(ed, m, lvl);
    if (rt->dirty.env)     editor_light_sync_env(rt, lvl, cam_world);
    editor_light_sync_sources(rt, lvl);

    render_light_solve(rt->rl);
}
