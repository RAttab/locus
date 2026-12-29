/* atlas.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// paged GPU tile atlas allocator
// -----------------------------------------------------------------------------

struct render_atlas_page
{
    alignas(8) struct bits free;
    uint32_t tex;
    uint32_t free_count;
};

struct render_atlas
{
    struct { uint32_t page, slot, pad, cols, per_page; } geom;
    enum render_atlas_fmt fmt;
    enum engine_vram_cat vram_cat;
    size_t live_pages;
    size_t used_slots;
    arr(struct render_atlas_page) pages;
};

static uint32_t render_atlas_alloc_tex(const struct render_atlas *a)
{
    switch (a->fmt)
    {
    case render_atlas_fmt_r8: {
        return textures_r8_alloc_cat(a->geom.page, a->geom.page, a->vram_cat);
    }
    default: { assert(false); return 0; }
    }
}

static size_t render_atlas_bpp(enum render_atlas_fmt fmt)
{
    switch (fmt)
    {
    case render_atlas_fmt_r8: { return 1; }
    default: { assert(false); return 0; }
    }
}

static void render_atlas_decode_slot(
        const struct render_atlas *a, render_atlas_slot slot,
        size_t *out_page_ix, uint32_t *out_slot_ix)
{
    assert(a && slot != render_atlas_slot_nil);
    size_t gix = (size_t) (slot - 1U);
    size_t page_ix = gix / (size_t) a->geom.per_page;
    uint32_t slot_ix = (uint32_t) (gix % (size_t) a->geom.per_page);
    assert(page_ix < a->pages.len);
    assert(a->pages.v[page_ix].tex != 0);
    assert(!bits_test(&a->pages.v[page_ix].free, slot_ix));
    *out_page_ix = page_ix;
    *out_slot_ix = slot_ix;
}

void render_atlas_free(struct render_atlas *a)
{
    if (!a) return;
    for (size_t i = 0; i < a->pages.len; ++i) {
        bits_free(&a->pages.v[i].free);
        if (a->pages.v[i].tex) render_tex_free(a->pages.v[i].tex);
    }
    arr_free(&a->pages);
    mem_free(a);
}

[[gnu::noipa]]
struct render_atlas *render_atlas_alloc(struct render_atlas_opts opts)
{
    if (opts.fmt != render_atlas_fmt_r8) return nullptr;
    if (opts.slot_px == 0 || opts.page_px < opts.slot_px || opts.page_px > INT32_MAX)
        return nullptr;
    if ((uint64_t) opts.pad_px * 2ULL >= (uint64_t) opts.slot_px)
        return nullptr;

    uint32_t cols = opts.page_px / opts.slot_px;
    uint64_t per_page = (uint64_t) cols * (uint64_t) cols;
    if (cols == 0 || per_page > (uint64_t) (UINT32_MAX - 1U)) return nullptr;

    struct render_atlas *a = mem_alloc_t(a);
    a->geom.page = opts.page_px;
    a->geom.slot = opts.slot_px;
    a->geom.pad = opts.pad_px;
    a->geom.cols = cols;
    a->geom.per_page = (uint32_t) per_page;
    a->fmt = opts.fmt;
    a->vram_cat = opts.vram_cat;
    return a;
}

static render_atlas_slot render_atlas_take_slot(
        struct render_atlas *a, size_t page_ix, uint32_t slot_ix)
{
    struct render_atlas_page *pg = &a->pages.v[page_ix];
    bits_unset(&pg->free, slot_ix);
    pg->free_count--;
    a->used_slots++;
    return (render_atlas_slot) (page_ix * (size_t) a->geom.per_page + (size_t) slot_ix + 1U);
}

render_atlas_slot render_atlas_slot_alloc(struct render_atlas *a)
{
    assert(a);

    // Prefer already-live pages to pack tightly and keep VRAM minimal.
    for (size_t pi = 0; pi < a->pages.len; ++pi) {
        struct render_atlas_page *pg = &a->pages.v[pi];
        if (!pg->tex || !pg->free_count) continue;
        size_t slot_ix = bits_next(&pg->free, 0);
        assert(slot_ix < (size_t) a->geom.per_page);
        return render_atlas_take_slot(a, pi, (uint32_t) slot_ix);
    }

    // Re-materialize a dormant page whose GL texture was previously reclaimed.
    for (size_t pi = 0; pi < a->pages.len; ++pi) {
        struct render_atlas_page *pg = &a->pages.v[pi];
        if (pg->tex) continue;
        uint32_t tex = render_atlas_alloc_tex(a);
        if (!tex) return render_atlas_slot_nil;
        pg->tex = tex;
        a->live_pages++;
        assert(pg->free_count == a->geom.per_page);
        return render_atlas_take_slot(a, pi, 0U);
    }

    // Append a new page if 32-bit 1-based slot handle space allows.
    uint64_t next_base = (uint64_t) a->pages.len * (uint64_t) a->geom.per_page;
    if (next_base + (uint64_t) a->geom.per_page > (uint64_t) (UINT32_MAX - 1U))
        return render_atlas_slot_nil;

    uint32_t tex = render_atlas_alloc_tex(a);
    if (!tex) return render_atlas_slot_nil;

    size_t pi = a->pages.len;
    struct render_atlas_page *pg = arr_add(&a->pages);
    pg->tex = tex;
    bits_init(&pg->free);
    bits_grow(&pg->free, a->geom.per_page);
    bits_flip(&pg->free);
    pg->free_count = a->geom.per_page;
    a->live_pages++;

    return render_atlas_take_slot(a, pi, 0U);
}

void render_atlas_slot_free(struct render_atlas *a, render_atlas_slot slot)
{
    if (!a || slot == render_atlas_slot_nil) return;

    size_t page_ix = 0;
    uint32_t slot_ix = 0;
    render_atlas_decode_slot(a, slot, &page_ix, &slot_ix);

    struct render_atlas_page *pg = &a->pages.v[page_ix];
    bits_set(&pg->free, slot_ix);
    pg->free_count++;
    a->used_slots--;

    // Reclaim completely empty pages while keeping at most one warm page.
    if (pg->free_count == a->geom.per_page && a->live_pages > 1) {
        render_tex_free(pg->tex);
        pg->tex = 0;
        a->live_pages--;
    }
}

void render_atlas_slot_upload(
        struct render_atlas *a, render_atlas_slot slot, const void *px)
{
    if (!a || slot == render_atlas_slot_nil || !px) return;

    size_t page_ix = 0;
    uint32_t slot_ix = 0;
    render_atlas_decode_slot(a, slot, &page_ix, &slot_ix);

    uint32_t col = slot_ix % a->geom.cols;
    uint32_t row = slot_ix / a->geom.cols;
    switch (a->fmt)
    {
    case render_atlas_fmt_r8: {
        render_tex_r8_update(
                a->pages.v[page_ix].tex,
                col * a->geom.slot, row * a->geom.slot,
                a->geom.slot, a->geom.slot, px);
        break;
    }
    default: { assert(false); break; }
    }
}

struct render_atlas_view render_atlas_slot_view(
        const struct render_atlas *a, render_atlas_slot slot)
{
    if (!a || slot == render_atlas_slot_nil)
        return (struct render_atlas_view) {0};

    size_t page_ix = 0;
    uint32_t slot_ix = 0;
    render_atlas_decode_slot(a, slot, &page_ix, &slot_ix);

    uint32_t col = slot_ix % a->geom.cols;
    uint32_t row = slot_ix / a->geom.cols;
    uint32_t inner = a->geom.slot - 2U * a->geom.pad;
    return (struct render_atlas_view) {
        .tex = a->pages.v[page_ix].tex,
        .rect = make_rect(
                (unit) (col * a->geom.slot + a->geom.pad),
                (unit) (row * a->geom.slot + a->geom.pad),
                (unit) inner, (unit) inner),
    };
}

size_t render_atlas_page_count(const struct render_atlas *a)
{
    return a ? a->live_pages : 0;
}

size_t render_atlas_slot_count(const struct render_atlas *a)
{
    return a ? a->used_slots : 0;
}

size_t render_atlas_vram_bytes(const struct render_atlas *a)
{
    if (!a) return 0;
    return a->live_pages * (size_t) a->geom.page * (size_t) a->geom.page
        * render_atlas_bpp(a->fmt);
}
