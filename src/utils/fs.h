/* fs.h
   Rémi Attab (remi.attab@gmail.com), 31 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// path
// -----------------------------------------------------------------------------

[[nodiscard]] struct str path_home(void);
[[nodiscard]] bool path_cwd(struct strbuf *dst);

[[nodiscard]] static inline bool path_is_abs(struct str path)
{
    return path.len && path.str && path.str[0] == '/';
}

[[nodiscard]] static inline bool path_is_valid(struct str path)
{
    return path.len && path.str && !str_has_char(path, '\0');
}

[[nodiscard]] bool path_is_valid_name(struct str name);
[[nodiscard]] bool path_expand_home(struct strbuf *dst, struct str path);

void path_normalize(struct strbuf *dst, struct str path);
void path_join(struct strbuf *dst, struct str base, struct str sub);

[[nodiscard]] struct str path_parent(struct str path);
[[nodiscard]] struct str path_base(struct str path);
[[nodiscard]] struct str path_ext(struct str path);
[[nodiscard]] struct str path_stem(struct str path);
[[nodiscard]] bool path_has_ext(struct str path, struct str ext);

[[nodiscard]] bool path_rel(struct strbuf *dst, struct str base, struct str path);
[[nodiscard]] bool path_realpath(struct strbuf *dst, struct str path);
[[nodiscard]] bool path_is_dir(struct str path);
[[nodiscard]] bool path_is_file(struct str path);
[[nodiscard]] bool path_resolve_dir(struct strbuf *dst, struct str dir, struct str fallback);


// -----------------------------------------------------------------------------
// file
// -----------------------------------------------------------------------------

constexpr size_t file_read_default_max = (size_t) 64 << 20;

struct file_info
{
    bool exists, is_dir, is_file, is_symlink;
    uint64_t size;
    int64_t mtime;
};

[[nodiscard]] bool file_stat(struct str path, struct file_info *out);
[[nodiscard]] bool file_exists(struct str path);
[[nodiscard]] bool file_remove(struct str path);

[[nodiscard]] int file_open_read(struct str path, struct file_info *info_out);
void file_close(int fd);

[[nodiscard]] bool file_read_all(struct str path, size_t max_bytes, struct strbuf *out);
[[nodiscard]] bool file_read_fd(int fd, size_t max_bytes, struct strbuf *out);
[[nodiscard]] bool file_read_range(
        struct str path, uint64_t off, void *out, size_t len);
[[nodiscard]] bool file_read_range_fd(
        int fd, uint64_t off, void *out, size_t len);

[[nodiscard]] bool file_write_atomic(
        struct str path, const void *data, size_t len, bool backup);

const char *file_fmt_size(struct strbuf *dst, uint64_t bytes);


// -----------------------------------------------------------------------------
// dir
// -----------------------------------------------------------------------------

constexpr uint32_t dir_walk_depth_max = 64;

[[nodiscard]] bool dir_create(struct str path);
[[nodiscard]] bool dir_create_all(struct str path);

struct dir_it;

void dir_it_close(struct dir_it *);
locus_alloc(dir_it_close) struct dir_it *dir_it_open(struct str path);
locus_alloc(dir_it_close) struct dir_it *dir_it_open_opt(
        struct str path, bool show_hidden);

[[nodiscard]] bool dir_it_next(struct dir_it *);
[[nodiscard]] bool dir_it_ok(const struct dir_it *);
[[nodiscard]] struct str dir_it_name(const struct dir_it *);
[[nodiscard]] struct str dir_it_path(const struct dir_it *);

struct dir_entry
{
    struct strbuf name;
    struct file_info info;
};

typedef arr(struct dir_entry) dir_entry_arr;

struct dir_list_opts
{
    bool show_hidden;
    bool dirs_only;
    struct str ext; // optional extension filter (applied to non-directories)
};

void dir_entry_arr_clear(dir_entry_arr *);
void dir_entry_arr_free(dir_entry_arr *);
[[nodiscard]] bool dir_list(
        struct str path, struct dir_list_opts opts, dir_entry_arr *out);

enum dir_walk_ctrl : uint8_t
{
    dir_walk_continue = 0,
    dir_walk_skip_dir,
    dir_walk_stop,
};

struct dir_walk_entry
{
    struct str path, rel_path, name;
    uint32_t depth;
    struct file_info info;
};

struct dir_walk_opts
{
    bool show_hidden;
    bool follow_symlinks;
    uint32_t max_depth;
};

typedef enum dir_walk_ctrl (*dir_walk_fn)(const struct dir_walk_entry *entry, void *ctx);

[[nodiscard]] bool dir_walk(
        struct str root, struct dir_walk_opts opts, dir_walk_fn fn, void *ctx);


// -----------------------------------------------------------------------------
// mfile
// -----------------------------------------------------------------------------

struct mfile
{
    const char *ptr;
    size_t len;
};

[[nodiscard]] static inline bool mfile_is_nil(struct mfile file)
{
    return !file.ptr || !file.len;
}

[[nodiscard]] static inline struct str mfile_str(struct mfile file)
{
    return make_str(file.ptr, file.len);
}

[[nodiscard]] bool mfile_open_opt(
        struct str path, bool allow_empty, struct mfile *out);
[[nodiscard]] struct mfile mfile_open(struct str path);
void mfile_close(struct mfile *);
