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

void path_normalize(struct strbuf *dst, struct str path);
void path_join(struct strbuf *dst, struct str base, struct str sub);

[[nodiscard]] struct str path_parent(struct str path);
[[nodiscard]] struct str path_base(struct str path);
[[nodiscard]] struct str path_ext(struct str path);
[[nodiscard]] bool path_has_ext(struct str path, struct str ext);
[[nodiscard]] bool path_is_valid_name(struct str name);

[[nodiscard]] bool path_is_dir(struct str path);
[[nodiscard]] bool path_is_file(struct str path);
bool path_resolve_dir(struct strbuf *dst, struct str dir, struct str fallback);

bool dir_create(struct str path);


// -----------------------------------------------------------------------------
// file
// -----------------------------------------------------------------------------

struct file_info
{
    bool exists, is_dir, is_file, is_symlink;
    uint64_t size;
    int64_t mtime;
};

bool file_stat(struct str path, struct file_info *out);
size_t file_len(int fd);
size_t file_len_p(struct str path);

bool file_exists(struct str path);
void file_truncate(struct str path, size_t len);

int file_create_tmp(struct str path, size_t len);
[[nodiscard]] bool file_tmp_commit(struct str path);
[[nodiscard]] bool file_tmp_rename(struct str path);
void file_tmp_swap(struct str path);
void file_tmp_unlink(struct str path);
[[nodiscard]] bool file_write_atomic(
        struct str path, const void *data, size_t len, bool backup);

const char *file_fmt_size(struct strbuf *dst, uint64_t bytes);


// -----------------------------------------------------------------------------
// dir_it & dir_list
// -----------------------------------------------------------------------------

struct dir_it;

void dir_it_close(struct dir_it *);
locus_alloc(dir_it_close) struct dir_it *dir_it_open(struct str path);
locus_alloc(dir_it_close) struct dir_it *dir_it_open_opt(struct str path, bool show_hidden);

bool dir_it_next(struct dir_it *);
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
bool dir_list(struct str path, struct dir_list_opts opts, dir_entry_arr *out);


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

[[nodiscard]] bool mfile_open_opt(struct str path, bool allow_empty, struct mfile *out);
[[nodiscard]] struct mfile mfile_open(struct str path);
void mfile_close(struct mfile *);


// -----------------------------------------------------------------------------
// mfilew
// -----------------------------------------------------------------------------

struct mfilew
{
    char *ptr;
    size_t len;
};

struct mfilew mfilew_create_tmp(struct str path, size_t len);
void mfilew_close(struct mfilew *);


// -----------------------------------------------------------------------------
// mfile_writer
// -----------------------------------------------------------------------------

struct mfile_writer
{
    struct mfilew mfile;
    char *it, *end;
    struct strbuf path;
};

void mfile_writer_open(struct mfile_writer *, struct str path, size_t cap);
void mfile_writer_close(struct mfile_writer *);
struct mfile_writer *mfile_writer_reset(struct mfile_writer *);

#define mfile_write(_f, _str)                           \
    do {                                                \
        struct mfile_writer *f = (_f);                  \
        f->it += snprintf(f->it, f->end - f->it, _str); \
        assert(f->it < f->end);                         \
    } while (false)

#define mfile_writef(_f, _fmt, ...)                                     \
    do {                                                                \
        struct mfile_writer *f = (_f);                                  \
        f->it += snprintf(f->it, f->end - f->it, _fmt, __VA_ARGS__);    \
        assert(f->it < f->end);                                         \
    } while (false)
