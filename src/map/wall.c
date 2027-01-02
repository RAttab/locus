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
    for (size_t k = 1; k < flat->edge.seg.len; ++k) {
        double sk = flat->arc_s.v[k];
        if (sk > s0 + 1e-9 && sk < s1 - 1e-9)
            map_wall_push_pt(out, flat->pts.v[k]);
    }
    map_wall_push_pt(out, smp1.pos);
}

static size_t map_wall_wrap_spans(
        const struct map_curve_flat *flat, double c, double width,
        struct map_wall_span out[2])
{
    double len = flat->total_len;
    if (!f64_is_pos(len) || !f64_is_pos(width)) return 0;

    double hw = 0.5 * width;
    if (!flat->closed) {
        double a = locus_max(0.0, c - hw);
        double b = locus_min(len, c + hw);
        if (b - a <= map_wall_merge_eps) return 0;
        out[0] = (struct map_wall_span) { .a = a, .b = b };
        return 1;
    }

    c = fmod(c, len);
    if (c < 0.0) c += len;
    if (width >= len) {
        out[0] = (struct map_wall_span) { .a = 0.0, .b = len };
        return 1;
    }
    if (c - hw < 0.0) {
        out[0] = (struct map_wall_span) { .a = c - hw + len, .b = len };
        out[1] = (struct map_wall_span) { .a = 0.0, .b = c + hw };
        return 2;
    }
    if (c + hw > len) {
        out[0] = (struct map_wall_span) { .a = c - hw, .b = len };
        out[1] = (struct map_wall_span) { .a = 0.0, .b = c + hw - len };
        return 2;
    }
    out[0] = (struct map_wall_span) { .a = c - hw, .b = c + hw };
    return 1;
}

