/* assets.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// query types
// -----------------------------------------------------------------------------

struct assets_query_opts
{
    struct str text;       // Supports multi-token, #tag, @pack, -exclude
    enum asset_kind kind;  // asset_kind_nil -> all
    struct str pack_id;    // str_nil() -> all packs/roots
    struct str tag;        // str_nil() -> all tags
    bool colorable_only;
    bool favorites_only;
    enum assets_sort sort;
};

struct assets_query_res
{
    arr(uint32_t) indices;
    arr(asset_id) ids;
    struct htable id_to_pos; // asset_id -> result position + 1 (O(1) selection lookup)
    uint32_t total_active;
};


// -----------------------------------------------------------------------------
// query API
// -----------------------------------------------------------------------------

void assets_query_res_free(struct assets_query_res *);

void assets_catalog_query(
        const struct assets_catalog *,
        const struct assets_cfg *,
        struct assets_query_opts,
        struct assets_query_res *out);

size_t assets_db_result_count(const struct assets_query_res *);
asset_id assets_db_result_id(const struct assets_query_res *, size_t pos);
size_t assets_db_result_pos(const struct assets_query_res *, asset_id);
