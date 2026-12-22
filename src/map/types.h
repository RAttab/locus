/* types.h
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// ids & limits
// -----------------------------------------------------------------------------

typedef uint64_t map_id;
typedef arr(map_id) map_id_arr;
constexpr map_id map_id_nil = 0;
constexpr uint64_t map_id_seq_mask = (1ULL << 56) - 1;
constexpr size_t map_name_max = 128;

[[nodiscard]] static inline bool map_valid_name(struct str name)
{
    return name.len > 0 && name.len <= map_name_max && !str_has_char(name, '\0');
}

[[nodiscard]] static inline bool map_valid_opt_name(struct str name)
{
    return name.len <= map_name_max && !str_has_char(name, '\0');
}

enum map_kind : uint8_t
{
    map_kind_nil = 0,
    map_kind_level,
    map_kind_layer,
    map_kind_area,
    map_kind_brush,
    map_kind_path,
    map_kind_wall,
    map_kind_portal,
    map_kind_object,
    map_kind_group,
    map_kind_text,
    map_kind_light,
    map_kind_area_op,
    map_kind_len,
};
static_assert(sizeof(enum map_kind) == 1);

[[nodiscard]] static inline map_id make_map_id(enum map_kind kind, uint64_t seq)
{
    assert(kind > map_kind_nil && kind < map_kind_len);
    assert(seq > 0 && seq <= map_id_seq_mask);
    return ((uint64_t) kind << 56) | seq;
}

[[nodiscard]] static inline enum map_kind map_id_kind(map_id id)
{
    uint8_t k = (uint8_t) (id >> 56);
    return k < map_kind_len ? (enum map_kind) k : map_kind_nil;
}

[[nodiscard]] static inline uint64_t map_id_seq(map_id id)
{
    return id & map_id_seq_mask;
}

struct str map_kind_str(enum map_kind);
enum map_kind map_kind_parse(struct str);


// -----------------------------------------------------------------------------
// asset ref (decoupled from assets.h / engine.h)
// -----------------------------------------------------------------------------

// Cached str_hash_key(uri) matches assets_uri_id() when non-empty; 0 = nil/none.
struct map_asset_ref
{
    uint64_t asset_id;
    struct strbuf uri;
    uint32_t w, h;
};

// Canonical asset authoring density (Dungeondraft standard: 256 px = 1 grid cell),
// decoupled from map print GridPPI so print resolution changes never rescale art.
constexpr double map_asset_ppc = 256.0;
constexpr double map_path_fallback_width = 0.5;
constexpr double map_wall_fallback_thickness = 0.25;
constexpr double map_portal_fallback_width = 1.0;
constexpr double map_portal_fallback_depth = 0.25;

[[nodiscard]] static inline double map_asset_natural_dim(uint32_t px, double fallback)
{
    return (px > 0) ? ((double) px / map_asset_ppc) : fallback;
}

[[nodiscard]] static inline double map_asset_tile_len(
        const struct map_asset_ref *asset, double width, double scale)
{
    if (asset && asset->w > 0 && asset->h > 0)
        return ((double) asset->w / map_asset_ppc) * scale;
    return width;
}

[[nodiscard]] static inline uint64_t map_asset_uri_id(struct str uri)
{
    return uri.len ? (uint64_t) str_hash_key(uri) : 0ULL;
}

void map_asset_ref_set(struct map_asset_ref *, struct str uri, uint32_t w, uint32_t h);
void map_asset_ref_copy(struct map_asset_ref *dst, const struct map_asset_ref *src);
void map_asset_ref_clear(struct map_asset_ref *);
void map_asset_ref_free(struct map_asset_ref *);
[[nodiscard]] bool map_asset_ref_eq(
        const struct map_asset_ref *, const struct map_asset_ref *);

[[nodiscard]] static inline bool map_asset_ref_valid(const struct map_asset_ref *ref)
{
    if (!ref) return false;
    struct str uri = strbuf_str(&ref->uri);
    if (str_has_char(uri, '\0')) return false;
    return ref->asset_id == map_asset_uri_id(uri);
}


// -----------------------------------------------------------------------------
// shared OBB & pose transform helpers
// -----------------------------------------------------------------------------

[[nodiscard]] static inline struct bbox map_bbox_invalid(void)
{
    return make_bbox(1.0, 1.0, -1.0, -1.0);
}

[[nodiscard]] static inline struct bbox map_obb_bounds(
        struct pt center, double w, double h, double angle)
{
    if (!pt_finite(center) || !f64_is_pos(w) || !f64_is_pos(h) || !isfinite(angle))
        return map_bbox_invalid();
    double hw = 0.5 * w;
    double hh = 0.5 * h;
    if (!f64_is_pos(hw) || !f64_is_pos(hh)) return map_bbox_invalid();
    double ca = fabs(cos(angle));
    double sa = fabs(sin(angle));
    double rx = hw * ca + hh * sa;
    double ry = hw * sa + hh * ca;
    struct bbox bb = make_bbox(center.x - rx, center.y - ry, center.x + rx, center.y + ry);
    return bbox_valid(bb) ? bb : map_bbox_invalid();
}

[[nodiscard]] static inline bool map_obb_contains(
        struct pt center, double w, double h, double angle, struct pt world, double tol)
{
    if (!pt_finite(center) || !f64_is_pos(w) || !f64_is_pos(h) || !isfinite(angle) ||
        !pt_finite(world) || !isfinite(tol) || tol < 0.0)
        return false;
    struct pt d = pt_sub(world, center);
    if (!pt_finite(d)) return false;
    double ca = cos(angle);
    double sa = sin(angle);
    struct pt ux = make_pt(ca, sa);
    struct pt uy = make_pt(-sa, ca);
    return fabs(pt_dot(d, ux)) <= 0.5 * w + tol && fabs(pt_dot(d, uy)) <= 0.5 * h + tol;
}

[[nodiscard]] static inline bool map_transform_pose(
        struct pt *pos, double *angle, struct pt pivot,
        double d_angle, double scale_factor)
{
    if (!pos || !angle || !pt_finite(*pos) || !isfinite(*angle) ||
        !pt_finite(pivot) || !isfinite(d_angle) || !f64_is_pos(scale_factor))
        return false;
    if (d_angle == 0.0 && scale_factor == 1.0) return true;

    struct pt rel = pt_sub(*pos, pivot);
    if (!pt_finite(rel)) return false;
    if (d_angle != 0.0) rel = pt_rot(rel, cos(d_angle), sin(d_angle));
    struct pt next_pos = pt_madd(pivot, rel, scale_factor);
    double next_angle = *angle + d_angle;
    if (!pt_finite(next_pos) || !isfinite(next_angle)) return false;

    *pos = next_pos;
    *angle = next_angle;
    return true;
}
