/* read_area.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// area & area_op readers
// -----------------------------------------------------------------------------

static bool io_r_scatter_op(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct str key, struct map_area_scatter_op *sc)
{
    if (str_eq(key, str_lit("palette"))) {
        struct str ek = {0};
        while (reader_next_form(in, &ek)) {
            if (!str_eq(ek, str_lit("entry"))) return false;
            locus_cleanup(map_asset_ref_free) struct map_asset_ref asset = {0};
            double weight = 0.0;
            struct str fk = {0};
            while (reader_next_form(in, &fk)) {
                if (str_eq(fk, str_lit("asset"))) {
                    if (!io_r_asset(in, &asset)) return false;
                }
                else if (str_eq(fk, str_lit("weight"))) {
                    if (!io_r_f64(in, &weight) || !reader_close(in)) return false;
                }
                else if (!io_r_skip_unknown(ctx, in, fk)) {
                    return false;
                }
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
            struct map_scatter_entry e = { .weight = weight };
            map_asset_ref_copy(&e.asset, &asset);
            arr_push(&sc->palette, e);
        }
        return reader_ok(in) && reader_close(in);
    }
    if (str_eq(key, str_lit("seed")))
        return reader_u64(in, &sc->seed) && reader_close(in);
    if (str_eq(key, str_lit("density")))
        return io_r_f64(in, &sc->density) && reader_close(in);
    if (str_eq(key, str_lit("spread")))
        return io_r_f64(in, &sc->spread) && reader_close(in);
    if (str_eq(key, str_lit("scale"))) {
        struct pt p = {0};
        if (!io_r_pt(in, &p)) return false;
        sc->scale.min = p.x;
        sc->scale.max = p.y;
        return true;
    }
    if (str_eq(key, str_lit("rot"))) {
        struct pt p = {0};
        if (!io_r_pt(in, &p)) return false;
        sc->rot.min = p.x;
        sc->rot.max = p.y;
        return true;
    }
    if (str_eq(key, str_lit("flip")))
        return reader_bool(in, &sc->flip.h) && reader_bool(in, &sc->flip.v) &&
               reader_close(in);
    if (str_eq(key, str_lit("contain")))
        return reader_bool(in, &sc->contain) && reader_close(in);
    if (str_eq(key, str_lit("tint")))
        return io_r_rgba(in, &sc->tint);
    if (str_eq(key, str_lit("custom-color")))
        return io_r_rgba(in, &sc->custom_color);
    if (str_eq(key, str_lit("margin")))
        return io_r_f64(in, &sc->margin) && reader_close(in);
    return io_r_skip_unknown(ctx, in, key);
}

static bool io_r_floor_op(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct str key, struct map_area_floor_op *fl)
{
    if (str_eq(key, str_lit("asset"))) return io_r_asset(in, &fl->asset);
    if (str_eq(key, str_lit("scale")))
        return io_r_f64(in, &fl->scale) && reader_close(in);
    if (str_eq(key, str_lit("rotation")))
        return io_r_f64(in, &fl->rotation) && reader_close(in);
    if (str_eq(key, str_lit("tint"))) return io_r_rgba(in, &fl->tint);
    if (!str_eq(key, str_lit("border"))) return io_r_skip_unknown(ctx, in, key);

    fl->border.enabled = true;
    struct str bk = {0};
    while (reader_next_form(in, &bk)) {
        if (str_eq(bk, str_lit("asset"))) {
            if (!io_r_asset(in, &fl->border.asset)) return false;
        }
        else if (str_eq(bk, str_lit("enabled"))) {
            if (!reader_bool(in, &fl->border.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(bk, str_lit("flip"))) {
            if (!reader_bool(in, &fl->border.flip) || !reader_close(in)) return false;
        }
        else if (str_eq(bk, str_lit("scale"))) {
            if (!io_r_f64(in, &fl->border.scale) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, bk)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_area_op_kind(
        struct reader *in, struct map_area_op *op, bool *has_kind)
{
    if (*has_kind) return false;
    struct str sk = {0};
    if (!reader_sym(in, &sk) || !reader_close(in)) return false;
    for (enum map_area_op_kind k = 0; k < map_area_op_len; ++k) {
        if (str_eq(sk, io_area_op_kind_str(k))) {
            *op = map_area_op_default(k);
            *has_kind = true;
            return true;
        }
    }
    return false;
}

static bool io_r_area_op_target(
        struct reader *in, struct map_area_op *op, bool *has_target)
{
    if (*has_target) return false;
    *has_target = true;
    struct str tm = {0};
    if (!reader_sym(in, &tm)) return false;
    if (str_eq(tm, str_lit("all"))) op->target.mode = map_area_target_all;
    else if (str_eq(tm, str_lit("pick"))) op->target.mode = map_area_target_pick;
    else return false;
    while (reader_more(in)) {
        uint32_t rid = 0;
        if (!io_r_u32(in, &rid)) return false;
        arr_push(&op->target.ring_ids, rid);
    }
    return reader_close(in);
}

static bool io_r_area_op_form(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_area *area, strbuf_arr *op_layers)
{
    locus_cleanup(map_area_op_free) struct map_area_op op = {0};
    locus_cleanup(strbuf_free) struct strbuf layer_nm = {0};
    map_id op_id = map_id_nil;
    bool has_kind = false, has_target = false;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (ctx->by_seq && str_eq(key, str_lit("id"))) {
            uint64_t seq = 0;
            if (!io_r_seq(in, &seq) || seq == 0 || !reader_close(in)) return false;
            op_id = make_map_id(map_kind_area_op, seq);
        }
        else if (str_eq(key, str_lit("kind"))) {
            if (!io_r_area_op_kind(in, &op, &has_kind)) return false;
        }
        else if (!has_kind) { return false; }
        else if (str_eq(key, str_lit("layer"))) {
            if (ctx->by_seq) {
                uint64_t seq = 0;
                if (!io_r_seq(in, &seq) || seq == 0 || !reader_close(in)) return false;
                op.layer_id = make_map_id(map_kind_layer, seq);
            }
            else if (!io_r_str(in, map_name_max, &layer_nm)) {
                return false;
            }
        }
        else if (str_eq(key, str_lit("name"))) {
            if (!io_r_str(in, map_name_max, &op.name)) return false;
        }
        else if (str_eq(key, str_lit("target"))) {
            if (!io_r_area_op_target(in, &op, &has_target)) return false;
        }
        else if (op.kind == map_area_op_floor) {
            if (!io_r_floor_op(ctx, in, key, &op.floor)) return false;
        }
        else if (op.kind == map_area_op_wall && str_eq(key, str_lit("style"))) {
            if (!io_r_wall_style(ctx, in, &op.wall)) return false;
        }
        else if (op.kind == map_area_op_path && str_eq(key, str_lit("style"))) {
            if (!io_r_path_style(ctx, in, &op.path)) return false;
        }
        else if (op.kind == map_area_op_scatter) {
            if (!io_r_scatter_op(ctx, in, key, &op.scatter)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    if (!has_kind || !reader_ok(in) || !reader_close(in)) return false;
    op.id = op_id;
    arr_push(&area->ops, op);
    op = (struct map_area_op) {0};
    if (op_layers) {
        arr_push(op_layers, layer_nm);
        layer_nm = (struct strbuf) {0};
    }
    return true;
}

static bool io_r_area_rings(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_area *area)
{
    struct str rk = {0};
    while (reader_next_form(in, &rk)) {
        if (!str_eq(rk, str_lit("ring"))) return false;
        locus_cleanup(map_curve_free) struct map_curve cv = {0};
        uint32_t rid = 0;
        struct str fk = {0};
        while (reader_next_form(in, &fk)) {
            if (str_eq(fk, str_lit("id"))) {
                if (!io_r_u32(in, &rid) || !reader_close(in)) return false;
            }
            else if (str_eq(fk, str_lit("curve"))) {
                if (!io_r_curve(ctx, in, &cv)) return false;
            }
            else if (!io_r_skip_unknown(ctx, in, fk)) {
                return false;
            }
        }
        if (!reader_ok(in) || !reader_close(in)) return false;
        arr_push(&area->rings, ((struct map_area_ring) { .id = rid, .curve = cv }));
        cv = (struct map_curve) {0};
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_area(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_area *out, struct io_sexpr_r_meta *out_meta)
{
    *out = map_area_default();
    strbuf_arr *op_layers = ctx->by_seq ? nullptr : &out_meta->op_layer_names;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        bool matched = false;
        if (!io_r_entity_meta(
                ctx, in, key, map_kind_area, io_meta_name, out_meta, &matched))
            return false;
        if (matched) continue;

        if (str_eq(key, str_lit("next-ring-id"))) {
            if (!io_r_u32(in, &out->next_ring_id) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("roofed"))) {
            if (!reader_bool(in, &out->roofed) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("origin"))) {
            if (!io_r_pt(in, &out->origin)) return false;
        }
        else if (str_eq(key, str_lit("rings"))) {
            if (!io_r_area_rings(ctx, in, out)) return false;
        }
        else if (str_eq(key, str_lit("ops"))) {
            struct str ok_key = {0};
            while (reader_next_form(in, &ok_key)) {
                if (!str_eq(ok_key, str_lit("op"))) return false;
                if (!io_r_area_op_form(ctx, in, out, op_layers)) return false;
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    out->id = out_meta->id;
    out->name = out_meta->name;
    out_meta->name = (struct strbuf) {0};
    return true;
}


// -----------------------------------------------------------------------------
// light_env readers (matching src/map/light_preset.c)
// -----------------------------------------------------------------------------

static bool io_r_light_amb(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_light_amb *out)
{
    out->enabled = true;
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &out->enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("color"))) {
            if (!io_r_rgba(in, &out->color)) return false;
        }
        else if (str_eq(key, str_lit("intensity"))) {
            if (!io_r_f32(in, &out->intensity) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_light_sun(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_light_env *env)
{
    env->sun.enabled = true;
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &env->sun.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("color"))) {
            if (!io_r_rgba(in, &env->sun.color)) return false;
        }
        else if (str_eq(key, str_lit("intensity"))) {
            if (!io_r_f32(in, &env->sun.intensity) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("indoor"))) {
            if (!io_r_f32(in, &env->sun.indoor) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("azimuth"))) {
            if (!io_r_f32(in, &env->sun.azimuth) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("elevation"))) {
            if (!io_r_f32(in, &env->sun.elevation) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("softness"))) {
            if (!io_r_f32(in, &env->sun.softness) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_light_shadows(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_light_env *env)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("hard-walls"))) {
            if (!reader_bool(in, &env->shadows.hard_walls) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("obj-shadows"))) {
            if (!reader_bool(in, &env->shadows.obj_shadows) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("smooth-obj-edges"))) {
            if (!reader_bool(in, &env->shadows.smooth_obj_edges) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("soft-obj-shadows"))) {
            if (!reader_bool(in, &env->shadows.soft_obj_shadows) || !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("denoise-shadows"))) {
            if (!reader_bool(in, &env->shadows.denoise_shadows) || !reader_close(in))
                return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_light_ao(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_light_env *env)
{
    env->ao.enabled = true;
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("enabled"))) {
            if (!reader_bool(in, &env->ao.enabled) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("radius"))) {
            if (!io_r_f32(in, &env->ao.radius) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("strength"))) {
            if (!io_r_f32(in, &env->ao.strength) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_light_grade(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_light_env *env)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("exposure"))) {
            if (!io_r_f32(in, &env->grade.exposure) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("knee"))) {
            if (!io_r_f32(in, &env->grade.knee) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("shadow-desat"))) {
            if (!io_r_f32(in, &env->grade.shadow_desat) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("shadow-floor"))) {
            if (!io_r_f32(in, &env->grade.shadow_floor) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("bands"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in) || v > UINT8_MAX) return false;
            env->grade.bands = (uint8_t) v;
        }
        else if (str_eq(key, str_lit("band-soft"))) {
            if (!io_r_f32(in, &env->grade.band_soft) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("band-scope"))) {
            struct str s = {0};
            if (!reader_sym(in, &s) || !reader_close(in) ||
                !map_light_band_scope_parse(s, &env->grade.scope))
                return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_r_light_env(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_light_env *out)
{
    *out = map_light_env_default();
    out->ambient.out.enabled = false;
    out->ambient.in.enabled = false;
    out->sun.enabled = false;
    out->ao.enabled = false;
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("ambient"))) {
            struct str ak = {0};
            while (reader_next_form(in, &ak)) {
                if (str_eq(ak, str_lit("out"))) {
                    if (!io_r_light_amb(ctx, in, &out->ambient.out)) return false;
                }
                else if (str_eq(ak, str_lit("in"))) {
                    if (!io_r_light_amb(ctx, in, &out->ambient.in)) return false;
                }
                else if (!io_r_skip_unknown(ctx, in, ak)) {
                    return false;
                }
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("sun"))) {
            if (!io_r_light_sun(ctx, in, out)) return false;
        }
        else if (str_eq(key, str_lit("shadows"))) {
            if (!io_r_light_shadows(ctx, in, out)) return false;
        }
        else if (str_eq(key, str_lit("ao"))) {
            if (!io_r_light_ao(ctx, in, out)) return false;
        }
        else if (str_eq(key, str_lit("grade"))) {
            if (!io_r_light_grade(ctx, in, out)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in) && map_light_env_valid(out);
}
