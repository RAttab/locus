/* render_brush.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// paged GL_R8 chunk atlas cache
// -----------------------------------------------------------------------------

static void editor_brush_release_slot(struct editor_brush_gpu *bg, size_t gix)
{
    assert(gix < bg->slots.len);
    struct editor_brush_slot *sl = &bg->slots.v[gix];
    assert(sl->page_ix < bg->pages.len);
    struct editor_brush_page *pg = &bg->pages.v[sl->page_ix];

    if (!bits_test(&pg->free, sl->slot_ix)) {
        bits_set(&pg->free, sl->slot_ix);
        pg->free_count++;
    }
    uint32_t page_ix = sl->page_ix;
    uint32_t slot_ix = sl->slot_ix;
    *sl = (struct editor_brush_slot) {
        .page_ix = page_ix,
        .slot_ix = slot_ix,
    };
}

static void editor_brush_release_cache_entry(struct editor_brush_gpu *bg, size_t ix)
{
    struct editor_brush_cache *bc = &bg->brushes.v[ix];
    for (const struct htable_bucket *it = htable_next(&bc->chunks, nullptr);
         it; it = htable_next(&bc->chunks, it))
    {
        editor_brush_release_slot(bg, (size_t) (it->value - 1U));
    }
    htable_free(&bc->chunks);
    (void) htable_del(&bg->index, bc->brush_id);

    size_t last = bg->brushes.len - 1U;
    if (ix != last) {
        bg->brushes.v[ix] = bg->brushes.v[last];
        struct htable_ret xr = htable_xchg(
                &bg->index, bg->brushes.v[ix].brush_id, (uint64_t) ix + 1U);
        assert(xr.ok);
    }
    bg->brushes.len--;
}

void editor_brush_gpu_free(struct editor *ed)
{
    if (!ed) return;
    struct editor_brush_gpu *bg = &ed->brush_gpu;

    for (size_t i = 0; i < bg->brushes.len; ++i)
        htable_free(&bg->brushes.v[i].chunks);
    arr_free(&bg->brushes);
    htable_free(&bg->index);

    for (size_t i = 0; i < bg->pages.len; ++i) {
        bits_free(&bg->pages.v[i].free);
        render_tex_free(bg->pages.v[i].tex);
    }
    arr_free(&bg->pages);
    arr_free(&bg->slots);
    *bg = (struct editor_brush_gpu) {0};
}

void editor_brush_gpu_sweep(struct editor *ed, const struct map *m)
{
    if (!ed || !m) return;
    struct editor_brush_gpu *bg = &ed->brush_gpu;

    if (bg->last_doc_id != m->doc_id) {
        while (bg->brushes.len > 0)
            editor_brush_release_cache_entry(bg, bg->brushes.len - 1U);
        bg->last_doc_id = m->doc_id;
        bg->last_level_id = m->active_level;
        return;
    }

    bool level_changed = (bg->last_level_id != m->active_level);
    bg->last_level_id = m->active_level;

    for (size_t i = 0; i < bg->brushes.len; ) {
        map_id bid = bg->brushes.v[i].brush_id;
        if (!map_brush_get_c(m, bid) ||
            (level_changed && map_entity_level_id(m, bid) != m->active_level))
            editor_brush_release_cache_entry(bg, i);
        else
            ++i;
    }
}

static struct editor_brush_cache *editor_brush_cache_ensure(
        struct editor_brush_gpu *bg, map_id brush_id)
{
    struct htable_ret r = htable_get(&bg->index, brush_id);
    if (r.ok)
        return &bg->brushes.v[(size_t) (r.value - 1U)];

    size_t ix = bg->brushes.len;
    struct editor_brush_cache *bc = arr_add(&bg->brushes);
    *bc = (struct editor_brush_cache) {
        .brush_id = brush_id,
    };
    struct htable_ret pr = htable_put(&bg->index, brush_id, (uint64_t) ix + 1U);
    assert(pr.ok);
    return bc;
}

static void editor_brush_prune_stale_chunks(
        struct editor_brush_gpu *bg,
        struct editor_brush_cache *bc,
        const struct map_brush *b)
{
    if (bc->brush_gen == b->gen && bc->chunks.len <= b->chunks.len)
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
        if (dr.ok) editor_brush_release_slot(bg, (size_t) (dr.value - 1U));
    }
    bc->brush_gen = b->gen;
}

static bool editor_brush_alloc_slot(struct editor_brush_gpu *bg, size_t *out_gix)
{
    for (size_t pi = 0; pi < bg->pages.len; ++pi) {
        struct editor_brush_page *pg = &bg->pages.v[pi];
        if (!pg->free_count) continue;
        size_t slot_ix = bits_next(&pg->free, 0);
        if (slot_ix < editor_brush_slots_per_page) {
            bits_unset(&pg->free, slot_ix);
            pg->free_count--;
            *out_gix = pi * editor_brush_slots_per_page + slot_ix;
            return true;
        }
    }

    uint32_t tex = render_tex_r8_alloc(editor_brush_atlas_px, editor_brush_atlas_px);
    if (!tex) return false;

    size_t pi = bg->pages.len;
    struct editor_brush_page *pg = arr_add(&bg->pages);
    pg->tex = tex;
    bits_init(&pg->free);
    bits_grow(&pg->free, editor_brush_slots_per_page);
    for (size_t i = 0; i < editor_brush_slots_per_page; ++i)
        bits_set(&pg->free, i);
    pg->free_count = editor_brush_slots_per_page;

    size_t base = bg->slots.len;
    arr_resize(&bg->slots, base + editor_brush_slots_per_page);
    for (size_t i = 0; i < editor_brush_slots_per_page; ++i) {
        bg->slots.v[base + i].page_ix = (uint32_t) pi;
        bg->slots.v[base + i].slot_ix = (uint32_t) i;
    }

    bits_unset(&pg->free, 0);
    pg->free_count--;
    *out_gix = base;
    return true;
}

static void editor_brush_nb_gens(
        const struct map_brush *b, const struct map_brush_chunk *c, uint64_t out[8])
{
    static constexpr int32_t dx[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
    static constexpr int32_t dy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };

    for (size_t i = 0; i < 8; ++i) {
        const struct map_brush_chunk *nb =
            map_brush_chunk_get_c(b, c->cx + dx[i], c->cy + dy[i]);
        out[i] = nb ? nb->gen : 0;
    }
}

static const struct editor_brush_slot *editor_brush_ensure_chunk_slot(
        struct editor_brush_gpu *bg,
        struct editor_brush_cache *bc,
        const struct map_brush *b,
        const struct map_brush_chunk *c)
{
    uint64_t key = map_brush_chunk_key(c->cx, c->cy);
    uint64_t nb_gen[8] = {0};
    editor_brush_nb_gens(b, c, nb_gen);

    struct editor_brush_slot *sl = nullptr;
    struct htable_ret r = htable_get(&bc->chunks, key);
    if (r.ok) {
        sl = &bg->slots.v[(size_t) (r.value - 1U)];
        if (sl->valid && sl->gen == c->gen &&
            memcmp(sl->nb_gen, nb_gen, sizeof(nb_gen)) == 0)
        {
            return sl;
        }
    }
    else {
        size_t gix = 0;
        if (!editor_brush_alloc_slot(bg, &gix)) return nullptr;
        struct htable_ret pr = htable_put(&bc->chunks, key, (uint64_t) gix + 1U);
        assert(pr.ok);
        sl = &bg->slots.v[gix];
    }

    uint8_t buf[editor_brush_slot_px * editor_brush_slot_px];
    map_brush_sample_border(b, c, buf);
    uint32_t col = sl->slot_ix % editor_brush_atlas_cols;
    uint32_t row = sl->slot_ix / editor_brush_atlas_cols;
    render_tex_r8_update(
            bg->pages.v[sl->page_ix].tex,
            col * editor_brush_slot_px, row * editor_brush_slot_px,
            editor_brush_slot_px, editor_brush_slot_px, buf);

    sl->gen = c->gen;
    memcpy(sl->nb_gen, nb_gen, sizeof(nb_gen));
    sl->valid = true;
    return sl;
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
    if (!f64_is_pos(tile_w) || !f64_is_pos(tile_h)) return false;

    double ca = cos(eff->angle);
    double sa = sin(eff->angle);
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
            .dx = make_pt(ca / tile_w, -sa / tile_h),
            .dy = make_pt(sa / tile_w, ca / tile_h),
        },
    };
    return true;
}

static void editor_brush_draw_chunk(
        const struct editor_render_ctx *rc,
        const struct editor_brush_draw_ctx *dc,
        const struct editor_brush_slot *sl,
        int64_t x0,
        int64_t y0)
{
    uint32_t mask_tex = rc->ed->brush_gpu.pages.v[sl->page_ix].tex;
    uint32_t col = sl->slot_ix % editor_brush_atlas_cols;
    uint32_t row = sl->slot_ix / editor_brush_atlas_cols;
    struct rect mask_rect = make_rect(
            (unit) (col * editor_brush_slot_px + 1U),
            (unit) (row * editor_brush_slot_px + 1U),
            map_brush_chunk_px, map_brush_chunk_px);

    struct pt rel = make_pt(
            ((double) x0 + 1.0) - dc->origin_w.x,
            ((double) y0 + 1.0) - dc->origin_w.y);
    struct pt local = pt_rot(rel, dc->ca, -dc->sa);
    struct pt uv_center = make_pt(local.x / dc->tile.w, local.y / dc->tile.h);
    uv_center.x -= floor(uv_center.x);
    uv_center.y -= floor(uv_center.y);

    struct rect dst = make_rect(
            (unit) x0, (unit) y0,
            (unit) map_brush_chunk_cells, (unit) map_brush_chunk_cells);

    if (dc->draw_base) {
        render_masked(rc->layers.base, dc->tex.tex, dst, (struct render_masked_opts) {
            .mask_tex = mask_tex,
            .mask_rect = mask_rect,
            .uv_center = uv_center,
            .uv_half_dx = dc->uv_half.dx,
            .uv_half_dy = dc->uv_half.dy,
            .tint = dc->base_col,
            .area = rc->world_proj,
        });
    }
    if (dc->do_hi) {
        render_masked(rc->layers.hi, dc->tex.tex, dst, (struct render_masked_opts) {
            .mask_tex = mask_tex,
            .mask_rect = mask_rect,
            .uv_center = uv_center,
            .uv_half_dx = dc->uv_half.dx,
            .uv_half_dy = dc->uv_half.dy,
            .tint = dc->hi_col,
            .alpha_mask = true,
            .area = rc->world_proj,
        });
    }
}

void editor_render_brush_one(
        const struct editor_render_ctx *rc, const struct map_brush *b, bool draw_hi)
{
    if (!rc || !rc->ed || !b || !b->chunks.len) return;

    struct bbox bb = map_brush_bounds(b);
    if (!bbox_empty(rc->vis.world) && !bbox_empty(bb) && !bbox_intersects(bb, rc->vis.world))
        return;

    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(rc, b->id, &b->asset, &pick_ref, &eff_ref);

    struct map_brush eff = *b;
    eff.asset = *eff_ref;
    editor_ref_fill_dims(&eff.asset);

    struct editor_brush_draw_ctx dc = {0};
    if (!editor_brush_prepare_draw(rc, &eff, draw_hi, &dc)) return;

    struct editor_brush_cache *bc = editor_brush_cache_ensure(&rc->ed->brush_gpu, b->id);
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

        const struct editor_brush_slot *sl =
            editor_brush_ensure_chunk_slot(&rc->ed->brush_gpu, bc, b, chunk);
        if (!sl) continue;

        editor_brush_draw_chunk(rc, &dc, sl, x0, y0);
    }
}
