/* types.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// ids & limits
// -----------------------------------------------------------------------------

typedef uint64_t asset_id;
constexpr asset_id asset_id_nil = 0;

constexpr uint32_t assets_thumb_px = 128;
constexpr uint32_t assets_preview_max_px = 512;
constexpr size_t assets_gpu_thumb_cap = 512;
constexpr size_t assets_gpu_preview_cap = 8;

struct assets_db;


// -----------------------------------------------------------------------------
// enums
// -----------------------------------------------------------------------------

enum asset_kind : uint8_t
{
    asset_kind_nil = 0,
    asset_kind_object,
    asset_kind_floor,
    asset_kind_path,
    asset_kind_wall,
    asset_kind_portal,
    asset_kind_light,
    asset_kind_len,
};
static_assert(sizeof(enum asset_kind) == 1);

enum asset_flags : uint8_t
{
    asset_flag_nil       = 0,
    asset_flag_colorable = 1U << 0,
    asset_flag_wall_end  = 1U << 1,
    asset_flag_from_pack = 1U << 2,
};
static_assert(sizeof(enum asset_flags) == 1);

enum asset_link_kind : uint8_t
{
    asset_link_nil = 0,
    asset_link_wall_end, // wall <-> wall_end
    asset_link_cave,     // cave floor <-> cave wall
    asset_link_material, // *_tile floor <-> *_border path
    asset_link_len,
};
static_assert(sizeof(enum asset_link_kind) == 1);

enum assets_scan_state : uint8_t
{
    assets_scan_idle = 0,
    assets_scan_running,
    assets_scan_error,
};
static_assert(sizeof(enum assets_scan_state) == 1);

enum assets_sort : uint8_t
{
    assets_sort_relevance = 0,
    assets_sort_name,
    assets_sort_pack,
};
static_assert(sizeof(enum assets_sort) == 1);


// -----------------------------------------------------------------------------
// value structs & helpers
// -----------------------------------------------------------------------------

struct assets_color_override
{
    bool enabled;
    float min_redness;
    float red_tolerance;
    float min_saturation;
};

struct assets_tex
{
    uint32_t tex; // GLuint (0 when loading/unavailable; 1U in !engine_has_gl() mock)
    struct uv uv;
    uint32_t w, h;
    bool pending;
};

struct assets_progress
{
    enum assets_scan_state state;
    uint32_t sources_done;
    uint32_t sources_total;
    uint32_t assets_done;
    uint32_t packs_error;
    uint32_t thumbs_done;  // Background thumbnail decodes completed for active viewport
    uint32_t thumbs_total; // Total thumbnails queued for active viewport (0 when idle)
};

[[nodiscard]] asset_id assets_uri_id(struct str uri);

[[nodiscard]] static inline bool assets_str_starts_with_ci(
        struct str s, struct str prefix)
{
    if (s.len < prefix.len) return false;
    return str_eq_ci(str_head(s, prefix.len), prefix);
}

[[nodiscard]] static inline bool assets_str_ends_with_ci(
        struct str s, struct str suffix)
{
    if (s.len < suffix.len) return false;
    return str_eq_ci(str_tail(s, suffix.len), suffix);
}

const char *asset_kind_str(enum asset_kind);
const char *asset_kind_label(enum asset_kind);
enum asset_kind asset_kind_parse(struct str);
const char *asset_link_kind_str(enum asset_link_kind);
