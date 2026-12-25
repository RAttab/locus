/* prefab_read_items.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// reader primitives & enum parsers
// -----------------------------------------------------------------------------

static bool map_prefab_r_f64(struct reader *in, double *out)
{
    double v = 0.0;
    if (!reader_f64(in, &v) || !isfinite(v)) return false;
    *out = v;
    return true;
}

static bool map_prefab_r_f32(struct reader *in, float *out)
{
    double v = 0.0;
    if (!reader_f64(in, &v) || !isfinite(v)) return false;
    float fv = (float) v;
    if (!isfinite(fv)) return false;
    *out = fv;
    return true;
}

static bool map_prefab_r_u32(struct reader *in, uint32_t *out)
{
    uint64_t v = 0;
    if (!reader_u64(in, &v) || v > UINT32_MAX) return false;
    *out = (uint32_t) v;
    return true;
}

static bool map_prefab_r_str(
        struct reader *in, size_t max_len, struct strbuf *out)
{
    if (!reader_str(in, out) || !reader_close(in)) return false;
    struct str s = strbuf_str(out);
    return s.len <= max_len && !str_has_char(s, '\0');
}

static bool map_prefab_r_pt(struct reader *in, struct pt *out)
{
    return map_prefab_r_f64(in, &out->x)
        && map_prefab_r_f64(in, &out->y)
        && reader_close(in);
}

static bool map_prefab_r_rgba_tok(struct reader *in, struct rgba *out)
{
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    if (!reader_str(in, &buf)) return false;
    return rgba_parse_hex(strbuf_str(&buf), out);
}

static bool map_prefab_r_rgba(struct reader *in, struct rgba *out)
{
    return map_prefab_r_rgba_tok(in, out) && reader_close(in);
}

static bool map_prefab_r_asset(struct reader *in, struct map_asset_ref *out)
{
    locus_cleanup(strbuf_free) struct strbuf uri = {0};
    uint32_t w = 0, h = 0;
    if (!reader_str(in, &uri)) return false;
    if (str_has_char(strbuf_str(&uri), '\0')) return false;
    if (!map_prefab_r_u32(in, &w) || !map_prefab_r_u32(in, &h) || !reader_close(in))
        return false;
    map_asset_ref_set(out, strbuf_str(&uri), w, h);
    return true;
}

static bool map_prefab_r_join(struct reader *in, enum path_join *out)
{
    struct str s = {0};
    if (!reader_sym(in, &s) || !reader_close(in)) return false;
    for (enum path_join j = 0; j <= path_join_round; ++j) {
        if (str_eq(s, map_prefab_join_str(j))) { *out = j; return true; }
    }
    return false;
}

static bool map_prefab_r_end_opts(
        struct reader *in, struct path_end_opts *out)
{
    struct str s_st = {0}, s_md = {0};
    if (!reader_sym(in, &s_st) || !reader_sym(in, &s_md) ||
        !map_prefab_r_f64(in, &out->len) || !reader_close(in))
        return false;

    bool found_st = false, found_md = false;
    for (enum path_end_style st = 0; st <= path_end_triangle; ++st) {
        if (str_eq(s_st, map_prefab_end_style_str(st))) {
            out->style = st;
            found_st = true;
            break;
        }
    }
    for (enum path_taper_mode md = 0; md <= path_taper_last_seg; ++md) {
        if (str_eq(s_md, map_prefab_taper_mode_str(md))) {
            out->mode = md;
            found_md = true;
            break;
        }
    }
    return found_st && found_md;
}


// -----------------------------------------------------------------------------
// curve & style readers
// -----------------------------------------------------------------------------

static bool map_prefab_r_curve_pts(struct reader *in, struct map_curve *out)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (!str_eq(key, str_lit("pt"))) return false;
        struct map_curve_pt pt = {0};
        if (!map_prefab_r_f64(in, &pt.pos.x) || !map_prefab_r_f64(in, &pt.pos.y) ||
            !map_prefab_r_f64(in, &pt.fillet) || !reader_bool(in, &pt.smooth) ||
            !reader_close(in))
            return false;
        arr_push(&out->pts, pt);
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_curve_segs(struct reader *in, struct map_curve *out)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (!str_eq(key, str_lit("seg"))) return false;
        struct str sk = {0};
        if (!reader_sym(in, &sk)) return false;

        struct map_curve_seg seg = {0};
        bool found = false;
        for (enum map_seg_kind k = 0; k <= map_seg_cubic; ++k) {
            if (str_eq(sk, map_prefab_seg_kind_str(k))) {
                seg.kind = k;
                found = true;
                break;
            }
        }
        if (!found) return false;
        if (seg.kind == map_seg_bulge && !map_prefab_r_f64(in, &seg.bulge))
            return false;
        if ((seg.kind == map_seg_quad || seg.kind == map_seg_cubic) &&
            (!map_prefab_r_f64(in, &seg.c1.x) || !map_prefab_r_f64(in, &seg.c1.y)))
            return false;
        if (seg.kind == map_seg_cubic &&
            (!map_prefab_r_f64(in, &seg.c2.x) || !map_prefab_r_f64(in, &seg.c2.y)))
            return false;
        if (!reader_close(in)) return false;
        arr_push(&out->segs, seg);
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_curve(struct reader *in, struct map_curve *out)
{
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
            if (!map_prefab_r_curve_pts(in, out)) return false;
        }
        else if (str_eq(key, str_lit("segs"))) {
            if (has_segs) return false;
            has_segs = true;
            if (!map_prefab_r_curve_segs(in, out)) return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_path_style(
        struct reader *in, struct map_path_style *out)
{
    *out = map_path_style_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("asset"))) {
            if (!map_prefab_r_asset(in, &out->asset)) return false;
        }
        else if (str_eq(key, str_lit("scale"))) {
            if (!map_prefab_r_f64(in, &out->scale) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("miter-limit"))) {
            if (!map_prefab_r_f64(in, &out->miter_limit) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("flip"))) {
            if (!reader_bool(in, &out->flip) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("join"))) {
            if (!map_prefab_r_join(in, &out->join)) return false;
        }
        else if (str_eq(key, str_lit("tint"))) {
            if (!map_prefab_r_rgba(in, &out->tint)) return false;
        }
        else if (str_eq(key, str_lit("start"))) {
            if (!map_prefab_r_end_opts(in, &out->ends.start)) return false;
        }
        else if (str_eq(key, str_lit("end"))) {
            if (!map_prefab_r_end_opts(in, &out->ends.end)) return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_wall_light(
        struct reader *in, struct map_wall_style *out)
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
                if (str_eq(s, map_prefab_wall_light_str(m))) {
                    out->light.mode = m;
                    ok = true;
                    break;
                }
            }
            if (!ok) return false;
        }
        else if (str_eq(key, str_lit("tint"))) {
            if (!map_prefab_r_rgba(in, &out->light.tint)) return false;
        }
        else if (str_eq(key, str_lit("opacity"))) {
            if (!map_prefab_r_f64(in, &out->light.opacity) || !reader_close(in))
                return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_wall_style(
        struct reader *in, struct map_wall_style *out)
{
    *out = map_wall_style_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("asset"))) {
            if (!map_prefab_r_asset(in, &out->asset)) return false;
        }
        else if (str_eq(key, str_lit("scale"))) {
            if (!map_prefab_r_f64(in, &out->scale) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("miter-limit"))) {
            if (!map_prefab_r_f64(in, &out->miter_limit) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("join"))) {
            if (!map_prefab_r_join(in, &out->join)) return false;
        }
        else if (str_eq(key, str_lit("flip"))) {
            if (!reader_bool(in, &out->flip) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("tint"))) {
            if (!map_prefab_r_rgba(in, &out->tint)) return false;
        }
        else if (str_eq(key, str_lit("end-cap"))) {
            struct str ck = {0};
            while (reader_next_form(in, &ck)) {
                if (str_eq(ck, str_lit("asset"))) {
                    if (!map_prefab_r_asset(in, &out->end_cap.asset)) return false;
                }
                else if (str_eq(ck, str_lit("enabled"))) {
                    if (!reader_bool(in, &out->end_cap.enabled) || !reader_close(in))
                        return false;
                }
                else { return false; }
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("light"))) {
            if (!map_prefab_r_wall_light(in, out)) return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}


// -----------------------------------------------------------------------------
// item readers
// -----------------------------------------------------------------------------

static bool map_prefab_r_item_meta(
        struct reader *in, struct str key, struct map_bundle_item *it,
        struct strbuf *name_out)
{
    if (str_eq(key, str_lit("local-id")))
        return map_prefab_r_u32(in, &it->local_id) && reader_close(in);
    if (str_eq(key, str_lit("group")))
        return map_prefab_r_u32(in, &it->group_local_id) && reader_close(in);
    if (str_eq(key, str_lit("layer")))
        return map_prefab_r_str(in, map_name_max, &it->layer_name);
    if (str_eq(key, str_lit("name")) && name_out)
        return map_prefab_r_str(in, map_name_max, name_out);
    return false;
}

static bool map_prefab_r_object(
        struct reader *in, struct map_bundle_item *it)
{
    it->kind = map_kind_object;
    it->object = map_object_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("local-id")) || str_eq(key, str_lit("group")) ||
            str_eq(key, str_lit("layer")) || str_eq(key, str_lit("name")))
        {
            if (!map_prefab_r_item_meta(in, key, it, &it->object.name)) return false;
        }
        else if (str_eq(key, str_lit("asset"))) {
            if (!map_prefab_r_asset(in, &it->object.asset)) return false;
        }
        else if (str_eq(key, str_lit("pos"))) {
            if (!map_prefab_r_pt(in, &it->object.pos)) return false;
        }
        else if (str_eq(key, str_lit("angle"))) {
            if (!map_prefab_r_f64(in, &it->object.angle) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("scale"))) {
            if (!map_prefab_r_f64(in, &it->object.scale) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("flip"))) {
            if (!reader_bool(in, &it->object.flip.x) ||
                !reader_bool(in, &it->object.flip.y) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("tint"))) {
            if (!map_prefab_r_rgba(in, &it->object.tint)) return false;
        }
        else if (str_eq(key, str_lit("custom-color"))) {
            if (!map_prefab_r_rgba(in, &it->object.custom_color)) return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_text_sub(
        struct reader *in, struct str key, struct map_text *t)
{
    if (str_eq(key, str_lit("halo"))) {
        struct str sk = {0};
        while (reader_next_form(in, &sk)) {
            if (str_eq(sk, str_lit("enabled"))) {
                if (!reader_bool(in, &t->halo.enabled) || !reader_close(in)) return false;
            }
            else if (str_eq(sk, str_lit("color"))) {
                if (!map_prefab_r_rgba(in, &t->halo.color)) return false;
            }
            else if (str_eq(sk, str_lit("width"))) {
                if (!map_prefab_r_f64(in, &t->halo.width) || !reader_close(in)) return false;
            }
            else { return false; }
        }
        return reader_ok(in) && reader_close(in);
    }

    struct str sk = {0};
    while (reader_next_form(in, &sk)) {
        if (str_eq(sk, str_lit("enabled"))) {
            if (!reader_bool(in, &t->box.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(sk, str_lit("fill"))) {
            if (!map_prefab_r_rgba(in, &t->box.fill)) return false;
        }
        else if (str_eq(sk, str_lit("border"))) {
            if (!map_prefab_r_rgba(in, &t->box.border)) return false;
        }
        else if (str_eq(sk, str_lit("border-w"))) {
            if (!map_prefab_r_f64(in, &t->box.border_w) || !reader_close(in)) return false;
        }
        else if (str_eq(sk, str_lit("padding"))) {
            if (!map_prefab_r_f64(in, &t->box.padding) || !reader_close(in)) return false;
        }
        else if (str_eq(sk, str_lit("radius"))) {
            if (!map_prefab_r_f64(in, &t->box.radius) || !reader_close(in)) return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_text(
        struct reader *in, struct map_bundle_item *it)
{
    it->kind = map_kind_text;
    it->text = map_text_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("local-id")) || str_eq(key, str_lit("group")) ||
            str_eq(key, str_lit("layer")))
        {
            if (!map_prefab_r_item_meta(in, key, it, nullptr)) return false;
        }
        else if (str_eq(key, str_lit("body"))) {
            if (!map_prefab_r_str(in, map_text_max_bytes, &it->text.text)) return false;
        }
        else if (str_eq(key, str_lit("family"))) {
            if (!map_prefab_r_str(in, map_name_max, &it->text.font.family)) return false;
        }
        else if (str_eq(key, str_lit("style"))) {
            if (!map_prefab_r_str(in, map_name_max, &it->text.font.style)) return false;
        }
        else if (str_eq(key, str_lit("size"))) {
            if (!map_prefab_r_f64(in, &it->text.font.size) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("align"))) {
            struct str s = {0};
            if (!reader_sym(in, &s) || !reader_close(in) ||
                !map_text_align_parse(s, &it->text.font.align))
                return false;
        }
        else if (str_eq(key, str_lit("pos"))) {
            if (!map_prefab_r_pt(in, &it->text.pos)) return false;
        }
        else if (str_eq(key, str_lit("angle"))) {
            if (!map_prefab_r_f64(in, &it->text.angle) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("color"))) {
            if (!map_prefab_r_rgba(in, &it->text.color)) return false;
        }
        else if (str_eq(key, str_lit("halo")) || str_eq(key, str_lit("box"))) {
            if (!map_prefab_r_text_sub(in, key, &it->text)) return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_portal(
        struct reader *in, struct map_bundle_item *it)
{
    it->kind = map_kind_portal;
    it->portal = map_portal_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("local-id")) || str_eq(key, str_lit("group")) ||
            str_eq(key, str_lit("layer")) || str_eq(key, str_lit("name")))
        {
            if (!map_prefab_r_item_meta(in, key, it, &it->portal.name)) return false;
        }
        else if (str_eq(key, str_lit("host"))) {
            if (!map_prefab_r_u32(in, &it->host_local_id) ||
                !map_prefab_r_u32(in, &it->area_op_ix) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("asset"))) {
            if (!map_prefab_r_asset(in, &it->portal.asset)) return false;
        }
        else if (str_eq(key, str_lit("ring"))) {
            if (!map_prefab_r_u32(in, &it->portal.host.ring) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("seg"))) {
            if (!map_prefab_r_u32(in, &it->portal.host.seg.ix) ||
                !map_prefab_r_f64(in, &it->portal.host.seg.t) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("offset"))) {
            if (!map_prefab_r_f64(in, &it->portal.host.offset) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("pos"))) {
            if (!map_prefab_r_pt(in, &it->portal.pos)) return false;
        }
        else if (str_eq(key, str_lit("angle"))) {
            if (!map_prefab_r_f64(in, &it->portal.angle) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("scale"))) {
            if (!map_prefab_r_f64(in, &it->portal.scale) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("flipped"))) {
            if (!reader_bool(in, &it->portal.flipped) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("cut"))) {
            if (!reader_bool(in, &it->portal.cut.enabled) ||
                !map_prefab_r_f64(in, &it->portal.cut.scale) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("light"))) {
            struct str s = {0};
            if (!reader_sym(in, &s)) return false;
            bool ok = false;
            for (enum map_portal_light l = 0; l <= map_portal_window; ++l) {
                if (str_eq(s, map_prefab_portal_light_str(l))) {
                    it->portal.light.state = l;
                    ok = true;
                    break;
                }
            }
            if (!ok || !map_prefab_r_rgba_tok(in, &it->portal.light.tint) ||
                !map_prefab_r_f64(in, &it->portal.light.opacity) || !reader_close(in))
                return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_path_or_wall(
        struct reader *in, enum map_kind kind, struct map_bundle_item *it)
{
    it->kind = kind;
    if (kind == map_kind_path) it->path = map_path_default();
    else it->wall = map_wall_default();

    struct strbuf *nm = (kind == map_kind_path) ? &it->path.name : &it->wall.name;
    struct map_curve *cv = (kind == map_kind_path) ? &it->path.curve : &it->wall.curve;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("local-id")) || str_eq(key, str_lit("group")) ||
            str_eq(key, str_lit("layer")) || str_eq(key, str_lit("name")))
        {
            if (!map_prefab_r_item_meta(in, key, it, nm)) return false;
        }
        else if (str_eq(key, str_lit("curve"))) {
            if (!map_prefab_r_curve(in, cv)) return false;
        }
        else if (str_eq(key, str_lit("style"))) {
            bool ok = (kind == map_kind_path)
                ? map_prefab_r_path_style(in, &it->path.style)
                : map_prefab_r_wall_style(in, &it->wall.style);
            if (!ok) return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_light_sub(
        struct reader *in, struct str key, struct map_light *l)
{
    if (str_eq(key, str_lit("radius"))) {
        struct str sk = {0};
        while (reader_next_form(in, &sk)) {
            if (str_eq(sk, str_lit("outer"))) {
                if (!map_prefab_r_f32(in, &l->radius.outer) || !reader_close(in))
                    return false;
            }
            else if (str_eq(sk, str_lit("core"))) {
                if (!map_prefab_r_f32(in, &l->radius.core) || !reader_close(in))
                    return false;
            }
            else if (str_eq(sk, str_lit("source"))) {
                if (!map_prefab_r_f32(in, &l->radius.source) || !reader_close(in))
                    return false;
            }
            else { return false; }
        }
        return reader_ok(in) && reader_close(in);
    }

    struct str sk = {0};
    while (reader_next_form(in, &sk)) {
        if (str_eq(sk, str_lit("spread"))) {
            if (!map_prefab_r_f32(in, &l->cone.spread) || !reader_close(in))
                return false;
        }
        else if (str_eq(sk, str_lit("soft"))) {
            if (!map_prefab_r_f32(in, &l->cone.soft) || !reader_close(in))
                return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}

static bool map_prefab_r_light(
        struct reader *in, struct map_bundle_item *it)
{
    it->kind = map_kind_light;
    it->light = map_light_default(map_light_point);
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("local-id")) || str_eq(key, str_lit("group")) ||
            str_eq(key, str_lit("name")))
        {
            if (!map_prefab_r_item_meta(in, key, it, &it->light.name)) return false;
        }
        else if (str_eq(key, str_lit("kind"))) {
            struct str s = {0};
            if (!reader_sym(in, &s) || !reader_close(in) ||
                !map_light_kind_parse(s, &it->light.kind))
                return false;
        }
        else if (str_eq(key, str_lit("falloff"))) {
            struct str s = {0};
            if (!reader_sym(in, &s) || !reader_close(in) ||
                !map_light_falloff_parse(s, &it->light.falloff))
                return false;
        }
        else if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &it->light.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("style-bands"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in) || v > map_light_max_bands)
                return false;
            it->light.style_bands = (uint8_t) v;
        }
        else if (str_eq(key, str_lit("cookie"))) {
            if (!map_prefab_r_asset(in, &it->light.cookie)) return false;
        }
        else if (str_eq(key, str_lit("pos"))) {
            if (!map_prefab_r_pt(in, &it->light.pos)) return false;
        }
        else if (str_eq(key, str_lit("z"))) {
            if (!map_prefab_r_f32(in, &it->light.z) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("radius")) || str_eq(key, str_lit("cone"))) {
            if (!map_prefab_r_light_sub(in, key, &it->light)) return false;
        }
        else if (str_eq(key, str_lit("intensity"))) {
            if (!map_prefab_r_f32(in, &it->light.intensity) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("center"))) {
            if (!map_prefab_r_rgba(in, &it->light.color.center)) return false;
        }
        else if (str_eq(key, str_lit("edge"))) {
            if (!map_prefab_r_rgba(in, &it->light.color.edge)) return false;
        }
        else if (str_eq(key, str_lit("angle"))) {
            if (!map_prefab_r_f32(in, &it->light.angle) || !reader_close(in))
                return false;
        }
        else { return false; }
    }
    return reader_ok(in) && reader_close(in);
}
