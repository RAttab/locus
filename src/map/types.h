/* types.h
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// ids & limits
// -----------------------------------------------------------------------------

typedef uint64_t map_id;
constexpr map_id map_id_nil = 0;
constexpr uint64_t map_id_seq_mask = (1ULL << 56) - 1;
constexpr size_t map_name_max = 128;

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

[[nodiscard]] static inline uint64_t map_asset_uri_id(struct str uri)
{
    return uri.len ? (uint64_t) str_hash_key(uri) : 0ULL;
}

void map_asset_ref_set(struct map_asset_ref *, struct str uri, uint32_t w, uint32_t h);
void map_asset_ref_copy(struct map_asset_ref *dst, const struct map_asset_ref *src);
void map_asset_ref_clear(struct map_asset_ref *);
void map_asset_ref_free(struct map_asset_ref *);


// -----------------------------------------------------------------------------
// forward declarations
// -----------------------------------------------------------------------------

struct map_grid;
struct map_layer_def;
struct map_layer;
struct map_level;
struct map;
struct hist_tree;
