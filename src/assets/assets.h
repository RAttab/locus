/* assets.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// id & enum helpers
// -----------------------------------------------------------------------------

[[nodiscard]] asset_id assets_uri_id(struct str uri);

struct str asset_kind_str(enum asset_kind);
struct str asset_kind_label(enum asset_kind);
enum asset_kind asset_kind_parse(struct str);
struct str asset_link_kind_str(enum asset_link_kind);


// -----------------------------------------------------------------------------
// options, info, & query types
// -----------------------------------------------------------------------------

struct assets_query_opts
{
    struct str text;         // Supports multi-token, #tag, @pack, -exclude
    enum asset_kind kind;    // asset_kind_nil -> all (within kind_mask if non-zero)
    uint32_t kind_mask;      // 0 -> unrestricted; else bitmask of asset_kind_bit()
    struct str pack_id;      // str_nil() -> all packs/roots
    const struct str *packs; // Optional multi-pack union (OR) filter (unioned with `pack_id` if both set)
    size_t packs_len;
    struct str tag;          // str_nil() -> all tags
    const struct str *tags;  // Optional multi-tag union (OR) filter (unioned with `tag` if both set)
    size_t tags_len;
    bool colorable_only;
    bool favorites_only;
    bool include_wall_ends;
    float fuzzy_threshold;   // 0 -> assets_fuzzy_default; [0.5..1.0] min OSA word similarity (1.0 = exact/substr)
    enum assets_sort sort;
};

struct assets_info
{
    asset_id id;
    struct str uri;
    struct str name;
    struct str rel_path;
    struct str disk_path;
    struct { struct str id, name, author; } pack;
    uint32_t w, h;
    enum asset_kind kind;
    enum asset_flags flags;
    bool favorite;
    struct assets_color_override color_override;
};

struct assets_pack_info
{
    struct str pack_id;
    struct str name;
    struct str author;
    struct str version;
    struct str disk_path;
    uint32_t entry_count;
    bool is_pack_file;
    bool disabled;
    struct assets_color_override color_override;
};

struct assets_embed_link
{
    enum asset_link_kind kind;
    struct str target_uri;
};

struct assets_embed_entry
{
    struct str uri;
    enum asset_kind kind;
    enum asset_flags flags;
    uint32_t w, h;
    struct assets_color_override color_override;
    const struct assets_embed_link *links;
    size_t links_len;
    const uint8_t *bytes;
    size_t bytes_len;
};

struct assets_query_res
{
    arr(uint32_t) indices;
    arr(asset_id) ids;
    struct htable id_to_pos; // asset_id -> result position + 1 (O(1) selection lookup)
    uint32_t total_active;
};


// -----------------------------------------------------------------------------
// db lifecycle, polling, & scanning
// -----------------------------------------------------------------------------

void assets_db_free(struct assets_db *);
locus_alloc(assets_db_free) struct assets_db *assets_db_alloc(struct assets_db_opts);

// Frame pump (uploads bounded GL textures & swaps finished scan snapshot)
bool assets_db_poll(struct assets_db *);
void assets_db_frame_end(struct assets_db *);
bool assets_db_pending(const struct assets_db *);
bool assets_db_canvas_pending(const struct assets_db *);
uint32_t assets_db_gen(const struct assets_db *);
uint64_t assets_db_tex_gen(const struct assets_db *);
uint64_t assets_db_canvas_tex_gen(const struct assets_db *);

// Scanning & progress
void assets_db_scan_async(struct assets_db *);
bool assets_db_scan_sync(struct assets_db *);
bool assets_db_rescan_prefabs(struct assets_db *);
bool assets_db_delete_prefab(struct assets_db *, asset_id);
struct assets_progress assets_db_progress(const struct assets_db *);


// -----------------------------------------------------------------------------
// query & metadata
// -----------------------------------------------------------------------------

void assets_query_res_free(struct assets_query_res *);

void assets_catalog_query(
        const struct assets_catalog *,
        const struct assets_cfg *,
        struct assets_query_opts,
        struct assets_query_res *out);
void assets_catalog_matching_tags(
        const struct assets_catalog *,
        const struct assets_cfg *,
        struct assets_query_opts,
        strbuf_arr *out);
void assets_catalog_matching_packs(
        const struct assets_catalog *,
        const struct assets_cfg *,
        struct assets_query_opts,
        strbuf_arr *out);

// Borrowed struct str slices remain valid until next assets_db_poll/scan/free.
void assets_query(const struct assets_db *, struct assets_query_opts, struct assets_query_res *out);
void assets_db_matching_tags(
        const struct assets_db *, struct assets_query_opts opts, strbuf_arr *out);
void assets_db_matching_packs(
        const struct assets_db *, struct assets_query_opts opts, strbuf_arr *out);
size_t assets_db_result_count(const struct assets_query_res *);
asset_id assets_db_result_id(const struct assets_query_res *, size_t pos);
size_t assets_db_result_pos(const struct assets_query_res *, asset_id); // SIZE_MAX if absent

bool assets_db_info(const struct assets_db *, asset_id, struct assets_info *out);
bool assets_db_has_tag(const struct assets_db *, asset_id, struct str tag);
size_t assets_db_user_tags(const struct assets_db *, asset_id, struct str *out, size_t cap);
size_t assets_db_asset_tags(
        const struct assets_db *, asset_id, struct str *out, size_t cap, bool *out_user_flags);
size_t assets_db_links(
        const struct assets_db *, asset_id, struct assets_link *out, size_t cap);
size_t assets_db_pack_count(const struct assets_db *);
bool assets_db_pack_at(const struct assets_db *, size_t ix, struct assets_pack_info *out);
size_t assets_db_tag_count(const struct assets_db *);
struct str assets_db_tag_at(const struct assets_db *, size_t ix);

void assets_db_set_embeds(
        struct assets_db *, const struct assets_embed_entry *entries, size_t len);
void assets_db_clear_embeds(struct assets_db *);
[[nodiscard]] bool assets_db_read_raw(const struct assets_db *, asset_id, u8_arr *out);
[[nodiscard]] bool assets_db_find_by_rel(
        const struct assets_db *, struct str pack_id, struct str rel_path,
        struct assets_info *out);


// -----------------------------------------------------------------------------
// config & user mutations
// -----------------------------------------------------------------------------

const struct assets_cfg *assets_db_cfg(const struct assets_db *);
struct str assets_db_prefabs_dir(const struct assets_db *);
struct str assets_db_find_root_by_path(const struct assets_db *, struct str path);
bool assets_db_add_root(struct assets_db *, struct str path, enum asset_kind default_kind);
bool assets_db_remove_root(struct assets_db *, struct str id);
bool assets_db_set_root_kind(struct assets_db *, struct str id, enum asset_kind kind);
bool assets_db_set_pack_disabled(struct assets_db *, struct str pack_id, bool disabled);
bool assets_db_toggle_favorite(struct assets_db *, asset_id);
bool assets_db_is_favorite_pack(const struct assets_db *, struct str pack_id);
bool assets_db_toggle_favorite_pack(struct assets_db *, struct str pack_id);
bool assets_db_is_favorite_tag(const struct assets_db *, struct str tag);
bool assets_db_toggle_favorite_tag(struct assets_db *, struct str tag);
bool assets_db_set_user_tags(
        struct assets_db *, asset_id, const struct str *tags, size_t len);
void assets_db_set_tile_size(struct assets_db *, unit tile_size);
void assets_db_set_ui_cfg(struct assets_db *, const struct assets_ui_cfg *);
void assets_db_set_ui_profile(
        struct assets_db *, struct str context, const struct assets_ui_cfg *);
void assets_db_flush_cfg(struct assets_db *);


// -----------------------------------------------------------------------------
// GPU texture caches (main thread only)
// -----------------------------------------------------------------------------

struct assets_cache_stats
{
    uint64_t bytes; // total bytes on disk under <cache_dir>/thumbs
    size_t files;   // number of cached thumbnail files on disk
};

struct assets_gpu_stats // style: flat
{
    struct { size_t used, budget, working_set; uint32_t count; } canvas;
    struct { size_t used, budget; uint32_t count; } thumbs;
    struct { size_t used, budget; uint32_t count; } previews;
    uint32_t canvas_max_px;
    bool auto_budget;
    bool over_budget;
};

struct assets_export_guard { struct assets_db *db; };

// Pass viewport_gen == 0 for secondary UI callers (slots, tree icons, canvas fallbacks)
// so they never cancel or evict the main asset browser's viewport_gen > 0 requests.
struct assets_tex assets_db_thumb_get(struct assets_db *, asset_id, uint32_t viewport_gen);
struct assets_tex assets_db_preview_get(struct assets_db *, asset_id);
// Canvas texture LRU (tier-scaled max_px, VRAM byte-budgeted, kind-derived GL wrap modes):
//   floor -> (repeat, repeat); path/wall -> (repeat, clamp); portal/object/light -> (clamp, clamp).
// Falls back to thumb (when available) with .pending == true while decoding on high-priority workers.
struct assets_tex assets_db_tex_get(struct assets_db *, asset_id);
// Non-enqueuing, non-LRU-promoting lookup for already-resident canvas/thumb textures.
struct assets_tex assets_db_tex_peek(const struct assets_db *, asset_id);
void assets_db_set_gpu_policy(struct assets_db *, uint32_t budget_mb, uint32_t canvas_max_px);
// Updates canvas LRU VRAM byte budget live and evicts LRU tail entries if over budget.
void assets_db_set_canvas_budget(struct assets_db *, size_t bytes);
struct assets_gpu_stats assets_db_gpu_stats(const struct assets_db *);

struct assets_export_guard assets_db_export_begin(struct assets_db *);
void assets_db_export_end(struct assets_export_guard *);
#define assets_export_scope(db_)                                                \
    locus_cleanup(assets_db_export_end)                                         \
    struct assets_export_guard locus_unique(exp_guard) =                        \
        assets_db_export_begin(db_)

bool assets_db_decode_thumb_sync(struct assets_db *, asset_id, struct image *out);
struct assets_cache_stats assets_db_thumb_cache_stats(const struct assets_db *);
bool assets_db_thumb_cache_clear(struct assets_db *);
