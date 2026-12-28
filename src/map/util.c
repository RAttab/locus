/* util.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// kind helpers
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


// -----------------------------------------------------------------------------
// deterministic procedural noise
// -----------------------------------------------------------------------------

static inline double map_noise_lattice_val(int64_t ix, int64_t iy)
{
    uint64_t h = (uint64_t) ix * 0x9E3779B185EBCA87ULL
               ^ (uint64_t) iy * 0xC2B2AE3D27D4EB4FULL
               ^ 0x165667B19E3779F9ULL;
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBULL;
    h ^= h >> 31;
    // Map top 53 bits to [-1.0, 1.0).
    return ((double) (h >> 11) * (1.0 / 9007199254740992.0)) * 2.0 - 1.0;
}

static double map_noise_value_1(double x, double y)
{
    if (!f64_all_finite(x, y)) return 0.0;
    // Wrap extreme coordinates outside exact int64 range so floor -> int64 never UBs.
    if (fabs(x) >= 1e15) x = fmod(x, 65536.0);
    if (fabs(y) >= 1e15) y = fmod(y, 65536.0);

    int64_t ix = (int64_t) floor(x);
    int64_t iy = (int64_t) floor(y);
    double fx = x - (double) ix;
    double fy = y - (double) iy;

    double ux = fx * fx * (3.0 - 2.0 * fx);
    double uy = fy * fy * (3.0 - 2.0 * fy);

    double v00 = map_noise_lattice_val(ix, iy);
    double v10 = map_noise_lattice_val(ix + 1, iy);
    double v01 = map_noise_lattice_val(ix, iy + 1);
    double v11 = map_noise_lattice_val(ix + 1, iy + 1);

    double vx0 = v00 + (v10 - v00) * ux;
    double vx1 = v01 + (v11 - v01) * ux;
    return vx0 + (vx1 - vx0) * uy;
}

double map_noise_fbm2(double x, double y)
{
    if (!f64_all_finite(x, y)) return 0.0;
    // Wrap extreme coordinates before octave 2 scaling so |x| >= DBL_MAX / 2 stays finite.
    if (fabs(x) >= 1e15) x = fmod(x, 65536.0);
    if (fabs(y) >= 1e15) y = fmod(y, 65536.0);
    double o1 = map_noise_value_1(x, y);
    // Offset octave 2 to prevent radial symmetry around (0, 0).
    double o2 = map_noise_value_1(x * 2.0 + 17.3, y * 2.0 - 31.7);
    return (2.0 / 3.0) * o1 + (1.0 / 3.0) * o2;
}
