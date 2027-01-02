/* types.h
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tools & topics
// -----------------------------------------------------------------------------

enum session_tool : uint8_t
{
    session_tool_select = 0, // V
    session_tool_area,       // A
    session_tool_brush,      // B
    session_tool_path,       // P
    session_tool_wall,       // W
    session_tool_portal,     // D
    session_tool_object,     // O
    session_tool_text,       // T
    session_tool_light,      // L
    session_tool_len,
};
static_assert(sizeof(enum session_tool) == 1);

enum session_topic : uint32_t
{
    session_topic_nil       = 0U,
    session_topic_map_meta  = 1U << 0,
    session_topic_levels    = 1U << 1,
    session_topic_layers    = 1U << 2,
    session_topic_entities  = 1U << 3,
    session_topic_history   = 1U << 4,
    session_topic_tool      = 1U << 5,
    session_topic_selection = 1U << 6,
    session_topic_assets    = 1U << 7,
    session_topic_catalog   = 1U << 8,
    session_topic_pick      = 1U << 9,
    session_topic_viewport  = 1U << 10,
    session_topic_cursor    = 1U << 11,
    session_topic_presets   = 1U << 12,
    session_topic_lights    = 1U << 13,
    session_topic_all       = (1U << 14) - 1U,
};
static_assert(sizeof(enum session_topic) == 4);

enum session_assets_ctx : uint8_t
{
    session_assets_ctx_nil = 0,
    session_assets_ctx_area,
    session_assets_ctx_brush,
    session_assets_ctx_path,
    session_assets_ctx_wall,
    session_assets_ctx_portal,
    session_assets_ctx_object,
    session_assets_ctx_light,
    session_assets_ctx_level_bg,
    session_assets_ctx_len,
};

enum session_pick_kind : uint8_t
{
    session_pick_nil = 0,
    session_pick_level_bg,
    session_pick_entity,
    session_pick_area_op,         // Single asset pick for Floor/Wall/Path extrusion op
    session_pick_scatter_palette, // Multi-asset toggle-add pick for Scatter extrusion op
    session_pick_stamp_set,       // Multi-asset toggle-add pick for Object tool stamp set
};
static_assert(sizeof(enum session_pick_kind) == 1);

// Globally unique upper-32-bit namespaces for hist_ckey(ns, local_id).
enum session_ckey_ns : uint32_t
{
    session_ckey_ns_nil = 0,
    session_ckey_ns_map,
    session_ckey_ns_scene,
    session_ckey_ns_select,
    session_ckey_ns_curve,
    session_ckey_ns_area,
    session_ckey_ns_path,
    session_ckey_ns_wall,
    session_ckey_ns_portal,
    session_ckey_ns_object,
    session_ckey_ns_text,
    session_ckey_ns_group,
    session_ckey_ns_light,
    session_ckey_ns_brush,
};
static_assert(sizeof(enum session_ckey_ns) == 4);

struct session_tool_info
{
    enum session_assets_ctx assets_ctx;
    enum asset_kind assets_kind;
    bool auto_open_assets;
};

struct session_opts
{
    bool user_cfg;
    struct str cfg_path;
    struct assets_db_opts assets;
    bool scan_async;
    void (*on_change)(uint32_t topics, void *ctx);
    void *ctx;
};

enum session_light_domain : uint8_t
{
    session_light_dom_none    = 0U,
    session_light_dom_albedo  = 1U << 0,
    session_light_dom_walls   = 1U << 1,
    session_light_dom_heights = 1U << 2,
    session_light_dom_roof    = 1U << 3,
    session_light_dom_lights  = 1U << 4,
    session_light_dom_env     = 1U << 5,
    session_light_dom_global  = 1U << 6,
};
static_assert(sizeof(enum session_light_domain) == 1);

struct session_light_edit
{
    map_id level_id;
    enum session_light_domain domains;
    bool inf_height;
    float max_h;
    struct bbox box;
};

struct session_pick_preview
{
    bool has_asset;
    asset_id asset_id;
    asset_id initial_asset;
    struct str name;
    struct str uri;
    uint32_t w, h;
    double scale;
    struct rgba tint;
};
