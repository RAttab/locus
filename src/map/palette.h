/* palette.h
   Rémi Attab (remi.attab@gmail.com), 26 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// color palettes & ~/.locus/locus.cfg (color-palettes ...) persistence
// -----------------------------------------------------------------------------

constexpr size_t map_palette_max_colors = 32;
constexpr size_t map_max_user_palettes  = 64;

enum map_palette_preset_id : uint8_t
{
    map_palette_preset_nil = 0,
    map_palette_preset_tabletop,
    map_palette_preset_parchment,
    map_palette_preset_dungeon,
    map_palette_preset_forest,
    map_palette_preset_arcane,
    map_palette_preset_desert,
    map_palette_preset_len,
};
static_assert(sizeof(enum map_palette_preset_id) == 1);

constexpr enum map_palette_preset_id map_palette_preset_default_id =
    map_palette_preset_tabletop;

typedef arr(struct rgba) map_rgba_arr;

struct map_palette_preset
{
    enum map_palette_preset_id id;
    struct str key;
    struct str label;
    const struct rgba *colors;
    size_t len;
};

struct map_palette
{
    struct strbuf name; // Optional on map (empty = custom); required on presets
    map_rgba_arr colors;
    bool builtin;
};
typedef arr(struct map_palette) map_palette_arr;

struct map_palette_cfg
{
    struct strbuf default_name; // Empty -> built-in Tabletop Classics
    map_palette_arr user;
};

size_t map_palette_preset_count(void);
const struct map_palette_preset *map_palette_preset_get(enum map_palette_preset_id);
const struct map_palette_preset *map_palette_preset_at(size_t ix);
const struct map_palette_preset *map_palette_preset_find(struct str key);
const struct map_palette_preset *map_palette_preset_find_any(struct str name_or_key);
[[nodiscard]] bool map_palette_is_builtin_name(struct str name);

void map_palette_free(struct map_palette *);
void map_palette_arr_free(map_palette_arr *);
[[nodiscard]] struct map_palette map_palette_clone(const struct map_palette *);
void map_palette_copy(struct map_palette *dst, const struct map_palette *src);
[[nodiscard]] struct map_palette map_palette_from_builtin(enum map_palette_preset_id);
[[nodiscard]] struct map_palette map_palette_default(void);
[[nodiscard]] bool map_palette_valid(const struct map_palette *, bool require_name);
[[nodiscard]] bool map_palette_eq(const struct map_palette *a, const struct map_palette *b);

void map_palette_cfg_free(struct map_palette_cfg *);
void map_palette_cfg_copy(struct map_palette_cfg *dst, const struct map_palette_cfg *src);
void map_palette_cfg_default(struct map_palette_cfg *out);
[[nodiscard]] struct map_palette *map_palette_cfg_find_user(
        struct map_palette_cfg *, struct str name);
[[nodiscard]] const struct map_palette *map_palette_cfg_find_user_c(
        const struct map_palette_cfg *, struct str name);
[[nodiscard]] struct map_palette map_palette_cfg_resolve_default(
        const struct map_palette_cfg *);
[[nodiscard]] bool map_palette_cfg_upsert(
        struct map_palette_cfg *, const struct map_palette *);
[[nodiscard]] bool map_palette_cfg_remove(
        struct map_palette_cfg *, struct str name);

[[nodiscard]] bool map_palette_cfg_load(struct map_palette_cfg *out, struct str path);
[[nodiscard]] bool map_palette_cfg_load_mem(
        struct map_palette_cfg *out, struct str name, struct str src);
[[nodiscard]] bool map_palette_cfg_save(const struct map_palette_cfg *, struct str path);
[[nodiscard]] bool map_palette_cfg_save_mem(
        const struct map_palette_cfg *, struct strbuf *out);
