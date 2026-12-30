/* index.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// on-disk binary records
// -----------------------------------------------------------------------------

constexpr uint32_t assets_idx_magic = 0x4C414958U; // "LAIX"
constexpr uint32_t assets_idx_version = 1U;

struct assets_str_ref { uint32_t off, len; };
struct assets_range   { uint32_t off, len; };

struct assets_idx_hdr
{
    uint32_t magic;
    uint32_t version;
    uint64_t file_size;
    uint64_t payload_hash;
    struct assets_range sources;
    struct assets_range packs;
    struct assets_range entries;
    struct assets_range tags;
    struct assets_range asset_tags;
    struct assets_range links;
    struct assets_range pool;
};
static_assert(sizeof(struct assets_idx_hdr) == 80);
static_assert(sizeof(struct assets_idx_hdr) % 8 == 0);

// On-disk POD records (explicit padding, 8-byte aligned sections, directly mmap-able)

struct assets_link
{
    asset_id target;
    enum asset_link_kind kind;
    locus_pad(7);
};
static_assert(sizeof(struct assets_link) == 16);

struct assets_pack_rec
{
    struct assets_str_ref pack_id;
    struct assets_str_ref name;
    struct assets_str_ref author;
    struct assets_str_ref version;
    struct assets_str_ref disk_path;
    struct { float min_redness, red_tolerance, min_saturation; } color;
    uint32_t root_ix;
    uint32_t entry_count;
    uint8_t has_color;
    uint8_t is_pack_file;
    locus_pad(2);
};
static_assert(sizeof(struct assets_pack_rec) == 64);

struct assets_source_stamp
{
    struct assets_str_ref path;
    uint64_t size;
    int64_t mtime;
    uint32_t pack_ix;
    struct { uint32_t start, count; } entries;
    uint8_t is_pack_file;
    locus_pad(3);
};
static_assert(sizeof(struct assets_source_stamp) == 40);

struct assets_entry_rec
{
    asset_id id;
    struct assets_str_ref uri;      // "dd:<pack_id>/<rel>" or "fs:<root_id>/<rel>"
    struct assets_str_ref name;     // Display stem
    struct assets_str_ref rel_path; // Pack/root-relative path
    struct assets_str_ref disk_path;
    struct { uint64_t off, size; } pck; // 0 when loose file
    uint32_t pack_ix;
    uint32_t w, h;
    struct { uint32_t off, len; } tags, links;
    enum asset_kind kind;
    enum asset_flags flags;
    locus_pad(2);
};
static_assert(sizeof(struct assets_entry_rec) == 88);


// -----------------------------------------------------------------------------
// catalog & builder
// -----------------------------------------------------------------------------

// Read-only catalog backed directly by mmap (mfile) or an aligned in-memory blob,
// augmented with in-memory acceleration indexes built on load.
struct assets_search_meta
{
    uint64_t name_mask; // bits 0..35: str_alnum_mask_ci(name); bits 56..63: max_word_len
    uint64_t rel_mask;  // bits 0..35: str_alnum_mask_ci(rel_path)
};

struct assets_catalog
{
    struct mfile map;    // Active when loaded from disk via assets_idx_open()
    struct strbuf owned; // Active when loaded from memory / in-memory scan

    // Zero-copy slices pointing directly into map.ptr (or owned.str)
    struct { const struct assets_source_stamp *v; uint32_t len; } sources;
    struct { const struct assets_pack_rec *v;     uint32_t len; } packs;
    struct { const struct assets_entry_rec *v;    uint32_t len; } entries;
    struct { const struct assets_str_ref *v;      uint32_t len; } tags;
    struct { const uint32_t *v;                   uint32_t len; } asset_tags;
    struct { const struct assets_link *v;         uint32_t len; } links;
    struct str pool;

    // Runtime acceleration indexes & overlays (in-memory only)
    struct htable by_id;                  // asset_id -> entry_ix + 1
    arr(struct assets_search_meta) search_meta;
    struct
    {
        struct htable by_id;              // pack_id str_hash -> pack_ix + 1
        struct bits disabled;             // Overlaid from assets.cfg (no mmap writes)
        bool has_dups;                    // True when multiple packs share a pack_id or hash
    } pack_idx;
    struct
    {
        struct htable by_name;            // lowercase tag str_hash -> tag_ix + 1
        arr(struct assets_range) ranges;  // tag_ix -> range in postings
        arr(uint32_t) postings;           // entry indices per tag
    } tag_idx;                            // Inverted CSR index
};

// Mutable builder used during scanning before emitting a binary assets.idx image
struct assets_catalog_builder
{
    arr(struct assets_source_stamp) sources;
    arr(struct assets_pack_rec) packs;
    arr(struct assets_entry_rec) entries;
    arr(struct assets_str_ref) tags;
    arr(uint32_t) asset_tags;
    arr(struct assets_link) links;
    struct strbuf pool;
    struct htable tag_map;
};

void assets_catalog_free(struct assets_catalog *);
void assets_catalog_builder_free(struct assets_catalog_builder *);
void assets_catalog_apply_cfg(struct assets_catalog *, const struct assets_cfg *);

[[nodiscard]] struct assets_str_ref assets_builder_add_str(
        struct assets_catalog_builder *, struct str s);
[[nodiscard]] uint32_t assets_builder_intern_tag(
        struct assets_catalog_builder *, struct str tag);

[[nodiscard]] static inline struct str assets_pool_str(
        struct str pool, struct assets_str_ref ref)
{
    if (!ref.len) return str_nil();
    assert(pool.str);
    assert(ref.off <= pool.len && ref.len <= pool.len - ref.off);
    return make_str(pool.str + ref.off, ref.len);
}

[[nodiscard]] static inline struct str assets_catalog_str(
        const struct assets_catalog *cat, struct assets_str_ref ref)
{
    assert(cat);
    return assets_pool_str(cat->pool, ref);
}

[[nodiscard]] static inline struct str assets_builder_str(
        const struct assets_catalog_builder *b, struct assets_str_ref ref)
{
    assert(b);
    return assets_pool_str(strbuf_str(&b->pool), ref);
}

[[nodiscard]] static inline bool assets_catalog_pack_disabled(
        const struct assets_catalog *cat, uint32_t pix)
{
    return cat && bits_has(&cat->pack_idx.disabled, pix);
}

[[nodiscard]] static inline struct str assets_catalog_entry_tag(
        const struct assets_catalog *cat, const struct assets_entry_rec *e, uint32_t ix)
{
    assert(cat && e && ix < e->tags.len);
    return assets_catalog_str(cat, cat->tags.v[cat->asset_tags.v[e->tags.off + ix]]);
}

[[nodiscard]] const struct assets_entry_rec *assets_catalog_find(
        const struct assets_catalog *, asset_id);
[[nodiscard]] uint32_t assets_catalog_find_pack(
        const struct assets_catalog *, struct str pack_id);
[[nodiscard]] uint32_t assets_catalog_find_tag(
        const struct assets_catalog *, struct str tag);

[[nodiscard]] bool assets_idx_encode(
        const struct assets_catalog_builder *, struct strbuf *out);
[[nodiscard]] bool assets_idx_save(
        const struct assets_catalog_builder *, struct str path);
[[nodiscard]] bool assets_idx_open(struct str path, struct assets_catalog *out);
[[nodiscard]] bool assets_idx_open_mem(
        const void *data, size_t len, struct assets_catalog *out);
