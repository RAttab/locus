/* prefab.h
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// prefab (.prefab S-expression persistence)
// -----------------------------------------------------------------------------

constexpr uint32_t map_prefab_version = 2;
constexpr uint32_t map_prefab_thumb_px = 256;
constexpr size_t map_prefab_max_bytes = 16U << 20;

struct map_prefab_meta
{
    uint32_t version;
    locus_pad(4);
    struct { double w, h; } dim;
    struct strbuf name;
    strbuf_arr tags;
};

void map_prefab_meta_free(struct map_prefab_meta *);

// ~/.locus/prefabs
[[nodiscard]] bool map_prefab_dir(struct strbuf *out);

[[nodiscard]] bool map_prefab_save_mem(
        const struct map_bundle *, const uint8_t *thumb_webp, size_t thumb_len,
        struct strbuf *out);
[[nodiscard]] bool map_prefab_save(
        struct str path, const struct map_bundle *,
        const uint8_t *thumb_webp, size_t thumb_len);

[[nodiscard]] bool map_prefab_load_mem(
        struct str name, struct str src, struct map_bundle *out);
[[nodiscard]] bool map_prefab_load(struct str path, struct map_bundle *out);

[[nodiscard]] bool map_prefab_probe_mem(
        struct str name, struct str src, struct map_prefab_meta *out_meta);
[[nodiscard]] bool map_prefab_read_thumb_mem(
        struct str name, struct str src, u8_arr *out_webp);
