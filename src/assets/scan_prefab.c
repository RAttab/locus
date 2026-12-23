/* scan_prefab.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// prefab header & thumbnail parsing (zero map.h dependency)
// -----------------------------------------------------------------------------

constexpr uint32_t scan_prefab_version = 1;

struct scan_prefab_meta
{
    uint32_t version;
    locus_pad(4);
    struct { double w, h; } dim;
    struct strbuf name;
    strbuf_arr tags;
};

static void scan_prefab_meta_free(struct scan_prefab_meta *meta)
{
    if (!meta) return;
    strbuf_free(&meta->name);
    strbuf_arr_free(&meta->tags);
    *meta = (struct scan_prefab_meta) {0};
}

static struct reader *scan_prefab_open_mem(
        struct config *cfg, struct str name, struct str src, struct strbuf *nbuf)
{
    if (!src.len || !src.str || src.len > scan_meta_max_bytes) return nullptr;
    strbuf_clear(nbuf);
    if (name.len) strbuf_set(nbuf, name);

    const char *cname = nbuf->len ? strbuf_cstr(nbuf) : "<prefab>";
    struct reader *in = config_read_mem(cfg, cname, src.str, src.len);
    if (!in) return nullptr;
    token_init_err(&in->tok, cname, src.str, src.len, nullptr, nullptr);

    struct str root = {0};
    if (!reader_next_form(in, &root) || !str_eq(root, str_lit("prefab")))
        return nullptr;
    return in;
}

static bool scan_prefab_r_tags(struct reader *in, strbuf_arr *tags)
{
    strbuf_arr_free(tags);
    while (reader_more(in)) {
        locus_cleanup(strbuf_free) struct strbuf tag = {0};
        if (!reader_str(in, &tag)) return false;
        struct str t = str_trim(strbuf_str(&tag));
        if (!t.len || str_has_char(t, '\0')) continue;
        (void) strbuf_arr_push_unique(tags, t, true);
    }
    return reader_ok(in) && reader_close(in);
}

static bool scan_prefab_r_meta_field(
        struct reader *in, struct str key,
        struct scan_prefab_meta *meta, bool *has_dim)
{
    if (str_eq(key, str_lit("version"))) {
        uint64_t v = 0;
        if (!reader_u64(in, &v) || !reader_close(in) ||
            v == 0 || v > scan_prefab_version)
            return false;
        meta->version = (uint32_t) v;
        return true;
    }
    if (str_eq(key, str_lit("name"))) {
        if (!reader_str(in, &meta->name) || !reader_close(in)) return false;
        return !str_has_char(strbuf_str(&meta->name), '\0');
    }
    if (str_eq(key, str_lit("tags")))
        return scan_prefab_r_tags(in, &meta->tags);
    if (str_eq(key, str_lit("dim"))) {
        double w = 0.0, h = 0.0;
        if (!reader_f64(in, &w) || !reader_f64(in, &h) || !reader_close(in))
            return false;
        if (!isfinite(w) || !isfinite(h) || w < 0.0 || h < 0.0) return false;
        meta->dim.w = w;
        meta->dim.h = h;
        *has_dim = true;
        return true;
    }
    return false;
}

static bool scan_prefab_probe_mem(
        struct str name, struct str src, struct scan_prefab_meta *out_meta)
{
    if (!out_meta) return false;
    scan_prefab_meta_free(out_meta);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = scan_prefab_open_mem(&cfg, name, src, &nbuf);
    if (!in) return false;

    locus_cleanup(scan_prefab_meta_free) struct scan_prefab_meta meta = {0};
    bool has_dim = false;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("version")) || str_eq(key, str_lit("name")) ||
            str_eq(key, str_lit("tags")) || str_eq(key, str_lit("dim")))
        {
            if (!scan_prefab_r_meta_field(in, key, &meta, &has_dim))
                return false;
        }
        else if (str_eq(key, str_lit("thumb")) || str_eq(key, str_lit("items"))) {
            if (!reader_skip_rest(in) || !reader_close(in)) return false;
        }
        else {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in) || !reader_peek_eof(in)) return false;
    if (meta.version == 0 || !has_dim) return false;

    *out_meta = meta;
    meta = (struct scan_prefab_meta) {0};
    return true;
}

static bool assets_prefab_read_thumb_mem(
        struct str name, struct str src, u8_arr *out_webp)
{
    if (!out_webp) return false;
    arr_clear(out_webp);

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = {0};
    struct reader *in = scan_prefab_open_mem(&cfg, name, src, &nbuf);
    if (!in) return false;

    uint32_t ver = 0;
    locus_cleanup(arr_cleanup) u8_arr webp = {0};
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("version"))) {
            uint64_t v = 0;
            if (!reader_u64(in, &v) || !reader_close(in) ||
                v == 0 || v > scan_prefab_version)
                return false;
            ver = (uint32_t) v;
        }
        else if (str_eq(key, str_lit("thumb"))) {
            locus_cleanup(strbuf_free) struct strbuf b64 = {0};
            if (!reader_str(in, &b64) || !reader_close(in)) return false;
            arr_clear(&webp);
            if (!strbuf_empty(&b64) && !b64_decode(strbuf_str(&b64), &webp))
                return false;
        }
        else if (str_eq(key, str_lit("name")) || str_eq(key, str_lit("tags")) ||
                 str_eq(key, str_lit("dim")) || str_eq(key, str_lit("items")))
        {
            if (!reader_skip_rest(in) || !reader_close(in)) return false;
        }
        else {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in) || !reader_peek_eof(in) || ver == 0)
        return false;

    *out_webp = webp;
    webp = (u8_arr) {0};
    return true;
}

static uint32_t scan_prefab_dim_px(double cells)
{
    if (!isfinite(cells) || cells <= 0.0) return 1U;
    double px = cells * 256.0;
    if (px >= (double) image_dim_max) return image_dim_max;
    long r = lround(px);
    return (uint32_t) locus_bound(r, 1L, (long) image_dim_max);
}
