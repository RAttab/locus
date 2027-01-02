/* render_entities.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// entity renderers (path, wall, portal)
// -----------------------------------------------------------------------------

static void editor_render_portal_overlays(
        const struct editor_render_ctx *ctx, const struct map_portal *ptl,
        const struct map_portal_pose *pose, struct rect dst,
        struct assets_tex tex, bool hi_entity)
{
    if (!ctx->draw_overlays) return;
    const typeof(editor_st.portal) *ps = &editor_st.portal;

    if (hi_entity && ctx->hi.tint.a > 0) {
        if (tex.tex != 0) {
            render_tex(ctx->layers.hi, tex.tex, dst, (struct render_tex_opts) {
                .tint = ctx->hi.tint,
                .uv = tex.uv,
                .angle = (float) pose->angle,
                .flip_y = ptl->flipped,
                .alpha_mask = true,
            });
        }
        else {
            render_rect(ctx->layers.hi, dst, (struct render_rect_opts) {
                .fill = ctx->hi.tint,
                .radius = ps->radius,
                .angle = (float) pose->angle,
            });
        }
    }

    bool selected = ptl->id && session_is_selected(ptl->id);
    if (selected) {
        render_rect(ctx->layers.ov, dst, (struct render_rect_opts) {
            .stroke = ps->sel.color,
            .stroke_width = ps->sel.width,
            .radius = ps->radius,
            .angle = (float) pose->angle,
        });
    }

    if (!selected && session_tool() != session_tool_portal) return;

    struct rgba bcol = (ptl->light.state == map_portal_open)
        ? ps->badge.state.open
        : ((ptl->light.state == map_portal_window)
            ? ps->badge.state.window : ps->badge.state.closed);
    struct pos sc = editor_ctx_world_to_screen(ctx, pose->center);
    unit bw = locus_max(ps->badge.min_w, dst.w / 2);
    unit bh = ps->badge.h;
    struct rect br = make_rect(sc.x - bw / 2, sc.y - bh / 2, bw, bh);
    render_rect(ctx->layers.ov, br, (struct render_rect_opts) {
        .fill = bcol,
        .stroke = ps->badge.border.color,
        .stroke_width = ps->badge.border.width,
        .radius = ps->badge.radius,
        .angle = (float) pose->angle,
    });
}

static void editor_render_portal_one(
        const struct editor_render_ctx *ctx,
        const struct map_portal *ptl,
        const struct map_wall *opt_host,
        const struct map_curve_flat *opt_host_flat,
        bool hi_entity,
        uint8_t alpha_mul)
{
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(ctx, ptl->id, &ptl->asset, &pick_ref, &eff_ref);

    struct map_portal eff = *ptl;
    eff.asset = *eff_ref;
    editor_ref_fill_dims(&eff.asset);

    struct map_portal_pose pose = {0};
    if (!map_portal_pose_eval(&eff, opt_host, opt_host_flat, &pose))
        return;

    if (!bbox_empty(ctx->vis.world)) {
        struct bbox pb = map_obb_bounds(
                pose.center, pose.width, pose.thickness, pose.angle);
        if (!bbox_empty(pb) && !bbox_intersects(pb, ctx->vis.world))
            return;
    }

    struct assets_tex tex = editor_ent_tex(eff_ref);
    if (!eff.asset.w && tex.w) eff.asset.w = tex.w;
    if (!eff.asset.h && tex.h) eff.asset.h = tex.h;

    struct rect dst = editor_ctx_quad_rect(ctx, pose.center, pose.width, pose.thickness);
    const typeof(editor_st.portal) *ps = &editor_st.portal;

    if (!ctx->skip_base) {
        if (tex.tex != 0) {
            render_tex(ctx->layers.base, tex.tex, dst, (struct render_tex_opts) {
                .tint = rgba_alpha(rgba_white(), alpha_mul),
                .uv = tex.uv,
                .angle = (float) pose.angle,
                .flip_y = ptl->flipped,
            });
        }
        else if (editor_asset_is_missing(eff_ref)) {
            if (ctx->pass != editor_ent_heights_only) {
                editor_render_missing_rect(
                        ctx->layers.base, dst, (float) pose.angle, ps->radius, alpha_mul);
                editor_render_missing_cross(
                        ctx, ctx->layers.base, pose.center, pose.width, pose.thickness,
                        pose.angle, alpha_mul);
            }
        }
        else {
            struct rgba fill = editor_st.untex.portal;
            struct rgba stroke = ps->fallback.color;
            fill.a = editor_scale_alpha(fill.a, alpha_mul);
            stroke.a = editor_scale_alpha(stroke.a, alpha_mul);
            render_rect(ctx->layers.base, dst, (struct render_rect_opts) {
                .fill = fill,
                .stroke = stroke,
                .stroke_width = ps->fallback.width,
                .radius = ps->radius,
                .angle = (float) pose.angle,
            });
        }
    }

    editor_render_portal_overlays(ctx, ptl, &pose, dst, tex, hi_entity);
}

static void editor_render_path_item(
        const struct editor_render_ctx *ctx, const struct map_path *path, bool hi_entity)
{
    struct editor_mesh_entry *e = editor_ensure_entity_entry(
            ctx->ed, ctx->m, path->id, ctx->tol, !ctx->use_proj_px);
    if (!e || !e->mesh.elems.len) return;

    struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(ctx, path->id, &path->style.asset, &pick_ref, &eff_ref);

    struct map_path eff = *path;
    eff.style.asset = *eff_ref;
    editor_ref_fill_dims(&eff.style.asset);

    double pad = map_path_width(&eff) * locus_max(path->style.miter_limit, 1.0);
    if (!bbox_empty(ctx->vis.world) &&
        !bbox_intersects(bbox_pad(e->flat.bounds, pad), ctx->vis.world))
    {
        map_asset_ref_free(&pick_ref);
        return;
    }

    struct assets_tex tex = editor_ent_tex(eff_ref);
    bool missing = (tex.tex == 0) && editor_asset_is_missing(eff_ref);
    editor_render_mesh(
            ctx, &e->mesh, tex, path->style.tint, editor_st.untex.path,
            missing, true, ctx->draw_overlays && hi_entity);
    if (missing && !ctx->skip_base)
        editor_render_missing_flat_outline(ctx, ctx->layers.base, &e->flat, path->style.tint.a);

    if (ctx->draw_overlays && session_is_selected(path->id) &&
        path->id != ctx->ed->curve_edit.entity)
    {
        editor_draw_flat_centerline(
                ctx->layers.ov, ctx->layers.ov, &e->flat, &e->flat,
                editor_st.select.centerline.color, editor_st.select.centerline.width);
    }

    map_asset_ref_free(&pick_ref);
}

static void editor_render_wall_caps(
        const struct editor_render_ctx *ctx,
        const struct map_wall *wall,
        const struct map_asset_ref *cap_ref,
        struct assets_tex cap_tex,
        const map_wall_cap_arr *caps,
        bool draw_hi)
{
    bool missing = (cap_tex.tex == 0) && editor_asset_is_missing(cap_ref);
    if (!wall->style.end_cap.enabled || (!cap_tex.tex && !missing) || !caps->len)
        return;
    bool flip_v = wall->style.flip;
    struct rgba hcol = (draw_hi && ctx->hi.tint.a > 0)
        ? editor_compose_hi_alpha(ctx->hi.tint, wall->style.tint.a) : rgba_nil();

    for (size_t i = 0; i < caps->len; ++i) {
        struct rect dst = editor_cap_rect(ctx, wall, cap_ref, cap_tex, caps->v[i]);
        // Start caps rotate by +pi to face -t0; flip_y preserves cross-wall V parity.
        bool cap_flip_y = flip_v ^ caps->v[i].start_cap;
        if (!ctx->skip_base) {
            if (cap_tex.tex != 0) {
                render_tex(ctx->layers.base, cap_tex.tex, dst, (struct render_tex_opts) {
                    .tint = wall->style.tint,
                    .uv = cap_tex.uv,
                    .angle = (float) caps->v[i].angle,
                    .flip_y = cap_flip_y,
                });
            }
            else if (ctx->pass != editor_ent_heights_only) {
                editor_render_missing_rect(
                        ctx->layers.base, dst, (float) caps->v[i].angle, 0.0f, wall->style.tint.a);
            }
        }
        if (hcol.a > 0 && cap_tex.tex != 0) {
            render_tex(ctx->layers.hi, cap_tex.tex, dst, (struct render_tex_opts) {
                .tint = hcol,
                .uv = cap_tex.uv,
                .angle = (float) caps->v[i].angle,
                .flip_y = cap_flip_y,
                .alpha_mask = true,
            });
        }
    }
}

static void editor_render_wall_item(
        const struct editor_render_ctx *ctx, const struct map_wall *wall, map_id layer_id)
{
    struct map_asset_ref pick_ref = {0};
    struct map_asset_ref pick_cap = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(ctx, wall->id, &wall->style.asset, &pick_ref, &eff_ref);

    const struct map_asset_ref *eff_cap = &wall->style.end_cap.asset;
    if (eff_ref == &pick_ref && pick_ref.asset_id != wall->style.asset.asset_id) {
        if (pick_ref.asset_id) (void) session_resolve_wall_end(pick_ref.asset_id, &pick_cap);
        eff_cap = &pick_cap;
    }

    struct map_asset_ref eff_cap_buf = *eff_cap;
    editor_ref_fill_dims(&eff_cap_buf);
    eff_cap = &eff_cap_buf;

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    editor_vis_collect_host_portals(ctx, wall->id, &anchored);

    struct map_wall eff = *wall;
    eff.style.asset = *eff_ref;
    editor_ref_fill_dims(&eff.style.asset);
    eff.style.end_cap.asset = eff_cap_buf;

    struct editor_mesh_entry *e = editor_ensure_entity_entry(
            ctx->ed, ctx->m, wall->id, ctx->tol, !ctx->use_proj_px);

    double pad = map_wall_thickness(&eff) * locus_max(wall->style.miter_limit, 1.0) + 1.0;
    bool vis = !e || bbox_empty(ctx->vis.world) ||
               bbox_intersects(bbox_pad(e->flat.bounds, pad), ctx->vis.world);

    // When Portal tool previews a wall-cutting portal on this host, split the
    // wall in-place so lighting, layer Z-order, and existing portals stay intact.
    const struct map_portal *prev = !ctx->use_proj_px ? ctx->ed->preview_portal : nullptr;
    bool preview_cut = prev && prev->cut.enabled && prev->host.id == wall->id;
    bool hi_wall = e && vis && ctx->draw_overlays &&
        editor_render_hi_entity(ctx, layer_id, wall->id);
    if (e && vis && (!ctx->skip_base || (hi_wall && ctx->hi.tint.a > 0))) {
        locus_cleanup(mesh_free) struct mesh split_mesh = {0};
        locus_cleanup(arr_cleanup) map_wall_cap_arr split_caps = {0};
        const struct mesh *draw_mesh = &e->mesh;
        const map_wall_cap_arr *draw_caps = &e->caps;
        bool ok = true;

        if (preview_cut) {
            locus_cleanup(arr_cleanup) map_portal_ref_arr all_ptls = {0};
            const map_portal_ref_arr *src_ptls = &anchored;
            if (ctx->ed->vis.active) {
                map_wall_portals_collect(ctx->m, wall->id, &all_ptls);
                src_ptls = &all_ptls;
            }
            locus_cleanup(editor_pick_portals_free) struct editor_pick_portals pp = {0};
            const struct map_portal *const *base_ptls = editor_resolve_cut_portals(
                    src_ptls, true, &pp);
            struct map_portal prev_buf = *prev;
            editor_ref_fill_dims(&prev_buf.asset);

            locus_cleanup(arr_cleanup) map_portal_ref_arr cut_ptls = {0};
            arr_reserve(&cut_ptls, src_ptls->len + 1U);
            if (src_ptls->len) arr_append(&cut_ptls, base_ptls, src_ptls->len);
            arr_push(&cut_ptls, &prev_buf);
            ok = map_wall_build_split(
                    &eff, cut_ptls.v, cut_ptls.len, ctx->tol,
                    (struct map_wall_out) { .mesh = &split_mesh, .caps = &split_caps });
            draw_mesh = &split_mesh;
            draw_caps = &split_caps;
        }
        if (ok) {
            struct assets_tex tex = editor_ent_tex(eff_ref);
            struct assets_tex cap_tex = eff.style.end_cap.enabled
                ? editor_ent_tex(eff_cap) : (struct assets_tex) {0};
            bool missing = (tex.tex == 0) && editor_asset_is_missing(eff_ref);
            editor_render_mesh(
                    ctx, draw_mesh, tex, wall->style.tint,
                    editor_st.untex.wall, missing, true, hi_wall);
            if (missing && !ctx->skip_base)
                editor_render_missing_flat_outline(ctx, ctx->layers.base, &e->flat, wall->style.tint.a);
            editor_render_wall_caps(
                    ctx, &eff, eff_cap, cap_tex, draw_caps, hi_wall);
        }
    }

    if (e && vis && ctx->draw_overlays && session_is_selected(wall->id) &&
        wall->id != ctx->ed->curve_edit.entity)
    {
        editor_draw_flat_centerline(
                ctx->layers.ov, ctx->layers.ov, &e->flat, &e->flat,
                editor_st.select.centerline.color, editor_st.select.centerline.width);
    }

    const struct map_curve_flat *host_flat = e ? &e->flat : nullptr;
    for (size_t pi = 0; pi < anchored.len; ++pi) {
        const struct map_portal *ptl = anchored.v[pi];
        if (!vis && !bbox_empty(ctx->vis.world)) {
            struct map_portal p_eff = *ptl;
            editor_ref_fill_dims(&p_eff.asset);
            double ppad = fmax(map_portal_width(&p_eff), 1.0);
            struct bbox pb = map_portal_bounds(&p_eff, &eff);
            if (!bbox_empty(pb) && !bbox_intersects(bbox_pad(pb, ppad), ctx->vis.world))
                continue;
        }
        bool hi_ptl = editor_render_hi_entity(ctx, layer_id, ptl->id);
        editor_render_portal_one(ctx, ptl, &eff, host_flat, hi_ptl, 255);
    }

    map_asset_ref_free(&pick_ref);
    map_asset_ref_free(&pick_cap);
}

static void editor_render_entity_item(
        const struct editor_render_ctx *rc, const struct map_layer *layer, map_id id)
{
    enum map_kind kind = map_id_kind(id);
    if (rc->pass == editor_ent_heights_only &&
        (kind == map_kind_wall || kind == map_kind_portal || kind == map_kind_text))
    {
        return;
    }

    bool hi_ent = editor_render_hi_entity(rc, layer->id, id);
    if (kind == map_kind_brush) {
        const struct map_brush *br = map_brush_get_c(rc->m, id);
        if (br) editor_render_brush_one(rc, br, hi_ent);
    }
    else if (kind == map_kind_path) {
        const struct map_path *p = map_path_get_c(rc->m, id);
        if (p) editor_render_path_item(rc, p, hi_ent);
    }
    else if (kind == map_kind_wall) {
        const struct map_wall *w = map_wall_get_c(rc->m, id);
        if (w) editor_render_wall_item(rc, w, layer->id);
    }
    else if (kind == map_kind_portal) {
        const struct map_portal *ptl = map_portal_get_c(rc->m, id);
        if (!ptl) return;
        if (!bbox_empty(rc->vis.world)) {
            struct map_portal p_eff = *ptl;
            editor_ref_fill_dims(&p_eff.asset);
            double pad = fmax(map_portal_width(&p_eff), 1.0);
            struct bbox pb = map_portal_bounds(&p_eff, nullptr);
            if (!bbox_empty(pb) && !bbox_intersects(bbox_pad(pb, pad), rc->vis.world))
                return;
        }
        editor_render_portal_one(rc, ptl, nullptr, nullptr, hi_ent, 255);
    }
    else if (kind == map_kind_object) {
        const struct map_object *obj = map_object_get_c(rc->m, id);
        if (obj) editor_render_object_one(rc, obj, hi_ent);
    }
    else if (kind == map_kind_text) {
        const struct map_text *txt = map_text_get_c(rc->m, id);
        if (txt) {
            map_id skip = (!rc->use_proj_px &&
                           (rc->draw_overlays || rc->pass == editor_ent_lit_albedo))
                ? editor_text_edit_entity() : map_id_nil;
            editor_render_text_one(rc, txt, hi_ent, skip);
        }
    }
    else if (kind == map_kind_area_op) {
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(rc->m, id, &area);
        if (!op || !area) return;
        if (rc->pass == editor_ent_heights_only && op->kind == map_area_op_wall) return;
        editor_render_area_op(rc, area, op, layer->id);
    }
}

static bool editor_vis_layer_active(
        const struct editor_render_ctx *rc, const struct map_layer *layer)
{
    if (!layer->visible) return false;
    if (rc->pass == editor_ent_lit_albedo && !layer->printable) return false;
    if (rc->pass == editor_ent_heights_only && layer->id != rc->only_layer_id) return false;
    if (rc->pass == editor_ent_unlit_screen && layer->printable &&
        !rc->hi.active && !rc->hi.has_sel &&
        session_tool() != session_tool_portal &&
        (!rc->ed || !rc->ed->preview_portal))
    {
        return false;
    }
    return true;
}

void editor_vis_cull_free(struct editor *ed)
{
    if (!ed) return;
    hset_free(ed->vis.ids);
    htable_free(&ed->vis.portal_heads);
    arr_free(&ed->vis.portals);
    ed->vis = (typeof(ed->vis)) {0};
}

static void editor_vis_bucket_portal(
        struct editor *ed, const struct map_portal *ptl)
{
    if (!ptl || !ptl->host.id) return;
    ed->vis.ids = hset_put(ed->vis.ids, ptl->host.id);

    uint32_t idx = (uint32_t) ed->vis.portals.len + 1U;
    arr_push(&ed->vis.portals, ((struct editor_vis_portal) {
        .ptl = ptl,
        .next = 0U,
    }));

    struct htable_ret hr = htable_get(&ed->vis.portal_heads, ptl->host.id);
    if (!hr.ok) {
        (void) htable_put(&ed->vis.portal_heads, ptl->host.id, ((uint64_t) idx << 32) | idx);
        return;
    }

    uint32_t head = (uint32_t) (hr.value >> 32);
    uint32_t tail = (uint32_t) hr.value;
    ed->vis.portals.v[tail - 1U].next = idx;
    (void) htable_xchg(&ed->vis.portal_heads, ptl->host.id, ((uint64_t) head << 32) | idx);
}

struct editor_vis_query_ctx
{
    struct editor *ed;
    const struct map *m;
};

static bool editor_vis_bvh_visit(
        bvh_node node, struct bbox box, uint64_t val, void *raw)
{
    (void) node;
    (void) box;
    struct editor_vis_query_ctx *q = raw;
    map_id id = (map_id) val;
    if (!id) return true;

    q->ed->vis.ids = hset_put(q->ed->vis.ids, id);
    if (map_id_kind(id) == map_kind_portal) {
        const struct map_portal *ptl = map_portal_get_c(q->m, id);
        if (ptl && ptl->host.id)
            editor_vis_bucket_portal(q->ed, ptl);
    }
    return true;
}

static void editor_vis_cull_begin(const struct editor_render_ctx *rc)
{
    struct editor *ed = rc->ed;
    assert(!ed->vis.active);

    if (bbox_empty(rc->vis.world)) return;

    size_t total_items = 0;
    for (size_t li = 0; li < rc->lvl->layers.len; ++li) {
        const struct map_layer *layer = &rc->lvl->layers.v[li];
        if (editor_vis_layer_active(rc, layer))
            total_items += layer->items.len;
    }
    if (total_items <= 32) return;

    if (!ed->vis.ids) ed->vis.ids = hset_alloc(64);
    else hset_clear(ed->vis.ids);
    htable_clear(&ed->vis.portal_heads);
    arr_clear(&ed->vis.portals);
    ed->vis.active = true;

    struct editor_vis_query_ctx q = { .ed = ed, .m = rc->m };
    (void) bvh_query_bbox(
            &rc->lvl->spatial, bbox_pad(rc->vis.world, 1.5),
            editor_vis_bvh_visit, &q);

    if (rc->use_proj_px) return;

    if (ed->preview_portal && ed->preview_portal->host.id)
        ed->vis.ids = hset_put(ed->vis.ids, ed->preview_portal->host.id);

    if (!session_pick_active()) return;

    map_id op_id = session_pick_area_op_id();
    if (op_id) ed->vis.ids = hset_put(ed->vis.ids, op_id);

    size_t pick_len = 0;
    const map_id *pick_ids = session_pick_entity_ids(&pick_len);
    for (size_t i = 0; i < pick_len; ++i) {
        map_id pid = pick_ids[i];
        if (!pid || hset_test(ed->vis.ids, pid)) continue;
        ed->vis.ids = hset_put(ed->vis.ids, pid);
        if (map_id_kind(pid) != map_kind_portal) continue;
        const struct map_portal *ptl = map_portal_get_c(rc->m, pid);
        if (ptl && ptl->host.id)
            editor_vis_bucket_portal(ed, ptl);
    }
}

void editor_vis_collect_host_portals(
        const struct editor_render_ctx *rc, map_id host_id, map_portal_ref_arr *out)
{
    assert(rc && rc->ed && out);
    arr_clear(out);

    if (!rc->ed->vis.active) {
        if (map_id_kind(host_id) == map_kind_wall)
            map_wall_portals_collect(rc->m, host_id, out);
        else
            map_host_portals_collect(rc->m, host_id, 0, out);
        return;
    }

    struct htable_ret hr = htable_get(&rc->ed->vis.portal_heads, host_id);
    if (!hr.ok) return;

    uint32_t ix = (uint32_t) (hr.value >> 32);
    while (ix) {
        const struct editor_vis_portal *vp = &rc->ed->vis.portals.v[ix - 1U];
        arr_push(out, vp->ptl);
        ix = vp->next;
    }
}

void editor_render_entities(const struct editor_render_ctx *ctx)
{
    if (!ctx || !ctx->ed || !ctx->m || !ctx->lvl) return;

    struct editor_render_ctx rc = *ctx;
    rc.ed->cache.frame++;
    editor_mesh_cache_sync(&rc.ed->cache, rc.m);
    editor_brush_gpu_sweep(rc.ed, rc.m);
    if (!rc.use_proj_px) {
        rc.ppc = editor_px_per_cell();
        rc.tol = editor_curve_canvas_tol;
        rc.world_proj = editor_world_proj(rc.area);
    }
    if (rc.pass == editor_ent_lit_albedo || rc.pass == editor_ent_heights_only)
        rc.draw_overlays = false;
    rc.hi.active = rc.draw_overlays && session_highlight_active();
    rc.hi.has_sel = session_select_count() > 0;
    rc.hi.tint = rc.hi.active ? session_highlight_tint() : rgba_nil();

    editor_vis_cull_begin(&rc);

    for (size_t li = 0; li < rc.lvl->layers.len; ++li) {
        const struct map_layer *layer = &rc.lvl->layers.v[li];
        if (!editor_vis_layer_active(&rc, layer)) continue;
        rc.skip_base = (rc.pass == editor_ent_unlit_screen && layer->printable);

        for (size_t ii = 0; ii < layer->items.len; ++ii) {
            map_id id = layer->items.v[ii];
            if (rc.ed->vis.active &&
                map_id_kind(id) != map_kind_brush &&
                !hset_test(rc.ed->vis.ids, id))
            {
                continue;
            }
            editor_render_entity_item(&rc, layer, id);
        }
    }

    rc.skip_base = false;
    if (rc.draw_overlays)
        editor_render_empty_areas(&rc);
    rc.ed->vis.active = false;
}


// -----------------------------------------------------------------------------
// tool preview helpers
// -----------------------------------------------------------------------------

void editor_render_portal_ctx(
        const struct editor_render_ctx *ctx, const struct map_portal *ptl,
        const struct map_wall *opt_host, const struct map_curve_flat *opt_host_flat,
        bool hi_entity, uint8_t alpha_mul)
{
    editor_render_portal_one(ctx, ptl, opt_host, opt_host_flat, hi_entity, alpha_mul);
}

struct editor_render_ctx editor_preview_render_ctx(render_layer base)
{
    double ppc = editor_px_per_cell();
    return (struct editor_render_ctx) {
        .world_proj = editor_world_proj(editor_canvas_rect()),
        .ppc = ppc,
        .tol = editor_curve_canvas_tol,
        .layers = { .base = base, .hi = base, .ov = base },
    };
}

void editor_draw_path_preview_ctx(
        const struct editor_render_ctx *ctx, const struct map_path *path,
        bool self_intersect_hi, struct map_curve_flat *opt_flat)
{
    if (!ctx || !path || !map_path_valid(path)) return;

    struct map_path eff = *path;
    editor_ref_fill_dims(&eff.style.asset);

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_path_build_mesh(&eff, ctx->tol, &mesh, &flat)) return;

    struct assets_tex ptex = editor_ent_tex(&eff.style.asset);
    bool missing = (ptex.tex == 0) && editor_asset_is_missing(&eff.style.asset);
    editor_render_mesh(
            ctx, &mesh, ptex, eff.style.tint,
            editor_st.untex.path, missing, true, false);
    if (missing && !ctx->skip_base)
        editor_render_missing_flat_outline(ctx, ctx->layers.base, &flat, eff.style.tint.a);

    if (self_intersect_hi && !opt_flat && !ctx->use_proj_px &&
        flat.limit.level != path_limit_ok)
    {
        editor_draw_flat_limits(ctx->layers.base + 1, &flat, &flat);
    }

    if (opt_flat) {
        map_curve_flat_free(opt_flat);
        *opt_flat = flat;
        flat = (struct map_curve_flat) {0};
    }
}

void editor_draw_path_preview(
        render_layer base, const struct map_path *path, bool self_intersect_hi,
        struct map_curve_flat *opt_flat)
{
    struct editor_render_ctx ctx = editor_preview_render_ctx(base);
    editor_draw_path_preview_ctx(&ctx, path, self_intersect_hi, opt_flat);
}

void editor_draw_wall_preview_ctx(
        const struct editor_render_ctx *ctx, const struct map_wall *wall,
        const struct map_portal *const *anchored, size_t n,
        struct map_curve_flat *opt_flat)
{
    if (!ctx || !wall || !map_wall_valid(wall)) return;

    struct map_wall eff = *wall;
    editor_ref_fill_dims(&eff.style.asset);
    editor_ref_fill_dims(&eff.style.end_cap.asset);

    map_portal_ref_arr src_arr = { .v = (const struct map_portal **) anchored, .len = n, .cap = n };
    locus_cleanup(editor_pick_portals_free) struct editor_pick_portals pp = {0};
    const struct map_portal *const *cut_ptls = editor_resolve_cut_portals(&src_arr, false, &pp);

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(arr_cleanup) map_wall_cap_arr caps = {0};
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_wall_build_split(
            &eff, cut_ptls, n, ctx->tol,
            (struct map_wall_out) {
                .mesh = &mesh, .caps = &caps, .flat = opt_flat ? &flat : nullptr,
            }))
        return;

    struct assets_tex wtex = editor_ent_tex(&eff.style.asset);
    bool missing = (wtex.tex == 0) && editor_asset_is_missing(&eff.style.asset);
    editor_render_mesh(
            ctx, &mesh, wtex, eff.style.tint,
            editor_st.untex.wall, missing, true, false);
    if (missing && !ctx->skip_base && opt_flat)
        editor_render_missing_flat_outline(ctx, ctx->layers.base, &flat, eff.style.tint.a);

    struct assets_tex cap_tex = eff.style.end_cap.enabled
        ? editor_ent_tex(&eff.style.end_cap.asset) : (struct assets_tex) {0};
    editor_render_wall_caps(ctx, &eff, &eff.style.end_cap.asset, cap_tex, &caps, false);

    if (opt_flat) {
        map_curve_flat_free(opt_flat);
        *opt_flat = flat;
        flat = (struct map_curve_flat) {0};
    }
}

void editor_draw_wall_preview(
        render_layer base, const struct map_wall *wall,
        const struct map_portal *const *anchored, size_t n,
        struct map_curve_flat *opt_flat)
{
    struct editor_render_ctx ctx = editor_preview_render_ctx(base);
    editor_draw_wall_preview_ctx(&ctx, wall, anchored, n, opt_flat);
}

void editor_draw_portal_preview(
        render_layer base, const struct map_portal *ptl, const struct map_wall *opt_host)
{
    if (!ptl || !map_portal_valid(ptl)) return;
    struct editor_render_ctx ctx = editor_preview_render_ctx(base);
    editor_render_portal_one(&ctx, ptl, opt_host, nullptr, false, 255);
}

