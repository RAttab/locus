/* types.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// ids & limits
// -----------------------------------------------------------------------------

struct str map_kind_str(enum map_kind kind)
{
    switch (kind)
    {
    case map_kind_nil:    { return str_lit("nil"); }
    case map_kind_level:  { return str_lit("level"); }
    case map_kind_layer:  { return str_lit("layer"); }
    case map_kind_area:   { return str_lit("area"); }
    case map_kind_brush:  { return str_lit("brush"); }
    case map_kind_path:   { return str_lit("path"); }
    case map_kind_wall:   { return str_lit("wall"); }
    case map_kind_portal: { return str_lit("portal"); }
    case map_kind_object: { return str_lit("object"); }
    case map_kind_group:  { return str_lit("group"); }
    case map_kind_text:   { return str_lit("text"); }
    case map_kind_light:  { return str_lit("light"); }
    default:              { return str_lit("?"); }
    }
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
