/* fs.c
   Rémi Attab (remi.attab@gmail.com), 31 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/




// -----------------------------------------------------------------------------
// path
// -----------------------------------------------------------------------------


const char *path_home(void)
{
    const char *home = getenv("HOME");
    if (!home) fail("unable to determine home directory");
    return home;
}

bool path_is_dir(const char *path)
{
    struct stat ret = {0};
    if (stat(path, &ret) == -1)
        failf_errno("unable to stat '%s'", path);
    return S_ISDIR(ret.st_mode);
}

bool path_is_file(const char *path)
{
    struct stat ret = {0};
    if (stat(path, &ret) == -1)
        failf_errno("unable to stat '%s'", path);
    return S_ISREG(ret.st_mode);
}

// strncpy is nightmare fuel and I currently don't have strlcpy setup. So I'm
// using the slightly slower but safer combo strnlen + memcpy.
size_t path_concat(char *dst, size_t len, const char *base, const char *sub)
{
    size_t base_len = strnlen(base, len);
    size_t sub_len = strnlen(sub, len);

    size_t bytes = base_len + 1 + sub_len + 1;
    assert(bytes < len);

    memcpy(dst, base, base_len);
    *(dst + base_len) = '/';
    memcpy(dst + base_len + 1, sub, sub_len);
    *(dst + base_len + 1 + sub_len) = '\0';

    return bytes;
}

size_t path_parent(char *dst, size_t cap, const char *path)
{
    if (!dst || !cap) return 0;

    struct str s = make_str_cstr(path);
    while (s.len > 1 && s.str[s.len - 1] == '/')
        s.len--;

    if (!s.len) {
        s = str_lit(".");
    }
    else if (s.len > 1 || s.str[0] != '/') {
        size_t slash = str_rfind_char(s, '/');
        if (slash == s.len) {
            s = str_lit(".");
        }
        else {
            while (slash > 0 && s.str[slash - 1] == '/')
                slash--;
            s = slash ? str_head(s, slash) : str_lit("/");
        }
    }

    size_t n = locus_min(s.len, cap - 1);
    if (n) memmove(dst, s.str, n);
    dst[n] = '\0';
    return n;
}

bool path_cwd(char *dst, size_t cap)
{
    if (!dst || !cap) return false;
    return getcwd(dst, cap) != nullptr;
}

bool dir_create(const char *path)
{
    if (!path || !path[0]) return false;
    return mkdir(path, 0755) == 0;
}


// -----------------------------------------------------------------------------
// dir_it
// -----------------------------------------------------------------------------

struct dir_it
{
    DIR *dir;
    struct dirent *entry;
    bool show_hidden;

    char *it, *end;
    char file[PATH_MAX];
};

static struct dir_it *dir_it_open_impl(
        const char *path, bool show_hidden, bool required)
{
    if (!path || !path[0]) {
        if (required) fail("can't open empty dir path");
        return nullptr;
    }

    DIR *dir = opendir(path);
    if (!dir) {
        if (required) failf_errno("can't open dir: %s", path);
        return nullptr;
    }

    size_t len = strnlen(path, PATH_MAX);
    bool add_slash = (len == 0 || path[len - 1] != '/');
    if (len + (size_t) add_slash >= PATH_MAX) {
        closedir(dir);
        if (required) failf("overly long dir path: %zu >= %d", len + 1, PATH_MAX);
        return nullptr;
    }

    struct dir_it *it = mem_alloc_t(it);
    it->dir = dir;
    it->show_hidden = show_hidden;
    memcpy(it->file, path, len);

    it->it = it->file + len;
    it->end = it->file + sizeof(it->file);
    if (add_slash) *(it->it++) = '/';

    return it;
}

struct dir_it *dir_it_open(const char *path)
{
    return dir_it_open_impl(path, false, true);
}

struct dir_it *dir_it_open_opt(const char *path, bool show_hidden)
{
    return dir_it_open_impl(path, show_hidden, false);
}

void dir_it_close(struct dir_it *it)
{
    if (!it) return;
    closedir(it->dir);
    mem_free(it);
}

static bool dir_it_skip(const struct dir_it *it, const char *name)
{
    if (name[0] != '.') return false;
    if (!it->show_hidden) return true;
    return name[1] == '\0' || (name[1] == '.' && name[2] == '\0');
}

bool dir_it_next(struct dir_it *it)
{
    it->entry = nullptr;
    do {
        it->entry = readdir(it->dir);
    } while (it->entry && dir_it_skip(it, it->entry->d_name));
    if (!it->entry) return false;

    size_t len = strlen(it->entry->d_name); // the dirent struct enforces a 256 limit
    if (it->it + len >= it->end) {
        failf_errno("overly long path: %zu + %zu > %d",
                it->it - it->file, len, PATH_MAX);
    }
    memcpy(it->it, it->entry->d_name, len);
    it->it[len] = 0;

    return true;
}

const char *dir_it_name(struct dir_it *it)
{
    return it->entry->d_name;
}

const char *dir_it_path(struct dir_it *it)
{
    return it->file;
}


// -----------------------------------------------------------------------------
// file
// -----------------------------------------------------------------------------

bool file_stat(const char *path, struct file_info *out)
{
    assert(out);
    *out = (struct file_info) {0};
    if (!path || !path[0]) return false;

    struct stat st = {0};
    if (stat(path, &st) == -1) return false;

    struct stat lst = {0};
    bool is_symlink = (lstat(path, &lst) == 0) && S_ISLNK(lst.st_mode);

    *out = (struct file_info) {
        .exists = true,
        .is_dir = S_ISDIR(st.st_mode),
        .is_symlink = is_symlink,
        .size = st.st_size > 0 ? (uint64_t) st.st_size : 0,
        .mtime = (int64_t) st.st_mtime,
    };
    return true;
}

size_t file_len(int fd)
{
    struct stat val = {0};
    if (fstat(fd, &val) < 0) failf_errno("failed to stat fd '%d'", fd);
    return val.st_size;
}


size_t file_len_p(const char *path)
{
    struct stat val = {0};
    if (stat(path, &val) < 0) failf_errno("failed to stat fd '%s'", path);
    return val.st_size;
}

bool file_exists(const char *path)
{
    struct stat val = {0};
    if (!stat(path, &val)) return true;
    if (errno == ENOENT) return false;

    failf_errno("unable to stat '%s'", path);
}

void file_truncate(const char *path, size_t len)
{
    if (truncate(path, len) < 0)
        failf_errno("unable to truncate the file '%s' to '%zu'", path, len);
}

int file_create_tmp(const char *path, size_t len)
{
    char tmp[PATH_MAX] = {0};
    int n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (n < 0 || (size_t) n >= sizeof(tmp)) {
        errf("tmp path too long for '%s'", path);
        goto fail_open;
    }

    int fd = open(tmp, O_CREAT | O_TRUNC | O_RDWR, 0640);
    if (fd == -1) {
        errf_errno("unable to open tmp file for '%s'", path);
        goto fail_open;
    }

    if (ftruncate(fd, len) == -1) {
        errf_errno("unable to grow file '%lx'", len);
        goto fail_truncate;
    }

    return fd;

  fail_truncate:
    close(fd);
    (void) unlink(tmp);
  fail_open:
    return -1;
}

void file_tmp_unlink(const char *path)
{
    char tmp[PATH_MAX] = {0};
    int n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (n < 0 || (size_t) n >= sizeof(tmp)) return;
    (void) unlink(tmp);
}

bool file_tmp_commit(const char *path)
{
    if (!path || !path[0]) {
        err("invalid file path");
        return false;
    }

    struct str full = make_str_cstr(path);
    struct str_split parts = str_rcut_char(full, '/');
    struct str dir = parts.ok ? (parts.head.len ? parts.head : str_lit("/")) : str_lit(".");
    struct str base = parts.ok ? parts.tail : full;
    if (!base.len || str_eq(base, str_lit(".")) || str_eq(base, str_lit(".."))) {
        errf("invalid file path '%s'", path);
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf dir_buf = strbuf_from(dir);
    locus_cleanup(strbuf_free) struct strbuf dst = strbuf_from(base);
    locus_cleanup(strbuf_free) struct strbuf src = strbuf_from(base);
    locus_cleanup(strbuf_free) struct strbuf bak = strbuf_from(base);
    strbuf_append(&src, str_lit(".tmp"));
    strbuf_append(&bak, str_lit(".bak"));

    const char *dir_cstr = strbuf_cstr(&dir_buf);
    const char *dst_cstr = strbuf_cstr(&dst);
    const char *src_cstr = strbuf_cstr(&src);
    const char *bak_cstr = strbuf_cstr(&bak);

    int fd = open(dir_cstr, O_PATH);
    if (fd == -1) {
        errf_errno("unable to open dir '%s' for file '%s'", dir_cstr, dst_cstr);
        return false;
    }

    struct stat st = {0};
    if (fstatat(fd, src_cstr, &st, AT_SYMLINK_NOFOLLOW) == -1) {
        errf_errno("unable to stat tmp file '%s/%s'", dir_cstr, src_cstr);
        close(fd);
        return false;
    }

    (void) unlinkat(fd, bak_cstr, 0);
    if (linkat(fd, dst_cstr, fd, bak_cstr, 0) == -1 && errno != ENOENT) {
        errf_errno("unable to backup '%s/%s' to '%s/%s'",
                dir_cstr, dst_cstr, dir_cstr, bak_cstr);
    }

    if (renameat(fd, src_cstr, fd, dst_cstr) == -1) {
        errf_errno("unable to rename '%s/%s' to '%s/%s' (%d)",
                dir_cstr, src_cstr, dir_cstr, dst_cstr, fd);
        close(fd);
        return false;
    }

    close(fd);
    return true;
}

void file_tmp_swap(const char *path)
{
    if (!file_tmp_commit(path))
        failf("unable to swap tmp file '%s'", path);
}


// -----------------------------------------------------------------------------
// mfile
// -----------------------------------------------------------------------------

bool mfile_open_opt(const char *path, bool allow_empty, struct mfile *out)
{
    assert(out);
    *out = (struct mfile) {0};

    if (!path || !path[0]) {
        err("invalid file path");
        return false;
    }

    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        errf_errno("unable to open '%s'", path);
        return false;
    }

    struct stat st = {0};
    if (fstat(fd, &st) == -1) {
        errf_errno("unable to stat '%s'", path);
        close(fd);
        return false;
    }

    if (!S_ISREG(st.st_mode)) {
        errf("path is not a regular file: '%s'", path);
        close(fd);
        return false;
    }

    if (st.st_size <= 0) {
        close(fd);
        if (allow_empty && st.st_size == 0) return true;
        errf("unable to mmap empty file: '%s'", path);
        return false;
    }

    size_t len = (size_t) st.st_size;
    const char *ptr = mmap(nullptr, len, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);

    if (ptr == MAP_FAILED) {
        errf_errno("unable to mmap '%s'", path);
        return false;
    }

    *out = (struct mfile) { .ptr = ptr, .len = len };
    return true;
}

struct mfile mfile_open(const char *path)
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

// -----------------------------------------------------------------------------
// mfilew
// -----------------------------------------------------------------------------

struct mfilew mfilew_create_tmp(const char *path, size_t len)
{
    int fd = file_create_tmp(path, len);
    if (fd < 0) failf_errno("unable to create tmp file: %s", path);

    struct mfilew file = { .len = len };

    file.ptr = mmap(nullptr, file.len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (file.ptr == MAP_FAILED) failf_errno("failed to mmap: %s", path);

    close(fd);
    return file;
}

void mfilew_close(struct mfilew *file)
{
    if (!file || !file->ptr) return;
    munmap((void *) file->ptr, file->len);
    file->ptr = nullptr;
    file->len = 0;
}

// -----------------------------------------------------------------------------
// mfile_writer
// -----------------------------------------------------------------------------

void mfile_writer_open(struct mfile_writer *file, const char *path, size_t cap)
{
    size_t len = strnlen(path, PATH_MAX - 1);
    memcpy(file->path, path, len);
    file->path[len] = 0;

    file->mfile = mfilew_create_tmp(file->path, cap);
    file->it = file->mfile.ptr;
    file->end = file->it + file->mfile.len;
}

void mfile_writer_close(struct mfile_writer *file)
{
    if (!file->mfile.ptr) return;
    assert(file->it < file->end);

    size_t len = file->it - file->mfile.ptr;
    mfilew_close(&file->mfile);
    file_tmp_swap(file->path);
    file_truncate(file->path, len);
    *file = (struct mfile_writer) {0};
}

struct mfile_writer *mfile_writer_reset(struct mfile_writer *file)
{
    file->it = file->mfile.ptr;
    return file;
}
