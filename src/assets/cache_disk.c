/* cache_disk.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// disk cache & CPU decode
// -----------------------------------------------------------------------------

constexpr uint8_t cache_webp_quality = 85;

struct cache_src
{
    asset_id id;
    struct str disk_path;
    struct { uint64_t off, size; } pck;
    struct { const uint8_t *ptr; size_t len; } embed;
    enum asset_kind kind;
    enum asset_flags flags;
    uint32_t w, h;
    bool is_embed;
};

static bool cache_thumbs_dir(struct str cache_dir, struct strbuf *out)
{
    strbuf_clear(out);
    if (str_empty(cache_dir)) return false;
    path_join(out, cache_dir, str_lit("thumbs"));
    return true;
}

static bool cache_thumb_path(struct str cache_dir, asset_id id, struct strbuf *out)
{
    if (id == asset_id_nil || !cache_thumbs_dir(cache_dir, out)) {
        strbuf_clear(out);
        return false;
    }
    strbuf_fmt(out, "/%02x/%016llx.webp",
            (unsigned) ((id >> 56) & 0xFFU), (unsigned long long) id);
    return true;
}

static bool cache_save_thumb_webp(struct str cache_path, const struct image *thumb)
{
    if (str_empty(cache_path) || !thumb || image_is_nil(*thumb)) return false;

    bool saved = false;
    struct image_buf webp = image_encode(thumb, (struct image_opts) {
        .format = image_format_webp,
        .quality = cache_webp_quality,
    });
    if (webp.data && webp.len && dir_create_all(path_parent(cache_path)))
        saved = file_write_atomic(cache_path, webp.data, webp.len, false);
    image_buf_free(&webp);
    return saved;
}

static void cache_thumb_bounds(
        enum asset_kind kind, enum asset_flags flags,
        uint32_t *out_w, uint32_t *out_h)
{
    bool strip = (kind == asset_kind_path) ||
        (kind == asset_kind_wall && !(flags & asset_flag_wall_end));
    *out_w = strip ? assets_thumb_strip_w : assets_thumb_px;
    *out_h = assets_thumb_px;
}

static struct image cache_decode_scaled(
        const struct cache_src *src, uint32_t max_w, uint32_t max_h,
        bool *out_full_res)
{
    if (out_full_res) *out_full_res = false;

    locus_cleanup(image_free) struct image img = {0};
    if (src->is_embed) {
        if (!src->embed.ptr || !src->embed.len) return (struct image) {0};
        img = image_decode(src->embed.ptr, src->embed.len);
    }
    else {
        if (str_empty(src->disk_path)) return (struct image) {0};
        locus_cleanup(mfile_close) struct mfile mf = mfile_open(src->disk_path);
        if (mfile_is_nil(mf)) return (struct image) {0};

        if (src->kind == asset_kind_prefab) {
            locus_cleanup(arr_cleanup) u8_arr webp = {0};
            if (!assets_prefab_read_thumb_mem(src->disk_path, mfile_str(mf), &webp) || !webp.len)
                return (struct image) {0};
            img = image_decode(webp.v, webp.len);
        }
        else {
            const void *data = mf.ptr;
            size_t len = mf.len;
            if (src->flags & asset_flag_from_pack) {
                if (src->pck.size > mf.len || src->pck.off > mf.len - src->pck.size ||
                    src->pck.size > file_read_default_max)
                    return (struct image) {0};
                data = mf.ptr + src->pck.off;
                len = (size_t) src->pck.size;
            }
            img = image_decode(data, len);
        }
    }

    if (image_is_nil(img)) return (struct image) {0};
    if (img.w <= max_w && img.h <= max_h) {
        if (out_full_res) *out_full_res = true;
        struct image out = img;
        img = (struct image) {0};
        return out;
    }

    return image_downscale(&img, max_w, max_h);
}

static bool cache_thumb_vgen_current(const locus_atomic uint64_t *vgen_state, uint32_t vgen)
{
    if (!vgen_state || vgen == 0U) return true;
    uint32_t cur = (uint32_t) (atomic_load_explicit(vgen_state, memory_order_acquire) >> 32);
    return cur == vgen;
}

static struct image cache_decode_thumb(
        struct str cache_dir, const struct cache_src *src,
        bool read_only, const locus_atomic uint64_t *vgen_state, uint32_t vgen,
        bool *out_saved)
{
    if (out_saved) *out_saved = false;
    uint32_t max_w = assets_thumb_px, max_h = assets_thumb_px;
    cache_thumb_bounds(src->kind, src->flags, &max_w, &max_h);

    if (src->is_embed)
        return cache_decode_scaled(src, max_w, max_h, nullptr);

    uint32_t want_w = 0, want_h = 0;
    if (src->w > 0 && src->h > 0)
        image_fit_size(src->w, src->h, max_w, max_h, &want_w, &want_h);

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    struct image fallback = {0};
    if (cache_thumb_path(cache_dir, src->id, &cpath) && file_exists(strbuf_str(&cpath))) {
        struct image cached = image_load(strbuf_str(&cpath));
        if (!image_is_nil(cached)) {
            bool stale = (want_w > assets_thumb_px && cached.w < want_w);
            if (!stale) return cached;
            fallback = cached;
        }
    }

    struct image thumb = cache_decode_scaled(src, max_w, max_h, nullptr);
    if (image_is_nil(thumb)) return fallback;

    image_free(&fallback);
    if (!read_only && !strbuf_empty(&cpath) && cache_thumb_vgen_current(vgen_state, vgen)) {
        bool saved = cache_save_thumb_webp(strbuf_str(&cpath), &thumb);
        if (out_saved) *out_saved = saved;
    }
    return thumb;
}

static enum dir_walk_ctrl cache_stats_walk(const struct dir_walk_entry *e, void *raw)
{
    struct assets_cache_stats *st = raw;
    if (e->info.is_file && !e->info.is_symlink) {
        st->files++;
        st->bytes = u64_saturate_add(st->bytes, e->info.size);
    }
    return dir_walk_continue;
}

static struct assets_cache_stats cache_disk_stats(struct str cache_dir)
{
    struct assets_cache_stats st = {0};
    locus_cleanup(strbuf_free) struct strbuf thumbs_dir = {0};
    if (!cache_thumbs_dir(cache_dir, &thumbs_dir)) return st;
    if (!path_is_dir(strbuf_str(&thumbs_dir))) return st;

    struct dir_walk_opts opts = { .show_hidden = true, .max_depth = 4 };
    (void) dir_walk(strbuf_str(&thumbs_dir), opts, cache_stats_walk, &st);
    return st;
}

struct cache_clear_lists
{
    strbuf_arr files;
    strbuf_arr dirs;
};

static enum dir_walk_ctrl cache_clear_walk(const struct dir_walk_entry *e, void *raw)
{
    struct cache_clear_lists *lists = raw;
    strbuf_arr *dst = (e->info.is_dir && !e->info.is_symlink) ? &lists->dirs : &lists->files;
    arr_push(dst, strbuf_from(e->path));
    return dir_walk_continue;
}

static bool cache_disk_clear_thumbs(struct str cache_dir)
{
    locus_cleanup(strbuf_free) struct strbuf thumbs_dir = {0};
    if (!cache_thumbs_dir(cache_dir, &thumbs_dir)) return true;
    if (!path_is_dir(strbuf_str(&thumbs_dir))) return true;

    struct cache_clear_lists lists = {0};
    struct dir_walk_opts opts = { .show_hidden = true, .max_depth = 4 };
    bool ok = dir_walk(strbuf_str(&thumbs_dir), opts, cache_clear_walk, &lists);

    for (size_t i = 0; i < lists.files.len; ++i) {
        if (!file_remove(strbuf_str(&lists.files.v[i])) && errno != ENOENT)
            ok = false;
    }
    for (size_t i = lists.dirs.len; i-- > 0; ) {
        if (!dir_remove(strbuf_str(&lists.dirs.v[i])) && errno != ENOENT)
            ok = false;
    }
    if (!dir_remove(strbuf_str(&thumbs_dir)) && errno != ENOENT)
        ok = false;

    strbuf_arr_free(&lists.files);
    strbuf_arr_free(&lists.dirs);
    return ok;
}
