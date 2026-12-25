/* prefab.h
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// prefab (.prefab S-expression persistence)
// -----------------------------------------------------------------------------

struct io_prefab_meta
{
    uint32_t version;
    locus_pad(4);
    struct { double w, h; } dim;
    struct strbuf name;
    strbuf_arr tags;
};

void io_prefab_meta_free(struct io_prefab_meta *);

// ~/.locus/prefabs
[[nodiscard]] bool io_prefab_dir(struct strbuf *out);

[[nodiscard]] bool io_prefab_save_mem(
        const struct map_bundle *, const uint8_t *thumb_webp, size_t thumb_len,
        struct strbuf *out);
[[nodiscard]] bool io_prefab_save(
        struct str path, const struct map_bundle *,
        const uint8_t *thumb_webp, size_t thumb_len);

[[nodiscard]] bool io_prefab_load_mem(
        struct str name, struct str src, struct map_bundle *out);
[[nodiscard]] bool io_prefab_load(struct str path, struct map_bundle *out);

[[nodiscard]] bool io_prefab_probe_mem(
        struct str name, struct str src, struct io_prefab_meta *out_meta);
[[nodiscard]] bool io_prefab_read_thumb_mem(
        struct str name, struct str src, u8_arr *out_webp);
