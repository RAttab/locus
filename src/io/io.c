/* io.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// report & warnings
// -----------------------------------------------------------------------------

void io_report_free(struct io_report *rep)
{
    if (!rep) return;
    for (size_t i = 0; i < rep->warns.len; ++i)
        strbuf_free(&rep->warns.v[i].msg);
    arr_free(&rep->warns);
    strbuf_free(&rep->err);
    *rep = (struct io_report) {0};
}

void io_report_set_err(struct io_report *rep, struct str msg)
{
    if (!rep) return;
    strbuf_set(&rep->err, msg);
}

[[gnu::format(printf, 2, 3)]]
static void io_report_errf(struct io_report *rep, const char *fmt, ...)
{
    if (!rep) return;
    va_list args;
    va_start(args, fmt);
    (void) strbuf_vsetf(&rep->err, fmt, args);
    va_end(args);
}

void io_report_warn(
        struct io_report *rep, enum io_warn_kind kind, uint32_t count, struct str msg)
{
    if (!rep) return;
    uint32_t n = count ? count : 1U;
    if (kind == io_warn_unknown_form) rep->skipped_forms += n;
    else if (kind == io_warn_missing_asset) rep->missing_assets += n;

    for (size_t i = 0; i < rep->warns.len; ++i) {
        if (rep->warns.v[i].kind == kind &&
            str_eq(strbuf_str(&rep->warns.v[i].msg), msg))
        {
            rep->warns.v[i].count += n;
            return;
        }
    }

    arr_push(&rep->warns, ((struct io_warn) {
        .kind = kind,
        .count = n,
        .msg = strbuf_from(msg),
    }));
}

uint32_t io_report_warn_count(const struct io_report *rep)
{
    if (!rep) return 0;
    uint32_t total = 0;
    for (size_t i = 0; i < rep->warns.len; ++i)
        total += rep->warns.v[i].count;
    return total;
}


// -----------------------------------------------------------------------------
// embedded assets, asset visitor, & format detection
// -----------------------------------------------------------------------------

void io_embed_asset_free(struct io_embed_asset *a)
{
    if (!a) return;
    strbuf_free(&a->uri);
    for (size_t i = 0; i < a->links.len; ++i)
        strbuf_free(&a->links.v[i].target_uri);
    arr_free(&a->links);
    arr_free(&a->bytes);
    *a = (struct io_embed_asset) {0};
}

struct io_embed_asset io_embed_asset_clone(const struct io_embed_asset *src)
{
    assert(src);
    struct io_embed_asset dst = {
        .uri = strbuf_clone(&src->uri),
        .kind = src->kind,
        .flags = src->flags,
        .w = src->w,
        .h = src->h,
        .color_override = src->color_override,
    };
    arr_reserve(&dst.links, src->links.len);
    for (size_t i = 0; i < src->links.len; ++i) {
        arr_push(&dst.links, ((struct io_embed_link) {
            .kind = src->links.v[i].kind,
            .target_uri = strbuf_clone(&src->links.v[i].target_uri),
        }));
    }
    arr_copy(&dst.bytes, &src->bytes);
    return dst;
}

void io_embed_asset_arr_free(io_embed_asset_arr *arr)
{
    if (!arr) return;
    for (size_t i = 0; i < arr->len; ++i)
        io_embed_asset_free(&arr->v[i]);
    arr_free(arr);
}

void io_area_visit_assets(
        const struct map_area *a, io_asset_visit_fn fn, void *ctx)
{
    assert(a && fn);
    for (size_t k = 0; k < a->ops.len; ++k) {
        const struct map_area_op *op = &a->ops.v[k];
        switch (op->kind)
        {
        case map_area_op_floor: {
            fn(ctx, io_asset_slot_area_floor, &op->floor.asset, a->id);
            fn(ctx, io_asset_slot_area_border, &op->floor.border.asset, a->id);
            break;
        }
        case map_area_op_wall: {
            fn(ctx, io_asset_slot_area_wall, &op->wall.asset, a->id);
            fn(ctx, io_asset_slot_wall_end, &op->wall.end_cap.asset, a->id);
            break;
        }
        case map_area_op_path: {
            fn(ctx, io_asset_slot_area_path, &op->path.asset, a->id);
            break;
        }
        case map_area_op_scatter: {
            for (size_t p = 0; p < op->scatter.palette.len; ++p) {
                fn(ctx, io_asset_slot_area_scatter,
                        &op->scatter.palette.v[p].asset, a->id);
            }
            break;
        }
        default: { break; }
        }
    }
}

void io_level_visit_assets(
        const struct map_level *lvl, io_asset_visit_fn fn, void *ctx)
{
    assert(lvl && fn);
    fn(ctx, io_asset_slot_bg, &lvl->bg.asset, map_id_nil);
    for (size_t i = 0; i < lvl->paths.len; ++i)
        fn(ctx, io_asset_slot_path, &lvl->paths.v[i].style.asset, lvl->paths.v[i].id);
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        const struct map_wall *w = &lvl->walls.v[i];
        fn(ctx, io_asset_slot_wall, &w->style.asset, w->id);
        fn(ctx, io_asset_slot_wall_end, &w->style.end_cap.asset, w->id);
    }
    for (size_t i = 0; i < lvl->portals.len; ++i)
        fn(ctx, io_asset_slot_portal, &lvl->portals.v[i].asset, lvl->portals.v[i].id);
    for (size_t i = 0; i < lvl->objects.len; ++i)
        fn(ctx, io_asset_slot_object, &lvl->objects.v[i].asset, lvl->objects.v[i].id);
    for (size_t i = 0; i < lvl->lights.len; ++i)
        fn(ctx, io_asset_slot_light_cookie, &lvl->lights.v[i].cookie, lvl->lights.v[i].id);
    for (size_t i = 0; i < lvl->areas.len; ++i)
        io_area_visit_assets(&lvl->areas.v[i], fn, ctx);
    for (size_t i = 0; i < lvl->brushes.len; ++i)
        fn(ctx, io_asset_slot_brush, &lvl->brushes.v[i].asset, lvl->brushes.v[i].id);
}

enum io_format io_detect_ext(struct str path)
{
    struct str ext = path_ext(path);
    if (str_empty(ext)) return io_format_nil;

    static const struct
    {
        struct str ext;
        enum io_format fmt;
    } table[] = {
        { str_lit(".locus"),           io_format_locus },
        { str_lit(".dungeondraft_map"), io_format_dd_map },
        { str_lit(".prefab"),          io_format_prefab },
    };

    for (size_t i = 0; i < array_len(table); ++i) {
        if (str_eq_ci(ext, table[i].ext))
            return table[i].fmt;
    }
    return io_format_nil;
}
