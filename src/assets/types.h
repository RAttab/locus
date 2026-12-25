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
constexpr uint32_t assets_thumb_strip_w = 512;
constexpr uint32_t assets_preview_max_px = 1024;
constexpr uint32_t assets_canvas_max_px = 4096;
constexpr size_t assets_gpu_thumb_cap = 512;
constexpr size_t assets_gpu_preview_cap = 8;
constexpr size_t assets_gpu_canvas_cap = 2048;
constexpr uint32_t assets_gpu_canvas_min_mb = 64;
constexpr uint32_t assets_gpu_canvas_def_mb = 512;
constexpr uint32_t assets_gpu_canvas_max_mb = 8192;
constexpr size_t assets_gpu_canvas_bytes = (size_t) assets_gpu_canvas_def_mb * 1024ULL * 1024ULL;
constexpr float assets_fuzzy_min = 0.50f;
constexpr float assets_fuzzy_default = 0.75f;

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
    asset_kind_prefab,
    asset_kind_len,
};
static_assert(sizeof(enum asset_kind) == 1);

static inline uint32_t asset_kind_bit(enum asset_kind kind)
{
    return (kind > asset_kind_nil && kind < asset_kind_len)
        ? (1U << (uint32_t) kind)
        : 0U;
}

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

struct assets_db_opts
{
    struct str cfg_path;     // nullptr -> ~/.locus/assets.cfg (unless no_default_root)
    struct str cache_dir;    // nullptr -> ~/.locus/cache (unless no_default_root)
    struct str default_root; // nullptr -> ~/.locus/assets
    struct str prefabs_dir;  // nullptr -> ~/.locus/prefabs (unless no_default_root)
    bool no_default_root;    // true for isolated headless/test DBs
    struct
    {
        size_t thumb_cap;    // 0 -> assets_gpu_thumb_cap
        size_t preview_cap;  // 0 -> assets_gpu_preview_cap
        size_t canvas_cap;   // 0 -> assets_gpu_canvas_cap
        size_t canvas_bytes; // 0 -> assets_gpu_canvas_bytes
    } gpu;
};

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
    struct { uint32_t done, total; } sources;
    uint32_t assets_done;
    uint32_t packs_error;
    struct
    {
        uint32_t done;  // Background thumbnail decodes completed for active viewport
        uint32_t total; // Total thumbnails queued for active viewport (0 when idle)
        uint32_t gen;   // Monotonic counter bumped on disk thumbnail writes and cache clears
    } thumbs;
};

[[nodiscard]] asset_id assets_uri_id(struct str uri);

struct str asset_kind_str(enum asset_kind);
struct str asset_kind_label(enum asset_kind);
enum asset_kind asset_kind_parse(struct str);
struct str asset_link_kind_str(enum asset_link_kind);
