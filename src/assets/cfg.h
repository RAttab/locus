/* cfg.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// types
// -----------------------------------------------------------------------------

struct assets_root_cfg
{
    struct strbuf id;   // Stable root ID ("default", "2mt", ...)
    struct strbuf path; // OS path (may use "~/" on disk)
    enum asset_kind default_kind;
    bool enabled;
    bool implicit;      // True for ~/.locus/assets
};

struct assets_user_tag_cfg
{
    asset_id id;
    struct strbuf uri;
    strbuf_arr tags;
};

struct assets_filter_sec_cfg
{
    bool open;
    unit list_h;
    struct { bool fav, selected, relevant; } only;
    struct strbuf search;
    strbuf_arr active;
};

struct assets_ui_cfg
{
    enum asset_kind kind;
    bool favorites_only;
    bool colorable_only;
    bool wide_tiles;
    float fuzzy_threshold; // 0 -> assets_fuzzy_default; [assets_fuzzy_min..1.0]
    struct strbuf search;
    struct assets_filter_sec_cfg tags;
    struct assets_filter_sec_cfg packs;
};

struct assets_ui_profile
{
    struct strbuf context; // Non-empty key ("area", "brush", ..., "level_bg")
    struct assets_ui_cfg ui;
};

struct assets_cfg
{
    unit tile_size;
    struct assets_ui_cfg ui;                  // Default "" profile -> serialized as (ui ...)
    arr(struct assets_ui_profile) ui_profiles; // Serialized as (ui-profiles ...)
    arr(struct assets_root_cfg) roots;
    strbuf_arr disabled_packs;
    struct
    {
        strbuf_arr uris;
        strbuf_arr packs;
        strbuf_arr tags;
        struct hset *set;
    } fav;
    struct
    {
        arr(struct assets_user_tag_cfg) list;
        struct htable map; // asset_id -> index + 1 in list
    } user_tags;
};


// -----------------------------------------------------------------------------
// lifecycle & persistence
// -----------------------------------------------------------------------------

void assets_cfg_init(struct assets_cfg *, struct str default_root);
void assets_cfg_free(struct assets_cfg *);
void assets_ui_cfg_free(struct assets_ui_cfg *);
void assets_ui_cfg_copy(struct assets_ui_cfg *dst, const struct assets_ui_cfg *src);

[[nodiscard]] bool assets_cfg_load(struct assets_cfg *, struct str path);
[[nodiscard]] bool assets_cfg_load_mem(
        struct assets_cfg *, struct str name, struct str src);
[[nodiscard]] bool assets_cfg_save(const struct assets_cfg *, struct str path);
[[nodiscard]] bool assets_cfg_save_mem(const struct assets_cfg *, struct strbuf *out);


// -----------------------------------------------------------------------------
// mutations & queries
// -----------------------------------------------------------------------------

bool assets_cfg_is_pack_disabled(const struct assets_cfg *, struct str pack_id);
void assets_cfg_set_pack_disabled(struct assets_cfg *, struct str pack_id, bool disabled);
bool assets_cfg_toggle_favorite(struct assets_cfg *, asset_id, struct str uri);
bool assets_cfg_is_favorite_pack(const struct assets_cfg *, struct str pack_id);
bool assets_cfg_toggle_favorite_pack(struct assets_cfg *, struct str pack_id);
bool assets_cfg_is_favorite_tag(const struct assets_cfg *, struct str tag);
bool assets_cfg_toggle_favorite_tag(struct assets_cfg *, struct str tag);
void assets_cfg_set_user_tags(
        struct assets_cfg *, asset_id, struct str uri, const struct str *tags, size_t len);
[[nodiscard]] const struct assets_ui_cfg *assets_cfg_ui_for(
        const struct assets_cfg *, struct str context); // "" -> &cfg->ui; absent -> nullptr
void assets_cfg_set_ui_for(
        struct assets_cfg *, struct str context, const struct assets_ui_cfg *);
