/* types.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// ids & limits
// -----------------------------------------------------------------------------

struct str map_kind_str(enum map_kind kind)
{
    static const struct str names[map_kind_len] = {
        [map_kind_nil]     = str_lit("nil"),
        [map_kind_level]   = str_lit("level"),
        [map_kind_layer]   = str_lit("layer"),
        [map_kind_area]    = str_lit("area"),
        [map_kind_brush]   = str_lit("brush"),
        [map_kind_path]    = str_lit("path"),
        [map_kind_wall]    = str_lit("wall"),
        [map_kind_portal]  = str_lit("portal"),
        [map_kind_object]  = str_lit("object"),
        [map_kind_group]   = str_lit("group"),
        [map_kind_text]    = str_lit("text"),
        [map_kind_light]   = str_lit("light"),
        [map_kind_area_op] = str_lit("area_op"),
    };
    return kind < map_kind_len ? names[kind] : str_lit("?");
}

enum map_kind map_kind_parse(struct str s)
{
    if (!s.len) return map_kind_nil;
    for (enum map_kind k = 1; k < map_kind_len; ++k) {
        if (str_eq_ci(s, map_kind_str(k)))
            return k;
    }
    return map_kind_nil;
}


// -----------------------------------------------------------------------------
// asset ref
// -----------------------------------------------------------------------------

void map_asset_ref_set(
        struct map_asset_ref *ref, struct str uri, uint32_t w, uint32_t h)
{
    assert(ref);
    if (!uri.len) {
        map_asset_ref_clear(ref);
        return;
    }

    locus_cleanup(strbuf_free) struct strbuf copy = {0};
    uri = strbuf_unalias(&ref->uri, uri, &copy);

    ref->asset_id = map_asset_uri_id(uri);
    strbuf_set(&ref->uri, uri);
    ref->w = w;
    ref->h = h;
}

void map_asset_ref_copy(struct map_asset_ref *dst, const struct map_asset_ref *src)
{
    assert(dst && src);
    if (dst == src) return;

    dst->asset_id = src->asset_id;
    strbuf_set(&dst->uri, strbuf_str(&src->uri));
    dst->w = src->w;
    dst->h = src->h;
}

void map_asset_ref_clear(struct map_asset_ref *ref)
{
    assert(ref);
    ref->asset_id = 0;
    strbuf_clear(&ref->uri);
    ref->w = 0;
    ref->h = 0;
}

void map_asset_ref_free(struct map_asset_ref *ref)
{
    if (!ref) return;
    strbuf_free(&ref->uri);
    *ref = (struct map_asset_ref) {0};
}

bool map_asset_ref_eq(const struct map_asset_ref *a, const struct map_asset_ref *b)
{
    assert(a && b);
    return a->asset_id == b->asset_id
        && a->w == b->w && a->h == b->h
        && str_eq(strbuf_str(&a->uri), strbuf_str(&b->uri));
}
