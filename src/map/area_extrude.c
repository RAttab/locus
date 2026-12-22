/* area_extrude.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void map_area_mesh_append(struct mesh *dst, const struct mesh *src)
{
    if (!src->elems.len) return;
    assert(dst->verts.len + src->verts.len <= UINT32_MAX);
    uint32_t base_v = (uint32_t) dst->verts.len;
    arr_append(&dst->verts, src->verts.v, src->verts.len);
    arr_reserve(&dst->elems, dst->elems.len + src->elems.len);
    for (size_t i = 0; i < src->elems.len; ++i)
        arr_push(&dst->elems, base_v + src->elems.v[i]);
    dst->edge_aa |= src->edge_aa;
    dst->proj_v |= src->proj_v;
}

static void map_area_collect_ring_portals(
        map_id op_id, uint32_t ring_id,
        const struct map_portal *const *anchored, size_t anchored_len,
        map_portal_ref_arr *out)
{
    arr_clear(out);
    if (!anchored || !anchored_len) return;
    for (size_t i = 0; i < anchored_len; ++i) {
        const struct map_portal *p = anchored[i];
        if (p && p->host.id == op_id && p->host.ring == ring_id)
            arr_push(out, p);
    }
}


// -----------------------------------------------------------------------------
// live extruders
// -----------------------------------------------------------------------------

bool map_area_build_floor(
        const struct map_area *area, const struct map_area_geom *geom,
        const struct map_area_op *op, double tol,
        struct mesh *out_fill, struct mesh *opt_out_border)
{
    if (!out_fill) return false;
    mesh_clear(out_fill);
    if (opt_out_border) mesh_clear(opt_out_border);

    if (!area || !geom || !op || op->kind != map_area_op_floor ||
        !map_area_valid(area) || !map_area_op_valid(op) || !isfinite(tol))
        return false;

    locus_cleanup(poly_free) struct poly tpoly = {0};
    if (!map_area_target_poly(geom, op, &tpoly)) return false;
    if (!tpoly.rings.len) return true;

    if (poly_triangulate(&tpoly, out_fill) && out_fill->elems.len > 0) {
        double tile_w = map_asset_natural_dim(op->floor.asset.w, 1.0) * op->floor.scale;
        double tile_h = map_asset_natural_dim(op->floor.asset.h, 1.0) * op->floor.scale;
        mesh_uv(out_fill, (struct mesh_tile) {
            .x = area->origin.x,
            .y = area->origin.y,
            .w = tile_w,
            .h = tile_h,
            .angle = (float) op->floor.rotation,
        });
    }
    else {
        mesh_clear(out_fill);
    }

    if (opt_out_border && out_fill->elems.len > 0 && op->floor.border.enabled &&
        !strbuf_empty(&op->floor.border.asset.uri))
    {
        double bw = map_area_floor_border_width(&op->floor);
        struct path_extrude_opts bopts = {
            .width = bw,
            .miter_limit = 4.0,
            .tol = tol,
            .tile_len = map_asset_tile_len(
                    &op->floor.border.asset, bw, op->floor.border.scale),
            .join = path_join_round,
            .cap = path_cap_butt,
            .align = path_align_center,
            .flip_v = op->floor.border.flip,
        };
        poly_extrude_rings(&tpoly, bopts, opt_out_border);
    }
    return true;
}

bool map_area_build_wall(
        const struct map_area *area, const struct map_area_geom *geom,
        const struct map_area_op *op,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        struct mesh *out_mesh, map_wall_cap_arr *out_caps)
{
    if (!out_mesh) return false;
    mesh_clear(out_mesh);
    if (out_caps) arr_clear(out_caps);

    if (!area || !geom || !op || op->kind != map_area_op_wall ||
        !map_area_valid(area) || !map_area_op_valid(op) || !isfinite(tol))
        return false;

    locus_cleanup(mesh_free) struct mesh scratch_mesh = {0};
    locus_cleanup(arr_cleanup) map_wall_cap_arr scratch_caps = {0};
    locus_cleanup(arr_cleanup) map_portal_ref_arr ring_portals = {0};

    for (size_t i = 0; i < area->rings.len; ++i) {
        const struct map_area_ring *ring = &area->rings.v[i];
        if (!map_area_op_targets_ring(op, ring->id)) continue;

        struct map_wall tmp = map_area_op_wall_view(op, ring);
        map_area_collect_ring_portals(
                op->id, ring->id, anchored, anchored_len, &ring_portals);
        if (!map_wall_build_split(
                &tmp, ring_portals.v, ring_portals.len, tol,
                (struct map_wall_out) {
                    .mesh = &scratch_mesh,
                    .caps = out_caps ? &scratch_caps : nullptr,
                }))
        {
            mesh_clear(out_mesh);
            if (out_caps) arr_clear(out_caps);
            return false;
        }

        map_area_mesh_append(out_mesh, &scratch_mesh);
        if (out_caps && scratch_caps.len > 0)
            arr_append(out_caps, scratch_caps.v, scratch_caps.len);
    }
    return true;
}

bool map_area_build_path(
        const struct map_area *area, const struct map_area_geom *geom,
        const struct map_area_op *op, double tol,
        struct mesh *out)
{
    if (!out) return false;
    mesh_clear(out);

    if (!area || !geom || !op || op->kind != map_area_op_path ||
        !map_area_valid(area) || !map_area_op_valid(op) || !isfinite(tol))
        return false;

    locus_cleanup(mesh_free) struct mesh scratch = {0};
    for (size_t i = 0; i < area->rings.len; ++i) {
        const struct map_area_ring *ring = &area->rings.v[i];
        if (!map_area_op_targets_ring(op, ring->id)) continue;

        struct map_path tmp = {
            .id = op->id,
            .layer_id = op->layer_id,
            .curve = ring->curve,
            .style = op->path,
        };
        if (!map_path_build_mesh(&tmp, tol, &scratch, nullptr)) {
            mesh_clear(out);
            return false;
        }
        map_area_mesh_append(out, &scratch);
    }
    return true;
}

void map_area_wall_extract_lights(
        const struct map_area *area,
        const struct map_area_op *op, double layer_shadow_h,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        map_light_wall_arr *out)
{
    if (!area || !op || !out || op->kind != map_area_op_wall ||
        !map_area_valid(area) || !map_area_op_valid(op) || !isfinite(tol))
        return;

    locus_cleanup(arr_cleanup) map_portal_ref_arr ring_portals = {0};
    for (size_t i = 0; i < area->rings.len; ++i) {
        const struct map_area_ring *ring = &area->rings.v[i];
        if (!map_area_op_targets_ring(op, ring->id)) continue;

        struct map_wall tmp = map_area_op_wall_view(op, ring);
        map_area_collect_ring_portals(
                op->id, ring->id, anchored, anchored_len, &ring_portals);
        map_wall_extract_lights(
                &tmp, layer_shadow_h, ring_portals.v, ring_portals.len, tol, out);
    }
}


// -----------------------------------------------------------------------------
// bake to standalone entities
// -----------------------------------------------------------------------------

void map_area_bake_wall_result_free(struct map_area_bake_wall_result *r)
{
    if (!r) return;
    for (size_t i = 0; i < r->walls.len; ++i)
        map_wall_free(&r->walls.v[i]);
    arr_free(&r->walls);
    arr_free(&r->portals);
    *r = (struct map_area_bake_wall_result) {0};
}

bool map_area_bake_wall(
        const struct map_area *area, const struct map_area_op *op,
        const struct map_portal *const *anchored, size_t anchored_len,
        struct map_area_bake_wall_result *out)
{
    if (!out) return false;
    map_area_bake_wall_result_free(out);
    if (!area || !op || op->kind != map_area_op_wall ||
        !map_area_valid(area) || !map_area_op_valid(op))
        return false;

    for (size_t i = 0; i < area->rings.len; ++i) {
        const struct map_area_ring *ring = &area->rings.v[i];
        if (!map_area_op_targets_ring(op, ring->id)) continue;

        uint32_t wall_ix = (uint32_t) out->walls.len;
        struct map_wall w = {
            .layer_id = op->layer_id,
            .name = strbuf_clone(&op->name),
            .curve = map_curve_clone(&ring->curve),
            .style = map_wall_style_clone(&op->wall),
        };
        arr_push(&out->walls, w);

        for (size_t j = 0; j < anchored_len; ++j) {
            const struct map_portal *p = anchored[j];
            if (!p || p->host.id != op->id || p->host.ring != ring->id) continue;
            arr_push(&out->portals, ((struct map_area_bake_portal) {
                .portal_id = p->id,
                .wall_ix = wall_ix,
                .seg.ix = p->host.seg.ix,
                .seg.t = p->host.seg.t,
            }));
        }
    }
    return true;
}

bool map_area_bake_path(
        const struct map_area *area, const struct map_area_op *op, map_path_arr *out)
{
    if (!out) return false;
    for (size_t i = 0; i < out->len; ++i)
        map_path_free(&out->v[i]);
    arr_clear(out);

    if (!area || !op || op->kind != map_area_op_path ||
        !map_area_valid(area) || !map_area_op_valid(op))
        return false;

    for (size_t i = 0; i < area->rings.len; ++i) {
        const struct map_area_ring *ring = &area->rings.v[i];
        if (!map_area_op_targets_ring(op, ring->id)) continue;

        struct map_path p = {
            .layer_id = op->layer_id,
            .name = strbuf_clone(&op->name),
            .curve = map_curve_clone(&ring->curve),
            .style = map_path_style_clone(&op->path),
        };
        arr_push(out, p);
    }
    return true;
}