static void map_wall_collect_cuts(
        const struct map_wall *w,
        const struct map_curve_flat *flat,
        const struct map_portal *const *anchored, size_t anchored_len,
        bool for_light,
        map_wall_span_arr *cuts)
{
    if (!f64_is_pos(flat->total_len)) return;

    for (size_t i = 0; i < anchored_len; ++i) {
        const struct map_portal *p = anchored[i];
        if (!p || p->host.id != w->id || !f64_is_pos(p->scale)) continue;
        if (!for_light && !p->cut.enabled) continue;
        double pw = map_portal_width(p) * (for_light ? 1.0 : p->cut.scale);
        if (!f64_is_pos(pw)) continue;

        double c = 0.0;
        if (!map_curve_seg_to_arc(flat, p->host.seg.ix, p->host.seg.t, &c)) continue;

        struct map_wall_span spans[2] = {0};
        size_t n = map_wall_wrap_spans(flat, c, pw, spans);
        for (size_t k = 0; k < n; ++k)
            arr_push(cuts, spans[k]);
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


typedef void (*map_wall_run_fn)(const pt_arr *pts, bool closed, void *ctx);

static void map_wall_visit_runs(
        const struct map_curve_flat *flat, const map_wall_span_arr *runs,
        pt_arr *scratch, map_wall_run_fn fn, void *ctx)
{
    if (map_wall_is_full_closed_loop(flat, runs)) {
        fn(&flat->pts, true, ctx);
        return;
    }
    if (map_wall_has_seam_stitch(flat, runs)) {
        arr_clear(scratch);
        map_wall_append_span_pts(flat, runs->v[runs->len - 1].a, flat->total_len, scratch);
        map_wall_append_span_pts(flat, 0.0, runs->v[0].b, scratch);
        fn(scratch, false, ctx);
        for (size_t i = 1; i + 1 < runs->len; ++i) {
            arr_clear(scratch);
            map_wall_append_span_pts(flat, runs->v[i].a, runs->v[i].b, scratch);
            fn(scratch, false, ctx);
        }
        return;
    }
    for (size_t i = 0; i < runs->len; ++i) {
        arr_clear(scratch);
        map_wall_append_span_pts(flat, runs->v[i].a, runs->v[i].b, scratch);
        fn(scratch, false, ctx);
    }
}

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

static void map_wall_emit_run_caps(
        const struct map_wall *w, const struct path *sub, map_wall_cap_arr *out_caps)
{
    if (!out_caps || !w->style.end_cap.enabled || sub->closed || sub->pts.len < 2) return;

    struct pt t0 = map_wall_first_tan(sub->pts.v, sub->pts.len);
    struct pt t1 = map_wall_last_tan(sub->pts.v, sub->pts.len);
    if (pt_is_nil(t0) || pt_is_nil(t1)) return;

    arr_push(out_caps, ((struct map_wall_cap) {
        .pos = sub->pts.v[0],
        .angle = atan2(-t0.y, -t0.x),
        .start_cap = true,
    }));
    arr_push(out_caps, ((struct map_wall_cap) {
        .pos = sub->pts.v[sub->pts.len - 1],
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

    path_extrude(sub, opts, scratch);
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
    if (!p || p->host.id != w->id || !f64_is_pos(p->scale)) return;
    double pw = map_portal_width(p);
    if (!f64_is_pos(pw)) return;
    if (p->light.state == map_portal_open) return;

    struct rgba tint = {0};
    float op = 0.0f;
    if (!map_light_resolve_style(
                p->light.state == map_portal_window, p->light.tint,
                p->light.opacity, &tint, &op))
        return;

    double c = 0.0;
    if (!map_curve_seg_to_arc(flat, p->host.seg.ix, p->host.seg.t, &c)) return;

    if (flat->closed && pw >= flat->total_len) {
        map_wall_emit_light_poly(&flat->pts, true, height, tint, op, out);
        return;
    }

    struct map_wall_span spans[2] = {0};
    size_t n = map_wall_wrap_spans(flat, c, pw, spans);
    arr_clear(scratch);
    for (size_t k = 0; k < n; ++k)
        map_wall_append_span_pts(flat, spans[k].a, spans[k].b, scratch);
    map_wall_emit_light_poly(scratch, false, height, tint, op, out);
}


// -----------------------------------------------------------------------------
// style & wall API
// -----------------------------------------------------------------------------

struct map_wall_style map_wall_style_default(void)
{
    return (struct map_wall_style) {
        .scale = 1.0,
        .miter_limit = 4.0,
        .join = path_join_miter,
        .tint = rgba_white(),
        .end_cap = { .enabled = true },
        .light = {
            .height = map_wall_height_layer,
            .mode = map_wall_light_opaque,
            .tint = rgba_white(),
            .opacity = 0.5,
        },
    };
}

void map_wall_style_free(struct map_wall_style *s)
{
    if (!s) return;
    map_asset_ref_free(&s->asset);
    map_asset_ref_free(&s->end_cap.asset);
    *s = (struct map_wall_style) {0};
}

struct map_wall_style map_wall_style_clone(const struct map_wall_style *src)
{
    assert(src);
    struct map_wall_style dst = {
        .scale = src->scale,
        .miter_limit = src->miter_limit,
        .join = src->join,
        .flip = src->flip,
        .tint = src->tint,
        .end_cap = { .enabled = src->end_cap.enabled },
        .light = src->light,
    };
    map_asset_ref_copy(&dst.asset, &src->asset);
    map_asset_ref_copy(&dst.end_cap.asset, &src->end_cap.asset);
    return dst;
}

bool map_wall_style_eq(const struct map_wall_style *a, const struct map_wall_style *b)
{
    assert(a && b);
    return map_asset_ref_eq(&a->asset, &b->asset)
        && map_asset_ref_eq(&a->end_cap.asset, &b->end_cap.asset)
        && a->scale == b->scale
        && a->miter_limit == b->miter_limit
        && a->join == b->join && a->light.height == b->light.height
        && a->light.mode == b->light.mode && a->flip == b->flip
        && a->end_cap.enabled == b->end_cap.enabled && rgba_eq(a->tint, b->tint)
        && rgba_eq(a->light.tint, b->light.tint) && a->light.opacity == b->light.opacity;
}

bool map_wall_style_valid(const struct map_wall_style *s)
{
    if (!s) return false;
    if (!map_asset_ref_valid(&s->asset) || !map_asset_ref_valid(&s->end_cap.asset))
        return false;
    if (!f64_is_pos(s->scale) || !f64_is_pos(s->miter_limit))
        return false;
    double thick = map_wall_style_thickness(s);
    if (!f64_is_pos(thick) || !f64_is_pos(map_asset_tile_len(&s->asset, thick, s->scale)))
        return false;
    if (s->join > path_join_round)
        return false;
    if (s->light.height > map_wall_height_layer || s->light.mode > map_wall_light_none)
        return false;
    if (!isfinite(s->light.opacity) || s->light.opacity < 0.0 || s->light.opacity > 1.0)
        return false;
    return true;
}

struct map_wall map_wall_default(void)
{
    return (struct map_wall) {
        .style = map_wall_style_default(),
    };
}

void map_wall_free(struct map_wall *w)
{
    if (!w) return;
    strbuf_free(&w->name);
    map_wall_style_free(&w->style);
    map_curve_free(&w->curve);
    *w = (struct map_wall) {0};
}

struct map_wall map_wall_clone(const struct map_wall *src)
{
    assert(src);
    return (struct map_wall) {
        .id = src->id,
        .layer_id = src->layer_id,
        .group_id = src->group_id,
        .spatial_node = src->spatial_node,
        .gen = src->gen,
        .cut_gen = src->cut_gen,
        .name = strbuf_clone(&src->name),
        .curve = map_curve_clone(&src->curve),
        .style = map_wall_style_clone(&src->style),
    };
}

bool map_wall_eq(const struct map_wall *a, const struct map_wall *b)
{
    assert(a && b);
    return a->group_id == b->group_id
        && str_eq(strbuf_str(&a->name), strbuf_str(&b->name))
        && map_curve_eq(&a->curve, &b->curve)
        && map_wall_style_eq(&a->style, &b->style);
}

bool map_wall_valid(const struct map_wall *w)
{
    if (!w) return false;
    if (!map_valid_opt_name(strbuf_str(&w->name))) return false;
    if (!map_curve_valid(&w->curve)) return false;
    return map_wall_style_valid(&w->style);
}

struct bbox map_wall_bounds(const struct map_wall *w)
{
    if (!map_wall_valid(w)) return map_bbox_invalid();

    double miter = map_join_miter_pad(w->style.join, w->style.miter_limit);
    return map_curve_bounds(&w->curve, 0.5 * map_wall_thickness(w) * miter);
}

struct map_wall_build_ctx
{
    const struct map_wall *w;
    struct path_extrude_opts opts;
    struct mesh *scratch;
    struct mesh *out_mesh;
    map_wall_cap_arr *out_caps;
    struct map_curve_flat *opt_flat;
    struct path_extrude_diag *diag;
};

static void map_wall_build_run_cb(const pt_arr *pts, bool closed, void *raw)
{
    if (!pts || pts->len < 2) return;
    struct map_wall_build_ctx *ctx = raw;
    struct path sub = { .pts = *pts, .closed = closed };
    struct path_extrude_opts opts = ctx->opts;
    opts.diag = ctx->opt_flat ? ctx->diag : nullptr;
    map_wall_extrude_run(
            ctx->w, &sub, opts, ctx->scratch, ctx->out_mesh,
            closed ? nullptr : ctx->out_caps);
    if (ctx->opt_flat) map_curve_flat_merge_diag(ctx->opt_flat, &sub, ctx->diag);
}

struct map_wall_light_ctx
{
    float height;
    struct rgba tint;
    float opacity;
    map_light_wall_arr *out;
};

static void map_wall_light_run_cb(const pt_arr *pts, bool closed, void *raw)
{
    struct map_wall_light_ctx *ctx = raw;
    map_wall_emit_light_poly(pts, closed, ctx->height, ctx->tint, ctx->opacity, ctx->out);
}

bool map_wall_build_split(
        const struct map_wall *w,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        struct map_wall_out out)
{
    if (!w || !out.mesh || !map_wall_valid(w)) return false;
    mesh_clear(out.mesh);
    if (out.caps) arr_clear(out.caps);

    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(&w->curve, tol, &flat)) return false;

    if (flat.pts.len >= 2 && f64_is_pos(flat.total_len)) {
        locus_cleanup(arr_cleanup) map_wall_span_arr cuts = {0};
        locus_cleanup(arr_cleanup) map_wall_span_arr runs = {0};
        map_wall_collect_cuts(w, &flat, anchored, anchored_len, false, &cuts);
        map_wall_invert_cuts(flat.total_len, &cuts, &runs);

        double thick = map_wall_thickness(w);
        struct path_extrude_opts opts = {
            .width = thick,
            .miter_limit = w->style.miter_limit,
            .tol = tol,
            .tile_len = map_asset_tile_len(&w->style.asset, thick, w->style.scale),
            .join = w->style.join,
            .cap = path_cap_butt,
            .align = path_align_center,
            .flip_v = w->style.flip,
        };

        locus_cleanup(mesh_free) struct mesh scratch = {0};
        locus_cleanup(arr_cleanup) pt_arr run_pts = {0};
        locus_cleanup(path_extrude_diag_free) struct path_extrude_diag diag = {0};
        struct map_wall_build_ctx ctx = {
            .w = w,
            .opts = opts,
            .scratch = &scratch,
            .out_mesh = out.mesh,
            .out_caps = out.caps,
            .opt_flat = out.flat ? &flat : nullptr,
            .diag = &diag,
        };
        map_wall_visit_runs(&flat, &runs, &run_pts, map_wall_build_run_cb, &ctx);
    }

    if (out.flat) {
        map_curve_flat_free(out.flat);
        *out.flat = flat;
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

    float h = INFINITY;
    if (w->style.light.height == map_wall_height_layer && !map_light_resolve_height(layer_shadow_h, &h))
        return;

    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(&w->curve, tol, &flat)) return;
    if (flat.pts.len < 2 || !f64_is_pos(flat.total_len)) return;

    locus_cleanup(arr_cleanup) pt_arr scratch = {0};
    if (w->style.light.mode != map_wall_light_none) {
        struct rgba tint = {0};
        float op = 0.0f;
        if (map_light_resolve_style(
                    w->style.light.mode == map_wall_light_translucent, w->style.light.tint,
                    w->style.light.opacity, &tint, &op))
        {
            locus_cleanup(arr_cleanup) map_wall_span_arr cuts = {0};
            locus_cleanup(arr_cleanup) map_wall_span_arr runs = {0};
            map_wall_collect_cuts(w, &flat, anchored, anchored_len, true, &cuts);
            map_wall_invert_cuts(flat.total_len, &cuts, &runs);

            struct map_wall_light_ctx ctx = {
                .height = h,
                .tint = tint,
                .opacity = op,
                .out = out,
            };
            map_wall_visit_runs(&flat, &runs, &scratch, map_wall_light_run_cb, &ctx);
        }
    }

    for (size_t i = 0; i < anchored_len; ++i)
        map_wall_emit_portal_light(w, &flat, anchored[i], h, &scratch, out);
}
