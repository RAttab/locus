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

typedef arr(struct strbuf) assets_strbuf_arr;

struct assets_user_tag_cfg
{
    asset_id id;
    struct strbuf uri;
    assets_strbuf_arr tags;
};

struct assets_cfg
{
    unit tile_size;
    arr(struct assets_root_cfg) roots;
    assets_strbuf_arr disabled_packs;
    assets_strbuf_arr favorite_uris;
    struct hset *favorites;
    arr(struct assets_user_tag_cfg) user_tags;
    struct htable user_tag_map; // asset_id -> index + 1 in user_tags
};


// -----------------------------------------------------------------------------
// lifecycle & persistence
// -----------------------------------------------------------------------------

void assets_cfg_init(struct assets_cfg *, struct str default_root);
void assets_cfg_free(struct assets_cfg *);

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
void assets_cfg_set_user_tags(
        struct assets_cfg *, asset_id, struct str uri, const struct str *tags, size_t len);
