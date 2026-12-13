/* pck.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// pck (Godot 3 PCK v1 & Godot 4 PCK v2 mmap-backed zero-copy reader)
// -----------------------------------------------------------------------------

constexpr size_t assets_pck_path_max = 4096;

struct assets_pck_entry
{
    struct str path;      // Relative path slice into backing PCK (after stripping "res://")
    const uint8_t *data;  // Payload slice into backing PCK (nullptr when size == 0)
    uint64_t off, size;   // Byte offset & size within PCK file
    uint8_t md5[16];
};

struct assets_pck
{
    struct mfile map;     // Owned mmap when opened via assets_pck_open()
    uint32_t version;     // 1 or 2
    uint32_t godot_major, godot_minor, godot_patch;
    uint32_t flags;
    uint64_t file_base;
    uint64_t file_size;
    uint32_t skipped;     // Entries skipped due to invalid path, encryption, or OOB range
    arr(struct assets_pck_entry) entries;
};

[[nodiscard]] static inline struct str assets_pck_strip_scheme(struct str path)
{
    while (str_starts_with(path, str_lit("res://")))
        path = str_strip_prefix(path, str_lit("res://"));
    return path;
}

[[nodiscard]] static inline struct str assets_pck_entry_str(
        const struct assets_pck_entry *entry)
{
    assert(entry);
    if (!entry->data || !entry->size) return str_nil();
    return make_str((const char *) entry->data, (size_t) entry->size);
}

[[nodiscard]] bool assets_pck_open(struct str path, struct assets_pck *out);
[[nodiscard]] bool assets_pck_read_mem(const void *data, size_t len, struct assets_pck *out);
void assets_pck_close(struct assets_pck *);

[[nodiscard]] const struct assets_pck_entry *assets_pck_find(
        const struct assets_pck *, struct str path);
