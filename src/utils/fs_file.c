/* fs_file.c
   Rémi Attab (remi.attab@gmail.com), 31 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// stat & basic file ops
// -----------------------------------------------------------------------------

static struct file_info fs_info_from_stat(const struct stat *st, bool is_symlink)
{
    return (struct file_info) {
        .exists = true,
        .is_dir = S_ISDIR(st->st_mode),
        .is_file = S_ISREG(st->st_mode),
        .is_symlink = is_symlink,
        .size = st->st_size > 0 ? (uint64_t) st->st_size : 0,
        .mtime = (int64_t) st->st_mtime,
    };
}

static bool fs_fstatat_info(int dir_fd, const char *name, struct file_info *out)
{
    assert(out);
    *out = (struct file_info) {0};

    struct stat st = {0};
    if (fstatat(dir_fd, name, &st, AT_SYMLINK_NOFOLLOW) == -1) return false;

    bool is_symlink = S_ISLNK(st.st_mode);
    if (is_symlink && fstatat(dir_fd, name, &st, 0) == -1) return false;

    *out = fs_info_from_stat(&st, is_symlink);
    return true;
}

bool file_stat(struct str path, struct file_info *out)
{
    assert(out);
    *out = (struct file_info) {0};

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;

    return fs_fstatat_info(AT_FDCWD, strbuf_cstr(&cpath), out);
}

bool file_exists(struct str path)
{
    struct stat st = {0};
    return fs_stat_raw(path, &st);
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

static int fs_open_reg(struct str path, struct stat *st_out, struct strbuf *cpath_opt)
{
    locus_cleanup(strbuf_free) struct strbuf local_cpath = {0};
    struct strbuf *cpath = cpath_opt ? cpath_opt : &local_cpath;
    if (!fs_cstr(cpath, path)) return -1;

    // O_NONBLOCK prevents blocking when opening a FIFO with no writer before fstat rejects it.
    int fd = open(strbuf_cstr(cpath), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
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

    if (st_out) *st_out = st;
    return fd;
}

int file_open_read(struct str path, struct file_info *info_out)
{
    if (info_out) *info_out = (struct file_info) {0};

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    struct stat st = {0};
    int fd = fs_open_reg(path, &st, info_out ? &cpath : nullptr);
    if (fd < 0) return -1;

    if (info_out) {
        struct stat lst = {0};
        bool is_symlink = (lstat(strbuf_cstr(&cpath), &lst) == 0) && S_ISLNK(lst.st_mode);
        *info_out = fs_info_from_stat(&st, is_symlink);
    }

    return fd;
}

void file_close(int fd)
{
    if (fd >= 0) close(fd);
}

bool file_read_fd(int fd, size_t max_bytes, struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);

    struct stat st = {0};
    if (fstat(fd, &st) == -1) return false;
    if (S_ISDIR(st.st_mode)) { errno = EISDIR; return false; }

    if (S_ISREG(st.st_mode) && st.st_size > 0) {
        uint64_t sz = (uint64_t) st.st_size;
        if (sz > max_bytes || sz >= SIZE_MAX) {
            errno = EFBIG;
            return false;
        }
        size_t need = (size_t) sz + 1;
        if (sz < max_bytes && need < SIZE_MAX) need++;
        strbuf_reserve(out, need);
    }

    for (;;) {
        bool at_cap = (out->len == max_bytes);
        uint8_t probe = 0;
        size_t want = 1;
        char *dst = (char *) &probe;

        if (!at_cap) {
            size_t avail = (out->cap > out->len + 1) ? (out->cap - out->len - 1) : 0;
            want = locus_min(max_bytes - out->len, avail ? avail : (size_t) 4096);
            dst = strbuf_grow_tail(out, want);
        }

        ssize_t n = read(fd, dst, want);
        if (n < 0) {
            if (errno == EINTR) continue;
            int saved = errno;
            strbuf_clear(out);
            errno = saved;
            return false;
        }
        if (n == 0) break;
        if (at_cap) {
            strbuf_clear(out);
            errno = EFBIG;
            return false;
        }
        strbuf_commit(out, (size_t) n);
    }

    if (!out->str) strbuf_reserve(out, 1);
    return true;
}

bool file_read_all(struct str path, size_t max_bytes, struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);

    int fd = file_open_read(path, nullptr);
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

static void fs_fmt_tmp(char *dst, size_t cap, const char *prefix)
{
    uint64_t seq = atomic_fetch_add_explicit(&fs_tmp_seq, 1, memory_order_relaxed);
    int n = snprintf(dst, cap, "%s.%llx.%llx",
            prefix, (unsigned long long) getpid(), (unsigned long long) seq);
    assert(n > 0 && (size_t) n < cap);
}

static bool fs_write_tmp(
        int dir_fd, const void *data, size_t len, char *tmp_name, size_t tmp_cap)
{
    int fd = -1;
    for (int attempt = 0; attempt < 256; ++attempt) {
        fs_fmt_tmp(tmp_name, tmp_cap, ".tmp");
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
            goto fail;
        }
        if (n == 0) {
            errno = EIO;
            goto fail;
        }
        off += (size_t) n;
    }

    if (close(fd) == -1) {
        fd = -1;
        goto fail;
    }
    return true;

fail:;
    int saved = errno;
    if (fd >= 0) close(fd);
    unlinkat(dir_fd, tmp_name, 0);
    errno = saved;
    return false;
}

static bool fs_backup_link(int dir_fd, struct str base, const char *base_cstr)
{
    if (base.len > NAME_MAX - 4) {
        errno = ENAMETOOLONG;
        return false;
    }

    char tmp_bak[64] = {0};
    bool linked = false;
    for (int attempt = 0; attempt < 256; ++attempt) {
        fs_fmt_tmp(tmp_bak, sizeof(tmp_bak), ".bak");
        if (linkat(dir_fd, base_cstr, dir_fd, tmp_bak, 0) == 0) {
            linked = true;
            break;
        }
        if (errno == ENOENT) return true;
        if (errno != EEXIST) return false;
    }
    if (!linked) return false;

    locus_cleanup(strbuf_free) struct strbuf bak = strbuf_from(base);
    strbuf_append(&bak, str_lit(".bak"));

    int rc = renameat(dir_fd, tmp_bak, dir_fd, strbuf_cstr(&bak));
    int saved = errno;
    (void) unlinkat(dir_fd, tmp_bak, 0);
    if (rc == -1) {
        errno = saved;
        return false;
    }
    return true;
}

bool file_write_atomic(struct str path, const void *data, size_t len, bool backup)
{
    assert(data || !len);

    struct str dir = {0}, base = {0};
    if (!fs_split_target(path, &dir, &base)) return false;

    locus_cleanup(strbuf_free) struct strbuf dir_buf = strbuf_from(dir);
    locus_cleanup(strbuf_free) struct strbuf base_buf = strbuf_from(base);
    const char *base_cstr = strbuf_cstr(&base_buf);

    int dir_fd = open(strbuf_cstr(&dir_buf), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir_fd < 0) return false;

    bool has_tmp = false;
    char tmp_name[64] = {0};

    struct stat st = {0};
    bool existed = (fstatat(dir_fd, base_cstr, &st, AT_SYMLINK_NOFOLLOW) == 0);
    if (!existed && errno != ENOENT) goto fail;
    if (existed && S_ISDIR(st.st_mode)) {
        errno = EISDIR;
        goto fail;
    }

    if (!fs_write_tmp(dir_fd, data, len, tmp_name, sizeof(tmp_name))) goto fail;
    has_tmp = true;

    if (backup && existed && !fs_backup_link(dir_fd, base, base_cstr)) goto fail;
    if (renameat(dir_fd, tmp_name, dir_fd, base_cstr) == -1) goto fail;

    close(dir_fd);
    return true;

fail:;
    int saved = errno;
    if (has_tmp) unlinkat(dir_fd, tmp_name, 0);
    close(dir_fd);
    errno = saved;
    return false;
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

    struct stat st = {0};
    int fd = fs_open_reg(path, &st, nullptr);
    if (fd < 0) return false;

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
