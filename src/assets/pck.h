/* pck.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// pck (Godot 3 PCK v1 & Godot 4 PCK v2 in-place reader)
// -----------------------------------------------------------------------------

constexpr size_t assets_pck_path_max = 4096;

struct assets_pck_entry
{
    uint32_t path_off, path_len; // Relative path after stripping "res://"
    uint64_t off, size;
    uint8_t md5[16];
};

struct assets_pck
{
    uint32_t version; // 1 or 2
    uint32_t godot_major, godot_minor, godot_patch;
    uint32_t flags;
    uint64_t file_base;
    uint64_t file_size;
    arr(struct assets_pck_entry) entries;
    struct strbuf pool;
};

[[nodiscard]] bool assets_pck_read_fd(int fd, uint64_t file_size, struct assets_pck *out);
[[nodiscard]] bool assets_pck_read_mem(const void *data, size_t len, struct assets_pck *out);
void assets_pck_free(struct assets_pck *);

[[nodiscard]] struct str assets_pck_entry_path(
        const struct assets_pck *, const struct assets_pck_entry *);
[[nodiscard]] const struct assets_pck_entry *assets_pck_find(
        const struct assets_pck *, struct str path);
[[nodiscard]] bool assets_pck_extract_fd(
        int fd, const struct assets_pck_entry *, size_t max_bytes, struct strbuf *out);
