/* path.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static bool map_path_end_valid(const struct path_end_opts *end)
{
    if (end->style > path_end_triangle || end->mode > path_taper_last_seg)
        return false;
    return isfinite(end->len);
}

static double map_path_tile_len(
        const struct map_asset_ref *asset, double width, double tex_scale)
{
    if (asset->w > 0 && asset->h > 0)
        return width * ((double) asset->w / (double) asset->h) * tex_scale;
    return width * tex_scale;
}

static struct path_end_opts map_path_resolve_end(
        struct path_end_opts end, const struct map_curve_flat *flat, size_t seg_ix)
{
    if (end.mode == path_taper_last_seg && flat->seg_s0.len > 0) {
        end.mode = path_taper_len;
        end.len = flat->seg_s1.v[seg_ix] - flat->seg_s0.v[seg_ix];
    }
    return end;
}


// -----------------------------------------------------------------------------
// path
// -----------------------------------------------------------------------------

struct map_path map_path_default(void)
{
    return (struct map_path) {
        .width = 0.5,
        .tex_scale = 1.0,
        .miter_limit = 4.0,
        .align = path_align_center,
        .join = path_join_round,
        .tint = rgba_white(),
    };
}

void map_path_free(struct map_path *p)
{
    if (!p) return;
    strbuf_free(&p->name);
    map_asset_ref_free(&p->asset);
    map_curve_free(&p->curve);
    *p = (struct map_path) {0};
}

struct map_path map_path_clone(const struct map_path *src)
{
    assert(src);
    struct map_path dst = {
        .id = src->id,
        .layer_id = src->layer_id,
        .spatial_node = src->spatial_node,
        .name = strbuf_clone(&src->name),
        .curve = map_curve_clone(&src->curve),
        .width = src->width,
        .tex_scale = src->tex_scale,
        .miter_limit = src->miter_limit,
        .align = src->align,
        .join = src->join,
        .tint = src->tint,
        .start_end = src->start_end,
        .finish_end = src->finish_end,
    };
    map_asset_ref_copy(&dst.asset, &src->asset);
    return dst;
}

bool map_path_valid(const struct map_path *p)
{
    if (!p) return false;
    if (!map_valid_opt_name(strbuf_str(&p->name))) return false;
    if (!map_asset_ref_valid(&p->asset)) return false;
    if (!map_curve_valid(&p->curve)) return false;
    if (!f64_is_pos(p->width) || !f64_is_pos(p->tex_scale) || !f64_is_pos(p->miter_limit))
        return false;
    if (p->align > path_align_right || p->join > path_join_round)
        return false;
    if (!map_path_end_valid(&p->start_end) || !map_path_end_valid(&p->finish_end))
        return false;
    return true;
}

struct bbox map_path_bounds(const struct map_path *p)
{
    if (!map_path_valid(p)) return bbox_nil();

    double side = (p->align == path_align_center) ? 0.5 : 1.0;
    double miter = (p->join == path_join_miter) ? fmax(1.0, p->miter_limit) : 1.0;
    return map_curve_bounds(&p->curve, side * p->width * miter);
}

bool map_path_build_mesh(
        const struct map_path *p, double tol,
        struct mesh *out_mesh, struct map_curve_flat *opt_flat)
{
    if (!p || !out_mesh || !map_path_valid(p)) return false;
    mesh_clear(out_mesh);

    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(&p->curve, tol, &flat)) return false;

    if (flat.pts.len >= 2 && f64_is_pos(flat.total_len)) {
        struct path poly_path = {
            .pts = flat.pts,
            .closed = flat.closed,
        };
        size_t last_seg = flat.seg_s0.len ? (flat.seg_s0.len - 1) : 0;
        struct path_extrude_opts opts = {
            .width = p->width,
            .miter_limit = p->miter_limit,
            .tol = tol,
            .tile_len = map_path_tile_len(&p->asset, p->width, p->tex_scale),
            .join = p->join,
            .cap = path_cap_butt,
            .align = p->align,
            .start = map_path_resolve_end(p->start_end, &flat, 0),
            .end = map_path_resolve_end(p->finish_end, &flat, last_seg),
        };
        path_extrude(&poly_path, out_mesh, opts);
    }

    if (opt_flat) {
        map_curve_flat_free(opt_flat);
        *opt_flat = flat;
        flat = (struct map_curve_flat) {0};
    }
    return true;
}
