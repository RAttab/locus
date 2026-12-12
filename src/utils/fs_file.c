/* fs_file.c
   Rémi Attab (remi.attab@gmail.com), 31 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// stat & basic file ops
// -----------------------------------------------------------------------------

bool file_stat(struct str path, struct file_info *out)
{
    assert(out);
    *out = (struct file_info) {0};

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;

    const char *p = strbuf_cstr(&cpath);
    struct stat st = {0};
    if (lstat(p, &st) == -1) return false;

    bool is_symlink = S_ISLNK(st.st_mode);
    if (is_symlink && stat(p, &st) == -1) return false;

    *out = (struct file_info) {
        .exists = true,
        .is_dir = S_ISDIR(st.st_mode),
        .is_file = S_ISREG(st.st_mode),
        .is_symlink = is_symlink,
        .size = st.st_size > 0 ? (uint64_t) st.st_size : 0,
        .mtime = (int64_t) st.st_mtime,
    };
    return true;
}

bool file_exists(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;

    struct stat st = {0};
    return stat(strbuf_cstr(&cpath), &st) == 0;
}

bool file_remove(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;
    return unlink(strbuf_cstr(&cpath)) == 0;
}


// -----------------------------------------------------------------------------
// open, close, & read
// -----------------------------------------------------------------------------

int file_open_read(struct str path, struct file_info *info_out)
{
    if (info_out) *info_out = (struct file_info) {0};

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return -1;

    const char *p = strbuf_cstr(&cpath);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;

    struct stat st = {0};
    if (fstat(fd, &st) == -1) {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }

    if (!S_ISREG(st.st_mode)) {
        int saved = S_ISDIR(st.st_mode) ? EISDIR : EINVAL;
        close(fd);
        errno = saved;
        return -1;
    }

    if (info_out) {
        struct stat lst = {0};
        bool is_symlink = (lstat(p, &lst) == 0) && S_ISLNK(lst.st_mode);
        *info_out = (struct file_info) {
            .exists = true,
            .is_file = true,
            .is_symlink = is_symlink,
            .size = st.st_size > 0 ? (uint64_t) st.st_size : 0,
            .mtime = (int64_t) st.st_mtime,
        };
    }

    return fd;
}

void file_close(int fd)
{
    if (fd >= 0) close(fd);
}

static bool fs_read_at_cap(int fd, struct strbuf *out)
{
    for (;;) {
        char probe = 0;
        ssize_t n = read(fd, &probe, 1);
        if (n < 0) {
            if (errno == EINTR) continue;
            int saved = errno;
            strbuf_clear(out);
            errno = saved;
            return false;
        }
        if (n == 0) return true;
        strbuf_clear(out);
        errno = EFBIG;
        return false;
    }
}

bool file_read_fd(int fd, size_t max_bytes, struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);

    struct stat st = {0};
    if (fstat(fd, &st) == -1) return false;
    if (S_ISDIR(st.st_mode)) { errno = EISDIR; return false; }

    if (S_ISREG(st.st_mode) && st.st_size > 0) {
        if ((uint64_t) st.st_size > max_bytes || (uint64_t) st.st_size >= SIZE_MAX) {
            errno = EFBIG;
            return false;
        }
        strbuf_reserve(out, (size_t) st.st_size + 1);
    }

    for (;;) {
        if (out->len == max_bytes) {
            if (!fs_read_at_cap(fd, out)) return false;
            break;
        }

        size_t avail = out->cap > out->len + 1 ? out->cap - out->len - 1 : 0;
        size_t want = locus_min(max_bytes - out->len, locus_max(avail, (size_t) 4096));
        char *dst = strbuf_grow_tail(out, want);
        ssize_t n = read(fd, dst, want);
        if (n < 0) {
            if (errno == EINTR) continue;
            int saved = errno;
            strbuf_clear(out);
            errno = saved;
            return false;
        }
        if (n == 0) break;
        strbuf_commit(out, (size_t) n);
    }

    if (!out->str) strbuf_reserve(out, 1);
    return true;
}

bool file_read_all(struct str str_path, size_t max_bytes, struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);

    int fd = file_open_read(str_path, nullptr);
    if (fd < 0) return false;

    bool ok = file_read_fd(fd, max_bytes, out);
    int saved = errno;
    file_close(fd);
    if (!ok) errno = saved;
    return ok;
}

bool file_read_range_fd(int fd, uint64_t off, void *out, size_t len)
{
    assert(out || !len);
    if (off > (uint64_t) INT64_MAX) {
        errno = EOVERFLOW;
        return false;
    }
    if (!len) return true;

    uint64_t end = 0;
    if (ckd_add(&end, off, len) || end > (uint64_t) INT64_MAX) {
        errno = EOVERFLOW;
        return false;
    }

    uint8_t *dst = out;
    size_t done = 0;
    while (done < len) {
        ssize_t n = pread(fd, dst + done, len - done, (off_t) (off + done));
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) {
            errno = ENODATA;
            return false;
        }
        done += (size_t) n;
    }
    return true;
}

bool file_read_range(struct str path, uint64_t off, void *out, size_t len)
{
    assert(out || !len);
    int fd = file_open_read(path, nullptr);
    if (fd < 0) return false;

    bool ok = file_read_range_fd(fd, off, out, len);
    int saved = errno;
    file_close(fd);
    if (!ok) errno = saved;
    return ok;
}


// -----------------------------------------------------------------------------
// atomic write & formatting
// -----------------------------------------------------------------------------

static atomic_uint_fast64_t fs_tmp_seq = 0;

static bool fs_write_tmp(
        int dir_fd, const void *data, size_t len, char *tmp_name, size_t tmp_cap)
{
    int fd = -1;
    for (int attempt = 0; attempt < 16; ++attempt) {
        uint64_t seq = atomic_fetch_add_explicit(&fs_tmp_seq, 1, memory_order_relaxed);
        int n = snprintf(tmp_name, tmp_cap, ".tmp.%llx.%llx",
                (unsigned long long) getpid(), (unsigned long long) seq);
        assert(n > 0 && (size_t) n < tmp_cap);

        fd = openat(dir_fd, tmp_name, O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (fd >= 0) break;
        if (errno != EEXIST) return false;
    }
    if (fd < 0) return false;

    const uint8_t *bytes = data;
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, bytes + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            int saved = errno;
            close(fd);
            unlinkat(dir_fd, tmp_name, 0);
            errno = saved;
            return false;
        }
        off += (size_t) n;
    }

    if (close(fd) == -1) {
        int saved = errno;
        unlinkat(dir_fd, tmp_name, 0);
        errno = saved;
        return false;
    }
    return true;
}

static bool fs_backup_link(int dir_fd, struct str base, const char *base_cstr)
{
    struct strbuf bak = strbuf_from(base);
    strbuf_append(&bak, str_lit(".bak"));

    bool ok = false;
    int saved = 0;
    if (bak.len > NAME_MAX) {
        saved = ENAMETOOLONG;
        goto out;
    }

    const char *bak_cstr = strbuf_cstr(&bak);
    if (unlinkat(dir_fd, bak_cstr, 0) == -1 && errno != ENOENT) {
        saved = errno;
        goto out;
    }
    if (linkat(dir_fd, base_cstr, dir_fd, bak_cstr, 0) == -1 && errno != ENOENT) {
        saved = errno;
        goto out;
    }
    ok = true;

out:
    strbuf_free(&bak);
    if (!ok) errno = saved;
    return ok;
}

bool file_write_atomic(struct str path, const void *data, size_t len, bool backup)
{
    assert(data || !len);
    if (!path_is_valid(path)) { errno = EINVAL; return false; }

    struct str_split parts = str_rcut_char(path, '/');
    struct str dir = parts.ok ? (parts.head.len ? parts.head : str_lit("/")) : str_lit(".");
    struct str base = parts.ok ? parts.tail : path;
    if (!path_is_valid_name(base)) { errno = EINVAL; return false; }

    locus_cleanup(strbuf_free) struct strbuf dir_buf = strbuf_from(dir);
    locus_cleanup(strbuf_free) struct strbuf base_buf = strbuf_from(base);
    const char *base_cstr = strbuf_cstr(&base_buf);

    int dir_fd = open(strbuf_cstr(&dir_buf), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir_fd < 0) return false;

    struct stat st = {0};
    bool existed = (fstatat(dir_fd, base_cstr, &st, AT_SYMLINK_NOFOLLOW) == 0);
    if (!existed && errno != ENOENT) {
        int saved = errno;
        close(dir_fd);
        errno = saved;
        return false;
    }
    if (existed && S_ISDIR(st.st_mode)) {
        close(dir_fd);
        errno = EISDIR;
        return false;
    }

    char tmp_name[64] = {0};
    if (!fs_write_tmp(dir_fd, data, len, tmp_name, sizeof(tmp_name))) {
        int saved = errno;
        close(dir_fd);
        errno = saved;
        return false;
    }

    if ((backup && existed && !fs_backup_link(dir_fd, base, base_cstr)) ||
        renameat(dir_fd, tmp_name, dir_fd, base_cstr) == -1) {
        int saved = errno;
        unlinkat(dir_fd, tmp_name, 0);
        close(dir_fd);
        errno = saved;
        return false;
    }

    close(dir_fd);
    return true;
}

const char *file_fmt_size(struct strbuf *dst, uint64_t bytes)
{
    assert(dst);
    if (bytes < 1024ULL)
        return strbuf_fmt(dst, "%llu B", (unsigned long long) bytes);
    if (bytes < 1024ULL * 1024ULL)
        return strbuf_fmt(dst, "%.1f KB", (double) bytes / 1024.0);
    if (bytes < 1024ULL * 1024ULL * 1024ULL)
        return strbuf_fmt(dst, "%.1f MB", (double) bytes / (1024.0 * 1024.0));
    return strbuf_fmt(dst, "%.1f GB", (double) bytes / (1024.0 * 1024.0 * 1024.0));
}


// -----------------------------------------------------------------------------
// mfile
// -----------------------------------------------------------------------------

bool mfile_open_opt(struct str path, bool allow_empty, struct mfile *out)
{
    assert(out);
    *out = (struct mfile) {0};

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;

    int fd = open(strbuf_cstr(&cpath), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;

    struct stat st = {0};
    if (fstat(fd, &st) == -1) {
        int saved = errno;
        close(fd);
        errno = saved;
        return false;
    }

    if (!S_ISREG(st.st_mode)) {
        int saved = S_ISDIR(st.st_mode) ? EISDIR : EINVAL;
        close(fd);
        errno = saved;
        return false;
    }

    if (st.st_size <= 0) {
        close(fd);
        if (allow_empty && st.st_size == 0) return true;
        errno = ENODATA;
        return false;
    }

    size_t len = (size_t) st.st_size;
    const char *ptr = mmap(nullptr, len, PROT_READ, MAP_PRIVATE, fd, 0);
    int saved = errno;
    close(fd);
    if (ptr == MAP_FAILED) {
        errno = saved;
        return false;
    }

    *out = (struct mfile) { .ptr = ptr, .len = len };
    return true;
}

struct mfile mfile_open(struct str path)
{
    struct mfile file = {0};
    if (!mfile_open_opt(path, false, &file)) return (struct mfile) {0};
    return file;
}

void mfile_close(struct mfile *file)
{
    if (!file || !file->ptr) return;
    munmap((void *) file->ptr, file->len);
    file->ptr = nullptr;
    file->len = 0;
}
