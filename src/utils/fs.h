/* fs.h
   Rémi Attab (remi.attab@gmail.com), 31 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// path
// -----------------------------------------------------------------------------

bool path_is_dir(const char *path);
bool path_is_file(const char *path);
size_t path_concat(char *dst, size_t len, const char *base, const char *sub);
size_t path_parent(char *dst, size_t cap, const char *path);
const char *path_home(void);
bool path_cwd(char *dst, size_t cap);
bool dir_create(const char *path);


// -----------------------------------------------------------------------------
// dir_it
// -----------------------------------------------------------------------------

struct dir_it;

void dir_it_close(struct dir_it *);
locus_alloc(dir_it_close) struct dir_it *dir_it_open(const char *path);
locus_alloc(dir_it_close) struct dir_it *dir_it_open_opt(const char *path, bool show_hidden);

bool dir_it_next(struct dir_it *);
const char *dir_it_name(struct dir_it *);
const char *dir_it_path(struct dir_it *);


// -----------------------------------------------------------------------------
// file
// -----------------------------------------------------------------------------

struct file_info
{
    bool exists, is_dir, is_symlink;
    uint64_t size;
    int64_t mtime;
};

bool file_stat(const char *path, struct file_info *out);
size_t file_len(int fd);
size_t file_len_p(const char *path);

bool file_exists(const char *path);
void file_truncate(const char *path, size_t len);

int file_create_tmp(const char *path, size_t len);
[[nodiscard]] bool file_tmp_commit(const char *path);
void file_tmp_swap(const char *path);
void file_tmp_unlink(const char *path);


// -----------------------------------------------------------------------------
// mfile
// -----------------------------------------------------------------------------

struct mfile
{
    const char *ptr;
    size_t len;
};

static inline bool mfile_is_nil(struct mfile file)
{
    return !file.ptr || !file.len;
}

[[nodiscard]] bool mfile_open_opt(const char *path, bool allow_empty, struct mfile *out);
[[nodiscard]] struct mfile mfile_open(const char *path);
void mfile_close(struct mfile *);


// -----------------------------------------------------------------------------
// mfilew
// -----------------------------------------------------------------------------

struct mfilew
{
    char *ptr;
    size_t len;
};

struct mfilew mfilew_create_tmp(const char *path, size_t len);
void mfilew_close(struct mfilew *);


// -----------------------------------------------------------------------------
// mfile_writer
// -----------------------------------------------------------------------------

struct mfile_writer
{
    struct mfilew mfile;
    char *it, *end;
    char path[PATH_MAX];
};

void mfile_writer_open(struct mfile_writer *, const char *path, size_t cap);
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
