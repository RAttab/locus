/* types.h
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants & format enums
// -----------------------------------------------------------------------------

constexpr uint32_t io_locus_version = 1;
constexpr uint32_t io_locus_thumb_px = 384;
constexpr uint32_t io_prefab_version = 2;
constexpr uint32_t io_prefab_thumb_px = 256;
constexpr size_t io_prefab_max_bytes = 16U << 20;
constexpr size_t io_locus_max_bytes = 256U << 20;
constexpr size_t io_dd_max_bytes = 128U << 20;

enum io_format : uint8_t
{
    io_format_nil = 0,
    io_format_locus,
    io_format_dd_map,
    io_format_prefab,
    io_format_len,
};
static_assert(sizeof(enum io_format) == 1);

enum io_warn_kind : uint8_t
{
    io_warn_general = 0,
    io_warn_unknown_form,
    io_warn_missing_asset,
    io_warn_unsupported_feature,
    io_warn_lossy_export,
};
static_assert(sizeof(enum io_warn_kind) == 1);


// -----------------------------------------------------------------------------
// report & warnings
// -----------------------------------------------------------------------------

struct io_warn
{
    enum io_warn_kind kind;
    locus_pad(3);
    uint32_t count;
    struct strbuf msg;
};
typedef arr(struct io_warn) io_warn_arr;

struct io_report
{
    io_warn_arr warns;
    struct strbuf err;
    uint32_t skipped_forms;
    uint32_t missing_assets;
};

void io_report_free(struct io_report *);
void io_report_set_err(struct io_report *, struct str msg);
void io_report_warn(
        struct io_report *, enum io_warn_kind, uint32_t count, struct str msg);
[[nodiscard]] uint32_t io_report_warn_count(const struct io_report *);


// -----------------------------------------------------------------------------
// embedded assets & resolver
// -----------------------------------------------------------------------------

struct io_embed_link
{
    uint8_t kind;
    locus_pad(7);
    struct strbuf target_uri;
};
typedef arr(struct io_embed_link) io_embed_link_arr;

struct io_embed_asset
{
    struct strbuf uri;
    uint8_t kind;
    uint8_t flags;
    locus_pad(2);
    uint32_t w, h;
    struct
    {
        bool enabled;
        float min_redness, red_tolerance, min_saturation;
    } color_override;
    io_embed_link_arr links;
    u8_arr bytes;
};
typedef arr(struct io_embed_asset) io_embed_asset_arr;

struct io_asset_pack_meta
{
    struct str id, name, author, version;
    struct
    {
        bool enabled;
        float min_redness, red_tolerance, min_saturation;
    } color_override;
};

struct io_asset_resolver
{
    void *ctx;
    bool (*read_asset)(void *ctx, struct str uri, struct io_embed_asset *out);
    bool (*resolve_dd)(
            void *ctx, struct str pack_id, struct str rel_path,
            struct strbuf *out_uri, uint32_t *out_w, uint32_t *out_h);
    bool (*pack_meta)(void *ctx, struct str pack_id, struct io_asset_pack_meta *out);
};

void io_embed_asset_free(struct io_embed_asset *);
[[nodiscard]] struct io_embed_asset io_embed_asset_clone(const struct io_embed_asset *);
void io_embed_asset_arr_free(io_embed_asset_arr *);

[[nodiscard]] enum io_format io_detect_ext(struct str path);

typedef bool (*io_tile_render_fn)(
        void *ctx, const struct map *, map_id level_id,
        struct bbox world_rect, struct dim px,
        bool show_grid, bool show_lighting, bool show_non_print,
        struct image *out);
