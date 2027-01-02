/* read.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// reader context, metadata, & primitive parsers
// -----------------------------------------------------------------------------

struct io_sexpr_r_ctx
{
    bool strict;
    bool by_seq;
    struct io_report *rep;
    uint64_t *brush_decoded_px; // Optional map-wide brush tile pixel decode budget
};

enum io_meta_flags : uint8_t
{
    io_meta_none  = 0,
    io_meta_layer = 1U << 0,
    io_meta_name  = 1U << 1,
    io_meta_group = 1U << 2,
};

struct io_sexpr_r_meta
{
    map_id id;
    uint32_t local_id;
    struct { map_id id; uint32_t local_id; } group;
    struct { map_id id; struct strbuf name; } layer;
    struct
    {
        bool is_area_op;
        uint32_t local_id;
        uint32_t area_op_ix;
        uint64_t area_seq;
    } host;
    struct strbuf name;
    strbuf_arr op_layer_names;
};

static void io_sexpr_r_meta_free(struct io_sexpr_r_meta *m)
{
    if (!m) return;
    strbuf_free(&m->name);
    strbuf_free(&m->layer.name);
    strbuf_arr_free(&m->op_layer_names);
    *m = (struct io_sexpr_r_meta) {0};
}

static bool io_r_skip_unknown(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct str key)
{
    if (ctx->strict) return false;
    if (!reader_skip_rest(in) || !reader_close(in)) return false;
    if (ctx->rep) {
        locus_cleanup(strbuf_free) struct strbuf msg = {0};
        strbuf_setf(&msg, "Skipped unknown form (%.*s ...)", str_fmt_n(key, 64));
        io_report_warn(ctx->rep, io_warn_unknown_form, 1, strbuf_str(&msg));
    }
    return true;
}

static bool io_r_f64(struct reader *in, double *out)
{
    double v = 0.0;
    if (!reader_f64(in, &v) || !isfinite(v)) return false;
    *out = v;
    return true;
}

static bool io_r_f32(struct reader *in, float *out)
{
    double v = 0.0;
    if (!reader_f64(in, &v) || !isfinite(v)) return false;
    float fv = (float) v;
    if (!isfinite(fv)) return false;
    *out = fv;
    return true;
}

static bool io_r_u32(struct reader *in, uint32_t *out)
{
    uint64_t v = 0;
    if (!reader_u64(in, &v) || v > UINT32_MAX) return false;
    *out = (uint32_t) v;
    return true;
}

static bool io_r_seq(struct reader *in, uint64_t *out)
{
    uint64_t v = 0;
    if (!reader_u64(in, &v) || v > map_id_seq_mask) return false;
    *out = v;
    return true;
}

static bool io_r_map_id(
        struct reader *in, enum map_kind kind, bool allow_nil, map_id *out)
{
    uint64_t seq = 0;
    if (!io_r_seq(in, &seq) || (!allow_nil && seq == 0) || !reader_close(in))
        return false;
    *out = seq ? make_map_id(kind, seq) : map_id_nil;
    return true;
}

static bool io_r_str(struct reader *in, size_t max_len, struct strbuf *out)
{
    if (!reader_str(in, out) || !reader_close(in)) return false;
    struct str s = strbuf_str(out);
    return s.len <= max_len && !str_has_char(s, '\0');
}

static bool io_r_pt(struct reader *in, struct pt *out)
{
    return io_r_f64(in, &out->x) && io_r_f64(in, &out->y) && reader_close(in);
}

static bool io_r_rgba(struct reader *in, struct rgba *out)
{
    return reader_rgba_compat(in, out) && reader_close(in);
}

static bool io_r_asset(struct reader *in, struct map_asset_ref *out)
{
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    uint32_t w = 0, h = 0;
    if (!reader_path_compat(in, &uri)) return false;
    if (!map_asset_uri_valid(strbuf_str(&uri))) return false;
    if (!io_r_u32(in, &w) || !io_r_u32(in, &h) || !reader_close(in))
        return false;
    map_asset_ref_set(out, strbuf_str(&uri), w, h);
    return true;
}

static bool io_r_join(struct reader *in, enum path_join *out)
{
    struct str s = {0};
    if (!reader_sym(in, &s) || !reader_close(in)) return false;
    for (enum path_join j = 0; j <= path_join_round; ++j) {
        if (str_eq(s, io_join_str(j))) {
            *out = j;
            return true;
        }
    }
    return false;
}

static bool io_r_end_opts(struct reader *in, struct path_end_opts *out)
{
    struct str s_st = {0}, s_md = {0};
    if (!reader_sym(in, &s_st) || !reader_sym(in, &s_md)) return false;

    bool found_st = false, found_md = false;
    for (enum path_end_style st = 0; st <= path_end_triangle; ++st) {
        if (str_eq(s_st, io_end_style_str(st))) {
            out->style = st;
            found_st = true;
            break;
        }
    }
    for (enum path_taper_mode md = 0; md <= path_taper_last_seg; ++md) {
        if (str_eq(s_md, io_taper_mode_str(md))) {
            out->mode = md;
            found_md = true;
            break;
        }
    }
    if (!found_st || !found_md) return false;

    if (reader_more(in)) {
        if (!io_r_f64(in, &out->len)) return false;
    }
    else if (out->mode == path_taper_last_seg) {
        out->len = 0.0;
    }
    else {
        return false;
    }
    return reader_close(in);
}


// -----------------------------------------------------------------------------
// curve & style readers
// -----------------------------------------------------------------------------

static bool io_r_curve_pts(struct reader *in, struct map_curve *out)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (!str_eq(key, str_lit("pt"))) return false;
        struct map_curve_pt pt = {0};
        if (!io_r_f64(in, &pt.pos.x) || !io_r_f64(in, &pt.pos.y) ||
            !io_r_f64(in, &pt.fillet) || !reader_bool(in, &pt.smooth) ||
            !reader_close(in))
            return false;
        arr_push(&out->pts, pt);
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_curve_segs(struct reader *in, struct map_curve *out)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (!str_eq(key, str_lit("seg"))) return false;
        struct str sk = {0};
        if (!reader_sym(in, &sk)) return false;

        struct map_curve_seg seg = {0};
        bool found = false;
        for (enum map_seg_kind k = 0; k <= map_seg_cubic; ++k) {
            if (str_eq(sk, io_seg_kind_str(k))) {
                seg.kind = k;
                found = true;
                break;
            }
        }
        if (!found) return false;
        if (seg.kind == map_seg_bulge && !io_r_f64(in, &seg.bulge))
            return false;
        if ((seg.kind == map_seg_quad || seg.kind == map_seg_cubic) &&
            (!io_r_f64(in, &seg.c1.x) || !io_r_f64(in, &seg.c1.y)))
            return false;
        if (seg.kind == map_seg_cubic &&
            (!io_r_f64(in, &seg.c2.x) || !io_r_f64(in, &seg.c2.y)))
            return false;
        if (!reader_close(in)) return false;
        arr_push(&out->segs, seg);
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_curve(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_curve *out)
{
    map_curve_free(out);
    *out = (struct map_curve) {0};
    bool has_pts = false, has_segs = false;
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("closed"))) {
            if (!reader_bool(in, &out->closed) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("catmull"))) {
            if (!reader_bool(in, &out->catmull_rom) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("pts"))) {
            if (has_pts) return false;
            has_pts = true;
            if (!io_r_curve_pts(in, out)) return false;
        }
        else if (str_eq(key, str_lit("segs"))) {
            if (has_segs) return false;
            has_segs = true;
            if (!io_r_curve_segs(in, out)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;
    if (!has_segs && out->pts.len > 0) arr_resize(&out->segs, out->pts.len);
    return true;
}

struct io_r_curve_style_fields
{
    struct map_asset_ref *asset;
    double *scale;
    double *miter_limit;
    bool *flip;
    enum path_join *join;
    struct rgba *tint;
};

static int io_r_curve_style_common(
        struct reader *in, struct str key, const struct io_r_curve_style_fields *f)
{
    if (str_eq(key, str_lit("asset")))
        return io_r_asset(in, f->asset) ? 1 : -1;
    if (str_eq(key, str_lit("scale")))
        return (io_r_f64(in, f->scale) && reader_close(in)) ? 1 : -1;
    if (str_eq(key, str_lit("miter-limit")))
        return (io_r_f64(in, f->miter_limit) && reader_close(in)) ? 1 : -1;
    if (str_eq(key, str_lit("flip")))
        return (reader_bool(in, f->flip) && reader_close(in)) ? 1 : -1;
    if (str_eq(key, str_lit("join")))
        return io_r_join(in, f->join) ? 1 : -1;
    if (str_eq(key, str_lit("tint")))
        return io_r_rgba(in, f->tint) ? 1 : -1;
    return 0;
}

static bool io_r_path_style(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_path_style *out)
{
    map_path_style_free(out);
    *out = map_path_style_default();
    const struct io_r_curve_style_fields common = {
        .asset = &out->asset, .scale = &out->scale, .miter_limit = &out->miter_limit,
        .flip = &out->flip, .join = &out->join, .tint = &out->tint,
    };
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        int r = io_r_curve_style_common(in, key, &common);
        if (r < 0) return false;
        if (r > 0) continue;
        if (str_eq(key, str_lit("start"))) {
            if (!io_r_end_opts(in, &out->ends.start)) return false;
        }
        else if (str_eq(key, str_lit("end"))) {
            if (!io_r_end_opts(in, &out->ends.end)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_wall_light(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_wall_style *out)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("height"))) {
            struct str s = {0};
            if (!reader_sym(in, &s) || !reader_close(in)) return false;
            if (str_eq(s, str_lit("infinite"))) out->light.height = map_wall_height_infinite;
            else if (str_eq(s, str_lit("layer"))) out->light.height = map_wall_height_layer;
            else return false;
        }
        else if (str_eq(key, str_lit("mode"))) {
            struct str s = {0};
            if (!reader_sym(in, &s) || !reader_close(in)) return false;
            bool ok = false;
            for (enum map_wall_light m = 0; m <= map_wall_light_none; ++m) {
                if (str_eq(s, io_wall_light_str(m))) {
                    out->light.mode = m;
                    ok = true;
                    break;
                }
            }
            if (!ok) return false;
        }
        else if (str_eq(key, str_lit("tint"))) {
            if (!io_r_rgba(in, &out->light.tint)) return false;
        }
        else if (str_eq(key, str_lit("opacity"))) {
            if (!io_r_f64(in, &out->light.opacity) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_wall_end_cap(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_wall_style *out)
{
    map_asset_ref_free(&out->end_cap.asset);
    out->end_cap = (typeof(out->end_cap)) { .enabled = true };
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("asset"))) {
            if (!io_r_asset(in, &out->end_cap.asset)) return false;
        }
        else if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &out->end_cap.enabled) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_wall_style(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_wall_style *out)
{
    map_wall_style_free(out);
    *out = map_wall_style_default();
    const struct io_r_curve_style_fields common = {
        .asset = &out->asset, .scale = &out->scale, .miter_limit = &out->miter_limit,
        .flip = &out->flip, .join = &out->join, .tint = &out->tint,
    };
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        int r = io_r_curve_style_common(in, key, &common);
        if (r < 0) return false;
        if (r > 0) continue;
        if (str_eq(key, str_lit("end-cap"))) {
            if (!io_r_wall_end_cap(ctx, in, out)) return false;
        }
        else if (str_eq(key, str_lit("light"))) {
            if (!io_r_wall_light(ctx, in, out)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}
