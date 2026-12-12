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
    uint32_t sources_off, sources_len;
    uint32_t packs_off, packs_len;
    uint32_t entries_off, entries_len;
    uint32_t tags_off, tags_len;
    uint32_t asset_tags_off, asset_tags_len;
    uint32_t links_off, links_len;
    uint32_t pool_off, pool_len;
};
static_assert(sizeof(struct assets_idx_hdr) == 80);
static_assert(sizeof(struct assets_idx_hdr) % 8 == 0);

// On-disk POD records (explicit padding, 8-byte aligned sections, directly mmap-able)

struct assets_link
{
    asset_id target;
    enum asset_link_kind kind;
    uint8_t _pad[7];
};
static_assert(sizeof(struct assets_link) == 16);

struct assets_pack_rec
{
    struct assets_str_ref pack_id;
    struct assets_str_ref name;
    struct assets_str_ref author;
    struct assets_str_ref version;
    struct assets_str_ref disk_path;
    float color_min_redness;
    float color_red_tolerance;
    float color_min_saturation;
    uint32_t root_ix;
    uint32_t entry_count;
    uint8_t color_enabled;
    uint8_t is_pack_file;
    uint8_t _pad[2];
};
static_assert(sizeof(struct assets_pack_rec) == 64);

struct assets_source_stamp
{
    struct assets_str_ref path;
    uint64_t size;
    int64_t mtime;
    uint32_t pack_ix;
    uint32_t entry_start, entry_count;
    uint8_t is_pack_file;
    uint8_t _pad[3];
};
static_assert(sizeof(struct assets_source_stamp) == 40);

struct assets_entry_rec
{
    asset_id id;
    struct assets_str_ref uri;      // "dd:<pack_id>/<rel>" or "fs:<root_id>/<rel>"
    struct assets_str_ref name;     // Display stem
    struct assets_str_ref rel_path; // Pack/root-relative path
    struct assets_str_ref disk_path;
    uint64_t pck_off, pck_size;     // 0 when loose file
    uint32_t pack_ix;
    uint32_t w, h;
    uint32_t tag_off, tag_len;
    uint32_t link_off, link_len;
    enum asset_kind kind;
    enum asset_flags flags;
    uint8_t _pad[2];
};
static_assert(sizeof(struct assets_entry_rec) == 88);


// -----------------------------------------------------------------------------
// catalog & builder
// -----------------------------------------------------------------------------

// Read-only catalog backed directly by mmap (mfile) or an aligned in-memory blob,
// augmented with in-memory acceleration indexes built on load.
struct assets_catalog
{
    struct mfile map;    // Active when loaded from disk via assets_idx_open()
    struct strbuf owned; // Active when loaded from memory / in-memory scan

    // Zero-copy slices pointing directly into map.ptr (or owned.str)
    const struct assets_source_stamp *sources; uint32_t sources_len;
    const struct assets_pack_rec *packs;       uint32_t packs_len;
    const struct assets_entry_rec *entries;    uint32_t entries_len;
    const struct assets_str_ref *tags;         uint32_t tags_len;
    const uint32_t *asset_tags;                uint32_t asset_tags_len;
    const struct assets_link *links;           uint32_t links_len;
    const char *pool;                          uint32_t pool_len;

    // Runtime acceleration indexes & overlays (in-memory only)
    struct htable by_id;                  // asset_id -> entry_ix + 1
    struct htable pack_by_id;             // pack_id str_hash -> pack_ix + 1
    struct htable tag_by_name;            // lowercase tag str_hash -> tag_ix + 1
    arr(struct assets_range) tag_ranges;  // tag_ix -> range in tag_postings
    arr(uint32_t) tag_postings;           // Inverted CSR index: entry indices per tag
    struct bits pack_disabled;            // Overlaid from assets.cfg (no mmap writes)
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

[[nodiscard]] static inline struct str assets_catalog_str(
        const struct assets_catalog *cat, struct assets_str_ref ref)
{
    if (!ref.len) return str_nil();
    assert(cat && cat->pool);
    assert(ref.off <= cat->pool_len && ref.len <= cat->pool_len - ref.off);
    return make_str(cat->pool + ref.off, ref.len);
}

[[nodiscard]] static inline struct str assets_builder_str(
        const struct assets_catalog_builder *b, struct assets_str_ref ref)
{
    if (!ref.len) return str_nil();
    assert(b && b->pool.str);
    assert(ref.off <= b->pool.len && ref.len <= b->pool.len - ref.off);
    return make_str(b->pool.str + ref.off, ref.len);
}

[[nodiscard]] static inline bool assets_catalog_pack_disabled(
        const struct assets_catalog *cat, uint32_t pix)
{
    return cat && bits_has(&cat->pack_disabled, pix);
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
