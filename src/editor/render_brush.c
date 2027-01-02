/* render_brush.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// per-map brush chunk cache (backed by engine render_atlas)
// -----------------------------------------------------------------------------

static void editor_brush_on_map_free(const struct map *m, void *ctx);

static struct editor_brush_doc *editor_brush_doc_find(
        struct editor_brush_gpu *bg, const struct map *m, size_t *opt_out_ix)
{
    for (size_t i = 0; i < bg->docs.len; ++i) {
        if (bg->docs.v[i].m == m) {
            if (opt_out_ix) *opt_out_ix = i;
            return &bg->docs.v[i];
        }
    }
    return nullptr;
}

static struct editor_brush_doc *editor_brush_doc_ensure(
        struct editor_brush_gpu *bg, const struct map *m)
{
    struct editor_brush_doc *doc = editor_brush_doc_find(bg, m, nullptr);
    if (doc) return doc;

    doc = arr_add(&bg->docs);
    *doc = (struct editor_brush_doc) {
        .m = m,
        .last_level_id = m->active_level,
    };
    return doc;
}

static void editor_brush_release_chunk_entry(
        struct editor_brush_gpu *bg, struct editor_brush_cache *bc, size_t ix)
{
    assert(ix < bc->entries.len);
    render_atlas_slot_free(bg->atlas, bc->entries.v[ix].slot);

    size_t last = bc->entries.len - 1U;
    if (ix != last) {
        bc->entries.v[ix] = bc->entries.v[last];
        struct htable_ret xr = htable_xchg(
                &bc->chunks, bc->entries.v[ix].key, (uint64_t) ix + 1U);
        assert(xr.ok);
    }
    bc->entries.len--;
}

static void editor_brush_release_cache_entry(
        struct editor_brush_gpu *bg, struct editor_brush_doc *doc, size_t ix)
{
    struct editor_brush_cache *bc = &doc->brushes.v[ix];
    for (size_t i = 0; i < bc->entries.len; ++i)
        render_atlas_slot_free(bg->atlas, bc->entries.v[i].slot);
    arr_free(&bc->entries);
    htable_free(&bc->chunks);
    (void) htable_del(&doc->index, bc->id);

    size_t last = doc->brushes.len - 1U;
    if (ix != last) {
        doc->brushes.v[ix] = doc->brushes.v[last];
        struct htable_ret xr = htable_xchg(
                &doc->index, doc->brushes.v[ix].id, (uint64_t) ix + 1U);
        assert(xr.ok);
    }
    doc->brushes.len--;
}

static void editor_brush_release_doc(
        struct editor *ed, size_t ix, bool del_hook)
{
    struct editor_brush_gpu *bg = &ed->brush_gpu;
    struct editor_brush_doc *doc = &bg->docs.v[ix];
    if (del_hook && doc->hook_map)
        map_del_free_hook(doc->hook_map, editor_brush_on_map_free, ed);

    for (size_t i = 0; i < doc->brushes.len; ++i) {
        struct editor_brush_cache *bc = &doc->brushes.v[i];
        for (size_t j = 0; j < bc->entries.len; ++j)
            render_atlas_slot_free(bg->atlas, bc->entries.v[j].slot);
        arr_free(&bc->entries);
        htable_free(&bc->chunks);
    }
    arr_free(&doc->brushes);
    htable_free(&doc->index);

    size_t last = bg->docs.len - 1U;
    if (ix != last)
        bg->docs.v[ix] = bg->docs.v[last];
    bg->docs.len--;
}

static void editor_brush_on_map_free(const struct map *m, void *ctx)
{
    struct editor *ed = ctx;
    if (!ed || !m) return;
    size_t ix = 0;
    if (editor_brush_doc_find(&ed->brush_gpu, m, &ix))
        editor_brush_release_doc(ed, ix, false);
}

void editor_brush_gpu_free(struct editor *ed)
{
    if (!ed) return;
    struct editor_brush_gpu *bg = &ed->brush_gpu;

    while (bg->docs.len > 0)
        editor_brush_release_doc(ed, bg->docs.len - 1U, true);
    arr_free(&bg->docs);
    render_atlas_free(bg->atlas);
    *bg = (struct editor_brush_gpu) {0};
}

void editor_brush_gpu_track(struct editor *ed, struct map *m)
{
    if (!ed || !m) return;
    struct editor_brush_doc *doc = editor_brush_doc_ensure(&ed->brush_gpu, m);
    if (!doc->hook_map) {
        doc->hook_map = m;
        map_add_free_hook(m, editor_brush_on_map_free, ed);
    }
}

void editor_brush_gpu_drop_map(struct editor *ed, const struct map *m)
{
    if (!ed || !m) return;
    size_t ix = 0;
    if (editor_brush_doc_find(&ed->brush_gpu, m, &ix))
        editor_brush_release_doc(ed, ix, true);
}

void editor_brush_gpu_sweep(struct editor *ed, const struct map *m)
{
    if (!ed || !m) return;
    struct editor_brush_gpu *bg = &ed->brush_gpu;
    struct editor_brush_doc *doc = editor_brush_doc_find(bg, m, nullptr);
    if (!doc) return;

    bool level_changed = (doc->last_level_id != m->active_level);
    doc->last_level_id = m->active_level;

    for (size_t i = 0; i < doc->brushes.len; ) {
        map_id bid = doc->brushes.v[i].id;
        const struct map_brush *br = map_brush_get_c(m, bid);
        if (!br || !br->chunks.len ||
            (level_changed && map_entity_level_id(m, bid) != m->active_level))
            editor_brush_release_cache_entry(bg, doc, i);
        else
            ++i;
    }
}

static struct editor_brush_cache *editor_brush_cache_ensure(
        struct editor_brush_doc *doc, map_id brush_id)
{
    struct htable_ret r = htable_get(&doc->index, brush_id);
    if (r.ok)
        return &doc->brushes.v[(size_t) (r.value - 1U)];

    size_t ix = doc->brushes.len;
    struct editor_brush_cache *bc = arr_add(&doc->brushes);
    *bc = (struct editor_brush_cache) {
        .id = brush_id,
    };
    struct htable_ret pr = htable_put(&doc->index, brush_id, (uint64_t) ix + 1U);
    assert(pr.ok);
    return bc;
}

static void editor_brush_prune_stale_chunks(
        struct editor_brush_gpu *bg,
        struct editor_brush_cache *bc,
        const struct map_brush *b)
{
    if (bc->gen == b->gen && bc->chunks.len <= b->chunks.len)
        return;

    locus_cleanup(arr_cleanup) arr(uint64_t) dead = {0};
    for (const struct htable_bucket *it = htable_next(&bc->chunks, nullptr);
         it; it = htable_next(&bc->chunks, it))
    {
        if (!htable_get(&b->chunk_index, it->key).ok)
            arr_push(&dead, it->key);
    }

    for (size_t i = 0; i < dead.len; ++i) {
        struct htable_ret dr = htable_del(&bc->chunks, dead.v[i]);
        if (dr.ok) editor_brush_release_chunk_entry(bg, bc, (size_t) (dr.value - 1U));
    }
    bc->gen = b->gen;
}

static struct render_atlas *editor_brush_atlas_ensure(struct editor_brush_gpu *bg)
{
    if (!bg->atlas) {
        bg->atlas = render_atlas_alloc((struct render_atlas_opts) {
            .page_px = editor_brush_atlas_px,
            .slot_px = editor_brush_slot_px,
            .pad_px = 1U,
            .fmt = render_atlas_fmt_r8,
            .vram_cat = engine_vram_brush_atlas,
        });
    }
    return bg->atlas;
}

static uint32_t editor_brush_edge_sig(const struct map_brush_chunk *c, size_t dir)
{
    if (!c || !c->non_zero) return 0U;
    constexpr uint32_t w = map_brush_chunk_px;
    const uint8_t *edge = nullptr;
    uint8_t col[w] = {0};

    switch (dir)
    {
    case 0: { return c->px[0]; }
    case 2: { return c->px[w - 1U]; }
    case 5: { return c->px[(w - 1U) * w]; }
    case 7: { return c->px[(w - 1U) * w + (w - 1U)]; }
    case 1:
    case 6: {
        edge = (dir == 1) ? &c->px[0] : &c->px[(w - 1U) * w];
        break;
    }
    case 3:
    case 4: {
        uint32_t x = (dir == 3) ? 0U : (w - 1U);
        for (uint32_t y = 0; y < w; ++y)
            col[y] = c->px[y * w + x];
        edge = col;
        break;
    }
    default: { return 0U; }
    }

    uint8_t nz = 0U;
    for (uint32_t i = 0; i < w; ++i)
        nz |= edge[i];
    if (!nz) return 0U;

    uint32_t h = (uint32_t) hash_bytes(hash_init(), edge, w);
    return h ? h : 1U;
}

static void editor_brush_nb_sigs(
        const struct editor_brush_cache *bc,
        const struct map_brush *b, const struct map_brush_chunk *c, uint32_t out[8])
{
    static constexpr int32_t dx[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
    static constexpr int32_t dy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };

    for (size_t i = 0; i < array_len(dx); ++i) {
        int32_t ncx = c->cx + dx[i];
        int32_t ncy = c->cy + dy[i];
        const struct map_brush_chunk *nb = map_brush_chunk_get_c(b, ncx, ncy);
        if (!nb || !nb->non_zero) {
            out[i] = 0U;
            continue;
        }
        size_t opp = 7U - i;
        struct htable_ret nr = htable_get(&bc->chunks, map_brush_chunk_key(ncx, ncy));
        if (nr.ok) {
            const struct editor_brush_chunk_entry *nce = &bc->entries.v[(size_t) (nr.value - 1U)];
            if (nce->gen == nb->gen) {
                out[i] = nce->border_sig[opp];
                continue;
            }
        }
        out[i] = editor_brush_edge_sig(nb, opp);
    }
}

static render_atlas_slot editor_brush_ensure_chunk_slot(
        struct editor_brush_gpu *bg,
        struct editor_brush_cache *bc,
        const struct map_brush *b,
        const struct map_brush_chunk *c)
{
    uint64_t key = map_brush_chunk_key(c->cx, c->cy);
    uint32_t nb_sig[8] = {0};
    editor_brush_nb_sigs(bc, b, c, nb_sig);

    struct editor_brush_chunk_entry *ce = nullptr;
    struct htable_ret r = htable_get(&bc->chunks, key);
    if (r.ok) {
        ce = &bc->entries.v[(size_t) (r.value - 1U)];
        if (ce->gen == c->gen && memcmp(ce->nb_sig, nb_sig, sizeof(nb_sig)) == 0)
            return ce->slot;
    }
    else {
        struct render_atlas *atlas = editor_brush_atlas_ensure(bg);
        if (!atlas) return render_atlas_slot_nil;
        render_atlas_slot slot = render_atlas_slot_alloc(atlas);
        if (slot == render_atlas_slot_nil) return render_atlas_slot_nil;

        size_t ix = bc->entries.len;
        ce = arr_add(&bc->entries);
        ce->key = key;
        ce->slot = slot;
        struct htable_ret pr = htable_put(&bc->chunks, key, (uint64_t) ix + 1U);
        assert(pr.ok);
    }

    engine_perf_scope(engine_perf_stage_brush_upload, false);
    engine_perf_count_brush_upload(1U);

    uint8_t buf[editor_brush_slot_px * editor_brush_slot_px];
    map_brush_sample_border(b, c, buf);
    render_atlas_slot_upload(bg->atlas, ce->slot, buf);

    ce->gen = c->gen;
    for (size_t d = 0; d < 8; ++d)
        ce->border_sig[d] = editor_brush_edge_sig(c, d);
    memcpy(ce->nb_sig, nb_sig, sizeof(nb_sig));
    return ce->slot;
}


// -----------------------------------------------------------------------------
// brush rendering
// -----------------------------------------------------------------------------

struct editor_brush_draw_ctx
{
    struct assets_tex tex;
    struct rgba base_col, hi_col;
    bool draw_base, do_hi;
    struct pt origin_w;
    struct { double w, h; } tile;
    double ca, sa;
    struct { struct pt dx, dy; } uv_half;
};

static bool editor_brush_prepare_draw(
        const struct editor_render_ctx *rc,
        const struct map_brush *eff,
        bool draw_hi,
        struct editor_brush_draw_ctx *out)
{
    bool draw_base = !rc->skip_base;
    bool do_hi = rc->draw_overlays && draw_hi && rc->hi.tint.a > 0;
    if (!draw_base && !do_hi) return false;

    struct assets_tex tex = editor_ent_tex(&eff->asset);
    uint32_t aw = eff->asset.w ? eff->asset.w : tex.w;
    uint32_t ah = eff->asset.h ? eff->asset.h : tex.h;
    bool missing = (tex.tex == 0) && editor_asset_is_missing(&eff->asset);
    if (missing && rc->pass == editor_ent_heights_only)
        draw_base = false;

    struct rgba base_col = eff->tint;
    if (tex.tex == 0) {
        if (missing) {
            base_col = editor_st.missing.fill;
            base_col.a = editor_scale_alpha(base_col.a, eff->tint.a);
        }
        else if (rgba_eq(eff->tint, rgba_white())) {
            base_col = editor_st.untex.floor;
        }
    }

    struct rgba hi_col = do_hi ? editor_compose_hi_alpha(rc->hi.tint, eff->tint.a) : rgba_nil();
    if (hi_col.a == 0) do_hi = false;
    if (!draw_base && !do_hi) return false;

    double tile_w = map_asset_natural_dim(aw, 1.0) * eff->scale;
    double tile_h = map_asset_natural_dim(ah, 1.0) * eff->scale;
    if (!f32_is_pos((float) tile_w) || !f32_is_pos((float) tile_h)) return false;

    double ca = cos(eff->angle);
    double sa = sin(eff->angle);
    struct pt uv_dx = make_pt(ca / tile_w, -sa / tile_h);
    struct pt uv_dy = make_pt(sa / tile_w, ca / tile_h);
    if (!isfinite((float) uv_dx.x) || !isfinite((float) uv_dx.y) ||
        !isfinite((float) uv_dy.x) || !isfinite((float) uv_dy.y))
        return false;

    *out = (struct editor_brush_draw_ctx) {
        .tex = tex,
        .base_col = base_col,
        .hi_col = hi_col,
        .draw_base = draw_base,
        .do_hi = do_hi,
        .origin_w = make_pt((double) eff->origin.x, (double) eff->origin.y),
        .tile = { .w = tile_w, .h = tile_h },
        .ca = ca,
        .sa = sa,
        // Match mesh_uv(): local = pt_rot(p - origin, cos(a), -sin(a)) / (tile_w, tile_h).
        .uv_half = {
            .dx = uv_dx,
            .dy = uv_dy,
        },
    };
    return true;
}

static void editor_brush_draw_chunk(
        const struct editor_render_ctx *rc,
        const struct editor_brush_draw_ctx *dc,
        render_atlas_slot slot,
        int64_t x0,
        int64_t y0)
{
    struct render_atlas_view view = render_atlas_slot_view(rc->ed->brush_gpu.atlas, slot);
    if (!view.tex) return;

    if (x0 < INT32_MIN || x0 > INT32_MAX - (int64_t) map_brush_chunk_cells ||
        y0 < INT32_MIN || y0 > INT32_MAX - (int64_t) map_brush_chunk_cells)
        return;

    struct pt rel = make_pt(
            ((double) x0 + 1.0) - dc->origin_w.x,
            ((double) y0 + 1.0) - dc->origin_w.y);
    struct pt local = pt_rot(rel, dc->ca, -dc->sa);
    struct pt uv_center = make_pt(local.x / dc->tile.w, local.y / dc->tile.h);
    if (!pt_finite(uv_center)) return;
    uv_center.x -= floor(uv_center.x);
    uv_center.y -= floor(uv_center.y);

    struct rect dst = make_rect(
            (unit) x0, (unit) y0,
            (unit) map_brush_chunk_cells, (unit) map_brush_chunk_cells);

    if (dc->draw_base) {
        render_masked(rc->layers.base, dc->tex.tex, dst, (struct render_masked_opts) {
            .mask_tex = view.tex,
            .mask_rect = view.rect,
            .uv_center = uv_center,
            .uv_half_dx = dc->uv_half.dx,
            .uv_half_dy = dc->uv_half.dy,
            .tint = dc->base_col,
            .area = rc->world_proj,
        });
    }
    if (dc->do_hi) {
        render_masked(rc->layers.hi, dc->tex.tex, dst, (struct render_masked_opts) {
            .mask_tex = view.tex,
            .mask_rect = view.rect,
            .uv_center = uv_center,
            .uv_half_dx = dc->uv_half.dx,
            .uv_half_dy = dc->uv_half.dy,
            .tint = dc->hi_col,
            .alpha_mask = true,
            .area = rc->world_proj,
        });
    }
}

static void editor_brush_draw_select_outline(
        const struct editor_render_ctx *rc, map_id id, struct bbox bb)
{
    if (!rc->draw_overlays || id == map_id_nil || !session_is_selected(id) ||
        bbox_empty(bb))
    {
        return;
    }
    struct pos p0 = editor_ctx_world_to_screen(rc, make_pt(bb.x0, bb.y0));
    struct pos p1 = editor_ctx_world_to_screen(rc, make_pt(bb.x1, bb.y1));
    int64_t sx0 = locus_min((int64_t) p0.x, (int64_t) p1.x);
    int64_t sy0 = locus_min((int64_t) p0.y, (int64_t) p1.y);
    int64_t sw = locus_max((int64_t) p0.x, (int64_t) p1.x) - sx0;
    int64_t sh = locus_max((int64_t) p0.y, (int64_t) p1.y) - sy0;
    if (sw > 0 && sh > 0 && sw <= INT32_MAX && sh <= INT32_MAX) {
        render_rect(rc->layers.ov,
                make_rect((unit) sx0, (unit) sy0, (unit) sw, (unit) sh),
                (struct render_rect_opts) {
            .stroke = editor_st.select.outline.color,
            .stroke_width = editor_st.select.outline.width,
        });
    }
}

bool editor_brush_has_chunk_in_bbox(const struct map_brush *b, struct bbox box)
{
    if (!b || !b->chunks.len) return false;
    if (bbox_empty(box)) return true;

    for (size_t i = 0; i < b->chunks.len; ++i) {
        const struct map_brush_chunk *chunk = b->chunks.v[i];
        if (!chunk || !chunk->non_zero) continue;
        int64_t x0 = (int64_t) b->origin.x + (int64_t) chunk->cx * (int64_t) map_brush_chunk_cells;
        int64_t y0 = (int64_t) b->origin.y + (int64_t) chunk->cy * (int64_t) map_brush_chunk_cells;
        struct bbox cb = make_bbox(
                (double) x0, (double) y0,
                (double) (x0 + (int64_t) map_brush_chunk_cells),
                (double) (y0 + (int64_t) map_brush_chunk_cells));
        if (bbox_intersects(cb, box)) return true;
    }
    return false;
}

void editor_render_brush_one(
        const struct editor_render_ctx *rc, const struct map_brush *b, bool draw_hi)
{
    if (!rc || !rc->ed || !b || !b->chunks.len) return;

    struct bbox bb = map_brush_bounds(b);
    if (!bbox_empty(rc->vis.world) && !bbox_empty(bb) && !bbox_intersects(bb, rc->vis.world))
        return;

    editor_brush_draw_select_outline(rc, b->id, bb);
    if (!editor_brush_has_chunk_in_bbox(b, rc->vis.world)) return;

    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(rc, b->id, &b->asset, &pick_ref, &eff_ref);

    struct map_brush eff = *b;
    eff.asset = *eff_ref;
    editor_ref_fill_dims(&eff.asset);

    struct editor_brush_draw_ctx dc = {0};
    if (!editor_brush_prepare_draw(rc, &eff, draw_hi, &dc)) return;

    struct editor_brush_doc *doc = editor_brush_doc_ensure(&rc->ed->brush_gpu, rc->m);
    struct editor_brush_cache *bc = editor_brush_cache_ensure(doc, b->id);
    editor_brush_prune_stale_chunks(&rc->ed->brush_gpu, bc, b);

    for (size_t i = 0; i < b->chunks.len; ++i) {
        const struct map_brush_chunk *chunk = b->chunks.v[i];
        if (!chunk || !chunk->non_zero) continue;

        int64_t x0 = (int64_t) eff.origin.x + (int64_t) chunk->cx * (int64_t) map_brush_chunk_cells;
        int64_t y0 = (int64_t) eff.origin.y + (int64_t) chunk->cy * (int64_t) map_brush_chunk_cells;
        struct bbox cb = make_bbox(
                (double) x0, (double) y0,
                (double) (x0 + (int64_t) map_brush_chunk_cells),
                (double) (y0 + (int64_t) map_brush_chunk_cells));
        if (!bbox_empty(rc->vis.world) && !bbox_intersects(cb, rc->vis.world))
            continue;

        render_atlas_slot slot =
            editor_brush_ensure_chunk_slot(&rc->ed->brush_gpu, bc, b, chunk);
        if (slot == render_atlas_slot_nil) continue;

        editor_brush_draw_chunk(rc, &dc, slot, x0, y0);
    }
}
