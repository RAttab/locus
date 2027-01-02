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

static struct path_end_opts map_path_resolve_end(
        struct path_end_opts end, const struct map_curve_flat *flat, size_t seg_ix)
{
    if (end.mode == path_taper_last_seg && flat->seg.s0.len > 0) {
        double seg_len = flat->seg.s1.v[seg_ix] - flat->seg.s0.v[seg_ix];
        if (!(seg_len > 0.0)) {
            end.style = path_end_none;
            end.len = 0.0;
        }
        else {
            end.mode = path_taper_len;
            end.len = seg_len;
        }
    }
    return end;
}


// -----------------------------------------------------------------------------
// style & path
// -----------------------------------------------------------------------------

static bool map_path_end_eq(const struct path_end_opts *a, const struct path_end_opts *b)
{
    return a->style == b->style && a->mode == b->mode && a->len == b->len;
}

struct map_path_style map_path_style_default(void)
{
    return (struct map_path_style) {
        .scale = 1.0,
        .miter_limit = 4.0,
        .join = path_join_round,
        .tint = rgba_white(),
    };
}

void map_path_style_free(struct map_path_style *s)
{
    if (!s) return;
    map_asset_ref_free(&s->asset);
    *s = (struct map_path_style) {0};
}

struct map_path_style map_path_style_clone(const struct map_path_style *src)
{
    assert(src);
    struct map_path_style dst = {
        .scale = src->scale,
        .miter_limit = src->miter_limit,
        .flip = src->flip,
        .join = src->join,
        .tint = src->tint,
        .ends = src->ends,
    };
    map_asset_ref_copy(&dst.asset, &src->asset);
    return dst;
}

bool map_path_style_eq(const struct map_path_style *a, const struct map_path_style *b)
{
    assert(a && b);
    return map_asset_ref_eq(&a->asset, &b->asset)
        && a->scale == b->scale
        && a->miter_limit == b->miter_limit && a->flip == b->flip
        && a->join == b->join && rgba_eq(a->tint, b->tint)
        && map_path_end_eq(&a->ends.start, &b->ends.start)
        && map_path_end_eq(&a->ends.end, &b->ends.end);
}

bool map_path_style_valid(const struct map_path_style *s)
{
    if (!s) return false;
    if (!map_asset_ref_valid(&s->asset)) return false;
    if (!f64_is_pos(s->scale) || !f64_is_pos(s->miter_limit))
        return false;
    double width = map_path_style_width(s);
    if (!f64_is_pos(width) || !f64_is_pos(map_asset_tile_len(&s->asset, width, s->scale)))
        return false;
    if (s->join > path_join_round)
        return false;
    if (!map_path_end_valid(&s->ends.start) || !map_path_end_valid(&s->ends.end))
        return false;
    return true;
}

struct map_path map_path_default(void)
{
    return (struct map_path) {
        .style = map_path_style_default(),
    };
}

void map_path_free(struct map_path *p)
{
    if (!p) return;
    strbuf_free(&p->name);
    map_path_style_free(&p->style);
    map_curve_free(&p->curve);
    *p = (struct map_path) {0};
}

struct map_path map_path_clone(const struct map_path *src)
{
    assert(src);
    return (struct map_path) {
        .id = src->id,
        .layer_id = src->layer_id,
        .group_id = src->group_id,
        .spatial_node = src->spatial_node,
        .gen = src->gen,
        .name = strbuf_clone(&src->name),
        .curve = map_curve_clone(&src->curve),
        .style = map_path_style_clone(&src->style),
    };
}

bool map_path_eq(const struct map_path *a, const struct map_path *b)
{
    assert(a && b);
    return a->group_id == b->group_id
        && str_eq(strbuf_str(&a->name), strbuf_str(&b->name))
        && map_curve_eq(&a->curve, &b->curve)
        && map_path_style_eq(&a->style, &b->style);
}

bool map_path_valid(const struct map_path *p)
{
    if (!p) return false;
    if (!map_valid_opt_name(strbuf_str(&p->name))) return false;
    if (!map_curve_valid(&p->curve)) return false;
    return map_path_style_valid(&p->style);
}

struct bbox map_path_bounds(const struct map_path *p)
{
    if (!map_path_valid(p)) return map_bbox_invalid();

    double miter = map_join_miter_pad(p->style.join, p->style.miter_limit);
    return map_curve_bounds(&p->curve, 0.5 * map_path_width(p) * miter);
}

bool map_path_build_mesh(
        const struct map_path *p, double tol,
        struct mesh *out_mesh, struct map_curve_flat *opt_out_flat)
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
        size_t last_seg = flat.seg.s0.len ? (flat.seg.s0.len - 1) : 0;
        double width = map_path_width(p);
        locus_cleanup(path_extrude_diag_free) struct path_extrude_diag diag = {0};
        struct path_extrude_opts opts = {
            .width = width,
            .miter_limit = p->style.miter_limit,
            .tol = tol,
            .tile_len = map_asset_tile_len(&p->style.asset, width, p->style.scale),
            .join = p->style.join,
            .cap = path_cap_butt,
            .align = path_align_center,
            .flip_v = p->style.flip,
            .start = map_path_resolve_end(p->style.ends.start, &flat, 0),
            .end = map_path_resolve_end(p->style.ends.end, &flat, last_seg),
            .diag = opt_out_flat ? &diag : nullptr,
        };
        path_extrude(&poly_path, opts, out_mesh);
        if (opt_out_flat) map_curve_flat_merge_diag(&flat, nullptr, &diag);
    }

    if (opt_out_flat) {
        map_curve_flat_free(opt_out_flat);
        *opt_out_flat = flat;
        flat = (struct map_curve_flat) {0};
    }
    return true;
}
