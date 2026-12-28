/* read_entities.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// entity metadata & entity readers
// -----------------------------------------------------------------------------

static bool io_r_entity_meta(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct str key,
        enum map_kind kind, enum io_meta_flags flags,
        struct io_sexpr_r_meta *out, bool *out_matched)
{
    *out_matched = true;

    if (ctx->by_seq && str_eq(key, str_lit("id"))) {
        uint64_t seq = 0;
        if (!io_r_seq(in, &seq) || seq == 0 || !reader_close(in)) return false;
        out->id = make_map_id(kind, seq);
        return true;
    }
    if (!ctx->by_seq && str_eq(key, str_lit("local-id")))
        return io_r_u32(in, &out->local_id) && reader_close(in);

    if ((flags & io_meta_group) && str_eq(key, str_lit("group"))) {
        if (!ctx->by_seq)
            return io_r_u32(in, &out->group.local_id) && reader_close(in);
        uint64_t seq = 0;
        if (!io_r_seq(in, &seq) || !reader_close(in)) return false;
        out->group.id = seq ? make_map_id(map_kind_group, seq) : map_id_nil;
        return true;
    }

    if ((flags & io_meta_layer) && str_eq(key, str_lit("layer"))) {
        if (!ctx->by_seq)
            return io_r_str(in, map_name_max, &out->layer.name);
        uint64_t seq = 0;
        if (!io_r_seq(in, &seq) || seq == 0 || !reader_close(in)) return false;
        out->layer.id = make_map_id(map_kind_layer, seq);
        return true;
    }

    if ((flags & io_meta_name) && str_eq(key, str_lit("name")))
        return io_r_str(in, map_name_max, &out->name);

    *out_matched = false;
    return true;
}

static bool io_r_object(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_object *out, struct io_sexpr_r_meta *out_meta)
{
    *out = map_object_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool matched = false;
        if (!io_r_entity_meta(
                ctx, in, key, map_kind_object,
                io_meta_layer | io_meta_name | io_meta_group, out_meta, &matched))
            return false;
        if (matched) continue;

        if (str_eq(key, str_lit("asset"))) {
            if (!io_r_asset(in, &out->asset)) return false;
        }
        else if (str_eq(key, str_lit("pos"))) {
            if (!io_r_pt(in, &out->pos)) return false;
        }
        else if (str_eq(key, str_lit("angle"))) {
            if (!io_r_f64(in, &out->angle) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("scale"))) {
            if (!io_r_f64(in, &out->scale) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("flip"))) {
            if (!reader_bool(in, &out->flip.x) ||
                !reader_bool(in, &out->flip.y) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("tint"))) {
            if (!io_r_rgba(in, &out->tint)) return false;
        }
        else if (str_eq(key, str_lit("custom-color"))) {
            if (!io_r_rgba(in, &out->custom_color)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->id = out_meta->id;
    out->layer_id = out_meta->layer.id;
    out->group_id = out_meta->group.id;
    out->name = out_meta->name;
    out_meta->name = (struct strbuf) {0};
    return true;
}

static bool io_r_text_halo(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_text *t)
{
    map_text_reset_halo(t, true);
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &t->halo.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("color"))) {
            if (!io_r_rgba(in, &t->halo.color)) return false;
        }
        else if (str_eq(key, str_lit("width"))) {
            if (!io_r_f64(in, &t->halo.width) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_text_box(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_text *t)
{
    map_text_reset_box(t, true);
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &t->box.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("fill"))) {
            if (!io_r_rgba(in, &t->box.fill)) return false;
        }
        else if (str_eq(key, str_lit("border"))) {
            if (!io_r_rgba(in, &t->box.border)) return false;
        }
        else if (str_eq(key, str_lit("border-w"))) {
            if (!io_r_f64(in, &t->box.border_w) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("padding"))) {
            if (!io_r_f64(in, &t->box.padding) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("radius"))) {
            if (!io_r_f64(in, &t->box.radius) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_text(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_text *out, struct io_sexpr_r_meta *out_meta)
{
    *out = map_text_default();
    out->halo.enabled = false;
    out->box.enabled = false;
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool matched = false;
        if (!io_r_entity_meta(
                ctx, in, key, map_kind_text,
                io_meta_layer | io_meta_group, out_meta, &matched))
            return false;
        if (matched) continue;

        if (str_eq(key, str_lit("body"))) {
            if (!io_r_str(in, map_text_max_bytes, &out->text)) return false;
        }
        else if (str_eq(key, str_lit("family"))) {
            if (!io_r_str(in, map_name_max, &out->font.family)) return false;
        }
        else if (str_eq(key, str_lit("style"))) {
            if (!io_r_str(in, map_name_max, &out->font.style)) return false;
        }
        else if (str_eq(key, str_lit("size"))) {
            if (!io_r_f64(in, &out->font.size) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("align"))) {
            struct str s = {0};
            if (!reader_sym(in, &s) || !reader_close(in) ||
                !map_text_align_parse(s, &out->font.align))
                return false;
        }
        else if (str_eq(key, str_lit("pos"))) {
            if (!io_r_pt(in, &out->pos)) return false;
        }
        else if (str_eq(key, str_lit("angle"))) {
            if (!io_r_f64(in, &out->angle) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("color"))) {
            if (!io_r_rgba(in, &out->color)) return false;
        }
        else if (str_eq(key, str_lit("halo"))) {
            if (!io_r_text_halo(ctx, in, out)) return false;
        }
        else if (str_eq(key, str_lit("box"))) {
            if (!io_r_text_box(ctx, in, out)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->id = out_meta->id;
    out->layer_id = out_meta->layer.id;
    out->group_id = out_meta->group.id;
    return true;
}

static bool io_r_portal_host(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_portal *ptl, struct io_sexpr_r_meta *meta)
{
    if (!ctx->by_seq) {
        return io_r_u32(in, &meta->host.local_id) &&
               io_r_u32(in, &meta->host.area_op_ix) &&
               reader_close(in);
    }

    struct str kind = {0};
    if (!reader_sym(in, &kind)) return false;
    if (str_eq(kind, str_lit("none"))) {
        ptl->host.id = map_id_nil;
        meta->host.is_area_op = false;
        return reader_close(in);
    }
    if (str_eq(kind, str_lit("wall"))) {
        uint64_t seq = 0;
        if (!io_r_seq(in, &seq) || seq == 0 || !reader_close(in)) return false;
        ptl->host.id = make_map_id(map_kind_wall, seq);
        meta->host.is_area_op = false;
        return true;
    }
    if (str_eq(kind, str_lit("area-op"))) {
        uint64_t area_seq = 0;
        uint32_t op_ix = 0;
        if (!io_r_seq(in, &area_seq) || area_seq == 0 ||
            !io_r_u32(in, &op_ix) || !reader_close(in))
            return false;
        ptl->host.id = map_id_nil;
        meta->host.is_area_op = true;
        meta->host.area_seq = area_seq;
        meta->host.area_op_ix = op_ix;
        return true;
    }
    return false;
}

static bool io_r_portal_field(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct str key,
        struct map_portal *out, struct io_sexpr_r_meta *out_meta)
{
    if (str_eq(key, str_lit("host")))
        return io_r_portal_host(ctx, in, out, out_meta);
    if (str_eq(key, str_lit("asset")))
        return io_r_asset(in, &out->asset);
    if (str_eq(key, str_lit("ring")))
        return io_r_u32(in, &out->host.ring) && reader_close(in);
    if (str_eq(key, str_lit("seg")))
        return io_r_u32(in, &out->host.seg.ix) &&
               io_r_f64(in, &out->host.seg.t) && reader_close(in);
    if (str_eq(key, str_lit("offset")))
        return io_r_f64(in, &out->host.offset) && reader_close(in);
    if (str_eq(key, str_lit("pos")))
        return io_r_pt(in, &out->pos);
    if (str_eq(key, str_lit("angle")))
        return io_r_f64(in, &out->angle) && reader_close(in);
    if (str_eq(key, str_lit("scale")))
        return io_r_f64(in, &out->scale) && reader_close(in);
    if (str_eq(key, str_lit("flipped")))
        return reader_bool(in, &out->flipped) && reader_close(in);
    if (str_eq(key, str_lit("cut"))) {
        if (reader_peek(in) == token_symbol) {
            return reader_bool(in, &out->cut.enabled) &&
                   io_r_f64(in, &out->cut.scale) && reader_close(in);
        }
        out->cut.enabled = true;
        return io_r_f64(in, &out->cut.scale) && reader_close(in);
    }
    if (str_eq(key, str_lit("light"))) {
        out->light = map_portal_default().light;
        struct str s = {0};
        if (!reader_sym(in, &s)) return false;
        bool ok = false;
        for (enum map_portal_light l = 0; l <= map_portal_window; ++l) {
            if (str_eq(s, io_portal_light_str(l))) {
                out->light.state = l;
                ok = true;
                break;
            }
        }
        if (!ok) return false;
        if (reader_more(in)) {
            return reader_rgba_compat(in, &out->light.tint) &&
                   io_r_f64(in, &out->light.opacity) && reader_close(in);
        }
        return reader_close(in);
    }
    return io_r_skip_unknown(ctx, in, key);
}

static bool io_r_portal(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_portal *out, struct io_sexpr_r_meta *out_meta)
{
    *out = map_portal_default();
    out->cut.enabled = false;
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool matched = false;
        if (!io_r_entity_meta(
                ctx, in, key, map_kind_portal,
                io_meta_layer | io_meta_name | io_meta_group, out_meta, &matched))
            return false;
        if (matched) continue;
        if (!io_r_portal_field(ctx, in, key, out, out_meta)) return false;
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->id = out_meta->id;
    out->layer_id = out_meta->layer.id;
    out->group_id = out_meta->group.id;
    out->name = out_meta->name;
    out_meta->name = (struct strbuf) {0};
    return true;
}

static bool io_r_path(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_path *out, struct io_sexpr_r_meta *out_meta)
{
    *out = map_path_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool matched = false;
        if (!io_r_entity_meta(
                ctx, in, key, map_kind_path,
                io_meta_layer | io_meta_name | io_meta_group, out_meta, &matched))
            return false;
        if (matched) continue;

        if (str_eq(key, str_lit("curve"))) {
            if (!io_r_curve(ctx, in, &out->curve)) return false;
        }
        else if (str_eq(key, str_lit("style"))) {
            if (!io_r_path_style(ctx, in, &out->style)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->id = out_meta->id;
    out->layer_id = out_meta->layer.id;
    out->group_id = out_meta->group.id;
    out->name = out_meta->name;
    out_meta->name = (struct strbuf) {0};
    return true;
}

static bool io_r_wall(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_wall *out, struct io_sexpr_r_meta *out_meta)
{
    *out = map_wall_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool matched = false;
        if (!io_r_entity_meta(
                ctx, in, key, map_kind_wall,
                io_meta_layer | io_meta_name | io_meta_group, out_meta, &matched))
            return false;
        if (matched) continue;

        if (str_eq(key, str_lit("curve"))) {
            if (!io_r_curve(ctx, in, &out->curve)) return false;
        }
        else if (str_eq(key, str_lit("style"))) {
            if (!io_r_wall_style(ctx, in, &out->style)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->id = out_meta->id;
    out->layer_id = out_meta->layer.id;
    out->group_id = out_meta->group.id;
    out->name = out_meta->name;
    out_meta->name = (struct strbuf) {0};
    return true;
}

static bool io_r_light_sub(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct str key, struct map_light *l)
{
    if (str_eq(key, str_lit("radius"))) {
        struct str sk = {0};
        while (reader_next_form(in, &sk)) {
            if (str_eq(sk, str_lit("outer"))) {
                if (!io_r_f32(in, &l->radius.outer) || !reader_close(in)) return false;
            }
            else if (str_eq(sk, str_lit("core"))) {
                if (!io_r_f32(in, &l->radius.core) || !reader_close(in)) return false;
            }
            else if (str_eq(sk, str_lit("source"))) {
                if (!io_r_f32(in, &l->radius.source) || !reader_close(in)) return false;
            }
            else if (!io_r_skip_unknown(ctx, in, sk)) {
                return false;
            }
        }
        return reader_ok(in) && reader_close(in);
    }

    struct str sk = {0};
    while (reader_next_form(in, &sk)) {
        if (str_eq(sk, str_lit("spread"))) {
            if (!io_r_f32(in, &l->cone.spread) || !reader_close(in)) return false;
        }
        else if (str_eq(sk, str_lit("soft"))) {
            if (!io_r_f32(in, &l->cone.soft) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, sk)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_light_field(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct str key, struct map_light *out)
{
    if (str_eq(key, str_lit("kind"))) {
        struct str s = {0};
        return reader_sym(in, &s) && reader_close(in) &&
               map_light_kind_parse(s, &out->kind);
    }
    if (str_eq(key, str_lit("falloff"))) {
        struct str s = {0};
        return reader_sym(in, &s) && reader_close(in) &&
               map_light_falloff_parse(s, &out->falloff);
    }
    if (str_eq(key, str_lit("enabled")))
        return reader_bool(in, &out->enabled) && reader_close(in);
    if (str_eq(key, str_lit("style-bands"))) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || !reader_close(in) || v > map_light_max_bands)
            return false;
        out->style_bands = (uint8_t) v;
        return true;
    }
    if (str_eq(key, str_lit("cookie"))) return io_r_asset(in, &out->cookie);
    if (str_eq(key, str_lit("pos"))) return io_r_pt(in, &out->pos);
    if (str_eq(key, str_lit("z"))) return io_r_f32(in, &out->z) && reader_close(in);
    if (str_eq(key, str_lit("radius")) || str_eq(key, str_lit("cone")))
        return io_r_light_sub(ctx, in, key, out);
    if (str_eq(key, str_lit("intensity")))
        return io_r_f32(in, &out->intensity) && reader_close(in);
    if (str_eq(key, str_lit("center"))) return io_r_rgba(in, &out->color.center);
    if (str_eq(key, str_lit("edge"))) return io_r_rgba(in, &out->color.edge);
    if (str_eq(key, str_lit("angle"))) return io_r_f32(in, &out->angle) && reader_close(in);
    return io_r_skip_unknown(ctx, in, key);
}

static bool io_r_light(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_light *out, struct io_sexpr_r_meta *out_meta)
{
    *out = map_light_default(map_light_point);
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool matched = false;
        if (!io_r_entity_meta(
                ctx, in, key, map_kind_light,
                io_meta_name | io_meta_group, out_meta, &matched))
            return false;
        if (matched) continue;
        if (!io_r_light_field(ctx, in, key, out)) return false;
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->id = out_meta->id;
    out->group_id = out_meta->group.id;
    out->name = out_meta->name;
    out_meta->name = (struct strbuf) {0};
    return true;
}

static bool io_r_group(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_group *out, struct io_sexpr_r_meta *out_meta)
{
    *out = map_group_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool matched = false;
        if (!io_r_entity_meta(
                ctx, in, key, map_kind_group,
                io_meta_name | io_meta_group, out_meta, &matched))
            return false;
        if (matched) continue;

        if (ctx->by_seq && str_eq(key, str_lit("members"))) {
            arr_clear(&out->members);
            struct str mk = {0};
            while (reader_next_form(in, &mk)) {
                enum map_kind k = map_kind_parse(mk);
                uint64_t seq = 0;
                if (!map_kind_groupable(k) || !io_r_seq(in, &seq) || seq == 0 ||
                    !reader_close(in))
                    return false;
                arr_push(&out->members, make_map_id(k, seq));
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->id = out_meta->id;
    out->group_id = out_meta->group.id;
    out->name = out_meta->name;
    out_meta->name = (struct strbuf) {0};
    return true;
}
