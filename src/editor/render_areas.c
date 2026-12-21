/* render_areas.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & area geometry cache
// -----------------------------------------------------------------------------

static constexpr struct rgba editor_untex_floor_col = { 0x62, 0x72, 0x84, 0x88 };

const struct map_area_geom *editor_cache_area_geom(
        struct editor *ed, const struct map_area *area, double tol)
{
    if (!ed || !area || !area->id) return nullptr;

    bool fresh = false;
    struct editor_mesh_entry *e = editor_mesh_cache_slot(
            &ed->cache, area->id, tol, 0, &fresh);
    if (!fresh) {
        e->valid = map_area_eval_geom(area, tol, &e->area_geom);
        e->gen = ed->cache.gen;
        e->pick_gen = 0;
        e->tol = tol;
    }
    return e->valid ? &e->area_geom : nullptr;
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

static const struct map_area_ring_geom *editor_area_find_ring_geom(
        const struct map_area_geom *geom, uint32_t ring_id)
{
    if (!geom || ring_id == map_area_ring_nil) return nullptr;
    for (size_t i = 0; i < geom->rings.len; ++i) {
        if (geom->rings.v[i].ring_id == ring_id)
            return &geom->rings.v[i];
    }
    return nullptr;
}


// -----------------------------------------------------------------------------
// area extrusion renderers (floor, wall, path, scatter)
// -----------------------------------------------------------------------------

static void editor_render_area_floor(
        const struct editor_render_ctx *rc,
        const struct map_area *area,
        const struct map_area_geom *geom,
        const struct map_area_op *op,
        bool draw_hi)
{
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_asset = {0};
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_linked = {0};
    struct map_area_op eff_buf = *op;
    const struct map_area_op *eff = op;
    if (session_pick_area_op_asset(op->id, &pick_asset, &pick_linked)) {
        eff_buf.floor.asset = pick_asset;
        eff_buf.floor.border.asset = pick_linked;
        eff = &eff_buf;
    }

    uint64_t pgen = session_pick_gen();
    bool fresh = false;
    struct editor_mesh_entry *e = editor_mesh_cache_slot(
            &rc->ed->cache, op->id, rc->tol, pgen, &fresh);
    if (!fresh) {
        e->valid = map_area_build_floor(
                area, geom, eff, rc->tol, &e->mesh, &e->border_mesh);
        e->gen = rc->ed->cache.gen;
        e->pick_gen = pgen;
        e->tol = rc->tol;
    }
    if (!e->valid) return;

    double bpad = (eff->floor.border.enabled && !strbuf_empty(&eff->floor.border.asset.uri))
        ? 0.5 * map_asset_natural_dim(eff->floor.border.asset.h, map_path_fallback_width) *
          eff->floor.border.scale
        : 0.0;
    if (!bbox_empty(rc->vis_world) &&
        !bbox_intersects(bbox_pad(geom->bounds, bpad), rc->vis_world))
    {
        return;
    }

    if (e->mesh.elems.len > 0) {
        struct assets_tex tex = editor_ent_tex(&eff->floor.asset);
        struct rgba col = (tex.tex == 0 && rgba_eq(eff->floor.tint, rgba_white()))
            ? editor_untex_floor_col : eff->floor.tint;
        render_mesh(rc->layers.base, &e->mesh, (struct render_mesh_opts) {
            .color = col, .tex = tex.tex, .edge_aa = false, .area = rc->world_proj,
        });
        if (draw_hi && rc->hi.tint.a > 0) {
            struct rgba hcol = editor_compose_hi_alpha(rc->hi.tint, eff->floor.tint.a);
            if (hcol.a > 0) {
                render_mesh(rc->layers.hi, &e->mesh, (struct render_mesh_opts) {
                    .color = hcol,
                    .tex = tex.tex,
                    .edge_aa = false,
                    .alpha_mask = (tex.tex != 0),
                    .area = rc->world_proj,
                });
            }
        }
    }

    if (e->border_mesh.elems.len > 0) {
        struct assets_tex btex = editor_ent_tex(&eff->floor.border.asset);
        editor_render_ribbon_mesh(
                rc, &e->border_mesh, btex, eff->floor.tint, editor_untex_path_col, draw_hi);
    }
}

static void editor_render_area_wall(
        const struct editor_render_ctx *rc,
        const struct map_area *area,
        const struct map_area_geom *geom,
        const struct map_area_op *op,
        map_id layer_id,
        bool draw_hi)
{
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_asset = {0};
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_linked = {0};
    struct map_area_op eff_buf = *op;
    const struct map_area_op *eff = op;
    if (session_pick_area_op_asset(op->id, &pick_asset, &pick_linked)) {
        eff_buf.wall.asset = pick_asset;
        eff_buf.wall.end_cap.asset = pick_linked;
        eff = &eff_buf;
    }

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    map_host_portals_collect(rc->m, op->id, 0, &anchored);

    locus_cleanup(arr_cleanup) map_portal_arr pick_ptls = {0};
    locus_cleanup(arr_cleanup) map_portal_ref_arr eff_anchored = {0};
    const struct map_portal *const *cut_ptls = anchored.v;
    if (anchored.len && session_pick_active()) {
        arr_reserve(&pick_ptls, anchored.len);
        arr_reserve(&eff_anchored, anchored.len);
        for (size_t i = 0; i < anchored.len; ++i) {
            struct map_asset_ref pr = {0};
            if (session_pick_entity_asset(anchored.v[i]->id, &pr)) {
                struct map_portal cp = map_portal_clone(anchored.v[i]);
                map_asset_ref_free(&cp.asset);
                cp.asset = pr;
                arr_push(&pick_ptls, cp);
                arr_push(&eff_anchored, arr_last(&pick_ptls));
            }
            else {
                arr_push(&eff_anchored, anchored.v[i]);
            }
        }
        cut_ptls = eff_anchored.v;
    }

    uint64_t pgen = session_pick_gen();
    bool fresh = false;
    struct editor_mesh_entry *e = editor_mesh_cache_slot(
            &rc->ed->cache, op->id, rc->tol, pgen, &fresh);
    if (!fresh) {
        e->valid = map_area_build_wall(
                area, geom, eff, cut_ptls, anchored.len, rc->tol, &e->mesh, &e->caps);
        e->gen = rc->ed->cache.gen;
        e->pick_gen = pgen;
        e->tol = rc->tol;
    }

    double pad = map_wall_style_thickness(&eff->wall) *
        locus_max(eff->wall.miter_limit, 1.0) + 1.0;
    bool vis = bbox_empty(rc->vis_world) ||
        bbox_intersects(bbox_pad(geom->bounds, pad), rc->vis_world);

    bool suppress_wall = (op->id == rc->ed->preview_wall_id);
    if (e->valid && vis && !suppress_wall) {
        struct assets_tex tex = editor_ent_tex(&eff->wall.asset);
        struct assets_tex cap_tex = editor_ent_tex(&eff->wall.end_cap.asset);
        struct map_wall tmp_w = {
            .id = op->id,
            .layer_id = layer_id,
            .style = eff->wall,
        };
        editor_render_ribbon_mesh(
                rc, &e->mesh, tex, eff->wall.tint, editor_untex_wall_col, draw_hi);
        editor_render_wall_caps(
                rc, &tmp_w, &eff->wall.end_cap.asset, cap_tex, &e->caps, draw_hi);
    }

    for (size_t pi = 0; pi < anchored.len; ++pi) {
        const struct map_portal *ptl = anchored.v[pi];
        const struct map_area_ring *ring = map_area_ring_find_c(area, ptl->host.ring);
        if (!ring) continue;

        const struct map_area_ring_geom *rg = editor_area_find_ring_geom(geom, ring->id);
        struct map_wall host_w = {
            .id = op->id,
            .layer_id = op->layer_id,
            .curve = ring->curve,
            .style = eff->wall,
        };
        if (!vis && !bbox_empty(rc->vis_world)) {
            double ppad = fmax(map_portal_width(ptl), 1.0);
            struct bbox pb = map_portal_bounds(ptl, &host_w);
            if (!bbox_empty(pb) && !bbox_intersects(bbox_pad(pb, ppad), rc->vis_world))
                continue;
        }
        bool hi_ptl = editor_render_hi_entity(rc, layer_id, ptl->id);
        editor_render_portal_one(rc, ptl, &host_w, rg ? &rg->flat : nullptr, hi_ptl);
    }

    for (size_t i = 0; i < pick_ptls.len; ++i)
        map_portal_free(&pick_ptls.v[i]);
}

static void editor_render_area_path(
        const struct editor_render_ctx *rc,
        const struct map_area *area,
        const struct map_area_geom *geom,
        const struct map_area_op *op,
        bool draw_hi)
{
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_asset = {0};
    struct map_area_op eff_buf = *op;
    const struct map_area_op *eff = op;
    if (session_pick_area_op_asset(op->id, &pick_asset, nullptr)) {
        eff_buf.path.asset = pick_asset;
        eff = &eff_buf;
    }

    uint64_t pgen = session_pick_gen();
    bool fresh = false;
    struct editor_mesh_entry *e = editor_mesh_cache_slot(
            &rc->ed->cache, op->id, rc->tol, pgen, &fresh);
    if (!fresh) {
        e->valid = map_area_build_path(area, geom, eff, rc->tol, &e->mesh);
        e->gen = rc->ed->cache.gen;
        e->pick_gen = pgen;
        e->tol = rc->tol;
    }
    if (!e->valid || !e->mesh.elems.len) return;

    double pad = map_path_style_width(&eff->path) *
        locus_max(eff->path.miter_limit, 1.0) + 1.0;
    if (!bbox_empty(rc->vis_world) &&
        !bbox_intersects(bbox_pad(geom->bounds, pad), rc->vis_world))
    {
        return;
    }

    struct assets_tex tex = editor_ent_tex(&eff->path.asset);
    editor_render_ribbon_mesh(
            rc, &e->mesh, tex, eff->path.tint, editor_untex_path_col, draw_hi);
}

struct editor_scatter_pal_tex
{
    struct assets_tex tex;
    double w_world, h_world;
};

static void editor_draw_scatter_item(
        render_layer layer,
        struct editor_scatter_pal_tex pt,
        struct rect dst,
        const struct map_area_scatter_item *it,
        struct rgba col,
        bool alpha_mask)
{
    if (pt.tex.tex != 0) {
        render_tex(layer, pt.tex.tex, dst, (struct render_tex_opts) {
            .tint = col,
            .uv = pt.tex.uv,
            .angle = (float) it->angle,
            .flip_x = it->flip_x,
            .flip_y = it->flip_y,
            .alpha_mask = alpha_mask,
        });
    }
    else {
        render_rect(layer, dst, (struct render_rect_opts) {
            .fill = col,
            .angle = (float) it->angle,
        });
    }
}

static void editor_render_area_scatter(
        const struct editor_render_ctx *rc,
        const struct map_area *area,
        const struct map_area_geom *geom,
        const struct map_area_op *op,
        bool draw_hi)
{
    struct map_area_op eff_buf = *op;
    const struct map_area_op *eff = op;
    if (session_picking_area_op(op->id) &&
        session_pick_kind() == session_pick_scatter_palette)
    {
        size_t pal_len = 0;
        const struct map_scatter_entry *pal = session_pick_palette(&pal_len);
        eff_buf.scatter.palette.v = (struct map_scatter_entry *) pal;
        eff_buf.scatter.palette.len = pal_len;
        eff_buf.scatter.palette.cap = pal_len;
        eff = &eff_buf;
    }

    uint64_t pgen = session_pick_gen();
    bool fresh = false;
    struct editor_mesh_entry *e = editor_mesh_cache_slot(
            &rc->ed->cache, op->id, rc->tol, pgen, &fresh);
    if (!fresh) {
        e->valid = map_area_build_scatter(area, geom, eff, &e->scatter);
        e->gen = rc->ed->cache.gen;
        e->pick_gen = pgen;
        e->tol = rc->tol;
    }
    if (!e->valid || !e->scatter.len || !eff->scatter.palette.len) return;

    locus_cleanup(arr_cleanup) arr(struct editor_scatter_pal_tex) ptex = {0};
    arr_resize(&ptex, eff->scatter.palette.len);
    for (size_t i = 0; i < eff->scatter.palette.len; ++i) {
        const struct map_asset_ref *aref = &eff->scatter.palette.v[i].asset;
        struct assets_tex tex = editor_ent_tex(aref);
        ptex.v[i] = (struct editor_scatter_pal_tex) {
            .tex = tex,
            .w_world = map_asset_natural_dim(aref->w ? aref->w : tex.w, 1.0),
            .h_world = map_asset_natural_dim(aref->h ? aref->h : tex.h, 1.0),
        };
    }

    struct rgba hcol = (draw_hi && rc->hi.tint.a > 0)
        ? editor_compose_hi_alpha(rc->hi.tint, eff->scatter.tint.a) : rgba_nil();

    for (size_t i = 0; i < e->scatter.len; ++i) {
        const struct map_area_scatter_item *it = &e->scatter.v[i];
        if (it->asset_ix >= ptex.len) continue;
        struct editor_scatter_pal_tex pt = ptex.v[it->asset_ix];
        double ww = pt.w_world * it->scale;
        double hh = pt.h_world * it->scale;
        if (!bbox_empty(rc->vis_world)) {
            double r = 0.5 * hypot(ww, hh);
            struct bbox ib = make_bbox(
                    it->pos.x - r, it->pos.y - r, it->pos.x + r, it->pos.y + r);
            if (!bbox_intersects(ib, rc->vis_world)) continue;
        }

        struct rect dst = editor_world_quad_rect(it->pos, ww, hh, rc->ppc);
        struct rgba col = (pt.tex.tex == 0 && rgba_eq(eff->scatter.tint, rgba_white()))
            ? editor_untex_path_col : eff->scatter.tint;
        editor_draw_scatter_item(rc->layers.base, pt, dst, it, col, false);
        if (hcol.a > 0)
            editor_draw_scatter_item(rc->layers.hi, pt, dst, it, hcol, pt.tex.tex != 0);
    }
}

void editor_render_area_op(
        const struct editor_render_ctx *rc,
        const struct map_area *area,
        const struct map_area_op *op,
        map_id layer_id)
{
    if (!rc || !area || !op) return;
    const struct map_area_geom *geom = editor_cache_area_geom(rc->ed, area, rc->tol);
    if (!geom) return;

    bool draw_hi = editor_area_op_hi(rc, area, op, layer_id);
    switch (op->kind)
    {
    case map_area_op_floor:   { editor_render_area_floor(rc, area, geom, op, draw_hi); break; }
    case map_area_op_wall:    { editor_render_area_wall(rc, area, geom, op, layer_id, draw_hi); break; }
    case map_area_op_path:    { editor_render_area_path(rc, area, geom, op, draw_hi); break; }
    case map_area_op_scatter: { editor_render_area_scatter(rc, area, geom, op, draw_hi); break; }
    default:                  { break; }
    }
}


// -----------------------------------------------------------------------------
// empty & selected area wireframe overlays
// -----------------------------------------------------------------------------

void editor_render_empty_areas(const struct editor_render_ctx *rc)
{
    if (!rc || !rc->ed || !rc->m || !rc->lvl || !rc->draw_overlays) return;

    enum session_tool tool = session_tool();
    bool show_tool = (tool == session_tool_area || tool == session_tool_select);
    if (!show_tool) return;

    locus_cleanup(poly_free) struct poly clean_poly = {0};

    for (size_t i = 0; i < rc->lvl->areas.len; ++i) {
        const struct map_area *area = &rc->lvl->areas.v[i];
        bool is_empty = (area->ops.len == 0);
        bool selected = session_is_selected(area->id);
        if (!is_empty && !selected) continue;

        const struct map_area_geom *geom = editor_cache_area_geom(rc->ed, area, rc->tol);
        if (!geom) continue;
        if (!bbox_empty(rc->vis_world) && !bbox_intersects(geom->bounds, rc->vis_world))
            continue;

        if (is_empty) {
            const struct poly *fill_poly = &geom->poly;
            if (geom->has_error) {
                if (map_area_roof_poly(geom, &clean_poly)) fill_poly = &clean_poly;
                else fill_poly = nullptr;
            }
            if (fill_poly && fill_poly->rings.len > 0) {
                struct rgba wash = make_rgba(
                        ui_st.accent.fg.r, ui_st.accent.fg.g, ui_st.accent.fg.b,
                        selected ? 38 : 20);
                render_poly(rc->layers.base, fill_poly, (struct render_poly_opts) {
                    .color = wash, .area = rc->world_proj,
                });
                if (rc->hi.active && rc->hi.has_sel && selected && rc->hi.tint.a > 0) {
                    render_poly(rc->layers.hi, fill_poly, (struct render_poly_opts) {
                        .color = rc->hi.tint, .area = rc->world_proj,
                    });
                }
            }
        }

        if (area->id == rc->ed->curve_edit_entity) continue;

        struct rgba line_col = selected
            ? ui_st.accent.fg
            : make_rgba(ui_st.accent.fg.r, ui_st.accent.fg.g, ui_st.accent.fg.b, 160);
        float line_w = selected ? 1.8f : 1.2f;

        for (size_t ri = 0; ri < geom->rings.len; ++ri) {
            const struct map_area_ring_geom *rg = &geom->rings.v[ri];
            if (is_empty && !selected) {
                editor_curve_draw_ring_outline(
                        rc->layers.ov, &rg->flat, line_col, line_w, rc->ppc);
            }
            else {
                editor_draw_flat_centerline_ex(
                        rc->layers.ov, rc->layers.ov, &rg->flat, &rg->flat,
                        rg->cross_hits.v, rg->cross_hits.len, line_col, line_w);
            }
        }
    }
}
