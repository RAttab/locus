/* render_areas.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// area geometry cache
// -----------------------------------------------------------------------------

static struct editor_area_geom_entry *editor_area_cache_slot(
        struct editor_mesh_cache *c, const struct map *m,
        map_id id, uint64_t area_gen, double tol, bool *out_fresh)
{
    editor_mesh_cache_sync(c, m);

    struct htable_ret r = htable_get(&c->area.index, id);
    struct editor_area_geom_entry *e = nullptr;

    if (r.ok) {
        size_t ix = (size_t) (r.value - 1U);
        e = &c->area.entries.v[ix];
        if (e->gen.cache == c->gen && e->gen.area == area_gen &&
            fabs(e->tol - tol) <= 0.25 * e->tol && e->valid)
        {
            e->frame_used = c->frame;
            *out_fresh = true;
            return e;
        }
        *out_fresh = false;
        e->frame_used = c->frame;
        return e;
    }

    size_t ix = c->area.entries.len;
    if (ix < editor_mesh_cache_cap) {
        e = arr_add(&c->area.entries);
    }
    else {
        size_t oldest_ix = 0;
        for (size_t i = 1; i < c->area.entries.len; ++i) {
            if (c->area.entries.v[i].frame_used < c->area.entries.v[oldest_ix].frame_used)
                oldest_ix = i;
        }
        ix = oldest_ix;
        e = &c->area.entries.v[ix];
        if (e->id) (void) htable_del(&c->area.index, e->id);
        map_area_geom_free(&e->geom);
        *e = (struct editor_area_geom_entry) {0};
    }

    e->id = id;
    (void) htable_put(&c->area.index, id, (uint64_t) ix + 1U);
    e->frame_used = c->frame;
    *out_fresh = false;
    return e;
}

const struct map_area_geom *editor_cache_area_geom(
        struct editor *ed, const struct map *m, const struct map_area *area, double tol)
{
    if (!ed || !area || !area->id) return nullptr;

    bool fresh = false;
    struct editor_area_geom_entry *e = editor_area_cache_slot(
            &ed->cache, m, area->id, area->gen, tol, &fresh);
    engine_perf_count_mesh_cache(fresh);
    if (!fresh) {
        engine_perf_scope(engine_perf_stage_mesh_cache, false);
        e->valid = map_area_eval_geom(area, tol, &e->geom);
        e->gen.cache = ed->cache.gen;
        e->gen.area = area->gen;
        e->tol = tol;
    }
    return e->valid ? &e->geom : nullptr;
}

static bool editor_area_op_hi(
        const struct editor_render_ctx *rc,
        const struct map_area *area,
        const struct map_area_op *op,
        map_id layer_id)
{
    if (!rc->draw_overlays || !rc->hi.active) return false;
    if (rc->hi.has_sel)
        return session_is_selected(area->id) || session_is_selected(op->id);
    return layer_id == rc->lvl->active_layer;
}


// -----------------------------------------------------------------------------
// area extrusion renderers (floor, wall, path, scatter)
// -----------------------------------------------------------------------------

struct editor_area_op_rc
{
    const struct editor_render_ctx *rc;
    const struct map_area *area;
    const struct map_area_geom *geom;
    const struct map_area_op *op;
    map_id layer_id;
    bool draw_hi;
};

static struct editor_mesh_entry *editor_area_op_cache_get(
        const struct editor_area_op_rc *a, uint64_t host_gen, bool pick_host,
        uint64_t dims, struct editor_mesh_key *out_key, bool *out_fresh)
{
    const struct editor_render_ctx *rc = a->rc;
    const struct map_area_op *op = a->op;
    bool picking = !rc->use_proj_px &&
        (session_picking_area_op(op->id) ||
         (pick_host && session_picking_portal_host(op->id)));
    *out_key = (struct editor_mesh_key) {
        .ent = op->gen,
        .host = host_gen,
        .area = a->area->gen,
        .pick = picking ? session_pick_gen() : 0,
        .dims = dims,
    };
    struct editor_mesh_entry *e = editor_mesh_cache_slot(
            &rc->ed->cache, rc->m, op->id, rc->tol, *out_key, out_fresh);
    engine_perf_count_mesh_cache(*out_fresh);
    return e;
}

static void editor_area_op_cache_finish(
        const struct editor_render_ctx *rc, struct editor_mesh_entry *e,
        const struct editor_mesh_key *key, bool valid)
{
    e->valid = valid;
    e->gen.cache = rc->ed->cache.gen;
    e->gen.ent = key->ent;
    e->gen.host = key->host;
    e->gen.area = key->area;
    e->gen.pick = key->pick;
    e->gen.dims = key->dims;
    e->tol = rc->tol;
}

static void editor_area_render_missing_rings(
        const struct editor_render_ctx *rc, const struct map_area_geom *geom,
        const struct map_area_op *eff, bool by_island, uint8_t alpha)
{
    if (rc->skip_base) return;
    for (size_t ri = 0; ri < geom->rings.len; ++ri) {
        const struct map_area_ring_geom *rg = &geom->rings.v[ri];
        uint32_t target = by_island ? rg->island_id : rg->ring_id;
        if (!map_area_op_targets_ring(eff, target)) continue;
        editor_render_missing_flat_outline(rc, rc->layers.base, &rg->flat, alpha);
    }
}

static void editor_render_area_floor(const struct editor_area_op_rc *a)
{
    const struct editor_render_ctx *rc = a->rc;
    const struct map_area_geom *geom = a->geom;
    const struct map_area_op *op = a->op;

    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_asset = {0};
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_linked = {0};
    struct map_area_op eff_buf = *op;
    if (!rc->use_proj_px && session_pick_area_op_asset(op->id, &pick_asset, &pick_linked)) {
        eff_buf.floor.asset = pick_asset;
        eff_buf.floor.border.asset = pick_linked;
    }
    editor_ref_fill_dims(&eff_buf.floor.asset);
    editor_ref_fill_dims(&eff_buf.floor.border.asset);
    const struct map_area_op *eff = &eff_buf;

    uint64_t dims = editor_hash_ref_dims(hash_init(), &eff->floor.asset);
    dims = editor_hash_ref_dims(dims, &eff->floor.border.asset);

    struct editor_mesh_key key = {0};
    bool fresh = false;
    struct editor_mesh_entry *e = editor_area_op_cache_get(a, 0U, false, dims, &key, &fresh);
    if (!fresh) {
        engine_perf_scope(engine_perf_stage_mesh_cache, false);
        bool ok = map_area_build_floor(
                a->area, geom, eff, rc->tol, &e->mesh, &e->border_mesh);
        editor_area_op_cache_finish(rc, e, &key, ok);
    }
    if (!e->valid) return;

    double bpad = (eff->floor.border.enabled && !strbuf_empty(&eff->floor.border.asset.uri))
        ? 0.5 * map_area_floor_border_width(&eff->floor)
        : 0.0;
    if (!bbox_empty(rc->vis.world) &&
        !bbox_intersects(bbox_pad(geom->bounds, bpad), rc->vis.world))
    {
        return;
    }

    if (e->mesh.elems.len > 0) {
        struct assets_tex tex = editor_ent_tex(&eff->floor.asset);
        bool missing = (tex.tex == 0) && editor_asset_is_missing(&eff->floor.asset);
        editor_render_mesh(
                rc, &e->mesh, tex, eff->floor.tint, editor_st.untex.floor,
                missing, false, a->draw_hi);
        if (missing)
            editor_area_render_missing_rings(rc, geom, eff, true, eff->floor.tint.a);
    }

    if (e->border_mesh.elems.len > 0) {
        struct assets_tex btex = editor_ent_tex(&eff->floor.border.asset);
        bool bmissing = (btex.tex == 0) && editor_asset_is_missing(&eff->floor.border.asset);
        editor_render_mesh(
                rc, &e->border_mesh, btex, eff->floor.tint, editor_st.untex.path,
                bmissing, true, a->draw_hi);
    }
}

static void editor_render_area_wall_body(
        const struct editor_area_op_rc *a, const struct map_area_op *eff,
        const struct editor_mesh_entry *e, const map_portal_ref_arr *anchored)
{
    const struct editor_render_ctx *rc = a->rc;
    const struct map_portal *prev = !rc->use_proj_px ? rc->ed->preview_portal : nullptr;
    bool preview_cut = prev && prev->cut.enabled && prev->host.id == a->op->id;

    locus_cleanup(mesh_free) struct mesh split_mesh = {0};
    locus_cleanup(arr_cleanup) map_wall_cap_arr split_caps = {0};
    const struct mesh *draw_mesh = &e->mesh;
    const map_wall_cap_arr *draw_caps = &e->caps;

    if (preview_cut) {
        locus_cleanup(editor_pick_portals_free) struct editor_pick_portals pp = {0};
        const struct map_portal *const *base_ptls = editor_resolve_cut_portals(
                anchored, true, &pp);
        struct map_portal prev_buf = *prev;
        editor_ref_fill_dims(&prev_buf.asset);

        locus_cleanup(arr_cleanup) map_portal_ref_arr cut_ptls = {0};
        arr_reserve(&cut_ptls, anchored->len + 1U);
        if (anchored->len) arr_append(&cut_ptls, base_ptls, anchored->len);
        arr_push(&cut_ptls, &prev_buf);
        if (!map_area_build_wall(
                a->area, a->geom, eff, cut_ptls.v, cut_ptls.len, rc->tol,
                &split_mesh, &split_caps))
        {
            return;
        }
        draw_mesh = &split_mesh;
        draw_caps = &split_caps;
    }

    struct assets_tex tex = editor_ent_tex(&eff->wall.asset);
    struct assets_tex cap_tex = eff->wall.end_cap.enabled
        ? editor_ent_tex(&eff->wall.end_cap.asset) : (struct assets_tex) {0};
    struct map_wall tmp_w = map_area_op_wall_view(eff, nullptr);
    bool missing = (tex.tex == 0) && editor_asset_is_missing(&eff->wall.asset);
    editor_render_mesh(
            rc, draw_mesh, tex, eff->wall.tint,
            editor_st.untex.wall, missing, true, a->draw_hi);
    if (missing)
        editor_area_render_missing_rings(rc, a->geom, eff, false, eff->wall.tint.a);
    editor_render_wall_caps(
            rc, &tmp_w, &eff->wall.end_cap.asset, cap_tex, draw_caps, a->draw_hi);
}

static void editor_render_area_wall(const struct editor_area_op_rc *a)
{
    const struct editor_render_ctx *rc = a->rc;
    const struct map_area_op *op = a->op;

    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_asset = {0};
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_linked = {0};
    struct map_area_op eff_buf = *op;
    if (!rc->use_proj_px && session_pick_area_op_asset(op->id, &pick_asset, &pick_linked)) {
        eff_buf.wall.asset = pick_asset;
        eff_buf.wall.end_cap.asset = pick_linked;
    }
    editor_ref_fill_dims(&eff_buf.wall.asset);
    editor_ref_fill_dims(&eff_buf.wall.end_cap.asset);
    const struct map_area_op *eff = &eff_buf;

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    editor_vis_collect_host_portals(rc, op->id, &anchored);

    uint64_t dims = editor_hash_ref_dims(hash_init(), &eff->wall.asset);
    dims = editor_hash_ref_dims(dims, &eff->wall.end_cap.asset);

    struct editor_mesh_key key = {0};
    bool fresh = false;
    struct editor_mesh_entry *e = editor_area_op_cache_get(
            a, op->cut_gen, true, dims, &key, &fresh);

    const struct map_portal *prev = !rc->use_proj_px ? rc->ed->preview_portal : nullptr;
    bool preview_cut = prev && prev->cut.enabled && prev->host.id == op->id;

    locus_cleanup(arr_cleanup) map_portal_ref_arr all_anchored = {0};
    const map_portal_ref_arr *full_ptls = &anchored;
    if (rc->ed->vis.active && (!fresh || preview_cut)) {
        map_host_portals_collect(rc->m, op->id, 0, &all_anchored);
        full_ptls = &all_anchored;
    }

    if (!fresh) {
        engine_perf_scope(engine_perf_stage_mesh_cache, false);
        locus_cleanup(editor_pick_portals_free) struct editor_pick_portals pp = {0};
        const struct map_portal *const *cut_ptls = editor_resolve_cut_portals(
                full_ptls, !rc->use_proj_px, &pp);
        bool ok = map_area_build_wall(
                a->area, a->geom, eff, cut_ptls, full_ptls->len, rc->tol, &e->mesh, &e->caps);
        editor_area_op_cache_finish(rc, e, &key, ok);
    }

    double pad = map_wall_style_thickness(&eff->wall) *
        locus_max(eff->wall.miter_limit, 1.0) + 1.0;
    bool vis = bbox_empty(rc->vis.world) ||
        bbox_intersects(bbox_pad(a->geom->bounds, pad), rc->vis.world);

    if (e->valid && vis && (!rc->skip_base || (a->draw_hi && rc->hi.tint.a > 0)))
        editor_render_area_wall_body(a, eff, e, full_ptls);

    for (size_t pi = 0; pi < anchored.len; ++pi) {
        const struct map_portal *ptl = anchored.v[pi];
        const struct map_area_ring *ring = map_area_ring_find_c(a->area, ptl->host.ring);
        if (!ring) continue;

        const struct map_area_ring_geom *rg = map_area_geom_find_ring(a->geom, ring->id);
        struct map_wall host_w = map_area_op_wall_view(eff, ring);
        if (!vis && !bbox_empty(rc->vis.world)) {
            struct map_portal p_eff = *ptl;
            editor_ref_fill_dims(&p_eff.asset);
            double ppad = fmax(map_portal_width(&p_eff), 1.0);
            struct bbox pb = map_portal_bounds(&p_eff, &host_w);
            if (!bbox_empty(pb) && !bbox_intersects(bbox_pad(pb, ppad), rc->vis.world))
                continue;
        }
        bool hi_ptl = editor_render_hi_entity(rc, a->layer_id, ptl->id);
        editor_render_portal_one(rc, ptl, &host_w, rg ? &rg->flat : nullptr, hi_ptl, 255);
    }
}

static void editor_render_area_path(const struct editor_area_op_rc *a)
{
    const struct editor_render_ctx *rc = a->rc;
    const struct map_area_geom *geom = a->geom;
    const struct map_area_op *op = a->op;

    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_asset = {0};
    struct map_area_op eff_buf = *op;
    if (!rc->use_proj_px && session_pick_area_op_asset(op->id, &pick_asset, nullptr))
        eff_buf.path.asset = pick_asset;
    editor_ref_fill_dims(&eff_buf.path.asset);
    const struct map_area_op *eff = &eff_buf;

    uint64_t dims = editor_hash_ref_dims(hash_init(), &eff->path.asset);
    struct editor_mesh_key key = {0};
    bool fresh = false;
    struct editor_mesh_entry *e = editor_area_op_cache_get(a, 0U, false, dims, &key, &fresh);
    if (!fresh) {
        engine_perf_scope(engine_perf_stage_mesh_cache, false);
        bool ok = map_area_build_path(a->area, geom, eff, rc->tol, &e->mesh);
        editor_area_op_cache_finish(rc, e, &key, ok);
    }
    if (!e->valid || !e->mesh.elems.len) return;

    double pad = map_path_style_width(&eff->path) *
        locus_max(eff->path.miter_limit, 1.0) + 1.0;
    if (!bbox_empty(rc->vis.world) &&
        !bbox_intersects(bbox_pad(geom->bounds, pad), rc->vis.world))
    {
        return;
    }

    struct assets_tex tex = editor_ent_tex(&eff->path.asset);
    bool missing = (tex.tex == 0) && editor_asset_is_missing(&eff->path.asset);
    editor_render_mesh(
            rc, &e->mesh, tex, eff->path.tint, editor_st.untex.path,
            missing, true, a->draw_hi);
    if (missing)
        editor_area_render_missing_rings(rc, geom, eff, false, eff->path.tint.a);
}

struct editor_scatter_pal_tex
{
    struct assets_tex tex;
    struct render_tex_recolor recolor;
    struct { double w, h; } world;
    bool loaded;
    bool missing;
};

static void editor_draw_scatter_item(
        const struct editor_render_ctx *rc,
        render_layer layer,
        struct editor_scatter_pal_tex pt,
        struct rect dst,
        const struct map_area_scatter_item *it,
        struct rgba col,
        bool alpha_mask)
{
    if (pt.tex.tex != 0) {
        struct render_tex_recolor recolor = alpha_mask
            ? (struct render_tex_recolor) {0} : pt.recolor;
        render_tex(layer, pt.tex.tex, dst, (struct render_tex_opts) {
            .tint = col,
            .recolor = recolor,
            .uv = pt.tex.uv,
            .angle = (float) it->angle,
            .flip_x = it->flip.x,
            .flip_y = it->flip.y,
            .alpha_mask = alpha_mask,
        });
    }
    else if (pt.missing) {
        if (!alpha_mask && rc->pass != editor_ent_heights_only) {
            editor_render_missing_rect(
                    layer, dst, (float) it->angle, 0.0f, col.a);
        }
    }
    else {
        render_rect(layer, dst, (struct render_rect_opts) {
            .fill = col,
            .angle = (float) it->angle,
        });
    }
}

static void editor_render_scatter_items(
        const struct editor_render_ctx *rc,
        const struct map_area_op *op,
        const map_area_scatter_item_arr *items,
        bool draw_hi)
{
    if (!items->len || !op->scatter.palette.len) return;

    struct assets_db *db = session_assets_db();
    locus_cleanup(arr_cleanup) arr(struct editor_scatter_pal_tex) ptex = {0};
    arr_resize(&ptex, op->scatter.palette.len);
    for (size_t i = 0; i < op->scatter.palette.len; ++i) {
        struct map_asset_ref aref = op->scatter.palette.v[i].asset;
        editor_ref_fill_dims(&aref);
        ptex.v[i] = (struct editor_scatter_pal_tex) {
            .world = {
                .w = map_asset_natural_dim(aref.w, 1.0),
                .h = map_asset_natural_dim(aref.h, 1.0),
            },
        };
    }

    struct rgba hcol = (draw_hi && rc->hi.tint.a > 0)
        ? editor_compose_hi_alpha(rc->hi.tint, op->scatter.tint.a) : rgba_nil();

    for (size_t i = 0; i < items->len; ++i) {
        const struct map_area_scatter_item *it = &items->v[i];
        if (it->asset_ix >= ptex.len) continue;
        struct editor_scatter_pal_tex *pt = &ptex.v[it->asset_ix];
        double ww = pt->world.w * it->scale;
        double hh = pt->world.h * it->scale;
        if (!bbox_empty(rc->vis.world)) {
            double r = 0.5 * hypot(ww, hh);
            struct bbox ib = make_bbox(
                    it->pos.x - r, it->pos.y - r, it->pos.x + r, it->pos.y + r);
            if (!bbox_intersects(ib, rc->vis.world)) continue;
        }

        if (!pt->loaded) {
            const struct map_asset_ref *aref = &op->scatter.palette.v[it->asset_ix].asset;
            pt->tex = editor_ent_tex(aref);
            pt->recolor = editor_build_recolor(db, aref, op->scatter.custom_color);
            pt->missing = (pt->tex.tex == 0) && editor_asset_is_missing(aref);
            if (!aref->w && pt->tex.w) {
                pt->world.w = map_asset_natural_dim(pt->tex.w, 1.0);
                ww = pt->world.w * it->scale;
            }
            if (!aref->h && pt->tex.h) {
                pt->world.h = map_asset_natural_dim(pt->tex.h, 1.0);
                hh = pt->world.h * it->scale;
            }
            pt->loaded = true;
        }

        struct rect dst = editor_ctx_quad_rect(rc, it->pos, ww, hh);
        if (!rc->skip_base) {
            struct rgba col = (pt->tex.tex == 0 && rgba_eq(op->scatter.tint, rgba_white()))
                ? editor_st.untex.scatter : op->scatter.tint;
            editor_draw_scatter_item(rc, rc->layers.base, *pt, dst, it, col, false);
        }
        if (hcol.a > 0)
            editor_draw_scatter_item(rc, rc->layers.hi, *pt, dst, it, hcol, pt->tex.tex != 0);
    }
}

static void editor_render_area_scatter(const struct editor_area_op_rc *a)
{
    const struct editor_render_ctx *rc = a->rc;
    const struct map_area_op *op = a->op;

    struct map_area_op eff_buf = *op;
    if (!rc->use_proj_px &&
        session_picking_area_op(op->id) &&
        session_pick_kind() == session_pick_scatter_palette)
    {
        size_t pal_len = 0;
        const struct map_scatter_entry *pal = session_pick_palette(&pal_len);
        eff_buf.scatter.palette.v = (struct map_scatter_entry *) pal;
        eff_buf.scatter.palette.len = pal_len;
        eff_buf.scatter.palette.cap = pal_len;
    }

    locus_cleanup(arr_cleanup) arr(struct map_scatter_entry) pal_buf = {0};
    uint64_t dims = hash_init();
    if (eff_buf.scatter.palette.len > 0) {
        arr_resize(&pal_buf, eff_buf.scatter.palette.len);
        for (size_t i = 0; i < eff_buf.scatter.palette.len; ++i) {
            pal_buf.v[i] = eff_buf.scatter.palette.v[i];
            editor_ref_fill_dims(&pal_buf.v[i].asset);
            dims = editor_hash_ref_dims(dims, &pal_buf.v[i].asset);
        }
        eff_buf.scatter.palette.v = pal_buf.v;
    }
    const struct map_area_op *eff = &eff_buf;

    struct editor_mesh_key key = {0};
    bool fresh = false;
    struct editor_mesh_entry *e = editor_area_op_cache_get(a, 0U, false, dims, &key, &fresh);
    if (!fresh) {
        engine_perf_scope(engine_perf_stage_mesh_cache, false);
        bool ok = map_area_build_scatter(a->area, a->geom, eff, &e->scatter);
        editor_area_op_cache_finish(rc, e, &key, ok);
    }
    if (!e->valid) return;
    editor_render_scatter_items(rc, eff, &e->scatter, a->draw_hi);
}

void editor_render_area_op_direct(
        const struct editor_render_ctx *rc,
        const struct map_area *area,
        const struct map_area_geom *geom,
        const struct map_area_op *op,
        map_id layer_id)
{
    if (!rc || !area || !geom || !op) return;
    (void) layer_id;

    struct map_area_op eff_buf = *op;
    const struct map_area_op *eff = &eff_buf;

    switch (op->kind)
    {
    case map_area_op_floor: {
        editor_ref_fill_dims(&eff_buf.floor.asset);
        editor_ref_fill_dims(&eff_buf.floor.border.asset);
        locus_cleanup(mesh_free) struct mesh fill = {0};
        locus_cleanup(mesh_free) struct mesh border = {0};
        if (!map_area_build_floor(area, geom, eff, rc->tol, &fill, &border)) return;
        if (fill.elems.len) {
            struct assets_tex tex = editor_ent_tex(&eff->floor.asset);
            bool missing = (tex.tex == 0) && editor_asset_is_missing(&eff->floor.asset);
            editor_render_mesh(
                    rc, &fill, tex, eff->floor.tint, editor_st.untex.floor,
                    missing, false, false);
        }
        if (border.elems.len) {
            struct assets_tex btex = editor_ent_tex(&eff->floor.border.asset);
            bool bmissing = (btex.tex == 0) && editor_asset_is_missing(&eff->floor.border.asset);
            editor_render_mesh(
                    rc, &border, btex, eff->floor.tint, editor_st.untex.path,
                    bmissing, true, false);
        }
        break;
    }
    case map_area_op_wall: {
        editor_ref_fill_dims(&eff_buf.wall.asset);
        editor_ref_fill_dims(&eff_buf.wall.end_cap.asset);
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        locus_cleanup(arr_cleanup) map_wall_cap_arr caps = {0};
        if (!map_area_build_wall(area, geom, eff, nullptr, 0, rc->tol, &mesh, &caps))
            return;
        struct map_wall tmp_w = map_area_op_wall_view(eff, nullptr);
        struct assets_tex tex = editor_ent_tex(&eff->wall.asset);
        bool missing = (tex.tex == 0) && editor_asset_is_missing(&eff->wall.asset);
        editor_render_mesh(
                rc, &mesh, tex, eff->wall.tint, editor_st.untex.wall,
                missing, true, false);
        struct assets_tex cap_tex = eff->wall.end_cap.enabled
            ? editor_ent_tex(&eff->wall.end_cap.asset) : (struct assets_tex) {0};
        editor_render_wall_caps(rc, &tmp_w, &eff->wall.end_cap.asset, cap_tex, &caps, false);
        break;
    }
    case map_area_op_path: {
        editor_ref_fill_dims(&eff_buf.path.asset);
        locus_cleanup(mesh_free) struct mesh mesh = {0};
        if (!map_area_build_path(area, geom, eff, rc->tol, &mesh)) return;
        struct assets_tex tex = editor_ent_tex(&eff->path.asset);
        bool missing = (tex.tex == 0) && editor_asset_is_missing(&eff->path.asset);
        editor_render_mesh(
                rc, &mesh, tex, eff->path.tint, editor_st.untex.path,
                missing, true, false);
        break;
    }
    case map_area_op_scatter: {
        locus_cleanup(arr_cleanup) arr(struct map_scatter_entry) pal_buf = {0};
        if (eff_buf.scatter.palette.len > 0) {
            arr_resize(&pal_buf, eff_buf.scatter.palette.len);
            for (size_t i = 0; i < eff_buf.scatter.palette.len; ++i) {
                pal_buf.v[i] = eff_buf.scatter.palette.v[i];
                editor_ref_fill_dims(&pal_buf.v[i].asset);
            }
            eff_buf.scatter.palette.v = pal_buf.v;
        }
        locus_cleanup(arr_cleanup) map_area_scatter_item_arr items = {0};
        if (!map_area_build_scatter(area, geom, eff, &items)) return;
        editor_render_scatter_items(rc, eff, &items, false);
        break;
    }
    default: { break; }
    }
}

void editor_render_area_op(
        const struct editor_render_ctx *rc,
        const struct map_area *area,
        const struct map_area_op *op,
        map_id layer_id)
{
    if (!rc || !area || !op) return;
    const struct map_area_geom *geom = editor_cache_area_geom(rc->ed, rc->m, area, rc->tol);
    if (!geom) return;

    struct editor_area_op_rc a = {
        .rc = rc, .area = area, .geom = geom, .op = op,
        .layer_id = layer_id,
        .draw_hi = editor_area_op_hi(rc, area, op, layer_id),
    };
    switch (op->kind)
    {
    case map_area_op_floor:   { editor_render_area_floor(&a); break; }
    case map_area_op_wall:    { editor_render_area_wall(&a); break; }
    case map_area_op_path:    { editor_render_area_path(&a); break; }
    case map_area_op_scatter: { editor_render_area_scatter(&a); break; }
    default:                  { break; }
    }
}


// -----------------------------------------------------------------------------
// empty & selected area wireframe overlays
// -----------------------------------------------------------------------------

static void editor_render_area_overlay(
        const struct editor_render_ctx *rc,
        const struct map_area *area,
        struct poly *clean_poly)
{
    bool is_empty = (area->ops.len == 0);
    bool selected = session_is_selected(area->id);
    if (!is_empty && !selected) return;

    const struct map_area_geom *geom = editor_cache_area_geom(rc->ed, rc->m, area, rc->tol);
    if (!geom) return;
    if (!bbox_empty(rc->vis.world) && !bbox_intersects(geom->bounds, rc->vis.world))
        return;

    const typeof(editor_st.area.empty.idle) *es = selected
        ? &editor_st.area.empty.sel : &editor_st.area.empty.idle;

    if (is_empty) {
        const struct poly *fill_poly = &geom->poly;
        if (geom->has_error)
            fill_poly = map_area_roof_poly(geom, clean_poly) ? clean_poly : nullptr;
        if (fill_poly && fill_poly->rings.len > 0) {
            render_poly(rc->layers.base, fill_poly, (struct render_poly_opts) {
                .color = es->wash, .area = rc->world_proj,
            });
            if (rc->hi.active && rc->hi.has_sel && selected && rc->hi.tint.a > 0) {
                render_poly(rc->layers.hi, fill_poly, (struct render_poly_opts) {
                    .color = rc->hi.tint, .area = rc->world_proj,
                });
            }
        }
    }

    if ((selected && chrome_workspace_area_pick()) || area->id == rc->ed->curve_edit.entity)
        return;

    for (size_t ri = 0; ri < geom->rings.len; ++ri) {
        const struct map_area_ring_geom *rg = &geom->rings.v[ri];
        if (is_empty && !selected) {
            editor_curve_draw_ring_outline(
                    rc->layers.ov, &rg->flat, es->line.color, es->line.width, rc->ppc);
        }
        else {
            editor_draw_flat_centerline_ex(
                    rc->layers.ov, rc->layers.ov, &(struct editor_flat_diag) {
                        .geom = &rg->flat, .diag = &rg->flat,
                        .cross_hits = rg->cross_hits.v, .cross_len = rg->cross_hits.len,
                    }, es->line.color, es->line.width);
        }
    }
}

void editor_render_empty_areas(const struct editor_render_ctx *rc)
{
    if (!rc || !rc->ed || !rc->m || !rc->lvl || !rc->draw_overlays) return;

    enum session_tool tool = session_tool();
    if (tool != session_tool_area && tool != session_tool_select) return;

    locus_cleanup(poly_free) struct poly clean_poly = {0};
    for (size_t i = 0; i < rc->lvl->areas.len; ++i) {
        const struct map_area *area = &rc->lvl->areas.v[i];
        if (rc->ed->vis.active && !hset_test(rc->ed->vis.ids, area->id))
            continue;
        editor_render_area_overlay(rc, area, &clean_poly);
    }
}
