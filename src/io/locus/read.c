/* read.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// pending fixup structures & reader helpers
// -----------------------------------------------------------------------------

struct io_locus_item_ref
{
    bool is_area_op;
    locus_pad(7);
    map_id id;
    uint64_t area_seq;
    uint32_t op_ix;
    locus_pad(4);
};

struct io_locus_layer_pending
{
    bool has_items;
    arr(struct io_locus_item_ref) items;
};

struct io_locus_ptl_host_pending
{
    size_t ptl_ix;
    uint64_t area_seq;
    uint32_t op_ix;
    locus_pad(4);
};

struct io_locus_lvl_pending
{
    arr(struct io_locus_layer_pending) layers;
    arr(struct io_locus_ptl_host_pending) ptl_hosts;
};

typedef arr(struct io_locus_lvl_pending) io_locus_lvl_pending_arr;

static void io_locus_lvl_pending_free(struct io_locus_lvl_pending *lp)
{
    if (!lp) return;
    for (size_t j = 0; j < lp->layers.len; ++j)
        arr_free(&lp->layers.v[j].items);
    arr_free(&lp->layers);
    arr_free(&lp->ptl_hosts);
}

static void io_locus_pending_free(io_locus_lvl_pending_arr *arr)
{
    for (size_t i = 0; i < arr->len; ++i)
        io_locus_lvl_pending_free(&arr->v[i]);
    arr_free(arr);
}

static void io_locus_tok_err(void *ctx, const struct tokenizer *tok, const char *msg)
{
    struct io_report *rep = ctx;
    if (!rep || !strbuf_empty(&rep->err)) return;
    io_report_errf(rep, "%s:%zu:%zu: %s",
            tok->name ? tok->name : "<locus>", tok->row + 1, tok->col + 1, msg);
}

static bool io_locus_r_shadow_h(struct reader *in, double *out_h)
{
    if (reader_peek(in) == token_symbol) {
        struct str sym = {0};
        if (!reader_sym(in, &sym) || !reader_close(in)) return false;
        if (!str_eq_ci(sym, str_lit("inf"))) return false;
        *out_h = INFINITY;
        return true;
    }

    double val = 0.0;
    if (!reader_f64(in, &val) || !reader_close(in)) return false;
    if (isnan(val) || val < 0.0) return false;
    *out_h = (val == 0.0) ? 0.0 : val;
    return true;
}

static bool io_locus_r_snap(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_grid *g)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("div"))) {
            uint64_t d = 0;
            if (!reader_u64(in, &d) || !reader_close(in)) return false;
            if (d != map_snap_full && d != map_snap_half && d != map_snap_quarter)
                return false;
            g->snap.div = (enum map_snap_div) d;
        }
        else if (str_eq(key, str_lit("hex"))) {
            uint64_t h = 0;
            if (!reader_u64(in, &h) || !reader_close(in) || (h & ~map_hex_snap_all))
                return false;
            g->snap.hex = (enum map_hex_snap) h;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_locus_r_grid_enum(struct reader *in, struct str key, struct map_grid *g)
{
    struct str s = {0};
    if (!reader_sym(in, &s) || !reader_close(in)) return false;

    if (str_eq(key, str_lit("kind"))) {
        for (enum map_grid_kind k = 0; k < map_grid_kind_len; ++k) {
            if (str_eq_ci(s, map_grid_kind_str(k))) { g->kind = k; return true; }
        }
        return false;
    }
    if (str_eq(key, str_lit("line"))) {
        for (enum map_grid_line l = 0; l < map_grid_line_len; ++l) {
            if (str_eq_ci(s, map_grid_line_str(l))) { g->line = l; return true; }
        }
        return false;
    }
    for (enum map_unit u = 0; u < map_unit_len; ++u) {
        if (str_eq_ci(s, map_unit_str(u))) { g->unit = u; return true; }
    }
    return false;
}

static bool io_locus_r_grid(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_grid *out)
{
    *out = map_grid_default();
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("kind")) || str_eq(key, str_lit("line")) ||
            str_eq(key, str_lit("unit")))
        {
            if (!io_locus_r_grid_enum(in, key, out)) return false;
        }
        else if (str_eq(key, str_lit("snap"))) {
            if (!io_locus_r_snap(ctx, in, out)) return false;
        }
        else if (str_eq(key, str_lit("visible"))) {
            if (!reader_bool(in, &out->visible) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("w"))) {
            if (!io_r_u32(in, &out->w) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("h"))) {
            if (!io_r_u32(in, &out->h) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("ppi"))) {
            if (!io_r_u32(in, &out->ppi) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("cell-in"))) {
            if (!io_r_f64(in, &out->cell.in) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("cell-scale"))) {
            if (!io_r_f64(in, &out->cell.scale) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("color"))) {
            if (!io_r_rgba(in, &out->color)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in) && map_grid_valid(out);
}

static bool io_locus_r_palette(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_palette *out)
{
    map_palette_free(out);
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("name"))) {
            if (!io_r_str(in, map_name_max, &out->name)) return false;
        }
        else if (str_eq(key, str_lit("colors"))) {
            arr_clear(&out->colors);
            while (reader_more(in)) {
                struct rgba c = {0};
                if (!reader_rgba_compat(in, &c)) return false;
                if (out->colors.len >= map_palette_max_colors) return false;
                arr_push(&out->colors, c);
            }
            if (!reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in) && map_palette_valid(out, false);
}


// -----------------------------------------------------------------------------
// layer & embedded-assets readers
// -----------------------------------------------------------------------------

static bool io_locus_r_layer_items(
        struct reader *in, struct io_locus_layer_pending *pend)
{
    arr_clear(&pend->items);
    pend->has_items = true;
    struct str ik = {0};
    while (reader_next_form(in, &ik)) {
        if (str_eq(ik, str_lit("area-op")) || str_eq(ik, str_lit("area_op"))) {
            uint64_t aseq = 0;
            uint32_t op_ix = 0;
            if (!io_r_seq(in, &aseq) || aseq == 0 ||
                !io_r_u32(in, &op_ix) || !reader_close(in))
                return false;
            arr_push(&pend->items, ((struct io_locus_item_ref) {
                .is_area_op = true,
                .area_seq = aseq,
                .op_ix = op_ix,
            }));
            continue;
        }

        enum map_kind k = map_kind_parse(ik);
        uint64_t seq = 0;
        if ((k != map_kind_brush && k != map_kind_path && k != map_kind_wall &&
             k != map_kind_portal && k != map_kind_object && k != map_kind_text) ||
            !io_r_seq(in, &seq) || seq == 0 || !reader_close(in))
            return false;
        arr_push(&pend->items, ((struct io_locus_item_ref) {
            .id = make_map_id(k, seq),
        }));
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_locus_r_layer(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_layer *out, struct io_locus_layer_pending *out_pend)
{
    *out = (struct map_layer) { .visible = true, .printable = true };
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("id"))) {
            uint64_t seq = 0;
            if (!io_r_seq(in, &seq) || seq == 0 || !reader_close(in)) return false;
            out->id = make_map_id(map_kind_layer, seq);
        }
        else if (str_eq(key, str_lit("name"))) {
            if (!io_r_str(in, map_name_max, &out->name)) return false;
        }
        else if (str_eq(key, str_lit("shadow-h"))) {
            if (!io_locus_r_shadow_h(in, &out->shadow_h)) return false;
        }
        else if (str_eq(key, str_lit("slot"))) {
            uint64_t slot = 0;
            if (!reader_u64(in, &slot) || !reader_close(in) || slot > map_layer_slots)
                return false;
            out->slot = (uint8_t) slot;
        }
        else if (str_eq(key, str_lit("visible"))) {
            if (!reader_bool(in, &out->visible) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("locked"))) {
            if (!reader_bool(in, &out->locked) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("printable"))) {
            if (!reader_bool(in, &out->printable) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("items"))) {
            if (!io_locus_r_layer_items(in, out_pend)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool io_locus_parse_embed_kind(
        struct reader *in, enum io_embed_kind *out)
{
    if (reader_peek(in) == token_number) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || !reader_close(in) || v >= io_embed_kind_len)
            return false;
        *out = (enum io_embed_kind) v;
        return true;
    }
    struct str s = {0};
    if (!reader_sym(in, &s) || !reader_close(in)) return false;
    for (enum io_embed_kind k = 0; k < io_embed_kind_len; ++k) {
        if (str_eq_ci(s, io_embed_kind_str(k))) { *out = k; return true; }
    }
    return false;
}

static bool io_locus_parse_embed_link_kind(
        struct reader *in, enum io_embed_link_kind *out)
{
    if (reader_peek(in) == token_number) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || v >= io_embed_link_len) return false;
        *out = (enum io_embed_link_kind) v;
        return true;
    }
    struct str s = {0};
    if (!reader_sym(in, &s)) return false;
    if (str_eq_ci(s, str_lit("wall_end"))) { *out = io_embed_link_wall_end; return true; }
    for (enum io_embed_link_kind k = 0; k < io_embed_link_len; ++k) {
        if (str_eq_ci(s, io_embed_link_str(k))) { *out = k; return true; }
    }
    return false;
}

static bool io_locus_r_embed_asset(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct io_embed_asset *ea)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("uri"))) {
            if (!reader_path_compat(in, &ea->uri) || !reader_close(in) ||
                strbuf_empty(&ea->uri) || str_has_char(strbuf_str(&ea->uri), '\0'))
                return false;
        }
        else if (str_eq(key, str_lit("kind"))) {
            if (!io_locus_parse_embed_kind(in, &ea->kind)) return false;
        }
        else if (str_eq(key, str_lit("flags"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in) || v > UINT8_MAX) return false;
            ea->flags = (enum io_embed_flags) v;
        }
        else if (str_eq(key, str_lit("w"))) {
            if (!io_r_u32(in, &ea->w) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("h"))) {
            if (!io_r_u32(in, &ea->h) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("color-override"))) {
            if (!reader_bool(in, &ea->color_override.enabled) ||
                !io_r_f32(in, &ea->color_override.min_redness) ||
                !io_r_f32(in, &ea->color_override.red_tolerance) ||
                !io_r_f32(in, &ea->color_override.min_saturation) ||
                !reader_close(in))
                return false;
        }
        else if (str_eq(key, str_lit("links"))) {
            for (size_t i = 0; i < ea->links.len; ++i)
                strbuf_free(&ea->links.v[i].target_uri);
            arr_clear(&ea->links);
            while (reader_more(in)) {
                struct io_embed_link lk = {0};
                if (!reader_open(in) ||
                    !io_locus_parse_embed_link_kind(in, &lk.kind) ||
                    !reader_path_compat(in, &lk.target_uri) ||
                    !reader_close(in) ||
                    strbuf_empty(&lk.target_uri) ||
                    str_has_char(strbuf_str(&lk.target_uri), '\0'))
                {
                    strbuf_free(&lk.target_uri);
                    return false;
                }
                arr_push(&ea->links, lk);
            }
            if (!reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("data"))) {
            if (!reader_bytes_compat(in, &ea->bytes) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in) &&
           !strbuf_empty(&ea->uri) && ea->bytes.len > 0;
}

static bool io_locus_r_embedded_assets(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, io_embed_asset_arr *out)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("asset"))) {
            locus_cleanup(io_embed_asset_free) struct io_embed_asset ea = {0};
            if (!io_locus_r_embed_asset(ctx, in, &ea)) return false;
            arr_push(out, ea);
            ea = (struct io_embed_asset) {0};
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}


// -----------------------------------------------------------------------------
// level reader & entity arrays
// -----------------------------------------------------------------------------

static bool io_locus_r_level_bg(
        const struct io_sexpr_r_ctx *ctx, struct reader *in, struct map_level *lvl)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("asset"))) {
            if (!io_r_asset(in, &lvl->bg.asset)) return false;
        }
        else if (str_eq(key, str_lit("tint"))) {
            if (!io_r_rgba(in, &lvl->bg.tint)) return false;
        }
        else if (str_eq(key, str_lit("scale"))) {
            if (!io_r_f64(in, &lvl->bg.scale) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("blur-below"))) {
            if (!reader_bool(in, &lvl->bg.blur_below) || !reader_close(in)) return false;
        }
        else if (!io_r_skip_unknown(ctx, in, key)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

#define io_locus_r_list_impl(form_name, arr_ptr, elem_type, r_fn, free_fn)           \
    do {                                                                             \
        struct str ek = {0};                                                         \
        while (reader_next_form(in, &ek)) {                                          \
            if (str_eq(ek, str_lit(form_name))) {                                    \
                locus_cleanup(free_fn) elem_type item = {0};                         \
                locus_cleanup(io_sexpr_r_meta_free) struct io_sexpr_r_meta meta = {0}; \
                if (!r_fn(ctx, in, &item, &meta)) return false;                      \
                arr_push((arr_ptr), item);                                           \
                item = (elem_type) {0};                                              \
            }                                                                        \
            else if (!io_r_skip_unknown(ctx, in, ek)) {                              \
                return false;                                                        \
            }                                                                        \
        }                                                                            \
        return reader_ok(in) && reader_close(in);                                    \
    } while (false)

static bool io_locus_r_portals(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_level *lvl, struct io_locus_lvl_pending *pend)
{
    struct str ek = {0};
    while (reader_next_form(in, &ek)) {
        if (str_eq(ek, str_lit("portal"))) {
            locus_cleanup(map_portal_free) struct map_portal item = {0};
            locus_cleanup(io_sexpr_r_meta_free) struct io_sexpr_r_meta meta = {0};
            if (!io_r_portal(ctx, in, &item, &meta)) return false;
            if (meta.host.is_area_op) {
                arr_push(&pend->ptl_hosts, ((struct io_locus_ptl_host_pending) {
                    .ptl_ix = lvl->portals.len,
                    .area_seq = meta.host.area_seq,
                    .op_ix = meta.host.area_op_ix,
                }));
            }
            arr_push(&lvl->portals, item);
            item = (struct map_portal) {0};
        }
        else if (!io_r_skip_unknown(ctx, in, ek)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

enum io_locus_lvl_seen : uint16_t
{
    io_locus_lvl_layers  = 1U << 0,
    io_locus_lvl_paths   = 1U << 1,
    io_locus_lvl_walls   = 1U << 2,
    io_locus_lvl_portals = 1U << 3,
    io_locus_lvl_objects = 1U << 4,
    io_locus_lvl_texts   = 1U << 5,
    io_locus_lvl_lights  = 1U << 6,
    io_locus_lvl_groups  = 1U << 7,
    io_locus_lvl_areas   = 1U << 8,
    io_locus_lvl_brushes = 1U << 9,
};

static bool io_locus_mark_seen(uint16_t *seen, enum io_locus_lvl_seen bit)
{
    if (*seen & bit) return false;
    *seen |= bit;
    return true;
}

static bool io_locus_r_level_section(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct str key, uint16_t *seen,
        struct map_level *lvl, struct io_locus_lvl_pending *pend)
{
    if (str_eq(key, str_lit("paths"))) {
        if (!io_locus_mark_seen(seen, io_locus_lvl_paths)) return false;
        io_locus_r_list_impl("path", &lvl->paths, struct map_path, io_r_path, map_path_free);
    }
    if (str_eq(key, str_lit("walls"))) {
        if (!io_locus_mark_seen(seen, io_locus_lvl_walls)) return false;
        io_locus_r_list_impl("wall", &lvl->walls, struct map_wall, io_r_wall, map_wall_free);
    }
    if (str_eq(key, str_lit("portals"))) {
        if (!io_locus_mark_seen(seen, io_locus_lvl_portals)) return false;
        return io_locus_r_portals(ctx, in, lvl, pend);
    }
    if (str_eq(key, str_lit("objects"))) {
        if (!io_locus_mark_seen(seen, io_locus_lvl_objects)) return false;
        io_locus_r_list_impl("object", &lvl->objects, struct map_object, io_r_object, map_object_free);
    }
    if (str_eq(key, str_lit("texts"))) {
        if (!io_locus_mark_seen(seen, io_locus_lvl_texts)) return false;
        io_locus_r_list_impl("text", &lvl->texts, struct map_text, io_r_text, map_text_free);
    }
    if (str_eq(key, str_lit("lights"))) {
        if (!io_locus_mark_seen(seen, io_locus_lvl_lights)) return false;
        io_locus_r_list_impl("light", &lvl->lights, struct map_light, io_r_light, map_light_free);
    }
    if (str_eq(key, str_lit("groups"))) {
        if (!io_locus_mark_seen(seen, io_locus_lvl_groups)) return false;
        io_locus_r_list_impl("group", &lvl->groups, struct map_group, io_r_group, map_group_free);
    }
    if (str_eq(key, str_lit("areas"))) {
        if (!io_locus_mark_seen(seen, io_locus_lvl_areas)) return false;
        io_locus_r_list_impl("area", &lvl->areas, struct map_area, io_r_area, map_area_free);
    }
    if (str_eq(key, str_lit("brushes"))) {
        if (!io_locus_mark_seen(seen, io_locus_lvl_brushes)) return false;
        io_locus_r_list_impl("brush", &lvl->brushes, struct map_brush, io_r_brush, map_brush_free);
    }
    return io_r_skip_unknown(ctx, in, key);
}

#undef io_locus_r_list_impl

static bool io_locus_r_level(
        const struct io_sexpr_r_ctx *ctx, struct reader *in,
        struct map_level *lvl, struct io_locus_lvl_pending *pend)
{
    *lvl = (struct map_level) {
        .bg = { .tint = rgba_white(), .scale = 1.0 },
        .lighting = map_light_env_default(),
    };
    bvh_init(&lvl->spatial);

    uint16_t seen = 0;
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("id"))) {
            uint64_t seq = 0;
            if (!io_r_seq(in, &seq) || seq == 0 || !reader_close(in)) return false;
            lvl->id = make_map_id(map_kind_level, seq);
        }
        else if (str_eq(key, str_lit("name"))) {
            if (!io_r_str(in, map_name_max, &lvl->name)) return false;
        }
        else if (str_eq(key, str_lit("active-layer"))) {
            uint64_t seq = 0;
            if (!io_r_seq(in, &seq) || !reader_close(in)) return false;
            lvl->active_layer = seq ? make_map_id(map_kind_layer, seq) : map_id_nil;
        }
        else if (str_eq(key, str_lit("bg"))) {
            if (!io_locus_r_level_bg(ctx, in, lvl)) return false;
        }
        else if (str_eq(key, str_lit("lighting"))) {
            if (!io_r_light_env(ctx, in, &lvl->lighting)) return false;
        }
        else if (str_eq(key, str_lit("layers"))) {
            if (!io_locus_mark_seen(&seen, io_locus_lvl_layers)) return false;
            struct str lk = {0};
            while (reader_next_form(in, &lk)) {
                if (str_eq(lk, str_lit("layer"))) {
                    if (lvl->layers.len >= map_max_layers) return false;
                    locus_cleanup(map_layer_free) struct map_layer l = {0};
                    struct io_locus_layer_pending lp = {0};
                    if (!io_locus_r_layer(ctx, in, &l, &lp)) {
                        arr_free(&lp.items);
                        return false;
                    }
                    arr_push(&lvl->layers, l);
                    arr_push(&pend->layers, lp);
                    l = (struct map_layer) {0};
                }
                else if (!io_r_skip_unknown(ctx, in, lk)) {
                    return false;
                }
            }
            if (!reader_ok(in) || !reader_close(in)) return false;
        }
        else if (!io_locus_r_level_section(ctx, in, key, &seen, lvl, pend)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}
