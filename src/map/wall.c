/* wall.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// interval & sub-polyline helpers
// -----------------------------------------------------------------------------

constexpr double map_wall_merge_eps = 1e-7;

struct map_wall_span
{
    double a, b;
};
typedef arr(struct map_wall_span) map_wall_span_arr;

static int map_wall_cmp_span(const void *pa, const void *pb)
{
    const struct map_wall_span *a = pa;
    const struct map_wall_span *b = pb;
    if (a->a != b->a) return (a->a > b->a) - (a->a < b->a);
    return (a->b > b->b) - (a->b < b->b);
}

static void map_wall_push_pt(pt_arr *out, struct pt p)
{
    if (out->len > 0 && pt_dist2(*arr_last(out), p) <= map_curve_dedup_eps2)
        return;
    arr_push(out, p);
}

static void map_wall_append_span_pts(
        const struct map_curve_flat *flat, double s0, double s1, pt_arr *out)
{
    if (s1 - s0 <= map_wall_merge_eps) return;

    struct map_curve_sample smp0 = {0};
    struct map_curve_sample smp1 = {0};
    if (!map_curve_eval_arc(flat, s0, &smp0)) return;
    if (!map_curve_eval_arc(flat, s1, &smp1)) return;

    map_wall_push_pt(out, smp0.pos);
    for (size_t k = 1; k < flat->edge_seg.len; ++k) {
        double sk = flat->arc_s.v[k];
        if (sk > s0 + 1e-9 && sk < s1 - 1e-9)
            map_wall_push_pt(out, flat->pts.v[k]);
    }
    map_wall_push_pt(out, smp1.pos);
}

static void map_wall_collect_cuts(
        const struct map_wall *w,
        const struct map_curve_flat *flat,
        const struct map_portal *const *anchored, size_t anchored_len,
        map_wall_span_arr *cuts)
{
    double len = flat->total_len;
    if (!f64_is_pos(len)) return;

    for (size_t i = 0; i < anchored_len; ++i) {
        const struct map_portal *p = anchored[i];
        if (!p || p->host_id != w->id || !f64_is_pos(p->width)) continue;

        double c = 0.0;
        if (!map_curve_seg_to_arc(flat, p->seg_ix, p->seg_t, &c)) continue;

        double hw = 0.5 * p->width;
        if (!flat->closed) {
            double a = locus_max(0.0, c - hw);
            double b = locus_min(len, c + hw);
            if (b - a > map_wall_merge_eps)
                arr_push(cuts, ((struct map_wall_span) { .a = a, .b = b }));
            continue;
        }

        c = fmod(c, len);
        if (c < 0.0) c += len;
        if (p->width >= len) {
            arr_push(cuts, ((struct map_wall_span) { .a = 0.0, .b = len }));
        }
        else if (c - hw < 0.0) {
            arr_push(cuts, ((struct map_wall_span) { .a = c - hw + len, .b = len }));
            arr_push(cuts, ((struct map_wall_span) { .a = 0.0, .b = c + hw }));
        }
        else if (c + hw > len) {
            arr_push(cuts, ((struct map_wall_span) { .a = c - hw, .b = len }));
            arr_push(cuts, ((struct map_wall_span) { .a = 0.0, .b = c + hw - len }));
        }
        else {
            arr_push(cuts, ((struct map_wall_span) { .a = c - hw, .b = c + hw }));
        }
    }
}

static void map_wall_invert_cuts(
        double total_len, map_wall_span_arr *cuts, map_wall_span_arr *runs)
{
    arr_clear(runs);
    if (!f64_is_pos(total_len)) return;

    if (cuts->len > 0) {
        arr_sort(cuts, map_wall_cmp_span);
        size_t w_ix = 0;
        for (size_t i = 1; i < cuts->len; ++i) {
            if (cuts->v[i].a <= cuts->v[w_ix].b + map_wall_merge_eps)
                cuts->v[w_ix].b = locus_max(cuts->v[w_ix].b, cuts->v[i].b);
            else
                cuts->v[++w_ix] = cuts->v[i];
        }
        cuts->len = w_ix + 1;
    }

    double cur = 0.0;
    for (size_t i = 0; i < cuts->len; ++i) {
        if (cuts->v[i].a > cur + map_wall_merge_eps)
            arr_push(runs, ((struct map_wall_span) { .a = cur, .b = cuts->v[i].a }));
        cur = locus_max(cur, cuts->v[i].b);
    }
    if (cur < total_len - map_wall_merge_eps)
        arr_push(runs, ((struct map_wall_span) { .a = cur, .b = total_len }));
}

static bool map_wall_has_seam_stitch(
        const struct map_curve_flat *flat, const map_wall_span_arr *runs)
{
    return flat->closed && runs->len >= 2
        && runs->v[0].a <= map_wall_merge_eps
        && runs->v[runs->len - 1].b >= flat->total_len - map_wall_merge_eps;
}

static bool map_wall_is_full_closed_loop(
        const struct map_curve_flat *flat, const map_wall_span_arr *runs)
{
    return flat->closed && runs->len == 1
        && runs->v[0].a <= map_wall_merge_eps
        && runs->v[0].b >= flat->total_len - map_wall_merge_eps;
}


// -----------------------------------------------------------------------------
// extrusion & cap helpers
// -----------------------------------------------------------------------------

static struct pt map_wall_first_tan(const struct pt *pts, size_t len)
{
    for (size_t i = 0; i + 1 < len; ++i) {
        struct pt d = pt_norm(pt_sub(pts[i + 1], pts[i]));
        if (!pt_is_nil(d)) return d;
    }
    return pt_nil();
}

static struct pt map_wall_last_tan(const struct pt *pts, size_t len)
{
    for (size_t i = len - 1; i > 0; --i) {
        struct pt d = pt_norm(pt_sub(pts[i], pts[i - 1]));
        if (!pt_is_nil(d)) return d;
    }
    return pt_nil();
}

static double map_wall_align_offset(const struct map_wall *w)
{
    enum path_align eff = map_wall_effective_align(w);
    if (eff == path_align_left) return 0.5 * w->thickness;
    if (eff == path_align_right) return -0.5 * w->thickness;
    return 0.0;
}

static void map_wall_emit_run_caps(
        const struct map_wall *w, const struct path *sub, map_wall_cap_arr *out_caps)
{
    if (!out_caps || !w->end_caps || sub->closed || sub->pts.len < 2) return;

    struct pt t0 = map_wall_first_tan(sub->pts.v, sub->pts.len);
    struct pt t1 = map_wall_last_tan(sub->pts.v, sub->pts.len);
    if (pt_is_nil(t0) || pt_is_nil(t1)) return;

    double lat = map_wall_align_offset(w);
    struct pt n0 = pt_perp_left(t0);
    struct pt n1 = pt_perp_left(t1);

    arr_push(out_caps, ((struct map_wall_cap) {
        .pos = pt_madd(sub->pts.v[0], n0, lat),
        .angle = atan2(-t0.y, -t0.x),
        .start_cap = true,
    }));
    arr_push(out_caps, ((struct map_wall_cap) {
        .pos = pt_madd(sub->pts.v[sub->pts.len - 1], n1, lat),
        .angle = atan2(t1.y, t1.x),
        .start_cap = false,
    }));
}

static void map_wall_extrude_run(
        const struct map_wall *w, const struct path *sub,
        struct path_extrude_opts opts, struct mesh *scratch,
        struct mesh *out_mesh, map_wall_cap_arr *out_caps)
{
    if (sub->pts.len < 2) return;

    path_extrude(sub, scratch, opts);
    if (scratch->elems.len > 0) {
        uint32_t base_v = (uint32_t) out_mesh->verts.len;
        arr_append(&out_mesh->verts, scratch->verts.v, scratch->verts.len);
        arr_reserve(&out_mesh->elems, out_mesh->elems.len + scratch->elems.len);
        for (size_t i = 0; i < scratch->elems.len; ++i)
            arr_push(&out_mesh->elems, base_v + scratch->elems.v[i]);
        out_mesh->edge_aa = true;
    }

    map_wall_emit_run_caps(w, sub, out_caps);
}

static void map_wall_emit_light_poly(
        const pt_arr *pts, bool closed, float height,
        struct rgba tint, float opacity, map_light_wall_arr *out)
{
    if (pts->len < 2) return;
    size_t segs = closed ? pts->len : (pts->len - 1);
    for (size_t i = 0; i < segs; ++i) {
        struct pt a = pts->v[i];
        struct pt b = pts->v[(i + 1) % pts->len];
        if (pt_dist2(a, b) <= map_curve_dedup_eps2) continue;
        arr_push(out, ((struct map_light_wall) {
            .a = a,
            .b = b,
            .height = height,
            .tint = tint,
            .opacity = opacity,
        }));
    }
}

static void map_wall_emit_portal_light(
        const struct map_wall *w, const struct map_curve_flat *flat,
        const struct map_portal *p, float height,
        pt_arr *scratch, map_light_wall_arr *out)
{
    if (!p || p->host_id != w->id || !f64_is_pos(p->width)) return;
    if (p->light_state == map_portal_open) return;

    struct rgba tint = make_rgba(0, 0, 0, 255);
    float op = 1.0f;
    if (p->light_state == map_portal_window) {
        if (p->window_opacity <= 0.0) return;
        tint = p->window_tint;
        op = (float) locus_bound(p->window_opacity, 0.0, 1.0);
    }

    double c = 0.0;
    if (!map_curve_seg_to_arc(flat, p->seg_ix, p->seg_t, &c)) return;

    double len = flat->total_len;
    double hw = 0.5 * p->width;
    if (!flat->closed) {
        arr_clear(scratch);
        map_wall_append_span_pts(flat, locus_max(0.0, c - hw), locus_min(len, c + hw), scratch);
        map_wall_emit_light_poly(scratch, false, height, tint, op, out);
        return;
    }

    c = fmod(c, len);
    if (c < 0.0) c += len;
    if (p->width >= len) {
        map_wall_emit_light_poly(&flat->pts, true, height, tint, op, out);
        return;
    }

    arr_clear(scratch);
    if (c - hw < 0.0) {
        map_wall_append_span_pts(flat, c - hw + len, len, scratch);
        map_wall_append_span_pts(flat, 0.0, c + hw, scratch);
    }
    else if (c + hw > len) {
        map_wall_append_span_pts(flat, c - hw, len, scratch);
        map_wall_append_span_pts(flat, 0.0, c + hw - len, scratch);
    }
    else {
        map_wall_append_span_pts(flat, c - hw, c + hw, scratch);
    }
    map_wall_emit_light_poly(scratch, false, height, tint, op, out);
}


// -----------------------------------------------------------------------------
// wall API
// -----------------------------------------------------------------------------

struct map_wall map_wall_default(void)
{
    return (struct map_wall) {
        .thickness = 0.25,
        .tex_scale = 1.0,
        .miter_limit = 4.0,
        .align = path_align_center,
        .join = path_join_miter,
        .height_mode = map_wall_height_infinite,
        .light_mode = map_wall_light_opaque,
        .end_caps = true,
        .tint = rgba_white(),
        .light_tint = rgba_white(),
        .light_opacity = 0.5,
    };
}

void map_wall_free(struct map_wall *w)
{
    if (!w) return;
    strbuf_free(&w->name);
    map_asset_ref_free(&w->asset);
    map_asset_ref_free(&w->end_cap);
    map_curve_free(&w->curve);
    *w = (struct map_wall) {0};
}

struct map_wall map_wall_clone(const struct map_wall *src)
{
    assert(src);
    struct map_wall dst = {
        .id = src->id,
        .layer_id = src->layer_id,
        .spatial_node = src->spatial_node,
        .name = strbuf_clone(&src->name),
        .curve = map_curve_clone(&src->curve),
        .thickness = src->thickness,
        .tex_scale = src->tex_scale,
        .miter_limit = src->miter_limit,
        .align = src->align,
        .join = src->join,
        .height_mode = src->height_mode,
        .light_mode = src->light_mode,
        .flip = src->flip,
        .end_caps = src->end_caps,
        .tint = src->tint,
        .light_tint = src->light_tint,
        .light_opacity = src->light_opacity,
    };
    map_asset_ref_copy(&dst.asset, &src->asset);
    map_asset_ref_copy(&dst.end_cap, &src->end_cap);
    return dst;
}

bool map_wall_valid(const struct map_wall *w)
{
    if (!w) return false;
    if (!map_valid_opt_name(strbuf_str(&w->name))) return false;
    if (!map_asset_ref_valid(&w->asset) || !map_asset_ref_valid(&w->end_cap))
        return false;
    if (!map_curve_valid(&w->curve)) return false;
    if (!f64_is_pos(w->thickness) || !f64_is_pos(w->tex_scale) || !f64_is_pos(w->miter_limit))
        return false;
    if (w->align > path_align_right || w->join > path_join_round)
        return false;
    if (w->height_mode > map_wall_height_layer || w->light_mode > map_wall_light_none)
        return false;
    if (!isfinite(w->light_opacity) || w->light_opacity < 0.0 || w->light_opacity > 1.0)
        return false;
    return true;
}

struct bbox map_wall_bounds(const struct map_wall *w)
{
    if (!map_wall_valid(w)) return bbox_nil();

    double side = (w->align == path_align_center) ? 0.5 : 1.0;
    double miter = (w->join == path_join_miter) ? fmax(1.0, w->miter_limit) : 1.0;
    return map_curve_bounds(&w->curve, side * w->thickness * miter);
}

enum path_align map_wall_effective_align(const struct map_wall *w)
{
    assert(w);
    if (!w->flip) return w->align;
    if (w->align == path_align_left) return path_align_right;
    if (w->align == path_align_right) return path_align_left;
    return path_align_center;
}

bool map_wall_build_split(
        const struct map_wall *w,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        struct mesh *out_mesh,
        map_wall_cap_arr *out_caps,
        struct map_curve_flat *opt_flat)
{
    if (!w || !out_mesh || !map_wall_valid(w)) return false;
    mesh_clear(out_mesh);
    if (out_caps) arr_clear(out_caps);

    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(&w->curve, tol, &flat)) return false;

    if (flat.pts.len >= 2 && f64_is_pos(flat.total_len)) {
        locus_cleanup(arr_cleanup) map_wall_span_arr cuts = {0};
        locus_cleanup(arr_cleanup) map_wall_span_arr runs = {0};
        map_wall_collect_cuts(w, &flat, anchored, anchored_len, &cuts);
        map_wall_invert_cuts(flat.total_len, &cuts, &runs);

        enum path_align eff_align = map_wall_effective_align(w);
        struct path_extrude_opts opts = {
            .width = w->thickness,
            .miter_limit = w->miter_limit,
            .tol = tol,
            .tile_len = map_path_tile_len(&w->asset, w->thickness, w->tex_scale),
            .join = w->join,
            .cap = path_cap_butt,
            .align = eff_align,
            .flip_v = (eff_align == path_align_center) && w->flip,
        };

        locus_cleanup(mesh_free) struct mesh scratch = {0};
        locus_cleanup(path_free) struct path sub = {0};

        if (map_wall_is_full_closed_loop(&flat, &runs)) {
            struct path loop = { .pts = flat.pts, .closed = true };
            map_wall_extrude_run(w, &loop, opts, &scratch, out_mesh, nullptr);
        }
        else if (map_wall_has_seam_stitch(&flat, &runs)) {
            map_wall_append_span_pts(&flat, runs.v[runs.len - 1].a, flat.total_len, &sub.pts);
            map_wall_append_span_pts(&flat, 0.0, runs.v[0].b, &sub.pts);
            map_wall_extrude_run(w, &sub, opts, &scratch, out_mesh, out_caps);

            for (size_t i = 1; i + 1 < runs.len; ++i) {
                arr_clear(&sub.pts);
                map_wall_append_span_pts(&flat, runs.v[i].a, runs.v[i].b, &sub.pts);
                map_wall_extrude_run(w, &sub, opts, &scratch, out_mesh, out_caps);
            }
        }
        else {
            for (size_t i = 0; i < runs.len; ++i) {
                arr_clear(&sub.pts);
                map_wall_append_span_pts(&flat, runs.v[i].a, runs.v[i].b, &sub.pts);
                map_wall_extrude_run(w, &sub, opts, &scratch, out_mesh, out_caps);
            }
        }
    }

    if (opt_flat) {
        map_curve_flat_free(opt_flat);
        *opt_flat = flat;
        flat = (struct map_curve_flat) {0};
    }
    return true;
}

void map_wall_extract_lights(
        const struct map_wall *w,
        double layer_shadow_h,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        map_light_wall_arr *out)
{
    if (!w || !out || !map_wall_valid(w)) return;

    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(&w->curve, tol, &flat)) return;
    if (flat.pts.len < 2 || !f64_is_pos(flat.total_len)) return;

    float h = (w->height_mode == map_wall_height_infinite)
        ? INFINITY : (float) layer_shadow_h;

    locus_cleanup(arr_cleanup) pt_arr scratch = {0};
    if (w->light_mode != map_wall_light_none) {
        struct rgba tint = make_rgba(0, 0, 0, 255);
        float op = 1.0f;
        bool emit = true;
        if (w->light_mode == map_wall_light_translucent) {
            emit = (w->light_opacity > 0.0);
            tint = w->light_tint;
            op = (float) locus_bound(w->light_opacity, 0.0, 1.0);
        }

        if (emit) {
            locus_cleanup(arr_cleanup) map_wall_span_arr cuts = {0};
            locus_cleanup(arr_cleanup) map_wall_span_arr runs = {0};
            map_wall_collect_cuts(w, &flat, anchored, anchored_len, &cuts);
            map_wall_invert_cuts(flat.total_len, &cuts, &runs);

            if (map_wall_is_full_closed_loop(&flat, &runs)) {
                map_wall_emit_light_poly(&flat.pts, true, h, tint, op, out);
            }
            else if (map_wall_has_seam_stitch(&flat, &runs)) {
                arr_clear(&scratch);
                map_wall_append_span_pts(&flat, runs.v[runs.len - 1].a, flat.total_len, &scratch);
                map_wall_append_span_pts(&flat, 0.0, runs.v[0].b, &scratch);
                map_wall_emit_light_poly(&scratch, false, h, tint, op, out);
                for (size_t i = 1; i + 1 < runs.len; ++i) {
                    arr_clear(&scratch);
                    map_wall_append_span_pts(&flat, runs.v[i].a, runs.v[i].b, &scratch);
                    map_wall_emit_light_poly(&scratch, false, h, tint, op, out);
                }
            }
            else {
                for (size_t i = 0; i < runs.len; ++i) {
                    arr_clear(&scratch);
                    map_wall_append_span_pts(&flat, runs.v[i].a, runs.v[i].b, &scratch);
                    map_wall_emit_light_poly(&scratch, false, h, tint, op, out);
                }
            }
        }
    }

    for (size_t i = 0; i < anchored_len; ++i)
        map_wall_emit_portal_light(w, &flat, anchored[i], h, &scratch, out);
}
